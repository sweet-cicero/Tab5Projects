/**
 * @file hal_ghost.cpp
 * @brief M5Stack Tab5 Ghost-Hunter Combined Paranormal Sensor Fusion & Grove Port A Suite (Core 0)
 *
 * Features:
 *  1. 66 Hz High-Pass ±2g Micro-Vibration Seismograph (mg / 0.001g footsteps & knocks from Bosch BMI270),
 *     BMI270 die temperature delta tracker, ESP32-C6 2.4 GHz Wi-Fi multipath RF shadow/disturbance meter,
 *     INA226 "Paranormal Battery Drain" mW surge tracker, 0..100 PKE Score & 5-Segment K-II LED level.
 *  2. Dedicated Core-0 Grove Port A (`M5.Ex_I2C` I2C_NUM_1: SDA=GPIO53, SCL=GPIO54, +5V via PI4IOE1 P2)
 *     1 Hz hot-plug I2C auto-detector with WHO_AM_I register verification & live drivers for:
 *       - EMF Milligauss Magnetometers: BMM150 (0x13) & MMC5603NJ (0x30) + Earth-field Tare
 *       - Cold-Spot Thermal & ENV-IV:   MLX90640 32x24 IR (0x33), MLX90614 NCIR (0x5A), SHT40 (0x44)
 *       - 4m Hallway Laser Tripwire:    VL53L0X / VL53L1X ToF (0x29) + Auto-Alarm & Trap-Cam Auto-Snap!
 *  3. Bench sim stays off by default. Only live Port A readings go to Capture.
 */

#include "hal_internal.h"
#include "grove_thermal.h"
#include "tab5_capture.h"
#include "grove_tof.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <string.h>

static tab5_ghost_sensors_t     s_ghost;
static tab5_grove_ghost_state_t s_grove;

/* High-pass BMI270 gravity baseline (updated at 66 Hz on Core 0) */
static bool     s_imu_hp_seeded    = false;
static float    s_grav_lp_x        = 0.0f;
static float    s_grav_lp_y        = 0.0f;
static float    s_grav_lp_z        = -1.0f;

/* Room baselines for Temp, Power Drain & 2.4 GHz RF Multipath Shadowing */
static bool     s_baselines_seeded = false;
static float    s_base_imu_temp_c  = 28.0f;
static float    s_base_power_mw    = 1200.0f;

struct RfApBase {
    char  ssid[33];
    float rssi_avg;
    bool  used;
};
static RfApBase s_rf_base[4]; /* Track top 4 strongest local room APs */

/* Tilt-invariant scalar EMF Earth-field magnitude Tare (uT) */
static constexpr float kSimEarthFieldUt = 45.6f;
static float    s_tare_mag_ut      = kSimEarthFieldUt;
static bool     s_want_emf_tare    = false;
static bool     s_auto_tared_boot  = false;

/* Interactive Test-Spike & User Override Flags */
static volatile uint32_t s_sim_spike_start_ms = 0;
static volatile bool     s_sim_spike_active   = false;
static volatile bool     s_user_forced_sim    = false;
static uint32_t          s_last_breach_ms     = 0;

/* Verified live Grove sensor presence flags on M5.Ex_I2C (GPIO 53=SDA, GPIO 54=SCL) */
static bool     s_has_bmm150_0x13  = false;
static bool     s_has_mmc5603_0x30 = false;
static bool     s_has_mlx90640_0x33= false;
static bool     s_has_mlx90614_0x5a= false;
static bool     s_has_sht40_0x44   = false;

static constexpr uint32_t GROVE_I2C_HZ = 400000u;
static GroveTof<m5::I2C_Class> s_tof(m5::Ex_I2C, GROVE_I2C_HZ);

