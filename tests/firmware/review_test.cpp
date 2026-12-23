#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <string>
#include <vector>

constexpr int MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
static bool failAllocation;
static void *heap_caps_malloc(size_t size, int) { return failAllocation ? nullptr : malloc(size); }
#include "ui_review.cpp"

static struct {
    bool running, temporary, loading, pending, changed, failed, quiet, removedHunt;
    int confirmed;
    int sessionCountOverride = -1;
    uint32_t removedAt = UINT32_MAX;
    uint64_t starredMask = 0;
    capture::DeletePreview preview;
    capture::Thresholds limits{};
    capture::LearnPhase learnPhase = capture::LearnPhase::Idle;
    capture::SessionNote note{};
    capture::DeleteAllStatus delAll{};
    int deleteAllStarts = 0;
    int deleteAllClears = 0;
    bool deleteAllReject = false;
    bool tripwireArmed = false;
    int tripwireDisarms = 0;
    gtx::BannerState usbBanner = gtx::BannerState::Hidden;
    bool usbModal = false;
} card;

static uint32_t nowMs;
static bool holdReplay, legacyLog, cameraFrames;
static int16_t audioLeadOverride = 250;
static capture::Replay recording;
static int loadingStep = -1, fetchedStep = -1, firstImage;
static int requestedStep, currentIndex, frameDraws;
static std::vector<std::string> labels;
static bool contains(const char *text) {
    for (const auto &s : labels)
        if (s.find(text) != std::string::npos) return true;
    return false;
}

