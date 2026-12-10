/**
 * @file ui_gfx.cpp
 * @brief Bare-Metal `IRAM_ATTR` Direct-Pointer Native RGB565 Software Rasterizer
 *        and Pre-Decoded Internal-SRAM 2-Bit Anti-Aliased Font Blitter.
 */

#include "ui_gfx.h"
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

int16_t g_fb_w = 1280;
int16_t g_fb_h = 720;

static uint16_t* s_fb      = nullptr;
static int16_t   s_clip_x0 = 0;
static int16_t   s_clip_y0 = 0;
static int16_t   s_clip_x1 = 1280;
static int16_t   s_clip_y1 = 720;

/* Precomputed integer corner insets for radius r = 0..20 (zero floats at runtime!) */
static constexpr int kMaxCornerR = 20;
static uint8_t s_corner_inset[kMaxCornerR + 1][kMaxCornerR + 1];

/* Precomputed Q14 sine table (0..359 degrees -> -16384..+16384) */
static int16_t s_sin_table_q14[360];

/* Internal-SRAM 2-bit (4-level alpha: 0, 1, 2, 3) Pre-Baked Glyph Cache */
static constexpr int kFirstChar = 0x20;
static constexpr int kLastChar  = 0x7E;
static constexpr int kNumChars  = (kLastChar - kFirstChar + 1); /* 95 ASCII glyphs */

struct BmGlyph {
    uint8_t        w;        /* Padded mask width in pixels */
    uint8_t        h;        /* Padded mask height in pixels */
    uint8_t        x_adv;    /* Cursor advance */
    int8_t         x_off;    /* Offset from cursor X to mask left */
    int8_t         y_off;    /* Offset from baseline Y to mask top */
    uint8_t        row_bytes;/* Bytes per row (ceil(w / 4)) */
    const uint8_t* mask_2bpp;/* Pointer into internal-SRAM pool */
};

struct BmFontBank {
    uint8_t  y_adv;
    uint8_t  cap_ascent;
    BmGlyph  glyphs[kNumChars];
    uint8_t* pool;
};

static BmFontBank s_fonts[BM_FONT_COUNT];
static bool       s_gfx_initialized = false;

