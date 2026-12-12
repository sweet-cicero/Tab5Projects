/**
 * @file hal_wireless.cpp
 * @brief M5Stack Tab5 ESP32-C6 Wireless Co-Processor HAL (2.4 GHz Wi-Fi 6 & BLE 5 Radar + MMCX Antenna Switch)
 *
 * Uses ESP-Hosted over 4-bit SDIO (CLK=12, CMD=13, D0..3=11..8, RST=15) in an isolated
 * FreeRTOS background worker task so radio scanning never blocks the 60 FPS UI loop and
 * falls back safely if C6 SDIO or BLE VHCI firmware is unavailable.
 */

#include "hal_internal.h"
#include "tab5_capture.h"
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
static SemaphoreHandle_t     s_wireless_mutex = nullptr;

static volatile bool s_req_wifi_scan = false;
static volatile bool s_req_ble_scan  = false;
static volatile bool s_req_ant_apply = false;
static volatile bool s_target_ext_ant = false;

static bool s_wifi_ready = false;
static bool s_ble_ready  = false;
static bool s_ble_tried  = false;

static float estimate_ble_distance_m(int8_t rssi) {
    /* Log-distance path-loss model assuming -59 dBm @ 1m, n = 2.1 */
    float exp_val = (-59.0f - (float)rssi) / (10.0f * 2.1f);
    float dist = powf(10.0f, exp_val);
    if (dist < 0.2f) dist = 0.2f;
    if (dist > 35.0f) dist = 35.0f;
    return dist;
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
    if (s_wireless_mutex && xSemaphoreTake(s_wireless_mutex, pdMS_TO_TICKS(25)) == pdTRUE) {
        memcpy(&s_wireless_public, &s_wireless_work, sizeof(tab5_wireless_state_t));
        xSemaphoreGive(s_wireless_mutex);
    }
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
    }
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
        dst->est_distance_m = estimate_ble_distance_m(dst->rssi);
        dst->has_name       = true;
    }
}

static void run_wifi_scan_job(void) {
    s_wireless_work.wifi_scanning = true;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             "ESP32-C6 scanning 2.4 GHz Wi-Fi 6...");
    publish_wireless_state();

    if (!s_wifi_ready) {
        s_wifi_ready = WiFi.mode(WIFI_STA);
        if (s_wifi_ready) {
            WiFi.disconnect(false, false);
            vTaskDelay(pdMS_TO_TICKS(60));
        }
    }

    s_wireless_work.c6_link_ready = hostedIsInitialized();

    if (s_wifi_ready && s_wireless_work.c6_link_ready) {
        int16_t found = WiFi.scanNetworks(false /* async=false in worker */, true /* show_hidden */, false, 160);
        if (found >= 0) {
            uint8_t count = 0;
            for (int16_t i = 0; i < found && count < TAB5_MAX_WIFI_NETWORKS; ++i) {
                String ssid_str = WiFi.SSID(i);
                tab5_wifi_ap_t* ap = &s_wireless_work.wifi_list[count];
                memset(ap, 0, sizeof(*ap));
                if (ssid_str.length() == 0) {
                    strncpy(ap->ssid, "<Hidden Network>", sizeof(ap->ssid) - 1);
                } else {
                    strncpy(ap->ssid, ssid_str.c_str(), sizeof(ap->ssid) - 1);
                }
                ap->rssi      = (int8_t)WiFi.RSSI(i);
                ap->channel   = (uint8_t)WiFi.channel(i);
                wifi_auth_mode_t auth = WiFi.encryptionType(i);
                ap->auth_mode = (uint8_t)auth;
                ap->encrypted = (auth != WIFI_AUTH_OPEN);
                strncpy(ap->auth_name, auth_mode_label(auth), sizeof(ap->auth_name) - 1);
                count++;
            }
            s_wireless_work.wifi_count = count;
            s_wireless_work.using_fallback_demo = false;
            WiFi.scanDelete();

            /* Sort strongest RSSI first */
            for (uint8_t i = 0; i < count; ++i) {
                for (uint8_t j = i + 1; j < count; ++j) {
                    if (s_wireless_work.wifi_list[j].rssi > s_wireless_work.wifi_list[i].rssi) {
                        tab5_wifi_ap_t tmp = s_wireless_work.wifi_list[i];
                        s_wireless_work.wifi_list[i] = s_wireless_work.wifi_list[j];
                        s_wireless_work.wifi_list[j] = tmp;
                    }
                }
            }
        } else {
            populate_fallback_wifi();
            s_wireless_work.using_fallback_demo = true;
        }
    } else {
        populate_fallback_wifi();
        s_wireless_work.using_fallback_demo = true;
    }

    s_wireless_work.wifi_scanning = false;
    const uint8_t n = s_wireless_work.wifi_count;
    capture::radio(false, !s_wireless_work.using_fallback_demo, n, n ? s_wireless_work.wifi_list[0].rssi : 0);
    s_wireless_work.last_scan_ms  = millis();
    s_wireless_work.scan_generation++;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             s_wireless_work.c6_link_ready
                 ? "ESP32-C6 Live: %u Wi-Fi APs | %u BLE"
                 : "ESP32-C6 Demo Fallback (%u Wi-Fi | %u BLE)",
             (unsigned)s_wireless_work.wifi_count,
             (unsigned)s_wireless_work.ble_count);
    publish_wireless_state();
}

