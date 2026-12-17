#pragma once

#include "tab5_capture.h"
#include <stddef.h>

namespace capture {

// The frame limit keeps each seek within the signed 32-bit file offset on the Tab5.
constexpr uint32_t ClipPartSteps = 54000;
constexpr unsigned ClipParts = 9; // Eight full parts and up to two seconds from the previous log.

// Each part and each sample starts at a sector boundary. The checksum covers all preceding bytes.
struct ClipHeader {
    char format[4];
    uint32_t id, at, gridCrc;
    uint16_t width, height, fps, trigger;
    uint32_t first;
    uint8_t reserved[480];
    uint32_t checksum;
};
struct ClipStep {
    uint32_t step;
    uint32_t flags; // Bit 0 identifies a camera image. Bit 1 identifies a motion grid.
    Frame grid;
    uint8_t reserved[34];
    uint16_t pixels[MotionWidth * MotionHeight];
    uint32_t checksum;
};
static_assert(sizeof(ClipHeader) == 512 && offsetof(ClipHeader, checksum) == 508);
static_assert(sizeof(ClipStep) == 29184 && offsetof(ClipStep, pixels) == 380);
static_assert(ClipPartSteps * sizeof(ClipStep) + sizeof(ClipHeader) <= INT32_MAX);

} // namespace capture
