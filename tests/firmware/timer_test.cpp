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
static int brightness, stops;
static bool dirty;
static char timer[32] = "", screen[32] = "";
static tab5_touch_state_t touch;
static capture::Status state{};
static capture::Thresholds savedLimits;
static capture::Options savedChoices;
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
    return &p;
}
const tab5_grove_ghost_state_t *tab5_grove_ghost_get_state() {
    static tab5_grove_ghost_state_t g{};
    return &g;
}
void tab5_grove_ghost_arm_tripwire(bool) {}
void tab5_audio_play_sfx(tab5_sfx_t) {}
void tab5_audio_play_tone(uint16_t, uint16_t) {}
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
bool testSensors() { return true; }
Finding live() { return {}; }
} // namespace capture

static void checkTimer(bool timed, bool night, uint32_t start) {
    labels.clear();
    ui_set_night_red(night);
    state.phase = capture::Phase::Running;
    state.duration = timed ? 60 : 0;
    stops = 0;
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
    const int x = g_fb_w / 2, y = g_fb_h / 2;
    const int optionsY = portrait ? 1012 : 467;
    const int limitsX = portrait ? 522 : 1140;
    tap(portrait ? 198 : 950, optionsY);
    assert(ui_trace_panel() == TracePanel::Options);
    tapLabel("USB accessories");
    assert(ui_trace_panel() == TracePanel::Accessories);
    assert(labels.count("USB-A power") && labels.count("Copy latest session"));
    assert(labels.count("Camera") && labels.count("Microphone"));
    tapLabel("Back");
    assert(ui_trace_panel() == TracePanel::Options);
    assert(labels.count("Save motion frames"));
    assert(labels.count("15 fps") && labels.count("30 fps"));
    assert(!savedChoices.bright30 && !savedChoices.fahrenheit);
    assert(labels.count("Celsius") && labels.count("Fahrenheit"));
    tapLabel("Fahrenheit");
    tap(x - 156, y + 247);
    assert(!savedChoices.fahrenheit);
    tap(portrait ? 198 : 950, optionsY);
    tapLabel("Fahrenheit");
    tapLabel("30 fps");
    tap(x + 156, y + 247);
    assert(savedChoices.fahrenheit && savedChoices.bright30 && labels.count("Motion at 30 fps + photos + sound"));
    tap(portrait ? 198 : 950, optionsY);
    tapLabel("Celsius");
    tapLabel("15 fps");
    assert(savedChoices.photos && savedChoices.soundClips && savedChoices.motionFrames);
    tap(x + 156, y + 247);

    assert(!savedChoices.fahrenheit);
    tap(limitsX, optionsY);
    assert(ui_trace_panel() == TracePanel::Limits);
    const int plus = x + 272, minus = x + 12;
    now = UINT32_MAX - 200;
    tap(plus, y - 127, 550); // The hold adds two steps across the clock wrap.
    tap(minus, y - 49);
    tap(plus, y + 29);
    tap(minus, y + 107);
    for (int i = 0; i < 9; ++i) tap(minus, y + 185);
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
    tap(x + 216, y + 280);
    assert(saveError && ui_trace_panel() == TracePanel::Limits && savedLimits.sound == 15);
    failSave = false;
    tap(x + 216, y + 280);
    assert(ui_trace_panel() == TracePanel::Main);
    assert(savedLimits.sound == 18 && savedLimits.vibration == 40 && savedLimits.motion == 11);
    assert(savedLimits.radio == 5 && savedLimits.interval == 1);

    tap(limitsX, optionsY);
    tap(x, y + 280);
    tap(x - 216, y + 280);
    assert(savedLimits.sound == 18);
    tap(limitsX, optionsY);
    tap(x, y + 280);
    tap(x + 216, y + 280);
    assert(savedLimits.sound == 15 && savedLimits.vibration == 45 && savedLimits.motion == 10);
    assert(savedLimits.radio == 6 && savedLimits.interval == 8);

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
    tap(x - 156, y + 247);
    assert(labels.count("Motion at 15 fps + photos + sound"));
    tap(optionsX, optionsY);
    tapLabel("Save motion frames");
    failSave = true;
    tap(x + 156, y + 247);
    assert(ui_trace_panel() == TracePanel::Options);
    assert(labels.count("The tablet could not save these choices."));
    assert(savedChoices.motionFrames);
    failSave = false;
    tap(x + 156, y + 247);
    assert(labels.count("Motion frames OFF + photos + sound"));
    tap(armX, optionsY + 90);
    assert(photos && clips && !frames);
    tap(optionsX, optionsY);
    tapLabel("Save photos");
    tap(x, y + 96);
    tap(x + 156, y + 247);
    assert(labels.count("Motion frames OFF"));
    for (int i = 0; i < 2; ++i) {
        tap(armX, optionsY + 90);
        assert(!photos && !clips && !frames);
    }
    tap(optionsX, optionsY);
    tapLabel("Save motion frames");
    tap(x, y + 10);
    tap(x, y + 96);
    tap(x + 156, y + 247);
    assert(labels.count("Motion at 15 fps + photos + sound"));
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
