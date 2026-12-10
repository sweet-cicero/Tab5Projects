/**
 * @file ui_manager.cpp
 * @brief Bare-Metal 60 FPS UI Orchestrator (`tab5_ui_init` / `tab5_ui_update`),
 *        78px Giant Top Navigation Bar with Unmistakable 184x58 `[House + HOME]` Button,
 *        Incremental Dirty-Rect Telemetry & Zero-Drop Touch Dispatch.
 */

#include "ui_common.h"

static Tab5ScreenId s_active_screen       = TAB5_SCREEN_HOME;
static bool         s_full_redraw_pending = true;

/* Cached topbar telemetry so clock/battery/radio redraw ONLY when values change */
static int      s_cached_sec      = -1;
static int      s_cached_min      = -1;
static int      s_cached_hr       = -1;
static int32_t  s_cached_bat_pct  = -1;
static int      s_cached_bat_chg  = -1;
static int      s_cached_rad_mode = -1;
static bool     s_prev_home_held  = false;

/* Giant Top-Left HOME Button:
 *  - Visual pill: 184 x 58 px (x=10, y=10)
 *  - Massive forgiving corner touch zone: 206 x 92 px (x=0..206, y=0..92)!
 */
static const UiRect kHomeVisualBtn = { 10, 10, 184, 58 };
static const UiRect kHomeTouchZone = { 0,  0,  206, 92 };

static const UiRect kRadioPillRect = { 948,  14, 102, 50 };
static const UiRect kClockPillRect = { 1058, 14, 104, 50 };
static const UiRect kBattPillRect  = { 1170, 14, 98,  50 };

struct NavTabMeta {
    Tab5ScreenId id;
    const char*  label;
    uint16_t     accent;
};

static const NavTabMeta kTabs[TAB5_SCREEN_COUNT] = {
    { TAB5_SCREEN_HOME,     "HOME",   UI_ACCENT_CYAN  },
    { TAB5_SCREEN_IMU,      "MOTION", UI_ACCENT_CYAN  },
    { TAB5_SCREEN_WIRELESS, "RADAR",  UI_ACCENT_MINT  },
    { TAB5_SCREEN_CAMERA,   "CAMERA", UI_ACCENT_CORAL },
    { TAB5_SCREEN_AUDIO,    "SOUND",  UI_ACCENT_SKY   },
    { TAB5_SCREEN_HARDWARE, "DECK",   UI_ACCENT_LIME  }
};

/* Visual tab pills: y=10, h=58, w=114, gap=8 (x=210..934) */
static inline UiRect nav_tab_visual_rect(int idx) {
    return UiRect{ (int16_t)(210 + idx * 122), 10, 114, 58 };
}

/* Contiguous zero-gap forgiving touch hit-zones: y=0..92, w=122 (x=206..938) */
static inline UiRect nav_tab_touch_rect(int idx) {
    return UiRect{ (int16_t)(206 + idx * 122), 0, 122, 92 };
}

Tab5ScreenId ui_get_active_screen(void) {
    return s_active_screen;
}

void ui_request_full_redraw(void) {
    s_full_redraw_pending = true;
}

void ui_navigate(Tab5ScreenId screen, bool play_click) {
    if (screen < TAB5_SCREEN_HOME || screen >= TAB5_SCREEN_COUNT) {
        return;
    }
    if (s_active_screen != screen) {
        s_active_screen       = screen;
        s_full_redraw_pending = true;
        if (play_click) {
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        }
    }
}

bool ui_rect_tapped(const UiRect& r, const tab5_touch_state_t* touch, int16_t pad) {
    if (!touch) return false;
    if (touch->primary_just_pressed && r.contains_padded(touch->primary_x, touch->primary_y, pad)) {
        return true;
    }
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const tab5_touch_point_t& pt = touch->points[i];
        if (pt.valid && pt.just_pressed && r.contains_padded(pt.x, pt.y, pad)) {
            return true;
        }
    }
    return false;
}

bool ui_rect_held(const UiRect& r, const tab5_touch_state_t* touch, int16_t* out_x, int16_t* out_y, int16_t pad) {
    if (!touch || !touch->primary_down) return false;
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const tab5_touch_point_t& pt = touch->points[i];
        if (pt.valid && pt.pressed && r.contains_padded(pt.x, pt.y, pad)) {
            if (out_x) *out_x = pt.x;
            if (out_y) *out_y = pt.y;
            return true;
        }
    }
    if (r.contains_padded(touch->primary_x, touch->primary_y, pad)) {
        if (out_x) *out_x = touch->primary_x;
        if (out_y) *out_y = touch->primary_y;
        return true;
    }
    return false;
}

