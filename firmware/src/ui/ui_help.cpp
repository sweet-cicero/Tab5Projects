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
    "All 4 main sensors are built right in!\n"
    "Set your Tab5 steady on a table or tripod.\n"
    "Leave a steady lamp on for the camera.\n"
    "Check battery power and Card ready.\n"
    "Pick Until I stop or Set timer.\n"
    "Check Options and ask everyone first.\n"
    "Tap Arm all sensors and tiptoe away!",

    "Set timer\n"
    "Tap Set timer on Home.\n"
    "Pick a quick time or tap + and - buttons\n"
    "to change Hours or Minutes (up to 24 h).\n"
    "Tap Use timer to lock in your time.\n"
    "Tap Cancel to keep your previous time.\n"
    "Countdown begins when you arm sensors.\n"
    "For an open stakeout, tap Until I stop!",

    "Options\n"
    "Always ask everyone before you record!\n"
    "All three switches start ON.\n"
    "Tap any switch to turn it ON or OFF.\n"
    "Want numbers only, with no pics or sound?\n"
    "Turn all three switches OFF!\n"
    "Tap Apply to save your choices.\n"
    "Your choices stay until you change them.",

    "Alert limits\n"
    "Getting too many fan alerts? Tap +!\n"
    "Want to catch softer tiptoes? Tap -!\n"
    "Hold + or - to change a number faster.\n"
    "Wait time spaces out findings in seconds.\n"
    "Tap Defaults to restore starting limits.\n"
    "Tap Apply to save, or Cancel to go back.",

    "Motion recordings\n"
    "Your Motion Trap is a 2-s time machine!\n"
    "Clips start up to 2 seconds before motion.\n"
    "They end after about 2 seconds without\n"
    "motion or when Capture ends.\n"
    "In Review, tap Motion replay!\n"
    "Switch Trails, Camera, and Grid views.\n"
    "Old hunts may have just a grid.",

    "Read the 4 sensor lines\n"
    "Each line graphs the last 8 seconds.\n"
    "New readings scroll in on the right!\n"
    "Sound measures room noise in decibels (dB).\n"
    "Vibration jumps in milli-g (mg) on knocks.\n"
    "Motion shows % of the camera view moving.\n"
    "Radio tracks wireless changes in dB.",

    "Solve a mystery clue\n"
    "Tap Last capture for your newest hunt.\n"
    "Tap Review at the top for older hunts.\n"
    "Tap 2+ sensors to find your best clues!\n"
    "One knock makes Sound AND Vibration jump.\n"
    "Test ordinary suspects like fans or lights\n"
    "one at a time like a real Ghost Detective!",

    "Practice with 1 min test\n"
    "No microSD card in yet? No problem!\n"
    "Tap 1 min test at the bottom of Home.\n"
    "Wave at the lens, then knock on the table!\n"
    "Tap End test anytime to finish early.\n"
    "Inspect your clues before leaving Review.\n"
    "1 min test runs in memory with no files.",

    "Top bar & secret buttons\n"
    "Tap any of the 7 tabs to switch tools.\n"
    "Tap How to use for stories and tutorials!\n"
    "Tap the moon icon for Red Night-Watch mode\n"
    "so dark hallways don't dazzle your eyes.\n"
    "Tap the padlock to lock screen rotation\n"
    "before laying your Tab5 flat on a floor!",
    nullptr
};

constexpr const char* test[] = {
    "One-minute practice hunt\n"
    "Keep your Tab5 super still!\n"
    "Wave a hand across the camera view,\n"
    "then tap the table out of sight!\n"
    "Watch the live sensor count and timer.\n"
    "Tap End test anytime to finish early.\n"
    "Check your clues before leaving Review -\n"
    "this practice test saves no card files!",
    nullptr
};

constexpr const char* armed[] = {
    "Stakeout in progress!\n"
    "Keep your Tab5 super still!\n"
    "The speaker stays 100% silent on hunts.\n"
    "After 30 seconds, the screen dims dark\n"
    "while all sensors keep watching!\n"
    "Tap the dim screen once to peek at time.\n"
    "Tap Stop and save to finish early.",

    "What happens next\n"
    "Timed hunts stop and save at 00:00:00.\n"
    "On Until I stop, tap Stop and save\n"
    "whenever your stakeout is finished.\n"
    "Wait for Review to open before touching\n"
    "the power button or microSD card!\n"
    "Tap 2+ sensors to spot your top clues!",
    nullptr
};

