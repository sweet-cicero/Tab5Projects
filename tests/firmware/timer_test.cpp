#include "tab5_capture.h"
#include "guide_pages.h"
#include "ui_plots.h"
#include "ui_review.h"
#include "ui_trace.h"
#include <cassert>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <utility>

static uint32_t now;
static int brightness, stops, sfxCount, dimNotified;
static uint8_t mockVolume = 204;
static int volumeSetCount;
static bool mockMotionSound = true;
static int motionSoundSetCount;
static int startLearnCount, skipStepBackCount, skipVerdictCount, cancelLearnCount, testSensorsCount;
static bool lastLearnArmAfter;
static uint32_t lastLearnSecs;
static bool dirty, sdMounted;
static char timer[32] = "", screen[32] = "";
static tab5_touch_state_t touch;
static capture::Status state{};
static capture::Thresholds savedLimits;
static capture::Options savedChoices;
static capture::RoomConfig savedRoom;
static capture::LiveSnapshot mockLiveSnap{};
static capture::LearnStatus mockLearn{};
static capture::ArmedDiagnostics mockDiag{};
static bool camPreviewFlag;
static bool failSave, saveError, photos, clips, frames;
static uint32_t duration;
struct Label {
    int x, y;
    uint16_t color;
};
static std::map<std::string, Label> labels;
int16_t g_fb_w = 1280, g_fb_h = 720;
uint16_t tab5_display_width() { return g_fb_w; }
uint16_t tab5_display_height() { return g_fb_h; }
tab5_orientation_t tab5_display_get_orientation() {
    return g_fb_h > g_fb_w ? TAB5_ORIENT_PORTRAIT : TAB5_ORIENT_LANDSCAPE;
}
bool tab5_display_is_orientation_locked() { return false; }
void tab5_display_set_orientation_lock(bool) {}
void tab5_display_set_brightness(uint8_t b) { brightness = b; }
uint32_t tab5_hal_millis() { return now; }
uint32_t tab5_hal_frame_dt_ms() { return 16; }
const tab5_touch_state_t *tab5_touch_get_state() { return &touch; }
const tab5_rtc_time_t *tab5_rtc_get_time() {
    static tab5_rtc_time_t t{};
    return &t;
}
const tab5_power_state_t *tab5_power_get_state() {
    static tab5_power_state_t p{};
    return &p;
}
const tab5_imu_state_t *tab5_imu_get_state() {
    static tab5_imu_state_t p{};
    return &p;
}
const tab5_storage_state_t *tab5_storage_get_state() {
    static tab5_storage_state_t p{};
    p.sd_mounted = sdMounted;
    return &p;
}
const tab5_grove_ghost_state_t *tab5_grove_ghost_get_state() {
    static tab5_grove_ghost_state_t g{};
    return &g;
}
void tab5_grove_ghost_arm_tripwire(bool) {}
void tab5_audio_play_sfx(tab5_sfx_t) { ++sfxCount; }
void tab5_audio_play_tone(uint16_t, uint16_t) {}
uint8_t tab5_audio_get_volume() { return mockVolume; }
void tab5_audio_set_volume(uint8_t v) { mockVolume = v; ++volumeSetCount; }
bool tab5_audio_get_motion_sound() { return mockMotionSound; }
void tab5_audio_set_motion_sound(bool enabled) { mockMotionSound = enabled; ++motionSoundSetCount; }
// Only a transfer that covers the timer can change its visible value.
void tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (x <= 1045 && x + w > 1045 && y <= 308 && y + h > 308)
        dirty = true;
}
void tab5_fb_mark_all_dirty() { dirty = true; }
void tab5_fb_present_dirty() {
    if (dirty)
        strcpy(screen, timer);
    dirty = false;
}
bool bm_gfx_begin_frame(int16_t, int16_t) { return true; }
void bm_gfx_init() {}
void bm_draw_card(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t, uint16_t, uint16_t) {}
void bm_fill_rect(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_rect(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_round_rect(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_stroke_round_rect(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_stroke_round_rect2(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_circle(int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_circle(int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_line(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_thick_line(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_triangle(int16_t, int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_hline(int16_t, int16_t, int16_t, uint16_t) {}
void bm_vline(int16_t, int16_t, int16_t, uint16_t) {}
int32_t bm_sin_q14(int) { return 0; }
int32_t bm_cos_q14(int) { return 0; }
int16_t bm_text_width(const char *, BmFontId) { return 0; }
void bm_draw_string(int16_t x, int16_t y, const char *str, uint16_t color, uint32_t, BmFontId font, BmTextAlign) {
    labels[str] = {x, y, color};
    if (font == BM_FONT_40 && strchr(str, ':'))
        snprintf(timer, sizeof(timer), "%s", str);
    if (strstr(str, "could not save the limits")) saveError = true;
}
const char *ui_review_help(int) { return nullptr; }
bool ui_review_busy() { return false; }
bool ui_review_frame(const tab5_touch_state_t *, bool) { return false; }
void ui_review_open(bool) {}
void ui_review_close() {}
void ui_plots_frame(const UiRect &, bool, bool) {}
bool ui_plots_touch(const UiRect &, const tab5_touch_state_t *, bool) { return false; }
void ui_trace_icon(TraceIcon, int, int, uint16_t, uint16_t) {}
#define MOCK(name)                                                                                           \
    void ui_##name##_init() {}                                                                               \
    void ui_##name##_update(const tab5_touch_state_t *, float, bool) {}
MOCK(home)
MOCK(evp)
MOCK(seismo)
MOCK(camera)
MOCK(rf)
MOCK(grove)
#undef MOCK

namespace capture {
Status status() { return state; }
bool active() { return state.phase == Phase::Running; }
bool start(uint32_t seconds, bool savePhotos, bool saveClips, bool saveFrames) {
    duration = seconds;
    photos = savePhotos;
    clips = saveClips;
    frames = saveFrames;
    return true;
}
Thresholds thresholds() { return savedLimits; }
Options options() { return savedChoices; }
bool setOptions(const Options &value) {
    if (failSave) return false;
    savedChoices = value;
    return true;
}
bool setThresholds(const Thresholds &limits) {
    if (failSave) return false;
    savedLimits = limits;
    return true;
}
void stop() { ++stops; }
void refresh() {}
int sessionCount() { return 0; }
bool session(int, Session &) { return false; }
bool testSensors() { ++testSensorsCount; return true; }
Finding live() { return {}; }
LiveSnapshot liveSnapshot() { return mockLiveSnap; }
void requestCameraPreview(bool enable) { camPreviewFlag = enable; }
bool cameraPreviewActive() { return camPreviewFlag; }
void notifyScreenDim() { ++dimNotified; }
RoomConfig roomConfig() { return savedRoom; }
bool setRoomConfig(const RoomConfig &cfg) {
    if (failSave) return false;
    savedRoom = cfg;
    return true;
}
Thresholds presetThresholds(RoomPreset preset) {
    switch (preset) {
    case RoomPreset::Quiet: return {12, 30, 8, 5, 8};
    case RoomPreset::Noisy: return {20, 75, 15, 10, 15};
    default: return {};
    }
}
bool startLearn(bool armAfter, uint32_t armSeconds) {
    ++startLearnCount;
    lastLearnArmAfter = armAfter;
    lastLearnSecs = armSeconds;
    mockLearn = {};
    mockLearn.phase = LearnPhase::StepBack;
    mockLearn.armAfter = armAfter;
    mockLearn.targetSeconds = armSeconds;
    mockLearn.phaseDurationMs = 5000;
    mockLearn.suggested = savedLimits;
    return true;
}
void skipStepBack() {
    ++skipStepBackCount;
    mockLearn.phase = LearnPhase::Sampling;
    mockLearn.elapsedMs = 0;
    mockLearn.phaseDurationMs = 10000;
}
void skipVerdictArmNow() {
    ++skipVerdictCount;
    mockLearn.phase = LearnPhase::Idle;
    duration = mockLearn.targetSeconds;
    photos = savedChoices.photos;
    clips = savedChoices.soundClips;
    frames = savedChoices.motionFrames;
}
void cancelLearn() {
    ++cancelLearnCount;
    mockLearn = {};
}
LearnStatus learnStatus() { return mockLearn; }
ArmedDiagnostics armedDiagnostics() { return mockDiag; }
} // namespace capture

static void checkTimer(bool timed, bool night, uint32_t start) {
    labels.clear();
    ui_set_night_red(night);
    state.phase = capture::Phase::Running;
    state.duration = timed ? 60 : 0;
    stops = 0;
    const int dimBefore = dimNotified;
    for (unsigned second = 0; second < 49; ++second) {
        now = start + second * 1000;
        state.elapsed = second;
        // Both taps hit Stop. The first tap must only restore the backlight.
        touch.primary_down = touch.primary_just_pressed = second == 46 || second == 48;
        touch.primary_x = 1045;
        touch.primary_y = 550;
        tab5_ui_update();
        assert(!labels.count("How to use"));
        const unsigned displayed = timed ? 60 - second : second;
        char expected[16];
        snprintf(expected, sizeof(expected), "00:%02u:%02u", displayed / 60, displayed % 60);
        assert(strcmp(screen, expected) == 0);
        assert(brightness == (second >= 30 && second < 46 ? 5 : (night ? 65 : 235)));
        assert(stops == int(second == 48));
    }
    assert(dimNotified == dimBefore + 1);
    touch = {};
    state.phase = capture::Phase::Idle;
    tab5_ui_update();
}

static void tap(int x, int y, int holdMs = 0) {
    labels.clear();
    touch.primary_x = x;
    touch.primary_y = y;
    touch.primary_down = touch.primary_just_pressed = true;
    tab5_ui_update();
    touch.primary_just_pressed = false;
    for (int ms = 0; ms < holdMs; ms += 10) {
        now += 10;
        tab5_ui_update();
    }
    touch = {};
    tab5_ui_update();
}

static void tapLabel(const std::string &text) {
    if (!labels.count(text)) fprintf(stderr, "The screen did not show \"%s\".\n", text.c_str());
    const auto label = labels.at(text);
    assert(label.x >= 0 && label.x < g_fb_w && label.y >= 0 && label.y < g_fb_h);
    tap(label.x, label.y);
}

static void rotateScreen() {
    labels.clear();
    std::swap(g_fb_w, g_fb_h);
    tab5_ui_update();
}

static void checkLines(const char *text) {
    std::istringstream page(text);
    for (std::string line; std::getline(page, line);) assert(labels.count(line));
}

static void checkLesson(const char *text, bool armExample) {
    if (armExample) {
        // The example must not start a capture or leave the lesson.
        duration = UINT32_MAX;
        ui_request_full_redraw();
        tapLabel("ARM ALL SENSORS");
        assert(duration == UINT32_MAX);
    }
    checkLines(text);
    const auto end = strrchr(text, '\n');
    assert(end);
    const auto last = labels.at(end + 1);
    assert(last.color == g_pal.amber);
    const auto example = labels.at("Example");
    assert(example.x < g_fb_w && example.y < labels.at("Back").y);
    assert(ui_is_portrait() ? example.y > last.y : example.x > g_fb_w / 2);
}

static void checkTopics() {
    constexpr size_t count = std::size(guidePages) - 1;
    static_assert(count == 24);
    const size_t columns = ui_is_portrait() ? 2 : 3;
    auto title = [](size_t i) { return std::string(guidePages[i], strcspn(guidePages[i], "\n")); };
    int previous = -1;
    for (size_t i = 0; i < count; ++i) {
        const auto label = labels.at(title(i));
        if (i && i % columns) assert(label.y == labels.at(title(i - 1)).y);
        if (i >= columns) assert(label.y >= labels.at(title(i - columns)).y + 74);
        const int position = label.y * g_fb_w + label.x;
        assert(position > previous);
        previous = position;
    }
    tapLabel(title(count - 1));
    rotateScreen();
    assert(labels.count(title(count - 1)) && labels.count("Done"));
    tapLabel("Back");
    rotateScreen();
    assert(labels.count(title(count - 2)));
    tapLabel("Topics");
    tapLabel(title(0));
    for (size_t i = 0; i < count; ++i) {
        assert(labels.count("How to use"));
        checkLesson(guidePages[i], i == 5);
        if (i == 0) {
            assert(labels.count("Home") && labels.count("PKE") && labels.count("EVP") &&
                   labels.count("Music") && labels.count("Cam") && labels.count("RF") &&
                   labels.count("Port A"));
            assert(!labels.count("Score") && !labels.count("Voice") && !labels.count("Radio"));
        }
        if (i == 19) assert(labels.count("Optional sensor") && !labels.count("EMF meter"));
        if (i == 21) assert(labels.count("Optional U172 doorway sensor"));
        if (i == 22) assert(labels.count("U028 NCIR"));
        tapLabel(i + 1 == count ? "Done" : "Next");
    }
    assert(labels.count("ARM ALL SENSORS"));
}

static void checkStep(size_t step) {
    constexpr const char *examples[] = {
        "Watch the room", "Wireless signals", "36 dB", "Live view",
        "Use timer", "ON", "Card ready", "10 s",
        "19:31:10", "At trigger", "99 mg", "Play sound",
        "Clap", "No findings", "STOP AND SAVE", "Review"
    };
    static_assert(std::size(examples) + 1 == std::size(firstHunt));
    assert(labels.count("First hunt") && labels.count("Close"));
    assert(labels.count(std::to_string(step) + " / 16"));
    assert(labels.count("Restart") == (step > 1));
    assert(labels.count(examples[step - 1]));
    checkLesson(firstHunt[step - 1], step == 7);
}

static void checkLore(size_t huntStep) {
    constexpr const char *examples[] = {
        "Record 5 s", "Peak  102 mg", "At trigger", "Brightness",
        "1 dB", "3137 mW", "31.8 C", "36 / 100",
        "10.4 mG", "20.9 C", "26.7 C", "550 mm"
    };
    constexpr size_t count = std::size(ghostLore) - 1;
    static_assert(count == 12 && !ghostLore[count]);
    static_assert(std::size(examples) == count);
    tapLabel("Ghost lore");
    assert(labels.count("1 / 12"));
    tapLabel("Next");
    tapLabel("First hunt");
    checkStep(huntStep);
    tapLabel("Topics");
    tapLabel("Ghost lore");
    tapLabel("Next");
    tapLabel("Back");
    for (size_t i = 0; i < count; ++i) {
        assert(labels.count("Ghost lore") && labels.count(std::to_string(i + 1) + " / 12"));
        assert(labels.count(examples[i]));
        if (i >= 4 && i <= 6) assert(!labels.count("RF & Drain") && !labels.count("Rescan 2.4 GHz"));
        if (i == 8) assert(labels.count("Optional magnetic sensor") && labels.count("EMF meter"));
        checkLesson(ghostLore[i], false);
        tapLabel(i + 1 == count ? "Done" : "Next");
    }
    checkStep(huntStep);
}

static void checkGuide() {
    static_assert(std::size(firstHunt) == 17 && !firstHunt[16]);
    tapLabel("Set timer");
    tapLabel("Use timer");
    tapLabel("How to use");
    checkStep(1);
    tapLabel("Next");
    rotateScreen();
    checkStep(2);
    tapLabel("Next");
    tapLabel("Back");
    rotateScreen();
    checkStep(2);
    tapLabel("Close");
    assert(labels.count("ARM ALL SENSORS"));
    tapLabel("How to use");
    checkStep(2);
    tapLabel("Topics");
    tapLabel("First hunt");
    checkStep(2);
    checkLore(2);
    tapLabel("Ghost lore");
    tapLabel("Topics");
    checkTopics();
    tapLabel("How to use");
    checkStep(2);
    tapLabel("Restart");
    for (size_t step = 1; step <= 16; ++step) {
        checkStep(step);
        tapLabel(step == 16 ? "Go to Home" : "Next");
    }
    assert(labels.count("ARM ALL SENSORS") && duration == UINT32_MAX);
    tapLabel("How to use");
    checkStep(1);
    tapLabel("Close");
    assert(labels.count("ARM ALL SENSORS"));
}

static void checkToolHelp() {
    ui_navigate(TAB5_SCREEN_HOME, false);
    tab5_ui_update();
    tapLabel("HELP");
    assert(labels.count("Read the score"));
    assert(labels.count("Psychokinetic energy (PKE) is a term"));
    tapLabel("Close");

    ui_navigate(TAB5_SCREEN_EVP, false);
    tab5_ui_update();
    tapLabel("HELP");
    assert(labels.count("Listen for voices"));
    assert(labels.count("An electronic voice phenomenon (EVP)"));
    tapLabel("Close");

    ui_navigate(TAB5_SCREEN_CAMERA, false);
    tab5_ui_update();
    tapLabel("HELP");
    tapLabel("Next");
    assert(labels.count("If you have an optional U016 thermal camera,"));
    tapLabel("Next");
    assert(labels.count("Set up the tripod"));
    assert(labels.count("The adult fits the tripod screw there."));
    assert(labels.count("The adult spreads all three blue feet."));
    assert(labels.count("The adult checks that the Tab5 is steady."));
    tapLabel("Done");

    ui_navigate(TAB5_SCREEN_RF, false);
    tab5_ui_update();
    tapLabel("HELP");
    assert(labels.count("Radio frequency (RF) tells you how fast"));
    assert(labels.count("Bluetooth Low Energy (BLE) lets nearby"));
    tapLabel("Next");
    assert(labels.count("Gigahertz (GHz) measure radio frequency."));
    assert(labels.count("Watch the strongest Wi-Fi signal change."));
    tapLabel("Next");
    assert(labels.count("The scan itself can use more power."));
    tapLabel("Next");
    assert(labels.count("Antenna and power"));
    tapLabel("Done");
    assert(ui_get_active_screen() == TAB5_SCREEN_RF);
}

static void checkPortHelp() {
    ui_navigate(TAB5_SCREEN_GROVE, false);
    tab5_ui_update();
    tapLabel("HELP");
    assert(labels.count("Port A sensors are optional."));
    tapLabel("Next");
    assert(labels.count("The electromagnetic field (EMF) meter"));
    assert(labels.count("Keep the sensor still and away from metal."));
    assert(labels.count("a magnet, speaker, or spinning fan!"));
    tapLabel("Next");
    assert(labels.count("If you have an optional U016 thermal camera,"));
    assert(labels.count("A heat map shows warm and cool spots."));
    tapLabel("Next");
    assert(labels.count("If you have an optional U028 non-contact"));
    assert(labels.count("to check the temperature of one spot."));
    tapLabel("Next");
    assert(labels.count("If you have an optional U172 doorway sensor,"));
    assert(labels.count("It measures the time of flight (ToF) of light."));
    tapLabel("Done");
    assert(ui_get_active_screen() == TAB5_SCREEN_GROVE);
    ui_navigate(TAB5_SCREEN_TRACE, false);
    tab5_ui_update();
}

static void checkLimits(bool portrait) {
    g_fb_w = portrait ? 720 : 1280;
    g_fb_h = portrait ? 1280 : 720;
    ui_set_night_red(portrait);
    tab5_ui_update();
    const int optionsY = portrait ? 1012 : 467;
    const int limitsX = portrait ? 522 : 1140;
    const int optX = g_fb_w / 2 - 328;
    const int optY = (g_fb_h + UI_TOPBAR_H - 616) / 2;
    assert(optX >= 0 && optX + 656 <= g_fb_w && optY >= UI_TOPBAR_H && optY + 616 <= g_fb_h);
    const int optCancelX = optX + 24 + 148;
    const int optApplyX = optX + 336 + 148;
    const int optBtnY = optY + 520 + 38;
    const int optRowX = optX + 24 + 304;
    const int optRow1Y = optY + 180 + 35;
    const int optRow2Y = optY + 256 + 35;
    const int volMinusX = optX + 24 + 286 + 35;
    const int volPlusX = optX + 24 + 526 + 35;
    const int volBtnY = optY + 334 + 8 + 30;
    mockVolume = 204;
    tap(portrait ? 198 : 950, optionsY);
    assert(ui_trace_panel() == TracePanel::Options);
    assert(labels.count("Speaker volume") && labels.count("80%"));
    tapLabel("USB accessories");
    assert(ui_trace_panel() == TracePanel::Accessories);
    assert(labels.count("USB-A power") && labels.count("Copy latest session"));
    assert(labels.count("Camera") && labels.count("Microphone"));
    tapLabel("Back");
    assert(ui_trace_panel() == TracePanel::Options);
    assert(labels.count("Save motion frames"));
    assert(labels.count("Speaker volume") && labels.count("80%"));
    assert(labels.count("15 fps") && labels.count("30 fps"));
    assert(!savedChoices.bright30 && !savedChoices.fahrenheit);
    assert(labels.count("Celsius") && labels.count("Fahrenheit"));
    tapLabel("Fahrenheit");
    tap(optCancelX, optBtnY);
    assert(!savedChoices.fahrenheit);
    tap(portrait ? 198 : 950, optionsY);
    tapLabel("Fahrenheit");
    tapLabel("30 fps");
    tap(optApplyX, optBtnY);
    assert(savedChoices.fahrenheit && savedChoices.bright30 && labels.count("Motion at 30 fps + photos + sound"));
    tap(portrait ? 198 : 950, optionsY);
    tapLabel("Celsius");
    tapLabel("15 fps");
    assert(savedChoices.photos && savedChoices.soundClips && savedChoices.motionFrames);
    tap(optApplyX, optBtnY);

    // Replay sound toggle inside Options modal: default ON, Cancel leaves untouched, Apply persists,
    // survives USB Accessories round-trip, and respects save failure retry in BOTH orientations!
    // Also verify all Options modal interactive rects stay inside the screen with zero pairwise overlap.
    {
        const UiRect optRects[] = {
            {int16_t(optX + 353), int16_t(optY + 14),  279, 58}, // USB accessories
            {int16_t(optX + 24),  int16_t(optY + 104), 608, 70}, // Save motion frames
            {int16_t(optX + 24),  int16_t(optY + 180), 608, 70}, // Save photos
            {int16_t(optX + 24),  int16_t(optY + 256), 608, 70}, // Save sound clips
            {int16_t(optX + 24),  int16_t(optY + 334), 608, 76}, // Speaker volume row
            {int16_t(optX + 24),  int16_t(optY + 448),  94, 54}, // Celsius
            {int16_t(optX + 126), int16_t(optY + 448), 116, 54}, // Fahrenheit
            {int16_t(optX + 258), int16_t(optY + 448),  89, 54}, // 15 fps
            {int16_t(optX + 355), int16_t(optY + 448),  89, 54}, // 30 fps
            {int16_t(optX + 460), int16_t(optY + 448), 172, 54}, // Replay sound
            {int16_t(optX + 24),  int16_t(optY + 520), 296, 76}, // Cancel
            {int16_t(optX + 336), int16_t(optY + 520), 296, 76}, // Apply
        };
        for (size_t i = 0; i < std::size(optRects); ++i) {
            const auto &a = optRects[i];
            assert(a.x >= optX && a.x + a.w <= optX + 656);
            assert(a.y >= optY && a.y + a.h <= optY + 616);
            assert(a.x >= 0 && a.x + a.w <= g_fb_w && a.y >= UI_TOPBAR_H && a.y + a.h <= g_fb_h);
            for (size_t j = i + 1; j < std::size(optRects); ++j) {
                const auto &b = optRects[j];
                const bool ov = a.x < b.x + b.w && b.x < a.x + a.w &&
                                a.y < b.y + b.h && b.y < a.y + a.h;
                assert(!ov);
            }
        }
    }
    mockMotionSound = true;
    const int msndSets0 = motionSoundSetCount;
    tap(portrait ? 198 : 950, optionsY);
    assert(ui_trace_panel() == TracePanel::Options);
    assert(labels.count("Replay sound") && labels.count("Sound: ON"));
    tapLabel("Sound: ON");
    assert(labels.count("Sound: OFF") && mockMotionSound && motionSoundSetCount == msndSets0);
    // Survives Accessories round-trip while uncommitted.
    tap(optX + 353 + 100, optY + 14 + 29); // USB accessories
    assert(ui_trace_panel() == TracePanel::Accessories);
    tapLabel("Back");
    assert(ui_trace_panel() == TracePanel::Options && labels.count("Sound: OFF"));
    // Cancel leaves original ON untouched.
    tap(optCancelX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Main && mockMotionSound && motionSoundSetCount == msndSets0);

    // Toggle OFF + Apply saves false (even after a failed options save retry).
    tap(portrait ? 198 : 950, optionsY);
    assert(labels.count("Sound: ON"));
    tapLabel("Sound: ON");
    assert(labels.count("Sound: OFF"));
    failSave = true;
    tap(optApplyX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Options && mockMotionSound);
    failSave = false;
    tap(optApplyX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Main && !mockMotionSound && motionSoundSetCount == msndSets0 + 1);

    // Reopen shows OFF, toggle back ON + Apply saves true cleanly.
    tap(portrait ? 198 : 950, optionsY);
    assert(labels.count("Sound: OFF"));
    tapLabel("Sound: OFF");
    assert(labels.count("Sound: ON"));
    tap(optApplyX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Main && mockMotionSound && motionSoundSetCount == msndSets0 + 2);

    // Speaker volume control inside Options modal: step +, clamp at 100%, Cancel rollback.
    mockVolume = 204;
    tap(portrait ? 198 : 950, optionsY);
    assert(ui_trace_panel() == TracePanel::Options && labels.count("80%"));
    const int sfxBeforeVol = sfxCount;
    tap(volPlusX, volBtnY);
    assert(mockVolume == 230 && labels.count("90%") && sfxCount == sfxBeforeVol + 1);
    tap(volPlusX, volBtnY);
    assert(mockVolume == 255 && labels.count("100%") && sfxCount == sfxBeforeVol + 2);
    const int setsAtMax = volumeSetCount;
    tap(volPlusX, volBtnY);
    assert(mockVolume == 255 && volumeSetCount == setsAtMax);
    tap(optCancelX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Main && mockVolume == 204);

    // Step all the way down to Muted (0%), verify clamping, survive Accessories round-trip, Cancel rollback.
    tap(portrait ? 198 : 950, optionsY);
    const uint8_t expectedDown[] = {179, 153, 128, 102, 77, 51, 26, 0};
    for (uint8_t exp : expectedDown) {
        tap(volMinusX, volBtnY);
        assert(mockVolume == exp);
    }
    assert(labels.count("Muted"));
    const int setsAtZero = volumeSetCount;
    tap(volMinusX, volBtnY);
    assert(mockVolume == 0 && volumeSetCount == setsAtZero);
    tap(volPlusX, volBtnY);
    assert(mockVolume == 26 && labels.count("10%"));
    tap(optX + 353 + 100, optY + 14 + 29); // USB accessories
    assert(ui_trace_panel() == TracePanel::Accessories);
    tapLabel("Back");
    assert(ui_trace_panel() == TracePanel::Options && labels.count("10%"));
    tap(optCancelX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Main && mockVolume == 204);

    // Apply commits new volume cleanly (even after a failed save retry), and ui_trace_home rolls back uncommitted edits.
    tap(portrait ? 198 : 950, optionsY);
    tap(volMinusX, volBtnY); // 70% (179)
    tap(volMinusX, volBtnY); // 60% (153)
    assert(mockVolume == 153 && labels.count("60%"));
    failSave = true;
    tap(optApplyX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Options && mockVolume == 153);
    failSave = false;
    tap(optApplyX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Main && mockVolume == 153);
    tap(portrait ? 198 : 950, optionsY);
    assert(labels.count("60%"));
    tap(volPlusX, volBtnY); // 70% (179)
    assert(mockVolume == 179);
    ui_trace_home();
    assert(ui_trace_panel() == TracePanel::Main && mockVolume == 153);
    mockVolume = 204;
    tab5_ui_update();

    assert(!savedChoices.fahrenheit);
    // Setup live mock snapshot: Sound noisy (triggers), Motion in LP-11 standby.
    mockLiveSnap = {};
    mockLiveSnap.ch[capture::ChSound] = {12.0f, 30.0f, 16.0f, 15.0f, true, false, false, 3};
    mockLiveSnap.ch[capture::ChVibration] = {4.0f, 3.0f, 6.0f, 45.0f, true, false, false, 1};
    mockLiveSnap.ch[capture::ChMotion] = {0.0f, 0.0f, 0.0f, 10.0f, false, false, true, 0};
    mockLiveSnap.ch[capture::ChRadio] = {1.5f, 4.5f, 2.0f, 6.0f, true, false, false, 1};
    savedRoom = {};
    savedRoom.learnOnArm = false; // First verify direct-arm options/timer path.

    tap(limitsX, optionsY);
    assert(ui_trace_panel() == TracePanel::Limits);
    assert(labels.count("Camera standby - tap Match Room"));
    assert(labels.count("Now 12 | Pk 16 - Will trigger!"));
    assert(labels.count("Quiet") && labels.count("Normal") && labels.count("Noisy"));
    assert(labels.count("Auto-Quiet ON") && labels.count("Match Room"));

    // Test preset switching & Auto-Quiet toggle.
    tapLabel("Noisy");
    tapLabel("Auto-Quiet ON");
    assert(labels.count("Auto-Quiet OFF"));
    tapLabel("Normal");
    tapLabel("Auto-Quiet OFF");
    assert(labels.count("Auto-Quiet ON"));

    // Compute exact stepper positions for new Alert Limits layout in both orientations.
    const int cardW = portrait ? 684 : 960;
    const int cardH = portrait ? 900 : 618;
    const int cx = (g_fb_w - cardW) / 2;
    const int cy = (g_fb_h + UI_TOPBAR_H - cardH) / 2;
    const int rowStart = cy + 140;
    const int rowH = portrait ? 128 : 78;
    auto minusX = [&]() { return portrait ? cx + 92 : cx + 663; };
    auto plusX = [&]() { return portrait ? cx + 592 : cx + 901; };
    auto stepY = [&](int idx) { return rowStart + rowH * idx + (portrait ? 90 : 39); };
    const int fy = cy + (portrait ? 804 : 540) + (portrait ? 38 : 33);
    const int fcolW = (cardW - 64) / 3;
    const int cancelBtnX = cx + 20 + fcolW / 2;
    const int defaultsBtnX = cx + 20 + fcolW + 12 + fcolW / 2;
    const int applyBtnX = cx + 20 + 2 * (fcolW + 12) + fcolW / 2;

    now = UINT32_MAX - 200;
    tap(plusX(), stepY(0), 550); // Hold adds two steps across clock wrap -> 18 dB.
    tap(minusX(), stepY(1));     // Vib -> 40 mg.
    tap(plusX(), stepY(2));      // Motion -> 11%.
    tap(minusX(), stepY(3));     // Radio -> 5 dB.
    for (int i = 0; i < 9; ++i) tap(minusX(), stepY(4)); // Wait -> 1 s.
    // Toggle Radio mute ON -> OFF -> ON (verifies Wifi|Ble bitmask).
    const int muteX = portrait ? cx + 618 : cx + 571;
    const int muteY = rowStart + rowH * 3 + (portrait ? 31 : 39);
    tap(muteX, muteY);

    tap(portrait ? 403 : 866, 38);
    assert(labels.count("Alert limits"));
    tapLabel("Next");
    assert(labels.count("Motion recordings"));
    assert(labels.count("Clips start up to 2 seconds before motion."));
    assert(labels.count("motion or when Capture ends."));
    assert(labels.count("Old hunts may have just a grid."));
    tapLabel("Close");
    failSave = true;
    saveError = false;
    tap(applyBtnX, fy);
    assert(saveError && ui_trace_panel() == TracePanel::Limits && savedLimits.sound == 15);
    failSave = false;
    tap(applyBtnX, fy);
    assert(ui_trace_panel() == TracePanel::Main);
    assert(savedLimits.sound == 18 && savedLimits.vibration == 40 && savedLimits.motion == 11);
    assert(savedLimits.radio == 5 && savedLimits.interval == 1);
    assert(savedRoom.mutedMask == (capture::Wifi | capture::Ble));

    tap(limitsX, optionsY);
    tap(defaultsBtnX, fy);
    tap(cancelBtnX, fy);
    assert(savedLimits.sound == 18);
    tap(limitsX, optionsY);
    tap(defaultsBtnX, fy);
    tap(applyBtnX, fy);
    assert(savedLimits.sound == 15 && savedLimits.vibration == 45 && savedLimits.motion == 10);
    assert(savedLimits.radio == 6 && savedLimits.interval == 8 && savedRoom.mutedMask == 0);
    savedRoom.learnOnArm = false; // Defaults re-enables learnOnArm; keep false for direct-arm checks below.

    // The guide and alert limits must preserve the timer and recording options.
    checkGuide();
    checkToolHelp();
    checkPortHelp();
    const int armX = portrait ? 360 : 1045;
    tap(armX, optionsY + 90);
    assert(duration == 3600 && photos && clips && frames);
    tap(armX, optionsY + 90);
    assert(photos && clips && frames);

    // Cancel must not change the next hunt. Apply keeps the choice across hunts.
    const int optionsX = portrait ? 198 : 950;
    tap(optionsX, optionsY);
    tapLabel("Save motion frames");
    tap(optCancelX, optBtnY);
    assert(labels.count("Motion at 15 fps + photos + sound"));
    tap(optionsX, optionsY);
    tapLabel("Save motion frames");
    failSave = true;
    tap(optApplyX, optBtnY);
    assert(ui_trace_panel() == TracePanel::Options);
    assert(labels.count("The tablet could not save these choices."));
    assert(savedChoices.motionFrames);
    failSave = false;
    tap(optApplyX, optBtnY);
    assert(labels.count("Motion frames OFF + photos + sound"));
    tap(armX, optionsY + 90);
    assert(photos && clips && !frames);
    tap(optionsX, optionsY);
    tapLabel("Save photos");
    tap(optRowX, optRow2Y);
    tap(optApplyX, optBtnY);
    assert(labels.count("Motion frames OFF"));
    for (int i = 0; i < 2; ++i) {
        tap(armX, optionsY + 90);
        assert(!photos && !clips && !frames);
    }
    tap(optionsX, optionsY);
    tapLabel("Save motion frames");
    tap(optRowX, optRow1Y);
    tap(optRowX, optRow2Y);
    tap(optApplyX, optBtnY);
    assert(labels.count("Motion at 15 fps + photos + sound"));

    // Verify guided Step Back -> Sampling -> Verdict arming flow, Room check, 1 min test with SD, and Armed culprit.
    sdMounted = true;
    savedRoom = {};
    assert(savedRoom.learnOnArm);
    ui_request_full_redraw();
    tab5_ui_update();
    assert(labels.count("Room check"));

    // 1 min test inside Set timer even with SD mounted.
    const int testsBefore = testSensorsCount;
    tapLabel("Set timer");
    assert(labels.count("1 min test"));
    tapLabel("1 min test");
    assert(testSensorsCount == testsBefore + 1);

    // Guided arming via ARM ALL SENSORS when learnOnArm == true.
    const int learnBefore = startLearnCount;
    tap(armX, optionsY + 90);
    assert(startLearnCount == learnBefore + 1 && lastLearnArmAfter && lastLearnSecs == 3600);
    tab5_ui_update();
    assert(labels.count("STEP BACK") && labels.count("Skip") && labels.count("Cancel"));
    const int sfxBeforeSkip = sfxCount;
    tapLabel("Skip");
    assert(skipStepBackCount >= 1 && sfxCount == sfxBeforeSkip); // Silent Skip before Sampling!
    mockLearn.waitingForRadio = true;
    mockLearn.wifiScans = 3;
    mockLearn.bleScans = 2;
    now += 150;
    ui_request_full_redraw();
    tab5_ui_update();
    assert(labels.count("LEARNING ROOM") && labels.count("Waiting for radio scan..."));

    // Transition to Verdict (armAfter=true) -> test Arm now.
    mockLearn.phase = capture::LearnPhase::Verdict;
    mockLearn.anyNoisy = true;
    mockLearn.autoAdjusted = true;
    mockLearn.phaseDurationMs = 4000;
    snprintf(mockLearn.summary, sizeof(mockLearn.summary), "Busy Wi-Fi - auto-tuned Radio");
    mockLearn.suggested = {15, 45, 10, 12, 8};
    now += 150;
    ui_request_full_redraw();
    tab5_ui_update();
    assert(labels.count("ROOM CHECKED") && labels.count("Arm now") && labels.count("Adjust"));
    const int armNowBefore = skipVerdictCount;
    tapLabel("Arm now");
    assert(skipVerdictCount == armNowBefore + 1 && mockLearn.phase == capture::LearnPhase::Idle);

    // Standalone Room check -> Done -> Use room limits.
    tapLabel("Room check");
    assert(!lastLearnArmAfter);
    mockLearn.phase = capture::LearnPhase::Done;
    mockLearn.anyNoisy = true;
    mockLearn.suggested = {17, 50, 12, 9, 8};
    snprintf(mockLearn.summary, sizeof(mockLearn.summary), "Busy room detected");
    now += 150;
    ui_request_full_redraw();
    tab5_ui_update();
    assert(labels.count("Use room limits") && labels.count("Keep mine") && labels.count("Done"));
    tapLabel("Use room limits");
    assert(savedLimits.sound == 17 && savedLimits.radio == 9 && mockLearn.phase == capture::LearnPhase::Idle);

    // Verify Armed diagnostics display (culprit + early flood + flood guard).
    state.phase = capture::Phase::Running;
    state.elapsed = 12;
    state.findings = 3;
    mockDiag = {};
    mockDiag.lastSources = capture::Wifi;
    mockDiag.earlyFloodMask = capture::Wifi;
    ui_request_full_redraw();
    tab5_ui_update();
    assert(labels.count("3 (Radio)") && labels.count("Noisy Radio! Stop & Match Room"));
    state.elapsed = 120;
    mockDiag.earlyFloodMask = 0;
    mockDiag.floodGuardedMask = capture::Wifi;
    ui_request_full_redraw();
    tab5_ui_update();
    assert(labels.count("Auto-quieted steady Radio"));
    state.phase = capture::Phase::Idle;
    mockDiag = {};
    savedLimits = {};
    savedRoom = {};
    sdMounted = false;
    ui_request_full_redraw();
    tab5_ui_update();
}

int main() {
    tab5_ui_init();
    checkTimer(true, false, 0);
    checkTimer(false, true, UINT32_MAX - 15000);
    puts("The timer stayed current while the screen was dim.");
    checkLimits(false);
    checkLimits(true);
    puts("The guide, alert limits, and capture options worked in both screen orientations.");
}
