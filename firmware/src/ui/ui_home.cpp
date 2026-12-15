/**
 * @file ui_home.cpp
 * @brief Manual PKE meter. The original serial command selects this screen.
 */

#include "ui_trace.h"

struct PkeLayout {
    UiRect history, meter;
    UiRect hold, zero, spike, geiger, port;
};

static PkeLayout get_pke_layout() {
    if (ui_is_portrait()) {
        return {
            {16, 96, 688, 524}, {16, 636, 688, 540},
            {36, 916, 318, 72}, {366, 916, 318, 72},
            {36, 1000, 318, 72}, {366, 1000, 318, 72},
            {36, 1084, 648, 70}
        };
    }
    return {
        {18, 96, 772, 606}, {806, 96, 456, 606},
        {826, 418, 202, 80}, {1040, 418, 202, 80},
        {826, 510, 202, 80}, {1040, 510, 202, 80},
        {826, 602, 416, 78}
    };
}

static constexpr int kSamples = 200;
static constexpr uint32_t kSampleMs = 40;
static const char* const kSensors[] = {"SOUND", "VIBRATION", "MOTION", "RADIO"};
static const Tab5ScreenId kScreens[] = {
    TAB5_SCREEN_EVP, TAB5_SCREEN_SEISMO, TAB5_SCREEN_CAMERA, TAB5_SCREEN_RF
};

struct Reading {
    int value[5]; // Sound, vibration, motion, radio change in tenths of a dB, and PKE. A gap is -1.
    int level, field;
    bool test;
};

static Reading s_reading;
static int16_t s_samples[5][kSamples];
static bool s_test_samples[kSamples];
static int s_test_count;
static int s_next, s_peak;
static uint32_t s_last_sample, s_next_click, s_test_start;
static bool s_hold, s_geiger_enabled, s_spike;

static void clear_history() {
    memset(s_samples, -1, sizeof(s_samples));
    memset(s_test_samples, 0, sizeof(s_test_samples));
    s_next = s_test_count = 0;
}

void ui_home_init(void) {
    clear_history();
    s_peak = 0;
    s_last_sample = s_next_click = 0;
    s_geiger_enabled = s_hold = s_spike = false;
}

static Reading read_meter() {
    auto* gs = tab5_ghost_get_sensors();
    auto* gr = tab5_grove_ghost_get_state();
    auto* audio = tab5_audio_get_state();
    auto* cam = tab5_camera_get_state();
    auto* imu = tab5_imu_get_state();
    static tab5_wireless_state_t radio_snap;
    const bool has_radio = tab5_wireless_copy_state(&radio_snap);
    const auto* radio = has_radio ? &radio_snap : tab5_wireless_get_state();
    bool field = gr && gr->live_hw_connected && (gr->detected_i2c_mask & 1u);
    bool test = s_spike || (gr && (gr->sim_enabled || (!field && gr->emf_mag_ut > 0)));
    Reading result;
    result.value[0] = audio && audio->mic_available && !audio->playing_tone ? (int)(audio->mic_db + 0.5f) : -1;
    result.value[1] = gs && imu && imu->available ? (int)(gs->vibration_mg + 0.5f) : -1;
    result.value[2] = cam && cam->sensor_detected && cam->streaming_live && cam->frame_count ?
                      (int)(tab5_camera_get_motion_score() + 0.5f) : -1;
    result.value[3] = gs && radio && !radio->using_fallback_demo && radio->wifi_count && gs->rf_baseline_locked ?
                      (int)(gs->rf_disturbance_db * 10 + 0.5f) : -1;
    result.value[4] = gs ? (int)(gs->pke_index_0_100 + 0.5f) : -1;
    result.level = gs ? ui_clampi(gs->kii_level_0_5, 0, 5) : 0;
    result.field = gr && (field || test) ? (int)(gr->emf_delta_mg * 10 + 0.5f) : -1;
    result.test = test;
    return result;
}

static uint16_t trace_color(int i) {
    if (i == 0) return g_pal.secondary;
    if (i == 1) return g_pal.amber;
    if (i == 3 && !ui_is_night_red()) return BM_RGB565(194, 161, 255);
    return g_pal.primary;
}