void ui_draw_screen_bg(void) {
    bm_fill_rect(0, UI_TOPBAR_H, TAB5_SCREEN_W, TAB5_SCREEN_H - UI_TOPBAR_H, UI_BG_INK);
    uint16_t grid_col = bm_blend565(UI_ACCENT_CYAN, UI_BG_INK, 14);
    for (int16_t x = 64; x < TAB5_SCREEN_W; x += 128) {
        bm_vline(x, UI_TOPBAR_H, TAB5_SCREEN_H - UI_TOPBAR_H, grid_col);
    }
    for (int16_t y = UI_TOPBAR_H + 92; y < TAB5_SCREEN_H; y += 116) {
        bm_hline(0, y, TAB5_SCREEN_W, grid_col);
    }
}

void ui_draw_panel(const UiRect& r, uint16_t top_accent, bool highlighted, int16_t radius) {
    uint16_t fill   = highlighted ? UI_BG_ELEVATED : UI_BG_PANEL;
    uint16_t border = highlighted ? (top_accent ? top_accent : UI_ACCENT_CYAN) : UI_LINE;
    bm_draw_card(r.x, r.y, r.w, r.h, radius, fill, border, top_accent);
    if (highlighted) {
        bm_stroke_round_rect2(r.x, r.y, r.w, r.h, radius, border);
    }
}

void ui_draw_inset(const UiRect& r, int16_t radius) {
    bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, UI_BG_INSET);
    bm_stroke_round_rect(r.x, r.y, r.w, r.h, radius, UI_LINE);
}

void ui_draw_button(const UiRect& r,
                    const char* label,
                    uint16_t bg_col,
                    uint16_t text_col,
                    bool pressed_visual,
                    BmFontId font,
                    int16_t radius) {
    uint16_t fill = pressed_visual ? bm_blend565(UI_WHITE, bg_col, 92) : bg_col;
    bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, fill);
    if (pressed_visual) {
        bm_stroke_round_rect2(r.x, r.y, r.w, r.h, radius, UI_WHITE);
    }
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, text_col, fill, font, BM_ALIGN_MID_CENTER);
}

void ui_draw_pill(const UiRect& r,
                  const char* label,
                  uint16_t accent_col,
                  bool selected,
                  BmFontId font,
                  int16_t radius) {
    if (selected) {
        bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, accent_col);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, UI_TEXT_DARK, accent_col, font, BM_ALIGN_MID_CENTER);
    } else {
        uint16_t fill   = bm_blend565(accent_col, UI_BG_PANEL, 28);
        uint16_t border = bm_blend565(accent_col, UI_LINE, 128);
        bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, fill);
        bm_stroke_round_rect(r.x, r.y, r.w, r.h, radius, border);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, UI_TEXT_PRIMARY, fill, font, BM_ALIGN_MID_CENTER);
    }
}

void ui_draw_gauge_bar(int16_t x, int16_t y, int16_t w, int16_t h,
                       float norm_0_1, uint16_t fill_col, uint16_t track_col) {
    float n = ui_clampf(norm_0_1, 0.0f, 1.0f);
    int16_t rad = h / 2;
    bm_fill_round_rect(x, y, w, h, rad, track_col);
    int16_t fw = (int16_t)(n * (float)w + 0.5f);
    if (fw > 0) {
        if (fw < h) fw = h;
        if (fw > w) fw = w;
        bm_fill_round_rect(x, y, fw, h, rad, fill_col);
    }
}

void ui_draw_bipolar_bar(int16_t x, int16_t y, int16_t w, int16_t h,
                         float norm_neg1_to_1, uint16_t pos_col, uint16_t neg_col) {
    float n = ui_clampf(norm_neg1_to_1, -1.0f, 1.0f);
    int16_t rad = h / 2;
    int16_t mid = x + w / 2;
    bm_fill_round_rect(x, y, w, h, rad, UI_BG_TRACK);
    if (n >= 0.01f) {
        int16_t fw = (int16_t)(n * (float)(w / 2));
        if (fw > 0) bm_fill_rect(mid, y + 1, fw, h - 2, pos_col);
    } else if (n <= -0.01f) {
        int16_t fw = (int16_t)((-n) * (float)(w / 2));
        if (fw > 0) bm_fill_rect(mid - fw, y + 1, fw, h - 2, neg_col);
    }
    bm_vline(mid, y, h, UI_TEXT_MUTED);
}

