#include "ui_help.h"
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
    "Check the battery and the microSD card.\n"
    "Choose a time.\n"
    "Tap Arm all sensors to start.\n"
    "The tablet saves readings on the card.",

    "Set timer\n"
    "Tap Set timer.\n"
    "Tap + or - to change the hours or minutes.\n"
    "You can also tap a time, such as 15 min.\n"
    "Tap Use timer to keep the time.\n"
    "Tap Cancel to keep the old time.\n"
    "The timer starts when you arm the sensors.\n"
    "To run without a timer, tap Until I stop.",

    "Options\n"
    "Ask everyone before you record.\n"
    "Tap Save photos to keep pictures.\n"
    "Tap Save sound clips to keep sounds.\n"
    "Tap Apply to use the options for one capture.\n"
    "Tap Cancel to keep the old settings.\n"
    "The tablet keeps card space for readings.\n"
    "If space gets low, it saves only readings.",

    "Alert limits\n"
    "For fewer alerts from a sensor, tap +.\n"
    "To find smaller changes, tap -.\n"
    "Hold + or - to change the number faster.\n"
    "Wait time sets the gap between findings.\n"
    "Tap Defaults to see the starting limits.\n"
    "Tap Apply to save the limits.\n"
    "Tap Cancel to keep the old limits.",

    "Read the lines\n"
    "Each line shows the last eight seconds.\n"
    "Read from left to right.\n"
    "Sound (dB) rises with louder sounds.\n"
    "Vibration (mg) rises when the tablet shakes.\n"
    "Motion (%) shows how much the picture changed.\n"
    "Radio (dB) shows changes in signal strength.",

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
    "PKE Meter\n"
    "The score shows changes from 0 to 100.\n"
    "A higher score means a larger change.\n"
    "Peak shows the highest score.\n"
    "Tap Hold to keep the readings on screen.\n"
    "Tap Resume to see new readings.\n"
    "Tap a sensor row to open its tool.",

    "Test the meter\n"
    "Keep the tablet still.\n"
    "Tap Zero to set a new starting level.\n"
    "Zero also clears the peak.\n"
    "Tap Geiger to turn the clicks on or off.\n"
    "A higher score makes the clicks faster.\n"
    "Tap Test spike to try a simulated change.",
    nullptr
};

constexpr const char* evp[] = {
    "EVP Lab\n"
    "Try a low note and a high note.\n"
    "High notes appear near the top.\n"
    "Louder sounds make brighter marks.\n"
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
    "Motion glow marks changes in the picture.\n"
    "Motion only hides the rest of the picture.\n"
    "Red night adds red marks in dim light.\n"
    "The camera still needs light.\n"
    "For a heat map, connect the U016 to Port A.\n"
    "Bench sim shows a practice heat map.",
    nullptr
};

constexpr const char* radio[] = {
    "RF & Drain\n"
    "Tap Rescan 2.4 GHz to update the counts.\n"
    "Wi-Fi counts nearby networks.\n"
    "BLE counts nearby Bluetooth devices.\n"
    "Tap Lock baseline to set a starting level.\n"
    "The graph shows changes from this level.\n"
    "Tap Reset baseline to start again.",

    "Antenna and power\n"
    "Internal 3D uses the antenna in the tablet.\n"
    "External MMCX needs a separate antenna.\n"
    "After a change, set the baseline again.\n"
    "Power drain shows how much power you use.\n"
    "The temperature comes from inside the tablet.\n"
    "The room can be cooler.",
    nullptr
};

