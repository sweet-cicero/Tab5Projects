/**
 * @file rf_scheduler.h
 * @brief Pure, host-testable RF sweep scheduler and rolling Wi-Fi / BLE caches for DonniesTab5.
 *
 * No Arduino or FreeRTOS dependencies; covered by tests/firmware/rf_scheduler_test.cpp.
 *
 * Design:
 *  - Targeted-channel 2.4 GHz Wi-Fi: tracks occupied channels (1..13 bitmask) from active APs
 *    and runs fast single-channel sweeps when 1..4 channels are occupied, falling back to full
 *    band (ch=0) when 0 or >4 channels are occupied, with a periodic 10 s full-band discovery
 *    sweep (+ boot & manual rescan) to catch new APs on previously empty channels.
 *  - Rolling Wi-Fi AP cache (keyed by bssid_key, cap 48, 11 s staleness expiry) so merging
 *    per-channel scans or missing a probe response never causes fake dropouts or NEW flashes.
 *  - Rolling passive/active BLE cache (keyed by 48-bit MAC, cap 64, 9.5 s staleness expiry):
 *    fast ~450 ms passive bursts update RSSI/distance/brand with zero SCAN_REQ TX while
 *    preserving previously captured advertised names; periodic ~13 s (+ boot/manual) 1 s active
 *    sweeps discover device names.
 *  - Tab-aware dual-radio scheduling: balances fast interleaved Wi-Fi+BLE on Capture/Traces/Home,
 *    prioritizes Wi-Fi on Wi-Fi tab (BLE every 3rd cycle), prioritizes BLE on BLE tab (Wi-Fi
 *    every 3rd cycle), and drops to a gentle 8 s cadence on Review / other tools.
 */

#pragma once

#include "tab5_hal.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace rfsched {

/* Tuned Wi-Fi scan & cache constants */
static constexpr uint32_t kWifiActiveMinMs     = 30u;     /* Strictly <= kWifiActiveMaxMs (Arduino default is 100!) */
static constexpr uint32_t kWifiActiveMaxMs     = 65u;     /* Active probe dwell per channel */
static constexpr uint32_t kWifiFullDiscoveryMs = 10000u;  /* Full 13-ch discovery sweep cadence */
static constexpr uint32_t kWifiStaleMs         = 11000u;  /* Rolling AP staleness expiry (~10-12 s) */
static constexpr uint8_t  kWifiMaxTargetChans  = 4u;      /* Use targeted per-channel scan for 1..4 occupied ch */
static constexpr uint8_t  kWifiMaxChannel      = 13u;     /* 2.4 GHz channels 1..13 */
static constexpr uint8_t  kWifiCacheCap        = 48u;     /* >= 32 rolling AP entries */

/* Tuned BLE scan & cache constants */
static constexpr uint32_t kBlePassiveBurstMs   = 450u;    /* Short passive burst (zero SCAN_REQ TX) */
static constexpr uint32_t kBleActiveBurstMs    = 1000u;   /* Full active name-discovery sweep */
static constexpr uint32_t kBleActiveIntervalMs = 13000u;  /* Periodic active name discovery (~12-15 s) */
static constexpr uint32_t kBleStaleMs          = 9500u;   /* Rolling BLE device staleness expiry (9.5 s) */
static constexpr uint8_t  kBleCacheCap         = 64u;     /* >= 48 rolling BLE entries */
static constexpr uint16_t kBleScanIntervalMs   = 50u;     /* 50 ms interval / 45 ms window = 90% duty */
static constexpr uint16_t kBleScanWindowMs     = 45u;     /* -> 3 full ch 37/38/39 rotations per 450 ms burst */

/* Inter-cycle & dual-radio coexistence gaps (ms) */
static constexpr uint32_t kGapBalancedDualMs   = 250u;    /* Fast interleaved Wi-Fi + BLE (~1.0-1.5 s) */
static constexpr uint32_t kGapBalancedWifiOnly = 500u;    /* Balanced mode when BLE is unavailable */
static constexpr uint32_t kGapWifiFocusFastMs  = 350u;    /* Wi-Fi tab: fast Wi-Fi-only cycle (~0.6-1.0 s) */
static constexpr uint32_t kGapWifiFocusBothMs  = 300u;    /* Wi-Fi tab: every 3rd cycle (+BLE) */
static constexpr uint32_t kGapBleFocusFastMs   = 350u;    /* BLE tab: fast BLE-only cycle (~0.8-1.2 s) */
static constexpr uint32_t kGapBleFocusBothMs   = 250u;    /* BLE tab: every 3rd cycle (+Wi-Fi) */
static constexpr uint32_t kGapBackgroundMs     = 8000u;   /* Review / other tools (MicroSD uncontended) */
static constexpr uint32_t kDualRadioCoexGapMs  = 60u;     /* Brief yield between Wi-Fi and BLE on C6 */

