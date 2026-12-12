#include "ui_review.h"
#include "ui_trace.h"
#include "tab5_capture.h"
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <time.h>

namespace {
using capture::Finding;
using capture::ReplayState;
using capture::Session;

enum class View { Scan, Open, Library, Findings, Readings, Motion };
enum class Action {
    Home, Refresh, Page, Open, Sessions, Filter, Timeline, Select, Star,
    Readings, Findings, Shift, Motion, Position, Pause
};
enum Filter { All, Sound, Vibration, Motion, Radio, Linked, Starred, PortA, FilterCount };

constexpr uint16_t RadioMask = capture::Wifi | capture::Ble;
constexpr uint16_t PortMask = capture::Thermal | capture::Ncir | capture::Distance;
constexpr uint16_t SoundColor = BM_RGB565(0x61, 0xea, 0xc1);
constexpr uint16_t VibrationColor = BM_RGB565(0xf9, 0xc1, 0x5f);
constexpr uint16_t MotionColor = BM_RGB565(0x72, 0xbe, 0xff);
constexpr uint16_t RadioColor = BM_RGB565(0xc1, 0xa0, 0xfc);

struct Channel {
    const char* name;
    const char* unit;
    uint16_t mask;
    TraceIcon icon;
    uint16_t color;
    float Finding::*value;
    float low, high;
};
constexpr Channel channels[] = {
    {"Sound",     "dB", capture::Sound,     TraceIcon::Mic,    SoundColor,     &Finding::db,        30, 90},
    {"Vibration", "mg", capture::Vibration, TraceIcon::Pke,    VibrationColor, &Finding::mg,         0, 150},
    {"Motion",    "%",  capture::Motion,    TraceIcon::Camera, MotionColor,    &Finding::motion,     0, 100},
    {"Wi-Fi",     "dB", capture::Wifi,      TraceIcon::Radio,  RadioColor,     &Finding::wifiDelta,  0, 12},
    {"BLE",       "dB", capture::Ble,       TraceIcon::Radio,  RadioColor,     &Finding::bleDelta,   0, 12}
};

struct Target {
    UiRect area;
    Action action;
    int value;
};

// An eight-hour file fits in 16 bits. Filter changes rebuild the index once.
struct Match { uint16_t index, at; };
static Match* matches;
static int count, cursor;
static uint8_t stars[(capture::MaxFindings + 7) / 8];
static uint8_t peaks[320];
static Session run;
static Finding selected;
static time_t start;
static View view;
static Filter filter;
static bool hasPortFindings;
static int firstSession, sessionIndex, sessions;
static uint32_t second;
static bool latest, redraw, playing;
static char error[96];
static Target targets[28];
static int targetCount;
static UiRect preview, grid;
static capture::Replay replay;
static ReplayState replayState;
static int step;
static uint32_t lastFrame, frameRemainder;

UiRect box(int x, int y, int w, int h) {
    return {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
}

UiRect column(UiRect row, int i, int n, int gap = 12) {
    int left = (row.w + gap) * i / n;
    int right = (row.w + gap) * (i + 1) / n;
    return box(row.x + left, row.y, right - left - gap, row.h);
}

UiRect footer() {
    return ui_is_portrait() ? box(24, 1165, 672, 92) : box(33, 618, 1214, 78);
}

void fill(UiRect r, uint16_t color) {
    bm_fill_rect(r.x, r.y, r.w, r.h, color);
}

void label(int x, int y, const char* text, uint16_t color,
           BmFontId font = BM_FONT_18, BmTextAlign align = BM_ALIGN_MID_LEFT) {
    bm_draw_string(x, y, text, color, g_pal.bg_ink, font, align);
}

void center(int y, const char* text, uint16_t color, BmFontId font = BM_FONT_24) {
    label(g_fb_w / 2, y, text, color, font, BM_ALIGN_MID_CENTER);
}

void target(UiRect r, Action action, int value = 0) {
    if (targetCount < (int)(sizeof(targets) / sizeof(targets[0]))) {
        targets[targetCount++] = {r, action, value};
    }
}

enum Style { Plain, Active, Primary, Disabled };

void drawButton(UiRect r, const char* text, Style style) {
    const uint16_t bg = style == Primary ? g_pal.primary :
                        style == Active ? g_pal.bg_elevated : g_pal.bg_panel;
    const uint16_t fg = style == Primary ? g_pal.bg_ink : style == Active ? g_pal.primary :
                        style == Disabled ? g_pal.line : g_pal.text_primary;
    fill(r, bg);
    bm_draw_rect(r.x, r.y, r.w, r.h, style == Active || style == Primary ? g_pal.primary : g_pal.line);
    BmFontId font = r.h > 60 && bm_text_width(text, BM_FONT_24) < r.w - 16 ? BM_FONT_24 : BM_FONT_18;
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, text, fg, bg, font, BM_ALIGN_MID_CENTER);
}

void button(UiRect r, const char* text, Action action, int value = 0, Style style = Plain) {
    drawButton(r, text, style);
    if (style != Disabled) target(r, action, value);
}

void span(char* out, unsigned t) {
    snprintf(out, 16, "%02u:%02u:%02u", t / 3600, t / 60 % 60, t % 60);
}

time_t localStart(const Session& session) {
    struct tm t = {};
    if (sscanf(session.start, "%4d-%2d-%2d %2d:%2d:%2d", &t.tm_year, &t.tm_mon, &t.tm_mday,
               &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) return (time_t)-1;
    t.tm_year -= 1900;
    t.tm_mon--;
    t.tm_isdst = -1;
    return mktime(&t);
}

void stamp(char* out, unsigned at, bool date = false) {
    time_t when = start + at;
    struct tm t;
    if (start != (time_t)-1 && localtime_r(&when, &t)) {
        strftime(out, 32, date ? "%Y-%m-%d  %H:%M:%S" : "%H:%M:%S", &t);
    } else {
        strcpy(out, date ? "Elapsed  " : "+");
        span(out + strlen(out), at);
    }
}

bool starred(int index) {
    return stars[index / 8] & (1u << (index % 8));
}

int sourceCount(uint16_t sources) {
    int n = __builtin_popcount(sources & PortMask);
    for (const auto& ch : channels) if (sources & ch.mask) ++n;
    return n;
}

bool accepts(int index, uint16_t sources) {
    switch (filter) {
        case All: return true;
        case Sound: return sources & capture::Sound;
        case Vibration: return sources & capture::Vibration;
        case Motion: return sources & capture::Motion;
        case Radio: return sources & RadioMask;
        case PortA: return sources & PortMask;
        case Linked: return sourceCount(sources) >= 2;
        case Starred: return starred(index);
        default: return false;
    }
}

void selectFinding(int position) {
    cursor = position;
    selected = {};
    if (count) capture::finding(matches[cursor].index, selected);
    replayState = selected.trail ? ReplayState::Loading : ReplayState::Missing;
}

void applyFilter(Filter choice, int position = 0) {
    filter = choice;
    count = 0;
    hasPortFindings = false;
    const int total = capture::findingCount();
    for (int i = 0; i < total && i < capture::MaxFindings; ++i) {
        Finding f;
        if (!capture::finding(i, f)) continue;
        if (f.sources & PortMask) hasPortFindings = true;
        if (accepts(i, f.sources)) {
            matches[count++] = {(uint16_t)i, (uint16_t)f.at};
        }
    }
    selectFinding(position < count ? position : count ? count - 1 : 0);
}

void libraryError(const char* message) {
    view = View::Library;
    snprintf(error, sizeof(error), "%s", message);
}

void openSession(int index) {
    Session next;
    if (!capture::session(index, next) ||
        (capture::status().selected != next.id && !capture::open(next.id))) {
        libraryError("Cannot open the session. Select Refresh.");
        return;
    }
    if (run.id != next.id || next.id == UINT32_MAX) memset(stars, 0, sizeof(stars));
    sessionIndex = index;
    run = next;
    view = View::Open;
}

void pollCard() {
    const auto status = capture::status();
    if (status.loading) return;
    redraw = true;
    if (status.error[0]) {
        libraryError(status.error);
    } else if (view == View::Scan) {
        sessions = capture::sessionCount();
        view = View::Library;
        if (latest && sessions) openSession(0);
    } else if (!capture::session(sessionIndex, run) || status.selected != run.id) {
        libraryError("Cannot read the session. Select Refresh.");
    } else {
        if (!matches) {
            matches = (Match*)heap_caps_malloc(capture::MaxFindings * sizeof(Match),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        if (!matches) {
            libraryError("Review needs more memory. Restart the tablet.");
            return;
        }
        start = localStart(run);
        if (!capture::timeline(peaks)) memset(peaks, 255, sizeof(peaks));
        applyFilter(All);
        view = View::Findings;
    }
}

void drawLibrary() {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    const int rows = port ? 10 : 5;
    const int rowH = port ? 99 : 91;
    firstSession = firstSession / rows * rows;
    char buf[80];
    label(bar.x, 115, "CAPTURES", g_pal.text_primary, BM_FONT_24);
    if (error[0] || !sessions) {
        center(g_fb_h / 2 - 20, error[0] ? "Card error" : "No captures yet", g_pal.primary, BM_FONT_40);
        center(g_fb_h / 2 + 36, error[0] ? error : "On Home, select Arm all sensors.",
               g_pal.text_muted, BM_FONT_18);
        button(column(bar, 0, 2), "Home", Action::Home);
        button(column(bar, 1, 2), "Refresh", Action::Refresh, 0, Primary);
        return;
    }
    int end = firstSession + rows;
    if (end > sessions) end = sessions;
    if (capture::status().temporary) strcpy(buf, "Memory only");
    else snprintf(buf, sizeof(buf), "microSD    %d - %d of %d", firstSession + 1, end, sessions);
    label(bar.x + bar.w, 115, buf, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    bm_hline(bar.x, 143, bar.w, g_pal.line);
    for (int i = firstSession; i < end; ++i) {
        Session session;
        if (!capture::session(i, session)) continue;
        const UiRect row = box(bar.x, 144 + (i - firstSession) * rowH, bar.w, rowH);
        const int y = row.y + row.h / 2;
        const int x = row.x + (port ? 26 : 34);
        ui_trace_icon(TraceIcon::Timer, x, y, g_pal.primary, g_pal.bg_ink);
        int left = row.x + (port ? 60 : 90);
        if (session.id == UINT32_MAX) strcpy(buf, "Sensor test");
        else snprintf(buf, sizeof(buf), "Session %lu", (unsigned long)session.id);
        label(left, y - 14, session.start[0] ? session.start : buf, g_pal.text_primary, BM_FONT_24);
        label(left, y + 17, session.start[0] ? buf : "Clock unavailable", g_pal.text_muted);
        int middle = row.x + row.w * 48 / 100;
        span(buf, session.elapsed);
        label(middle, y - 14, buf, g_pal.text_primary, BM_FONT_24);
        label(middle, y + 17, session.id == UINT32_MAX ? "Temporary" : session.interrupted ? "Interrupted" : "Saved",
              session.interrupted ? g_pal.alert : g_pal.text_muted);
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)session.findings);
        int right = row.x + row.w * 75 / 100;
        label(right, y - 14, buf, g_pal.text_primary, BM_FONT_24);
        label(right, y + 17, session.findings == 1 ? "Finding" : "Findings", g_pal.text_muted);
        ui_trace_icon(TraceIcon::Next, row.x + row.w - 24, y, g_pal.primary, g_pal.bg_ink);
        bm_hline(row.x, row.y + row.h - 1, row.w, g_pal.line);
        target(row, Action::Open, i);
    }
    button(column(bar, 0, 3), "Previous page", Action::Page, firstSession - rows, firstSession ? Plain : Disabled);
    button(column(bar, 1, 3), "Next page", Action::Page, end, end < sessions ? Plain : Disabled);
    button(column(bar, 2, 3), "Refresh", Action::Refresh, 0, Primary);
}

UiRect timelinePlot(UiRect area) {
    // Leave space for the diamonds at both ends of the timeline.
    return box(area.x + 12, area.y, area.w - 24, area.h);
}

int pinX(UiRect track, int index) {
    const unsigned duration = run.elapsed ? run.elapsed : 1;
    unsigned at = matches[index].at;
    if (at > duration) at = duration;
    return track.x + (at * track.w + duration / 2) / duration;
}

void drawTimeline(UiRect area) {
    const UiRect r = timelinePlot(area);
    for (int i = 0; i < 5; ++i) {
        char time[32];
        stamp(time, run.elapsed * i / 4);
        label(r.x + r.w * i / 4, r.y - 19, time, g_pal.text_muted, BM_FONT_18,
              i == 0 ? BM_ALIGN_MID_LEFT : i == 4 ? BM_ALIGN_MID_RIGHT : BM_ALIGN_MID_CENTER);
    }
    fill(area, g_pal.bg_panel);
    const uint16_t accent = ui_is_night_red() ? g_pal.amber : BM_RGB565(255, 157, 112);
    if (run.elapsed) {
        const uint16_t normal = bm_blend565(g_pal.primary, g_pal.bg_panel, 112);
        const uint16_t gap = bm_blend565(accent, g_pal.bg_panel, 104);
        for (int i = 0; i < 320; ++i) {
            const int x = r.w * i / 320;
            int h = peaks[i] == 255 ? r.h : r.h * peaks[i] / 100;
            if (h < 3) h = 3;
            bm_fill_rect(r.x + x, r.y + r.h - h, r.w * (i + 1) / 320 - x - 1, h,
                         peaks[i] == 255 ? gap : normal);
        }
    }
    // Keep the trace visible when findings overlap. Draw the selected pin last.
    int previous = -16;
    for (int i = 0; i <= count && count; ++i) {
        if (i == cursor) continue;
        const bool active = i == count;
        const int x = pinX(r, active ? cursor : i);
        if (!active && x - previous < 16) continue;
        previous = x;
        const uint16_t color = active ? accent : g_pal.primary;
        bm_fill_rect(x - 1, r.y, 2, r.h, color);
        const int y = r.y + 12;
        bm_fill_triangle(x - 7, y, x, y - 7, x + 7, y, color);
        bm_fill_triangle(x - 7, y, x, y + 7, x + 7, y, color);
    }
    bm_hline(area.x, area.y + area.h, area.w, g_pal.line);
    if (count || run.elapsed) target(area, Action::Timeline);
}

void portReadings(char (&out)[96], const Finding& f, uint16_t mask) {
    const uint16_t sensors = f.available & mask;
    out[0] = 0;
    if (sensors & capture::Thermal) {
        snprintf(out, sizeof(out), "U016 %.1f to %.1f C", f.coolC, f.warmC);
    }
    if (sensors & capture::Ncir) {
        size_t n = strlen(out);
        snprintf(out + n, sizeof(out) - n, "%sU028 %.1f C", n ? "    " : "", f.spotC);
    }
    if (sensors & capture::Distance) {
        size_t n = strlen(out);
        snprintf(out + n, sizeof(out) - n, "%sToF %.0f mm", n ? "    " : "", f.distanceMm);
    }
}

void drawList(UiRect r) {
    const bool port = ui_is_portrait();
    int first = cursor / 5 * 5;
    bm_hline(r.x, r.y, r.w, g_pal.line);
    for (int i = first; i < first + 5 && i < count; ++i) {
        Finding f;
        if (!capture::finding(matches[i].index, f)) continue;
        const UiRect row = box(r.x, r.y + (i - first) * (r.h / 5), r.w, r.h / 5);
        int y = row.y + row.h / 2;
        uint16_t bg = i == cursor ? g_pal.bg_elevated : g_pal.bg_ink;
        if (i == cursor) {
            fill(row, bg);
            bm_fill_rect(row.x, row.y, 4, row.h, g_pal.primary);
        }
        char time[32];
        stamp(time, f.at);
        const auto font = port ? BM_FONT_24 : BM_FONT_18;
        bm_draw_string(row.x + 50, y, time, g_pal.text_primary, bg, font, BM_ALIGN_MID_LEFT);
        char names[64] = {};
        uint16_t tint = g_pal.primary;
        TraceIcon icon = TraceIcon::Pke;
        for (const auto& ch : channels) {
            if (!(f.sources & ch.mask)) continue;
            if (!names[0]) {
                icon = ch.icon;
                if (!ui_is_night_red()) tint = ch.color;
            }
            if (names[0]) strcat(names, " + ");
            strcat(names, ch.name);
        }
        char sensors[96];
        portReadings(sensors, f, f.sources);
        const int offset = port ? 210 : 158;
        const int width = row.w - offset - 42;
        if ((f.sources & PortMask) && (!sensors[0] || bm_text_width(sensors, BM_FONT_18) > width)) {
            snprintf(sensors, sizeof(sensors), "%s%s%s",
                     f.sources & capture::Thermal ? "U016  " : "",
                     f.sources & capture::Ncir ? "U028  " : "",
                     f.sources & capture::Distance ? "ToF" : "");
        }
        if (!names[0] && sensors[0]) icon = TraceIcon::Port;
        if (starred(matches[i].index)) {
            bm_draw_string(row.x + 25, y + 4, "*", g_pal.amber, bg, BM_FONT_40, BM_ALIGN_MID_CENTER);
        } else {
            ui_trace_icon(icon, row.x + 25, y, tint, bg);
        }
        if (bm_text_width(names, font) > width) {
            snprintf(names, sizeof(names), "%d sensors", sourceCount(f.sources));
        }
        const int shift = names[0] && sensors[0] ? 13 : 0;
        bm_draw_string(row.x + offset, y - shift, names, g_pal.text_muted, bg, font, BM_ALIGN_MID_LEFT);
        bm_draw_string(row.x + offset, y + shift, sensors, g_pal.primary, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
        ui_trace_icon(TraceIcon::Next, row.x + row.w - 20, y, g_pal.primary, bg);
        bm_hline(row.x, row.y + row.h - 1, row.w, g_pal.line);
        target(row, Action::Select, i);
    }
}

void channelValue(char* out, const Channel& ch, const Finding& f) {
    if (f.available & ch.mask) snprintf(out, 24, "%.1f %s", f.*ch.value, ch.unit);
    else strcpy(out, "-");
}

void drawTraces(UiRect r) {
    Finding samples[17] = {};
    for (int i = 0; i < 17; ++i) {
        int at = (int)selected.at + i - 8;
        if (at >= 0 && at < (int)run.elapsed) capture::reading(at, samples[i]);
    }
    samples[8] = selected;
    const int height = r.h / 5;
    const int x = r.x + 206;
    const int width = r.w - 211;
    int top = r.y;
    bm_hline(r.x, top, r.w, g_pal.line);
    for (const auto& ch : channels) {
        uint16_t color = ui_is_night_red() ? g_pal.primary : ch.color;
        int y = top + height / 2;
        if (selected.sources & ch.mask) bm_fill_rect(r.x, y - 10, 4, 20, color);
        label(r.x + 12, y, ch.name, color);
        char value[24];
        channelValue(value, ch, selected);
        label(r.x + 192, y, value, g_pal.text_primary, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        bm_vline(x + width / 2, top + 3, height - 6, g_pal.text_muted);
        int prevX = 0, prevY = 0;
        for (int i = 0; i < 17; ++i) {
            const auto& f = samples[i];
            if (!(f.available & ch.mask)) {
                prevX = 0;
                continue;
            }
            float level = ui_clampf((f.*ch.value - ch.low) / (ch.high - ch.low), 0.f, 1.f);
            int px = x + width * i / 16;
            int py = top + height - 6 - (int)((height - 12) * level);
            if (prevX) bm_draw_thick_line(prevX, prevY, px, py, 1, color);
            bm_fill_circle(px, py, i == 8 ? 3 : 1, color);
            prevX = px;
            prevY = py;
        }
        top += height;
        bm_hline(r.x, top, r.w, g_pal.line);
    }
}

void drawPreview() {
    fill(preview, g_pal.bg_panel);
    ui_mark_rect_dirty(preview);
    if (replayState != ReplayState::Ready) {
        const char* message = replayState == ReplayState::Loading ? "Loading replay..." : "Replay unavailable";
        bm_draw_string(preview.x + preview.w / 2, preview.y + preview.h / 2, message, g_pal.text_muted,
                       g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_CENTER);
        return;
    }
    const int height = 14 * (preview.w / 24);
    grid = box(preview.x, preview.y + (preview.h - height - 42) / 2, preview.w, height);
    const int cy = preview.y + preview.h - 22;
    bm_fill_triangle(preview.x + 46, cy - 9, preview.x + 46, cy + 9, preview.x + 60, cy, g_pal.primary);
    bm_draw_string(preview.x + preview.w / 2 + 12, cy, "Motion replay", g_pal.primary,
                   g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_CENTER);
    target(preview, Action::Motion);
}

void drawEvent(UiRect r) {
    bool port = ui_is_portrait();
    int h = port ? 72 : 55;
    bool saved = starred(matches[cursor].index);
    char sensors[96];
    portReadings(sensors, selected, selected.sources);
    int titleY = r.y + h / 2;
    if (sensors[0]) {
        titleY -= 13;
        label(r.x, titleY + 28, sensors, g_pal.text_primary);
    }
    char buf[64];
    stamp(buf, selected.at, true);
    label(r.x, titleY, buf, g_pal.primary, BM_FONT_24);
    int n = sourceCount(selected.sources);
    snprintf(buf, sizeof(buf), "%d of %d   /   %d %s", cursor + 1, count, n, n == 1 ? "sensor" : "sensors");
    label(r.x + r.w - 139, titleY, buf, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    button(box(r.x + r.w - 120, r.y, 120, h), saved ? "Starred" : "Star", Action::Star, 0, saved ? Active : Plain);

    const int y = r.y + h + 12;
    int height = r.h - 2 * (h + 12);
    int traceWidth = r.w;
    if (selected.trail) {
        int unit = port ? 11 : 12;
        traceWidth -= 24 * unit + 18;
        preview = box(r.x + r.w - 24 * unit, y, 24 * unit, height);
        drawPreview();
    }
    drawTraces(box(r.x, y, traceWidth, height));
    UiRect row = box(r.x, r.y + r.h - h, r.w, h);
    button(column(row, 0, 3), "All readings", Action::Readings, selected.at);
    button(column(row, 1, 3), "Previous", Action::Select, cursor - 1, cursor ? Plain : Disabled);
    button(column(row, 2, 3), "Next", Action::Select, cursor + 1, cursor + 1 < count ? Plain : Disabled);
}

void drawFindings() {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    const int total = capture::findingCount();
    char all[32];
    snprintf(all, sizeof(all), "All   %d", total);
    const char* labels[] = {all, "Sound", "Vibration", "Motion", "Radio", "2+ sensors", "Starred", "Port A"};
    const int buttons = hasPortFindings ? FilterCount : FilterCount - 1;
    for (int i = 0; i < buttons; ++i) {
        UiRect r = !port ? column(box(33, 92, 1214, 54), i, buttons, 10) :
                    i < 4 ? column(box(24, 96, 672, 68), i, 4, 10) :
                            column(box(24, 174, 672, 68), i - 4, buttons - 4, 10);
        button(r, labels[i], Action::Filter, i, i == filter ? Active : Plain);
    }
    drawTimeline(port ? box(24, 288, 672, 72) : box(33, 193, 1214, 61));
    if (count) {
        drawList(port ? box(24, 375, 672, 340) : box(33, 271, 416, 350));
        drawEvent(port ? box(24, 735, 672, 414) : box(473, 271, 774, 350));
    } else {
        const int y = port ? 700 : 380;
        center(y, total ? "No matching findings" : "No findings", g_pal.primary, BM_FONT_40);
        if (total || run.elapsed) {
            button(box(g_fb_w / 2 - 148, y + 65, 296, 70), total ? "Show all" : "See readings",
                   total ? Action::Filter : Action::Readings, 0, Primary);
        } else {
            center(y + 55, "The session has no readings.", g_pal.text_muted);
        }
    }
    const int y = port ? 1178 : 648;
    const int h = port ? 78 : 55;
    bm_hline(bar.x, y - 12, bar.w, g_pal.line);
    char elapsed[16], status[96];
    span(elapsed, run.elapsed);
    if (run.id == UINT32_MAX) snprintf(status, sizeof(status), "Test    /    Memory only    /    %s", elapsed);
    else snprintf(status, sizeof(status), "Session %lu    /    %s    /    %s", (unsigned long)run.id,
             run.interrupted ? "Interrupted" : "Saved", elapsed);
    label(bar.x, y + h / 2, status, run.interrupted ? g_pal.alert : g_pal.text_muted);
    button(box(bar.x + bar.w - 190, y, 190, h), "Sessions", Action::Sessions, 0, Primary);
}

void detailTitle(const char* title, uint32_t at) {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    char time[32];
    stamp(time, at, true);
    label(bar.x, port ? 131 : 120, title, g_pal.primary, BM_FONT_24);
    button(box(bar.x + bar.w - 182, 94, 182, port ? 74 : 54), "Findings", Action::Findings);
    center(port ? 220 : 120, time, g_pal.text_primary, BM_FONT_40);
}

void drawReadings() {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    detailTitle("ALL READINGS", second);
    Finding f = {};
    const bool valid = capture::reading(second, f);
    const char* names[] = {"Peak score", "Sound", "Vibration", "Motion", "Brightness",
                           "Wi-Fi change", "Networks", "BLE change", "BLE devices", "Elapsed"};
    char values[10][24] = {};
    for (auto& value : values) strcpy(value, "-");
    if (valid && f.available) {
        if (f.available & PortMask) {
            char sensors[96];
            portReadings(sensors, f, PortMask);
            center(port ? 257 : 178, sensors, g_pal.primary, BM_FONT_18);
        }
        snprintf(values[0], 24, "%u / 100", (unsigned)f.peak);
        for (int i = 0; i < 5; ++i) {
            const int field[] = {1, 2, 3, 5, 7};
            channelValue(values[field[i]], channels[i], f);
        }
        if (f.available & capture::Motion) snprintf(values[4], 24, "%u %%", (unsigned)f.light);
        if (f.available & capture::Wifi) snprintf(values[6], 24, "%u", (unsigned)f.wifiCount);
        if (f.available & capture::Ble) snprintf(values[8], 24, "%u", (unsigned)f.bleCount);
    }
    span(values[9], second);
    int columns = port ? 2 : 5;
    for (int i = 0; i < 10; ++i) {
        UiRect row = box(bar.x, (port ? 282 : 207) + (i / columns) * (port ? 138 : 127),
                         bar.w, port ? 125 : 114);
        UiRect cell = column(row, i % columns, columns);
        fill(cell, g_pal.bg_panel);
        bm_hline(cell.x, cell.y, cell.w, g_pal.line);
        bm_draw_string(cell.x + 20, cell.y + 30, names[i], g_pal.text_muted,
                       g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
        BmFontId font = bm_text_width(values[i], BM_FONT_40) <= cell.w - 38 ? BM_FONT_40 : BM_FONT_24;
        bm_draw_string(cell.x + 20, cell.y + cell.h - 39, values[i], g_pal.text_primary,
                       g_pal.bg_panel, font, BM_ALIGN_MID_LEFT);
    }
    int y = port ? 1012 : 490;
    center(y, valid && f.available ? "Sound and radio levels are relative. A dash means no reading." :
           "The log has no readings for this second.", g_pal.text_muted, BM_FONT_18);
    for (int i = 0; i < 2; ++i) {
        if (!valid || !(i ? f.audio : f.photo)) continue;
        char path[48];
        capture::mediaPath(run.id, second, i != 0, path);
        center(y += 38, path, g_pal.primary, BM_FONT_18);
    }
    const char* shifts[] = {"-60 s", "-1 s", "+1 s", "+60 s"};
    const int delta[] = {-60, -1, 1, 60};
    for (int i = 0; i < 4; ++i) {
        bool end = delta[i] < 0 ? second == 0 : second + 1 >= run.elapsed;
        button(column(bar, i, 4), shifts[i], Action::Shift, delta[i], end ? Disabled : Plain);
    }
}

void drawMotionControls(bool full) {
    const UiRect bar = footer();
    const char* names[] = {"Before", "At trigger", "After"};
    const int offset = replay.steps / 3;
    for (int i = 0; i < 3; ++i) {
        const int position = replay.trigger + (i - 1) * offset;
        const UiRect r = column(bar, i, 4);
        drawButton(r, names[i], !playing && step == position ? Active : Plain);
        if (full) target(r, Action::Position, position);
    }
    const UiRect pause = column(bar, 3, 4);
    drawButton(pause, playing ? "Pause" : "Replay", Primary);
    if (full) target(pause, Action::Pause);
    ui_mark_rect_dirty(bar);
}

void drawMotion() {
    bool port = ui_is_portrait();
    detailTitle("MOTION REPLAY", selected.at);
    grid = port ? box(24, 276, 672, 392) : box(33, 158, 768, 448);
    int x = port ? 24 : 841;
    int y = port ? 730 : 199;
    label(x, y, "IMAGE CHANGES", g_pal.primary, BM_FONT_24);
    const char* fields[] = {"Time from trigger", "Motion", "Brightness"};
    for (const char* field : fields) {
        y += port ? 76 : 65;
        label(x, y, field, g_pal.text_muted, BM_FONT_24);
        bm_hline(x, y + 30, g_fb_w - footer().x - x, g_pal.line);
    }
    y += port ? 85 : 78;
    label(x, y, "Bright cells show changes in the image.", g_pal.text_muted);
    label(x, y + 32, "The grid cannot identify the cause.", g_pal.text_muted);
    char rate[48];
    snprintf(rate, sizeof(rate), "Replay rate    %d frames per second", replay.fps);
    label(x, y + 64, rate, g_pal.text_muted);
    drawMotionControls(true);
}

void drawMotionValue(int row, const char* text) {
    const bool port = ui_is_portrait();
    const int y = (port ? 730 : 199) + (row + 1) * (port ? 76 : 65);
    const UiRect value = box(g_fb_w - footer().x - 148, y - 20, 148, 40);
    fill(value, g_pal.bg_ink);
    label(value.x + value.w - 2, y, text, g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(value);
}

void drawFrame(bool full) {
    static capture::Frame previous;
    static bool hadFrame;
    capture::Frame frame;
    const bool valid = capture::frame(matches[cursor].index, step, frame);
    const int unit = grid.w / 24;
    const uint16_t bg = ui_is_night_red() ? g_pal.bg_inset : BM_RGB565(7, 17, 20);
    bool reset = full || hadFrame != valid;
    if (reset) {
        fill(grid, bg);
        if (!valid) {
            bm_draw_string(grid.x + grid.w / 2, grid.y + grid.h / 2, "No reading",
                           g_pal.text_muted, bg, BM_FONT_18, BM_ALIGN_MID_CENTER);
        } else {
            for (int i = 1; i < 24; ++i) {
                bm_vline(grid.x + i * unit, grid.y, grid.h,
                         bm_blend565(g_pal.primary, bg, i % 4 == 0 ? 55 : 24));
            }
            for (int i = 1; i < 14; ++i) {
                bm_hline(grid.x, grid.y + i * unit, grid.w,
                         bm_blend565(g_pal.primary, bg, i == 7 ? 55 : 24));
            }
        }
        ui_mark_rect_dirty(grid);
    }
    if (valid) {
        const int gap = unit >= 24 ? 2 : 1;
        // During replay, update only the cells that changed.
        for (int i = 0; i < 24 * 14; ++i) {
            const int v = frame.cells[i];
            if (reset ? !v : v == previous.cells[i]) continue;
            const uint16_t tint = ui_is_night_red() ? g_pal.primary :
                v > 208 ? BM_RGB565(255, 196, 91) : v > 162 ? BM_RGB565(188, 255, 196) :
                v > 98 ? BM_RGB565(102, 255, 202) : BM_RGB565(33, 219, 186);
            UiRect cell = box(grid.x + i % 24 * unit + gap, grid.y + i / 24 * unit + gap,
                              unit - gap * 2, unit - gap * 2);
            fill(cell, v >= 210 ? tint : bm_blend565(tint, bg, v * 255 / 210));
            if (!reset) ui_mark_rect_dirty(cell);
        }
    }
    if (view == View::Motion) {
        char text[20];
        snprintf(text, sizeof(text), "%+.2f s", double(step - replay.trigger) / replay.fps);
        drawMotionValue(0, text);
        if (reset || (valid && frame.level != previous.level)) {
            if (valid) snprintf(text, sizeof(text), "%u %%", (unsigned)frame.level);
            drawMotionValue(1, valid ? text : "-");
        }
        if (reset || (valid && frame.light != previous.light)) {
            if (valid) snprintf(text, sizeof(text), "%u %%", (unsigned)frame.light);
            drawMotionValue(2, valid ? text : "-");
        }
    }
    if (valid) previous = frame;
    hadFrame = valid;
}

void timelineTap(UiRect area, int x) {
    // Several findings can share one pixel. Use the time to choose the nearest finding.
    const UiRect track = timelinePlot(area);
    const int pixel = ui_clampi(x - track.x, 0, track.w);
    const int at = (pixel * run.elapsed + track.w / 2) / track.w;
    int nearest = -1;
    int distance = run.elapsed + 1;
    for (int i = 0; i < count; ++i) {
        const int delta = abs(matches[i].at - at);
        if (delta < distance) {
            nearest = i;
            distance = delta;
        }
    }
    if (nearest >= 0 && abs(pinX(track, nearest) - x) < 24) {
        selectFinding(nearest);
    } else if (run.elapsed) {
        second = ui_clampi(at, 0, run.elapsed - 1);
        view = View::Readings;
    }
}

bool activate(const Target& item, int x) {
    redraw = true;
    int value = item.value;
    switch (item.action) {
        case Action::Home: return true;
        case Action::Refresh: ui_review_open(false); break;
        case Action::Page: firstSession = value; break;
        case Action::Open: openSession(value); break;
        case Action::Sessions: view = View::Library; break;
        case Action::Filter: applyFilter((Filter)value); break;
        case Action::Timeline: timelineTap(item.area, x); break;
        case Action::Select: selectFinding(value); break;
        case Action::Star: {
            int index = matches[cursor].index;
            stars[index / 8] ^= 1u << (index % 8);
            if (filter == Starred) applyFilter(Starred, cursor);
            break;
        }
        case Action::Readings:
            second = value;
            view = View::Readings;
            break;
        case Action::Findings: view = View::Findings; break;
        case Action::Shift:
            second = ui_clampi((int)second + value, 0, run.elapsed - 1);
            break;
        case Action::Motion:
            view = View::Motion;
            playing = true;
            step = 0;
            break;
        case Action::Position:
        case Action::Pause:
            if (item.action == Action::Position) {
                step = value;
                playing = false;
                drawFrame(false);
            } else {
                playing = !playing;
            }
            drawMotionControls(false);
            lastFrame = tab5_hal_millis();
            frameRemainder = 0;
            redraw = false;
            break;
    }
    return false;
}
} // namespace

void ui_review_open(bool openLatest) {
    firstSession = 0;
    sessions = 0;
    latest = openLatest;
    view = View::Scan;
    error[0] = 0;
    redraw = true;
    // The card task already loaded the final file when Capture stopped.
    const auto status = capture::status();
    if (!latest || !status.selected || status.selected != status.id ||
        status.phase != capture::Phase::Done) capture::refresh();
}

bool ui_review_frame(const tab5_touch_state_t* touch, bool full) {
    if (view == View::Scan || view == View::Open) {
        pollCard();
    } else if (!redraw && !full && touch && touch->primary_just_pressed) {
        for (int i = 0; i < targetCount; ++i) {
            const auto& item = targets[i];
            if (item.area.contains(touch->primary_x, touch->primary_y)) {
                if (activate(item, touch->primary_x)) return true;
                break;
            }
        }
    }

    bool previewChanged = false;
    if (view == View::Findings && replayState == ReplayState::Loading) {
        replayState = capture::replay(matches[cursor].index, replay);
        if (replayState == ReplayState::Ready) step = replay.trigger;
        previewChanged = replayState != ReplayState::Loading;
    }

    const bool bodyChanged = redraw || full;
    if (bodyChanged) {
        redraw = false;
        targetCount = 0;
        grid = {};
        const UiRect body = box(0, UI_TOPBAR_H, g_fb_w, g_fb_h - UI_TOPBAR_H);
        fill(body, g_pal.bg_ink);
        switch (view) {
            case View::Scan: center(g_fb_h / 2, "Reading the session list...", g_pal.primary); break;
            case View::Open: center(g_fb_h / 2, "Reading the session...", g_pal.primary); break;
            case View::Library: drawLibrary(); break;
            case View::Findings: drawFindings(); break;
            case View::Readings: drawReadings(); break;
            case View::Motion: drawMotion(); break;
        }
        tab5_fb_mark_all_dirty();
    } else if (previewChanged) {
        drawPreview();
    }
    if (!grid.w) return false;
    if (bodyChanged || previewChanged) {
        drawFrame(true);
        lastFrame = tab5_hal_millis();
        frameRemainder = 0;
    } else if (view == View::Findings || playing) {
        // Keep the fraction of a frame. At 15 fps, a frame lasts 66 2/3 ms.
        const uint32_t now = tab5_hal_millis();
        frameRemainder += (now - lastFrame) * replay.fps;
        lastFrame = now;
        if (frameRemainder >= 1000) {
            step = (step + frameRemainder / 1000) % replay.steps;
            frameRemainder %= 1000;
            drawFrame(false);
        }
    }
    return false;
}

const char* ui_review_help(int page) {
    if (page < 0 || page > 2) return nullptr;
    switch (view) {
        case View::Scan:
        case View::Open:
        case View::Library:
            if (page) return nullptr;
            return "Select a session on the microSD card.\n"
                   "The newest session appears first.\n"
                   "Each row shows the duration and finding count.\n"
                   "If the clock failed, use the session number.\n"
                   "Select Refresh to read the card again.";
        case View::Findings:
            if (page == 0) return "Select a sensor to filter the findings.\n"
                                  "Port A shows findings from attached sensors.\n"
                                  "Select 2+ sensors for simultaneous changes.\n"
                                  "Select All to clear the filter.\n"
                                  "Select a row or a diamond to see a finding.\n"
                                  "Use Previous and Next to see more findings.";
            if (page == 1) return "The timeline shows the peak score.\n"
                                  "Orange bars show gaps in the log.\n"
                                  "Select an area between diamonds to see readings.\n"
                                  "The center line of each trace marks the finding.\n"
                                  "A trace covers eight seconds on each side.\n"
                                  "A change cannot tell you the cause.";
            return "Select Star to mark a finding.\n"
                   "Select Starred to show the marked findings.\n"
                   "Opening a different session clears the stars.\n"
                   "Select Motion replay to inspect the change grid.\n"
                   "Select All readings to check each second.\n"
                   "Select Sessions to return to the list.";
        case View::Readings:
            if (page == 1) return "Port A readings appear above the other readings.\n"
                                  "The U016 shows the lowest and highest temperatures.\n"
                                  "The U028 NCIR shows the temperature at one spot.\n"
                                  "C means degrees Celsius.\n"
                                  "ToF shows the distance in millimeters.\n"
                                  "The U172 is a ToF sensor.";
            if (page) return nullptr;
            return "Use the time buttons to move one second or minute.\n"
                   "A dash means no reading.\n"
                   "The radio values show signal changes in dB.\n"
                   "The sound level is relative.\n"
                   "File paths identify saved photos and audio clips.\n"
                   "Select Findings to return to the list.";
        case View::Motion:
            if (page) return nullptr;
            return "Zero seconds marks the trigger.\n"
                   "No reading means the step has no grid.\n"
                   "Select Before, At trigger, or After to stop.\n"
                   "Select Pause to keep the current grid.\n"
                   "Select Replay to continue.\n"
                   "Select Findings to return to the list.";
    }
    return nullptr;
}