static bool probe_grove_tof(bool ack) {
    const auto previous = s_tof.model();
    const auto model = s_tof.probe(ack);
    if (!s_grove.sim_enabled && previous != model) {
        s_grove.tof_distance_mm = 0;
        tab5_grove_ghost_arm_tripwire(false);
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

/* Lightweight 6-address-only Hot-Plug Probe (<0.3 ms total CPU on Core 0, NEVER scans 120 addresses!) */
static uint8_t probe_verified_grove_port_a(void) {
    static const uint8_t kTargetAddrs[6] = { 0x13, 0x30, 0x33, 0x5A, 0x44, 0x29 };
    bool ack_6[6] = { false, false, false, false, false, false };
    int  any_ack  = 0;

    for (int i = 0; i < 6; ++i) {
        const uint32_t hz = kTargetAddrs[i] == 0x5A ? NCIR_I2C_HZ : GROVE_I2C_HZ;
        ack_6[i] = M5.Ex_I2C.scanID(kTargetAddrs[i], hz);
        if (ack_6[i]) any_ack++;
    }
    /* Empty port (0 ACKs) or floating/shorted bus (all 6 distinct chips ACKing at once) -> fast exit! */
    if (any_ack == 0 || any_ack >= 5) {
        s_has_bmm150_0x13 = s_has_mmc5603_0x30 = false;
        s_has_mlx90640_0x33 = s_has_mlx90614_0x5a = s_has_sht40_0x44 = false;
        thermal_reset();
        probe_grove_tof(false);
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

    s_has_mlx90614_0x5a = ack_6[3] && isfinite(ncir_temperature(NCIR_AMBIENT));
    s_has_mlx90640_0x33 = ack_6[2] && thermal_probe();
    if (!s_has_mlx90640_0x33) thermal_reset();
    if (s_has_mlx90614_0x5a || s_has_mlx90640_0x33) mask |= 0x02u;

    if (probe_grove_tof(ack_6[5])) mask |= 0x04u;

    return mask;
}

static bool read_live_grove_emf(void) {
    if (s_has_mmc5603_0x30) {
        if (ex_i2c_write8(0x30, 0x1B, 0x21)) {
            vTaskDelay(pdMS_TO_TICKS(7));
            uint8_t raw[6];
            if (ex_i2c_read_regs(0x30, 0x00, raw, 6)) {
                int32_t rx = ((int32_t)raw[0] << 8) | raw[1];
                int32_t ry = ((int32_t)raw[2] << 8) | raw[3];
                int32_t rz = ((int32_t)raw[4] << 8) | raw[5];
                s_grove.emf_bx_ut = ((float)(rx - 32768)) / 10.24f;
                s_grove.emf_by_ut = ((float)(ry - 32768)) / 10.24f;
                s_grove.emf_bz_ut = ((float)(rz - 32768)) / 10.24f;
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
            s_grove.emf_bx_ut = (float)rx * 0.3f;
            s_grove.emf_by_ut = (float)ry * 0.3f;
            s_grove.emf_bz_ut = (float)rz * 0.3f;
            return true;
        }
    }
    return false;
}

static void clear_thermal_readings() {
    s_grove.thermal_grid_valid = false;
    s_grove.ncir_connected = false;
    s_grove.ambient_temp_c = NAN;
    s_grove.spot_temp_c = NAN;
    s_grove.humidity_pct = NAN;
    s_grove.cold_drop_c = 0;
    s_grove.cold_spot_alert = false;
}

static void read_live_grove_thermal(uint32_t now) {
    float ambient = NAN;
    float humidity = NAN;
    if (s_has_sht40_0x44) {
        uint8_t d[6];
        if (ex_i2c_raw_cmd_read(0x44, 0xFD, 10, d, 6)) {
            uint16_t t_raw  = ((uint16_t)d[0] << 8) | d[1];
            uint16_t rh_raw = ((uint16_t)d[3] << 8) | d[4];
            ambient = -45.0f + 175.0f * ((float)t_raw / 65535.0f);
            humidity = fminf(100.0f, fmaxf(0.0f, -6.0f + 125.0f * rh_raw / 65535.0f));
        }
    }
    s_grove.humidity_pct = humidity;
    s_grove.ncir_connected = s_has_mlx90614_0x5a;
    float warm = NAN;
    s_grove.thermal_grid_valid = s_has_mlx90640_0x33 && thermal_read_grid(s_grove, now, &warm);
    if (s_grove.thermal_grid_valid) {
        if (isfinite(warm)) capture::port(capture::Thermal, s_grove.spot_temp_c, warm);
        return;
    }
    s_grove.ambient_temp_c = s_has_mlx90614_0x5a ? ncir_temperature(NCIR_AMBIENT) : ambient;
    s_grove.spot_temp_c = s_has_mlx90614_0x5a ? ncir_temperature(NCIR_OBJECT) : NAN;
    if (isfinite(s_grove.spot_temp_c)) capture::port(capture::Ncir, s_grove.spot_temp_c);
}

static void read_live_grove_tof_0x29(uint32_t now) {
    if (!s_tof.poll(now)) {
        s_grove.detected_i2c_mask &= ~0x04u;
        s_grove.live_hw_connected = s_grove.detected_i2c_mask != 0;
        if (!s_grove.sim_enabled) tab5_grove_ghost_arm_tripwire(false);
    }
    if (!s_grove.sim_enabled) {
        s_grove.tof_distance_mm = s_tof.distance();
        if (s_tof.measured(now)) capture::port(capture::Distance, s_tof.distance());
    }
}

/* Update realistic Bench-Sim waveforms with exact SO(3) constant-magnitude Earth field (zero tilt error!) */
static void update_grove_bench_simulation(uint32_t now_ms, float spike_env) {
    const tab5_imu_state_t* imu = tab5_imu_get_state();
    float t = (float)now_ms * 0.001f;
    float pitch_r = (imu ? imu->pitch_deg : 0.0f) * 0.0174533f;
    float roll_r  = (imu ? imu->roll_deg  : 0.0f) * 0.0174533f;

    /* 1. Exact SO(3) rotation of constant 45.6 uT Earth magnetic vector + scalar anomaly spike:
     *    Rotating the tablet in pitch/roll preserves |B_earth| == 45.600 uT identically (0.0 mG false spike!) */
    const float cp = cosf(pitch_r), sp = sinf(pitch_r);
    const float cr = cosf(roll_r),  sr = sinf(roll_r);
    /* Unit Earth vector in world frame (inclination ~61 deg): (0.4714, -0.1798, 0.8634), norm == 1.0000 */
    const float ex0 =  0.4714045f;
    const float ey0 = -0.1798256f;
    const float ez0 =  0.8633984f;
    /* Rotate by pitch (about Y) then roll (about X) -> strictly orthogonal, norm == 1.0000 */
    const float ex1 =  ex0 * cp + ez0 * sp;
    const float ey1 =  ey0;
    const float ez1 = -ex0 * sp + ez0 * cp;
    const float ux  =  ex1;
    const float uy  =  ey1 * cr - ez1 * sr;
    const float uz  =  ey1 * sr + ez1 * cr;

    const float anom_ut = spike_env * 7.6f + 0.06f * sinf(t * 2.1f);
    const float mag_ut  = kSimEarthFieldUt + anom_ut;
    s_grove.emf_bx_ut = ux * mag_ut;
    s_grove.emf_by_ut = uy * mag_ut;
    s_grove.emf_bz_ut = uz * mag_ut;

    /* 2. Simulated 32x24 Cold-Spot IR Array + ENV-IV Ambient Temp/Humidity */
    float amb = 22.4f + 0.08f * sinf(t * 0.25f);
    s_grove.ambient_temp_c = amb;
    s_grove.humidity_pct   = 46.5f + 1.2f * sinf(t * 0.19f) + spike_env * 6.5f;

    /* Drifting Cold-Spot vortex center (deepens from -0.9 C idle to -8.4 C drop during TEST SPIKE!) */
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
            s_grove.thermal_grid_c[y * 32 + x] = cell_t;
            if (cell_t < min_spot) {
                min_spot = cell_t;
            }
        }
    }
    s_grove.spot_temp_c = min_spot;
    s_grove.ncir_connected = false;
    s_grove.thermal_grid_valid = s_grove.sim_enabled;

    /* 3. Simulated 4m Hallway Laser Tripwire (breaches beam down to ~540 mm on TEST SPIKE!) */
    if (!s_grove.sim_enabled) return;
    float base_mm = (s_grove.tof_baseline_mm >= 400u) ? (float)s_grove.tof_baseline_mm : 2460.0f;
    float jitter  = 14.0f * sinf(t * 3.8f) + 7.0f * cosf(t * 8.3f);
    float cur_mm  = base_mm + jitter;
    if (spike_env > 0.32f) {
        cur_mm = 540.0f + 160.0f * (1.0f - spike_env);
    }
    if (cur_mm < 60.0f)   cur_mm = 60.0f;
    if (cur_mm > 4000.0f) cur_mm = 4000.0f;
    s_grove.tof_distance_mm = (uint16_t)cur_mm;
}

static void clear_unplugged_grove_state() {
    // A camera frame remains valid between subpages.
    if (!(s_grove.detected_i2c_mask & 2u)) clear_thermal_readings();
    s_grove.emf_bx_ut         = 0.0f;
    s_grove.emf_by_ut         = 0.0f;
    s_grove.emf_bz_ut         = 0.0f;
    s_grove.emf_mag_ut        = 0.0f;
    s_grove.emf_delta_mg      = 0.0f;
}

static void lock_rf_baseline_now(const tab5_wireless_state_t* wls) {
    memset(s_rf_base, 0, sizeof(s_rf_base));
    if (!wls || wls->wifi_count == 0) return;
    int stored = 0;
    for (uint8_t i = 0; i < wls->wifi_count && stored < 4; ++i) {
        if (wls->wifi_list[i].rssi < -80) continue; /* Ignore weak far-away routers with high fade jitter */
        strncpy(s_rf_base[stored].ssid, wls->wifi_list[i].ssid, sizeof(s_rf_base[stored].ssid) - 1);
        s_rf_base[stored].rssi_avg = (float)wls->wifi_list[i].rssi;
        s_rf_base[stored].used     = true;
        stored++;
    }
    if (stored == 0 && wls->wifi_count > 0) {
        strncpy(s_rf_base[0].ssid, wls->wifi_list[0].ssid, sizeof(s_rf_base[0].ssid) - 1);
        s_rf_base[0].rssi_avg = (float)wls->wifi_list[0].rssi;
        s_rf_base[0].used     = true;
    }
    s_ghost.rf_baseline_locked = true;
}

static float compute_rf_disturbance_db(const tab5_wireless_state_t* wls, float spike_env) {
    if (!wls || wls->wifi_count == 0) {
        return spike_env * 16.5f;
    }
    if (!s_ghost.rf_baseline_locked && !wls->using_fallback_demo && wls->scan_generation >= 1u) {
        lock_rf_baseline_now(wls);
    }

    float sum_delta = 0.0f;
    int   matched   = 0;

    for (uint8_t i = 0; i < wls->wifi_count; ++i) {
        const tab5_wifi_ap_t* ap = &wls->wifi_list[i];
        for (int b = 0; b < 4; ++b) {
            if (s_rf_base[b].used && strcmp(ap->ssid, s_rf_base[b].ssid) == 0) {
                float d = fabsf((float)ap->rssi - s_rf_base[b].rssi_avg);
                /* Subtract normal ~6.5 dB indoor Wi-Fi beacon variance so calm rooms sit at ~0.5..1.5 dB */
                float excess = (d > 6.5f) ? ((d - 6.5f) * 0.75f) : (d * 0.15f);
                sum_delta += excess;
                s_rf_base[b].rssi_avg = s_rf_base[b].rssi_avg * 0.80f + (float)ap->rssi * 0.20f;
                matched++;
                break;
            }
        }
    }

    float rf_db = (matched > 0) ? (sum_delta / (float)matched) : 0.6f;
    rf_db += spike_env * 16.5f;
    if (rf_db > 30.0f) rf_db = 30.0f;
    return rf_db;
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

    /* Fast attack, responsive decay for 60 FPS circular-wiper seismograph */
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
}

static void ghost_worker_task(void* arg) {
    (void)arg;
    uint32_t last_i2c_scan_ms = 0;
    hal_power_set_grove_i2c_active(true);

    while (true) {
        const uint32_t now = millis();

        /* 1. 1 Hz Grove Port A Hot-Plug I2C Auto-Detect via M5.Ex_I2C (0 error log spam!) */
        if ((now - last_i2c_scan_ms) >= 1000u) {
            last_i2c_scan_ms = now;
            uint8_t mask = probe_verified_grove_port_a();

            bool prev_conn = s_grove.live_hw_connected;
            s_grove.detected_i2c_mask = mask;
            s_grove.live_hw_connected = (mask != 0u);

            if (s_grove.live_hw_connected && !prev_conn) {
                if (!s_user_forced_sim) {
                    s_grove.sim_enabled = false;
                    if (mask & 0x01u)      s_grove.active_module = TAB5_GROVE_MODULE_EMF;
                    else if (mask & 0x02u) s_grove.active_module = TAB5_GROVE_MODULE_THERMAL;
                    else if (mask & 0x04u) s_grove.active_module = TAB5_GROVE_MODULE_TRIPWIRE;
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

        const tab5_imu_state_t*      imu = tab5_imu_get_state();
        const tab5_power_state_t*    pwr = tab5_power_get_state();
        const tab5_wireless_state_t* wls = tab5_wireless_get_state();
        const tab5_evp_state_t*      evp = tab5_evp_get_state();

        /* 3. Use simulated readings only while Bench sim is on. */
        if (s_grove.detected_i2c_mask & 0x04u) read_live_grove_tof_0x29(now);
        const bool grove_active = s_grove.live_hw_connected || s_grove.sim_enabled;
        if (!grove_active) {
            clear_unplugged_grove_state();
        } else {
            if (s_grove.sim_enabled) {
                thermal_reset();
                update_grove_bench_simulation(now, spike_env);
            } else {
                clear_unplugged_grove_state();
            }
            bool hasField = s_grove.sim_enabled;
            if (!s_grove.sim_enabled && s_grove.live_hw_connected) {
                uint8_t mask = s_grove.detected_i2c_mask;
                if (mask & 0x01u) hasField = read_live_grove_emf();
                if (mask & 0x02u) read_live_grove_thermal(now);
            }

            /* Tilt-invariant scalar EMF magnitude & tare delta (1 uT == 10.0 mG) */
            s_grove.emf_mag_ut = sqrtf(s_grove.emf_bx_ut * s_grove.emf_bx_ut +
                                       s_grove.emf_by_ut * s_grove.emf_by_ut +
                                       s_grove.emf_bz_ut * s_grove.emf_bz_ut);
            if (hasField && s_want_emf_tare) {
                s_want_emf_tare = false;
                s_tare_mag_ut   = s_grove.emf_mag_ut;
            }
            s_grove.emf_delta_mg = hasField ? fabsf(s_grove.emf_mag_ut - s_tare_mag_ut) * 10.0f : 0.0f;

            /* Cold-Spot Drop & Alert */
            const float drop_c = fmaxf(0.0f, s_grove.ambient_temp_c - s_grove.spot_temp_c);
            s_grove.cold_drop_c     = drop_c;
            s_grove.cold_spot_alert = (drop_c >= 2.2f);

            // A continuous obstruction counts once. A clear reading permits the next crossing.
            if (!capture::active() && s_grove.tripwire_armed && s_grove.tof_distance_mm) {
                if (!tripwireCrossed(s_grove.tof_baseline_mm, s_grove.tof_distance_mm)) {
                    s_grove.tripwire_breached = false;
                } else if (!s_grove.tripwire_breached &&
                           (!s_last_breach_ms || now - s_last_breach_ms > 2200u)) {
                    s_last_breach_ms = now;
                    s_grove.tripwire_breached = true;
                    s_grove.tripwire_breach_count++;
                    tab5_ghost_play_tripwire_alarm();
                    tab5_camera_trigger_evidence_snap("LASER");
                }
            }
        }
        (void)s_auto_tared_boot;

        /* 4. Combined Paranormal Telemetry Fusion (100% Real Onboard Sensors + Optional Port A) */
        float cam_mot = tab5_camera_get_motion_score();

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

        float rf_db = compute_rf_disturbance_db(wls, spike_env);
        s_ghost.rf_disturbance_db = s_ghost.rf_disturbance_db * 0.65f + rf_db * 0.35f;

        /* Lively Real-Hardware PKE Fusion:
         *  - Calm desk sits at ~5..10 (K1 SAFE GREEN)
         *  - Real footsteps/knocks (BMI270), whispers/claps (ES7210), RF shadows (C6), & Trap-Cam motion drive K2..K5! */
        float c_emf  = (s_grove.emf_delta_mg > 1.8f) ? ((s_grove.emf_delta_mg - 1.8f) * 1.20f) : 0.0f;
        float c_vib  = (s_ghost.vibration_mg > 2.8f) ? ((s_ghost.vibration_mg - 2.8f) * 0.68f) : 0.0f;
        float c_rf   = (s_ghost.rf_disturbance_db > 2.6f) ? ((s_ghost.rf_disturbance_db - 2.6f) * 3.4f) : 0.0f;
        float c_evp  = (evp && evp->anomaly_db_delta > 4.0f) ? ((evp->anomaly_db_delta - 4.0f) * 2.3f) : 0.0f;
        float c_mot  = (cam_mot > 7.0f) ? ((cam_mot - 7.0f) * 0.60f) : 0.0f;
        float c_cold = (s_grove.cold_drop_c > 1.4f) ? ((s_grove.cold_drop_c - 1.4f) * 9.0f) : 0.0f;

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

        vTaskDelay(pdMS_TO_TICKS(40)); /* 25 Hz fusion cadence on Core 0 */
    }
}

void hal_ghost_init(void) {
    memset(&s_ghost,   0, sizeof(s_ghost));
    memset(&s_grove,   0, sizeof(s_grove));
    memset(s_rf_base,  0, sizeof(s_rf_base));

    s_ghost.imu_temp_c      = 28.0f;
    s_ghost.kii_level_0_5   = 1;
    s_ghost.pke_index_0_100 = 4.5f;

    /* Default Bench-Sim OFF (`sim_enabled = false`): 100% honest real onboard sensors out of the box! */
    s_grove.live_hw_connected = false;
    s_grove.sim_enabled       = false;
    s_grove.active_module     = TAB5_GROVE_MODULE_EMF;
    s_tare_mag_ut             = kSimEarthFieldUt;
    clear_unplugged_grove_state();

    // The Melexis calibration routine needs a 768-float work array on the stack.
    xTaskCreatePinnedToCore(ghost_worker_task, "tab5_ghost", 8192, nullptr, 1, nullptr, 0);
    Serial.println("[TAB5-GHOST] Core-0 PKE Fusion (100% Real Default, Bench-Sim OFF) + Ex_I2C Port A started");
}

/* ==========================================================================
 * Public C APIs Declared in firmware/include/tab5_hal.h
 * ========================================================================== */

extern "C" const tab5_ghost_sensors_t* tab5_ghost_get_sensors(void) {
    return &s_ghost;
}

extern "C" void tab5_ghost_lock_baselines(void) {
    const tab5_imu_state_t*      imu = tab5_imu_get_state();
    const tab5_power_state_t*    pwr = tab5_power_get_state();
    const tab5_wireless_state_t* wls = tab5_wireless_get_state();

    if (imu) {
        s_base_imu_temp_c = imu->temp_c;
        s_ghost.imu_temp_delta_c = 0.0f;
    }
    if (pwr && pwr->power_mw > 50.0f) {
        s_base_power_mw = pwr->power_mw;
        s_ghost.batt_drain_spike_mw = 0.0f;
    }
    lock_rf_baseline_now(wls);
    s_ghost.rf_disturbance_db = 0.0f;
    s_ghost.peak_vibration_mg = s_ghost.vibration_mg;
    s_want_emf_tare           = true;
    s_baselines_seeded        = true;
}

extern "C" const tab5_grove_ghost_state_t* tab5_grove_ghost_get_state(void) {
    return &s_grove;
}

extern "C" void tab5_grove_ghost_set_sim(bool sim_on, tab5_grove_module_t focus) {
    if ((int)focus < 0 || (int)focus > (int)TAB5_GROVE_MODULE_TRIPWIRE) {
        focus = TAB5_GROVE_MODULE_EMF;
    }
    bool prev_sim         = s_grove.sim_enabled;
    if (prev_sim != sim_on) {
        clear_thermal_readings();
        s_grove.tof_distance_mm = 0;
        tab5_grove_ghost_arm_tripwire(false);
    }
    s_user_forced_sim     = sim_on;
    s_grove.sim_enabled   = sim_on;
    s_grove.active_module = focus;
    if (sim_on && !prev_sim) {
        s_tare_mag_ut   = kSimEarthFieldUt;
        s_want_emf_tare = true;
    }
}

extern "C" void tab5_grove_ghost_trigger_sim_spike(void) {
    if (!s_grove.live_hw_connected) {
        s_tare_mag_ut = kSimEarthFieldUt;
    }
    s_sim_spike_start_ms = millis();
    s_sim_spike_active   = true;
}

extern "C" void tab5_grove_ghost_tare_emf(void) {
    s_want_emf_tare = true;
}

extern "C" void tab5_grove_ghost_set_cam_overlay(bool enabled) {
    s_grove.overlay_on_camera = enabled && s_grove.thermal_grid_valid;
}

extern "C" void tab5_grove_ghost_arm_tripwire(bool armed) {
    const uint16_t mm = s_grove.tof_distance_mm;
    const bool connected = s_grove.sim_enabled || (s_grove.detected_i2c_mask & 0x04u);
    s_grove.tripwire_breached = false;
    s_grove.tripwire_armed = armed && connected && mm >= 400u;
    s_grove.tof_baseline_mm = s_grove.tripwire_armed ? mm : 0u;
}
