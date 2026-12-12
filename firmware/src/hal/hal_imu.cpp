/**
 * @file hal_imu.cpp
 * @brief Bosch BMI270 6-Axis IMU Driver (3-Axis Accel + 3-Axis Gyro + Attitude + Shake Detector)
 */

#include "hal_internal.h"
#include "tab5_capture.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>

static tab5_imu_state_t s_imu;
static float            s_gyro_bias_x      = 0.0f;
static float            s_gyro_bias_y      = 0.0f;
static float            s_gyro_bias_z      = 0.0f;
static float            s_raw_pitch_deg    = 0.0f;
static float            s_raw_roll_deg     = 0.0f;
static float            s_pitch_offset_deg = 0.0f;
static float            s_roll_offset_deg  = 0.0f;
static uint32_t         s_last_shake_ms       = 0;
static uint32_t         s_shake_hold_until_ms = 0;

static float wrap_deg180(float a) {
    while (a > 180.0f)  a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}

static void compute_face_up_angles(float ax, float ay, float az, float* out_pitch, float* out_roll) {
    /* On M5Stack Tab5 resting face-up, BMI270 measures az ~ -0.98g.
     * Negate az so face-up flat corresponds to +1g (0 deg pitch, 0 deg roll). */
    float gz_up = -az;
    *out_pitch = atan2f(-ax, sqrtf(ay * ay + gz_up * gz_up) + 1e-5f) * (180.0f / (float)M_PI);
    *out_roll  = atan2f(ay, (fabsf(gz_up) < 1e-4f ? (gz_up < 0.0f ? -1e-4f : 1e-4f) : gz_up)) * (180.0f / (float)M_PI);
}

void hal_imu_init(void) {
    memset(&s_imu, 0, sizeof(s_imu));
    s_imu.available = M5.Imu.isEnabled();
    s_imu.accel_z   = -1.0f;
    s_imu.total_g   = 1.0f;
    s_imu.temp_c    = 28.0f;
    s_pitch_offset_deg = 0.0f;
    s_roll_offset_deg  = 0.0f;

    if (s_imu.available) {
        M5.Imu.update();
        m5::imu_data_t d;
        M5.Imu.getImuData(&d);
        s_imu.accel_x = d.accel.x;
        s_imu.accel_y = d.accel.y;
        s_imu.accel_z = d.accel.z;
        s_imu.total_g = sqrtf(d.accel.x * d.accel.x + d.accel.y * d.accel.y + d.accel.z * d.accel.z);
        compute_face_up_angles(d.accel.x, d.accel.y, d.accel.z, &s_raw_pitch_deg, &s_raw_roll_deg);
        s_imu.pitch_deg = s_raw_pitch_deg;
        s_imu.roll_deg  = s_raw_roll_deg;
    }

    Serial.printf("[TAB5-IMU] Bosch BMI270 status: %s (init pitch=%.1f, roll=%.1f deg)\n",
                  s_imu.available ? "ONLINE (I2C0 0x68/0x69)" : "UNAVAILABLE",
                  s_imu.pitch_deg, s_imu.roll_deg);
}

void hal_imu_update(uint32_t dt_ms) {
    uint32_t now = millis();
    float dt_s = (float)dt_ms * 0.001f;

    if (!s_imu.available) {
        s_imu.available = M5.Imu.isEnabled();
    }

    if (s_imu.available) {
        const auto sensors = M5.Imu.update();
        m5::imu_data_t d;
        M5.Imu.getImuData(&d);

        if (sensors & m5::IMU_Class::sensor_mask_accel) {
            capture::acceleration(d.accel.x, d.accel.y, d.accel.z);
        }
        s_imu.accel_x = d.accel.x;
        s_imu.accel_y = d.accel.y;
        s_imu.accel_z = d.accel.z;

        s_imu.gyro_x  = d.gyro.x - s_gyro_bias_x;
        s_imu.gyro_y  = d.gyro.y - s_gyro_bias_y;
        s_imu.gyro_z  = d.gyro.z - s_gyro_bias_z;

        static uint32_t s_last_temp_ms = 0;
        if ((now - s_last_temp_ms) >= 1000u) {
            s_last_temp_ms = now;
            float temp = 28.0f;
            if (M5.Imu.getTemp(&temp)) {
                s_imu.temp_c = s_imu.temp_c * 0.8f + temp * 0.2f;
            }
        }
    }

    float ax = s_imu.accel_x;
    float ay = s_imu.accel_y;
    float az = s_imu.accel_z;
    s_imu.total_g = sqrtf(ax * ax + ay * ay + az * az);

    /* Wrap-safe complementary filter referenced to face-up Tab5 orientation */
    float acc_pitch = 0.0f, acc_roll = 0.0f;
    compute_face_up_angles(ax, ay, az, &acc_pitch, &acc_roll);

    float pred_pitch = s_raw_pitch_deg + s_imu.gyro_y * dt_s;
    float pred_roll  = wrap_deg180(s_raw_roll_deg + s_imu.gyro_x * dt_s);

    s_raw_pitch_deg = pred_pitch + 0.08f * (acc_pitch - pred_pitch);
    s_raw_roll_deg  = wrap_deg180(pred_roll + 0.08f * wrap_deg180(acc_roll - pred_roll));

    if (s_raw_pitch_deg > 90.0f)  s_raw_pitch_deg = 90.0f;
    if (s_raw_pitch_deg < -90.0f) s_raw_pitch_deg = -90.0f;

    float out_pitch = s_raw_pitch_deg - s_pitch_offset_deg;
    if (out_pitch > 90.0f)  out_pitch = 90.0f;
    if (out_pitch < -90.0f) out_pitch = -90.0f;
    s_imu.pitch_deg = out_pitch;
    s_imu.roll_deg  = wrap_deg180(s_raw_roll_deg - s_roll_offset_deg);

    if (fabsf(s_imu.gyro_z) > 0.6f) {
        s_imu.yaw_deg += s_imu.gyro_z * dt_s;
        while (s_imu.yaw_deg >= 360.0f) s_imu.yaw_deg -= 360.0f;
        while (s_imu.yaw_deg < 0.0f)    s_imu.yaw_deg += 360.0f;
    }

    /* Transient shake detector: triggers on >1.80g impulse with 320ms cooldown */
    if (s_imu.total_g > 1.80f && (now - s_last_shake_ms) > 320u) {
        s_imu.shake_count++;
        s_last_shake_ms = now;
        s_shake_hold_until_ms = now + 260u;
    }
    s_imu.shake_detected = (now < s_shake_hold_until_ms);
}

extern "C" const tab5_imu_state_t* tab5_imu_get_state(void) {
    return &s_imu;
}

extern "C" void tab5_imu_reset_shakes(void) {
    s_imu.shake_count    = 0;
    s_imu.shake_detected = false;
}

extern "C" void tab5_imu_calibrate(void) {
    if (s_imu.available) {
        m5::imu_data_t d;
        hal_i2c_lock();
        M5.Imu.update();
        M5.Imu.getImuData(&d);
        hal_i2c_unlock();
        s_gyro_bias_x = d.gyro.x;
        s_gyro_bias_y = d.gyro.y;
        s_gyro_bias_z = d.gyro.z;
        compute_face_up_angles(d.accel.x, d.accel.y, d.accel.z, &s_raw_pitch_deg, &s_raw_roll_deg);
    }
    s_pitch_offset_deg = s_raw_pitch_deg;
    s_roll_offset_deg  = s_raw_roll_deg;
    s_imu.pitch_deg    = 0.0f;
    s_imu.roll_deg     = 0.0f;
    s_imu.yaw_deg      = 0.0f;
}
