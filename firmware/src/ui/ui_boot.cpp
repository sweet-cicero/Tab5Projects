#include "ui_boot.h"
#include "ui_gfx.h"
#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int64_t DurationUs = 3000 * 1000;
constexpr uint16_t Background = BM_RGB565(0x08, 0x12, 0x1e);
constexpr uint16_t Accent = BM_RGB565(0x6b, 0xd6, 0xff);
constexpr uint16_t White = BM_RGB565(0xea, 0xff, 0xff);
constexpr char Owner[] = "Property of Donald Lloyd Massey III";

// GHOST TRAP uses the outlines, slant, and stroke order from mockups/ghosttrap/loss.js.
struct Point { uint8_t x, y; };
struct Contour { int x, count; Point points[16]; };

constexpr Contour Ghost[] = {
    {  0, 14, {{81,0},{16,0},{0,16},{0,76},{16,92},{81,92},{81,38},{39,38},{39,56},{60,56},{60,73},{21,73},{21,19},{81,19}}},
    { 93, 12, {{0,0},{21,0},{21,36},{61,36},{61,0},{82,0},{82,92},{61,92},{61,55},{21,55},{21,92},{0,92}}},
    {187,  8, {{0,16},{16,0},{66,0},{82,16},{82,76},{66,92},{16,92},{0,76}}},
    {187,  4, {{22,19},{60,19},{60,73},{22,73}}},
    {281, 16, {{80,0},{14,0},{0,14},{0,45},{12,56},{59,56},{59,73},{0,73},{0,92},{66,92},{80,78},{80,49},{68,37},{21,37},{21,19},{80,19}}},
    {373,  8, {{0,0},{84,0},{84,19},{53,19},{53,92},{31,92},{31,19},{0,19}}}
};
constexpr Contour Trap[] = {
    {  0,  8, {{0,0},{84,0},{84,19},{53,19},{53,92},{31,92},{31,19},{0,19}}},
    { 96, 12, {{0,0},{66,0},{82,16},{82,45},{68,59},{61,59},{84,92},{59,92},{37,60},{21,60},{21,92},{0,92}}},
    { 96,  4, {{21,19},{61,19},{61,41},{21,41}}},
    {192, 10, {{0,92},{0,16},{16,0},{66,0},{82,16},{82,92},{61,92},{61,62},{21,62},{21,92}}},
    {192,  4, {{21,19},{61,19},{61,44},{21,44}}},
    {286,  8, {{0,0},{66,0},{82,16},{82,46},{66,62},{21,62},{21,92},{0,92}}},
    {286,  4, {{21,19},{61,19},{61,43},{21,43}}}
};
constexpr int GhostWidth = 469;
constexpr int TrapWidth = 380;
constexpr int Gap = 32;

struct Tint { uint16_t color; uint8_t alpha; };

struct Frame {
    // Keep finished letters in the work buffer. Redraw tiles under the old and new effects.
    uint64_t tiles[40] = {};
    uint64_t repaint[40] = {};
    bool measure = false;
    float progress = 0;
    Tint glow[256];
    uint16_t glowOnBackground[256];

    Frame() {
        // Index the gradient by squared distance to avoid a square root per pixel.
        for (int i = 0; i < 256; ++i) {
            float r = sqrtf(i / 255.0f);
            if (r < .26f) {
                float t = r / .26f;
                glow[i] = {bm_blend565(BM_RGB565(41,140,255), BM_RGB565(203,254,255), t * 255),
                           (uint8_t)(242 - 104 * t)};
            } else {
                float t = (1 - r) / .74f;
                glow[i] = {bm_blend565(BM_RGB565(41,140,255), BM_RGB565(19,96,223), t * 255),
                           (uint8_t)(138 * t)};
            }
            glowOnBackground[i] = bm_blend565(glow[i].color, Background, glow[i].alpha);
        }
    }

