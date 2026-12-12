/** @file ui_wireless.cpp
 * RF & Drain compares the strongest Wi-Fi signal with the baseline.
 */

#include "ui_common.h"
#include "tab5_capture.h"

namespace {
struct Layout {
    UiRect radio, power, chip;
    UiRect lock, antenna, scan;
};

Layout layout(bool portrait) {
    if (portrait) {
        return {{16, 94, 688, 524}, {16, 632, 688, 268}, {16, 914, 688, 268},
                {36, 462, 318, 62}, {366, 462, 318, 62}, {36, 536, 648, 62}};
    }
    return {{16, 94, 688, 610}, {720, 94, 544, 298}, {720, 406, 544, 298},
            {36, 548, 318, 62}, {366, 548, 318, 62}, {36, 622, 648, 62}};
}

struct Trace {
    bool valid;
    int16_t x, y;
    int value, detail;
};

struct Readings {
    Trace radio, power, chip;
    int signalBase, powerBase, chipBase;
    bool locked, external, scanning;
    uint32_t lastSample;
};

Readings readings;

void label(int x, int y, const char* text, uint16_t color, BmFontId font, bool right = false) {
    bm_draw_string(x, y, text, color, g_pal.bg_panel, font, right ? BM_ALIGN_MID_RIGHT : BM_ALIGN_MID_LEFT);
}

UiRect plot(const UiRect& panel, bool radio) {
    return {(int16_t)(panel.x + 20), (int16_t)(panel.y + 122), (int16_t)(panel.w - 40),
            (int16_t)(panel.h - (radio ? 292 : 142))};
}

// Restore only the columns ahead of the newest reading.
void grid(const UiRect& box, int offset, int width) {
    const int x = box.x + offset, y = box.y + 1;
    const int height = box.h - 2;
    uint16_t line = bm_blend565(g_pal.primary, g_pal.bg_inset, 28);
    bm_fill_rect(x, y, width, height, g_pal.bg_inset);
    for (int row = 1; row < 6; ++row) bm_hline(x, y + row * height / 6, width, line);
    for (int col = 1; col < 10; ++col) {
        int cx = box.x + col * box.w / 10;
        if (cx >= x && cx < x + width) bm_vline(cx, y, height, line);
    }
}

void sample(const UiRect& box, Trace& trace, bool valid, float fraction, uint16_t color, bool reset) {
    if (reset || valid != trace.valid) {
        trace.valid = valid;
        trace.x = 0;
        ui_draw_inset(box, 2);
        if (valid) grid(box, 1, box.w - 2);
        else bm_draw_string(box.x + box.w / 2, box.y + box.h / 2, "Waiting for data",
                            g_pal.text_muted, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_CENTER);
        ui_mark_rect_dirty(box);
    }
    if (!valid) return;
    int x = trace.x + 2;
    if (x >= box.w - 2) x = 2;
    int y = box.y + box.h - 8 - (int)(ui_clampf(fraction, 0, 1) * (box.h - 16));
    int width = box.w - 1 - x;
    if (width > 12) width = 12;
    grid(box, x, width);
    if (width > 4) bm_vline(box.x + x + 4, box.y + 1, box.h - 2, color);
    if (x > 2) bm_draw_thick_line(box.x + trace.x, trace.y, box.x + x, y, 1, color);
    else bm_fill_circle(box.x + x, y, 1, color);
    tab5_fb_mark_dirty(box.x + (x > 2 ? x - 3 : 0), box.y, width + 3, box.h);
    trace.x = x;
    trace.y = y;
}

void header(const UiRect& panel, const char* title, const char* detail,
            const char* value, const char* delta, uint16_t color) {
    const int x = panel.x + 20, right = panel.x + panel.w - 20;
    bm_fill_rect(x, panel.y + 12, right - x, 104, g_pal.bg_panel);
    label(x, panel.y + 32, title, g_pal.text_primary, BM_FONT_24);
    label(right, panel.y + 32, detail, g_pal.text_muted, BM_FONT_18, true);
    label(x, panel.y + 82, value, color, BM_FONT_40);
    label(right, panel.y + 84, delta, g_pal.text_muted, BM_FONT_18, true);
    tab5_fb_mark_dirty(x, panel.y + 12, right - x, 104);
}

void controls(const Layout& l, bool locked, bool external, bool scanning, bool redraw) {
    if (redraw || locked != readings.locked) {
        ui_draw_button(l.lock, locked ? "Reset baseline" : "Lock baseline",
                       g_pal.primary, g_pal.text_dark, false, BM_FONT_18, 6);
        ui_mark_rect_dirty(l.lock);
    }
    if (redraw || external != readings.external) {
        ui_draw_pill(l.antenna, external ? "External MMCX" : "Internal 3D", g_pal.primary, external, BM_FONT_18, 6);
        ui_mark_rect_dirty(l.antenna);
    }
    if (redraw || scanning != readings.scanning) {
        ui_draw_pill(l.scan, scanning ? "Scanning" : "Rescan 2.4 GHz", g_pal.secondary, scanning, BM_FONT_18, 6);
        ui_mark_rect_dirty(l.scan);
    }
    readings.locked = locked;
    readings.external = external;
    readings.scanning = scanning;
}
} // namespace

