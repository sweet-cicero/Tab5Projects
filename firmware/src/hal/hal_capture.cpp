#include "tab5_capture.h"
#include "tab5_baseline.h"
#include "tab5_accessories.h"
#include "tab5_usb_transfer.h"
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
#include <bitset>

namespace capture {
namespace {
constexpr uint32_t Part = 8 * 3600;
constexpr int MaxSessions = 64;
constexpr int TestFindings = (60 + MinThresholds.interval - 1) / MinThresholds.interval;
constexpr Replay CurrentReplay{60, 15, 30}, OldReplay{15, 4, 7};
constexpr uint32_t FastRate = 30;
uint32_t GridRate = CurrentReplay.fps;
// Each log has room for eight full video parts and the pre-trigger frames.
uint32_t logSeconds() { return 8 * ClipPartSteps / GridRate; }
using PinnedFrames = std::bitset<4 * FastRate>;
constexpr uint32_t GridTolerance = 200;  // Thousandths of a replay step.
constexpr uint64_t LogReserve = 8u << 20;
// Keep space for the next grid, photo, and audio. Check space every second of color recording.
constexpr uint64_t MediaReserve = LogReserve + (1u << 20);
constexpr uint64_t MotionReserve = MediaReserve + (2u << 20);
constexpr uint32_t Depth = 16, Rate = 16000;
// A 256-frame block can span two seconds. Allow for a late microphone callback.
constexpr uint32_t AudioSlot = Rate + 1024;
constexpr uint64_t MaxWavSamples = uint64_t(Part) * AudioSlot;
constexpr uint64_t MaxWavBytes = 44 + MaxWavSamples * 2;
static_assert(MaxWavBytes <= INT32_MAX);
constexpr uint32_t MaxPlaySamples = 10 * 60 * Rate;
constexpr int Width = TAB5_CAM_PREVIEW_W, Height = TAB5_CAM_PREVIEW_H;
constexpr char Root[] = "/sdcard/GT";
constexpr char Columns[] = "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
    "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,";
constexpr char PortColumns[] = "cool_C10,warm_C10,spot_C10,distance_mm,crc32\n";
constexpr char PortEmfColumns[] = "cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n";
enum class LogColumns : uint8_t { Base16, Port20, PortEmf21, Extended };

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
    uint8_t starred[(Part + 7) / 8];
    uint32_t logCrc;
    bool complete;
    // A memory test keeps all its grids. Card sessions use two slots for asynchronous playback.
    Trail trails[TestFindings];
    uint8_t testTrail[60];
    int trailCount;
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
constexpr unsigned MaxMotionSlots = 3 * CurrentReplay.steps;
unsigned motionCapacity() { return GridRate == FastRate ? MaxMotionSlots : 2 * CurrentReplay.steps; }
struct MotionSlot {
    uint32_t tick;
    bool pinned;
};
// At 30 fps, a third buffer keeps six seconds of images available.
MotionImage *motionImages[3];
uint64_t motionValid[2];
MotionSlot motionSlots[MaxMotionSlots];
ClipStep *recordingStep;

// Keep one second on each side of the current second for trails and read-ahead.
constexpr uint32_t PageSteps = FastRate;
static_assert(ClipPartSteps % PageSteps == 0);
struct ClipInfo {
    uint32_t generation, id, at, steps, trigger, fps;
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
enum class Command { Start, List, Open, Replay, Page, Media, Stars, Preview, Delete, DeleteAll };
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
struct StorageIoGuard {
    StorageIoGuard() { hal_storage_io_lock(); }
    ~StorageIoGuard() { hal_storage_io_unlock(); }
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
RoomConfig savedRoom;
// One key keeps the capture options together if power fails during a write.
constexpr char OptionsKey[] = "media1";
constexpr char RoomKey[] = "room1";
constexpr char NotesKey[] = "notes1";
constexpr uint8_t MotionBit = 1, PhotoBit = 2, SoundBit = 4, FastBit = 8, FahrenheitBit = 16;
constexpr uint8_t optionBits(const Options &v) {
    return (v.motionFrames ? MotionBit : 0) | (v.photos ? PhotoBit : 0) | (v.soundClips ? SoundBit : 0) |
           (v.bright30 ? FastBit : 0) | (v.fahrenheit ? FahrenheitBit : 0);
}
struct PersistedRoom {
    uint8_t version = 1;
    uint8_t preset = uint8_t(RoomPreset::Normal);
    uint16_t mutedMask = 0;
    uint8_t flags = 3; // bit0=autoQuiet, bit1=learnOnArm
    uint8_t reserved[3]{};
};
static constexpr int MaxSessionNotes = 16;
struct PersistedNoteEntry {
    uint32_t id = 0;
    uint16_t floodGuardedMask = 0;
    uint16_t autoAdjustedMask = 0;
    uint16_t dominantSource = 0;
    uint16_t reserved = 0;
    uint32_t dominantCount = 0;
    uint32_t totalFindings = 0;
    int16_t  recommendedLimit = 0;
    uint8_t  valid = 0;
    uint8_t  pad = 0;
};
struct PersistedNotes {
    uint8_t version = 1;
    uint8_t head = 0;
    uint16_t count = 0;
    PersistedNoteEntry entries[MaxSessionNotes]{};
};
PersistedNotes savedNotes;
std::atomic<uint32_t> legacyId;
int loadedIndex = -1, loadingIndex = -1;
unsigned loadedSlot;
MediaRequest mediaRequest;
Media loadedMedia;
ReplayState mediaState = ReplayState::Missing;
bool mediaQueued;
bool starsQueued, starsDirty;
uint32_t starsDirtyId, starsDirtyLength;
// Card identity session (hal_storage_card_session) the pending stars belong to. A pending star
// update is dropped, never written, once a different card (even with the same hunt ID) is seen.
uint32_t starsDirtyCard;
// Card identity session that the Review cache was read from.
std::atomic<uint32_t> reviewCard{0};
DeleteOutcome deleteOutcome = DeleteOutcome::None;
DeleteAllStatus deleteAllState{};
uint64_t starsGeneration;
uint8_t starsSnapshot[(Part + 7) / 8];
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
uint32_t received[9];
float gravity[3];
bool imuReady;

// Tier 1/2/3 environmental baselining, 8 s rolling peak, Learn Room & Flood Guard state.
baseline::SoundTracker soundTracker;
baseline::VibrationTracker vibTracker;
baseline::MotionTracker motionTracker;
baseline::RfTracker rfTracker[2];
baseline::RfTracker savedHomeRf[2];
baseline::FloodGuard floodGuard;
baseline::PeakWindow8s peak8s[ChCount];
float sessionRoomMargin[ChCount]{};
float pendingLearnMargin[ChCount]{};
uint16_t sessionAutoAdjustedMask = 0;
uint16_t pendingLearnAdjustedMask = 0;
uint16_t activeMutedMask = 0;
bool keepLearnedOnStart = false;
bool preserveMotionBg = false;
bool tabletMovedOnHome = false;
bool canRestoreHomeRf = false;
bool wifiEverSeen = false;
bool bleEverSeen = false;
float latestSoundExcess = 0.0f;
bool camPreviewOn = false;
uint32_t camPreviewUntilMs = 0;
ArmedDiagnostics armedDiag{};
uint8_t earlyHitCount[9]{};

struct LearnBuffers {
    static constexpr size_t kMaxSound = 1500;
    static constexpr size_t kMaxVib = 1600;
    static constexpr size_t kMaxMotion = 640;
    static constexpr size_t kMaxRf = 64;
    float soundDb[kMaxSound];
    float vibMg[kMaxVib];
    float wifiExcess[kMaxRf];
    float bleExcess[kMaxRf];
    float scratch[kMaxVib];
    uint8_t motionLevel[kMaxMotion];
    uint8_t motionLight[kMaxMotion];
    size_t soundCount = 0;
    size_t vibCount = 0;
    size_t motionCount = 0;
    size_t wifiCount = 0;
    size_t bleCount = 0;
    void clearCounts() {
        soundCount = vibCount = motionCount = wifiCount = bleCount = 0;
    }
};
LearnBuffers *learnBuf = nullptr;
LearnStatus learnState{};
uint32_t learnPhaseStartMs = 0;
uint8_t learnWifiScans = 0;
uint8_t learnBleScans = 0;
bool learnWifiActive = false;
bool learnBleActive = false;

float effSoundLimitLocked() {
    const bool useSession = busy.load() || learnState.phase == LearnPhase::Verdict;
    return float(limits.sound) + (useSession ? (sessionRoomMargin[ChSound] + floodGuard.margin(0)) : 0.0f);
}
float effVibLimitLocked() {
    const bool useSession = busy.load() || learnState.phase == LearnPhase::Verdict;
    return float(limits.vibration) + (useSession ? (sessionRoomMargin[ChVibration] + floodGuard.margin(1)) : 0.0f);
}
float effMotionLimitLocked() {
    const bool useSession = busy.load() || learnState.phase == LearnPhase::Verdict;
    return float(limits.motion) + (useSession ? (sessionRoomMargin[ChMotion] + floodGuard.margin(2)) : 0.0f);
}
float effRadioLimitLocked(bool ble) {
    const bool useSession = busy.load() || learnState.phase == LearnPhase::Verdict;
    return float(limits.radio) + (useSession ? (sessionRoomMargin[ChRadio] + floodGuard.margin(ble ? 4 : 3)) : 0.0f);
}

// Use three consecutive seconds to set a baseline. Thermal/NCIR require 2 s dwell and adapt slowly when calm.
struct PortLevels {
    baseline::PortChannel cool, warm, spot, range;
    baseline::PortNcirCold ncirCold;
    bool emfTriggered = false;

