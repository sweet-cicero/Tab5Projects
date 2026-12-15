/**
 * @file ui_imu.cpp
 * @brief Music Box vibration graph and trigger controls.
 */

#include "ui_trace.h"
#include "tab5_capture.h"

enum MusicBoxState { MBOX_DISARMED, MBOX_COUNTDOWN, MBOX_ARMED, MBOX_TRIGGERED };

static constexpr int kThreshMg[] = { 18, 45, 110 };
static const char* const kSensNames[] = { "Light", "Medium", "Heavy" };
static MusicBoxState s_mbox_state;
static int s_sens_idx;
static float s_state_timer;
static uint32_t s_trigger_count;
static int16_t s_wiper_x, s_prev_trace_y;
static int s_drawn_mg, s_drawn_peak;

struct SeismoLayout {
    UiRect graph, plot, controls;
    UiRect levels[3];
    UiRect arm, chime, reset;
};

static SeismoLayout get_seismo_layout() {
    if (ui_is_portrait()) {
        return {
            {16, 96, 688, 524}, {36, 158, 648, 344}, {16, 636, 688, 540},
            {{36, 810, 208, 84}, {256, 810, 208, 84}, {476, 810, 208, 84}},
            {36, 976, 648, 92}, {36, 1082, 318, 72}, {366, 1082, 318, 72}
        };
    }
    return {
        {18, 96, 772, 606}, {38, 158, 732, 416}, {806, 96, 456, 606},
        {{826, 302, 130, 92}, {968, 302, 132, 92}, {1112, 302, 130, 92}},
        {826, 494, 416, 96}, {826, 604, 202, 76}, {1040, 604, 202, 76}
    };
}

void ui_seismo_init(void) {
    s_mbox_state = MBOX_DISARMED;
    s_sens_idx = 1;
    s_state_timer = 0;
    s_trigger_count = 0;
    s_wiper_x = 0;
    s_drawn_mg = s_drawn_peak = -1;
}

static int16_t graph_y(const UiRect& plot, float mg) {
    return plot.y + plot.h - 12 - (int16_t)(ui_clampf(mg / 150.f, 0, 1) * (plot.h - 24));
}

// Use the same grid origin for a full redraw and a narrow strip.
static void draw_grid(const UiRect& plot, int x, int w) {
    uint16_t grid = bm_blend565(g_pal.line, g_pal.bg_inset, 130);
    bm_fill_rect(x, plot.y + 4, w, plot.h - 8, g_pal.bg_inset);
    for (int mg = 0; mg <= 150; mg += 25) {
        bm_hline(x, graph_y(plot, mg), w, grid);
    }
    int y = graph_y(plot, kThreshMg[s_sens_idx]);
    for (int i = x; i < x + w; ++i) {
        if ((i - plot.x) % 48 == 0) bm_vline(i, plot.y + 4, plot.h - 8, grid);
        if ((i - plot.x) % 16 < 10) bm_hline(i, y, 1, g_pal.primary);
    }
}

static void step_graph(const UiRect& plot, float mg) {
    int x = plot.x + 4 + s_wiper_x;
    int y = graph_y(plot, mg);
    int left = plot.w - 8 - s_wiper_x;
    draw_grid(plot, x, left < 10 ? left : 10);
    if (s_wiper_x) {
        bm_draw_thick_line(x - 2, s_prev_trace_y, x, y, 1, g_pal.amber);
    }
    if (left > 4) bm_vline(x + 4, plot.y + 4, plot.h - 8, g_pal.text_muted);
    tab5_fb_mark_dirty(x - 4, plot.y + 3, 14, plot.h - 6);
    s_prev_trace_y = y;
    s_wiper_x = left > 2 ? s_wiper_x + 2 : 0;
}

static void draw_metric(const UiRect& graph, int index, const char* value, uint16_t color) {
    int w = (graph.w - 40) / 3;
    UiRect r = { (int16_t)(graph.x + 20 + index * w), (int16_t)(graph.y + graph.h - 74),
                 (int16_t)(w - 2), 56 };
    bm_fill_rect(r.x, r.y, r.w, r.h, g_pal.bg_panel);
    BmFontId font = bm_text_width(value, BM_FONT_40) < r.w ? BM_FONT_40 : BM_FONT_24;
    bm_draw_string(r.x + r.w / 2, r.y + 24, value, color, g_pal.bg_panel, font, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(r);
}

static void draw_levels(const SeismoLayout& l) {
    for (int i = 0; i < 3; ++i) {
        const UiRect& r = l.levels[i];
        bool active = s_sens_idx == i;
        uint16_t bg = active ? g_pal.primary : g_pal.bg_elevated;
        uint16_t fg = active ? g_pal.text_dark : g_pal.text_primary;
        bm_draw_card(r.x, r.y, r.w, r.h, 3, bg, active ? bg : g_pal.line);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2 - 15, kSensNames[i], fg, bg,
                       BM_FONT_18, BM_ALIGN_MID_CENTER);
        char value[16];
        snprintf(value, sizeof(value), "%d mg", kThreshMg[i]);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2 + 14, value, fg, bg,
                       BM_FONT_18, BM_ALIGN_MID_CENTER);
        ui_mark_rect_dirty(r);
    }
}

