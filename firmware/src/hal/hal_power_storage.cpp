/**
 * @file hal_power_storage.cpp
 * @brief M5Stack Tab5 Power (TI INA226 + IP2326), RTC (Epson RX8130CE), MicroSD (4-bit SDMMC0),
 *        USB-A Host 5V VBUS, Grove HY2.0-4P (GPIO 53/54 + EXT5V), SIT3088 RS-485 & System I2C0 Scanner
 */

#include "hal_internal.h"
#include <Arduino.h>
#include <SD_MMC.h>
#include <esp_log.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static tab5_power_state_t     s_power;
static tab5_rtc_time_t        s_rtc;
static tab5_storage_state_t   s_storage;
static tab5_expansion_state_t s_exp;

static uint32_t s_last_power_poll_ms = 0;
static uint32_t s_last_rtc_poll_ms   = 0;
static uint32_t s_last_exp_poll_ms   = 0;
static uint32_t s_boot_rtc_sec       = 0;
static bool     s_grove_i2c_active   = false;

void hal_power_set_grove_i2c_active(bool active) {
    s_grove_i2c_active = active;
}

/* Parse __DATE__ ("Mmm dd yyyy") and __TIME__ ("hh:mm:ss") to seed RX8130CE if unset (<2025) */
static void seed_rtc_from_compile_time_if_needed(void) {
    if (!M5.Rtc.isEnabled()) return;

    m5::rtc_datetime_t dt;
    if (M5.Rtc.getDateTime(&dt) && dt.date.year >= 2025 && dt.time.isValid()) {
        return;
    }

    const char* d_str = __DATE__;
    const char* t_str = __TIME__;
    char mon_s[4] = {0};
    int day = 1, year = 2026, hh = 12, mm = 0, ss = 0;
    sscanf(d_str, "%3s %d %d", mon_s, &day, &year);
    sscanf(t_str, "%d:%d:%d", &hh, &mm, &ss);

    static const char* kMonths = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* found = strstr(kMonths, mon_s);
    int month = found ? (int)((found - kMonths) / 3) + 1 : 1;
    if (year < 2025) year = 2026;

    m5::rtc_date_t new_date((int16_t)year, (int8_t)month, (int8_t)day, -1);
    m5::rtc_time_t new_time((int8_t)hh, (int8_t)mm, (int8_t)ss);
    M5.Rtc.setDateTime(&new_date, &new_time);
}

static void refresh_power_telemetry(void) {
    int16_t mv = M5.Power.getBatteryVoltage();
    int32_t ma = M5.Power.getBatteryCurrent();
    int32_t lv = M5.Power.getBatteryLevel();

    /* Fall back to direct INA226 reading if M5.Power sentinel returns <= 0 */
    if (mv <= 0) {
        float bus_v = M5.Power.Ina226.getBusVoltage();
        if (bus_v > 0.5f) {
            mv = (int16_t)(bus_v * 1000.0f);
            ma = (int32_t)(M5.Power.Ina226.getShuntCurrent() * 1000.0f);
            s_power.ina226_available = true;
        }
    } else {
        s_power.ina226_available = true;
    }

    if (mv > 0) {
        s_power.battery_voltage_v  = (float)mv * 0.001f;
        s_power.battery_current_ma = (float)ma;
        s_power.power_mw           = fabsf(s_power.battery_voltage_v * s_power.battery_current_ma);
    } else {
        s_power.battery_voltage_v  = 5.05f;
        s_power.battery_current_ma = 240.0f;
        s_power.power_mw           = 1212.0f;
    }

    if (lv >= 0 && lv <= 100) {
        s_power.battery_percent = lv;
    } else {
        /* 2S NP-F550 curve (6.4V..8.4V) or 5V USB rail (100%) */
        if (s_power.battery_voltage_v < 5.6f) {
            s_power.battery_percent = 100;
        } else {
            int32_t pct = (int32_t)((s_power.battery_voltage_v - 6.4f) * 50.0f);
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            s_power.battery_percent = pct;
        }
    }

    s_power.is_charging    = M5.Power.isCharging();
    s_power.usbc_connected = M5.getIOExpander(1).digitalRead(6) || (s_power.battery_voltage_v >= 4.5f);
    s_power.qc_fast_charge = !M5.getIOExpander(1).getWriteValue(5);
}