static void bake_gfxfont_to_sram(BmFontId slot, const lgfx::GFXfont* src_font) {
    BmFontBank& bank = s_fonts[(int)slot];
    memset(&bank, 0, sizeof(bank));
    if (!src_font) return;

    bank.y_adv      = src_font->yAdvance;
    bank.cap_ascent = (uint8_t)((src_font->yAdvance * 2) / 3);

    if ('A' >= src_font->first && 'A' <= src_font->last) {
        const lgfx::GFXglyph& ga = src_font->glyph['A' - src_font->first];
        if (ga.yOffset < 0) {
            bank.cap_ascent = (uint8_t)(-ga.yOffset);
        }
    }

    /* Pass 1: compute exact packed 2-bpp byte pool size */
    size_t total_bytes = 0;
    for (int i = 0; i < kNumChars; ++i) {
        uint16_t ch = (uint16_t)(kFirstChar + i);
        if (ch < src_font->first || ch > src_font->last) continue;
        const lgfx::GFXglyph& g = src_font->glyph[ch - src_font->first];
        if (g.width == 0 || g.height == 0) continue;
        uint8_t pw = (uint8_t)(g.width + 2);
        uint8_t ph = (uint8_t)(g.height + 2);
        uint8_t rb = (uint8_t)((pw + 3) >> 2);
        total_bytes += (size_t)rb * (size_t)ph;
    }

    /* Allocate glyph pool in zero-wait-state Internal SRAM (graceful PSRAM fallback) */
    uint8_t* pool = nullptr;
    if (total_bytes > 0) {
        pool = (uint8_t*)heap_caps_malloc(total_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!pool) {
            pool = (uint8_t*)heap_caps_malloc(total_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        if (pool) {
            memset(pool, 0, total_bytes);
        }
    }
    bank.pool = pool;

    /* Temporary 1-bit scratch grid (max DejaVu40 glyph is ~44x48) */
    uint8_t bit_grid[64][64];
    size_t cursor = 0;

    for (int i = 0; i < kNumChars; ++i) {
        BmGlyph& dst = bank.glyphs[i];
        uint16_t ch  = (uint16_t)(kFirstChar + i);
        if (ch < src_font->first || ch > src_font->last) {
            dst.x_adv = (uint8_t)(bank.y_adv / 3);
            continue;
        }
        const lgfx::GFXglyph& g = src_font->glyph[ch - src_font->first];
        dst.x_adv = g.xAdvance;

        if (!pool || g.width == 0 || g.height == 0 || g.width > 60 || g.height > 60) {
            continue;
        }

        uint8_t pw = (uint8_t)(g.width + 2);
        uint8_t ph = (uint8_t)(g.height + 2);
        uint8_t rb = (uint8_t)((pw + 3) >> 2);

        dst.w         = pw;
        dst.h         = ph;
        dst.x_off     = (int8_t)(g.xOffset - 1);
        dst.y_off     = (int8_t)(g.yOffset - 1);
        dst.row_bytes = rb;
        dst.mask_2bpp = pool + cursor;
        uint8_t* out  = pool + cursor;
        cursor += (size_t)rb * (size_t)ph;

        memset(bit_grid, 0, sizeof(bit_grid));
        const uint8_t* bptr = src_font->bitmap + g.bitmapOffset;
        uint32_t bit_idx = 0;
        for (uint8_t yy = 0; yy < g.height; ++yy) {
            for (uint8_t xx = 0; xx < g.width; ++xx) {
                uint8_t byte_val = bptr[bit_idx >> 3];
                if (byte_val & (0x80u >> (bit_idx & 7u))) {
                    bit_grid[yy + 1][xx + 1] = 1;
                }
                bit_idx++;
            }
        }

        /* Pack 4-level anti-aliased edge halo:
         *  3 = solid glyph core
         *  2 = strong corner/adjacent stroke smoothing (2+ cardinal neighbors)
         *  1 = subtle 1-neighbor anti-alias fringe
         *  0 = transparent
         */
        for (uint8_t yy = 0; yy < ph; ++yy) {
            uint8_t* row_out = out + (size_t)yy * rb;
            for (uint8_t xx = 0; xx < pw; ++xx) {
                uint8_t level = 0;
                if (bit_grid[yy][xx]) {
                    level = 3;
                } else {
                    int card = 0;
                    if (yy > 0      && bit_grid[yy - 1][xx]) card++;
                    if (yy + 1 < ph && bit_grid[yy + 1][xx]) card++;
                    if (xx > 0      && bit_grid[yy][xx - 1]) card++;
                    if (xx + 1 < pw && bit_grid[yy][xx + 1]) card++;
                    if (card >= 2) {
                        level = 2;
                    } else if (card == 1) {
                        /* Light diagonal check so straight stems stay crisp, diagonal curves smooth */
                        int diag = 0;
                        if (yy > 0      && xx > 0      && bit_grid[yy - 1][xx - 1]) diag++;
                        if (yy > 0      && xx + 1 < pw && bit_grid[yy - 1][xx + 1]) diag++;
                        if (yy + 1 < ph && xx > 0      && bit_grid[yy + 1][xx - 1]) diag++;
                        if (yy + 1 < ph && xx + 1 < pw && bit_grid[yy + 1][xx + 1]) diag++;
                        if (diag >= 1) level = 1;
                    }
                }
                if (level) {
                    uint8_t shift = (uint8_t)((3u - (xx & 3u)) << 1);
                    row_out[xx >> 2] |= (uint8_t)(level << shift);
                }
            }
        }
    }
}

void bm_gfx_init(void) {
    if (s_gfx_initialized) return;

    /* 1. Precompute integer rounded-rectangle corner inset table */
    memset(s_corner_inset, 0, sizeof(s_corner_inset));
    for (int r = 1; r <= kMaxCornerR; ++r) {
        float rf = (float)r;
        for (int dy = 0; dy < r; ++dy) {
            /* Distance from circle center along Y is (r - 0.5 - dy) */
            float y = (rf - 0.5f) - (float)dy;
            float x = sqrtf(fmaxf(0.0f, rf * rf - y * y));
            int inset = r - (int)roundf(x);
            if (inset < 0) inset = 0;
            if (inset > r) inset = r;
            s_corner_inset[r][dy] = (uint8_t)inset;
        }
    }

    /* 2. Precompute Q14 fixed-point sine table */
    for (int d = 0; d < 360; ++d) {
        s_sin_table_q14[d] = (int16_t)roundf(sinf((float)d * 0.0174532925f) * 16384.0f);
    }

    /* 3. Bake 4 crisp anti-aliased fonts into zero-wait-state Internal SRAM */
    bake_gfxfont_to_sram(BM_FONT_14, &fonts::DejaVu12);
    bake_gfxfont_to_sram(BM_FONT_18, &fonts::FreeSansBold9pt7b);
    bake_gfxfont_to_sram(BM_FONT_24, &fonts::FreeSansBold12pt7b);
    bake_gfxfont_to_sram(BM_FONT_40, &fonts::DejaVu40);

    bm_reset_clip();
    s_gfx_initialized = true;
}

bool bm_gfx_begin_frame(int16_t fb_w, int16_t fb_h) {
    g_fb_w = (fb_w > 0) ? fb_w : 1280;
    g_fb_h = (fb_h > 0) ? fb_h : 720;
    s_fb = tab5_fb_get_backbuffer();
    bm_reset_clip();
    return (s_fb != nullptr);
}

uint16_t* bm_gfx_fb(void) {
    return s_fb;
}

void bm_set_clip(int16_t x, int16_t y, int16_t w, int16_t h) {
    int16_t x1 = x + w;
    int16_t y1 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > g_fb_w) x1 = g_fb_w;
    if (y1 > g_fb_h) y1 = g_fb_h;
    if (x1 < x) x1 = x;
    if (y1 < y) y1 = y;
    s_clip_x0 = x;
    s_clip_y0 = y;
    s_clip_x1 = x1;
    s_clip_y1 = y1;
}

void bm_reset_clip(void) {
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = g_fb_w;
    s_clip_y1 = g_fb_h;
}

int32_t IRAM_ATTR bm_sin_q14(int angle_deg) {
    int a = angle_deg % 360;
    if (a < 0) a += 360;
    return s_sin_table_q14[a];
}

int32_t IRAM_ATTR bm_cos_q14(int angle_deg) {
    return bm_sin_q14(angle_deg + 90);
}

/* Unrolled 32-bit (`2 px/store`, `8 px/iter`) raw span fill */
static inline void IRAM_ATTR fill_span16(uint16_t* dst, int32_t count, uint16_t col) {
    if (count <= 0) return;
    if (((uintptr_t)dst & 2u) != 0u) {
        *dst++ = col;
        if (--count == 0) return;
    }
    const uint32_t pair = (uint32_t)col | ((uint32_t)col << 16);
    uint32_t* d32 = (uint32_t*)dst;
    int32_t n8 = count >> 3;
    while (n8-- > 0) {
        d32[0] = pair;
        d32[1] = pair;
        d32[2] = pair;
        d32[3] = pair;
        d32 += 4;
    }
    int32_t rem = count & 7;
    while (rem >= 2) {
        *d32++ = pair;
        rem -= 2;
    }
    if (rem) {
        *((uint16_t*)d32) = col;
    }
}

void IRAM_ATTR bm_hline(int16_t x, int16_t y, int16_t w, uint16_t col) {
    if (!s_fb || w <= 0 || y < s_clip_y0 || y >= s_clip_y1) return;
    int32_t x0 = x;
    int32_t x1 = (int32_t)x + w;
    if (x0 < s_clip_x0) x0 = s_clip_x0;
    if (x1 > s_clip_x1) x1 = s_clip_x1;
    if (x1 <= x0) return;
    fill_span16(s_fb + (size_t)y * g_fb_w + x0, x1 - x0, col);
}

void IRAM_ATTR bm_vline(int16_t x, int16_t y, int16_t h, uint16_t col) {
    if (!s_fb || h <= 0 || x < s_clip_x0 || x >= s_clip_x1) return;
    int32_t y0 = y;
    int32_t y1 = (int32_t)y + h;
    if (y0 < s_clip_y0) y0 = s_clip_y0;
    if (y1 > s_clip_y1) y1 = s_clip_y1;
    if (y1 <= y0) return;
    uint16_t* dst = s_fb + (size_t)y0 * g_fb_w + x;
    int32_t cnt = y1 - y0;
    while (cnt-- > 0) {
        *dst = col;
        dst += g_fb_w;
    }
}

void IRAM_ATTR bm_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col) {
    if (!s_fb || w <= 0 || h <= 0) return;
    int32_t x0 = x, y0 = y;
    int32_t x1 = (int32_t)x + w;
    int32_t y1 = (int32_t)y + h;
    if (x0 < s_clip_x0) x0 = s_clip_x0;
    if (y0 < s_clip_y0) y0 = s_clip_y0;
    if (x1 > s_clip_x1) x1 = s_clip_x1;
    if (y1 > s_clip_y1) y1 = s_clip_y1;
    if (x1 <= x0 || y1 <= y0) return;

    const int32_t rw = x1 - x0;
    uint16_t* row = s_fb + (size_t)y0 * g_fb_w + x0;
    for (int32_t yy = y0; yy < y1; ++yy) {
        fill_span16(row, rw, col);
        row += g_fb_w;
    }
}

