#pragma once

#include <stdint.h>
#include <stddef.h>
#include <cmath>
#include <cstring>
#include <algorithm>

namespace baseline {

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// ==========================================================================
// 1. Tier 1 RF Per-Peer Jitter Baselining (Wi-Fi & BLE)
// ==========================================================================

struct RfInput {
    uint64_t id = 0;
    int8_t   rssi = 0;
    bool     fresh = true;
};

struct RfPeer {
    uint64_t id = 0;
    float    base = 0.0f;
    float    jitter = 3.5f;
    uint32_t seenMs = 0;
    uint8_t  hits = 0;
    uint8_t  dwell = 0;
    bool     latched = false;
};

struct RfResult {
    bool    valid = false;
    bool    triggered = false;
    float   maxExcess = 0.0f;
    float   activeAllowance = 0.0f;
    int8_t  strongest = INT8_MIN;
    uint8_t freshCount = 0;
    uint8_t warmPeers = 0;
};

struct RfTracker {
    static constexpr int      kMaxPeers = 16;
    static constexpr uint32_t kStaleMs = 120000u;
    static constexpr float    kJitterMin = 1.0f;
    static constexpr float    kJitterMax = 12.0f;
    static constexpr float    kJitterScale = 2.5f;
    static constexpr uint8_t  kMinWarmupHits = 4u;
    static constexpr uint8_t  kDwellScans = 2u;
    static constexpr float    kJitterAlphaWarmup = 0.20f;
    static constexpr float    kJitterAlphaSteady = 0.02f;
    static constexpr float    kBaseAlphaCalm = 0.08f;
    static constexpr float    kBaseAlphaTrigger = 0.03f;

    RfPeer   peers[kMaxPeers]{};
    uint32_t lastUpdateMs = 0;
    uint8_t  freshScans = 0;
    float    lastExcess = 0.0f;
    float    lastAllowance = 4.5f;
    uint8_t  lastWarmPeers = 0;
    bool     hasData = false;

    void reset(bool isBle = false) {
        for (auto &peer : peers) peer = {};
        lastUpdateMs = 0;
        freshScans = 0;
        lastExcess = 0.0f;
        lastAllowance = isBle ? 6.0f : 4.5f;
        lastWarmPeers = 0;
        hasData = false;
    }

    static float initJitter(bool isBle) { return isBle ? 5.0f : 3.5f; }
    static float minAllowance(bool isBle) { return isBle ? 6.0f : 4.5f; }
    static int8_t weakFloorDbm(bool isBle) { return isBle ? int8_t(-82) : int8_t(-78); }