static void run_ble_scan_job(void) {
    s_wireless_work.ble_scanning = true;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             "ESP32-C6 scanning BLE 5 beacons...");
    publish_wireless_state();

    if (!s_ble_tried && hostedIsInitialized()) {
        s_ble_tried = true;
        uint32_t maj = 0, min = 0, pat = 0;
        hostedGetSlaveVersion(&maj, &min, &pat);
        Serial.printf("[TAB5-WIFI] ESP-Hosted C6 Slave FW v%u.%u.%u\n",
                      (unsigned)maj, (unsigned)min, (unsigned)pat);
        /* Only start BLE VHCI if C6 coprocessor firmware supports hosted BT controller */
        if ((maj > 0 || min > 0) && (maj > 2 || (maj == 2 && min >= 6) || (maj == 0 && min >= 1))) {
            if (hostedInitBLE()) {
                BLEDevice::init("");
                BLEScan* pScan = BLEDevice::getScan();
                if (pScan) {
                    pScan->setActiveScan(true);
                    pScan->setInterval(90);
                    pScan->setWindow(75);
                    s_ble_ready = true;
                }
            }
        }
    }

    bool valid = false;
    if (s_ble_ready) {
        BLEScan* pScan = BLEDevice::getScan();
        BLEScanResults* res = pScan ? pScan->start(2 /* seconds */, false) : nullptr;
        if (res) {
            valid = true;
            int total = res->getCount();
            uint8_t count = 0;
            for (int i = 0; i < total && count < TAB5_MAX_BLE_DEVICES; ++i) {
                BLEAdvertisedDevice dev = res->getDevice(i);
                tab5_ble_dev_t* dst = &s_wireless_work.ble_list[count];
                memset(dst, 0, sizeof(*dst));

                String nm = dev.getName();
                String addr = dev.getAddress().toString();
                addr.toUpperCase();
                strncpy(dst->mac, addr.c_str(), sizeof(dst->mac) - 1);

                if (nm.length() > 0) {
                    strncpy(dst->name, nm.c_str(), sizeof(dst->name) - 1);
                    dst->has_name = true;
                } else {
                    snprintf(dst->name, sizeof(dst->name), "BLE-%s",
                             addr.length() >= 5 ? addr.substring(addr.length() - 5).c_str() : "Node");
                    dst->has_name = false;
                }
                dst->rssi           = (int8_t)dev.getRSSI();
                dst->est_distance_m = estimate_ble_distance_m(dst->rssi);
                count++;
            }
            s_wireless_work.ble_count = count;
            pScan->clearResults();

            /* Sort strongest RSSI first */
            for (uint8_t i = 0; i < count; ++i) {
                for (uint8_t j = i + 1; j < count; ++j) {
                    if (s_wireless_work.ble_list[j].rssi > s_wireless_work.ble_list[i].rssi) {
                        tab5_ble_dev_t tmp = s_wireless_work.ble_list[i];
                        s_wireless_work.ble_list[i] = s_wireless_work.ble_list[j];
                        s_wireless_work.ble_list[j] = tmp;
                    }
                }
            }
        }
    } else {
        vTaskDelay(pdMS_TO_TICKS(350));
        populate_fallback_ble();
    }

    s_wireless_work.ble_scanning = false;
    const uint8_t n = s_wireless_work.ble_count;
    capture::radio(true, valid, n, n ? s_wireless_work.ble_list[0].rssi : 0);
    s_wireless_work.last_scan_ms = millis();
    s_wireless_work.scan_generation++;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             s_wireless_work.c6_link_ready
                 ? (s_ble_ready ? "ESP32-C6 Live: %u Wi-Fi | %u BLE" : "C6 Wi-Fi Live (%u APs) | BLE Sim (%u)")
                 : "ESP32-C6 Demo Mode (%u Wi-Fi | %u BLE)",
             (unsigned)s_wireless_work.wifi_count,
             (unsigned)s_wireless_work.ble_count);
    publish_wireless_state();
}

