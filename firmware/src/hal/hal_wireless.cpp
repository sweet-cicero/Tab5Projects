/**
 * @file hal_wireless.cpp
 * @brief M5Stack Tab5 ESP32-C6 Wireless Co-Processor HAL (2.4 GHz Wi-Fi 6 & BLE 5 Radar + MMCX Antenna Switch)
 *
 * Uses ESP-Hosted over 4-bit SDIO (CLK=12, CMD=13, D0..3=11..8, RST=15) in an isolated
 * FreeRTOS background worker task so radio scanning never blocks the 60 FPS UI loop and
 * falls back safely if C6 SDIO or BLE VHCI firmware is unavailable.
 *
 * RF Scheduling & Caching (logic in rf_scheduler.h):
 *  - Targeted-channel 2.4 GHz Wi-Fi (1..4 occupied channels scanned sequentially at 30..65 ms/ch)
 *    with a rolling 48-AP cache (11 s staleness expiry) and periodic 10 s full-band discovery.
 *  - Rolling 64-device BLE cache (9.5 s staleness expiry) combining fast ~450 ms passive NimBLE
 *    bursts (zero SCAN_REQ TX, preserving previously captured names/brands) with periodic ~13 s
 *    1 s active name-discovery sweeps.
 *  - Tab-aware adaptive dual-radio scheduling across Traces / Wi-Fi / BLE / Capture / Review.
 */

#include "hal_internal.h"
#include "rf_scheduler.h"
#include "tab5_capture.h"
#include "tab5_usb_transfer.h"
#include "ui_common.h"
#include "ui_trace.h"
#include <Arduino.h>
#include <WiFi.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <esp32-hal-hosted.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>

static tab5_wireless_state_t s_wireless_public;
static tab5_wireless_state_t s_wireless_work;
static uint64_t              s_public_wifi_bssid[TAB5_MAX_WIFI_NETWORKS];
static uint64_t              s_work_wifi_bssid[TAB5_MAX_WIFI_NETWORKS];
static SemaphoreHandle_t     s_wireless_mutex = nullptr;

/* Worker-owned rolling caches & adaptive RF scheduler (Core 0 only after init) */
static rfsched::WifiCache    s_wifi_cache;
static rfsched::BleCache     s_ble_cache;
static rfsched::RfScheduler  s_rf_sched;

static volatile bool s_req_wifi_scan        = false;
static volatile bool s_req_wifi_force_full  = false;
static volatile bool s_req_ble_scan         = false;
static volatile bool s_req_ble_force_active = false;
static volatile bool s_req_cache_clear      = false;
static volatile bool s_req_ant_apply        = false;
static volatile bool s_target_ext_ant       = false;

static bool s_wifi_ready = false;
static bool s_ble_ready  = false;
static bool s_ble_tried  = false;
static SemaphoreHandle_t s_ble_init_done = nullptr;
static volatile bool     s_ble_init_ok   = false;

static void ble_init_probe_task(void* arg) {
    (void)arg;
    bool ok = false;
    if (BLEDevice::init("")) {
        BLEScan* pScan = BLEDevice::getScan();
        if (pScan) {
            pScan->setActiveScan(true);
            pScan->setInterval(rfsched::kBleScanIntervalMs);
            pScan->setWindow(rfsched::kBleScanWindowMs);
            ok = true;
        }
    }
    s_ble_init_ok = ok;
    if (s_ble_init_done) xSemaphoreGive(s_ble_init_done);
    vTaskDelete(nullptr);
}

static uint64_t hash_ssid_channel(const char* ssid, uint8_t channel) {
    uint64_t h = 1469598103934665603ULL;
    if (ssid) {
        while (*ssid) {
            h ^= (uint8_t)*ssid++;
            h *= 1099511628211ULL;
        }
    }
    h ^= (uint64_t)channel;
    h *= 1099511628211ULL;
    return h ? h : 1ULL;
}

static uint64_t pack_mac_bytes(const uint8_t mac[6]) {
    if (!mac) return 0ULL;
    uint64_t v = 0;
    for (int i = 0; i < 6; ++i) {
        v = (v << 8) | (uint64_t)mac[i];
    }
    return v;
}