    void check(Finding &row, float spotHighC, float thermalMarginC = 0.0f,
               float ncirMarginC = 0.0f, float emfMarginMg = 0.0f) {
        const float thThresh = 3.0f + thermalMarginC;
        const float ncThresh = 3.0f + ncirMarginC;
        const float emfThresh = 25.0f + emfMarginMg;
        const bool lowChanged = cool.check(row.coolC, (row.available & Thermal) != 0, false, thThresh);
        const bool highChanged = warm.check(row.warmC, (row.available & Thermal) != 0, false, thThresh);
        if (lowChanged || highChanged) row.sources |= Thermal;
        // A drop can follow a warm reading without a sample at the baseline (2 s glitch dwell enforced).
        const bool ready = (row.available & Ncir) && spot.seconds >= 3;
        const bool drop = ncirCold.check(row.spotC, ready, spot.base, ncThresh);
        if (!drop && spot.seconds && fabsf(spotHighC - spot.base) > fabsf(row.spotC - spot.base))
            row.spotC = spotHighC;
        if (spot.check(row.spotC, (row.available & Ncir) != 0, false, ncThresh) || drop) row.sources |= Ncir;
        if (range.check(row.distanceMm, (row.available & Distance) != 0, true)) row.sources |= Distance;
        if (!(row.available & Emf)) {
            emfTriggered = false;
        } else if (emfTriggered) {
            if (row.emfMg < emfThresh * 0.6f) emfTriggered = false;
        } else if (row.emfMg >= emfThresh) {
            emfTriggered = true;
            row.sources |= Emf;
        }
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
        std::max(0.f, r.motion - 7) * .6f + std::max(0.f, rf - 2.6f) * 3.4f +
        std::max(0.f, r.emfMg - 1.8f) * 1.2f));
}

void publish(uint16_t mask, int index) {
    latest.available |= mask;
    received[index] = millis();
}

void clearSensors(bool preserveLearned = false) {
    if (!preserveLearned) {
        latest = {};
        latestSoundExcess = 0.0f;
        imuReady = false;
        soundTracker.reset(millis(), 0u);
        vibTracker.reset();
        motionTracker.reset();
        rfTracker[0].reset(false);
        rfTracker[1].reset(true);
        for (int i = 0; i < ChCount; ++i) {
            sessionRoomMargin[i] = 0.0f;
            peak8s[i].reset();
        }
        sessionAutoAdjustedMask = 0;
    } else {
        // Keep learned baselines & warm RF peers; apply any auto-quiet room margins.
        for (int i = 0; i < ChCount; ++i) {
            sessionRoomMargin[i] = pendingLearnMargin[i];
        }
        sessionAutoAdjustedMask = pendingLearnAdjustedMask;
        soundTracker.startDiscard(millis(), baseline::SoundTracker::kDefaultDiscardMs);
        vibTracker.recentMask = 0;
        motionTracker.dwell = 0;
    }
    floodGuard.reset();
    armedDiag = {};
    memset(earlyHitCount, 0, sizeof(earlyHitCount));
}

bool saveNotesToNvsLocked(const PersistedNotes &notes) {
    Preferences prefs;
    if (!prefs.begin("ghosttrap", false)) return false;
    const bool ok = prefs.putBytes(NotesKey, &notes, sizeof(notes)) == sizeof(notes);
    prefs.end();
    return ok;
}

void recordSessionNote(const SessionNote &note) {
    if (!note.valid || !note.id || note.id == UINT32_MAX) return;
    PersistedNotes copy;
    {
        Guard lock;
        int slot = -1;
        for (int i = 0; i < MaxSessionNotes; ++i) {
            if (savedNotes.entries[i].valid && savedNotes.entries[i].id == note.id) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            slot = savedNotes.head % MaxSessionNotes;
            savedNotes.head = uint8_t((savedNotes.head + 1u) % MaxSessionNotes);
            if (savedNotes.count < MaxSessionNotes) ++savedNotes.count;
        }
        PersistedNoteEntry &e = savedNotes.entries[slot];
        e.id = note.id;
        e.floodGuardedMask = note.floodGuardedMask;
        e.autoAdjustedMask = note.autoAdjustedMask;
        e.dominantSource = note.dominantSource;
        e.dominantCount = note.dominantCount;
        e.totalFindings = note.totalFindings;
        e.recommendedLimit = int16_t(baseline::clampi(note.recommendedLimit, 0, INT16_MAX));
        e.valid = 1;
        copy = savedNotes;
    }
    saveNotesToNvsLocked(copy);
}

bool begin(uint32_t seconds, bool photosEnabled, bool audioEnabled, bool motionFrames,
           bool temporary, bool keepLearned = false);

void computeLearnVerdict() {
    if (!learnBuf) return;
    Thresholds curLimits;
    RoomConfig curRoom;
    bool armAfter = false;
    float curWifiAllow = 4.5f, curBleAllow = 6.0f;
    size_t sCount = 0, vCount = 0, mCount = 0, wCount = 0, bCount = 0;
    {
        Guard lock;
        curLimits = limits;
        curRoom = savedRoom;
        armAfter = learnState.armAfter;
        sCount = learnBuf->soundCount;
        vCount = learnBuf->vibCount;
        mCount = learnBuf->motionCount;
        wCount = learnBuf->wifiCount;
        bCount = learnBuf->bleCount;
        curWifiAllow = rfTracker[0].lastAllowance;
        curBleAllow = rfTracker[1].lastAllowance;
    }

    LearnChannelVerdict verdicts[ChCount]{};
    Thresholds suggested = curLimits;
    float newMargins[ChCount]{};
    uint16_t adjustedMask = 0;

    // 1. Sound verdict (exact median + MAD + residual excess after Tier 1 MAD margin).
    float soundMed = 28.0f, soundMad = 0.5f;
    if (sCount > 0u) {
        verdicts[ChSound].sampled = true;
        baseline::computeMedianAndMad(learnBuf->soundDb, learnBuf->scratch, sCount, soundMed, soundMad);
        verdicts[ChSound].floor = soundMed;
        const float madMargin = std::max(0.0f, baseline::SoundTracker::kMadScale * soundMad -
                                               baseline::SoundTracker::kMadOffset);
        // Measure residual trigger-equivalent peak (2-consecutive-block pair or strong spike - 3 dB).
        float resPeak = 0.0f;
        float prevEx = 0.0f;
        for (size_t i = 0; i < sCount; ++i) {
            const float ex = std::max(0.0f, (learnBuf->soundDb[i] - soundMed) - madMargin);
            const float pairEx = std::min(prevEx, ex);
            if (pairEx > resPeak) resPeak = pairEx;
            const float strongEq = std::max(0.0f, ex - baseline::SoundTracker::kStrongExtraDb);
            if (strongEq > resPeak) resPeak = strongEq;
            prevEx = ex;
        }
        verdicts[ChSound].residualPeak = resPeak;
        verdicts[ChSound].suggestedLimit = baseline::residualSuggestedLimit(
            resPeak, curLimits.sound, 2, 1, MinThresholds.sound, MaxThresholds.sound, verdicts[ChSound].noisy);
        suggested.sound = verdicts[ChSound].suggestedLimit;
        if (verdicts[ChSound].suggestedLimit > curLimits.sound) {
            newMargins[ChSound] = float(verdicts[ChSound].suggestedLimit - curLimits.sound);
            adjustedMask |= Sound;
        }
    } else {
        verdicts[ChSound].suggestedLimit = curLimits.sound;
    }

    // 2. Vibration verdict (p95 resting floor + residual 2-of-3 / sharp peak).
    float vibFloor = 0.0f;
    if (vCount > 0u) {
        verdicts[ChVibration].sampled = true;
        vibFloor = baseline::computePercentileCopy(learnBuf->vibMg, learnBuf->scratch, vCount, 0.95f);
        verdicts[ChVibration].floor = vibFloor;
        float resPeak = 0.0f;
        float prev1 = 0.0f, prev2 = 0.0f;
        for (size_t i = 0; i < vCount; ++i) {
            const float above = std::max(0.0f, learnBuf->vibMg[i] - vibFloor);
            // 2nd highest of last 3 samples (2-of-3 trigger equivalent).
            float tri[3] = {prev2, prev1, above};
            if (tri[0] > tri[1]) std::swap(tri[0], tri[1]);
            if (tri[1] > tri[2]) std::swap(tri[1], tri[2]);
            if (tri[0] > tri[1]) std::swap(tri[0], tri[1]);
            if (tri[1] > resPeak) resPeak = tri[1];
            const float sharpEq = std::max(0.0f, above - baseline::VibrationTracker::kSharpExtraMg);
            if (sharpEq > resPeak) resPeak = sharpEq;
            prev2 = prev1;
            prev1 = above;
        }
        verdicts[ChVibration].residualPeak = resPeak;
        verdicts[ChVibration].suggestedLimit = baseline::residualSuggestedLimit(
            resPeak, curLimits.vibration, 10, 5, MinThresholds.vibration, MaxThresholds.vibration,
            verdicts[ChVibration].noisy);
        suggested.vibration = verdicts[ChVibration].suggestedLimit;
        if (verdicts[ChVibration].suggestedLimit > curLimits.vibration) {
            newMargins[ChVibration] = float(verdicts[ChVibration].suggestedLimit - curLimits.vibration);
            adjustedMask |= Vibration;
        }
    } else {
        verdicts[ChVibration].suggestedLimit = curLimits.vibration;
    }

    // 3. Motion verdict (p95 noise floor + dark check + residual 2-frame pair peak).
    float motionFloor = 0.0f;
    if (mCount > 0u) {
        verdicts[ChMotion].sampled = true;
        for (size_t i = 0; i < mCount; ++i) learnBuf->scratch[i] = float(learnBuf->motionLight[i]);
        std::sort(learnBuf->scratch, learnBuf->scratch + mCount);
        const float medLight = baseline::sortedPercentile(learnBuf->scratch, mCount, 0.5f);
        verdicts[ChMotion].tooDark = (medLight < 8.0f);

        for (size_t i = 0; i < mCount; ++i) learnBuf->scratch[i] = float(learnBuf->motionLevel[i]);
        std::sort(learnBuf->scratch, learnBuf->scratch + mCount);
        motionFloor = baseline::sortedPercentile(learnBuf->scratch, mCount, 0.95f);
        verdicts[ChMotion].floor = motionFloor;

        float resPeak = 0.0f;
        float prev = 0.0f;
        for (size_t i = 0; i < mCount; ++i) {
            const float above = std::max(0.0f, float(learnBuf->motionLevel[i]) - motionFloor);
            const float pair = std::min(prev, above);
            if (pair > resPeak) resPeak = pair;
            prev = above;
        }
        verdicts[ChMotion].residualPeak = resPeak;
        bool motionNoisy = false;
        verdicts[ChMotion].suggestedLimit = baseline::residualSuggestedLimit(
            resPeak, curLimits.motion, 3, 1, MinThresholds.motion, MaxThresholds.motion, motionNoisy);
        verdicts[ChMotion].noisy = motionNoisy || verdicts[ChMotion].tooDark;
        suggested.motion = verdicts[ChMotion].suggestedLimit;
        if (verdicts[ChMotion].suggestedLimit > curLimits.motion) {
            newMargins[ChMotion] = float(verdicts[ChMotion].suggestedLimit - curLimits.motion);
            adjustedMask |= Motion;
        }
    } else {
        verdicts[ChMotion].suggestedLimit = curLimits.motion;
    }

    // 4. Radio verdict (residual excess AFTER Tier 1 per-peer jitter allowance; 2-scan dwell peak).
    if (wCount > 0u || bCount > 0u) {
        verdicts[ChRadio].sampled = true;
        verdicts[ChRadio].floor = std::max(wCount ? curWifiAllow : 0.0f, bCount ? curBleAllow : 0.0f);
        auto scanResPeak = [](const float *arr, size_t n) {
            float peak = 0.0f;
            float prev = 0.0f;
            for (size_t i = 0; i < n; ++i) {
                const float pair = std::min(prev, arr[i]);
                if (pair > peak) peak = pair;
                prev = arr[i];
            }
            return peak;
        };
        const float resPeak = std::max(scanResPeak(learnBuf->wifiExcess, wCount),
                                       scanResPeak(learnBuf->bleExcess, bCount));
        verdicts[ChRadio].residualPeak = resPeak;
        verdicts[ChRadio].suggestedLimit = baseline::residualSuggestedLimit(
            resPeak, curLimits.radio, 2, 1, MinThresholds.radio, MaxThresholds.radio, verdicts[ChRadio].noisy);
        suggested.radio = verdicts[ChRadio].suggestedLimit;
        if (verdicts[ChRadio].suggestedLimit > curLimits.radio) {
            newMargins[ChRadio] = float(verdicts[ChRadio].suggestedLimit - curLimits.radio);
            adjustedMask |= (Wifi | Ble);
        }
    } else {
        verdicts[ChRadio].suggestedLimit = curLimits.radio;
    }

    const bool anyNoisy = verdicts[ChSound].noisy || verdicts[ChVibration].noisy ||
                          verdicts[ChMotion].noisy || verdicts[ChRadio].noisy;
    const bool autoAdj = armAfter && curRoom.autoQuiet && (adjustedMask != 0u);

    char summary[64]{};
    if (!anyNoisy) {
        snprintf(summary, sizeof(summary), armAfter ? "Room calm! Watching..." : "Room calm! Ready to arm.");
    } else if (verdicts[ChMotion].tooDark && !verdicts[ChSound].noisy &&
               !verdicts[ChVibration].noisy && !verdicts[ChRadio].noisy) {
        snprintf(summary, sizeof(summary), "Camera too dark - turn on a lamp!");
    } else {
        const char *culprit = verdicts[ChRadio].noisy     ? "Radio"
                            : verdicts[ChSound].noisy     ? "Sound"
                            : verdicts[ChMotion].noisy    ? "Motion"
                            : "Vibration";
        if (autoAdj) {
            snprintf(summary, sizeof(summary), "Busy %s - auto-tuned for this room", culprit);
        } else {
            snprintf(summary, sizeof(summary), "Busy %s - tap Match Room or raise limit", culprit);
        }
    }

    Guard lock;
    if (sCount > 0u) soundTracker.seed(soundMed, soundMad);
    if (vCount > 0u) vibTracker.seed(vibFloor);
    if (mCount > 0u) motionTracker.seed(motionFloor);
    for (int i = 0; i < ChCount; ++i) {
        learnState.ch[i] = verdicts[i];
        pendingLearnMargin[i] = autoAdj ? newMargins[i] : 0.0f;
        sessionRoomMargin[i] = pendingLearnMargin[i];
    }
    pendingLearnAdjustedMask = autoAdj ? adjustedMask : 0u;
    learnState.suggested = suggested;
    learnState.anyNoisy = anyNoisy;
    learnState.autoAdjusted = autoAdj;
    learnState.waitingForRadio = false;
    snprintf(learnState.summary, sizeof(learnState.summary), "%s", summary);
    learnPhaseStartMs = millis();
    if (armAfter) {
        learnState.phase = LearnPhase::Verdict;
        learnState.elapsedMs = 0;
        learnState.phaseDurationMs = anyNoisy ? 4000u : 1500u;
    } else {
        learnState.phase = LearnPhase::Done;
        learnState.elapsedMs = 0;
        learnState.phaseDurationMs = 0;
    }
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

Thresholds presetThresholds(RoomPreset preset) {
    switch (preset) {
    case RoomPreset::Quiet:  return {12, 30, 8, 5, 8};
    case RoomPreset::Normal: return {15, 45, 10, 6, 8};
    case RoomPreset::Noisy:  return {20, 75, 15, 10, 15};
    case RoomPreset::Custom:
    default:                 return thresholds();
    }
}

RoomConfig roomConfig() {
    Guard lock;
    return savedRoom;
}

bool setRoomConfig(const RoomConfig &cfg) {
    if (active()) return false;
    PersistedRoom raw{};
    raw.version = 1;
    raw.preset = uint8_t(cfg.preset);
    raw.mutedMask = cfg.mutedMask & 511u;
    raw.flags = (cfg.autoQuiet ? 1u : 0u) | (cfg.learnOnArm ? 2u : 0u);
    Preferences prefs;
    if (!prefs.begin("ghosttrap", false)) return false;
    const bool ok = prefs.putBytes(RoomKey, &raw, sizeof(raw)) == sizeof(raw);
    prefs.end();
    if (ok) {
        Guard lock;
        savedRoom = cfg;
        savedRoom.mutedMask = raw.mutedMask;
    }
    return ok;
}

void requestCameraPreview(bool enable) {
    Guard lock;
    camPreviewOn = enable;
    camPreviewUntilMs = enable ? (millis() + 15000u) : 0u;
}

bool cameraPreviewActive() {
    Guard lock;
    if (!camPreviewOn || busy.load()) return false;
    if (static_cast<int32_t>(camPreviewUntilMs - millis()) <= 0) {
        camPreviewOn = false;
        return false;
    }
    return true;
}

bool needsCameraActive() {
    if (active()) return true;
    Guard lock;
    if (learnState.phase == LearnPhase::StepBack || learnState.phase == LearnPhase::Sampling ||
        (learnState.phase == LearnPhase::Verdict && learnState.armAfter)) return true;
    if (camPreviewOn) {
        if (static_cast<int32_t>(camPreviewUntilMs - millis()) <= 0) {
            camPreviewOn = false;
            return false;
        }
        return true;
    }
    return false;
}

bool needsFastRadio() {
    if (active()) return true;
    Guard lock;
    return learnState.phase == LearnPhase::StepBack || learnState.phase == LearnPhase::Sampling ||
           (learnState.phase == LearnPhase::Verdict && learnState.armAfter);
}

bool silenceAudio() {
    if (active()) return true;
    Guard lock;
    if (learnState.phase == LearnPhase::Sampling) return true;
    if (learnState.phase == LearnPhase::StepBack) {
        return (millis() - learnPhaseStartMs) >= 4000u;
    }
    return false;
}

void notifyScreenDim() {
    Guard lock;
    motionTracker.onScreenDim(millis());
}

void cameraExposure(uint16_t lines, uint16_t gain) {
    Guard lock;
    motionTracker.onExposure(lines, gain, millis());
}

LiveSnapshot liveSnapshot() {
    const uint32_t now = millis();
    LiveSnapshot snap{};
    const bool camActive = needsCameraActive();
    Guard lock;
    uint16_t avail = latest.available;
    for (int i = 0; i < 9; ++i) {
        if (now - received[i] > (i == 3 || i == 4 ? 40000u : 1000u)) avail &= ~(1u << i);
    }
    const uint16_t muted = busy.load() ? activeMutedMask : savedRoom.mutedMask;
    snap.soundRawDb = (avail & Sound) ? latest.db : 0.0f;

    // Sound
    snap.ch[ChSound].available = (avail & Sound) != 0;
    snap.ch[ChSound].muted = (muted & Sound) != 0;
    snap.ch[ChSound].current = snap.ch[ChSound].available ? latestSoundExcess : 0.0f;
    snap.ch[ChSound].floor = soundTracker.seeded ? soundTracker.ambient : 0.0f;
    snap.ch[ChSound].peak8s = peak8s[ChSound].peak(now);
    snap.ch[ChSound].effectiveLimit = effSoundLimitLocked();
    snap.ch[ChSound].state = baseline::readinessState(
        snap.ch[ChSound].available, false, snap.ch[ChSound].peak8s, snap.ch[ChSound].effectiveLimit);

    // Vibration
    snap.ch[ChVibration].available = (avail & Vibration) != 0;
    snap.ch[ChVibration].muted = (muted & Vibration) != 0;
    snap.ch[ChVibration].current = snap.ch[ChVibration].available ? latest.mg : 0.0f;
    snap.ch[ChVibration].floor = vibTracker.seeded ? vibTracker.floorMg : 0.0f;
    snap.ch[ChVibration].peak8s = peak8s[ChVibration].peak(now);
    snap.ch[ChVibration].effectiveLimit = effVibLimitLocked();
    snap.ch[ChVibration].state = baseline::readinessState(
        snap.ch[ChVibration].available, false, snap.ch[ChVibration].peak8s, snap.ch[ChVibration].effectiveLimit);

    // Motion
    snap.ch[ChMotion].available = (avail & Motion) != 0;
    snap.ch[ChMotion].standby = !camActive && !snap.ch[ChMotion].available;
    snap.ch[ChMotion].muted = (muted & Motion) != 0;
    snap.ch[ChMotion].current = snap.ch[ChMotion].available ? latest.motion : 0.0f;
    snap.ch[ChMotion].floor = motionTracker.noiseFloor;
    snap.ch[ChMotion].peak8s = peak8s[ChMotion].peak(now);
    snap.ch[ChMotion].effectiveLimit = effMotionLimitLocked();
    snap.ch[ChMotion].state = baseline::readinessState(
        snap.ch[ChMotion].available, snap.ch[ChMotion].standby, snap.ch[ChMotion].peak8s,
        snap.ch[ChMotion].effectiveLimit);

    // Radio (Wifi + Ble)
    const bool wifiAvail = (avail & Wifi) != 0;
    const bool bleAvail = (avail & Ble) != 0;
    snap.ch[ChRadio].available = wifiAvail || bleAvail;
    snap.ch[ChRadio].muted = (muted & (Wifi | Ble)) == (Wifi | Ble);
    snap.ch[ChRadio].current = std::max(wifiAvail ? latest.wifiDelta : 0.0f,
                                        bleAvail ? latest.bleDelta : 0.0f);
    snap.ch[ChRadio].floor = std::max(wifiAvail ? rfTracker[0].lastAllowance : 0.0f,
                                      bleAvail ? rfTracker[1].lastAllowance : 0.0f);
    snap.ch[ChRadio].peak8s = peak8s[ChRadio].peak(now);
    snap.ch[ChRadio].effectiveLimit = std::max(effRadioLimitLocked(false), effRadioLimitLocked(true));
    snap.ch[ChRadio].state = baseline::readinessState(
        snap.ch[ChRadio].available, false, snap.ch[ChRadio].peak8s, snap.ch[ChRadio].effectiveLimit);

    snap.wifiFreshScans = rfTracker[0].freshScans;
    snap.bleFreshScans = rfTracker[1].freshScans;
    snap.radioWarmingUp = (wifiAvail && rfTracker[0].lastWarmPeers == 0u) ||
                          (bleAvail && rfTracker[1].lastWarmPeers == 0u);
    return snap;
}

bool startLearn(bool armAfter, uint32_t armSeconds) {
    if (accessories::busy()) return false;
    if (!reserve(learnBuf)) return false;
    const uint32_t now = millis();
    {
        Guard lock;
        if (busy.load() || state.loading || deleteAllState.running) return false;
        // Backup Home RF peers only for stationary Skip recovery; reset live peers immediately.
        savedHomeRf[0] = rfTracker[0];
        savedHomeRf[1] = rfTracker[1];
        canRestoreHomeRf = !tabletMovedOnHome;
        tabletMovedOnHome = false;
        rfTracker[0].reset(false);
        rfTracker[1].reset(true);
        soundTracker.reset(now, baseline::SoundTracker::kDefaultDiscardMs);
        vibTracker.reset();
        motionTracker.reset();
        for (int i = 0; i < ChCount; ++i) {
            pendingLearnMargin[i] = 0.0f;
            sessionRoomMargin[i] = 0.0f;
        }
        pendingLearnAdjustedMask = 0;
        learnBuf->clearCounts();
        learnWifiScans = 0;
        learnBleScans = 0;
        learnWifiActive = wifiEverSeen || ((latest.available & Wifi) != 0);
        learnBleActive = bleEverSeen || ((latest.available & Ble) != 0);
        learnState = {};
        learnState.phase = LearnPhase::StepBack;
        learnState.armAfter = armAfter;
        learnState.targetSeconds = armSeconds;
        learnState.elapsedMs = 0;
        learnState.phaseDurationMs = 5000u;
        learnState.suggested = limits;
        learnPhaseStartMs = now;
    }
    tab5_grove_ghost_tare_emf();
    tab5_wireless_trigger_full_scan();
    return true;
}

void skipStepBack() {
    const uint32_t now = millis();
    bool triggerScan = false;
    bool didEnterSampling = false;
    {
        Guard lock;
        if (learnState.phase != LearnPhase::StepBack) return;
        didEnterSampling = true;
        if (canRestoreHomeRf) {
            rfTracker[0] = savedHomeRf[0];
            rfTracker[1] = savedHomeRf[1];
        } else {
            triggerScan = true;
        }
        if (learnBuf) learnBuf->clearCounts();
        learnWifiScans = 0;
        learnBleScans = 0;
        soundTracker.startDiscard(now, baseline::SoundTracker::kDefaultDiscardMs);
        learnState.phase = LearnPhase::Sampling;
        learnState.elapsedMs = 0;
        learnState.phaseDurationMs = 10000u;
        learnState.waitingForRadio = false;
        learnPhaseStartMs = now;
    }
    if (didEnterSampling) tab5_grove_ghost_tare_emf();
    if (triggerScan) tab5_wireless_trigger_full_scan();
}

void skipVerdictArmNow() {
    uint32_t secs = 0;
    bool shouldArm = false;
    {
        Guard lock;
        if (learnState.phase != LearnPhase::Verdict || !learnState.armAfter) return;
        secs = learnState.targetSeconds;
        learnState.phase = LearnPhase::Idle;
        shouldArm = true;
    }
    if (shouldArm) {
        const auto opt = options();
        begin(secs, opt.photos, opt.soundClips, opt.motionFrames, false, true);
    }
}

void cancelLearn() {
    Guard lock;
    learnState = {};
    for (int i = 0; i < ChCount; ++i) {
        pendingLearnMargin[i] = 0.0f;
        if (!busy.load()) sessionRoomMargin[i] = 0.0f;
    }
    pendingLearnAdjustedMask = 0;
}

LearnStatus learnStatus() {
    Guard lock;
    return learnState;
}

ArmedDiagnostics armedDiagnostics() {
    Guard lock;
    return armedDiag;
}

bool sessionNote(uint32_t sessionId, SessionNote &out) {
    out = {};
    if (!sessionId || sessionId == UINT32_MAX) return false;
    Guard lock;
    for (int i = 0; i < MaxSessionNotes; ++i) {
        const auto &e = savedNotes.entries[i];
        if (e.valid && e.id == sessionId) {
            out.id = e.id;
            out.floodGuardedMask = e.floodGuardedMask;
            out.autoAdjustedMask = e.autoAdjustedMask;
            out.dominantSource = e.dominantSource;
            out.dominantCount = e.dominantCount;
            out.totalFindings = e.totalFindings;
            out.recommendedLimit = e.recommendedLimit;
            out.valid = true;
            return true;
        }
    }
    return false;
}

bool analyzeOpenSession(SessionNote &out) {
    out = {};
    uint32_t id = 0;
    uint32_t total = 0;
    uint32_t length = 0;
    Thresholds curLimits;
    {
        Guard lock;
        if (!state.selected || state.loading || busy.load() || !cache) return false;
        id = state.selected;
        total = uint32_t(cache->count);
        length = cache->length;
        curLimits = limits;
    }
    out.id = id;
    out.totalFindings = total;
    out.valid = true;

    SessionNote persisted{};
    if (sessionNote(id, persisted)) {
        out.floodGuardedMask = persisted.floodGuardedMask;
        out.autoAdjustedMask = persisted.autoAdjustedMask;
    }

    if (total <= 30u || !length) return true;

    uint32_t perCh[6]{}; // 0=Sound, 1=Vib, 2=Motion, 3=Radio(Wifi|Ble), 4=Thermal|Ncir, 5=Distance|Emf
    uint32_t wifiCnt = 0, bleCnt = 0;
    for (uint32_t i = 0; i < total; ++i) {
        const uint16_t s = cache->rows[cache->indices[i]].sources;
        if (s & Sound) ++perCh[0];
        if (s & Vibration) ++perCh[1];
        if (s & Motion) ++perCh[2];
        if (s & (Wifi | Ble)) ++perCh[3];
        if (s & Wifi) ++wifiCnt;
        if (s & Ble) ++bleCnt;
        if (s & (Thermal | Ncir)) ++perCh[4];
        if (s & (Distance | Emf)) ++perCh[5];
    }

    int best = -1;
    uint32_t bestCnt = 0;
    for (int i = 0; i < 6; ++i) {
        if (perCh[i] > bestCnt) {
            bestCnt = perCh[i];
            best = i;
        }
    }
    if (best < 0 || bestCnt * 4u <= total * 3u) return true; // Require > 75%

    auto histP99 = [](const uint32_t *hist, int bins, uint32_t count) -> int {
        if (!count) return 0;
        const uint32_t target = (count * 99u + 99u) / 100u;
        uint32_t acc = 0;
        for (int b = 0; b < bins; ++b) {
            acc += hist[b];
            if (acc >= target) return b;
        }
        return bins - 1;
    };

    out.dominantCount = bestCnt;
    if (best == 3) {
        out.dominantSource = (wifiCnt && bleCnt) ? (Wifi | Ble) : (wifiCnt ? Wifi : Ble);
        uint32_t hist[129]{};
        uint32_t cnt = 0;
        for (uint32_t i = 0; i < length; ++i) {
            const Finding &r = cache->rows[i];
            if (!(r.available & (Wifi | Ble))) continue;
            const int d = baseline::clampi(int(roundf(std::max(
                (r.available & Wifi) ? r.wifiDelta : 0.0f,
                (r.available & Ble) ? r.bleDelta : 0.0f))), 0, 128);
            ++hist[d];
            ++cnt;
        }
        const int rec = baseline::clampi(histP99(hist, 129, cnt) + 4, MinThresholds.radio, MaxThresholds.radio);
        out.recommendedLimit = rec > curLimits.radio ? rec : 0;
    } else if (best == 0) {
        out.dominantSource = Sound;
        uint32_t hist[61]{};
        uint32_t cnt = 0;
        uint32_t dbHist[80]{};
        uint32_t dbCnt = 0;
        for (uint32_t i = 0; i < length; ++i) {
            const Finding &r = cache->rows[i];
            if (!(r.available & Sound)) continue;
            if (r.readings.data[SoundRise] != MissingValue && r.readings.data[SoundRise] >= 0) {
                ++hist[baseline::clampi((r.readings.data[SoundRise] + 5) / 10, 0, 60)];
                ++cnt;
            }
            ++dbHist[baseline::clampi(int(roundf(r.db - 28.0f)), 0, 79)];
            ++dbCnt;
        }
        int p99Rise = 0;
        if (cnt > 0u) {
            p99Rise = histP99(hist, 61, cnt);
        } else if (dbCnt > 0u) {
            // Fallback for older logs without SoundRise: p99(db) - p50(db).
            const uint32_t half = (dbCnt + 1u) / 2u;
            uint32_t acc = 0;
            int p50 = 0;
            for (int b = 0; b < 80; ++b) {
                acc += dbHist[b];
                if (acc >= half) { p50 = b; break; }
            }
            p99Rise = std::max(0, histP99(dbHist, 80, dbCnt) - p50);
        }
        const int rec = baseline::clampi(p99Rise + 4, MinThresholds.sound, MaxThresholds.sound);
        out.recommendedLimit = rec > curLimits.sound ? rec : 0;
    } else if (best == 1) {
        out.dominantSource = Vibration;
        uint32_t hist[101]{}; // 5 mg bins: 0..500 mg
        uint32_t cnt = 0;
        for (uint32_t i = 0; i < length; ++i) {
            const Finding &r = cache->rows[i];
            if (!(r.available & Vibration)) continue;
            ++hist[baseline::clampi(int(roundf(r.mg)) / 5, 0, 100)];
            ++cnt;
        }
        const int rec = baseline::clampi((histP99(hist, 101, cnt) * 5) + 15,
                                         MinThresholds.vibration, MaxThresholds.vibration);
        out.recommendedLimit = rec > curLimits.vibration ? rec : 0;
    } else if (best == 2) {
        out.dominantSource = Motion;
        uint32_t hist[101]{};
        uint32_t cnt = 0;
        for (uint32_t i = 0; i < length; ++i) {
            const Finding &r = cache->rows[i];
            if (!(r.available & Motion)) continue;
            ++hist[baseline::clampi(int(roundf(r.motion)), 0, 100)];
            ++cnt;
        }
        const int rec = baseline::clampi(histP99(hist, 101, cnt) + 4, MinThresholds.motion, MaxThresholds.motion);
        out.recommendedLimit = rec > curLimits.motion ? rec : 0;
    } else if (best == 4) {
        out.dominantSource = Thermal | Ncir;
    } else {
        out.dominantSource = Distance | Emf;
    }
    return true;
}

Status status() {
    Guard lock;
    return state;
}

Finding live() {
    Guard lock;
    Finding r = latest;
    const uint32_t now = millis();
    for (int i = 0; i < 9; ++i) {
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
    if (!(r.available & Emf)) r.emfMg = 0;
    r.peak = score(r);
    return r;
}

void update() {
    if (active()) {
        const Finding current = live();
        Guard lock;
        if (state.phase == Phase::Running) {
            state.available = current.available;
            state.elapsed = elapsedMs() / 1000;
            if (state.duration) state.elapsed = std::min(state.duration, state.elapsed);
        }
        return;
    }

    // Drive Tier 2 Learn Room state machine on Core 1 outside spinlock.
    bool doTareEmf = false;
    bool doFinishSampling = false;
    bool doAutoArm = false;
    uint32_t autoArmSeconds = 0;
    const uint32_t now = millis();
    {
        Guard lock;
        if (learnState.phase == LearnPhase::StepBack) {
            const uint32_t el = now - learnPhaseStartMs;
            learnState.elapsedMs = uint16_t(std::min<uint32_t>(el, 65535u));
            if (el >= 5000u) {
                if (learnBuf) learnBuf->clearCounts();
                learnWifiScans = 0;
                learnBleScans = 0;
                // Update active-radio detection from anything heard during StepBack too.
                if (wifiEverSeen || (latest.available & Wifi)) learnWifiActive = true;
                if (bleEverSeen || (latest.available & Ble)) learnBleActive = true;
                soundTracker.startDiscard(now, baseline::SoundTracker::kDefaultDiscardMs);
                learnState.phase = LearnPhase::Sampling;
                learnState.elapsedMs = 0;
                learnState.phaseDurationMs = 10000u;
                learnState.waitingForRadio = false;
                learnPhaseStartMs = now;
                doTareEmf = true;
            }
        } else if (learnState.phase == LearnPhase::Sampling) {
            const uint32_t el = now - learnPhaseStartMs;
            learnState.elapsedMs = uint16_t(std::min<uint32_t>(el, 65535u));
            learnState.wifiScans = learnWifiScans;
            learnState.bleScans = learnBleScans;
            if (learnWifiScans > 0u) learnWifiActive = true;
            if (learnBleScans > 0u) learnBleActive = true;
            const bool wifiDone = !learnWifiActive || learnWifiScans >= 5u;
            const bool bleDone = !learnBleActive || learnBleScans >= 5u;
            learnState.waitingForRadio = (el >= 10000u) && !(wifiDone && bleDone);
            learnState.phaseDurationMs = learnState.waitingForRadio ? 20000u : 10000u;
            if ((el >= 10000u && wifiDone && bleDone) || el >= 20000u) {
                // Pause appends by flipping phase before Core-1 verdict computation.
                learnState.phase = LearnPhase::Verdict;
                doFinishSampling = true;
            }
        } else if (learnState.phase == LearnPhase::Verdict && learnState.armAfter) {
            const uint32_t el = now - learnPhaseStartMs;
            learnState.elapsedMs = uint16_t(std::min<uint32_t>(el, 65535u));
            if (el >= learnState.phaseDurationMs) {
                autoArmSeconds = learnState.targetSeconds;
                learnState.phase = LearnPhase::Idle;
                doAutoArm = true;
            }
        }
    }

    if (doTareEmf) {
        tab5_grove_ghost_tare_emf();
    } else if (doFinishSampling) {
        computeLearnVerdict();
    } else if (doAutoArm) {
        const auto opt = options();
        begin(autoArmSeconds, opt.photos, opt.soundClips, opt.motionFrames, false, true);
    }
}

void measure(std::initializer_list<Sample> samples) {
    if (!active()) return;
    Guard lock;
    Interval *slot = interval(elapsedMs() / 1000);
    if (!slot) return;
    for (const auto &sample : samples) {
        if (!std::isfinite(sample.value) || fabsf(sample.value) > INT16_MAX) continue;
        slot->row.readings.data[sample.field] = lroundf(sample.value);
    }
}

void acceleration(float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    const float axis[] = {x, y, z};
    const uint32_t now = millis();
    Guard lock;
    if (!imuReady || now - received[1] > 1000) {
        memcpy(gravity, axis, sizeof(axis));
        imuReady = true;
    }
    float sum = 0;
    for (int i = 0; i < 3; ++i) {
        gravity[i] += (axis[i] - gravity[i]) * .1f;
        float delta = axis[i] - gravity[i];
        sum += delta * delta;
    }
    const float rawMg = std::min(10000.f, sqrtf(sum) * 1000);
    if (!busy.load() && learnState.phase == LearnPhase::Idle && rawMg > 250.0f) {
        tabletMovedOnHome = true;
    }
    const auto vres = vibTracker.update(rawMg, effVibLimitLocked());
    latest.mg = vres.aboveFloorMg;
    peak8s[ChVibration].push(vres.aboveFloorMg, now);
    publish(Vibration, 1);
    if (learnState.phase == LearnPhase::Sampling && learnBuf && learnBuf->vibCount < LearnBuffers::kMaxVib) {
        learnBuf->vibMg[learnBuf->vibCount++] = rawMg;
    }
    if (Interval *slot = interval(elapsedMs() / 1000)) {
        const bool first = !(slot->row.available & Vibration);
        slot->row.available |= Vibration;
        if (first || vres.aboveFloorMg >= slot->row.mg) {
            slot->row.mg = vres.aboveFloorMg;
            for (int i = 0; i < 3; ++i)
                slot->row.readings.data[AccelX + i] = lroundf(std::clamp(axis[i], -32.f, 32.f) * 1000);
        }
        if (vres.triggered) slot->row.sources |= Vibration;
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
        const uint32_t now = millis();
        Guard lock;
        latest.db = db;
        publish(Sound, 0);
        const auto sres = soundTracker.update(db, now, effSoundLimitLocked());
        if (!sres.discarded) {
            latestSoundExcess = sres.excessDb;
            peak8s[ChSound].push(sres.excessDb, now);
            if (learnState.phase == LearnPhase::Sampling && learnBuf &&
                learnBuf->soundCount < LearnBuffers::kMaxSound) {
                learnBuf->soundDb[learnBuf->soundCount++] = db;
            }
        } else {
            latestSoundExcess = 0.0f;
        }
        const uint32_t second = elapsedMs() / 1000;
        if (Interval *slot = interval(second)) {
            slot->row.available |= Sound;
            slot->row.db = std::max(slot->row.db, db);
            if (!sres.discarded) {
                const int16_t rise10 = int16_t(baseline::clampi(int(lroundf(sres.riseDb * 10.0f)), 0, INT16_MAX));
                if (slot->row.readings.data[SoundRise] == MissingValue ||
                    rise10 > slot->row.readings.data[SoundRise]) {
                    slot->row.readings.data[SoundRise] = rise10;
                }
                if (sres.triggered) slot->row.sources |= Sound;
            }
            if (wantAudio && !state.mediaFull) {
                const uint32_t count = std::min(n, AudioSlot - slot->samples);
                memcpy(pcm + (second % Depth) * AudioSlot + slot->samples, mono, count * sizeof(int16_t));
                slot->samples += count;
            }
        }
    }
}

void radioSamples(bool ble, bool valid, uint8_t count, const RadioSample *samples, uint8_t sampleCount) {
    const uint16_t mask = ble ? Ble : Wifi;
    baseline::RfInput inputs[baseline::RfTracker::kMaxPeers];
    const uint8_t nIn = (samples && sampleCount)
        ? std::min<uint8_t>(sampleCount, baseline::RfTracker::kMaxPeers)
        : 0u;
    for (uint8_t i = 0; i < nIn; ++i) {
        inputs[i] = {samples[i].id, samples[i].rssi, samples[i].fresh};
    }
    const uint32_t now = millis();
    Guard lock;
    const bool isWarmup = (learnState.phase == LearnPhase::StepBack || learnState.phase == LearnPhase::Sampling);
    const auto res = rfTracker[ble].update(ble, valid && count > 0u, inputs, nIn, now,
                                           effRadioLimitLocked(ble), isWarmup);
    if (!res.valid) {
        latest.available &= ~mask;
        return;
    }
    if (ble) bleEverSeen = true;
    else wifiEverSeen = true;
    const float excess = std::min(128.0f, std::max(0.0f, res.maxExcess));
    (ble ? latest.bleDelta : latest.wifiDelta) = excess;
    (ble ? latest.bleCount : latest.wifiCount) = count;
    publish(mask, 3 + ble);
    if (res.freshCount > 0u) {
        const float combined = std::max(
            (latest.available & Wifi) ? latest.wifiDelta : 0.0f,
            (latest.available & Ble) ? latest.bleDelta : 0.0f);
        peak8s[ChRadio].push(combined, now);
        if (learnState.phase == LearnPhase::Sampling) {
            if (ble) {
                if (learnBleScans < 255u) ++learnBleScans;
                if (learnBuf && learnBuf->bleCount < LearnBuffers::kMaxRf) {
                    learnBuf->bleExcess[learnBuf->bleCount++] = excess;
                }
            } else {
                if (learnWifiScans < 255u) ++learnWifiScans;
                if (learnBuf && learnBuf->wifiCount < LearnBuffers::kMaxRf) {
                    learnBuf->wifiExcess[learnBuf->wifiCount++] = excess;
                }
            }
        }
    }
    if (Interval *slot = interval(elapsedMs() / 1000)) {
        Finding &r = slot->row;
        r.available |= mask;
        r.readings.data[ble ? BleRssi : WifiRssi] = res.strongest;
        const float rounded = std::min(128.0f, roundf(excess));
        (ble ? r.bleDelta : r.wifiDelta) = std::max(ble ? r.bleDelta : r.wifiDelta, rounded);
        if (ble) r.bleCount = count;
        else r.wifiCount = count;
        if (res.triggered) r.sources |= mask;
    }
}

void radio(bool ble, bool valid, uint8_t count, int8_t strongest) {
    if (!valid || !count || strongest >= 0) {
        radioSamples(ble, false, 0, nullptr, 0);
        return;
    }
    const RadioSample sample{1ULL, strongest, true};
    radioSamples(ble, true, count, &sample, 1);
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
    } else if (source == Emf) {
        if (value < 0 || value > 50000) return;
        latest.emfMg = value;
        publish(source, 8);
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
    } else if (source == Distance) {
        if (fresh || value < row.distanceMm) row.distanceMm = value;
    } else if (source == Emf) {
        if (fresh || value > row.emfMg) row.emfMg = value;
    }
}

// The camera can skip full color conversion when only the grid is necessary.
bool needsPhoto() {
    Guard lock;
    return state.phase == Phase::Running && wantPhotos && !state.mediaFull;
}

bool needsFastExposure() {
    Guard lock;
    return GridRate == FastRate && state.motionFrames &&
           (state.phase == Phase::Starting || state.phase == Phase::Running);
}

bool needsMotionFrame() {
    Guard lock;
    return state.phase == Phase::Running && state.motionFrames && !state.mediaFull;
}

void camera(const uint16_t *rgb565, const uint8_t *levels, uint8_t orientation,
            const uint16_t *motionFrame, const CameraSource *source) {
    static uint8_t background[24 * 14];
    static uint8_t lastOrientation;
    static uint32_t lastMs, lastGeneration, darkSinceMs, lastTick = UINT32_MAX;
    const uint32_t now = millis();
    const uint32_t gapMs = now - lastMs;
    if (!rgb565 && !levels) return;
    uint32_t epoch;
    bool keepBg = false;
    {
        Guard lock;
        epoch = generation;
        if (lastGeneration != epoch && preserveMotionBg && lastMs &&
            now - lastMs <= 1000 && lastOrientation == orientation) {
            keepBg = true;
            preserveMotionBg = false;
        }
    }
    // After rotation, the cells no longer measure the same parts of the scene.
    const bool hardReset = now - lastMs > 1000 || (!keepBg && lastGeneration != epoch) ||
                           !lastMs || lastOrientation != orientation;
    // Use the same background time constant when the camera changes its frame rate.
    const int weight = std::clamp<int>((now - lastMs) / 2, 1, 128);
    lastOrientation = orientation;
    if (lastGeneration != epoch) lastTick = UINT32_MAX;
    lastGeneration = epoch;
    lastMs = now;
    bool settling = hardReset;
    bool dimBlanked = false;
    {
        Guard lock;
        if (hardReset) motionTracker.onHardReset(now);
        settling = motionTracker.isSettling(now, hardReset);
        dimBlanked = motionTracker.isDimBlanked(now);
    }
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
    const bool darkFrame = frame.light < 8;
    if (settling || !darkFrame) {
        darkSinceMs = 0;
    } else if (!darkSinceMs) {
        darkSinceMs = now;
    }
    /* Preserve background[] across brief (< 3 s) light < 8% dips when a close pass shadows the lens! */
    const bool preserveBackground = !settling && !dimBlanked && darkFrame && (now - darkSinceMs < 3000u);
    const bool resetBackground = settling || dimBlanked || (darkFrame && !preserveBackground);
    const bool reset = settling || darkFrame || dimBlanked;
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
    if (!preserveBackground) {
        for (int i = 0; i < 336; ++i) {
            background[i] = resetBackground ? luma[i] :
                (background[i] * (256 - weight) + luma[i] * weight + 128) >> 8;
        }
    }
    const uint8_t rawLevel = uint8_t((changed * 100 + 168) / 336);
    uint32_t second, tick;
    unsigned pos = MaxMotionSlots;
    bool copy;
    {
        Guard lock;
        if (epoch != generation) return;
        if (!settling && !dimBlanked && learnState.phase == LearnPhase::Sampling &&
            learnBuf && learnBuf->motionCount < LearnBuffers::kMaxMotion) {
            learnBuf->motionLevel[learnBuf->motionCount] = darkFrame ? 0u : rawLevel;
            learnBuf->motionLight[learnBuf->motionCount] = frame.light;
            ++learnBuf->motionCount;
        }
        bool motionTriggered = false;
        if (reset) {
            motionTracker.update(0.0f, true, effMotionLimitLocked(), now);
            latest.available &= ~Motion;
            if (state.phase != Phase::Running || !state.motionFrames) {
                lastTick = UINT32_MAX;
                return;
            }
        } else {
            const auto mres = motionTracker.update(float(rawLevel), false, effMotionLimitLocked(), now);
            motionTriggered = mres.triggered;
            frame.level = uint8_t(baseline::clampi(int(roundf(mres.aboveFloorPct)), 0, 100));
            latest.motion = frame.level;
            latest.light = frame.light;
            peak8s[ChMotion].push(mres.aboveFloorPct, now);
            publish(Motion, 2);
        }
        uint64_t ms = elapsedMs();
        second = ms / 1000;
        Interval *slot = interval(second);
        if (!slot) return;
        Finding &row = slot->row;
        const uint64_t position = ms * GridRate;
        tick = position / 1000;
        const uint32_t gap = gapMs * GridRate;
        // A camera callback can arrive just before or after a step boundary.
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
            MotionSlot &image = motionSlots[tick % motionCapacity()];
            if (state.motionFrames && !image.pinned) {
                image.tick = UINT32_MAX;
                if (rgb565 || motionFrame) {
                    image.pinned = true;
                    pos = tick % motionCapacity();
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
            if (motionTriggered) row.sources |= Motion;
        }
    }
    if (pos < MaxMotionSlots) {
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

ClipHeader clipHeader(uint32_t id, uint32_t at, uint32_t gridCrc, uint16_t trigger,
                      uint32_t first = 0, uint16_t fps = GridRate) {
    ClipHeader h{{'G','T','C','2'}, id, at, gridCrc, MotionWidth, MotionHeight,
                 fps, trigger, first, {}, 0};
    h.checksum = crc(&h, offsetof(ClipHeader, checksum));
    return h;
}

bool validClipHeader(const ClipHeader &header, uint32_t id, uint32_t at, uint32_t first) {
    if ((header.fps != CurrentReplay.fps && header.fps != FastRate) || header.trigger > 2 * header.fps) return false;
    const auto expected = clipHeader(id, at, header.gridCrc, header.trigger, first, header.fps);
    return memcmp(&header, &expected, sizeof(header)) == 0;
}

bool writeBytes(FILE *file, const void *data, size_t length, bool fatal = true) {
    const bool ok = fwrite(data, 1, length, file) == length && !ferror(file);
    if (!ok && fatal) hal_storage_mark_unmounted();
    return ok;
}

bool flush(FILE *file, bool fatal = true) {
    const bool ok = fflush(file) == 0 && !ferror(file) && fsync(fileno(file)) == 0;
    if (!ok && fatal) hal_storage_mark_unmounted();
    return ok;
}

bool finish(FILE *file, bool ok, bool fatal = true) {
    ok = ok && flush(file, fatal);
    const bool closed = fclose(file) == 0;
    if (!closed && fatal) hal_storage_mark_unmounted();
    return closed && ok;
}

void logPath(uint32_t id, char path[48]) {
    snprintf(path, 48, "%s/%08u/LOG.CSV", Root, unsigned(id));
}

void gridPath(uint32_t id, uint32_t at, char path[48]) {
    filePath(id, at, "GRD", path);
}

uint64_t freeSpace() {
    const uint64_t total = SD_MMC.totalBytes();
    if (!total) {
        hal_storage_mark_unmounted();
        return 0;
    }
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

bool writeRow(FILE *file, const Finding &row, uint32_t count, LogColumns cols = LogColumns::Extended,
              uint32_t *sum = nullptr) {
    char line[512];
    int n = snprintf(line, sizeof(line),
        "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
        unsigned(row.at), row.available, row.sources, unsigned(row.db * 10 + .5f),
        unsigned(row.mg + .5f), unsigned(row.motion), row.light,
        unsigned(row.wifiDelta), unsigned(row.bleDelta), row.wifiCount, row.bleCount,
        row.peak, row.trail, row.photo, row.audio, unsigned(count));
    if (cols != LogColumns::Base16 && n > 0 && size_t(n) < sizeof(line)) {
        const int extra = snprintf(line + n, sizeof(line) - n, ",%ld,%ld,%ld,%ld",
            lroundf(row.coolC * 10), lroundf(row.warmC * 10), lroundf(row.spotC * 10),
            lroundf(row.distanceMm));
        if (extra <= 0) return false;
        n += extra;
    }
    if (cols >= LogColumns::PortEmf21 && n > 0 && size_t(n) < sizeof(line)) {
        const int extra = snprintf(line + n, sizeof(line) - n, ",%ld", lroundf(row.emfMg));
        if (extra <= 0) return false;
        n += extra;
    }
    if (cols == LogColumns::Extended) {
        for (int value : row.readings.data) {
            if (n <= 0 || size_t(n) >= sizeof(line)) return false;
            const int added = snprintf(line + n, sizeof(line) - n, ",%d", value);
            if (added <= 0) return false;
            n += added;
        }
    }
    if (!appendChecksum(line, sizeof(line), n) || !writeBytes(file, line, n + 10)) return false;
    if (sum) *sum = crc(line, n + 10, *sum);
    return true;
}

bool decode(char *line, Finding &r, uint32_t &count, LogColumns cols) {
    if (!verified(line)) return false;
    int fields[LogFields]{};
    const int size = cols == LogColumns::Extended ? LogFields : (cols == LogColumns::PortEmf21) ? 21 : (cols == LogColumns::Port20 ? 20 : 16);
    for (int i = 0; i < size; ++i) {
        const bool negative = ((i >= 16 && i <= 18) || i >= 21) && *line == '-';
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
    const int maxAvail = (cols >= LogColumns::PortEmf21) ? 511 : (cols == LogColumns::Port20 ? 255 : 31);
    if (uint32_t(v[0]) >= Part || v[1] > maxAvail || (v[2] & ~v[1]) ||
        v[3] > 1000 || v[4] > 10000 ||
        v[5] > 100 || v[6] > 100 || v[7] > 128 || v[8] > 128 || v[9] > 16 || v[10] > 16 ||
        v[11] > 100 || v[12] > 1 || v[13] > 1 || v[14] > 1 || v[15] > MaxFindings) return false;
    if (v[16] < -400 || v[16] > v[17] || v[17] > 3000 || v[18] < -700 || v[18] > 3800 ||
        (!(v[1] & Thermal) && (v[16] || v[17])) || (!(v[1] & Ncir) && v[18]) ||
        ((v[1] & Distance) ? (v[19] < 30 || v[19] > 4000) : v[19] != 0) ||
        v[20] < 0 || v[20] > 50000 || (!(v[1] & Emf) && v[20] != 0)) return false;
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
    r.emfMg = v[20];
    for (int i = 21; i < size; ++i) {
        if (v[i] < INT16_MIN || v[i] > INT16_MAX) return false;
        r.readings.data[i - 21] = v[i];
    }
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
            header.gridCrc != gridCrc || (part && (header.trigger != clip.trigger || header.fps != clip.fps))) break;
        clip.trigger = header.trigger;
        clip.fps = header.fps;
        clip.steps += bytes / sizeof(ClipStep);
        if (bytes < ClipPartSteps * sizeof(ClipStep)) break;
    }
    if (clip.steps <= clip.trigger || clip.steps > Part * clip.fps + clip.trigger) return {};
    if (++clipGeneration == 0) ++clipGeneration;
    return {clipGeneration, id, at, clip.steps, clip.trigger, clip.fps};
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
        if (info.st_size <= 44 || uint64_t(info.st_size) > MaxWavBytes || info.st_size % 2) return 0;
    } else if (info.st_size != 54 + Width * Height * 3) return 0;
    return info.st_size;
}

bool parseColumnHeader(const char *line, unsigned version, LogColumns &cols) {
    constexpr size_t prefix = sizeof(Columns) - 1;
    if (strncmp(line, Columns, prefix) != 0) return false;
    const char *suffix = line + prefix;
    if (version == 1 || version == 2) {
        if (strcmp(suffix, "crc32\n") != 0) return false;
        cols = LogColumns::Base16;
        return true;
    }
    if (version == 4 && strcmp(suffix, MeasurementColumns) == 0) {
        cols = LogColumns::Extended;
        return true;
    }
    if (version == 3 && strcmp(suffix, PortColumns) == 0) {
        cols = LogColumns::Port20;
        return true;
    }
    if ((version == 3 || version == 4) && strcmp(suffix, PortEmfColumns) == 0) {
        cols = LogColumns::PortEmf21;
        return true;
    }
    return false;
}

bool readHeader(FILE *file, Session &s, bool full, LogColumns &cols) {
    char line[512];
    unsigned id, duration;
    char stamp[20]{};
    unsigned version;
    if (!fgets(line, sizeof(line), file)) return false;
    if (full) cache->logCrc = crc(line, strlen(line));
    if (!verified(line) ||
        sscanf(line, "GT%1u,%8u,%5u,%19[0-9: -]", &version, &id, &duration, stamp) != 4 ||
        (version < 1 || version > 4) ||
        id != s.id || duration > Part) return false;
    if (full) legacyId.store(version == 1 ? s.id : 0);
    if (strlen(stamp) == 19) memcpy(s.start, stamp, sizeof(stamp));
    s.duration = duration;
    if (!fgets(line, sizeof(line), file)) return false;
    if (full) cache->logCrc = crc(line, strlen(line), cache->logCrc);
    return parseColumnHeader(line, version, cols);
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

void loadStars(uint32_t id);

bool readLog(Session &s, bool full) {
    char path[48], line[512];
    logPath(s.id, path);
    FILE *file = fopen(path, "rb");
    // A power failure can interrupt the two renames. Keep the saved log readable in that case.
    const bool recovery = !file && errno == ENOENT;
    if (recovery) {
        snprintf(path, sizeof(path), "%s/%08u/LOG.BAK", Root, unsigned(s.id));
        file = fopen(path, "rb");
    }
    if (!file) {
        if (errno != ENOENT) hal_storage_mark_unmounted();
        return false;
    }
    LogColumns cols = LogColumns::Base16;
    if (!readHeader(file, s, full, cols)) {
        if (ferror(file)) hal_storage_mark_unmounted();
        fclose(file);
        return false;
    }
    s.elapsed = s.findings = 0;
    s.interrupted = true;
    const long first = ftell(file);
    bool seekedTail = false;
    if (full) {
        loadedIndex = loadingIndex = -1;
        loadedSlot = 0;
        cache->count = 0;
        memset(cache->bins, 255, sizeof(cache->bins));
        memset(cache->starred, 0, sizeof(cache->starred));
    } else {
        // A directory scan needs only the last complete row and the end marker.
        if (first >= 0 && fseek(file, -512, SEEK_END) == 0 && ftell(file) > first) {
            fgets(line, sizeof(line), file);
            seekedTail = true;
        } else if (fseek(file, first, SEEK_SET) != 0) {
            fclose(file);
            return false;
        }
    }
    auto scanRows = [&]() {
        while (fgets(line, sizeof(line), file)) {
            if (full) cache->logCrc = crc(line, strlen(line), cache->logCrc);
            if (!strcmp(line, "END\n")) {
                s.interrupted = recovery || fgetc(file) != EOF;
                break;
            }
            Finding row{};
            uint32_t count;
            if (!decode(line, row, count, cols)) break;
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
    };
    scanRows();
    if (!full && seekedTail && s.interrupted && !s.elapsed && !ferror(file) &&
        first >= 0 && fseek(file, first, SEEK_SET) == 0) {
        scanRows();
    }
    bool ok = !ferror(file);
    if (!ok) hal_storage_mark_unmounted();
    if (full && ok && s.interrupted && !recovery) {
        /* Compute exact whole-file CRC32 on interrupted logs even if a crash left partial/NUL tail bytes */
        if (fseek(file, 0, SEEK_SET) == 0) {
            uint8_t block[512];
            uint32_t sum = 0;
            while (size_t n = fread(block, 1, sizeof(block), file)) {
                sum = crc(block, n, sum);
            }
            if (!ferror(file)) cache->logCrc = sum;
            else ok = false;
        }
    }
    fclose(file);
    if (full) {
        cache->complete = ok && !s.interrupted;
        buildTimeline(s.elapsed);
        if (ok) loadStars(s.id);
    }
    return ok;
}

bool scan(uint32_t &highest) {
    highest = 0;
    sessionTotal = 0;
    DIR *dir = opendir(Root);
    if (!dir) {
        if (errno != ENOENT) hal_storage_mark_unmounted();
        return errno == ENOENT;
    }
    constexpr int MaxCandidates = 256;
    uint32_t ids[MaxCandidates]{};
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
            if (i < MaxCandidates) ids[i] = ids[i - 1];
            --i;
        }
        if (i < MaxCandidates) ids[i] = id;
        if (n < MaxCandidates) ++n;
    }
    int error = errno;
    closedir(dir);
    if (error) {
        hal_storage_mark_unmounted();
        return false;
    }
    for (int i = 0; i < n && sessionTotal < MaxSessions; ++i) {
        Session s{};
        s.id = ids[i];
        if (readLog(s, false)) sessions[sessionTotal++] = s;
    }
    return true;
}

bool selectSession(uint32_t id) {
    reviewCard = hal_storage_card_session();
    for (int i = 0; i < sessionTotal; ++i) {
        if (sessions[i].id != id) continue;
        return reserve(cache) && readLog(sessions[i], true);
    }
    Session direct{};
    direct.id = id;
    return reserve(cache) && readLog(direct, true);
}

void setStart(Session &s) {
    tab5_rtc_time_t clock = *tab5_rtc_get_time();
    if (clock.available) {
        snprintf(s.start, sizeof(s.start), "%04u-%02u-%02u %02u:%02u:%02u",
            clock.year, clock.month, clock.day, clock.hour, clock.minute, clock.second);
    }
}

FILE *newFile(Session &s) {
    char dir[48], path[48], header[512], check[512];
    // Claim a new directory before opening any file. Never reuse a directory.
    if (!s.id || s.id > 99999999) return nullptr;
    snprintf(dir, sizeof(dir), "%s/%08u", Root, unsigned(s.id));
    if (mkdir(dir, 0775) != 0) {
        if (errno != EEXIST) hal_storage_mark_unmounted();
        return nullptr;
    }

    setStart(s);
    int n = snprintf(header, sizeof(header), "GT4,%u,%u,%s,%d,%d,%d,%d,%d", unsigned(s.id),
                     unsigned(s.duration), s.start[0] ? s.start : "-", limits.sound, limits.vibration,
                     limits.motion, limits.radio, limits.interval);
    if (!appendChecksum(header, sizeof(header), n)) {
        rmdir(dir);
        return nullptr;
    }
    size_t size = n + 10 + sizeof(Columns) - 1;
    if (size + sizeof(MeasurementColumns) - 1 > sizeof(header)) {
        rmdir(dir);
        return nullptr;
    }
    memcpy(header + n + 10, Columns, sizeof(Columns) - 1);
    memcpy(header + size, MeasurementColumns, sizeof(MeasurementColumns) - 1);
    size += sizeof(MeasurementColumns) - 1;
    logPath(s.id, path);
    FILE *file = fopen(path, "wb+");
    if (!file) {
        rmdir(dir);
        hal_storage_mark_unmounted();
        return nullptr;
    }
    // Confirm that the card can store and return the session header before sampling.
    if (!writeBytes(file, header, size) || !flush(file) || fseek(file, 0, SEEK_SET) ||
        fread(check, 1, size, file) != size || memcmp(header, check, size) ||
        fseek(file, 0, SEEK_END)) {
        fclose(file);
        unlink(path);
        rmdir(dir);
        hal_storage_mark_unmounted();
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
        const bool ok = finish(file, true, false);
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
        if (!file || !writeBytes(file, &header, sizeof(header), false)) disable();
    }

    void begin(uint32_t session, uint32_t second, uint32_t sum, uint32_t trigger) {
        id = session;
        at = second;
        gridCrc = sum;
        triggerTick = trigger;
        nextTick = firstTick = trigger - std::min<uint32_t>(trigger, 2 * GridRate);
        quietEnd = trigger + 2 * GridRate + 1;
        openPart();
    }

    void drain(uint32_t end, PinnedFrames *pinned = nullptr) {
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
                if (step % (5 * GridRate) == 0 && !flush(file, false)) {
                    disable();
                    return;
                }
            }
            const unsigned pos = nextTick % motionCapacity();
            const bool held = pinned && step < pinned->size() && (*pinned)[step];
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
                if (held) pinned->reset(step);
                Guard lock;
                motionSlots[pos].pinned = false;
            } else {
                // Keep the time of a missed frame without copying an earlier image.
                memset(sample.pixels, 0, sizeof(sample.pixels));
            }
            sample.checksum = crc(&sample, offsetof(ClipStep, checksum));
            if (!writeBytes(file, &sample, sizeof(sample), false)) {
                disable();
                return;
            }
            if ((step & 7u) == 7u) vTaskDelay(1);
            if (sample.grid.level >= (limits.motion + 1) / 2)
                quietEnd = nextTick + 2 * GridRate + 1;
            if (++nextTick >= quietEnd) close();
        }
    }
};

bool saveGrid(uint32_t id, uint32_t second, Finding &row, MotionRecording *recording = nullptr,
              uint32_t *outFirstTick = nullptr, uint32_t *outEndTick = nullptr) {
    const bool temporary = id == UINT32_MAX;
    const bool color = recording && status().motionFrames;
    // Only motion findings need a trail in the one-minute test.
    if (temporary) cache->testTrail[cache->count] = cache->trailCount++;
    Trail &trail = cache->trails[temporary ? cache->testTrail[cache->count] : 0];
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
    const uint32_t firstTick = trigger - std::min<uint32_t>(trigger, 2 * GridRate);
    const uint32_t end = trigger + 2 * GridRate;
    uint32_t available = std::min(end, (second - row.at + logSeconds()) * GridRate);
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
    if (outFirstTick) *outFirstTick = firstTick;
    if (outEndTick) *outEndTick = available;
    PinnedFrames pinned;
    // Keep the standalone grid at 15 fps. Save the strongest change in each interval.
    const uint32_t stride = GridRate / CurrentReplay.fps;
    for (uint32_t tick = firstTick; tick < available; ++tick) {
        Guard lock;
        const unsigned i = (tick + 2 * GridRate - trigger) / stride;
        const Grid &grid = grids[tick % (Depth * GridRate)];
        if (grid.tick == tick && grid.frame.level >= trail.steps[i].level) {
            trail.steps[i] = grid.frame;
            trail.valid |= uint64_t(1) << i;
        }
        MotionSlot &slot = motionSlots[tick % motionCapacity()];
        if (color && !slot.pinned && slot.tick == tick) {
            slot.pinned = true;
            pinned.set(tick - firstTick);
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
        if (row.trail && pinned.any()) {
            recording->begin(id, row.at, sum, trigger);
            recording->drain(available, &pinned);
        } else {
            recording->disable();
        }
        Guard lock;
        for (unsigned i = 0; i < pinned.size(); ++i)
            if (pinned[i]) motionSlots[(firstTick + i) % motionCapacity()].pinned = false;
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
        if ((y & 31) == 0) vTaskDelay(1);
    }
    row.photo = finish(file, ok);
    return row.photo;
}

struct AudioRecording {
    FILE *file = nullptr;
    uint32_t id = 0, at = 0, firstTick = 0, endTick = 0, nextSec = 0, totalSamples = 0, unflushedSecs = 0;
    bool linkedToMotion = false, soundExtend = false;
    float soundBaseDb = 0;
    char path[48]{};

    void abort() {
        if (file) {
            fclose(file);
            file = nullptr;
            unlink(path);
        }
        linkedToMotion = false;
        soundExtend = false;
        totalSamples = 0;
    }

    bool close(bool fatal = false) {
        if (!file) return true;
        FILE *f = file;
        file = nullptr;
        linkedToMotion = false;
        soundExtend = false;
        if (!totalSamples) {
            fclose(f);
            unlink(path);
            return true;
        }
        const long pos = ftell(f);
        if (pos >= 44) {
            const uint32_t onDisk = uint32_t((pos - 44) / 2);
            if (onDisk < totalSamples) totalSamples = onDisk;
            if (!totalSamples) {
                fclose(f);
                unlink(path);
                return false;
            }
            if ((pos - 44) % 2 != 0) {
                if (ftruncate(fileno(f), 44 + off_t(totalSamples) * 2) != 0) {
                    const uint8_t pad = 0;
                    if (fseek(f, 0, SEEK_END) == 0 && fwrite(&pad, 1, 1, f) == 1) ++totalSamples;
                }
            }
        }
        uint8_t header[44];
        audioHeader(header, totalSamples);
        const bool ok = fseek(f, 0, SEEK_SET) == 0 && writeBytes(f, header, sizeof(header), fatal);
        const bool closedOk = finish(f, ok, fatal);
        if (!closedOk && !fatal) unlink(path);
        return closedOk;
    }

    bool begin(uint32_t session, uint32_t secondAt, uint32_t startTick, uint32_t stopTickLimit,
               bool motionLinked, bool extendOnSound, float baseDb) {
        close(false);
        id = session;
        at = secondAt;
        firstTick = startTick;
        endTick = stopTickLimit;
        nextSec = startTick / GridRate;
        totalSamples = 0;
        unflushedSecs = 0;
        linkedToMotion = motionLinked;
        soundExtend = extendOnSound;
        soundBaseDb = baseDb;
        mediaPath(id, at, true, path);
        file = fopen(path, "wb");
        if (!file) {
            hal_storage_mark_unmounted();
            return false;
        }
        uint8_t header[44];
        audioHeader(header, 0);
        if (!writeBytes(file, header, sizeof(header), true)) {
            abort();
            return false;
        }
        return true;
    }

    bool writeSecond(uint32_t sec, uint32_t firstSub, uint32_t endSub, bool stopping, bool fatal) {
        uint32_t slotSamples = 0;
        uint32_t curStopTick = 0;
        {
            Guard lock;
            const Interval &slot = pending[sec % Depth];
            if (slot.row.at != sec || !slot.samples) return true;
            slotSamples = slot.samples;
            curStopTick = stopTick;
        }
        const uint32_t slotTicks = (stopping && curStopTick > sec * GridRate && curStopTick < (sec + 1) * GridRate)
            ? (curStopTick - sec * GridRate)
            : GridRate;
        const uint32_t startIdx = firstSub ? std::min(slotSamples, (firstSub * slotSamples) / slotTicks) : 0;
        const uint32_t endIdx = endSub
            ? std::min(slotSamples, (endSub * slotSamples + slotTicks / 2) / slotTicks)
            : slotSamples;
        uint32_t pos = startIdx;
        int16_t chunk[512];
        while (pos < endIdx) {
            uint32_t n = std::min<uint32_t>(512, endIdx - pos);
            {
                Guard lock;
                const Interval &slot = pending[sec % Depth];
                if (slot.row.at != sec) break;
                const uint32_t avail = slot.samples > pos ? slot.samples - pos : 0;
                n = std::min(n, avail);
                if (!n) break;
                memcpy(chunk, pcm + (sec % Depth) * AudioSlot + pos, n * sizeof(int16_t));
            }
            const size_t written = fwrite(chunk, sizeof(int16_t), n, file);
            totalSamples += uint32_t(written);
            if (written != n || ferror(file)) {
                if (fatal) {
                    hal_storage_mark_unmounted();
                    abort();
                } else {
                    close(false);
                }
                return false;
            }
            pos += n;
        }
        return true;
    }

    bool checkpointHeader() {
        if (!file || !totalSamples) return true;
        uint8_t header[44];
        audioHeader(header, totalSamples);
        if (fseek(file, 0, SEEK_SET) != 0 || !writeBytes(file, header, sizeof(header), false) ||
            !flush(file, false) || fseek(file, 0, SEEK_END) != 0) {
            close(false);
            return false;
        }
        unflushedSecs = 0;
        return true;
    }

    bool drain(uint32_t completedSec, bool stopping, uint32_t motionNextTick, bool initial = false) {
        if (!file) return true;
        if (!initial && freeSpace() < MediaReserve) {
            {
                Guard lock;
                state.mediaFull = true;
                state.motionFrames = false;
            }
            close(false);
            return true;
        }
        if (linkedToMotion) {
            const uint32_t safeFullSec = std::min(completedSec, motionNextTick / GridRate);
            while (file && nextSec < safeFullSec) {
                const uint32_t firstSub = (nextSec == firstTick / GridRate) ? (firstTick % GridRate) : 0;
                if (!writeSecond(nextSec, firstSub, 0, stopping, initial)) return !initial;
                ++nextSec;
                if (!initial && ++unflushedSecs >= 5 && !checkpointHeader()) return true;
            }
            return true;
        }
        if (endTick <= firstTick) {
            if (initial) {
                abort();
                return true;
            }
            return close(false);
        }
        const uint32_t endSec = endTick / GridRate;
        const uint32_t endSub = endTick % GridRate;
        const uint32_t fullLimit = std::min(completedSec, endSec);
        while (file && nextSec < fullLimit) {
            const uint32_t firstSub = (nextSec == firstTick / GridRate) ? (firstTick % GridRate) : 0;
            if (!writeSecond(nextSec, firstSub, 0, stopping, initial)) return !initial;
            ++nextSec;
            if (!initial && nextSec < endSec && ++unflushedSecs >= 5 && !checkpointHeader()) return true;
        }
        if (!file) return !initial;
        if (nextSec == endSec) {
            if (endSub == 0) return close(initial);
            if (completedSec > endSec || stopping) {
                const uint32_t firstSub = (nextSec == firstTick / GridRate) ? (firstTick % GridRate) : 0;
                if (!writeSecond(nextSec, firstSub, endSub, stopping, initial)) return !initial;
                ++nextSec;
                return close(initial);
            }
        } else if (stopping && nextSec >= completedSec) {
            return close(initial);
        }
        return true;
    }
};

bool saveMedia(const Session &s, uint32_t second, Finding &row, int &lastFolder,
               MotionRecording &recording, AudioRecording &audioRec) {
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
        if (mkdir(path, 0775) && errno != EEXIST) {
            hal_storage_mark_unmounted();
            return false;
        }
        lastFolder = folder;
    }
    // Copy the photo before the replay waits for the two seconds after the trigger.
    if (photo && !savePhoto(s.id, second, row)) return false;
    uint32_t gridFirstTick = 0, gridEndTick = 0;
    if (grid && !saveGrid(s.id, second, row, &recording, &gridFirstTick, &gridEndTick)) return false;
    if (clip) {
        if (audioRec.file && !audioRec.linkedToMotion) {
            // Finalize any prior non-motion tail cleanly so the new finding gets its own WAV clip.
            uint32_t completedSec = second + 1;
            bool stopping = false;
            {
                Guard lock;
                stopping = state.phase == Phase::Stopping;
                completedSec = stopping ? std::max(stopAt, second + 1) : uint32_t(elapsedMs() / 1000);
            }
            audioRec.endTick = std::min(audioRec.endTick, second * GridRate);
            audioRec.drain(completedSec, stopping, 0);
            audioRec.close(false);
        }
        if (!audioRec.file) {
            uint32_t completedSec = second + 1;
            bool stopping = false;
            float curAmbient = 0;
            {
                Guard lock;
                stopping = state.phase == Phase::Stopping;
                completedSec = stopping ? std::max(stopAt, second + 1) : uint32_t(elapsedMs() / 1000);
                curAmbient = soundTracker.seeded ? soundTracker.ambient : 0.0f;
            }
            if (grid) {
                const bool motionActive = recording.file != nullptr && recording.at == row.at;
                const uint32_t startTick = motionActive ? recording.firstTick : gridFirstTick;
                const uint32_t endTick = motionActive ? 0 :
                    ((recording.at == row.at && recording.nextTick > startTick) ? recording.nextTick : gridEndTick);
                row.readings.data[AudioLead] = (startTick <= second * GridRate)
                    ? int((second * GridRate - startTick) * 1000 / GridRate) : 0;
                if (!audioRec.begin(s.id, row.at, startTick, endTick, motionActive, false, 0)) return false;
                if (!audioRec.drain(completedSec, stopping, motionActive ? recording.nextTick : 0, true)) return false;
            } else {
                uint32_t firstSec = second;
                {
                    Guard lock;
                    for (uint32_t back = 1; back <= 2 && back <= second; ++back) {
                        const Interval &slot = pending[(second - back) % Depth];
                        if (slot.row.at != second - back || !slot.samples) break;
                        firstSec = second - back;
                    }
                }
                const uint32_t partLimitTick = (second - row.at + logSeconds()) * GridRate;
                uint32_t endTick = std::min(partLimitTick, (second + 3) * GridRate);
                if (s.duration) endTick = std::min(endTick, (second - row.at + s.duration) * GridRate);
                if (stopping) endTick = std::min(endTick, stopTick);
                const float baseDb = curAmbient > 0.f ? curAmbient : 28.f;
                const bool extendOnSound = (row.sources & Sound) != 0;
                row.readings.data[AudioLead] = (second - firstSec) * 1000;
                if (!audioRec.begin(s.id, row.at, firstSec * GridRate, endTick, false, extendOnSound, baseDb)) return false;
                if (!audioRec.drain(completedSec, stopping, 0, true)) return false;
            }
            row.audio = audioRec.totalSamples > 0 || audioRec.file != nullptr;
        }
    }
    return true;
}

void endSampling(uint32_t target) {
    if (state.phase != Phase::Stopping)
        stopTick = std::min<uint64_t>(uint64_t(target) * GridRate, (elapsedMs() * GridRate + 999) / 1000);
    state.phase = Phase::Stopping;
    state.elapsed = stopAt = target;
}

struct SensorWaits {
    static constexpr Source sensors[] = {Sound, Vibration, Motion, Wifi, Ble, Thermal, Ncir, Distance, Emf};
    uint32_t last[sizeof(sensors) / sizeof(sensors[0])]{};
    bool fired[sizeof(sensors) / sizeof(sensors[0])]{};

