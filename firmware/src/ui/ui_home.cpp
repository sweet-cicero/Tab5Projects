/**
 * @file ui_home.cpp
 * @brief Screen 1 (`ui_home`): Bare-Metal 60 FPS Explorer Mission Control Launcher
 *
 * Retained static 3+2 capability card chrome + tiny 60x60 animated sensor icons (<0.4ms/frame!)
 * and throttled 4 Hz live telemetry readouts for instant touch response.
 */

#include "ui_common.h"

static float    s_anim_phase      = 0.0f;
static int      s_radar_deg       = 0;
static uint32_t s_last_telem_ms   = 0;
static int      s_prev_held_card  = -1;
static bool     s_prev_chime_held = false;

static const UiRect kChimeBtn   = { 1044, 84, 218, 52 };
static const UiRect kTickerRect = { 0, 682, TAB5_SCREEN_W, 38 };

struct HomeCardSpec {
    Tab5ScreenId target;
    const char*  title;
    const char*  desc1;
    const char*  desc2;
    const char*  idea;
    const char*  hw_summary;
    uint16_t     accent;
};

static const HomeCardSpec kCards[5] = {
    {
        TAB5_SCREEN_IMU,
        "Tilt & Gravity Marble",
        "Tilt and shake the tablet to steer marbles",
        "and rotate a 3D model in real time!",
        "Idea: Build a tilt spaceship dodge game!",
        "3D Motion Sensor",
        UI_ACCENT_CYAN
    },
    {
        TAB5_SCREEN_WIRELESS,
        "Wi-Fi & Bluetooth Radar",
        "Sweep the room for invisible radio waves",
        "and track how close nearby gadgets are!",
        "Idea: Make a Hot-or-Cold treasure radar!",
        "Wireless Radio",
        UI_ACCENT_MINT
    },
    {
        TAB5_SCREEN_CAMERA,
        "Camera & Filter Studio",
        "Try Thermal Heat Vision, Cyber Glow,",
        "Robot Vision, and snap live photos!",
        "Idea: Build a spy night-vision camera!",
        "Front HD Camera",
        UI_ACCENT_CORAL
    },
    {
        TAB5_SCREEN_AUDIO,
        "Stereo Mics, Sound Rainbow & Piano",
        "Clap or talk to bounce the 32-color sound rainbow, then jam on the",
        "8-key synthesizer piano and 4 arcade laser, robot & siren pads!",
        "Idea: Build a clap-activated room alarm, voice game, or drum machine!",
        "Dual Front Microphones & Speaker",
        UI_ACCENT_SKY
    },
    {
        TAB5_SCREEN_HARDWARE,
        "5-Finger Paint, Stopwatch & Gadget Deck",
        "Paint glowing trails with all 5 fingers at once, burst fireworks,",
        "race the stopwatch, check battery power, and switch robot lights!",
        "Idea: Build a 5-finger fireworks toy, race timer, or glowing robot!",
        "5-Finger Touch, Battery, Clock & Ports",
        UI_ACCENT_LIME
    }
};

/* Spacious 3 + 2 Grid inside y = 144..674, x = 18..1262 */
static UiRect home_card_rect(int idx) {
    if (idx < 3) {
        return UiRect{ (int16_t)(18 + idx * (404 + 16)), 144, 404, 256 };
    }
    int bcol = idx - 3;
    return UiRect{ (int16_t)(18 + bcol * (614 + 16)), 412, 614, 260 };
}

static UiRect card_art_rect(const UiRect& r) {
    return UiRect{ (int16_t)(r.x + r.w - 76), (int16_t)(r.y + 16), 60, 60 };
}

static UiRect card_pill_rect(const UiRect& r) {
    return UiRect{ (int16_t)(r.x + 16), (int16_t)(r.y + 150), (int16_t)(r.w - 32), 38 };
}

