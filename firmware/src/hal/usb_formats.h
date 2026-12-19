#pragma once

#include <stdint.h>
#include <stddef.h>

namespace accessories {
// Integrate over each 16 kHz output period. Keep fractional samples between packets.
struct AudioConverter {
    int32_t left = 0, right = 0;
    unsigned phase = 0;

    template<class Output>
    void append(const int16_t *pcm, size_t frames, unsigned channels, unsigned rate, Output emit) {
        if ((channels != 1 && channels != 2) || rate < 16000 || rate > 48000) return;
        for (size_t i = 0; i < frames; ++i, pcm += channels) {
            unsigned remaining = 16000;
            while (remaining) {
                const unsigned part = remaining < rate - phase ? remaining : rate - phase;
                left += pcm[0] * int(part);
                right += pcm[channels - 1] * int(part);
                remaining -= part;
                phase += part;
                if (phase == rate) {
                    emit(int16_t(left / int(rate)), int16_t(right / int(rate)));
                    phase = left = right = 0;
                }
            }
        }
    }
};

// Reject incomplete MJPEG transfers. Some cameras pad the last packet.
inline size_t jpegLength(const uint8_t *data, size_t size) {
    if (size < 4 || data[0] != 0xff || data[1] != 0xd8) return 0;
    while (size > 4 && (data[size - 1] == 0 || data[size - 1] == 0xff)) --size;
    return data[size - 2] == 0xff && data[size - 1] == 0xd9 ? size : 0;
}

inline int videoScore(unsigned w, unsigned h, bool jpeg) {
    if (!w || !h || (w & 1) || w > 1280 || h > 720) return -1;
    const int dx = int(w) - 640, dy = int(h) - 360;
    return 2000000 - dx * dx - dy * dy + (jpeg ? 10000 : 0);
}

inline uint16_t yuyPixel(const uint8_t *pair, bool odd) {
    const int y = 298 * (int(pair[odd ? 2 : 0]) - 16) + 128;
    const int u = int(pair[1]) - 128, v = int(pair[3]) - 128;
    auto clamp = [](int a) { return a < 0 ? 0 : a > 65535 ? 255 : a >> 8; };
    return ((clamp(y + 409 * v) >> 3) << 11) |
           ((clamp(y - 100 * u - 208 * v) >> 2) << 5) |
           (clamp(y + 516 * u) >> 3);
}

// Preserve the aspect ratio and center the image in the 640 x 360 capture frame.
inline void renderFrame(uint16_t *dst, const uint8_t *src, unsigned w, unsigned h, unsigned stride, bool yuy) {
    const unsigned width = w * 9 >= h * 16 ? 640 : 360 * w / h;
    const unsigned height = w * 9 >= h * 16 ? 640 * h / w : 360;
    const unsigned x0 = (640 - width) / 2, y0 = (360 - height) / 2;
    for (unsigned y = 0; y < 360; ++y) {
        if (y < y0 || y >= y0 + height) {
            for (int i = 0; i < 640; ++i) *dst++ = 0;
            continue;
        }
        const uint8_t *row = src + ((y - y0) * h / height) * stride * 2;
        for (unsigned x = 0; x < 640; ++x) {
            if (x < x0 || x >= x0 + width) { *dst++ = 0; continue; }
            const unsigned col = (x - x0) * w / width;
            *dst++ = yuy ? yuyPixel(row + (col & ~1u) * 2, col & 1)
                         : reinterpret_cast<const uint16_t *>(row)[col];
        }
    }
}
}