void IRAM_ATTR bm_draw_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col) {
    if (w <= 0 || h <= 0) return;
    bm_hline(x, y, w, col);
    if (h > 1) bm_hline(x, y + h - 1, w, col);
    if (h > 2) {
        bm_vline(x, y + 1, h - 2, col);
        if (w > 1) bm_vline(x + w - 1, y + 1, h - 2, col);
    }
}

void IRAM_ATTR bm_fill_round_rect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t col) {
    if (!s_fb || w <= 0 || h <= 0) return;
    if (r <= 0) {
        bm_fill_rect(x, y, w, h, col);
        return;
    }
    if (r > kMaxCornerR) r = kMaxCornerR;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    const uint8_t* insets = s_corner_inset[r];
    for (int16_t dy = 0; dy < r; ++dy) {
        int16_t ins = insets[dy];
        bm_hline(x + ins, y + dy, w - ins * 2, col);
        bm_hline(x + ins, y + h - 1 - dy, w - ins * 2, col);
    }
    if (h > r * 2) {
        bm_fill_rect(x, y + r, w, h - r * 2, col);
    }
}

void IRAM_ATTR bm_stroke_round_rect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t col) {
    if (!s_fb || w <= 0 || h <= 0) return;
    if (r <= 1) {
        bm_draw_rect(x, y, w, h, col);
        return;
    }
    if (r > kMaxCornerR) r = kMaxCornerR;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;

    const uint8_t* insets = s_corner_inset[r];
    int16_t top_straight_ins = insets[0];
    bm_hline(x + top_straight_ins, y, w - top_straight_ins * 2, col);
    bm_hline(x + top_straight_ins, y + h - 1, w - top_straight_ins * 2, col);

    for (int16_t dy = 1; dy < r; ++dy) {
        int16_t ins      = insets[dy];
        int16_t prev_ins = insets[dy - 1];
        int16_t seg_w    = (prev_ins > ins) ? (prev_ins - ins) : 1;
        bm_hline(x + ins, y + dy, seg_w, col);
        bm_hline(x + w - ins - seg_w, y + dy, seg_w, col);

        bm_hline(x + ins, y + h - 1 - dy, seg_w, col);
        bm_hline(x + w - ins - seg_w, y + h - 1 - dy, seg_w, col);
    }
    if (h > r * 2) {
        bm_vline(x, y + r, h - r * 2, col);
        bm_vline(x + w - 1, y + r, h - r * 2, col);
    }
}