static void draw_card_mini_art(int idx, const UiRect& ar, uint16_t bg_fill) {
    bm_fill_rect(ar.x, ar.y, ar.w, ar.h, bg_fill);
    int16_t cx = ar.x + ar.w / 2;
    int16_t cy = ar.y + ar.h / 2;

    const tab5_imu_state_t*   imu = tab5_imu_get_state();
    const tab5_audio_state_t* aud = tab5_audio_get_state();

    switch (idx) {
        case 0: { /* Live Tilting Horizon + Marble */
            bm_draw_circle(cx, cy, 26, bm_blend565(UI_ACCENT_CYAN, bg_fill, 130));
            int roll_deg = imu ? (int)imu->roll_deg : ((bm_sin_q14((int)(s_anim_phase * 90.0f)) * 18) >> 14);
            int16_t dx = (int16_t)((bm_cos_q14(roll_deg) * 20) >> 14);
            int16_t dy = (int16_t)((bm_sin_q14(roll_deg) * 20) >> 14);
            bm_draw_thick_line(cx - dx, cy - dy, cx + dx, cy + dy, 1, UI_ACCENT_CYAN);
            int16_t mx = cx + ui_clampi((int16_t)((imu ? imu->roll_deg : 0.0f) * 0.4f), -13, 13);
            int16_t my = cy + ui_clampi((int16_t)((imu ? imu->pitch_deg : 0.0f) * 0.4f), -13, 13);
            bm_fill_circle(mx, my, 5, UI_ACCENT_AMBER);
            break;
        }
        case 1: { /* Live Spinning Mini Radar */
            bm_draw_circle(cx, cy, 26, bm_blend565(UI_ACCENT_MINT, bg_fill, 135));
            bm_draw_circle(cx, cy, 15, bm_blend565(UI_ACCENT_MINT, bg_fill, 85));
            for (int t = 0; t < 4; ++t) {
                int a = s_radar_deg - t * 10;
                uint16_t c = bm_blend565(UI_ACCENT_MINT, bg_fill, (uint8_t)(220 - t * 48));
                bm_draw_line(cx, cy,
                             cx + (int16_t)((bm_cos_q14(a) * 24) >> 14),
                             cy + (int16_t)((bm_sin_q14(a) * 24) >> 14), c);
            }
            bm_fill_circle(cx + 10, cy - 9, 3, UI_ACCENT_LIME);
            bm_fill_circle(cx - 11, cy + 8, 3, UI_ACCENT_CYAN);
            break;
        }
        case 2: { /* Camera Lens Pulse */
            bm_fill_round_rect(cx - 25, cy - 18, 50, 36, 8, bm_blend565(UI_ACCENT_CORAL, bg_fill, 50));
            bm_stroke_round_rect(cx - 25, cy - 18, 50, 36, 8, UI_ACCENT_CORAL);
            int16_t r_pulse = (int16_t)(11 + ((bm_sin_q14((int)(s_anim_phase * 180.0f)) * 2) >> 14));
            bm_draw_circle(cx, cy, r_pulse, UI_ACCENT_AMBER);
            bm_fill_circle(cx, cy, 5, UI_ACCENT_CORAL);
            bm_fill_circle(cx - 2, cy - 2, 2, UI_WHITE);
            break;
        }
        case 3: { /* Live 5-Bar Mini Sound Rainbow */
            static const uint16_t bcols[5] = { UI_ACCENT_CYAN, UI_ACCENT_SKY, UI_ACCENT_MINT, UI_ACCENT_AMBER, UI_ACCENT_CORAL };
            for (int b = 0; b < 5; ++b) {
                float v = 0.3f + 0.25f * ((float)bm_sin_q14((int)(s_anim_phase * 220.0f) + b * 55) / 16384.0f);
                if (aud && aud->fft_bands[b * 5 + 2] > 0.05f) {
                    v = ui_clampf(0.18f + aud->fft_bands[b * 5 + 2] * 0.82f, 0.18f, 1.0f);
                }
                int16_t bh = (int16_t)(10.0f + v * 34.0f);
                int16_t bx = (int16_t)(cx - 23 + b * 10);
                bm_fill_round_rect(bx, cy + 22 - bh, 7, bh, 3, bcols[b]);
            }
            break;
        }
        default: { /* 5-Point Constellation */
            bm_fill_round_rect(cx - 22, cy - 18, 44, 36, 8, bm_blend565(UI_ACCENT_LIME, bg_fill, 45));
            bm_stroke_round_rect(cx - 22, cy - 18, 44, 36, 8, UI_ACCENT_LIME);
            int16_t dy = (int16_t)((bm_sin_q14((int)(s_anim_phase * 150.0f)) * 4) >> 14);
            bm_draw_line(cx - 11, cy + 5, cx, cy - 6 + dy, UI_ACCENT_CYAN);
            bm_draw_line(cx, cy - 6 + dy, cx + 11, cy + 5, UI_ACCENT_AMBER);
            bm_fill_circle(cx - 11, cy + 5, 4, UI_ACCENT_CYAN);
            bm_fill_circle(cx, cy - 6 + dy, 4, UI_ACCENT_AMBER);
            bm_fill_circle(cx + 11, cy + 5, 4, UI_ACCENT_CORAL);
            break;
        }
    }
}