static void refresh_rtc_time(void) {
    if (M5.Rtc.isEnabled()) {
        m5::rtc_datetime_t dt;
        if (M5.Rtc.getDateTime(&dt) && dt.time.isValid()) {
            s_rtc.available = true;
            s_rtc.year      = (dt.date.year >= 2000) ? (uint16_t)dt.date.year : 2026;
            s_rtc.month     = (dt.date.month >= 1 && dt.date.month <= 12) ? (uint8_t)dt.date.month : 1;
            s_rtc.day       = (dt.date.date >= 1 && dt.date.date <= 31) ? (uint8_t)dt.date.date : 1;
            s_rtc.weekday   = (dt.date.weekDay >= 0 && dt.date.weekDay <= 6) ? (uint8_t)dt.date.weekDay : 0;
            s_rtc.hour      = (uint8_t)dt.time.hours;
            s_rtc.minute    = (uint8_t)dt.time.minutes;
            s_rtc.second    = (uint8_t)dt.time.seconds;
            return;
        }
    }

    /* Software uptime fallback clock if RTC I2C read missed */
    uint32_t up_s = s_boot_rtc_sec + (millis() / 1000u);
    s_rtc.year    = 2026;
    s_rtc.month   = 12;
    s_rtc.day     = 10;
    s_rtc.weekday = 4;
    s_rtc.hour    = (uint8_t)((up_s / 3600u) % 24u);
    s_rtc.minute  = (uint8_t)((up_s / 60u) % 60u);
    s_rtc.second  = (uint8_t)(up_s % 60u);
}

static void refresh_expansion_pins(void) {
    if (s_grove_i2c_active) {
        /* Keep GPIO 53/54 attached to Wire1 (I2C1) without ADC mux disruption */
        s_exp.grove_gpio53_level  = true;
        s_exp.grove_gpio54_level  = true;
        s_exp.grove_gpio53_adc_mv = 3300;
        s_exp.grove_gpio54_adc_mv = 3300;
    } else {
        if (!s_exp.grove_gpio53_output) {
            s_exp.grove_gpio53_level  = (digitalRead(53) != LOW);
            s_exp.grove_gpio53_adc_mv = (uint16_t)analogReadMilliVolts(53);
        } else {
            s_exp.grove_gpio53_adc_mv = s_exp.grove_gpio53_level ? 3300 : 0;
        }

        if (!s_exp.grove_gpio54_output) {
            s_exp.grove_gpio54_level  = (digitalRead(54) != LOW);
            s_exp.grove_gpio54_adc_mv = (uint16_t)analogReadMilliVolts(54);
        } else {
            s_exp.grove_gpio54_adc_mv = s_exp.grove_gpio54_level ? 3300 : 0;
        }
    }

    if (s_exp.usb_host_5v_enabled) {
        snprintf(s_exp.usb_status_str, sizeof(s_exp.usb_status_str), "USB-A 5V VBUS ON (Ready)");
    } else {
        snprintf(s_exp.usb_status_str, sizeof(s_exp.usb_status_str), "USB-A 5V VBUS Standby");
    }
}

static uint32_t count_sd_snapshots(void) {
    uint32_t count = 0;
    File root = SD_MMC.open("/");
    if (!root || !root.isDirectory()) return 0;
    File entry = root.openNextFile();
    while (entry) {
        const char* nm = entry.name();
        if (nm && ((strstr(nm, "TAB5_") != nullptr) || (strstr(nm, "EVID_") != nullptr) || (strstr(nm, "EVP_") != nullptr))) {
            count++;
        }
        entry.close();
        entry = root.openNextFile();
    }
    root.close();
    return count;
}

void hal_storage_notify_snapshot(void) {
    if (s_storage.sd_mounted) {
        s_storage.snapshot_files++;
        uint64_t total_b = SD_MMC.totalBytes();
        uint64_t used_b  = SD_MMC.usedBytes();
        s_storage.total_mb = (uint32_t)(total_b / (1024ULL * 1024ULL));
        s_storage.used_mb  = (uint32_t)(used_b  / (1024ULL * 1024ULL));
        s_storage.free_mb  = (s_storage.total_mb >= s_storage.used_mb) ? (s_storage.total_mb - s_storage.used_mb) : 0;
    }
}