void ui_draw_lab_header(const char* title, const char* subtitle, uint16_t accent_col) {
    bm_fill_round_rect(18, 86, 6, 48, 3, accent_col);
    bm_draw_string(32, 85, title, UI_TEXT_PRIMARY, UI_BG_INK, BM_FONT_24, BM_ALIGN_TOP_LEFT);
    bm_draw_string(33, 117, subtitle, UI_TEXT_MUTED, UI_BG_INK, BM_FONT_14, BM_ALIGN_TOP_LEFT);
}

static bool handle_topbar_touch(const tab5_touch_state_t* touch) {
    if (!touch) return false;

    /* 1. Massive Forgiving Top-Left HOME Zone (0..206 x 0..92) */
    if (s_active_screen != TAB5_SCREEN_HOME) {
        if (ui_rect_tapped(kHomeTouchZone, touch, 0)) {
            ui_navigate(TAB5_SCREEN_HOME, true);
            return true;
        }
    } else if (ui_rect_tapped(kHomeTouchZone, touch, 0)) {
        tab5_audio_play_tone(523, 50);
    }

    /* 2. Contiguous 92px-tall Top Screen Switcher Tabs */
    for (int i = 0; i < (int)TAB5_SCREEN_COUNT; ++i) {
        if (ui_rect_tapped(nav_tab_touch_rect(i), touch, 0)) {
            ui_navigate((Tab5ScreenId)i, true);
            return true;
        }
    }
    return false;
}

static void draw_home_corner_button(bool held_visual) {
    bm_fill_rect(kHomeVisualBtn.x, kHomeVisualBtn.y, kHomeVisualBtn.w, kHomeVisualBtn.h, UI_BG_TOPBAR);
    if (s_active_screen == TAB5_SCREEN_HOME) {
        /* Brand Emblem on Main Home Page */
        bm_fill_round_rect(14, 14, 50, 50, 11, UI_ACCENT_CYAN);
        bm_draw_string(39, 39, "T5", UI_TEXT_DARK, UI_ACCENT_CYAN, BM_FONT_24, BM_ALIGN_MID_CENTER);
        bm_draw_string(74, 29, "DONNIE'S", UI_ACCENT_MINT, UI_BG_TOPBAR, BM_FONT_14, BM_ALIGN_MID_LEFT);
        bm_draw_string(74, 51, "TAB5 LAB", UI_TEXT_PRIMARY, UI_BG_TOPBAR, BM_FONT_18, BM_ALIGN_MID_LEFT);
    } else {
        /* GIANT UNMISTAKABLE 184x58 Solar-Amber [House Icon + HOME] BUTTON */
        uint16_t bg = held_visual ? UI_WHITE : UI_ACCENT_AMBER;
        bm_fill_round_rect(kHomeVisualBtn.x, kHomeVisualBtn.y, kHomeVisualBtn.w, kHomeVisualBtn.h, 14, bg);
        bm_stroke_round_rect2(kHomeVisualBtn.x, kHomeVisualBtn.y, kHomeVisualBtn.w, kHomeVisualBtn.h, 14,
                              held_visual ? UI_ACCENT_CYAN : UI_WHITE);
        bm_draw_house_icon(kHomeVisualBtn.x + 34, kHomeVisualBtn.y + 29, 28, UI_TEXT_DARK, bg);
        bm_draw_string(kHomeVisualBtn.x + 114, kHomeVisualBtn.y + 29, "HOME",
                       UI_TEXT_DARK, bg, BM_FONT_24, BM_ALIGN_MID_CENTER);
    }
}

static void draw_topbar_radio_pill(int rad_mode) {
    uint16_t rcol = (rad_mode == 2) ? UI_ACCENT_CYAN : ((rad_mode == 1) ? UI_ACCENT_MINT : UI_ACCENT_AMBER);
    uint16_t fill = bm_blend565(rcol, UI_BG_TOPBAR, 36);
    bm_fill_round_rect(kRadioPillRect.x, kRadioPillRect.y, kRadioPillRect.w, kRadioPillRect.h, 10, fill);
    bm_stroke_round_rect(kRadioPillRect.x, kRadioPillRect.y, kRadioPillRect.w, kRadioPillRect.h, 10,
                         bm_blend565(rcol, UI_LINE, 140));
    bm_fill_circle(kRadioPillRect.x + 18, kRadioPillRect.y + 32, 3, rcol);
    bm_draw_circle(kRadioPillRect.x + 18, kRadioPillRect.y + 32, 8, rcol);
    bm_draw_string(kRadioPillRect.x + 62, kRadioPillRect.y + 25,
                   (rad_mode == 2) ? "SCAN" : "RADIO",
                   UI_TEXT_PRIMARY, fill, BM_FONT_14, BM_ALIGN_MID_CENTER);
}

