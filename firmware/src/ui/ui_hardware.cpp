/**
 * @file ui_hardware.cpp
 * @brief Screen 6 (`PORT A` / `TAB5_SCREEN_GROVE`): Bare-Metal 60 FPS Auto-Rotating
 *        Snap-In Grove Port A Paranormal Upgrade Suite (Honest Real-Default + Bench Sim Toggle)
 *
 * Orientation & Honest Sensor Architecture:
 *  - Bench-Sim defaults to OFF when Port A (`GPIO 53/54`) is empty, showing a clear
 *    `PORT A: UNPLUGGED (TAP SIM TO PREVIEW)` badge until a real I2C unit is hot-plugged
 *    or the user explicitly taps `[BENCH SIM: OFF / ON]` or `[TEST SPIKE!]`.
 *  - Landscape (`1280x720`): 3-Tab Module Selector (`1. K-II EMF`, `2. COLD-SPOT IR`, `3. 4m TRIPWIRE`).
 *  - Portrait (`720x1280`): Status Banner + All 3 Grove Port A Modules Stacked Vertically!
 *  - Quantized sensor-change gating + split K-II LED / readout dirty rects -> sustained 57-60+ FPS!
 */

#include "ui_common.h"

static tab5_grove_module_t s_active_mod        = TAB5_GROVE_MODULE_EMF;
static uint32_t            s_prev_breaches     = 0;

/* Timing throttles (ms) */
static uint32_t            s_last_emf_ms       = 0;
static uint32_t            s_last_therm_ms     = 0;
static uint32_t            s_last_tof_ms       = 0;

/* Cached dirty-state trackers */
static int                 s_drawn_mod         = -1;
static int                 s_drawn_sim         = -1;
static int                 s_drawn_hw          = -1;
static uint8_t             s_drawn_mask        = 255u;
static bool                s_force_refresh     = true;

static int                 s_drawn_bx_q        = -99999;
static int                 s_drawn_by_q        = -99999;
static int                 s_drawn_bz_q        = -99999;
static int                 s_drawn_mg_q        = -99999;
static int                 s_drawn_emf_kii     = -1;
static int                 s_drawn_emf_active  = -1;

static int                 s_drawn_spot_q      = -99999;
static int                 s_drawn_amb_q       = -99999;
static int                 s_drawn_alert       = -1;
static int                 s_drawn_ov          = -1;

static int                 s_drawn_dist_q      = -99999;
static int                 s_drawn_base_q      = -99999;
static int                 s_drawn_trip_arm    = -1;
static int                 s_drawn_trip_brch   = -1;
static uint32_t            s_drawn_bcnt        = 999999u;

/* Landscape (1280x720) Geometry */
static const UiRect kLandStatusBadge = { 464,  84,  384, 52  };
static const UiRect kLandSimBtn      = { 856,  84,  204, 52  };
static const UiRect kLandSpikeBtn    = { 1068, 84,  194, 52  };
static const UiRect kLandModTabs[3]  = {
    { 18,  146, 404, 58 },
    { 438, 146, 404, 58 },
    { 858, 146, 404, 58 }
};
static const UiRect kLandWorkPanel   = { 18,   216, 1244,492 };

static const UiRect kLandEmfAxes     = { 40,   274, 560, 324 };
static const UiRect kLandEmfTareBtn  = { 40,   614, 560, 72  };
static const UiRect kLandEmfKiiBox   = { 624,  274, 614, 412 };
static const UiRect kLandEmfMgRect   = { 640,  318, 360, 68  };

static const UiRect kLandThermGrid   = { 40,   270, 520, 392 }; /* 512x384 inner (16x16 cell) */
static const UiRect kLandThermInfo   = { 584,  270, 654, 256 };
static const UiRect kLandOverlayBtn  = { 584,  542, 416, 64  };
static const UiRect kLandGoCamBtn    = { 1014, 542, 224, 64  };

static const UiRect kLandLaserBeam   = { 40,   274, 1198,186 };
static const UiRect kLandLaserStat   = { 40,   476, 740, 210 };
static const UiRect kLandTripArmBtn  = { 800,  476, 438, 120 };
static const UiRect kLandTripNote    = { 800,  610, 438, 76  };

/* Portrait (720x1280) Status Banner + 3-Stacked Simultaneous Panels Geometry */
static const UiRect kPortSimBtn      = { 316,  84,  198, 52  };
static const UiRect kPortSpikeBtn    = { 522,  84,  182, 52  };
static const UiRect kPortStatusBadge = { 16,   142, 688, 38  };

static const UiRect kPortEmfPanel    = { 16,   186, 688, 324 };
static const UiRect kPortEmfAxes     = { 32,   228, 322, 214 };
static const UiRect kPortEmfTareBtn  = { 32,   450, 322, 48  };
static const UiRect kPortEmfKiiBox   = { 366,  228, 322, 270 };
static const UiRect kPortEmfMgRect   = { 378,  236, 298, 60  };

static const UiRect kPortThermPanel  = { 16,   518, 688, 328 };
static const UiRect kPortThermGrid   = { 32,   560, 328, 248 }; /* 320x240 inner (10x10 cell) */
static const UiRect kPortThermInfo   = { 372,  560, 316, 152 };
static const UiRect kPortOverlayBtn  = { 372,  720, 316, 52  };
static const UiRect kPortGoCamBtn    = { 372,  780, 316, 52  };

static const UiRect kPortTripPanel   = { 16,   854, 688, 328 };
static const UiRect kPortLaserBeam   = { 32,   896, 656, 120 };
static const UiRect kPortLaserStat   = { 32,   1024,376, 146 };
static const UiRect kPortTripArmBtn  = { 420,  1024,268, 146 };

