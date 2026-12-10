/**
 * @file ui_common.h
 * @brief Shared 1280x720 Bare-Metal "Tab5 Explorer Lab" Native RGB565 Theme,
 *        78px Giant Navigation Constants, Forgiving Touch Helpers & 6-Screen Contracts.
 */

#pragma once

#include "tab5_hal.h"
#include "ui_gfx.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Pre-packed Native Little-Endian RGB565 Theme Constants (zero runtime conversion!) */
static constexpr uint16_t UI_BG_INK        = BM_RGB565(0x07, 0x11, 0x1F);
static constexpr uint16_t UI_BG_TOPBAR     = BM_RGB565(0x09, 0x16, 0x28);
static constexpr uint16_t UI_BG_PANEL      = BM_RGB565(0x0D, 0x1C, 0x31);
static constexpr uint16_t UI_BG_ELEVATED   = BM_RGB565(0x16, 0x2D, 0x4C);
static constexpr uint16_t UI_BG_INSET      = BM_RGB565(0x05, 0x0D, 0x19);
static constexpr uint16_t UI_BG_TRACK      = BM_RGB565(0x15, 0x28, 0x42);

static constexpr uint16_t UI_LINE          = BM_RGB565(0x22, 0x3C, 0x5E);
static constexpr uint16_t UI_LINE_STRONG   = BM_RGB565(0x00, 0xA8, 0xC6);

static constexpr uint16_t UI_TEXT_PRIMARY  = BM_RGB565(0xF3, 0xF8, 0xFF);
static constexpr uint16_t UI_TEXT_MUTED    = BM_RGB565(0x99, 0xB4, 0xD6);
static constexpr uint16_t UI_TEXT_DARK     = BM_RGB565(0x04, 0x13, 0x20);
static constexpr uint16_t UI_WHITE         = 0xFFFFu;

static constexpr uint16_t UI_ACCENT_CYAN   = BM_RGB565(0x00, 0xE5, 0xFF);
static constexpr uint16_t UI_ACCENT_MINT   = BM_RGB565(0x18, 0xF2, 0x95);
static constexpr uint16_t UI_ACCENT_AMBER  = BM_RGB565(0xFF, 0xB3, 0x00);
static constexpr uint16_t UI_ACCENT_CORAL  = BM_RGB565(0xFF, 0x54, 0x70);
static constexpr uint16_t UI_ACCENT_SKY    = BM_RGB565(0x3B, 0x82, 0xF6);
static constexpr uint16_t UI_ACCENT_LIME   = BM_RGB565(0xA8, 0xFF, 0x35);
static constexpr uint16_t UI_ACCENT_VIOLET = BM_RGB565(0xA8, 0x55, 0xF7);

/* Giant 78px Ergonomic Top Navigation Bar */
static constexpr int16_t UI_TOPBAR_H = 78;

typedef enum {
    TAB5_SCREEN_HOME     = 0,
    TAB5_SCREEN_IMU      = 1,
    TAB5_SCREEN_WIRELESS = 2,
    TAB5_SCREEN_CAMERA   = 3,
    TAB5_SCREEN_AUDIO    = 4,
    TAB5_SCREEN_HARDWARE = 5,
    TAB5_SCREEN_COUNT    = 6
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

/* Navigation & Active Screen State (used by hal_camera.cpp too) */
Tab5ScreenId ui_get_active_screen(void);
void         ui_navigate(Tab5ScreenId screen, bool play_click = true);
void         ui_request_full_redraw(void);

/* Forgiving Padded Touch Hit-Testing Helpers (instant response on finger-down!) */
bool ui_rect_tapped(const UiRect& r, const tab5_touch_state_t* touch, int16_t pad = 6);
bool ui_rect_held(const UiRect& r, const tab5_touch_state_t* touch, int16_t* out_x = nullptr, int16_t* out_y = nullptr, int16_t pad = 4);

/* Mark UiRect dirty helper */
static inline void ui_mark_rect_dirty(const UiRect& r) {
    tab5_fb_mark_dirty(r.x, r.y, r.w, r.h);
}

/* Fast Bare-Metal Widget Helpers */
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
                       float norm_0_1, uint16_t fill_col, uint16_t track_col = UI_BG_TRACK);
void ui_draw_bipolar_bar(int16_t x, int16_t y, int16_t w, int16_t h,
                         float norm_neg1_to_1, uint16_t pos_col, uint16_t neg_col);
void ui_draw_lab_header(const char* title, const char* subtitle, uint16_t accent_col);

/* 6 Pure Hardware Capability Screens (Dirty-Rect 60 FPS Architecture) */
void ui_home_init(void);
void ui_home_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_imu_init(void);
void ui_imu_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_wireless_init(void);
void ui_wireless_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_camera_init(void);
void ui_camera_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_audio_init(void);
void ui_audio_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);

void ui_hardware_init(void);
void ui_hardware_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw);
