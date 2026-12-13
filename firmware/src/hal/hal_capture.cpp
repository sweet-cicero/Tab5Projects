#include "tab5_capture.h"
#include "camera_source.h"
#include "motion_clip.h"
#include "grove_tof.h"
#include "hal_internal.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace capture {
namespace {
constexpr uint32_t Part = 8 * 3600;
constexpr int MaxSessions = 64;
constexpr int TestFindings = (60 + MinThresholds.interval - 1) / MinThresholds.interval;
constexpr Replay CurrentReplay{60, 15, 30}, OldReplay{15, 4, 7};
constexpr uint32_t GridRate = CurrentReplay.fps;
constexpr uint32_t GridTolerance = 200;  // Thousandths of a replay step.
constexpr uint64_t LogReserve = 8u << 20;
// Keep space for the next grid, photo, and audio. Check space every second of color recording.
constexpr uint64_t MediaReserve = LogReserve + (1u << 20);
constexpr uint64_t MotionReserve = MediaReserve + (2u << 20);
constexpr uint32_t Depth = 16, Rate = 16000;
// A 256-frame block can span two seconds. Allow for a late microphone callback.
constexpr uint32_t AudioSlot = Rate + 1024, ClipSamples = 5 * Rate;
constexpr int Width = TAB5_CAM_PREVIEW_W, Height = TAB5_CAM_PREVIEW_H;
constexpr char Root[] = "/sdcard/GT";
constexpr char Columns[] = "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
    "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,";
constexpr char PortColumns[] = "cool_C10,warm_C10,spot_C10,distance_mm,crc32\n";

struct Trail {
    Frame steps[CurrentReplay.steps];
    uint64_t valid;
};
struct Review {
    Finding rows[Part];
    uint16_t indices[MaxFindings];
    // Keep the original file markers even if playback cannot open a file.
    uint8_t recorded[MaxFindings];
    uint16_t remove[MaxFindings];
    uint32_t logCrc;
    bool complete;
    // A memory test keeps all its grids. Card sessions use two slots for asynchronous playback.
    Trail trails[TestFindings];
    uint8_t bins[320];
    int count;
    uint32_t length;
};
struct Interval {
    Finding row;
    uint32_t samples;
    float spotHighC;
};
struct Photo {
    uint32_t at;
    CameraCrop view;
    CameraColors colors;
    bool raw;
    union {
        uint8_t bayer[4 * Width * Height];
        uint16_t pixels[Width * Height];
    };
};
// The card worker takes the selected slot and returns a spare without copying the image.
unsigned photoSlots[] = {0, 1, 2, 3};
struct Grid {
    uint32_t tick;
    Frame frame;
};
struct MotionImage {
    uint16_t pixels[MotionWidth * MotionHeight];
};
struct MotionHeader {
    char format[4];
    uint32_t id, at, gridCrc;
    uint16_t width, height, fps, steps;
    uint64_t valid;
};
static_assert(sizeof(MotionHeader) == 32);
static_assert(Width == 4 * MotionWidth && Height == 4 * MotionHeight);
constexpr unsigned MotionSlots = 2 * CurrentReplay.steps;
struct MotionSlot {
    uint32_t tick;
    bool pinned;
};
// Capture uses the two replay buffers as an eight-second ring.
MotionImage *motionImages[2];
uint64_t motionValid[2];
MotionSlot motionSlots[MotionSlots];
ClipStep *recordingStep;

// Keep one second on each side of the current second for trails and read-ahead.
constexpr uint32_t PageSteps = GridRate;
static_assert(ClipPartSteps % PageSteps == 0);
struct ClipInfo {
    uint32_t generation, id, at, steps, trigger;
};
struct ClipPage {
    uint32_t generation, first;
    ClipStep *data;
    bool pinned;
};
ClipInfo clips[2];
ClipPage pages[3];
uint32_t clipGeneration;
bool pageQueued;

MotionImage &motionImage(unsigned pos) {
    return motionImages[pos / CurrentReplay.steps][pos % CurrentReplay.steps];
}
enum class Command { Start, List, Open, Replay, Page, Media, Preview, Delete };
struct Request {
    Command command;
    uint32_t id;
    uint32_t at = 0, token = 0;
};
struct MediaRequest {
    uint32_t sequence, id, at;
    bool audio;
};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
struct Guard {
    Guard() { portENTER_CRITICAL(&mux); }
    ~Guard() { portEXIT_CRITICAL(&mux); }
};
QueueHandle_t requests;
SemaphoreHandle_t photoLock;
std::atomic<bool> busy;
Status state;
Session sessions[MaxSessions];
int sessionTotal;
Review *cache;
Thresholds limits;
Options savedOptions;
// One key keeps the three switches together if power fails during a write.
constexpr char OptionsKey[] = "media1";
constexpr uint8_t MotionBit = 1, PhotoBit = 2, SoundBit = 4;
constexpr uint8_t optionBits(const Options &v) {
    return (v.motionFrames ? MotionBit : 0) | (v.photos ? PhotoBit : 0) | (v.soundClips ? SoundBit : 0);
}
std::atomic<uint32_t> legacyId;
int loadedIndex = -1, loadingIndex = -1;
unsigned loadedSlot;
MediaRequest mediaRequest;
Media loadedMedia;
ReplayState mediaState = ReplayState::Missing;
bool mediaQueued;
DeletePreview prepared;
uint32_t deleteSequence, preparedCrc;
enum FileBit { GridFile = 1, ColorFile = 2, PhotoFile = 4, AudioFile = 8 };

bool validLimits(const Thresholds &v) {
    return v.sound >= MinThresholds.sound && v.sound <= MaxThresholds.sound &&
           v.vibration >= MinThresholds.vibration && v.vibration <= MaxThresholds.vibration &&
           v.motion >= MinThresholds.motion && v.motion <= MaxThresholds.motion &&
           v.radio >= MinThresholds.radio && v.radio <= MaxThresholds.radio &&
           v.interval >= MinThresholds.interval && v.interval <= MaxThresholds.interval;
}

// Hardware workers fill one slot per elapsed second. Only the card task removes slots.
Interval pending[Depth];
Grid *grids;
Photo *photos;
int16_t *pcm;
uint32_t firstPending, stopAt, stopTick, generation;
int64_t startUs;
bool wantPhotos, wantAudio, overflow;
Finding latest;
uint32_t received[8];
float gravity[3], ambient;
bool imuReady;
int8_t baseline[2];

// Use three consecutive seconds to set a baseline. A gap can indicate a different sensor.
struct PortLevel {
    float base;
    int seconds;
    bool triggered;

    bool check(float value, bool available, bool distance = false) {
        if (!available || (distance && seconds < 3 && value < 400)) {
            *this = {};
            return false;
        }
        const float change = fabsf(value - base);
        if (seconds < 3) {
            if (change > (distance ? base * .1f : 1.f)) seconds = 0;
            base += (value - base) / ++seconds;
            return false;
        }
        if (triggered) {
            if (distance ? value >= base * .9f : change <= 1.5f) triggered = false;
            return false;
        }
        triggered = distance ? tripwireCrossed(lroundf(base), value) : change >= 3.f;
        return triggered;
    }
};

struct PortLevels {
    PortLevel cool, warm, spot, range;