int16_t g_fb_w = 1280, g_fb_h = 720;
constexpr int ScreenPixels = TAB5_SCREEN_W * TAB5_SCREEN_H;
constexpr uint16_t Guard = 0xf81f;
static uint16_t screen[ScreenPixels + 2];
uint16_t *bm_gfx_fb() { return screen + 1; }
UiGhostPalette g_pal{};
bool ui_is_night_red() { return false; }
const tab5_grove_ghost_state_t *tab5_grove_ghost_get_state() {
    static tab5_grove_ghost_state_t g{};
    g.tripwire_armed = card.tripwireArmed;
    return &g;
}
void tab5_grove_ghost_arm_tripwire(bool arm) {
    if (!arm && card.tripwireArmed) ++card.tripwireDisarms;
    card.tripwireArmed = arm;
}
UiUsbBannerSnapshot ui_usb_banner_get_state(void) {
    UiUsbBannerSnapshot s{};
    s.state = card.usbBanner;
    return s;
}
bool ui_usb_banner_modal_active(void) { return card.usbModal; }
void ui_draw_gauge_bar(int16_t x, int16_t y, int16_t w, int16_t h, float, uint16_t, uint16_t) {
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= g_fb_w && y + h <= g_fb_h);
}
bool ui_rect_tapped(const UiRect &r, const tab5_touch_state_t *touch, int16_t pad) {
    if (!touch) return false;
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const auto &pt = touch->points[i];
        if (pt.valid && pt.just_pressed && r.contains_padded(pt.x, pt.y, pad)) return true;
    }
    return touch->primary_just_pressed && r.contains_padded(touch->primary_x, touch->primary_y, pad);
}
bool ui_rect_held(const UiRect &r, const tab5_touch_state_t *touch, int16_t *out_x, int16_t *out_y, int16_t pad) {
    if (!touch || !touch->primary_down) return false;
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const auto &pt = touch->points[i];
        if (pt.valid && pt.pressed && r.contains_padded(pt.x, pt.y, pad)) {
            if (out_x) *out_x = pt.x;
            if (out_y) *out_y = pt.y;
            return true;
        }
    }
    if (r.contains_padded(touch->primary_x, touch->primary_y, pad)) {
        if (out_x) *out_x = touch->primary_x;
        if (out_y) *out_y = touch->primary_y;
        return true;
    }
    return false;
}
void ui_trace_icon(TraceIcon, int, int, uint16_t, uint16_t) {}
uint32_t tab5_hal_millis() { return nowMs; }
void tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h) {
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= g_fb_w && y + h <= g_fb_h);
}
void tab5_fb_mark_all_dirty() {}
void bm_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    if (view != View::Motion) return;
    assert(x >= 0 && y >= 0 && w >= 0 && h >= 0 && x + w <= g_fb_w && y + h <= g_fb_h);
    for (int row = y; row < y + h; ++row)
        std::fill_n(bm_gfx_fb() + row * g_fb_w + x, w, color);
}
void bm_draw_rect(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_circle(int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_triangle(int16_t, int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_hline(int16_t, int16_t, int16_t, uint16_t) {}
void bm_vline(int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_thick_line(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
int16_t bm_text_width(const char *s, BmFontId font) {
    constexpr int widths[] = {7, 9, 12, 21};
    return widths[font] * strlen(s);
}
void bm_draw_string(int16_t x, int16_t y, const char *text, uint16_t, uint32_t, BmFontId, BmTextAlign) {
    assert(x >= 0 && y >= 0 && x < g_fb_w && y < g_fb_h);
    labels.emplace_back(text);
}

namespace capture {
bool active() { return card.running; }
void refresh() {}
bool open(uint32_t) { return true; }
int sessionCount() {
    if (card.sessionCountOverride >= 0) return card.sessionCountOverride;
    return card.removedHunt ? 0 : 1;
}
int findingCount() {
    if (card.quiet || card.removedHunt) return 0;
    return (legacyLog ? 28800 / 8 : 5) - int(card.removedAt != UINT32_MAX);
}
bool session(int index, Session &out) {
    assert(index >= 0 && index < sessionCount());
    out = {uint32_t(index + 1), 28800, 28800, uint32_t(findingCount()), "2026-03-01 14:22:11", false};
    return true;
}
Thresholds thresholds() { return card.limits; }
bool setThresholds(const Thresholds &limits) {
    card.limits = limits;
    return true;
}
LearnStatus learnStatus() {
    LearnStatus ls{};
    ls.phase = card.learnPhase;
    return ls;
}
bool analyzeOpenSession(SessionNote &out) {
    out = card.note;
    return card.note.valid;
}
bool startDeleteAllSessions() {
    if (card.deleteAllReject) return false;
    ++card.deleteAllStarts;
    card.delAll = {};
    card.delAll.running = true;
    card.delAll.totalCount = uint32_t(sessionCount());
    return true;
}
DeleteAllStatus deleteAllStatus() { return card.delAll; }
void clearDeleteAllStatus() {
    ++card.deleteAllClears;
    card.delAll = {};
}
Options choices;
Options options() { return choices; }
Status status() {
    Status state{};
    state.phase = Phase::Done;
    state.selected = state.id = 1;
    state.temporary = card.temporary;
    state.loading = card.loading;
    if (card.failed) strcpy(state.error, "Cannot update the log.");
    return state;
}
bool previewDelete(uint32_t id, uint32_t at) {
    assert(id == 1 && !active() && !card.temporary && !card.pending);
    card.pending = card.loading = true;
    card.preview = {id, at, at == WholeSession ? 6u : 4u, at == WholeSession ? unsigned(findingCount()) : 1u};
    return true;
}
bool deletePreview(DeletePreview &out) {
    assert(card.pending && !card.loading);
    out = card.preview;
    if (card.changed) ++out.id;
    return true;
}
void cancelDelete() { card.pending = false; }
bool confirmDelete(uint32_t id, uint32_t at) {
    assert(!active() && !card.temporary && card.pending && !card.loading);
    assert(id == card.preview.id && at == card.preview.at);
    card.loading = true;
    card.pending = false;
    ++card.confirmed;
    return true;
}
bool reading(uint32_t at, Finding &out) {
    assert(at < 28800);
    out = {};
    out.at = at;
    out.available = Motion;
    if (!legacyLog) {
        out.available |= Sound | Vibration | Wifi | Ble;
        out.db = 63.5f;
        out.mg = 41.5f;
        out.motion = 35;
        out.wifiDelta = 8;
        out.bleDelta = 9;
        // Keep the values after the sensor disconnects. Only the availability bits change.
        out.coolC = -12.3f;
        out.warmC = 124.7f;
        out.spotC = 29.4f;
        if (at >= 4 && at <= 11 && at != 6) {
            out.available |= Ncir;
            if (at != 8) out.spotC = 32.5f;
        }
        out.distanceMm = 3942;
    }
    if (at % 8 || at / 8 >= unsigned(legacyLog ? 28800 / 8 : 5) || at == card.removedAt || card.quiet) return true;
    out.sources = Motion;
    out.trail = true;
    if (legacyLog) return true;
    switch (at / 8) {
        case 0: out.sources = Thermal; out.trail = false; break;
        case 1: out.sources = Thermal | Ncir; out.trail = false; break;
        case 2: out.sources = Distance; out.trail = false; break;
        case 3:
            out.sources = Sound | Vibration | Motion | Wifi | Ble | Thermal | Ncir | Distance;
            out.audio = out.photo = true;
            out.readings.data[Ambient] = 245;
            out.readings.data[Humidity] = 475;
            out.readings.data[ImuTemp] = 320;
            out.readings.data[AudioLead] = audioLeadOverride;
            break;
        case 4: break;
    }
    out.available |= out.sources;
    return true;
}
bool finding(int index, Finding &out) {
    if (index < 0 || index >= findingCount()) return false;
    const uint32_t at = index * 8;
    return reading(at >= card.removedAt ? at + 8 : at, out);
}
bool isStarred(uint32_t at) {
    if (card.loading || card.removedHunt || card.quiet || at == card.removedAt || at % 8) return false;
    const uint32_t slot = at / 8;
    return slot < 64 && (card.starredMask & (uint64_t(1) << slot)) != 0;
}
bool setStarred(uint32_t at, bool value) {
    if (card.loading || card.removedHunt || card.quiet || at == card.removedAt || at % 8) return false;
    const uint32_t slot = at / 8;
    if (slot >= 64) return false;
    if (value) card.starredMask |= (uint64_t(1) << slot);
    else card.starredMask &= ~(uint64_t(1) << slot);
    return true;
}
bool timeline(uint8_t out[320]) {
    memset(out, 5, 320);
    return true;
}
void mediaPath(uint32_t, uint32_t, bool audio, char out[48]) {
    strcpy(out, audio ? "/GT/00000001/00024.WAV" : "/GT/00000001/00024.BMP");
}
ReplayState replay(int index, Replay &out) {
    if (holdReplay) return ReplayState::Loading;
    if (index == 4) return ReplayState::Missing;
    currentIndex = index;
    out = recording.steps ? recording : legacyLog ? Replay{15, 4, 7, false} : Replay{60, 15, 30, cameraFrames};
    fetchedStep = -1;
    return ReplayState::Ready;
}
bool frame(int index, int frameStep, Frame &out) {
    assert(index == currentIndex && frameStep >= 0 && frameStep < ::replay.steps);
    if (::replay.streamed) assert(fetchedStep == step && frameStep <= fetchedStep);
    // Ignore the earlier frames that supply the trails.
    if (frameStep == step) {
        ++frameDraws;
        requestedStep = frameStep;
    }
    out = {};
    out.light = frameStep;
    out.level = frameStep / 4;
    out.cells[frameStep % 336] = frameStep * 4;
    if (frameStep == 30) out.cells[7 * 24 + 12] = 255;
    return frameStep != 1;
}
bool motionFrame(int index, int frameStep, uint16_t *out) {
    assert(cameraFrames && !legacyLog && index == currentIndex);
    assert(out && frameStep >= 0 && frameStep < ::replay.steps);
    if (frameStep < firstImage || frameStep == 1 || frameStep == 2) return false;
    // The first and last rows distinguish a reversed image from a change in time.
    constexpr int half = MotionWidth * MotionHeight / 2;
    std::fill_n(out, half, 0x1200 + (frameStep & 255));
    std::fill_n(out + half, half, 0x3400 + (frameStep & 255));
    return true;
}
} // namespace capture

static bool requestPending, requestAudio, rejectRequest, emptyPhoto, rejectClip, speakerActive, speakerFailed;
static ReplayState cardResult;
static int clipRequests, sliceRequests, photoDraws, mediaRequests;
static uint32_t lastSliceStartSample, lastSliceFullCount;
static uint8_t mockVolume = 204;
static int volumeSets;
static bool mockMotionSound = true;
static int motionSoundSets;
static tab5_evp_mode_t lastClipMode = TAB5_EVP_IDLE;
static bool holdStop;
constexpr uint32_t SampleCount = 16000;
constexpr uint16_t PhotoColor = 0x294d;

namespace capture {
ReplayState fetchMotionFrame(int index, int frameStep, uint16_t *out) {
    // Enforce zero simultaneous SD card fetches: never fetch a motion frame while media/WAV is in flight!
    assert(!requestPending);
    if (frameStep == loadingStep) return ReplayState::Loading;
    fetchedStep = frameStep;
    return motionFrame(index, frameStep, out) ? ReplayState::Ready : ReplayState::Missing;
}
} // namespace capture
void bm_blit_rgb565(int16_t x, int16_t y, int16_t w, int16_t h, const uint16_t *src) {
    assert(w == TAB5_CAM_PREVIEW_W && h == TAB5_CAM_PREVIEW_H);
    assert(x >= 0 && y >= UI_TOPBAR_H && x + w <= g_fb_w && y + h <= g_fb_h);
    assert(src[0] == PhotoColor && src[w * h - 1] == PhotoColor);
    if (view == View::Motion) bm_fill_rect(x, y, w, h, PhotoColor);
    ++photoDraws;
}

namespace capture {
bool requestMedia(uint32_t at, bool audio) {
    assert(at == 24);
    ++mediaRequests;
    requestAudio = audio;
    requestPending = !rejectRequest;
    return requestPending;
}
void cancelMedia() { requestPending = false; }
ReplayState pollMedia(Media &out) {
    assert(requestPending);
    if (cardResult == ReplayState::Loading) return cardResult;
    requestPending = false;
    if (cardResult == ReplayState::Missing) return cardResult;
    out = {};
    if (requestAudio) {
        out.count = SampleCount;
        out.samples.reset(static_cast<int16_t *>(calloc(out.count, sizeof(int16_t))));
        out.samples[0] = -130;
        out.samples[out.count - 1] = 72;
    } else if (!emptyPhoto) {
        constexpr int pixels = TAB5_CAM_PREVIEW_W * TAB5_CAM_PREVIEW_H;
        out.pixels.reset(static_cast<uint16_t *>(malloc(pixels * sizeof(uint16_t))));
        for (int i = 0; i < pixels; ++i) out.pixels[i] = PhotoColor;
    }
    return ReplayState::Ready;
}
} // namespace capture

bool tab5_audio_play_clip_mode(const int16_t *samples, uint32_t n, tab5_evp_mode_t playMode) {
    assert(samples && n == SampleCount && samples[0] == -130 && samples[n - 1] == 72);
    assert(playMode == TAB5_EVP_PLAY_NORMAL || playMode == TAB5_EVP_PLAY_HALF_SPEED ||
           playMode == TAB5_EVP_PLAY_REVERSE);
    ++clipRequests;
    lastClipMode = playMode;
    speakerActive = !rejectClip;
    return speakerActive;
}
bool tab5_audio_play_clip(const int16_t *samples, uint32_t n) {
    return tab5_audio_play_clip_mode(samples, n, TAB5_EVP_PLAY_NORMAL);
}
bool tab5_audio_play_clip_slice(const int16_t *full_samples, uint32_t full_count, uint32_t start_sample) {
    assert(full_samples && full_count == SampleCount && start_sample < full_count);
    assert(full_samples[0] == -130 && full_samples[full_count - 1] == 72);
    ++sliceRequests;
    lastSliceFullCount = full_count;
    lastSliceStartSample = start_sample;
    speakerActive = !rejectClip;
    return speakerActive;
}
bool tab5_audio_get_motion_sound() { return mockMotionSound; }
void tab5_audio_set_motion_sound(bool enabled) { mockMotionSound = enabled; ++motionSoundSets; }
uint32_t tab5_audio_clip_elapsed_ms(void) { return 200; }
bool tab5_audio_clip_playing() { return speakerActive; }
bool tab5_audio_clip_failed() { return speakerFailed; }
void tab5_audio_stop_clip() { if (!holdStop) speakerActive = false; }
uint8_t tab5_audio_get_volume() { return mockVolume; }
void tab5_audio_set_volume(uint8_t v) { mockVolume = v; ++volumeSets; }

static void tick(uint32_t ms = 10, int x = -1, int y = -1, bool drag = false, bool full = false) {
    labels.clear();
    nowMs += ms;
    tab5_touch_state_t touch{};
    touch.primary_down = x >= 0;
    touch.primary_just_pressed = touch.primary_down && !drag;
    touch.primary_x = x;
    touch.primary_y = y;
    if (touch.primary_down) {
        touch.count = 1;
        touch.points[0] = {0, true, true, touch.primary_just_pressed, false, int16_t(x), int16_t(y), 12};
    }
    assert(!ui_review_frame(&touch, full));
    assert(screen[0] == Guard && screen[ScreenPixels + 1] == Guard);
    for (int i = 0; i < targetCount; ++i) {
        const auto &r = targets[i].area;
        assert(r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0);
        assert(r.x + r.w <= g_fb_w && r.y + r.h <= g_fb_h);
        for (int j = i + 1; j < targetCount; ++j) {
            const auto &o = targets[j].area;
            const bool overlap = r.x < o.x + o.w && o.x < r.x + r.w &&
                                 r.y < o.y + o.h && o.y < r.y + r.h;
            assert(!overlap);
        }
    }
}

static UiRect findTarget(Action action, int value = INT32_MIN) {
    for (int i = 0; i < targetCount; ++i) {
        const auto &item = targets[i];
        if (item.action == action && (value == INT32_MIN || item.value == value)) return item.area;
    }
    return {};
}

static void tap(Action action, int value = INT32_MIN) {
    const auto area = findTarget(action, value);
    if (!area.w) fprintf(stderr, "No button for action %d and value %d.\n", int(action), value);
    assert(area.w);
    tick(1, area.x + area.w / 2, area.y + area.h / 2);
}

static void openLatest(bool legacy) {
    legacyLog = legacy;
    cameraFrames = !legacy;
    ui_review_open(true);
    tick();
    tick();
    assert(view == View::Findings && count == capture::findingCount());
}

static bool starred(int index) {
    capture::Finding f{};
    return capture::finding(index, f) && capture::isStarred(f.at);
}

static void checkImage(uint16_t top, uint16_t bottom) {
    const auto image = box(grid.x + 16, grid.y + 16, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H);
    assert(image.x > 0 && image.y >= UI_TOPBAR_H);
    assert(image.x + image.w < g_fb_w && image.y + image.h < g_fb_h);
    // Check both edges of each row. A wrong stride can damage the next row.
    const auto *row = bm_gfx_fb() + image.y * g_fb_w + image.x;
    for (int y = 0; y < image.h; ++y, row += g_fb_w) {
        const uint16_t expected = y < image.h / 2 ? top : bottom;
        // The three scan lines before the color boundary contain a blend.
        if (y <= image.h / 2 - 4 || y >= image.h / 2)
            assert(row[0] == expected && row[image.w - 1] == expected);
        assert(row[-1] != expected && row[image.w] != expected);
    }
}

static uint16_t triggerPixel() {
    // Cell (12, 7) changes only at the trigger.
    return bm_gfx_fb()[(grid.y + 16 + 192) * g_fb_w + grid.x + 16 + 333];
}

static void checkMotion() {
    const int fps = legacyLog ? 4 : 15;
    const int steps = legacyLog ? 15 : 60;
    const int trigger = legacyLog ? 7 : 30;
    const int before = frameDraws;
    holdReplay = true;
    tap(Action::Motion);
    tick();
    assert(view == View::Motion && frameDraws == before);
    holdReplay = false;
    nowMs = UINT32_MAX - 100;
    tick();
    assert(contains(legacyLog ? "4 frames per second" : "15 frames per second"));
    assert(mode == (legacyLog ? Mode::Grid : Mode::Trails) && !requestPending);
    if (legacyLog) assert(!findTarget(Action::Mode, int(Mode::Camera)).w);
    assert(requestedStep == 0 && playing);
    // The clock wraps during replay. The camera must hold its last picture during a gap.
    int gaps = 0, missingImages = 0;
    for (int ms = 1; ms <= 1000 * steps / fps; ++ms) {
        tick(1);
        // Steps 1 and 2 have no camera frame. Keep the first image on the screen.
        if (!legacyLog && (step == 1 || step == 2)) checkImage(0x1200, 0x3400);
        assert(requestedStep == std::min(ms * fps / 1000, steps - 1));
        if (contains("No reading")) ++gaps;
        if (contains("Gap. Showing the frame")) ++missingImages;
    }
    assert(gaps == (legacyLog ? 1 : 0) && frameDraws == before + steps);
    assert(missingImages == (legacyLog ? 0 : 2));
    assert(step == steps - 1 && !playing);
    tick(1000);
    assert(step == steps - 1 && !playing);
    tap(Action::Pause);
    assert(step == 0 && playing);
    const auto seek = findTarget(Action::Seek);
    assert(seek.w > 0);
    tick(1, seek.x + seek.w - 1, seek.y + seek.h / 2);
    assert(step == steps - 1 && !playing);
    tick(1, seek.x, seek.y + seek.h / 2, true);
    assert(step == 0 && !playing);
    tick();
    tick(1, seek.x + seek.w - 1, seek.y + seek.h / 2, true);
    assert(step == 0);
    tap(Action::Position, trigger);
    assert(!playing && requestedStep == trigger && contains("+0.00 s"));
    tick(1001);
    assert(requestedStep == trigger);
    if (!legacyLog) {
        assert(triggerPixel() != 0x3400 + trigger);
        tap(Action::Mode, int(Mode::Camera));
        assert(mode == Mode::Camera && !playing && step == trigger);
        checkImage(0x1200 + trigger, 0x3400 + trigger);
        assert(triggerPixel() == 0x3400 + trigger);
        // A rotation must preserve the paused frame and use the new display stride.
        for (int i = 0; i < 2; ++i) {
            std::swap(g_fb_w, g_fb_h);
            tick(50, -1, -1, false, true);
            assert(mode == Mode::Camera && !playing && step == trigger);
            checkImage(0x1200 + trigger, 0x3400 + trigger);
        }
        tap(Action::Position, trigger - steps / 3);
        assert(step == 10 && !playing);
        checkImage(0x1200 + 10, 0x3400 + 10);
        tap(Action::Mode, int(Mode::Grid));
        assert(mode == Mode::Grid && !playing && step == 10);
        tap(Action::Mode, int(Mode::Trails));
        assert(mode == Mode::Trails && !playing && step == 10);
        tap(Action::Position, trigger);
    }
    tap(Action::Pause);
    tick(1000);
    assert(playing && requestedStep == trigger + fps);
    tap(Action::Findings);
    assert(view == View::Findings);
}

static void checkReadings() {
    openLatest(true);
    assert(!findTarget(Action::Filter, PortA).w);
    assert(!findTarget(Action::Temperature).w);
    assert(!findTarget(Action::Play).w && !findTarget(Action::Photo).w);
    checkMotion();
    openLatest(false);
    tap(Action::Filter, PortA);
    assert(count == 4 && !findTarget(Action::Motion).w);
    tap(Action::Filter, Linked);
    assert(count == 2 && selected.at == 8 && contains("2 sensors"));
    assert(contains("Tap to enlarge") && contains("-8 s") && contains("+8 s"));
    TemperatureTrace trace(8);
    assert(isnan(trace.values[6]) && trace.low == 29.4f && trace.high == 32.5f);
    tap(Action::Temperature);
    assert(view == View::Temperature && contains("Low 29.4 C") && contains("High 32.5 C"));
    capture::choices.fahrenheit = true;
    assert(fabs(UiTemperature{}.change(3) - 5.4) < 0.001);
    tap(Action::Temperature, 30);
    assert(contains("Low 84.9 F") && contains("High 90.5 F"));
    capture::choices.fahrenheit = false;
    assert(contains("-30 s") && contains("+30 s"));
    tap(Action::Temperature, 120);
    assert(contains("-120 s") && contains("+120 s"));
    tap(Action::Findings);
    assert(selected.at == 8);
    tap(Action::Select, 1);
    assert(selected.at == 24 && contains("8 sensors"));
    tap(Action::Readings);
    assert(contains("63.5 dB") && contains("41.5 mg") && contains("35.0 %"));
    assert(contains("U016") && contains("-12.3") && contains("124.7"));
    assert(contains("U028") && contains("29.4") && contains("3942 mm"));
    assert(std::string(ui_review_help(0)).find("Bluetooth Low Energy (BLE)") != std::string::npos);
    const std::string heat = ui_review_help(1);
    assert(heat.find("If you have an optional U016 thermal camera") != std::string::npos);
    assert(heat.find("If you have an optional U028 non-contact") != std::string::npos);
    const std::string door = ui_review_help(2);
    assert(door.find("If you have an optional U172 doorway sensor") != std::string::npos);
    assert(door.find("Time of flight (ToF)") != std::string::npos);
    assert(!ui_review_help(3));
    tap(Action::Shift, 1);
    assert(!contains("-12.3") && !contains("29.4") && !contains("3942"));
    assert(!findTarget(Action::Play).w && !findTarget(Action::Photo).w);
    tap(Action::Findings);
    tap(Action::Filter, All);
    tap(Action::Select, 4);
    tap(Action::Motion);
    assert(view == View::Motion && !findTarget(Action::Pause).w);
    tap(Action::Findings);
    tap(Action::Select, 3);
    // Exercise visual-only replay timing with Motion Sound OFF first (verifies zero WAV requests when OFF).
    mockMotionSound = false;
    checkMotion();
    mockMotionSound = true;
}

static void checkReplayRange() {
    mockMotionSound = false;
    // The first and last usable images can be inside a fixed-length recording.
    recording = {60, 15, 30, true, false, 5, 39};
    tap(Action::Motion);
    assert(step == 5 && playing);
    tap(Action::Mode, int(Mode::Camera));
    checkImage(0x1205, 0x3405);
    tick(5000);
    assert(step == 39 && !playing && contains("Replay"));
    checkImage(0x1227, 0x3427);
    tap(Action::Pause);
    assert(step == 5 && playing);
    tap(Action::Findings);

    recording = {1, 15, 0, true, true, 0, 0};
    tap(Action::Motion);
    assert(step == 0 && !playing && contains("Replay"));
    assert(!findTarget(Action::Position, -1).w);
    tap(Action::Seek);
    assert(step == 0);
    tap(Action::Findings);

    recording = {4, 15, 0, true, true, 0, 3};
    tap(Action::Motion);
    tick(67);
    assert(step == 1 && contains("Gap. Showing the frame"));
    tap(Action::Pause);
    assert(!playing && contains("Resume"));
    tap(Action::Mode, int(Mode::Camera));
    for (int i = 0; i < 2; ++i) {
        std::swap(g_fb_w, g_fb_h);
        tick(10, -1, -1, false, true);
        assert(step == 1 && !playing);
        checkImage(0x1200, 0x3400);
    }
    tap(Action::Position, 3);
    checkImage(0x1203, 0x3403);
    tap(Action::Findings);

    // New recordings can start with a gap before the camera sends its first image.
    recording = {12, 15, 6, true, true, 0, 11};
    firstImage = 9;
    loadingStep = 9;
    tap(Action::Motion);
    tick(1000);
    assert(imageStep < 0 && !findTarget(Action::Seek).w);
    loadingStep = -1;
    tick(1000);
    assert(step == firstImage && imageStep == step && playing);
    tap(Action::Mode, int(Mode::Camera));
    checkImage(0x1209, 0x3409);
    tick(200);
    assert(!playing && step == 11);
    tap(Action::Pause);
    assert(step == firstImage && playing);
    tap(Action::Findings);

    recording = {4, 15, 0, true, true, 0, 3};
    tap(Action::Motion);
    assert(contains("Cannot read the replay") && !findTarget(Action::Pause).w);
    firstImage = 0;
    tap(Action::Motion);
    assert(step == 0 && imageStep == 0);
    tap(Action::Findings);
    recording = {};
    mockMotionSound = true;
}

static void checkStream() {
    mockMotionSound = false;
    recording = {432030, 15, 20, true, true, 0, 432029};
    loadingStep = 0;
    tap(Action::Motion);
    tick(2000);
    assert(step == 0 && playing && imageStep == -1);
    loadingStep = -1;
    tick(3000);
    assert(step == 0 && imageStep == 0);
    tap(Action::Mode, int(Mode::Camera));
    tick(200);
    assert(step == 3);
    checkImage(0x1203, 0x3403);
    loadingStep = 4;
    tick(67);
    assert(step == 4 && contains("Loading the next frame"));
    tick(1500);
    assert(step == 4 && playing && imageStep == 3);
    checkImage(0x1203, 0x3403);
    for (int i = 0; i < 2; ++i) {
        std::swap(g_fb_w, g_fb_h);
        tick(10, -1, -1, false, true);
        checkImage(0x1203, 0x3403);
    }
    loadingStep = -1;
    tick(4000);
    assert(step == 4 && playing && imageStep == 4);
    checkImage(0x1204, 0x3404);
    // The midpoint exceeds a signed 16-bit frame number. The seek must stay paused after the read.
    loadingStep = 216015;
    tap(Action::Seek);
    tick(800);
    assert(!playing && step == loadingStep && imageStep == 4);
    checkImage(0x1204, 0x3404);
    loadingStep = -1;
    tick(600);
    assert(!playing && step == 216015 && imageStep == step);
    checkImage(0x1200 + (step & 255), 0x3400 + (step & 255));
    tap(Action::Mode, int(Mode::Grid));
    assert(mode == Mode::Grid && fetchedStep == step);
    tap(Action::Mode, int(Mode::Trails));
    tap(Action::Pause);
    tick(3600000);
    assert(step == 270015 && playing);
    tick(28800000);
    assert(step == 432029 && !playing && contains("Replay"));
    tap(Action::Pause);
    assert(step == 0 && playing);
    tap(Action::Position, 20);
    assert(!playing && contains("+0.00 s"));
    tap(Action::Findings);
    recording = {};
    mockMotionSound = true;
}

static void finishRequest(Action action, ReplayState result) {
    cardResult = ReplayState::Loading;
    tap(action);
    assert(requestPending && requestAudio == (action == Action::Play));
    cardResult = result;
    tick();
    assert(!requestPending);
}

static void checkStillReplay() {
    mockMotionSound = false;
    // If the camera frame does not fit, try the saved photo. Cancel before the read completes.
    failAllocation = true;
    cardResult = ReplayState::Loading;
    tap(Action::Motion);
    tick();
    failAllocation = false;
    assert(requestPending && !requestAudio);
    tap(Action::Findings);
    assert(!requestPending && !media.pixels);

    cameraFrames = false;
    rejectRequest = true;
    tap(Action::Motion);
    assert(!requestPending && mode == Mode::Grid);
    tap(Action::Findings);
    rejectRequest = false;
    for (auto result : {ReplayState::Missing, ReplayState::Ready}) {
        emptyPhoto = result == ReplayState::Ready;
        finishRequest(Action::Motion, result);
        assert(view == View::Motion && mode == Mode::Grid && !media.pixels);
        assert(!findTarget(Action::Mode, int(Mode::Camera)).w);
        tap(Action::Position, 30);
        assert(step == 30 && !playing);
        tap(Action::Findings);
    }
    emptyPhoto = false;
    finishRequest(Action::Motion, ReplayState::Ready);
    assert(mode == Mode::Trails && media.pixels);
    tap(Action::Position, 30);
    assert(!playing && step == 30 && triggerPixel() != PhotoColor);
    tap(Action::Mode, int(Mode::Camera));
    checkImage(PhotoColor, PhotoColor);
    assert(triggerPixel() == PhotoColor);
    tap(Action::Mode, int(Mode::Grid));
    assert(mode == Mode::Grid && !playing);
    tap(Action::Mode, int(Mode::Trails));
    assert(mode == Mode::Trails && media.pixels && step == 30);
    // A jump must remove the trail if the previous change is outside the history.
    tap(Action::Pause);
    tick(67);
    assert(step == 31 && triggerPixel() != PhotoColor);
    tap(Action::Position, 50);
    assert(step == 50 && triggerPixel() == PhotoColor);
    tap(Action::Findings);
    assert(!media.pixels);
    mockMotionSound = true;
}

static void checkMotionSound() {
    // Thoroughly verify Motion Replay + Synchronized Sound in both orientations!
    card = {};
    recording = {};
    mockVolume = 204;
    mockMotionSound = true;
    audioLeadOverride = 250;
    openLatest(false);
    tap(Action::Select, 3); // Finding 3 has trail=true, photo=true, audio=true, AudioLead=250.

    // 1. Clean SD loading sequence: NO WAV request during replay load or frame-0 load!
    holdReplay = true;
    loadingStep = 0;
    cardResult = ReplayState::Loading;
    const int slices0 = sliceRequests;
    tap(Action::Motion);
    tick();
    assert(view == View::Motion && !requestPending && !speakerActive);
    holdReplay = false;
    tick(); // replay Ready, frame 0 still Loading -> still NO WAV request!
    assert(imageStep < 0 && !requestPending && !speakerActive);
    loadingStep = -1;
    tick(); // frame 0 Ready -> NOW WAV load starts, playback holds cleanly at step 0!
    assert(imageStep == 0 && requestPending && requestAudio && !speakerActive);
    assert(contains("Sound: ON") && contains("80%") && contains("Loading sound..."));
    assert(findTarget(Action::MotionSound).w && findTarget(Action::Volume, -1).w && findTarget(Action::Volume, 1).w);
    tick(200); // Holding during WAV read must NOT advance step!
    assert(step == 0 && playing && !speakerActive);

    // Finish WAV load: AudioLead = 250 ms, step 0 is -2000 ms -> BeforeAudio (stays silent during pre-roll!).
    cardResult = ReplayState::Ready;
    tick();
    assert(!requestPending && step == 0 && playing && !speakerActive && sliceRequests == slices0);

    // Advance through pre-roll steps 0..26 (-2000 ms .. -267 ms): MUST stay silent!
    for (int s = 1; s <= 26; ++s) {
        tick(67);
        assert(step == s && !speakerActive && sliceRequests == slices0);
    }
    // Step 27 (-200 ms >= -250 ms): enters InAudio at startSample = 50 * 16 = 800!
    tick(67);
    assert(step == 27 && speakerActive && sliceRequests == slices0 + 1 && lastSliceStartSample == 800u);

    // Normal subsequent ticks must NOT micro-restart audio!
    tick(67);
    tick(67);
    assert(step == 29 && speakerActive && sliceRequests == slices0 + 1);

    // Live Vol -/+ during Motion Replay adjusts volume without stopping/restarting motion or sound!
    tap(Action::Volume, 1);
    assert(mockVolume == 230 && contains("90%") && playing && speakerActive && sliceRequests == slices0 + 1);
    tap(Action::Volume, -1);
    assert(mockVolume == 204 && contains("80%") && playing && speakerActive && sliceRequests == slices0 + 1);

    // Switching Camera/Grid/Trails mode while playing MUST NOT disrupt synchronized audio!
    tap(Action::Mode, int(Mode::Camera));
    assert(mode == Mode::Camera && playing && speakerActive && sliceRequests == slices0 + 1);
    tap(Action::Mode, int(Mode::Grid));
    assert(mode == Mode::Grid && playing && speakerActive && sliceRequests == slices0 + 1);
    tap(Action::Mode, int(Mode::Trails));
    assert(mode == Mode::Trails && playing && speakerActive && sliceRequests == slices0 + 1);

    // Rotation during Motion Replay with sound keeps layout overlap-free and audio playing!
    std::swap(g_fb_w, g_fb_h);
    tick(10, -1, -1, false, true);
    assert(playing && speakerActive && sliceRequests == slices0 + 1);
    std::swap(g_fb_w, g_fb_h);
    tick(10, -1, -1, false, true);
    assert(playing && speakerActive && sliceRequests == slices0 + 1);

    // Pause stops audio immediately; Resume restarts cleanly from paused step (including async Core-0 stop!).
    holdStop = true;
    tap(Action::Pause);
    assert(!playing && speakerActive); // Still in Stopping state on Core 0
    tap(Action::Pause);                // Fast Resume while still Stopping!
    assert(playing && sliceRequests == slices0 + 1); // Waits cleanly for Core 0 to finish Stopping!
    holdStop = false;
    speakerActive = false;
    tick(1);
    assert(playing && speakerActive && sliceRequests == slices0 + 2);
    const uint32_t expectedResumedSample = audio_gain::computeMotionAudioSync(
        motionTimeMs(), 250, SampleCount).startSample;
    assert(lastSliceStartSample == expectedResumedSample);

    // Jump At trigger (step = 30, 0 ms) stops audio; Resume starts at 250 ms * 16 = 4000!
    tap(Action::Position, 30);
    assert(!playing && !speakerActive && step == 30);
    tap(Action::Pause);
    assert(playing && speakerActive && sliceRequests == slices0 + 3 && lastSliceStartSample == 4000u);

    // Jump After (step = 50, +1333 ms > +750 ms WAV end) stops audio; Resume stays silent (AfterAudio)!
    tap(Action::Position, 50);
    assert(!playing && !speakerActive && step == 50);
    tap(Action::Pause);
    assert(playing && !speakerActive && sliceRequests == slices0 + 3);

    // Drag/tap Seek bar stops audio cleanly; reaching replay.last stops audio; Replay restarts both!
    tap(Action::Position, 30);
    tap(Action::Pause);
    assert(speakerActive && sliceRequests == slices0 + 4);
    const auto seekRect = findTarget(Action::Seek);
    tick(1, seekRect.x + seekRect.w / 2, seekRect.y + seekRect.h / 2);
    assert(!playing && !speakerActive);
    // Resume and advance to replay.last (step 59): audio MUST stop at end!
    tap(Action::Pause);
    assert(playing && speakerActive);
    tick(3000);
    assert(step == 59 && !playing && !speakerActive && contains("Replay"));
    // Tap Replay: resets to step 0 and waits in BeforeAudio until step 27, then fires cleanly!
    const int slicesBeforeReplay = sliceRequests;
    tap(Action::Pause);
    assert(step == 0 && playing && !speakerActive);
    tick(1800); // Advances straight to step 27 (-200 ms) -> fires synchronized sound!
    assert(step == 27 && speakerActive && sliceRequests == slicesBeforeReplay + 1 && lastSliceStartSample == 800u);

    // Toggle Sound: ON -> OFF while playing stops audio cleanly while video keeps playing!
    const int readsBeforeToggle = mediaRequests;
    tap(Action::MotionSound);
    assert(!mockMotionSound && !speakerActive && playing && contains("Sound: OFF"));
    // Toggle Sound: OFF -> ON reuses cached WAV with ZERO extra SD reads and resumes audio live!
    tap(Action::MotionSound);
    assert(mockMotionSound && speakerActive && playing && contains("Sound: ON"));
    assert(mediaRequests == readsBeforeToggle);

    // Leaving View::Motion stops audio immediately!
    tap(Action::Findings);
    assert(view == View::Findings && !speakerActive);

    // 2. Full 2000 ms pre-roll (AudioLead = 2000) starts immediately on frame 0 at startSample == 0!
    audioLeadOverride = 2000;
    tap(Action::Select, 3); // Refresh selected finding with AudioLead = 2000
    cardResult = ReplayState::Ready;
    const int slices2000 = sliceRequests;
    tap(Action::Motion);
    tick(); // WAV loads
    assert(step == 0 && playing && speakerActive && sliceRequests == slices2000 + 1 && lastSliceStartSample == 0u);
    tap(Action::Findings);
    assert(!speakerActive);

    // 3. Toggle Sound OFF while WAV is loading cancels SD read and lets visual replay advance!
    cardResult = ReplayState::Loading;
    tap(Action::Motion);
    assert(requestPending && requestAudio && step == 0);
    tap(Action::MotionSound);
    assert(!mockMotionSound && !requestPending && contains("Sound: OFF"));
    tick(200);
    assert(step == 3 && playing && !speakerActive);
    // Toggle back ON while playing -> loads WAV cleanly and starts synced audio!
    cardResult = ReplayState::Ready;
    const int slicesToggleOn = sliceRequests;
    tap(Action::MotionSound);
    assert(mockMotionSound && requestPending && requestAudio);
    tick();
    assert(!requestPending && speakerActive && sliceRequests == slicesToggleOn + 1);
    tap(Action::Findings);
    assert(!speakerActive);

    // 3b. Seeking / jumping while WAV is still loading MUST NOT invoke fetchMotionFrame (assert(!requestPending)),
    //     and MUST fetch + render the deferred frame once WAV finishes loading!
    cardResult = ReplayState::Loading;
    tap(Action::Motion);
    assert(requestPending && requestAudio && step == 0 && imageStep == 0);
    tap(Action::Position, 30); // Jump At trigger during in-flight WAV read!
    assert(!playing && step == 30 && imageStep == 0 && requestPending);
    const auto seekDuringLoad = findTarget(Action::Seek);
    tick(1, seekDuringLoad.x + seekDuringLoad.w * 2 / 3, seekDuringLoad.y + seekDuringLoad.h / 2);
    const int soughtStep = step;
    assert(!playing && soughtStep > 30 && imageStep == 0 && requestPending);
    cardResult = ReplayState::Ready;
    tick(); // WAV finishes -> deferred frame is fetched and rendered cleanly!
    assert(!requestPending && !playing && step == soughtStep && imageStep == soughtStep);
    tap(Action::Mode, int(Mode::Camera));
    checkImage(0x1200 + soughtStep, 0x3400 + soughtStep);
    tap(Action::Findings);
    assert(!speakerActive);

    // 3c. Toggling Sound OFF -> ON while on a gap step (frameState == Missing, step != imageStep)
    //     MUST NOT call fetchMotionFrame while WAV is in flight!
    mockMotionSound = false;
    tap(Action::Motion);
    tick(67); // Step 1 is a camera gap (motionFrame returns false -> frameState == Missing, imageStep == 0)!
    assert(step == 1 && imageStep == 0 && frameState == ReplayState::Missing && !requestPending);
    cardResult = ReplayState::Loading;
    tap(Action::MotionSound); // Toggle OFF -> ON on gap step!
    assert(mockMotionSound && requestPending && requestAudio && imageStep == 0);
    cardResult = ReplayState::Ready;
    tick(); // WAV finishes cleanly without SD contention!
    assert(!requestPending && motionAudioLoad == MotionAudioLoad::Ready);
    tap(Action::Findings);
    assert(!speakerActive);

    // 3d. Stale speakerFailed == true in AfterAudio MUST NOT paint false "Sound clip unavailable",
    //     and transient rejectClip failure MUST clear motionAudioError once a retry succeeds!
    audioLeadOverride = 250;
    tap(Action::Select, 3);
    cardResult = ReplayState::Ready;
    speakerFailed = true; // Simulate stale failure from an earlier clip!
    tap(Action::Motion);
    tick(); // WAV loads
    tap(Action::Position, 50); // +1333 ms > +750 ms WAV end (AfterAudio)
    tap(Action::Pause);        // Resume in AfterAudio
    tick(67);
    tick(67);
    assert(playing && !speakerActive && !motionAudioError && !contains("Sound clip unavailable"));
    speakerFailed = false;

    // Transient rejectClip failure at trigger -> sets motionAudioError; retry with rejectClip=false clears it!
    rejectClip = true;
    tap(Action::Position, 30);
    tap(Action::Pause);
    assert(!speakerActive && motionAudioError != nullptr && contains("Sound clip unavailable"));
    rejectClip = false;
    tap(Action::Position, 30); // Stop/reposition clears transient motionAudioError!
    assert(motionAudioError == nullptr);
    // Retry succeeds cleanly, then mid-playback speaker failure sets motionAudioError,
    // and next reposition/retry clears it!
    tap(Action::Pause);
    assert(playing && speakerActive && motionAudioError == nullptr && !contains("Sound clip unavailable"));
    speakerActive = false;
    speakerFailed = true;
    tick(67);
    assert(playing && motionAudioError != nullptr && contains("Sound clip unavailable"));
    speakerFailed = false;
    tap(Action::Position, 30);
    assert(motionAudioError == nullptr);
    tap(Action::Pause);
    assert(playing && speakerActive && motionAudioError == nullptr);
    tap(Action::Findings);
    assert(!speakerActive);

    // 4. Missing WAV fallback: shows subtle muted note, does NOT break visual Motion Replay!
    cardResult = ReplayState::Missing;
    const int slicesBeforeMissing = sliceRequests;
    tap(Action::Motion);
    tick();
    assert(!requestPending && !speakerActive && sliceRequests == slicesBeforeMissing);
    assert(contains("Sound clip unavailable") && playing);
    tick(500);
    assert(step > 0 && playing && !speakerActive); // Visual replay runs smoothly!
    tap(Action::Findings);

    // 5. Still photo + sound replay: loads photo FIRST, then WAV WITHOUT clobbering media.pixels!
    audioLeadOverride = 2000;
    tap(Action::Select, 3);
    cameraFrames = false;
    cardResult = ReplayState::Loading;
    tap(Action::Motion);
    assert(requestPending && !requestAudio); // Photo requested FIRST!
    cardResult = ReplayState::Ready;
    tick(); // Photo finishes -> WAV requested NEXT!
    assert(media.pixels && mode == Mode::Trails && requestPending && requestAudio);
    const int slicesStill = sliceRequests;
    tick(); // WAV finishes -> media.pixels MUST STILL BE INTACT and audio plays!
    assert(media.pixels && !requestPending && speakerActive && sliceRequests == slicesStill + 1);
    checkImage(PhotoColor, PhotoColor);
    tap(Action::Findings);
    assert(!speakerActive && !media.pixels);

    // 6. Finding without audio shows disabled "No sound" with no Volume/MotionSound targets and no WAV reads!
    cameraFrames = true;
    openLatest(true); // Legacy finding has audio=false
    const int readsLegacy = mediaRequests;
    tap(Action::Motion);
    assert(contains("No sound") && !findTarget(Action::MotionSound).w && !findTarget(Action::Volume, -1).w);
    assert(mediaRequests == readsLegacy && !speakerActive);
    ui_review_close();
    audioLeadOverride = 250;
    mockMotionSound = true;
    openLatest(false);
    tap(Action::Select, 3);
}

static void checkSound() {
    assert(view == View::Findings && selected.at == 24);
    tap(Action::Trends);
    assert(findTarget(Action::Timeline).w && contains("63.5 dB") && contains("41.5 mg"));
    tap(Action::Findings);

    // Volume control in Findings BEFORE playback: stepping, 0..255 clamping, and Muted/100% labels.
    mockVolume = 204;
    redraw = true;
    tick();
    assert(contains("80%") && findTarget(Action::Volume, -1).w && findTarget(Action::Volume, 1).w);
    tap(Action::Volume, 1);
    assert(mockVolume == 230 && contains("90%"));
    tap(Action::Volume, 1);
    assert(mockVolume == 255 && contains("100%") && !findTarget(Action::Volume, 1).w);
    const uint8_t downSteps[] = {230, 204, 179, 153, 128, 102, 77, 51, 26, 0};
    for (uint8_t exp : downSteps) {
        tap(Action::Volume, -1);
        assert(mockVolume == exp);
    }
    assert(contains("Muted") && !findTarget(Action::Volume, -1).w && findTarget(Action::Volume, 1).w);
    for (int i = 0; i < 8; ++i) tap(Action::Volume, 1);
    assert(mockVolume == 204 && contains("80%"));

    const int before = clipRequests;
    cardResult = ReplayState::Loading;
    tap(Action::Play);
    assert(contains("Choose speed: 1x, 0.5x, or Reverse"));
    assert(findTarget(Action::PlayMode, TAB5_EVP_PLAY_NORMAL).w);
    assert(findTarget(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED).w);
    assert(findTarget(Action::PlayMode, TAB5_EVP_PLAY_REVERSE).w);
    tick();
    assert(requestPending && requestAudio && !speakerActive);

    // Selecting another finding while loading cancels and collapses back to Play sound.
    tap(Action::Select, 4);
    cardResult = ReplayState::Ready;
    tick();
    assert(!requestPending && clipRequests == before);
    assert(!findTarget(Action::Play).w && !findTarget(Action::PlayMode).w && !findTarget(Action::Photo).w);
    assert(!findTarget(Action::Volume, -1).w && !findTarget(Action::Volume, 1).w);
    tap(Action::Select, 3);
    assert(findTarget(Action::Play).w && !findTarget(Action::PlayMode).w);
    assert(findTarget(Action::Volume, -1).w && findTarget(Action::Volume, 1).w);

    // Card busy & card read error handling.
    rejectRequest = true;
    tap(Action::Play);
    assert(!requestPending && clipRequests == before && contains("card is busy"));
    rejectRequest = false;
    cardResult = ReplayState::Loading;
    tap(Action::PlayMode, TAB5_EVP_PLAY_NORMAL);
    assert(requestPending && contains("Loading the sound clip"));
    cardResult = ReplayState::Missing;
    tick();
    assert(!requestPending && clipRequests == before && contains("Cannot read the sound clip"));

    // Speaker rejection handling when user selects 1x while clip loads.
    rejectClip = true;
    cardResult = ReplayState::Loading;
    tap(Action::PlayMode, TAB5_EVP_PLAY_NORMAL);
    assert(requestPending);
    cardResult = ReplayState::Ready;
    tick();
    assert(!speakerActive && clipRequests == before + 1 && contains("Cannot play the sound clip"));
    rejectClip = false;

    // Cached PSRAM clip is already retained! Tapping 1x, 0.5x, and Reverse must NOT re-read MicroSD!
    const int readsBeforeModes = mediaRequests;
    tap(Action::PlayMode, TAB5_EVP_PLAY_NORMAL);
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_NORMAL && clipRequests == before + 2);
    assert(mediaRequests == readsBeforeModes && contains("Playing at 1x...") && contains("Stop 1x"));

    // LIVE volume adjustment while playing 1x must NOT stop or restart playback!
    tap(Action::Volume, 1);
    assert(mockVolume == 230 && contains("90%") && speakerActive && clipRequests == before + 2);
    tap(Action::Volume, -1);
    assert(mockVolume == 204 && contains("80%") && speakerActive && clipRequests == before + 2);

    // Switch directly from 1x to 0.5x while playing (synchronous stop).
    tap(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED);
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_HALF_SPEED && clipRequests == before + 3);
    assert(mediaRequests == readsBeforeModes && contains("Playing at 0.5x...") && contains("Stop 0.5x"));
    tap(Action::Volume, -1);
    assert(mockVolume == 179 && contains("70%") && speakerActive && clipRequests == before + 3);
    tap(Action::Volume, 1);
    assert(mockVolume == 204 && contains("80%") && speakerActive && clipRequests == before + 3);

    // Switch from 0.5x to Reverse while Core-0 worker takes a frame to finish Stopping -> Idle!
    holdStop = true;
    tap(Action::PlayMode, TAB5_EVP_PLAY_REVERSE);
    assert(speakerActive && clipRequests == before + 3);
    holdStop = false;
    speakerActive = false;
    tick();
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_REVERSE && clipRequests == before + 4);
    assert(mediaRequests == readsBeforeModes && contains("Playing in Reverse...") && contains("Stop Rev"));

    // Tapping active Stop Rev while Core-0 takes a frame to stop, then immediately tapping 0.5x must queue cleanly!
    holdStop = true;
    tap(Action::PlayMode, TAB5_EVP_PLAY_REVERSE);
    assert(contains("Choose speed: 1x, 0.5x, or Reverse"));
    tap(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED);
    holdStop = false;
    speakerActive = false;
    tick();
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_HALF_SPEED && clipRequests == before + 5);
    tap(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED);
    assert(!speakerActive && contains("Choose speed: 1x, 0.5x, or Reverse"));

    // Speaker failure during playback reports error cleanly.
    tap(Action::PlayMode, TAB5_EVP_PLAY_NORMAL);
    assert(speakerActive);
    speakerActive = false;
    speakerFailed = true;
    tick();
    assert(contains("speaker stopped"));
    speakerFailed = false;

    // Switching to another finding stops playback, frees cached clip, and collapses back to Play sound.
    tap(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED);
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_HALF_SPEED);
    tap(Action::Select, 4);
    assert(!speakerActive);
    tap(Action::Select, 3);
    assert(findTarget(Action::Play).w && !findTarget(Action::PlayMode).w);
}