    RfResult update(bool isBle, bool valid, const RfInput *samples, uint8_t sampleCount,
                    uint32_t nowMs, float effLimitDb, bool isWarmup = false) {
        RfResult out{};
        const float kInitJ = initJitter(isBle);
        const float kMinAllow = minAllowance(isBle);
        const int8_t kWeakDbm = weakFloorDbm(isBle);

        if (!valid || !samples || !sampleCount) {
            reset(isBle);
            return out;
        }
        if (hasData && (nowMs - lastUpdateMs) > kStaleMs) {
            for (auto &peer : peers) peer = {};
        } else {
            for (auto &peer : peers) {
                if (peer.id && (nowMs - peer.seenMs) > kStaleMs) peer = {};
            }
        }

        // First pass: find strongest RSSI and determine whether strong peers exist.
        int validSamples = 0;
        bool hasStrong = false;
        for (uint8_t i = 0; i < sampleCount; ++i) {
            const uint64_t id = samples[i].id;
            const int8_t rssi = samples[i].rssi;
            if (!id || rssi >= 0) continue;
            ++validSamples;
            if (rssi > out.strongest) out.strongest = rssi;
            if (rssi >= kWeakDbm) {
                hasStrong = true;
            } else {
                for (const auto &peer : peers) {
                    if (peer.id == id && peer.base >= float(kWeakDbm)) {
                        hasStrong = true;
                        break;
                    }
                }
            }
        }
        if (!validSamples) {
            hasData = false;
            return out;
        }
        // Also check already-warm peers in the table so a single weak scan doesn't flip eligibility.
        if (!hasStrong) {
            for (const auto &peer : peers) {
                if (peer.id && peer.hits >= kMinWarmupHits && peer.base >= float(kWeakDbm)) {
                    hasStrong = true;
                    break;
                }
            }
        }

        out.valid = true;
        hasData = true;
        lastUpdateMs = nowMs;

        float allowSum = 0.0f;
        uint8_t allowCount = 0;

        for (uint8_t i = 0; i < sampleCount; ++i) {
            const uint64_t id = samples[i].id;
            const int8_t rssi = samples[i].rssi;
            if (!id || rssi >= 0) continue;
            if (!samples[i].fresh) continue;

            ++out.freshCount;

            RfPeer *found = nullptr;
            RfPeer *victim = nullptr;
            for (auto &peer : peers) {
                if (peer.id == id) {
                    found = &peer;
                    break;
                }
                if (!peer.id) {
                    if (!victim || victim->id) victim = &peer;
                } else if (!victim || (victim->id && (nowMs - peer.seenMs) > (nowMs - victim->seenMs))) {
                    victim = &peer;
                }
            }

            if (found) {
                const float rawDelta = fabsf(float(rssi) - found->base);
                const float allowance = std::max(kMinAllow, kJitterScale * found->jitter);
                const float excess = std::max(0.0f, rawDelta - allowance);

                if (found->hits < 255u) ++found->hits;
                found->seenMs = nowMs;

                const bool peerStrong = (rssi >= kWeakDbm) || (found->base >= float(kWeakDbm));
                const bool eligible = (found->hits >= kMinWarmupHits) && (!hasStrong || peerStrong);

                if (eligible) {
                    allowSum += allowance;
                    ++allowCount;
                    if (excess > out.maxExcess) out.maxExcess = excess;
                    if (found->latched) {
                        if (excess < 0.5f * effLimitDb) {
                            found->latched = false;
                            found->dwell = 0;
                        }
                    } else if (excess >= effLimitDb) {
                        if (found->dwell < 255u) ++found->dwell;
                        if (found->dwell >= kDwellScans) {
                            out.triggered = true;
                            found->latched = true;
                        }
                    } else {
                        found->dwell = 0;
                    }
                } else {
                    found->dwell = 0;
                }

                // Update jitter EWMA ONLY on fresh non-triggering scans.
                if (excess < effLimitDb && !found->latched) {
                    const float ja = (isWarmup || found->hits <= 8u) ? kJitterAlphaWarmup : kJitterAlphaSteady;
                    found->jitter = clampf(found->jitter * (1.0f - ja) + rawDelta * ja, kJitterMin, kJitterMax);
                }

                // Running mean for initial warmup hits (<=4), then calm/trigger EWMA.
                const float ba = (found->hits <= kMinWarmupHits)
                    ? (1.0f / float(found->hits))
                    : ((excess < effLimitDb && !found->latched) ? kBaseAlphaCalm : kBaseAlphaTrigger);
                found->base = found->base * (1.0f - ba) + float(rssi) * ba;
            } else if (victim) {
                *victim = {id, float(rssi), kInitJ, nowMs, 1u, 0u, false};
            }
        }

        uint8_t warm = 0;
        float fallbackAllowSum = 0.0f;
        uint8_t fallbackAllowN = 0;
        for (const auto &peer : peers) {
            if (!peer.id) continue;
            if (peer.hits >= kMinWarmupHits) {
                ++warm;
                if (!hasStrong || peer.base >= float(kWeakDbm)) {
                    fallbackAllowSum += std::max(kMinAllow, kJitterScale * peer.jitter);
                    ++fallbackAllowN;
                }
            }
        }
        out.warmPeers = warm;
        lastWarmPeers = warm;

        if (out.freshCount > 0u) {
            if (freshScans < 255u) ++freshScans;
            lastExcess = out.maxExcess;
            if (allowCount > 0u) {
                out.activeAllowance = allowSum / float(allowCount);
                lastAllowance = out.activeAllowance;
            } else if (fallbackAllowN > 0u) {
                out.activeAllowance = fallbackAllowSum / float(fallbackAllowN);
                lastAllowance = out.activeAllowance;
            } else {
                out.activeAllowance = kMinAllow;
                lastAllowance = kMinAllow;
            }
        } else {
            out.maxExcess = lastExcess;
            out.activeAllowance = lastAllowance;
        }
        return out;
    }
};

// ==========================================================================
// 2. Tier 1 Sound Calm-Gated EMA + MAD + Two-Tier Impulse Gate
// ==========================================================================

struct SoundResult {
    bool  discarded = false;
    bool  triggered = false;
    float riseDb = 0.0f;    // Raw rise above ambient (db - ambient)
    float excessDb = 0.0f;  // Excess above ambient + madMargin (trigger metric)
    float ambientDb = 0.0f;
    float madMarginDb = 0.0f;
};

struct SoundTracker {
    static constexpr float    kCalmGateDb = 4.0f;
    static constexpr float    kAlphaUpCalm = 0.003f;
    static constexpr float    kAlphaDownCalm = 0.008f;
    static constexpr float    kAlphaUpShift = 0.0003f;
    static constexpr float    kMadAlpha = 0.005f;
    static constexpr float    kMadScale = 3.0f;
    static constexpr float    kMadOffset = 3.0f;
    static constexpr float    kStrongExtraDb = 3.0f;
    static constexpr uint32_t kDefaultDiscardMs = 260u;
    static constexpr int      kHistBins = 256; // 0.25 dB bins covering 28.0..91.75 dB

