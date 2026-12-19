/**
 * @file hal_power_storage.cpp
 * @brief M5Stack Tab5 Power (TI INA226 + IP2326), RTC (Epson RX8130CE), MicroSD (4-bit SDMMC0),
 *        and Expansion Rail Control
 */

#include "hal_internal.h"
#include "tab5_capture.h"
#include "tab5_usb_transfer.h"
#include <Arduino.h>
#include <SD_MMC.h>
#include <ff.h>
#include <driver/usb_serial_jtag.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include <math.h>
#include <stdio.h>
#include <string.h>

static tab5_power_state_t     s_power;
static tab5_rtc_time_t        s_rtc;
static tab5_storage_state_t   s_storage;
static tab5_expansion_state_t s_exp;
static portMUX_TYPE           s_pwr_mux = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t      s_sd_io_mutex = nullptr;
static std::atomic<uint32_t>  s_storage_epoch{1u};
static std::atomic<uint32_t>  s_card_session{1u};
/* Identity of the mounted card (0 = unknown) and of the last card that was mounted.
 * Guarded by the SD I/O mutex. */
static uint64_t               s_card_sig      = 0;
static uint64_t               s_last_card_sig = 0;
static uint8_t                s_sig_sector[512] __attribute__((aligned(4)));

void hal_storage_sync_init(void) {
    if (!s_sd_io_mutex) {
        s_sd_io_mutex = xSemaphoreCreateRecursiveMutex();
    }
}

void hal_storage_io_lock(void) {
    if (s_sd_io_mutex) {
        xSemaphoreTakeRecursive(s_sd_io_mutex, portMAX_DELAY);
    }
    hal_usb_release_sd_handle_locked();
}

void hal_storage_io_lock_usb(void) {
    if (s_sd_io_mutex) {
        xSemaphoreTakeRecursive(s_sd_io_mutex, portMAX_DELAY);
    }
}

void hal_storage_io_unlock(void) {
    if (s_sd_io_mutex) {
        xSemaphoreGiveRecursive(s_sd_io_mutex);
    }
}

uint32_t hal_storage_get_epoch(void) {
    return s_storage_epoch.load(std::memory_order_acquire);
}

void hal_storage_bump_epoch(void) {
    uint32_t next = s_storage_epoch.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    if (next == 0u) {
        s_storage_epoch.fetch_add(1u, std::memory_order_acq_rel);
    }
}

void hal_usb_notify_capture_start(void) {
    tab5_usb_transfer_notify_capture_start();
}

uint32_t hal_storage_card_session(void) {
    return s_card_session.load(std::memory_order_acquire);
}

static void bump_card_session(void) {
    uint32_t next = s_card_session.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    if (next == 0u) {
        s_card_session.fetch_add(1u, std::memory_order_acq_rel);
    }
}

