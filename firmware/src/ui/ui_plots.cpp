#include "ui_plots.h"
#include "tab5_accessories.h"
#include "ui_common.h"
#include "ui_temperature.h"

namespace {

enum Channel { Sound, Vibration, Motion, Radio, Count };
constexpr int Header = 45;
constexpr int Label = 164;
constexpr int MaxWidth = 640;
constexpr int Height = 80;
constexpr int Margin = 5;
constexpr int SampleMs = 16;
constexpr int Steps = 8000 / SampleMs;
constexpr int Samples = Steps + 1;
constexpr int Missing = -1;
constexpr uint8_t Gap = 255;

// Keep half-mg resolution through 10,000 mg. Use tenths for the other signals.
struct Signal {
    const char *name, *unit;
    uint16_t color;
    int low, high;
};
constexpr Signal signals[] = {
    {"SOUND",     "dB", BM_RGB565(0x61, 0xea, 0xc1), 0, 200},
    {"VIBRATION", "mg", BM_RGB565(0xf9, 0xc1, 0x5f), 0, 112},
    {"MOTION",    "%",  BM_RGB565(0x72, 0xbe, 0xff), 0, 150},
    {"RADIO",     "dB", BM_RGB565(0xc1, 0xa0, 0xfc), 0,  80}
};

struct Stroke {
    uint8_t top, bottom;
};
struct Shade {
    uint16_t background, fill;
};
struct Trace {
    int16_t history[Samples];
    Stroke painted[MaxWidth];
    Shade shades[Height + 1][3];
    int reading;
    uint8_t marker;
    int16_t threshY;
    int16_t paintedThreshY;
    bool paintedMuted;
    uint16_t dotColor;
    uint8_t lastState;
    bool lastMuted;
    bool lastStandby;
    char subText[32];
};
Trace traces[Count];
int head;
uint32_t lastSample;
bool started;
capture::Finding latestLive;
capture::LiveSnapshot latestSnap;
uint8_t grid[MaxWidth];
uint8_t points[MaxWidth];
Stroke strokes[MaxWidth];

int smaller(int a, int b) { return a < b ? a : b; }
int larger(int a, int b) { return a > b ? a : b; }

int16_t scaled(float value, int factor = 10) {
    if (!isfinite(value) || value < 0) return Missing;
    return int16_t(ui_clampf(value * factor, 0, 32767) + 0.5f);
}

void sample(uint32_t now) {
    if (!started) {
        for (Trace &trace : traces) memset(trace.history, 0xff, sizeof(trace.history));
        lastSample = now;
        started = true;
    }
    // Keep elapsed time across timer wrap, rotation, and changes to the display mode.
    const uint32_t steps = (now - lastSample) / SampleMs;
    lastSample += steps * SampleMs;
    if (steps >= Samples) {
        for (Trace &trace : traces) memset(trace.history, 0xff, sizeof(trace.history));
    } else {
        for (unsigned i = 0; i < steps; ++i) {
            const int previous = head;
            head = (head + 1) % Samples;
            // A short frame delay holds the last reading. Longer delays leave a gap.
            for (Trace &trace : traces)
                trace.history[head] = steps <= 3 ? trace.history[previous] : Missing;
        }
    }
    const auto live = capture::live();
    latestLive = live;
    const auto snap = capture::liveSnapshot();
    latestSnap = snap;
    traces[Sound].history[head] =
        snap.ch[capture::ChSound].available ? scaled(snap.ch[capture::ChSound].current) : Missing;
    traces[Vibration].history[head] =
        snap.ch[capture::ChVibration].available ? scaled(snap.ch[capture::ChVibration].current, 2) : Missing;
    traces[Motion].history[head] =
        snap.ch[capture::ChMotion].available ? scaled(snap.ch[capture::ChMotion].current) : Missing;
    traces[Radio].history[head] =
        snap.ch[capture::ChRadio].available ? scaled(snap.ch[capture::ChRadio].current) : Missing;
}

void drawIcon(int id, int x, int y, uint16_t color) {
    auto line = [=](int x0, int y0, int x1, int y1) {
        bm_draw_thick_line(x + x0, y + y0, x + x1, y + y1, 1, color);
    };
    switch (id) {
    case Sound:
        for (int i = -2; i <= 2; ++i) {
            const int h = 11 - 4 * abs(i);
            bm_fill_round_rect(x + 5 * i - 1, y - h, 3, 2 * h + 1, 1, color);
        }
        break;
    case Vibration:
        line(-11, 1, -7, 1);
        line(-7, 1, -5, -6);
        line(-5, -6, -2, 9);
        line(-2, 9, 2, -10);
        line(2, -10, 5, 6);
        line(5, 6, 7, 1);
        line(7, 1, 11, 1);
        break;
    case Motion:
        for (int dx = -1; dx <= 1; dx += 2) {
            for (int dy = -1; dy <= 1; dy += 2) {
                line(dx * 5, dy * 9, dx * 10, dy * 9);
                line(dx * 10, dy * 9, dx * 10, dy * 4);
            }
        }
        line(-5, 0, 5, 0);
        line(1, -4, 5, 0);
        line(1, 4, 5, 0);
        break;
    case Radio:
        bm_draw_ring(x, y, 11, 2, color);
        bm_draw_ring(x, y, 7, 2, color);
        bm_fill_rect(x + 2, y - 11, 10, 9, g_pal.bg_ink);
        line(0, 0, 8, -8);
        bm_fill_circle(x, y, 2, color);
        break;
    default:
        line(-9, -9, -9, 9);
        line(-9, 9, 10, 9);
        line(-5, 3, 0, -3);
        line(0, -3, 4, 0);
        line(4, 0, 10, -7);
    }
}

uint16_t readinessColor(const capture::LiveChannelStats &ch) {
    if (ch.muted) return g_pal.text_muted;
    if (ch.state >= 3) return g_pal.alert;
    if (ch.state == 2) return g_pal.amber;
    if (ch.state == 1) return g_pal.secondary;
    return g_pal.line;
}

void formatSubLabel(int id, const capture::LiveChannelStats &ch, bool armed, char out[32]) {
    if (ch.muted) {
        snprintf(out, 32, "Muted for hunt");
        return;
    }
    const int lim = int(lroundf(ch.effectiveLimit));
    if (id == Sound) {
        if (ch.floor > 0.5f) snprintf(out, 32, "Floor %d dB", int(lroundf(ch.floor)));
        else snprintf(out, 32, "Limit +%d dB", lim);
    } else if (id == Vibration) {
        if (ch.floor >= 0.5f) snprintf(out, 32, "Floor %d mg", int(lroundf(ch.floor)));
        else snprintf(out, 32, "Limit %d mg", lim);
    } else if (id == Motion) {
        if (ch.standby && !armed) snprintf(out, 32, "Camera standby");
        else if (!armed && capture::cameraPreviewActive()) snprintf(out, 32, "Preview live");
        else snprintf(out, 32, "Limit %d%%", lim);
    } else {
        if (latestSnap.radioWarmingUp) snprintf(out, 32, "Warming up...");
        else if (ch.floor > 0.5f) snprintf(out, 32, "Jitter +/-%.1f dB", double(ch.floor));
        else snprintf(out, 32, "Limit %d dB", lim);
    }
}

void drawReading(int id, int x, int center, bool full, bool armed) {
    Trace &trace = traces[id];
    const auto &ch = latestSnap.ch[id];
    const uint16_t dotCol = readinessColor(ch);
    if (full || trace.dotColor != dotCol || trace.lastMuted != ch.muted) {
        trace.dotColor = dotCol;
        const int dx = x + 148, dy = center - 24;
        bm_fill_rect(dx - 7, dy - 7, 15, 15, g_pal.bg_ink);
        if (ch.muted) {
            bm_draw_ring(dx, dy, 5, 2, g_pal.text_muted);
        } else {
            bm_fill_circle(dx, dy, 5, dotCol);
        }
        if (!full) tab5_fb_mark_dirty(dx - 7, dy - 7, 15, 15);
    }

    int value = trace.history[head];
    if (ch.muted) value = -3;
    else if (value == Missing && id == Motion && ch.standby && !armed) value = -2;
    else if (value >= 0 && id != Radio)
        value = id == Vibration ? (value + 1) / 2 : (value + 5) / 10;

    char sub[32];
    formatSubLabel(id, ch, armed, sub);
    const bool subChanged = full || strcmp(trace.subText, sub) != 0;
    const bool valChanged = full || trace.reading != value || trace.lastState != ch.state ||
                            trace.lastMuted != ch.muted || trace.lastStandby != ch.standby;
    trace.lastState = ch.state;
    trace.lastMuted = ch.muted;
    trace.lastStandby = ch.standby;

    if (valChanged) {
        trace.reading = value;
        const int y = center + 22;
        bm_fill_rect(x, center - 12, Label - 6, 38, g_pal.bg_ink);
        if (value == -3) {
            bm_draw_string(x, center + 6, "Muted", g_pal.text_muted, g_pal.bg_ink, BM_FONT_18, BM_ALIGN_MID_LEFT);
        } else if (value == -2) {
            bm_draw_string(x, center + 6, "Tap to check", g_pal.primary, g_pal.bg_ink, BM_FONT_18, BM_ALIGN_MID_LEFT);
        } else if (value == Missing) {
            bm_fill_rect(x + 2, center + 5, 22, 3, g_pal.text_muted);
        } else {
            char text[16];
            if (id == Sound) snprintf(text, sizeof(text), "+%d", value);
            else if (id == Radio) snprintf(text, sizeof(text), "%d.%d", value / 10, value % 10);
            else snprintf(text, sizeof(text), "%d", value);
            const uint16_t fg = ch.state >= 3 ? g_pal.alert : ch.state == 2 ? g_pal.amber : g_pal.text_primary;
            const int unit = bm_text_width(signals[id].unit, BM_FONT_18);
            const auto font = bm_text_width(text, BM_FONT_40) + unit + 14 <= Label ? BM_FONT_40 : BM_FONT_24;
            bm_draw_string(x, y - bm_font_ascent(font), text, fg, g_pal.bg_ink, font);
            bm_draw_string(x + bm_text_width(text, font) + 7, y - bm_font_ascent(BM_FONT_18),
                           signals[id].unit, g_pal.text_muted, g_pal.bg_ink, BM_FONT_18);
        }
        if (!full) tab5_fb_mark_dirty(x, center - 12, Label - 6, 38);
    }

    if (subChanged) {
        snprintf(trace.subText, sizeof(trace.subText), "%s", sub);
        bm_fill_rect(x, center + 26, Label - 6, 18, g_pal.bg_ink);
        bm_draw_string(x, center + 35, sub, g_pal.text_muted, g_pal.bg_ink, BM_FONT_14, BM_ALIGN_MID_LEFT);
        if (!full) tab5_fb_mark_dirty(x, center + 26, Label - 6, 18);
    }
}

void project(Trace &trace, const Signal &signal, int id, int span, float effLimit) {
    const int factor = (id == Vibration) ? 2 : 10;
    const int threshScaled = effLimit > 0.0f ? int(lroundf(effLimit * factor)) : 0;
    int high = larger(signal.high, int(lroundf(threshScaled * 1.25f)));
    for (int16_t v : trace.history) high = larger(high, v);
    if (high <= signal.low + 1) high = signal.low + 10;
    const int scale = (Height << 16) / (high - signal.low);
    trace.threshY = threshScaled > 0
                  ? int16_t(ui_clampi(Height - ((larger(0, threshScaled - signal.low) * scale + 32768) >> 16),
                                      2, Height - 2))
                  : int16_t(-1);
    int index = head;
    int fraction = 0;
    for (int x = span; x >= 0; --x) {
        const int value = trace.history[index];
        const int prior = index == 0 ? Steps : index - 1;
        const int before = trace.history[prior];
        // Keep isolated samples visible without connecting the sides of a gap.
        const int v = value == Missing || before == Missing
                    ? (2 * fraction < span ? value : before)
                    : value + (before - value) * fraction / span;
        points[x] = v == Missing ? Gap : Height - ((larger(0, v - signal.low) * scale + 32768) >> 16);
        fraction += Steps;
        if (fraction >= span) {
            index = prior;
            fraction -= span;
        }
    }
    // Adjacent columns meet halfway along each segment, including steep changes.
    for (int x = 0; x <= span; ++x) {
        int y = points[x];
        if (y == Gap) {
            strokes[x] = {Gap, Gap};
            continue;
        }
        int left = x && points[x - 1] != Gap ? (points[x - 1] + y) / 2 : y;
        int right = x < span && points[x + 1] != Gap ? (points[x + 1] + y) / 2 : y;
        strokes[x] = {uint8_t(smaller(y, smaller(left, right))), uint8_t(larger(y, larger(left, right)))};
    }
}

void prepareGrid(Trace &trace, uint16_t color) {
    for (int row = 0; row <= Height; ++row) {
        const int horizontal = row % 8 == 0 ? (row % 16 == 0 ? 2 : 1) : 0;
        const int alpha = 8 + (Height - row) * 128 / Height;
        for (int g = 0; g < 3; ++g) {
            const int level = larger(g, horizontal);
            const auto bg = bm_blend565(color, g_pal.bg_inset, level * 24);
            trace.shades[row][g] = {bg, bm_blend565(color, bg, alpha)};
        }
    }
}

void drawGraph(Trace &trace, int x, int y, int span, uint16_t color, bool full, bool muted) {
    if (full) prepareGrid(trace, color);
    const int marker = points[span];
    const int width = span + Margin + 1;
    const int origin = x + y * g_fb_w;
    auto *pixels = bm_gfx_fb() + origin;
    const uint16_t edge = bm_blend565(color, g_pal.bg_inset, 184);
    const uint16_t glow = bm_blend565(color, g_pal.bg_inset, 64);
    const uint16_t dashCol = muted ? g_pal.text_muted : g_pal.amber;
    const int threshY = trace.threshY;
    const bool threshChanged = (threshY != trace.paintedThreshY) || (muted != trace.paintedMuted);
    bool drawMarker = false;
    // Align spans with the 32-pixel display tiles. Only repaint the changed vertical range.
    for (int start = 0; start < width; ) {
        const int end = smaller(width, start + 32 - ((x + start) & 31));
        int top = Height + Margin, bottom = -Margin;
        if (full) {
            top = -Margin;
            bottom = Height + Margin;
        } else {
            for (int i = start; i < end && i <= span; ++i) {
                const auto old = trace.painted[i], next = strokes[i];
                if (old.top == next.top && old.bottom == next.bottom) continue;
                top = smaller(top, smaller(old.top, next.top) - 3);
                bottom = larger(bottom, larger(old.bottom, next.bottom) + 3);
            }
            if (threshChanged) {
                if (trace.paintedThreshY >= 0) {
                    top = smaller(top, trace.paintedThreshY - 1);
                    bottom = larger(bottom, trace.paintedThreshY + 1);
                }
                if (threshY >= 0) {
                    top = smaller(top, threshY - 1);
                    bottom = larger(bottom, threshY + 1);
                }
            }
            if (end > span - Margin && trace.marker != marker) {
                top = smaller(top, smaller(trace.marker, marker) - Margin);
                bottom = larger(bottom, larger(trace.marker, marker) + Margin);
            }
            bottom = smaller(bottom, Height + Margin);
        }
        if (top <= bottom) {
            drawMarker |= end > span - Margin;
            for (int row = top; row <= bottom; ++row) {
                auto *dst = pixels + row * g_fb_w;
                const bool inside = row >= 0 && row <= Height;
                const Shade *shades = inside ? trace.shades[row] : nullptr;
                const bool isThreshRow = inside && threshY >= 0 && row == threshY;
                int i = start;
                for (; i < end && i <= span; ++i) {
                    const auto s = strokes[i];
                    const int d = larger(s.top - row, row - s.bottom);
                    if (d <= 3) dst[i] = d <= 0 ? color : d == 1 ? edge : glow;
                    else if (!inside) dst[i] = g_pal.bg_ink;
                    else if (isThreshRow && ((i & 15) < 9)) dst[i] = dashCol;
                    else {
                        const auto &shade = shades[grid[i]];
                        dst[i] = row > s.bottom ? shade.fill : shade.background;
                    }
                }
                for (; i < end; ++i) dst[i] = g_pal.bg_ink;
            }
            if (!full) tab5_fb_mark_dirty(x + start, y + top, end - start, bottom - top + 1);
        }
        start = end;
    }
    if (drawMarker && marker != Gap) {
        bm_fill_circle(x + span, y + marker, 4, color);
        bm_fill_circle(x + span, y + marker, 2, g_pal.text_primary);
    }
    trace.marker = marker;
    trace.paintedThreshY = int16_t(threshY);
    trace.paintedMuted = muted;
    memcpy(trace.painted, strokes, (span + 1) * sizeof(Stroke));
}

} // namespace