    uint16_t filter(uint16_t hits, uint32_t second, uint32_t wait,
                    const baseline::FloodGuard *fg = nullptr) {
        if (second < 3) return 0;
        const bool multi = (hits & (hits - 1u)) != 0u;
        for (unsigned i = 0; i < sizeof(last) / sizeof(last[0]); ++i) {
            const Source sensor = sensors[i];
            if (!(hits & sensor)) continue;
            // Multi-sensor hits bypass Flood Guard's cooldown multiplier (still obey base wait).
            const uint32_t effWait = (!multi && fg) ? fg->effectiveWait(int(i), wait) : wait;
            if (fired[i] && second < last[i] + effWait) {
                hits &= ~sensor;
            } else {
                last[i] = second;
                fired[i] = true;
            }
        }
        return hits;
    }
};

const char *record(uint32_t highest) {
    reviewCard = hal_storage_card_session();
    if (!reserve(cache) || !reserve(grids, Depth * FastRate) ||
        (wantPhotos && (!photoLock || !reserve(photos, 4))) ||
        (wantAudio && !reserve(pcm, Depth * AudioSlot))) return "Capture needs more memory.";
    const bool temporary = status().temporary;
    legacyId.store(0);
    if (temporary) {
        cache->count = cache->trailCount = 0;
        memset(cache->bins, 255, sizeof(cache->bins));
    }
    if (!temporary && mkdir(Root, 0775) && errno != EEXIST) {
        hal_storage_mark_unmounted();
        return "Check the microSD card.";
    }
    if (status().motionFrames && (freeSpace() < MotionReserve ||
        !reserve(motionImages[0], CurrentReplay.steps) || !reserve(motionImages[1], CurrentReplay.steps) ||
        (GridRate == FastRate && !reserve(motionImages[2], CurrentReplay.steps)) ||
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
    SensorWaits waits;
    bool continuing = false;
    MotionRecording recording{};
    AudioRecording audioRec{};
    PortLevels levels{};
    const uint32_t duration = status().duration;
    for (;;) {
        Session part{};
        part.id = ++highest;
        part.duration = duration ? std::min(logSeconds(), duration - second) : 0;
        uint32_t partSourceCount[9]{};
        uint32_t partGroupCount[6]{};
        FILE *file = nullptr;
        if (temporary) {
            part.id = UINT32_MAX;
            setStart(part);
        } else {
            if (freeSpace() < LogReserve) return "Capture needs 8 MiB of free card space.";
            file = newFile(part);
            if (!file) return "The microSD card failed the write test.";
        }
        bool tareEmfNow = false;
        {
            Guard lock;
            state.id = part.id;
            state.mediaFull = false;
            if (!second) {
                firstPending = 0;
                overflow = false;
                for (auto &slot : pending) slot = {};
                for (auto &slot : motionSlots) slot.tick = UINT32_MAX;
                const bool keepLearned = keepLearnedOnStart;
                keepLearnedOnStart = false;
                clearSensors(keepLearned);
                activeMutedMask = savedRoom.mutedMask;
                preserveMotionBg = keepLearned;
                tareEmfNow = !keepLearned;
                ++generation;
                startUs = esp_timer_get_time();
                if (state.phase == Phase::Starting) state.phase = Phase::Running;
            }
        }
        if (!second) {
            if (tareEmfNow) tab5_grove_ghost_tare_emf();
            tab5_wireless_trigger_full_scan();
        }
        int lastFolder = -1;
        bool done = false;
        const char *error = nullptr;
        while (part.elapsed < logSeconds()) {
            Finding row{};
            float spotHighC = 0;
            uint32_t target, completeTicks;
            bool stoppingNow = false;
            {
                Guard lock;
                const uint64_t ms = elapsedMs();
                target = ms / 1000;
                completeTicks = ms * GridRate > GridTolerance ? (ms * GridRate - GridTolerance) / 1000 : 0;
                if (duration && target >= duration && state.phase == Phase::Running) endSampling(duration);
                if (state.phase == Phase::Stopping) {
                    target = stopAt;
                    completeTicks = stopTick;
                    stoppingNow = true;
                }
                done = state.phase == Phase::Stopping && second >= target;
                if (overflow || target - second > Depth) error = "The microSD card is too slow.";
                if (second < target && !error) {
                    const Interval &sample = pending[second % Depth];
                    if (sample.row.at == second) {
                        row = sample.row;
                        spotHighC = sample.spotHighC;
                    }
                    firstPending = audioRec.file ? std::min(second + 1, audioRec.nextSec) : second + 1;
                }
            }
            if (done || error) break;
            // Drain only complete samples. Leave the current camera step open for a stronger change.
            if (recording.file) recording.drain(std::min(completeTicks, (second + 1) * GridRate));
            if (audioRec.file) {
                if (audioRec.linkedToMotion && !recording.file) {
                    audioRec.linkedToMotion = false;
                    audioRec.endTick = recording.nextTick;
                }
                if (second < target && audioRec.soundExtend && (row.available & Sound) &&
                    (row.db - audioRec.soundBaseDb >= (limits.sound + 1) / 2)) {
                    const uint32_t partEndTick = (second - part.elapsed + logSeconds()) * GridRate;
                    uint32_t extended = std::min(partEndTick, (second + 3) * GridRate);
                    if (duration) extended = std::min(extended, duration * GridRate);
                    if (stoppingNow) extended = std::min(extended, completeTicks);
                    audioRec.endTick = std::max(audioRec.endTick, extended);
                }
                audioRec.drain(target, stoppingNow, recording.file ? recording.nextTick : 0);
                if (second < target) {
                    Guard lock;
                    firstPending = audioRec.file ? std::min(second + 1, audioRec.nextSec) : second + 1;
                }
            }
            if (second == target) {
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            row.at = part.elapsed;
            float thMargin = 0.0f, ncMargin = 0.0f, emfMargin = 0.0f;
            uint16_t mutedMask = 0;
            {
                Guard lock;
                if (second == 2) soundTracker.finalizeSettle();
                thMargin = floodGuard.margin(5);
                ncMargin = floodGuard.margin(6);
                emfMargin = floodGuard.margin(8);
                mutedMask = activeMutedMask;
            }
            levels.check(row, spotHighC, thMargin, ncMargin, emfMargin);
            row.sources &= ~mutedMask;
            row.peak = score(row);
            if (recording.file) row.sources &= ~Motion;
            {
                Guard lock;
                row.sources = waits.filter(row.sources, second, limits.interval, &floodGuard);
            }
            if (continuing && !(mutedMask & Motion) && row.motion >= (limits.motion + 1) / 2)
                row.sources |= Motion;
            if (row.sources || part.elapsed >= 1) continuing = false;
            if (row.sources) {
                {
                    Guard lock;
                    floodGuard.recordFinding(row.sources, second);
                    armedDiag.lastSources = row.sources;
                    armedDiag.floodGuardedMask = floodGuard.guardedMask;
                    for (int i = 0; i < 9; ++i) {
                        if (row.sources & (1u << i)) {
                            ++armedDiag.perSourceCount[i];
                            ++partSourceCount[i];
                            if (second < 30u && ++earlyHitCount[i] >= 3u) {
                                armedDiag.earlyFloodMask |= uint16_t(1u << i);
                            }
                        }
                    }
                    if (row.sources & Sound) ++partGroupCount[0];
                    if (row.sources & Vibration) ++partGroupCount[1];
                    if (row.sources & Motion) ++partGroupCount[2];
                    if (row.sources & (Wifi | Ble)) ++partGroupCount[3];
                    if (row.sources & (Thermal | Ncir)) ++partGroupCount[4];
                    if (row.sources & (Distance | Emf)) ++partGroupCount[5];
                }
                if (temporary) {
                    if (row.sources & Motion) saveGrid(part.id, second, row);
                    cache->indices[cache->count++] = row.at;
                } else if (!status().mediaFull && !saveMedia(part, second, row, lastFolder, recording, audioRec)) {
                    error = "The media write failed.";
                }
                if (audioRec.file) {
                    Guard lock;
                    firstPending = std::min(second + 1, audioRec.nextSec);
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
            if (!error && part.elapsed == logSeconds()) recording.drain(second * GridRate);
            continuing = recording.file != nullptr;
            recording.close();
        }
        if (audioRec.file) {
            if (!error) {
                bool stoppingEnd = false;
                uint32_t finalStopTick = second * GridRate;
                {
                    Guard lock;
                    stoppingEnd = state.phase == Phase::Stopping;
                    if (stoppingEnd) finalStopTick = stopTick;
                }
                if (audioRec.linkedToMotion) {
                    audioRec.linkedToMotion = false;
                    audioRec.endTick = recording.nextTick;
                } else {
                    audioRec.endTick = std::min(audioRec.endTick, finalStopTick);
                }
                audioRec.drain(second + 1, stoppingEnd, 0);
            }
            audioRec.close(false);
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
            SessionNote note{};
            note.id = part.id;
            note.totalFindings = part.findings;
            note.valid = true;
            {
                Guard lock;
                note.floodGuardedMask = floodGuard.guardedMask;
                note.autoAdjustedMask = sessionAutoAdjustedMask;
            }
            if (part.findings > 30u) {
                int best = -1;
                uint32_t bestCnt = 0;
                for (int i = 0; i < 6; ++i) {
                    if (partGroupCount[i] > bestCnt) {
                        bestCnt = partGroupCount[i];
                        best = i;
                    }
                }
                if (best >= 0 && bestCnt * 4u > part.findings * 3u) {
                    note.dominantCount = bestCnt;
                    switch (best) {
                        case 0: note.dominantSource = Sound; break;
                        case 1: note.dominantSource = Vibration; break;
                        case 2: note.dominantSource = Motion; break;
                        case 3: note.dominantSource = (partSourceCount[3] && partSourceCount[4])
                                ? (Wifi | Ble) : (partSourceCount[3] ? Wifi : Ble); break;
                        case 4: note.dominantSource = Thermal | Ncir; break;
                        default: note.dominantSource = Distance | Emf; break;
                    }
                }
            }
            recordSessionNote(note);
        }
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
    uint32_t toRead = std::min(samples, MaxPlaySamples);
#ifdef ESP_PLATFORM
    {
        const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        const uint32_t safeSamples = uint32_t((largest * 9 / 20) / sizeof(int16_t));
        if (safeSamples > 0) toRead = std::min(toRead, safeSamples);
    }
#endif
    if (!toRead) return false;
    int16_t *data = nullptr;
    if (!reserve(data, toRead)) return false;
    out.samples.reset(data);
    while (out.count < toRead) {
        const uint32_t n = std::min<uint32_t>(4096, toRead - out.count);
        if (!mediaCurrent(job) || fread(data + out.count, sizeof(*data), n, file) != n) return false;
        out.count += n;
    }
    if (out.count < samples && fseek(file, 44 + long(samples) * 2, SEEK_SET) != 0) return false;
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

struct OrphanMedia {
    int8_t folder;
    char name[12];
};
constexpr unsigned MaxOrphanMedia = 32;

struct DeletePlan {
    DeletePreview preview;
    uint32_t checksum;
    uint64_t folders;
    bool hasStars;
    bool hasBackupStars;
    bool hasTempStars;
    bool hasTempLog;
    unsigned orphanCount;
    OrphanMedia orphans[MaxOrphanMedia];
};

constexpr const char *Extensions[] = {"GRD", "RGB", "BMP", "WAV"};
constexpr unsigned FileSlots = 3 + ClipParts;
static_assert(FileSlots <= 16);

const char *managedExtension(unsigned slot) {
    return slot < 4 ? Extensions[slot] : clipExtension(slot - 3);
}

struct ClipFiles {
    uint32_t gridCrc;
    uint16_t trigger, fps;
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
        info.st_size <= 0 || info.st_size > 512 + Part * 320) return false;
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
                 (!part || (clip.full && clip.fps == h.fps && clip.trigger == h.trigger && clip.gridCrc == h.gridCrc));
            clip = {h.gridCrc, h.trigger, h.fps, size == sizeof(h) + ClipPartSteps * sizeof(ClipStep)};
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
    } else if (bit == AudioFile && size > 44 && uint64_t(size) <= MaxWavBytes && !(size % 2)) {
        uint8_t header[44];
        audioHeader(header, uint32_t((size - 44) / 2));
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

enum class PathState { Missing, Present, Error };

PathState pathState(const char *path) {
    struct stat info;
    if (fileInfo(path, info) == 0) return PathState::Present;
    return errno == ENOENT ? PathState::Missing : PathState::Error;
}

bool removeIfPresent(const char *path) {
    const PathState st = pathState(path);
    if (st == PathState::Missing) return true;
    if (st == PathState::Error) return false;
    return unlink(path) == 0 || errno == ENOENT;
}

bool parseStarsFile(FILE *file) {
    char line[32];
    while (fgets(line, sizeof(line), file)) {
        char *end = nullptr;
        unsigned long val = strtoul(line, &end, 10);
        if (end == line || (*end != '\n' && *end != '\r' && *end != '\0')) continue;
        if (val < cache->length && cache->rows[val].sources != 0) {
            cache->starred[val >> 3] |= uint8_t(1u << (val & 7u));
        }
    }
    return !ferror(file);
}

bool replaceStarsFile(const char *temp, const char *path, const char *bak) {
    const PathState txtState = pathState(path);
    if (txtState == PathState::Error) {
        unlink(temp);
        hal_storage_mark_unmounted();
        return false;
    }
    bool backedUp = false;
    if (txtState == PathState::Present) {
        if (!removeIfPresent(bak)) {
            unlink(temp);
            hal_storage_mark_unmounted();
            return false;
        }
        if (rename(path, bak) != 0) {
            unlink(temp);
            hal_storage_mark_unmounted();
            return false;
        }
        backedUp = true;
    }
    if (rename(temp, path) != 0) {
        if (backedUp) {
            // Attempt rollback to STARS.TXT; if that also fails, keep STARS.BAK intact for recovery.
            rename(bak, path);
        }
        unlink(temp);
        hal_storage_mark_unmounted();
        return false;
    }
    // Best-effort cleanup of STARS.BAK once the new STARS.TXT is safely in place.
    if (backedUp || pathState(bak) == PathState::Present) {
        unlink(bak);
    }
    return true;
}

bool clearStarsFiles(const char *temp, const char *path, const char *bak) {
    // Delete STARS.TMP and STARS.BAK BEFORE STARS.TXT so a stale backup can never resurrect cleared stars.
    if (!removeIfPresent(temp) || !removeIfPresent(bak) || !removeIfPresent(path)) {
        hal_storage_mark_unmounted();
        return false;
    }
    return true;
}

void loadStars(uint32_t id) {
    memset(cache->starred, 0, sizeof(cache->starred));
    char path[48], bak[48], temp[48];
    sessionPath(id, "STARS.TXT", path);
    sessionPath(id, "STARS.BAK", bak);
    sessionPath(id, "STARS.TMP", temp);

    struct stat txtInfo;
    const bool txtPresent = fileInfo(path, txtInfo) == 0;
    if (!txtPresent && errno != ENOENT) {
        hal_storage_mark_unmounted();
        return;
    }
    const PathState bakState = pathState(bak);
    if (bakState == PathState::Error) {
        hal_storage_mark_unmounted();
        return;
    }
    const bool txtCorruptEmpty = txtPresent && S_ISREG(txtInfo.st_mode) && txtInfo.st_size == 0;

    if (txtPresent && (!txtCorruptEmpty || bakState != PathState::Present)) {
        FILE *file = fopen(path, "rb");
        if (!file) {
            if (errno != ENOENT) hal_storage_mark_unmounted();
            return;
        }
        const bool ok = parseStarsFile(file);
        if (!ok) hal_storage_mark_unmounted();
        fclose(file);
        if (ok) {
            if (bakState == PathState::Present) unlink(bak);
            if (pathState(temp) == PathState::Present) unlink(temp);
        }
        return;
    }

    if (bakState == PathState::Present) {
        FILE *file = fopen(bak, "rb");
        if (!file) {
            if (errno != ENOENT) hal_storage_mark_unmounted();
            return;
        }
        const bool ok = parseStarsFile(file);
        if (!ok) hal_storage_mark_unmounted();
        fclose(file);
        if (ok) {
            // Restore STARS.BAK -> STARS.TXT if possible; keep STARS.BAK untouched if restoration fails.
            if (!txtPresent || unlink(path) == 0) {
                rename(bak, path);
            }
            if (pathState(temp) == PathState::Present) unlink(temp);
        }
        return;
    }

    // Neither STARS.TXT nor STARS.BAK exists; ignore any leftover partial STARS.TMP.
    if (pathState(temp) == PathState::Present) unlink(temp);
}

bool writeStarsSnapshot(uint32_t id, const uint8_t (&bits)[(Part + 7) / 8], uint32_t length) {
    if (!id || id == UINT32_MAX || !mounted()) return false;
    char path[48], temp[48], bak[48];
    sessionPath(id, "STARS.TXT", path);
    sessionPath(id, "STARS.TMP", temp);
    sessionPath(id, "STARS.BAK", bak);
    const uint32_t capped = std::min<uint32_t>(length, Part);
    const uint32_t bytes = (capped + 7u) / 8u;
    bool any = false;
    for (uint32_t i = 0; i < bytes; ++i) {
        const uint8_t mask = (i + 1u == bytes && (capped & 7u))
            ? uint8_t((1u << (capped & 7u)) - 1u)
            : 0xFFu;
        if (bits[i] & mask) {
            any = true;
            break;
        }
    }
    if (!any) {
        // Callers own the storage_epoch bump (exactly once per user-visible change).
        return clearStarsFiles(temp, path, bak);
    }
    FILE *file = fopen(temp, "wb");
    if (!file) {
        hal_storage_mark_unmounted();
        return false;
    }
    bool ok = true;
    char line[16];
    for (uint32_t b = 0; ok && b < bytes; ++b) {
        uint8_t mask = bits[b];
        if (!mask) continue;
        for (unsigned bit = 0; ok && bit < 8; ++bit) {
            if (!(mask & (1u << bit))) continue;
            const uint32_t at = b * 8u + bit;
            if (at >= capped) break;
            const int n = snprintf(line, sizeof(line), "%u\n", unsigned(at));
            ok = n > 0 && writeBytes(file, line, size_t(n));
        }
    }
    ok = finish(file, ok);
    if (!ok) {
        unlink(temp);
        return false;
    }
    return replaceStarsFile(temp, path, bak);
}

bool flushPendingStars() {
    while (true) {
        uint32_t id = 0, len = 0;
        uint64_t gen = 0;
        uint8_t local[(Part + 7) / 8];
        {
            Guard lock;
            starsQueued = false;
            if (!starsDirty) return true;
            // Never apply a pending update to a different card, even one with the same hunt ID.
            if (starsDirtyCard != hal_storage_card_session()) {
                starsDirty = false;
                return true;
            }
            id = starsDirtyId;
            len = starsDirtyLength;
            gen = starsGeneration;
            memcpy(local, starsSnapshot, sizeof(local));
        }
        // Confirm the physical card identity right before writing: a swap that no remount has
        // seen yet bumps the card session here and the pending update is dropped.
        uint64_t sig = 0;
        hal_storage_probe_card(&sig);
        {
            Guard lock;
            if (starsDirtyCard != hal_storage_card_session()) {
                starsDirty = false;
                return true;
            }
        }
        if (!writeStarsSnapshot(id, local, len)) {
            return false;
        }
        // A standalone star write owns exactly one storage_epoch bump.
        hal_storage_bump_epoch();
        Guard lock;
        if (starsGeneration == gen) {
            starsDirty = false;
            return true;
        }
    }
}

bool isManagedMediaFilename(const char *name, int folderIdx, bool old, uint32_t &outSecond, unsigned &outSlot) {
    if (!name || strlen(name) != 9 || name[5] != '.') return false;
    uint32_t sec = 0;
    for (int i = 0; i < 5; ++i) {
        if (name[i] < '0' || name[i] > '9') return false;
        sec = sec * 10u + uint32_t(name[i] - '0');
    }
    if (sec >= Part || (!old && int(sec / 600u) != folderIdx)) return false;
    for (unsigned k = 0; k < FileSlots; ++k) {
        if (old && k >= 4) break;
        if (strcmp(name + 6, managedExtension(k)) == 0) {
            outSecond = sec;
            outSlot = k;
            return true;
        }
    }
    return false;
}

DeleteOutcome missingOr(DeleteOutcome otherwise) {
    return errno == ENOENT || errno == ENOTDIR ? DeleteOutcome::NotFound : otherwise;
}

// Verify the selected hunt/finding against the cached log. On failure `why` classifies the cause.
bool inspectDelete(uint32_t id, uint32_t at, DeletePlan &plan, DeleteOutcome &why, bool staged = false) {
    const bool whole = at == WholeSession;
    const bool old = legacyId.load() == id;
    char path[48];
    struct stat info;
    auto deny = [&](DeleteOutcome o) {
        why = mounted() ? o : DeleteOutcome::NoSd;
        return false;
    };
    why = DeleteOutcome::Ok;
    if (!mounted()) return deny(DeleteOutcome::NoSd);
    if (!whole && !cache->complete) return deny(DeleteOutcome::BadReq);
    if (fileInfo(Root, info)) return deny(missingOr(DeleteOutcome::IoErr));
    if (!S_ISDIR(info.st_mode)) return deny(DeleteOutcome::BadReq);
    sessionPath(id, "", path);
    if (fileInfo(path, info)) return deny(missingOr(DeleteOutcome::IoErr));
    if (!S_ISDIR(info.st_mode)) return deny(DeleteOutcome::NotFound);
    uint32_t entries = 0, folders = 0;
    if (whole && !countEntries(path, entries)) return deny(DeleteOutcome::IoErr);
    logPath(id, path);
    // Any byte change to LOG.CSV since Review read it (or its removal) means the request is stale.
    if (!sameLog(path, cache->logCrc)) return deny(DeleteOutcome::Stale);
    if (fileInfo(path, info)) return deny(DeleteOutcome::IoErr);
    plan.preview = {id, at, whole ? 1u : 0u, 0};
    plan.checksum = crc(&info.st_ino, sizeof(info.st_ino), cache->logCrc);
    plan.checksum = crc(&info.st_dev, sizeof(info.st_dev), plan.checksum);
    plan.checksum = crc(&info.st_mtime, sizeof(info.st_mtime), plan.checksum);

    if (whole) {
        auto checkAuxFile = [&](const char *name, bool &flag, off_t maxSize) -> bool {
            sessionPath(id, name, path);
            if (fileInfo(path, info) == 0) {
                if (!S_ISREG(info.st_mode) || info.st_size < 0 || info.st_size > maxSize) return false;
                flag = true;
                ++plan.preview.files;
                plan.checksum = crc(path, strlen(path), plan.checksum);
                plan.checksum = crc(&info.st_size, sizeof(info.st_size), plan.checksum);
                plan.checksum = crc(&info.st_mtime, sizeof(info.st_mtime), plan.checksum);
            } else if (errno != ENOENT) {
                return false;
            }
            return true;
        };
        if (!checkAuxFile("STARS.TXT", plan.hasStars, 65536)) return deny(DeleteOutcome::BadReq);
        if (!checkAuxFile("STARS.BAK", plan.hasBackupStars, 65536)) return deny(DeleteOutcome::BadReq);
        if (!checkAuxFile("STARS.TMP", plan.hasTempStars, 65536)) return deny(DeleteOutcome::BadReq);

        if (!cache->complete) {
            if (!checkAuxFile("LOG.TMP", plan.hasTempLog, 512 + Part * 320)) return deny(DeleteOutcome::BadReq);
        }
    } else {
        sessionPath(id, "LOG.TMP", path);
        if (!staged && !absent(path)) return deny(DeleteOutcome::BadReq);
        sessionPath(id, "LOG.BAK", path);
        if (!absent(path)) return deny(DeleteOutcome::BadReq);
    }

    if (!old) {
        const uint32_t maxFolder = (!cache->complete && whole)
            ? std::min<uint32_t>(Part / 600, cache->length / 600 + 2)
            : (cache->length + 599) / 600;
        for (uint32_t i = 0; i < maxFolder; ++i) {
            if (!whole && i != at / 600) continue;
            mediaFolder(id, i * 600, path);
            if (fileInfo(path, info)) {
                if (errno == ENOENT) continue;
                return deny(DeleteOutcome::IoErr);
            }
            if (!S_ISDIR(info.st_mode)) return deny(DeleteOutcome::BadReq);
            if (whole && !countEntries(path, entries)) return deny(DeleteOutcome::IoErr);
            plan.folders |= uint64_t(1) << i;
            ++folders;
        }
    }
    // Generate each path from a verified log row. Never use a directory entry as a deletion path
    // unless cleaning an interrupted session's verified %05u.<EXT> GhostTrap media file.
    for (int i = 0; i < cache->count; ++i) {
        const uint32_t second = cache->indices[i];
        if (!whole && second != at) continue;
        ++plan.preview.findings;
        cache->remove[i] = 0;
        if (!old && !(plan.folders & (uint64_t(1) << (second / 600)))) continue;
        ClipFiles clip{};
        for (unsigned k = 0; k < FileSlots; ++k) {
            if (k >= 4 && !clip.full && cache->complete) break;
            const unsigned bit = 1u << k;
            if (k < 4 && (!(bit & cache->recorded[i]) || (old && bit == ColorFile))) continue;
            filePath(id, second, managedExtension(k), path);
            if (fileInfo(path, info)) {
                if (errno == ENOENT && k >= 4) break;
                if (errno == ENOENT) continue;
                return deny(DeleteOutcome::IoErr);
            }
            if (!S_ISREG(info.st_mode) || info.st_size < 0) return deny(DeleteOutcome::BadReq);
            const bool validFile = knownMedia(path, id, second, k, info.st_size,
                                              cache->remove[i] & GridFile, clip, plan.checksum);
            if (!validFile && cache->complete) return deny(DeleteOutcome::BadReq);
            cache->remove[i] |= bit;
            ++plan.preview.files;
            plan.checksum = crc(path, strlen(path), plan.checksum);
            plan.checksum = crc(&info.st_size, sizeof(info.st_size), plan.checksum);
            plan.checksum = crc(&info.st_mtime, sizeof(info.st_mtime), plan.checksum);
            plan.checksum = crc(&info.st_ino, sizeof(info.st_ino), plan.checksum);
        }
        if ((i & 31) == 31) vTaskDelay(1);
    }

    /* For interrupted hunts, power loss can occur after saveMedia() writes Mxx/%05u.<EXT> before writeRow()
     * flushes that row to LOG.CSV. Account ONLY for strictly formatted regular GhostTrap media files. */
    if (whole && !cache->complete) {
        auto scanOrphansInFolder = [&](int folderIdx, const char *folderPath) -> bool {
            DIR *dir = opendir(folderPath);
            if (!dir) return false;
            errno = 0;
            while (dirent *entry = readdir(dir)) {
                const char *nm = entry->d_name;
                if (!strcmp(nm, ".") || !strcmp(nm, "..")) continue;
                if (old && (!strcmp(nm, "LOG.CSV") || !strcmp(nm, "STARS.TXT") ||
                            !strcmp(nm, "STARS.BAK") || !strcmp(nm, "STARS.TMP") ||
                            !strcmp(nm, "LOG.TMP"))) continue;
                uint32_t sec = 0;
                unsigned slot = 0;
                if (!isManagedMediaFilename(nm, folderIdx, old, sec, slot)) {
                    closedir(dir);
                    return false;
                }
                bool alreadyTracked = false;
                for (int i = 0; i < cache->count; ++i) {
                    if (cache->indices[i] == sec && (cache->remove[i] & (1u << slot))) {
                        alreadyTracked = true;
                        break;
                    }
                }
                if (alreadyTracked) continue;
                char fullPath[64];
                snprintf(fullPath, sizeof(fullPath), "%s/%.9s", folderPath, nm);
                struct stat finfo;
                if (fileInfo(fullPath, finfo) || !S_ISREG(finfo.st_mode) || finfo.st_size < 0 ||
                    plan.orphanCount >= MaxOrphanMedia) {
                    closedir(dir);
                    return false;
                }
                OrphanMedia &om = plan.orphans[plan.orphanCount++];
                om.folder = int8_t(folderIdx);
                memset(om.name, 0, sizeof(om.name));
                strncpy(om.name, nm, sizeof(om.name) - 1);
                ++plan.preview.files;
                plan.checksum = crc(fullPath, strlen(fullPath), plan.checksum);
                plan.checksum = crc(&finfo.st_size, sizeof(finfo.st_size), plan.checksum);
                plan.checksum = crc(&finfo.st_mtime, sizeof(finfo.st_mtime), plan.checksum);
                plan.checksum = crc(&finfo.st_ino, sizeof(finfo.st_ino), plan.checksum);
            }
            const int err = errno;
            return closedir(dir) == 0 && !err;
        };

        if (old) {
            sessionPath(id, "", path);
            if (!scanOrphansInFolder(-1, path)) return deny(DeleteOutcome::BadReq);
        } else {
            for (uint32_t i = 0; i < Part / 600; ++i) {
                if (!(plan.folders & (uint64_t(1) << i))) continue;
                mediaFolder(id, i * 600, path);
                if (!scanOrphansInFolder(int(i), path)) return deny(DeleteOutcome::BadReq);
            }
        }
    }

    plan.checksum = crc(&plan.folders, sizeof(plan.folders), plan.checksum);
    if (!mounted()) return deny(DeleteOutcome::NoSd);
    // A count mismatch indicates a file or directory outside the log.
    if (whole) {
        if (entries != folders + plan.preview.files) return deny(DeleteOutcome::BadReq);
    } else if (plan.preview.findings != 1) {
        return deny(plan.preview.findings == 0 ? DeleteOutcome::NotFound : DeleteOutcome::BadReq);
    }
    return true;
}

bool copyLog(FILE *from, FILE *to, uint32_t at, uint32_t &sum) {
    char line[512];
    LogColumns cols = LogColumns::Base16;
    unsigned version = 1;
    for (int i = 0; i < 2; ++i) {
        if (!fgets(line, sizeof(line), from) || !writeBytes(to, line, strlen(line))) return false;
        if (!i) {
            if (sscanf(line, "GT%1u,", &version) != 1) return false;
        } else if (!parseColumnHeader(line, version, cols)) {
            return false;
        }
        sum = crc(line, strlen(line), sum);
    }
    uint32_t findings = 0;
    for (uint32_t i = 0; i < cache->length; ++i) {
        Finding row{};
        uint32_t count;
        if (!fgets(line, sizeof(line), from) || !decode(line, row, count, cols) || row.at != i) return false;
        if (i == at) {
            if (!row.sources) return false;
            row.sources = 0;
            row.trail = row.photo = row.audio = false;
        }
        if (row.sources) ++findings;
        if (count != findings + (i >= at) || !writeRow(to, row, findings, cols, &sum)) return false;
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
    const bool wasMounted = mounted();
    bool ok = to && finish(to, copyLog(from, to, at, sum), false);
    if (fd >= 0 && !to) close(fd);
    ok = fclose(from) == 0 && ok && sameLog(temp, sum);
    if (!ok) {
        if (fd >= 0 && wasMounted) unlink(temp);
        hal_storage_mark_unmounted();
    }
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
            if (!mounted() || unlink(path)) {
                if (mounted()) hal_storage_mark_unmounted();
                return false;
            }
        }
        if ((i & 31) == 31) vTaskDelay(1);
    }
    if (whole) {
        for (unsigned i = 0; i < plan.orphanCount; ++i) {
            const auto &om = plan.orphans[i];
            if (om.folder < 0) {
                sessionPath(preview.id, om.name, path);
            } else {
                char folder[32];
                mediaFolder(preview.id, uint32_t(om.folder) * 600u, folder);
                snprintf(path, sizeof(path), "%s/%s", folder, om.name);
            }
            if (!mounted() || unlink(path)) {
                if (mounted()) hal_storage_mark_unmounted();
                return false;
            }
        }
        for (uint32_t i = 0; i < Part / 600; ++i) {
            if (!(plan.folders & (uint64_t(1) << i))) continue;
            mediaFolder(preview.id, i * 600, path);
            if (!mounted() || rmdir(path)) {
                if (mounted()) hal_storage_mark_unmounted();
                return false;
            }
        }
    }
    return true;
}

// Returns Ok once the selection is fully committed (media, LOG.CSV and STARS.TXT); otherwise the
// failure class. `starsFailed` reports a STARS.TXT update that failed AFTER the new LOG.CSV was
// installed and the media removed: the updated log stays in place so Review recovers.
DeleteOutcome eraseSelection(const DeletePlan &plan, bool &starsFailed) {
    starsFailed = false;
    auto ioFail = []() { return mounted() ? DeleteOutcome::IoErr : DeleteOutcome::NoSd; };
    const auto &preview = plan.preview;
    char log[48], temp[48], backup[48], aux[48];
    logPath(preview.id, log);
    if (preview.at == WholeSession) {
        if (!removeMedia(plan)) return ioFail();
        auto unlinkAux = [&](bool present, const char *name) -> bool {
            if (!present) return true;
            sessionPath(preview.id, name, aux);
            if (!mounted() || unlink(aux)) {
                if (mounted()) hal_storage_mark_unmounted();
                return false;
            }
            return true;
        };
        if (!unlinkAux(plan.hasTempStars, "STARS.TMP") ||
            !unlinkAux(plan.hasBackupStars, "STARS.BAK") ||
            !unlinkAux(plan.hasStars, "STARS.TXT") ||
            !unlinkAux(plan.hasTempLog, "LOG.TMP")) {
            return ioFail();
        }
        sessionPath(preview.id, "", temp);
        const bool ok = sameLog(log, cache->logCrc) && !unlink(log) && !rmdir(temp);
        if (ok) {
            Guard lock;
            if (starsDirty && starsDirtyId == preview.id) starsDirty = false;
        }
        if (!ok && mounted()) hal_storage_mark_unmounted();
        return ok ? DeleteOutcome::Ok : ioFail();
    }
    sessionPath(preview.id, "LOG.TMP", temp);
    sessionPath(preview.id, "LOG.BAK", backup);
    uint32_t sum = 0;
    if (!stageLog(log, temp, preview.at, sum)) return ioFail();
    // The card can change during a long rewrite. Verify the selected files again before either rename.
    DeletePlan current{};
    DeleteOutcome why = DeleteOutcome::Ok;
    if (!inspectDelete(preview.id, preview.at, current, why, true) || current.checksum != plan.checksum) {
        if (sameLog(temp, sum)) unlink(temp);
        if (why == DeleteOutcome::Ok) why = DeleteOutcome::Stale;
        return mounted() ? why : DeleteOutcome::NoSd;
    }
    if (!sameLog(temp, sum) || rename(log, backup)) {
        if (sameLog(temp, sum)) unlink(temp);
        return ioFail();
    }
    if (rename(temp, log)) {
        if (mounted() && absent(log) && !rename(backup, log) && sameLog(temp, sum)) unlink(temp);
        return ioFail();
    }
    // A failed log installation must leave all original media in place.
    if (!sameLog(log, sum) || !removeMedia(plan)) {
        if (mounted() && absent(temp) && !rename(log, temp) && !rename(backup, log) && sameLog(temp, sum))
            unlink(temp);
        return ioFail();
    }
    if (!sameLog(backup, cache->logCrc) || unlink(backup)) return ioFail();
    if (preview.at < cache->length && (cache->starred[preview.at >> 3] & (1u << (preview.at & 7u)))) {
        cache->starred[preview.at >> 3] &= ~uint8_t(1u << (preview.at & 7u));
        const bool wasMounted = mounted();
        if (!writeStarsSnapshot(preview.id, cache->starred, cache->length)) {
            // Keep the updated LOG.CSV (loadStars() ignores stars on deleted rows) and retry the
            // star update only on this same card; never report success.
            Guard lock;
            starsDirty = true;
            starsDirtyId = preview.id;
            starsDirtyLength = cache->length;
            starsDirtyCard = hal_storage_card_session();
            ++starsGeneration;
            memcpy(starsSnapshot, cache->starred, sizeof(starsSnapshot));
            starsFailed = true;
            return wasMounted ? DeleteOutcome::IoErr : DeleteOutcome::NoSd;
        }
    }
    return DeleteOutcome::Ok;
}

void processDelete(const Request &request) {
    const bool preview = request.command == Command::Preview;
    const bool whole = request.at == WholeSession;
    DeletePlan plan{};
    const char *error = nullptr;
    DeleteOutcome outcome = DeleteOutcome::Ok;
    if (!inspectDelete(request.id, request.at, plan, outcome)) {
        error = outcome == DeleteOutcome::Stale ? "The files changed. Check the session again."
                                                : "Cannot verify the session. Check the card and files.";
    } else if (!preview) {
        if (plan.checksum != request.token) {
            outcome = DeleteOutcome::Stale;
            error = "The files changed. Check the session again.";
        } else {
            bool starsFailed = false;
            outcome = eraseSelection(plan, starsFailed);
            // The single storage_epoch bump for this commit attempt (media + LOG.CSV + STARS.TXT).
            hal_storage_bump_epoch();
            if (outcome != DeleteOutcome::Ok) {
                error = starsFailed ? "Finding deleted but bookmarks failed. Check the card."
                        : outcome == DeleteOutcome::Stale ? "The files changed. Check the session again."
                        : "Deletion stopped. Check the card and refresh Review.";
            } else {
                hal_storage_refresh_space();
                if (whole) {
                    uint32_t highest;
                    if (!scan(highest)) error = "Review could not refresh the session list.";
                } else if (!selectSession(request.id)) error = "Review could not read the updated log.";
            }
        }
    }
    Guard lock;
    state.loading = false;
    if (preview) {
        if (request.token != deleteSequence) return;
        deleteOutcome = outcome;
        if (!error) {
            prepared = plan.preview;
            preparedCrc = plan.checksum;
        }
    } else if (whole || error) {
        deleteOutcome = outcome;
        state.selected = 0;
        if (error) sessionTotal = 0;
    } else {
        deleteOutcome = outcome;
        if (request.id == state.id && state.findings) --state.findings;
    }
    if (error) snprintf(state.error, sizeof(state.error), "%s", error);
}

void processDeleteAll() {
    uint32_t deleted = 0;
    uint32_t failed = 0;
    DeleteOutcome lastOutcome = DeleteOutcome::None;
    bool notesChanged = false;

    if (!mounted()) {
        lastOutcome = DeleteOutcome::NoSd;
        Guard lock;
        state.selected = 0;
        state.loading = false;
        sessionTotal = 0;
        deleteAllState.running = false;
        deleteAllState.done = true;
        deleteAllState.lastOutcome = lastOutcome;
        snprintf(state.error, sizeof(state.error), "Check the microSD card.");
        return;
    }

    constexpr int MaxCandidates = 256;
    uint32_t ids[MaxCandidates]{};
    int validCount = 0;
    DIR *dir = opendir(Root);
    if (!dir) {
        lastOutcome = (errno == ENOENT) ? DeleteOutcome::Ok : (mounted() ? DeleteOutcome::IoErr : DeleteOutcome::NoSd);
        if (errno != ENOENT) hal_storage_mark_unmounted();
    } else {
        uint32_t rawIds[MaxCandidates]{};
        int rawN = 0;
        errno = 0;
        while (dirent *entry = readdir(dir)) {
            const char *name = entry->d_name;
            if (strlen(name) != 8 || strspn(name, "0123456789") != 8) continue;
            const uint32_t id = strtoul(name, nullptr, 10);
            if (!id) continue;
            int i = rawN;
            while (i && rawIds[i - 1] < id) {
                if (i < MaxCandidates) rawIds[i] = rawIds[i - 1];
                --i;
            }
            if (i < MaxCandidates) rawIds[i] = id;
            if (rawN < MaxCandidates) ++rawN;
        }
        const int dirErr = errno;
        closedir(dir);
        if (dirErr) {
            hal_storage_mark_unmounted();
            lastOutcome = DeleteOutcome::NoSd;
        } else {
            for (int i = 0; i < rawN; ++i) {
                Session s{};
                s.id = rawIds[i];
                if (readLog(s, false)) ids[validCount++] = rawIds[i];
            }
        }
    }

    {
        Guard lock;
        deleteAllState.totalCount = uint32_t(validCount);
        deleteAllState.deletedCount = 0;
        deleteAllState.failedCount = 0;
    }

    for (int i = 0; i < validCount; ++i) {
        const uint32_t id = ids[i];
        if (!mounted()) {
            failed += uint32_t(validCount - i);
            lastOutcome = DeleteOutcome::NoSd;
            break;
        }
        DeleteOutcome outcome = DeleteOutcome::Ok;
        DeletePlan plan{};
        if (!selectSession(id)) {
            outcome = mounted() ? DeleteOutcome::IoErr : DeleteOutcome::NoSd;
            ++failed;
            lastOutcome = outcome;
        } else if (!inspectDelete(id, WholeSession, plan, outcome)) {
            ++failed;
            lastOutcome = outcome;
        } else {
            bool starsFailed = false;
            outcome = eraseSelection(plan, starsFailed);
            if (outcome == DeleteOutcome::Ok) {
                ++deleted;
                Guard lock;
                for (int k = 0; k < MaxSessionNotes; ++k) {
                    if (savedNotes.entries[k].valid && savedNotes.entries[k].id == id) {
                        savedNotes.entries[k] = {};
                        notesChanged = true;
                    }
                }
            } else {
                ++failed;
                lastOutcome = outcome;
            }
        }
        {
            Guard lock;
            deleteAllState.deletedCount = deleted;
            deleteAllState.failedCount = failed;
            deleteAllState.lastOutcome = lastOutcome;
        }
        if (outcome == DeleteOutcome::NoSd || !mounted()) {
            const int remaining = validCount - (i + 1);
            if (remaining > 0) failed += uint32_t(remaining);
            lastOutcome = DeleteOutcome::NoSd;
            break;
        }
        vTaskDelay(1);
    }

    if (deleted > 0) {
        hal_storage_bump_epoch();
    }
    if (notesChanged) {
        PersistedNotes copy;
        {
            Guard lock;
            copy = savedNotes;
        }
        saveNotesToNvsLocked(copy);
    }
    if (mounted()) {
        hal_storage_refresh_space();
        uint32_t highest = 0;
        scan(highest);
    }

    if (failed == 0 && lastOutcome == DeleteOutcome::None) {
        lastOutcome = DeleteOutcome::Ok;
    }

    Guard lock;
    state.selected = 0;
    state.loading = false;
    if (!mounted()) sessionTotal = 0;
    deleteAllState.deletedCount = deleted;
    deleteAllState.failedCount = failed;
    deleteAllState.lastOutcome = lastOutcome;
    deleteAllState.running = false;
    deleteAllState.done = true;
    if (lastOutcome == DeleteOutcome::NoSd || !mounted()) {
        snprintf(state.error, sizeof(state.error), "Card disconnected during Delete All.");
    }
}

void worker(void *) {
    Request request;
    static ClipReader reader;
    while (true) {
        if (xQueueReceive(requests, &request, portMAX_DELAY) != pdTRUE) continue;
        if (request.command == Command::Stars) {
            StorageIoGuard ioLock;
            flushPendingStars();
            continue;
        }
        if (request.command == Command::Page) {
            StorageIoGuard ioLock;
            reader.load(request);
            continue;
        }
        {
            StorageIoGuard ioLock;
            reader.close();
            if (request.command == Command::Replay) {
                readReplay(request.id);
                continue;
            }
            if (request.command == Command::Media) {
                readMedia();
                continue;
            }
            flushPendingStars();
            if (request.command == Command::Preview || request.command == Command::Delete) {
                processDelete(request);
                continue;
            }
            if (request.command == Command::DeleteAll) {
                processDeleteAll();
                continue;
            }
        }
        const char *error = nullptr;
        uint32_t highest = 0;
        if (request.command == Command::Start && status().temporary) {
            error = record(0);
        } else {
            {
                StorageIoGuard ioLock;
                if (request.command == Command::List) {
                    // Presence AND identity: a swapped card is unmounted here and remounted below.
                    uint64_t sig = 0;
                    hal_storage_probe_card(&sig);
                }
                bool remounted = false;
                if (!tab5_storage_get_state()->sd_mounted) {
                    remounted = tab5_storage_remount_sd();
                }
                if (tab5_storage_get_state()->sd_mounted) {
                    flushPendingStars();
                }
                if (!tab5_storage_get_state()->sd_mounted) {
                    error = "Check the microSD card.";
                } else if (request.command == Command::Open) {
                    bool inList = false;
                    for (int i = 0; i < sessionTotal; ++i) {
                        if (sessions[i].id == request.id) {
                            inList = true;
                            break;
                        }
                    }
                    if (!inList) scan(highest);
                    if (!selectSession(request.id)) {
                        if (!remounted && !tab5_storage_get_state()->sd_mounted &&
                            tab5_storage_remount_sd() && scan(highest) && selectSession(request.id)) {
                            error = nullptr;
                        } else {
                            error = tab5_storage_get_state()->sd_mounted
                                ? "Review could not read the log."
                                : "Check the microSD card.";
                        }
                    }
                } else if (!scan(highest)) {
                    if (!remounted && !tab5_storage_get_state()->sd_mounted &&
                        tab5_storage_remount_sd() && scan(highest)) {
                        error = nullptr;
                    } else {
                        error = "Check the microSD card.";
                    }
                }
            }
            if (!error && request.command == Command::Start) {
                /* StorageIoGuard above already flushed stars & closed any cached USB SD handle,
                 * and busy==true prevents any new USB SD access for the duration of record(). */
                hal_storage_bump_epoch();
                error = record(highest);
                hal_storage_bump_epoch();
                if (tab5_storage_get_state()->sd_mounted) {
                    hal_storage_refresh_space();
                }
            }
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

bool begin(uint32_t seconds, bool photosEnabled, bool audioEnabled, bool motionFrames,
           bool temporary, bool keepLearned) {
    if (accessories::busy()) return false;
    {
        Guard lock;
        if (state.loading || busy.load() || deleteAllState.running) return false;
        if (!keepLearned) {
            learnState = {};
            for (int i = 0; i < ChCount; ++i) pendingLearnMargin[i] = 0.0f;
            pendingLearnAdjustedMask = 0;
        }
        keepLearnedOnStart = keepLearned;
        busy.store(true);
        state = {};
        state.phase = Phase::Starting;
        state.duration = seconds;
        state.temporary = temporary;
        state.motionFrames = motionFrames;
        GridRate = motionFrames && savedOptions.bright30 ? FastRate : CurrentReplay.fps;
        wantPhotos = photosEnabled;
        wantAudio = audioEnabled;
        stopAt = stopTick = 0;
    }
    cancelMedia();
    cancelDelete();
    hal_usb_notify_capture_start();
    return send({Command::Start, 0});
}

} // namespace

void init() {
    if (requests) return;
    {
        Guard lock;
        rfTracker[0].reset(false);
        rfTracker[1].reset(true);
    }
    Preferences prefs;
    if (prefs.begin("ghosttrap", true)) {
        const uint8_t bits = prefs.getUChar(OptionsKey, optionBits({}));
        if (!(bits & ~(MotionBit | PhotoBit | SoundBit | FastBit | FahrenheitBit))) {
            Guard lock;
            savedOptions = {bool(bits & MotionBit), bool(bits & PhotoBit), bool(bits & SoundBit),
                            bool(bits & FastBit),
                            bool(bits & FahrenheitBit)};
        }
        Thresholds saved;
        if (prefs.getBytes("limits1", &saved, sizeof(saved)) == sizeof(saved) && validLimits(saved)) {
            Guard lock;
            limits = saved;
        }
        PersistedRoom rawRoom{};
        if (prefs.getBytes(RoomKey, &rawRoom, sizeof(rawRoom)) == sizeof(rawRoom) &&
            rawRoom.version == 1 && rawRoom.preset <= uint8_t(RoomPreset::Custom)) {
            Guard lock;
            savedRoom.preset = RoomPreset(rawRoom.preset);
            savedRoom.mutedMask = rawRoom.mutedMask & 511u;
            savedRoom.autoQuiet = (rawRoom.flags & 1u) != 0;
            savedRoom.learnOnArm = (rawRoom.flags & 2u) != 0;
        }
        PersistedNotes rawNotes{};
        if (prefs.getBytes(NotesKey, &rawNotes, sizeof(rawNotes)) == sizeof(rawNotes) &&
            rawNotes.version == 1 && rawNotes.head < MaxSessionNotes && rawNotes.count <= MaxSessionNotes) {
            Guard lock;
            savedNotes = rawNotes;
        }
        prefs.end();
    }
    // Reserve one slot each for replay, page, media, and session commands.
    requests = xQueueCreate(4, sizeof(Request));
    photoLock = xSemaphoreCreateMutex();
    // The ESP32-P4 photo path uses more than 10 KiB through snprintf.
    // Keep space for the task context, stack guard, and nested library calls.
    // SD writes can poll between sectors. Keep this work off the camera and audio core.
    if (requests && xTaskCreatePinnedToCore(worker, "tab5_card", 16384, nullptr, 1, nullptr, 1) != pdPASS) {
        vQueueDelete(requests);
        requests = nullptr;
    }
    refresh();
}

bool start(uint32_t seconds, bool photosEnabled, bool audioEnabled, bool motionFrames) {
    return begin(seconds, photosEnabled, audioEnabled, motionFrames, false, false);
}

bool testSensors() {
    return begin(60, false, false, false, true, false);
}

static void stopLocked() {
    if (state.phase == Phase::Starting) endSampling(0);
    else if (state.phase == Phase::Running) {
        uint32_t end = (elapsedMs() + 999) / 1000;
        if (state.duration) end = std::min(end, state.duration);
        endSampling(end);
    }
}

void stop() {
    Guard lock;
    stopLocked();
}

void batterySample(int percent, int currentMa, bool charging) {
    // Use the Tab5 INA226 discharge threshold. USB detection alone misses wall chargers.
    if (percent < 0 || percent > 2 || currentMa >= -10 || charging) return;
    Guard lock;
    if (state.temporary || state.phase != Phase::Running) return;
    state.lowBatteryStop = true;
    stopLocked();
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
        if (state.temporary && id != UINT32_MAX) state = {};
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

int cachedSessionCount() {
    Guard lock;
    return sessionTotal;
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
    return out.available != 0 || out.readings.any();
}

bool isStarred(uint32_t at) {
    Guard lock;
    return reviewReady() && at < cache->length && cache->rows[at].sources != 0 &&
           (cache->starred[at >> 3] & (1u << (at & 7u))) != 0;
}

bool setStarred(uint32_t at, bool starred) {
    bool queueNow = false;
    uint32_t sessionId = 0;
    {
        Guard lock;
        if (!reviewReady() || at >= cache->length || !cache->rows[at].sources) return false;
        const uint8_t bit = uint8_t(1u << (at & 7u));
        if (starred) cache->starred[at >> 3] |= bit;
        else cache->starred[at >> 3] &= ~bit;
        if (state.temporary) return true;
        starsDirty = true;
        starsDirtyId = state.selected;
        starsDirtyLength = cache->length;
        starsDirtyCard = reviewCard.load();
        ++starsGeneration;
        memcpy(starsSnapshot, cache->starred, sizeof(starsSnapshot));
        if (!starsQueued) {
            starsQueued = true;
            queueNow = true;
            sessionId = state.selected;
        }
    }
    if (queueNow) {
        const Request req{Command::Stars, sessionId};
        if (!requests || xQueueSend(requests, &req, 0) != pdTRUE) {
            Guard lock;
            starsQueued = false;
        }
    }
    return true;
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
        deleteOutcome = DeleteOutcome::None;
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
        deleteOutcome = DeleteOutcome::None;
    }
    cancelMedia();
    return send({Command::Delete, id, at, token});
}

DeleteOutcome lastDeleteOutcome() {
    Guard lock;
    return deleteOutcome;
}

void cancelDelete() {
    Guard lock;
    ++deleteSequence;
    prepared = {};
}

bool startDeleteAllSessions() {
    if (accessories::busy() || tab5_usb_diag_muted() || !mounted()) return false;
    {
        Guard lock;
        if (busy.load() || state.loading || learnState.phase != LearnPhase::Idle ||
            deleteAllState.running || sessionTotal <= 0) return false;
        state.selected = 0;
        state.loading = true;
        state.error[0] = 0;
        deleteAllState = {};
        deleteAllState.running = true;
        deleteAllState.totalCount = uint32_t(sessionTotal);
    }
    cancelMedia();
    cancelDelete();
    if (!send({Command::DeleteAll, 0})) {
        Guard lock;
        deleteAllState.running = false;
        deleteAllState.done = true;
        deleteAllState.lastOutcome = DeleteOutcome::IoErr;
        return false;
    }
    return true;
}

DeleteAllStatus deleteAllStatus() {
    Guard lock;
    return deleteAllState;
}

void clearDeleteAllStatus() {
    Guard lock;
    if (!deleteAllState.running) deleteAllState = {};
}

bool selectedLogCrc(uint32_t id, uint32_t &outCrc, bool &outComplete) {
    Guard lock;
    if (!reviewReady() || state.temporary || state.selected != id || !cache) return false;
    outCrc = cache->logCrc;
    outComplete = cache->complete;
    return true;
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
                out = {int(clip.steps), int(clip.fps), int(clip.trigger), true, true, 0, int(clip.steps - 1)};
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
    const Trail &trail = cache->trails[state.temporary ? cache->testTrail[index] : loadedSlot];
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
