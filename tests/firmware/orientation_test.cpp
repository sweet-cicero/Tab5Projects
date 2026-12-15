// Boot orientation default, BMI270 gravity classifier, and 4-way auto-rotation state machine.
#include "../../firmware/src/hal/orientation_logic.h"
#include <cassert>
#include <cmath>
#include <cstdio>

static void checkDefaultsAndSanitize() {
    // Tripod 1/4"-20 socket + microSD sit on the BOTTOM edge in TAB5_ORIENT_LANDSCAPE_INV (3).
    assert(tab5_orient::kBootDefault == TAB5_ORIENT_LANDSCAPE_INV);
    assert(TAB5_ORIENT_BOOT_DEFAULT == TAB5_ORIENT_LANDSCAPE_INV);

    assert(tab5_orient::sanitize_orientation(0) == TAB5_ORIENT_PORTRAIT);
    assert(tab5_orient::sanitize_orientation(1) == TAB5_ORIENT_LANDSCAPE);
    assert(tab5_orient::sanitize_orientation(2) == TAB5_ORIENT_PORTRAIT_INV);
    assert(tab5_orient::sanitize_orientation(3) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(tab5_orient::sanitize_orientation(-1) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(tab5_orient::sanitize_orientation(4) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(tab5_orient::sanitize_orientation(99) == TAB5_ORIENT_LANDSCAPE_INV);
}

static void checkClassifyGravity() {
    using tab5_orient::classify_gravity;
    using tab5_orient::kBootDefault;

    // All 4 upright gravity directions (verified against M5GFX tab5.svg + live Tab5):
    assert(classify_gravity(0.00f,  0.99f, -0.05f, kBootDefault) == TAB5_ORIENT_PORTRAIT);
    assert(classify_gravity(-0.99f, 0.02f, -0.05f, kBootDefault) == TAB5_ORIENT_LANDSCAPE);
    assert(classify_gravity(0.01f, -0.99f, -0.05f, kBootDefault) == TAB5_ORIENT_PORTRAIT_INV);
    assert(classify_gravity(0.99f, -0.01f, -0.05f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);

    // Moderately tilted back on tripod (~35 deg from vertical): ax=+0.82, az=-0.57 -> rot=3
    assert(classify_gravity(0.82f, 0.00f, -0.57f, TAB5_ORIENT_PORTRAIT) == TAB5_ORIENT_LANDSCAPE_INV);

    // Steeply tilted back in deadzone (|az| > 0.78): holds fallback (boot default = rot=3)
    assert(classify_gravity(0.42f, 0.00f, -0.91f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(classify_gravity(-0.42f, 0.00f, -0.91f, TAB5_ORIENT_PORTRAIT) == TAB5_ORIENT_PORTRAIT);

    // Flat face-up and face-down on desk: holds fallback
    assert(classify_gravity(0.00f, 0.00f, -1.00f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(classify_gravity(0.00f, 0.00f,  1.00f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(classify_gravity(0.00f, 0.00f, -1.00f, TAB5_ORIENT_LANDSCAPE) == TAB5_ORIENT_LANDSCAPE);

    // 45-degree diagonal hysteresis deadband: holds fallback
    assert(classify_gravity(0.70f, 0.70f, 0.00f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(classify_gravity(-0.70f, 0.70f, 0.00f, TAB5_ORIENT_PORTRAIT) == TAB5_ORIENT_PORTRAIT);
    assert(classify_gravity(-0.70f, -0.70f, 0.00f, TAB5_ORIENT_PORTRAIT_INV) == TAB5_ORIENT_PORTRAIT_INV);

    // Uninitialized (0,0,0), freefall (<0.5g), and hard shock (>2.5g): holds fallback
    assert(classify_gravity(0.00f, 0.00f, 0.00f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(classify_gravity(0.20f, 0.00f, 0.00f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
    assert(classify_gravity(-3.20f, 0.00f, 0.00f, kBootDefault) == TAB5_ORIENT_LANDSCAPE_INV);
}

static void checkBootSeedingAndZeroBounce() {
    // 1. Mounted upright on tripod at boot: immediate rot=3, LPF seeded, zero bounce over 1s.
    {
        tab5_orient::AutoRotator rot;
        tab5_orientation_t cur = rot.seed_boot(true, 0.99f, 0.02f, -0.08f, 100u);
        assert(cur == TAB5_ORIENT_LANDSCAPE_INV);
        assert(rot.lp_seeded);
        assert(rot.cand_orient == TAB5_ORIENT_LANDSCAPE_INV);

        tab5_orientation_t next = cur;
        for (uint32_t t = 115u; t <= 1200u; t += 15u) {
            assert(!rot.update(false, true, 0.98f, 0.03f, -0.09f, cur, t, &next));
        }
    }

    // 2. Booted upright in Portrait, Landscape (inverted from tripod), and Portrait Inv:
    //    each must start immediately in its true gravity orientation on frame 0!
    {
        tab5_orient::AutoRotator r0, r1, r2;
        assert(r0.seed_boot(true,  0.02f,  0.99f, -0.05f, 50u) == TAB5_ORIENT_PORTRAIT);
        assert(r1.seed_boot(true, -0.99f,  0.01f, -0.05f, 50u) == TAB5_ORIENT_LANDSCAPE);
        assert(r2.seed_boot(true, -0.01f, -0.99f, -0.05f, 50u) == TAB5_ORIENT_PORTRAIT_INV);
        assert(r0.lp_seeded && r0.cand_orient == TAB5_ORIENT_PORTRAIT);
        assert(r1.lp_seeded && r1.cand_orient == TAB5_ORIENT_LANDSCAPE);
        assert(r2.lp_seeded && r2.cand_orient == TAB5_ORIENT_PORTRAIT_INV);
    }

    // 3. Booted flat on a desk OR tilted back into deadzone: defaults to tripod-upright rot=3.
    {
        tab5_orient::AutoRotator flat, tilted;
        assert(flat.seed_boot(true, 0.01f, -0.01f, -0.99f, 50u) == TAB5_ORIENT_LANDSCAPE_INV);
        assert(flat.lp_seeded);
        assert(tilted.seed_boot(true, 0.35f, 0.00f, -0.93f, 50u) == TAB5_ORIENT_LANDSCAPE_INV);
        assert(tilted.lp_seeded);

        tab5_orientation_t next = TAB5_ORIENT_LANDSCAPE_INV;
        for (uint32_t t = 65u; t <= 1000u; t += 15u) {
            assert(!flat.update(false, true, 0.01f, -0.01f, -0.99f, TAB5_ORIENT_LANDSCAPE_INV, t, &next));
            assert(!tilted.update(false, true, 0.35f, 0.00f, -0.93f, TAB5_ORIENT_LANDSCAPE_INV, t, &next));
        }
    }

    // 4. Booted with IMU unavailable or zero accel: falls back to rot=3 and does NOT seed LPF.
    {
        tab5_orient::AutoRotator unavail, zero;
        assert(unavail.seed_boot(false, -1.0f, 0.0f, 0.0f, 50u) == TAB5_ORIENT_LANDSCAPE_INV);
        assert(!unavail.lp_seeded);
        assert(zero.seed_boot(true, 0.0f, 0.0f, 0.0f, 50u) == TAB5_ORIENT_LANDSCAPE_INV);
        assert(!zero.lp_seeded);

        // Once valid IMU data arrives later, it seeds cleanly and rotates after >= 350 ms.
        tab5_orientation_t cur = TAB5_ORIENT_LANDSCAPE_INV;
        tab5_orientation_t next = cur;
        assert(!unavail.update(false, true, 0.0f, 0.0f, 0.0f, cur, 100u, &next));
        assert(!unavail.lp_seeded);
        assert(!unavail.update(false, true, 0.0f, 1.0f, 0.0f, cur, 200u, &next));
        assert(unavail.lp_seeded);
        assert(!unavail.update(false, true, 0.0f, 1.0f, 0.0f, cur, 540u, &next));
        assert(unavail.update(false, true, 0.0f, 1.0f, 0.0f, cur, 550u, &next));
        assert(next == TAB5_ORIENT_PORTRAIT);
    }
}

static void checkRuntimeHysteresisAndLock() {
    tab5_orient::AutoRotator rot;
    tab5_orientation_t cur = rot.seed_boot(true, 1.0f, 0.0f, 0.0f, 0u);
    assert(cur == TAB5_ORIENT_LANDSCAPE_INV);

    // Feed Portrait samples every 15 ms; LPF settles from (+1,0,0) to (0,+1,0) then holds 350 ms.
    tab5_orientation_t next = cur;
    bool rotated = false;
    uint32_t t = 15u;
    for (; t <= 1200u; t += 15u) {
        if (rot.update(false, true, 0.0f, 1.0f, 0.0f, cur, t, &next)) {
            rotated = true;
            cur = next;
            break;
        }
    }
    assert(rotated && cur == TAB5_ORIENT_PORTRAIT);
    assert(t >= 350u);

    // Locking orientation suppresses transitions even after > 1000 ms in another pose.
    for (uint32_t k = 0; k < 80; ++k) {
        t += 15u;
        assert(!rot.update(true, true, -1.0f, 0.0f, 0.0f, cur, t, &next));
    }
    assert(cur == TAB5_ORIENT_PORTRAIT);

    // Unlocking allows full cycle: Portrait (0) -> Landscape (1) -> Portrait Inv (2) -> Landscape Inv (3).
    const struct { float ax, ay, az; tab5_orientation_t target; } targets[] = {
        {-1.0f,  0.0f, 0.0f, TAB5_ORIENT_LANDSCAPE},
        { 0.0f, -1.0f, 0.0f, TAB5_ORIENT_PORTRAIT_INV},
        { 1.0f,  0.0f, 0.0f, TAB5_ORIENT_LANDSCAPE_INV},
    };
    for (const auto& step : targets) {
        bool hit = false;
        for (int i = 0; i < 100; ++i) {
            t += 15u;
            if (rot.update(false, true, step.ax, step.ay, step.az, cur, t, &next)) {
                cur = next;
                hit = true;
                break;
            }
        }
        assert(hit && cur == step.target);
    }

    // Brief tilt (< 350 ms) interrupted by flat deadzone must NOT trigger a rotation.
    for (int i = 0; i < 15; ++i) { // 225 ms toward Portrait
        t += 15u;
        assert(!rot.update(false, true, 0.0f, 1.0f, 0.0f, cur, t, &next));
    }
    for (int i = 0; i < 30; ++i) { // Placed flat on table
        t += 15u;
        assert(!rot.update(false, true, 0.0f, 0.0f, -1.0f, cur, t, &next));
    }
    assert(cur == TAB5_ORIENT_LANDSCAPE_INV);
}

int main() {
    checkDefaultsAndSanitize();
    checkClassifyGravity();
    checkBootSeedingAndZeroBounce();
    checkRuntimeHysteresisAndLock();
    std::puts("orientation_test passed.");
    return 0;
}