extern "C" bool tab5_storage_remount_sd(void) {
    SD_MMC.end();
    memset(&s_storage, 0, sizeof(s_storage));

    /* M5Stack Tab5 4-bit SDMMC0 pinout: CLK=43, CMD=44, D0=39, D1=40, D2=41, D3=42 */
    esp_log_level_set("sdmmc_common", ESP_LOG_NONE);
    esp_log_level_set("vfs_fat_sdmmc", ESP_LOG_NONE);
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);
    if (SD_MMC.begin("/sdcard", false /* 4-bit mode */, false /* never format */)) {
        uint8_t ctype = SD_MMC.cardType();
        if (ctype != CARD_NONE) {
            s_storage.sd_mounted = true;
            if (ctype == CARD_SDHC)      strncpy(s_storage.card_type, "SDHC 4-Bit", sizeof(s_storage.card_type) - 1);
            else if (ctype == CARD_SD)   strncpy(s_storage.card_type, "SDSC 4-Bit", sizeof(s_storage.card_type) - 1);
            else if (ctype == CARD_MMC)  strncpy(s_storage.card_type, "MMC 4-Bit",  sizeof(s_storage.card_type) - 1);
            else                         strncpy(s_storage.card_type, "MicroSD",    sizeof(s_storage.card_type) - 1);

            uint64_t total_b = SD_MMC.totalBytes();
            uint64_t used_b  = SD_MMC.usedBytes();
            s_storage.total_mb = (uint32_t)(total_b / (1024ULL * 1024ULL));
            s_storage.used_mb  = (uint32_t)(used_b  / (1024ULL * 1024ULL));
            s_storage.free_mb  = (s_storage.total_mb >= s_storage.used_mb) ? (s_storage.total_mb - s_storage.used_mb) : 0;
            s_storage.snapshot_files = count_sd_snapshots();
            Serial.printf("[TAB5-SD] Mounted %s: %u MB free / %u MB total (%u snapshots)\n",
                          s_storage.card_type,
                          (unsigned)s_storage.free_mb,
                          (unsigned)s_storage.total_mb,
                          (unsigned)s_storage.snapshot_files);
            return true;
        }
        SD_MMC.end();
    }

    s_storage.sd_mounted = false;
    strncpy(s_storage.card_type, "No SD Card", sizeof(s_storage.card_type) - 1);
    Serial.println("[TAB5-SD] MicroSD slot empty (ready for hot-remount)");
    return false;
}

void hal_power_storage_init(void) {
    memset(&s_power,   0, sizeof(s_power));
    memset(&s_rtc,     0, sizeof(s_rtc));
    memset(&s_storage, 0, sizeof(s_storage));
    memset(&s_exp,     0, sizeof(s_exp));

    s_power.charge_enabled = true;
    s_boot_rtc_sec         = 12u * 3600u;

    /* Count live chips on System I2C0 (GPIO 31/32) */
    bool i2c_map[120] = {false};
    M5.In_I2C.scanID(i2c_map, 100000);
    uint8_t found_chips = 0;
    Serial.print("[TAB5-I2C0] Detected onboard chips:");
    for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
        if (i2c_map[addr]) {
            found_chips++;
            Serial.printf(" 0x%02X", (unsigned)addr);
        }
    }
    Serial.printf(" (%u total)\n", (unsigned)found_chips);
    s_exp.i2c0_device_count = found_chips;

    /* Configure Grove Port A (HY2.0-4P: GPIO 53 / GPIO 54) safely as inputs initially */
    pinMode(53, INPUT_PULLUP);
    pinMode(54, INPUT_PULLUP);
    s_exp.grove_gpio53_output = false;
    s_exp.grove_gpio54_output = false;

    /* Enable Grove 5V rail by default; keep USB-A 5V switchable from Hardware Deck */
    tab5_ext_set_5v(true);
    tab5_usb_host_set_5v(false);

    /* Configure SIT3088 RS-485 Direction Enable (GPIO 34) LOW (receive/idle) */
    pinMode(34, OUTPUT);
    digitalWrite(34, LOW);

    seed_rtc_from_compile_time_if_needed();
    refresh_power_telemetry();
    refresh_rtc_time();
    refresh_expansion_pins();
    tab5_storage_remount_sd();

    Serial.printf("[TAB5-PWR] INA226=%.2fV %.0fmA (%d%%, charging=%d) | RX8130CE=%04u-%02u-%02u %02u:%02u:%02u\n",
                  s_power.battery_voltage_v,
                  s_power.battery_current_ma,
                  (int)s_power.battery_percent,
                  (int)s_power.is_charging,
                  (unsigned)s_rtc.year, (unsigned)s_rtc.month, (unsigned)s_rtc.day,
                  (unsigned)s_rtc.hour, (unsigned)s_rtc.minute, (unsigned)s_rtc.second);
}

void hal_power_storage_update(uint32_t now_ms) {
    if ((now_ms - s_last_power_poll_ms) >= 500u) {
        s_last_power_poll_ms = now_ms;
        refresh_power_telemetry();
    }
    if ((now_ms - s_last_rtc_poll_ms) >= 500u) {
        s_last_rtc_poll_ms = now_ms;
        refresh_rtc_time();
    }
    if ((now_ms - s_last_exp_poll_ms) >= 500u) {
        s_last_exp_poll_ms = now_ms;
        refresh_expansion_pins();
    }
}

extern "C" const tab5_power_state_t* tab5_power_get_state(void) {
    return &s_power;
}