static uint16_t temp_c_to_coldspot_rgb565(float tc) {
    float t = ui_clampf((tc - 13.0f) / 20.0f, 0.0f, 1.0f);
    if (t < 0.30f) {
        float k = t / 0.30f;
        uint8_t r = (uint8_t)(180.0f * (1.0f - k));
        uint8_t g = (uint8_t)(255.0f - 110.0f * k);
        return BM_RGB565(r, g, 255);
    } else if (t < 0.62f) {
        float k = (t - 0.30f) / 0.32f;
        return BM_RGB565(6, (uint8_t)(45.0f + 90.0f * k), (uint8_t)(160.0f * (1.0f - k) + 25.0f));
    } else {
        float k = (t - 0.62f) / 0.38f;
        return BM_RGB565((uint8_t)(40.0f + 215.0f * k), (uint8_t)(160.0f - 90.0f * k), 16);
    }
}

static void reset_sensor_caches(void) {
    s_drawn_bx_q       = -99999;
    s_drawn_by_q       = -99999;
    s_drawn_bz_q       = -99999;
    s_drawn_mg_q       = -99999;
    s_drawn_emf_kii    = -1;
    s_drawn_emf_active = -1;
    s_drawn_spot_q     = -99999;
    s_drawn_amb_q      = -99999;
    s_drawn_alert      = -1;
    s_drawn_ov         = -1;
    s_drawn_dist_q     = -99999;
    s_drawn_base_q     = -99999;
    s_drawn_trip_arm   = -1;
    s_drawn_trip_brch  = -1;
    s_drawn_bcnt       = 999999u;
}

void ui_grove_init(void) {
    s_active_mod    = TAB5_GROVE_MODULE_EMF;
    s_prev_breaches = 0;
    s_last_emf_ms   = 0;
    s_last_therm_ms = 0;
    s_last_tof_ms   = 0;
    s_drawn_mod     = -1;
    s_drawn_sim     = -1;
    s_drawn_hw      = -1;
    s_drawn_mask    = 255u;
    s_force_refresh = true;
    reset_sensor_caches();
}

