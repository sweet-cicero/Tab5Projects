#include "ui_boot.h"
#include "ui_gfx.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

// The generator uses the same Ice Cut paths, fonts and light as the browser.
extern const uint8_t art[] asm("_binary_src_ui_ice_rgb_start");
constexpr int64_t DurationUs = 3000000;
constexpr int Impact = 225, Sweep = 1715, Shine = 1971, End = Shine + 780;
constexpr int Surface = 1280 * 720;

int phase(int ms, int start, int duration) {
    return std::clamp((ms - start) * 256 / duration, 0, 256);
}

int ease(int t) {
    int u = 256 - t;
    return 256 - ((u * u * u) >> 16);
}

struct Blade {
    int x, y;
};

// The five low bits of each color component hold the blend remainder.
static inline uint32_t expand(uint32_t c) {
    return (c | (c << 16)) & 0x07e0f81f;
}

static inline uint16_t pack(uint32_t value) {
    return ((value >> 5) & 0xf81f) | ((value >> 21) & 0x07e0);
}

static inline uint16_t blend(uint16_t fg, uint16_t bg, int opacity) {
    const int a = opacity >> 3;
    return pack(expand(fg) * a + expand(bg) * (32 - a));
}

void* cacheMemory(size_t size) {
    auto* ptr = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return ptr ? ptr : heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

struct Span {
    const uint16_t* pixels;
    uint16_t y, x, size;
};

struct Scene {
    uint16_t* background;
    const uint16_t* title = nullptr;
    bool portrait = false;
    int width = 0, height = 0;
    int previous = -1;

    uint32_t* palette = nullptr;
    uint16_t* lightData = nullptr;
    Span* spans = nullptr;
    uint16_t* colors = nullptr;
    bool lightTried = false;

    void release() {
        free(palette);
        free(lightData);
        free(spans);
        free(colors);
        palette = nullptr;
        lightData = colors = nullptr;
        spans = nullptr;
        lightTried = false;
    }

    ~Scene() { release(); }

    // Store the weighted foreground once per tint. Each pixel needs one index and five bits for the background weight.
    void cacheLight() {
        lightTried = true;
        const auto* first = reinterpret_cast<const uint16_t*>(art + 8);
        size_t words = 1;
        for (auto* p = first; *p != 65535; p += 3 + 2 * p[2]) words += 3 + p[2];
        palette = static_cast<uint32_t*>(cacheMemory(2048 * sizeof(uint32_t)));
        if (!palette) return;
        // Keep the sequential light data in PSRAM. Leave SRAM for audio and USB.
        lightData = static_cast<uint16_t*>(heap_caps_malloc(words * sizeof(uint16_t),
                                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!lightData) {
            free(palette);
            palette = nullptr;
            return;
        }
        memset(palette, 0, 2048 * sizeof(uint32_t));
        auto* out = lightData;
        for (auto* p = first; *p != 65535; p += 3 + 2 * p[2]) {
            *out++ = p[0];
            *out++ = p[1];
            *out++ = p[2];
            for (int i = 0; i < p[2]; ++i) {
                uint32_t a = p[4 + 2*i] >> 3;
                uint32_t tint = expand(p[3 + 2*i]) * a;
                uint32_t slot = (tint * 2654435761u) >> 21;
                int probes = 0;
                while (palette[slot] && palette[slot] != tint && probes < 2048) {
                    slot = (slot + 1) & 2047;
                    ++probes;
                }
                if (probes == 2048 || !a || !tint) {
                    free(lightData);
                    free(palette);
                    lightData = nullptr;
                    palette = nullptr;
                    return;
                }
                palette[slot] = tint;
                *out++ = (slot << 5) | (32 - a);
            }
        }
        *out = 65535;
    }

    // The index lets a frame skip hidden title pixels without a flash read for each span.
    void cacheTitle() {
        free(spans);
        free(colors);
        int count = 0, total = 0;
        for (auto* p = title; *p != 65535; p += 3 + p[2]) {
            ++count;
            total += p[2];
        }
        spans = static_cast<Span*>(cacheMemory((count + 1) * sizeof(Span)));
        colors = nullptr;
        if (!spans) return;
        colors = static_cast<uint16_t*>(heap_caps_malloc(total * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        auto* dst = colors;
        Span* span = spans;
        for (auto* p = title; *p != 65535; p += 3 + p[2]) {
            *span++ = {dst ? dst : p + 3, p[0], p[1], p[2]};
            if (dst) {
                memcpy(dst, p + 3, 2 * p[2]);
                dst += p[2];
            }
        }
        span->y = 65535;
    }

    void load() {
        width = g_fb_w;
        height = g_fb_h;
        portrait = width < height;
        uint32_t offset;
        memcpy(&offset, art + (portrait ? 4 : 0), sizeof(offset));
        const uint8_t* rgb = art + offset;
        // Ordered dithering keeps the dark blue gradient smooth on an RGB565 panel.
        constexpr uint8_t dither[4][4] = {{0,4,1,5}, {6,2,7,3}, {1,5,0,4}, {7,3,6,2}};
        for (int y = 0; y < height; y += 4) {
            for (int x = 0; x < width; x += 4, rgb += 3) {
                for (int j = 0; j < 4 && y + j < height; ++j) {
                    auto* out = background + (y + j) * width + x;
                    for (int i = 0; i < 4 && x + i < width; ++i) {
                        int step = dither[j][i];
                        uint8_t r = (uint8_t)std::min(255, (int)rgb[0] + step);
                        uint8_t g = (uint8_t)std::min(255, (int)rgb[1] + step / 2);
                        uint8_t b = (uint8_t)std::min(255, (int)rgb[2] + step);
                        out[i] = BM_RGB565(r, g, b);
                    }
                }
            }
        }
        title = reinterpret_cast<const uint16_t*>(rgb);
        if (!lightTried) cacheLight();
        cacheTitle();
        previous = -1;
    }

    Blade position(int ms) const {
        if (ms < Impact) {
            int distance = portrait ? 343 : 618;
            return {width / 2 - distance * ease(phase(ms, 0, Impact)) / 256, portrait ? 526 : 347};
        }
        int t = std::min(ms - Impact, Sweep);
        if (!portrait) return {22 + t * 1236 / Sweep, 347};
        constexpr int turn = Sweep * 55 / 100;
        if (t < turn) return {17 + t * 686 / turn, 526};
        return {79 + (t - turn) * 562 / (Sweep - turn), 736};
    }

    void light(Blade head, bool opening, bool erase) {
        auto* fb = bm_gfx_fb();
        if (opening) {
            int first = std::max(0, head.x - 124), stop = std::min(width, head.x + 125);
            int y0 = std::max(0, head.y - 42), y1 = std::min(height - 1, head.y + 42);
            if (first >= stop || y0 > y1) return;
            tab5_fb_mark_dirty(first, y0, stop - first, y1 - y0 + 1);
            for (int yy = y0; yy <= y1; ++yy) {
                int j = yy - head.y;
                int row = yy * width;
                if (erase) {
                    memcpy(fb + row + first, background + row + first, 2 * (stop - first));
                    continue;
                }
                int dy = j * j / 14;
                for (int i = first - head.x; i < stop - head.x; ++i) {
                    int fade = 128 - dy - i * i / 98;
                    if (abs(j) < 3) fade = std::max(fade, 255 - abs(i) - 52 * abs(j));
                    if (fade >= 8) {
                        auto& pixel = fb[row + head.x + i];
                        pixel = blend(0x9fff, pixel, fade);
                    }
                }
            }
            return;
        }
        const uint16_t* p = lightData ? lightData : reinterpret_cast<const uint16_t*>(art + 8);
        while (*p != 65535) {
            int y = head.y + p[0] - 210, x = head.x + p[1] - 176, count = p[2];
            p += 3;
            int first = std::max(0, -x), stop = std::min(count, width - x);
            if (y >= 0 && y < height && first < stop) {
                tab5_fb_mark_dirty(x + first, y, stop - first, 1);
                int index = y * width + x + first;
                auto* line = fb + index;
                if (erase) {
                    memcpy(line, background + index, 2 * (stop - first));
                } else if (lightData) {
                    for (int i = first; i < stop; ++i) {
                        uint16_t key = p[i];
                        *line = pack(palette[key >> 5] + expand(*line) * (key & 31));
                        ++line;
                    }
                } else {
                    for (int i = first; i < stop; ++i, ++line)
                        *line = blend(p[2*i], *line, p[2*i+1]);
                }
            }
            p += lightData ? count : count * 2;
        }
    }

    void draw(int ms) {
        const bool full = previous < 0;
        const int maker = portrait ? 340 : 180, owner = portrait ? 925 : 521;
        const int rise = ease(phase(ms, 40, 420)), fade = ease(phase(ms, 1440, 620));
        const int shine = phase(ms, Shine, 780);
        const int burst = int(87 * sinf(phase(ms, Shine, 360) * 0.0122718463f));
        const int flash = 256 - phase(ms, Shine, 360);
        const Blade head = position(ms), last = position(std::max(0, previous));
        const int center = width / 2;
        auto* pixels = bm_gfx_fb();
        auto restore = [&](int x, int y, int w, int h) {
            int x0 = std::max(0, x), y0 = std::max(0, y);
            int x1 = std::min(width, x + w), y1 = std::min(height, y + h);
            if (x0 >= x1 || y0 >= y1) return;
            for (int j = y0; j < y1; ++j)
                memcpy(pixels + width * j + x0, background + width * j + x0, 2 * (x1 - x0));
            tab5_fb_mark_dirty(x0, y0, x1 - x0, y1 - y0);
        };
        if (full) {
            memcpy(pixels, background, Surface * 2);
            tab5_fb_mark_all_dirty();
        } else {
            if (previous < Impact + Sweep) light(last, previous < Impact, true);
            if (previous < 460) restore(center - 190, maker - 42, 380, 70);
            if (ms >= 1440 && previous < 2060) restore(center - 312, owner - 24, 624, 64);
        }

        const uint16_t* p = title;
        const Span* span = spans;
        while (span ? span->y != 65535 : *p != 65535) {
            int y = span ? span->y : p[0];
            int x = span ? span->x : p[1];
            int n = span ? span->size : p[2];
            const uint16_t* src = span ? span->pixels : p + 3;
            if (span) ++span;
            else p = src + n;
            const bool top = y < maker + 48;
            if (top || y > owner - 48) {
                const bool word = top && abs(x - center) < 182;
                const int offset = top ? (word ? -20 * (256 - rise) / 256 : 0) : 17 * (256 - fade) / 256;
                const int ry = y + offset;
                if (ry < 0 || ry >= height) continue;
                const int opacity = top ? ease(phase(ms, 0, Impact)) : fade;
                if (!opacity) continue;
                const int x0 = std::max(0, x), x1 = std::min(width, x + n);
                if (x0 >= x1) continue;
                const bool changing = top ? previous < 460 || (ms >= Shine && previous < 2394 &&
                    x + n > center - 222 && x < center + 222) : previous < 2060;
                if (!full && !changing && (previous >= Impact + Sweep ||
                    abs(ry - last.y) > 210 || x + n <= last.x - 176 || x >= last.x + 176)) continue;
                if (!full && changing) tab5_fb_mark_dirty(x0, ry, x1 - x0, 1);
                auto* out = pixels + ry * width;
                const auto* bg = background + ry * width;
                for (int i = x0; i < x1; ++i) {
                    int distance = abs(i - center);
                    uint16_t color = src[i - x];
                    if (top && distance >= 222 && (distance - 222) * 256 > (portrait ? 122 : 322) * rise) continue;
                    if (top && distance >= 182 && distance < 222) {
                        int tick = std::clamp((distance - 182) / 12, 0, 2);
                        int delta = ms - (tick == 0 ? Shine : tick == 1 ? 2079 : 2154);
                        if (delta < 0) color = BM_RGB565(48,90,118);
                        else if (delta < 240) color = blend(0xbfff, color, (240 - delta) / 2);
                    }
                    out[i] = opacity == 256 ? color : blend(color, bg[i], opacity);
                }
                continue;
            }

            if (y < 0 || y >= height) continue;
            const int cy = portrait ? (y < 640 ? 526 : 736) : 347;
            if (ms < Impact || cy > head.y) continue;
            const int edge = cy < head.y ? width + 300 : head.x - (y - cy) * 16 / 100;
            const int bias = 90 + (y - cy) * 55 / 100 + (portrait && cy == 736 ? 610 : 0);
            const int glint = shine * 1593 / 256 - bias;
            auto* out = pixels + y * width;
            int first = std::max(0, x), stop = std::min(width, x + n);
            if (!full && ms < Shine) {
                // The outline only advances. Keep completed pixels except under the previous light.
                stop = std::min(stop, edge + 111);
                if (previous >= Impact && cy <= last.y) {
                    int left = cy < last.y ? width : last.x - (y - cy) * 16 / 100 - 135;
                    if (previous < Impact + Sweep && abs(y - last.y) <= 210) left = std::min(left, last.x - 176);
                    first = std::max(first, left);
                    if (cy < last.y) stop = std::min(stop, last.x + 176);
                }
            } else if (previous >= Shine + 360) {
                first = std::max(first, phase(previous, Shine, 780) * 1593 / 256 - bias - 142);
                stop = std::min(stop, glint + 143);
            }
            if (stop <= first) continue;
            if (!full) tab5_fb_mark_dirty(first, y, stop - first, 1);
            if (edge - stop > 140 && burst == 0 && (shine == 0 || shine == 256 || glint + 143 < first || glint - 143 > stop)) {
                memcpy(out + first, src + first - x, (stop - first) * 2);
                continue;
            }
            for (int i = first; i < stop; ++i) {
                const int d = edge - i;
                uint16_t color = src[i - x];
                if (d < 0) {
                    // Draw the leading outline before the light fills each letter.
                    if (d >= -110 && (color & 0x7e0) > 0x4a0)
                        out[i] = blend(0x7eff, background[y * width + i], 155 + d);
                    continue;
                }
                if (d < 136 && flash) color = blend(0x97ff, color, (136 - d) * flash / 137);
                if (burst > 0) color = blend(0xdfff, color, burst);
                if (shine > 0 && shine < 256) {
                    int amount = 142 - abs(i - glint);
                    if (amount > 0) color = blend(0xcfff, color, amount);
                }
                out[i] = color;
            }
        }
        if (ms < Impact + Sweep) light(head, ms < Impact, false);
        previous = ms;
        tab5_display_present();
    }
};

} // namespace

void ui_boot_run(void (*prepareHome)()) {
    bm_gfx_init();
    auto* bg = static_cast<uint16_t*>(heap_caps_malloc(Surface * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!bg || !bm_gfx_begin_frame(tab5_display_width(), tab5_display_height())) {
        free(bg);
        prepareHome();
        tab5_fb_present_dirty();
        return;
    }
    Scene scene{bg};
    scene.load();
    const auto startOrientation = tab5_display_get_orientation();
    auto orientation = startOrientation;
    scene.draw(0);
    const int64_t start = esp_timer_get_time();
    tab5_audio_play_sfx(TAB5_SFX_POWERUP);
    unsigned frames = 1;
    int64_t next = 1000000 / 60;
    while (true) {
        int64_t elapsed = esp_timer_get_time() - start;
        if (elapsed >= DurationUs - 180000) break;
        TickType_t delay = next > elapsed ? pdMS_TO_TICKS((next - elapsed + 999) / 1000) : 1;
        vTaskDelay(delay ? delay : 1);
        elapsed = esp_timer_get_time() - start;
        next = (elapsed * 60 / 1000000 + 1) * 1000000 / 60;
        tab5_hal_update();
        auto current = tab5_display_get_orientation();
        if (scene.previous >= End && current == orientation) continue;
        if (!bm_gfx_begin_frame(tab5_display_width(), tab5_display_height())) break;
        if (current != orientation) {
            scene.load();
            orientation = current;
        }
        scene.draw(elapsed / 1000);
        ++frames;
    }
    if (scene.previous < End) scene.draw(End);
    scene.release();
    free(bg);
    prepareHome();
    while (esp_timer_get_time() - start < DurationUs) vTaskDelay(1);
    const int64_t ready = esp_timer_get_time();
    tab5_fb_present_dirty();
    Serial.printf("[TRACE] Ice Cut title visible for %lld ms. Frames=%u. Rot=%d->%d. Home transfer=%lld us\n",
                  (ready - start) / 1000, frames, (int)startOrientation, (int)orientation,
                  esp_timer_get_time() - ready);
}
