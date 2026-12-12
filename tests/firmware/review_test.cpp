#include <cassert>
#include <cstdlib>
#include <string>
#include <vector>

constexpr int MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
static void *heap_caps_malloc(size_t size, int) { return malloc(size); }
#include "ui_review.cpp"

static uint32_t nowMs;
static bool holdReplay, legacyLog;
static int requestedStep, currentIndex, frameDraws;
static std::vector<std::string> labels;
static bool contains(const char *text) {
    for (const auto &s : labels)
        if (s.find(text) != std::string::npos) return true;
    return false;
}

int16_t g_fb_w = 1280, g_fb_h = 720;
UiGhostPalette g_pal{};
bool ui_is_night_red() { return false; }
void ui_trace_icon(TraceIcon, int, int, uint16_t, uint16_t) {}
uint32_t tab5_hal_millis() { return nowMs; }
void tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h) {
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= g_fb_w && y + h <= g_fb_h);
}
void tab5_fb_mark_all_dirty() {}
void bm_fill_rect(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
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
void bm_draw_string(int16_t x, int16_t y, const char *text, uint16_t, uint16_t, BmFontId, BmTextAlign) {
    assert(x >= 0 && y >= 0 && x < g_fb_w && y < g_fb_h);
    labels.emplace_back(text);
}

namespace capture {
void refresh() {}
bool open(uint32_t) { return true; }
int sessionCount() { return 1; }
int findingCount() { return legacyLog ? MaxFindings : 5; }
bool session(int index, Session &out) {
    assert(index == 0);
    out = {1, 28800, 28800, uint32_t(findingCount()), "2026-03-01 14:22:11", false};
    return true;
}
Status status() {
    Status state{};
    state.phase = Phase::Done;
    state.selected = state.id = 1;
    return state;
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
        out.distanceMm = 3942;
    }
    if (at % 8 || at / 8 >= unsigned(findingCount())) return true;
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
            break;
        case 4: break;
    }
    out.available |= out.sources;
    return true;
}
bool finding(int index, Finding &out) {
    assert(index >= 0 && index < findingCount());
    return reading(index * 8, out);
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
    out = legacyLog ? Replay{15, 4, 7} : Replay{60, 15, 30};
    return ReplayState::Ready;
}
bool frame(int index, int frameStep, Frame &out) {
    assert(index == currentIndex && frameStep >= 0 && frameStep < (legacyLog ? 15 : 60));
    ++frameDraws;
    requestedStep = frameStep;
    out = {};
    out.light = frameStep;
    out.level = frameStep / 4;
    out.cells[frameStep] = frameStep * 4;
    return frameStep != 1;
}
} // namespace capture

static bool requestPending, requestAudio, rejectRequest, rejectClip, speakerActive, speakerFailed;
static ReplayState cardResult;
static int clipRequests, photoDraws;
constexpr uint32_t SampleCount = 16000;
constexpr uint16_t PhotoColor = 0x294d;
void bm_blit_rgb565(int16_t x, int16_t y, int16_t w, int16_t h, const uint16_t *src) {
    assert(w == TAB5_CAM_PREVIEW_W && h == TAB5_CAM_PREVIEW_H);
    assert(x >= 0 && y >= UI_TOPBAR_H && x + w <= g_fb_w && y + h <= g_fb_h);
    assert(src[0] == PhotoColor && src[w * h - 1] == PhotoColor);
    ++photoDraws;
}

namespace capture {
bool requestMedia(uint32_t at, bool audio) {
    assert(at == 24);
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
    } else {
        constexpr int pixels = TAB5_CAM_PREVIEW_W * TAB5_CAM_PREVIEW_H;
        out.pixels.reset(static_cast<uint16_t *>(malloc(pixels * sizeof(uint16_t))));
        for (int i = 0; i < pixels; ++i) out.pixels[i] = PhotoColor;
    }
    return ReplayState::Ready;
}
} // namespace capture

bool tab5_audio_play_clip(const int16_t *samples, uint32_t n) {
    assert(samples && n == SampleCount && samples[0] == -130 && samples[n - 1] == 72);
    ++clipRequests;
    speakerActive = !rejectClip;
    return speakerActive;
}
bool tab5_audio_clip_playing() { return speakerActive; }
bool tab5_audio_clip_failed() { return speakerFailed; }
void tab5_audio_stop_clip() { speakerActive = false; }

