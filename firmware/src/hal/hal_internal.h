/**
 * @file hal_internal.h
 * @brief Internal subsystem hooks & shared I2C0 bus mutex for DonniesTab5 HAL modules
 */

#pragma once

#include "tab5_hal.h"

void hal_i2c_lock(void);
void hal_i2c_unlock(void);

bool hal_imu_init(void);
void hal_imu_update(uint32_t dt_ms);

void hal_wireless_init(void);
void hal_wireless_update(void);
uint64_t hal_wireless_wifi_bssid_key(uint8_t index, const char* ssid, uint8_t channel);

void hal_camera_init(void);
void hal_camera_update(uint32_t dt_ms);
void hal_camera_on_sd_mounted(void);

typedef struct {
    bool     hw_streaming;
    uint32_t csi_isr_frames;
    uint8_t  raw_min;
    uint8_t  raw_max;
    uint8_t  raw_mean;
    uint16_t distinct_colors;
    uint16_t exposure_lines;
    uint16_t gain_x100;
    float    motion_pct;
} hal_camera_diag_t;

void hal_camera_get_diag(hal_camera_diag_t* out_diag);

void hal_audio_init(void);
void hal_audio_update(void);
void hal_evp_on_sd_mounted(void);
void hal_evp_on_sd_unmounted(void);

void hal_power_storage_init(void);
void hal_power_storage_update(uint32_t now_ms);
void hal_storage_sync_init(void);
void hal_storage_io_lock(void);
void hal_storage_io_lock_usb(void);
void hal_storage_io_unlock(void);
uint32_t hal_storage_get_epoch(void);
void hal_storage_bump_epoch(void);
void hal_usb_release_sd_handle_locked(void);
void hal_usb_notify_capture_start(void);
void hal_storage_notify_snapshot(void);
void hal_storage_refresh_space(void);
void hal_storage_mark_unmounted(void);
bool hal_storage_probe_sd(void);
/* Fast physical card probe (two raw 512-byte sector reads, takes the SD I/O lock): returns false
 * and marks storage unmounted when the card is gone/unreadable. Otherwise reports a non-zero card
 * identity signature (MBR disk ID/partition table + volume serial/geometry). A signature that
 * differs from the mounted card's bumps the card session + storage epoch and marks storage
 * unmounted so the old card's FAT state can never write to the new card. */
bool hal_storage_probe_card(uint64_t* out_card_sig);
/* Monotonic non-zero card identity session: changes only when a DIFFERENT card is detected
 * (remount with another identity, unreadable identity, or a swap seen by the probe). */
uint32_t hal_storage_card_session(void);
void hal_power_set_grove_i2c_active(bool active);

void hal_ghost_init(void);
void hal_ghost_fast_imu_hook(void);