static uint64_t fnv64(uint64_t h, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* Hash only fields that never change while a volume is in use (FatFs rewrites FSInfo and exFAT
 * VolumeFlags/PercentInUse, so whole-sector hashes would look like a swap). */
static uint64_t hash_boot_identity(uint64_t h, const uint8_t* s) {
    if (memcmp(s + 3, "EXFAT   ", 8) == 0) {
        h = fnv64(h, s + 3, 8);     /* FileSystemName */
        h = fnv64(h, s + 64, 16);   /* PartitionOffset + VolumeLength */
        h = fnv64(h, s + 100, 4);   /* VolumeSerialNumber */
    } else {
        h = fnv64(h, s + 3, 33);    /* OEM name + static BPB through BPB_TotSec32 */
        const bool fat32 = (s[22] == 0 && s[23] == 0); /* BPB_FATSz16 == 0 */
        h = fnv64(h, s + (fat32 ? 67 : 39), 4);        /* BS_VolID (format-time serial) */
    }
    return h;
}

/* Caller holds the SD I/O mutex. Two raw sector reads at most (~1 KB): fast enough to poll. */
static bool read_card_signature_locked(uint64_t* out_sig) {
    uint8_t* s = s_sig_sector;
    if (!SD_MMC.readRAW(s, 0)) return false;
    uint64_t h = 1469598103934665603ULL;
    const int sectors = SD_MMC.numSectors();
    h = fnv64(h, reinterpret_cast<const uint8_t*>(&sectors), sizeof(sectors));
    const bool boot_sig = (s[510] == 0x55 && s[511] == 0xAA);
    const bool is_vbr   = boot_sig && (s[0] == 0xEB || s[0] == 0xE9);
    if (is_vbr) {
        h = hash_boot_identity(h, s);
    } else if (boot_sig) {
        h = fnv64(h, s + 440, 4);   /* MBR disk signature */
        h = fnv64(h, s + 446, 64);  /* Partition table */
        const uint32_t lba = (uint32_t)s[454] | ((uint32_t)s[455] << 8) |
                             ((uint32_t)s[456] << 16) | ((uint32_t)s[457] << 24);
        if (lba > 0u && (sectors <= 0 || lba < (uint32_t)sectors)) {
            if (!SD_MMC.readRAW(s, lba)) return false;
            if (s[510] == 0x55 && s[511] == 0xAA) h = hash_boot_identity(h, s);
        }
    } else {
        h = fnv64(h, s, 512);
    }
    *out_sig = h ? h : 1ULL;
    return true;
}

bool hal_storage_probe_card(uint64_t* out_card_sig) {
    if (out_card_sig) *out_card_sig = 0;
    bool mounted = false;
    portENTER_CRITICAL(&s_pwr_mux);
    mounted = s_storage.sd_mounted;
    portEXIT_CRITICAL(&s_pwr_mux);
    if (!mounted) return false;

    hal_storage_io_lock_usb();
    uint64_t sig = 0;
    const bool ok = read_card_signature_locked(&sig);
    bool swapped = false;
    if (ok) {
        if (s_card_sig == 0) {
            s_card_sig = sig;
            s_last_card_sig = sig;
        } else if (sig != s_card_sig) {
            swapped = true;
        }
    }
    hal_storage_io_unlock();

    if (!ok) {
        /* Card pulled (or unreadable): report it now instead of waiting for the next SD op. */
        hal_storage_mark_unmounted();
        return false;
    }
    if (swapped) {
        /* A different card: invalidate pending star updates and force a clean remount
         * (hal_storage_mark_unmounted() also bumps the storage epoch). */
        bump_card_session();
        hal_storage_mark_unmounted();
    }
    if (out_card_sig) *out_card_sig = sig;
    return true;
}

static uint32_t s_last_power_poll_ms = 0;
static uint32_t s_last_rtc_poll_ms   = 0;
static bool     s_grove_i2c_active   = true;

void hal_power_set_grove_i2c_active(bool active) {
    s_grove_i2c_active = active;
}

static bool valid_calendar_date(uint16_t year, uint8_t month, uint8_t day) {
    if (year < 2025 || year > 2099 || month < 1 || month > 12 || day < 1) return false;
    static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int leap = (month == 2 && (year % 4 == 0)) ? 1 : 0;
    return day <= days[month - 1] + leap;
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

    tab5_power_state_t next = {};
    portENTER_CRITICAL(&s_pwr_mux);
    next.charge_enabled = s_power.charge_enabled;
    portEXIT_CRITICAL(&s_pwr_mux);

    next.ina226_available   = mv > 0;
    next.battery_voltage_v  = mv > 0 ? mv * .001f : 0;
    next.battery_current_ma = mv > 0 ? ma : 0;
    next.power_mw           = fabsf(next.battery_voltage_v * next.battery_current_ma);
    next.battery_percent    = (mv > 0 && lv >= 0 && lv <= 100) ? lv : -1;
    next.is_charging        = M5.Power.isCharging();
    // E2.P6 reports charge status. Only a USB host sends USB start-of-frame packets.
    next.usbc_connected     = usb_serial_jtag_is_connected();
    next.qc_fast_charge     = !M5.getIOExpander(1).getWriteValue(5);

    portENTER_CRITICAL(&s_pwr_mux);
    s_power = next;
    portEXIT_CRITICAL(&s_pwr_mux);
    if (next.ina226_available) {
        capture::measure({{capture::Millivolts, float(mv)}, {capture::Milliamps, float(ma)},
                          {capture::Milliwatts, next.power_mw}, {capture::Charging, float(next.is_charging)}});
        if (next.battery_percent >= 0) capture::measure({{capture::Battery, float(next.battery_percent)}});
        capture::batterySample(next.battery_percent, ma, next.is_charging);
    }
}

static void refresh_rtc_time(void) {
    m5::rtc_datetime_t dt;
    tab5_rtc_time_t next = {};
    if (clock_valid() && M5.Rtc.getDateTime(&dt) && dt.isValid() &&
        valid_calendar_date((uint16_t)dt.date.year, (uint8_t)dt.date.month, (uint8_t)dt.date.date)) {
        next.year      = dt.date.year;
        next.month     = dt.date.month;
        next.day       = dt.date.date;
        next.weekday   = dt.date.weekDay;
        next.hour      = dt.time.hours;
        next.minute    = dt.time.minutes;
        next.second    = dt.time.seconds;
        next.available = true;
    }
    portENTER_CRITICAL(&s_pwr_mux);
    s_rtc = next;
    portEXIT_CRITICAL(&s_pwr_mux);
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

void hal_storage_mark_unmounted(void) {
    bool was_mounted = false;
    portENTER_CRITICAL(&s_pwr_mux);
    was_mounted = s_storage.sd_mounted;
    s_storage.sd_mounted     = false;
    s_storage.total_mb       = 0;
    s_storage.used_mb        = 0;
    s_storage.free_mb        = 0;
    s_storage.snapshot_files = 0;
    strncpy(s_storage.card_type, "No SD Card", sizeof(s_storage.card_type) - 1);
    s_storage.card_type[sizeof(s_storage.card_type) - 1] = '\0';
    portEXIT_CRITICAL(&s_pwr_mux);

    if (was_mounted) {
        hal_storage_bump_epoch();
        hal_evp_on_sd_unmounted();
    }
}

bool hal_storage_probe_sd(void) {
    bool mounted = false;
    portENTER_CRITICAL(&s_pwr_mux);
    mounted = s_storage.sd_mounted;
    portEXIT_CRITICAL(&s_pwr_mux);
    if (!mounted) return false;

    hal_storage_io_lock();
    uint8_t sector0[512];
    const bool ok = SD_MMC.readRAW(sector0, 0);
    hal_storage_io_unlock();
    if (!ok) {
        hal_storage_mark_unmounted();
        return false;
    }
    return true;
}

void hal_storage_refresh_space(void) {
    bool mounted = false;
    portENTER_CRITICAL(&s_pwr_mux);
    mounted = s_storage.sd_mounted;
    portEXIT_CRITICAL(&s_pwr_mux);
    if (!mounted) return;

    hal_storage_io_lock();
    uint64_t total_b = SD_MMC.totalBytes();
    if (total_b == 0) {
        hal_storage_io_unlock();
        hal_storage_mark_unmounted();
        return;
    }
    uint64_t used_b  = SD_MMC.usedBytes();
    uint32_t tot_mb  = (uint32_t)(total_b / (1024ULL * 1024ULL));
    uint32_t usd_mb  = (uint32_t)(used_b  / (1024ULL * 1024ULL));
    uint32_t fre_mb  = (tot_mb >= usd_mb) ? (tot_mb - usd_mb) : 0u;
    uint32_t snaps   = count_sd_snapshots();
    hal_storage_io_unlock();

    portENTER_CRITICAL(&s_pwr_mux);
    if (s_storage.sd_mounted) {
        s_storage.total_mb       = tot_mb;
        s_storage.used_mb        = usd_mb;
        s_storage.free_mb        = fre_mb;
        s_storage.snapshot_files = snaps;
    }
    portEXIT_CRITICAL(&s_pwr_mux);
}

void hal_storage_notify_snapshot(void) {
    hal_storage_bump_epoch();
    hal_storage_refresh_space();
}

extern "C" bool tab5_storage_remount_sd(void) {
    hal_storage_io_lock();
    hal_storage_bump_epoch();
    SD_MMC.end();
    portENTER_CRITICAL(&s_pwr_mux);
    memset(&s_storage, 0, sizeof(s_storage));
    strncpy(s_storage.card_type, "No SD Card", sizeof(s_storage.card_type) - 1);
    portEXIT_CRITICAL(&s_pwr_mux);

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
                hal_storage_io_unlock();
                hal_evp_on_sd_unmounted();
                if (!tab5_usb_diag_muted()) {
                    tab5_usb_tx_lock();
                    if (!tab5_usb_diag_muted()) {
                        Serial.println("[TAB5-SD] Cannot read the free space on the card.");
                    }
                    tab5_usb_tx_unlock();
                }
                return false;
            }
            tab5_storage_state_t next = {};
            snprintf(next.card_type, sizeof(next.card_type), "%s %s",
                     ctype == CARD_SDHC ? "SDHC" : ctype == CARD_SD ? "SDSC" : "Card",
                     fs->fs_type == FS_EXFAT ? "exFAT" : fs->fs_type == FS_FAT32 ? "FAT32" : "FAT");
            uint64_t total_b = SD_MMC.totalBytes();
            uint64_t used_b  = SD_MMC.usedBytes();
            next.total_mb = (uint32_t)(total_b / (1024ULL * 1024ULL));
            next.used_mb  = (uint32_t)(used_b  / (1024ULL * 1024ULL));
            next.free_mb  = (next.total_mb >= next.used_mb) ? (next.total_mb - next.used_mb) : 0;
            next.snapshot_files = count_sd_snapshots();
            next.sd_mounted = true;

            /* Same card as before keeps its identity session (pending stars may retry);
             * a different or unidentifiable card starts a new one. */
            uint64_t sig = 0;
            const bool have_sig = read_card_signature_locked(&sig);
            if (!have_sig || sig != s_last_card_sig) bump_card_session();
            s_card_sig      = have_sig ? sig : 0;
            s_last_card_sig = s_card_sig;

            portENTER_CRITICAL(&s_pwr_mux);
            s_storage = next;
            portEXIT_CRITICAL(&s_pwr_mux);
            hal_storage_bump_epoch();
            hal_storage_io_unlock();

            hal_evp_on_sd_mounted();
            hal_camera_on_sd_mounted();

            if (!tab5_usb_diag_muted()) {
                tab5_usb_tx_lock();
                if (!tab5_usb_diag_muted()) {
                    Serial.printf("[TAB5-SD] Mounted %s: %u MB free / %u MB total (%u snapshots)\n",
                                  next.card_type,
                                  (unsigned)next.free_mb,
                                  (unsigned)next.total_mb,
                                  (unsigned)next.snapshot_files);
                }
                tab5_usb_tx_unlock();
            }
            return true;
        }
        SD_MMC.end();
    }

    hal_storage_io_unlock();
    hal_storage_mark_unmounted();
    if (!tab5_usb_diag_muted()) {
        tab5_usb_tx_lock();
        if (!tab5_usb_diag_muted()) {
            Serial.println("[TAB5-SD] Cannot mount the microSD card. Check the card and file system.");
        }
        tab5_usb_tx_unlock();
    }
    return false;
}