    void mark(int x0, int y0, int x1, int y1) {
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= g_fb_w) x1 = g_fb_w - 1;
        if (y1 >= g_fb_h) y1 = g_fb_h - 1;
        if (x0 > x1 || y0 > y1) return;
        const uint64_t mask = (2ULL << (y1 / 32)) - (1ULL << (y0 / 32));
        for (int i = x0 / 32; i <= x1 / 32; ++i) tiles[i] |= mask;
        if (!measure) tab5_fb_mark_dirty(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    }

    void clear(bool full) {
        if (full) {
            bm_fill_rect(0, 0, g_fb_w, g_fb_h, Background);
            tab5_fb_mark_all_dirty();
            memset(repaint, 0xff, sizeof(repaint));
        } else {
            for (int i = 0; i < 40; ++i) {
                repaint[i] |= tiles[i];
                uint64_t bits = repaint[i];
                while (bits) {
                    int first = __builtin_ctzll(bits);
                    int count = __builtin_ctzll(~(bits >> first));
                    bits &= ~(((1ULL << count) - 1) << first);
                    bm_fill_rect(32 * i, 32 * first, 32, 32 * count, Background);
                    tab5_fb_mark_dirty(32 * i, 32 * first, 32, 32 * count);
                }
            }
        }
        measure = false;
    }

    void flash(float cx, float cy, float scale) {
        float radius = 148 * scale;
        int x0 = (int)fmaxf(0, cx - .32f * radius);
        int x1 = (int)fminf(g_fb_w - 1, cx + .32f * radius);
        int y0 = (int)fmaxf(0, cy - radius);
        int y1 = (int)fminf(g_fb_h - 1, cy + radius);
        if (measure) {
            mark(x0, y0, x1, y1);
            return;
        }
        const float k = 255 / (radius * radius);
        // The widest flash spans 108 pixels on the Tab5.
        float distance[112];
        for (int x = x0; x <= x1; ++x)
            distance[x - x0] = (x - cx) * (x - cx) * (k / (.32f * .32f));
        uint16_t* pixels = bm_gfx_fb();
        for (int y = y0; y <= y1; ++y) {
            uint16_t* row = pixels + y * g_fb_w;
            float d = (y - cy) * (y - cy) * k;
            for (int x = x0; x <= x1; ++x) {
                int index = (int)(d + distance[x - x0]);
                if (index < 256) {
                    const Tint& tint = glow[index];
                    row[x] = row[x] == Background ? glowOnBackground[index]
                                                  : bm_blend565(tint.color, row[x], tint.alpha);
                }
            }
        }
        bm_vline(lroundf(cx), cy - 75 * scale, 150 * scale, BM_RGB565(166,255,255));
    }

    // Integrate coverage across the narrow axis. A beam fades at both ends.
    void line(float x0, float y0, float x1, float y1, float width, uint16_t color, float alpha, bool beam = false) {
        const bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
        const float u = steep ? y0 : x0;
        const float v = steep ? x0 : y0;
        const float end = steep ? y1 : x1;
        const float slope = ((steep ? x1 : y1) - v) / (end - u);
        const float half = .5f * width * sqrtf(1 + slope * slope);
        int first = (int)fmaxf(0, fminf(u, end));
        int last = (int)fminf((steep ? g_fb_h : g_fb_w) - 1, fmaxf(u, end) + .5f);
        if (measure) {
            // Bound a diagonal beam one tile at a time.
            for (int a = first; a <= last; a = (a | 31) + 1) {
                int b = (a | 31) < last ? (a | 31) : last;
                float start = v + (a - u) * slope;
                float stop = v + (b - u) * slope;
                int lo = (int)((start < stop ? start : stop) - half);
                int hi = (int)((start > stop ? start : stop) + half + .5f);
                if (steep) mark(lo, a, hi, b);
                else mark(a, lo, b, hi);
            }
            return;
        }
        const bool fixed = color == Accent;
        if (fixed) {
            // Finished strokes are always inside the screen.
            int left = (int)(x0 < x1 ? x0 : x1) - 3;
            int right = (int)(x0 > x1 ? x0 : x1) + 3;
            int top = (int)(y0 < y1 ? y0 : y1) - 3;
            int bottom = (int)(y0 > y1 ? y0 : y1) + 3;
            uint64_t mask = (2ULL << (bottom / 32)) - (1ULL << (top / 32));
            int col = left / 32;
            while (col <= right / 32 && !(repaint[col] & mask)) ++col;
            if (col > right / 32) return;
        }
        const int limit = steep ? g_fb_w : g_fb_h;
        const float edge = 2 / fabsf(end - u);
        uint16_t* pixels = bm_gfx_fb();
        for (int i = first; i <= last; ++i) {
            float center = v + (i - u) * slope;
            float opacity = alpha * 255;
            if (beam) {
                opacity *= 1 - fabsf(i - (u + end) * .5f) * edge;
                if (opacity < 8) continue;
            }
            int a = (int)(center - half);
            int b = (int)(center + half + .5f);
            if (a < 0) a = 0;
            if (b >= limit) b = limit - 1;
            for (int j = a; j <= b; ++j) {
                float coverage = half + .5f - fabsf(j - center);
                if (coverage <= 0) continue;
                int x = steep ? j : i, y = steep ? i : j;
                if (fixed && !(repaint[x / 32] & (1ULL << (y / 32)))) continue;
                int index = y * g_fb_w + x;
                uint8_t weight = (uint8_t)(opacity * (coverage < 1 ? coverage : 1));
                pixels[index] = weight == 255 ? color : bm_blend565(color, pixels[index], weight);
            }
        }
    }
};