static uint64_t parse_mac_string(const char* mac_str) {
    if (!mac_str) return 0ULL;
    uint64_t v = 0;
    int nibbles = 0;
    for (const char* p = mac_str; *p; ++p) {
        char c = *p;
        if (c == ':' || c == '-') continue;
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else return 0ULL;
        v = (v << 4) | (uint64_t)d;
        ++nibbles;
    }
    return (nibbles == 12 && v != 0ULL) ? v : 0ULL;
}

static const char* auth_mode_label(wifi_auth_mode_t mode) {
    switch (mode) {
        case WIFI_AUTH_OPEN:            return "OPEN";
        case WIFI_AUTH_WEP:             return "WEP";
        case WIFI_AUTH_WPA_PSK:         return "WPA";
        case WIFI_AUTH_WPA2_PSK:        return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
        case WIFI_AUTH_WPA3_PSK:        return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
        case WIFI_AUTH_WAPI_PSK:        return "WAPI";
        default:                        return "WPA2";
    }
}

static void publish_wireless_state(void) {
    if (s_wireless_mutex && xSemaphoreTake(s_wireless_mutex, portMAX_DELAY) == pdTRUE) {
        memcpy(&s_wireless_public, &s_wireless_work, sizeof(tab5_wireless_state_t));
        memcpy(s_public_wifi_bssid, s_work_wifi_bssid, sizeof(s_public_wifi_bssid));
        xSemaphoreGive(s_wireless_mutex);
    }
}

uint64_t hal_wireless_wifi_bssid_key(uint8_t index, const char* ssid, uint8_t channel) {
    uint64_t key = 0;
    if (index < TAB5_MAX_WIFI_NETWORKS && s_wireless_mutex &&
        xSemaphoreTake(s_wireless_mutex, portMAX_DELAY) == pdTRUE) {
        if (index < s_wireless_public.wifi_count) {
            key = s_public_wifi_bssid[index];
        }
        xSemaphoreGive(s_wireless_mutex);
    }
    return key ? key : hash_ssid_channel(ssid, channel);
}

static void populate_fallback_wifi(void) {
    struct DemoAp { const char* ssid; int8_t rssi; uint8_t ch; const char* auth; bool enc; };
    static const DemoAp kDemoAps[] = {
        {"Tab5-Explorer-Lab (Sim)", -42,  6, "WPA3",   true},
        {"SpaceStation-WiFi6",      -55,  1, "WPA2/3", true},
        {"RobotWorkshop-Guest",     -64, 11, "OPEN",   false},
        {"AI-Coding-Club-2.4G",     -71,  6, "WPA2",   true},
        {"MarsRover-Telemetry",     -80,  3, "WPA2",   true},
    };
    uint8_t n = (uint8_t)(sizeof(kDemoAps) / sizeof(kDemoAps[0]));
    s_wireless_work.wifi_count = n;
    for (uint8_t i = 0; i < n; ++i) {
        tab5_wifi_ap_t* dst = &s_wireless_work.wifi_list[i];
        memset(dst, 0, sizeof(*dst));
        strncpy(dst->ssid, kDemoAps[i].ssid, sizeof(dst->ssid) - 1);
        dst->rssi      = (int8_t)(kDemoAps[i].rssi + ((int)(millis() / 313 + i * 3) % 5) - 2);
        dst->channel   = kDemoAps[i].ch;
        dst->encrypted = kDemoAps[i].enc;
        dst->auth_mode = kDemoAps[i].enc ? (uint8_t)WIFI_AUTH_WPA2_PSK : (uint8_t)WIFI_AUTH_OPEN;
        strncpy(dst->auth_name, kDemoAps[i].auth, sizeof(dst->auth_name) - 1);
        s_work_wifi_bssid[i] = hash_ssid_channel(dst->ssid, dst->channel);
        dst->bssid_key = s_work_wifi_bssid[i];
    }
    s_wireless_work.wifi_seen = n;
}