static void checkPhoto() {
    const int before = photoDraws;
    cardResult = ReplayState::Loading;
    tap(Action::Photo);
    tick();
    assert(requestPending && !requestAudio);
    tap(Action::Back);
    assert(!requestPending && view == View::Findings);
    finishRequest(Action::Photo, ReplayState::Missing);
    assert(contains("Cannot read the photo") && photoDraws == before);
    // Retry the failed request without a return to the list.
    finishRequest(Action::Photo, ReplayState::Ready);
    assert(view == View::Photo && photoDraws == before + 1);
    tap(Action::Back);
    assert(view == View::Findings && selected.at == 24 && !media.pixels);
    tap(Action::Readings);
    finishRequest(Action::Photo, ReplayState::Ready);
    assert(photoDraws == before + 2);
    tap(Action::Back);
    assert(view == View::Readings && second == 24);
    finishRequest(Action::Play, ReplayState::Ready);
    assert(findTarget(Action::PlayMode, TAB5_EVP_PLAY_REVERSE).w && findTarget(Action::Photo).w);
    assert(findTarget(Action::Volume, -1).w && findTarget(Action::Volume, 1).w);
    tap(Action::PlayMode, TAB5_EVP_PLAY_REVERSE);
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_REVERSE);
    // Live volume adjustment in All Readings view while playing Reverse.
    const int clipsInReadings = clipRequests;
    tap(Action::Volume, 1);
    assert(mockVolume == 230 && contains("90%") && speakerActive && clipRequests == clipsInReadings);
    tap(Action::Volume, -1);
    assert(mockVolume == 204 && contains("80%") && speakerActive && clipRequests == clipsInReadings);
    tap(Action::Shift, 1);
    assert(!speakerActive && !findTarget(Action::Volume, -1).w && !findTarget(Action::Volume, 1).w);
    tap(Action::Shift, -1);
    assert(findTarget(Action::Play).w && !findTarget(Action::PlayMode).w);
    finishRequest(Action::Play, ReplayState::Ready);
    tap(Action::PlayMode, TAB5_EVP_PLAY_NORMAL);
    assert(speakerActive && lastClipMode == TAB5_EVP_PLAY_NORMAL);
    ui_review_close();
    assert(!speakerActive && !requestPending);
}

