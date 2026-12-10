/**
 * @file ui_wireless.cpp
 * @brief Screen 5 (`RF & DRAIN` / `TAB5_SCREEN_RF`): Bare-Metal 60 FPS Auto-Rotating
 *        2.4 GHz RF Shadow Radar & "Paranormal Battery Drain" / Cold-Spot Temp Wiper Monitors
 *
 * Features:
 *  - Incremental dirty-rect polar RF radar erasing only the previous sweep ray (<0.25 ms/frame!)
 *  - `LOCK RF BASELINE` + `INT 3D / EXT MMCX` antenna toggle + multipath RF shadow dB alarm
 *  - Dual 60 FPS 1-column circular wiper graphs for INA226 Battery Drain (mW/V) & Die Temp (F/C)
 *    in both `1280x720` Landscape and `720x1280` Handheld Portrait!
 */

#include "ui_common.h"

static int     s_sweep_deg         = 0;
static int     s_prev_sweep_deg    = -1;
static int16_t s_pwr_wiper_x       = 0;
static int16_t s_prev_pwr_y        = 0;
static bool    s_pwr_primed        = false;

static int16_t s_tmp_wiper_x       = 0;
static int16_t s_prev_tmp_y        = 0;
static bool    s_tmp_primed        = false;

/* Cached telemetry dirty flags */
static bool     s_drawn_locked     = false;
static int      s_drawn_rf_db10    = -999;
static bool     s_drawn_ext_ant    = false;
static bool     s_drawn_scanning   = false;
static uint32_t s_drawn_scan_gen   = 0xFFFFFFFFu;
static int      s_drawn_mw_int     = -999;
static int      s_drawn_temp_f10   = -999;

struct RfLayout {
    UiRect  lock_btn;
    UiRect  ant_btn;
    UiRect  rescan_btn;
    UiRect  radar_panel;
    UiRect  radar_well;
    int16_t radar_max_r;
    UiRect  rf_alert_box;
    UiRect  pwr_panel; /* in Landscape, right_panel holds both pwr + tmp */
    UiRect  tmp_panel; /* separate card in Portrait */
    UiRect  pwr_hdr_box;
    UiRect  pwr_well;
    UiRect  tmp_hdr_box;
    UiRect  tmp_well;
};

static RfLayout get_rf_layout(bool port) {
    if (!port) {
        return RfLayout{
            { 674,  84,  256, 52  },
            { 938,  84,  170, 52  },
            { 1116, 84,  146, 52  },
            { 18,   144, 444, 564 },
            { 34,   192, 412, 344 },
            152,
            { 34,   548, 412, 144 },
            { 476,  144, 786, 564 },
            { 0,    0,   0,   0   },
            { 494,  156, 750, 34  },
            { 494,  194, 750, 214 },
            { 494,  428, 750, 34  },
            { 494,  466, 750, 224 }
        };
    }
    /* Portrait 720x1280: Top Polar RF Radar + Controls -> Full-Width Drain Wiper -> Full-Width Cold Wiper */
    return RfLayout{
        { 384, 190, 304, 56  },
        { 384, 256, 148, 52  },
        { 540, 256, 148, 52  },
        { 16,  144, 688, 404 },
        { 32,  190, 336, 342 },
        146,
        { 384, 320, 304, 212 },
        { 16,  558, 688, 304 },
        { 16,  872, 688, 310 },
        { 32,  570, 656, 34  },
        { 32,  608, 656, 238 },
        { 32,  884, 656, 34  },
        { 32,  922, 656, 244 }
    };
}

static int hash_angle_deg(const char* str, uint32_t salt) {
    uint32_t h = 2166136261u ^ salt;
    if (str) {
        while (*str) {
            h ^= (uint8_t)(*str++);
            h *= 16777619u;
        }
    }
    return (int)(h % 360u);
}

void ui_rf_init(void) {
    s_sweep_deg      = 0;
    s_prev_sweep_deg = -1;
    s_pwr_wiper_x    = 0;
    s_pwr_primed     = false;
    s_tmp_wiper_x    = 0;
    s_tmp_primed     = false;
    s_drawn_rf_db10  = -999;
    s_drawn_mw_int   = -999;
    s_drawn_temp_f10 = -999;
    s_drawn_scan_gen = 0xFFFFFFFFu;
}