constexpr const char* port[] = {
    "Port A\n"
    "Port A sensors are optional.\n"
    "Ask a grown-up to connect a sensor.\n"
    "For live readings, turn off Bench sim.\n"
    "Look for Connected on the sensor panel.\n"
    "To practice, turn on Bench sim.\n"
    "Tap Test spike to make a test change.",

    "EMF meter\n"
    "EMF meter shows the magnetic field.\n"
    "Keep the sensor still.\n"
    "Tap Zero magnetic field to set the start level.\n"
    "Watch the bars for changes.",

    "Optional heat sensors\n"
    "The M5Stack U016 is a thermal camera.\n"
    "A heat map shows warm and cool spots.\n"
    "Tap Overlay to add colors to Trap Cam.\n"
    "The U028 NCIR thermometer reads one spot.\n"
    "Read the temperature in C or F.",

    "Tripwire\n"
    "Connect the optional U172 ToF4M sensor.\n"
    "Aim across a doorway at a wall.\n"
    "Start at least 400 mm from the wall.\n"
    "Ask first. The tablet can take a photo.\n"
    "Tap Arm tripwire.\n"
    "A crossing can start an alarm.\n"
    "Tap Disarm tripwire to stop.",
    nullptr
};

const char* const* pages;
constexpr int indexPage = -1;
int page;
int pageCount;
bool redraw;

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

UiRect indexButton(const UiRect& panel, int i) {
    const int columns = ui_is_portrait() ? 2 : 3;
    const int rows = (pageCount + columns - 1) / columns;
    const int gap = 12;
    const int dx = (panel.w - 56 + gap) / columns;
    const int dy = (panel.h - 130 - 24 + gap) / rows;
    const bool single = i == pageCount - 1 && i % columns == 0;
    return {int16_t(panel.x + 28 + i % columns * dx), int16_t(panel.y + 130 + i / columns * dy),
            int16_t(single ? panel.w - 56 : dx - gap), int16_t(dy - gap)};
}

void drawIndex(const UiRect& panel) {
    ui_trace_icon(TraceIcon::Grid, panel.x + 42, panel.y + 46, g_pal.primary, g_pal.bg_panel);
    bm_draw_string(panel.x + 72, panel.y + 46, "How to use", g_pal.text_primary, g_pal.bg_panel,
                   BM_FONT_40, BM_ALIGN_MID_LEFT);
    bm_draw_string(panel.x + 28, panel.y + 98, "Tap a topic to start.", g_pal.primary, g_pal.bg_panel,
                   BM_FONT_24, BM_ALIGN_MID_LEFT);
    for (int i = 0; i < pageCount; ++i) {
        const auto r = indexButton(panel, i);
        const int y = r.y + r.h / 2;
        const auto bg = g_pal.bg_elevated;
        bm_fill_round_rect(r.x, r.y, r.w, r.h, 3, bg);
        char number[12], title[80];
        snprintf(number, sizeof number, "%d", i + 1);
        readLine(guidePages[i], title);
        const bool portrait = ui_is_portrait();
        const int numberY = portrait ? y - 23 : y;
        bm_draw_string(r.x + 25, numberY, number, g_pal.primary, bg, BM_FONT_24, BM_ALIGN_MID_CENTER);
        ui_trace_icon(TraceIcon::Next, r.x + r.w - 18, numberY, g_pal.primary, bg);
        if (portrait)
            bm_hline(r.x + 50, numberY, r.w - 90, g_pal.line);
        else
            bm_vline(r.x + 50, y - 16, 32, g_pal.line);
        const int left = portrait ? 6 : 64;
        const int right = portrait ? 6 : 30;
        const auto font = bm_text_width(title, BM_FONT_24) <= r.w - left - right ? BM_FONT_24 : BM_FONT_18;
        bm_draw_string(r.x + (portrait ? r.w / 2 : left), portrait ? y + 18 : y, title,
                       g_pal.text_primary, bg, font, portrait ? BM_ALIGN_MID_CENTER : BM_ALIGN_MID_LEFT);
    }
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
        const bool highlight = pages == guidePages && !*text;
        const int inset = highlight ? 20 : 0;
        const auto font = bm_text_width(line, BM_FONT_24) <= width - 2 * inset ? BM_FONT_24 : BM_FONT_18;
        if (highlight) {
            y = panel.y + panel.h - 158;
            bm_fill_rect(x, y - 32, width, 64, g_pal.bg_inset);
            bm_fill_rect(x, y - 32, 4, 64, g_pal.amber);
        }
        bm_draw_string(x + inset, y, line, highlight ? g_pal.amber : g_pal.text_primary,
                       highlight ? g_pal.bg_inset : g_pal.bg_panel, font, BM_ALIGN_MID_LEFT);
        y += spacing;
    }
}

} // namespace