static void checkConfirmation(Action choice) {
    tap(Action::Delete);
    const auto button = findTarget(choice);
    tap(choice);
    assert(view == View::Preview && card.loading && !findTarget(Action::Confirm).w);
    card.loading = false;
    tick();
    assert(view == View::Confirm && contains("2026-03-01") && contains("files"));
    assert(!findTarget(Action::Confirm).w);
    const int before = card.confirmed;
    tick(80, button.x + button.w / 2, button.y + button.h / 2);
    assert(view == View::Confirm && card.confirmed == before && !findTarget(Action::Confirm).w);
    tick(500);
    assert(findTarget(Action::Cancel).w && findTarget(Action::Confirm).w);
}

static void checkDelete() {
    card = {};
    card.temporary = true;
    openLatest(false);
    assert(!findTarget(Action::Delete).w);
    card.temporary = false;
    card.running = true;
    openLatest(false);
    assert(!findTarget(Action::Delete).w);
    card.running = false;
    openLatest(false);
    tap(Action::Select, 3);
    finishRequest(Action::Play, ReplayState::Ready);
    tap(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED);
    assert(speakerActive);
    tap(Action::Delete);
    assert(!speakerActive && view == View::Delete);
    tap(Action::DeleteFinding);
    assert(card.pending && card.preview.at == 24);
    tap(Action::Cancel);
    assert(!card.pending && view == View::Canceling);
    card.loading = false;
    tick();
    assert(view == View::Findings && selected.at == 24);

    tap(Action::Delete);
    tap(Action::DeleteFinding);
    card.loading = false;
    tap(Action::Cancel);
    assert(!card.pending && view == View::Findings && !card.confirmed);

    checkConfirmation(Action::DeleteFinding);
    assert(contains("1 finding") && contains("4 files"));
    tap(Action::Cancel);
    assert(!card.pending && !card.confirmed && selected.at == 24);
    checkConfirmation(Action::DeleteHunt);
    assert(contains("5 findings") && contains("6 files"));
    ui_review_close();
    assert(!card.pending && !card.confirmed);

    openLatest(false);
    checkConfirmation(Action::DeleteHunt);
    card.running = true;
    tap(Action::Confirm);
    assert(view == View::Library && !card.pending && !card.confirmed);
    card.running = false;

    openLatest(false);
    tap(Action::Delete);
    tap(Action::DeleteHunt);
    card.changed = true;
    card.loading = false;
    tick();
    assert(view == View::Library && contains("Cannot verify") && !card.pending && !card.confirmed);
    card.changed = false;
    openLatest(false);
    checkConfirmation(Action::DeleteHunt);
    tap(Action::Confirm);
    assert(view == View::Deleting && card.confirmed == 1 && !findTarget(Action::Cancel).w);
    card.loading = false;
    card.failed = true;
    tick();
    assert(view == View::Library && contains("Cannot update") && findTarget(Action::Refresh).w);
    card.failed = false;

    openLatest(false);
    card.starredMask = 0;
    tap(Action::Select, 1);
    tap(Action::Star);
    tap(Action::Select, 4);
    tap(Action::Star);
    tap(Action::Select, 3);
    checkConfirmation(Action::DeleteFinding);
    tap(Action::Confirm);
    assert(card.confirmed == 2 && view == View::Deleting && card.preview.at == 24);
    card.loading = false;
    card.removedAt = card.preview.at;
    tick();
    assert(view == View::Findings && count == 4 && cursor == 3 && selected.at == 32);
    assert(starred(1) && starred(3) && !starred(4));

    card.quiet = true;
    openLatest(false);
    assert(!count && findTarget(Action::Delete).w);
    tap(Action::Delete);
    assert(!findTarget(Action::DeleteFinding).w);
    tap(Action::Cancel);
    checkConfirmation(Action::DeleteHunt);
    assert(contains("0 findings"));
    tap(Action::Confirm);
    assert(card.confirmed == 3 && card.preview.at == capture::WholeSession);
    card.loading = false;
    card.removedHunt = true;
    tick();
    assert(view == View::Library && !sessions && !starred(1) && !starred(3));
    card = {};
}

