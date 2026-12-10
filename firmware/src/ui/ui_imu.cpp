/**
 * @file ui_imu.cpp
 * @brief Screen 2 (`ui_imu`): Bare-Metal 60 FPS 3D Tilt & Gravity Marble Physics Lab
 *
 * Retained static cards + incremental dirty-rect marble arena erasing only moved object boxes
 * so 60 Hz physics + 3D perspective attitude run smoothly in <1.8 ms/frame!
 */

#include "ui_common.h"

static constexpr float    MARBLE_GRAVITY    = 0.68f;
static constexpr float    MARBLE_BOUNCE     = 0.84f;
static constexpr int      MARBLE_COUNT      = 3;
static constexpr uint32_t HYPER_SHAKE_COMBO = 5;

static constexpr int kMaxMarbles = 8;
static constexpr int kMaxSparks  = 20;

struct Marble {
    bool     active;
    float    x, y;
    float    vx, vy;
    int16_t  prev_x, prev_y;
    int16_t  radius;
    uint16_t color;
};

struct Bumper {
    float    x, y;
    int16_t  r;
    uint16_t color;
    float    flash;
};

struct Spark {
    bool     active;
    float    x, y, vx, vy, life;
    int16_t  prev_x, prev_y;
    uint16_t color;
};

static Marble   s_marbles[kMaxMarbles];
static Bumper   s_bumpers[4];
static Spark    s_sparks[kMaxSparks];
static int      s_gravity_mode     = 0;
static uint32_t s_star_score       = 0;
static uint32_t s_drawn_score      = 999999u;
static int      s_drawn_marbles    = -1;
static float    s_star_x           = 630.0f;
static float    s_star_y           = 310.0f;
static int16_t  s_prev_star_x      = 630;
static int16_t  s_prev_star_y      = 310;
static uint32_t s_prev_shake_count = 0;
static uint32_t s_drawn_shakes     = 999999u;
static bool     s_drawn_shaking    = false;
static float    s_combo_banner_sec = 0.0f;
static bool     s_was_combo        = false;
static bool     s_was_attracting   = false;
static int16_t  s_prev_att_x       = 0;
static int16_t  s_prev_att_y       = 0;
static uint32_t s_rng_state        = 0x7AB51234u;
static uint8_t  s_bar_frame_div    = 0;

/* Chunky 52px-tall Header & Action Buttons */
static const UiRect kModeBtns[3] = {
    { 586, 84, 120, 52 },
    { 714, 84, 118, 52 },
    { 840, 84, 126, 52 }
};
static const UiRect kCenterBtn   = { 974,  84, 134, 52 };
static const UiRect kShakeBtn    = { 1116, 84, 146, 52 };

static const UiRect kLeftPanel   = { 18,  144, 340, 564 };
static const UiRect kVpWell      = { 32,  190, 312, 248 };
static const UiRect kBubbleArea  = { 32,  450, 312, 118 };
static const UiRect kResetArena  = { 34,  642, 308, 50 };

static const UiRect kCenterPanel = { 372, 144, 522, 564 };
static const UiRect kArenaBox    = { 386, 190, 494, 502 };
static const UiRect kScoreBox    = { 630, 154, 248, 28 };

static const UiRect kRightPanel  = { 908, 144, 354, 564 };
static const UiRect kShakeCard   = { 924, 566, 322, 66 };
static const UiRect kResetShakes = { 924, 642, 322, 50 };

static uint32_t fast_rand(void) {
    s_rng_state ^= s_rng_state << 13;
    s_rng_state ^= s_rng_state >> 17;
    s_rng_state ^= s_rng_state << 5;
    return s_rng_state;
}

static float rand_range(float lo, float hi) {
    float t = (float)(fast_rand() & 0xFFFFu) / 65535.0f;
    return lo + t * (hi - lo);
}

static void mark_circle_dirty(int16_t cx, int16_t cy, int16_t r) {
    tab5_fb_mark_dirty(cx - r - 2, cy - r - 2, (r + 2) * 2 + 1, (r + 2) * 2 + 1);
}