static void populate_fallback_ble(void) {
    struct DemoBle { const char* name; const char* mac; int8_t rssi; };
    static const DemoBle kDemoBle[] = {
        {"M5-AtomS3-Bot (Sim)",  "E8:F6:0A:11:22:01", -48},
        {"Tab5-Rover-Beacon",    "C4:DE:E2:45:88:10", -59},
        {"SmartWatch-Explorer",  "A0:76:4E:92:1B:3C", -68},
        {"EnvSensor-BME688",     "58:BF:25:04:7A:D9", -77},
    };
    uint8_t n = (uint8_t)(sizeof(kDemoBle) / sizeof(kDemoBle[0]));
    s_wireless_work.ble_count = n;
    for (uint8_t i = 0; i < n; ++i) {
        tab5_ble_dev_t* dst = &s_wireless_work.ble_list[i];
        memset(dst, 0, sizeof(*dst));
        strncpy(dst->name, kDemoBle[i].name, sizeof(dst->name) - 1);
        strncpy(dst->mac, kDemoBle[i].mac, sizeof(dst->mac) - 1);
        dst->rssi           = (int8_t)(kDemoBle[i].rssi + ((int)(millis() / 271 + i * 5) % 5) - 2);
        dst->est_distance_m = rfsched::estimate_ble_distance_m(dst->rssi);
        dst->has_name       = true;
        dst->company_id     = 0xFFFFu;
    }
    s_wireless_work.ble_seen = n;
}

static bool wifi_entry_fresh(uint64_t bssid_key, uint32_t scan_start_ms) {
    if (!bssid_key) return false;
    for (uint8_t i = 0; i < rfsched::kWifiCacheCap; ++i) {
        const auto& e = s_wifi_cache.entries[i];
        if (e.used && e.bssid_key == bssid_key) {
            return (int32_t)(e.last_seen_ms - scan_start_ms) >= 0;
        }
    }
    return false;
}

static bool ble_entry_fresh(uint64_t mac_key, uint32_t scan_start_ms) {
    if (!mac_key) return false;
    for (uint8_t i = 0; i < rfsched::kBleCacheCap; ++i) {
        const auto& e = s_ble_cache.entries[i];
        if (e.used && e.mac_key == mac_key) {
            return (int32_t)(e.last_seen_ms - scan_start_ms) >= 0;
        }
    }
    return false;
}

static uint16_t ingest_wifi_scan_results(int16_t found, uint32_t now_ms) {
    uint16_t valid_raw = 0;
    for (int16_t i = 0; i < found; ++i) {
        const int32_t raw_rssi = WiFi.RSSI(i);
        if (!rfsched::valid_rssi(raw_rssi)) continue;
        String ssid_str = WiFi.SSID(i);
        const char* ssid_c = ssid_str.length() ? ssid_str.c_str() : "<Hidden Network>";
        const uint8_t ch = (uint8_t)WiFi.channel(i);
        const wifi_auth_mode_t auth = WiFi.encryptionType(i);
        const uint8_t* bssid = WiFi.BSSID(i);
        uint64_t bkey = pack_mac_bytes(bssid);
        if (!bkey) bkey = hash_ssid_channel(ssid_c, ch);
        s_wifi_cache.upsert(bkey, ssid_c, raw_rssi, ch, (uint8_t)auth,
                            auth != WIFI_AUTH_OPEN, auth_mode_label(auth), now_ms);
        valid_raw++;
    }
    WiFi.scanDelete();
    return valid_raw;
}