    float    ambient = 0.0f;
    float    soundMad = 0.5f;
    bool     seeded = false;
    uint8_t  dwell = 0;
    uint32_t discardUntilMs = 0;
    bool     settleActive = false;
    uint16_t settleCount = 0;
    uint16_t settleHist[kHistBins]{};

    void reset(uint32_t nowMs = 0, uint32_t discardMs = 0) {
        ambient = 0.0f;
        soundMad = 0.5f;
        seeded = false;
        dwell = 0;
        discardUntilMs = discardMs ? (nowMs + discardMs) : 0u;
        settleActive = true;
        settleCount = 0;
        std::memset(settleHist, 0, sizeof(settleHist));
    }

    void startDiscard(uint32_t nowMs, uint32_t discardMs = kDefaultDiscardMs) {
        discardUntilMs = nowMs + discardMs;
        dwell = 0;
    }

    void seed(float medianDb, float madDb) {
        ambient = clampf(medianDb, 28.0f, 99.0f);
        soundMad = clampf(madDb, 0.1f, 8.0f);
        seeded = true;
        dwell = 0;
        settleActive = false;
        settleCount = 0;
    }

    static int binFor(float db) {
        return clampi(int((db - 28.0f) * 4.0f + 0.5f), 0, kHistBins - 1);
    }

    void finalizeSettle() {
        if (!settleActive) return;
        settleActive = false;
        if (settleCount < 4u) return;
        const uint16_t half = settleCount / 2u;
        uint16_t acc = 0;
        int medBin = 0;
        for (int i = 0; i < kHistBins; ++i) {
            acc += settleHist[i];
            if (acc > half) {
                medBin = i;
                break;
            }
        }
        const float medDb = 28.0f + float(medBin) * 0.25f;
        // Compute MAD from the 0.25 dB histogram.
        uint16_t devHist[kHistBins]{};
        for (int i = 0; i < kHistBins; ++i) {
            if (!settleHist[i]) continue;
            const int d = i > medBin ? (i - medBin) : (medBin - i);
            devHist[d] += settleHist[i];
        }
        acc = 0;
        int madBin = 0;
        for (int i = 0; i < kHistBins; ++i) {
            acc += devHist[i];
            if (acc > half) {
                madBin = i;
                break;
            }
        }
        ambient = medDb;
        soundMad = clampf(float(madBin) * 0.25f, 0.1f, 8.0f);
        seeded = true;
    }

    float madMargin() const {
        return std::max(0.0f, kMadScale * soundMad - kMadOffset);
    }

