/**
 * @file ui_gfx.h
 * @brief Bare-Metal Direct-Pointer Native RGB565 Software Rasterizer & Internal-SRAM Glyph Blitter
 *        with Dynamic 4-Way Orientation Stride (`1280x720` Landscape <-> `720x1280` Portrait).
 */

#pragma once

#include "tab5_hal.h"
#include <stddef.h>
#include <stdint.h>

/* Active dynamic framebuffer dimensions (1280x720 in Landscape, 720x1280 in Portrait) */
extern int16_t g_fb_w;
extern int16_t g_fb_h;

/* Compile-time native little-endian RGB565 packer */
static constexpr inline uint16_t BM_RGB565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)((((uint16_t)r & 0xF8u) << 8) | (((uint16_t)g & 0xFCu) << 3) | ((uint16_t)b >> 3));
}

/* Fast integer RGB565 alpha blend (alpha: 0..255) */
static inline uint16_t bm_blend565(uint16_t fg, uint16_t bg, uint8_t alpha) {
    uint32_t a   = (uint32_t)(alpha >> 3);
    uint32_t inv = 32u - a;
    uint32_t fr = (fg >> 11) & 0x1Fu, fg_g = (fg >> 5) & 0x3Fu, fb = fg & 0x1Fu;
    uint32_t br = (bg >> 11) & 0x1Fu, bg_g = (bg >> 5) & 0x3Fu, bb = bg & 0x1Fu;
    uint32_t r = (fr * a + br * inv) >> 5;
    uint32_t g = (fg_g * a + bg_g * inv) >> 5;
    uint32_t b = (fb * a + bb * inv) >> 5;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static inline uint16_t bm_rainbow565(uint8_t hue) {
    uint8_t region = hue / 43u;
    uint8_t rem    = (uint8_t)((hue - (region * 43u)) * 6u);
    uint8_t q      = (uint8_t)(255u - rem);
    uint8_t t      = rem;
    switch (region) {
        case 0:  return BM_RGB565(255, t,   40);
        case 1:  return BM_RGB565(q,   255, 45);
        case 2:  return BM_RGB565(20,  255, t);
        case 3:  return BM_RGB565(15,  q,   255);
        case 4:  return BM_RGB565(t,   35,  255);
        default: return BM_RGB565(255, 30,  q);
    }
}

typedef enum {
    BM_FONT_14 = 0,
    BM_FONT_18 = 1,
    BM_FONT_24 = 2,
    BM_FONT_40 = 3,
    BM_FONT_COUNT = 4
} BmFontId;

typedef enum {
    BM_ALIGN_TOP_LEFT = 0,
    BM_ALIGN_TOP_CENTER,
    BM_ALIGN_TOP_RIGHT,
    BM_ALIGN_MID_LEFT,
    BM_ALIGN_MID_CENTER,
    BM_ALIGN_MID_RIGHT,
    BM_ALIGN_BOT_CENTER
} BmTextAlign;

static constexpr uint16_t BM_TRANSPARENT_BG = 0x0021u;

/* Lifecycle & Active Backbuffer Binding */
void      bm_gfx_init(void);
bool      bm_gfx_begin_frame(int16_t fb_w, int16_t fb_h);
uint16_t* bm_gfx_fb(void);

/* Scissor Clipping */
void bm_set_clip(int16_t x, int16_t y, int16_t w, int16_t h);
void bm_reset_clip(void);

/* Fast Integer Fixed-Point Sin/Cos (returns -16384..+16384 in Q14) */
int32_t bm_sin_q14(int angle_deg);
int32_t bm_cos_q14(int angle_deg);

/* Core Direct-Pointer Primitives */
void bm_hline(int16_t x, int16_t y, int16_t w, uint16_t col);
void bm_vline(int16_t x, int16_t y, int16_t h, uint16_t col);
void bm_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col);
void bm_draw_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col);
void bm_fill_round_rect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t col);
void bm_stroke_round_rect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t col);
void bm_stroke_round_rect2(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t col);
void bm_draw_card(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r,
                  uint16_t fill_col, uint16_t border_col, uint16_t top_accent_col = 0);

void bm_fill_circle(int16_t cx, int16_t cy, int16_t r, uint16_t col);
void bm_draw_circle(int16_t cx, int16_t cy, int16_t r, uint16_t col);
void bm_draw_ring(int16_t cx, int16_t cy, int16_t r, int16_t thickness, uint16_t col);

void bm_draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t col);
void bm_draw_thick_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t radius, uint16_t col);
void bm_fill_triangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t col);

/* Direct Row-memcpy Native RGB565 Blitter */
void bm_blit_rgb565(int16_t dst_x, int16_t dst_y, int16_t src_w, int16_t src_h, const uint16_t* src);

/* Ultra-Fast 2x2 Circular-Row SRAM Palette Waterfall Blitter */
void bm_blit_waterfall_2x(int16_t dst_x, int16_t dst_y,
                          int16_t grid_w, int16_t grid_h,
                          int16_t head_row,
                          const uint8_t* ring_idx,
                          const uint16_t lut256[256]);

/* Vector Icons (House Icon for HOME, Padlock Icon for Orientation Lock) */
void bm_draw_house_icon(int16_t cx, int16_t cy, int16_t size, uint16_t fg_col, uint16_t door_col);
void bm_draw_lock_icon(int16_t cx, int16_t cy, bool locked, uint16_t fg_col, uint16_t bg_col);

/* Zero-Wait-State Internal-SRAM Anti-Aliased Font Metrics & Blitter */
int16_t bm_text_width(const char* str, BmFontId font_id);
int16_t bm_font_ascent(BmFontId font_id);
void    bm_draw_string(int16_t x, int16_t y, const char* str,
                       uint16_t fg_565, uint16_t bg_565,
                       BmFontId font_id, BmTextAlign align = BM_ALIGN_TOP_LEFT);