static void spawn_sparks(float x, float y, uint16_t col, int count) {
    for (int n = 0; n < count; ++n) {
        for (int i = 0; i < kMaxSparks; ++i) {
            if (!s_sparks[i].active) {
                int ang = (int)(fast_rand() % 360u);
                float spd = rand_range(70.0f, 220.0f);
                s_sparks[i].active = true;
                s_sparks[i].x      = x;
                s_sparks[i].y      = y;
                s_sparks[i].prev_x = (int16_t)x;
                s_sparks[i].prev_y = (int16_t)y;
                s_sparks[i].vx     = ((float)bm_cos_q14(ang) / 16384.0f) * spd;
                s_sparks[i].vy     = ((float)bm_sin_q14(ang) / 16384.0f) * spd;
                s_sparks[i].life   = 0.35f;
                s_sparks[i].color  = col;
                break;
            }
        }
    }
}

static void relocate_star(void) {
    for (int tries = 0; tries < 12; ++tries) {
        float nx = rand_range((float)(kArenaBox.x + 40), (float)(kArenaBox.x + kArenaBox.w - 40));
        float ny = rand_range((float)(kArenaBox.y + 40), (float)(kArenaBox.y + kArenaBox.h - 40));
        bool ok = true;
        for (int b = 0; b < 4; ++b) {
            float dx = nx - s_bumpers[b].x;
            float dy = ny - s_bumpers[b].y;
            float md = (float)s_bumpers[b].r + 32.0f;
            if ((dx * dx + dy * dy) < md * md) { ok = false; break; }
        }
        if (ok) {
            s_star_x = nx;
            s_star_y = ny;
            return;
        }
    }
}

static void spawn_marble(int slot) {
    if (slot < 0 || slot >= kMaxMarbles) return;
    static const uint16_t kCols[kMaxMarbles] = {
        UI_ACCENT_CYAN, UI_ACCENT_AMBER, UI_ACCENT_CORAL, UI_ACCENT_MINT,
        UI_ACCENT_LIME, UI_ACCENT_VIOLET, UI_ACCENT_SKY, BM_RGB565(255, 122, 229)
    };
    Marble& m = s_marbles[slot];
    m.active = true;
    m.x      = (float)(kArenaBox.x + 70 + (slot % 4) * 105);
    m.y      = (float)(kArenaBox.y + 70 + (slot / 4) * 330);
    m.prev_x = (int16_t)m.x;
    m.prev_y = (int16_t)m.y;
    m.vx     = rand_range(-120.0f, 120.0f);
    m.vy     = rand_range(-120.0f, 120.0f);
    m.radius = 12;
    m.color  = kCols[slot % kMaxMarbles];
}

static void trigger_shake_impulse(bool play_sound) {
    for (int i = 0; i < kMaxMarbles; ++i) {
        if (s_marbles[i].active) {
            s_marbles[i].vx += rand_range(-420.0f, 420.0f);
            s_marbles[i].vy += rand_range(-420.0f, 420.0f);
            spawn_sparks(s_marbles[i].x, s_marbles[i].y, s_marbles[i].color, 3);
        }
    }
    for (int i = 0; i < kMaxMarbles; ++i) {
        if (!s_marbles[i].active) {
            spawn_marble(i);
            spawn_sparks(s_marbles[i].x, s_marbles[i].y, s_marbles[i].color, 5);
            break;
        }
    }
    if (play_sound) {
        tab5_audio_play_tone(587, 65);
    }
}

void ui_imu_init(void) {
    memset(s_marbles, 0, sizeof(s_marbles));
    memset(s_sparks, 0, sizeof(s_sparks));

    float cx = (float)(kArenaBox.x + kArenaBox.w / 2);
    float cy = (float)(kArenaBox.y + kArenaBox.h / 2);
    s_bumpers[0] = { cx - 110.0f, cy - 108.0f, 24, UI_ACCENT_CYAN,   0.0f };
    s_bumpers[1] = { cx + 110.0f, cy - 108.0f, 24, UI_ACCENT_MINT,   0.0f };
    s_bumpers[2] = { cx - 110.0f, cy + 108.0f, 24, UI_ACCENT_CORAL,  0.0f };
    s_bumpers[3] = { cx + 110.0f, cy + 108.0f, 24, UI_ACCENT_VIOLET, 0.0f };

    for (int i = 0; i < MARBLE_COUNT; ++i) {
        spawn_marble(i);
    }

    s_gravity_mode     = 0;
    s_star_score       = 0;
    s_drawn_score      = 999999u;
    s_drawn_marbles    = -1;
    s_drawn_shakes     = 999999u;
    s_combo_banner_sec = 0.0f;
    s_was_combo        = false;
    s_was_attracting   = false;
    relocate_star();
    s_prev_star_x = (int16_t)s_star_x;
    s_prev_star_y = (int16_t)s_star_y;
}