    SoundResult update(float db, uint32_t nowMs, float effLimitDb) {
        SoundResult out{};
        if (!std::isfinite(db)) {
            out.discarded = true;
            return out;
        }
        if (discardUntilMs && static_cast<int32_t>(discardUntilMs - nowMs) > 0) {
            out.discarded = true;
            out.ambientDb = ambient;
            out.madMarginDb = madMargin();
            return out;
        }
        discardUntilMs = 0;

        if (!seeded) {
            ambient = db;
            soundMad = 0.5f;
            seeded = true;
        }
        if (settleActive) {
            ++settleHist[binFor(db)];
            if (++settleCount >= 128u) finalizeSettle();
        }

        const float rawRise = std::max(0.0f, db - ambient);
        const float margin = madMargin();
        const float excess = std::max(0.0f, rawRise - margin);

        if (excess >= effLimitDb + kStrongExtraDb) {
            out.triggered = true;
            dwell = 2;
        } else if (excess >= effLimitDb) {
            if (dwell < 255u) ++dwell;
            if (dwell >= 2u) out.triggered = true;
        } else {
            dwell = 0;
        }

        // Calm-gated EMA & MAD update:
        const float diff = db - ambient;
        if (fabsf(diff) < kCalmGateDb) {
            ambient += diff * (diff > 0.0f ? kAlphaUpCalm : kAlphaDownCalm);
            soundMad = soundMad * (1.0f - kMadAlpha) + fabsf(diff) * kMadAlpha;
        } else if (diff > 0.0f) {
            ambient += diff * kAlphaUpShift;
        } else {
            ambient += diff * kAlphaDownCalm;
        }

        out.riseDb = rawRise;
        out.excessDb = excess;
        out.ambientDb = ambient;
        out.madMarginDb = margin;
        return out;
    }
};

// ==========================================================================
// 3. Tier 1 Vibration Resting Floor & 2-of-3 / Sharp-Spike Filter
// ==========================================================================

struct VibResult {
    bool  triggered = false;
    float aboveFloorMg = 0.0f;
    float floorMg = 0.0f;
};

struct VibrationTracker {
    static constexpr float kFloorAlpha = 0.002f;
    static constexpr float kCalmBandMg = 10.0f;
    static constexpr float kSharpExtraMg = 15.0f;

    float   floorMg = 0.0f;
    bool    seeded = false;
    uint8_t recentMask = 0; // 3-bit shift register for 2-of-3 marginal debounce

    void reset() {
        floorMg = 0.0f;
        seeded = false;
        recentMask = 0;
    }

    void seed(float p95FloorMg) {
        floorMg = clampf(p95FloorMg, 0.0f, 500.0f);
        seeded = true;
        recentMask = 0;
    }

    VibResult update(float rawMg, float effLimitMg) {
        VibResult out{};
        if (!std::isfinite(rawMg) || rawMg < 0.0f) return out;
        if (!seeded) {
            floorMg = rawMg;
            seeded = true;
        }
        const float above = std::max(0.0f, rawMg - floorMg);
        recentMask = uint8_t(((recentMask << 1) | (above >= effLimitMg ? 1u : 0u)) & 0x07u);
        const uint8_t hits3 = uint8_t((recentMask & 1u) + ((recentMask >> 1) & 1u) + ((recentMask >> 2) & 1u));

        if (above >= effLimitMg + kSharpExtraMg) {
            out.triggered = true;
        } else if (above >= effLimitMg && hits3 >= 2u) {
            out.triggered = true;
        }

        if (rawMg < floorMg + kCalmBandMg) {
            floorMg += (rawMg - floorMg) * kFloorAlpha;
        }

        out.aboveFloorMg = above;
        out.floorMg = floorMg;
        return out;
    }
};

// ==========================================================================
// 4. Tier 1 Motion 2-Frame Dwell, Noise Floor, AE Warmup & Screen-Dim Blank
// ==========================================================================

struct MotionResult {
    bool  triggered = false;
    bool  blanked = false;
    float aboveFloorPct = 0.0f;
    float noiseFloorPct = 0.0f;
};

struct MotionTracker {
    static constexpr float    kNoiseAlpha = 0.004f;
    static constexpr float    kCalmBandPct = 4.0f;
    static constexpr uint8_t  kDwellFrames = 2u;
    static constexpr uint32_t kDefaultSettleMs = 2000u;
    static constexpr uint32_t kAeMinSettleMs = 3500u;
    static constexpr uint32_t kAeStableMs = 1000u;
    static constexpr uint32_t kAeCapMs = 5000u;
    static constexpr uint32_t kDimBlankMs = 1500u;

    float    noiseFloor = 0.0f;
    uint8_t  dwell = 0;
    uint32_t resetAtMs = 0;
    uint32_t aeStableSinceMs = 0;
    uint16_t lastAeLines = 0;
    uint16_t lastAeGain = 0;
    bool     hasAeTelemetry = false;
    uint32_t dimBlankUntilMs = 0;