void hal_power_storage_init(void) {
    memset(&s_power,   0, sizeof(s_power));
    memset(&s_rtc,     0, sizeof(s_rtc));
    memset(&s_storage, 0, sizeof(s_storage));
    memset(&s_exp,     0, sizeof(s_exp));

    s_power.charge_enabled = true;
    strncpy(s_storage.card_type, "No SD Card", sizeof(s_storage.card_type) - 1);

    /* Count live chips on System I2C0 (GPIO 31/32) */
    bool i2c_map[120] = {false};
    hal_i2c_lock();
    M5.In_I2C.scanID(i2c_map, 100000);
    hal_i2c_unlock();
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

    /* Keep GPIO 53/54 attached to M5.Ex_I2C (Port A) without ADC mux or pinMode disruption */
    s_grove_i2c_active       = true;
    s_exp.grove_gpio53_level  = true;
    s_exp.grove_gpio54_level  = true;
    s_exp.grove_gpio53_adc_mv = 3300;
    s_exp.grove_gpio54_adc_mv = 3300;
    strncpy(s_exp.usb_status_str, "USB-A 5V VBUS Standby", sizeof(s_exp.usb_status_str) - 1);

    /* Enable Grove 5V rail by default; keep USB-A 5V off */
    tab5_ext_set_5v(true);
    tab5_usb_host_set_5v(false);

    /* Configure SIT3088 RS-485 Direction Enable (GPIO 34) LOW (receive/idle) */
    pinMode(34, OUTPUT);
    digitalWrite(34, LOW);

    hal_i2c_lock();
    refresh_power_telemetry();
    refresh_rtc_time();
    if (s_rtc.available) {
        M5.Rtc.setSystemTimeFromRtc();
    }
    hal_i2c_unlock();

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
}