static void draw_radar_static_well(const RfLayout& L, const tab5_wireless_state_t* wl) {
    ui_draw_inset(L.radar_well, 10);
    int16_t rcx   = L.radar_well.x + L.radar_well.w / 2;
    int16_t rcy   = L.radar_well.y + L.radar_well.h / 2;
    int16_t max_r = L.radar_max_r;

    uint16_t ring_col = bm_blend565(g_pal.primary, g_pal.bg_inset, 65);
    for (int ring = 1; ring <= 4; ++ring) {
        bm_draw_circle(rcx, rcy, (max_r * ring) / 4, ring_col);
    }
    bm_hline(rcx - max_r, rcy, max_r * 2, ring_col);
    bm_vline(rcx, rcy - max_r, max_r * 2, ring_col);

    if (wl) {
        uint8_t wn = (wl->wifi_count < TAB5_MAX_WIFI_NETWORKS) ? wl->wifi_count : TAB5_MAX_WIFI_NETWORKS;
        for (uint8_t i = 0; i < wn; ++i) {
            const tab5_wifi_ap_t& ap = wl->wifi_list[i];
            int ang = hash_angle_deg(ap.ssid, (uint32_t)ap.channel * 97u);
            int16_t rp = (int16_t)(ui_clampf(((float)(-ap.rssi) - 32.0f) / 62.0f, 0.16f, 0.92f) * (float)max_r);
            int16_t bx = rcx + (int16_t)((bm_cos_q14(ang) * rp) >> 14);
            int16_t by = rcy + (int16_t)((bm_sin_q14(ang) * rp) >> 14);
            bm_fill_circle(bx, by, 5, g_pal.primary);
        }
        uint8_t bn = (wl->ble_count < TAB5_MAX_BLE_DEVICES) ? wl->ble_count : TAB5_MAX_BLE_DEVICES;
        for (uint8_t i = 0; i < bn; ++i) {
            const tab5_ble_dev_t& bd = wl->ble_list[i];
            int ang = hash_angle_deg(bd.mac, 0xB1E5u);
            int16_t rp = (int16_t)(ui_clampf(((float)(-bd.rssi) - 34.0f) / 62.0f, 0.16f, 0.92f) * (float)max_r);
            int16_t bx = rcx + (int16_t)((bm_cos_q14(ang) * rp) >> 14);
            int16_t by = rcy + (int16_t)((bm_sin_q14(ang) * rp) >> 14);
            bm_fill_circle(bx, by, 5, g_pal.amber);
        }
    }
    s_prev_sweep_deg = -1;
    ui_mark_rect_dirty(L.radar_well);
}

