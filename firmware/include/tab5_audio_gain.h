#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace audio_gain {

// Tab5 M5Unified default magnification is 4 (-6 dB digital scale, -12 dB vs mag=16).
// Raising magnification to 16 restores +12.04 dB (4x linear amplitude at equal vol,
// since M5.Speaker scales linearly with magnification * master_volume^2).
static constexpr uint8_t kSpeakerMagnification = 16u;
static constexpr uint8_t kDefaultUserVolume    = 204u;  // 80% (step 8 of 0..10)

// 3.5 mm headphone ceilings at mag=16 matching the old mag=4 ceilings (185 normal, 245 boost):
// exact parity is vol_old / 2 (92.5 normal, 122.5 boost).
static constexpr uint8_t kHpNormalMaxVolume    = 96u;   // +0.64 dB vs old 185 @ mag=4
static constexpr uint8_t kHpBoostMaxVolume     = 124u;  // +0.21 dB vs old 245 @ mag=4

// Speaker UI chimes / Geiger / synth SFX ceiling at mag=16:
// 80% (204) -> 112 (+2.86 dB vs old 190 @ mag=4); 100% (255) -> 140 (+6.74 dB).
static constexpr float   kSpeakerSfxScale      = 0.55f;

// Quiet-clip auto-normalization targets & safety guards.
static constexpr float   kClipTargetPeak       = 27500.0f; // -1.52 dBFS
static constexpr float   kClipTargetRms        = 6500.0f;  // -14.05 dBFS
static constexpr float   kClipMinGain          = 1.0f;     // Never attenuate loud clips
static constexpr float   kClipMaxGain          = 10.0f;    // +20.0 dB max boost
static constexpr uint32_t kSilencePeakThresh   = 90u;      // -51.2 dBFS dead-silence peak gate
static constexpr float   kSilenceRmsThresh     = 25.0f;    // -62.4 dBFS dead-silence RMS gate
static constexpr float   kSilenceMaxGain       = 2.5f;     // +7.96 dB cap on dead-silent clips

// C1-smooth rational soft-knee limiter (linear up to 0.80 FS, asymptote at 0.97 FS).
static constexpr float   kLimiterKnee          = 32767.0f * 0.80f; // 26213.6f (-1.94 dBFS)
static constexpr float   kLimiterCeiling       = 31800.0f;         // 0.9705 FS (-0.26 dBFS)
static constexpr float   kLimiterHeadroom      = kLimiterCeiling - kLimiterKnee;
static constexpr int32_t kLimiterMaxInt16      = 31800;

inline uint8_t computeSpeakerVolume(uint8_t userVol,
                                    bool headphonesInserted,
                                    bool hpBoost,
                                    bool clipPlayback) noexcept {
    if (userVol == 0u) return 0u;

    if (headphonesInserted) {
        const uint32_t maxVol = hpBoost ? kHpBoostMaxVolume : kHpNormalMaxVolume;
        uint32_t scaled = (static_cast<uint32_t>(userVol) * maxVol + 127u) / 255u;
        if (scaled == 0u) scaled = 1u;
        if (scaled > maxVol) scaled = maxVol;
        return static_cast<uint8_t>(scaled);
    }

    if (clipPlayback) {
        return userVol;
    }

    uint32_t sfx = static_cast<uint32_t>(static_cast<float>(userVol) * kSpeakerSfxScale + 0.5f);
    if (sfx == 0u) sfx = 1u;
    if (sfx > 255u) sfx = 255u;
    return static_cast<uint8_t>(sfx);
}

namespace detail {

static constexpr uint32_t kHistBins = 57u;

inline uint32_t log2Floor16(uint32_t v) noexcept {
    uint32_t r = 0u;
    if (v >= 0x100u) { v >>= 8u; r += 8u; }
    if (v >= 0x10u)  { v >>= 4u; r += 4u; }
    if (v >= 0x4u)   { v >>= 2u; r += 2u; }
    if (v >= 0x2u)   { r += 1u; }
    return r;
}

inline uint32_t amplitudeBin(uint32_t mag) noexcept {
    if (mag < 4u) return mag;
    if (mag >= 32768u) return kHistBins - 1u;
    const uint32_t exp = log2Floor16(mag);
    const uint32_t sub = (mag >> (exp - 2u)) & 3u;
    return 4u + (exp - 2u) * 4u + sub;
}

inline float binRepresentative(uint32_t bin) noexcept {
    if (bin < 4u) return static_cast<float>(bin);
    const uint32_t exp = ((bin - 4u) >> 2u) + 2u;
    const uint32_t sub = (bin - 4u) & 3u;
    const uint32_t lo  = (4u + sub) << (exp - 2u);
    const uint32_t hi  = ((5u + sub) << (exp - 2u)) - 1u;
    return 0.5f * static_cast<float>(lo + hi);
}

} // namespace detail

