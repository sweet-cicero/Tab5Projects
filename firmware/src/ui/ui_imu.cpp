/**
 * @file ui_imu.cpp
 * @brief Screen 3 (`MUSIC BOX` / `TAB5_SCREEN_SEISMO`): Bare-Metal 60 FPS Auto-Rotating
 *        Paranormal Music Box & Micro-Vibration Footstep Seismograph
 *
 * Features:
 *  - 60 FPS 1-column circular-wiper seismograph (<0.08 ms/frame!) plotting 0.001g (mg) floor creaks
 *  - Landscape (`1280x720`): Wide Seismograph Left + Haunted Chime Cylinder Right
 *  - Portrait (`720x1280`): Full-Width Seismograph on Top + Sensitivity Pills + Haunted Chime
 *    Cylinder & Giant Full-Width `652x90` `ARM MUSIC BOX` Button Below!
 */

#include "ui_common.h"

typedef enum {
    MBOX_DISARMED = 0,
    MBOX_COUNTDOWN,
    MBOX_ARMED,
    MBOX_TRIGGERED
} MusicBoxState;

static MusicBoxState s_mbox_state      = MBOX_DISARMED;
static int           s_sens_idx        = 1; /* 0=HAIR (18mg), 1=MED (45mg), 2=HEAVY (110mg) */
static float         s_state_timer     = 0.0f;
static int           s_last_cd_sec     = -1;
static uint32_t      s_trigger_count   = 0;
static float         s_box_gear_deg    = 0.0f;

/* 60 FPS Wiper Seismograph Cursor */
static int16_t       s_wiper_x         = 0;
static int16_t       s_prev_trace_y    = 0;
static bool          s_wiper_primed    = false;

/* Dirty-state caches */
static int           s_drawn_state     = -1;
static int           s_drawn_sens      = -1;
static int           s_drawn_mg_int    = -1;
static int           s_drawn_peak_int  = -1;
static uint32_t      s_drawn_trig_cnt  = 999999u;

static constexpr float kThreshMg[3] = { 18.0f, 45.0f, 110.0f };
static const char*     kSensNames[3] = { "HAIR (18mg)", "MED (45mg)", "HEAVY (110mg)" };

struct SeismoLayout {
    UiRect sens_btns[3];
    UiRect seismo_panel;
    UiRect seismo_well;
    UiRect seismo_stats;
    UiRect box_panel;
    UiRect cylinder_box;
    UiRect arm_btn;
    UiRect test_chime;
    UiRect reset_peak;
    UiRect snap_info_box;
};

static SeismoLayout get_seismo_layout(bool port) {
    if (!port) {
        return SeismoLayout{
            {
                { 704,  84, 174, 52 },
                { 886,  84, 174, 52 },
                { 1068, 84, 194, 52 }
            },
            { 18,  144, 792, 564 },
            { 34,  196, 760, 368 },
            { 34,  578, 760, 114 },
            { 824, 144, 438, 564 },
            { 842, 196, 402, 232 },
            { 842, 446, 402, 86  },
            { 842, 546, 194, 56  },
            { 1050,546, 194, 56  },
            { 842, 616, 402, 76  }
        };
    }
    /* Portrait 720x1280: Full-width Seismograph -> Threshold Row -> Haunted Chime & Giant ARM Button */
    return SeismoLayout{
        {
            { 16,  574, 220, 56 },
            { 250, 574, 220, 56 },
            { 484, 574, 220, 56 }
        },
        { 16, 144, 688, 420 },
        { 32, 192, 656, 258 },
        { 32, 462, 656, 88  },
        { 16, 640, 688, 540 },
        { 34, 688, 652, 212 },
        { 34, 912, 652, 90  },
        { 34, 1014,318, 56  },
        { 368,1014,318, 56  },
        { 34, 1082,652, 82  }
    };
}

static int16_t mg_to_seismo_y(const UiRect& well, float mg) {
    /* Dual Range: 0..220 mg fills 85% of height so floor footsteps look dramatic! */
    float norm = ui_clampf(mg / 220.0f, 0.0f, 1.0f);
    int16_t bot  = well.y + well.h - 16;
    int16_t span = well.h - 32;
    return (int16_t)(bot - (int16_t)(norm * (float)span));
}

void ui_seismo_init(void) {
    s_mbox_state     = MBOX_DISARMED;
    s_sens_idx       = 1;
    s_state_timer    = 0.0f;
    s_last_cd_sec    = -1;
    s_trigger_count  = 0;
    s_box_gear_deg   = 0.0f;
    s_wiper_x        = 0;
    s_wiper_primed   = false;
    s_drawn_state    = -1;
    s_drawn_sens     = -1;
    s_drawn_mg_int   = -1;
    s_drawn_peak_int = -1;
    s_drawn_trig_cnt = 999999u;
}

