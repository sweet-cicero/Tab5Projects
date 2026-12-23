#include "tab5_audio_gain.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

using namespace audio_gain;

// M5Unified Speaker_Class scales linear PCM amplitude by (mag * master_vol^2) / const.
static double relativeDb(uint8_t magNew, uint8_t volNew, uint8_t magOld, uint8_t volOld) {
    assert(magOld > 0 && volOld > 0 && magNew > 0 && volNew > 0);
    const double ratio = (static_cast<double>(magNew) * static_cast<double>(volNew) * static_cast<double>(volNew)) /
                         (static_cast<double>(magOld) * static_cast<double>(volOld) * static_cast<double>(volOld));
    return 20.0 * std::log10(ratio);
}

static void testVolumeScalingAndDbParity() {
    // 1. Exact mute at userVol == 0 across all 4 modes.
    assert(computeSpeakerVolume(0, false, false, true)  == 0);
    assert(computeSpeakerVolume(0, false, false, false) == 0);
    assert(computeSpeakerVolume(0, true,  false, true)  == 0);
    assert(computeSpeakerVolume(0, true,  false, false) == 0);
    assert(computeSpeakerVolume(0, true,  true,  true)  == 0);
    assert(computeSpeakerVolume(0, true,  true,  false) == 0);

    // 2. Monotonicity and non-zero floor for all userVol in 1..255 across all modes.
    for (int mode = 0; mode < 4; ++mode) {
        const bool hp    = (mode >= 2);
        const bool boost = (mode == 3);
        const bool clip  = (mode == 0);
        uint8_t prev = 0;
        for (int v = 1; v <= 255; ++v) {
            const uint8_t cur = computeSpeakerVolume(static_cast<uint8_t>(v), hp, boost, clip);
            assert(cur >= 1u);
            assert(cur >= prev);
            prev = cur;
        }
    }

    // 3. All 11 UI 10% volume steps strictly increase in every output mode.
    static constexpr uint8_t kVolSteps[11] = {0, 26, 51, 77, 102, 128, 153, 179, 204, 230, 255};
    for (int mode = 0; mode < 4; ++mode) {
        const bool hp    = (mode >= 2);
        const bool boost = (mode == 3);
        const bool clip  = (mode == 0);
        uint8_t prev = 0;
        for (int i = 1; i < 11; ++i) {
            const uint8_t cur = computeSpeakerVolume(kVolSteps[i], hp, boost, clip);
            assert(cur > prev);
            prev = cur;
        }
    }

    // 4. Exact quadratic dB parity check: raising mag 4 -> 16 is +12.04 dB at equal vol,
    //    and halving vol (190 -> 95) gives exact 0.00 dB parity.
    assert(std::fabs(relativeDb(16, 190, 4, 190) - 12.0412) < 0.01);
    assert(std::fabs(relativeDb(16,  95, 4, 190) -  0.0000) < 0.001);

    // 5. Speaker recorded clips (Review + EVP Lab unified): exact 0..255 mapping.
    assert(computeSpeakerVolume(kDefaultUserVolume, false, false, true) == 204);
    assert(computeSpeakerVolume(255, false, false, true) == 255);
    assert(computeSpeakerVolume(204, false, true,  true) == 204); // hpBoost ignored without headphones

    const double clipDefaultVsOldReview = relativeDb(kSpeakerMagnification, 204, 4, 190);
    const double clipDefaultVsOldEvp    = relativeDb(kSpeakerMagnification, 204, 4, 220);
    const double clipMaxVsOldReview     = relativeDb(kSpeakerMagnification, 255, 4, 190);
    const double clipMaxVsOldEvp        = relativeDb(kSpeakerMagnification, 255, 4, 220);
    assert(std::fabs(clipDefaultVsOldReview - 13.276) < 0.02);
    assert(std::fabs(clipDefaultVsOldEvp    - 10.728) < 0.02);
    assert(std::fabs(clipMaxVsOldReview     - 17.153) < 0.02);
    assert(std::fabs(clipMaxVsOldEvp        - 14.605) < 0.02);

    // 6. Speaker UI chimes / Geiger / synth SFX: round(userVol * 0.55f).
    assert(computeSpeakerVolume(204, false, false, false) == 112);
    assert(computeSpeakerVolume(255, false, false, false) == 140);
    const double sfxDefaultVsOld = relativeDb(kSpeakerMagnification, 112, 4, 190);
    const double sfxMaxVsOld     = relativeDb(kSpeakerMagnification, 140, 4, 190);
    assert(std::fabs(sfxDefaultVsOld - 2.860) < 0.02);
    assert(std::fabs(sfxMaxVsOld     - 6.737) < 0.02);

    // 7. 3.5 mm Headphones: strictly ear-safe ceilings matching old mag=4 SPL ceilings,
    //    independent of clipPlayback flag!
    assert(computeSpeakerVolume(204, true, false, false) == 77);
    assert(computeSpeakerVolume(204, true, false, true)  == 77);
    assert(computeSpeakerVolume(255, true, false, false) == kHpNormalMaxVolume);
    assert(computeSpeakerVolume(255, true, false, true)  == kHpNormalMaxVolume);
    assert(computeSpeakerVolume(204, true, true,  false) == 99);
    assert(computeSpeakerVolume(204, true, true,  true)  == 99);
    assert(computeSpeakerVolume(255, true, true,  false) == kHpBoostMaxVolume);
    assert(computeSpeakerVolume(255, true, true,  true)  == kHpBoostMaxVolume);

    const double hpNormalMaxDb = relativeDb(kSpeakerMagnification, kHpNormalMaxVolume, 4, 185);
    const double hpBoostMaxDb  = relativeDb(kSpeakerMagnification, kHpBoostMaxVolume,  4, 245);
    assert(hpNormalMaxDb >= 0.0 && hpNormalMaxDb < 0.70); // +0.64 dB vs old 185 @ mag=4
    assert(hpBoostMaxDb  >= 0.0 && hpBoostMaxDb  < 0.30); // +0.21 dB vs old 245 @ mag=4
}

