/**
 * @file ui_manager.cpp
 * @brief Bare-Metal 60 FPS 4-Way Auto-Rotating Ghost-Rig Shell (`tab5_ui_init` / `tab5_ui_update`):
 *        - Landscape (`1280x720`): 78px Top Bar with `176x58` `[House + HOME]`, 6 Tool Tabs,
 *          `[Padlock + AUTO/LOCK]` Orientation Lock, `[RED/PHOS]` Theme Toggle, Clock & Battery.
 *        - Portrait (`720x1280`): Handheld Vertical PKE Tricorder Shell with 78px Top Bar
 *          (`176x58` `[House + HOME]`, Tool Title, `148x58` `[AUTO/LOCK]`, `112x58` `[RED/PHOS]`, Battery)
 *          + 86px Bottom Thumb-Reach 6-Tool Dock (`120x86` buttons: `PKE`, `EVP`, `BOX`, `CAM`, `RF`, `PORT A`).
 */

#include "ui_common.h"

UiGhostPalette g_pal;

static Tab5ScreenId       s_active_screen       = TAB5_SCREEN_HOME;
static bool               s_full_redraw_pending = true;
static bool               s_night_red_mode      = false;
static tab5_orientation_t s_last_orient         = TAB5_ORIENT_LANDSCAPE;
static int16_t            s_last_fb_w           = 0;
static int16_t            s_last_fb_h           = 0;

static int      s_cached_sec      = -1;
static int      s_cached_min      = -1;
static int      s_cached_hr       = -1;
static int32_t  s_cached_bat_pct  = -1;
static int      s_cached_bat_chg  = -1;
static int      s_cached_locked   = -1;
static bool     s_prev_home_held  = false;

static const char* kLandTabLabels[TAB5_SCREEN_COUNT] = {
    "PKE HUB", "EVP LAB", "MUSIC BOX", "TRAP CAM", "RF/DRAIN", "PORT A"
};

static const char* kPortDockLabels[TAB5_SCREEN_COUNT] = {
    "PKE", "EVP", "BOX", "CAM", "RF", "PORT A"
};

/* Shared Top-Left [House + HOME] Button (176x58 visual, 196x92 corner touch zone!) */
static const UiRect kHomeVisualBtn = { 10, 10, 176, 58 };
static const UiRect kHomeTouchZone = { 0,  0,  196, 92 };

/* Landscape (1280x720) Topbar Geometry */
static const UiRect kLandLockBtn   = { 842,  10, 128, 58 };
static const UiRect kLandLockTouch = { 836,  0,  136, 92 };
static const UiRect kLandThemeBtn  = { 976,  10, 94,  58 };
static const UiRect kLandThemeTch  = { 972,  0,  102, 92 };
static const UiRect kLandClockPill = { 1076, 14, 102, 50 };
static const UiRect kLandBattPill  = { 1184, 14, 86,  50 };

static inline UiRect land_tab_visual_rect(int idx) {
    /* 6 tabs x 102 px + 5 x 5 px gap = 637 px (x = 196..833), h = 58 px */
    return UiRect{ (int16_t)(196 + idx * 107), 10, 102, 58 };
}
static inline UiRect land_tab_touch_rect(int idx) {
    return UiRect{ (int16_t)(196 + idx * 107), 0, 107, 92 };
}

/* Portrait (720x1280) Topbar + Bottom Dock Geometry */
static const UiRect kPortTitleBox  = { 192, 10, 150, 58 };
static const UiRect kPortLockBtn   = { 348, 10, 146, 58 };
static const UiRect kPortLockTouch = { 344, 0,  154, 92 };
static const UiRect kPortThemeBtn  = { 502, 10, 114, 58 };
static const UiRect kPortThemeTch  = { 498, 0,  122, 92 };
static const UiRect kPortBattPill  = { 624, 14, 86,  50 };

static inline UiRect port_dock_visual_rect(int idx) {
    return UiRect{ (int16_t)(4 + idx * 120), (int16_t)(1280 - UI_PORTRAIT_DOCK_H + 8), 112, 70 };
}
static inline UiRect port_dock_touch_rect(int idx) {
    return UiRect{ (int16_t)(idx * 120), (int16_t)(1280 - UI_PORTRAIT_DOCK_H - 10), 120, (int16_t)(UI_PORTRAIT_DOCK_H + 10) };
}