static void tick(uint32_t ms = 10, int x = -1, int y = -1) {
    labels.clear();
    nowMs += ms;
    tab5_touch_state_t touch{};
    touch.primary_just_pressed = touch.primary_down = x >= 0;
    touch.primary_x = x;
    touch.primary_y = y;
    assert(!ui_review_frame(&touch, false));
    for (int i = 0; i < targetCount; ++i) {
        const auto &r = targets[i].area;
        assert(r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0);
        assert(r.x + r.w <= g_fb_w && r.y + r.h <= g_fb_h);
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
    ui_review_open(true);
    tick();
    tick();
    assert(view == View::Findings && count == capture::findingCount());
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
    assert(requestedStep == 0 && playing);
    // The clock wraps as the replay continues. A missing frame must leave a gap.
    int gaps = 0;
    for (int ms = 1; ms <= 1000 * steps / fps; ++ms) {
        tick(1);
        assert(requestedStep == ms * fps / 1000 % steps);
        if (contains("No reading")) ++gaps;
    }
    assert(gaps == 1 && frameDraws == before + steps + 1);
    tap(Action::Position, trigger);
    assert(!playing && requestedStep == trigger && contains("+0.00 s"));
    tick(1001);
    assert(requestedStep == trigger);
    tap(Action::Pause);
    tick(1000);
    assert(playing && requestedStep == trigger + fps);
    tap(Action::Findings);
    assert(view == View::Findings);
}

static void checkReadings() {
    openLatest(true);
    assert(!findTarget(Action::Filter, PortA).w);
    assert(!findTarget(Action::Play).w && !findTarget(Action::Photo).w);
    checkMotion();
    openLatest(false);
    tap(Action::Filter, PortA);
    assert(count == 4 && !findTarget(Action::Motion).w);
    tap(Action::Filter, Linked);
    assert(count == 2 && selected.at == 8 && contains("2 sensors"));
    tap(Action::Select, 1);
    assert(selected.at == 24 && contains("8 sensors"));
    tap(Action::Readings);
    assert(contains("63.5 dB") && contains("41.5 mg") && contains("35.0 %"));
    assert(contains("U016") && contains("-12.3") && contains("124.7"));
    assert(contains("U028") && contains("29.4") && contains("3942 mm"));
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
    checkMotion();
}

static void finishRequest(Action action, ReplayState result) {
    cardResult = ReplayState::Loading;
    tap(action);
    assert(requestPending && requestAudio == (action == Action::Play));
    cardResult = result;
    tick();
    assert(!requestPending);
}

static void checkSound() {
    assert(view == View::Findings && selected.at == 24);
    tap(Action::Trends);
    assert(findTarget(Action::Timeline).w && contains("63.5 dB") && contains("41.5 mg"));
    tap(Action::Findings);

    const int before = clipRequests;
    cardResult = ReplayState::Loading;
    tap(Action::Play);
    tick();
    assert(requestPending && requestAudio && !speakerActive);
    tap(Action::Play);
    assert(!requestPending && clipRequests == before);
    tap(Action::Play);
    assert(requestPending);
    tap(Action::Select, 4);
    cardResult = ReplayState::Ready;
    tick();
    assert(!requestPending && clipRequests == before);
    assert(!findTarget(Action::Play).w && !findTarget(Action::Photo).w);
    tap(Action::Select, 3);

    rejectRequest = true;
    tap(Action::Play);
    assert(!requestPending && clipRequests == before && contains("card is busy"));
    rejectRequest = false;
    finishRequest(Action::Play, ReplayState::Missing);
    assert(clipRequests == before && contains("Cannot read the sound clip"));
    rejectClip = true;
    finishRequest(Action::Play, ReplayState::Ready);
    assert(!speakerActive && clipRequests == before + 1 && contains("Cannot play the sound clip"));
    rejectClip = false;
    finishRequest(Action::Play, ReplayState::Ready);
    assert(speakerActive && contains("Stop sound"));
    speakerActive = false;
    speakerFailed = true;
    tick();
    assert(contains("speaker stopped"));
    speakerFailed = false;
    finishRequest(Action::Play, ReplayState::Ready);
    assert(speakerActive);
    tap(Action::Play);
    assert(!speakerActive);
    finishRequest(Action::Play, ReplayState::Ready);
    assert(speakerActive);
    tap(Action::Select, 4);
    assert(!speakerActive);
    tap(Action::Select, 3);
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
    assert(speakerActive);
    tap(Action::Shift, 1);
    assert(!speakerActive);
    tap(Action::Shift, -1);
    finishRequest(Action::Play, ReplayState::Ready);
    assert(speakerActive);
    ui_review_close();
    assert(!speakerActive && !requestPending);
}

int main() {
    for (bool portrait : {false, true}) {
        g_fb_w = portrait ? 720 : 1280;
        g_fb_h = portrait ? 1280 : 720;
        checkReadings();
        checkSound();
        checkPhoto();
    }
    puts("The Review tests passed in both orientations.");
}
