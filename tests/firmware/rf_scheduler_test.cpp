// Unit tests for targeted-channel Wi-Fi scanning, rolling Wi-Fi + BLE caches,
// passive/active BLE cadence + metadata preservation, and tab-aware dual-radio scheduling.
#include "rf_scheduler.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

static void checkWifiOccupiedMaskAndPlanning() {
    rfsched::WifiCache cache;
    rfsched::RfScheduler sched;
    cache.clear();
    sched.reset();

    // 1. On boot (before any full sweep), must run FULL discovery sweep even if forced=false.
    rfsched::WifiSweepPlan p = sched.plan_wifi_sweep(cache, 1000u, false);
    assert(p.full_band);
    assert(p.channel_count == 0);
    assert(p.occupied_mask == 0);
    assert(p.occupied_count == 0);

    // 2. Boot full sweep discovers APs on channels 1, 6, 11 (3 occupied channels).
    assert(cache.upsert(0xAA0001ULL, "Home-2G",   -46, 6,  3, true,  "WPA2",   1500u));
    assert(cache.upsert(0xAA0002ULL, "Neighbor1", -62, 1,  3, true,  "WPA2/3", 1500u));
    assert(cache.upsert(0xAA0003ULL, "CafeOpen",  -70, 11, 0, false, "OPEN",   1500u));
    assert(cache.upsert(0xAA0004ULL, "Mesh-Ch6",  -58, 6,  3, true,  "WPA3",   1500u));
    // Channel 0 / >13 do not pollute bits 0..12.
    assert(rfsched::channel_bit(0) == 0u);
    assert(rfsched::channel_bit(14) == 0u);
    assert(rfsched::channel_bit(1) == 0x0001u);
    assert(rfsched::channel_bit(13) == 0x1000u);
    sched.note_wifi_full_done(1500u);

    // 3. Fast cycle 1 s later -> TARGETED scan on {1, 6, 11} sorted ascending.
    p = sched.plan_wifi_sweep(cache, 2500u, false);
    assert(!p.full_band);
    assert(p.occupied_count == 3);
    assert(p.channel_count == 3);
    assert(p.channels[0] == 1 && p.channels[1] == 6 && p.channels[2] == 11);

    // 4. Adding a 4th occupied channel (ch 13) stays TARGETED (1..4).
    assert(cache.upsert(0xAA0005ULL, "Ch13-AP", -75, 13, 3, true, "WPA2", 3000u));
    p = sched.plan_wifi_sweep(cache, 3500u, false);
    assert(!p.full_band);
    assert(p.occupied_count == 4);
    assert(p.channel_count == 4);
    assert(p.channels[0] == 1 && p.channels[1] == 6 && p.channels[2] == 11 && p.channels[3] == 13);

    // 5. Adding a 5th occupied channel (ch 3) exceeds 4 -> falls back to FULL band (ch=0).
    assert(cache.upsert(0xAA0006ULL, "Ch3-AP", -78, 3, 3, true, "WPA2", 4000u));
    p = sched.plan_wifi_sweep(cache, 4500u, false);
    assert(p.full_band);
    assert(p.occupied_count == 5);
    assert(p.channel_count == 0);

    // 6. Manual Scan Now (force_full=true) forces FULL discovery even with <= 4 occupied channels.
    cache.clear();
    sched.reset();
    assert(cache.upsert(0xBB0001ULL, "SoloAP", -50, 6, 3, true, "WPA2", 1000u));
    sched.note_wifi_full_done(1000u);
    p = sched.plan_wifi_sweep(cache, 2000u, false);
    assert(!p.full_band && p.channel_count == 1 && p.channels[0] == 6);
    p = sched.plan_wifi_sweep(cache, 2000u, true);
    assert(p.full_band);

    // 7. Periodic 10 s full-band discovery sweep triggers at >= kWifiFullDiscoveryMs (10000 ms).
    p = sched.plan_wifi_sweep(cache, 10999u, false);
    assert(!p.full_band && p.channel_count == 1 && p.channels[0] == 6);
    p = sched.plan_wifi_sweep(cache, 11000u, false);
    assert(p.full_band);
    sched.note_wifi_full_done(11000u);
    // Refresh SoloAP on full sweep so it stays active; next fast cycle returns to targeted!
    assert(cache.upsert(0xBB0001ULL, "SoloAP", -51, 6, 3, true, "WPA2", 11000u));
    p = sched.plan_wifi_sweep(cache, 12000u, false);
    assert(!p.full_band && p.channel_count == 1 && p.channels[0] == 6);

    // 8. If all APs expire (0 occupied channels), falls back to FULL band.
    p = sched.plan_wifi_sweep(cache, 11000u + rfsched::kWifiStaleMs + 1u, false);
    assert(p.full_band && p.occupied_count == 0 && p.occupied_mask == 0);
}