static void draw_trigger(const SeismoLayout& l, bool available, bool sd_busy) {
    const UiRect& panel = l.controls;
    const char* button = "Arm music box";
    const char* state = "Ready";
    uint16_t color = g_pal.primary;
    char countdown[20];
    const bool enabled = available && (s_mbox_state != MBOX_DISARMED || !sd_busy);
    if (!available) {
        button = "Sensor unavailable";
        state = "Offline";
        color = g_pal.text_muted;
    } else if (s_mbox_state == MBOX_DISARMED && sd_busy) {
        button = capture::active() ? "Capture in progress" : "Card busy";
        state = "Busy";
        color = g_pal.text_muted;
    } else if (s_mbox_state == MBOX_COUNTDOWN) {
        snprintf(countdown, sizeof(countdown), "Arms in %d s", (int)ceilf(s_state_timer));
        button = "Cancel";
        state = countdown;
        color = g_pal.amber;
    } else if (s_mbox_state != MBOX_DISARMED) {
        button = "Disarm";
        state = s_mbox_state == MBOX_TRIGGERED ? "Triggered" : "Armed";
        color = s_mbox_state == MBOX_TRIGGERED ? g_pal.amber : g_pal.secondary;
    }
    UiRect r = { (int16_t)(panel.x + panel.w - 246), (int16_t)(panel.y + 10), 226, 44 };
    bm_fill_rect(r.x, r.y, r.w, r.h, g_pal.bg_panel);
    bm_draw_string(r.x + r.w, r.y + 22, state, color, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(r);
    ui_draw_button(l.arm, button, enabled ? color : g_pal.bg_track,
                   enabled ? g_pal.text_dark : g_pal.text_muted, BM_FONT_24);
    ui_mark_rect_dirty(l.arm);
}

void ui_seismo_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const SeismoLayout l = get_seismo_layout();
    const auto* gs = tab5_ghost_get_sensors();
    const auto* imu = tab5_imu_get_state();
    const auto* cam = tab5_camera_get_state();
    bool available = gs && imu && imu->available;
    float mg = available ? gs->vibration_mg : 0;
    int value = available ? (int)(mg + 0.5f) : -1;
    int peak = available ? (int)(gs->peak_vibration_mg + 0.5f) : -1;
    // The HAL peak decays. Hold the highest reading until the user resets the peak.
    if (available && s_drawn_peak > peak) peak = s_drawn_peak;
    int old_level = s_sens_idx;
    int old_sec = (int)ceilf(s_state_timer);
    auto old_state = s_mbox_state;
    uint32_t old_count = s_trigger_count;
    bool sensor_changed = available != (s_drawn_mg >= 0);

    for (int i = 0; i < 3; ++i) {
        if (ui_rect_tapped(l.levels[i], touch)) {
            s_sens_idx = i;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
            break;
        }
    }

    const bool sd_busy = capture::active() || capture::status().loading;
    static bool s_last_sd_busy;
    bool busy_changed = sd_busy != s_last_sd_busy;
    s_last_sd_busy = sd_busy;

    if (!available) {
        s_mbox_state = MBOX_DISARMED;
        s_state_timer = 0;
    } else if (ui_rect_tapped(l.arm, touch) && (s_mbox_state != MBOX_DISARMED || !sd_busy)) {
        bool arm = s_mbox_state == MBOX_DISARMED;
        s_mbox_state = arm ? MBOX_COUNTDOWN : MBOX_DISARMED;
        s_state_timer = arm ? 3.f : 0.f;
        tab5_audio_play_tone(arm ? 660 : 392, 70);
    } else if (s_mbox_state == MBOX_COUNTDOWN || s_mbox_state == MBOX_TRIGGERED) {
        s_state_timer -= dt_sec;
        if (s_state_timer <= 0) {
            if (s_mbox_state == MBOX_COUNTDOWN) tab5_audio_play_tone(880, 90);
            s_mbox_state = MBOX_ARMED;
            s_state_timer = 0;
        } else if (s_mbox_state == MBOX_COUNTDOWN && (int)ceilf(s_state_timer) != old_sec) {
            tab5_audio_play_tone(587, 55);
        }
    } else if (s_mbox_state == MBOX_ARMED && mg >= kThreshMg[s_sens_idx]) {
        s_mbox_state = MBOX_TRIGGERED;
        s_state_timer = 3.6f;
        ++s_trigger_count;
        tab5_ghost_play_music_box();
        if (!sd_busy && cam && cam->sensor_detected) tab5_camera_trigger_evidence_snap("MUSIC_BOX");
    }

    if (ui_rect_tapped(l.chime, touch)) tab5_ghost_play_music_box();
    if (ui_rect_tapped(l.reset, touch)) {
        tab5_ghost_lock_baselines();
        s_trigger_count = 0;
        peak = value;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    if (full_redraw) {
        const auto& g = l.graph;
        ui_draw_panel(g, g_pal.amber);
        ui_trace_icon(TraceIcon::Pke, g.x + 34, g.y + 32, g_pal.amber, g_pal.bg_panel);
        bm_draw_string(g.x + 60, g.y + 32, "VIBRATION", g_pal.text_primary, g_pal.bg_panel,
                       BM_FONT_24, BM_ALIGN_MID_LEFT);
        bm_draw_string(g.x + g.w - 20, g.y + 32, "0 - 150 mg", g_pal.text_muted, g_pal.bg_panel,
                       BM_FONT_18, BM_ALIGN_MID_RIGHT);
        const char* labels[] = {"Now", "Peak", "Triggers"};
        for (int i = 0; i < 3; ++i) {
            bm_draw_string(g.x + 20 + (g.w - 40) / 3 * (2 * i + 1) / 2, g.y + g.h - 92,
                           labels[i], g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
        const auto& c = l.controls;
        ui_draw_panel(c, g_pal.primary);
        ui_trace_icon(TraceIcon::Note, c.x + 32, c.y + 32, g_pal.primary, g_pal.bg_panel);
        bm_draw_string(c.x + 56, c.y + 32, "TRIGGER", g_pal.text_primary, g_pal.bg_panel,
                       BM_FONT_24, BM_ALIGN_MID_LEFT);
        bm_hline(c.x + 20, c.y + 62, c.w - 40, g_pal.line);
        bm_draw_string(c.x + 20, c.y + 84, "Set the tablet on a flat surface.",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18);
        bm_draw_string(c.x + 20, c.y + 114, cam && cam->sensor_detected ?
                       "Vibration starts a chime and a photo." : "Vibration starts a chime.",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18);
        int y = (l.levels[0].y + l.levels[0].h + l.arm.y) / 2;
        for (int i = 0; i < 3; ++i) bm_hline(c.x + 20 + 16 * i, y, 10, g_pal.primary);
        bm_draw_string(c.x + 78, y, "Trigger level", g_pal.primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
        bm_draw_string(c.x + c.w - 20, y, "3 s timer", g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        ui_draw_pill(l.chime, "Test chime", g_pal.primary, false);
        ui_draw_pill(l.reset, "Reset peak", g_pal.primary, false);
    }

    if (full_redraw || old_level != s_sens_idx || sensor_changed) {
        draw_levels(l);
        ui_draw_inset(l.plot, 5);
        draw_grid(l.plot, l.plot.x + 4, l.plot.w - 8);
        s_wiper_x = 0;
        ui_mark_rect_dirty(l.plot);
    }
    if (full_redraw || sensor_changed || busy_changed || old_state != s_mbox_state ||
        (s_mbox_state == MBOX_COUNTDOWN && old_sec != (int)ceilf(s_state_timer))) {
        draw_trigger(l, available, sd_busy);
    }
    char buf[24];
    if (full_redraw || value != s_drawn_mg) {
        snprintf(buf, sizeof(buf), "%d mg", value);
        draw_metric(l.graph, 0, available ? buf : "--", g_pal.amber);
        s_drawn_mg = value;
    }
    if (full_redraw || peak != s_drawn_peak) {
        snprintf(buf, sizeof(buf), "%d mg", peak);
        draw_metric(l.graph, 1, available ? buf : "--", g_pal.text_primary);
        s_drawn_peak = peak;
    }
    if (full_redraw || old_count != s_trigger_count) {
        snprintf(buf, sizeof(buf), "%u", (unsigned)s_trigger_count);
        draw_metric(l.graph, 2, buf, g_pal.secondary);
    }
    if (available) step_graph(l.plot, mg);
}
