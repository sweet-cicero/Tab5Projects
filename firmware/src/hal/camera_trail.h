#pragma once

#include "tab5_hal.h"
#include <string.h>

// Each cell in the motion map covers two columns and two rows of RGB565 pixels.
class CameraTrail {
    static constexpr int Width = TAB5_CAM_PREVIEW_W;
    static constexpr int Height = TAB5_CAM_PREVIEW_H;
    static constexpr int Columns = Width / 2;
    static_assert(Width % 2 == 0 && Height % 2 == 0);

    uint16_t odd[Width];
    uint8_t alpha[2][Columns + 1];
    uint8_t opacity[256];

    // Leave five bits between channels so one multiply blends all three.
    // The rounding term applies to each channel separately.
    static uint16_t blend(uint16_t pixel, uint32_t weight) {
        constexpr uint32_t mask = 0x07e0f81fu;
        constexpr uint32_t cyan = 0x07e0001fu;
        constexpr uint32_t round = (1u << 25) | (1u << 15) | (1u << 4);
        const uint32_t color = (pixel | (uint32_t(pixel) << 16)) & mask;
        const uint32_t mix = (((color << 5) + (cyan - color) * weight + round) >> 5) & mask;
        return uint16_t(mix | (mix >> 16));
    }

    // On an odd row, interpolate between both motion rows before the horizontal blend.
    template<bool Between>
    static void blendRow(uint16_t* pixels, const uint8_t* top, const uint8_t* bottom) {
        unsigned left = top[0] + (Between ? bottom[0] : 0);
        for (int i = 0; i < Columns; ++i) {
            const unsigned right = top[i + 1] + (Between ? bottom[i + 1] : 0);
            if (left | right) {
                const unsigned a = Between ? (left + 1) >> 1 : left;
                const unsigned b = Between ? (left + right + 2) >> 2 : (left + right + 1) >> 1;
                pixels[2 * i] = blend(pixels[2 * i], a);
                pixels[2 * i + 1] = blend(pixels[2 * i + 1], b);
            }
            left = right;
        }
    }

public:
    CameraTrail() {
        // Ignore weak sensor noise. Keep some image detail under the brightest cyan.
        for (int i = 0; i < 256; ++i) {
            opacity[i] = i <= 12 ? 0 : (i >= 124 ? 28 : (i - 12) >> 2);
        }
    }

    // Keep the odd row in SRAM until the next row of motion samples is ready.
    uint16_t* row(int y, uint16_t* even) { return (y & 1) ? odd : even; }

    // Supply rows in display order. Repeat the last sample at each image edge.
    void write(int y, uint16_t* even, const uint8_t* motion, uint16_t* frame) {
        uint16_t* dst = frame + y * Width;
        const int slot = (y >> 1) & 1;
        uint8_t* current = alpha[slot];
        if (y & 1) {
            if (y == Height - 1) {
                blendRow<false>(odd, current, nullptr);
                memcpy(dst, odd, sizeof(odd));
            }
            return;
        }
        for (int i = 0; i < Columns; ++i) current[i] = opacity[motion[i]];
        current[Columns] = current[Columns - 1];
        if (y) {
            blendRow<true>(odd, alpha[slot ^ 1], current);
            memcpy(dst - Width, odd, sizeof(odd));
        }
        blendRow<false>(even, current, nullptr);
        memcpy(dst, even, sizeof(odd));
    }
};