extern "C" const tab5_power_state_t* tab5_power_get_state(void) {
    static tab5_power_state_t s_snapshot[2];
    const int core = xPortGetCoreID() & 1;
    portENTER_CRITICAL(&s_pwr_mux);
    s_snapshot[core] = s_power;
    portEXIT_CRITICAL(&s_pwr_mux);
    return &s_snapshot[core];
}

extern "C" void tab5_power_set_charging(bool enable) {
    portENTER_CRITICAL(&s_pwr_mux);
    s_power.charge_enabled = enable;
    portEXIT_CRITICAL(&s_pwr_mux);
    hal_i2c_lock();
    M5.Power.setBatteryCharge(enable);
    refresh_power_telemetry();
    hal_i2c_unlock();
}

extern "C" const tab5_rtc_time_t* tab5_rtc_get_time(void) {
    static tab5_rtc_time_t s_snapshot[2];
    const int core = xPortGetCoreID() & 1;
    portENTER_CRITICAL(&s_pwr_mux);
    s_snapshot[core] = s_rtc;
    portEXIT_CRITICAL(&s_pwr_mux);
    return &s_snapshot[core];
}

extern "C" bool tab5_rtc_set_time(const tab5_rtc_time_t* new_time) {
    if (!new_time || !valid_calendar_date(new_time->year, new_time->month, new_time->day) ||
        new_time->hour > 23 || new_time->minute > 59 || new_time->second > 59) {
        return false;
    }
    bool ok = false;
    hal_i2c_lock();
    if (M5.Rtc.isEnabled()) {
        m5::rtc_date_t d((int16_t)new_time->year, (int8_t)new_time->month, (int8_t)new_time->day, -1);
        m5::rtc_time_t t((int8_t)new_time->hour, (int8_t)new_time->minute, (int8_t)new_time->second);
        // Clear only VLF after the user sets the clock. Other flag bits clear on zero.
        ok = M5.Rtc.setDateTime(&d, &t) && M5.In_I2C.writeRegister8(0x32, 0x1D, 0xFD, 400000);
        if (ok) {
            M5.Rtc.setSystemTimeFromRtc();
        }
        refresh_rtc_time();
        portENTER_CRITICAL(&s_pwr_mux);
        ok = ok && s_rtc.available;
        portEXIT_CRITICAL(&s_pwr_mux);
    }
    hal_i2c_unlock();
    return ok;
}

