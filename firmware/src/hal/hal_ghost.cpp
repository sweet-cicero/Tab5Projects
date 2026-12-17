/**
 * @file hal_ghost.cpp
 * @brief M5Stack Tab5 Ghost-Hunter Combined Paranormal Sensor Fusion & Grove Port A Suite (Core 0)
 *
 * Features:
 *  1. 66 Hz High-Pass ±2g Micro-Vibration Seismograph (mg / 0.001g footsteps & knocks from Bosch BMI270),
 *     BMI270 die temperature delta tracker, ESP32-C6 2.4 GHz Wi-Fi per-BSSID multipath RF shadow/disturbance meter,
 *     INA226 "Paranormal Battery Drain" mW surge tracker, 0..100 PKE Score & 5-Segment K-II LED level.
 *  2. Dedicated Core-0 Grove Port A (`M5.Ex_I2C`: SDA=GPIO53, SCL=GPIO54, +5V via PI4IOE1 P2)
 *     1 Hz hot-plug I2C auto-detector with WHO_AM_I register verification & live drivers for:
 *       - EMF Milligauss Magnetometers: BMM150 (0x13) & MMC5603NJ (0x30) + Earth-field Tare + Capture Emf log
 *       - Cold-Spot Thermal & ENV-IV:   MLX90640 32x24 IR (0x33), MLX90614 NCIR (0x5A @ 100 kHz), SHT40 (0x44)
 *       - 4m Hallway Laser Tripwire:    VL53L0X / VL53L1X ToF (0x29) + Auto-Alarm & Trap-Cam Auto-Snap!
 *  3. Bench sim stays off by default. Only live Port A readings go to Capture.
 */

#include "hal_internal.h"
#include "grove_thermal.h"
#include "tab5_capture.h"
#include "grove_tof.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <math.h>
#include <string.h>

static tab5_ghost_sensors_t     s_ghost;
static portMUX_TYPE             s_ghost_mux   = portMUX_INITIALIZER_UNLOCKED;

static tab5_grove_ghost_state_t s_grove_public;
static SemaphoreHandle_t        s_grove_mutex = nullptr;
static uint32_t                 s_grove_cmd_gen = 0;

/* High-pass BMI270 gravity baseline (updated at 66 Hz on Core 0) */
static bool     s_imu_hp_seeded    = false;
static float    s_grav_lp_x        = 0.0f;
static float    s_grav_lp_y        = 0.0f;
static float    s_grav_lp_z        = -1.0f;

/* Room baselines for Temp, Power Drain & 2.4 GHz RF Multipath Shadowing */
static bool     s_baselines_seeded = false;
static bool     s_rf_auto_seeded   = false;
static float    s_base_imu_temp_c  = 28.0f;
static float    s_base_power_mw    = 1200.0f;

static rfbase::Baseline s_wifi_base;      /* Locked per-BSSID Wi-Fi snapshot */
static rfbase::Baseline s_ble_base;       /* Locked per-MAC BLE snapshot */
static bool             s_wifi_pending = false; /* Locked before the first real Wi-Fi scan */
static bool             s_ble_pending  = false; /* Locked before the first real BLE scan */

/* Tilt-invariant scalar EMF Earth-field magnitude Tare (uT) */
static constexpr float kSimEarthFieldUt = 45.6f;
static float         s_tare_mag_ut      = kSimEarthFieldUt;
static volatile bool s_want_emf_tare    = false;

/* Interactive Test-Spike & User Override Flags */
static volatile uint32_t s_sim_spike_start_ms = 0;
static volatile bool     s_sim_spike_active   = false;
static volatile bool     s_user_forced_sim    = false;
static uint32_t          s_last_breach_ms     = 0;

/* Verified live Grove sensor presence flags on M5.Ex_I2C (GPIO 53=SDA, GPIO 54=SCL) */
static bool     s_has_bmm150_0x13   = false;
static bool     s_has_mmc5603_0x30  = false;
static bool     s_has_mlx90640_0x33 = false;
static bool     s_has_mlx90614_0x5a = false;
static bool     s_has_sht40_0x44    = false;

/* Cached 1 Hz SHT40 ambient temp/humidity so 25 Hz thermal polling never stalls 10 ms per tick */
static uint32_t s_last_sht40_ms     = 0;
static float    s_sht40_temp_c      = NAN;
static float    s_sht40_humidity    = NAN;

static constexpr uint32_t GROVE_I2C_HZ = 400000u;
static GroveTof<m5::I2C_Class> s_tof(m5::Ex_I2C, GROVE_I2C_HZ);

static void lock_grove(void) {
    if (s_grove_mutex) xSemaphoreTake(s_grove_mutex, portMAX_DELAY);
}

static void unlock_grove(void) {
    if (s_grove_mutex) xSemaphoreGive(s_grove_mutex);
}

static void disarm_tripwire_state(tab5_grove_ghost_state_t& g) {
    g.tripwire_breached = false;
    g.tripwire_armed    = false;
    g.tof_baseline_mm   = 0u;
}

static bool probe_grove_tof(bool ack, tab5_grove_ghost_state_t& g) {
    const auto previous = s_tof.model();
    const auto model = s_tof.probe(ack);
    if (!g.sim_enabled && previous != model) {
        g.tof_distance_mm = 0;
        disarm_tripwire_state(g);
    }
    return model != decltype(s_tof)::None;
}

/* Fast, quiet register helpers via M5Unified's native Ex_I2C (Port A GPIO 53/54) */
static bool ex_i2c_write8(uint8_t addr, uint8_t reg, uint8_t val) {
    return M5.Ex_I2C.writeRegister8(addr, reg, val, GROVE_I2C_HZ);
}

static bool ex_i2c_read_regs(uint8_t addr, uint8_t reg, uint8_t* out, size_t len) {
    return M5.Ex_I2C.readRegister(addr, reg, out, len, GROVE_I2C_HZ);
}

static bool ex_i2c_raw_cmd_read(uint8_t addr, uint8_t cmd, uint32_t wait_ms, uint8_t* out, size_t len) {
    if (!M5.Ex_I2C.start(addr, false, GROVE_I2C_HZ)) {
        return false;
    }
    bool wok = M5.Ex_I2C.write(&cmd, 1);
    M5.Ex_I2C.stop();
    if (!wok) {
        return false;
    }
    if (wait_ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
    }
    if (!M5.Ex_I2C.start(addr, true, GROVE_I2C_HZ)) {
        return false;
    }
    bool rok = M5.Ex_I2C.read(out, len, true);
    M5.Ex_I2C.stop();
    return rok;
}