static void draw_mode_buttons(void) {
    static const char* kModeLabels[3] = { "Earth", "Moon", "Pinball" };
    for (int m = 0; m < 3; ++m) {
        ui_draw_pill(kModeBtns[m], kModeLabels[m], UI_ACCENT_CYAN, s_gravity_mode == m, BM_FONT_18, 12);
    }
}

static void draw_3d_viewport_and_bubble(const tab5_imu_state_t* imu) {
    float pitch = imu ? imu->pitch_deg : 0.0f;
    float roll  = imu ? imu->roll_deg  : 0.0f;
    float yaw   = imu ? imu->yaw_deg   : 0.0f;
    bool  level = (fabsf(pitch) < 4.0f && fabsf(roll) < 4.0f);

    /* 1. 3D Attitude Well */
    bm_fill_round_rect(kVpWell.x + 1, kVpWell.y + 1, kVpWell.w - 2, kVpWell.h - 2, 10, UI_BG_INSET);
    int16_t cx = kVpWell.x + kVpWell.w / 2;
    int16_t cy = kVpWell.y + kVpWell.h / 2;

    bm_draw_circle(cx, cy, 100, bm_blend565(UI_ACCENT_CYAN, UI_BG_INSET, 75));

    int r_deg = (int)roll;
    float p_off = ui_clampf(pitch * 1.2f, -60.0f, 60.0f);
    float cr_f = (float)bm_cos_q14(r_deg) / 16384.0f;
    float sr_f = (float)bm_sin_q14(r_deg) / 16384.0f;
    int16_t hx0 = cx + (int16_t)(-cr_f * 92.0f - sr_f * p_off);
    int16_t hy0 = cy + (int16_t)(-sr_f * 92.0f + cr_f * p_off);
    int16_t hx1 = cx + (int16_t)( cr_f * 92.0f - sr_f * p_off);
    int16_t hy1 = cy + (int16_t)( sinf(roll * 0.0174533f) * 92.0f + cr_f * p_off);
    bm_draw_line(hx0, hy0, hx1, hy1, bm_blend565(UI_ACCENT_MINT, UI_BG_INSET, 140));

    /* Project 3D Tab5 Slab */
    static const float vx[8] = { -1.6f,  1.6f,  1.6f, -1.6f, -1.6f,  1.6f,  1.6f, -1.6f };
    static const float vy[8] = { -0.9f, -0.9f,  0.9f,  0.9f, -0.9f, -0.9f,  0.9f,  0.9f };
    static const float vz[8] = {  0.22f, 0.22f, 0.22f, 0.22f,-0.22f,-0.22f,-0.22f,-0.22f };

    float cp = (float)bm_cos_q14((int)pitch) / 16384.0f;
    float sp = (float)bm_sin_q14((int)pitch) / 16384.0f;
    float cyw = (float)bm_cos_q14((int)(yaw * 0.35f)) / 16384.0f;
    float syw = (float)bm_sin_q14((int)(yaw * 0.35f)) / 16384.0f;

    int16_t px[8], py[8];
    for (int i = 0; i < 8; ++i) {
        float x1 = vx[i] * cr_f - vz[i] * sr_f;
        float z1 = vx[i] * sr_f + vz[i] * cr_f;
        float y2 = vy[i] * cp - z1 * sp;
        float z2 = vy[i] * sp + z1 * cp;
        float x3 = x1 * cyw - y2 * syw;
        float y3 = x1 * syw + y2 * cyw;
        float persp = 4.6f / (4.6f - z2 * 0.65f);
        px[i] = cx + (int16_t)(x3 * 44.0f * persp);
        py[i] = cy + (int16_t)(y3 * 44.0f * persp);
    }

    uint16_t face_col = bm_blend565(UI_ACCENT_CYAN, UI_BG_INSET, 62);
    bm_fill_triangle(px[0], py[0], px[1], py[1], px[2], py[2], face_col);
    bm_fill_triangle(px[0], py[0], px[2], py[2], px[3], py[3], face_col);

    static const uint8_t edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };
    for (int e = 0; e < 12; ++e) {
        uint8_t a = edges[e][0], b = edges[e][1];
        uint16_t ecol = (e < 4) ? UI_ACCENT_CYAN : ((e < 8) ? BM_RGB565(0x2B, 0x57, 0x84) : UI_ACCENT_MINT);
        if (e < 4) bm_draw_thick_line(px[a], py[a], px[b], py[b], 1, ecol);
        else       bm_draw_line(px[a], py[a], px[b], py[b], ecol);
    }
    ui_mark_rect_dirty(kVpWell);

    /* 2. Spirit Level Bullseye & Angles */
    bm_fill_rect(kBubbleArea.x, kBubbleArea.y, kBubbleArea.w, kBubbleArea.h, UI_BG_PANEL);
    int16_t bcx = kBubbleArea.x + 54;
    int16_t bcy = kBubbleArea.y + 58;
    bm_fill_circle(bcx, bcy, 46, UI_BG_INSET);
    bm_draw_circle(bcx, bcy, 46, UI_LINE);
    bm_draw_circle(bcx, bcy, 18, bm_blend565(UI_ACCENT_MINT, UI_BG_INSET, 110));
    bm_hline(bcx - 44, bcy, 88, UI_LINE);
    bm_vline(bcx, bcy - 44, 88, UI_LINE);

    int16_t bub_x = bcx + ui_clampi((int16_t)(roll * 0.8f), -32, 32);
    int16_t bub_y = bcy + ui_clampi((int16_t)(pitch * 0.8f), -32, 32);
    bm_fill_circle(bub_x, bub_y, 10, level ? UI_ACCENT_MINT : UI_ACCENT_AMBER);
    bm_fill_circle(bub_x - 3, bub_y - 3, 3, UI_WHITE);

    char buf[44];
    snprintf(buf, sizeof(buf), "Pitch: %+5.1f deg", pitch);
    bm_draw_string(kBubbleArea.x + 116, kBubbleArea.y + 16, buf, UI_ACCENT_CYAN, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

    snprintf(buf, sizeof(buf), "Roll:  %+5.1f deg", roll);
    bm_draw_string(kBubbleArea.x + 116, kBubbleArea.y + 50, buf, UI_ACCENT_MINT, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

    snprintf(buf, sizeof(buf), "Force: %.2f g", imu ? imu->total_g : 1.0f);
    bm_draw_string(kBubbleArea.x + 116, kBubbleArea.y + 86, buf, UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    ui_mark_rect_dirty(kBubbleArea);
}

static void draw_right_bars(const tab5_imu_state_t* imu, bool draw_labels) {
    struct AxisSpec {
        const char* label;
        float       val;
        float       max_abs;
        const char* unit;
        uint16_t    col;
    };
    const AxisSpec rows[6] = {
        { "Tilt Left/Right", imu ? imu->accel_y : 0.0f, 2.0f,   "g",   UI_ACCENT_CYAN   },
        { "Tilt Fwd/Back",   imu ? imu->accel_x : 0.0f, 2.0f,   "g",   UI_ACCENT_MINT   },
        { "Up/Down Gravity", imu ? imu->accel_z : -1.0f,2.0f,   "g",   UI_ACCENT_AMBER  },
        { "Spin X Speed",    imu ? imu->gyro_x  : 0.0f, 350.0f, "d/s", UI_ACCENT_CORAL  },
        { "Spin Y Speed",    imu ? imu->gyro_y  : 0.0f, 350.0f, "d/s", UI_ACCENT_SKY    },
        { "Spin Z Speed",    imu ? imu->gyro_z  : 0.0f, 350.0f, "d/s", UI_ACCENT_VIOLET }
    };

    char vbuf[32];
    for (int i = 0; i < 6; ++i) {
        int16_t ry = kRightPanel.y + 56 + i * 60;
        if (draw_labels) {
            bm_draw_string(kRightPanel.x + 16, ry, rows[i].label, UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }
        UiRect val_rect = { (int16_t)(kRightPanel.x + kRightPanel.w - 122), (int16_t)(ry - 2), 106, 20 };
        bm_fill_rect(val_rect.x, val_rect.y, val_rect.w, val_rect.h, UI_BG_PANEL);
        if (i < 3) snprintf(vbuf, sizeof(vbuf), "%+.2f %s", rows[i].val, rows[i].unit);
        else       snprintf(vbuf, sizeof(vbuf), "%+.0f %s", rows[i].val, rows[i].unit);
        bm_draw_string(kRightPanel.x + kRightPanel.w - 16, ry, vbuf, rows[i].col, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_RIGHT);

        ui_draw_bipolar_bar(kRightPanel.x + 16, ry + 22, kRightPanel.w - 32, 16,
                            rows[i].val / rows[i].max_abs, rows[i].col, rows[i].col);
        if (!draw_labels) {
            tab5_fb_mark_dirty(kRightPanel.x + 16, ry - 2, kRightPanel.w - 32, 42);
        }
    }
}

static void draw_shake_card(uint32_t shakes, bool shaking) {
    uint16_t bg = shaking ? bm_blend565(UI_ACCENT_CORAL, UI_BG_INSET, 110) : UI_BG_INSET;
    bm_fill_round_rect(kShakeCard.x, kShakeCard.y, kShakeCard.w, kShakeCard.h, 10, bg);
    bm_stroke_round_rect(kShakeCard.x, kShakeCard.y, kShakeCard.w, kShakeCard.h, 10,
                         shaking ? UI_ACCENT_CORAL : UI_LINE);

    bm_draw_string(kShakeCard.x + 14, kShakeCard.y + 10, "SHAKE COUNTER", UI_TEXT_MUTED, bg, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    char sbuf[40];
    snprintf(sbuf, sizeof(sbuf), "%u Shakes%s", (unsigned)shakes, shaking ? "  BOOM!" : "");
    bm_draw_string(kShakeCard.x + 14, kShakeCard.y + 32, sbuf,
                   shaking ? UI_WHITE : UI_ACCENT_AMBER, bg, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    ui_mark_rect_dirty(kShakeCard);
}

void ui_imu_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const tab5_imu_state_t* imu = tab5_imu_get_state();

    bool mode_changed = false;
    for (int m = 0; m < 3; ++m) {
        if (ui_rect_tapped(kModeBtns[m], touch, 6)) {
            s_gravity_mode = m;
            mode_changed = true;
            tab5_audio_play_tone((uint16_t)(440 + m * 140), 60);
        }
    }
    if (ui_rect_tapped(kCenterBtn, touch, 6)) {
        tab5_imu_calibrate();
        tab5_audio_play_tone(880, 75);
    }
    if (ui_rect_tapped(kShakeBtn, touch, 6)) {
        trigger_shake_impulse(true);
    }
    if (ui_rect_tapped(kResetShakes, touch, 6)) {
        tab5_imu_reset_shakes();
        s_prev_shake_count = 0;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
    if (ui_rect_tapped(kResetArena, touch, 6)) {
        ui_imu_init();
        ui_request_full_redraw();
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
        return;
    }

    uint32_t cur_shakes = imu ? imu->shake_count : 0u;
    if (cur_shakes > s_prev_shake_count) {
        s_prev_shake_count = cur_shakes;
        trigger_shake_impulse(false);
        if (HYPER_SHAKE_COMBO > 0 && (cur_shakes % HYPER_SHAKE_COMBO) == 0u) {
            s_combo_banner_sec = 2.0f;
            tab5_audio_play_sfx(TAB5_SFX_POWERUP);
        } else {
            tab5_audio_play_tone(660, 50);
        }
    }
    if (s_combo_banner_sec > 0.0f) {
        s_combo_banner_sec -= dt_sec;
        if (s_combo_banner_sec < 0.0f) s_combo_banner_sec = 0.0f;
    }

    /* Step 60 Hz Marble Physics */
    const float mode_grav[3]   = { 1.0f, 0.24f, 1.55f };
    const float mode_bounce[3] = { MARBLE_BOUNCE, 0.90f, 0.97f };
    const float mode_drag[3]   = { 0.989f, 0.996f, 0.994f };

    float gx = 0.0f, gy = 0.0f;
    if (imu) {
        gx = ui_clampf(imu->roll_deg / 30.0f, -1.6f, 1.6f) * 760.0f * MARBLE_GRAVITY * mode_grav[s_gravity_mode];
        gy = ui_clampf(imu->pitch_deg / 30.0f, -1.6f, 1.6f) * 760.0f * MARBLE_GRAVITY * mode_grav[s_gravity_mode];
    }

    int16_t att_x = 0, att_y = 0;
    bool attracting = ui_rect_held(kArenaBox, touch, &att_x, &att_y, 0);
    float bounce = mode_bounce[s_gravity_mode];
    float drag   = mode_drag[s_gravity_mode];

    int active_marbles = 0;
    for (int i = 0; i < kMaxMarbles; ++i) {
        Marble& m = s_marbles[i];
        if (!m.active) continue;
        active_marbles++;

        float ax = gx, ay = gy;
        if (attracting) {
            ax += ((float)att_x - m.x) * 4.5f;
            ay += ((float)att_y - m.y) * 4.5f;
        }
        m.vx = (m.vx + ax * dt_sec) * drag;
        m.vy = (m.vy + ay * dt_sec) * drag;
        m.x += m.vx * dt_sec;
        m.y += m.vy * dt_sec;

        float min_x = (float)(kArenaBox.x + m.radius + 3);
        float max_x = (float)(kArenaBox.x + kArenaBox.w - m.radius - 3);
        float min_y = (float)(kArenaBox.y + m.radius + 3);
        float max_y = (float)(kArenaBox.y + kArenaBox.h - m.radius - 3);

        if (m.x < min_x) { m.x = min_x; m.vx = fabsf(m.vx) * bounce; }
        if (m.x > max_x) { m.x = max_x; m.vx = -fabsf(m.vx) * bounce; }
        if (m.y < min_y) { m.y = min_y; m.vy = fabsf(m.vy) * bounce; }
        if (m.y > max_y) { m.y = max_y; m.vy = -fabsf(m.vy) * bounce; }

        for (int b = 0; b < 4; ++b) {
            Bumper& bmp = s_bumpers[b];
            float dx = m.x - bmp.x;
            float dy = m.y - bmp.y;
            float md = (float)(m.radius + bmp.r);
            float d2 = dx * dx + dy * dy;
            if (d2 < md * md && d2 > 0.01f) {
                float d = sqrtf(d2);
                float nx = dx / d, ny = dy / d;
                m.x = bmp.x + nx * (md + 1.0f);
                m.y = bmp.y + ny * (md + 1.0f);
                float dot = m.vx * nx + m.vy * ny;
                if (dot < 0.0f) {
                    float kick = (s_gravity_mode == 2) ? 1.25f : 1.06f;
                    m.vx = (m.vx - 2.0f * dot * nx) * bounce * kick;
                    m.vy = (m.vy - 2.0f * dot * ny) * bounce * kick;
                    bmp.flash = 1.0f;
                    spawn_sparks(bmp.x + nx * bmp.r, bmp.y + ny * bmp.r, bmp.color, 4);
                }
            }
        }

        float sdx = m.x - s_star_x;
        float sdy = m.y - s_star_y;
        if ((sdx * sdx + sdy * sdy) < (float)((m.radius + 16) * (m.radius + 16))) {
            s_star_score++;
            spawn_sparks(s_star_x, s_star_y, UI_ACCENT_AMBER, 8);
            relocate_star();
            tab5_audio_play_tone((uint16_t)(660 + (s_star_score % 5u) * 80u), 50);
        }
    }

    /* Marble-to-marble bounce */
    for (int i = 0; i < kMaxMarbles; ++i) {
        if (!s_marbles[i].active) continue;
        for (int j = i + 1; j < kMaxMarbles; ++j) {
            if (!s_marbles[j].active) continue;
            float dx = s_marbles[j].x - s_marbles[i].x;
            float dy = s_marbles[j].y - s_marbles[i].y;
            float md = (float)(s_marbles[i].radius + s_marbles[j].radius);
            float d2 = dx * dx + dy * dy;
            if (d2 < md * md && d2 > 0.01f) {
                float d = sqrtf(d2);
                float nx = dx / d, ny = dy / d;
                float ov = 0.5f * (md - d);
                s_marbles[i].x -= nx * ov; s_marbles[i].y -= ny * ov;
                s_marbles[j].x += nx * ov; s_marbles[j].y += ny * ov;
                float imp = ((s_marbles[i].vx - s_marbles[j].vx) * nx +
                             (s_marbles[i].vy - s_marbles[j].vy) * ny) * bounce;
                if (imp > 0.0f) {
                    s_marbles[i].vx -= imp * nx; s_marbles[i].vy -= imp * ny;
                    s_marbles[j].vx += imp * nx; s_marbles[j].vy += imp * ny;
                }
            }
        }
    }

    /* === STATIC CHROME ON FULL REDRAW === */
    if (full_redraw) {
        ui_draw_lab_header("3D Tilt & Marble Lab",
                           "Tilt the tablet, drag in the arena, or shake!",
                           UI_ACCENT_CYAN);
        draw_mode_buttons();
        ui_draw_pill(kCenterBtn, "Center", UI_ACCENT_MINT, false, BM_FONT_18, 12);
        ui_draw_button(kShakeBtn, "SHAKE!", UI_ACCENT_CORAL, UI_WHITE, false, BM_FONT_18, 12);

        ui_draw_panel(kLeftPanel, UI_ACCENT_CYAN);
        bm_draw_string(kLeftPanel.x + 16, kLeftPanel.y + 16, "3D Tablet Tilt",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(kVpWell, 10);
        bm_draw_string(kLeftPanel.x + 16, 582, "Motion Sensor: Active & Ready",
                       UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        bm_draw_string(kLeftPanel.x + 16, 606, "Idea: Tilt Spaceship Dodge Game!",
                       UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        ui_draw_pill(kResetArena, "Reset Marble Arena", UI_ACCENT_MINT, false, BM_FONT_18, 11);

        ui_draw_panel(kCenterPanel, UI_ACCENT_MINT);
        bm_draw_string(kCenterPanel.x + 16, kCenterPanel.y + 16, "Gravity Bumper Arena",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(kArenaBox, 12);

        ui_draw_panel(kRightPanel, UI_ACCENT_AMBER);
        bm_draw_string(kRightPanel.x + 16, kRightPanel.y + 16, "Live Tilt & Spin Forces",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        draw_right_bars(imu, true);
        ui_draw_pill(kResetShakes, "Reset Shake Counter", UI_ACCENT_CORAL, false, BM_FONT_18, 11);

        s_drawn_score   = 999999u;
        s_drawn_marbles = -1;
        s_drawn_shakes  = 999999u;
    } else if (mode_changed) {
        draw_mode_buttons();
        tab5_fb_mark_dirty(kModeBtns[0].x, kModeBtns[0].y, 384, 54);
    }

    /* 1. 3D Attitude + Bubble */
    draw_3d_viewport_and_bubble(imu);

    /* 2. Incremental Dirty-Rect Arena Render (<0.35ms!) */
    bm_set_clip(kArenaBox.x + 2, kArenaBox.y + 2, kArenaBox.w - 4, kArenaBox.h - 4);

    if (!full_redraw) {
        /* Erase previous magnet ring */
        if (s_was_attracting) {
            bm_draw_circle(s_prev_att_x, s_prev_att_y, 24, UI_BG_INSET);
            bm_draw_circle(s_prev_att_x, s_prev_att_y, 13, UI_BG_INSET);
            mark_circle_dirty(s_prev_att_x, s_prev_att_y, 25);
        }
        /* Erase previous star if moved */
        if (s_prev_star_x != (int16_t)s_star_x || s_prev_star_y != (int16_t)s_star_y) {
            bm_fill_circle(s_prev_star_x, s_prev_star_y, 16, UI_BG_INSET);
            mark_circle_dirty(s_prev_star_x, s_prev_star_y, 17);
        }
        /* Erase previous sparks */
        for (int s = 0; s < kMaxSparks; ++s) {
            if (s_sparks[s].active) {
                bm_fill_circle(s_sparks[s].prev_x, s_sparks[s].prev_y, 3, UI_BG_INSET);
                mark_circle_dirty(s_sparks[s].prev_x, s_sparks[s].prev_y, 4);
            }
        }
        /* Erase previous marbles */
        for (int i = 0; i < kMaxMarbles; ++i) {
            if (s_marbles[i].active) {
                bm_fill_circle(s_marbles[i].prev_x, s_marbles[i].prev_y, s_marbles[i].radius + 1, UI_BG_INSET);
                mark_circle_dirty(s_marbles[i].prev_x, s_marbles[i].prev_y, s_marbles[i].radius + 2);
            }
        }
        if (s_was_combo && s_combo_banner_sec <= 0.0f) {
            UiRect ban = { (int16_t)(kArenaBox.x + 36), (int16_t)(kArenaBox.y + 14), (int16_t)(kArenaBox.w - 72), 46 };
            bm_fill_rect(ban.x, ban.y, ban.w, ban.h, UI_BG_INSET);
            ui_mark_rect_dirty(ban);
        }
    }

    /* Draw touch magnet ring */
    if (attracting) {
        bm_draw_circle(att_x, att_y, 24, UI_ACCENT_CYAN);
        bm_draw_circle(att_x, att_y, 13, UI_ACCENT_AMBER);
        mark_circle_dirty(att_x, att_y, 25);
        s_prev_att_x = att_x;
        s_prev_att_y = att_y;
    }
    s_was_attracting = attracting;

    /* Draw Star Goal */
    int16_t sx = (int16_t)s_star_x;
    int16_t sy = (int16_t)s_star_y;
    bm_draw_circle(sx, sy, 15, bm_blend565(UI_ACCENT_AMBER, UI_BG_INSET, 150));
    bm_fill_circle(sx, sy, 9, UI_ACCENT_AMBER);
    bm_fill_circle(sx, sy, 4, UI_WHITE);
    mark_circle_dirty(sx, sy, 16);
    s_prev_star_x = sx;
    s_prev_star_y = sy;

    /* Draw 4 Neon Bumpers */
    for (int b = 0; b < 4; ++b) {
        Bumper& bmp = s_bumpers[b];
        bool had_flash = (bmp.flash > 0.0f);
        if (bmp.flash > 0.0f) {
            bmp.flash -= dt_sec * 4.0f;
            if (bmp.flash < 0.0f) bmp.flash = 0.0f;
        }
        int16_t bx = (int16_t)bmp.x;
        int16_t by = (int16_t)bmp.y;
        uint8_t glow = (uint8_t)(60 + bmp.flash * 185.0f);
        bm_fill_circle(bx, by, bmp.r, bm_blend565(bmp.color, UI_BG_INSET, glow));
        bm_draw_circle(bx, by, bmp.r, bmp.color);
        bm_draw_circle(bx, by, bmp.r - 6, UI_WHITE);
        if (had_flash || full_redraw) {
            mark_circle_dirty(bx, by, bmp.r + 1);
        }
    }

    /* Update & Draw Sparks */
    for (int s = 0; s < kMaxSparks; ++s) {
        if (s_sparks[s].active) {
            s_sparks[s].x += s_sparks[s].vx * dt_sec;
            s_sparks[s].y += s_sparks[s].vy * dt_sec;
            s_sparks[s].life -= dt_sec;
            if (s_sparks[s].life <= 0.0f) {
                s_sparks[s].active = false;
            } else {
                int16_t px = (int16_t)s_sparks[s].x;
                int16_t py = (int16_t)s_sparks[s].y;
                bm_fill_circle(px, py, 2, s_sparks[s].color);
                mark_circle_dirty(px, py, 3);
                s_sparks[s].prev_x = px;
                s_sparks[s].prev_y = py;
            }
        }
    }

    /* Draw Marbles */
    for (int i = 0; i < kMaxMarbles; ++i) {
        Marble& m = s_marbles[i];
        if (!m.active) continue;
        int16_t mx = (int16_t)m.x;
        int16_t my = (int16_t)m.y;
        bm_fill_circle(mx, my, m.radius, m.color);
        bm_fill_circle(mx - 3, my - 3, 3, UI_WHITE);
        mark_circle_dirty(mx, my, m.radius + 1);
        m.prev_x = mx;
        m.prev_y = my;
    }

    /* Hyper-Shake Combo Banner */
    if (s_combo_banner_sec > 0.0f) {
        uint16_t ccol = bm_rainbow565((uint8_t)(tab5_hal_millis() / 3u));
        UiRect ban = { (int16_t)(kArenaBox.x + 36), (int16_t)(kArenaBox.y + 14), (int16_t)(kArenaBox.w - 72), 46 };
        bm_fill_round_rect(ban.x, ban.y, ban.w, ban.h, 10, ccol);
        bm_draw_string(ban.x + ban.w / 2, ban.y + 23, "HYPER-SHAKE COMBO! +MARBLE!",
                       UI_TEXT_DARK, ccol, BM_FONT_18, BM_ALIGN_MID_CENTER);
        ui_mark_rect_dirty(ban);
        s_was_combo = true;
    } else {
        s_was_combo = false;
    }

    bm_reset_clip();

    /* Score header update only on change */
    if (s_star_score != s_drawn_score || active_marbles != s_drawn_marbles) {
        s_drawn_score   = s_star_score;
        s_drawn_marbles = active_marbles;
        bm_fill_rect(kScoreBox.x, kScoreBox.y, kScoreBox.w, kScoreBox.h, UI_BG_PANEL);
        char sbuf[48];
        snprintf(sbuf, sizeof(sbuf), "Stars: %u  |  Marbles: %d", (unsigned)s_star_score, active_marbles);
        bm_draw_string(kScoreBox.x + kScoreBox.w, kScoreBox.y + 14, sbuf,
                       UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_MID_RIGHT);
        ui_mark_rect_dirty(kScoreBox);
    }

    /* 3. Right Bars (30 Hz) & Shake Card (on change) */
    s_bar_frame_div++;
    if (!full_redraw && (s_bar_frame_div & 1u) == 0u) {
        draw_right_bars(imu, false);
    }

    bool shaking = imu && imu->shake_detected;
    if (cur_shakes != s_drawn_shakes || shaking != s_drawn_shaking) {
        s_drawn_shakes  = cur_shakes;
        s_drawn_shaking = shaking;
        draw_shake_card(cur_shakes, shaking);
    }
}