static void apply_palette(bool night_red) {
    if (!night_red) {
        g_pal = UiGhostPalette{
            BM_RGB565(0x04, 0x0C, 0x07),
            BM_RGB565(0x07, 0x16, 0x0D),
            BM_RGB565(0x0A, 0x1E, 0x12),
            BM_RGB565(0x12, 0x34, 0x1F),
            BM_RGB565(0x02, 0x08, 0x04),
            BM_RGB565(0x10, 0x2A, 0x19),
            BM_RGB565(0x1F, 0x52, 0x30),
            BM_RGB565(0xE8, 0xFF, 0xEE),
            BM_RGB565(0x7D, 0xBD, 0x92),
            BM_RGB565(0x03, 0x0B, 0x05),
            BM_RGB565(0x18, 0xFF, 0x6D),
            BM_RGB565(0x00, 0xF5, 0xB8),
            BM_RGB565(0xFF, 0xB8, 0x00),
            BM_RGB565(0xFF, 0x28, 0x44),
            BM_RGB565(0xFF, 0xB8, 0x00)
        };
        tab5_display_set_brightness(235);
    } else {
        g_pal = UiGhostPalette{
            BM_RGB565(0x0B, 0x02, 0x04),
            BM_RGB565(0x18, 0x04, 0x07),
            BM_RGB565(0x21, 0x06, 0x0A),
            BM_RGB565(0x36, 0x0B, 0x12),
            BM_RGB565(0x06, 0x01, 0x02),
            BM_RGB565(0x2D, 0x09, 0x0F),
            BM_RGB565(0x62, 0x15, 0x20),
            BM_RGB565(0xFF, 0xD4, 0xD8),
            BM_RGB565(0xC8, 0x64, 0x70),
            BM_RGB565(0x10, 0x02, 0x03),
            BM_RGB565(0xFF, 0x2E, 0x44),
            BM_RGB565(0xFF, 0x70, 0x24),
            BM_RGB565(0xFF, 0x9E, 0x18),
            BM_RGB565(0xFF, 0x48, 0x62),
            BM_RGB565(0xFF, 0x96, 0x00)
        };
        tab5_display_set_brightness(65);
    }
}

bool ui_is_night_red(void) {
    return s_night_red_mode;
}

void ui_set_night_red(bool night_red) {
    if (s_night_red_mode != night_red) {
        s_night_red_mode = night_red;
        apply_palette(night_red);
        s_full_redraw_pending = true;
    }
}

void ui_toggle_night_red(void) {
    ui_set_night_red(!s_night_red_mode);
    tab5_audio_play_tone(s_night_red_mode ? 330 : 660, 55);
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
    int16_t work_h = ui_is_portrait() ? (g_fb_h - UI_TOPBAR_H - UI_PORTRAIT_DOCK_H) : (g_fb_h - UI_TOPBAR_H);
    bm_fill_rect(0, UI_TOPBAR_H, g_fb_w, work_h, g_pal.bg_ink);
    uint16_t grid_col = bm_blend565(g_pal.primary, g_pal.bg_ink, 16);
    for (int16_t x = 64; x < g_fb_w; x += 128) {
        bm_vline(x, UI_TOPBAR_H, work_h, grid_col);
    }
    for (int16_t y = UI_TOPBAR_H + 90; y < UI_TOPBAR_H + work_h; y += 116) {
        bm_hline(0, y, g_fb_w, grid_col);
    }
}

void ui_draw_panel(const UiRect& r, uint16_t top_accent, bool highlighted, int16_t radius) {
    uint16_t fill   = highlighted ? g_pal.bg_elevated : g_pal.bg_panel;
    uint16_t border = highlighted ? (top_accent ? top_accent : g_pal.primary) : g_pal.line;
    bm_draw_card(r.x, r.y, r.w, r.h, radius, fill, border, top_accent);
    if (highlighted) {
        bm_stroke_round_rect2(r.x, r.y, r.w, r.h, radius, border);
    }
}

void ui_draw_inset(const UiRect& r, int16_t radius) {
    bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, g_pal.bg_inset);
    bm_stroke_round_rect(r.x, r.y, r.w, r.h, radius, g_pal.line);
}

void ui_draw_button(const UiRect& r,
                    const char* label,
                    uint16_t bg_col,
                    uint16_t text_col,
                    bool pressed_visual,
                    BmFontId font,
                    int16_t radius) {
    uint16_t fill = pressed_visual ? bm_blend565(UI_WHITE, bg_col, 95) : bg_col;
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
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, g_pal.text_dark, accent_col, font, BM_ALIGN_MID_CENTER);
    } else {
        uint16_t fill   = bm_blend565(accent_col, g_pal.bg_panel, 30);
        uint16_t border = bm_blend565(accent_col, g_pal.line, 135);
        bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, fill);
        bm_stroke_round_rect(r.x, r.y, r.w, r.h, radius, border);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, g_pal.text_primary, fill, font, BM_ALIGN_MID_CENTER);
    }
}