static void draw_port_status_badge(const UiRect& badge, bool hw_on, bool sim_on) {
    ui_draw_inset(badge, 10);
    uint16_t border_col = hw_on ? g_pal.primary : (sim_on ? g_pal.secondary : g_pal.amber);
    bm_stroke_round_rect2(badge.x, badge.y, badge.w, badge.h, 10, border_col);

    const char* txt = "PORT A: UNPLUGGED (TAP SIM TO PREVIEW)";
    if (hw_on) {
        txt = "PORT A: LIVE GROVE I2C SENSOR ONLINE!";
    } else if (sim_on) {
        txt = "PORT A: BENCH SIM PREVIEW (TAP SIM FOR REAL)";
    }
    bm_draw_string(badge.x + badge.w / 2, badge.y + badge.h / 2,
                   txt, border_col, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(badge);
}

static void draw_module_tabs_land(uint8_t i2c_mask) {
    char lbl0[36], lbl1[36], lbl2[36];
    snprintf(lbl0, sizeof(lbl0), "1. K-II EMF%s",     (i2c_mask & 1u) ? " [LIVE]" : "");
    snprintf(lbl1, sizeof(lbl1), "2. COLD-SPOT IR%s", (i2c_mask & 2u) ? " [LIVE]" : "");
    snprintf(lbl2, sizeof(lbl2), "3. 4m TRIPWIRE%s",  (i2c_mask & 4u) ? " [LIVE]" : "");

    ui_draw_pill(kLandModTabs[0], lbl0, g_pal.primary,   s_active_mod == TAB5_GROVE_MODULE_EMF,      BM_FONT_18, 12);
    ui_draw_pill(kLandModTabs[1], lbl1, g_pal.secondary, s_active_mod == TAB5_GROVE_MODULE_THERMAL,  BM_FONT_18, 12);
    ui_draw_pill(kLandModTabs[2], lbl2, KII_LED_5_RED,   s_active_mod == TAB5_GROVE_MODULE_TRIPWIRE, BM_FONT_18, 12);
    tab5_fb_mark_dirty(16, 144, 1248, 62);
}

/* ==========================================================================
 * MODULE 1: K-II 3-AXIS EMF MILLIGAUSS METER (Landscape & Portrait)
 * ========================================================================== */
static void update_emf_panel(const tab5_grove_ghost_state_t* gr, bool port, bool full_chrome, uint32_t now, uint8_t mask) {
    const UiRect& axes_box = port ? kPortEmfAxes    : kLandEmfAxes;
    const UiRect& tare_btn = port ? kPortEmfTareBtn : kLandEmfTareBtn;
    const UiRect& kii_box  = port ? kPortEmfKiiBox  : kLandEmfKiiBox;
    const UiRect& mg_rect  = port ? kPortEmfMgRect  : kLandEmfMgRect;

    bool  hw_on  = gr && gr->live_hw_connected;
    bool  sim_on = gr && gr->sim_enabled;
    float bx     = gr ? gr->emf_bx_ut    : 0.0f;
    float by     = gr ? gr->emf_by_ut    : 0.0f;
    float bz     = gr ? gr->emf_bz_ut    : 0.0f;
    float mg     = gr ? gr->emf_delta_mg : 0.0f;
    float ut     = gr ? gr->emf_mag_ut   : 0.0f;
    bool  active = hw_on || sim_on || (mg > 0.05f) || (ut > 0.05f);

    int kii = active ? 1 : 0;
    if (mg >= 75.0f)      kii = 5;
    else if (mg >= 40.0f) kii = 4;
    else if (mg >= 18.0f) kii = 3;
    else if (mg >= 7.0f)  kii = 2;

    static const uint16_t kCols[5] = {
        KII_LED_1_GREEN, KII_LED_2_LIME, KII_LED_3_YELLOW, KII_LED_4_ORANGE, KII_LED_5_RED
    };

    if (full_chrome) {
        if (port) {
            ui_draw_panel(kPortEmfPanel, g_pal.primary);
            bm_draw_string(kPortEmfPanel.x + 16, kPortEmfPanel.y + 14,
                           (mask & 1u) ? "1. K-II 3-AXIS EMF METER [LIVE]" : "1. K-II 3-AXIS EMF MILLIGAUSS METER",
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
            ui_draw_button(tare_btn, "TARE EARTH FIELD", g_pal.amber, g_pal.text_dark, false, BM_FONT_14, 11);
        } else {
            ui_draw_panel(kLandWorkPanel, g_pal.primary);
            bm_draw_string(kLandWorkPanel.x + 22, kLandWorkPanel.y + 18,
                           "SNAP-IN K-II 3-AXIS EMF MILLIGAUSS METER (TILT-INVARIANT |B| TARE)",
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
            ui_draw_button(tare_btn, "ZERO / TARE EARTH MAGNETIC FIELD",
                           g_pal.amber, g_pal.text_dark, false, BM_FONT_18, 13);
        }
        ui_draw_inset(kii_box, 12);
        if (!port) {
            bm_draw_string(kii_box.x + 22, kii_box.y + 18, "SCALAR |B| EMF SPIKE ABOVE TARE:",
                           g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }
        s_drawn_bx_q       = -99999;
        s_drawn_mg_q       = -99999;
        s_drawn_emf_kii    = -1;
        s_drawn_emf_active = -1;
    }

    int bx_q  = (int)(bx * 2.0f);
    int by_q  = (int)(by * 2.0f);
    int bz_q  = (int)(bz * 2.0f);
    int mg_q  = (int)(mg * 2.0f);
    int act_i = active ? 1 : 0;

    bool tick_due = full_chrome || (now - s_last_emf_ms >= 90u);
    if (!tick_due && kii == s_drawn_emf_kii && act_i == s_drawn_emf_active) return;
    s_last_emf_ms = now;

    /* 1. Redraw 3-axis bars ONLY when quantized uT or active state changes */
    if (full_chrome || act_i != s_drawn_emf_active || bx_q != s_drawn_bx_q || by_q != s_drawn_by_q || bz_q != s_drawn_bz_q) {
        s_drawn_bx_q = bx_q;
        s_drawn_by_q = by_q;
        s_drawn_bz_q = bz_q;

        ui_draw_inset(axes_box, 10);
        const char* anames[3] = { "Bx (uT)", "By (uT)", "Bz (uT)" };
        const float avals[3]  = { bx, by, bz };
        char buf[52];
        int16_t step_y = port ? 62 : 82;
        for (int a = 0; a < 3; ++a) {
            int16_t ry = axes_box.y + (port ? 12 : 22) + a * step_y;
            bm_draw_string(axes_box.x + 14, ry, anames[a], g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            if (active) snprintf(buf, sizeof(buf), "%+.1f", avals[a]);
            else        snprintf(buf, sizeof(buf), "---");
            bm_draw_string(axes_box.x + axes_box.w - 14, ry, buf,
                           active ? g_pal.primary : g_pal.text_muted, g_pal.bg_inset,
                           port ? BM_FONT_14 : BM_FONT_18, BM_ALIGN_TOP_RIGHT);
            ui_draw_bipolar_bar(axes_box.x + 14, ry + (port ? 22 : 30), axes_box.w - 28, port ? 16 : 22,
                                active ? (avals[a] / 120.0f) : 0.0f, g_pal.primary, g_pal.secondary);
        }
        if (!port) {
            if (active) snprintf(buf, sizeof(buf), "Scalar Field |B|: %.1f uT (Tilt-Proof!)", ut);
            else        snprintf(buf, sizeof(buf), "Port A Unplugged - Tap BENCH SIM to preview");
            bm_draw_string(axes_box.x + 14, axes_box.y + 282, buf, g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        } else {
            if (active) snprintf(buf, sizeof(buf), "|B|: %.1f uT (Tilt-Proof)", ut);
            else        snprintf(buf, sizeof(buf), "No Magnetometer Plugged In");
            bm_draw_string(axes_box.x + 14, axes_box.y + 190, buf, g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }
        ui_mark_rect_dirty(axes_box);
    }

    /* 2. Redraw small mG numeric rect ONLY when quantized mG or active state changes */
    if (full_chrome || act_i != s_drawn_emf_active || mg_q != s_drawn_mg_q || kii != s_drawn_emf_kii) {
        s_drawn_mg_q = mg_q;
        bm_fill_rect(mg_rect.x, mg_rect.y, mg_rect.w, mg_rect.h, g_pal.bg_inset);
        char buf[32];
        uint16_t mcol = g_pal.text_muted;
        if (active) {
            snprintf(buf, sizeof(buf), "%.1f mG", mg);
            mcol = kCols[(kii > 0 ? kii : 1) - 1];
        } else {
            snprintf(buf, sizeof(buf), "--- mG");
        }
        bm_draw_string(mg_rect.x + 4, mg_rect.y + mg_rect.h / 2, buf,
                       mcol, g_pal.bg_inset, BM_FONT_40, BM_ALIGN_MID_LEFT);
        ui_mark_rect_dirty(mg_rect);
    }

    /* 3. Redraw 5 K-II LED blocks ONLY when kii level (0..5) or active state changes! */
    if (full_chrome || kii != s_drawn_emf_kii || act_i != s_drawn_emf_active) {
        s_drawn_emf_kii    = kii;
        s_drawn_emf_active = act_i;
        int16_t lx0  = kii_box.x + (port ? 16 : 22);
        int16_t ly   = kii_box.y + (port ? 76 : 148);
        int16_t lw   = port ? 53 : 106;
        int16_t lh   = port ? 132 : 170;
        int16_t step = port ? 59 : 116;

        for (int i = 0; i < 5; ++i) {
            int16_t lx = (int16_t)(lx0 + i * step);
            bool lit = (kii >= (i + 1));
            uint16_t fill = lit ? kCols[i] : bm_blend565(kCols[i], g_pal.bg_inset, 24);
            bm_fill_round_rect(lx, ly, lw, lh, 10, fill);
            bm_stroke_round_rect2(lx, ly, lw, lh, 10, lit ? UI_WHITE : g_pal.line);
            char lnum[8];
            snprintf(lnum, sizeof(lnum), "L%d", i + 1);
            bm_draw_string(lx + lw / 2, ly + lh / 2, lnum,
                           lit ? g_pal.text_dark : g_pal.text_muted, fill,
                           port ? BM_FONT_18 : BM_FONT_24, BM_ALIGN_MID_CENTER);
        }

        UiRect cap = { (int16_t)(kii_box.x + 12), (int16_t)(kii_box.y + kii_box.h - (port ? 42 : 54)),
                       (int16_t)(kii_box.w - 24), 30 };
        bm_fill_rect(cap.x, cap.y, cap.w, cap.h, g_pal.bg_inset);
        const char* cstr = "PORT A UNPLUGGED (TAP SIM TO PREVIEW)";
        uint16_t    ccol = g_pal.amber;
        if (kii >= 4) {
            cstr = "RED SPIKE! MAGNETIC ANOMALY!";
            ccol = KII_LED_5_RED;
        } else if (active) {
            cstr = hw_on ? "Live Magnetometer Active (Tilt-Proof)" : "Bench Sim EMF Active (Tilt-Proof)";
            ccol = g_pal.text_muted;
        }
        bm_draw_string(cap.x + 4, cap.y + 15, cstr, ccol, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_LEFT);
        ui_mark_rect_dirty(kii_box);
    }
}

/* ==========================================================================
 * MODULE 2: 32x24 COLD-SPOT IR THERMAL ARRAY (Landscape & Portrait)
 * ========================================================================== */
static void update_thermal_panel(const tab5_grove_ghost_state_t* gr, bool port, bool full_chrome, uint32_t now, uint8_t mask) {
    const UiRect& grid_box = port ? kPortThermGrid  : kLandThermGrid;
    const UiRect& info_box = port ? kPortThermInfo  : kLandThermInfo;
    const UiRect& ov_btn   = port ? kPortOverlayBtn : kLandOverlayBtn;
    const UiRect& cam_btn  = port ? kPortGoCamBtn   : kLandGoCamBtn;

    bool ov     = gr && gr->overlay_on_camera;
    bool hw_on  = gr && gr->live_hw_connected;
    bool sim_on = gr && gr->sim_enabled;

    if (full_chrome) {
        if (port) {
            ui_draw_panel(kPortThermPanel, g_pal.secondary);
            bm_draw_string(kPortThermPanel.x + 16, kPortThermPanel.y + 14,
                           (mask & 2u) ? "2. 32x24 COLD-SPOT IR ARRAY [LIVE]" : "2. 32x24 COLD-SPOT IR THERMAL ARRAY",
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
            bm_draw_string(kPortThermGrid.x + 4, kPortThermGrid.y + kPortThermGrid.h + 8,
                           "Blue/Cyan = Cold-Spot Drop!", g_pal.text_muted, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        } else {
            ui_draw_panel(kLandWorkPanel, g_pal.secondary);
            bm_draw_string(kLandWorkPanel.x + 22, kLandWorkPanel.y + 18,
                           "32x24 COLD-SPOT INFRARED THERMAL ARRAY & ROOM HUMIDITY WATCH",
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
            bm_draw_string(586, 634, "Blue/Cyan cells mark cold-spot pockets below room temperature!",
                           g_pal.text_muted, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }
        ui_draw_inset(grid_box, 6);
        ui_draw_button(cam_btn, "OPEN TRAP CAM ->", g_pal.amber, g_pal.text_dark, false, BM_FONT_18, 12);
        s_drawn_ov     = -1;
        s_drawn_spot_q = -99999;
    }

    if (full_chrome || (ov ? 1 : 0) != s_drawn_ov) {
        s_drawn_ov = ov ? 1 : 0;
        ui_draw_pill(ov_btn,
                     port ? (ov ? "CAM OVERLAY: ON" : "CAM OVERLAY: OFF") :
                            (ov ? "TRAP CAM OVERLAY: ON" : "TRAP CAM OVERLAY: OFF"),
                     g_pal.secondary, ov, BM_FONT_18, 12);
        ui_mark_rect_dirty(ov_btn);
    }

    /* 6 Hz Thermal Grid Refresh (matches MLX90640 hardware frame rate -> 60 FPS UI!) */
    if (full_chrome || (now - s_last_therm_ms >= 165u)) {
        s_last_therm_ms = now;
        const int16_t cell = port ? 10 : 16;
        const int16_t gx0  = grid_box.x + 4;
        const int16_t gy0  = grid_box.y + 4;
        for (int ry = 0; ry < 24; ++ry) {
            int16_t py = (int16_t)(gy0 + ry * cell);
            for (int rx = 0; rx < 32; ++rx) {
                float tc = gr ? gr->thermal_grid_c[ry * 32 + rx] : 24.0f;
                uint16_t c = temp_c_to_coldspot_rgb565(tc);
                bm_fill_rect((int16_t)(gx0 + rx * cell), py, (int16_t)(cell - 1), (int16_t)(cell - 1), c);
            }
        }
        bm_draw_circle(gx0 + 16 * cell, gy0 + 12 * cell, port ? 12 : 18, UI_WHITE);
        ui_mark_rect_dirty(grid_box);

        float amb_c  = gr ? gr->ambient_temp_c : 24.0f;
        float spot_c = gr ? gr->spot_temp_c    : 24.0f;
        float drop_c = gr ? gr->cold_drop_c    : 0.0f;
        float hum    = gr ? gr->humidity_pct   : 45.0f;
        bool  alert  = gr && gr->cold_spot_alert;

        int spot_q = (int)(spot_c * 5.0f);
        int amb_q  = (int)(amb_c * 5.0f);
        if (full_chrome || spot_q != s_drawn_spot_q || amb_q != s_drawn_amb_q || (alert ? 1 : 0) != s_drawn_alert) {
            s_drawn_spot_q = spot_q;
            s_drawn_amb_q  = amb_q;
            s_drawn_alert  = alert ? 1 : 0;

            ui_draw_inset(info_box, 10);
            char buf[60];
            if (!port) {
                snprintf(buf, sizeof(buf), "Spot: %.1f F (%.1f C)", spot_c * 1.8f + 32.0f, spot_c);
                bm_draw_string(info_box.x + 20, info_box.y + 20, buf,
                               alert ? g_pal.secondary : g_pal.primary, g_pal.bg_inset, BM_FONT_40, BM_ALIGN_TOP_LEFT);

                if (hw_on || sim_on) {
                    snprintf(buf, sizeof(buf), "Room Baseline: %.1f F (%.1f C)  |  Humidity: %.0f%%",
                             amb_c * 1.8f + 32.0f, amb_c, hum);
                } else {
                    snprintf(buf, sizeof(buf), "Real Onboard IMU Temp: %.1f F (%.1f C)",
                             amb_c * 1.8f + 32.0f, amb_c);
                }
                bm_draw_string(info_box.x + 20, info_box.y + 92, buf,
                               g_pal.text_primary, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_TOP_LEFT);

                snprintf(buf, sizeof(buf), "Cold-Spot Drop: %.1f F (%.1f C)", drop_c * 1.8f, drop_c);
                bm_draw_string(info_box.x + 20, info_box.y + 136, buf,
                               alert ? KII_LED_5_RED : g_pal.amber, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_TOP_LEFT);

                bm_draw_string(info_box.x + 20, info_box.y + 198,
                               alert ? "SHARP COLD SPOT DETECTED IN FRAME!" :
                               ((hw_on || sim_on) ? "Scanning for localized temperature drops..." :
                                                    "IR Array unplugged - tap BENCH SIM to preview!"),
                               alert ? g_pal.secondary : ((hw_on || sim_on) ? g_pal.text_muted : g_pal.amber),
                               g_pal.bg_inset, BM_FONT_18, BM_ALIGN_TOP_LEFT);
            } else {
                snprintf(buf, sizeof(buf), "Spot: %.1f F (%.1f C)", spot_c * 1.8f + 32.0f, spot_c);
                bm_draw_string(info_box.x + 14, info_box.y + 12, buf,
                               alert ? g_pal.secondary : g_pal.primary, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_TOP_LEFT);

                if (hw_on || sim_on) {
                    snprintf(buf, sizeof(buf), "Room: %.1f F  |  Hum: %.0f%%", amb_c * 1.8f + 32.0f, hum);
                } else {
                    snprintf(buf, sizeof(buf), "Onboard IMU Die: %.1f F", amb_c * 1.8f + 32.0f);
                }
                bm_draw_string(info_box.x + 14, info_box.y + 52, buf,
                               g_pal.text_primary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);

                snprintf(buf, sizeof(buf), "Drop: %.1f F (%.1f C)", drop_c * 1.8f, drop_c);
                bm_draw_string(info_box.x + 14, info_box.y + 82, buf,
                               alert ? KII_LED_5_RED : g_pal.amber, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_TOP_LEFT);

                bm_draw_string(info_box.x + 14, info_box.y + 118,
                               alert ? "COLD SPOT DETECTED!" :
                               ((hw_on || sim_on) ? "Scanning room field..." : "Unplugged - tap BENCH SIM"),
                               alert ? g_pal.secondary : ((hw_on || sim_on) ? g_pal.text_muted : g_pal.amber),
                               g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            }
            ui_mark_rect_dirty(info_box);
        }
    }
}

/* ==========================================================================
 * MODULE 3: 4m INVISIBLE HALLWAY LASER TRIPWIRE (Landscape & Portrait)
 * ========================================================================== */
static void update_tripwire_panel(const tab5_grove_ghost_state_t* gr, bool port, bool full_chrome, uint32_t now, uint8_t mask) {
    const UiRect& beam_box = port ? kPortLaserBeam  : kLandLaserBeam;
    const UiRect& stat_box = port ? kPortLaserStat  : kLandLaserStat;
    const UiRect& arm_btn  = port ? kPortTripArmBtn : kLandTripArmBtn;

    bool     hw_on   = gr && gr->live_hw_connected;
    bool     sim_on  = gr && gr->sim_enabled;
    uint16_t dist_mm = gr ? gr->tof_distance_mm : 0u;
    uint16_t base_mm = (gr && gr->tof_baseline_mm > 0) ? gr->tof_baseline_mm : 3200u;
    bool     armed   = gr && gr->tripwire_armed;
    bool     breach  = gr && gr->tripwire_breached;
    uint32_t bcnt    = gr ? gr->tripwire_breach_count : 0u;
    bool     active  = hw_on || sim_on || (dist_mm > 0u);

    if (full_chrome) {
        if (port) {
            ui_draw_panel(kPortTripPanel, KII_LED_5_RED);
            bm_draw_string(kPortTripPanel.x + 16, kPortTripPanel.y + 14,
                           (mask & 4u) ? "3. 4m HALLWAY LASER TRIPWIRE [LIVE]" : "3. 4m INVISIBLE HALLWAY LASER TRIPWIRE",
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        } else {
            ui_draw_panel(kLandWorkPanel, KII_LED_5_RED);
            bm_draw_string(kLandWorkPanel.x + 22, kLandWorkPanel.y + 18,
                           "4-METER INVISIBLE HALLWAY LASER TRIPWIRE (TIME-OF-FLIGHT SENSOR)",
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);

            ui_draw_inset(kLandTripNote, 10);
            bm_draw_string(kLandTripNote.x + kLandTripNote.w / 2, kLandTripNote.y + 24,
                           "Breaking the beam sounds alarm &",
                           g_pal.text_primary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
            bm_draw_string(kLandTripNote.x + kLandTripNote.w / 2, kLandTripNote.y + 52,
                           "auto-snaps a TRAP CAM evidence photo!",
                           g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
        }
        s_drawn_trip_arm  = -1;
        s_drawn_trip_brch = -1;
        s_drawn_dist_q    = -99999;
    }

    if (full_chrome || (armed ? 1 : 0) != s_drawn_trip_arm || (breach ? 1 : 0) != s_drawn_trip_brch) {
        s_drawn_trip_arm  = armed ? 1 : 0;
        s_drawn_trip_brch = breach ? 1 : 0;
        ui_draw_button(arm_btn,
                       port ? (armed ? "DISARM" : "ARM TRIPWIRE") :
                              (armed ? "DISARM TRIPWIRE" : "ARM DOORWAY TRIPWIRE"),
                       armed ? KII_LED_5_RED : g_pal.primary,
                       armed ? UI_WHITE : g_pal.text_dark, breach, BM_FONT_24, 14);
        ui_mark_rect_dirty(arm_btn);
        s_drawn_dist_q = -99999;
    }

    int dist_q = active ? (int)(dist_mm / 12u) : -1;
    int base_q = (int)(base_mm / 12u);

    if (!full_chrome && dist_q == s_drawn_dist_q && base_q == s_drawn_base_q && bcnt == s_drawn_bcnt) {
        return;
    }
    if (!full_chrome && (now - s_last_tof_ms < 85u) && bcnt == s_drawn_bcnt && (dist_q >= 0) == (s_drawn_dist_q >= 0)) {
        return;
    }
    s_last_tof_ms  = now;
    s_drawn_dist_q = dist_q;
    s_drawn_base_q = base_q;
    s_drawn_bcnt   = bcnt;

    /* Full-Width 0..4000mm Tactical Laser Beam Visualizer */
    ui_draw_inset(beam_box, 12);
    int16_t emitter_x = beam_box.x + (port ? 68 : 76);
    int16_t beam_y    = beam_box.y + beam_box.h / 2;
    int16_t max_span  = beam_box.w - (port ? 104 : 130);

    bm_fill_round_rect(beam_box.x + 14, beam_y - 22, 52, 44, 8, active ? g_pal.primary : g_pal.bg_track);
    bm_draw_string(beam_box.x + 40, beam_y, "TOF",
                   active ? g_pal.text_dark : g_pal.text_muted,
                   active ? g_pal.primary : g_pal.bg_track, BM_FONT_14, BM_ALIGN_MID_CENTER);

    for (int m = 1; m <= 4; ++m) {
        int16_t mx = emitter_x + (int16_t)((max_span * m) / 4);
        bm_vline(mx, beam_box.y + 14, beam_box.h - 36, g_pal.line);
        char ml[8];
        snprintf(ml, sizeof(ml), "%dm", m);
        bm_draw_string(mx, beam_box.y + beam_box.h - 12, ml,
                       g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    }

    int16_t base_x = emitter_x + (int16_t)(ui_clampf((float)base_mm / 4000.0f, 0.05f, 1.0f) * (float)max_span);
    bm_fill_rect(base_x - 3, beam_y - (port ? 34 : 50), 6, port ? 68 : 100, g_pal.amber);
    bm_draw_string(base_x, beam_box.y + 10, "WALL", g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_CENTER);

    if (active) {
        int16_t hit_x = emitter_x + (int16_t)(ui_clampf((float)dist_mm / 4000.0f, 0.02f, 1.0f) * (float)max_span);
        uint16_t lcol = breach ? KII_LED_5_RED : g_pal.primary;
        bm_fill_rect(emitter_x, beam_y - 4, hit_x - emitter_x, 8, lcol);
        bm_hline(emitter_x, beam_y, hit_x - emitter_x, UI_WHITE);
        bm_fill_circle(hit_x, beam_y, 12, lcol);
        bm_fill_circle(hit_x, beam_y, 5, UI_WHITE);
    } else {
        bm_draw_string(beam_box.x + beam_box.w / 2, beam_y,
                       "TOF LASER UNPLUGGED - TAP BENCH SIM TO PREVIEW",
                       g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    }
    ui_mark_rect_dirty(beam_box);

    /* Distance & Breach Readout */
    ui_draw_inset(stat_box, 12);
    float feet = (float)dist_mm * 0.00328084f;
    char dbuf[56];
    if (!port) {
        if (active) snprintf(dbuf, sizeof(dbuf), "%u mm (%.1f ft)", (unsigned)dist_mm, feet);
        else        snprintf(dbuf, sizeof(dbuf), "NO TOF PROBE");
        bm_draw_string(stat_box.x + 22, stat_box.y + 24, dbuf,
                       breach ? KII_LED_5_RED : (active ? g_pal.primary : g_pal.text_muted),
                       g_pal.bg_inset, BM_FONT_40, BM_ALIGN_TOP_LEFT);

        snprintf(dbuf, sizeof(dbuf), "Wall Baseline: %u mm  |  Breaches Caught: %u",
                 (unsigned)base_mm, (unsigned)bcnt);
        bm_draw_string(stat_box.x + 22, stat_box.y + 104, dbuf,
                       g_pal.amber, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_TOP_LEFT);

        bm_draw_string(stat_box.x + 22, stat_box.y + 156,
                       breach ? "BEAM BROKEN! ALARM + TRAP PHOTO TRIGGERED!" :
                       (!active ? "Plug VL53L0X/L1X into Port A or tap BENCH SIM!" :
                        (armed ? "TRIPWIRE ARMED - WATCHING DOORWAY BEAM..." : "Aim across doorway and tap ARM DOORWAY TRIPWIRE!")),
                       breach ? KII_LED_5_RED : (!active ? g_pal.amber : g_pal.text_muted),
                       g_pal.bg_inset, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    } else {
        if (active) snprintf(dbuf, sizeof(dbuf), "%u mm (%.1f ft)", (unsigned)dist_mm, feet);
        else        snprintf(dbuf, sizeof(dbuf), "NO TOF PROBE");
        bm_draw_string(stat_box.x + 14, stat_box.y + 12, dbuf,
                       breach ? KII_LED_5_RED : (active ? g_pal.primary : g_pal.text_muted),
                       g_pal.bg_inset, BM_FONT_24, BM_ALIGN_TOP_LEFT);

        snprintf(dbuf, sizeof(dbuf), "Wall: %u mm  |  Breaches: %u", (unsigned)base_mm, (unsigned)bcnt);
        bm_draw_string(stat_box.x + 14, stat_box.y + 52, dbuf,
                       g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);

        bm_draw_string(stat_box.x + 14, stat_box.y + 84,
                       breach ? "BEAM BROKEN! PHOTO SAVED!" :
                       (!active ? "Unplugged - tap BENCH SIM!" :
                        (armed ? "ARMED - WATCHING DOORWAY!" : "Aim across doorway & tap ARM!")),
                       breach ? KII_LED_5_RED : (!active ? g_pal.amber : g_pal.text_muted),
                       g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);

        bm_draw_string(stat_box.x + 14, stat_box.y + 114,
                       "Auto-snaps TRAP CAM evidence!",
                       g_pal.secondary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    }
    ui_mark_rect_dirty(stat_box);
}

void ui_grove_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    (void)dt_sec;
    const bool                      port   = ui_is_portrait();
    const tab5_grove_ghost_state_t* gr     = tab5_grove_ghost_get_state();
    bool                            sim_on = gr ? gr->sim_enabled       : false;
    bool                            hw_on  = gr ? gr->live_hw_connected : false;
    uint8_t                         mask   = gr ? gr->detected_i2c_mask : 0u;

    const UiRect& status_badge = port ? kPortStatusBadge : kLandStatusBadge;
    const UiRect& sim_btn      = port ? kPortSimBtn      : kLandSimBtn;
    const UiRect& spike_btn    = port ? kPortSpikeBtn    : kLandSpikeBtn;

    /* 1. Header Bench-Sim Toggle & Test Spike Touches */
    if (ui_rect_tapped(sim_btn, touch, 6) || (!hw_on && ui_rect_tapped(status_badge, touch, 4))) {
        tab5_grove_module_t focus = port ? (gr ? gr->active_module : s_active_mod) : s_active_mod;
        sim_on = !sim_on;
        tab5_grove_ghost_set_sim(sim_on, focus);
        s_force_refresh = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
    if (ui_rect_tapped(spike_btn, touch, 6)) {
        tab5_grove_ghost_trigger_sim_spike();
        s_force_refresh = true;
        tab5_ghost_play_geiger_click(5);
    }

    /* 2. Module Tab & Per-Module Touches */
    if (!port) {
        for (int m = 0; m < 3; ++m) {
            if (ui_rect_tapped(kLandModTabs[m], touch, 4)) {
                s_active_mod = (tab5_grove_module_t)m;
                tab5_grove_ghost_set_sim(sim_on, s_active_mod);
                s_force_refresh = true;
                tab5_audio_play_sfx(TAB5_SFX_CLICK);
            }
        }
        if (s_active_mod == TAB5_GROVE_MODULE_EMF) {
            if (ui_rect_tapped(kLandEmfTareBtn, touch, 6)) {
                tab5_grove_ghost_tare_emf();
                s_force_refresh = true;
                tab5_audio_play_tone(784, 65);
            }
        } else if (s_active_mod == TAB5_GROVE_MODULE_THERMAL) {
            if (ui_rect_tapped(kLandOverlayBtn, touch, 6)) {
                bool cur_ov = gr && gr->overlay_on_camera;
                tab5_grove_ghost_set_cam_overlay(!cur_ov);
                s_force_refresh = true;
                tab5_audio_play_tone(!cur_ov ? 880 : 440, 55);
            }
            if (ui_rect_tapped(kLandGoCamBtn, touch, 6)) {
                tab5_grove_ghost_set_cam_overlay(true);
                tab5_camera_set_filter((tab5_cam_filter_t)3);
                ui_navigate(TAB5_SCREEN_CAMERA, true);
                return;
            }
        } else {
            if (ui_rect_tapped(kLandTripArmBtn, touch, 6)) {
                bool cur_arm = gr && gr->tripwire_armed;
                tab5_grove_ghost_arm_tripwire(!cur_arm);
                s_force_refresh = true;
                tab5_audio_play_tone(!cur_arm ? 880 : 392, 70);
            }
        }
    } else {
        /* Portrait: ALL 3 Stacked Panels Are Live & Interactive Simultaneously! */
        if (ui_rect_tapped(kPortEmfTareBtn, touch, 6)) {
            s_active_mod = TAB5_GROVE_MODULE_EMF;
            tab5_grove_ghost_tare_emf();
            s_force_refresh = true;
            tab5_audio_play_tone(784, 65);
        }
        if (ui_rect_tapped(kPortOverlayBtn, touch, 6)) {
            s_active_mod = TAB5_GROVE_MODULE_THERMAL;
            bool cur_ov = gr && gr->overlay_on_camera;
            tab5_grove_ghost_set_cam_overlay(!cur_ov);
            s_force_refresh = true;
            tab5_audio_play_tone(!cur_ov ? 880 : 440, 55);
        }
        if (ui_rect_tapped(kPortGoCamBtn, touch, 6)) {
            tab5_grove_ghost_set_cam_overlay(true);
            tab5_camera_set_filter((tab5_cam_filter_t)3);
            ui_navigate(TAB5_SCREEN_CAMERA, true);
            return;
        }
        if (ui_rect_tapped(kPortTripArmBtn, touch, 6)) {
            s_active_mod = TAB5_GROVE_MODULE_TRIPWIRE;
            bool cur_arm = gr && gr->tripwire_armed;
            tab5_grove_ghost_arm_tripwire(!cur_arm);
            s_force_refresh = true;
            tab5_audio_play_tone(!cur_arm ? 880 : 392, 70);
        }
    }

    gr     = tab5_grove_ghost_get_state();
    sim_on = gr ? gr->sim_enabled       : sim_on;
    hw_on  = gr ? gr->live_hw_connected : hw_on;
    mask   = gr ? gr->detected_i2c_mask : mask;

    uint32_t breaches = gr ? gr->tripwire_breach_count : 0u;
    if (breaches > s_prev_breaches) {
        s_prev_breaches = breaches;
        tab5_ghost_play_tripwire_alarm();
        tab5_camera_trigger_evidence_snap("TRIPWIRE");
        s_force_refresh = true;
    }

    uint32_t now = tab5_hal_millis();
    const char* sim_lbl = sim_on ? "BENCH SIM: ON" : "BENCH SIM: OFF";

    if (full_redraw) {
        reset_sensor_caches();
        ui_draw_lab_header(port ? "PORT A GEAR" : "PORT A SNAP-IN UPGRADES",
                           port ? "Grove GPIO 53/54 I2C" :
                                  "Real I2C auto-detect on GPIO 53/54 (Bench Sim OFF by default)",
                           g_pal.primary);
        draw_port_status_badge(status_badge, hw_on, sim_on);
        ui_draw_pill(sim_btn, sim_lbl, g_pal.amber, sim_on, BM_FONT_18, 12);
        ui_draw_button(spike_btn, "TEST SPIKE!", KII_LED_5_RED, UI_WHITE, false, BM_FONT_18, 12);

        if (!port) {
            draw_module_tabs_land(mask);
            if (s_active_mod == TAB5_GROVE_MODULE_EMF)          update_emf_panel(gr, false, true, now, mask);
            else if (s_active_mod == TAB5_GROVE_MODULE_THERMAL) update_thermal_panel(gr, false, true, now, mask);
            else                                                update_tripwire_panel(gr, false, true, now, mask);
        } else {
            update_emf_panel(gr, true, true, now, mask);
            update_thermal_panel(gr, true, true, now, mask);
            update_tripwire_panel(gr, true, true, now, mask);
        }

        s_drawn_mod     = (int)s_active_mod;
        s_drawn_sim     = sim_on ? 1 : 0;
        s_drawn_hw      = hw_on  ? 1 : 0;
        s_drawn_mask    = mask;
        s_force_refresh = false;
        return;
    }

    if ((sim_on ? 1 : 0) != s_drawn_sim || (hw_on ? 1 : 0) != s_drawn_hw) {
        s_drawn_sim     = sim_on ? 1 : 0;
        s_drawn_hw      = hw_on  ? 1 : 0;
        s_force_refresh = true;
        draw_port_status_badge(status_badge, hw_on, sim_on);
        ui_draw_pill(sim_btn, sim_lbl, g_pal.amber, sim_on, BM_FONT_18, 12);
        ui_mark_rect_dirty(sim_btn);
    }

    if (!port) {
        if ((int)s_active_mod != s_drawn_mod || mask != s_drawn_mask) {
            bool mod_switched = ((int)s_active_mod != s_drawn_mod);
            s_drawn_mod       = (int)s_active_mod;
            s_drawn_mask      = mask;
            draw_module_tabs_land(mask);
            if (mod_switched) {
                reset_sensor_caches();
                if (s_active_mod == TAB5_GROVE_MODULE_EMF)          update_emf_panel(gr, false, true, now, mask);
                else if (s_active_mod == TAB5_GROVE_MODULE_THERMAL) update_thermal_panel(gr, false, true, now, mask);
                else                                                update_tripwire_panel(gr, false, true, now, mask);
                ui_mark_rect_dirty(kLandWorkPanel);
                s_force_refresh = false;
                return;
            }
        }

        if (s_force_refresh) {
            reset_sensor_caches();
            s_force_refresh = false;
        }
        if (s_active_mod == TAB5_GROVE_MODULE_EMF)          update_emf_panel(gr, false, false, now, mask);
        else if (s_active_mod == TAB5_GROVE_MODULE_THERMAL) update_thermal_panel(gr, false, false, now, mask);
        else                                                update_tripwire_panel(gr, false, false, now, mask);
    } else {
        /* Portrait: Keep all 3 stacked modules updating smoothly with quantized dirty-rect gating! */
        bool mask_changed = (mask != s_drawn_mask);
        s_drawn_mask      = mask;
        if (s_force_refresh) {
            reset_sensor_caches();
            s_force_refresh = false;
        }
        update_emf_panel(gr, true, mask_changed, now, mask);
        update_thermal_panel(gr, true, mask_changed, now, mask);
        update_tripwire_panel(gr, true, mask_changed, now, mask);
        if (mask_changed) {
            ui_mark_rect_dirty(kPortEmfPanel);
            ui_mark_rect_dirty(kPortThermPanel);
            ui_mark_rect_dirty(kPortTripPanel);
        }
    }
}