struct Label {
    Frame& frame;
    float scale, width, y, phase, step;
    int index = 0;

    template<size_t N>
    void word(const Contour (&paths)[N], int offset = 0) {
        for (const Contour& path : paths) {
            for (int j = 0; j < path.count; ++j, ++index) {
                const Point& a = path.points[j];
                const Point& b = path.points[(j + 1) % path.count];
                float x = offset + path.x + a.x + (92 - a.y) * .16f;
                float dy = b.y - a.y;
                float dx = b.x - a.x - dy * .16f;
                float dist = width * phase - (x + dx * .5f);
                if (dist < -120) continue;
                // A late frame can skip the change from white to blue.
                if (frame.measure && dist >= 48 + step * width) continue;

                float length = sqrtf(dx * dx + dy * dy);
                float k = fmaxf(0, -dist / 123);
                float slide = ((index % 3 == 0 ? -1 : 1) * (190 + index * 13 % 270)) * k * k / length;
                float x0 = g_fb_w * .5f + (x + dx * slide - width * .5f) * scale;
                float y0 = g_fb_h * .5f + (y + a.y + dy * slide) * scale;
                dx *= scale;
                dy *= scale;
                frame.line(x0, y0, x0 + dx, y0 + dy, 1.9f * scale,
                           dist < 38 ? White : Accent, fminf(1, 1.08f - k));
                if (fabsf(dist) < 48 && length > 20) {
                    float cx = x0 + dx * .5f;
                    float cy = y0 + dy * .5f;
                    frame.line(cx - dx * (142 / length), cy - dy * (142 / length),
                               cx + dx * (145 / length), cy + dy * (145 / length),
                               8 * scale, BM_RGB565(55,139,255), .58f * (1 - fabsf(dist) / 48), true);
                }
            }
        }
    }

    void light() {
        if (phase > -.03f && phase < 1.05f) {
            frame.flash(g_fb_w * .5f + (phase - .5f) * width * scale, g_fb_h * .5f + (y + 46) * scale, scale);
        }
    }
};

