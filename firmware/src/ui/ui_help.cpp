#include "ui_help.h"
#include "ui_guide.h"
#include "ui_review.h"
#include "ui_trace.h"
#include "tab5_capture.h"

namespace {

#include "guide_pages.h"

// The first line names the topic. Keep each line short for portrait mode.
constexpr const char* home[] = {
    "Start a capture\n"
    "Put the tablet on a steady surface.\n"
    "Point the camera at a place with light.\n"
    "Check the battery and the memory card.\n"
    "Choose a time.\n"
    "Tap Arm all sensors to start.\n"
    "Check Options before you record.",

    "Set timer\n"
    "Tap Set timer.\n"
    "Tap + or - to change the hours or minutes.\n"
    "You can also choose a time in minutes.\n"
    "Tap Use timer to keep the time.\n"
    "Tap Cancel to keep the old time.\n"
    "The timer starts when you arm the sensors.\n"
    "To run without a timer, tap Until I stop.",

    "Options\n"
    "Ask everyone before you record.\n"
    "Save motion frames starts ON.\n"
    "It saves images while motion continues.\n"
    "Turn it off to keep just the motion grid.\n"
    "The choice lasts until the next restart.\n"
    "Photos and clips apply to one hunt.\n"
    "Tap Apply to keep your choices.",

    "Alert limits\n"
    "For fewer alerts from a sensor, tap +.\n"
    "To find smaller changes, tap -.\n"
    "Hold + or - to change the number faster.\n"
    "Wait time sets the gap between findings.\n"
    "Tap Defaults to see the starting limits.\n"
    "Tap Apply to save the limits.\n"
    "Tap Cancel to keep the old limits.",

    "Motion recordings\n"
    "Clips start up to 2 seconds before motion.\n"
    "They end after about 2 seconds without\n"
    "motion or when Capture ends.\n"
    "In Review, tap Motion replay.\n"
    "Tap Camera to hide the trails.\n"
    "Grid shows changes as bright squares.\n"
    "Old hunts may have just a grid.",

    "Read the lines\n"
    "Each line shows the last eight seconds.\n"
    "Read from left to right.\n"
    "Sound shows the level in decibels (dB).\n"
    "Vibration rises when the tablet shakes.\n"
    "Motion shows how much the picture changed.\n"
    "Radio shows signal changes in decibels.",

    "Check a capture\n"
    "Tap Last capture to see the latest session.\n"
    "Tap Review to find an older session.\n"
    "Choose a time to see which lines changed.\n"
    "A change does not tell you the cause.\n"
    "For example, a light can change the picture.",

    "Test without a card\n"
    "If the card fails, tap 1 min test on Home.\n"
    "Move your hand in front of the camera.\n"
    "To finish early, tap End test.\n"
    "Review shows the readings once.\n"
    "The test does not save files.\n"
    "To check a card, open Review from Home.",

    "Screen controls\n"
    "Tap a tool to open its controls.\n"
    "Tap Help to learn about the tool.\n"
    "Tap Home to return to the four lines.\n"
    "Tap the lock to stop the screen from turning.\n"
    "Tap the lock again to let the screen turn.\n"
    "Tap the moon for a red screen.",
    nullptr
};

constexpr const char* test[] = {
    "One-minute test\n"
    "Keep the tablet still.\n"
    "Move a hand in front of the camera.\n"
    "Check the Motion line.\n"
    "To finish early, tap End test.\n"
    "Check the findings before you leave Review.\n"
    "The test does not save files.",
    nullptr
};

constexpr const char* armed[] = {
    "Capture in progress\n"
    "Keep the tablet still.\n"
    "After 30 seconds, the screen gets dim.\n"
    "The timer and readings stay current.\n"
    "Tap once to brighten the screen.\n"
    "To finish early, tap Stop and save.\n"
    "Wait for the tablet to finish saving.",

    "Check for changes\n"
    "When time runs out, the capture stops.\n"
    "If you chose Until I stop, tap Stop and save.\n"
    "After the capture, open Review.\n"
    "Look for changes that happened together.\n"
    "A tap can raise sound and vibration at once.",
    nullptr
};

constexpr const char* pke[] = {
    "Read the score\n"
    "Psychokinetic energy (PKE) is a term\n"
    "from ghost stories.\n"
    "The PKE Meter scores sensor changes.\n"
    "The score goes from 0 to 100.\n"
    "Peak shows the highest score.\n"
    "Tap Hold to keep the readings on screen.\n"
    "Tap Resume to see new readings.",

    "Test the meter\n"
    "Keep the tablet still.\n"
    "Tap Zero to set a new starting level.\n"
    "Zero also clears the peak.\n"
    "Tap a sensor row to open its tool.\n"
    "Tap Geiger to turn the clicks on or off.\n"
    "A higher score makes the clicks faster.\n"
    "Tap Test spike to try a simulated change.",
    nullptr
};

constexpr const char* evp[] = {
    "Listen for voices\n"
    "An electronic voice phenomenon (EVP)\n"
    "is a sound in a recording that someone\n"
    "thinks is a voice.\n"
    "The EVP Lab shows sounds as marks.\n"
    "Try a low note and a high note.\n"
    "High notes appear near the top.\n"
    "Louder sounds make brighter marks.",

    "Find the sound\n"
    "The tablet has two microphones.\n"
    "The marker moves toward the louder microphone.\n"
    "Try speaking near one side of the tablet.",

    "Record a sound\n"
    "Ask everyone before you record.\n"
    "Tap Record 5 s to record five seconds.\n"
    "Tap Play 1x to hear the last clip.\n"
    "Tap Play 0.5x to hear the clip slowly.\n"
    "Tap Reverse to hear the clip backward.\n"
    "Tap Stop to end recording or playback.\n"
    "Headphone boost makes the sound louder.",
    nullptr
};

constexpr const char* music[] = {
    "Music Box\n"
    "Set the tablet on a steady surface.\n"
    "Tap Light to sense small taps.\n"
    "Choose Medium or Heavy for stronger taps.\n"
    "Tap Arm music box.\n"
    "Wait three seconds.\n"
    "A strong tap near the tablet starts a chime.\n"
    "The tablet also tries to take a photo.",

    "Read the vibration level\n"
    "Now shows how much the tablet shakes.\n"
    "Peak shows the highest reading.\n"
    "Triggers counts changes above the limit.\n"
    "Reset peak clears the peak and the count.\n"
    "Tap Test chime to hear the sound.\n"
    "Tap Cancel to stop the countdown.\n"
    "Tap Disarm to stop the test.",
    nullptr
};

constexpr const char* camera[] = {
    "Trap Cam\n"
    "Ask everyone before you take a photo.\n"
    "Hold the tablet still.\n"
    "Tap Take photo to save a picture.\n"
    "Tap Arm trap to take a photo at 20% motion.\n"
    "Keep Trap Cam open for this test.\n"
    "Tap Disarm to stop the test.\n"
    "The screen shows the last four photos.",

    "Camera views\n"
    "Live view shows the camera picture.\n"
    "Motion glow adds trails to the live view.\n"
    "Motion only hides the rest of the picture.\n"
    "Red night adds red marks in dim light.\n"
    "The camera still needs light.\n"
    "If you have a U016 thermal camera,\n"
    "tap Thermal to see a heat map.",

    "Set up the tripod\n"
    "Set the flexible black tripod on a table.\n"
    "Have an adult hold the Tab5 in landscape.\n"
    "Find the brass threaded socket on the\n"
    "bottom edge beside the card slot.\n"
    "The adult fits the tripod screw there.\n"
    "The adult spreads all three blue feet.\n"
    "The adult checks that the Tab5 is steady.",
    nullptr
};

constexpr const char* radio[] = {
    "Radio signals\n"
    "Radio frequency (RF) tells you how fast\n"
    "a radio wave repeats.\n"
    "RF & Drain shows two counts.\n"
    "Wi-Fi counts nearby networks.\n"
    "Bluetooth Low Energy (BLE) lets nearby\n"
    "devices send wireless signals.\n"
    "BLE counts these devices.",

    "Check the signal\n"
    "Gigahertz (GHz) measure radio frequency.\n"
    "Tap Rescan 2.4 GHz to update the counts.\n"
    "Tap Lock baseline to set a starting level.\n"
    "Watch the strongest Wi-Fi signal change.\n"
    "Read the change in decibels (dB).\n"
    "Tap Reset baseline to start again.",

    "Compare the graphs\n"
    "Some hunters think a ghost can change\n"
    "a radio signal or borrow battery power.\n"
    "Power drain shows power in milliwatts (mW).\n"
    "Watch Power drain during a scan.\n"
    "The scan itself can use more power.\n"
    "Move a phone and scan again.\n"
    "Compare the graphs with your first scan.",

    "Antenna and power\n"
    "Internal uses the antenna in the tablet.\n"
    "If you have a separate antenna,\n"
    "connect it before you select External.\n"
    "After a change, set the baseline again.\n"
    "Power drain shows how much power you use.\n"
    "The temperature comes from inside the tablet.\n"
    "The room can be cooler.",
    nullptr
};

constexpr const char* port[] = {
    "Port A\n"
    "Port A sensors are optional.\n"
    "If you have a sensor, ask a grown-up\n"
    "to connect it to the red socket.\n"
    "For live readings, turn off Bench sim.\n"
    "Look for Sensor connected.\n"
    "For simulated readings, turn on Bench sim.\n"
    "Tap Test spike to make a test change.",

    "Magnetic changes\n"
    "If you have a magnetic sensor,\n"
    "keep it still.\n"
    "Keep it away from magnets.\n"
    "The electromagnetic field (EMF) meter\n"
    "shows changes in the magnetic field.\n"
    "Tap Zero magnetic field.\n"
    "Read the change in milligauss (mG).",

    "See a heat map\n"
    "If you have a U016 thermal camera,\n"
    "use Thermal sensor to see a heat map.\n"
    "A heat map shows warm and cool spots.\n"
    "Aim the camera at a wall.\n"
    "Move a hand in front of the wall.\n"
    "Tap Overlay to add colors to Trap Cam.",

    "Check one spot\n"
    "If you have a U028 non-contact infrared (NCIR)\n"
    "thermometer, use Thermal sensor\n"
    "to check the temperature of one spot.\n"
    "Aim the silver ring at a book.\n"
    "Read Object temperature.\n"
    "Ambient shows the sensor temperature.",

    "Watch a doorway\n"
    "If you have a U172 doorway sensor,\n"
    "use Tripwire to detect a crossing.\n"
    "It measures the time of flight (ToF) of light.\n"
    "Aim at a wall at least 400 millimeters away.\n"
    "Ask first. The tablet can take a photo.\n"
    "Tap Arm tripwire.\n"
    "Tap Disarm tripwire to stop.",
    nullptr
};

const char* const* pages;
constexpr int indexPage = -1;
int page;
int pageCount;
int huntStep;
bool redraw;

template<size_t N>
void openGuide(const char* const (&lessons)[N], int startPage) {
    pages = lessons;
    pageCount = N - 1;
    page = startPage;
    redraw = true;
}

const char* const* topics(Tab5ScreenId screen) {
    switch (screen) {
        case TAB5_SCREEN_HOME:   return pke;
        case TAB5_SCREEN_EVP:    return evp;
        case TAB5_SCREEN_SEISMO: return music;
        case TAB5_SCREEN_CAMERA: return camera;
        case TAB5_SCREEN_RF:     return radio;
        case TAB5_SCREEN_GROVE:  return port;
        case TAB5_SCREEN_TRACE:  return home;
        default:                 return home;
    }
}

const char* topic(int index) {
    return pages ? pages[index] : ui_review_help(index);
}

const char* readLine(const char* text, char (&line)[80]) {
    const char* end = strchr(text, '\n');
    size_t length = end ? size_t(end - text) : strlen(text);
    if (length >= sizeof(line)) length = sizeof(line) - 1;
    memcpy(line, text, length);
    line[length] = 0;
    return end ? end + 1 : text + strlen(text);
}

UiRect indexButton(int i) {
    const int columns = ui_is_portrait() ? 2 : 3;
    const int rows = (pageCount + columns - 1) / columns;
    const int gap = 10;
    const int dx = (g_fb_w - 48 + gap) / columns;
    const int dy = (g_fb_h - 124 + gap) / rows;
    return {int16_t(24 + i % columns * dx), int16_t(100 + i / columns * dy),
            int16_t(dx - gap), int16_t(dy - gap)};
}

void drawIndex() {
    const bool portrait = ui_is_portrait();
    for (int i = 0; i < pageCount; ++i) {
        const auto r = indexButton(i);
        const int y = r.y + r.h / 2;
        const auto bg = g_pal.bg_panel;
        bm_fill_round_rect(r.x, r.y, r.w, r.h, 4, bg);
        bm_stroke_round_rect(r.x, r.y, r.w, r.h, 4, g_pal.line);
        char number[12], title[80];
        snprintf(number, sizeof number, "%02d", i + 1);
        readLine(guidePages[i], title);
        const int numberY = portrait ? y - 19 : y;
        bm_draw_string(r.x + 28, numberY, number, g_pal.primary, bg, BM_FONT_24, BM_ALIGN_MID_CENTER);
        const int iconX = portrait ? r.x + r.w - 28 : r.x + 74;
        ui_trace_icon(ui_guide_icon(i + 1), iconX, numberY, g_pal.primary, bg);
        if (portrait) bm_hline(r.x + 58, numberY, r.w - 116, g_pal.line);
        const int width = r.w - (portrait ? 20 : 114);
        const auto font = bm_text_width(title, BM_FONT_24) <= width ? BM_FONT_24 : BM_FONT_18;
        bm_draw_string(r.x + (portrait ? r.w / 2 : 102), portrait ? y + 18 : y, title,
                       g_pal.text_primary, bg, font, portrait ? BM_ALIGN_MID_CENTER : BM_ALIGN_MID_LEFT);
    }
}

void drawLesson() {
    const bool portrait = ui_is_portrait();
    const UiRect steps = portrait ? UiRect{24, 112, 672, 496} : UiRect{24, 112, 614, 482};
    const UiRect example = portrait ? UiRect{24, 628, 672, 522} : UiRect{658, 112, 598, 482};
    char line[80];
    const char* text = readLine(pages[page], line);
    const int left = steps.x + 10;
    const int width = steps.w - 20;
    const auto title = bm_text_width(line, BM_FONT_40) <= width ? BM_FONT_40 : BM_FONT_24;
    bm_draw_string(left, steps.y + 34, line, g_pal.text_primary, g_pal.bg_ink, title, BM_ALIGN_MID_LEFT);
    int y = steps.y + 108;
    while (*text) {
        text = readLine(text, line);
        if (!*text) {
            const int top = steps.y + steps.h - 76;
            bm_fill_rect(steps.x, top, steps.w, 76, g_pal.bg_panel);
            bm_fill_rect(steps.x, top, 5, 76, g_pal.amber);
            const auto font = bm_text_width(line, BM_FONT_24) <= steps.w - 40 ? BM_FONT_24 : BM_FONT_18;
            bm_draw_string(steps.x + 20, top + 38, line, g_pal.amber, g_pal.bg_panel, font, BM_ALIGN_MID_LEFT);
            break;
        }
        const auto font = bm_text_width(line, BM_FONT_24) <= width ? BM_FONT_24 : BM_FONT_18;
        bm_draw_string(left, y, line, g_pal.text_primary, g_pal.bg_ink, font, BM_ALIGN_MID_LEFT);
        y += portrait ? 53 : 51;
    }
    const auto section = pages == firstHunt ? GuideSection::FirstHunt :
                         pages == ghostLore ? GuideSection::GhostLore : GuideSection::Topics;
    ui_guide_example(example, page + 1, section);
}

bool guideFrame(const tab5_touch_state_t* touch, bool full) {
    const bool portrait = ui_is_portrait();
    const int16_t closeW = portrait ? 106 : 150;
    const int16_t actionW = portrait ? 140 : 180;
    const UiRect close = {int16_t(g_fb_w - closeW - (portrait ? 16 : 24)), 12, closeW, 64};
    const UiRect action = {int16_t(close.x - actionW - 14), 12, actionW, 64};
    const UiRect lore = {int16_t(action.x - actionW - 14), 12, actionW, 64};
    const int16_t buttonWidth = (g_fb_w - 80) / 3;
    const UiRect back = {24, int16_t(g_fb_h - 100), buttonWidth, 76};
    const UiRect index = {int16_t(g_fb_w / 2 - buttonWidth / 2), back.y, buttonWidth, back.h};
    const UiRect next = {int16_t(g_fb_w - 24 - buttonWidth), back.y, buttonWidth, back.h};

    // Only the navigation controls accept taps. The example cannot change the tablet settings.
    if (ui_rect_tapped(close, touch)) return true;
    const int previous = page;
    if ((page == indexPage || pages == firstHunt) && ui_rect_tapped(lore, touch)) {
        openGuide(ghostLore, 0);
    } else if (page == indexPage && ui_rect_tapped(action, touch)) {
        openGuide(firstHunt, huntStep);
    } else if (page == indexPage) {
        for (int i = 0; i < pageCount; ++i) {
            if (!ui_rect_tapped(indexButton(i), touch, 0)) continue;
            page = i;
            break;
        }
    } else if (pages == firstHunt && page > 0 && ui_rect_tapped(action, touch)) {
        page = 0;
    } else if (pages == ghostLore && ui_rect_tapped(action, touch)) {
        openGuide(guidePages, indexPage);
    } else if (pages == ghostLore && (ui_rect_tapped(index, touch) ||
               (page + 1 == pageCount && ui_rect_tapped(next, touch)))) {
        openGuide(firstHunt, huntStep);
    } else if (ui_rect_tapped(index, touch)) {
        openGuide(guidePages, indexPage);
    } else if (ui_rect_tapped(next, touch)) {
        if (page + 1 == pageCount) {
            if (pages == firstHunt) huntStep = 0;
            return true;
        }
        ++page;
    } else if (page > 0 && ui_rect_tapped(back, touch)) {
        --page;
    }
    if (!full && !redraw && previous == page) return false;
    redraw = false;
    const bool tutorial = pages == firstHunt;
    const bool story = pages == ghostLore;
    const bool compact = portrait && (tutorial || page == indexPage);
    if (tutorial) huntStep = page;
    bm_fill_rect(0, 0, g_fb_w, g_fb_h, g_pal.bg_ink);
    bm_fill_rect(0, 0, g_fb_w, 88, g_pal.bg_topbar);
    const auto icon = tutorial ? TraceIcon::Home : story ? TraceIcon::Night : TraceIcon::Grid;
    const char* heading = tutorial ? "First hunt" : story ? "Ghost lore" : "How to use";
    ui_trace_icon(icon, compact ? 30 : 42, 44, g_pal.primary, g_pal.bg_topbar);
    bm_draw_string(compact ? 56 : 72, 44, heading, g_pal.text_primary, g_pal.bg_topbar,
                   compact ? BM_FONT_24 : BM_FONT_40, BM_ALIGN_MID_LEFT);
    ui_draw_pill(close, "Close", g_pal.primary, false, BM_FONT_24);
    if (tutorial || page == indexPage) ui_draw_pill(lore, "Ghost lore", g_pal.primary, false, BM_FONT_24);
    if (page == indexPage) {
        ui_draw_pill(action, "First hunt", g_pal.primary, false, BM_FONT_24);
        drawIndex();
    } else {
        char progress[32];
        snprintf(progress, sizeof progress, "%d / %d", page + 1, pageCount);
        bm_draw_string(compact ? 190 : 352, 44, progress, g_pal.primary, g_pal.bg_topbar,
                       BM_FONT_24, BM_ALIGN_MID_LEFT);
        if (tutorial && page > 0) ui_draw_pill(action, "Restart", g_pal.primary, false, BM_FONT_24);
        if (story) ui_draw_pill(action, "Topics", g_pal.primary, false, BM_FONT_24);
        for (int i = 0; i < pageCount; ++i) {
            const int left = g_fb_w * i / pageCount;
            const int right = g_fb_w * (i + 1) / pageCount;
            bm_fill_rect(left, 84, right - left - 3, 4, i <= page ? g_pal.primary : g_pal.line);
        }
        drawLesson();
        if (page > 0)
            ui_draw_pill(back, "Back", g_pal.primary, false, BM_FONT_24);
        else
            ui_draw_button(back, "Back", g_pal.bg_panel, g_pal.text_muted, false, BM_FONT_24);
        ui_draw_pill(index, story ? "First hunt" : "Topics", g_pal.primary, false, BM_FONT_24);
        const char* last = tutorial ? "Go to Home" : "Done";
        ui_draw_button(next, page + 1 < pageCount ? "Next" : last, g_pal.primary, g_pal.text_dark, false, BM_FONT_24);
    }
    tab5_fb_mark_all_dirty();
    return false;
}

void drawTopic(const UiRect& panel, const char* text) {
    char line[80];
    const int x = panel.x + 28;
    const int width = panel.w - 56;
    if (pages) {
        text = readLine(text, line);
    } else {
        strcpy(line, "Review");
    }
    const BmFontId title = bm_text_width(line, BM_FONT_40) <= width ? BM_FONT_40 : BM_FONT_24;
    bm_draw_string(x, panel.y + 129, line, g_pal.text_primary, g_pal.bg_panel, title, BM_ALIGN_MID_LEFT);
    int y = panel.y + 193;
    const int spacing = ui_is_portrait() ? 54 : 40;
    while (*text) {
        text = readLine(text, line);
        const BmFontId font = bm_text_width(line, BM_FONT_24) <= width ? BM_FONT_24 : BM_FONT_18;
        bm_draw_string(x, y, line, g_pal.text_primary, g_pal.bg_panel, font, BM_ALIGN_MID_LEFT);
        y += spacing;
    }
}

} // namespace

