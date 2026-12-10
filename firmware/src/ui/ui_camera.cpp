/**
 * @file ui_camera.cpp
 * @brief Screen 4 (`TRAP CAM` / `TAB5_SCREEN_CAMERA`): Bare-Metal 60 FPS Auto-Rotating
 *        Low-Light Motion Trap & Anomaly Evidence Camera (63x Max Gain SC2356 MIPI-CSI)
 *
 * Features:
 *  - Upright `640x360` live 63x camera viewport in ALL 4 device orientations (`0/90/180/270 deg`)
 *  - 5 Ghost-Hunter Vision Modes: Phosphor+Motion Glow, Motion Delta X-Ray, Red Night Watch,
 *    Cold-Spot IR Overlay (Grove 32x24), and Raw 63x Night Boost
 *  - `ARM MOTION TRAP` auto-snapshot trigger on motion spike + manual `SNAP EVIDENCE!`
 *  - 4-slot full-resolution `160x90` captured evidence thumbnail locker in both Landscape & Portrait!
 */

#include "ui_common.h"

static constexpr float FLASH_DURATION_SEC = 0.20f;
static constexpr float MOTION_TRIP_PCT    = 20.0f;

static bool              s_trap_armed         = false;
static float             s_trap_cooldown      = 0.0f;
static float             s_flash_timer        = 0.0f;
static bool              s_was_flashing       = false;
static uint32_t          s_rendered_frame_cnt = 0xFFFFFFFFu;
static bool              s_rendered_live_flag = false;
static tab5_cam_filter_t s_rendered_filter    = TAB5_CAM_FILTER_COUNT;
static uint8_t           s_rendered_ev_cnt    = 255u;
static int               s_rendered_mot_int   = -1;

/* Vision Mode Labels matching #51 HAL enum indices 0..4 */
static const char* kVisionLabels[5] = {
    "PHOSPHOR+GLOW",
    "MOTION X-RAY",
    "RED NIGHT",
    "COLD-SPOT IR",
    "RAW 63x BOOST"
};

struct CamLayout {
    UiRect  arm_btn;
    UiRect  snap_btn;
    UiRect  cam_panel;
    int16_t view_x;
    int16_t view_y;
    UiRect  mot_box;
    UiRect  ctrl_panel; /* used in Portrait for middle controls card */
    UiRect  ev_panel;
    UiRect  ev_hdr_box;
};

static CamLayout get_cam_layout(bool port) {
    if (!port) {
        return CamLayout{
            { 1018, 84,  244, 52  }, /* arm_btn in header */
            { 900,  158, 346, 62  }, /* snap_btn in right panel */
            { 18,   144, 854, 564 }, /* cam_panel */
            34, 186,                 /* view_x, view_y (640x360) */
            { 686,  186, 170, 360 }, /* vertical mot_box */
            { 0,    0,   0,   0   }, /* unused in Landscape */
            { 884,  144, 378, 564 }, /* right ev_panel */
            { 900,  228, 346, 30  }  /* ev_hdr_box */
        };
    }
    /* Portrait 720x1280: Centered 640x360 Upright Camera -> Action/Vision Controls -> 4-Slot Evidence Locker */
    return CamLayout{
        { 32,  634, 320, 62  }, /* giant left ARM button */
        { 368, 634, 320, 62  }, /* giant right SNAP button */
        { 16,  144, 688, 468 }, /* top cam_panel */
        40, 186,                /* centered 640x360 viewport (40..680) */
        { 40,  556, 640, 44  }, /* horizontal mot_box */
        { 16,  620, 688, 210 }, /* middle ctrl_panel */
        { 16,  838, 688, 344 }, /* bottom ev_panel (838..1182) */
        { 32,  848, 656, 28  }  /* ev_hdr_box */
    };
}

static UiRect vision_btn_rect(int idx, bool port) {
    if (!port) {
        /* 5 buttons x 160 px + 4 x 5 px gap = 820 px (x = 34..854), h = 58 px */
        return UiRect{ (int16_t)(34 + idx * 165), 564, 160, 58 };
    }
    /* Portrait: Row 1 has 3 pills (w=216), Row 2 has 2 wide pills (w=320) */
    if (idx < 3) {
        return UiRect{ (int16_t)(32 + idx * 220), 708, 216, 50 };
    }
    return UiRect{ (int16_t)(32 + (idx - 3) * 336), 766, 320, 50 };
}