static void wireless_worker_task(void* arg) {
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(400));
    uint32_t last_auto_refresh_ms = millis();

    while (true) {
        if (s_req_wifi_scan) {
            s_req_wifi_scan = false;
            run_wifi_scan_job();
            last_auto_refresh_ms = millis();
        }

        if (s_req_ble_scan) {
            s_req_ble_scan = false;
            run_ble_scan_job();
            last_auto_refresh_ms = millis();
        }

        /* Periodic 25-second background Wi-Fi + BLE refresh so live AP telemetry stays fresh */
        uint32_t now = millis();
        if ((now - last_auto_refresh_ms) >= 25000u) {
            last_auto_refresh_ms = now;
            s_req_wifi_scan = true;
            s_req_ble_scan  = true;
        }

        vTaskDelay(pdMS_TO_TICKS(80));
    }
}

void hal_wireless_update(void) {
    /* Apply PI4IOE1 P0 antenna switch exclusively on Core 1 under hal_i2c_lock() */
    if (s_req_ant_apply) {
        s_req_ant_apply = false;
        bool ext = s_target_ext_ant;
        M5.getIOExpander(0).digitalWrite(0, ext);
        if (s_wireless_mutex && xSemaphoreTake(s_wireless_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            s_wireless_work.external_antenna   = ext;
            s_wireless_public.external_antenna = ext;
            xSemaphoreGive(s_wireless_mutex);
        }
    }
}

void hal_wireless_init(void) {
    memset(&s_wireless_public, 0, sizeof(s_wireless_public));
    memset(&s_wireless_work, 0, sizeof(s_wireless_work));

    s_wireless_mutex = xSemaphoreCreateMutex();

    /* Ensure ESP32-C6 power rail (PI4IOE2 P0 = WLAN_PWR_EN) is enabled & internal antenna selected */
    M5.getIOExpander(1).digitalWrite(0, true);
    M5.getIOExpander(0).digitalWrite(0, false);

    s_wireless_work.c6_power_on      = true;
    s_wireless_work.external_antenna = false;
    snprintf(s_wireless_work.status_msg, sizeof(s_wireless_work.status_msg),
             "Booting ESP32-C6 SDIO co-processor...");
    populate_fallback_wifi();
    populate_fallback_ble();
    s_wireless_work.using_fallback_demo = true;
    publish_wireless_state();

    /* Queue an initial automatic Wi-Fi + BLE sweep in the background */
    s_req_wifi_scan = true;
    s_req_ble_scan  = true;

    xTaskCreatePinnedToCore(wireless_worker_task, "tab5_wireless", 8192, nullptr, 1, nullptr, 0);
    Serial.println("[TAB5-WIFI] ESP32-C6 SDIO Wireless Radar worker started on Core 0");
}

extern "C" const tab5_wireless_state_t* tab5_wireless_get_state(void) {
    static tab5_wireless_state_t s_snapshot;
    if (s_wireless_mutex && xSemaphoreTake(s_wireless_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        memcpy(&s_snapshot, &s_wireless_public, sizeof(s_snapshot));
        xSemaphoreGive(s_wireless_mutex);
        return &s_snapshot;
    }
    return &s_wireless_public;
}

extern "C" void tab5_wireless_trigger_wifi_scan(void) {
    s_req_wifi_scan = true;
}

extern "C" void tab5_wireless_trigger_ble_scan(void) {
    s_req_ble_scan = true;
}

extern "C" void tab5_wireless_trigger_full_scan(void) {
    s_req_wifi_scan = true;
    s_req_ble_scan  = true;
}

extern "C" void tab5_wireless_set_external_antenna(bool use_external_mmcx) {
    s_target_ext_ant = use_external_mmcx;
    s_req_ant_apply  = true;
}