static void draw_topbar_clock_pill(int hr, int mn, int sc) {
    bm_fill_round_rect(kClockPillRect.x, kClockPillRect.y, kClockPillRect.w, kClockPillRect.h, 10, UI_BG_PANEL);
    bm_stroke_round_rect(kClockPillRect.x, kClockPillRect.y, kClockPillRect.w, kClockPillRect.h, 10, UI_LINE);
    char cbuf[16];
    snprintf(cbuf, sizeof(cbuf), "%02d:%02d:%02d", hr, mn, sc);
    bm_draw_string(kClockPillRect.x + kClockPillRect.w / 2,
                   kClockPillRect.y + kClockPillRect.h / 2,
                   cbuf, UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_MID_CENTER);
}

static void draw_topbar_batt_pill(int32_t pct, bool chg) {
    uint16_t bcol = (pct <= 20) ? UI_ACCENT_CORAL : (chg ? UI_ACCENT_MINT : UI_ACCENT_CYAN);
    bm_fill_round_rect(kBattPillRect.x, kBattPillRect.y, kBattPillRect.w, kBattPillRect.h, 10, UI_BG_PANEL);
    bm_stroke_round_rect(kBattPillRect.x, kBattPillRect.y, kBattPillRect.w, kBattPillRect.h, 10, UI_LINE);

    /* Battery icon + percentage */
    int16_t bx = kBattPillRect.x + 10;
    int16_t by = kBattPillRect.y + 16;
    bm_draw_rect(bx, by, 28, 18, UI_TEXT_MUTED);
    bm_fill_rect(bx + 28, by + 5, 3, 8, UI_TEXT_MUTED);
    int16_t fw = (int16_t)((22 * pct) / 100);
    if (fw > 0) bm_fill_rect(bx + 3, by + 3, fw, 12, bcol);

    char bbuf[12];
    snprintf(bbuf, sizeof(bbuf), "%d%%", (int)pct);
    bm_draw_string(kBattPillRect.x + 68, kBattPillRect.y + 25, bbuf, bcol, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_MID_CENTER);
}