static inline bool valid_rssi(int32_t raw_rssi) {
    return (raw_rssi < 0 && raw_rssi >= -120);
}

static inline uint16_t channel_bit(uint8_t ch) {
    if (ch < 1u || ch > kWifiMaxChannel) return 0u;
    return (uint16_t)(1u << (ch - 1u));
}

static inline uint8_t popcount16(uint16_t mask) {
    uint8_t n = 0;
    uint16_t m = (uint16_t)(mask & 0x1FFFu);
    while (m) {
        n += (uint8_t)(m & 1u);
        m >>= 1u;
    }
    return n;
}

static inline float estimate_ble_distance_m(int8_t rssi) {
    /* Log-distance path-loss model assuming -59 dBm @ 1 m, n = 2.1 */
    const float exp_val = (-59.0f - (float)rssi) / (10.0f * 2.1f);
    float dist = powf(10.0f, exp_val);
    if (dist < 0.2f) dist = 0.2f;
    if (dist > 35.0f) dist = 35.0f;
    return dist;
}

static inline void copy_str(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Matches rfbase::ble_display_name: advertised name, else "Brand 3F:1A", else "BLE-3F:1A". */
static inline void format_ble_display_name(char* out, size_t out_len,
                                           const char* adv_name,
                                           const char* vendor,
                                           const char* mac) {
    if (!out || out_len == 0u) return;
    if (adv_name && adv_name[0]) {
        copy_str(out, out_len, adv_name);
        return;
    }
    const size_t mlen = mac ? strlen(mac) : 0u;
    const char* tail = (mlen >= 5u) ? (mac + (mlen - 5u)) : "Node";
    if (vendor && vendor[0]) {
        snprintf(out, out_len, "%s %s", vendor, tail);
    } else {
        snprintf(out, out_len, "BLE-%s", tail);
    }
}

/* ==========================================================================
 * 1. Rolling Wi-Fi AP Cache (keyed by bssid_key, capacity 48, 11 s expiry)
 * ========================================================================== */

struct WifiCacheEntry {
    bool     used;
    uint64_t bssid_key;
    char     ssid[33];
    int8_t   rssi;
    uint8_t  channel;
    uint8_t  auth_mode;
    bool     encrypted;
    char     auth_name[12];
    uint32_t last_seen_ms;
};

struct WifiCache {
    WifiCacheEntry entries[kWifiCacheCap];

    void clear() {
        memset(entries, 0, sizeof(entries));
    }

    uint16_t prune(uint32_t now_ms) {
        uint16_t active = 0;
        for (uint8_t i = 0; i < kWifiCacheCap; ++i) {
            if (!entries[i].used) continue;
            if ((uint32_t)(now_ms - entries[i].last_seen_ms) > kWifiStaleMs) {
                entries[i].used = false;
            } else {
                active++;
            }
        }
        return active;
    }

    bool upsert(uint64_t bssid_key,
                const char* ssid,
                int32_t raw_rssi,
                uint8_t channel,
                uint8_t auth_mode,
                bool encrypted,
                const char* auth_name,
                uint32_t now_ms) {
        if (!bssid_key || !valid_rssi(raw_rssi)) return false;
        const int8_t rssi = (int8_t)raw_rssi;
        const bool incoming_real_ssid =
            (ssid != nullptr && ssid[0] != '\0' && strcmp(ssid, "<Hidden Network>") != 0);

        /* 1. Update existing BSSID in-place */
        for (uint8_t i = 0; i < kWifiCacheCap; ++i) {
            if (entries[i].used && entries[i].bssid_key == bssid_key) {
                WifiCacheEntry& e = entries[i];
                e.rssi = rssi;
                if (channel >= 1u && channel <= 14u) e.channel = channel;
                e.auth_mode = auth_mode;
                e.encrypted = encrypted;
                if (auth_name && auth_name[0]) copy_str(e.auth_name, sizeof(e.auth_name), auth_name);
                if (incoming_real_ssid) {
                    copy_str(e.ssid, sizeof(e.ssid), ssid);
                } else if (!e.ssid[0]) {
                    copy_str(e.ssid, sizeof(e.ssid), "<Hidden Network>");
                }
                e.last_seen_ms = now_ms;
                return true;
            }
        }

        /* 2. Find an empty slot (pruning expired entries if full) */
        int slot = -1;
        for (uint8_t i = 0; i < kWifiCacheCap; ++i) {
            if (!entries[i].used) {
                slot = (int)i;
                break;
            }
        }
        if (slot < 0) {
            prune(now_ms);
            for (uint8_t i = 0; i < kWifiCacheCap; ++i) {
                if (!entries[i].used) {
                    slot = (int)i;
                    break;
                }
            }
        }

        /* 3. Still full: replace weakest RSSI (tie-break: oldest) if incoming is stronger */
        if (slot < 0) {
            uint8_t weakest = 0;
            for (uint8_t i = 1; i < kWifiCacheCap; ++i) {
                const bool weaker = entries[i].rssi < entries[weakest].rssi;
                const bool tied_older =
                    (entries[i].rssi == entries[weakest].rssi) &&
                    ((uint32_t)(now_ms - entries[i].last_seen_ms) >
                     (uint32_t)(now_ms - entries[weakest].last_seen_ms));
                if (weaker || tied_older) weakest = i;
            }
            if (rssi <= entries[weakest].rssi) return false;
            slot = (int)weakest;
        }

        WifiCacheEntry& dst = entries[slot];
        memset(&dst, 0, sizeof(dst));
        dst.used         = true;
        dst.bssid_key    = bssid_key;
        copy_str(dst.ssid, sizeof(dst.ssid), incoming_real_ssid ? ssid : "<Hidden Network>");
        dst.rssi         = rssi;
        dst.channel      = channel;
        dst.auth_mode    = auth_mode;
        dst.encrypted    = encrypted;
        copy_str(dst.auth_name, sizeof(dst.auth_name),
                 (auth_name && auth_name[0]) ? auth_name : (encrypted ? "WPA2" : "OPEN"));
        dst.last_seen_ms = now_ms;
        return true;
    }

    /* Recompute occupied 2.4 GHz channel bitmask (bits 0..12 => ch 1..13) from active entries */
    uint16_t occupied_channel_mask(uint32_t now_ms) {
        prune(now_ms);
        uint16_t mask = 0;
        for (uint8_t i = 0; i < kWifiCacheCap; ++i) {
            if (entries[i].used) {
                mask |= channel_bit(entries[i].channel);
            }
        }
        return mask;
    }

    /* Export top max_out active APs sorted strongest-RSSI-first (tie-break: bssid_key ascending). */
    uint8_t export_snapshot(uint32_t now_ms,
                            tab5_wifi_ap_t* out_list,
                            uint64_t* out_bssid,
                            uint8_t max_out,
                            uint16_t* out_total_active) {
        prune(now_ms);
        uint8_t idx[kWifiCacheCap];
        uint8_t active = 0;
        for (uint8_t i = 0; i < kWifiCacheCap; ++i) {
            if (entries[i].used) idx[active++] = i;
        }
        for (uint8_t i = 0; i < active; ++i) {
            for (uint8_t j = (uint8_t)(i + 1u); j < active; ++j) {
                const WifiCacheEntry& a = entries[idx[i]];
                const WifiCacheEntry& b = entries[idx[j]];
                if (b.rssi > a.rssi || (b.rssi == a.rssi && b.bssid_key < a.bssid_key)) {
                    const uint8_t tmp = idx[i];
                    idx[i] = idx[j];
                    idx[j] = tmp;
                }
            }
        }
        if (out_total_active) *out_total_active = active;
        const uint8_t n = (active < max_out) ? active : max_out;
        for (uint8_t i = 0; i < n; ++i) {
            const WifiCacheEntry& src = entries[idx[i]];
            if (out_list) {
                tab5_wifi_ap_t* dst = &out_list[i];
                memset(dst, 0, sizeof(*dst));
                copy_str(dst->ssid, sizeof(dst->ssid), src.ssid);
                dst->rssi      = src.rssi;
                dst->channel   = src.channel;
                dst->auth_mode = src.auth_mode;
                dst->encrypted = src.encrypted;
                copy_str(dst->auth_name, sizeof(dst->auth_name), src.auth_name);
                dst->bssid_key = src.bssid_key;
            }
            if (out_bssid) out_bssid[i] = src.bssid_key;
        }
        return n;
    }
};

/* ==========================================================================
 * 2. Rolling Passive/Active BLE Cache (keyed by 48-bit MAC, cap 64, 9.5 s expiry)
 * ========================================================================== */

struct BleCacheEntry {
    bool     used;
    uint64_t mac_key;
    char     mac[18];
    char     adv_name[32];
    bool     has_name;
    char     vendor[16];
    uint16_t company_id;
    int8_t   rssi;
    uint32_t last_seen_ms;
};

struct BleCache {
    BleCacheEntry entries[kBleCacheCap];

    void clear() {
        memset(entries, 0, sizeof(entries));
    }

    uint16_t prune(uint32_t now_ms) {
        uint16_t active = 0;
        for (uint8_t i = 0; i < kBleCacheCap; ++i) {
            if (!entries[i].used) continue;
            if ((uint32_t)(now_ms - entries[i].last_seen_ms) > kBleStaleMs) {
                entries[i].used = false;
            } else {
                active++;
            }
        }
        return active;
    }

    /* Upsert a BLE observation; preserves previously captured name/has_name/vendor/company_id
     * when omitted in a passive advertisement packet (only overwrites with non-empty data). */
    bool upsert(uint64_t mac_key,
                const char* mac_str,
                const char* adv_name,
                uint16_t company_id,
                const char* vendor,
                int32_t raw_rssi,
                uint32_t now_ms) {
        if (!mac_key || !valid_rssi(raw_rssi)) return false;
        const int8_t rssi = (int8_t)raw_rssi;
        const char* resolved_vendor = (vendor && vendor[0])
            ? vendor
            : ((company_id != 0xFFFFu) ? tab5_ble_company_name(company_id) : "");

        /* 1. Update existing MAC in-place, preserving prior non-empty metadata */
        for (uint8_t i = 0; i < kBleCacheCap; ++i) {
            if (entries[i].used && entries[i].mac_key == mac_key) {
                BleCacheEntry& e = entries[i];
                e.rssi         = rssi;
                e.last_seen_ms = now_ms;
                if (mac_str && mac_str[0]) copy_str(e.mac, sizeof(e.mac), mac_str);
                if (adv_name && adv_name[0]) {
                    copy_str(e.adv_name, sizeof(e.adv_name), adv_name);
                    e.has_name = true;
                }
                if (company_id != 0xFFFFu) {
                    e.company_id = company_id;
                }
                if (resolved_vendor && resolved_vendor[0]) {
                    copy_str(e.vendor, sizeof(e.vendor), resolved_vendor);
                }
                return true;
            }
        }

        /* 2. Find an empty slot (pruning expired entries if full) */
        int slot = -1;
        for (uint8_t i = 0; i < kBleCacheCap; ++i) {
            if (!entries[i].used) {
                slot = (int)i;
                break;
            }
        }
        if (slot < 0) {
            prune(now_ms);
            for (uint8_t i = 0; i < kBleCacheCap; ++i) {
                if (!entries[i].used) {
                    slot = (int)i;
                    break;
                }
            }
        }

        /* 3. Still full: evict weakest RSSI (tie-break: oldest) if incoming is stronger */
        if (slot < 0) {
            uint8_t weakest = 0;
            for (uint8_t i = 1; i < kBleCacheCap; ++i) {
                const bool weaker = entries[i].rssi < entries[weakest].rssi;
                const bool tied_older =
                    (entries[i].rssi == entries[weakest].rssi) &&
                    ((uint32_t)(now_ms - entries[i].last_seen_ms) >
                     (uint32_t)(now_ms - entries[weakest].last_seen_ms));
                if (weaker || tied_older) weakest = i;
            }
            if (rssi <= entries[weakest].rssi) return false;
            slot = (int)weakest;
        }

        BleCacheEntry& dst = entries[slot];
        memset(&dst, 0, sizeof(dst));
        dst.used         = true;
        dst.mac_key      = mac_key;
        dst.company_id   = company_id;
        dst.rssi         = rssi;
        dst.last_seen_ms = now_ms;
        if (mac_str && mac_str[0]) copy_str(dst.mac, sizeof(dst.mac), mac_str);
        if (adv_name && adv_name[0]) {
            copy_str(dst.adv_name, sizeof(dst.adv_name), adv_name);
            dst.has_name = true;
        }
        if (resolved_vendor && resolved_vendor[0]) {
            copy_str(dst.vendor, sizeof(dst.vendor), resolved_vendor);
        }
        return true;
    }

    /* Export top max_out active BLE devices sorted strongest-RSSI-first (tie-break: mac_key asc). */
    uint8_t export_snapshot(uint32_t now_ms,
                            tab5_ble_dev_t* out_list,
                            uint8_t max_out,
                            uint16_t* out_total_active) {
        prune(now_ms);
        uint8_t idx[kBleCacheCap];
        uint8_t active = 0;
        for (uint8_t i = 0; i < kBleCacheCap; ++i) {
            if (entries[i].used) idx[active++] = i;
        }
        for (uint8_t i = 0; i < active; ++i) {
            for (uint8_t j = (uint8_t)(i + 1u); j < active; ++j) {
                const BleCacheEntry& a = entries[idx[i]];
                const BleCacheEntry& b = entries[idx[j]];
                if (b.rssi > a.rssi || (b.rssi == a.rssi && b.mac_key < a.mac_key)) {
                    const uint8_t tmp = idx[i];
                    idx[i] = idx[j];
                    idx[j] = tmp;
                }
            }
        }
        if (out_total_active) *out_total_active = active;
        const uint8_t n = (active < max_out) ? active : max_out;
        for (uint8_t i = 0; i < n; ++i) {
            const BleCacheEntry& src = entries[idx[i]];
            if (out_list) {
                tab5_ble_dev_t* dst = &out_list[i];
                memset(dst, 0, sizeof(*dst));
                copy_str(dst->mac, sizeof(dst->mac), src.mac);
                dst->rssi           = src.rssi;
                dst->est_distance_m = estimate_ble_distance_m(src.rssi);
                dst->has_name       = src.has_name;
                copy_str(dst->vendor, sizeof(dst->vendor), src.vendor);
                dst->company_id     = src.company_id;
                format_ble_display_name(dst->name, sizeof(dst->name),
                                        src.has_name ? src.adv_name : "",
                                        src.vendor, src.mac);
            }
        }
        return n;
    }
};

/* ==========================================================================
 * 3. Tab-Aware Dual-Radio Scheduler & Sweep Planner
 * ========================================================================== */

struct WifiSweepPlan {
    bool     full_band;
    uint8_t  channel_count;
    uint8_t  channels[kWifiMaxTargetChans];
    uint16_t occupied_mask;
    uint8_t  occupied_count;
};

enum class SchedMode : uint8_t {
    BalancedFast = 0, /* Capture active, or Home / Trace(live) / RF->Traces */
    WifiFocus    = 1, /* RF->Wi-Fi tab (not capturing) */
    BleFocus     = 2, /* RF->BLE tab (not capturing, BLE available) */
    Background   = 3  /* Review or non-RF tools (EVP, Camera, Seismo, Grove) */
};

struct SchedContext {
    bool capture_active;
    bool is_rf_screen;
    bool is_fast_screen; /* Home or Trace(non-Review) */
    bool in_review;
    int  wireless_tab;   /* 0=Traces, 1=Wi-Fi, 2=BLE */
    bool ble_available;
};

struct CyclePlan {
    SchedMode mode;
    bool      run_wifi;
    bool      run_ble;
    bool      ble_first;
    uint32_t  wait_ms;
};

static inline SchedMode classify_mode(const SchedContext& ctx) {
    if (ctx.capture_active) return SchedMode::BalancedFast;
    if (ctx.in_review) return SchedMode::Background;
    if (ctx.is_rf_screen) {
        if (ctx.wireless_tab == 1) return SchedMode::WifiFocus;
        if (ctx.wireless_tab == 2 && ctx.ble_available) return SchedMode::BleFocus;
        return SchedMode::BalancedFast;
    }
    if (ctx.is_fast_screen) return SchedMode::BalancedFast;
    return SchedMode::Background;
}

struct RfScheduler {
    bool      has_wifi_full      = false;
    uint32_t  last_wifi_full_ms  = 0;
    bool      has_ble_active     = false;
    uint32_t  last_ble_active_ms = 0;
    SchedMode last_mode          = SchedMode::BalancedFast;
    uint32_t  cycle_in_mode      = 0;

    void reset() {
        has_wifi_full      = false;
        last_wifi_full_ms  = 0;
        has_ble_active     = false;
        last_ble_active_ms = 0;
        last_mode          = SchedMode::BalancedFast;
        cycle_in_mode      = 0;
    }

    WifiSweepPlan plan_wifi_sweep(WifiCache& cache, uint32_t now_ms, bool force_full) const {
        WifiSweepPlan plan;
        memset(&plan, 0, sizeof(plan));
        const uint16_t mask = cache.occupied_channel_mask(now_ms);
        const uint8_t occ   = popcount16(mask);
        plan.occupied_mask  = mask;
        plan.occupied_count = occ;

        const bool due_full =
            force_full || !has_wifi_full ||
            ((uint32_t)(now_ms - last_wifi_full_ms) >= kWifiFullDiscoveryMs);
        const bool can_target = (occ >= 1u && occ <= kWifiMaxTargetChans);

        if (due_full || !can_target) {
            plan.full_band     = true;
            plan.channel_count = 0;
            return plan;
        }

        plan.full_band     = false;
        plan.channel_count = 0;
        for (uint8_t ch = 1u; ch <= kWifiMaxChannel; ++ch) {
            if ((mask & channel_bit(ch)) && plan.channel_count < kWifiMaxTargetChans) {
                plan.channels[plan.channel_count++] = ch;
            }
        }
        return plan;
    }

    void note_wifi_full_done(uint32_t now_ms) {
        has_wifi_full     = true;
        last_wifi_full_ms = now_ms;
    }

    bool ble_should_use_active(uint32_t now_ms, bool force_active) const {
        return force_active || !has_ble_active ||
               ((uint32_t)(now_ms - last_ble_active_ms) >= kBleActiveIntervalMs);
    }

    void note_ble_active_done(uint32_t now_ms) {
        has_ble_active     = true;
        last_ble_active_ms = now_ms;
    }

    /* Minimum rest interval since last completed cycle before starting the next auto cycle. */
    uint32_t next_wait_ms(SchedMode mode, bool ble_wanted) const {
        switch (mode) {
            case SchedMode::BalancedFast:
                return ble_wanted ? kGapBalancedDualMs : kGapBalancedWifiOnly;
            case SchedMode::WifiFocus:
                return kGapWifiFocusFastMs;
            case SchedMode::BleFocus:
                return kGapBleFocusFastMs;
            case SchedMode::Background:
            default:
                return kGapBackgroundMs;
        }
    }

    CyclePlan advance_cycle(SchedMode mode, bool ble_available, bool ble_probed) {
        if (mode != last_mode) {
            last_mode     = mode;
            cycle_in_mode = 0;
        }
        const uint32_t idx    = cycle_in_mode++;
        const bool ble_wanted = (!ble_probed) || ble_available;

        CyclePlan cp;
        memset(&cp, 0, sizeof(cp));
        cp.mode = mode;

        switch (mode) {
            case SchedMode::BalancedFast:
                cp.run_wifi  = true;
                cp.run_ble   = ble_wanted;
                cp.ble_first = false;
                cp.wait_ms   = ble_wanted ? kGapBalancedDualMs : kGapBalancedWifiOnly;
                break;

            case SchedMode::WifiFocus:
                cp.run_wifi  = true;
                cp.run_ble   = ble_wanted && (!ble_probed || (idx % 3u) == 2u);
                cp.ble_first = false;
                cp.wait_ms   = cp.run_ble ? kGapWifiFocusBothMs : kGapWifiFocusFastMs;
                break;

            case SchedMode::BleFocus:
                cp.run_ble   = ble_wanted;
                cp.run_wifi  = ((idx % 3u) == 2u);
                cp.ble_first = true;
                cp.wait_ms   = cp.run_wifi ? kGapBleFocusBothMs : kGapBleFocusFastMs;
                break;

            case SchedMode::Background:
            default:
                cp.run_wifi  = true;
                cp.run_ble   = ble_wanted && (!ble_probed || (idx % 3u) == 2u);
                cp.ble_first = false;
                cp.wait_ms   = kGapBackgroundMs;
                break;
        }
        return cp;
    }
};

} // namespace rfsched