    void reset() {
        noiseFloor = 0.0f;
        dwell = 0;
        resetAtMs = 0;
        aeStableSinceMs = 0;
        dimBlankUntilMs = 0;
    }

    void seed(float p95NoisePct) {
        noiseFloor = clampf(p95NoisePct, 0.0f, 40.0f);
        dwell = 0;
    }

    void onHardReset(uint32_t nowMs) {
        resetAtMs = nowMs;
        aeStableSinceMs = nowMs;
        dwell = 0;
    }

    void onExposure(uint16_t lines, uint16_t gain, uint32_t nowMs) {
        if (!hasAeTelemetry || lines != lastAeLines || gain != lastAeGain) {
            lastAeLines = lines;
            lastAeGain = gain;
            aeStableSinceMs = nowMs;
            hasAeTelemetry = true;
        }
    }

    void onScreenDim(uint32_t nowMs) {
        dimBlankUntilMs = nowMs + kDimBlankMs;
        dwell = 0;
    }

    bool isDimBlanked(uint32_t nowMs) const {
        return dimBlankUntilMs != 0u && static_cast<int32_t>(dimBlankUntilMs - nowMs) > 0;
    }

    bool isSettling(uint32_t nowMs, bool hardReset) const {
        if (hardReset) return true;
        const uint32_t sinceReset = nowMs - resetAtMs;
        if (!hasAeTelemetry) return sinceReset < kDefaultSettleMs;
        if (sinceReset >= kAeCapMs) return false;
        if (sinceReset < kAeMinSettleMs) return true;
        return (nowMs - aeStableSinceMs) < kAeStableMs;
    }

    MotionResult update(float rawLevelPct, bool suppressed, float effLimitPct, uint32_t nowMs) {
        MotionResult out{};
        out.noiseFloorPct = noiseFloor;
        if (suppressed || isDimBlanked(nowMs)) {
            dwell = 0;
            out.blanked = true;
            return out;
        }
        const float above = std::max(0.0f, rawLevelPct - noiseFloor);
        if (above >= effLimitPct) {
            if (dwell < 255u) ++dwell;
            if (dwell >= kDwellFrames) out.triggered = true;
        } else {
            dwell = 0;
        }
        if (rawLevelPct < noiseFloor + kCalmBandPct && above < effLimitPct) {
            noiseFloor += (rawLevelPct - noiseFloor) * kNoiseAlpha;
        }
        out.aboveFloorPct = above;
        out.noiseFloorPct = noiseFloor;
        return out;
    }
};

// ==========================================================================
// 5. Tier 1 Port A Tracker (2 s Thermal/NCIR Glitch Dwell + Calm Drift EMA)
// ==========================================================================

struct PortChannel {
    static constexpr float   kDriftAlpha = 0.001f;
    static constexpr float   kCalmBandC = 1.5f;
    static constexpr uint8_t kTempDwellSecs = 2u;

    float   base = 0.0f;
    int     seconds = 0;
    int     missed = 0;
    uint8_t dwell = 0;
    bool    triggered = false;

    static bool distanceCrossed(uint16_t baseMm, float valueMm) {
        const long mm = lroundf(valueMm);
        return baseMm >= 400u && mm > 0 && static_cast<uint32_t>(mm) * 100u < static_cast<uint32_t>(baseMm) * 72u;
    }

    bool check(float value, bool available, bool distance = false, float tempThreshC = 3.0f) {
        if (!available) {
            if (distance && seconds >= 3 && ++missed <= 2) return false;
            *this = {};
            return false;
        }
        missed = 0;
        if (distance && seconds < 3 && value < 400.0f) {
            *this = {};
            return false;
        }
        const float change = fabsf(value - base);
        if (seconds < 3) {
            if (change > (distance ? base * 0.1f : 1.0f)) seconds = 0;
            base += (value - base) / float(++seconds);
            dwell = 0;
            return false;
        }
        if (triggered) {
            dwell = 0;
            if (distance ? (value >= base * 0.9f) : (change <= 0.5f * tempThreshC)) {
                triggered = false;
            }
            return false;
        }
        if (distance) {
            triggered = distanceCrossed(static_cast<uint16_t>(clampi(int(lroundf(base)), 0, 65535)), value);
            return triggered;
        }
        if (change < kCalmBandC) {
            base += (value - base) * kDriftAlpha;
        }
        if (change >= tempThreshC) {
            if (dwell < 255u) ++dwell;
            if (dwell >= kTempDwellSecs) {
                triggered = true;
                dwell = 0;
                return true;
            }
        } else {
            dwell = 0;
        }
        return false;
    }
};

struct PortNcirCold {
    uint8_t dwell = 0;
    bool    cold = false;