static UiRect sensor_row(const UiRect& history, int i) {
    int16_t h = (history.h - 66) / 4;
    return { (int16_t)(history.x + 12), (int16_t)(history.y + 56 + i * h),
             (int16_t)(history.w - 24), h };
}

static UiRect trace_rect(const PkeLayout& l, int i) {
    if (i == 4) {
        const auto& p = l.meter;
        return { (int16_t)(p.x + 20), (int16_t)(p.y + 164), (int16_t)(p.w - 40),
                 (int16_t)(l.hold.y - p.y - 182) };
    }
    UiRect r = sensor_row(l.history, i);
    return { (int16_t)(r.x + 182), (int16_t)(r.y + 10), (int16_t)(r.w - 196), (int16_t)(r.h - 20) };
}

static void draw_grid(const UiRect& r, int x, int w) {
    uint16_t grid = bm_blend565(g_pal.line, g_pal.bg_inset, 130);
    bm_fill_rect(x, r.y, w, r.h, g_pal.bg_inset);
    for (int i = 1; i < 4; ++i) bm_hline(x, r.y + i * r.h / 4, w, grid);
    for (int i = 0; i < 16; ++i) {
        int gx = r.x + r.w * i / 16;
        if (gx >= x && gx < x + w) bm_vline(gx, r.y, r.h, grid);
    }
}

static int trace_y(const UiRect& r, int i, int value) {
    static constexpr int ranges[] = {72, 150, 100, 300, 100};
    if (i == 0) value -= 28;
    float ratio = ui_clampf((float)value / ranges[i], 0, 1);
    return r.y + r.h - 8 - (int)(ratio * (r.h - 16));
}

static int trace_x(const UiRect& r, int sample) {
    return r.x + 2 + (r.w - 4) * sample / kSamples;
}

static void draw_segment(const UiRect& r, int i, int sample) {
    if (sample == 0 || sample == s_next) return;
    int a = s_samples[i][sample - 1], b = s_samples[i][sample];
    if (a < 0 || b < 0) return;
    bool test = i >= 3 && (s_test_samples[sample - 1] || s_test_samples[sample]);
    bm_draw_thick_line(trace_x(r, sample - 1), trace_y(r, i, a),
                       trace_x(r, sample), trace_y(r, i, b), 1, test ? g_pal.amber : trace_color(i));
}

// A full redraw restores the same samples after a rotation or a theme change.
static void draw_trace(const UiRect& r, int i, bool full) {
    int sample = (s_next + kSamples - 1) % kSamples;
    int x = trace_x(r, sample);
    int limit = r.x + r.w;
    if (full) {
        draw_grid(r, r.x, r.w);
        ui_mark_rect_dirty(r);
        for (int n = 1; n < kSamples; ++n) draw_segment(r, i, n);
    } else {
        int width = limit - x < 12 ? limit - x : 12;
        draw_grid(r, x, width);
        draw_segment(r, i, sample);
        tab5_fb_mark_dirty(x - 6, r.y, 20, r.h);
    }
    if (sample + 1 < kSamples && x + 5 < limit) bm_vline(x + 5, r.y, r.h, g_pal.text_muted);
}

static void draw_value(const UiRect& r, int i, int value) {
    char text[28];
    if (value < 0) snprintf(text, sizeof(text), "%s", i == 2 ? "Camera idle" : "No data");
    else if (i == 3) snprintf(text, sizeof(text), "%d.%d dB", value / 10, value % 10);
    else snprintf(text, sizeof(text), "%d %s", value, i == 0 ? "dB" : (i == 1 ? "mg" : "%"));
    int y = r.y + r.h / 2 + 18;
    bm_fill_rect(r.x + 8, y - 22, 162, 44, g_pal.bg_panel);
    bm_draw_string(r.x + 8, y, text, value < 0 ? g_pal.text_muted : g_pal.text_primary, g_pal.bg_panel,
                   value < 0 ? BM_FONT_18 : BM_FONT_24, BM_ALIGN_MID_LEFT);
    tab5_fb_mark_dirty(r.x + 8, y - 22, 162, 44);
}