static void draw_card_live_pill(int idx, const UiRect& pb) {
    const HomeCardSpec&          c   = kCards[idx];
    const tab5_imu_state_t*      imu = tab5_imu_get_state();
    const tab5_wireless_state_t* wl  = tab5_wireless_get_state();
    const tab5_camera_state_t*   cam = tab5_camera_get_state();
    const tab5_audio_state_t*    aud = tab5_audio_get_state();
    const tab5_power_state_t*    pwr = tab5_power_get_state();

    bm_fill_round_rect(pb.x, pb.y, pb.w, pb.h, 8, UI_BG_INSET);
    bm_stroke_round_rect(pb.x, pb.y, pb.w, pb.h, 8, bm_blend565(c.accent, UI_LINE, 95));

    char buf[72];
    switch (idx) {
        case 0:
            snprintf(buf, sizeof(buf), "Tilt: %+.1f / %+.1f deg  |  Shakes: %u",
                     imu ? imu->pitch_deg : 0.0f,
                     imu ? imu->roll_deg : 0.0f,
                     (unsigned)(imu ? imu->shake_count : 0u));
            break;
        case 1:
            snprintf(buf, sizeof(buf), "%u Wi-Fi Networks  |  %u Bluetooth Gadgets",
                     (unsigned)(wl ? wl->wifi_count : 0u),
                     (unsigned)(wl ? wl->ble_count : 0u));
            break;
        case 2:
            snprintf(buf, sizeof(buf), "Filter: %s  |  Photos Taken: %u",
                     tab5_camera_filter_name(cam ? cam->active_filter : TAB5_CAM_FILTER_NORMAL),
                     (unsigned)(cam ? cam->snapshot_count : 0u));
            break;
        case 3:
            snprintf(buf, sizeof(buf), "Sound: %.0f dB  |  Claps: %u  |  %s",
                     aud ? aud->mic_db : 38.0f,
                     (unsigned)(aud ? aud->clap_count : 0u),
                     (aud && aud->headphones_inserted) ? "Headphones" : "Speaker");
            break;
        default:
            snprintf(buf, sizeof(buf), "Battery: %d%% (%.2f V)  |  Stopwatch & Robot Pins Ready",
                     (int)(pwr ? pwr->battery_percent : 95),
                     pwr ? pwr->battery_voltage_v : 8.0f);
            break;
    }

    bm_draw_string(pb.x + 12, pb.y + pb.h / 2, buf,
                   bm_blend565(c.accent, UI_WHITE, 165), UI_BG_INSET,
                   BM_FONT_14, BM_ALIGN_MID_LEFT);
}