static void checkSpectrum() {
    openLatest(false);
    tap(Action::Select, 3);
    tap(Action::Sensors);
    assert(view == View::Sensors && contains("24.5 / 47.5"));
    tap(Action::Findings);
    capture::choices.fahrenheit = true;
    tap(Action::Sensors);
    assert(contains("Ambient / humidity   F / %") && contains("76.1 / 47.5"));
    assert(contains("IMU temperature   F") && contains("89.6"));
    capture::choices.fahrenheit = false;
    tap(Action::Findings);
    cardResult = ReplayState::Ready;
    tap(Action::Spectrum);
    tick();
    assert(view == View::Spectrum && spectrum && cachedSound.count == SampleCount);
    for (uint32_t i = 0; i < SampleCount; ++i)
        cachedSound.samples.get()[i] = 16000 * sinf(i * 2 * M_PI * 1000 / 16000);
    spectrum->analyze(cachedSound.samples.get(), SampleCount, 0);
    assert(spectrum->intensity[150][7] > 225 && spectrum->intensity[150][19] < 10);
    cachedSound.samples.get()[0] = -130;
    cachedSound.samples.get()[SampleCount - 1] = 72;
    tap(Action::PlayMode, TAB5_EVP_PLAY_NORMAL);
    const int normal = spectrum->cursorX;
    assert(normal > 0 && contains("Finding at 0.25 s"));
    // Live volume adjustment in Spectrogram view while playing!
    const int clipsInSpectrum = clipRequests;
    tap(Action::Volume, 1);
    assert(mockVolume == 230 && contains("90%") && speakerActive && clipRequests == clipsInSpectrum);
    tap(Action::Volume, -1);
    assert(mockVolume == 204 && contains("80%") && speakerActive && clipRequests == clipsInSpectrum);
    tap(Action::PlayMode, TAB5_EVP_PLAY_HALF_SPEED);
    assert(abs(normal - spectrum->cursorX * 2) <= 1);
    tap(Action::PlayMode, TAB5_EVP_PLAY_REVERSE);
    assert(spectrum->cursorX > normal);
    tap(Action::Findings);
    assert(!speakerActive);
}

