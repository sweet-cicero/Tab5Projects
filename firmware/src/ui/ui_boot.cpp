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

struct Scene {
    uint16_t* background;
    const uint16_t* title = nullptr;
    bool portrait = false;
    int width = 0, height = 0;
    int previous = -1;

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
                for (int j = 0; j < 4; ++j) {
                    auto* out = background + (y + j) * width + x;
                    for (int i = 0; i < 4; ++i) {
                        int step = dither[j][i];
                        out[i] = BM_RGB565(rgb[0] + step, rgb[1] + step / 2, rgb[2] + step);
                    }
                }
            }
        }
        title = reinterpret_cast<const uint16_t*>(rgb);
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

    void light(Blade head, bool opening) {
        auto* fb = bm_gfx_fb();
        if (opening) {
            for (int j = -58; j <= 58; ++j) {
                int dy = j * j / 14;
                for (int i = std::max(-124, -head.x); i <= 124 && head.x + i < width; ++i) {
                    int fade = 128 - dy - i * i / 98;
                    if (abs(j) < 3) fade = std::max(fade, 255 - abs(i) - 52 * abs(j));
                    if (fade <= 0) continue;
                    auto& pixel = fb[(head.y + j) * width + head.x + i];
                    pixel = bm_blend565(0x9fff, pixel, fade);
                }
            }
            return;
        }
        // The sparse light sprite contains pairs of color and opacity values.
        const uint16_t* p = reinterpret_cast<const uint16_t*>(art + 8);
        while (*p != 65535) {
            int y = head.y + p[0] - 210, x = head.x + p[1] - 176, count = p[2];
            p += 3;
            auto* line = fb + y * width;
            for (int i = std::max(0, -x); i < count && x + i < width; ++i) {
                auto& pixel = line[x + i];
                pixel = bm_blend565(p[2*i], pixel, p[2*i + 1]);
            }
            p += count * 2;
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
        const bool move = previous < Impact + Sweep && ms < Shine;
        const int left = move ? std::max(0, std::min(head.x, last.x) - 180) : 0;
        const int right = move ? std::min(width, std::max(head.x, last.x) + 180) : width;
        auto* pixels = bm_gfx_fb();
        auto restore = [&](int x, int y, int w, int h) {
            for (int j = y; j < y + h; ++j)
                memcpy(pixels + width * j + x, background + width * j + x, 2 * w);
            tab5_fb_mark_dirty(x, y, w, h);
        };
        // Restore moving areas only. A late frame must also clear the previous blade.
        if (full) {
            memcpy(pixels, background, Surface * 2);
            tab5_fb_mark_all_dirty();
        } else {
            if (previous < Impact + Sweep) {
                int first = std::min(last.y, head.y) - 210;
                restore(left, first, right - left, std::max(last.y, head.y) + 210 - first);
            }
            if (previous < 460) restore(0, maker - 42, width, 70);
            if (ms >= 1440 && previous < 2060) restore(center - 330, owner - 28, 660, 76);
            if (ms >= Shine && previous < 2500) restore(center - 232, maker - 20, 464, 40);
            if (ms >= Shine) {
                tab5_fb_mark_dirty(0, portrait ? 451 : 272, width, portrait ? 372 : 160);
            }
        }

        // The spans preserve antialiased edges, metallic fills and both text lines.
        const uint16_t* p = title;
        while (*p != 65535) {
            int y = p[0], x = p[1], n = p[2];
            const uint16_t* src = p + 3;
            p = src + n;
            const bool top = y < maker + 48;
            if (top || y > owner - 48) {
                const bool word = top && abs(x - center) < 182;
                const int offset = top ? (word ? -20 * (256 - rise) / 256 : 0) : 17 * (256 - fade) / 256;
                const int opacity = top ? ease(phase(ms, 0, Impact)) : fade;
                if (!opacity) continue;
                auto* out = pixels + (y + offset) * width;
                const auto* bg = background + (y + offset) * width;
                for (int i = x; i < x + n; ++i) {
                    int distance = abs(i - center);
                    uint16_t color = src[i - x];
                    if (top && distance >= 222 && (distance - 222) * 256 > (portrait ? 122 : 322) * rise) continue;
                    if (top && distance >= 182 && distance < 222) {
                        int tick = std::clamp((distance - 182) / 12, 0, 2);
                        int delta = ms - (tick == 0 ? Shine : tick == 1 ? 2079 : 2154);
                        if (delta < 0) color = BM_RGB565(48,90,118);
                        else if (delta < 240) color = bm_blend565(0xbfff, color, (240 - delta) / 2);
                    }
                    out[i] = opacity == 256 ? color : bm_blend565(color, bg[i], opacity);
                }
                continue;
            }

            const int cy = portrait ? (y < 640 ? 526 : 736) : 347;
            if (ms < Impact || cy > head.y) continue;
            const int edge = cy < head.y ? width + 300 : head.x - (y - cy) * 16 / 100;
            const int glint = shine * 1593 / 256 - 90 - (y - cy) * 55 / 100 -
                              (portrait && cy == 736 ? 610 : 0);
            auto* out = pixels + y * width;
            const int first = full || !move ? x : std::max(left, x);
            const int stop = full || !move ? x + n : std::min(right, x + n);
            if (stop <= first) continue;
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
                        out[i] = bm_blend565(0x7eff, background[y * width + i], 155 + d);
                    continue;
                }
                if (d < 136 && flash) color = bm_blend565(0x97ff, color, (136 - d) * flash / 137);
                if (burst > 0) color = bm_blend565(0xdfff, color, burst);
                if (shine > 0 && shine < 256) {
                    int amount = 142 - abs(i - glint);
                    if (amount > 0) color = bm_blend565(0xcfff, color, amount);
                }
                out[i] = color;
            }
        }
        if (ms < Impact + Sweep) light(head, ms < Impact);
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
    auto orientation = tab5_display_get_orientation();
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
    free(bg);
    prepareHome();
    while (esp_timer_get_time() - start < DurationUs) vTaskDelay(1);
    const int64_t ready = esp_timer_get_time();
    tab5_fb_present_dirty();
    Serial.printf("[TRACE] Ice Cut title visible for %lld ms. Frames=%u. Home transfer=%lld us\n",
                  (ready-start)/1000,frames,esp_timer_get_time()-ready);
}