static void checkWifiRollingCacheMergeAndExpiry() {
    rfsched::WifiCache cache;
    cache.clear();

    // Reject invalid RSSI and zero keys strictly.
    assert(!cache.upsert(0ULL, "BadKey", -50, 6, 3, true, "WPA2", 1000u));
    assert(!cache.upsert(0x1111ULL, "ZeroRssi", 0, 6, 3, true, "WPA2", 1000u));
    assert(!cache.upsert(0x1111ULL, "PosRssi", +10, 6, 3, true, "WPA2", 1000u));
    assert(!cache.upsert(0x1111ULL, "TooWeak", -121, 6, 3, true, "WPA2", 1000u));
    assert(cache.upsert(0x1111ULL, "EdgeMin", -120, 1, 3, true, "WPA2", 1000u));
    assert(cache.upsert(0x2222ULL, "EdgeMax", -1, 11, 0, false, "OPEN", 1000u));

    // Sequential per-channel merges preserve APs from other channels without dropouts.
    assert(cache.upsert(0x3333ULL, "LivingRoom", -48, 6, 3, true, "WPA2/3", 2000u));
    // Updating existing AP with empty/<Hidden Network> SSID preserves its real SSID!
    assert(cache.upsert(0x3333ULL, "", -44, 6, 3, true, "WPA2/3", 3000u));
    assert(cache.upsert(0x3333ULL, "<Hidden Network>", -45, 6, 3, true, "WPA2/3", 3500u));

    tab5_wifi_ap_t out[TAB5_MAX_WIFI_NETWORKS];
    uint64_t keys[TAB5_MAX_WIFI_NETWORKS];
    uint16_t total_active = 0;
    uint8_t n = cache.export_snapshot(4000u, out, keys, TAB5_MAX_WIFI_NETWORKS, &total_active);
    assert(n == 3 && total_active == 3);
    // Strongest RSSI first: EdgeMax (-1), LivingRoom (-45), EdgeMin (-120).
    assert(out[0].rssi == -1 && keys[0] == 0x2222ULL);
    assert(out[1].rssi == -45 && keys[1] == 0x3333ULL && !strcmp(out[1].ssid, "LivingRoom"));
    assert(out[2].rssi == -120 && keys[2] == 0x1111ULL);

    // Staleness expiry (~11 s): EdgeMax/EdgeMin last seen at t=1000 survive at t=12000, expire at t=12001.
    n = cache.export_snapshot(1000u + rfsched::kWifiStaleMs, out, keys, TAB5_MAX_WIFI_NETWORKS, &total_active);
    assert(n == 3 && total_active == 3);
    n = cache.export_snapshot(1000u + rfsched::kWifiStaleMs + 1u, out, keys, TAB5_MAX_WIFI_NETWORKS, &total_active);
    assert(n == 1 && total_active == 1 && keys[0] == 0x3333ULL);

    // Capacity >= 32 and top-16 sorting + weakest eviction when full.
    static_assert(rfsched::kWifiCacheCap >= 32u, "Wi-Fi cache capacity must be >= 32");
    cache.clear();
    for (uint8_t i = 0; i < rfsched::kWifiCacheCap; ++i) {
        char name[24];
        snprintf(name, sizeof(name), "AP-%02u", (unsigned)i);
        assert(cache.upsert(0x1000ULL + i, name, -95 + (int32_t)(i % 40), (uint8_t)(1 + (i % 13)),
                            3, true, "WPA2", 20000u));
    }
    // Weaker than all entries in full cache is ignored; stronger evicts weakest.
    assert(!cache.upsert(0x9998ULL, "SuperWeak", -105, 6, 3, true, "WPA2", 20500u));
    assert(cache.upsert(0x9999ULL, "RightHere", -32, 6, 3, true, "WPA3", 20500u));

    n = cache.export_snapshot(20500u, out, keys, TAB5_MAX_WIFI_NETWORKS, &total_active);
    assert(n == TAB5_MAX_WIFI_NETWORKS);
    assert(total_active == rfsched::kWifiCacheCap);
    assert(keys[0] == 0x9999ULL && out[0].rssi == -32 && !strcmp(out[0].ssid, "RightHere"));
    for (uint8_t i = 1; i < n; ++i) {
        assert(out[i - 1].rssi >= out[i].rssi);
    }

    // Wraparound safety near UINT32_MAX.
    cache.clear();
    const uint32_t near_wrap = 0xFFFFFF00u;
    assert(cache.upsert(0xCAFEULL, "WrapAP", -55, 6, 3, true, "WPA2", near_wrap));
    assert(cache.prune(near_wrap + 5000u) == 1);
    assert(cache.prune(near_wrap + rfsched::kWifiStaleMs + 10u) == 0);
}