void ui_draw_gauge_bar(int16_t x, int16_t y, int16_t w, int16_t h,
                       float norm_0_1, uint16_t fill_col, uint16_t track_col) {
    uint16_t trk = (track_col != 0) ? track_col : g_pal.bg_track;
    float n = ui_clampf(norm_0_1, 0.0f, 1.0f);
    int16_t rad = h / 2;
    bm_fill_round_rect(x, y, w, h, rad, trk);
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
    bm_fill_round_rect(x, y, w, h, rad, g_pal.bg_track);
    if (n >= 0.01f) {
        int16_t fw = (int16_t)(n * (float)(w / 2));
        if (fw > 0) bm_fill_rect(mid, y + 1, fw, h - 2, pos_col);
    } else if (n <= -0.01f) {
        int16_t fw = (int16_t)((-n) * (float)(w / 2));
        if (fw > 0) bm_fill_rect(mid - fw, y + 1, fw, h - 2, neg_col);
    }
    bm_vline(mid, y, h, g_pal.text_muted);
}

void ui_draw_lab_header(const char* title, const char* subtitle, uint16_t accent_col) {
    bm_fill_round_rect(16, 86, 6, 48, 3, accent_col);
    bm_draw_string(30, 85, title, g_pal.text_primary, g_pal.bg_ink, BM_FONT_24, BM_ALIGN_TOP_LEFT);
    bm_draw_string(31, 117, subtitle, g_pal.text_muted, g_pal.bg_ink, BM_FONT_14, BM_ALIGN_TOP_LEFT);
}

static bool handle_shell_touch(const tab5_touch_state_t* touch) {
    if (!touch) return false;
    const bool portrait = ui_is_portrait();

    /* 1. Top-Left HOME Touch Zone (0..196 x 0..92 in BOTH Landscape & Portrait!) */
    if (s_active_screen != TAB5_SCREEN_HOME) {
        if (ui_rect_tapped(kHomeTouchZone, touch, 0)) {
            ui_navigate(TAB5_SCREEN_HOME, true);
            return true;
        }
    } else if (ui_rect_tapped(kHomeTouchZone, touch, 0)) {
        tab5_ghost_play_geiger_click(3);
    }

    /* 2. Orientation Lock Button `[AUTO / LOCKED]` */
    const UiRect& lock_zone = portrait ? kPortLockTouch : kLandLockTouch;
    if (ui_rect_tapped(lock_zone, touch, 0)) {
        bool new_lock = !tab5_display_is_orientation_locked();
        tab5_display_set_orientation_lock(new_lock);
        tab5_audio_play_tone(new_lock ? 880 : 523, 60);
        return true;
    }

    /* 3. Night-Red / Phosphor-Green Quick Toggle */
    const UiRect& theme_zone = portrait ? kPortThemeTch : kLandThemeTch;
    if (ui_rect_tapped(theme_zone, touch, 0)) {
        ui_toggle_night_red();
        return true;
    }

    /* 4. 6 Tool Switcher Tabs (Top Bar in Landscape, Bottom Thumb Dock in Portrait!) */
    for (int i = 0; i < (int)TAB5_SCREEN_COUNT; ++i) {
        UiRect tz = portrait ? port_dock_touch_rect(i) : land_tab_touch_rect(i);
        if (ui_rect_tapped(tz, touch, 0)) {
            ui_navigate((Tab5ScreenId)i, true);
            return true;
        }
    }

    return false;
}