static void checkRetuneAndSessionNote() {
    card = {};
    card.note = {};
    card.note.id = 1;
    card.note.valid = true;
    card.note.dominantSource = capture::Wifi | capture::Ble;
    card.note.dominantCount = 5901;
    card.note.totalFindings = 5958;
    card.note.recommendedLimit = 19;
    card.note.floodGuardedMask = capture::Wifi | capture::Ble;
    openLatest(false);
    assert(view == View::Findings);
    assert(contains("5901 alerts") && contains("Raise limit"));
    // Also exercise tightest Findings layout: banner + U028 trace + audio clip + volume control.
    tap(Action::Select, 3);
    assert(selected.at == 24 && findTarget(Action::Volume, -1).w && findTarget(Action::Volume, 1).w);
    tap(Action::Retune);
    assert(card.limits.radio == 19 && contains("Radio limit raised to 19 dB"));
    // Exercise count == 0 with banner active (e.g. empty Starred filter on flooded session).
    tap(Action::Filter, Starred);
    assert(!count && contains("No matching findings") && contains("Radio limit raised to 19 dB"));

    // Flood-guard-only banner (no dominant retune) renders notice without Raise limit button.
    card = {};
    card.note = {};
    card.note.id = 1;
    card.note.valid = true;
    card.note.floodGuardedMask = capture::Sound;
    openLatest(false);
    assert(contains("Auto-quieted steady Sound") && !findTarget(Action::Retune).w);
    card = {};
}

