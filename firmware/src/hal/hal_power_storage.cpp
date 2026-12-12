/**
 * @file hal_power_storage.cpp
 * @brief M5Stack Tab5 Power (TI INA226 + IP2326), RTC (Epson RX8130CE), MicroSD (4-bit SDMMC0),
 *        USB-A Host 5V VBUS, Grove HY2.0-4P (GPIO 53/54 + EXT5V), SIT3088 RS-485 & System I2C0 Scanner
 */

#include "hal_internal.h"
#include <Arduino.h>
#include <SD_MMC.h>
#include <ff.h>
#include <driver/usb_serial_jtag.h>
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
static bool     s_grove_i2c_active   = false;

void hal_power_set_grove_i2c_active(bool active) {
    s_grove_i2c_active = active;
}

// RX8130CE register 1D bit 1 indicates possible clock data loss.
static bool clock_valid(void) {
    uint8_t flags = 0;
    return M5.Rtc.isEnabled() && M5.In_I2C.readRegister(0x32, 0x1D, &flags, 1, 400000)
        && !(flags & 0x02);
}

static void refresh_power_telemetry(void) {
    int16_t mv = M5.Power.getBatteryVoltage();
    int32_t ma = M5.Power.getBatteryCurrent();
    int32_t lv = M5.Power.getBatteryLevel();

    s_power.ina226_available = mv > 0;
    s_power.battery_voltage_v = mv > 0 ? mv * .001f : 0;
    s_power.battery_current_ma = mv > 0 ? ma : 0;
    s_power.power_mw = fabsf(s_power.battery_voltage_v * s_power.battery_current_ma);
    s_power.battery_percent = (mv > 0 && lv >= 0 && lv <= 100) ? lv : -1;
    s_power.is_charging = M5.Power.isCharging();
    // E2.P6 reports charge status. Only a USB host sends USB start-of-frame packets.
    s_power.usbc_connected = usb_serial_jtag_is_connected();
    s_power.qc_fast_charge = !M5.getIOExpander(1).getWriteValue(5);
}

static void refresh_rtc_time(void) {
    m5::rtc_datetime_t dt;
    if (!clock_valid() || !M5.Rtc.getDateTime(&dt) || !dt.isValid() || dt.date.year < 2025) {
        s_rtc = {};
        return;
    }
    static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    // The RX8130CE stores years from 2000 to 2099.
    bool leap = dt.date.month == 2 && dt.date.year % 4 == 0;
    if (dt.date.date > days[dt.date.month - 1] + leap) {
        s_rtc = {};
        return;
    }
    s_rtc.year = dt.date.year;
    s_rtc.month = dt.date.month;
    s_rtc.day = dt.date.date;
    s_rtc.weekday = dt.date.weekDay;
    s_rtc.hour = dt.time.hours;
    s_rtc.minute = dt.time.minutes;
    s_rtc.second = dt.time.seconds;
    s_rtc.available = true;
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
    // The Tab5 supplies the SDMMC pins from LDO channel 4.
    SD_MMC.setPowerChannel(4);
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);
    bool mounted = SD_MMC.begin("/sdcard", false, false);
    if (!mounted) {
        // A slower one-bit transfer can recover a card with a marginal data line.
        delay(100);
        mounted = SD_MMC.begin("/sdcard", true, false, 10000);
    }
    if (mounted) {
        uint8_t ctype = SD_MMC.cardType();
        if (ctype != CARD_NONE) {
            DWORD clusters;
            FATFS* fs;
            if (f_getfree("0:", &clusters, &fs) != FR_OK || !fs) {
                SD_MMC.end();
                Serial.println("[TAB5-SD] Cannot read the free space on the card.");
                return false;
            }
            snprintf(s_storage.card_type, sizeof(s_storage.card_type), "%s %s",
                     ctype == CARD_SDHC ? "SDHC" : ctype == CARD_SD ? "SDSC" : "Card",
                     fs->fs_type == FS_EXFAT ? "exFAT" : fs->fs_type == FS_FAT32 ? "FAT32" : "FAT");
            uint64_t total_b = SD_MMC.totalBytes();
            uint64_t used_b  = SD_MMC.usedBytes();
            s_storage.total_mb = (uint32_t)(total_b / (1024ULL * 1024ULL));
            s_storage.used_mb  = (uint32_t)(used_b  / (1024ULL * 1024ULL));
            s_storage.free_mb  = (s_storage.total_mb >= s_storage.used_mb) ? (s_storage.total_mb - s_storage.used_mb) : 0;
            s_storage.snapshot_files = count_sd_snapshots();
            s_storage.sd_mounted = true;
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
    Serial.println("[TAB5-SD] Cannot mount the microSD card. Check the card and file system.");
    return false;
}

void hal_power_storage_init(void) {
    memset(&s_power,   0, sizeof(s_power));
    memset(&s_rtc,     0, sizeof(s_rtc));
    memset(&s_storage, 0, sizeof(s_storage));
    memset(&s_exp,     0, sizeof(s_exp));

    s_power.charge_enabled = true;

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

    refresh_power_telemetry();
    refresh_rtc_time();
    refresh_expansion_pins();
    // The card worker mounts the card during the title animation.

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
    bool ok = false;
    hal_i2c_lock();
    if (M5.Rtc.isEnabled()) {
        m5::rtc_date_t d((int16_t)new_time->year, (int8_t)new_time->month, (int8_t)new_time->day, -1);
        m5::rtc_time_t t((int8_t)new_time->hour, (int8_t)new_time->minute, (int8_t)new_time->second);
        // Clear only VLF after the user sets the clock. Other flag bits clear on zero.
        ok = M5.Rtc.setDateTime(&d, &t) && M5.In_I2C.writeRegister8(0x32, 0x1D, 0xFD, 400000);
        refresh_rtc_time();
        ok = ok && s_rtc.available;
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
