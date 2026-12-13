#include "camera_samples.h"
#include "camera_trail.h"
#include <cassert>
#include <cstdio>

// Blend each color separately to check the packed arithmetic in CameraTrail.
static uint16_t cyan(uint16_t pixel, int opacity) {
    const int base = 32 - opacity;
    const int red = ((pixel >> 11) * base + 16) / 32;
    const int green = (((pixel >> 5) & 63) * base + 63 * opacity + 16) / 32;
    const int blue = ((pixel & 31) * base + 31 * opacity + 16) / 32;
    return (red << 11) | (green << 5) | blue;
}

static void checkTrails() {
    static uint16_t frame[640 * 360];
    uint16_t even[640];
    uint8_t motion[320];
    CameraTrail trail;
    // Include the first and last cells to check interpolation at the edges.
    for (int y = 0; y < 360; ++y) {
        auto* row = trail.row(y, even);
        for (int x = 0; x < 640; ++x) row[x] = y * 640 + x;
        for (int x = 0; x < 320; ++x) motion[x] = ((x + y / 2) & 1) ? 255 : 0;
        trail.write(y, even, motion, frame);
    }
    for (int y = 0; y < 360; ++y) {
        for (int x = 0; x < 640; ++x) {
            const bool midpoint = ((x & 1) && x < 639) || ((y & 1) && y < 359);
            const bool moving = (x / 2 + y / 2) & 1;
            const int i = y * 640 + x;
            assert(frame[i] == cyan(i, midpoint ? 14 : (moving ? 28 : 0)));
        }
    }
    // Check the fade on a stationary color image.
    for (int y = 0; y < 360; ++y) {
        auto* row = trail.row(y, even);
        for (int x = 0; x < 640; ++x) row[x] = 0xd308;
        for (int x = 0; x < 320; ++x) motion[x] = x < 256 ? 255 - x : 0;
        trail.write(y, even, motion, frame);
    }
    for (int i = 0; i < 256; ++i) {
        const int delta = 255 - i;
        const int opacity = delta < 12 ? 0 : (delta > 124 ? 28 : (delta - 12) / 4);
        assert(frame[2 * i] == cyan(0xd308, opacity));
    }
}

static void checkSamples(tab5_orientation_t angle) {
    static uint8_t raw[1280 * 720];
    static uint16_t full[640 * 360];
    uint16_t small[capture::MotionWidth * capture::MotionHeight];
    uint8_t levels[24 * 14];
    CameraColors colors{};
    for (int i = 0; i < 256; ++i) {
        colors.linear[i] = i > 14 ? ((i - 14) * 271) >> 8 : 0;
        colors.corrected[i] = 255 - colors.linear[i];
        colors.red[i] = tab5_rgb565(255 - i, 0, 0);
        colors.green[i] = tab5_rgb565(0, colors.corrected[i], 0);
        colors.blue[i] = tab5_rgb565(0, 0, i);
    }
    // Give each Bayer channel a different pattern to expose crop and color errors.
    uint32_t seed = 47;
    for (auto& pixel : raw) {
        seed = seed * 1664525u + 1013904223u;
        pixel = seed >> 24;
    }
    const CameraView view(angle);
    CameraStats expected;
    for (int y = 0; y < 360; ++y) {
        for (int x = 0; x < 640; ++x) {
            const int sx = view.portrait ? view.portraitX(y) : view.landscapeX(x);
            const int sy = view.portrait ? view.portraitY(x) : view.landscapeY(y);
            const auto* p = raw + 2 * (sy * 1280 + sx);
            const int g = (p[1] + p[1280] + 1) / 2;
            full[y * 640 + x] = tab5_rgb565(255 - p[1281], colors.corrected[g], p[0]);
            if (x % 4 == 0 && y % 4 == 0) expected.meter(colors, p[0], g, p[1281]);
        }
    }

    CameraStats actual;
    const CameraSamples samples(raw, angle, colors);
    // The card task must reproduce the full preview from the selected sensor frame.
    for (int y = 0; y < 360; ++y) {
        for (int x = 0; x < 640; ++x) assert(samples.pixel(x, y) == full[y * 640 + x]);
    }
    CameraStats photo;
    samples.motionFrame(nullptr, photo);
    assert(photo.total == expected.total && photo.samples == expected.samples);
    assert(photo.red == expected.red && photo.green == expected.green && photo.blue == expected.blue);
    samples.motionFrame(small, actual);
    assert(actual.total == expected.total && actual.samples == expected.samples);
    assert(actual.low == expected.low && actual.high == expected.high);
    assert(actual.red == expected.red && actual.green == expected.green && actual.blue == expected.blue);
    for (int y = 0; y < 90; ++y) {
        for (int x = 0; x < 160; ++x) {
            assert(small[y * 160 + x] == full[(4 * y + 2) * 640 + 4 * x + 2]);
        }
    }
    samples.measure(levels);
    for (int i = 0; i < 24 * 14; ++i) {
        int green = 0;
        for (int j = 0; j < 16; ++j) {
            const int x = ((i % 24) * 8 + 2 * (j % 4) + 1) * 640 / (24 * 8);
            const int y = ((i / 24) * 8 + 2 * (j / 4) + 1) * 360 / (14 * 8);
            green += (full[y * 640 + x] >> 5) & 63;
        }
        assert(levels[i] == green * 255 / (16 * 63));
    }
}

int main() {
    checkTrails();
    // Top left and bottom right in sensor blocks, with the lens at each edge.
    const struct {
        tab5_orientation_t angle;
        int leftX, topY, rightX, bottomY;
    } views[] = {
        {TAB5_ORIENT_PORTRAIT,      219,   0, 421, 359},
        {TAB5_ORIENT_LANDSCAPE,       0, 359, 639,   0},
        {TAB5_ORIENT_PORTRAIT_INV,  421, 359, 219,   0},
        {TAB5_ORIENT_LANDSCAPE_INV, 639,   0,   0, 359},
    };
    for (const auto &v : views) {
        checkSamples(v.angle);
        const CameraView view(v.angle);
        if (view.portrait) {
            assert(view.portraitX(0) == v.leftX && view.portraitY(0) == v.topY);
            assert(view.portraitX(359) == v.rightX && view.portraitY(639) == v.bottomY);
        } else {
            assert(view.landscapeX(0) == v.leftX && view.landscapeY(0) == v.topY);
            assert(view.landscapeX(639) == v.rightX && view.landscapeY(359) == v.bottomY);
            for (int x = 0; x < 640; ++x)
                assert(view.landscapeX(view.landscapeX(x)) == x);
        }
    }
    puts("Camera orientation, motion trail, and sampling checks passed");
}