static void checkBleRollingCacheMetadataAndCadence() {
    rfsched::BleCache cache;
    rfsched::RfScheduler sched;
    cache.clear();
    sched.reset();
    static_assert(rfsched::kBleCacheCap >= 48u, "BLE cache capacity must be >= 48");

    // 1. Active vs passive cadence: boot -> active; next 12.999 s -> passive; >= 13 s -> active; force -> active.
    assert(sched.ble_should_use_active(1000u, false));
    sched.note_ble_active_done(1500u);
    assert(!sched.ble_should_use_active(2000u, false));
    assert(!sched.ble_should_use_active(1500u + rfsched::kBleActiveIntervalMs - 1u, false));
    assert(sched.ble_should_use_active(1500u + rfsched::kBleActiveIntervalMs, false));
    assert(sched.ble_should_use_active(2000u, true)); // Manual Scan Now forces active.

    // 2. Strict invalid RSSI & zero-key filtering.
    assert(!cache.upsert(0ULL, "00:00:00:00:00:00", "Bad", 0x004Cu, "Apple", -50, 1000u));
    assert(!cache.upsert(0xA1B2C3D4E5F6ULL, "A1:B2:C3:D4:E5:F6", "Zero", 0x004Cu, "Apple", 0, 1000u));
    assert(!cache.upsert(0xA1B2C3D4E5F6ULL, "A1:B2:C3:D4:E5:F6", "Pos", 0x004Cu, "Apple", 5, 1000u));
    assert(!cache.upsert(0xA1B2C3D4E5F6ULL, "A1:B2:C3:D4:E5:F6", "Weak", 0x004Cu, "Apple", -121, 1000u));

    // 3. Boot ACTIVE scan captures advertised name + Samsung company ID.
    const uint64_t budsMac = 0xC869CD9C3F1AULL;
    assert(cache.upsert(budsMac, "C8:69:CD:9C:3F:1A", "Galaxy Buds2", 0x0075u, "Samsung", -62, 1500u));

    // 4. Passive burst 1 s later sees updated RSSI (-48 dBm) WITHOUT name and WITHOUT mfg data!
    // Must update RSSI/distance/timestamp AND preserve name, has_name, vendor, company_id.
    assert(cache.upsert(budsMac, "C8:69:CD:9C:3F:1A", "", 0xFFFFu, "", -48, 2500u));

    // 5. Passive burst first discovers an unnamed Apple beacon (company_id=0x004C, no name).
    const uint64_t appleMac = 0xAABBCCDDEEFFULL;
    assert(cache.upsert(appleMac, "AA:BB:CC:DD:EE:FF", "", 0x004Cu, "", -55, 2500u));

    // 6. Unnamed beacon with no company ID -> "BLE-11:22".
    const uint64_t rawMac = 0x102030401122ULL;
    assert(cache.upsert(rawMac, "10:20:30:40:11:22", "", 0xFFFFu, "", -74, 2500u));

    tab5_ble_dev_t out[TAB5_MAX_BLE_DEVICES];
    uint16_t total_active = 0;
    uint8_t n = cache.export_snapshot(3000u, out, TAB5_MAX_BLE_DEVICES, &total_active);
    assert(n == 3 && total_active == 3);

    // Strongest first: buds (-48), apple (-55), raw (-74).
    assert(out[0].rssi == -48);
    assert(out[0].has_name && !strcmp(out[0].name, "Galaxy Buds2"));
    assert(out[0].company_id == 0x0075u && !strcmp(out[0].vendor, "Samsung"));
    assert(out[0].est_distance_m > 0.2f && out[0].est_distance_m < 1.0f);

    assert(out[1].rssi == -55);
    assert(!out[1].has_name && !strcmp(out[1].name, "Apple EE:FF"));
    assert(out[1].company_id == 0x004Cu && !strcmp(out[1].vendor, "Apple"));

    assert(out[2].rssi == -74);
    assert(!out[2].has_name && !strcmp(out[2].name, "BLE-11:22"));
    assert(out[2].company_id == 0xFFFFu && !strcmp(out[2].vendor, ""));

    // Later active scan upgrades Apple beacon with real name while preserving vendor/company_id.
    assert(cache.upsert(appleMac, "AA:BB:CC:DD:EE:FF", "Donnies Watch", 0xFFFFu, "", -53, 5000u));
    n = cache.export_snapshot(5500u, out, TAB5_MAX_BLE_DEVICES, &total_active);
    assert(n == 3);
    assert(out[1].has_name && !strcmp(out[1].name, "Donnies Watch"));
    assert(out[1].company_id == 0x004Cu && !strcmp(out[1].vendor, "Apple"));

    // 7. 9.5 s staleness expiry: buds & raw last seen at t=2500 survive at t=12000 (9500 ms),
    //    expire cleanly at t=12001 (9501 ms), while apple (seen at 5000) survives!
    n = cache.export_snapshot(2500u + rfsched::kBleStaleMs, out, TAB5_MAX_BLE_DEVICES, &total_active);
    assert(n == 3 && total_active == 3);
    n = cache.export_snapshot(2500u + rfsched::kBleStaleMs + 1u, out, TAB5_MAX_BLE_DEVICES, &total_active);
    assert(n == 1 && total_active == 1 && !strcmp(out[0].name, "Donnies Watch"));

    // 8. Full 64-entry cache publishes top 16 sorted strongest-first with ble_seen == 64.
    cache.clear();
    for (uint8_t i = 0; i < rfsched::kBleCacheCap; ++i) {
        char mac[18];
        snprintf(mac, sizeof(mac), "D0:00:00:00:01:%02X", (unsigned)i);
        assert(cache.upsert(0xD00000000100ULL + i, mac, "", 0x004Cu, "Apple",
                            -98 + (int32_t)(i % 50), 30000u));
    }
    assert(!cache.upsert(0xE00000000001ULL, "E0:00:00:00:00:01", "Far", 0xFFFFu, "", -110, 30100u));
    assert(cache.upsert(0xE00000000002ULL, "E0:00:00:00:00:02", "Closest", 0x00E0u, "Google", -34, 30100u));
    n = cache.export_snapshot(30100u, out, TAB5_MAX_BLE_DEVICES, &total_active);
    assert(n == TAB5_MAX_BLE_DEVICES);
    assert(total_active == rfsched::kBleCacheCap);
    assert(out[0].rssi == -34 && !strcmp(out[0].name, "Closest") && !strcmp(out[0].vendor, "Google"));
    for (uint8_t i = 1; i < n; ++i) {
        assert(out[i - 1].rssi >= out[i].rssi);
    }
}