void ui_help_open_guide() {
    pages = guidePages;
    pageCount = sizeof guidePages / sizeof guidePages[0] - 1;
    page = indexPage;
    redraw = true;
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
    const bool portrait = ui_is_portrait();
    const bool guide = pages == guidePages;
    const int16_t width = portrait ? 680 : 860;
    const int16_t height = portrait ? 660 : 568;
    const UiRect panel = {int16_t((g_fb_w - width) / 2),
                          int16_t((g_fb_h + UI_TOPBAR_H - height) / 2), width, height};
    const UiRect menu = portrait ? UiRect{20, 109, 680, 1140} : UiRect{20, 96, 1240, 606};
    auto closeButton = [](const UiRect& box) -> UiRect {
        return {int16_t(box.x + box.w - 162), int16_t(box.y + 16), 136, 60};
    };
    const int16_t buttonWidth = guide ? (width - 88) / 3 : width / 2 - 36;
    const UiRect back = {int16_t(panel.x + 28), int16_t(panel.y + height - 102),
                         buttonWidth, 76};
    const UiRect index = {int16_t(g_fb_w / 2 - buttonWidth / 2), back.y, buttonWidth, back.h};
    const UiRect next = {int16_t(panel.x + width - 28 - buttonWidth), back.y, buttonWidth, back.h};

    if (ui_rect_tapped(closeButton(page == indexPage ? menu : panel), touch)) return true;
    if (page == indexPage) {
        for (int i = 0; i < pageCount; ++i) {
            if (!ui_rect_tapped(indexButton(menu, i), touch, 0)) continue;
            page = i;
            redraw = true;
            break;
        }
    } else if (guide && ui_rect_tapped(index, touch)) {
        page = indexPage;
        redraw = true;
    } else if (ui_rect_tapped(next, touch)) {
        if (page + 1 >= pageCount) return true;
        ++page;
        redraw = true;
    } else if (page > 0 && ui_rect_tapped(back, touch)) {
        --page;
        redraw = true;
    }

    if (!full && !redraw) return false;
    redraw = false;
    const UiRect area = {0, UI_TOPBAR_H, g_fb_w, int16_t(g_fb_h - UI_TOPBAR_H)};
    bm_fill_rect(area.x, area.y, area.w, area.h, g_pal.bg_ink);
    const auto& box = page == indexPage ? menu : panel;
    ui_draw_panel(box, g_pal.primary);
    ui_draw_pill(closeButton(box), "Close", g_pal.primary, false, BM_FONT_24);
    if (page == indexPage) {
        drawIndex(menu);
        ui_mark_rect_dirty(area);
        return false;
    }
    const char* text = topic(page);
    if (!text) return true;
    char progress[32];
    snprintf(progress, sizeof(progress), "%s    %d / %d", guide ? "How to use" : "Help", page + 1, pageCount);
    ui_trace_icon(guide ? TraceIcon::Grid : TraceIcon::Help, panel.x + 40, panel.y + 46,
                  g_pal.primary, g_pal.bg_panel);
    bm_draw_string(panel.x + 68, panel.y + 46, progress, g_pal.primary, g_pal.bg_panel,
                   BM_FONT_24, BM_ALIGN_MID_LEFT);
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
    if (guide) ui_draw_pill(index, "Topics", g_pal.primary, false, BM_FONT_24);
    ui_draw_button(next, page + 1 < pageCount ? "Next" : "Done",
                   g_pal.primary, g_pal.text_dark, false, BM_FONT_24);
    ui_mark_rect_dirty(area);
    return false;
}
