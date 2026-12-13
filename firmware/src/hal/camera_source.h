#pragma once

#include <stdint.h>

// Map the mirrored preview to 2 x 2 Bayer blocks. Keep both camera paths
// on the same crop so a motion cell always matches the saved photo.
struct CameraCrop {
    bool portrait;
    bool reverse;

    // The landscape reflection is its own inverse. The full preview reads
    // sensor rows in order, while the motion detector reads individual blocks.
    int landscapeX(int x) const { return reverse ? x : 639 - x; }
    int landscapeY(int y) const { return reverse ? 359 - y : y; }

    int portraitX(int y) const {
        const int offset = y * 202 / 359;
        return reverse ? 219 + offset : 421 - offset;
    }
    int portraitY(int x) const {
        const int offset = x * 359 / 639;
        return reverse ? offset : 359 - offset;
    }
};

struct CameraColors {
    uint16_t red[256], green[256], blue[256];
    uint8_t linear[256], corrected[256];

    uint16_t pixel(uint8_t b, uint8_t g, uint8_t r) const {
        return blue[b] | green[g] | red[r];
    }
};

// The camera owns these pointers until the sample callback returns.
struct CameraSource {
    const uint8_t* raw;
    CameraCrop view;
    const CameraColors& colors;

    static constexpr int Stride = 1280;

    const uint8_t* block(int x, int y) const {
        const int sx = view.portrait ? view.portraitX(y) : view.landscapeX(x);
        const int sy = view.portrait ? view.portraitY(x) : view.landscapeY(y);
        return raw + 2 * (sy * Stride + sx);
    }

    static uint8_t green(const uint8_t* p) { return (p[1] + p[Stride] + 1) / 2; }

    uint16_t pixel(int x, int y) const {
        const uint8_t* p = block(x, y);
        return colors.pixel(p[0], green(p), p[Stride + 1]);
    }
};
