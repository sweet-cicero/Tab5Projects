#pragma once

#include "camera_view.h"
#include "tab5_capture.h"

struct CameraColors {
    uint16_t red[256], green[256], blue[256];
    uint8_t linear[256], corrected[256];

    uint16_t pixel(uint8_t b, uint8_t g, uint8_t r) const {
        return blue[b] | green[g] | red[r];
    }
};

struct CameraStats {
    uint32_t red = 0, green = 0, blue = 0;
    uint32_t samples = 0, total = 0;
    uint32_t moving = 0, delta = 0;
    uint8_t low = 255, high = 0;

    void meter(const CameraColors& colors, uint8_t b, uint8_t g, uint8_t r) {
        if (g < low) low = g;
        if (g > high) high = g;
        g = colors.linear[g];
        r = colors.linear[r];
        b = colors.linear[b];
        total += g;
        if (g > 14 && g < 232 && r < 238 && b < 238) {
            red += r;
            green += g;
            blue += b;
            ++samples;
        }
    }
};

class CameraSamples {
    static constexpr int Stride = 2 * TAB5_CAM_PREVIEW_W;
    static constexpr int Width = capture::MotionWidth;
    static constexpr int Height = capture::MotionHeight;
    static_assert(Width * 4 == TAB5_CAM_PREVIEW_W && Height * 4 == TAB5_CAM_PREVIEW_H);

    const uint8_t* raw;
    const CameraView view;
    const CameraColors& colors;

    const uint8_t* block(int x, int y) const {
        const int sx = view.portrait ? view.portraitX(y) : view.landscapeX(x);
        const int sy = view.portrait ? view.portraitY(x) : view.landscapeY(y);
        return raw + 2 * (sy * Stride + sx);
    }

    static uint8_t green(const uint8_t* p) { return (p[1] + p[Stride] + 1) / 2; }

public:
    CameraSamples(const uint8_t* data, tab5_orientation_t angle, const CameraColors& table)
        : raw(data), view(angle), colors(table) {}

    static int gridX(int col) { return (col * 2 + 1) * TAB5_CAM_PREVIEW_W / (24 * 8); }
    static int gridY(int row) { return (row * 2 + 1) * TAB5_CAM_PREVIEW_H / (14 * 8); }

    // Use the same 16 green samples per cell as the full RGB565 frame.
    uint8_t measure(uint8_t* levels) const {
        unsigned total = 0;
        for (int i = 0; i < 24 * 14; ++i) {
            unsigned sum = 0;
            for (int j = 0; j < 16; ++j) {
                const int x = gridX((i % 24) * 4 + j % 4);
                const int y = gridY((i / 24) * 4 + j / 4);
                const uint8_t g = green(block(x, y));
                total += colors.linear[g];
                sum += colors.corrected[g] >> 2;
            }
            levels[i] = sum * 255 / (16 * 63);
        }
        return total / (24 * 14 * 16);
    }

    // Read adjacent sensor columns together in either orientation. In each 4 x 4
    // area the preview meters the first block and Capture saves the center block.
    void motionFrame(uint16_t* frame, CameraStats& stats) const {
        const int rows = view.portrait ? Width : Height;
        const int cols = view.portrait ? Height : Width;
        for (int i = 0; i < rows; ++i) {
            for (int j = 0; j < cols; ++j) {
                const int x = view.portrait ? i : j;
                const int y = view.portrait ? j : i;
                const uint8_t* first = block(x * 4, y * 4);
                stats.meter(colors, first[0], green(first), first[Stride + 1]);
                const uint8_t* center = block(x * 4 + 2, y * 4 + 2);
                frame[y * Width + x] = colors.pixel(center[0], green(center), center[Stride + 1]);
            }
        }
    }
};