static void step_radar_beam_incremental(const RfLayout& L, const tab5_wireless_state_t* wl) {
    int16_t rcx    = L.radar_well.x + L.radar_well.w / 2;
    int16_t rcy    = L.radar_well.y + L.radar_well.h / 2;
    int16_t ring_r = L.radar_max_r;
    int16_t beam_r = (int16_t)(ring_r - 4);
    uint16_t ring_col = bm_blend565(g_pal.primary, g_pal.bg_inset, 65);

    /* 1. Erase ONLY previous sweep beam & restore intersected ring pixels */
    if (s_prev_sweep_deg >= 0) {
        int16_t ox = rcx + (int16_t)((bm_cos_q14(s_prev_sweep_deg) * beam_r) >> 14);
        int16_t oy = rcy + (int16_t)((bm_sin_q14(s_prev_sweep_deg) * beam_r) >> 14);
        bm_draw_thick_line(rcx, rcy, ox, oy, 1, g_pal.bg_inset);

        for (int ring = 1; ring <= 3; ++ring) {
            int16_t rr = (ring_r * ring) / 4;
            int16_t rx = rcx + (int16_t)((bm_cos_q14(s_prev_sweep_deg) * rr) >> 14);
            int16_t ry = rcy + (int16_t)((bm_sin_q14(s_prev_sweep_deg) * rr) >> 14);
            bm_fill_rect(rx - 1, ry - 1, 2, 2, ring_col);
        }

        int16_t minx = (rcx < ox ? rcx : ox) - 4;
        int16_t miny = (rcy < oy ? rcy : oy) - 4;
        int16_t maxx = (rcx > ox ? rcx : ox) + 4;
        int16_t maxy = (rcy > oy ? rcy : oy) + 4;
        tab5_fb_mark_dirty(minx, miny, maxx - minx + 1, maxy - miny + 1);
    }

    /* 2. Re-stamp blips near beam & draw new sweep ray */
    if (wl) {
        uint8_t wn = (wl->wifi_count < TAB5_MAX_WIFI_NETWORKS) ? wl->wifi_count : TAB5_MAX_WIFI_NETWORKS;
        for (uint8_t i = 0; i < wn; ++i) {
            const tab5_wifi_ap_t& ap = wl->wifi_list[i];
            int ang = hash_angle_deg(ap.ssid, (uint32_t)ap.channel * 97u);
            int diff = abs(ang - s_sweep_deg);
            if (diff < 18 || diff > 342) {
                int16_t rp = (int16_t)(ui_clampf(((float)(-ap.rssi) - 32.0f) / 62.0f, 0.16f, 0.92f) * (float)ring_r);
                int16_t bx = rcx + (int16_t)((bm_cos_q14(ang) * rp) >> 14);
                int16_t by = rcy + (int16_t)((bm_sin_q14(ang) * rp) >> 14);
                bm_fill_circle(bx, by, 5, g_pal.primary);
                tab5_fb_mark_dirty(bx - 6, by - 6, 13, 13);
            }
        }
        uint8_t bn = (wl->ble_count < TAB5_MAX_BLE_DEVICES) ? wl->ble_count : TAB5_MAX_BLE_DEVICES;
        for (uint8_t i = 0; i < bn; ++i) {
            const tab5_ble_dev_t& bd = wl->ble_list[i];
            int ang = hash_angle_deg(bd.mac, 0xB1E5u);
            int diff = abs(ang - s_sweep_deg);
            if (diff < 18 || diff > 342) {
                int16_t rp = (int16_t)(ui_clampf(((float)(-bd.rssi) - 34.0f) / 62.0f, 0.16f, 0.92f) * (float)ring_r);
                int16_t bx = rcx + (int16_t)((bm_cos_q14(ang) * rp) >> 14);
                int16_t by = rcy + (int16_t)((bm_sin_q14(ang) * rp) >> 14);
                bm_fill_circle(bx, by, 5, g_pal.amber);
                tab5_fb_mark_dirty(bx - 6, by - 6, 13, 13);
            }
        }
    }

    int16_t nx = rcx + (int16_t)((bm_cos_q14(s_sweep_deg) * beam_r) >> 14);
    int16_t ny = rcy + (int16_t)((bm_sin_q14(s_sweep_deg) * beam_r) >> 14);
    bm_draw_thick_line(rcx, rcy, nx, ny, 1, g_pal.primary);
    bm_fill_circle(rcx, rcy, 5, g_pal.primary);

    int16_t minx = (rcx < nx ? rcx : nx) - 4;
    int16_t miny = (rcy < ny ? rcy : ny) - 4;
    int16_t maxx = (rcx > nx ? rcx : nx) + 4;
    int16_t maxy = (rcy > ny ? rcy : ny) + 4;
    tab5_fb_mark_dirty(minx, miny, maxx - minx + 1, maxy - miny + 1);

    s_prev_sweep_deg = s_sweep_deg;
}