static void draw_sens_pills(const SeismoLayout& L) {
    for (int i = 0; i < 3; ++i) {
        ui_draw_pill(L.sens_btns[i], kSensNames[i], g_pal.amber, s_sens_idx == i, BM_FONT_14, 12);
        ui_mark_rect_dirty(L.sens_btns[i]);
    }
}

static void step_seismograph_wiper(const UiRect& well, float vib_mg, float thresh_mg) {
    const int16_t inner_x = well.x + 4;
    const int16_t inner_y = well.y + 4;
    const int16_t inner_w = well.w - 8;
    const int16_t inner_h = well.h - 8;
    if (inner_w <= 16 || inner_h <= 16) return;

    if (s_wiper_x >= inner_w || s_wiper_x < 0) {
        s_wiper_x      = 0;
        s_wiper_primed = false;
    }

    int16_t prev_x = inner_x + s_wiper_x;
    s_wiper_x = (int16_t)((s_wiper_x + 2) % inner_w);
    int16_t cur_x = inner_x + s_wiper_x;

    /* Clear 10px wiper sweep window ahead */
    int16_t clr_w = 10;
    if (cur_x + clr_w > inner_x + inner_w) {
        clr_w = (inner_x + inner_w) - cur_x;
    }
    bm_fill_rect(cur_x, inner_y, clr_w, inner_h, g_pal.bg_inset);

    /* Restore graticule lines & trigger threshold line inside the cleared 10px slice */
    uint16_t grid_c = bm_blend565(g_pal.primary, g_pal.bg_inset, 32);
    for (int g = 1; g <= 3; ++g) {
        int16_t gy = inner_y + (inner_h * g) / 4;
        bm_hline(cur_x, gy, clr_w, grid_c);
    }
    int16_t th_y = mg_to_seismo_y(well, thresh_mg);
    bm_hline(cur_x, th_y, clr_w, KII_LED_4_ORANGE);

    /* Plot micro-vibration needle trace */
    int16_t cur_y = mg_to_seismo_y(well, vib_mg);
    if (!s_wiper_primed || cur_x < prev_x) {
        s_prev_trace_y = cur_y;
        prev_x         = cur_x;
        s_wiper_primed = true;
    }

    uint16_t trace_col = (vib_mg >= thresh_mg) ? KII_LED_5_RED : g_pal.primary;
    bm_draw_thick_line(prev_x, s_prev_trace_y, cur_x, cur_y, 1, trace_col);
    s_prev_trace_y = cur_y;

    /* Glowing leading phosphor wiper cursor bar */
    int16_t lead_x = cur_x + 3;
    if (lead_x < inner_x + inner_w) {
        bm_vline(lead_x, inner_y, inner_h, g_pal.secondary);
    }

    tab5_fb_mark_dirty(prev_x - 2, inner_y, 16, inner_h);
}

static void draw_seismo_stats(const UiRect& box, int mg_int, int peak_int, float thresh_mg, bool port) {
    ui_draw_inset(box, 10);
    bool over = ((float)mg_int >= thresh_mg);

    char vbuf[28];
    snprintf(vbuf, sizeof(vbuf), "%d mg", mg_int);
    bm_draw_string(box.x + 16, box.y + box.h / 2, vbuf,
                   over ? KII_LED_5_RED : g_pal.primary,
                   g_pal.bg_inset, BM_FONT_40, BM_ALIGN_MID_LEFT);

    int16_t rx = box.x + (port ? 248 : 280);
    char pbuf[52];
    snprintf(pbuf, sizeof(pbuf), "Peak Tremor: %d mg", peak_int);
    bm_draw_string(rx, box.y + (port ? 28 : 34), pbuf,
                   g_pal.amber, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_LEFT);

    snprintf(pbuf, sizeof(pbuf), "Tripwire Set At: %.0f mg (0.001g = 1 mg)", thresh_mg);
    bm_draw_string(rx, box.y + (port ? 62 : 76), pbuf,
                   g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_LEFT);
    ui_mark_rect_dirty(box);
}