static void run_wifi_scan_job(bool force_full) {
    s_wireless_work.wifi_scanning = true;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             "ESP32-C6 scanning 2.4 GHz Wi-Fi 6...");
    publish_wireless_state();

    if (!s_wifi_ready) {
        s_wifi_ready = WiFi.mode(WIFI_STA);
        if (s_wifi_ready) {
            WiFi.disconnect(false, false);
            /* Arduino-ESP32 defaults _scanActiveMinTime to 100 ms; keep min <= max (65 ms). */
            WiFi.setScanActiveMinTime(rfsched::kWifiActiveMinMs);
            WiFi.setScanTimeout(10000);
            vTaskDelay(pdMS_TO_TICKS(60));
        }
    }

    s_wireless_work.c6_link_ready = hostedIsInitialized();
    const uint32_t t0 = millis();
    const rfsched::WifiSweepPlan plan = s_rf_sched.plan_wifi_sweep(s_wifi_cache, t0, force_full);
    bool live_ok = false;
    uint16_t raw_valid = 0;

    if (s_wifi_ready && s_wireless_work.c6_link_ready) {
        if (plan.full_band) {
            int16_t found = WiFi.scanNetworks(false, true, false, rfsched::kWifiActiveMaxMs, 0);
            if (found >= 0) {
                const uint32_t now_ch = millis();
                raw_valid += ingest_wifi_scan_results(found, now_ch);
                s_rf_sched.note_wifi_full_done(now_ch);
                live_ok = true;
            } else {
                WiFi.scanDelete();
            }
        } else {
            /* Scan ONLY occupied channels sequentially and publish ONCE after the full set. */
            for (uint8_t ci = 0; ci < plan.channel_count; ++ci) {
                const uint8_t ch = plan.channels[ci];
                int16_t found = WiFi.scanNetworks(false, true, false, rfsched::kWifiActiveMaxMs, ch);
                if (found >= 0) {
                    raw_valid += ingest_wifi_scan_results(found, millis());
                    live_ok = true;
                } else {
                    WiFi.scanDelete();
                }
            }
        }

        if (live_ok) {
            const uint32_t now_exp = millis();
            uint16_t active_total = 0;
            const uint8_t count = s_wifi_cache.export_snapshot(
                now_exp, s_wireless_work.wifi_list, s_work_wifi_bssid,
                TAB5_MAX_WIFI_NETWORKS, &active_total);
            s_wireless_work.wifi_count = count;
            s_wireless_work.wifi_seen  = active_total;
            s_wireless_work.using_fallback_demo = false;
        } else {
            populate_fallback_wifi();
            s_wireless_work.using_fallback_demo = true;
        }
    } else {
        populate_fallback_wifi();
        s_wireless_work.using_fallback_demo = true;
    }

    const uint32_t now_done = millis();
    s_wireless_work.wifi_scanning = false;
    const uint8_t n = s_wireless_work.wifi_count;
    capture::RadioSample samples[TAB5_MAX_WIFI_NETWORKS];
    for (uint8_t i = 0; i < n; ++i) {
        const bool fresh = live_ok && wifi_entry_fresh(s_work_wifi_bssid[i], t0);
        samples[i] = {s_work_wifi_bssid[i], s_wireless_work.wifi_list[i].rssi, fresh};
    }
    capture::radioSamples(false, !s_wireless_work.using_fallback_demo, n, samples, n);
    s_wireless_work.ble_available = s_ble_ready;
    s_wireless_work.last_scan_ms  = now_done;
    s_wireless_work.scan_generation++;
    s_wireless_work.wifi_generation++;
    if (s_wireless_work.c6_link_ready) {
        if (s_ble_ready) {
            snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
                     "ESP32-C6 Live: %u Wi-Fi APs | %u BLE",
                     (unsigned)s_wireless_work.wifi_count, (unsigned)s_wireless_work.ble_count);
        } else {
            snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
                     "ESP32-C6 Live: %u Wi-Fi APs", (unsigned)s_wireless_work.wifi_count);
        }
    } else {
        snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
                 "ESP32-C6 Demo Fallback (%u Wi-Fi)", (unsigned)s_wireless_work.wifi_count);
    }
    publish_wireless_state();

    if (live_ok) {
        const uint16_t occ_mask = s_wifi_cache.occupied_channel_mask(now_done);
        const uint8_t occ_cnt   = rfsched::popcount16(occ_mask);
        char mode_str[20];
        if (plan.full_band) {
            snprintf(mode_str, sizeof(mode_str), "FULL");
        } else {
            snprintf(mode_str, sizeof(mode_str), "TARGET(%uch)", (unsigned)plan.channel_count);
        }
        if (!tab5_usb_diag_muted()) {
            tab5_usb_tx_lock();
            if (!tab5_usb_diag_muted()) {
                Serial.printf("[TAB5-WIFI] gen=%u mode=%s dur=%ums raw=%u active=%u kept=%u occ=%u(0x%04X) top=%s(ch%u,%d dBm)\n",
                              (unsigned)s_wireless_work.wifi_generation, mode_str,
                              (unsigned)(now_done - t0), (unsigned)raw_valid,
                              (unsigned)s_wireless_work.wifi_seen, (unsigned)n,
                              (unsigned)occ_cnt, (unsigned)occ_mask,
                              n ? s_wireless_work.wifi_list[0].ssid : "-",
                              n ? (unsigned)s_wireless_work.wifi_list[0].channel : 0u,
                              n ? (int)s_wireless_work.wifi_list[0].rssi : 0);
            }
            tab5_usb_tx_unlock();
        }
    }
}