static void draw_home_corner_button(bool held_visual) {
    bm_fill_rect(kHomeVisualBtn.x, kHomeVisualBtn.y, kHomeVisualBtn.w, kHomeVisualBtn.h, g_pal.bg_topbar);
    if (s_active_screen == TAB5_SCREEN_HOME) {
        bm_fill_round_rect(10, 12, 54, 54, 12, g_pal.primary);
        bm_draw_string(37, 39, "PKE", g_pal.text_dark, g_pal.primary, BM_FONT_18, BM_ALIGN_MID_CENTER);
        bm_draw_string(72, 28, "DONNIE'S", g_pal.amber, g_pal.bg_topbar, BM_FONT_14, BM_ALIGN_MID_LEFT);
        bm_draw_string(72, 50, "GHOST RIG", g_pal.text_primary, g_pal.bg_topbar, BM_FONT_18, BM_ALIGN_MID_LEFT);
    } else {
        uint16_t bg = held_visual ? UI_WHITE : g_pal.home_btn;
        bm_fill_round_rect(kHomeVisualBtn.x, kHomeVisualBtn.y, kHomeVisualBtn.w, kHomeVisualBtn.h, 14, bg);
        bm_stroke_round_rect2(kHomeVisualBtn.x, kHomeVisualBtn.y, kHomeVisualBtn.w, kHomeVisualBtn.h, 14, UI_WHITE);
        bm_draw_house_icon(kHomeVisualBtn.x + 32, kHomeVisualBtn.y + 29, 28, g_pal.text_dark, bg);
        bm_draw_string(kHomeVisualBtn.x + 110, kHomeVisualBtn.y + 29, "HOME",
                       g_pal.text_dark, bg, BM_FONT_24, BM_ALIGN_MID_CENTER);
    }
}

static void draw_lock_button(const UiRect& r, bool locked) {
    uint16_t bg = locked ? g_pal.amber : g_pal.bg_panel;
    uint16_t fg = locked ? g_pal.text_dark : g_pal.primary;
    bm_fill_round_rect(r.x, r.y, r.w, r.h, 12, bg);
    bm_stroke_round_rect2(r.x, r.y, r.w, r.h, 12, locked ? UI_WHITE : g_pal.primary);

    bm_draw_lock_icon(r.x + 22, r.y + r.h / 2 + 1, locked, fg, bg);
    bm_draw_string(r.x + 36 + (r.w - 40) / 2, r.y + r.h / 2,
                   locked ? "LOCKED" : "AUTO",
                   fg, bg, BM_FONT_18, BM_ALIGN_MID_CENTER);
}

static void draw_batt_pill(const UiRect& r, int32_t pct, bool chg) {
    uint16_t bcol = (pct <= 20) ? g_pal.alert : (chg ? g_pal.primary : g_pal.secondary);
    bm_fill_round_rect(r.x, r.y, r.w, r.h, 10, g_pal.bg_panel);
    bm_stroke_round_rect(r.x, r.y, r.w, r.h, 10, g_pal.line);

    int16_t bx = r.x + 7;
    int16_t by = r.y + 16;
    bm_draw_rect(bx, by, 22, 18, g_pal.text_muted);
    bm_fill_rect(bx + 22, by + 5, 3, 8, g_pal.text_muted);
    int16_t fw = (int16_t)((16 * pct) / 100);
    if (fw > 0) bm_fill_rect(bx + 3, by + 3, fw, 12, bcol);

    char bbuf[12];
    snprintf(bbuf, sizeof(bbuf), "%d%%", (int)pct);
    bm_draw_string(r.x + 58, r.y + 25, bbuf, bcol, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_MID_CENTER);
}

static void draw_portrait_title_clock(int hr, int mn, int sc) {
    bm_fill_rect(kPortTitleBox.x, kPortTitleBox.y, kPortTitleBox.w, kPortTitleBox.h, g_pal.bg_topbar);
    bm_draw_string(kPortTitleBox.x + kPortTitleBox.w / 2, 24,
                   kLandTabLabels[(int)s_active_screen],
                   g_pal.primary, g_pal.bg_topbar, BM_FONT_18, BM_ALIGN_MID_CENTER);
    char cbuf[16];
    snprintf(cbuf, sizeof(cbuf), "%02d:%02d:%02d", hr, mn, sc);
    bm_draw_string(kPortTitleBox.x + kPortTitleBox.w / 2, 52,
                   cbuf, g_pal.text_muted, g_pal.bg_topbar, BM_FONT_14, BM_ALIGN_MID_CENTER);
}

static void draw_landscape_clock_pill(int hr, int mn, int sc) {
    bm_fill_round_rect(kLandClockPill.x, kLandClockPill.y, kLandClockPill.w, kLandClockPill.h, 10, g_pal.bg_panel);
    bm_stroke_round_rect(kLandClockPill.x, kLandClockPill.y, kLandClockPill.w, kLandClockPill.h, 10, g_pal.line);
    char cbuf[16];
    snprintf(cbuf, sizeof(cbuf), "%02d:%02d:%02d", hr, mn, sc);
    bm_draw_string(kLandClockPill.x + kLandClockPill.w / 2,
                   kLandClockPill.y + kLandClockPill.h / 2,
                   cbuf, g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_CENTER);
}

