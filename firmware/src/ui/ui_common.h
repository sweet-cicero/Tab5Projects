/**
 * @file ui_common.h
 * @brief Bare-Metal 60 FPS "Donnie's PKE Meter & EVP Evidence Tablet" Theme,
 *        Phosphor-Green / Night-Red Switcher, 78px Giant Navigation & Ghost HAL Contracts.
 */

#pragma once

#include "tab5_hal.h"
#include "ui_gfx.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ==========================================================================
 * TACTICAL NIGHT-VISION DYNAMIC PALETTE (Phosphor-Green vs Red Night-Watch)
 * ========================================================================== */

struct UiGhostPalette {
    uint16_t bg_ink;
    uint16_t bg_topbar;
    uint16_t bg_panel;
    uint16_t bg_elevated;
    uint16_t bg_inset;
    uint16_t bg_track;
    uint16_t line;
    uint16_t text_primary;
    uint16_t text_muted;
    uint16_t text_dark;
    uint16_t primary;    /* Electric Phosphor Green or Night-Watch Red */
    uint16_t secondary;  /* Ectoplasm Mint-Cyan or Infrared Orange */
    uint16_t amber;      /* Hazard Gold / Amber */
    uint16_t alert;      /* K-II Spike Crimson Red */
    uint16_t home_btn;   /* Unmistakable High-Contrast HOME Pill */
};

extern UiGhostPalette g_pal;

/* Fixed K-II 5-LED Bar Colors (1=Safe Green, 2=Lime, 3=Yellow, 4=Orange, 5=Red Spike!) */
static constexpr uint16_t KII_LED_1_GREEN  = BM_RGB565(0x14, 0xF5, 0x58);
static constexpr uint16_t KII_LED_2_LIME   = BM_RGB565(0xA6, 0xFF, 0x28);
static constexpr uint16_t KII_LED_3_YELLOW = BM_RGB565(0xFF, 0xE2, 0x18);
static constexpr uint16_t KII_LED_4_ORANGE = BM_RGB565(0xFF, 0x7A, 0x12);
static constexpr uint16_t KII_LED_5_RED    = BM_RGB565(0xFF, 0x1E, 0x38);
static constexpr uint16_t UI_WHITE         = 0xFFFFu;

/* Giant 78px Ergonomic Top Navigation Bar & 86px Portrait Bottom Thumb Dock */
static constexpr int16_t UI_TOPBAR_H        = 78;
static constexpr int16_t UI_PORTRAIT_DOCK_H = 86;

static inline bool ui_is_portrait(void) {
    return (g_fb_h > g_fb_w);
}

/* 6 Ghost-Hunting Screen Indices (TAB5_SCREEN_CAMERA stays index 3 for HAL CSI gating!) */
typedef enum {
    TAB5_SCREEN_HOME   = 0, /* PKE HUB */
    TAB5_SCREEN_EVP    = 1, /* EVP LAB */
    TAB5_SCREEN_SEISMO = 2, /* MUSIC BOX */
    TAB5_SCREEN_CAMERA = 3, /* TRAP CAM (kept at index 3!) */
    TAB5_SCREEN_RF     = 4, /* RF & DRAIN */
    TAB5_SCREEN_GROVE  = 5, /* PORT A */
    TAB5_SCREEN_COUNT  = 6
} Tab5ScreenId;

struct UiRect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;

    inline bool contains(int16_t px, int16_t py) const {
        return (px >= x) && (px < (x + w)) && (py >= y) && (py < (y + h));
    }

    inline bool contains_padded(int16_t px, int16_t py, int16_t pad) const {
        return (px >= (x - pad)) && (px < (x + w + pad)) &&
               (py >= (y - pad)) && (py < (y + h + pad));
    }
};

static inline float ui_clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline int16_t ui_clampi(int16_t v, int16_t lo, int16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline void ui_mark_rect_dirty(const UiRect& r) {
    tab5_fb_mark_dirty(r.x, r.y, r.w, r.h);
}

/* Global Navigation & Night-Red / Phosphor-Green Theme Controls */
Tab5ScreenId ui_get_active_screen(void);
void         ui_navigate(Tab5ScreenId screen, bool play_click = true);
void         ui_request_full_redraw(void);
bool         ui_is_night_red(void);
void         ui_set_night_red(bool night_red);
void         ui_toggle_night_red(void);

/* Forgiving Padded Touch Hit-Testing Helpers */
bool ui_rect_tapped(const UiRect& r, const tab5_touch_state_t* touch, int16_t pad = 6);
bool ui_rect_held(const UiRect& r, const tab5_touch_state_t* touch, int16_t* out_x = nullptr, int16_t* out_y = nullptr, int16_t pad = 4);

/* Shared Tactical Ghost-Rig Widget Primitives */
void ui_draw_screen_bg(void);
void ui_draw_panel(const UiRect& r, uint16_t top_accent = 0, bool highlighted = false, int16_t radius = 14);
void ui_draw_inset(const UiRect& r, int16_t radius = 10);
void ui_draw_button(const UiRect& r,
                    const char* label,
                    uint16_t bg_col,
                    uint16_t text_col,
                    bool pressed_visual = false,
                    BmFontId font = BM_FONT_18,
                    int16_t radius = 12);
void ui_draw_pill(const UiRect& r,
                  const char* label,
                  uint16_t accent_col,
                  bool selected,
                  BmFontId font = BM_FONT_18,
                  int16_t radius = 11);
void ui_draw_gauge_bar(int16_t x, int16_t y, int16_t w, int16_t h,
                       float norm_0_1, uint16_t fill_col, uint16_t track_col = 0);
void ui_draw_bipolar_bar(int16_t x, int16_t y, int16_t w, int16_t h,
                         float norm_neg1_to_1, uint16_t pos_col, uint16_t neg_col);
void ui_draw_lab_header(const char* title, const char* subtitle, uint16_t accent_col);

/* 6 Ghost-Hunting Field Rig Screens */
void ui_home_init(void);     /* 1. PKE HUB */
void ui_home_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_evp_init(void);      /* 2. EVP LAB */
void ui_evp_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_seismo_init(void);   /* 3. MUSIC BOX */
void ui_seismo_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_camera_init(void);   /* 4. TRAP CAM */
void ui_camera_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_rf_init(void);       /* 5. RF & DRAIN */
void ui_rf_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_grove_init(void);    /* 6. PORT A */
void ui_grove_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);