/* Lightweight 6-address-only Hot-Plug Probe (<0.3 ms total CPU on Core 0, NEVER scans 120 addresses!).
 * While 100 kHz SMBus U028 (MLX90614 @ 0x5A) is active, only verify 0x5A at 100 kHz to avoid 400 kHz bus glitches. */
static uint8_t probe_verified_grove_port_a(tab5_grove_ghost_state_t& g) {
    if (s_has_mlx90614_0x5a && !s_has_mlx90640_0x33 && !s_has_bmm150_0x13 &&
        !s_has_mmc5603_0x30 && !s_has_sht40_0x44 && s_tof.model() == decltype(s_tof)::None) {
        if (M5.Ex_I2C.scanID(0x5A, NCIR_I2C_HZ) && isfinite(ncir_temperature(NCIR_AMBIENT))) {
            return 0x02u;
        }
        s_has_mlx90614_0x5a = false;
    }

    static const uint8_t kTargetAddrs[6] = { 0x13, 0x30, 0x33, 0x5A, 0x44, 0x29 };
    bool ack_6[6] = { false, false, false, false, false, false };
    int  any_ack  = 0;

    /* Probe 100 kHz SMBus 0x5A first; if it responds with valid PEC temperature, skip 400 kHz probes! */
    ack_6[3] = M5.Ex_I2C.scanID(0x5A, NCIR_I2C_HZ);
    if (ack_6[3] && isfinite(ncir_temperature(NCIR_AMBIENT))) {
        s_has_mlx90614_0x5a = true;
        s_has_bmm150_0x13 = s_has_mmc5603_0x30 = s_has_mlx90640_0x33 = s_has_sht40_0x44 = false;
        thermal_reset();
        probe_grove_tof(false, g);
        return 0x02u;
    }

    for (int i = 0; i < 6; ++i) {
        if (i == 3) continue;
        ack_6[i] = M5.Ex_I2C.scanID(kTargetAddrs[i], GROVE_I2C_HZ);
        if (ack_6[i]) any_ack++;
    }
    /* Empty port (0 ACKs) or floating/shorted bus (all distinct chips ACKing at once) -> fast exit! */
    if (any_ack == 0 || any_ack >= 5) {
        s_has_bmm150_0x13 = s_has_mmc5603_0x30 = false;
        s_has_mlx90640_0x33 = s_has_mlx90614_0x5a = s_has_sht40_0x44 = false;
        s_sht40_temp_c = s_sht40_humidity = NAN;
        thermal_reset();
        probe_grove_tof(false, g);
        return 0;
    }

    uint8_t mask = 0;

    /* 1. MMC5603NJ (0x30): Product ID reg 0x39 == 0x10 */
    s_has_mmc5603_0x30 = false;
    if (ack_6[1]) {
        uint8_t pid = 0;
        if (ex_i2c_read_regs(0x30, 0x39, &pid, 1) && pid == 0x10u) {
            s_has_mmc5603_0x30 = true;
            mask |= 0x01u;
        }
    }

    /* 2. BMM150 (0x13): wake 0x4B=0x01, Chip ID reg 0x40 == 0x32 */
    s_has_bmm150_0x13 = false;
    if (ack_6[0]) {
        ex_i2c_write8(0x13, 0x4B, 0x01);
        vTaskDelay(pdMS_TO_TICKS(3));
        uint8_t cid = 0;
        if (ex_i2c_read_regs(0x13, 0x40, &cid, 1) && cid == 0x32u) {
            ex_i2c_write8(0x13, 0x4C, 0x00);
            s_has_bmm150_0x13 = true;
            mask |= 0x01u;
        }
    }

    /* 3. SHT40 ENV-IV (0x44): Read Serial Number cmd 0x89 -> 6 non-trivial bytes */
    s_has_sht40_0x44 = false;
    if (ack_6[4]) {
        uint8_t sn[6] = {0};
        if (ex_i2c_raw_cmd_read(0x44, 0x89, 2, sn, 6)) {
            uint16_t w0 = ((uint16_t)sn[0] << 8) | sn[1];
            if (w0 != 0x0000u && w0 != 0xFFFFu) {
                s_has_sht40_0x44 = true;
                mask |= 0x02u;
            }
        }
    }
    if (!s_has_sht40_0x44) {
        s_sht40_temp_c = s_sht40_humidity = NAN;
    }

    s_has_mlx90614_0x5a = false;
    s_has_mlx90640_0x33 = ack_6[2] && thermal_probe();
    if (!s_has_mlx90640_0x33) thermal_reset();
    if (s_has_mlx90640_0x33) mask |= 0x02u;

    if (probe_grove_tof(ack_6[5], g)) mask |= 0x04u;

    return mask;
}

static bool read_live_grove_emf(tab5_grove_ghost_state_t& g) {
    if (s_has_mmc5603_0x30) {
        if (ex_i2c_write8(0x30, 0x1B, 0x21)) {
            vTaskDelay(pdMS_TO_TICKS(7));
            uint8_t raw[6];
            if (ex_i2c_read_regs(0x30, 0x00, raw, 6)) {
                int32_t rx = ((int32_t)raw[0] << 8) | raw[1];
                int32_t ry = ((int32_t)raw[2] << 8) | raw[3];
                int32_t rz = ((int32_t)raw[4] << 8) | raw[5];
                g.emf_bx_ut = ((float)(rx - 32768)) / 10.24f;
                g.emf_by_ut = ((float)(ry - 32768)) / 10.24f;
                g.emf_bz_ut = ((float)(rz - 32768)) / 10.24f;
                return true;
            }
        }
    }
    if (s_has_bmm150_0x13) {
        uint8_t raw[6];
        if (ex_i2c_read_regs(0x13, 0x42, raw, 6)) {
            int16_t rx = (int16_t)((((int16_t)(int8_t)raw[1]) << 5) | (raw[0] >> 3));
            int16_t ry = (int16_t)((((int16_t)(int8_t)raw[3]) << 5) | (raw[2] >> 3));
            int16_t rz = (int16_t)((((int16_t)(int8_t)raw[5]) << 7) | (raw[4] >> 1));
            g.emf_bx_ut = (float)rx * 0.3f;
            g.emf_by_ut = (float)ry * 0.3f;
            g.emf_bz_ut = (float)rz * 0.3f;
            return true;
        }
    }
    return false;
}