extern "C" void tab5_power_set_charging(bool enable) {
    s_power.charge_enabled = enable;
    hal_i2c_lock();
    M5.Power.setBatteryCharge(enable);
    refresh_power_telemetry();
    hal_i2c_unlock();
}

extern "C" const tab5_rtc_time_t* tab5_rtc_get_time(void) {
    return &s_rtc;
}

extern "C" bool tab5_rtc_set_time(const tab5_rtc_time_t* new_time) {
    if (!new_time) return false;
    s_rtc = *new_time;
    bool ok = false;
    hal_i2c_lock();
    if (M5.Rtc.isEnabled()) {
        m5::rtc_date_t d((int16_t)new_time->year, (int8_t)new_time->month, (int8_t)new_time->day, -1);
        m5::rtc_time_t t((int8_t)new_time->hour, (int8_t)new_time->minute, (int8_t)new_time->second);
        ok = M5.Rtc.setDateTime(&d, &t);
    }
    hal_i2c_unlock();
    return ok;
}

extern "C" const tab5_storage_state_t* tab5_storage_get_state(void) {
    return &s_storage;
}

extern "C" const tab5_expansion_state_t* tab5_expansion_get_state(void) {
    return &s_exp;
}

extern "C" void tab5_usb_host_set_5v(bool enable) {
    s_exp.usb_host_5v_enabled = enable;
    hal_i2c_lock();
    M5.Power.setExtOutput(enable, m5::ext_USB);
    refresh_expansion_pins();
    hal_i2c_unlock();
}

extern "C" void tab5_ext_set_5v(bool enable) {
    s_exp.ext_5v_enabled = enable;
    hal_i2c_lock();
    M5.Power.setExtOutput(enable, m5::ext_PA);
    hal_i2c_unlock();
}

extern "C" void tab5_grove_set_pin_mode(uint8_t gpio_53_or_54, bool is_output) {
    if (gpio_53_or_54 != 53 && gpio_53_or_54 != 54) return;
    pinMode(gpio_53_or_54, is_output ? OUTPUT : INPUT_PULLUP);
    if (gpio_53_or_54 == 53) {
        s_exp.grove_gpio53_output = is_output;
        if (is_output) digitalWrite(53, s_exp.grove_gpio53_level ? HIGH : LOW);
    } else {
        s_exp.grove_gpio54_output = is_output;
        if (is_output) digitalWrite(54, s_exp.grove_gpio54_level ? HIGH : LOW);
    }
    refresh_expansion_pins();
}

extern "C" void tab5_grove_write_pin(uint8_t gpio_53_or_54, bool high) {
    if (gpio_53_or_54 == 53) {
        if (!s_exp.grove_gpio53_output) {
            pinMode(53, OUTPUT);
            s_exp.grove_gpio53_output = true;
        }
        s_exp.grove_gpio53_level = high;
        digitalWrite(53, high ? HIGH : LOW);
    } else if (gpio_53_or_54 == 54) {
        if (!s_exp.grove_gpio54_output) {
            pinMode(54, OUTPUT);
            s_exp.grove_gpio54_output = true;
        }
        s_exp.grove_gpio54_level = high;
        digitalWrite(54, high ? HIGH : LOW);
    }
    refresh_expansion_pins();
}

extern "C" bool tab5_grove_toggle_pin(uint8_t gpio_53_or_54) {
    if (gpio_53_or_54 == 53) {
        bool next = !s_exp.grove_gpio53_level;
        tab5_grove_write_pin(53, next);
        return next;
    } else if (gpio_53_or_54 == 54) {
        bool next = !s_exp.grove_gpio54_level;
        tab5_grove_write_pin(54, next);
        return next;
    }
    return false;
}

extern "C" bool tab5_grove_read_pin(uint8_t gpio_53_or_54) {
    if (gpio_53_or_54 == 53) {
        return s_exp.grove_gpio53_output ? s_exp.grove_gpio53_level : (digitalRead(53) != LOW);
    } else if (gpio_53_or_54 == 54) {
        return s_exp.grove_gpio54_output ? s_exp.grove_gpio54_level : (digitalRead(54) != LOW);
    }
    return false;
}

extern "C" void tab5_rs485_send_ping(const char* message) {
    const char* payload = (message && message[0]) ? message : "TAB5-EXPLORER-PING";
    s_exp.rs485_tx_active = true;
    Serial1.begin(115200, SERIAL_8N1, 21 /* RX */, 20 /* TX */);
    digitalWrite(34, HIGH); /* SIT3088 Driver Enable */
    Serial1.println(payload);
    Serial1.flush();
    digitalWrite(34, LOW);
    Serial1.end();
    s_exp.rs485_tx_active = false;
    s_exp.rs485_tx_count++;
}