static void draw_readout(const UiRect& p) {
    const int x = p.x + 20, w = p.w - 40;
    bm_fill_rect(x, p.y + 12, w, 140, g_pal.bg_panel);
    bm_draw_string(x, p.y + 32, "SIGNAL LEVEL", g_pal.text_primary, g_pal.bg_panel,
                   BM_FONT_24, BM_ALIGN_MID_LEFT);
    const char* status = s_reading.test ? (s_hold ? "Test on hold" : "Test signal")
                       : s_hold         ? "Hold"
                       : s_reading.field < 0 ? "4 built-in sensors live"
                                             : "4 built-in + Port A";
    bm_draw_string(x + w, p.y + 32, status, s_reading.test ? g_pal.amber : g_pal.primary,
                   g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    char text[28];
    snprintf(text, sizeof(text), "%d", s_reading.value[4]);
    bm_draw_string(x, p.y + 88, s_reading.value[4] < 0 ? "--" : text, g_pal.primary, g_pal.bg_panel,
                   BM_FONT_40, BM_ALIGN_MID_LEFT);
    bm_draw_string(x + 96, p.y + 94, "/ 100", g_pal.text_muted, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);
    snprintf(text, sizeof(text), "Peak  %d", s_peak);
    bm_draw_string(x + w, p.y + 92, text, g_pal.text_primary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    const uint16_t kii_day[] = {KII_LED_1_GREEN, KII_LED_2_LIME, KII_LED_3_YELLOW, KII_LED_4_ORANGE, KII_LED_5_RED};
    const uint16_t kii_night[] = {g_pal.secondary, g_pal.secondary, g_pal.primary, g_pal.amber, g_pal.alert};
    const uint16_t* colors = ui_is_night_red() ? kii_night : kii_day;
    for (int i = 0; i < 5; ++i) {
        int step = (w + 8) / 5;
        uint16_t color = i < s_reading.level ? colors[i] : bm_blend565(colors[i], g_pal.bg_track, 38);
        bm_fill_round_rect(x + step * i, p.y + 128, step - 8, 20, 3, color);
    }
    tab5_fb_mark_dirty(x, p.y + 12, w, 140);
}

static void draw_controls(const PkeLayout& l) {
    ui_draw_pill(l.hold, s_hold ? "Resume" : "Hold", g_pal.primary, s_hold);
    ui_draw_pill(l.zero, "Zero", g_pal.primary, false);
    ui_draw_pill(l.spike, "Test spike", g_pal.amber, s_spike);
    ui_draw_pill(l.geiger, s_geiger_enabled ? "Geiger on" : "Geiger off", g_pal.primary, s_geiger_enabled);
    tab5_fb_mark_dirty(l.hold.x, l.hold.y, l.port.w, l.spike.y + l.spike.h - l.hold.y);
}

static void draw_port(const UiRect& r) {
    char label[56];
    int mg = s_reading.field;
    if (mg < 0) snprintf(label, sizeof(label), "Optional Port A: empty");
    else snprintf(label, sizeof(label), "Optional Port A   %s   %d.%d mG",
                  s_reading.test ? "Test" : "EMF", mg / 10, mg % 10);
    ui_draw_pill(r, label, g_pal.primary, false);
    ui_mark_rect_dirty(r);
}

void ui_home_update(const tab5_touch_state_t* touch, float, bool full_redraw) {
    const auto l = get_pke_layout();
    uint32_t now = tab5_hal_millis();
    bool old_spike = s_spike;
    bool had_test = s_test_count > 0;
    if (now - s_test_start >= 3500u) s_spike = false;
    for (int i = 0; i < 4; ++i) {
        if (ui_rect_tapped(sensor_row(l.history, i), touch, 0)) {
            ui_navigate(kScreens[i]);
            return;
        }
    }

    bool controls = true;
    if (ui_rect_tapped(l.port, touch)) {
        ui_navigate(TAB5_SCREEN_GROVE);
        return;
    } else if (ui_rect_tapped(l.hold, touch)) {
        s_hold = !s_hold;
        if (!s_hold) s_last_sample = now;
    } else if (ui_rect_tapped(l.zero, touch)) {
        tab5_ghost_lock_baselines();
        tab5_grove_ghost_tare_emf();
        tab5_audio_play_tone(784, 55);
        s_hold = false;
        s_peak = 0;
    } else if (ui_rect_tapped(l.spike, touch)) {
        s_spike = true;
        s_hold = false;
        s_test_start = now;
        tab5_grove_ghost_trigger_sim_spike();
    } else if (ui_rect_tapped(l.geiger, touch)) {
        s_geiger_enabled = !s_geiger_enabled;
        s_next_click = now;
    } else {
        controls = old_spike != s_spike;
    }

    if (full_redraw) {
        const auto& p = l.history;
        ui_draw_panel(p, g_pal.primary);
        bm_draw_string(p.x + 20, p.y + 32, "SENSOR HISTORY", g_pal.text_primary, g_pal.bg_panel,
                       BM_FONT_24, BM_ALIGN_MID_LEFT);
        bm_draw_string(p.x + p.w - 20, p.y + 32, "8 s", g_pal.text_muted, g_pal.bg_panel,
                       BM_FONT_18, BM_ALIGN_MID_RIGHT);
        for (int i = 0; i < 4; ++i) {
            UiRect r = sensor_row(p, i);
            bm_hline(r.x + 8, r.y, r.w - 16, g_pal.line);
            const TraceIcon icons[] = {TraceIcon::Mic, TraceIcon::Pke, TraceIcon::Camera, TraceIcon::Radio};
            ui_trace_icon(icons[i], r.x + 20, r.y + r.h / 2 - 19, trace_color(i), g_pal.bg_panel);
            bm_draw_string(r.x + 44, r.y + r.h / 2 - 19, kSensors[i], trace_color(i), g_pal.bg_panel,
                           BM_FONT_18, BM_ALIGN_MID_LEFT);
        }
        ui_draw_panel(l.meter, g_pal.primary);
    }
    if (full_redraw || controls) draw_controls(l);
    bool sample = !s_hold && (now - s_last_sample >= kSampleMs || full_redraw || controls);
    if (!sample && !full_redraw && !controls) return;

    Reading previous = s_reading;
    if (sample) {
        // Start a new sweep after an interruption. Keep the normal sweep at 25 Hz.
        if (now - s_last_sample > kSampleMs * 3) {
            clear_history();
            full_redraw = true;
            s_last_sample = now;
        } else if (now - s_last_sample >= kSampleMs) {
            s_last_sample += kSampleMs;
        } else {
            s_last_sample = now;
        }
        s_reading = read_meter();
        if (!s_reading.test && s_reading.value[4] > s_peak) s_peak = s_reading.value[4];
        s_test_count += int(s_reading.test) - int(s_test_samples[s_next]);
        s_test_samples[s_next] = s_reading.test;
        for (int i = 0; i < 5; ++i) s_samples[i][s_next] = s_reading.value[i];
        s_next = (s_next + 1) % kSamples;
        if (s_geiger_enabled && s_reading.level > 0 && (int32_t)(now - s_next_click) >= 0) {
            static constexpr int periods[] = {0, 1100, 560, 310, 175, 95};
            tab5_ghost_play_geiger_click(s_reading.level);
            s_next_click = now + periods[s_reading.level];
        }
    }
    if (full_redraw || had_test != (s_test_count > 0)) {
        int x = l.history.x + l.history.w - 90;
        bm_fill_rect(x - 250, l.history.y + 10, 250, 40, g_pal.bg_panel);
        if (s_test_count) {
            bm_draw_string(x, l.history.y + 32, "Includes test data", g_pal.amber,
                           g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        tab5_fb_mark_dirty(x - 250, l.history.y + 10, 250, 40);
    }
    for (int i = 0; i < 5; ++i) {
        if (i < 4 && (full_redraw || previous.value[i] != s_reading.value[i])) {
            draw_value(sensor_row(l.history, i), i, s_reading.value[i]);
        }
        if (full_redraw || sample) draw_trace(trace_rect(l, i), i, full_redraw);
    }
    if (full_redraw || controls || previous.test != s_reading.test ||
        previous.level != s_reading.level || previous.value[4] != s_reading.value[4]) draw_readout(l.meter);
    if (full_redraw || previous.test != s_reading.test || previous.field != s_reading.field) draw_port(l.port);
}