static void clear_thermal_readings(tab5_grove_ghost_state_t& g) {
    g.thermal_grid_valid = false;
    g.ncir_connected = false;
    g.ambient_temp_c = NAN;
    g.spot_temp_c = NAN;
    g.humidity_pct = NAN;
    g.cold_drop_c = 0;
    g.cold_spot_alert = false;
}

static void read_live_grove_thermal(tab5_grove_ghost_state_t& g, uint32_t now) {
    if (s_has_sht40_0x44 && (!s_last_sht40_ms || (now - s_last_sht40_ms) >= 1000u)) {
        s_last_sht40_ms = now;
        uint8_t d[6];
        if (ex_i2c_raw_cmd_read(0x44, 0xFD, 10, d, 6)) {
            uint16_t t_raw  = ((uint16_t)d[0] << 8) | d[1];
            uint16_t rh_raw = ((uint16_t)d[3] << 8) | d[4];
            s_sht40_temp_c   = -45.0f + 175.0f * ((float)t_raw / 65535.0f);
            s_sht40_humidity = fminf(100.0f, fmaxf(0.0f, -6.0f + 125.0f * rh_raw / 65535.0f));
            capture::measure({{capture::Ambient, s_sht40_temp_c * 10}, {capture::Humidity, s_sht40_humidity * 10}});
        }
    }
    g.humidity_pct   = s_has_sht40_0x44 ? s_sht40_humidity : NAN;
    g.ncir_connected = s_has_mlx90614_0x5a;
    float warm = NAN;
    g.thermal_grid_valid = s_has_mlx90640_0x33 && thermal_read_grid(g, now, &warm);
    if (g.thermal_grid_valid) {
        if (isfinite(warm)) {
            capture::port(capture::Thermal, g.spot_temp_c, warm);
            capture::measure({{capture::Ambient, g.ambient_temp_c * 10}});
        }
        return;
    }
    g.ambient_temp_c = s_has_mlx90614_0x5a ? ncir_temperature(NCIR_AMBIENT) : s_sht40_temp_c;
    g.spot_temp_c    = s_has_mlx90614_0x5a ? ncir_temperature(NCIR_OBJECT)  : NAN;
    if (g.ncir_connected) capture::measure({{capture::Ambient, g.ambient_temp_c * 10}});
    if (isfinite(g.spot_temp_c)) capture::port(capture::Ncir, g.spot_temp_c);
}

static void read_live_grove_tof_0x29(tab5_grove_ghost_state_t& g, uint32_t now) {
    if (!s_tof.poll(now)) {
        g.detected_i2c_mask &= ~0x04u;
        g.live_hw_connected = g.detected_i2c_mask != 0;
        if (!g.sim_enabled) disarm_tripwire_state(g);
    }
    if (!g.sim_enabled) {
        g.tof_distance_mm = s_tof.distance();
        if (s_tof.measured(now)) capture::port(capture::Distance, s_tof.distance());
    }
}

/* Update realistic Bench-Sim waveforms with exact SO(3) constant-magnitude Earth field (zero tilt error!) */
static void update_grove_bench_simulation(tab5_grove_ghost_state_t& g, uint32_t now_ms, float spike_env) {
    if (!g.sim_enabled) return;
    const tab5_imu_state_t* imu = tab5_imu_get_state();
    float t = (float)now_ms * 0.001f;
    float pitch_r = (imu ? imu->pitch_deg : 0.0f) * 0.0174533f;
    float roll_r  = (imu ? imu->roll_deg  : 0.0f) * 0.0174533f;

    /* 1. Exact SO(3) rotation of constant 45.6 uT Earth magnetic vector + scalar anomaly spike */
    const float cp = cosf(pitch_r), sp = sinf(pitch_r);
    const float cr = cosf(roll_r),  sr = sinf(roll_r);
    const float ex0 =  0.4714045f;
    const float ey0 = -0.1798256f;
    const float ez0 =  0.8633984f;
    const float ex1 =  ex0 * cp + ez0 * sp;
    const float ey1 =  ey0;
    const float ez1 = -ex0 * sp + ez0 * cp;
    const float ux  =  ex1;
    const float uy  =  ey1 * cr - ez1 * sr;
    const float uz  =  ey1 * sr + ez1 * cr;

    const float anom_ut = spike_env * 7.6f + 0.06f * sinf(t * 2.1f);
    const float mag_ut  = kSimEarthFieldUt + anom_ut;
    g.emf_bx_ut = ux * mag_ut;
    g.emf_by_ut = uy * mag_ut;
    g.emf_bz_ut = uz * mag_ut;

    /* 2. Simulated 32x24 Cold-Spot IR Array + ENV-IV Ambient Temp/Humidity */
    float amb = 22.4f + 0.08f * sinf(t * 0.25f);
    g.ambient_temp_c = amb;
    g.humidity_pct   = 46.5f + 1.2f * sinf(t * 0.19f) + spike_env * 6.5f;

    float cx = 15.5f + 7.5f * sinf(t * 0.65f);
    float cy = 11.5f + 5.0f * cosf(t * 0.52f);
    float cold_depth = 0.85f + spike_env * 7.6f;
    float warm_cx = 23.0f + 3.0f * cosf(t * 0.31f);
    float warm_cy = 14.0f + 2.5f * sinf(t * 0.37f);

    float min_spot = amb;
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 32; ++x) {
            float dx = ((float)x - cx) * 0.22f;
            float dy = ((float)y - cy) * 0.25f;
            float cold_pocket = cold_depth * expf(-(dx * dx + dy * dy));

            float wx = ((float)x - warm_cx) * 0.24f;
            float wy = ((float)y - warm_cy) * 0.24f;
            float warm_glow = 1.6f * expf(-(wx * wx + wy * wy));

            float ripple = 0.16f * sinf((float)x * 0.5f + t * 1.9f) * cosf((float)y * 0.5f - t * 1.4f);
            float cell_t = amb - cold_pocket + warm_glow + ripple;
            g.thermal_grid_c[y * 32 + x] = cell_t;
            if (cell_t < min_spot) {
                min_spot = cell_t;
            }
        }
    }
    g.spot_temp_c = min_spot;
    g.ncir_connected = false;
    g.thermal_grid_valid = true;

    /* 3. Simulated 4m Hallway Laser Tripwire (breaches beam down to ~540 mm on TEST SPIKE!) */
    float base_mm = (g.tof_baseline_mm >= 400u) ? (float)g.tof_baseline_mm : 2460.0f;
    float jitter  = 14.0f * sinf(t * 3.8f) + 7.0f * cosf(t * 8.3f);
    float cur_mm  = base_mm + jitter;
    if (spike_env > 0.32f) {
        cur_mm = 540.0f + 160.0f * (1.0f - spike_env);
    }
    if (cur_mm < 60.0f)   cur_mm = 60.0f;
    if (cur_mm > 4000.0f) cur_mm = 4000.0f;
    g.tof_distance_mm = (uint16_t)cur_mm;
}