void ui_plots_frame(const UiRect &area, bool full, bool armed) {
    const int span = area.w - Label - 10;
    if (span < Steps || span + 1 > MaxWidth || area.h < Header + 4 * (Height + 2 * Margin + 2) ||
        area.x < 0 || area.y < 0 || area.x + area.w > g_fb_w || area.y + area.h > g_fb_h ||
        !bm_gfx_fb()) return;
    full = full || !started;
    const uint32_t now = tab5_hal_millis();
    sample(now);
    // Keep all samples. Reduce only the graph refresh rate when the screen dims.
    static uint32_t lastPaint;
    if (!full && ui_is_dimmed() && now - lastPaint < 250) return;
    lastPaint = now;
    if (full) {
        memset(grid, 0, sizeof(grid));
        for (int i = 0; i <= 32; ++i) grid[(i * span + 16) / 32] = i % 4 ? 1 : 2;
        bm_fill_rect(area.x, area.y, area.w, area.h, g_pal.bg_ink);
        drawIcon(Count, area.x + 13, area.y + 19, g_pal.primary);
        bm_draw_string(area.x + 37, area.y + 19, "SIGNAL ACTIVITY", g_pal.text_muted,
                       g_pal.bg_ink, BM_FONT_18, BM_ALIGN_MID_LEFT);
        bm_draw_string(area.x + area.w - 2, area.y + 19, "8 s", g_pal.text_muted,
                       g_pal.bg_ink, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        ui_mark_rect_dirty(area);
    }
    constexpr uint16_t kPortSources = capture::Emf | capture::Thermal | capture::Ncir | capture::Distance;
    const uint16_t portAvail = latestLive.available & kPortSources;
    const bool portTrig = (latestLive.sources & kPortSources) != 0;
    const UiTemperature units;
    char portText[48] = {};
    if (portAvail & capture::Emf) {
        if (fabsf(latestLive.emfMg - roundf(latestLive.emfMg)) >= 0.05f) {
            snprintf(portText, sizeof(portText), "Optional Port A  EMF %.1f mG", latestLive.emfMg);
        } else {
            snprintf(portText, sizeof(portText), "Optional Port A  EMF %.0f mG", latestLive.emfMg);
        }
    } else if (portAvail & capture::Thermal) {
        snprintf(portText, sizeof(portText), "Optional Port A  %.1f to %.1f %c", units.value(latestLive.coolC), units.value(latestLive.warmC), units.unit());
    } else if (portAvail & capture::Ncir) {
        snprintf(portText, sizeof(portText), "Optional Port A  %.1f %c", units.value(latestLive.spotC), units.unit());
    } else if (portAvail & capture::Distance) {
        snprintf(portText, sizeof(portText), "Optional Port A  %.0f mm", latestLive.distanceMm);
    }
    static char lastPortText[48];
    static bool lastPortTrig;
    if (full || lastPortTrig != portTrig || strcmp(portText, lastPortText) != 0) {
        const int16_t bx = area.x + 224;
        const int16_t bw = area.w - 278;
        if (!full) bm_fill_rect(bx, area.y + 2, bw, 36, g_pal.bg_ink);
        if (portText[0]) {
            bm_draw_string(bx + bw, area.y + 19, portText, portTrig ? g_pal.amber : g_pal.secondary,
                           g_pal.bg_ink, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        if (!full) tab5_fb_mark_dirty(bx, area.y + 2, bw, 36);
        strcpy(lastPortText, portText);
        lastPortTrig = portTrig;
    }
    // Sample all channels on each update. Alternate pairs of graphs during USB
    // video to limit the number of display tiles that need a transfer at once.
    static bool pair;
    const bool alternate = !full && armed && !ui_is_dimmed() && accessories::usingCamera();
    if (alternate) pair = !pair;
    for (int id = 0; id < Count; ++id) {
        if (alternate && pair != (id == Sound || id == Radio)) continue;
        const int top = area.y + Header + (area.h - Header) * id / Count;
        const int center = top + (area.h - Header) / (2 * Count);
        const auto &signal = signals[id];
        const auto &ch = latestSnap.ch[id];
        const auto color = ch.muted ? g_pal.text_muted : (ui_is_night_red() ? g_pal.primary : signal.color);
        if (full) {
            bm_hline(area.x, top, area.w, g_pal.line);
            drawIcon(id, area.x + 13, center - 24, color);
            bm_draw_string(area.x + 31, center - 24, signal.name, g_pal.text_muted,
                           g_pal.bg_ink, BM_FONT_18, BM_ALIGN_MID_LEFT);
        }
        drawReading(id, area.x + 2, center, full, armed);
        project(traces[id], signal, id, span, ch.effectiveLimit);
        drawGraph(traces[id], area.x + Label, center - Height / 2, span, color, full, ch.muted);
    }
}

bool ui_plots_touch(const UiRect &area, const tab5_touch_state_t *touch, bool armed) {
    if (armed || !touch) return false;
    const int rowH = (area.h - Header) / Count;
    const int motionTop = area.y + Header + (area.h - Header) * Motion / Count;
    const UiRect motionRow = {area.x, int16_t(motionTop), area.w, int16_t(rowH)};
    if (ui_rect_tapped(motionRow, touch, 0)) {
        capture::requestCameraPreview(true);
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
        return true;
    }
    return false;
}