static void draw_rf_alert_box(const UiRect& box, bool locked, float dist_db, uint8_t wifi_n, uint8_t ble_n, bool port) {
    bool spike = (dist_db >= 5.5f);
    ui_draw_inset(box, 10);
    if (spike) {
        bm_stroke_round_rect2(box.x, box.y, box.w, box.h, 10, KII_LED_5_RED);
    }

    bm_draw_string(box.x + 14, box.y + 14,
                   locked ? "RF BASELINE: LOCKED" : (port ? "TAP LOCK TO CALIBRATE" : "TAP LOCK BASELINE TO CALIBRATE"),
                   locked ? g_pal.primary : g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    char dbuf[40];
    snprintf(dbuf, sizeof(dbuf), port ? "Shadow: %.1f dB" : "Shadow Delta: %.1f dB", dist_db);
    bm_draw_string(box.x + 14, box.y + (port ? 50 : 42), dbuf,
                   spike ? KII_LED_5_RED : g_pal.text_primary, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_TOP_LEFT);

    char cntbuf[48];
    snprintf(cntbuf, sizeof(cntbuf), "%u Wi-Fi + %u BLE Beacons", (unsigned)wifi_n, (unsigned)ble_n);
    bm_draw_string(box.x + 14, box.y + (port ? 102 : 82), cntbuf,
                   g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    if (port) {
        bm_draw_string(box.x + 14, box.y + 132,
                       spike ? "MULTIPATH RF SHADOW!" : "Watching 2.4 GHz field...",
                       spike ? KII_LED_5_RED : g_pal.secondary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    }

    ui_draw_gauge_bar(box.x + 14, box.y + box.h - 34, box.w - 28, 18,
                      ui_clampf(dist_db / 18.0f, 0.04f, 1.0f),
                      spike ? KII_LED_5_RED : g_pal.primary);
    ui_mark_rect_dirty(box);
}

static void step_wiper_curve(const UiRect& well, int16_t* wiper_x, int16_t* prev_y, bool* primed,
                             float norm_0_1, uint16_t trace_col) {
    const int16_t ix = well.x + 4;
    const int16_t iy = well.y + 4;
    const int16_t iw = well.w - 8;
    const int16_t ih = well.h - 8;
    if (iw <= 16 || ih <= 16) return;

    if (*wiper_x >= iw || *wiper_x < 0) {
        *wiper_x = 0;
        *primed  = false;
    }

    int16_t px0 = ix + *wiper_x;
    *wiper_x = (int16_t)((*wiper_x + 2) % iw);
    int16_t cx  = ix + *wiper_x;

    int16_t clr_w = 10;
    if (cx + clr_w > ix + iw) clr_w = (ix + iw) - cx;
    bm_fill_rect(cx, iy, clr_w, ih, g_pal.bg_inset);

    uint16_t gcol = bm_blend565(g_pal.primary, g_pal.bg_inset, 30);
    bm_hline(cx, iy + ih / 3,       clr_w, gcol);
    bm_hline(cx, iy + (ih * 2) / 3, clr_w, gcol);

    int16_t cy = (int16_t)(iy + ih - 10 - (int16_t)(ui_clampf(norm_0_1, 0.0f, 1.0f) * (float)(ih - 20)));
    if (!*primed || cx < px0) {
        *prev_y = cy;
        px0     = cx;
        *primed = true;
    }
    bm_draw_thick_line(px0, *prev_y, cx, cy, 1, trace_col);
    *prev_y = cy;

    if (cx + 3 < ix + iw) {
        bm_vline(cx + 3, iy, ih, g_pal.secondary);
    }
    tab5_fb_mark_dirty(px0 - 2, iy, 16, ih);
}

static void draw_pwr_header(const UiRect& box, float volts, float mw, float spike_mw, bool port) {
    bm_fill_rect(box.x, box.y, box.w, box.h, g_pal.bg_panel);
    bm_draw_string(box.x, box.y + 17,
                   port ? "BATTERY DRAIN WATCH" : "PARANORMAL BATTERY DRAIN",
                   g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);

    char pbuf[64];
    snprintf(pbuf, sizeof(pbuf), "%.2f V  |  %.0f mW  |  +%.0f mW", volts, mw, spike_mw);
    bm_draw_string(box.x + box.w, box.y + 17, pbuf,
                   (spike_mw >= 250.0f) ? KII_LED_5_RED : g_pal.amber,
                   g_pal.bg_panel, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(box);
}

static void draw_temp_header(const UiRect& box, float temp_c, float delta_c, bool port) {
    bm_fill_rect(box.x, box.y, box.w, box.h, g_pal.bg_panel);
    bm_draw_string(box.x, box.y + 17,
                   port ? "COLD-SPOT WATCH" : "COLD-SPOT TEMPERATURE WATCH",
                   g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);

    float temp_f  = temp_c * 1.8f + 32.0f;
    float delta_f = delta_c * 1.8f;
    bool cold = (delta_c <= -0.6f);
    char tbuf[64];
    snprintf(tbuf, sizeof(tbuf), "%.1f F (%.1f C)  |  %+.1f F%s",
             temp_f, temp_c, delta_f, cold ? " [DROP!]" : "");
    bm_draw_string(box.x + box.w, box.y + 17, tbuf,
                   cold ? g_pal.secondary : g_pal.primary,
                   g_pal.bg_panel, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(box);
}

void ui_rf_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const bool                   port = ui_is_portrait();
    const RfLayout               L    = get_rf_layout(port);
    const tab5_wireless_state_t* wl   = tab5_wireless_get_state();
    const tab5_power_state_t*    pwr  = tab5_power_get_state();
    const tab5_ghost_sensors_t*  gs   = tab5_ghost_get_sensors();

    bool scanning = wl && (wl->wifi_scanning || wl->ble_scanning);
    bool ext_ant  = wl && wl->external_antenna;

    int step = (int)((scanning ? 200.0f : 115.0f) * dt_sec + 1.0f);
    s_sweep_deg = (s_sweep_deg + step) % 360;

    if (ui_rect_tapped(L.lock_btn, touch, 6)) {
        tab5_ghost_lock_baselines();
        tab5_audio_play_tone(880, 75);
    }
    if (ui_rect_tapped(L.ant_btn, touch, 6)) {
        tab5_wireless_set_external_antenna(!ext_ant);
        ext_ant = !ext_ant;
        tab5_audio_play_tone(ext_ant ? 784 : 587, 60);
    }
    if (ui_rect_tapped(L.rescan_btn, touch, 6)) {
        tab5_wireless_trigger_full_scan();
        scanning = true;
        tab5_audio_play_tone(988, 70);
    }

    bool     locked   = gs ? gs->rf_baseline_locked : false;
    float    dist_db  = gs ? gs->rf_disturbance_db  : 0.5f;
    int      rf_db10  = (int)(dist_db * 10.0f);
    uint8_t  wifi_n   = wl ? wl->wifi_count : 0u;
    uint8_t  ble_n    = wl ? wl->ble_count  : 0u;
    uint32_t scan_gen = wl ? wl->scan_generation : 0u;

    float volts    = pwr ? pwr->battery_voltage_v  : 8.0f;
    float mw       = pwr ? fabsf(pwr->power_mw)    : 2600.0f;
    float spike_mw = gs  ? gs->batt_drain_spike_mw : 0.0f;
    float temp_c   = gs  ? gs->imu_temp_c          : 28.0f;
    float delta_c  = gs  ? gs->imu_temp_delta_c    : 0.0f;

    int mw_int   = (int)(mw / 25.0f);
    int temp_f10 = (int)((temp_c * 1.8f + 32.0f) * 10.0f);

    const char* ant_lbl = ext_ant ? (port ? "ANT: MMCX" : "ANT: EXT MMCX") : "ANT: INT 3D";

    if (full_redraw) {
        ui_draw_lab_header(port ? "2.4 GHz RF & DRAIN" : "2.4 GHz RF RADAR & DRAIN WATCH",
                           port ? "Lock baseline to spot RF shadows, drain & temp drops!" :
                                  "Lock room RF baseline to spot signal shadows, power drain & temp drops!",
                           g_pal.primary);

        ui_draw_panel(L.radar_panel, g_pal.primary);
        bm_draw_string(L.radar_panel.x + 16, L.radar_panel.y + 16, "2.4 GHz RF DISTURBANCE SCOPE",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_button(L.lock_btn, "LOCK RF BASELINE", g_pal.primary, g_pal.text_dark, false, BM_FONT_18, 12);
        ui_draw_pill(L.ant_btn, ant_lbl, g_pal.secondary, ext_ant, BM_FONT_14, 12);
        ui_draw_pill(L.rescan_btn, scanning ? "SCANNING" : "RESCAN RF", g_pal.amber, scanning,
                     port ? BM_FONT_14 : BM_FONT_18, 12);

        draw_radar_static_well(L, wl);
        draw_rf_alert_box(L.rf_alert_box, locked, dist_db, wifi_n, ble_n, port);

        ui_draw_panel(L.pwr_panel, g_pal.amber);
        draw_pwr_header(L.pwr_hdr_box, volts, mw, spike_mw, port);
        ui_draw_inset(L.pwr_well, 8);
        s_pwr_wiper_x = 0;
        s_pwr_primed  = false;

        if (port) {
            ui_draw_panel(L.tmp_panel, g_pal.secondary);
        }
        draw_temp_header(L.tmp_hdr_box, temp_c, delta_c, port);
        ui_draw_inset(L.tmp_well, 8);
        s_tmp_wiper_x = 0;
        s_tmp_primed  = false;

        s_drawn_locked   = locked;
        s_drawn_rf_db10  = rf_db10;
        s_drawn_ext_ant  = ext_ant;
        s_drawn_scanning = scanning;
        s_drawn_scan_gen = scan_gen;
        s_drawn_mw_int   = mw_int;
        s_drawn_temp_f10 = temp_f10;
    } else {
        if (ext_ant != s_drawn_ext_ant) {
            s_drawn_ext_ant = ext_ant;
            ui_draw_pill(L.ant_btn, ant_lbl, g_pal.secondary, ext_ant, BM_FONT_14, 12);
            ui_mark_rect_dirty(L.ant_btn);
        }
        if (scanning != s_drawn_scanning) {
            s_drawn_scanning = scanning;
            ui_draw_pill(L.rescan_btn, scanning ? "SCANNING" : "RESCAN RF", g_pal.amber, scanning,
                         port ? BM_FONT_14 : BM_FONT_18, 12);
            ui_mark_rect_dirty(L.rescan_btn);
        }
        if (scan_gen != s_drawn_scan_gen) {
            s_drawn_scan_gen = scan_gen;
            draw_radar_static_well(L, wl);
            draw_rf_alert_box(L.rf_alert_box, locked, dist_db, wifi_n, ble_n, port);
        } else if (locked != s_drawn_locked || abs(rf_db10 - s_drawn_rf_db10) >= 2) {
            s_drawn_locked  = locked;
            s_drawn_rf_db10 = rf_db10;
            draw_rf_alert_box(L.rf_alert_box, locked, dist_db, wifi_n, ble_n, port);
        }
        if (mw_int != s_drawn_mw_int) {
            s_drawn_mw_int = mw_int;
            draw_pwr_header(L.pwr_hdr_box, volts, mw, spike_mw, port);
        }
        if (temp_f10 != s_drawn_temp_f10) {
            s_drawn_temp_f10 = temp_f10;
            draw_temp_header(L.tmp_hdr_box, temp_c, delta_c, port);
        }
    }

    /* 60 FPS Incremental Radar Beam + Dual 1-Column Wiper Curves (<0.35 ms total!) */
    step_radar_beam_incremental(L, wl);

    float pwr_norm = ui_clampf((mw - 800.0f) / 4800.0f, 0.05f, 0.96f);
    step_wiper_curve(L.pwr_well, &s_pwr_wiper_x, &s_prev_pwr_y, &s_pwr_primed,
                     pwr_norm, (spike_mw >= 250.0f) ? KII_LED_5_RED : g_pal.amber);

    float tmp_norm = ui_clampf((temp_c - 18.0f) / 24.0f, 0.08f, 0.94f);
    step_wiper_curve(L.tmp_well, &s_tmp_wiper_x, &s_prev_tmp_y, &s_tmp_primed,
                     tmp_norm, (delta_c <= -0.6f) ? g_pal.secondary : g_pal.primary);
}