static void clear_unplugged_grove_state(tab5_grove_ghost_state_t& g) {
    // A camera frame remains valid between subpages.
    if (!(g.detected_i2c_mask & 2u)) clear_thermal_readings(g);
    g.emf_bx_ut    = 0.0f;
    g.emf_by_ut    = 0.0f;
    g.emf_bz_ut    = 0.0f;
    g.emf_mag_ut   = 0.0f;
    g.emf_delta_mg = 0.0f;
}

/* --------------------------------------------------------------------------
 * Independent, truly-locked Wi-Fi (per BSSID) + BLE (per MAC) baselines.
 * s_wifi_base / s_ble_base are written ONLY by lock_rf_baselines_locked() (Lock baseline,
 * first-scan auto seed, first BLE scan after a lock) and cleared by Reset baseline -- the
 * 25 Hz fusion loop only reads them.
 * -------------------------------------------------------------------------- */
static constexpr float  kWifiAllowanceDb = 4.5f;  /* Normal indoor Wi-Fi beacon jitter */
static constexpr int8_t kWifiFloorDbm    = -80;   /* Ignore weak far-away routers for the mean */
static constexpr float  kBleAllowanceDb  = 6.0f;  /* BLE hops 3 adv channels -> more jitter */
static constexpr int8_t kBleFloorDbm     = -85;

static uint8_t wifi_samples(const tab5_wireless_state_t* wls, rfbase::Sample out[TAB5_MAX_WIFI_NETWORKS]) {
    if (!wls || wls->using_fallback_demo) return 0;
    uint8_t n = 0;
    for (uint8_t i = 0; i < wls->wifi_count && i < TAB5_MAX_WIFI_NETWORKS; ++i) {
        const tab5_wifi_ap_t& ap = wls->wifi_list[i];
        out[n++] = {ap.bssid_key ? ap.bssid_key : rfbase::text_key(ap.ssid, ap.channel), ap.rssi, ap.ssid};
    }
    return n;
}

static uint8_t ble_samples(const tab5_wireless_state_t* wls, rfbase::Sample out[TAB5_MAX_BLE_DEVICES]) {
    if (!wls || !wls->ble_available) return 0;
    uint8_t n = 0;
    for (uint8_t i = 0; i < wls->ble_count && i < TAB5_MAX_BLE_DEVICES; ++i) {
        const tab5_ble_dev_t& d = wls->ble_list[i];
        out[n++] = {rfbase::ble_key(d.mac, d.name), d.rssi, d.name};
    }
    return n;
}

static bool wifi_ready_for_lock(const tab5_wireless_state_t* wls) {
    return wls && !wls->using_fallback_demo && wls->wifi_count > 0 && wls->wifi_generation > 0u;
}

static bool ble_ready_for_lock(const tab5_wireless_state_t* wls) {
    return wls && wls->ble_available && wls->ble_generation > 0u;
}

/* Must be called inside s_ghost_mux. Locks every radio that has real data; a radio without data
 * yet is marked pending and seeds exactly once from its first real scan. */
static void lock_rf_baselines_locked(const tab5_wireless_state_t* wls) {
    rfbase::Sample ws[TAB5_MAX_WIFI_NETWORKS];
    rfbase::Sample bs[TAB5_MAX_BLE_DEVICES];
    rfbase::clear(s_wifi_base);
    rfbase::clear(s_ble_base);
    s_wifi_pending = !wifi_ready_for_lock(wls);
    s_ble_pending  = !ble_ready_for_lock(wls);
    if (!s_wifi_pending) rfbase::lock(s_wifi_base, ws, wifi_samples(wls, ws));
    if (!s_ble_pending)  rfbase::lock(s_ble_base, bs, ble_samples(wls, bs));
    s_ghost.wifi_baseline_locked = s_wifi_base.locked;
    s_ghost.ble_baseline_locked  = s_ble_base.locked;
    s_ghost.rf_baseline_locked   = s_wifi_base.locked || s_ble_base.locked;
    if (!s_ghost.rf_baseline_locked) s_wifi_pending = s_ble_pending = false;
    s_rf_auto_seeded = true;
}

static void clear_rf_baselines_locked(void) {
    rfbase::clear(s_wifi_base);
    rfbase::clear(s_ble_base);
    s_wifi_pending = s_ble_pending = false;
    s_ghost.rf_baseline_locked   = false;
    s_ghost.wifi_baseline_locked = false;
    s_ghost.ble_baseline_locked  = false;
    s_ghost.wifi_disturbance_db  = 0.0f;
    s_ghost.ble_disturbance_db   = 0.0f;
    s_ghost.rf_disturbance_db    = 0.0f;
    s_ghost.wifi_new_count       = 0;
    s_ghost.ble_new_count        = 0;
    s_ghost.wifi_top_mover[0]    = '\0';
    s_ghost.ble_top_mover[0]     = '\0';
    s_ghost.wifi_top_delta_db    = 0;
    s_ghost.ble_top_delta_db     = 0;
}

struct RfFusion {
    rfbase::Result wifi, ble;
    bool wifi_locked, ble_locked;
    bool wifi_empty, ble_empty;
};