void IRAM_ATTR bm_stroke_round_rect2(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t col) {
    bm_stroke_round_rect(x, y, w, h, r, col);
    if (w > 4 && h > 4) {
        bm_stroke_round_rect(x + 1, y + 1, w - 2, h - 2, (r > 1) ? (r - 1) : 0, col);
    }
}

void IRAM_ATTR bm_draw_card(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r,
                            uint16_t fill_col, uint16_t border_col, uint16_t top_accent_col) {
    bm_fill_round_rect(x, y, w, h, r, fill_col);
    if (top_accent_col != 0 && h > 10) {
        int16_t ar = (r > kMaxCornerR) ? kMaxCornerR : r;
        if (ar * 2 > w) ar = w / 2;
        const uint8_t* insets = s_corner_inset[ar];
        for (int16_t dy = 0; dy < 5; ++dy) {
            int16_t ins = (dy < ar) ? insets[dy] : 0;
            bm_hline(x + ins, y + dy, w - ins * 2, top_accent_col);
        }
    }
    bm_stroke_round_rect(x, y, w, h, r, border_col);
}

void IRAM_ATTR bm_fill_circle(int16_t cx, int16_t cy, int16_t r, uint16_t col) {
    if (!s_fb || r < 0) return;
    if (r == 0) {
        bm_hline(cx, cy, 1, col);
        return;
    }
    int16_t x = r;
    int16_t y = 0;
    int16_t err = 1 - r;

    bm_hline(cx - r, cy, r * 2 + 1, col);
    while (x >= y) {
        if (y > 0) {
            bm_hline(cx - x, cy + y, x * 2 + 1, col);
            bm_hline(cx - x, cy - y, x * 2 + 1, col);
        }
        if (x != y && y > 0) {
            bm_hline(cx - y, cy + x, y * 2 + 1, col);
            bm_hline(cx - y, cy - x, y * 2 + 1, col);
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

static inline void IRAM_ATTR put_px(int16_t x, int16_t y, uint16_t col) {
    if (x >= s_clip_x0 && x < s_clip_x1 && y >= s_clip_y0 && y < s_clip_y1) {
        s_fb[(size_t)y * g_fb_w + x] = col;
    }
}

void IRAM_ATTR bm_draw_circle(int16_t cx, int16_t cy, int16_t r, uint16_t col) {
    if (!s_fb || r <= 0) return;
    int16_t x = r;
    int16_t y = 0;
    int16_t err = 1 - r;
    while (x >= y) {
        put_px(cx + x, cy + y, col);
        put_px(cx - x, cy + y, col);
        put_px(cx + x, cy - y, col);
        put_px(cx - x, cy - y, col);
        put_px(cx + y, cy + x, col);
        put_px(cx - y, cy + x, col);
        put_px(cx + y, cy - x, col);
        put_px(cx - y, cy - x, col);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

void IRAM_ATTR bm_draw_ring(int16_t cx, int16_t cy, int16_t r, int16_t thickness, uint16_t col) {
    for (int16_t t = 0; t < thickness; ++t) {
        if (r - t > 0) bm_draw_circle(cx, cy, r - t, col);
    }
}

void IRAM_ATTR bm_draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t col) {
    if (!s_fb) return;
    if (y0 == y1) {
        if (x0 > x1) { int16_t t = x0; x0 = x1; x1 = t; }
        bm_hline(x0, y0, x1 - x0 + 1, col);
        return;
    }
    if (x0 == x1) {
        if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; }
        bm_vline(x0, y0, y1 - y0 + 1, col);
        return;
    }

    int32_t dx = abs((int)x1 - (int)x0);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = -abs((int)y1 - (int)y0);
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;

    while (true) {
        put_px(x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        int32_t e2 = err << 1;
        if (e2 >= dy) { err += dy; x0 = (int16_t)(x0 + sx); }
        if (e2 <= dx) { err += dx; y0 = (int16_t)(y0 + sy); }
    }
}

void IRAM_ATTR bm_draw_thick_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t radius, uint16_t col) {
    if (!s_fb) return;
    if (radius <= 0) {
        bm_draw_line(x0, y0, x1, y1, col);
        return;
    }
    if (radius == 1) {
        bm_draw_line(x0, y0, x1, y1, col);
        if (abs(x1 - x0) >= abs(y1 - y0)) {
            bm_draw_line(x0, y0 + 1, x1, y1 + 1, col);
        } else {
            bm_draw_line(x0 + 1, y0, x1 + 1, y1, col);
        }
        return;
    }

    /* Smooth brush-stamp interpolation for finger-paint & thick vectors */
    int32_t dx = (int32_t)x1 - x0;
    int32_t dy = (int32_t)y1 - y0;
    int32_t steps = (abs(dx) > abs(dy)) ? abs(dx) : abs(dy);
    int32_t stride = (radius > 4) ? (radius / 2) : 1;
    if (steps == 0) {
        bm_fill_circle(x0, y0, radius, col);
        return;
    }
    for (int32_t i = 0; i <= steps; i += stride) {
        int16_t px = (int16_t)(x0 + (dx * i) / steps);
        int16_t py = (int16_t)(y0 + (dy * i) / steps);
        bm_fill_circle(px, py, radius, col);
    }
    bm_fill_circle(x1, y1, radius, col);
}

void IRAM_ATTR bm_fill_triangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t col) {
    if (!s_fb) return;
    /* Sort vertices by Y ascending */
    if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y1 > y2) { int16_t t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }

    if (y0 == y2) {
        int16_t minx = x0, maxx = x0;
        if (x1 < minx) minx = x1;
        if (x2 < minx) minx = x2;
        if (x1 > maxx) maxx = x1;
        if (x2 > maxx) maxx = x2;
        bm_hline(minx, y0, maxx - minx + 1, col);
        return;
    }

    int32_t total_h = y2 - y0;
    for (int16_t y = y0; y <= y2; ++y) {
        bool second_half = (y > y1) || (y1 == y0);
        int32_t seg_h = second_half ? (y2 - y1) : (y1 - y0);
        if (seg_h == 0) continue;
        int32_t xa = x0 + ((int32_t)(x2 - x0) * (y - y0)) / total_h;
        int32_t xb = second_half
                     ? (x1 + ((int32_t)(x2 - x1) * (y - y1)) / seg_h)
                     : (x0 + ((int32_t)(x1 - x0) * (y - y0)) / seg_h);
        if (xa > xb) { int32_t t = xa; xa = xb; xb = t; }
        bm_hline((int16_t)xa, y, (int16_t)(xb - xa + 1), col);
    }
}

void IRAM_ATTR bm_blit_rgb565(int16_t dst_x, int16_t dst_y, int16_t src_w, int16_t src_h, const uint16_t* src) {
    if (!s_fb || !src || src_w <= 0 || src_h <= 0) return;

    int32_t sx0 = 0, sy0 = 0;
    int32_t dx0 = dst_x, dy0 = dst_y;
    int32_t cw = src_w, ch = src_h;

    if (dx0 < s_clip_x0) { int32_t d = s_clip_x0 - dx0; sx0 += d; cw -= d; dx0 = s_clip_x0; }
    if (dy0 < s_clip_y0) { int32_t d = s_clip_y0 - dy0; sy0 += d; ch -= d; dy0 = s_clip_y0; }
    if (dx0 + cw > s_clip_x1) cw = s_clip_x1 - dx0;
    if (dy0 + ch > s_clip_y1) ch = s_clip_y1 - dy0;
    if (cw <= 0 || ch <= 0) return;

    const size_t row_bytes = (size_t)cw * sizeof(uint16_t);
    const uint16_t* srow = src + (size_t)sy0 * src_w + sx0;
    uint16_t*       drow = s_fb + (size_t)dy0 * g_fb_w + dx0;

    for (int32_t y = 0; y < ch; ++y) {
        memcpy(drow, srow, row_bytes);
        srow += src_w;
        drow += g_fb_w;
    }
}

void IRAM_ATTR bm_blit_waterfall_2x(int16_t dst_x, int16_t dst_y,
                                    int16_t grid_w, int16_t grid_h,
                                    int16_t head_row,
                                    const uint8_t* ring_idx,
                                    const uint16_t lut256[256]) {
    if (!s_fb || !ring_idx || !lut256 || grid_w <= 0 || grid_h <= 0) return;
    if (dst_x < 0 || dst_y < 0 || (dst_x + grid_w * 2) > g_fb_w || (dst_y + grid_h * 2) > g_fb_h) {
        return;
    }

    uint16_t* drow0 = s_fb + (size_t)dst_y * g_fb_w + dst_x;
    for (int16_t ry = 0; ry < grid_h; ++ry) {
        int16_t ring_y = head_row + ry;
        if (ring_y >= grid_h) ring_y -= grid_h;
        const uint8_t* srow = ring_idx + (size_t)ring_y * grid_w;
        uint16_t* drow1 = drow0 + g_fb_w;

        if (((uintptr_t)drow0 & 2u) == 0u) {
            uint32_t* d32_0 = (uint32_t*)drow0;
            uint32_t* d32_1 = (uint32_t*)drow1;
            for (int16_t rx = 0; rx < grid_w; ++rx) {
                uint16_t c = lut256[srow[rx]];
                uint32_t pair = (uint32_t)c | ((uint32_t)c << 16);
                d32_0[rx] = pair;
                d32_1[rx] = pair;
            }
        } else {
            for (int16_t rx = 0; rx < grid_w; ++rx) {
                uint16_t c = lut256[srow[rx]];
                drow0[rx * 2]     = c;
                drow0[rx * 2 + 1] = c;
                drow1[rx * 2]     = c;
                drow1[rx * 2 + 1] = c;
            }
        }
        drow0 += g_fb_w * 2;
    }
}

void bm_draw_lock_icon(int16_t cx, int16_t cy, bool locked, uint16_t fg_col, uint16_t bg_col) {
    /* Shackle */
    int16_t sy = locked ? (cy - 5) : (cy - 8);
    bm_draw_circle(cx, sy, 6, fg_col);
    bm_draw_circle(cx, sy, 5, fg_col);
    bm_fill_rect(cx - 7, sy + 1, 15, 7, bg_col);
    bm_fill_rect(cx - 6, sy, 2, 7, fg_col);
    if (locked) {
        bm_fill_rect(cx + 5, sy, 2, 7, fg_col);
    } else {
        bm_fill_rect(cx + 5, sy, 2, 3, fg_col);
    }
    /* Padlock Body */
    bm_fill_round_rect(cx - 8, cy - 1, 17, 13, 3, fg_col);
    /* Keyhole */
    bm_fill_circle(cx, cy + 4, 2, bg_col);
    bm_fill_rect(cx - 1, cy + 5, 3, 4, bg_col);
}

void bm_draw_house_icon(int16_t cx, int16_t cy, int16_t size, uint16_t fg_col, uint16_t door_col) {
    int16_t half = size / 2;
    /* Pitched Roof Triangle */
    bm_fill_triangle(cx, cy - half, cx - half - 2, cy - 1, cx + half + 2, cy - 1, fg_col);
    /* Chimney */
    bm_fill_rect(cx + half / 2 - 1, cy - half + 2, 5, half / 2 + 2, fg_col);
    /* House Walls */
    int16_t bw = (size * 3) / 4;
    int16_t bh = half + 2;
    bm_fill_round_rect(cx - bw / 2, cy - 2, bw, bh, 2, fg_col);
    /* Open Doorway */
    int16_t dw = size / 4 + 2;
    int16_t dh = (bh * 3) / 5;
    bm_fill_round_rect(cx - dw / 2, cy - 2 + bh - dh, dw, dh, 2, door_col);
}

int16_t bm_text_width(const char* str, BmFontId font_id) {
    if (!str || !*str) return 0;
    const BmFontBank& bank = s_fonts[(int)font_id % BM_FONT_COUNT];
    int32_t w = 0;
    while (*str) {
        uint8_t c = (uint8_t)(*str++);
        if (c >= kFirstChar && c <= kLastChar) {
            w += bank.glyphs[c - kFirstChar].x_adv;
        }
    }
    return (int16_t)w;
}

int16_t bm_font_ascent(BmFontId font_id) {
    return (int16_t)s_fonts[(int)font_id % BM_FONT_COUNT].cap_ascent;
}

void IRAM_ATTR bm_draw_string(int16_t x, int16_t y, const char* str,
                              uint16_t fg_565, uint16_t bg_565,
                              BmFontId font_id, BmTextAlign align) {
    if (!s_fb || !str || !*str) return;
    const BmFontBank& bank = s_fonts[(int)font_id % BM_FONT_COUNT];
    if (!bank.pool) return;

    int16_t tw  = bm_text_width(str, font_id);
    int16_t asc = (int16_t)bank.cap_ascent;

    int32_t cur_x = x;
    int32_t base_y = y;

    switch (align) {
        case BM_ALIGN_TOP_LEFT:   base_y = y + asc; break;
        case BM_ALIGN_TOP_CENTER: cur_x -= tw / 2; base_y = y + asc; break;
        case BM_ALIGN_TOP_RIGHT:  cur_x -= tw;     base_y = y + asc; break;
        case BM_ALIGN_MID_LEFT:   base_y = y + (asc / 2); break;
        case BM_ALIGN_MID_CENTER: cur_x -= tw / 2; base_y = y + (asc / 2); break;
        case BM_ALIGN_MID_RIGHT:  cur_x -= tw;     base_y = y + (asc / 2); break;
        case BM_ALIGN_BOT_CENTER: cur_x -= tw / 2; base_y = y; break;
    }

    const bool transparent = (bg_565 == BM_TRANSPARENT_BG);
    uint16_t lut[4];
    lut[0] = bg_565;
    lut[1] = transparent ? fg_565 : bm_blend565(fg_565, bg_565, 84);
    lut[2] = transparent ? fg_565 : bm_blend565(fg_565, bg_565, 176);
    lut[3] = fg_565;

    while (*str) {
        uint8_t c = (uint8_t)(*str++);
        if (c < kFirstChar || c > kLastChar) continue;
        const BmGlyph& g = bank.glyphs[c - kFirstChar];
        if (g.mask_2bpp && g.w > 0 && g.h > 0) {
            int32_t gx0 = cur_x + g.x_off;
            int32_t gy0 = base_y + g.y_off;

            if (gx0 + g.w > s_clip_x0 && gx0 < s_clip_x1 &&
                gy0 + g.h > s_clip_y0 && gy0 < s_clip_y1) {
                int32_t yy_start = (gy0 < s_clip_y0) ? (s_clip_y0 - gy0) : 0;
                int32_t yy_end   = (gy0 + g.h > s_clip_y1) ? (s_clip_y1 - gy0) : g.h;
                int32_t xx_start = (gx0 < s_clip_x0) ? (s_clip_x0 - gx0) : 0;
                int32_t xx_end   = (gx0 + g.w > s_clip_x1) ? (s_clip_x1 - gx0) : g.w;

                for (int32_t yy = yy_start; yy < yy_end; ++yy) {
                    const uint8_t* mrow = g.mask_2bpp + (size_t)yy * g.row_bytes;
                    uint16_t*      drow = s_fb + (size_t)(gy0 + yy) * g_fb_w + gx0;
                    if (!transparent) {
                        for (int32_t xx = xx_start; xx < xx_end; ++xx) {
                            uint8_t b = mrow[xx >> 2];
                            uint8_t a = (b >> ((3 - (xx & 3)) << 1)) & 3u;
                            if (a) drow[xx] = lut[a];
                        }
                    } else {
                        for (int32_t xx = xx_start; xx < xx_end; ++xx) {
                            uint8_t b = mrow[xx >> 2];
                            uint8_t a = (b >> ((3 - (xx & 3)) << 1)) & 3u;
                            if (a >= 2u) drow[xx] = fg_565;
                        }
                    }
                }
            }
        }
        cur_x += g.x_adv;
    }
}