void ui_camera_init(void) {
    s_trap_armed         = false;
    s_trap_cooldown      = 0.0f;
    s_flash_timer        = 0.0f;
    s_was_flashing       = false;
    s_rendered_frame_cnt = 0xFFFFFFFFu;
    s_rendered_filter    = TAB5_CAM_FILTER_COUNT;
    s_rendered_ev_cnt    = 255u;
    s_rendered_mot_int   = -1;
}

static void draw_vision_buttons(tab5_cam_filter_t active_filter, bool port) {
    for (int f = 0; f < 5; ++f) {
        UiRect br = vision_btn_rect(f, port);
        uint16_t acc = (f == 2) ? KII_LED_5_RED : ((f == 3) ? g_pal.secondary : g_pal.primary);
        ui_draw_pill(br, kVisionLabels[f], acc, (int)active_filter == f, BM_FONT_14, 12);
        ui_mark_rect_dirty(br);
    }
}

static void draw_motion_box(const UiRect& box, int mot_pct, bool live, bool port) {
    ui_draw_inset(box, 10);
    bool hot = ((float)mot_pct >= MOTION_TRIP_PCT);

    if (!port) {
        bm_draw_string(box.x + box.w / 2, box.y + 14, "MOTION DELTA",
                       g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_CENTER);

        char mbuf[16];
        snprintf(mbuf, sizeof(mbuf), "%d%%", mot_pct);
        bm_draw_string(box.x + box.w / 2, box.y + 42, mbuf,
                       hot ? KII_LED_5_RED : g_pal.primary,
                       g_pal.bg_inset, BM_FONT_40, BM_ALIGN_TOP_CENTER);

        /* Vertical Motion Bar */
        int16_t bx = box.x + 56;
        int16_t by = box.y + 102;
        int16_t bw = 58;
        int16_t bh = 184;
        bm_fill_round_rect(bx, by, bw, bh, 8, g_pal.bg_track);
        int16_t fh = (int16_t)((ui_clampf((float)mot_pct / 100.0f, 0.0f, 1.0f)) * (float)bh);
        if (fh > 0) {
            bm_fill_round_rect(bx, by + bh - fh, bw, fh, 8, hot ? KII_LED_5_RED : g_pal.primary);
        }
        int16_t thy = by + bh - (int16_t)((MOTION_TRIP_PCT / 100.0f) * (float)bh);
        bm_hline(bx - 6, thy, bw + 12, g_pal.amber);

        bm_draw_string(box.x + box.w / 2, box.y + 302,
                       s_trap_armed ? "TRAP: ARMED!" : "TRAP: MANUAL",
                       s_trap_armed ? KII_LED_5_RED : g_pal.amber,
                       g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_CENTER);

        bm_draw_string(box.x + box.w / 2, box.y + 330,
                       live ? "63x CSI LIVE" : "LENS WARMUP",
                       live ? g_pal.primary : g_pal.text_muted,
                       g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    } else {
        /* Compact Horizontal Motion Bar below 640x360 Viewport in Portrait */
        char mbuf[32];
        snprintf(mbuf, sizeof(mbuf), "MOTION: %d%%", mot_pct);
        bm_draw_string(box.x + 14, box.y + box.h / 2, mbuf,
                       hot ? KII_LED_5_RED : g_pal.primary,
                       g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_LEFT);

        int16_t bx = box.x + 178;
        int16_t by = box.y + 13;
        int16_t bw = 318;
        int16_t bh = 18;
        ui_draw_gauge_bar(bx, by, bw, bh,
                          ui_clampf((float)mot_pct / 100.0f, 0.0f, 1.0f),
                          hot ? KII_LED_5_RED : g_pal.primary);
        int16_t thx = bx + (int16_t)((MOTION_TRIP_PCT / 100.0f) * (float)bw);
        bm_vline(thx, by - 4, bh + 8, g_pal.amber);

        bm_draw_string(box.x + box.w - 14, box.y + box.h / 2,
                       s_trap_armed ? "TRAP ARMED!" : (live ? "63x CSI LIVE" : "WARMUP"),
                       s_trap_armed ? KII_LED_5_RED : (live ? g_pal.primary : g_pal.text_muted),
                       g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    }
    ui_mark_rect_dirty(box);
}

static void draw_evidence_locker_4slot(const CamLayout& L, uint8_t ev_count, bool port) {
    bm_fill_rect(L.ev_hdr_box.x, L.ev_hdr_box.y, L.ev_hdr_box.w, L.ev_hdr_box.h, g_pal.bg_panel);
    char cbuf[52];
    snprintf(cbuf, sizeof(cbuf), "EVIDENCE LOCKER (%u SAVED)", (unsigned)ev_count);
    bm_draw_string(L.ev_hdr_box.x + 2, L.ev_hdr_box.y + L.ev_hdr_box.h / 2, cbuf,
                   g_pal.amber, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_MID_LEFT);
    ui_mark_rect_dirty(L.ev_hdr_box);

    if (!port) {
        /* Landscape: 2x2 vertical cards (each 168 x 196) */
        for (uint8_t slot = 0; slot < 4; ++slot) {
            int col = slot % 2;
            int row = slot / 2;
            int16_t tx = (int16_t)(900 + col * 184);
            int16_t ty = (int16_t)(268 + row * 212);

            UiRect box = { (int16_t)(tx - 4), (int16_t)(ty - 4), 168, 196 };
            ui_draw_inset(box, 8);

            char label[24] = {0};
            const uint16_t* thumb = tab5_camera_get_evidence_thumb(slot, label);
            if (thumb) {
                bm_blit_rgb565(tx, ty + 14, 160, 90, thumb);
                bm_draw_rect(tx - 1, ty + 13, 162, 92, g_pal.primary);

                char snum[16];
                snprintf(snum, sizeof(snum), "EV #%u", (unsigned)(slot + 1u));
                bm_draw_string(tx + 4, ty + 116, snum, g_pal.primary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
                bm_draw_string(tx + 4, ty + 144, label[0] ? label : "CAPTURED",
                               g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            } else {
                bm_draw_string(tx + 80, ty + 90, "EMPTY SLOT",
                               g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
            }
            ui_mark_rect_dirty(box);
        }
    } else {
        /* Portrait: 2x2 horizontal cards (each 320 x 140 inside y=882..1170) with full 160x90 thumb on left! */
        for (uint8_t slot = 0; slot < 4; ++slot) {
            int col = slot % 2;
            int row = slot / 2;
            UiRect box = {
                (int16_t)(32 + col * 336),
                (int16_t)(882 + row * 148),
                320,
                140
            };
            ui_draw_inset(box, 8);

            char label[24] = {0};
            const uint16_t* thumb = tab5_camera_get_evidence_thumb(slot, label);
            if (thumb) {
                int16_t tx = box.x + 10;
                int16_t ty = box.y + 25;
                bm_blit_rgb565(tx, ty, 160, 90, thumb);
                bm_draw_rect(tx - 1, ty - 1, 162, 92, g_pal.primary);

                char snum[16];
                snprintf(snum, sizeof(snum), "EV #%u", (unsigned)(slot + 1u));
                bm_draw_string(box.x + 180, box.y + 30, snum,
                               g_pal.primary, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_TOP_LEFT);
                bm_draw_string(box.x + 180, box.y + 64, label[0] ? label : "CAPTURED",
                               g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
                bm_draw_string(box.x + 180, box.y + 92, "SAVED BMP",
                               g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            } else {
                bm_draw_string(box.x + box.w / 2, box.y + box.h / 2, "EMPTY EVIDENCE SLOT",
                               g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
            }
            ui_mark_rect_dirty(box);
        }
    }
}

static void draw_camera_viewport(const CamLayout& L,
                                 const tab5_camera_state_t* cam,
                                 tab5_cam_filter_t active_filter,
                                 bool motion_spike) {
    const int16_t vx = L.view_x;
    const int16_t vy = L.view_y;
    uint16_t rcol = motion_spike ? KII_LED_5_RED : g_pal.primary;

    if (cam && cam->available && cam->frame_rgb565 && cam->width > 0 && cam->height > 0) {
        bm_blit_rgb565(vx, vy, cam->width, cam->height, cam->frame_rgb565);
    } else {
        bm_fill_rect(vx, vy, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H, g_pal.bg_inset);
        bm_draw_string(vx + TAB5_CAM_PREVIEW_W / 2, vy + TAB5_CAM_PREVIEW_H / 2 - 14,
                       "INITIALIZING 63x NIGHT-TRAP LENS...",
                       g_pal.primary, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_MID_CENTER);
        bm_draw_string(vx + TAB5_CAM_PREVIEW_W / 2, vy + TAB5_CAM_PREVIEW_H / 2 + 24,
                       "Wave your hand in front of the lens to see glowing motion delta!",
                       g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    }

    /* Tactical Night-Trap Reticle */
    int16_t rcx = vx + TAB5_CAM_PREVIEW_W / 2;
    int16_t rcy = vy + TAB5_CAM_PREVIEW_H / 2;
    bm_draw_circle(rcx, rcy, 26, rcol);
    bm_hline(rcx - 42, rcy, 22, rcol);
    bm_hline(rcx + 20, rcy, 22, rcol);
    bm_vline(rcx, rcy - 42, 22, rcol);
    bm_vline(rcx, rcy + 20, 22, rcol);

    const int16_t cl = 26;
    bm_hline(vx + 10, vy + 10, cl, rcol);
    bm_vline(vx + 10, vy + 10, cl, rcol);
    bm_hline(vx + TAB5_CAM_PREVIEW_W - 10 - cl, vy + 10, cl, rcol);
    bm_vline(vx + TAB5_CAM_PREVIEW_W - 10, vy + 10, cl, rcol);
    bm_hline(vx + 10, vy + TAB5_CAM_PREVIEW_H - 10, cl, rcol);
    bm_vline(vx + 10, vy + TAB5_CAM_PREVIEW_H - 10 - cl, cl, rcol);
    bm_hline(vx + TAB5_CAM_PREVIEW_W - 10 - cl, vy + TAB5_CAM_PREVIEW_H - 10, cl, rcol);
    bm_vline(vx + TAB5_CAM_PREVIEW_W - 10, vy + TAB5_CAM_PREVIEW_H - 10 - cl, cl, rcol);

    if (active_filter == (tab5_cam_filter_t)3) {
        bm_draw_string(vx + 16, vy + 14, "COLD-SPOT 32x24 IR OVERLAY ACTIVE",
                       g_pal.secondary, BM_TRANSPARENT_BG, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    }

    if (s_flash_timer > 0.0f) {
        bm_draw_rect(vx + 1, vy + 1, TAB5_CAM_PREVIEW_W - 2, TAB5_CAM_PREVIEW_H - 2, UI_WHITE);
        bm_draw_rect(vx + 3, vy + 3, TAB5_CAM_PREVIEW_W - 6, TAB5_CAM_PREVIEW_H - 6, rcol);
    }
    tab5_fb_mark_dirty(vx, vy, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H);
}

void ui_camera_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const bool      port = ui_is_portrait();
    const CamLayout L    = get_cam_layout(port);

    if (s_trap_cooldown > 0.0f) {
        s_trap_cooldown -= dt_sec;
        if (s_trap_cooldown < 0.0f) s_trap_cooldown = 0.0f;
    }

    bool flash_ended = false;
    if (s_flash_timer > 0.0f) {
        s_flash_timer -= dt_sec;
        if (s_flash_timer <= 0.0f) {
            s_flash_timer = 0.0f;
            flash_ended   = true;
        }
        s_was_flashing = true;
    } else if (s_was_flashing) {
        s_was_flashing = false;
        flash_ended    = true;
    }

    const tab5_camera_state_t* cam = tab5_camera_get_state();
    tab5_cam_filter_t active_filter = cam ? cam->active_filter : tab5_camera_get_filter();

    bool arm_toggled = false;
    if (ui_rect_tapped(L.arm_btn, touch, 6)) {
        s_trap_armed = !s_trap_armed;
        arm_toggled  = true;
        tab5_audio_play_tone(s_trap_armed ? 880 : 440, 65);
    }

    for (int f = 0; f < 5; ++f) {
        if (ui_rect_tapped(vision_btn_rect(f, port), touch, 5)) {
            tab5_camera_set_filter((tab5_cam_filter_t)f);
            active_filter = (tab5_cam_filter_t)f;
            tab5_grove_ghost_set_cam_overlay(f == 3);
            if (f == 2 && !ui_is_night_red()) {
                ui_set_night_red(true);
                return;
            }
            tab5_audio_play_tone((uint16_t)(460 + f * 85), 50);
        }
    }

    if (ui_rect_tapped(L.snap_btn, touch, 6)) {
        tab5_camera_trigger_evidence_snap("MANUAL_TRAP");
        tab5_audio_play_sfx(TAB5_SFX_SHUTTER);
        s_flash_timer = FLASH_DURATION_SEC;
    }

    float mot_score = tab5_camera_get_motion_score();
    int   mot_int   = (int)(mot_score + 0.5f);

    /* Auto Motion-Trap Trigger */
    if (s_trap_armed && mot_score >= MOTION_TRIP_PCT && s_trap_cooldown <= 0.0f && cam && cam->streaming_live) {
        tab5_camera_trigger_evidence_snap("MOTION_SPIKE");
        tab5_audio_play_sfx(TAB5_SFX_SHUTTER);
        s_flash_timer   = FLASH_DURATION_SEC;
        s_trap_cooldown = 2.2f;
    }

    uint8_t ev_cnt         = tab5_camera_get_evidence_count();
    bool    filter_changed = (active_filter != s_rendered_filter);
    s_rendered_filter      = active_filter;
    bool    live           = cam && cam->streaming_live;

    if (full_redraw) {
        ui_draw_lab_header(port ? "63x MOTION TRAP CAM" : "63x NIGHT-VISION MOTION TRAP CAM",
                           port ? "Moving anomalies glow neon & auto-snap upright!" :
                                  "Stationary room stays dim - moving anomalies glow neon & auto-snap!",
                           g_pal.primary);

        ui_draw_panel(L.cam_panel, g_pal.primary);
        bm_draw_string(L.cam_panel.x + 18, L.cam_panel.y + 14,
                       port ? "LIVE 63x NIGHT-TRAP FEED  |  AUTO-UPRIGHT LENS" :
                              "LIVE 63x LOW-LIGHT ANOMALY FEED  |  SELECT VISION FILTER BELOW",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        bm_draw_rect(L.view_x - 2, L.view_y - 2, TAB5_CAM_PREVIEW_W + 4, TAB5_CAM_PREVIEW_H + 4, g_pal.primary);

        if (port) {
            ui_draw_panel(L.ctrl_panel, g_pal.amber);
        } else {
            bm_draw_string(L.cam_panel.x + 18, 642,
                           "Arm Motion Trap & point at a dark hallway to auto-capture moving silhouettes!",
                           g_pal.amber, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }

        ui_draw_button(L.arm_btn, s_trap_armed ? "TRAP ARMED!" : "ARM MOTION TRAP",
                       s_trap_armed ? KII_LED_5_RED : g_pal.amber,
                       s_trap_armed ? UI_WHITE : g_pal.text_dark, s_trap_armed, BM_FONT_18, 12);

        draw_vision_buttons(active_filter, port);
        draw_camera_viewport(L, cam, active_filter, mot_score >= MOTION_TRIP_PCT);
        draw_motion_box(L.mot_box, mot_int, live, port);

        ui_draw_panel(L.ev_panel, KII_LED_5_RED);
        ui_draw_button(L.snap_btn, "SNAP EVIDENCE!", KII_LED_5_RED, UI_WHITE, false,
                       port ? BM_FONT_18 : BM_FONT_24, 14);
        draw_evidence_locker_4slot(L, ev_cnt, port);

        s_rendered_frame_cnt = cam ? cam->frame_count : 0u;
        s_rendered_live_flag = live;
        s_rendered_ev_cnt    = ev_cnt;
        s_rendered_mot_int   = mot_int;
        return;
    }

    if (arm_toggled) {
        ui_draw_button(L.arm_btn, s_trap_armed ? "TRAP ARMED!" : "ARM MOTION TRAP",
                       s_trap_armed ? KII_LED_5_RED : g_pal.amber,
                       s_trap_armed ? UI_WHITE : g_pal.text_dark, s_trap_armed, BM_FONT_18, 12);
        ui_mark_rect_dirty(L.arm_btn);
        draw_motion_box(L.mot_box, mot_int, live, port);
    }

    if (filter_changed) {
        draw_vision_buttons(active_filter, port);
    }

    if (ev_cnt != s_rendered_ev_cnt) {
        s_rendered_ev_cnt = ev_cnt;
        draw_evidence_locker_4slot(L, ev_cnt, port);
    }

    uint32_t cur_fc = cam ? cam->frame_count : 0u;
    if (cur_fc != s_rendered_frame_cnt || live != s_rendered_live_flag ||
        s_flash_timer > 0.0f || flash_ended || filter_changed) {
        s_rendered_frame_cnt = cur_fc;
        s_rendered_live_flag = live;
        draw_camera_viewport(L, cam, active_filter, mot_score >= MOTION_TRIP_PCT);
    }

    if (mot_int != s_rendered_mot_int) {
        s_rendered_mot_int = mot_int;
        draw_motion_box(L.mot_box, mot_int, live, port);
    }
}