/* 25 Hz: seed pending/auto baselines once, then compare scans against the locked copies. */
static RfFusion fuse_rf(const tab5_wireless_state_t* wls) {
    RfFusion f;
    memset(&f, 0, sizeof(f));
    rfbase::Sample ws[TAB5_MAX_WIFI_NETWORKS];
    rfbase::Sample bs[TAB5_MAX_BLE_DEVICES];
    const uint8_t wn = wifi_samples(wls, ws);
    const uint8_t bn = ble_samples(wls, bs);
    static rfbase::Baseline wifi_copy, ble_copy;

    portENTER_CRITICAL(&s_ghost_mux);
    if (!s_rf_auto_seeded && !s_ghost.rf_baseline_locked && wifi_ready_for_lock(wls)) {
        lock_rf_baselines_locked(wls); /* First real scan after boot: auto-seed both radios */
    }
    if (s_ghost.rf_baseline_locked && s_wifi_pending && wifi_ready_for_lock(wls)) {
        rfbase::lock(s_wifi_base, ws, wn);
        s_wifi_pending = false;
    }
    if (s_ghost.rf_baseline_locked && s_ble_pending && ble_ready_for_lock(wls)) {
        rfbase::lock(s_ble_base, bs, bn);
        s_ble_pending = false;
    }
    s_ghost.wifi_baseline_locked = s_wifi_base.locked;
    s_ghost.ble_baseline_locked  = s_ble_base.locked;
    wifi_copy = s_wifi_base; /* Evaluate outside the spinlock (snprintf) */
    ble_copy  = s_ble_base;
    portEXIT_CRITICAL(&s_ghost_mux);

    f.wifi_locked = wifi_copy.locked;
    f.ble_locked  = ble_copy.locked;
    f.wifi = rfbase::evaluate(wifi_copy, ws, wn, kWifiAllowanceDb, kWifiFloorDbm);
    f.ble  = rfbase::evaluate(ble_copy, bs, bn, kBleAllowanceDb, kBleFloorDbm);
    /* Every locked room device vanished -> small honest non-zero change */
    f.wifi_empty = f.wifi_locked && wifi_copy.count > 0 && f.wifi.matched == 0 && wn > 0;
    f.ble_empty  = f.ble_locked && ble_copy.count > 0 && f.ble.matched == 0;
    return f;
}

/* Called at 66 Hz from Core-0 input_poll_task right after hal_imu_update() */
void hal_ghost_fast_imu_hook(void) {
    const tab5_imu_state_t* imu = tab5_imu_get_state();
    if (!imu) return;

    if (!s_imu_hp_seeded) {
        s_grav_lp_x     = imu->accel_x;
        s_grav_lp_y     = imu->accel_y;
        s_grav_lp_z     = imu->accel_z;
        s_imu_hp_seeded = true;
    }

    /* High-pass filter subtracting gravity vector so footsteps & floor creaks resolve down to 1 mg! */
    s_grav_lp_x = s_grav_lp_x * 0.90f + imu->accel_x * 0.10f;
    s_grav_lp_y = s_grav_lp_y * 0.90f + imu->accel_y * 0.10f;
    s_grav_lp_z = s_grav_lp_z * 0.90f + imu->accel_z * 0.10f;

    float dx = imu->accel_x - s_grav_lp_x;
    float dy = imu->accel_y - s_grav_lp_y;
    float dz = imu->accel_z - s_grav_lp_z;
    float raw_mg = sqrtf(dx * dx + dy * dy + dz * dz) * 1000.0f;

    /* Subtract tiny MEMS resting noise floor (~3.2 mg) */
    float clean_mg = (raw_mg > 3.2f) ? (raw_mg - 3.2f) : (raw_mg * 0.25f);
    if (s_sim_spike_active) {
        uint32_t el = millis() - s_sim_spike_start_ms;
        if (el < 3200u) {
            float env = 1.0f - ((float)el / 3200.0f);
            clean_mg += env * 185.0f * (0.5f + 0.5f * fabsf(sinf((float)el * 0.025f)));
        }
    }
    if (clean_mg > 2000.0f) clean_mg = 2000.0f;

    portENTER_CRITICAL(&s_ghost_mux);
    if (clean_mg >= s_ghost.vibration_mg) {
        s_ghost.vibration_mg = s_ghost.vibration_mg * 0.35f + clean_mg * 0.65f;
    } else {
        s_ghost.vibration_mg = s_ghost.vibration_mg * 0.82f + clean_mg * 0.18f;
    }

    if (s_ghost.vibration_mg >= s_ghost.peak_vibration_mg) {
        s_ghost.peak_vibration_mg = s_ghost.vibration_mg;
    } else {
        s_ghost.peak_vibration_mg *= 0.994f;
    }
    portEXIT_CRITICAL(&s_ghost_mux);
}

