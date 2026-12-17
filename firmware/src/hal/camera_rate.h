#pragma once

#include <stdint.h>

struct CameraExposure {
    // The sensor reads 37,500 lines per second. Keep six lines for the shutter margin.
    static constexpr uint16_t Fast = 1250;
    static constexpr uint16_t Slow = 2500;
    static constexpr uint16_t Margin = 6;
    static constexpr uint16_t MinLines = 48;
    static constexpr uint16_t MaxGain = 191;

    uint16_t frame = Fast;
    uint16_t lines = Fast - Margin;
    uint16_t gain = 80;

    void adjust(uint8_t mean, bool fastOnly = false) {
        // Each 32 gain steps double the gain. Keep the exposure nearly constant
        // during a rate change. Use different thresholds to prevent oscillation.
        if (!fastOnly && frame == Fast && lines == Fast - Margin && gain >= 96 && mean < 74) {
            frame = Slow;
            lines = Slow - Margin;
            gain -= 32;
        } else if (frame == Slow && (fastOnly || (gain <= 48 && mean >= 74))) {
            frame = Fast;
            lines = Fast - Margin;
            gain = gain > MaxGain - 32 ? MaxGain : gain + 32;
        } else if (mean < 74) {
            if (lines < frame - Margin) {
                lines += mean < 32 ? 380 : 160;
                if (lines > frame - Margin) lines = frame - Margin;
            } else {
                gain += mean < 26 ? 18 : (mean < 48 ? 10 : 5);
                if (gain > MaxGain) gain = MaxGain;
            }
        } else if (mean > 118) {
            if (gain > 0) {
                const uint16_t step = mean > 165 ? 16 : (mean > 136 ? 8 : 4);
                gain = gain > step ? gain - step : 0;
            } else {
                const uint16_t step = mean > 175 ? lines / 3 : lines / 7 + 12;
                lines = lines > MinLines + step ? lines - step : MinLines;
            }
        }
    }
};