void ui_help_open_guide() {
    openGuide(firstHunt, huntStep);
}

void ui_help_open(Tab5ScreenId screen, bool review, bool running, int startPage) {
    pages = review ? nullptr : (running ? armed : topics(screen));
    if (running && capture::status().temporary) pages = test;
    pageCount = 0;
    while (topic(pageCount)) ++pageCount;
    page = (startPage >= 0 && startPage < pageCount) ? startPage : 0;
    redraw = true;
}

bool ui_help_frame(const tab5_touch_state_t* touch, bool full) {
    if (pages == firstHunt || pages == ghostLore || pages == guidePages) return guideFrame(touch, full);
    const bool portrait = ui_is_portrait();
    const int16_t width = portrait ? 680 : 860;
    const int16_t height = portrait ? 660 : 568;
    const UiRect panel = {int16_t((g_fb_w - width) / 2),
                          int16_t((g_fb_h + UI_TOPBAR_H - height) / 2), width, height};
    const UiRect close = {int16_t(panel.x + width - 162), int16_t(panel.y + 16), 136, 60};
    const UiRect back = {int16_t(panel.x + 28), int16_t(panel.y + height - 102),
                         int16_t(width / 2 - 36), 76};
    const UiRect next = {int16_t(g_fb_w / 2 + 8), back.y, back.w, back.h};

    if (ui_rect_tapped(close, touch)) return true;
    if (ui_rect_tapped(next, touch)) {
        if (page + 1 >= pageCount) return true;
        ++page;
        redraw = true;
    } else if (page > 0 && ui_rect_tapped(back, touch)) {
        --page;
        redraw = true;
    }

    if (!full && !redraw) return false;
    const char* text = topic(page);
    if (!text) return true;
    redraw = false;
    const UiRect area = {0, UI_TOPBAR_H, g_fb_w, int16_t(g_fb_h - UI_TOPBAR_H)};
    bm_fill_rect(area.x, area.y, area.w, area.h, g_pal.bg_ink);
    ui_draw_panel(panel, g_pal.primary);
    char progress[32];
    snprintf(progress, sizeof(progress), "Help    %d / %d", page + 1, pageCount);
    ui_trace_icon(TraceIcon::Help, panel.x + 40, panel.y + 46, g_pal.primary, g_pal.bg_panel);
    bm_draw_string(panel.x + 68, panel.y + 46, progress, g_pal.primary, g_pal.bg_panel,
                   BM_FONT_24, BM_ALIGN_MID_LEFT);
    ui_draw_pill(close, "Close", g_pal.primary, false, BM_FONT_24);
    for (int i = 0; i < pageCount; ++i) {
        const int left = (width - 48) * i / pageCount;
        const int right = (width - 48) * (i + 1) / pageCount;
        bm_fill_rect(panel.x + 28 + left, panel.y + 88, right - left - 8, 3,
                     i == page ? g_pal.primary : g_pal.line);
    }
    drawTopic(panel, text);
    if (page > 0) {
        ui_draw_pill(back, "Back", g_pal.primary, false, BM_FONT_24);
    } else {
        ui_draw_button(back, "Back", g_pal.bg_inset, g_pal.text_muted, false, BM_FONT_24);
    }
    ui_draw_button(next, page + 1 < pageCount ? "Next" : "Done",
                   g_pal.primary, g_pal.text_dark, false, BM_FONT_24);
    ui_mark_rect_dirty(area);
    return false;
}