static void ghost_worker_task(void* arg) {
    (void)arg;
    static tab5_grove_ghost_state_t work;
    static tab5_wireless_state_t    wls;
    uint32_t last_i2c_scan_ms = 0;
    hal_power_set_grove_i2c_active(true);
    // M5Unified assigns the Port A pins but skips bus startup with the internal RTC and IMU.
    bool busReady = M5.Ex_I2C.begin();

    while (true) {
        const uint32_t now = millis();

        lock_grove();
        const uint32_t gen = s_grove_cmd_gen;
        work = s_grove_public;
        unlock_grove();

        /* 1. 1 Hz Grove Port A Hot-Plug I2C Auto-Detect via M5.Ex_I2C (0 error log spam!) */
        if ((now - last_i2c_scan_ms) >= 1000u) {
            last_i2c_scan_ms = now;
            if (!busReady) busReady = M5.Ex_I2C.begin();
            const uint8_t mask = busReady ? probe_verified_grove_port_a(work) : 0;

            bool prev_conn = work.live_hw_connected;
            work.detected_i2c_mask = mask;
            work.live_hw_connected = (mask != 0u);

            if (work.live_hw_connected && !prev_conn) {
                if (!s_user_forced_sim) {
                    work.sim_enabled = false;
                    if (mask & 0x01u)      work.active_module = TAB5_GROVE_MODULE_EMF;
                    else if (mask & 0x02u) work.active_module = TAB5_GROVE_MODULE_THERMAL;
                    else if (mask & 0x04u) work.active_module = TAB5_GROVE_MODULE_TRIPWIRE;
                }
                if (mask & 0x01u) {
                    s_want_emf_tare = true;
                }
            }
        }

        /* 2. Compute Test-Spike decay envelope (3.5s duration when user explicitly taps TEST SPIKE!) */
        float spike_env = 0.0f;
        if (s_sim_spike_active) {
            uint32_t el = now - s_sim_spike_start_ms;
            if (el < 3500u) {
                float u = (float)el / 3500.0f;
                spike_env = (u < 0.12f) ? (u / 0.12f) : (1.0f - ((u - 0.12f) / 0.88f));
                if (spike_env < 0.0f) spike_env = 0.0f;
            } else {
                s_sim_spike_active = false;
            }
        }

        const tab5_imu_state_t*   imu = tab5_imu_get_state();
        const tab5_power_state_t* pwr = tab5_power_get_state();
        const tab5_evp_state_t*   evp = tab5_evp_get_state();
        tab5_wireless_copy_state(&wls);

        /* 3. Use simulated readings only while Bench sim is on. */
        if (work.detected_i2c_mask & 0x04u) read_live_grove_tof_0x29(work, now);
        const bool grove_active = work.live_hw_connected || work.sim_enabled;
        bool trigger_breach_fx = false;

        if (!grove_active) {
            clear_unplugged_grove_state(work);
        } else {
            if (work.sim_enabled) {
                thermal_reset();
                update_grove_bench_simulation(work, now, spike_env);
            } else {
                clear_unplugged_grove_state(work);
            }
            bool hasField = work.sim_enabled;
            if (!work.sim_enabled && work.live_hw_connected) {
                uint8_t mask = work.detected_i2c_mask;
                if (mask & 0x01u) hasField = read_live_grove_emf(work);
                if (mask & 0x02u) read_live_grove_thermal(work, now);
            }

            /* Tilt-invariant scalar EMF magnitude & tare delta (1 uT == 10.0 mG) */
            work.emf_mag_ut = sqrtf(work.emf_bx_ut * work.emf_bx_ut +
                                    work.emf_by_ut * work.emf_by_ut +
                                    work.emf_bz_ut * work.emf_bz_ut);
            if (hasField && s_want_emf_tare) {
                s_want_emf_tare = false;
                s_tare_mag_ut   = work.emf_mag_ut;
            }
            work.emf_delta_mg = hasField ? fabsf(work.emf_mag_ut - s_tare_mag_ut) * 10.0f : 0.0f;

            /* Feed real live Port A EMF readings into Capture (never Bench Sim!) */
            if (!work.sim_enabled && (work.detected_i2c_mask & 0x01u) && hasField) {
                capture::port(capture::Emf, work.emf_delta_mg);
                capture::measure({{capture::FieldX, 10 * work.emf_bx_ut}, {capture::FieldY, 10 * work.emf_by_ut},
                                  {capture::FieldZ, 10 * work.emf_bz_ut}});
            }

            /* Cold-Spot Drop & Alert */
            const float drop_c = (isfinite(work.ambient_temp_c) && isfinite(work.spot_temp_c))
                ? fmaxf(0.0f, work.ambient_temp_c - work.spot_temp_c)
                : 0.0f;
            work.cold_drop_c     = drop_c;
            work.cold_spot_alert = (drop_c >= 2.2f);

            // A continuous obstruction counts once. A clear reading permits the next crossing.
            if (!capture::active() && work.tripwire_armed && work.tof_distance_mm) {
                if (!tripwireCrossed(work.tof_baseline_mm, work.tof_distance_mm)) {
                    work.tripwire_breached = false;
                } else if (!work.tripwire_breached &&
                           (!s_last_breach_ms || now - s_last_breach_ms > 2200u)) {
                    s_last_breach_ms = now;
                    work.tripwire_breached = true;
                    work.tripwire_breach_count++;
                    trigger_breach_fx = true;
                }
            }
        }

        bool committed = false;
        lock_grove();
        if (s_grove_cmd_gen == gen) {
            s_grove_public = work;
            committed = true;
        }
        const float emf_delta_mg = s_grove_public.emf_delta_mg;
        const float cold_drop_c  = s_grove_public.cold_drop_c;
        unlock_grove();

        if (committed && trigger_breach_fx) {
            tab5_ghost_play_tripwire_alarm();
            tab5_camera_trigger_evidence_snap("LASER");
        }

        /* 4. Combined Paranormal Telemetry Fusion (100% Real Onboard Sensors + Optional Port A) */
        float cam_mot = tab5_camera_get_motion_score();
        const RfFusion rf = fuse_rf(&wls);
        const float spike_db = spike_env * 16.5f;
        float wifi_db = spike_db;
        if (rf.wifi_locked && wls.wifi_count > 0) {
            wifi_db += rf.wifi_empty ? 0.6f : rf.wifi.disturbance_db;
        }
        float ble_db = wls.ble_available ? spike_db : 0.0f;
        if (wls.ble_available && rf.ble_locked) ble_db += rf.ble_empty ? 0.6f : rf.ble.disturbance_db;
        wifi_db = fminf(wifi_db, 30.0f);
        ble_db  = fminf(ble_db, 30.0f);

        portENTER_CRITICAL(&s_ghost_mux);
        if (!s_baselines_seeded && imu && pwr && now >= 1800u) {
            s_base_imu_temp_c  = imu->temp_c;
            s_base_power_mw    = (pwr->power_mw > 100.0f) ? pwr->power_mw : 1200.0f;
            s_baselines_seeded = true;
        }

        if (imu) {
            s_ghost.imu_temp_c       = imu->temp_c;
            s_ghost.imu_temp_delta_c = (imu->temp_c - s_base_imu_temp_c) - (spike_env * 2.4f);
        }
        if (pwr) {
            float drain = (pwr->power_mw - s_base_power_mw) + (spike_env * 620.0f);
            if (drain < 0.0f) drain = 0.0f;
            s_ghost.batt_drain_spike_mw = s_ghost.batt_drain_spike_mw * 0.70f + drain * 0.30f;
        }

        s_ghost.wifi_disturbance_db = s_ghost.wifi_disturbance_db * 0.65f + wifi_db * 0.35f;
        s_ghost.ble_disturbance_db  = s_ghost.ble_disturbance_db * 0.65f + ble_db * 0.35f;
        s_ghost.rf_disturbance_db   = fmaxf(s_ghost.wifi_disturbance_db, s_ghost.ble_disturbance_db);
        if (s_ghost.wifi_baseline_locked == rf.wifi_locked) {
            s_ghost.wifi_new_count    = rf.wifi.new_count;
            s_ghost.wifi_top_delta_db = rf.wifi.top_delta_db;
            memcpy(s_ghost.wifi_top_mover, rf.wifi.top_mover, sizeof(s_ghost.wifi_top_mover));
        }
        if (s_ghost.ble_baseline_locked == rf.ble_locked) {
            s_ghost.ble_new_count     = rf.ble.new_count;
            s_ghost.ble_top_delta_db  = rf.ble.top_delta_db;
            memcpy(s_ghost.ble_top_mover, rf.ble.top_mover, sizeof(s_ghost.ble_top_mover));
        }

        float c_emf  = (emf_delta_mg > 1.8f) ? ((emf_delta_mg - 1.8f) * 1.20f) : 0.0f;
        float c_vib  = (s_ghost.vibration_mg > 2.8f) ? ((s_ghost.vibration_mg - 2.8f) * 0.68f) : 0.0f;
        float c_rf   = (s_ghost.rf_disturbance_db > 2.6f) ? ((s_ghost.rf_disturbance_db - 2.6f) * 3.4f) : 0.0f;
        float c_evp  = (evp && evp->anomaly_db_delta > 4.0f) ? ((evp->anomaly_db_delta - 4.0f) * 2.3f) : 0.0f;
        float c_mot  = (cam_mot > 7.0f) ? ((cam_mot - 7.0f) * 0.60f) : 0.0f;
        float c_cold = (cold_drop_c > 1.4f) ? ((cold_drop_c - 1.4f) * 9.0f) : 0.0f;

        float raw_pke = 4.5f + c_emf + c_vib + c_rf + c_evp + c_mot + c_cold;
        if (raw_pke > 100.0f) raw_pke = 100.0f;
        if (raw_pke >= s_ghost.pke_index_0_100) {
            s_ghost.pke_index_0_100 = s_ghost.pke_index_0_100 * 0.40f + raw_pke * 0.60f;
        } else {
            s_ghost.pke_index_0_100 = s_ghost.pke_index_0_100 * 0.72f + raw_pke * 0.28f;
        }

        /* Map PKE 0..100 -> Classic 5-LED K-II EMF Bar (1=GREEN Safe .. 5=RED SPIKE!) */
        float p = s_ghost.pke_index_0_100;
        uint8_t kii = 1;
        if (p >= 80.0f)      kii = 5;
        else if (p >= 58.0f) kii = 4;
        else if (p >= 36.0f) kii = 3;
        else if (p >= 17.0f) kii = 2;
        else if (p >= 1.5f)  kii = 1;
        else                 kii = 0;
        s_ghost.kii_level_0_5 = kii;
        portEXIT_CRITICAL(&s_ghost_mux);

        vTaskDelay(pdMS_TO_TICKS(40)); /* 25 Hz fusion cadence on Core 0 */
    }
}