void ui_rf_init(void) {
    readings = {};
}

void ui_rf_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    (void)dt_sec;
    const Layout l = layout(ui_is_portrait());
    const bool reset = ui_rect_tapped(l.lock, touch, 4);
    const bool antenna = ui_rect_tapped(l.antenna, touch, 4);
    const bool rescan = ui_rect_tapped(l.scan, touch, 4);
    const uint32_t now = tab5_hal_millis();
    if (!full_redraw && !reset && !antenna && !rescan && now - readings.lastSample < 100u) return;
    readings.lastSample = now;

    const auto* wireless = tab5_wireless_get_state();
    const auto* power = tab5_power_get_state();
    const auto* imu = tab5_imu_get_state();
    const auto current = capture::live();
    const bool wifi = (current.available & capture::Wifi) && wireless && !wireless->using_fallback_demo &&
                      wireless->wifi_count && wireless->wifi_list[0].rssi < 0;
    const bool ble = current.available & capture::Ble;
    const bool powered = power && power->ina226_available && isfinite(power->power_mw) && isfinite(power->battery_voltage_v);
    const bool temp = imu && imu->available && isfinite(imu->temp_c);
    const int signal = wifi ? wireless->wifi_list[0].rssi : 0;
    const int mw = powered ? (int)lroundf(fabsf(power->power_mw)) : 0;
    const int volts = powered ? (int)lroundf(power->battery_voltage_v * 100) : 0;
    const int chip = temp ? (int)lroundf(imu->temp_c * 10) : 0;
    bool external = wireless && wireless->external_antenna;
    bool scanning = wireless && (wireless->wifi_scanning || wireless->ble_scanning);

    if (antenna) {
        external = !external;
        tab5_wireless_set_external_antenna(external);
        tab5_audio_play_tone(external ? 784 : 587, 60);
    }
    if ((rescan || antenna) && !scanning) {
        tab5_wireless_trigger_full_scan();
        scanning = true;
        if (!antenna) tab5_audio_play_tone(988, 70);
    }
    if (reset) {
        if (wifi) tab5_ghost_lock_baselines();
        tab5_audio_play_tone(880, 75);
    }

    if (full_redraw) {
        ui_draw_panel(l.radio, g_pal.primary);
        ui_draw_panel(l.power, g_pal.amber);
        ui_draw_panel(l.chip, g_pal.secondary);
    }
    bool locked = (readings.locked || reset) && wifi && !antenna;
    controls(l, locked, external, scanning, full_redraw);

    Trace& rf = readings.radio;
    Trace& p = readings.power;
    Trace& t = readings.chip;
    if (reset || antenna || !rf.valid) readings.signalBase = signal;
    if (reset || !p.valid) readings.powerBase = mw;
    if (reset || !t.valid) readings.chipBase = chip;
    const int delta = abs(signal - readings.signalBase);
    const int counts = (wifi ? current.wifiCount : 0) * 256 + (ble ? current.bleCount : 0);
    const bool update = full_redraw || reset;
    char value[32], detail[48], change[32];
    if (update || antenna || rf.valid != wifi || rf.value != delta || rf.detail != counts) {
        char wc[8] = "--", bc[8] = "--";
        if (wifi) snprintf(wc, sizeof(wc), "%u", (unsigned)current.wifiCount);
        if (ble) snprintf(bc, sizeof(bc), "%u", (unsigned)current.bleCount);
        snprintf(detail, sizeof(detail), "Wi-Fi  %s      BLE  %s", wc, bc);
        snprintf(value, sizeof(value), "%d dB", delta);
        snprintf(change, sizeof(change), "Baseline  %d dBm", readings.signalBase);
        header(l.radio, "Wi-Fi signal change", detail, wifi ? value : "-- dB",
               wifi ? change : "No Wi-Fi reading", g_pal.primary);
        rf.value = delta;
        rf.detail = counts;
    }
    if (update || powered != p.valid || p.value != mw || p.detail != volts) {
        snprintf(detail, sizeof(detail), "%.2f V", volts / 100.0);
        snprintf(value, sizeof(value), "%d mW", mw);
        snprintf(change, sizeof(change), "%+d mW", mw - readings.powerBase);
        header(l.power, "Power drain", powered ? detail : "No reading", powered ? value : "-- mW",
               powered ? change : "", g_pal.amber);
        p.value = mw;
        p.detail = volts;
    }
    if (update || temp != t.valid || t.value != chip) {
        snprintf(value, sizeof(value), "%.1f C", chip / 10.0);
        snprintf(detail, sizeof(detail), "%.1f F", chip * 0.18 + 32);
        snprintf(change, sizeof(change), "%+.1f C", (chip - readings.chipBase) / 10.0);
        header(l.chip, "Chip temperature", temp ? detail : "No reading", temp ? value : "-- C",
               temp ? change : "", g_pal.secondary);
        t.value = chip;
    }
    sample(plot(l.radio, true), rf, wifi, delta / 30.0f, delta >= 6 ? g_pal.amber : g_pal.primary, update || antenna);
    sample(plot(l.power, false), p, powered, mw / 10000.0f, g_pal.amber, update);
    sample(plot(l.chip, false), t, temp, chip / 700.0f, g_pal.secondary, update);
}