static void checkDeleteAll() {
    card = {};
    card.sessionCountOverride = 12;
    ui_review_open(false);
    tick();
    assert(view == View::Library && sessions == 12);
    assert(findTarget(Action::DeleteAll).w);

    // Disabled when USB banner or USB modal or Capture or Learn Room is active.
    card.usbBanner = gtx::BannerState::Copying;
    redraw = true;
    tick();
    assert(!findTarget(Action::DeleteAll).w);
    card.usbBanner = gtx::BannerState::Hidden;
    card.usbModal = true;
    redraw = true;
    tick();
    assert(!findTarget(Action::DeleteAll).w);
    card.usbModal = false;
    card.learnPhase = capture::LearnPhase::Sampling;
    redraw = true;
    tick();
    assert(!findTarget(Action::DeleteAll).w);
    card.learnPhase = capture::LearnPhase::Idle;
    redraw = true;
    tick();
    assert(findTarget(Action::DeleteAll).w);

    // Tap 1 -> 250 ms finger-lift debounce -> 5 s idle timeout resets cleanly.
    tap(Action::DeleteAll);
    assert(deleteAllTaps == 1 && contains("Tap 2 more times to delete all 12 hunts"));
    assert(!findTarget(Action::DeleteAll).w && findTarget(Action::DeleteAllCancel).w);
    tick(100);
    assert(!findTarget(Action::DeleteAll).w);
    tick(200);
    assert(findTarget(Action::DeleteAll).w);
    tick(5000);
    assert(deleteAllTaps == 0 && !findTarget(Action::DeleteAllCancel).w);

    // Cancel and closing Review both reset armed state.
    tap(Action::DeleteAll);
    assert(deleteAllTaps == 1);
    tap(Action::DeleteAllCancel);
    assert(deleteAllTaps == 0);
    tap(Action::DeleteAll);
    assert(deleteAllTaps == 1);
    ui_review_close();
    assert(deleteAllTaps == 0);

    // Full 3-tap Delete All -> live progress -> clean completion.
    ui_review_open(false);
    tick();
    card.tripwireArmed = true;
    tap(Action::DeleteAll);
    assert(deleteAllTaps == 1);
    tick(260);
    assert(findTarget(Action::DeleteAll).w);
    tap(Action::DeleteAll);
    assert(deleteAllTaps == 2 && contains("Tap 1 more time - permanent!"));
    assert(!findTarget(Action::DeleteAll).w);
    tick(260);
    assert(findTarget(Action::DeleteAll).w);
    tap(Action::DeleteAll);
    assert(card.deleteAllStarts == 1 && card.tripwireDisarms == 1 && view == View::DeletingAll);
    assert(ui_review_busy() && ui_review_delete_busy());
    assert(contains("Deleting hunts...") && contains("Keep the card inserted."));

    card.delAll.deletedCount = 5;
    tick(100);
    assert(contains("Deleting 5 / 12..."));

    card.delAll.running = false;
    card.delAll.done = true;
    card.delAll.deletedCount = 12;
    card.delAll.failedCount = 0;
    card.delAll.lastOutcome = capture::DeleteOutcome::Ok;
    card.sessionCountOverride = 0;
    tick(100);
    assert(view == View::Library && !ui_review_busy() && !ui_review_delete_busy());
    assert(card.deleteAllClears == 1 && contains("Deleted all 12 hunts."));

    // Partial skip (unexpected files) shows amber summary cleanly.
    card.sessionCountOverride = 4;
    ui_review_open(false);
    tick();
    tap(Action::DeleteAll);
    tick(260);
    tap(Action::DeleteAll);
    tick(260);
    tap(Action::DeleteAll);
    assert(view == View::DeletingAll);
    card.delAll.running = false;
    card.delAll.done = true;
    card.delAll.deletedCount = 3;
    card.delAll.failedCount = 1;
    card.delAll.totalCount = 4;
    card.delAll.lastOutcome = capture::DeleteOutcome::BadReq;
    card.sessionCountOverride = 1;
    tick(100);
    assert(view == View::Library && contains("Deleted 3 of 4 hunts. 1 skipped (unexpected files)."));
    card = {};
}

int main() {
    for (bool portrait : {false, true}) {
        g_fb_w = portrait ? 720 : 1280;
        g_fb_h = portrait ? 1280 : 720;
        std::fill_n(screen, ScreenPixels + 2, Guard);
        checkReadings();
        checkReplayRange();
        checkStream();
        checkStillReplay();
        checkMotionSound();
        checkSound();
        checkPhoto();
        checkSpectrum();
        checkDelete();
        checkRetuneAndSessionNote();
        checkDeleteAll();
    }
    puts("The Review tests passed in both orientations.");
}