void hal_ghost_init(void) {
    memset(&s_ghost,        0, sizeof(s_ghost));
    memset(&s_grove_public, 0, sizeof(s_grove_public));
    rfbase::clear(s_wifi_base);
    rfbase::clear(s_ble_base);

    s_grove_mutex = xSemaphoreCreateMutex();

    s_ghost.imu_temp_c      = 28.0f;
    s_ghost.kii_level_0_5   = 1;
    s_ghost.pke_index_0_100 = 4.5f;

    /* Default Bench-Sim OFF (`sim_enabled = false`): 100% honest real onboard sensors out of the box! */
    s_grove_public.live_hw_connected = false;
    s_grove_public.sim_enabled       = false;
    s_grove_public.active_module     = TAB5_GROVE_MODULE_EMF;
    s_tare_mag_ut                    = kSimEarthFieldUt;
    clear_unplugged_grove_state(s_grove_public);

    // The Melexis calibration routine needs a 768-float work array on the stack.
    xTaskCreatePinnedToCore(ghost_worker_task, "tab5_ghost", 8192, nullptr, 1, nullptr, 0);
    Serial.println("[TAB5-GHOST] Core-0 PKE Fusion (100% Real Default, Bench-Sim OFF) + Ex_I2C Port A started");
}

/* ==========================================================================
 * Public C APIs Declared in firmware/include/tab5_hal.h
 * ========================================================================== */

extern "C" const tab5_ghost_sensors_t* tab5_ghost_get_sensors(void) {
    static tab5_ghost_sensors_t s_snapshot[2];
    const int core = xPortGetCoreID() & 1;
    portENTER_CRITICAL(&s_ghost_mux);
    s_snapshot[core] = s_ghost;
    portEXIT_CRITICAL(&s_ghost_mux);
    return &s_snapshot[core];
}

extern "C" void tab5_ghost_lock_baselines(void) {
    const tab5_imu_state_t*   imu = tab5_imu_get_state();
    const tab5_power_state_t* pwr = tab5_power_get_state();
    static tab5_wireless_state_t wls_buf[2]; /* Per-core buffer off the task stack */
    tab5_wireless_state_t& wls = wls_buf[xPortGetCoreID() & 1];
    tab5_wireless_copy_state(&wls);

    portENTER_CRITICAL(&s_ghost_mux);
    if (imu) {
        s_base_imu_temp_c = imu->temp_c;
        s_ghost.imu_temp_delta_c = 0.0f;
    }
    if (pwr && pwr->power_mw > 50.0f) {
        s_base_power_mw = pwr->power_mw;
        s_ghost.batt_drain_spike_mw = 0.0f;
    }
    clear_rf_baselines_locked();
    lock_rf_baselines_locked(&wls); /* Locks Wi-Fi AND BLE until Reset baseline */
    s_ghost.peak_vibration_mg = s_ghost.vibration_mg;
    s_baselines_seeded        = true;
    portEXIT_CRITICAL(&s_ghost_mux);

    s_want_emf_tare = true;
}