static void run_ble_scan_job(bool force_active) {
    if (s_ble_tried && !s_ble_ready && hostedIsInitialized()) {
        s_wireless_work.c6_link_ready = true;
        s_wireless_work.ble_available = false;
        s_wireless_work.ble_scanning  = false;
        s_wireless_work.ble_count     = 0;
        capture::radioSamples(true, false, 0, nullptr, 0);
        publish_wireless_state();
        return;
    }

    s_wireless_work.ble_scanning = true;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             "ESP32-C6 scanning BLE 5 beacons...");
    publish_wireless_state();

    if (!s_ble_tried && hostedIsInitialized()) {
        s_ble_tried = true;
        uint32_t maj = 0, min = 0, pat = 0;
        hostedGetSlaveVersion(&maj, &min, &pat);
        if (!tab5_usb_diag_muted()) {
            tab5_usb_tx_lock();
            if (!tab5_usb_diag_muted()) {
                Serial.printf("[TAB5-WIFI] ESP-Hosted C6 Slave FW v%u.%u.%u\n",
                              (unsigned)maj, (unsigned)min, (unsigned)pat);
            }
            tab5_usb_tx_unlock();
        }
        /* Allow v1.x+ (e.g. Tab5 C6 v1.4.1 where slave VHCI starts at boot) and v2.6+ */
        if ((maj > 0 || min > 0) && hostedInitBLE()) {
            if (!s_ble_init_done) s_ble_init_done = xSemaphoreCreateBinary();
            s_ble_init_ok = false;
            TaskHandle_t probe = nullptr;
            if (s_ble_init_done &&
                xTaskCreatePinnedToCore(ble_init_probe_task, "ble_probe", 6144, nullptr, 1, &probe, 0) == pdPASS) {
                if (xSemaphoreTake(s_ble_init_done, pdMS_TO_TICKS(2500)) == pdTRUE) {
                    s_ble_ready = s_ble_init_ok;
                    if (!tab5_usb_diag_muted()) {
                        tab5_usb_tx_lock();
                        if (!tab5_usb_diag_muted()) {
                            Serial.printf("[TAB5-WIFI] ESP-Hosted C6 BLE VHCI initialized (ready=%d)\n", (int)s_ble_ready);
                        }
                        tab5_usb_tx_unlock();
                    }
                } else {
                    if (probe) vTaskSuspend(probe);
                    s_ble_ready = false;
                    if (!tab5_usb_diag_muted()) {
                        tab5_usb_tx_lock();
                        if (!tab5_usb_diag_muted()) {
                            Serial.printf("[TAB5-WIFI] ESP-Hosted C6 Slave FW v%u.%u.%u lacks BLE VHCI; BLE disabled\n",
                                          (unsigned)maj, (unsigned)min, (unsigned)pat);
                        }
                        tab5_usb_tx_unlock();
                    }
                }
            }
        }
    }

    s_wireless_work.c6_link_ready = hostedIsInitialized();
    s_wireless_work.ble_available = s_ble_ready;

    const uint32_t t0 = millis();
    const bool active = s_rf_sched.ble_should_use_active(t0, force_active);
    uint16_t burst_valid = 0;
    bool valid = false;

    if (s_ble_ready) {
        BLEScan* pScan = BLEDevice::getScan();
        if (pScan) {
            if (pScan->isScanning()) {
                pScan->stop();
                vTaskDelay(pdMS_TO_TICKS(15));
            }
            pScan->setActiveScan(active);
            pScan->setInterval(rfsched::kBleScanIntervalMs);
            pScan->setWindow(rfsched::kBleScanWindowMs);

            const uint32_t burst_ms = active ? rfsched::kBleActiveBurstMs : rfsched::kBlePassiveBurstMs;
            /* Async start with a 2 s safety ceiling + bounded delay + stop() supports sub-second
             * passive bursts cleanly on NimBLE over ESP-Hosted VHCI with zero deadlock risk. */
            if (pScan->start(2u, nullptr, false)) {
                vTaskDelay(pdMS_TO_TICKS(burst_ms));
                if (!pScan->stop()) {
                    vTaskDelay(pdMS_TO_TICKS(20));
                    pScan->stop();
                }
                vTaskDelay(pdMS_TO_TICKS(15)); /* Let any in-flight NimBLE GAP callback finish */

                if (!pScan->isScanning()) {
                    BLEScanResults* res = pScan->getResults();
                    if (res) {
                        valid = true;
                        const uint32_t now_ingest = millis();
                        const int total = res->getCount();
                        for (int i = 0; i < total; ++i) {
                            BLEAdvertisedDevice dev = res->getDevice(i);
                            const int raw_rssi = dev.getRSSI();
                            if (!rfsched::valid_rssi(raw_rssi)) continue;

                            String addr = dev.getAddress().toString();
                            addr.toUpperCase();
                            String nm = dev.getName();
                            nm.trim();

                            uint64_t mkey = parse_mac_string(addr.c_str());
                            if (!mkey) mkey = hash_ssid_channel(nm.c_str(), (uint8_t)i);

                            uint16_t company_id = 0xFFFFu;
                            const char* vendor = "";
                            if (dev.haveManufacturerData()) {
                                String mfg = dev.getManufacturerData();
                                company_id = tab5_ble_company_id((const uint8_t*)mfg.c_str(), mfg.length());
                                vendor = tab5_ble_company_name(company_id);
                            }

                            if (s_ble_cache.upsert(mkey, addr.c_str(), nm.c_str(),
                                                   company_id, vendor, raw_rssi, now_ingest)) {
                                burst_valid++;
                            }
                        }
                        pScan->clearResults();

                        if (active) {
                            s_rf_sched.note_ble_active_done(now_ingest);
                        }
                        uint16_t active_total = 0;
                        const uint8_t count = s_ble_cache.export_snapshot(
                            now_ingest, s_wireless_work.ble_list,
                            TAB5_MAX_BLE_DEVICES, &active_total);
                        s_wireless_work.ble_count = count;
                        s_wireless_work.ble_seen  = active_total;
                    } else {
                        pScan->clearResults();
                    }
                }
            }
        }
    } else if (s_wireless_work.c6_link_ready) {
        s_wireless_work.ble_count = 0;
        s_wireless_work.ble_seen  = 0;
        memset(s_wireless_work.ble_list, 0, sizeof(s_wireless_work.ble_list));
    } else {
        vTaskDelay(pdMS_TO_TICKS(150));
        populate_fallback_ble();
    }

    const uint32_t now_done = millis();
    s_wireless_work.ble_scanning = false;
    const uint8_t n = s_wireless_work.ble_count;
    capture::RadioSample samples[TAB5_MAX_BLE_DEVICES];
    uint8_t scount = 0;
    for (uint8_t i = 0; i < n; ++i) {
        uint64_t id = parse_mac_string(s_wireless_work.ble_list[i].mac);
        if (!id) id = hash_ssid_channel(s_wireless_work.ble_list[i].name, i);
        const bool fresh = valid && ble_entry_fresh(id, t0);
        samples[scount++] = {id, s_wireless_work.ble_list[i].rssi, fresh};
    }
    capture::radioSamples(true, valid, n, samples, scount);
    s_wireless_work.last_scan_ms = now_done;
    s_wireless_work.scan_generation++;
    if (valid) {
        s_wireless_work.ble_generation++;
        unsigned named = 0, branded = 0;
        for (uint8_t i = 0; i < n; ++i) {
            if (s_wireless_work.ble_list[i].has_name) named++;
            if (s_wireless_work.ble_list[i].vendor[0]) branded++;
        }
        if (!tab5_usb_diag_muted()) {
            tab5_usb_tx_lock();
            if (!tab5_usb_diag_muted()) {
                Serial.printf("[TAB5-BLE] gen=%u mode=%s dur=%ums burst=%u active=%u kept=%u named=%u brands=%u top=%s(%s,%d dBm)\n",
                              (unsigned)s_wireless_work.ble_generation,
                              active ? "ACTIVE" : "PASSIVE",
                              (unsigned)(now_done - t0),
                              (unsigned)burst_valid,
                              (unsigned)s_wireless_work.ble_seen,
                              (unsigned)n, named, branded,
                              n ? s_wireless_work.ble_list[0].name : "-",
                              (n && s_wireless_work.ble_list[0].vendor[0]) ? s_wireless_work.ble_list[0].vendor : "?",
                              n ? (int)s_wireless_work.ble_list[0].rssi : 0);
            }
            tab5_usb_tx_unlock();
        }
    }
    if (s_wireless_work.c6_link_ready) {
        if (s_ble_ready) {
            snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
                     "ESP32-C6 Live: %u Wi-Fi | %u BLE",
                     (unsigned)s_wireless_work.wifi_count, (unsigned)s_wireless_work.ble_count);
        } else {
            snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
                     "ESP32-C6 Live: %u Wi-Fi APs", (unsigned)s_wireless_work.wifi_count);
        }
    } else {
        snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
                 "ESP32-C6 Demo Mode (%u Wi-Fi)", (unsigned)s_wireless_work.wifi_count);
    }
    publish_wireless_state();
}