static void update_topbar(const tab5_touch_state_t* touch, bool full_redraw) {
    const tab5_wireless_state_t* wl  = tab5_wireless_get_state();
    const tab5_rtc_time_t*       rtc = tab5_rtc_get_time();
    const tab5_power_state_t*    pwr = tab5_power_get_state();

    bool home_held = (s_active_screen != TAB5_SCREEN_HOME) && ui_rect_held(kHomeTouchZone, touch, nullptr, nullptr, 0);

    int hr = 12, mn = 0, sc = 0;
    if (rtc) {
        hr = rtc->hour % 24u;
        mn = rtc->minute % 60u;
        sc = rtc->second % 60u;
    } else {
        uint32_t tot = tab5_hal_millis() / 1000u;
        hr = (int)((tot / 3600u) % 24u);
        mn = (int)((tot / 60u) % 60u);
        sc = (int)(tot % 60u);
    }

    int32_t pct = pwr ? pwr->battery_percent : 95;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    bool chg = pwr ? pwr->is_charging : true;
    int rad_mode = (wl && (wl->wifi_scanning || wl->ble_scanning)) ? 2 : ((wl && wl->c6_power_on) ? 1 : 0);

    if (full_redraw) {
        bm_fill_rect(0, 0, TAB5_SCREEN_W, UI_TOPBAR_H, UI_BG_TOPBAR);
        bm_hline(0, UI_TOPBAR_H - 1, TAB5_SCREEN_W, UI_LINE);
        bm_hline(0, UI_TOPBAR_H - 2, TAB5_SCREEN_W, kTabs[(int)s_active_screen].accent);

        draw_home_corner_button(home_held);

        /* 6 Large 58px-tall Navigation Tabs */
        for (int i = 0; i < (int)TAB5_SCREEN_COUNT; ++i) {
            UiRect tr = nav_tab_visual_rect(i);
            bool active = ((int)s_active_screen == i);
            if (active) {
                bm_fill_round_rect(tr.x, tr.y, tr.w, tr.h, 12, kTabs[i].accent);
                bm_stroke_round_rect2(tr.x, tr.y, tr.w, tr.h, 12, UI_WHITE);
                bm_draw_string(tr.x + tr.w / 2, tr.y + tr.h / 2, kTabs[i].label,
                               UI_TEXT_DARK, kTabs[i].accent, BM_FONT_18, BM_ALIGN_MID_CENTER);
            } else {
                uint16_t fill = BM_RGB565(0x10, 0x22, 0x3A);
                bm_fill_round_rect(tr.x, tr.y, tr.w, tr.h, 12, fill);
                bm_stroke_round_rect(tr.x, tr.y, tr.w, tr.h, 12, UI_LINE);
                bm_draw_string(tr.x + tr.w / 2, tr.y + tr.h / 2, kTabs[i].label,
                               UI_TEXT_PRIMARY, fill, BM_FONT_18, BM_ALIGN_MID_CENTER);
            }
        }

        draw_topbar_radio_pill(rad_mode);
        draw_topbar_clock_pill(hr, mn, sc);
        draw_topbar_batt_pill(pct, chg);

        s_prev_home_held  = home_held;
        s_cached_hr       = hr;
        s_cached_min      = mn;
        s_cached_sec      = sc;
        s_cached_bat_pct  = pct;
        s_cached_bat_chg  = chg ? 1 : 0;
        s_cached_rad_mode = rad_mode;
        return;
    }

    /* Incremental dirty updates only when state actually changes! */
    if (home_held != s_prev_home_held) {
        s_prev_home_held = home_held;
        draw_home_corner_button(home_held);
        ui_mark_rect_dirty(kHomeVisualBtn);
    }
    if (rad_mode != s_cached_rad_mode) {
        s_cached_rad_mode = rad_mode;
        draw_topbar_radio_pill(rad_mode);
        ui_mark_rect_dirty(kRadioPillRect);
    }
    if (sc != s_cached_sec || mn != s_cached_min || hr != s_cached_hr) {
        s_cached_hr  = hr;
        s_cached_min = mn;
        s_cached_sec = sc;
        draw_topbar_clock_pill(hr, mn, sc);
        ui_mark_rect_dirty(kClockPillRect);
    }
    if (pct != s_cached_bat_pct || (chg ? 1 : 0) != s_cached_bat_chg) {
        s_cached_bat_pct = pct;
        s_cached_bat_chg = chg ? 1 : 0;
        draw_topbar_batt_pill(pct, chg);
        ui_mark_rect_dirty(kBattPillRect);
    }
}

extern "C" void tab5_ui_init(void) {
    bm_gfx_init();
    s_active_screen       = TAB5_SCREEN_HOME;
    s_full_redraw_pending = true;
    s_cached_sec          = -1;
    s_cached_bat_pct      = -1;
    s_cached_rad_mode     = -1;

    ui_home_init();
    ui_imu_init();
    ui_wireless_init();
    ui_camera_init();
    ui_audio_init();
    ui_hardware_init();
}

extern "C" void tab5_ui_update(void) {
    if (!bm_gfx_begin_frame()) {
        return;
    }

    const tab5_touch_state_t* touch = tab5_touch_get_state();
    uint32_t dt_ms = tab5_hal_frame_dt_ms();
    if (dt_ms == 0) dt_ms = 16;
    if (dt_ms > 80) dt_ms = 80;
    float dt_sec = (float)dt_ms * 0.001f;

    /* Dispatch topbar touch FIRST; if screen changed, s_full_redraw_pending becomes true immediately! */
    handle_topbar_touch(touch);

    const bool full = s_full_redraw_pending;
    s_full_redraw_pending = false;

    if (full) {
        ui_draw_screen_bg();
    }

    switch (s_active_screen) {
        case TAB5_SCREEN_HOME:
            ui_home_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_IMU:
            ui_imu_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_WIRELESS:
            ui_wireless_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_CAMERA:
            ui_camera_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_AUDIO:
            ui_audio_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_HARDWARE:
            ui_hardware_update(touch, dt_sec, full);
            break;
        default:
            ui_home_update(touch, dt_sec, full);
            break;
    }

    update_topbar(touch, full);

    if (full) {
        tab5_fb_mark_all_dirty();
    }
    tab5_fb_present_dirty();
}