extern "C" void tab5_ghost_reset_baselines(void) {
    const tab5_imu_state_t*   imu = tab5_imu_get_state();
    const tab5_power_state_t* pwr = tab5_power_get_state();

    portENTER_CRITICAL(&s_ghost_mux);
    clear_rf_baselines_locked();
    s_rf_auto_seeded            = true; /* Stay unlocked until user taps Lock baseline */
    s_ghost.batt_drain_spike_mw = 0.0f;
    s_ghost.imu_temp_delta_c    = 0.0f;
    s_ghost.peak_vibration_mg   = s_ghost.vibration_mg;
    if (imu) s_base_imu_temp_c  = imu->temp_c;
    if (pwr && pwr->power_mw > 50.0f) s_base_power_mw = pwr->power_mw;
    portEXIT_CRITICAL(&s_ghost_mux);

    s_want_emf_tare = true;
}

extern "C" bool tab5_ghost_wifi_delta(uint64_t bssid_key, int8_t rssi, int8_t* out_delta_db, bool* out_is_new) {
    portENTER_CRITICAL(&s_ghost_mux);
    const bool ok = rfbase::lookup(s_wifi_base, bssid_key, rssi, out_delta_db, out_is_new);
    portEXIT_CRITICAL(&s_ghost_mux);
    return ok;
}

extern "C" bool tab5_ghost_ble_delta(const char* mac, int8_t rssi, int8_t* out_delta_db, bool* out_is_new) {
    const uint64_t key = rfbase::mac_key(mac);
    portENTER_CRITICAL(&s_ghost_mux);
    const bool ok = rfbase::lookup(s_ble_base, key, rssi, out_delta_db, out_is_new);
    portEXIT_CRITICAL(&s_ghost_mux);
    return ok;
}

extern "C" bool tab5_ghost_annotate_wireless(tab5_wireless_state_t* inout) {
    if (!inout) return false;
    uint64_t wkeys[TAB5_MAX_WIFI_NETWORKS];
    uint64_t bkeys[TAB5_MAX_BLE_DEVICES];
    const uint8_t wn = inout->wifi_count < TAB5_MAX_WIFI_NETWORKS ? inout->wifi_count : TAB5_MAX_WIFI_NETWORKS;
    const uint8_t bn = inout->ble_count < TAB5_MAX_BLE_DEVICES ? inout->ble_count : TAB5_MAX_BLE_DEVICES;
    for (uint8_t i = 0; i < wn; ++i) {
        const tab5_wifi_ap_t& ap = inout->wifi_list[i];
        wkeys[i] = ap.bssid_key ? ap.bssid_key : rfbase::text_key(ap.ssid, ap.channel);
    }
    for (uint8_t i = 0; i < bn; ++i) {
        bkeys[i] = rfbase::ble_key(inout->ble_list[i].mac, inout->ble_list[i].name);
    }
    const bool real_wifi = !inout->using_fallback_demo;
    const bool real_ble  = inout->ble_available;
    portENTER_CRITICAL(&s_ghost_mux);
    for (uint8_t i = 0; i < wn; ++i) {
        tab5_wifi_ap_t& ap = inout->wifi_list[i];
        if (real_wifi) rfbase::lookup(s_wifi_base, wkeys[i], ap.rssi, &ap.delta_db, &ap.is_new);
        else { ap.delta_db = 0; ap.is_new = false; }
    }
    for (uint8_t i = 0; i < bn; ++i) {
        tab5_ble_dev_t& d = inout->ble_list[i];
        if (real_ble) rfbase::lookup(s_ble_base, bkeys[i], d.rssi, &d.delta_db, &d.is_new);
        else { d.delta_db = 0; d.is_new = false; }
    }
    const bool locked = s_wifi_base.locked || s_ble_base.locked;
    portEXIT_CRITICAL(&s_ghost_mux);
    inout->baseline_annotated = locked;
    return locked;
}

extern "C" const tab5_grove_ghost_state_t* tab5_grove_ghost_get_state(void) {
    static tab5_grove_ghost_state_t s_snapshot[2];
    const int core = xPortGetCoreID() & 1;
    lock_grove();
    s_snapshot[core] = s_grove_public;
    unlock_grove();
    return &s_snapshot[core];
}

extern "C" void tab5_grove_ghost_set_sim(bool sim_on, tab5_grove_module_t focus) {
    if ((int)focus < 0 || (int)focus > (int)TAB5_GROVE_MODULE_TRIPWIRE) {
        focus = TAB5_GROVE_MODULE_EMF;
    }
    lock_grove();
    ++s_grove_cmd_gen;
    bool prev_sim = s_grove_public.sim_enabled;
    if (prev_sim != sim_on) {
        clear_thermal_readings(s_grove_public);
        clear_unplugged_grove_state(s_grove_public);
        s_grove_public.tof_distance_mm = 0;
        s_grove_public.overlay_on_camera = false;
        disarm_tripwire_state(s_grove_public);
    }
    s_user_forced_sim            = sim_on;
    s_grove_public.sim_enabled   = sim_on;
    s_grove_public.active_module = focus;
    if (sim_on && !prev_sim) {
        s_tare_mag_ut   = kSimEarthFieldUt;
        s_want_emf_tare = true;
    }
    unlock_grove();
}

extern "C" void tab5_grove_ghost_trigger_sim_spike(void) {
    lock_grove();
    const bool has_live = s_grove_public.live_hw_connected;
    unlock_grove();
    if (!has_live) {
        s_tare_mag_ut = kSimEarthFieldUt;
    }
    s_sim_spike_start_ms = millis();
    s_sim_spike_active   = true;
}

extern "C" void tab5_grove_ghost_tare_emf(void) {
    s_want_emf_tare = true;
}

extern "C" void tab5_grove_ghost_set_cam_overlay(bool enabled) {
    lock_grove();
    ++s_grove_cmd_gen;
    s_grove_public.overlay_on_camera = enabled && s_grove_public.thermal_grid_valid;
    unlock_grove();
}

extern "C" void tab5_grove_ghost_arm_tripwire(bool armed) {
    lock_grove();
    ++s_grove_cmd_gen;
    const uint16_t mm = s_grove_public.tof_distance_mm;
    const bool connected = s_grove_public.sim_enabled || (s_grove_public.detected_i2c_mask & 0x04u);
    s_grove_public.tripwire_breached = false;
    s_grove_public.tripwire_armed    = armed && connected && mm >= 400u;
    s_grove_public.tof_baseline_mm   = s_grove_public.tripwire_armed ? mm : 0u;
    unlock_grove();
}