extern "C" const tab5_storage_state_t* tab5_storage_get_state(void) {
    static tab5_storage_state_t s_snapshot[2];
    const int core = xPortGetCoreID() & 1;
    portENTER_CRITICAL(&s_pwr_mux);
    s_snapshot[core] = s_storage;
    portEXIT_CRITICAL(&s_pwr_mux);
    return &s_snapshot[core];
}

extern "C" const tab5_expansion_state_t* tab5_expansion_get_state(void) {
    return &s_exp;
}

extern "C" bool tab5_usb_host_set_5v(bool enable) {
    hal_i2c_lock();
    const bool ok = M5.Power.setExtOutput(enable, m5::ext_USB);
    hal_i2c_unlock();
    if (!ok) return false;
    s_exp.usb_host_5v_enabled = enable;
    snprintf(s_exp.usb_status_str, sizeof(s_exp.usb_status_str),
             enable ? "USB-A 5V VBUS ON (Ready)" : "USB-A 5V VBUS Standby");
    return true;
}

extern "C" void tab5_ext_set_5v(bool enable) {
    s_exp.ext_5v_enabled = enable;
    hal_i2c_lock();
    M5.Power.setExtOutput(enable, m5::ext_PA);
    hal_i2c_unlock();
}

extern "C" void tab5_grove_set_pin_mode(uint8_t gpio_53_or_54, bool is_output) {
    if (s_grove_i2c_active || (gpio_53_or_54 != 53 && gpio_53_or_54 != 54)) return;
    pinMode(gpio_53_or_54, is_output ? OUTPUT : INPUT_PULLUP);
}

extern "C" void tab5_grove_write_pin(uint8_t gpio_53_or_54, bool high) {
    if (s_grove_i2c_active || (gpio_53_or_54 != 53 && gpio_53_or_54 != 54)) return;
    pinMode(gpio_53_or_54, OUTPUT);
    digitalWrite(gpio_53_or_54, high ? HIGH : LOW);
}

extern "C" bool tab5_grove_toggle_pin(uint8_t gpio_53_or_54) {
    (void)gpio_53_or_54;
    return false;
}

extern "C" bool tab5_grove_read_pin(uint8_t gpio_53_or_54) {
    (void)gpio_53_or_54;
    return true;
}

extern "C" void tab5_rs485_send_ping(const char* message) {
    (void)message;
}