constexpr const char* pke[] = {
    "Read the score\n"
    "Psychokinetic energy (PKE) is a term\n"
    "from ghost-hunting stories!\n"
    "PKE Meter blends your 4 built-in sensors\n"
    "into one 0 to 100 score and 5 light bars.\n"
    "No Port A add-on is needed to sweep!\n"
    "Tap Hold to freeze a spike, or Resume.",

    "Sweep like a detective\n"
    "Hold your Tab5 steady and tap Zero.\n"
    "Zero sets a calm baseline and clears Peak.\n"
    "Turn Geiger on for fast detective clicks!\n"
    "Tap any sensor row to jump to its lab.\n"
    "Tap Test spike for a safe practice burst.\n"
    "A score of 75 means big sensor changes -\n"
    "check which row jumped to find the cause!",
    nullptr
};

constexpr const char* evp[] = {
    "Listen for voices\n"
    "An electronic voice phenomenon (EVP)\n"
    "is a mystery whisper heard on a recording!\n"
    "EVP Lab paints sound pitches in color.\n"
    "High whistles glow near the top,\n"
    "and low hums glow near the bottom.\n"
    "Try whistling to paint the waterfall!",

    "Left & Right sound compass\n"
    "Your Tab5 has two built-in microphones!\n"
    "The glowing dot slides toward whichever\n"
    "side of the room made a louder sound.\n"
    "Snap your fingers on the left, then right,\n"
    "and watch the compass track your sound!",

    "Record & play backward\n"
    "Always ask everyone before you record!\n"
    "Tap Record 5 s to save a 5-second WAV.\n"
    "Browse clips with Prev clip and Next clip.\n"
    "Test Play 1x, Play 0.5x slow, and Reverse!\n"
    "Plug in 3.5 mm headphones to mute the\n"
    "speaker and unlock Headphone boost!",
    nullptr
};

constexpr const char* music[] = {
    "Haunted Music Box\n"
    "Lock the top padlock before floor tests!\n"
    "Set your Tab5 steady on a table or step.\n"
    "Pick Light, Medium, or Heavy sensitivity.\n"
    "Ask everyone first - triggers snap a photo!\n"
    "Tap Arm music box and wait 3 seconds.\n"
    "Any footstep or knock past your line\n"
    "plays the spooky chime and saves a photo!",

    "Read your shake clues\n"
    "We measure floor shakes in milli-g (mg).\n"
    "Now shows live shakes; Peak keeps the max.\n"
    "Triggers counts every chime alert!\n"
    "Tap Test chime to hear the spooky song.\n"
    "Tap Reset peak to clear Peak and count.\n"
    "Tap Cancel or Disarm whenever you finish.",
    nullptr
};

constexpr const char* camera[] = {
    "Trap Cam photo trap\n"
    "Always ask everyone before taking photos!\n"
    "Set your Tab5 steady on a table or tripod.\n"
    "Tap Take photo to snap a picture right now.\n"
    "Tap Arm trap to auto-snap at 20% motion!\n"
    "Keep Trap Cam open while armed, or Disarm.\n"
    "Tap any of the 4 bottom thumbnails\n"
    "to zoom in big on your clue photos!",

    "5 detective vision modes\n"
    "Motion glow paints bright trails on moves.\n"
    "Motion only hides the still background!\n"
    "Red night & Live view need a room lamp on.\n"
    "Want to try Thermal? Turn on Bench sim\n"
    "in Port A for a practice heat map!\n"
    "If you have an optional U016 thermal camera,\n"
    "tap Thermal to overlay real heat colors.",

    "Set up the tripod\n"
    "Spread the bendy black tripod on a table.\n"
    "Have an adult hold the Tab5 in landscape.\n"
    "Find the brass threaded socket on the\n"
    "bottom edge beside the card slot.\n"
    "The adult fits the tripod screw there.\n"
    "The adult spreads all three blue feet.\n"
    "The adult checks that the Tab5 is steady.",
    nullptr
};

