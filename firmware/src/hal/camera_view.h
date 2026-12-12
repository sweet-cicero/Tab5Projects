#pragma once

#include "tab5_hal.h"

// Map the mirrored preview to 2 x 2 Bayer blocks. Keep both camera paths
// on the same crop so a motion cell always matches the saved photo.
struct CameraView {
    const bool portrait;
    const bool reverse;

    // The sensor is 180 degrees from the display reference on this Tab5.
    explicit CameraView(tab5_orientation_t angle)
        : portrait(angle == TAB5_ORIENT_PORTRAIT || angle == TAB5_ORIENT_PORTRAIT_INV),
          reverse(angle == TAB5_ORIENT_PORTRAIT || angle == TAB5_ORIENT_LANDSCAPE) {}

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