    void check(Finding &row, float spotHighC) {
        const bool lowChanged = cool.check(row.coolC, row.available & Thermal);
        const bool highChanged = warm.check(row.warmC, row.available & Thermal);
        if (lowChanged || highChanged) row.sources |= Thermal;
        // Keep the largest departure from the spot temperature baseline.
        if (spot.seconds && fabsf(spotHighC - spot.base) > fabsf(row.spotC - spot.base))
            row.spotC = spotHighC;
        if (spot.check(row.spotC, row.available & Ncir)) row.sources |= Ncir;
        if (range.check(row.distanceMm, row.available & Distance, true)) row.sources |= Distance;
    }
};

template<class T> bool reserve(T *&memory, size_t count = 1) {
    if (!memory) memory = static_cast<T *>(heap_caps_malloc(
        count * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return memory != nullptr;
}

uint64_t elapsedMs() {
    return (esp_timer_get_time() - startUs) / 1000;
}

Interval *interval(uint32_t second) {
    if (state.phase != Phase::Running || (state.duration && second >= state.duration)) return nullptr;
    if (second - firstPending >= Depth) {
        overflow = true;
        return nullptr;
    }
    Interval &slot = pending[second % Depth];
    if (slot.row.at != second) {
        slot = {};
        slot.row.at = second;
    }
    return &slot;
}

uint8_t score(const Finding &r) {
    const float rf = std::max(r.wifiDelta, r.bleDelta);
    return static_cast<uint8_t>(std::min(100.f,
        std::max(0.f, r.db - 41) * 2.3f + std::max(0.f, r.mg - 2.8f) * .68f +
        std::max(0.f, r.motion - 7) * .6f + std::max(0.f, rf - 2.6f) * 3.4f));
}

void publish(uint16_t mask, int index) {
    latest.available |= mask;
    received[index] = millis();
}

void clearSensors() {
    latest = {};
    imuReady = false;
    ambient = 0;
    baseline[0] = baseline[1] = 0;
}
} // namespace

bool active() { return busy.load(); }

Options options() {
    Guard lock;
    return savedOptions;
}

bool setOptions(const Options &value) {
    if (active()) return false;
    const uint8_t bits = optionBits(value);
    if (bits == optionBits(options())) return true;
    Preferences prefs;
    if (!prefs.begin("ghosttrap", false)) return false;
    const bool ok = prefs.putUChar(OptionsKey, bits) == sizeof(bits);
    prefs.end();
    if (ok) {
        Guard lock;
        savedOptions = value;
    }
    return ok;
}

Thresholds thresholds() {
    Guard lock;
    return limits;
}

bool setThresholds(const Thresholds &v) {
    if (!validLimits(v) || active()) return false;
    Preferences prefs;
    if (!prefs.begin("ghosttrap", false)) return false;
    const bool ok = prefs.putBytes("limits1", &v, sizeof(v)) == sizeof(v);
    prefs.end();
    if (ok) {
        Guard lock;
        limits = v;
    }
    return ok;
}

Status status() {
    Guard lock;
    return state;
}

Finding live() {
    Guard lock;
    Finding r = latest;
    const uint32_t now = millis();
    for (int i = 0; i < 8; ++i) {
        if (now - received[i] > (i == 3 || i == 4 ? 40000u : 1000u)) r.available &= ~(1u << i);
    }
    if (!(r.available & Sound)) r.db = 0;
    if (!(r.available & Vibration)) r.mg = 0;
    if (!(r.available & Motion)) r.motion = r.light = 0;
    if (!(r.available & Wifi)) r.wifiDelta = r.wifiCount = 0;
    if (!(r.available & Ble)) r.bleDelta = r.bleCount = 0;
    if (!(r.available & Thermal)) r.coolC = r.warmC = 0;
    if (!(r.available & Ncir)) r.spotC = 0;
    if (!(r.available & Distance)) r.distanceMm = 0;
    r.peak = score(r);
    return r;
}

void update() {
    if (!active()) return;
    const Finding current = live();
    Guard lock;
    if (state.phase == Phase::Running) {
        state.available = current.available;
        state.elapsed = elapsedMs() / 1000;
        if (state.duration) state.elapsed = std::min(state.duration, state.elapsed);
    }
}

void acceleration(float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    const float axis[] = {x, y, z};
    Guard lock;
    if (!imuReady || millis() - received[1] > 1000) {
        memcpy(gravity, axis, sizeof(axis));
        imuReady = true;
    }
    float sum = 0;
    for (int i = 0; i < 3; ++i) {
        gravity[i] += (axis[i] - gravity[i]) * .1f;
        float delta = axis[i] - gravity[i];
        sum += delta * delta;
    }
    latest.mg = std::min(10000.f, sqrtf(sum) * 1000);
    publish(Vibration, 1);
    if (Interval *slot = interval(elapsedMs() / 1000)) {
        slot->row.available |= Vibration;
        slot->row.mg = std::max(slot->row.mg, latest.mg);
        if (latest.mg >= limits.vibration) slot->row.sources |= Vibration;
    }
}

void microphone(const int16_t *stereo, uint32_t frames) {
    if (!stereo || !frames) return;
    int16_t mono[256];
    while (frames) {
        const uint32_t n = std::min<uint32_t>(frames, 256);
        float sum = 0, squares = 0;
        for (uint32_t i = 0; i < n; ++i) {
            mono[i] = (int32_t(stereo[i * 2]) + stereo[i * 2 + 1]) / 2;
            float v = mono[i] / 32768.f;
            sum += v;
            squares += v * v;
        }
        const float rms = sqrtf(std::max(0.f, (squares - sum * sum / n) / n));
        const float db = 28 + 20 * log10f(1 + 195 * rms);
        stereo += 2 * n;
        frames -= n;
        Guard lock;
        latest.db = db;
        publish(Sound, 0);
        if (!ambient) ambient = db;
        ambient += (db - ambient) * (db > ambient ? .003f : .03f);
        const uint32_t second = elapsedMs() / 1000;
        if (Interval *slot = interval(second)) {
            slot->row.available |= Sound;
            slot->row.db = std::max(slot->row.db, db);
            if (db - ambient >= limits.sound) slot->row.sources |= Sound;
            if (wantAudio && !state.mediaFull) {
                const uint32_t count = std::min(n, AudioSlot - slot->samples);
                memcpy(pcm + (second % Depth) * AudioSlot + slot->samples, mono, count * sizeof(int16_t));
                slot->samples += count;
            }
        }
    }
}

void radio(bool ble, bool valid, uint8_t count, int8_t strongest) {
    const uint16_t mask = ble ? Ble : Wifi;
    Guard lock;
    int8_t &base = baseline[ble];
    if (!valid || !count || strongest >= 0) {
        base = 0;
        latest.available &= ~mask;
        return;
    }
    if (!base || millis() - received[3 + ble] > 40000) base = strongest;
    const float delta = abs(int(strongest) - base);
    (ble ? latest.bleDelta : latest.wifiDelta) = delta;
    (ble ? latest.bleCount : latest.wifiCount) = count;
    publish(mask, 3 + ble);
    if (Interval *slot = interval(elapsedMs() / 1000)) {
        Finding &r = slot->row;
        r.available |= mask;
        (ble ? r.bleDelta : r.wifiDelta) = delta;
        (ble ? r.bleCount : r.wifiCount) = count;
        if (delta >= limits.radio) r.sources |= mask;
    }
}

void port(Source source, float value, float high) {
    if (!std::isfinite(value)) return;
    Guard lock;
    if (source == Thermal) {
        if (!std::isfinite(high) || value < -40 || value > high || high > 300) return;
        latest.coolC = value;
        latest.warmC = high;
        publish(source, 5);
    } else if (source == Ncir) {
        if (value < -70 || value > 380) return;
        latest.spotC = value;
        publish(source, 6);
    } else if (source == Distance) {
        if (value < 30 || value > 4000) return;
        latest.distanceMm = value;
        publish(source, 7);
    } else return;

    Interval *slot = interval(elapsedMs() / 1000);
    if (!slot) return;
    Finding &row = slot->row;
    const bool fresh = !(row.available & source);
    row.available |= source;
    if (source == Thermal) {
        if (fresh || value < row.coolC) row.coolC = value;
        if (fresh || high > row.warmC) row.warmC = high;
    } else if (source == Ncir) {
        if (fresh || value < row.spotC) row.spotC = value;
        if (fresh || value > slot->spotHighC) slot->spotHighC = value;
    } else if (fresh || value < row.distanceMm) row.distanceMm = value;
}

// The camera can skip full color conversion when only the grid is necessary.
bool needsPhoto() {
    Guard lock;
    return state.phase == Phase::Running && wantPhotos && !state.mediaFull;
}

bool needsMotionFrame() {
    Guard lock;
    return state.phase == Phase::Running && state.motionFrames && !state.mediaFull;
}

void camera(const uint16_t *rgb565, const uint8_t *levels, uint8_t orientation,
            const uint16_t *motionFrame, const CameraSource *source) {
    static uint8_t background[24 * 14];
    static uint8_t lastOrientation;
    static uint32_t lastMs, lastGeneration, exposureMs, lastTick = UINT32_MAX;
    const uint32_t now = millis();
    const uint32_t gap = (now - lastMs) * GridRate;
    if (!rgb565 && !levels) return;
    uint32_t epoch;
    {
        Guard lock;
        epoch = generation;
    }
    // After rotation, the cells no longer measure the same parts of the scene.
    bool reset = now - lastMs > 1000 || lastGeneration != epoch || !lastMs || lastOrientation != orientation;
    // Use the same background time constant when the camera changes its frame rate.
    const int weight = std::clamp<int>((now - lastMs) / 2, 1, 128);
    lastOrientation = orientation;
    if (reset) exposureMs = now;
    lastGeneration = epoch;
    lastMs = now;
    Frame frame{};
    int brighter = 0, darker = 0, changed = 0, sum = 0;
    uint8_t luma[24 * 14];
    for (int i = 0; i < 24 * 14; ++i) {
        if (levels) luma[i] = levels[i];
        else {
            int green = 0;
            for (int j = 0; j < 16; ++j) {
                int x = ((i % 24) * 8 + 2 * (j % 4) + 1) * Width / (24 * 8);
                int y = ((i / 24) * 8 + 2 * (j / 4) + 1) * Height / (14 * 8);
                green += (rgb565[y * Width + x] >> 5) & 63;
            }
            luma[i] = green * 255 / (16 * 63);
        }
        sum += luma[i];
        const int diff = luma[i] - background[i];
        brighter += diff > 15;
        darker += diff < -15;
        changed += abs(diff) >= 24;
        frame.cells[i] = std::clamp((abs(diff) - 15) * 4, 0, 255);
    }
    frame.light = (sum * 100 + 42840) / (336 * 255);
    reset |= now - exposureMs < 2000 || frame.light < 8;
    if (!reset && std::max(brighter, darker) > 252) {
        // Remove a common exposure change. Keep local movement visible during the adjustment.
        static uint16_t shifts[511];
        memset(shifts, 0, sizeof(shifts));
        for (int i = 0; i < 336; ++i) ++shifts[luma[i] - background[i] + 255];
        int shift = -255, middle = 168;
        while (middle > shifts[shift + 255]) middle -= shifts[shift++ + 255];
        changed = 0;
        for (int i = 0; i < 336; ++i) {
            background[i] = std::clamp(background[i] + shift, 0, 255);
            const int diff = abs(luma[i] - background[i]);
            changed += diff >= 24;
            frame.cells[i] = std::clamp((diff - 15) * 4, 0, 255);
        }
    }
    for (int i = 0; i < 336; ++i) {
        background[i] = reset ? luma[i] :
            (background[i] * (256 - weight) + luma[i] * weight + 128) >> 8;
    }
    uint32_t second, tick;
    unsigned pos = MotionSlots;
    bool copy;
    {
        Guard lock;
        if (epoch != generation) return;
        if (reset) {
            latest.available &= ~Motion;
            if (state.phase != Phase::Running || !state.motionFrames) {
                lastTick = UINT32_MAX;
                return;
            }
        } else {
            frame.level = (changed * 100 + 168) / 336;
            latest.motion = frame.level;
            latest.light = frame.light;
            publish(Motion, 2);
        }
        uint64_t ms = elapsedMs();
        second = ms / 1000;
        Interval *slot = interval(second);
        if (!slot) return;
        Finding &row = slot->row;
        const uint64_t position = ms * GridRate;
        tick = position / 1000;
        // A 15 fps callback can arrive just before or after a step boundary.
        // Count missed periods. Never move a sample into a different log second.
        const uint32_t periods = (gap + 500) / 1000;
        if (lastTick != UINT32_MAX && periods && abs(int(gap) - int(periods * 1000)) <= int(GridTolerance)) {
            const uint32_t expected = lastTick + periods;
            const uint64_t edge = uint64_t(expected) * 1000;
            if (expected / GridRate == second && position + GridTolerance >= edge &&
                position < edge + 1000 + GridTolerance) tick = expected;
        }
        lastTick = tick;
        Grid &grid = grids[tick % (Depth * GridRate)];
        // Keep the same sample for the grid and image. Skip duplicate levels within one step.
        if (grid.tick != tick || (!reset && grid.frame.level < frame.level)) {
            // An exposure reset invalidates the detector, but the camera still has a real image.
            if (!reset) grid = {tick, frame};
            MotionSlot &image = motionSlots[tick % MotionSlots];
            if (state.motionFrames && !image.pinned) {
                image.tick = UINT32_MAX;
                if (rgb565 || motionFrame) {
                    image.pinned = true;
                    pos = tick % MotionSlots;
                }
            }
        }
        copy = !reset && (rgb565 || source) && wantPhotos && !state.mediaFull &&
               (!(row.available & Motion) || row.motion < frame.level);
        if (!reset) {
            if (!(row.available & Motion) || row.motion <= frame.level) {
                row.motion = frame.level;
                row.light = frame.light;
            }
            row.available |= Motion;
            if (frame.level >= limits.motion) row.sources |= Motion;
        }
    }
    if (pos < MotionSlots) {
        uint16_t *dest = motionImage(pos).pixels;
        if (motionFrame) {
            memcpy(dest, motionFrame, sizeof(MotionImage));
        } else {
            // Match the small camera image when the user also wants a full photo.
            for (int y = 0; y < MotionHeight; ++y) {
                const uint16_t *src = rgb565 + (4 * y + 2) * Width + 2;
                for (int x = 0; x < MotionWidth; ++x) *dest++ = src[4 * x];
            }
        }
        Guard lock;
        if (epoch == generation) motionSlots[pos].tick = tick;
        motionSlots[pos].pinned = false;
    }
    if (copy && xSemaphoreTake(photoLock, 0) == pdTRUE) {
        Photo &p = photos[photoSlots[second % 3]];
        p.raw = source != nullptr;
        if (source) {
            // Save the exposure and crop with the frame. The camera can change both before the card write.
            p.view = source->view;
            p.colors = source->colors;
            memcpy(p.bayer, source->raw, sizeof(p.bayer));
        } else {
            p.view = {};
            memcpy(p.pixels, rgb565, sizeof(p.pixels));
        }
        p.at = second;
        xSemaphoreGive(photoLock);
    }
}

// Split new media into ten-minute folders. A FAT directory lookup scans the names in order.
static void mediaFolder(uint32_t id, uint32_t at, char out[32]) {
    if (legacyId.load() == id)
        snprintf(out, 32, "%s/%08u", Root, unsigned(id));
    else
        snprintf(out, 32, "%s/%08u/M%02u", Root, unsigned(id), unsigned(at / 600));
}

static void filePath(uint32_t id, uint32_t at, const char *extension, char out[48]) {
    char folder[32];
    mediaFolder(id, at, folder);
    snprintf(out, 48, "%s/%05u.%s", folder, unsigned(at), extension);
}

void mediaPath(uint32_t id, uint32_t at, bool audio, char out[48]) {
    filePath(id, at, audio ? "WAV" : "BMP", out);
}

namespace {
uint32_t crc(const void *data, size_t length, uint32_t previous = 0) {
    return esp_rom_crc32_le(previous, static_cast<const uint8_t *>(data), length);
}

const char *clipExtension(unsigned part) {
    static constexpr const char *names[ClipParts] = {"RGB", "RG1", "RG2", "RG3", "RG4",
                                                     "RG5", "RG6", "RG7", "RG8"};
    return part < ClipParts ? names[part] : nullptr;
}

ClipHeader clipHeader(uint32_t id, uint32_t at, uint32_t gridCrc, uint16_t trigger, uint32_t first = 0) {
    ClipHeader h{{'G','T','C','2'}, id, at, gridCrc, MotionWidth, MotionHeight,
                 CurrentReplay.fps, trigger, first, {}, 0};
    h.checksum = crc(&h, offsetof(ClipHeader, checksum));
    return h;
}

bool validClipHeader(const ClipHeader &header, uint32_t id, uint32_t at, uint32_t first) {
    if (header.trigger > CurrentReplay.trigger) return false;
    const auto expected = clipHeader(id, at, header.gridCrc, header.trigger, first);
    return memcmp(&header, &expected, sizeof(header)) == 0;
}

bool writeBytes(FILE *file, const void *data, size_t length) {
    return fwrite(data, 1, length, file) == length && !ferror(file);
}

bool flush(FILE *file) {
    return fflush(file) == 0 && !ferror(file) && fsync(fileno(file)) == 0;
}

bool finish(FILE *file, bool ok) {
    ok = ok && flush(file);
    return fclose(file) == 0 && ok;
}

void logPath(uint32_t id, char path[48]) {
    snprintf(path, 48, "%s/%08u/LOG.CSV", Root, unsigned(id));
}

void gridPath(uint32_t id, uint32_t at, char path[48]) {
    filePath(id, at, "GRD", path);
}

uint64_t freeSpace() {
    const uint64_t total = SD_MMC.totalBytes();
    const uint64_t used = SD_MMC.usedBytes();
    return total > used ? total - used : 0;
}

// A row is complete only if its line terminator and checksum both survive a restart.
bool appendChecksum(char *line, size_t size, int length) {
    if (length <= 0 || size_t(length + 11) > size) return false;
    return snprintf(line + length, size - length, ",%08x\n", unsigned(crc(line, length))) == 10;
}

bool verified(char *line) {
    const size_t len = strlen(line);
    if (len < 11 || line[len - 1] != '\n' || line[len - 10] != ',') return false;
    char check[11];
    snprintf(check, sizeof(check), ",%08x\n", unsigned(crc(line, len - 10)));
    if (strcmp(check, line + len - 10) != 0) return false;
    line[len - 10] = 0;
    return true;
}

bool writeRow(FILE *file, const Finding &row, uint32_t count, bool hasPort = true, uint32_t *sum = nullptr) {
    char line[160];
    int n = snprintf(line, sizeof(line),
        "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
        unsigned(row.at), row.available, row.sources, unsigned(row.db * 10 + .5f),
        unsigned(row.mg + .5f), unsigned(row.motion), row.light,
        unsigned(row.wifiDelta), unsigned(row.bleDelta), row.wifiCount, row.bleCount,
        row.peak, row.trail, row.photo, row.audio, unsigned(count));
    if (hasPort && n > 0 && size_t(n) < sizeof(line)) {
        const int extra = snprintf(line + n, sizeof(line) - n, ",%ld,%ld,%ld,%ld",
            lroundf(row.coolC * 10), lroundf(row.warmC * 10), lroundf(row.spotC * 10),
            lroundf(row.distanceMm));
        if (extra <= 0) return false;
        n += extra;
    }
    if (!appendChecksum(line, sizeof(line), n) || !writeBytes(file, line, n + 10)) return false;
    if (sum) *sum = crc(line, n + 10, *sum);
    return true;
}

bool decode(char *line, Finding &r, uint32_t &count, bool hasPort) {
    if (!verified(line)) return false;
    int fields[20]{};
    const int size = hasPort ? 20 : 16;
    for (int i = 0; i < size; ++i) {
        const bool negative = i >= 16 && i <= 18 && *line == '-';
        if (negative) ++line;
        if (*line < '0' || *line > '9') return false;
        do {
            fields[i] = fields[i] * 10 + *line++ - '0';
            if (fields[i] > 99999) return false;
        } while (*line >= '0' && *line <= '9');
        if (negative) fields[i] = -fields[i];
        if (*line++ != (i == size - 1 ? 0 : ',')) return false;
    }
    const auto &v = fields;
    if (uint32_t(v[0]) >= Part || v[1] > (hasPort ? 255 : 31) || (v[2] & ~v[1]) ||
        v[3] > 1000 || v[4] > 10000 ||
        v[5] > 100 || v[6] > 100 || v[7] > 128 || v[8] > 128 || v[9] > 16 || v[10] > 16 ||
        v[11] > 100 || v[12] > 1 || v[13] > 1 || v[14] > 1 || v[15] > MaxFindings) return false;
    if (v[16] < -400 || v[16] > v[17] || v[17] > 3000 || v[18] < -700 || v[18] > 3800 ||
        (!(v[1] & Thermal) && (v[16] || v[17])) || (!(v[1] & Ncir) && v[18]) ||
        ((v[1] & Distance) ? (v[19] < 30 || v[19] > 4000) : v[19] != 0)) return false;
    r.at = v[0];
    r.available = v[1];
    r.sources = v[2];
    r.db = v[3] * .1f;
    r.mg = v[4];
    r.motion = v[5];
    r.light = v[6];
    r.wifiDelta = v[7];
    r.bleDelta = v[8];
    r.wifiCount = v[9];
    r.bleCount = v[10];
    r.peak = v[11];
    r.trail = v[12];
    r.photo = v[13];
    r.audio = v[14];
    count = v[15];
    r.coolC = v[16] * .1f;
    r.warmC = v[17] * .1f;
    r.spotC = v[18] * .1f;
    r.distanceMm = v[19];
    return true;
}

bool loadGrid(uint32_t id, uint32_t at, Trail &trail) {
    char path[48];
    gridPath(id, at, path);
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    const bool old = legacyId.load() == id;
    constexpr size_t oldFrames = sizeof(Frame) * OldReplay.steps;
    const size_t bytes = old ? oldFrames + sizeof(uint16_t) : sizeof(trail);
    uint32_t check;
    bool ok = fread(&trail, 1, bytes, file) == bytes &&
              fread(&check, 1, sizeof(check), file) == sizeof(check) &&
              check == crc(&trail, bytes) && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!ok) return false;
    if (old) {
        uint16_t mask;
        memcpy(&mask, reinterpret_cast<const uint8_t *>(&trail) + oldFrames, sizeof(mask));
        trail.valid = mask;
    }
    const int steps = old ? OldReplay.steps : CurrentReplay.steps;
    if (!trail.valid || (trail.valid >> steps)) return false;
    for (int i = 0; i < steps; ++i) {
        const Frame &f = trail.steps[i];
        if (f.light > 100 || f.level > 100) return false;
    }
    return true;
}

MotionHeader motionHeader(uint32_t id, uint32_t at, uint32_t gridCrc, uint64_t valid) {
    return {{'R', 'G', 'B', '1'}, id, at, gridCrc, MotionWidth, MotionHeight,
            CurrentReplay.fps, CurrentReplay.steps, valid};
}

// Inspect only the part headers. Ignore an incomplete last step after a power loss.
ClipInfo inspectClip(uint32_t id, uint32_t at, uint32_t gridCrc) {
    ClipInfo clip{};
    for (unsigned part = 0; part < ClipParts; ++part) {
        char path[48];
        filePath(id, at, clipExtension(part), path);
        struct stat info;
        if (stat(path, &info) || !S_ISREG(info.st_mode) || info.st_size < int(sizeof(ClipHeader))) break;
        const uint64_t bytes = info.st_size - sizeof(ClipHeader);
        if (!bytes || bytes > ClipPartSteps * sizeof(ClipStep)) break;
        FILE *file = fopen(path, "rb");
        if (!file) break;
        ClipHeader header;
        const bool read = fread(&header, 1, sizeof(header), file) == sizeof(header);
        if (fclose(file) || !read || !validClipHeader(header, id, at, clip.steps) ||
            header.gridCrc != gridCrc || (part && header.trigger != clip.trigger)) break;
        clip.trigger = header.trigger;
        clip.steps += bytes / sizeof(ClipStep);
        if (bytes < ClipPartSteps * sizeof(ClipStep)) break;
    }
    if (clip.steps <= clip.trigger || clip.steps > Part * GridRate + clip.trigger) return {};
    if (++clipGeneration == 0) ++clipGeneration;
    return {clipGeneration, id, at, clip.steps, clip.trigger};
}

// Only the card worker writes an inactive replay buffer. An earlier display copy can still use it.
uint64_t loadMotion(uint32_t id, uint32_t at, unsigned slot) {
    clips[slot] = {};
    if (legacyId.load() == id) return 0;
    {
        Guard lock;
        for (int i = 0; i < CurrentReplay.steps; ++i)
            if (motionSlots[slot * CurrentReplay.steps + i].pinned) return 0;
    }
    char path[48];
    filePath(id, at, "RGB", path);
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    const Trail &trail = cache->trails[slot];
    MotionHeader header{};
    bool ok = fread(&header, 1, sizeof(header), file) == sizeof(header) &&
              header.valid && !(header.valid & ~trail.valid);
    if (!memcmp(header.format, "GTC2", 4)) {
        fclose(file);
        clips[slot] = inspectClip(id, at, crc(&trail, sizeof(trail)));
        return 0;
    }
    const MotionHeader expected = motionHeader(id, at, crc(&trail, sizeof(trail)), header.valid);
    ok = ok && !memcmp(&header, &expected, sizeof(header)) &&
         reserve(motionImages[slot], CurrentReplay.steps);
    uint32_t sum = crc(&header, sizeof(header));
    for (int i = 0; ok && i < CurrentReplay.steps; ++i) {
        if (!(header.valid & (uint64_t(1) << i))) continue;
        MotionImage &image = motionImages[slot][i];
        ok = fread(&image, 1, sizeof(image), file) == sizeof(image);
        if (ok) sum = crc(&image, sizeof(image), sum);
    }
    uint32_t check;
    ok = ok && fread(&check, 1, sizeof(check), file) == sizeof(check) &&
         sum == check && fgetc(file) == EOF && !ferror(file);
    return fclose(file) == 0 && ok ? header.valid : 0;
}

uint32_t mediaSize(uint32_t id, uint32_t at, bool audio) {
    char path[48];
    mediaPath(id, at, audio, path);
    struct stat info;
    if (stat(path, &info) || !S_ISREG(info.st_mode)) return 0;
    if (audio) {
        if (info.st_size <= 44 || info.st_size > 44 + ClipSamples * 2 || info.st_size % 2) return 0;
    } else if (info.st_size != 54 + Width * Height * 3) return 0;
    return info.st_size;
}

bool readHeader(FILE *file, Session &s, bool full, bool &hasPort) {
    char line[256];
    unsigned id, duration;
    char stamp[20]{};
    unsigned version;
    if (!fgets(line, sizeof(line), file)) return false;
    if (full) cache->logCrc = crc(line, strlen(line));
    if (!verified(line) ||
        sscanf(line, "GT%1u,%8u,%5u,%19[0-9: -]", &version, &id, &duration, stamp) != 4 ||
        (version < 1 || version > 3) ||
        id != s.id || duration > Part) return false;
    if (full) legacyId.store(version == 1 ? s.id : 0);
    if (strlen(stamp) == 19) memcpy(s.start, stamp, sizeof(stamp));
    s.duration = duration;
    hasPort = version == 3;
    constexpr size_t prefix = sizeof(Columns) - 1;
    if (!fgets(line, sizeof(line), file)) return false;
    if (full) cache->logCrc = crc(line, strlen(line), cache->logCrc);
    return !strncmp(line, Columns, prefix) && !strcmp(line + prefix, hasPort ? PortColumns : "crc32\n");
}

void buildTimeline(uint32_t elapsed) {
    cache->length = elapsed;
    for (uint32_t i = 0; i < elapsed; ++i) {
        const Finding &r = cache->rows[i];
        if (!r.available) continue;
        const unsigned first = i * 320 / elapsed;
        const unsigned end = (i + 1) * 320 / elapsed;
        for (unsigned k = first; k < std::max(first + 1, end); ++k) {
            uint8_t &bin = cache->bins[k];
            if (bin == 255 || bin < r.peak) bin = r.peak;
        }
    }
}

bool readLog(Session &s, bool full) {
    char path[48], line[192];
    logPath(s.id, path);
    FILE *file = fopen(path, "rb");
    // A power failure can interrupt the two renames. Keep the saved log readable in that case.
    const bool recovery = !file && errno == ENOENT;
    if (recovery) {
        snprintf(path, sizeof(path), "%s/%08u/LOG.BAK", Root, unsigned(s.id));
        file = fopen(path, "rb");
    }
    if (!file) return false;
    bool hasPort;
    if (!readHeader(file, s, full, hasPort)) {
        fclose(file);
        return false;
    }
    s.elapsed = s.findings = 0;
    s.interrupted = true;
    if (full) {
        loadedIndex = loadingIndex = -1;
        loadedSlot = 0;
        cache->count = 0;
        memset(cache->bins, 255, sizeof(cache->bins));
    } else {
        // A directory scan needs only the last complete row and the end marker.
        const long first = ftell(file);
        if (first >= 0 && fseek(file, -512, SEEK_END) == 0 && ftell(file) > first) {
            fgets(line, sizeof(line), file);
        } else if (fseek(file, first, SEEK_SET) != 0) {
            fclose(file);
            return false;
        }
    }
    while (fgets(line, sizeof(line), file)) {
        if (full) cache->logCrc = crc(line, strlen(line), cache->logCrc);
        if (!strcmp(line, "END\n")) {
            s.interrupted = recovery || fgetc(file) != EOF;
            break;
        }
        Finding row{};
        uint32_t count;
        if (!decode(line, row, count, hasPort)) break;
        if (full) {
            if (row.at != s.elapsed || count != s.findings + (row.sources ? 1 : 0)) break;
            if (row.sources) {
                if (cache->count >= MaxFindings) break;
                cache->recorded[cache->count] = (row.trail ? GridFile | ColorFile : 0) |
                    (row.photo ? PhotoFile : 0) | (row.audio ? AudioFile : 0);
                if (row.photo) row.photo = mediaSize(s.id, row.at, false) != 0;
                if (row.audio) row.audio = mediaSize(s.id, row.at, true) != 0;
                if (row.trail && loadedIndex < 0) {
                    row.trail = loadGrid(s.id, row.at, cache->trails[0]);
                    if (row.trail) {
                        motionValid[0] = loadMotion(s.id, row.at, 0);
                        loadedIndex = cache->count;
                    }
                }
                cache->indices[cache->count++] = row.at;
            }
            cache->rows[row.at] = row;
            if ((row.at & 1023u) == 1023u) vTaskDelay(1);
        }
        s.elapsed = row.at + 1;
        s.findings = count;
    }
    bool ok = !ferror(file);
    fclose(file);
    if (full) {
        cache->complete = ok && !s.interrupted;
        buildTimeline(s.elapsed);
    }
    return ok || (s.elapsed && s.interrupted);
}

bool scan(uint32_t &highest) {
    highest = 0;
    sessionTotal = 0;
    DIR *dir = opendir(Root);
    if (!dir) return errno == ENOENT;
    uint32_t ids[MaxSessions]{};
    int n = 0;
    errno = 0;
    while (dirent *entry = readdir(dir)) {
        const char *name = entry->d_name;
        if (strlen(name) != 8 || strspn(name, "0123456789") != 8) continue;
        uint32_t id = strtoul(name, nullptr, 10);
        if (!id) continue;
        highest = std::max(id, highest);
        int i = n;
        while (i && ids[i - 1] < id) {
            if (i < MaxSessions) ids[i] = ids[i - 1];
            --i;
        }
        if (i < MaxSessions) ids[i] = id;
        if (n < MaxSessions) ++n;
    }
    int error = errno;
    closedir(dir);
    if (error) return false;
    for (int i = 0; i < n; ++i) {
        Session s{};
        s.id = ids[i];
        if (readLog(s, false)) sessions[sessionTotal++] = s;
    }
    return true;
}

bool selectSession(uint32_t id) {
    for (int i = 0; i < sessionTotal; ++i) {
        if (sessions[i].id != id) continue;
        return reserve(cache) && readLog(sessions[i], true);
    }
    return false;
}

void setStart(Session &s) {
    hal_i2c_lock();
    tab5_rtc_time_t clock = *tab5_rtc_get_time();
    hal_i2c_unlock();
    if (clock.available) {
        snprintf(s.start, sizeof(s.start), "%04u-%02u-%02u %02u:%02u:%02u",
            clock.year, clock.month, clock.day, clock.hour, clock.minute, clock.second);
    }
}

FILE *newFile(Session &s) {
    char path[48], header[320], check[320];
    // Claim a new directory before opening any file. Never reuse a directory.
    if (!s.id || s.id > 99999999) return nullptr;
    snprintf(path, sizeof(path), "%s/%08u", Root, unsigned(s.id));
    if (mkdir(path, 0775) != 0) return nullptr;

    setStart(s);
    int n = snprintf(header, sizeof(header), "GT3,%u,%u,%s,%d,%d,%d,%d,%d", unsigned(s.id),
                     unsigned(s.duration), s.start[0] ? s.start : "-", limits.sound, limits.vibration,
                     limits.motion, limits.radio, limits.interval);
    if (!appendChecksum(header, sizeof(header), n)) return nullptr;
    size_t size = n + 10 + sizeof(Columns) - 1;
    if (size + sizeof(PortColumns) - 1 > sizeof(header)) return nullptr;
    memcpy(header + n + 10, Columns, sizeof(Columns) - 1);
    memcpy(header + size, PortColumns, sizeof(PortColumns) - 1);
    size += sizeof(PortColumns) - 1;
    logPath(s.id, path);
    FILE *file = fopen(path, "wb+");
    if (!file) return nullptr;
    // Confirm that the card can store and return the session header before sampling.
    if (!writeBytes(file, header, size) || !flush(file) || fseek(file, 0, SEEK_SET) ||
        fread(check, 1, size, file) != size || memcmp(header, check, size) ||
        fseek(file, 0, SEEK_END)) {
        fclose(file);
        return nullptr;
    }
    return file;
}

// Only the card worker owns the output file. The camera never waits for a card write.
struct MotionRecording {
    FILE *file = nullptr;
    uint32_t id, at, gridCrc, firstTick, triggerTick, nextTick, quietEnd;
    char path[48];

    void disable() {
        if (file) {
            fclose(file);
            file = nullptr;
            // Keep complete steps after a short write. Review ignores an incomplete final step.
            if (nextTick <= triggerTick || (nextTick - firstTick) % ClipPartSteps == 0) unlink(path);
        }
        Guard lock;
        state.motionFrames = false;
    }

    void close() {
        if (!file) return;
        const bool ok = finish(file, true);
        file = nullptr;
        if (!ok) disable();
    }

    void openPart() {
        close();
        const uint32_t step = nextTick - firstTick;
        const char *extension = clipExtension(step / ClipPartSteps);
        if (!extension || !status().motionFrames || freeSpace() < MotionReserve) {
            disable();
            return;
        }
        filePath(id, at, extension, path);
        file = fopen(path, "wb");
        const auto header = clipHeader(id, at, gridCrc, triggerTick - firstTick, step);
        if (!file || !writeBytes(file, &header, sizeof(header))) disable();
    }

    void begin(uint32_t session, uint32_t second, uint32_t sum, uint32_t trigger) {
        id = session;
        at = second;
        gridCrc = sum;
        triggerTick = trigger;
        nextTick = firstTick = trigger - std::min<uint32_t>(trigger, CurrentReplay.trigger);
        quietEnd = trigger + 2 * GridRate + 1;
        openPart();
    }

    void drain(uint32_t end, uint64_t *pinned = nullptr) {
        while (file && nextTick < end) {
            const uint32_t step = nextTick - firstTick;
            if (step && step % ClipPartSteps == 0) {
                openPart();
                if (!file) return;
            } else if (step && step % GridRate == 0) {
                if (!status().motionFrames || freeSpace() < MotionReserve) {
                    if (nextTick > triggerTick) close();
                    disable();
                    return;
                }
                if (step % (5 * GridRate) == 0 && !flush(file)) {
                    disable();
                    return;
                }
            }
            const unsigned pos = nextTick % MotionSlots;
            const bool held = pinned && step < 64 && (*pinned & (uint64_t(1) << step));
            ClipStep &sample = *recordingStep;
            memset(&sample, 0, offsetof(ClipStep, pixels));
            sample.step = step;
            {
                Guard lock;
                const Grid &grid = grids[nextTick % (Depth * GridRate)];
                if (grid.tick == nextTick) {
                    sample.grid = grid.frame;
                    sample.flags |= 2;
                }
                MotionSlot &slot = motionSlots[pos];
                if (held || (!slot.pinned && slot.tick == nextTick)) {
                    slot.pinned = true;
                    sample.flags |= 1;
                }
            }
            if (sample.flags & 1) {
                memcpy(sample.pixels, motionImage(pos).pixels, sizeof(sample.pixels));
                if (held) *pinned &= ~(uint64_t(1) << step);
                Guard lock;
                motionSlots[pos].pinned = false;
            } else {
                // Keep the time of a missed frame without copying an earlier image.
                memset(sample.pixels, 0, sizeof(sample.pixels));
            }
            sample.checksum = crc(&sample, offsetof(ClipStep, checksum));
            if (!writeBytes(file, &sample, sizeof(sample))) {
                disable();
                return;
            }
            if (sample.grid.level >= (limits.motion + 1) / 2)
                quietEnd = nextTick + 2 * GridRate + 1;
            if (++nextTick >= quietEnd) close();
        }
    }
};

bool saveGrid(uint32_t id, uint32_t second, Finding &row, MotionRecording *recording = nullptr) {
    const bool temporary = id == UINT32_MAX;
    const bool color = recording && status().motionFrames;
    Trail &trail = cache->trails[temporary ? cache->count : 0];
    memset(&trail, 0, sizeof(trail));
    // Color recording starts before the first crossing. A grid-only replay centers the largest change.
    uint32_t trigger = second * GridRate;
    const int threshold = color ? std::min(limits.motion, int(row.motion)) : int(row.motion);
    for (uint32_t i = 0; i < GridRate; ++i) {
        Guard lock;
        uint32_t tick = second * GridRate + i;
        const Grid &grid = grids[tick % (Depth * GridRate)];
        if (grid.tick == tick && grid.frame.level >= threshold) {
            trigger = tick;
            break;
        }
    }
    const uint32_t end = trigger + CurrentReplay.steps - CurrentReplay.trigger;
    uint32_t available = std::min(end, (second - row.at + Part) * GridRate);
    while (true) {
        {
            Guard lock;
            if (state.duration) available = std::min(available, state.duration * GridRate);
            if (state.phase != Phase::Running) {
                available = std::min(available, stopTick);
                break;
            }
            const uint64_t ms = elapsedMs();
            if (ms * GridRate >= uint64_t(available) * 1000 + GridTolerance ||
                (state.duration && ms / 1000 >= state.duration)) break;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    uint64_t pinned = 0;
    for (int i = 0; i < CurrentReplay.steps; ++i) {
        if (end + i < CurrentReplay.steps) continue;
        const uint32_t tick = end + i - CurrentReplay.steps;
        if (tick >= available) break;
        Guard lock;
        const uint64_t bit = uint64_t(1) << i;
        const Grid &grid = grids[tick % (Depth * GridRate)];
        if (grid.tick == tick) {
            trail.steps[i] = grid.frame;
            trail.valid |= bit;
        }
        // Pin the initial images before the grid write. Exposure resets can leave a real image without a grid.
        MotionSlot &slot = motionSlots[tick % MotionSlots];
        if (color && !slot.pinned && slot.tick == tick) {
            slot.pinned = true;
            pinned |= bit;
        }
    }
    if (temporary) {
        row.trail = trail.valid != 0;
        return true;
    }
    char path[48];
    gridPath(id, row.at, path);
    FILE *file = trail.valid ? fopen(path, "wb") : nullptr;
    const uint32_t sum = crc(&trail, sizeof(trail));
    row.trail = file && finish(file, writeBytes(file, &trail, sizeof(trail)) && writeBytes(file, &sum, sizeof(sum)));
    if (color) {
        if (row.trail && pinned) {
            recording->begin(id, row.at, sum, trigger);
            recording->drain(available, &pinned);
        } else {
            recording->disable();
        }
        Guard lock;
        for (int i = 0; i < CurrentReplay.steps; ++i)
            if (pinned & (uint64_t(1) << i)) motionSlots[(end + i - CurrentReplay.steps) % MotionSlots].pinned = false;
    }
    return !trail.valid || row.trail;
}

void put32(uint8_t *out, uint32_t value) {
    memcpy(out, &value, 4);
}

void photoHeader(uint8_t (&header)[54]) {
    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    put32(header + 2, 54 + Width * Height * 3);
    put32(header + 10, 54);
    put32(header + 14, 40);
    put32(header + 18, Width);
    put32(header + 22, Height);
    header[26] = 1;
    header[28] = 24;
    put32(header + 34, Width * Height * 3);
}

void audioHeader(uint8_t (&header)[44], uint32_t samples) {
    memset(header, 0, sizeof(header));
    memcpy(header, "RIFF", 4);
    put32(header + 4, samples * 2 + 36);
    memcpy(header + 8, "WAVEfmt ", 8);
    put32(header + 16, 16);
    header[20] = header[22] = 1;
    put32(header + 24, Rate);
    put32(header + 28, Rate * 2);
    header[32] = 2;
    header[34] = 16;
    memcpy(header + 36, "data", 4);
    put32(header + 40, samples * 2);
}

bool savePhoto(uint32_t id, uint32_t second, Finding &row) {
    if (xSemaphoreTake(photoLock, pdMS_TO_TICKS(100)) != pdTRUE) return true;
    Photo &p = photos[photoSlots[second % 3]];
    const bool ready = p.at == second;
    if (ready) std::swap(photoSlots[second % 3], photoSlots[3]);
    xSemaphoreGive(photoLock);
    if (!ready) return true;
    char path[48];
    mediaPath(id, row.at, false, path);
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    uint8_t header[54];
    photoHeader(header);
    bool ok = writeBytes(file, header, sizeof(header));
    const CameraSource source{p.raw ? p.bayer : nullptr, p.view, p.colors};
    uint8_t line[Width * 3];
    for (int y = Height - 1; y >= 0 && ok; --y) {
        for (int x = 0; x < Width; ++x) {
            const uint16_t pixel = p.raw ? source.pixel(x, y) : p.pixels[y * Width + x];
            line[x * 3] = (pixel & 31) * 255 / 31;
            line[x * 3 + 1] = ((pixel >> 5) & 63) * 255 / 63;
            line[x * 3 + 2] = (pixel >> 11) * 255 / 31;
        }
        ok = writeBytes(file, line, sizeof(line));
    }
    row.photo = finish(file, ok);
    return row.photo;
}

bool saveAudio(uint32_t id, uint32_t second, Finding &row) {
    uint32_t samples = 0;
    int16_t *clip = pcm + Depth * AudioSlot + ClipSamples;
    for (uint32_t back = 0; back <= second && back <= 5 && samples < ClipSamples; ++back) {
        uint32_t pos = (second - back) % Depth;
        uint32_t left;
        {
            Guard lock;
            const Interval &slot = pending[pos];
            if (slot.row.at != second - back || !slot.samples) break;
            left = slot.samples;
        }
        // Work backward from the event. Never join samples across a missing second.
        while (left && samples < ClipSamples) {
            Guard lock;
            if (pending[pos].row.at != second - back) return true;
            uint32_t n = std::min<uint32_t>(256, std::min(left, ClipSamples - samples));
            left -= n;
            clip -= n;
            memcpy(clip, pcm + pos * AudioSlot + left, n * sizeof(int16_t));
            samples += n;
        }
    }
    if (!samples) return true;
    char path[48];
    mediaPath(id, row.at, true, path);
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    uint8_t header[44];
    audioHeader(header, samples);
    row.audio = finish(file, writeBytes(file, header, sizeof(header)) &&
                             writeBytes(file, clip, samples * sizeof(int16_t)));
    return row.audio;
}

bool saveMedia(const Session &s, uint32_t second, Finding &row, int &lastFolder, MotionRecording &recording) {
    const bool grid = row.sources & Motion;
    const bool clip = wantAudio && (row.available & Sound);
    const bool photo = wantPhotos && (row.available & Motion);
    if (!grid && !clip && !photo) return true;
    if (freeSpace() < MediaReserve) {
        Guard lock;
        state.mediaFull = true;
        state.motionFrames = false;
        return true;
    }
    const int folder = row.at / 600;
    if (lastFolder != folder) {
        char path[32];
        mediaFolder(s.id, row.at, path);
        if (mkdir(path, 0775) && errno != EEXIST) return false;
        lastFolder = folder;
    }
    // Copy the photo before the replay waits for the two seconds after the trigger.
    if (photo && !savePhoto(s.id, second, row)) return false;
    if (clip && !saveAudio(s.id, second, row)) return false;
    if (grid && !saveGrid(s.id, second, row, &recording)) return false;
    return true;
}

void endSampling(uint32_t target) {
    if (state.phase != Phase::Stopping)
        stopTick = std::min<uint64_t>(uint64_t(target) * GridRate, (elapsedMs() * GridRate + 999) / 1000);
    state.phase = Phase::Stopping;
    state.elapsed = stopAt = target;
}

const char *record(uint32_t highest) {
    if (!reserve(cache) || !reserve(grids, Depth * GridRate) ||
        (wantPhotos && (!photoLock || !reserve(photos, 4))) ||
        (wantAudio && !reserve(pcm, Depth * AudioSlot + ClipSamples))) return "Capture needs more memory.";
    const bool temporary = status().temporary;
    legacyId.store(0);
    if (temporary) {
        cache->count = 0;
        memset(cache->bins, 255, sizeof(cache->bins));
    }
    if (!temporary && mkdir(Root, 0775) && errno != EEXIST) return "Check the microSD card.";
    if (status().motionFrames && (freeSpace() < MotionReserve ||
        !reserve(motionImages[0], CurrentReplay.steps) || !reserve(motionImages[1], CurrentReplay.steps) ||
        !reserve(recordingStep))) {
        Guard lock;
        state.motionFrames = false;
    }
    memset(grids, 0xFF, sizeof(Grid) * Depth * GridRate);
    if (wantPhotos) {
        xSemaphoreTake(photoLock, portMAX_DELAY);
        for (int i = 0; i < 4; ++i) photos[i].at = UINT32_MAX;
        xSemaphoreGive(photoLock);
    }
    uint32_t second = 0;
    uint32_t nextEvent = 0;
    bool continuing = false;
    MotionRecording recording{};
    PortLevels levels{};
    const uint32_t duration = status().duration;
    for (;;) {
        Session part{};
        part.id = ++highest;
        part.duration = duration ? std::min(Part, duration - second) : 0;
        FILE *file = nullptr;
        if (temporary) {
            part.id = UINT32_MAX;
            setStart(part);
        } else {
            if (freeSpace() < LogReserve) return "Capture needs 8 MiB of free card space.";
            file = newFile(part);
            if (!file) return "The microSD card failed the write test.";
        }
        {
            Guard lock;
            state.id = part.id;
            state.mediaFull = false;
            if (!second) {
                firstPending = 0;
                overflow = false;
                memset(pending, 0, sizeof(pending));
                for (auto &slot : motionSlots) slot.tick = UINT32_MAX;
                clearSensors();
                ++generation;
                startUs = esp_timer_get_time();
                if (state.phase == Phase::Starting) state.phase = Phase::Running;
            }
        }
        if (!second) tab5_wireless_trigger_full_scan();
        int lastFolder = -1;
        bool done = false;
        const char *error = nullptr;
        while (part.elapsed < Part) {
            Finding row{};
            float spotHighC = 0;
            uint32_t target, completeTicks;
            {
                Guard lock;
                const uint64_t ms = elapsedMs();
                target = ms / 1000;
                completeTicks = ms * GridRate > GridTolerance ? (ms * GridRate - GridTolerance) / 1000 : 0;
                if (duration && target >= duration && state.phase == Phase::Running) endSampling(duration);
                if (state.phase == Phase::Stopping) {
                    target = stopAt;
                    completeTicks = stopTick;
                }
                done = state.phase == Phase::Stopping && second >= target;
                if (overflow || target - second > Depth) error = "The microSD card is too slow.";
                if (second < target && !error) {
                    const Interval &sample = pending[second % Depth];
                    if (sample.row.at == second) {
                        row = sample.row;
                        spotHighC = sample.spotHighC;
                    }
                    firstPending = second + 1;
                }
            }
            if (done || error) break;
            // Drain only complete samples. Leave the current camera step open for a stronger change.
            if (recording.file) recording.drain(std::min(completeTicks, (second + 1) * GridRate));
            if (second == target) {
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            row.at = part.elapsed;
            levels.check(row, spotHighC);
            row.peak = score(row);
            if (recording.file) row.sources &= ~Motion;
            if (second < nextEvent || second < 3) row.sources = 0;
            if (continuing && row.motion >= (limits.motion + 1) / 2) row.sources |= Motion;
            if (row.sources || part.elapsed >= 1) continuing = false;
            if (row.sources) {
                nextEvent = second + limits.interval;
                if (temporary) {
                    // The trigger interval limits a 60-second test to eight findings.
                    if (row.sources & Motion) saveGrid(part.id, second, row);
                    cache->indices[cache->count++] = row.at;
                } else if (!status().mediaFull && !saveMedia(part, second, row, lastFolder, recording)) {
                    error = "The media write failed.";
                }
                ++part.findings;
            }
            if (temporary) cache->rows[row.at] = row;
            if (error || (file && !writeRow(file, row, part.findings))) {
                if (!error) error = "The log write failed.";
                break;
            }
            ++second;
            ++part.elapsed;
            if (row.sources || second % 5 == 0) {
                if (file && !flush(file)) {
                    error = "The microSD card did not save the log.";
                    break;
                }
                Guard lock;
                if (file) state.saved = second;
                if (row.sources) ++state.findings;
            }
        }
        if (recording.file) {
            if (!error && part.elapsed == Part) recording.drain(second * GridRate);
            continuing = recording.file != nullptr;
            recording.close();
        }
        if (error) {
            if (file) fclose(file);
            return error;
        }
        if (temporary) {
            buildTimeline(part.elapsed);
            sessions[0] = part;
            sessionTotal = 1;
            Guard lock;
            endSampling(second);
            return nullptr;
        }
        if (!finish(file, writeBytes(file, "END\n", 4))) return "The log did not close correctly.";
        {
            Guard lock;
            state.saved = second;
            done = (duration && second >= duration) ||
                   (state.phase == Phase::Stopping && second >= stopAt);
            if (done) {
                endSampling(second);
                state.loading = true;
            }
        }
        if (done) break;
    }
    uint32_t newest;
    if (!scan(newest) || !selectSession(highest)) return "The log was saved. Review could not open the log.";
    return nullptr;
}

// Keep the displayed slot intact until the next grid passes its checksum.
void readReplay(int index) {
    uint32_t id, at;
    unsigned slot;
    {
        Guard lock;
        if (!state.selected || busy.load() || state.loading || index < 0 || index >= cache->count) {
            loadingIndex = -1;
            return;
        }
        id = state.selected;
        at = cache->indices[index];
        slot = loadedSlot ^ 1;
    }
    const bool ok = loadGrid(id, at, cache->trails[slot]);
    const uint64_t valid = ok ? loadMotion(id, at, slot) : 0;
    Guard lock;
    loadingIndex = -1;
    if (state.selected != id || busy.load() || state.loading) return;
    if (ok) {
        motionValid[slot] = valid;
        loadedSlot = slot;
        loadedIndex = index;
    } else {
        cache->rows[at].trail = false;
    }
}

bool reviewReady() {
    return state.selected && !state.loading && !busy.load();
}

ClipPage &pageFor(uint32_t step) {
    return pages[step / PageSteps % 3];
}

bool hasPage(const ClipInfo &clip, uint32_t step) {
    const auto &page = pageFor(step);
    return page.generation == clip.generation && page.first == step - step % PageSteps;
}

// Only the card worker owns this handle. Sequential reads avoid long FAT chain seeks.
struct ClipReader {
    FILE *file = nullptr;
    uint32_t next = 0, generation = 0;

    void close() {
        if (file) fclose(file);
        file = nullptr;
    }

    void read(const ClipInfo &clip, uint32_t first, ClipStep *data) {
        const unsigned count = std::min(PageSteps, clip.steps - first);
        if (file && (generation != clip.generation || next != first)) close();
        if (!file) {
            char path[48];
            filePath(clip.id, clip.at, clipExtension(first / ClipPartSteps), path);
            file = fopen(path, "rb");
            const long offset = sizeof(ClipHeader) + (first % ClipPartSteps) * sizeof(ClipStep);
            if (file && fseek(file, offset, SEEK_SET)) close();
            generation = clip.generation;
        }
        const size_t got = file ? fread(data, sizeof(ClipStep), count, file) : 0;
        next = first + count;
        if (got != count || next == clip.steps || next % ClipPartSteps == 0) close();
        for (unsigned i = 0; i < count; ++i) {
            ClipStep &sample = data[i];
            if (i >= got || sample.step != first + i || sample.flags > 3 ||
                sample.grid.level > 100 || sample.grid.light > 100 ||
                sample.checksum != crc(&sample, offsetof(ClipStep, checksum))) sample.flags = 0;
        }
    }

    void load(const Request &job) {
        ClipInfo clip;
        auto &page = pageFor(job.at);
        {
            Guard lock;
            clip = clips[loadedSlot];
            if (!reviewReady() || state.temporary || loadedIndex != int(job.id) ||
                clip.generation != job.token || job.at >= clip.steps || page.pinned) {
                pageQueued = false;
                return;
            }
            page.generation = 0;
        }
        if (reserve(page.data, PageSteps)) read(clip, job.at, page.data);
        Guard lock;
        page.first = job.at;
        page.generation = clip.generation;
        pageQueued = false;
    }
};

bool mediaCurrent(const MediaRequest &job) {
    const auto *card = tab5_storage_get_state();
    if (!card || !card->sd_mounted) return false;
    Guard lock;
    return job.sequence == mediaRequest.sequence && reviewReady() && state.selected == job.id;
}

// Accept only the exact headers that Capture writes. The file size determines the sample count.
template<size_t N> bool checkHeader(FILE *file, const uint8_t (&expected)[N]) {
    uint8_t header[N];
    return fread(header, 1, N, file) == N && !memcmp(header, expected, N);
}

bool readPhoto(FILE *file, const MediaRequest &job, Media &out) {
    uint8_t header[54];
    photoHeader(header);
    if (!checkHeader(file, header)) return false;
    uint16_t *pixels = nullptr;
    if (!reserve(pixels, Width * Height)) return false;
    out.pixels.reset(pixels);
    // BMP files store the bottom row first. Each pixel uses blue, green, and red bytes.
    uint8_t line[Width * 3];
    for (int y = Height - 1; y >= 0; --y) {
        if (!mediaCurrent(job) || fread(line, 1, sizeof(line), file) != sizeof(line)) return false;
        for (int x = 0; x < Width; ++x) {
            const uint8_t *p = line + x * 3;
            pixels[y * Width + x] = ((p[2] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[0] >> 3);
        }
    }
    return true;
}

bool readAudio(FILE *file, const MediaRequest &job, uint32_t samples, Media &out) {
    uint8_t header[44];
    audioHeader(header, samples);
    if (!checkHeader(file, header)) return false;
    int16_t *data = nullptr;
    if (!reserve(data, samples)) return false;
    out.samples.reset(data);
    while (out.count < samples) {
        const uint32_t n = std::min<uint32_t>(4096, samples - out.count);
        if (!mediaCurrent(job) || fread(data + out.count, sizeof(*data), n, file) != n) return false;
        out.count += n;
    }
    return true;
}

bool loadMedia(const MediaRequest &job, Media &out) {
    if (!mediaCurrent(job)) return false;
    const uint32_t size = mediaSize(job.id, job.at, job.audio);
    if (!size) return false;
    char path[48];
    mediaPath(job.id, job.at, job.audio, path);
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    const bool ok = job.audio ? readAudio(file, job, (size - 44) / 2, out) : readPhoto(file, job, out);
    const bool complete = ok && fgetc(file) == EOF && !ferror(file);
    return fclose(file) == 0 && complete && mediaCurrent(job);
}

void readMedia() {
    MediaRequest job;
    {
        Guard lock;
        mediaQueued = false;
        if (mediaState != ReplayState::Loading) return;
        job = mediaRequest;
    }
    Media result;
    const bool ok = loadMedia(job, result);
    Guard lock;
    if (mediaRequest.sequence != job.sequence) return;
    if (ok && reviewReady() && state.selected == job.id) {
        loadedMedia = std::move(result);
        mediaState = ReplayState::Ready;
    } else {
        mediaState = ReplayState::Missing;
    }
}

struct DeletePlan {
    DeletePreview preview;
    uint32_t checksum;
    uint64_t folders;
};

constexpr const char *Extensions[] = {"GRD", "RGB", "BMP", "WAV"};
constexpr unsigned FileSlots = 3 + ClipParts;
static_assert(FileSlots <= 16);

const char *managedExtension(unsigned slot) {
    return slot < 4 ? Extensions[slot] : clipExtension(slot - 3);
}

struct ClipFiles {
    uint32_t gridCrc;
    uint16_t trigger;
    bool full;
};

bool mounted() {
    const auto *card = tab5_storage_get_state();
    return card && card->sd_mounted;
}

// FAT has no symbolic links. Reject links on file systems that support them.
int fileInfo(const char *path, struct stat &info) {
    // Some FAT drivers leave the device and inode fields unchanged.
    memset(&info, 0, sizeof(info));
#ifdef ESP_PLATFORM
    return stat(path, &info);
#else
    return lstat(path, &info);
#endif
}

bool absent(const char *path) {
    struct stat info;
    return fileInfo(path, info) != 0 && errno == ENOENT;
}

bool sameLog(const char *path, uint32_t expected) {
    struct stat info;
    if (!mounted() || fileInfo(path, info) || !S_ISREG(info.st_mode) ||
        info.st_size <= 0 || info.st_size > 256 + Part * 192) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    uint8_t block[1024];
    uint32_t sum = 0;
    size_t bytes = 0;
    while (size_t n = fread(block, 1, sizeof(block), file)) {
        sum = crc(block, n, sum);
        bytes += n;
        if (bytes % (128 * 1024) == 0) vTaskDelay(1);
    }
    const bool ok = feof(file) && !ferror(file) && bytes == size_t(info.st_size) && sum == expected;
    return fclose(file) == 0 && ok;
}

bool countEntries(const char *folder, uint32_t &count) {
    DIR *dir = opendir(folder);
    if (!dir) return false;
    errno = 0;
    while (dirent *entry = readdir(dir)) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) ++count;
    }
    const int error = errno;
    return closedir(dir) == 0 && !error;
}

bool knownMedia(const char *path, uint32_t id, uint32_t at, unsigned slot, size_t size,
                bool hasGrid, ClipFiles &clip, uint32_t &sum) {
    const unsigned bit = slot < 4 ? (1u << slot) : unsigned(ColorFile);
    if (bit == GridFile) {
        // Only a memory test uses the third trail for display.
        Trail &grid = cache->trails[2];
        if (!loadGrid(id, at, grid)) return false;
        const size_t bytes = legacyId.load() == id ? sizeof(Frame) * OldReplay.steps : sizeof(grid);
        sum = crc(&grid, bytes, sum);
        return true;
    }
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = false;
    if (bit == ColorFile) {
        MotionHeader header{};
        const bool read = fread(&header, 1, sizeof(header), file) == sizeof(header);
        if (read && !memcmp(header.format, "GTC2", 4)) {
            const unsigned part = slot < 4 ? 0 : slot - 3;
            const Trail &grid = cache->trails[2];
            ClipHeader h{};
            ok = size >= sizeof(h) + sizeof(ClipStep) && size <= sizeof(h) + ClipPartSteps * sizeof(ClipStep) &&
                 !fseek(file, 0, SEEK_SET) &&
                 fread(&h, 1, sizeof(h), file) == sizeof(h) && validClipHeader(h, id, at, part * ClipPartSteps) &&
                 (!hasGrid || h.gridCrc == crc(&grid, sizeof(grid))) &&
                 (!part || (clip.full && clip.trigger == h.trigger && clip.gridCrc == h.gridCrc));
            clip = {h.gridCrc, h.trigger, size == sizeof(h) + ClipPartSteps * sizeof(ClipStep)};
            sum = crc(&h, sizeof(h), sum);
        } else if (slot < 4 && read && header.valid && !(header.valid >> CurrentReplay.steps)) {
            const Trail &grid = cache->trails[2];
            const uint32_t gridCrc = hasGrid ? crc(&grid, sizeof(grid)) : header.gridCrc;
            const auto expected = motionHeader(id, at, gridCrc, header.valid);
            ok = (!hasGrid || !(header.valid & ~grid.valid)) && !memcmp(&header, &expected, sizeof(header)) &&
                 size == sizeof(header) + __builtin_popcountll(header.valid) * sizeof(MotionImage) + 4;
            sum = crc(&header, sizeof(header), sum);
        }
    } else if (bit == PhotoFile && size == 54 + Width * Height * 3) {
        uint8_t header[54];
        photoHeader(header);
        ok = checkHeader(file, header);
    } else if (bit == AudioFile && size > 44 && size <= 44 + 2 * ClipSamples && !(size % 2)) {
        uint8_t header[44];
        audioHeader(header, (size - 44) / 2);
        ok = checkHeader(file, header);
    }
    uint32_t tail;
    ok = ok && !fseek(file, -4, SEEK_END) && fread(&tail, 1, sizeof(tail), file) == sizeof(tail);
    if (ok) sum = crc(&tail, sizeof(tail), sum);
    return fclose(file) == 0 && ok;
}

void sessionPath(uint32_t id, const char *name, char path[48]) {
    snprintf(path, 48, "%s/%08u%s%s", Root, unsigned(id), *name ? "/" : "", name);
}

bool inspectDelete(uint32_t id, uint32_t at, DeletePlan &plan, bool staged = false) {
    const bool whole = at == WholeSession;
    const bool old = legacyId.load() == id;
    char path[48];
    struct stat info;
    if (!cache->complete || fileInfo(Root, info) || !S_ISDIR(info.st_mode)) return false;
    sessionPath(id, "", path);
    if (fileInfo(path, info) || !S_ISDIR(info.st_mode)) return false;
    uint32_t entries = 0, folders = 0;
    if (whole && !countEntries(path, entries)) return false;
    logPath(id, path);
    if (!sameLog(path, cache->logCrc) || fileInfo(path, info)) return false;
    plan.preview = {id, at, whole ? 1u : 0u, 0};
    plan.checksum = crc(&info.st_ino, sizeof(info.st_ino), cache->logCrc);
    plan.checksum = crc(&info.st_dev, sizeof(info.st_dev), plan.checksum);
    plan.checksum = crc(&info.st_mtime, sizeof(info.st_mtime), plan.checksum);
    if (!whole) {
        sessionPath(id, "LOG.TMP", path);
        if (!staged && !absent(path)) return false;
        sessionPath(id, "LOG.BAK", path);
        if (!absent(path)) return false;
    }
    if (!old) {
        for (uint32_t i = 0; i * 600 < cache->length; ++i) {
            if (!whole && i != at / 600) continue;
            mediaFolder(id, i * 600, path);
            if (fileInfo(path, info)) {
                if (errno == ENOENT) continue;
                return false;
            }
            if (!S_ISDIR(info.st_mode) || (whole && !countEntries(path, entries))) return false;
            plan.folders |= uint64_t(1) << i;
            ++folders;
        }
    }
    // Generate each path from a verified log row. Never use a directory entry as a deletion path.
    for (int i = 0; i < cache->count; ++i) {
        const uint32_t second = cache->indices[i];
        if (!whole && second != at) continue;
        ++plan.preview.findings;
        cache->remove[i] = 0;
        if (!old && !(plan.folders & (uint64_t(1) << (second / 600)))) continue;
        ClipFiles clip{};
        for (unsigned k = 0; k < FileSlots; ++k) {
            if (k >= 4 && !clip.full) break;
            const unsigned bit = 1u << k;
            if (k < 4 && (!(bit & cache->recorded[i]) || (old && bit == ColorFile))) continue;
            filePath(id, second, managedExtension(k), path);
            if (fileInfo(path, info)) {
                if (errno == ENOENT && k >= 4) break;
                if (errno == ENOENT) continue;
                return false;
            }
            if (!S_ISREG(info.st_mode) || info.st_size < 0 ||
                !knownMedia(path, id, second, k, info.st_size, cache->remove[i] & GridFile, clip,
                            plan.checksum)) return false;
            cache->remove[i] |= bit;
            ++plan.preview.files;
            plan.checksum = crc(path, strlen(path), plan.checksum);
            plan.checksum = crc(&info.st_size, sizeof(info.st_size), plan.checksum);
            plan.checksum = crc(&info.st_mtime, sizeof(info.st_mtime), plan.checksum);
            plan.checksum = crc(&info.st_ino, sizeof(info.st_ino), plan.checksum);
        }
        if ((i & 31) == 31) vTaskDelay(1);
    }
    plan.checksum = crc(&plan.folders, sizeof(plan.folders), plan.checksum);
    // A count mismatch indicates a file or directory outside the log.
    return mounted() && (whole ? entries == folders + plan.preview.files : plan.preview.findings == 1);
}

bool copyLog(FILE *from, FILE *to, uint32_t at, uint32_t &sum) {
    char line[256];
    bool hasPort = false;
    for (int i = 0; i < 2; ++i) {
        if (!fgets(line, sizeof(line), from) || !writeBytes(to, line, strlen(line))) return false;
        if (!i) hasPort = !strncmp(line, "GT3,", 4);
        sum = crc(line, strlen(line), sum);
    }
    uint32_t findings = 0;
    for (uint32_t i = 0; i < cache->length; ++i) {
        Finding row{};
        uint32_t count;
        if (!fgets(line, sizeof(line), from) || !decode(line, row, count, hasPort) || row.at != i) return false;
        if (i == at) {
            if (!row.sources) return false;
            row.sources = 0;
            row.trail = row.photo = row.audio = false;
        }
        if (row.sources) ++findings;
        if (count != findings + (i >= at) || !writeRow(to, row, findings, hasPort, &sum)) return false;
        if ((i & 1023) == 1023) vTaskDelay(1);
    }
    sum = crc("END\n", 4, sum);
    return fgets(line, sizeof(line), from) && !strcmp(line, "END\n") &&
           fgetc(from) == EOF && !ferror(from) && writeBytes(to, "END\n", 4);
}

bool stageLog(const char *path, const char *temp, uint32_t at, uint32_t &sum) {
    FILE *from = fopen(path, "rb");
    if (!from) return false;
    const int fd = ::open(temp, O_WRONLY | O_CREAT | O_EXCL, 0644);
    FILE *to = fd < 0 ? nullptr : fdopen(fd, "wb");
    bool ok = to && finish(to, copyLog(from, to, at, sum));
    if (fd >= 0 && !to) close(fd);
    ok = fclose(from) == 0 && ok && sameLog(temp, sum);
    if (!ok && fd >= 0 && mounted()) unlink(temp);
    return ok;
}

bool removeMedia(const DeletePlan &plan) {
    const auto &preview = plan.preview;
    const bool whole = preview.at == WholeSession;
    char path[48];
    for (int i = 0; i < cache->count; ++i) {
        const uint32_t at = cache->indices[i];
        if (!whole && at != preview.at) continue;
        // Remove continuations first. A retry can still verify the remaining parts.
        for (unsigned k = FileSlots; k-- > 0;) {
            if (!(cache->remove[i] & (1u << k))) continue;
            filePath(preview.id, at, managedExtension(k), path);
            if (!mounted() || unlink(path)) return false;
        }
        if ((i & 31) == 31) vTaskDelay(1);
    }
    if (whole) {
        for (uint32_t i = 0; i < Part / 600; ++i) {
            if (!(plan.folders & (uint64_t(1) << i))) continue;
            mediaFolder(preview.id, i * 600, path);
            if (!mounted() || rmdir(path)) return false;
        }
    }
    return true;
}

bool eraseSelection(const DeletePlan &plan) {
    const auto &preview = plan.preview;
    char log[48], temp[48], backup[48];
    logPath(preview.id, log);
    if (preview.at == WholeSession) {
        sessionPath(preview.id, "", temp);
        return removeMedia(plan) && sameLog(log, cache->logCrc) && !unlink(log) && !rmdir(temp);
    }
    sessionPath(preview.id, "LOG.TMP", temp);
    sessionPath(preview.id, "LOG.BAK", backup);
    uint32_t sum = 0;
    if (!stageLog(log, temp, preview.at, sum)) return false;
    // The card can change during a long rewrite. Verify the selected files again before either rename.
    DeletePlan current{};
    if (!inspectDelete(preview.id, preview.at, current, true) || current.checksum != plan.checksum ||
        !sameLog(temp, sum) || rename(log, backup)) {
        if (sameLog(temp, sum)) unlink(temp);
        return false;
    }
    if (rename(temp, log)) {
        if (mounted() && absent(log) && !rename(backup, log) && sameLog(temp, sum)) unlink(temp);
        return false;
    }
    // A failed log installation must leave all original media in place.
    if (!sameLog(log, sum) || !removeMedia(plan)) {
        if (mounted() && absent(temp) && !rename(log, temp) && !rename(backup, log) && sameLog(temp, sum))
            unlink(temp);
        return false;
    }
    return sameLog(backup, cache->logCrc) && !unlink(backup);
}

void processDelete(const Request &request) {
    const bool preview = request.command == Command::Preview;
    const bool whole = request.at == WholeSession;
    DeletePlan plan{};
    const char *error = nullptr;
    if (!mounted() || !inspectDelete(request.id, request.at, plan)) {
        error = "Cannot verify the session. Check the card and files.";
    } else if (!preview) {
        if (plan.checksum != request.token) error = "The files changed. Check the session again.";
        else if (!eraseSelection(plan)) error = "Deletion stopped. Check the card and refresh Review.";
        else if (whole) {
            uint32_t highest;
            if (!scan(highest)) error = "Review could not refresh the session list.";
        } else if (!selectSession(request.id)) error = "Review could not read the updated log.";
    }
    Guard lock;
    state.loading = false;
    if (preview) {
        if (request.token != deleteSequence) return;
        if (!error) {
            prepared = plan.preview;
            preparedCrc = plan.checksum;
        }
    } else if (whole || error) {
        state.selected = 0;
        if (error) sessionTotal = 0;
    } else if (request.id == state.id && state.findings) {
        --state.findings;
    }
    if (error) snprintf(state.error, sizeof(state.error), "%s", error);
}

void worker(void *) {
    Request request;
    static ClipReader reader;
    while (true) {
        if (xQueueReceive(requests, &request, portMAX_DELAY) != pdTRUE) continue;
        if (request.command == Command::Page) {
            reader.load(request);
            continue;
        }
        reader.close();
        if (request.command == Command::Replay) {
            readReplay(request.id);
            continue;
        }
        if (request.command == Command::Media) {
            readMedia();
            continue;
        }
        if (request.command == Command::Preview || request.command == Command::Delete) {
            processDelete(request);
            continue;
        }
        const char *error = nullptr;
        uint32_t highest;
        if (request.command == Command::Start && status().temporary) {
            error = record(0);
        } else if (!tab5_storage_get_state()->sd_mounted && !tab5_storage_remount_sd()) {
            error = "Check the microSD card.";
        } else if (request.command == Command::Open) {
            if (!selectSession(request.id)) error = "Review could not read the log.";
        } else if (!scan(highest)) {
            error = "Check the microSD card.";
        } else if (request.command == Command::Start) {
            error = record(highest);
        }
        Guard lock;
        state.loading = false;
        if (request.command == Command::Start) {
            state.phase = error ? Phase::Error : Phase::Done;
            if (!error) state.selected = state.id;
            busy.store(false);
        } else if (request.command == Command::Open && !error) {
            state.selected = request.id;
        }
        if (error) {
            if (request.command == Command::List) sessionTotal = 0;
            strncpy(state.error, error, sizeof(state.error) - 1);
        }
    }
}

bool send(Request request) {
    if (requests && xQueueSend(requests, &request, 0) == pdTRUE) return true;
    Guard lock;
    state.loading = false;
    state.phase = Phase::Error;
    busy.store(false);
    strcpy(state.error, "The card task is unavailable.");
    return false;
}

} // namespace

void init() {
    if (requests) return;
    Preferences prefs;
    if (prefs.begin("ghosttrap", true)) {
        const uint8_t bits = prefs.getUChar(OptionsKey, optionBits({}));
        if (!(bits & ~(MotionBit | PhotoBit | SoundBit))) {
            Guard lock;
            savedOptions = {bool(bits & MotionBit), bool(bits & PhotoBit), bool(bits & SoundBit)};
        }
        Thresholds saved;
        if (prefs.getBytes("limits1", &saved, sizeof(saved)) == sizeof(saved) && validLimits(saved)) {
            Guard lock;
            limits = saved;
        }
        prefs.end();
    }
    // Reserve one slot each for replay, page, media, and session commands.
    requests = xQueueCreate(4, sizeof(Request));
    photoLock = xSemaphoreCreateMutex();
    if (requests && xTaskCreatePinnedToCore(worker, "tab5_card", 10240, nullptr, 1, nullptr, 0) != pdPASS) {
        vQueueDelete(requests);
        requests = nullptr;
    }
    refresh();
}

static bool begin(uint32_t seconds, bool photosEnabled, bool audioEnabled, bool motionFrames, bool temporary) {
    {
        Guard lock;
        if (state.loading || busy.load()) return false;
        busy.store(true);
        state = {};
        state.phase = Phase::Starting;
        state.duration = seconds;
        state.temporary = temporary;
        state.motionFrames = motionFrames;
        wantPhotos = photosEnabled;
        wantAudio = audioEnabled;
        stopAt = stopTick = 0;
    }
    cancelMedia();
    cancelDelete();
    return send({Command::Start, 0});
}

bool start(uint32_t seconds, bool photosEnabled, bool audioEnabled, bool motionFrames) {
    return begin(seconds, photosEnabled, audioEnabled, motionFrames, false);
}

bool testSensors() {
    return begin(60, false, false, false, true);
}

void stop() {
    Guard lock;
    if (state.phase == Phase::Starting) endSampling(0);
    else if (state.phase == Phase::Running) {
        uint32_t end = (elapsedMs() + 999) / 1000;
        if (state.duration) end = std::min(end, state.duration);
        endSampling(end);
    }
}

void refresh() {
    {
        Guard lock;
        if (busy.load() || state.loading) return;
        if (state.temporary) state = {};
        state.selected = 0;
        state.loading = true;
        state.error[0] = 0;
    }
    cancelMedia();
    cancelDelete();
    send({Command::List, 0});
}

bool open(uint32_t id) {
    {
        Guard lock;
        if (!id || busy.load() || state.loading) return false;
        state.selected = 0;
        state.loading = true;
        state.error[0] = 0;
    }
    cancelMedia();
    cancelDelete();
    return send({Command::Open, id});
}

int sessionCount() {
    Guard lock;
    return state.loading || busy.load() ? 0 : sessionTotal;
}

bool session(int index, Session &out) {
    Guard lock;
    if (state.loading || busy.load() || index < 0 || index >= sessionTotal) return false;
    out = sessions[index];
    return true;
}

int findingCount() {
    Guard lock;
    return reviewReady() ? cache->count : 0;
}

bool finding(int index, Finding &out) {
    Guard lock;
    if (!reviewReady() || index < 0 || index >= cache->count) return false;
    out = cache->rows[cache->indices[index]];
    return true;
}

bool reading(uint32_t at, Finding &out) {
    Guard lock;
    if (!reviewReady() || at >= cache->length) return false;
    out = cache->rows[at];
    return out.available != 0;
}

bool timeline(uint8_t out[320]) {
    Guard lock;
    if (!reviewReady()) return false;
    memcpy(out, cache->bins, sizeof(cache->bins));
    return true;
}

bool previewDelete(uint32_t id, uint32_t at) {
    uint32_t token;
    {
        Guard lock;
        if (!reviewReady() || state.temporary || state.selected != id ||
            (at != WholeSession && (at >= cache->length || !cache->rows[at].sources))) return false;
        prepared = {};
        token = ++deleteSequence;
        state.loading = true;
        state.error[0] = 0;
    }
    cancelMedia();
    return send({Command::Preview, id, at, token});
}

bool deletePreview(DeletePreview &out) {
    Guard lock;
    if (!reviewReady() || prepared.id != state.selected) return false;
    out = prepared;
    return true;
}

bool confirmDelete(uint32_t id, uint32_t at) {
    uint32_t token;
    {
        Guard lock;
        if (!reviewReady() || state.temporary || state.selected != id ||
            prepared.id != id || prepared.at != at) return false;
        token = preparedCrc;
        prepared = {};
        state.loading = true;
        state.error[0] = 0;
    }
    cancelMedia();
    return send({Command::Delete, id, at, token});
}

void cancelDelete() {
    Guard lock;
    ++deleteSequence;
    prepared = {};
}

bool requestMedia(uint32_t at, bool audio) {
    Media previous;
    {
        Guard lock;
        if (!reviewReady() || state.temporary || at >= cache->length) return false;
        const Finding &row = cache->rows[at];
        if (!row.sources || !(audio ? row.audio : row.photo)) return false;
        previous = std::move(loadedMedia);
        mediaRequest = {mediaRequest.sequence + 1, state.selected, at, audio};
        mediaState = ReplayState::Loading;
        // A queued command always reads the latest request.
        if (mediaQueued) return true;
        mediaQueued = true;
    }
    const Request request{Command::Media, 0};
    if (requests && xQueueSend(requests, &request, 0) == pdTRUE) return true;
    Guard lock;
    mediaQueued = false;
    mediaState = ReplayState::Missing;
    return false;
}

ReplayState pollMedia(Media &out) {
    Media result;
    {
        Guard lock;
        if (!reviewReady()) return ReplayState::Missing;
        if (mediaState != ReplayState::Ready) return mediaState;
        result = std::move(loadedMedia);
        mediaState = ReplayState::Missing;
    }
    out = std::move(result);
    return ReplayState::Ready;
}

void cancelMedia() {
    // Free the buffer after the guard releases the lock.
    Media previous;
    Guard lock;
    ++mediaRequest.sequence;
    mediaState = ReplayState::Missing;
    previous = std::move(loadedMedia);
}

ReplayState replay(int index, Replay &out) {
    {
        Guard lock;
        if (!reviewReady() || index < 0 || index >= cache->count ||
            !cache->rows[cache->indices[index]].trail) return ReplayState::Missing;
        out = legacyId.load() == state.selected ? OldReplay : CurrentReplay;
        if (loadingIndex >= 0) return ReplayState::Loading;
        if (state.temporary || loadedIndex == index) {
            const auto &clip = clips[loadedSlot];
            const uint64_t mask = motionValid[loadedSlot];
            if (!state.temporary && clip.steps) {
                out = {int(clip.steps), CurrentReplay.fps, int(clip.trigger), true, true, 0, int(clip.steps - 1)};
            } else if (!state.temporary && mask) {
                out.motionFrames = true;
                out.first = __builtin_ctzll(mask);
                out.last = 63 - __builtin_clzll(mask);
            }
            return ReplayState::Ready;
        }
        loadingIndex = index;
    }
    const Request request{Command::Replay, uint32_t(index)};
    if (xQueueSend(requests, &request, 0) != pdTRUE) {
        Guard lock;
        loadingIndex = -1;
    }
    return ReplayState::Loading;
}

bool frame(int index, int step, Frame &out) {
    Guard lock;
    if (!reviewReady() || index < 0 || index >= cache->count || step < 0 ||
        !cache->rows[cache->indices[index]].trail || (!state.temporary && loadedIndex != index)) return false;
    const auto &clip = clips[loadedSlot];
    if (!state.temporary && clip.steps) {
        if (uint32_t(step) >= clip.steps || !hasPage(clip, step)) return false;
        const auto *data = pageFor(step).data;
        if (!data || !(data[step % PageSteps].flags & 2)) return false;
        out = data[step % PageSteps].grid;
        return true;
    }
    if (step >= CurrentReplay.steps) return false;
    const Trail &trail = cache->trails[state.temporary ? index : loadedSlot];
    if (!(trail.valid & (uint64_t(1) << step))) return false;
    out = trail.steps[step];
    return true;
}

ReplayState fetchMotionFrame(int index, int step, uint16_t *out) {
    if (!out || index < 0 || step < 0) return ReplayState::Missing;
    const uint16_t *pixels = nullptr;
    bool *pin = nullptr;
    Request request{Command::Page, uint32_t(index)};
    ReplayState result = ReplayState::Missing;
    {
        Guard lock;
        if (!reviewReady() || state.temporary || loadedIndex != index) return ReplayState::Missing;
        const auto &clip = clips[loadedSlot];
        if (!clip.steps) {
            if (step >= CurrentReplay.steps || !(motionValid[loadedSlot] & (uint64_t(1) << step)))
                return ReplayState::Missing;
            const unsigned pos = loadedSlot * CurrentReplay.steps + step;
            pin = &motionSlots[pos].pinned;
            pixels = motionImage(pos).pixels;
        } else {
            if (uint32_t(step) >= clip.steps) return ReplayState::Missing;
            uint32_t first = step - step % PageSteps;
            if (hasPage(clip, step)) {
                auto &page = pageFor(step);
                if (page.data && (page.data[step % PageSteps].flags & 1)) {
                    pin = &page.pinned;
                    pixels = page.data[step % PageSteps].pixels;
                }
                first += PageSteps;
            } else result = ReplayState::Loading;
            if (!pageQueued && first < clip.steps && !hasPage(clip, first)) {
                pageQueued = true;
                request.at = first;
                request.token = clip.generation;
            }
        }
        if (pin && !*pin) *pin = true;
        else if (pin) {
            pin = nullptr;
            result = ReplayState::Loading;
        }
    }
    if (request.token && xQueueSend(requests, &request, 0) != pdTRUE) {
        Guard lock;
        pageQueued = false;
    }
    if (pin) {
        memcpy(out, pixels, sizeof(MotionImage));
        Guard lock;
        *pin = false;
        result = ReplayState::Ready;
    }
    return result;
}

bool motionFrame(int index, int step, uint16_t *out) {
    return fetchMotionFrame(index, step, out) == ReplayState::Ready;
}
} // namespace capture