constexpr const char* radio[] = {
    "Invisible radio waves\n"
    "Radio frequency (RF) tells you how fast\n"
    "a radio wave wiggles through the air!\n"
    "Wi-Fi counts nearby wireless routers.\n"
    "Bluetooth Low Energy (BLE) lets nearby\n"
    "gadgets send tiny wireless beacons.\n"
    "All RF & Drain sensors are built right in!",

    "Traces, Wi-Fi & BLE tabs\n"
    "Gigahertz (GHz) measure radio frequency.\n"
    "Switch Traces, Wi-Fi, or BLE tabs on top!\n"
    "Tap Lock baseline to set your calm level!\n"
    "Watch the strongest Wi-Fi signal change.\n"
    "Check signed dB shifts and NEW devices,\n"
    "or tap Rescan 2.4 GHz to sweep both!",

    "Test the battery-drain tale\n"
    "Ghost stories claim spirits drain batteries!\n"
    "Power drain measures real tablet power\n"
    "in milliwatts (mW) every second.\n"
    "Tap Rescan 2.4 GHz and watch the graph.\n"
    "The scan itself can use more power.\n"
    "Try Red night mode - power drops right down!",

    "Antenna and power\n"
    "Internal 3D uses the built-in antenna!\n"
    "Only switch to External MMCX if an adult\n"
    "snaps on an optional external antenna.\n"
    "Lock a fresh baseline after any change.\n"
    "Chip temperature reads the warm computer\n"
    "brain inside your Tab5 - not room air!",
    nullptr
};

constexpr const char* port[] = {
    "Optional Port A lab\n"
    "Port A sensors are optional.\n"
    "Your Tab5 already has 4 built-in sensors -\n"
    "no Port A add-ons are needed to hunt!\n"
    "Tap Bench sim right now to try all 3 tools\n"
    "and tap Test spike for a practice jump!\n"
    "Got an optional add-on? Ask an adult to plug\n"
    "ONE in while powered OFF (Bench sim OFF).",

    "Optional EMF compass\n"
    "The electromagnetic field (EMF) meter\n"
    "tracks magnetic changes in milligauss (mG).\n"
    "Try it in Bench sim, or with an optional\n"
    "Port A magnetic add-on!\n"
    "Keep the sensor still and away from metal.\n"
    "Tap Zero magnetic field, then test near\n"
    "a magnet, speaker, or spinning fan!",

    "Optional heat map (U016)\n"
    "Turn on Bench sim to preview a heat map!\n"
    "If you have an optional U016 thermal camera,\n"
    "tap Thermal sensor for real heat colors.\n"
    "A heat map shows warm and cool spots.\n"
    "Warm hands glow gold; cool air turns blue!\n"
    "Tap Overlay on to show it inside Trap Cam.\n"
    "(Use Unit Thermal U016, never Thermal2!)",

    "Optional spot pointer (U028)\n"
    "If you have an optional U028 non-contact\n"
    "infrared (NCIR) thermometer on Port A,\n"
    "use Thermal sensor to check one spot!\n"
    "Aim the silver ring at a book cover\n"
    "to check the temperature of one spot.\n"
    "Press your warm hand on the book for 1 min,\n"
    "lift away, and spot your warm handprint!",

    "Optional doorway beam (U172)\n"
    "Try Tripwire anytime with Bench sim!\n"
    "If you have an optional U172 doorway sensor,\n"
    "aim it at a wall at least 400 mm away.\n"
    "It measures the time of flight (ToF) of light.\n"
    "Ask everyone first - crossings snap a photo!\n"
    "Tap Arm tripwire to watch the doorway,\n"
    "and tap Disarm tripwire when done.",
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
    const bool compact = portrait;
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
        bm_draw_string(compact ? 204 : 352, 44, progress, g_pal.primary, g_pal.bg_topbar,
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
            ui_draw_button(back, "Back", g_pal.bg_panel, g_pal.text_muted, BM_FONT_24);
        ui_draw_pill(index, story ? "First hunt" : "Topics", g_pal.primary, false, BM_FONT_24);
        const char* last = tutorial ? "Go to Home" : "Done";
        ui_draw_button(next, page + 1 < pageCount ? "Next" : last, g_pal.primary, g_pal.text_dark, BM_FONT_24);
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

bool ui_help_is_guide() {
    return pages == firstHunt || pages == ghostLore || pages == guidePages;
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
        ui_draw_button(back, "Back", g_pal.bg_inset, g_pal.text_muted, BM_FONT_24);
    }
    ui_draw_button(next, page + 1 < pageCount ? "Next" : "Done",
                   g_pal.primary, g_pal.text_dark, BM_FONT_24);
    ui_mark_rect_dirty(area);
    return false;
}
