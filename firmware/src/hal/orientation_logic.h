/**
 * @file orientation_logic.h
 * @brief Pure, host-testable 4-way BMI270 gravity orientation classifier and
 *        boot/runtime auto-rotation state machine for M5Stack Tab5.
 */

#pragma once

#include "tab5_hal.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

namespace tab5_orient {

/* On M5Stack Tab5 (Panel_ST7123, offset_rotation=0):
 *  - setRotation(0) Portrait places Camera at TOP, USB-C/Port A at BOTTOM, and
 *    the brass 1/4"-20 tripod socket + microSD slot + speaker on the RIGHT edge.
 *  - setRotation(3) (TAB5_ORIENT_LANDSCAPE_INV, 270 deg CW / 90 deg CCW) places
 *    the tripod socket + microSD slot on the BOTTOM edge, USB-C/Port A on LEFT,
 *    and Camera on RIGHT — upright when mounted on a tripod. */
static constexpr tab5_orientation_t kBootDefault = TAB5_ORIENT_BOOT_DEFAULT;

static constexpr float    kMinValidG     = 0.50f;
static constexpr float    kMaxValidG     = 2.50f;
static constexpr float    kFlatAzLimit   = 0.78f;
static constexpr float    kMinPlanarG    = 0.48f;
static constexpr float    kAxisRatio     = 1.35f;
static constexpr uint32_t kHysteresisMs  = 350u;

inline tab5_orientation_t sanitize_orientation(int orient) {
    if (orient < 0 || orient > 3) {
        return kBootDefault;
    }
    return (tab5_orientation_t)orient;
}

inline bool is_valid_gravity(float ax, float ay, float az) {
    const float total_g = sqrtf(ax * ax + ay * ay + az * az);
    return (total_g >= kMinValidG && total_g <= kMaxValidG);
}

/* Classify a BMI270 gravity vector (ax, ay, az in g) into one of the 4 upright orientations.
 * Returns `fallback` when flat, tilted into the deadzone, near a 45-degree diagonal, or
 * when the reading is outside plausible 1g bounds (e.g. uninitialized 0,0,0 or hard shock).
 *
 * Verified against M5GFX tab5.svg + C145_02/C145_07/C145_11 + live Tab5 telemetry:
 *   - Flat on desk/floor: az ~ -0.99g (|az| > 0.78g or planar < 0.48g) -> HOLD fallback
 *   - Upright PORTRAIT (rot=0, Camera TOP, USB-C BOTTOM):             ay > +0.48g
 *   - Upright LANDSCAPE (rot=1, Camera LEFT, tripod socket TOP):      ax < -0.48g
 *   - Upright PORTRAIT_INV (rot=2, USB-C TOP, Camera BOTTOM):         ay < -0.48g
 *   - Upright LANDSCAPE_INV (rot=3, Camera RIGHT, tripod BOTTOM):     ax > +0.48g */
inline tab5_orientation_t classify_gravity(float ax, float ay, float az,
                                           tab5_orientation_t fallback) {
    if (!is_valid_gravity(ax, ay, az)) {
        return fallback;
    }

    const float planar_g = sqrtf(ax * ax + ay * ay);
    if (fabsf(az) > kFlatAzLimit || planar_g < kMinPlanarG) {
        return fallback;
    }

    const float abs_x = fabsf(ax);
    const float abs_y = fabsf(ay);
    if (abs_y > abs_x * kAxisRatio) {
        return (ay > 0.0f) ? TAB5_ORIENT_PORTRAIT : TAB5_ORIENT_PORTRAIT_INV;
    }
    if (abs_x > abs_y * kAxisRatio) {
        return (ax < 0.0f) ? TAB5_ORIENT_LANDSCAPE : TAB5_ORIENT_LANDSCAPE_INV;
    }

    /* 45-degree diagonal hysteresis deadband */
    return fallback;
}

struct AutoRotator {
    float              lp_ax         = 0.0f;
    float              lp_ay         = 0.0f;
    float              lp_az         = -1.0f;
    bool               lp_seeded     = false;
    tab5_orientation_t cand_orient   = kBootDefault;
    uint32_t           cand_since_ms = 0;

    /* Seed initial orientation and LPF state at boot before frame 0 is drawn.
     * Falls back to kBootDefault (tripod-upright rot=3) when IMU is unavailable,
     * reading is invalid, flat on a desk, or tilted into the deadzone. */
    tab5_orientation_t seed_boot(bool imu_valid, float ax, float ay, float az, uint32_t now_ms) {
        tab5_orientation_t initial = kBootDefault;
        if (imu_valid && is_valid_gravity(ax, ay, az)) {
            lp_ax     = ax;
            lp_ay     = ay;
            lp_az     = az;
            lp_seeded = true;
            initial   = classify_gravity(ax, ay, az, kBootDefault);
        } else {
            lp_ax     = 0.0f;
            lp_ay     = 0.0f;
            lp_az     = -1.0f;
            lp_seeded = false;
        }
        cand_orient   = initial;
        cand_since_ms = now_ms;
        return initial;
    }

    /* Feed a runtime IMU reading. Returns true and writes *out_next when a different
     * orientation has persisted for >= kHysteresisMs (350 ms) while unlocked. */
    bool update(bool locked, bool imu_available, float ax, float ay, float az,
                tab5_orientation_t current, uint32_t now_ms, tab5_orientation_t* out_next) {
        if (locked) {
            cand_orient   = current;
            cand_since_ms = now_ms;
            return false;
        }
        if (!imu_available) {
            return false;
        }

        if (!lp_seeded) {
            if (!is_valid_gravity(ax, ay, az)) {
                cand_orient   = current;
                cand_since_ms = now_ms;
                return false;
            }
            lp_ax     = ax;
            lp_ay     = ay;
            lp_az     = az;
            lp_seeded = true;
        } else {
            lp_ax = lp_ax * 0.75f + ax * 0.25f;
            lp_ay = lp_ay * 0.75f + ay * 0.25f;
            lp_az = lp_az * 0.75f + az * 0.25f;
        }

        const tab5_orientation_t det = classify_gravity(lp_ax, lp_ay, lp_az, current);
        if (det == current) {
            cand_orient   = current;
            cand_since_ms = now_ms;
            return false;
        }

        if (det != cand_orient) {
            cand_orient   = det;
            cand_since_ms = now_ms;
            return false;
        }

        if ((now_ms - cand_since_ms) >= kHysteresisMs) {
            cand_since_ms = now_ms;
            if (out_next) {
                *out_next = det;
            }
            return true;
        }
        return false;
    }
};

} // namespace tab5_orient