// Single-pass O(N) quiet-clip gain estimator.
// Computes peak, 99.5th-percentile robust peak (so isolated clicks do not crush a quiet
// whisper, while sustained loud speech is not overdriven), and RMS.
inline float computeClipPlaybackGain(const int16_t* samples, uint32_t count) noexcept {
    if (!samples || count == 0u) return kClipMinGain;

    uint32_t peak = 0u;
    uint64_t sumSq = 0u;
    uint32_t hist[detail::kHistBins]{};

    for (uint32_t i = 0u; i < count; ++i) {
        const int32_t s = static_cast<int32_t>(samples[i]);
        const uint32_t mag = static_cast<uint32_t>(s < 0 ? -s : s);
        if (mag > peak) peak = mag;
        sumSq += static_cast<uint64_t>(mag) * static_cast<uint64_t>(mag);
        ++hist[detail::amplitudeBin(mag)];
    }

    if (peak == 0u) return kClipMinGain;

    const float peakF = static_cast<float>(peak);
    const float rmsF  = std::sqrt(static_cast<float>(
        static_cast<double>(sumSq) / static_cast<double>(count)));

    float robustPeakF = peakF;
    if (count >= 64u) {
        const uint32_t skip = std::max<uint32_t>(1u, count / 200u); // Top 0.5% outlier tolerance
        uint32_t above = 0u;
        for (uint32_t b = detail::kHistBins; b-- > 0u;) {
            above += hist[b];
            if (above > skip) {
                const float rep = detail::binRepresentative(b);
                if (rep > 0.0f) {
                    robustPeakF = std::min(rep, peakF);
                }
                break;
            }
        }
    }

    const float gainFromPeak = (robustPeakF > 0.0f) ? (kClipTargetPeak / robustPeakF) : kClipMaxGain;
    const float gainFromRms  = (rmsF > 0.0f)        ? (kClipTargetRms / rmsF)         : kClipMaxGain;
    float gain = std::min(gainFromPeak, gainFromRms);

    const float maxAllowed = (peak < kSilencePeakThresh && rmsF < kSilenceRmsThresh)
        ? kSilenceMaxGain
        : kClipMaxGain;

    if (!std::isfinite(gain) || gain < kClipMinGain) return kClipMinGain;
    if (gain > maxAllowed) return maxAllowed;
    return gain;
}

inline int16_t applyGainSoftLimit(int16_t sample, float gain) noexcept {
    if (!std::isfinite(gain) || gain <= 0.0f || sample == 0) return 0;

    const float x = static_cast<float>(sample) * gain;
    const bool neg = (x < 0.0f);
    const float ax = neg ? -x : x;

    float ay = ax;
    if (ax > kLimiterKnee) {
        const float excess = ax - kLimiterKnee;
        ay = kLimiterKnee + kLimiterHeadroom * (excess / (excess + kLimiterHeadroom));
    }

    int32_t mag = static_cast<int32_t>(ay + 0.5f);
    if (mag > kLimiterMaxInt16) mag = kLimiterMaxInt16;
    return static_cast<int16_t>(neg ? -mag : mag);
}

inline void processClipBlock(const int16_t* in, int16_t* out, size_t count, float gain) noexcept {
    if (!in || !out || count == 0u) return;
    for (size_t i = 0u; i < count; ++i) {
        out[i] = applyGainSoftLimit(in[i], gain);
    }
}

enum class MotionAudioSyncState : uint8_t {
    BeforeAudio = 0,
    InAudio,
    AfterAudio
};

struct MotionAudioSync {
    MotionAudioSyncState state = MotionAudioSyncState::AfterAudio;
    uint32_t startSample = 0u;
    int64_t  tStartMs    = 0;
    int64_t  tEndMs      = 0;
};

// Maps a motion replay timestamp relative to trigger (0 ms) onto a 16 kHz mono WAV clip
// whose samples start at tStartMs = -max(0, audioLeadMs) and span totalSamples / sampleRate.
inline MotionAudioSync computeMotionAudioSync(int32_t motionTimeMs,
                                              int32_t audioLeadMs,
                                              uint32_t totalSamples,
                                              uint32_t sampleRate = 16000u) noexcept {
    const int64_t lead = (audioLeadMs > 0) ? static_cast<int64_t>(audioLeadMs) : 0;
    const int64_t tStart = -lead;
    if (totalSamples == 0u || sampleRate == 0u) {
        return {MotionAudioSyncState::AfterAudio, 0u, tStart, tStart};
    }

    const uint64_t durMs = (static_cast<uint64_t>(totalSamples) * 1000ull) / static_cast<uint64_t>(sampleRate);
    const int64_t tEnd = tStart + static_cast<int64_t>(durMs);
    const int64_t offsetMs = static_cast<int64_t>(motionTimeMs) - tStart;
    if (offsetMs < 0) {
        return {MotionAudioSyncState::BeforeAudio, 0u, tStart, tEnd};
    }

    // Split offsetMs into whole seconds + remainder ms to avoid uint64 overflow for any sampleRate/offset.
    const uint64_t uOffsetMs = static_cast<uint64_t>(offsetMs);
    const uint64_t wholeSec = uOffsetMs / 1000ull;
    const uint64_t remMs = uOffsetMs % 1000ull;
    const uint64_t maxSec = static_cast<uint64_t>(totalSamples) / static_cast<uint64_t>(sampleRate);
    if (wholeSec > maxSec) {
        return {MotionAudioSyncState::AfterAudio, 0u, tStart, tEnd};
    }

    const uint64_t sampleIdx = wholeSec * static_cast<uint64_t>(sampleRate) +
                               (remMs * static_cast<uint64_t>(sampleRate) + 500ull) / 1000ull;
    if (sampleIdx >= static_cast<uint64_t>(totalSamples)) {
        return {MotionAudioSyncState::AfterAudio, 0u, tStart, tEnd};
    }

    return {MotionAudioSyncState::InAudio, static_cast<uint32_t>(sampleIdx), tStart, tEnd};
}

} // namespace audio_gain