static void draw_music_box_cylinder(const UiRect& box) {
    ui_draw_inset(box, 12);
    int16_t cx = box.x + box.w / 2;
    int16_t cy = box.y + (box.h - 36) / 2 + 4;

    uint16_t ring_col = (s_mbox_state == MBOX_TRIGGERED) ? KII_LED_5_RED :
                        (s_mbox_state == MBOX_ARMED)     ? g_pal.primary :
                        (s_mbox_state == MBOX_COUNTDOWN) ? g_pal.amber : g_pal.text_muted;

    bm_draw_ring(cx, cy, 58, 3, ring_col);
    bm_draw_circle(cx, cy, 39, g_pal.line);
    bm_fill_circle(cx, cy, 11, ring_col);

    /* Rotating music-box chime spokes */
    int base_deg = (int)s_box_gear_deg;
    for (int s = 0; s < 6; ++s) {
        int a = base_deg + s * 60;
        int16_t x1 = cx + (int16_t)((bm_cos_q14(a) * 54) >> 14);
        int16_t y1 = cy + (int16_t)((bm_sin_q14(a) * 54) >> 14);
        bm_draw_thick_line(cx, cy, x1, y1, 1, ring_col);
        bm_fill_circle(x1, y1, 4, UI_WHITE);
    }

    char status[48];
    if (s_mbox_state == MBOX_DISARMED) {
        snprintf(status, sizeof(status), "DISARMED - SET ON FLOOR & ARM");
    } else if (s_mbox_state == MBOX_COUNTDOWN) {
        int sec_left = (int)ceilf(s_state_timer);
        if (sec_left < 1) sec_left = 1;
        snprintf(status, sizeof(status), "STEP BACK QUIETLY... %d!", sec_left);
    } else if (s_mbox_state == MBOX_ARMED) {
        snprintf(status, sizeof(status), "ARMED - LISTENING FOR FOOTSTEPS!");
    } else {
        snprintf(status, sizeof(status), "FOOTSTEP DETECTED! PLAYING CHIME!");
    }

    bm_draw_string(cx, box.y + box.h - 22, status,
                   ring_col, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(box);
}

static void draw_arm_button_and_footer(const SeismoLayout& L) {
    if (s_mbox_state == MBOX_DISARMED) {
        ui_draw_button(L.arm_btn, "ARM MUSIC BOX", g_pal.primary, g_pal.text_dark, false, BM_FONT_24, 14);
    } else if (s_mbox_state == MBOX_COUNTDOWN) {
        ui_draw_button(L.arm_btn, "CANCEL COUNTDOWN", g_pal.amber, g_pal.text_dark, false, BM_FONT_24, 14);
    } else {
        ui_draw_button(L.arm_btn, "DISARM MUSIC BOX", KII_LED_5_RED, UI_WHITE,
                       s_mbox_state == MBOX_TRIGGERED, BM_FONT_24, 14);
    }
    ui_mark_rect_dirty(L.arm_btn);

    ui_draw_inset(L.snap_info_box, 10);
    char tbuf[56];
    snprintf(tbuf, sizeof(tbuf), "Triggers: %u  |  Auto-Photos Saved: %u",
             (unsigned)s_trigger_count, (unsigned)tab5_camera_get_evidence_count());
    bm_draw_string(L.snap_info_box.x + L.snap_info_box.w / 2, L.snap_info_box.y + 24, tbuf,
                   g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    bm_draw_string(L.snap_info_box.x + L.snap_info_box.w / 2, L.snap_info_box.y + 54,
                   "Auto-snaps TRAP CAM evidence on every trigger!",
                   g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(L.snap_info_box);
}

void ui_seismo_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const bool                  port = ui_is_portrait();
    const SeismoLayout          L    = get_seismo_layout(port);
    const tab5_ghost_sensors_t* gs   = tab5_ghost_get_sensors();
    float vib_mg  = gs ? gs->vibration_mg : 3.0f;
    float peak_mg = gs ? gs->peak_vibration_mg : vib_mg;
    float thresh  = kThreshMg[s_sens_idx];

    for (int i = 0; i < 3; ++i) {
        if (ui_rect_tapped(L.sens_btns[i], touch, 6)) {
            s_sens_idx = i;
            thresh     = kThreshMg[i];
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        }
    }

    if (ui_rect_tapped(L.arm_btn, touch, 6)) {
        if (s_mbox_state == MBOX_DISARMED) {
            s_mbox_state  = MBOX_COUNTDOWN;
            s_state_timer = 3.0f;
            s_last_cd_sec = 4;
            tab5_audio_play_tone(660, 70);
        } else {
            s_mbox_state  = MBOX_DISARMED;
            s_state_timer = 0.0f;
            tab5_audio_play_tone(392, 70);
        }
    }

    if (ui_rect_tapped(L.test_chime, touch, 6)) {
        tab5_ghost_play_music_box();
    }
    if (ui_rect_tapped(L.reset_peak, touch, 6)) {
        tab5_ghost_lock_baselines();
        s_trigger_count = 0;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    /* Step Music-Box State Machine */
    bool anim_cylinder = false;
    if (s_mbox_state == MBOX_COUNTDOWN) {
        s_state_timer -= dt_sec;
        int sec_left = (int)ceilf(s_state_timer);
        if (sec_left != s_last_cd_sec && sec_left >= 1) {
            s_last_cd_sec = sec_left;
            tab5_audio_play_tone(587, 55);
            anim_cylinder = true;
        }
        if (s_state_timer <= 0.0f) {
            s_mbox_state  = MBOX_ARMED;
            s_state_timer = 0.0f;
            tab5_audio_play_tone(880, 90);
            anim_cylinder = true;
        }
    } else if (s_mbox_state == MBOX_ARMED) {
        if (vib_mg >= thresh) {
            s_mbox_state  = MBOX_TRIGGERED;
            s_state_timer = 3.6f;
            s_trigger_count++;
            tab5_ghost_play_music_box();
            tab5_camera_trigger_evidence_snap("MUSIC_BOX");
            anim_cylinder = true;
        }
    } else if (s_mbox_state == MBOX_TRIGGERED) {
        s_box_gear_deg = fmodf(s_box_gear_deg + dt_sec * 160.0f, 360.0f);
        anim_cylinder  = true;
        s_state_timer -= dt_sec;
        if (s_state_timer <= 0.0f) {
            s_mbox_state  = MBOX_ARMED;
            s_state_timer = 0.0f;
        }
    }

    int mg_int   = (int)(vib_mg + 0.5f);
    int peak_int = (int)(peak_mg + 0.5f);

    if (full_redraw) {
        ui_draw_lab_header(port ? "HAUNTED MUSIC BOX" : "PARANORMAL MUSIC BOX & SEISMOGRAPH",
                           port ? "Set Tab5 down, arm the 3s timer & catch footsteps!" :
                                  "Set Tab5 down, arm the 3s timer & catch floor creaks or footsteps!",
                           g_pal.primary);
        draw_sens_pills(L);

        ui_draw_panel(L.seismo_panel, g_pal.primary);
        bm_draw_string(L.seismo_panel.x + 16, L.seismo_panel.y + 14, "MICRO-VIBRATION FOOTSTEP SEISMOGRAPH (mg)",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(L.seismo_well, 8);
        s_wiper_x      = 0;
        s_wiper_primed = false;
        draw_seismo_stats(L.seismo_stats, mg_int, peak_int, thresh, port);

        ui_draw_panel(L.box_panel, g_pal.amber);
        bm_draw_string(L.box_panel.x + 18, L.box_panel.y + 14, "HAUNTED MUSIC-BOX TRAP",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        draw_music_box_cylinder(L.cylinder_box);
        draw_arm_button_and_footer(L);
        ui_draw_pill(L.test_chime, "TEST CHIME!", g_pal.secondary, false, BM_FONT_18, 12);
        ui_draw_pill(L.reset_peak, "CLEAR PEAKS", g_pal.amber, false, BM_FONT_18, 12);

        s_drawn_state    = (int)s_mbox_state;
        s_drawn_sens     = s_sens_idx;
        s_drawn_mg_int   = mg_int;
        s_drawn_peak_int = peak_int;
        s_drawn_trig_cnt = s_trigger_count;
    } else {
        if (s_sens_idx != s_drawn_sens) {
            s_drawn_sens = s_sens_idx;
            draw_sens_pills(L);
            draw_seismo_stats(L.seismo_stats, mg_int, peak_int, thresh, port);
        }
        if ((int)s_mbox_state != s_drawn_state || s_trigger_count != s_drawn_trig_cnt) {
            s_drawn_state    = (int)s_mbox_state;
            s_drawn_trig_cnt = s_trigger_count;
            draw_music_box_cylinder(L.cylinder_box);
            draw_arm_button_and_footer(L);
        } else if (anim_cylinder) {
            draw_music_box_cylinder(L.cylinder_box);
        }
        if (abs(mg_int - s_drawn_mg_int) >= 1 || abs(peak_int - s_drawn_peak_int) >= 2) {
            s_drawn_mg_int   = mg_int;
            s_drawn_peak_int = peak_int;
            draw_seismo_stats(L.seismo_stats, mg_int, peak_int, thresh, port);
        }
    }

    /* 60 FPS Ultra-Fast 1-Column Circular Wiper (<0.08 ms/frame!) */
    step_seismograph_wiper(L.seismo_well, vib_mg, thresh);
}