    bool check(float spotC, bool ready, float baseC, float tempThreshC = 3.0f) {
        if (!ready || spotC >= baseC - 0.5f * tempThreshC) {
            cold = false;
            dwell = 0;
            return false;
        }
        if (!cold && spotC <= baseC - tempThreshC) {
            if (dwell < 255u) ++dwell;
            if (dwell >= PortChannel::kTempDwellSecs) {
                cold = true;
                dwell = 0;
                return true;
            }
        } else {
            dwell = 0;
        }
        return false;
    }
};

// ==========================================================================
// 6. Tier 3 Session-Sticky Overnight Flood Guard (Solo Hits Only)
// ==========================================================================

struct FloodGuard {
    static constexpr int      kChannels = 9; // 0=Sound..8=Emf matching Source bits
    static constexpr int      kRingSize = 10;
    static constexpr uint32_t kWindowSec = 300u;
    static constexpr int      kSoloThreshold = 8;
    static constexpr uint8_t  kMaxSteps = 5u;
    static constexpr uint32_t kMaxCooldownSec = 60u;

    struct Channel {
        uint32_t stamps[kRingSize]{};
        uint8_t  count = 0;
        uint8_t  head = 0;
        uint8_t  steps = 0;
    };

    Channel  ch[kChannels]{};
    uint16_t guardedMask = 0;

    void reset() {
        for (auto &c : ch) c = {};
        guardedMask = 0;
    }

    static int channelIndex(uint16_t singleBit) {
        for (int i = 0; i < kChannels; ++i) {
            if (singleBit == uint16_t(1u << i)) return i;
        }
        return -1;
    }

    float margin(int idx) const {
        if (idx < 0 || idx >= kChannels) return 0.0f;
        const float s = float(ch[idx].steps);
        switch (idx) {
            case 0: return s * 3.0f;  // Sound: +3 dB
            case 1: return s * 15.0f; // Vibration: +15 mg
            case 2: return s * 5.0f;  // Motion: +5%
            case 3:                   // Wifi: +3 dB
            case 4: return s * 3.0f;  // Ble: +3 dB
            case 5:                   // Thermal: +1 C
            case 6: return s * 1.0f;  // Ncir: +1 C
            case 8: return s * 10.0f; // Emf: +10 mG
            default: return 0.0f;
        }
    }

    uint32_t effectiveWait(int idx, uint32_t baseWait) const {
        if (idx < 0 || idx >= kChannels || ch[idx].steps == 0u) return baseWait;
        uint32_t w = baseWait;
        for (uint8_t s = 0; s < ch[idx].steps && w < kMaxCooldownSec; ++s) {
            w = std::min<uint32_t>(kMaxCooldownSec, w * 2u);
        }
        return std::max(baseWait, w);
    }

    // Record accepted finding sources. Multi-sensor (2+) hits always bypass Flood Guard!
    // Returns true if this solo hit triggered a new session-sticky step-up.
    bool recordFinding(uint16_t acceptedSources, uint32_t second) {
        if (!acceptedSources) return false;
        // Multi-sensor bypass: more than 1 bit set.
        if ((acceptedSources & (acceptedSources - 1u)) != 0u) return false;
        const int idx = channelIndex(acceptedSources);
        if (idx < 0) return false;

        Channel &c = ch[idx];
        c.stamps[c.head] = second;
        c.head = uint8_t((c.head + 1u) % kRingSize);
        if (c.count < kRingSize) ++c.count;

        int recent = 0;
        for (uint8_t i = 0; i < c.count; ++i) {
            if (second >= c.stamps[i] && (second - c.stamps[i]) <= kWindowSec) {
                ++recent;
            }
        }
        if (recent >= kSoloThreshold) {
            if (c.steps < kMaxSteps) ++c.steps;
            c.count = 0;
            c.head = 0;
            guardedMask |= acceptedSources;
            return true;
        }
        return false;
    }
};

// ==========================================================================
// 7. Lightweight O(1) Rolling 8-Second Peak Tracker (16 x 500 ms buckets)
// ==========================================================================

struct PeakWindow8s {
    static constexpr int      kBuckets = 16;
    static constexpr uint32_t kBucketMs = 500u;