/* ==========================================================================
 * Pure, host-testable RF helpers shared by hal_wireless.cpp and hal_ghost.cpp
 * (no FreeRTOS / Arduino dependencies; covered by tests/firmware/rf_baseline_test.cpp)
 * ========================================================================== */
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace rfbase {

static constexpr int kMaxEntries = 16;

/* "AA:BB:CC:DD:EE:FF" -> 48-bit key (0 when malformed) */
inline uint64_t mac_key(const char* mac_str) {
    if (!mac_str) return 0ULL;
    uint64_t v = 0;
    int nibbles = 0;
    for (const char* p = mac_str; *p; ++p) {
        const char c = *p;
        if (c == ':' || c == '-') continue;
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else return 0ULL;
        if (++nibbles > 12) return 0ULL;
        v = (v << 4) | (uint64_t)d;
    }
    return (nibbles == 12 && v != 0ULL) ? v : 0ULL;
}

/* FNV-1a fallback key for entries without a usable address */
inline uint64_t text_key(const char* text, uint8_t salt) {
    uint64_t h = 1469598103934665603ULL;
    if (text) {
        while (*text) {
            h ^= (uint8_t)*text++;
            h *= 1099511628211ULL;
        }
    }
    h ^= (uint64_t)salt;
    h *= 1099511628211ULL;
    return h ? h : 1ULL;
}

inline uint64_t ble_key(const char* mac, const char* name) {
    const uint64_t k = mac_key(mac);
    return k ? k : text_key(name, 0xB1u);
}

/* Display name for a BLE advertiser: advertised name, else "Brand 3F:1A", else "BLE-3F:1A" */
inline void ble_display_name(char* out, size_t out_len, const char* adv_name,
                             const char* vendor, const char* mac) {
    if (!out || out_len == 0) return;
    if (adv_name && adv_name[0]) {
        size_t n = strlen(adv_name);
        if (n >= out_len) n = out_len - 1;
        memcpy(out, adv_name, n);
        out[n] = '\0';
        return;
    }
    const size_t mlen = mac ? strlen(mac) : 0;
    const char* tail = (mlen >= 5) ? mac + (mlen - 5) : "Node";
    if (vendor && vendor[0]) snprintf(out, out_len, "%s %s", vendor, tail);
    else snprintf(out, out_len, "BLE-%s", tail);
}

struct Entry {
    uint64_t key;
    int8_t   rssi;
};

/* A truly-locked snapshot: written only by lock()/clear(), never by evaluate(). */
struct Baseline {
    bool    locked;
    uint8_t count;
    Entry   e[kMaxEntries];
};

struct Sample {
    uint64_t    key;
    int8_t      rssi;
    const char* label;
};

struct Result {
    float   disturbance_db; /* Mean excess delta over matched entries (0 when nothing matched) */
    uint8_t matched;
    uint8_t new_count;
    int8_t  top_delta_db;
    char    top_mover[32];
};

inline void clear(Baseline& b) {
    memset(&b, 0, sizeof(b));
}

inline void lock(Baseline& b, const Sample* s, uint8_t n) {
    clear(b);
    for (uint8_t i = 0; i < n; ++i) {
        if (!s[i].key) continue;
        bool dup = false;
        for (uint8_t k = 0; k < b.count; ++k) {
            if (b.e[k].key == s[i].key) {
                if (s[i].rssi > b.e[k].rssi) b.e[k].rssi = s[i].rssi;
                dup = true;
                break;
            }
        }
        if (dup || b.count >= kMaxEntries) continue;
        b.e[b.count].key  = s[i].key;
        b.e[b.count].rssi = s[i].rssi;
        b.count++;
    }
    b.locked = true;
}

/* Signed delta and NEW flag for one entry; false when the baseline is not locked. */
inline bool lookup(const Baseline& b, uint64_t key, int8_t rssi, int8_t* out_delta, bool* out_new) {
    if (out_delta) *out_delta = 0;
    if (out_new) *out_new = false;
    if (!b.locked || !key) return false;
    for (uint8_t i = 0; i < b.count; ++i) {
        if (b.e[i].key == key) {
            int d = (int)rssi - (int)b.e[i].rssi;
            if (d > 127) d = 127;
            if (d < -127) d = -127;
            if (out_delta) *out_delta = (int8_t)d;
            return true;
        }
    }
    if (out_new) *out_new = true;
    return true;
}

/* Compare a scan against the locked baseline. `allowance_db` subtracts normal beacon jitter and
 * entries whose LOCKED baseline RSSI was weaker than `floor_dbm` are excluded from the disturbance
 * mean when stronger room entries exist (so shadowed strong APs still register cleanly!). */
inline Result evaluate(const Baseline& b, const Sample* s, uint8_t n, float allowance_db, int8_t floor_dbm) {
    Result r;
    memset(&r, 0, sizeof(r));
    if (!b.locked) return r;
    float sum_strong = 0.0f;
    float sum_all    = 0.0f;
    uint8_t strong_n = 0;
    uint8_t all_n    = 0;
    int best_abs = -1;
    for (uint8_t i = 0; i < n; ++i) {
        if (!s[i].key) continue;
        int8_t base_rssi = 0;
        bool found = false;
        for (uint8_t k = 0; k < b.count; ++k) {
            if (b.e[k].key == s[i].key) {
                base_rssi = b.e[k].rssi;
                found = true;
                break;
            }
        }
        if (!found) {
            r.new_count++;
            continue;
        }
        int d = (int)s[i].rssi - (int)base_rssi;
        if (d > 127) d = 127;
        if (d < -127) d = -127;
        const int ad = d < 0 ? -d : d;
        if (ad > best_abs) {
            best_abs = ad;
            r.top_delta_db = (int8_t)d;
            const char* lbl = s[i].label ? s[i].label : "";
            size_t ln = strlen(lbl);
            if (ln >= sizeof(r.top_mover)) ln = sizeof(r.top_mover) - 1;
            memcpy(r.top_mover, lbl, ln);
            r.top_mover[ln] = '\0';
        }
        const float fd = (float)ad;
        const float excess = (fd > allowance_db) ? ((fd - allowance_db) * 0.85f) : (fd * 0.15f);
        sum_all += excess;
        all_n++;
        if (base_rssi >= floor_dbm) {
            sum_strong += excess;
            strong_n++;
        }
    }
    if (strong_n > 0) {
        r.matched = strong_n;
        r.disturbance_db = sum_strong / (float)strong_n;
    } else if (all_n > 0) {
        r.matched = all_n;
        r.disturbance_db = sum_all / (float)all_n;
    }
    if (r.disturbance_db > 30.0f) r.disturbance_db = 30.0f;
    return r;
}

} // namespace rfbase