static void draw_full_card(int idx, bool held) {
    const HomeCardSpec& c = kCards[idx];
    UiRect r = home_card_rect(idx);
    uint16_t bg_fill = held ? UI_BG_ELEVATED : UI_BG_PANEL;

    ui_draw_panel(r, c.accent, held, 16);

    bm_draw_string(r.x + 18, r.y + 18, c.title, UI_TEXT_PRIMARY, bg_fill, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    bm_draw_string(r.x + 18, r.y + 52, c.desc1, UI_TEXT_MUTED,   bg_fill, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(r.x + 18, r.y + 72, c.desc2, UI_TEXT_MUTED,   bg_fill, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(r.x + 18, r.y + 106, c.idea, UI_ACCENT_AMBER, bg_fill, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    draw_card_mini_art(idx, card_art_rect(r), bg_fill);
    draw_card_live_pill(idx, card_pill_rect(r));

    int16_t fy = r.y + r.h - 52;
    bm_hline(r.x + 16, fy, r.w - 32, UI_LINE);
    bm_draw_string(r.x + 18, fy + 26, c.hw_summary, UI_TEXT_MUTED, bg_fill, BM_FONT_14, BM_ALIGN_MID_LEFT);

    UiRect play_pill = { (int16_t)(r.x + r.w - 130), (int16_t)(fy + 8), 112, 36 };
    bm_fill_round_rect(play_pill.x, play_pill.y, play_pill.w, play_pill.h, 10, c.accent);
    bm_draw_string(play_pill.x + play_pill.w / 2, play_pill.y + play_pill.h / 2,
                   "PLAY ->", UI_TEXT_DARK, c.accent, BM_FONT_18, BM_ALIGN_MID_CENTER);
}

static void draw_bottom_ticker(const tab5_touch_state_t* touch) {
    const tab5_imu_state_t*      imu = tab5_imu_get_state();
    const tab5_wireless_state_t* wl  = tab5_wireless_get_state();
    const tab5_audio_state_t*    aud = tab5_audio_get_state();
    const tab5_power_state_t*    pwr = tab5_power_get_state();

    bm_fill_rect(kTickerRect.x, kTickerRect.y, kTickerRect.w, kTickerRect.h, UI_BG_TOPBAR);
    bm_hline(0, kTickerRect.y, TAB5_SCREEN_W, UI_LINE);

    char left_buf[160];
    snprintf(left_buf, sizeof(left_buf),
             "Tilt: %+.1f / %+.1f deg   |   Radio: %u Wi-Fi, %u BLE   |   Sound: %.0f dB   |   Battery: %d%% (%.2f V)",
             imu ? imu->pitch_deg : 0.0f,
             imu ? imu->roll_deg : 0.0f,
             (unsigned)(wl ? wl->wifi_count : 0u),
             (unsigned)(wl ? wl->ble_count : 0u),
             aud ? aud->mic_db : 38.0f,
             (int)(pwr ? pwr->battery_percent : 95),
             pwr ? pwr->battery_voltage_v : 8.0f);

    bm_draw_string(18, kTickerRect.y + kTickerRect.h / 2, left_buf,
                   UI_TEXT_PRIMARY, UI_BG_TOPBAR, BM_FONT_14, BM_ALIGN_MID_LEFT);

    char right_buf[48];
    snprintf(right_buf, sizeof(right_buf), "Touch: %u/5  |  %.0f FPS",
             (unsigned)(touch ? touch->count : 0u),
             tab5_hal_fps());
    bm_draw_string(TAB5_SCREEN_W - 18, kTickerRect.y + kTickerRect.h / 2, right_buf,
                   UI_ACCENT_CYAN, UI_BG_TOPBAR, BM_FONT_14, BM_ALIGN_MID_RIGHT);
}

void ui_home_init(void) {
    s_anim_phase      = 0.0f;
    s_radar_deg       = 0;
    s_last_telem_ms   = 0;
    s_prev_held_card  = -1;
    s_prev_chime_held = false;
}

void ui_home_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    s_anim_phase += dt_sec;
    s_radar_deg = (s_radar_deg + (int)(140.0f * dt_sec + 1.0f)) % 360;

    if (ui_rect_tapped(kChimeBtn, touch, 8)) {
        tab5_audio_play_sfx(TAB5_SFX_POWERUP);
    }

    int held_card = -1;
    for (int i = 0; i < 5; ++i) {
        UiRect cr = home_card_rect(i);
        if (ui_rect_tapped(cr, touch, 4)) {
            tab5_audio_play_tone((uint16_t)(440 + i * 75), 55);
            ui_navigate(kCards[i].target, false);
            return;
        }
        if (ui_rect_held(cr, touch, nullptr, nullptr, 2)) {
            held_card = i;
        }
    }

    bool chime_held = ui_rect_held(kChimeBtn, touch, nullptr, nullptr, 4);

    if (full_redraw) {
        ui_draw_lab_header("DONNIE'S TAB5 EXPLORER LAB",
                           "Tap any superpower below to play, test sensors, and spark fun ideas to build!",
                           UI_ACCENT_CYAN);
        ui_draw_button(kChimeBtn, "PLAY CHIME!", UI_ACCENT_MINT, UI_TEXT_DARK, chime_held, BM_FONT_18, 12);

        for (int i = 0; i < 5; ++i) {
            draw_full_card(i, held_card == i);
        }
        draw_bottom_ticker(touch);

        s_prev_held_card  = held_card;
        s_prev_chime_held = chime_held;
        s_last_telem_ms   = tab5_hal_millis();
        return;
    }

    /* Incremental press highlights */
    if (chime_held != s_prev_chime_held) {
        s_prev_chime_held = chime_held;
        ui_draw_button(kChimeBtn, "PLAY CHIME!", UI_ACCENT_MINT, UI_TEXT_DARK, chime_held, BM_FONT_18, 12);
        ui_mark_rect_dirty(kChimeBtn);
    }

    if (held_card != s_prev_held_card) {
        int old_c = s_prev_held_card;
        s_prev_held_card = held_card;
        if (old_c >= 0 && old_c < 5) {
            draw_full_card(old_c, false);
            ui_mark_rect_dirty(home_card_rect(old_c));
        }
        if (held_card >= 0 && held_card < 5) {
            draw_full_card(held_card, true);
            ui_mark_rect_dirty(home_card_rect(held_card));
        }
    }

    /* 60 Hz Ultra-Fast Mini Sensor Animations (only five 60x60 boxes!) */
    for (int i = 0; i < 5; ++i) {
        UiRect r  = home_card_rect(i);
        UiRect ar = card_art_rect(r);
        draw_card_mini_art(i, ar, (held_card == i) ? UI_BG_ELEVATED : UI_BG_PANEL);
        ui_mark_rect_dirty(ar);
    }

    /* 4 Hz Throttled Live Telemetry Pills & Bottom Ticker */
    uint32_t now = tab5_hal_millis();
    if (now - s_last_telem_ms >= 250u) {
        s_last_telem_ms = now;
        for (int i = 0; i < 5; ++i) {
            UiRect pb = card_pill_rect(home_card_rect(i));
            draw_card_live_pill(i, pb);
            ui_mark_rect_dirty(pb);
        }
        draw_bottom_ticker(touch);
        ui_mark_rect_dirty(kTickerRect);
    }
}