static void testClipPlaybackGain() {
    // 1. Null / empty / digital silence edge cases.
    assert(computeClipPlaybackGain(nullptr, 0) == 1.0f);
    assert(computeClipPlaybackGain(nullptr, 100) == 1.0f);
    int16_t one = 500;
    assert(computeClipPlaybackGain(&one, 0) == 1.0f);

    std::vector<int16_t> zeros(4000, 0);
    assert(computeClipPlaybackGain(zeros.data(), static_cast<uint32_t>(zeros.size())) == 1.0f);

    // 2. Loud full-scale clip (including INT16_MIN = -32768) never attenuates below 1.0x and has no UB.
    std::vector<int16_t> loud(16000);
    for (size_t i = 0; i < loud.size(); ++i) {
        const double ang = 2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(i) / 16000.0;
        loud[i] = static_cast<int16_t>(std::lround(30000.0 * std::sin(ang)));
    }
    loud[0] = std::numeric_limits<int16_t>::min(); // -32768
    assert(computeClipPlaybackGain(loud.data(), static_cast<uint32_t>(loud.size())) == 1.0f);

    // 3. Quiet whisper (peak ~1200, rms ~380): boosts generously to max +20 dB (10.0x).
    std::vector<int16_t> whisper(16000, 0);
    for (size_t i = 0; i < whisper.size(); ++i) {
        const double env = 0.25 + 0.75 * std::fabs(std::sin(2.0 * 3.14159265358979323846 * 2.5 * static_cast<double>(i) / 16000.0));
        const double sig = std::sin(2.0 * 3.14159265358979323846 * 620.0 * static_cast<double>(i) / 16000.0);
        whisper[i] = static_cast<int16_t>(std::lround(1200.0 * env * sig));
    }
    const float whisperGain = computeClipPlaybackGain(whisper.data(), static_cast<uint32_t>(whisper.size()));
    assert(std::fabs(whisperGain - kClipMaxGain) < 0.001f);

    // 4. Mid speech (peak ~6000, rms ~1500): boosts ~4x into target window.
    std::vector<int16_t> midSpeech(16000, 0);
    for (size_t i = 0; i < midSpeech.size(); ++i) {
        // Modulated speech-like envelope (crest factor ~4).
        const double burst = ((i % 4000) < 1600) ? 1.0 : 0.12;
        const double sig = std::sin(2.0 * 3.14159265358979323846 * 500.0 * static_cast<double>(i) / 16000.0);
        midSpeech[i] = static_cast<int16_t>(std::lround(6000.0 * burst * sig));
    }
    const float midGain = computeClipPlaybackGain(midSpeech.data(), static_cast<uint32_t>(midSpeech.size()));
    assert(midGain >= 2.2f && midGain <= 5.0f);

    // 5. Quiet speech WITH isolated loud transient clicks (button tap / snap):
    //    isolated clicks MUST NOT crush the whisper back to 1.0x!
    std::vector<int16_t> whisperWithClick = whisper;
    whisperWithClick[1000]  =  31000;
    whisperWithClick[5000]  = -32768;
    whisperWithClick[12000] =  29500;
    const float clickGain = computeClipPlaybackGain(whisperWithClick.data(), static_cast<uint32_t>(whisperWithClick.size()));
    assert(clickGain >= 7.0f && clickGain <= kClipMaxGain);

    // And processing the whisper+click clip keeps every click smoothly <= 31800 while making whisper loud!
    std::vector<int16_t> processed(whisperWithClick.size());
    processClipBlock(whisperWithClick.data(), processed.data(), processed.size(), clickGain);
    int32_t bodyPeak = 0;
    for (size_t i = 0; i < processed.size(); ++i) {
        const int32_t a = std::abs(static_cast<int32_t>(processed[i]));
        assert(a <= kLimiterMaxInt16);
        if (i != 1000 && i != 5000 && i != 12000 && a > bodyPeak) bodyPeak = a;
    }
    assert(bodyPeak >= 8000); // Whisper body lifted cleanly from 1200 to >= 8000!

    // 6. Sparse loud speech (0.5 s speech at peak=12000 in 5 s quiet room):
    //    robust 99.5th-percentile peak prevents overdriving the loud word by 6x+!
    std::vector<int16_t> sparseLoud(80000, 0);
    for (size_t i = 0; i < sparseLoud.size(); ++i) {
        const bool talking = (i >= 32000 && i < 40000); // 0.5 s = 10% of clip
        const double amp = talking ? 12000.0 : 50.0;
        const double sig = std::sin(2.0 * 3.14159265358979323846 * 480.0 * static_cast<double>(i) / 16000.0);
        sparseLoud[i] = static_cast<int16_t>(std::lround(amp * sig));
    }
    const float sparseGain = computeClipPlaybackGain(sparseLoud.data(), static_cast<uint32_t>(sparseLoud.size()));
    assert(sparseGain >= 1.8f && sparseGain <= 3.2f);

    // 7. Dead-silence noise-floor gate: peak < 90 and rms < 25 -> gain capped <= 2.5x.
    std::vector<int16_t> hiss(16000, 0);
    uint32_t rng = 0x12345678u;
    for (size_t i = 0; i < hiss.size(); ++i) {
        rng = rng * 1664525u + 1013904223u;
        const int32_t n = static_cast<int32_t>((rng >> 16) % 71u) - 35; // peak <= 35 (< 90), rms ~20 (< 25)
        hiss[i] = static_cast<int16_t>(n);
    }
    const float hissGain = computeClipPlaybackGain(hiss.data(), static_cast<uint32_t>(hiss.size()));
    assert(hissGain >= 1.0f && hissGain <= kSilenceMaxGain);

    // Boundary just inside dead-silence gate: peak = 89, rms ~20 -> still <= 2.5x.
    std::vector<int16_t> edgeSilent(16000, 0);
    for (size_t i = 0; i < edgeSilent.size(); ++i) {
        edgeSilent[i] = (i % 20 == 0) ? 89 : static_cast<int16_t>((i & 1) ? 10 : -10);
    }
    assert(computeClipPlaybackGain(edgeSilent.data(), static_cast<uint32_t>(edgeSilent.size())) <= kSilenceMaxGain);

    // Just above gate (faint whisper peak = 180, rms = 50): gets full generous boost!
    std::vector<int16_t> faintWhisper(16000, 0);
    for (size_t i = 0; i < faintWhisper.size(); ++i) {
        const double sig = std::sin(2.0 * 3.14159265358979323846 * 700.0 * static_cast<double>(i) / 16000.0);
        faintWhisper[i] = static_cast<int16_t>(std::lround(180.0 * sig));
    }
    assert(computeClipPlaybackGain(faintWhisper.data(), static_cast<uint32_t>(faintWhisper.size())) == kClipMaxGain);
}