void draw(Frame& frame, int64_t elapsed, bool full) {
    const bool tall = g_fb_h > g_fb_w;
    const float t = 5.6f * elapsed / DurationUs;
    memcpy(frame.repaint, frame.tiles, sizeof(frame.tiles));
    memset(frame.tiles, 0, sizeof(frame.tiles));
    if (t < .42f) {
        frame.clear(full);
        float fade = 1 - t / .42f;
        uint16_t color = bm_blend565(BM_RGB565(184,255,237), Background, 61 * fade);
        for (int i = 0; i < 70; ++i) {
            int x = rand() % g_fb_w, y = g_fb_h / 2 + (rand() % g_fb_h - g_fb_h / 2) * fade;
            int w = 1 + rand() % 265, h = 1 + rand() % 3;
            bm_fill_rect(x, y, w, h, color);
            frame.mark(x, y, x + w - 1, y + h - 1);
        }
        bm_fill_rect(0, g_fb_h / 2, g_fb_w, 3, color);
        frame.mark(0, g_fb_h / 2, g_fb_w - 1, g_fb_h / 2 + 2);
    } else {
        float progress = (t - .42f) / 3.2f;
        const float step = (progress - frame.progress) * 1.12f;
        frame.progress = progress;
        auto titlePass = [&]() {
            if (tall) {
                float scale = g_fb_w * .74f / (GhostWidth + 3);
                Label top{frame, scale, GhostWidth + 3, -146, progress / .58f * 1.12f - .06f, step / .58f};
                top.word(Ghost);
                top.light();
                Label bottom{frame, scale, TrapWidth + 3, -27, (progress - .58f) / .42f * 1.12f - .06f, step / .42f};
                bottom.word(Trap);
                bottom.light();
            } else {
                constexpr float width = GhostWidth + Gap + TrapWidth + 3;
                Label title{frame, g_fb_w * .66f / width, width, -94, progress * 1.12f - .06f, step};
                title.word(Ghost);
                title.word(Trap, GhostWidth + Gap);
                title.light();
            }
        };
        frame.measure = true;
        titlePass();
        frame.clear(full);
        titlePass();
    }
    bm_draw_string(g_fb_w / 2, g_fb_h * .25f, "Official DON-tech", Accent, Background, BM_FONT_24,
                   BM_ALIGN_MID_CENTER);
    // Fixed character positions match the spacing of the browser's monospaced font.
    const int advance = tall ? 18 : 17;
    int x = (g_fb_w - (int)(sizeof(Owner) - 2) * advance) / 2;
    for (const char* p = Owner; *p; ++p) {
        char letter[] = {*p, 0};
        bm_draw_string(x, g_fb_h * (tall ? .62f : .58f), letter, BM_RGB565(226,241,251),
                       Background, BM_FONT_24, BM_ALIGN_TOP_CENTER);
        x += advance;
    }
    tab5_display_present();
}

} // namespace

void ui_boot_run(void (*prepareHome)()) {
    bm_gfx_init();
    if (!bm_gfx_begin_frame(tab5_display_width(), tab5_display_height())) {
        prepareHome();
        return;
    }
    Frame frame;
    auto orientation = tab5_display_get_orientation();
    draw(frame, 0, true);
    const int64_t start = esp_timer_get_time();
    tab5_audio_play_sfx(TAB5_SFX_POWERUP);
    unsigned frames = 1;

    // Keep time from the first visible frame. Skip late frames without extending the sound.
    bool settled = false;
    int64_t next = 1000000 / 60;
    while (true) {
        int64_t elapsed = esp_timer_get_time() - start;
        if (elapsed >= DurationUs - 180000) break;
        // If a frame takes more than one interval, yield for only one tick.
        TickType_t delay = next > elapsed ? pdMS_TO_TICKS((next - elapsed + 999) / 1000) : 1;
        vTaskDelay(delay ? delay : 1);
        elapsed = esp_timer_get_time() - start;
        if (elapsed >= DurationUs) break;
        next = (elapsed * 60 / 1000000 + 1) * 1000000 / 60;
        tab5_hal_update();
        auto current = tab5_display_get_orientation();
        if (settled && current == orientation) continue;
        if (!bm_gfx_begin_frame(tab5_display_width(), tab5_display_height())) break;
        draw(frame, elapsed, current != orientation);
        ++frames;
        orientation = current;
        settled = elapsed >= 2000000;
    }
    prepareHome();
    while (esp_timer_get_time() - start < DurationUs) vTaskDelay(1);
    const int64_t ready = esp_timer_get_time();
    tab5_fb_present_dirty();
    Serial.printf("[TRACE] Title visible for %lld ms. Frames=%u. Home transfer=%lld us\n",
                  (ready-start)/1000,frames,esp_timer_get_time()-ready);
}