static void draw_portrait_bottom_dock(void) {
    int16_t dy = g_fb_h - UI_PORTRAIT_DOCK_H;
    bm_fill_rect(0, dy, g_fb_w, UI_PORTRAIT_DOCK_H, g_pal.bg_topbar);
    bm_hline(0, dy, g_fb_w, g_pal.primary);
    bm_hline(0, dy + 1, g_fb_w, g_pal.line);

    for (int i = 0; i < (int)TAB5_SCREEN_COUNT; ++i) {
        UiRect tr = port_dock_visual_rect(i);
        bool active = ((int)s_active_screen == i);
        if (active) {
            bm_fill_round_rect(tr.x, tr.y, tr.w, tr.h, 13, g_pal.primary);
            bm_stroke_round_rect2(tr.x, tr.y, tr.w, tr.h, 13, UI_WHITE);
            bm_draw_string(tr.x + tr.w / 2, tr.y + tr.h / 2, kPortDockLabels[i],
                           g_pal.text_dark, g_pal.primary, BM_FONT_18, BM_ALIGN_MID_CENTER);
        } else {
            bm_fill_round_rect(tr.x, tr.y, tr.w, tr.h, 13, g_pal.bg_panel);
            bm_stroke_round_rect(tr.x, tr.y, tr.w, tr.h, 13, g_pal.line);
            bm_draw_string(tr.x + tr.w / 2, tr.y + tr.h / 2, kPortDockLabels[i],
                           g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
    }
}

static void update_shell_bars(const tab5_touch_state_t* touch, bool full_redraw) {
    const tab5_rtc_time_t*    rtc    = tab5_rtc_get_time();
    const tab5_power_state_t* pwr    = tab5_power_get_state();
    const bool                port   = ui_is_portrait();
    const bool                locked = tab5_display_is_orientation_locked();

    bool home_held = (s_active_screen != TAB5_SCREEN_HOME) && ui_rect_held(kHomeTouchZone, touch, nullptr, nullptr, 0);

    int hr = 0, mn = 0, sc = 0;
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

    const UiRect& lock_btn  = port ? kPortLockBtn  : kLandLockBtn;
    const UiRect& theme_btn = port ? kPortThemeBtn : kLandThemeBtn;
    const UiRect& batt_pill = port ? kPortBattPill : kLandBattPill;

    if (full_redraw) {
        bm_fill_rect(0, 0, g_fb_w, UI_TOPBAR_H, g_pal.bg_topbar);
        bm_hline(0, UI_TOPBAR_H - 1, g_fb_w, g_pal.line);
        bm_hline(0, UI_TOPBAR_H - 2, g_fb_w, g_pal.primary);

        draw_home_corner_button(home_held);
        draw_lock_button(lock_btn, locked);

        uint16_t tbg = s_night_red_mode ? KII_LED_5_RED : KII_LED_1_GREEN;
        bm_fill_round_rect(theme_btn.x, theme_btn.y, theme_btn.w, theme_btn.h, 12, tbg);
        bm_stroke_round_rect(theme_btn.x, theme_btn.y, theme_btn.w, theme_btn.h, 12, UI_WHITE);
        bm_draw_string(theme_btn.x + theme_btn.w / 2, theme_btn.y + theme_btn.h / 2,
                       s_night_red_mode ? "RED" : "GRN",
                       g_pal.text_dark, tbg, BM_FONT_18, BM_ALIGN_MID_CENTER);

        draw_batt_pill(batt_pill, pct, chg);

        if (!port) {
            for (int i = 0; i < (int)TAB5_SCREEN_COUNT; ++i) {
                UiRect tr = land_tab_visual_rect(i);
                bool active = ((int)s_active_screen == i);
                if (active) {
                    bm_fill_round_rect(tr.x, tr.y, tr.w, tr.h, 12, g_pal.primary);
                    bm_stroke_round_rect2(tr.x, tr.y, tr.w, tr.h, 12, UI_WHITE);
                    bm_draw_string(tr.x + tr.w / 2, tr.y + tr.h / 2, kLandTabLabels[i],
                                   g_pal.text_dark, g_pal.primary, BM_FONT_14, BM_ALIGN_MID_CENTER);
                } else {
                    bm_fill_round_rect(tr.x, tr.y, tr.w, tr.h, 12, g_pal.bg_panel);
                    bm_stroke_round_rect(tr.x, tr.y, tr.w, tr.h, 12, g_pal.line);
                    bm_draw_string(tr.x + tr.w / 2, tr.y + tr.h / 2, kLandTabLabels[i],
                                   g_pal.text_primary, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_MID_CENTER);
                }
            }
            draw_landscape_clock_pill(hr, mn, sc);
        } else {
            draw_portrait_title_clock(hr, mn, sc);
            draw_portrait_bottom_dock();
        }

        s_prev_home_held = home_held;
        s_cached_locked  = locked ? 1 : 0;
        s_cached_hr      = hr;
        s_cached_min     = mn;
        s_cached_sec     = sc;
        s_cached_bat_pct = pct;
        s_cached_bat_chg = chg ? 1 : 0;
        return;
    }

    if (home_held != s_prev_home_held) {
        s_prev_home_held = home_held;
        draw_home_corner_button(home_held);
        ui_mark_rect_dirty(kHomeVisualBtn);
    }
    if ((locked ? 1 : 0) != s_cached_locked) {
        s_cached_locked = locked ? 1 : 0;
        draw_lock_button(lock_btn, locked);
        ui_mark_rect_dirty(lock_btn);
    }
    if (sc != s_cached_sec || mn != s_cached_min || hr != s_cached_hr) {
        s_cached_hr  = hr;
        s_cached_min = mn;
        s_cached_sec = sc;
        if (!port) {
            draw_landscape_clock_pill(hr, mn, sc);
            ui_mark_rect_dirty(kLandClockPill);
        } else {
            draw_portrait_title_clock(hr, mn, sc);
            ui_mark_rect_dirty(kPortTitleBox);
        }
    }
    if (pct != s_cached_bat_pct || (chg ? 1 : 0) != s_cached_bat_chg) {
        s_cached_bat_pct = pct;
        s_cached_bat_chg = chg ? 1 : 0;
        draw_batt_pill(batt_pill, pct, chg);
        ui_mark_rect_dirty(batt_pill);
    }
}

extern "C" void tab5_ui_init(void) {
    bm_gfx_init();
    s_night_red_mode      = false;
    apply_palette(false);
    s_active_screen       = TAB5_SCREEN_HOME;
    s_full_redraw_pending = true;
    s_last_orient         = tab5_display_get_orientation();
    s_last_fb_w           = 0;
    s_last_fb_h           = 0;
    s_cached_sec          = -1;
    s_cached_bat_pct      = -1;
    s_cached_locked       = -1;

    ui_home_init();
    ui_evp_init();
    ui_seismo_init();
    ui_camera_init();
    ui_rf_init();
    ui_grove_init();
}

extern "C" void tab5_ui_update(void) {
    int16_t cur_w = (int16_t)tab5_display_width();
    int16_t cur_h = (int16_t)tab5_display_height();
    if (cur_w <= 0 || cur_h <= 0) {
        cur_w = 1280;
        cur_h = 720;
    }

    if (!bm_gfx_begin_frame(cur_w, cur_h)) {
        return;
    }

    tab5_orientation_t cur_orient = tab5_display_get_orientation();
    if (cur_orient != s_last_orient || cur_w != s_last_fb_w || cur_h != s_last_fb_h) {
        s_last_orient         = cur_orient;
        s_last_fb_w           = cur_w;
        s_last_fb_h           = cur_h;
        s_full_redraw_pending = true;
    }

    const tab5_touch_state_t* touch = tab5_touch_get_state();
    uint32_t dt_ms = tab5_hal_frame_dt_ms();
    if (dt_ms == 0) dt_ms = 16;
    if (dt_ms > 80) dt_ms = 80;
    float dt_sec = (float)dt_ms * 0.001f;

    handle_shell_touch(touch);

    const bool full = s_full_redraw_pending;
    s_full_redraw_pending = false;

    if (full) {
        ui_draw_screen_bg();
    }

    switch (s_active_screen) {
        case TAB5_SCREEN_HOME:
            ui_home_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_EVP:
            ui_evp_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_SEISMO:
            ui_seismo_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_CAMERA:
            ui_camera_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_RF:
            ui_rf_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_GROVE:
            ui_grove_update(touch, dt_sec, full);
            break;
        default:
            ui_home_update(touch, dt_sec, full);
            break;
    }

    update_shell_bars(touch, full);

    if (full) {
        tab5_fb_mark_all_dirty();
    }
    tab5_fb_present_dirty();
}