static void testSoftKneeLimiterAndBlockProcessing() {
    // 1. Zero-preserving and invalid/non-positive gain handling.
    assert(applyGainSoftLimit(0, 0.0f) == 0);
    assert(applyGainSoftLimit(0, 1.0f) == 0);
    assert(applyGainSoftLimit(0, 10.0f) == 0);
    assert(applyGainSoftLimit(12000, 0.0f) == 0);
    assert(applyGainSoftLimit(12000, -2.0f) == 0);
    assert(applyGainSoftLimit(12000, std::numeric_limits<float>::quiet_NaN()) == 0);
    assert(applyGainSoftLimit(12000, std::numeric_limits<float>::infinity()) == 0);

    // 2. Exact linearity below knee (0.80 * 32767 = 26213.6).
    for (int s = -26213; s <= 26213; s += 137) {
        assert(applyGainSoftLimit(static_cast<int16_t>(s), 1.0f) == s);
    }
    for (int s = -2600; s <= 2600; s += 53) {
        assert(applyGainSoftLimit(static_cast<int16_t>(s), 10.0f) == s * 10);
    }

    // 3. Smooth transition across knee (no step discontinuity).
    const int16_t belowKnee = applyGainSoftLimit(26213, 1.0f);
    const int16_t atKnee    = applyGainSoftLimit(26214, 1.0f);
    assert(belowKnee == 26213);
    assert(atKnee >= 26213 && atKnee <= 26214);

    // 4. Exhaustive odd symmetry, monotonicity, and strict ceiling bounds across all int16_t values!
    const float gains[] = {1.0f, 2.5f, 5.0f, 10.0f, 100.0f};
    for (float g : gains) {
        int16_t prev = applyGainSoftLimit(std::numeric_limits<int16_t>::min(), g);
        assert(prev >= -kLimiterMaxInt16 && prev <= kLimiterMaxInt16);
        for (int32_t s = -32767; s <= 32767; ++s) {
            const int16_t cur = applyGainSoftLimit(static_cast<int16_t>(s), g);
            assert(cur >= -kLimiterMaxInt16 && cur <= kLimiterMaxInt16);
            assert(cur >= prev); // Monotonically non-decreasing
            if (s > 0) {
                const int16_t neg = applyGainSoftLimit(static_cast<int16_t>(-s), g);
                assert(neg == -cur); // Exact odd symmetry
            }
            prev = cur;
        }
    }

    // 5. Soft saturation contour check (rounds peaks gently rather than hard-clipping).
    const int16_t y1x = applyGainSoftLimit(32767, 1.0f);  // x = 32767  -> ~29229
    const int16_t y2x = applyGainSoftLimit(32767, 2.0f);  // x = 65534  -> ~31105
    const int16_t y10 = applyGainSoftLimit(32767, 10.0f); // x = 327670 -> ~31698
    assert(y1x > 28500 && y1x < 30000);
    assert(y2x > y1x && y2x < kLimiterMaxInt16);
    assert(y10 > y2x && y10 <= kLimiterMaxInt16);

    // 6. Block processing: out-of-place vs in-place bit-exact equality & null safety.
    processClipBlock(nullptr, nullptr, 16, 4.0f);
    std::vector<int16_t> src(512);
    for (size_t i = 0; i < src.size(); ++i) {
        src[i] = static_cast<int16_t>((static_cast<int32_t>(i * 97) % 65535) - 32768);
    }
    const std::vector<int16_t> srcSnapshot = src;
    std::vector<int16_t> outOfPlace(src.size(), 0);
    processClipBlock(src.data(), outOfPlace.data(), src.size(), 4.25f);
    assert(src == srcSnapshot); // Source buffer untouched

    std::vector<int16_t> inPlace = src;
    processClipBlock(inPlace.data(), inPlace.data(), inPlace.size(), 4.25f);
    assert(inPlace == outOfPlace);
    for (size_t i = 0; i < src.size(); ++i) {
        assert(outOfPlace[i] == applyGainSoftLimit(src[i], 4.25f));
    }
}

int main() {
    testVolumeScalingAndDbParity();
    testClipPlaybackGain();
    testSoftKneeLimiterAndBlockProcessing();
    std::puts("Audio gain, dB parity, quiet-clip normalization, and soft-knee limiter checks passed");
    return 0;
}