    float    buckets[kBuckets]{};
    uint32_t lastSlot = 0;
    bool     active = false;

    void reset() {
        std::memset(buckets, 0, sizeof(buckets));
        lastSlot = 0;
        active = false;
    }

    void advance(uint32_t nowMs) {
        const uint32_t slot = nowMs / kBucketMs;
        if (!active) {
            lastSlot = slot;
            active = true;
            return;
        }
        const uint32_t diff = slot - lastSlot;
        if (diff == 0u) return;
        if (diff >= uint32_t(kBuckets)) {
            std::memset(buckets, 0, sizeof(buckets));
        } else {
            for (uint32_t i = 1u; i <= diff; ++i) {
                buckets[(lastSlot + i) % kBuckets] = 0.0f;
            }
        }
        lastSlot = slot;
    }

    void push(float value, uint32_t nowMs) {
        advance(nowMs);
        const uint32_t idx = lastSlot % kBuckets;
        if (value > buckets[idx]) buckets[idx] = value;
    }

    float peak(uint32_t nowMs) {
        advance(nowMs);
        float m = 0.0f;
        for (int i = 0; i < kBuckets; ++i) {
            if (buckets[i] > m) m = buckets[i];
        }
        return m;
    }
};

// ==========================================================================
// 8. Exact Percentile / Median / MAD Helpers (Core 1, Outside Spinlock)
// ==========================================================================

inline float sortedPercentile(const float *sorted, size_t n, float p01) {
    if (!sorted || n == 0u) return 0.0f;
    if (n == 1u) return sorted[0];
    const float pos = clampf(p01, 0.0f, 1.0f) * float(n - 1u);
    const size_t lo = size_t(pos);
    const size_t hi = (lo + 1u < n) ? (lo + 1u) : lo;
    const float frac = pos - float(lo);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * frac;
}

inline float computePercentileCopy(const float *src, float *scratch, size_t n, float p01) {
    if (!src || !scratch || n == 0u) return 0.0f;
    std::memcpy(scratch, src, n * sizeof(float));
    std::sort(scratch, scratch + n);
    return sortedPercentile(scratch, n, p01);
}

inline void computeMedianAndMad(const float *src, float *scratch, size_t n, float &outMedian, float &outMad) {
    if (!src || !scratch || n == 0u) {
        outMedian = 0.0f;
        outMad = 0.0f;
        return;
    }
    std::memcpy(scratch, src, n * sizeof(float));
    std::sort(scratch, scratch + n);
    outMedian = sortedPercentile(scratch, n, 0.5f);
    for (size_t i = 0; i < n; ++i) {
        scratch[i] = fabsf(src[i] - outMedian);
    }
    std::sort(scratch, scratch + n);
    outMad = sortedPercentile(scratch, n, 0.5f);
}

// Residual headroom helper: NEVER double-cushions! Returns suggestedLimit > currentLimit
// ONLY when residual spikes (after Tier 1 baseline/allowance) still reach near/above currentLimit.
inline int residualSuggestedLimit(float residualPeak, int currentLimit, int headroom,
                                  int step, int minLimit, int maxLimit, bool &outNoisy) {
    if (residualPeak >= float(currentLimit)) {
        outNoisy = true;
        int target = int(ceilf(residualPeak)) + headroom;
        if (step > 1) target = ((target + step - 1) / step) * step;
        target = clampi(target, minLimit, maxLimit);
        return target > currentLimit ? target : currentLimit;
    }
    outNoisy = false;
    return currentLimit;
}

inline uint8_t readinessState(bool available, bool standby, float peak8s, float effLimit) {
    if (!available || standby || effLimit <= 0.0f) return 0u;
    if (peak8s >= effLimit) return 3u;
    if (peak8s >= 0.7f * effLimit) return 2u;
    return 1u;
}

} // namespace baseline