static void checkTabAwareScheduling() {
    rfsched::RfScheduler sched;
    sched.reset();

    // 1. Mode classification across all screens, tabs, Review, and Capture.
    assert(rfsched::classify_mode({true,  false, false, true,  0, true})  == rfsched::SchedMode::BalancedFast); // Capture overrides Review
    assert(rfsched::classify_mode({true,  true,  false, false, 1, true})  == rfsched::SchedMode::BalancedFast); // Capture overrides Wi-Fi tab
    assert(rfsched::classify_mode({true,  true,  false, false, 2, true})  == rfsched::SchedMode::BalancedFast); // Capture overrides BLE tab
    assert(rfsched::classify_mode({false, true,  false, false, 0, true})  == rfsched::SchedMode::BalancedFast); // RF -> Traces
    assert(rfsched::classify_mode({false, true,  false, false, 1, true})  == rfsched::SchedMode::WifiFocus);    // RF -> Wi-Fi
    assert(rfsched::classify_mode({false, true,  false, false, 2, true})  == rfsched::SchedMode::BleFocus);     // RF -> BLE
    assert(rfsched::classify_mode({false, true,  false, false, 2, false}) == rfsched::SchedMode::BalancedFast); // BLE unavail -> Balanced
    assert(rfsched::classify_mode({false, false, true,  false, 0, true})  == rfsched::SchedMode::BalancedFast); // Home / PKE / Trace live
    assert(rfsched::classify_mode({false, false, true,  true,  0, true})  == rfsched::SchedMode::Background);   // Review panel
    assert(rfsched::classify_mode({false, false, false, false, 0, true})  == rfsched::SchedMode::Background);   // EVP / Cam / Seismo / Grove

    // 2. BalancedFast (Traces/Home/Capture): every cycle runs BOTH Wi-Fi + BLE with short gap.
    for (int i = 0; i < 4; ++i) {
        auto cp = sched.advance_cycle(rfsched::SchedMode::BalancedFast, true, true);
        assert(cp.run_wifi && cp.run_ble && !cp.ble_first);
        assert(cp.wait_ms == rfsched::kGapBalancedDualMs);
    }

    // 3. WifiFocus (Wi-Fi tab): Wi-Fi every cycle, BLE every 3rd cycle (idx 2, 5).
    for (int i = 0; i < 6; ++i) {
        auto cp = sched.advance_cycle(rfsched::SchedMode::WifiFocus, true, true);
        assert(cp.run_wifi);
        assert(!cp.ble_first);
        assert(cp.run_ble == ((i % 3) == 2));
    }

    // 4. BleFocus (BLE tab): BLE every cycle (first), Wi-Fi every 3rd cycle (idx 2, 5).
    for (int i = 0; i < 6; ++i) {
        auto cp = sched.advance_cycle(rfsched::SchedMode::BleFocus, true, true);
        assert(cp.run_ble);
        assert(cp.ble_first);
        assert(cp.run_wifi == ((i % 3) == 2));
    }

    // 5. Background (Review / other tools): gentle 8 s cadence, Wi-Fi every cycle, BLE every 3rd.
    assert(sched.next_wait_ms(rfsched::SchedMode::Background, true) == 8000u);
    for (int i = 0; i < 6; ++i) {
        auto cp = sched.advance_cycle(rfsched::SchedMode::Background, true, true);
        assert(cp.run_wifi);
        assert(cp.run_ble == ((i % 3) == 2));
        assert(cp.wait_ms == 8000u);
    }

    // 6. Mode switch resets cycle counter so tapping BLE tab immediately prioritizes BLE.
    auto c0 = sched.advance_cycle(rfsched::SchedMode::BleFocus, true, true);
    assert(c0.run_ble && !c0.run_wifi && c0.ble_first);
    auto c1 = sched.advance_cycle(rfsched::SchedMode::WifiFocus, true, true);
    assert(c1.run_wifi && !c1.run_ble);

    // 7. When BLE is unavailable (already probed), never schedules BLE.
    auto nb = sched.advance_cycle(rfsched::SchedMode::BalancedFast, false, true);
    assert(nb.run_wifi && !nb.run_ble);
    assert(nb.wait_ms == rfsched::kGapBalancedWifiOnly);
}

int main() {
    checkWifiOccupiedMaskAndPlanning();
    checkWifiRollingCacheMergeAndExpiry();
    checkBleRollingCacheMetadataAndCadence();
    checkTabAwareScheduling();
    puts("RF scheduler: targeted Wi-Fi, rolling Wi-Fi/BLE caches, passive/active BLE, and tab scheduling passed");
}