static void wireless_worker_task(void* arg) {
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(400));
    uint32_t last_auto_refresh_ms = millis();

    while (true) {
        if (s_req_cache_clear) {
            s_req_cache_clear = false;
            /* Allow Core 1 to toggle PI4IOE1 P0 antenna switch before clearing/rescanning */
            for (int w = 0; w < 6 && s_req_ant_apply; ++w) {
                vTaskDelay(pdMS_TO_TICKS(15));
            }
            s_wifi_cache.clear();
            s_ble_cache.clear();
            s_rf_sched.reset();
        }

        bool ran_manual = false;
        if (s_req_wifi_scan) {
            const bool force_full = s_req_wifi_force_full;
            s_req_wifi_scan       = false;
            s_req_wifi_force_full = false;
            run_wifi_scan_job(force_full);
            ran_manual = true;
        }

        if (s_req_ble_scan) {
            if (ran_manual) vTaskDelay(pdMS_TO_TICKS(rfsched::kDualRadioCoexGapMs));
            const bool force_active = s_req_ble_force_active;
            s_req_ble_scan          = false;
            s_req_ble_force_active  = false;
            run_ble_scan_job(force_active);
            ran_manual = true;
        }

        if (ran_manual) {
            last_auto_refresh_ms = millis();
        }

        /* Tab-aware adaptive dual-radio scheduling:
         *  - Capture / Traces / Home / PKE : fast interleaved targeted Wi-Fi + passive BLE (~1.0-1.5 s)
         *  - Wi-Fi tab                     : Wi-Fi priority (~0.6-1.0 s), BLE every 3rd cycle (~2.5-3 s)
         *  - BLE tab                       : BLE priority (~0.8-1.2 s), Wi-Fi every 3rd cycle (~2.5-3 s)
         *  - Review / other tools          : gentle 8 s cadence so MicroSD playback stays uncontended */
        const Tab5ScreenId scr = ui_get_active_screen();
        const bool in_review   = (scr == TAB5_SCREEN_TRACE && ui_trace_panel() == TracePanel::Review);
        rfsched::SchedContext ctx;
        ctx.capture_active = capture::needsFastRadio();
        ctx.is_rf_screen   = (scr == TAB5_SCREEN_RF);
        ctx.is_fast_screen = (!in_review && (scr == TAB5_SCREEN_HOME || scr == TAB5_SCREEN_TRACE));
        ctx.in_review      = in_review;
        ctx.wireless_tab   = ui_wireless_active_tab();
        ctx.ble_available  = s_ble_ready;

        const rfsched::SchedMode mode = rfsched::classify_mode(ctx);
        const bool ble_wanted         = (!s_ble_tried) || s_ble_ready;
        const uint32_t wait_ms        = s_rf_sched.next_wait_ms(mode, ble_wanted);

        const uint32_t now = millis();
        if ((uint32_t)(now - last_auto_refresh_ms) >= wait_ms) {
            const rfsched::CyclePlan cp = s_rf_sched.advance_cycle(mode, s_ble_ready, s_ble_tried);
            if (cp.ble_first) {
                if (cp.run_ble) run_ble_scan_job(false);
                if (cp.run_ble && cp.run_wifi) vTaskDelay(pdMS_TO_TICKS(rfsched::kDualRadioCoexGapMs));
                if (cp.run_wifi) run_wifi_scan_job(false);
            } else {
                if (cp.run_wifi) run_wifi_scan_job(false);
                if (cp.run_wifi && cp.run_ble) vTaskDelay(pdMS_TO_TICKS(rfsched::kDualRadioCoexGapMs));
                if (cp.run_ble) run_ble_scan_job(false);
            }
            last_auto_refresh_ms = millis();
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void hal_wireless_update(void) {
    /* Apply PI4IOE1 P0 antenna switch under hal_i2c_lock() */
    if (s_req_ant_apply) {
        s_req_ant_apply = false;
        bool ext = s_target_ext_ant;
        M5.getIOExpander(0).digitalWrite(0, ext);
        if (s_wireless_mutex && xSemaphoreTake(s_wireless_mutex, portMAX_DELAY) == pdTRUE) {
            s_wireless_work.external_antenna   = ext;
            s_wireless_public.external_antenna = ext;
            xSemaphoreGive(s_wireless_mutex);
        }
    }
}

void hal_wireless_init(void) {
    memset(&s_wireless_public, 0, sizeof(s_wireless_public));
    memset(&s_wireless_work, 0, sizeof(s_wireless_work));
    memset(s_public_wifi_bssid, 0, sizeof(s_public_wifi_bssid));
    memset(s_work_wifi_bssid, 0, sizeof(s_work_wifi_bssid));
    s_wifi_cache.clear();
    s_ble_cache.clear();
    s_rf_sched.reset();

    s_wireless_mutex = xSemaphoreCreateMutex();

    /* Ensure ESP32-C6 power rail (PI4IOE2 P0 = WLAN_PWR_EN) is enabled & internal antenna selected */
    hal_i2c_lock();
    M5.getIOExpander(1).digitalWrite(0, true);
    M5.getIOExpander(0).digitalWrite(0, false);
    hal_i2c_unlock();

    s_wireless_work.c6_power_on      = true;
    s_wireless_work.ble_available    = false;
    s_wireless_work.external_antenna = false;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             "Booting ESP32-C6 SDIO co-processor...");
    populate_fallback_wifi();
    s_wireless_work.ble_count = 0;
    s_wireless_work.using_fallback_demo = true;
    publish_wireless_state();

    /* Queue an initial full-band Wi-Fi discovery + active BLE name sweep in the background */
    s_req_wifi_scan        = true;
    s_req_wifi_force_full  = true;
    s_req_ble_scan         = true;
    s_req_ble_force_active = true;

    xTaskCreatePinnedToCore(wireless_worker_task, "tab5_wireless", 8192, nullptr, 1, nullptr, 0);
    Serial.println("[TAB5-WIFI] ESP32-C6 SDIO Wireless Radar worker started on Core 0");
}

extern "C" bool tab5_wireless_copy_state(tab5_wireless_state_t* out) {
    if (!out) return false;
    bool ok = false;
    if (s_wireless_mutex && xSemaphoreTake(s_wireless_mutex, portMAX_DELAY) == pdTRUE) {
        memcpy(out, &s_wireless_public, sizeof(*out));
        xSemaphoreGive(s_wireless_mutex);
        ok = true;
    } else {
        memcpy(out, &s_wireless_public, sizeof(*out));
    }
    /* Per-row signed delta dB + NEW badges against the truly-locked Wi-Fi/BLE baselines */
    tab5_ghost_annotate_wireless(out);
    return ok;
}

extern "C" const tab5_wireless_state_t* tab5_wireless_get_state(void) {
    static tab5_wireless_state_t s_snapshot[2];
    const int core = xPortGetCoreID() & 1;
    tab5_wireless_copy_state(&s_snapshot[core]);
    return &s_snapshot[core];
}

extern "C" void tab5_wireless_trigger_wifi_scan(void) {
    s_req_wifi_force_full = true;
    s_req_wifi_scan       = true;
}

extern "C" void tab5_wireless_trigger_ble_scan(void) {
    if (!s_ble_tried || s_ble_ready) {
        s_req_ble_force_active = true;
        s_req_ble_scan         = true;
    }
}

extern "C" void tab5_wireless_trigger_full_scan(void) {
    s_req_wifi_force_full = true;
    s_req_wifi_scan       = true;
    if (!s_ble_tried || s_ble_ready) {
        s_req_ble_force_active = true;
        s_req_ble_scan         = true;
    }
}

extern "C" void tab5_wireless_set_external_antenna(bool use_external_mmcx) {
    s_target_ext_ant  = use_external_mmcx;
    s_req_ant_apply   = true;
    s_req_cache_clear = true;
}
