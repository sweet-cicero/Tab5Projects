/**
 * @file ui_camera.cpp
 * @brief Screen 4 (`ui_camera`): Bare-Metal 60 FPS Live Camera & Fun Filter Studio
 *
 * Blits native RGB565 frames via direct row-memcpy (`bm_blit_rgb565`, <0.28ms, zero byte-swap!)
 * ONLY when `cam->frame_count` advances, leaving 100% of OPI PSRAM bandwidth free on idle ticks!
 */

#include "ui_common.h"

static constexpr float FLASH_DURATION_SEC = 0.22f;
static constexpr int   kThumbW            = 160;
static constexpr int   kThumbH            = 90;

static uint16_t          s_thumbs[2][kThumbW * kThumbH];
static bool              s_thumb_valid[2]     = { false, false };
static tab5_cam_filter_t s_thumb_filter[2]    = { TAB5_CAM_FILTER_NORMAL, TAB5_CAM_FILTER_NORMAL };
static uint32_t          s_thumb_num[2]       = { 0, 0 };
static float             s_flash_timer        = 0.0f;
static bool              s_was_flashing       = false;
static bool              s_show_reticle       = true;
static uint32_t          s_rendered_frame_cnt = 0xFFFFFFFFu;
static bool              s_rendered_live_flag = false;
static tab5_cam_filter_t s_rendered_filter    = TAB5_CAM_FILTER_COUNT;
static bool              s_gallery_dirty      = true;

/* Chunky Easy-Tap Controls */
static const UiRect kReticleBtn = { 1046, 84,  216, 52 };
static const UiRect kLeftPanel  = { 18,   144, 832, 564 };
static const UiRect kRightPanel = { 864,  144, 398, 564 };
static const UiRect kShutterBtn = { 884,  160, 358, 66 };

static const int16_t kViewX = 114; /* 640 px wide */
static const int16_t kViewY = 186; /* 360 px tall */

static const UiRect kRgbRail = { 32,  186, 72, 360 };
static const UiRect kFpsRail = { 764, 186, 72, 360 };

static const char* kFilterLabels[TAB5_CAM_FILTER_COUNT] = {
    "Normal HD",
    "Thermal",
    "Cyber-Edge",
    "Pixel-Bot",
    "Night-Vis"
};

static const uint16_t kFilterColors[TAB5_CAM_FILTER_COUNT] = {
    UI_ACCENT_CYAN,
    UI_ACCENT_CORAL,
    UI_ACCENT_SKY,
    UI_ACCENT_AMBER,
    UI_ACCENT_MINT
};

static inline UiRect filter_btn_rect(int f) {
    return UiRect{ (int16_t)(34 + f * 160), 564, 150, 58 };
}

static void capture_ui_thumbnail(const tab5_camera_state_t* cam, tab5_cam_filter_t filt) {
    if (!cam || !cam->available || !cam->frame_rgb565 || cam->width < kThumbW || cam->height < kThumbH) {
        return;
    }
    memcpy(s_thumbs[1], s_thumbs[0], sizeof(s_thumbs[0]));
    s_thumb_valid[1]  = s_thumb_valid[0];
    s_thumb_filter[1] = s_thumb_filter[0];
    s_thumb_num[1]    = s_thumb_num[0];

    for (int ty = 0; ty < kThumbH; ++ty) {
        int sy = (ty * cam->height) / kThumbH;
        for (int tx = 0; tx < kThumbW; ++tx) {
            int sx = (tx * cam->width) / kThumbW;
            s_thumbs[0][ty * kThumbW + tx] = cam->frame_rgb565[sy * cam->width + sx];
        }
    }
    s_thumb_valid[0]  = true;
    s_thumb_filter[0] = filt;
    s_thumb_num[0]    = cam->snapshot_count;
}

void ui_camera_init(void) {
    s_thumb_valid[0]     = false;
    s_thumb_valid[1]     = false;
    s_flash_timer        = 0.0f;
    s_was_flashing       = false;
    s_show_reticle       = true;
    s_rendered_frame_cnt = 0xFFFFFFFFu;
    s_rendered_filter    = TAB5_CAM_FILTER_COUNT;
    s_gallery_dirty      = true;
}

static void draw_filter_buttons(tab5_cam_filter_t active_filter) {
    for (int f = 0; f < (int)TAB5_CAM_FILTER_COUNT; ++f) {
        ui_draw_pill(filter_btn_rect(f), kFilterLabels[f], kFilterColors[f],
                     (int)active_filter == f, BM_FONT_18, 12);
    }
}

static void draw_right_gallery(const tab5_camera_state_t* cam, bool shutter_held) {
    ui_draw_panel(kRightPanel, UI_ACCENT_CORAL);
    ui_draw_button(kShutterBtn, "SNAP PHOTO!", UI_ACCENT_CORAL, UI_WHITE, shutter_held, BM_FONT_24, 14);

    char sbuf[72];
    snprintf(sbuf, sizeof(sbuf), "Photos Taken: %u", (unsigned)(cam ? cam->snapshot_count : 0u));
    bm_draw_string(kRightPanel.x + 20, kRightPanel.y + 92, sbuf, UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    snprintf(sbuf, sizeof(sbuf), "%.36s",
             (cam && cam->last_snapshot_path[0]) ? cam->last_snapshot_path : "Tap SNAP PHOTO to freeze a picture!");
    bm_draw_string(kRightPanel.x + 20, kRightPanel.y + 114, sbuf,
                   (cam && cam->last_snapshot_ok) ? UI_ACCENT_MINT : UI_TEXT_PRIMARY,
                   UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    bm_hline(kRightPanel.x + 18, kRightPanel.y + 140, kRightPanel.w - 36, UI_LINE);
    bm_draw_string(kRightPanel.x + 20, kRightPanel.y + 150, "Captured Photo Strip",
                   UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

    for (int slot = 0; slot < 2; ++slot) {
        UiRect card = { (int16_t)(kRightPanel.x + 18), (int16_t)(kRightPanel.y + 184 + slot * 184), (int16_t)(kRightPanel.w - 36), 170 };
        ui_draw_inset(card, 10);

        if (s_thumb_valid[slot]) {
            int16_t tx = card.x + 14;
            int16_t ty = card.y + 14;
            bm_blit_rgb565(tx, ty, kThumbW, kThumbH, s_thumbs[slot]);
            bm_draw_rect(tx - 1, ty - 1, kThumbW + 2, kThumbH + 2, UI_ACCENT_CYAN);

            snprintf(sbuf, sizeof(sbuf), "PHOTO #%u", (unsigned)s_thumb_num[slot]);
            bm_draw_string(tx + kThumbW + 14, ty + 8, sbuf, UI_TEXT_PRIMARY, UI_BG_INSET, BM_FONT_18, BM_ALIGN_TOP_LEFT);
            bm_draw_string(tx + kThumbW + 14, ty + 40, tab5_camera_filter_name(s_thumb_filter[slot]),
                           kFilterColors[(int)s_thumb_filter[slot] % 5], UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            bm_draw_string(card.x + 14, card.y + 122, "Color Snapshot Saved!", UI_ACCENT_MINT, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        } else {
            bm_draw_string(card.x + card.w / 2, card.y + card.h / 2,
                           slot == 0 ? "Press SNAP PHOTO above!" : "Previous photo slot empty",
                           UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_MID_CENTER);
        }
    }
    ui_mark_rect_dirty(kRightPanel);
}

static void draw_viewport_and_rails(const tab5_camera_state_t* cam, tab5_cam_filter_t active_filter) {
    uint16_t acc = kFilterColors[(int)active_filter % 5];
    uint16_t center_565 = 0;

    if (cam && cam->available && cam->frame_rgb565 && cam->width > 0 && cam->height > 0) {
        bm_blit_rgb565(kViewX, kViewY, cam->width, cam->height, cam->frame_rgb565);
        center_565 = cam->frame_rgb565[(cam->height / 2) * cam->width + (cam->width / 2)];
    } else {
        bm_fill_rect(kViewX, kViewY, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H, UI_BG_INSET);
        bm_draw_string(kViewX + TAB5_CAM_PREVIEW_W / 2, kViewY + TAB5_CAM_PREVIEW_H / 2 - 14,
                       "Starting Front HD Camera...", UI_ACCENT_CYAN, UI_BG_INSET, BM_FONT_24, BM_ALIGN_MID_CENTER);
        bm_draw_string(kViewX + TAB5_CAM_PREVIEW_W / 2, kViewY + TAB5_CAM_PREVIEW_H / 2 + 24,
                       "Point the front camera lens above the screen at your room!",
                       UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_MID_CENTER);
    }

    if (s_show_reticle) {
        int16_t rcx = kViewX + TAB5_CAM_PREVIEW_W / 2;
        int16_t rcy = kViewY + TAB5_CAM_PREVIEW_H / 2;
        bm_draw_circle(rcx, rcy, 24, acc);
        bm_hline(rcx - 38, rcy, 20, acc);
        bm_hline(rcx + 18, rcy, 20, acc);
        bm_vline(rcx, rcy - 38, 20, acc);
        bm_vline(rcx, rcy + 18, 20, acc);

        const int16_t cl = 24;
        bm_hline(kViewX + 12, kViewY + 12, cl, acc);
        bm_vline(kViewX + 12, kViewY + 12, cl, acc);
        bm_hline(kViewX + TAB5_CAM_PREVIEW_W - 12 - cl, kViewY + 12, cl, acc);
        bm_vline(kViewX + TAB5_CAM_PREVIEW_W - 12, kViewY + 12, cl, acc);
        bm_hline(kViewX + 12, kViewY + TAB5_CAM_PREVIEW_H - 12, cl, acc);
        bm_vline(kViewX + 12, kViewY + TAB5_CAM_PREVIEW_H - 12 - cl, cl, acc);
        bm_hline(kViewX + TAB5_CAM_PREVIEW_W - 12 - cl, kViewY + TAB5_CAM_PREVIEW_H - 12, cl, acc);
        bm_vline(kViewX + TAB5_CAM_PREVIEW_W - 12, kViewY + TAB5_CAM_PREVIEW_H - 12 - cl, cl, acc);
    }

    if (s_flash_timer > 0.0f) {
        if (s_flash_timer > FLASH_DURATION_SEC * 0.45f) {
            bm_fill_rect(kViewX, kViewY, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H, UI_WHITE);
        } else {
            bm_draw_rect(kViewX + 2, kViewY + 2, TAB5_CAM_PREVIEW_W - 4, TAB5_CAM_PREVIEW_H - 4, UI_WHITE);
        }
    }

    tab5_fb_mark_dirty(kViewX, kViewY, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H);

    /* Left Center-Color Meter Rail */
    uint8_t cr = (uint8_t)((center_565 >> 8) & 0xF8u);
    uint8_t cg = (uint8_t)((center_565 >> 3) & 0xFCu);
    uint8_t cb = (uint8_t)((center_565 << 3) & 0xF8u);

    ui_draw_inset(kRgbRail, 8);
    bm_draw_string(kRgbRail.x + 36, kRgbRail.y + 10, "COLOR", UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    bm_fill_round_rect(kRgbRail.x + 12, kRgbRail.y + 32, 48, 34, 6, center_565);
    bm_stroke_round_rect(kRgbRail.x + 12, kRgbRail.y + 32, 48, 34, 6, UI_WHITE);

    const uint16_t c_cols[3] = { UI_ACCENT_CORAL, UI_ACCENT_MINT, UI_ACCENT_SKY };
    const uint8_t  c_vals[3] = { cr, cg, cb };
    const char*    c_lbls[3] = { "R", "G", "B" };
    for (int ch = 0; ch < 3; ++ch) {
        int16_t bx = (int16_t)(kRgbRail.x + 10 + ch * 19);
        int16_t by = kRgbRail.y + 84;
        int16_t bh = 232;
        bm_fill_round_rect(bx, by, 13, bh, 4, UI_BG_TRACK);
        int16_t fh = (int16_t)((c_vals[ch] * bh) / 255);
        if (fh > 0) bm_fill_round_rect(bx, by + bh - fh, 13, fh, 4, c_cols[ch]);
        bm_draw_string(bx + 6, by + bh + 8, c_lbls[ch], c_cols[ch], UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    }
    ui_mark_rect_dirty(kRgbRail);

    /* Right FPS / Feed Status Rail */
    ui_draw_inset(kFpsRail, 8);
    bm_draw_string(kFpsRail.x + 36, kFpsRail.y + 12, "FEED", UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    bool live = cam && cam->streaming_live;
    bm_draw_string(kFpsRail.x + 36, kFpsRail.y + 36, live ? "LIVE" : "WAIT",
                   live ? UI_ACCENT_MINT : UI_ACCENT_AMBER, UI_BG_INSET, BM_FONT_18, BM_ALIGN_TOP_CENTER);

    char fstr[16];
    snprintf(fstr, sizeof(fstr), "%.0f", (cam && cam->fps > 0.5f) ? cam->fps : tab5_hal_fps());
    bm_draw_string(kFpsRail.x + 36, kFpsRail.y + 90, fstr, UI_ACCENT_CYAN, UI_BG_INSET, BM_FONT_24, BM_ALIGN_TOP_CENTER);
    bm_draw_string(kFpsRail.x + 36, kFpsRail.y + 124, "FPS", UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    ui_mark_rect_dirty(kFpsRail);
}

void ui_camera_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    bool flash_changed = false;
    if (s_flash_timer > 0.0f) {
        s_flash_timer -= dt_sec;
        if (s_flash_timer <= 0.0f) {
            s_flash_timer  = 0.0f;
            flash_changed  = true;
        }
        s_was_flashing = true;
    } else if (s_was_flashing) {
        s_was_flashing = false;
        flash_changed  = true;
    }

    const tab5_camera_state_t* cam = tab5_camera_get_state();
    tab5_cam_filter_t active_filter = cam ? cam->active_filter : tab5_camera_get_filter();

    bool reticle_toggled = false;
    if (ui_rect_tapped(kReticleBtn, touch, 6)) {
        s_show_reticle  = !s_show_reticle;
        reticle_toggled = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    for (int f = 0; f < (int)TAB5_CAM_FILTER_COUNT; ++f) {
        if (ui_rect_tapped(filter_btn_rect(f), touch, 5)) {
            tab5_camera_set_filter((tab5_cam_filter_t)f);
            active_filter = (tab5_cam_filter_t)f;
            tab5_audio_play_tone((uint16_t)(480 + f * 95), 55);
        }
    }

    if (ui_rect_tapped(kShutterBtn, touch, 6)) {
        tab5_camera_take_snapshot();
        tab5_audio_play_sfx(TAB5_SFX_SHUTTER);
        s_flash_timer   = FLASH_DURATION_SEC;
        capture_ui_thumbnail(tab5_camera_get_state(), active_filter);
        s_gallery_dirty = true;
    }

    bool filter_changed = (active_filter != s_rendered_filter);
    s_rendered_filter   = active_filter;

    if (full_redraw) {
        ui_draw_lab_header("Camera & Fun Filter Studio",
                           "Switch between Thermal, Cyber-Edge, Robot Vision & Night-Vision live!",
                           UI_ACCENT_CORAL);
        ui_draw_pill(kReticleBtn, s_show_reticle ? "Crosshair: ON" : "Crosshair: OFF",
                     UI_ACCENT_CYAN, s_show_reticle, BM_FONT_18, 12);

        ui_draw_panel(kLeftPanel, kFilterColors[(int)active_filter % 5]);
        bm_draw_string(kLeftPanel.x + 18, kLeftPanel.y + 14,
                       "Front 2MP HD Camera  |  Pick a Superpower Vision Filter Below!",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        bm_draw_rect(kViewX - 2, kViewY - 2, TAB5_CAM_PREVIEW_W + 4, TAB5_CAM_PREVIEW_H + 4,
                     kFilterColors[(int)active_filter % 5]);

        draw_filter_buttons(active_filter);
        bm_draw_string(kLeftPanel.x + 18, 638,
                       "Cool Idea: Build a secret spy motion camera, comic-book photo booth, or color hunter!",
                       UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

        draw_viewport_and_rails(cam, active_filter);
        draw_right_gallery(cam, false);

        s_rendered_frame_cnt = cam ? cam->frame_count : 0u;
        s_rendered_live_flag = cam ? cam->streaming_live : false;
        s_gallery_dirty      = false;
        return;
    }

    if (reticle_toggled) {
        ui_draw_pill(kReticleBtn, s_show_reticle ? "Crosshair: ON" : "Crosshair: OFF",
                     UI_ACCENT_CYAN, s_show_reticle, BM_FONT_18, 12);
        ui_mark_rect_dirty(kReticleBtn);
    }

    if (filter_changed) {
        draw_filter_buttons(active_filter);
        tab5_fb_mark_dirty(32, 562, 796, 62);
        bm_draw_rect(kViewX - 2, kViewY - 2, TAB5_CAM_PREVIEW_W + 4, TAB5_CAM_PREVIEW_H + 4,
                     kFilterColors[(int)active_filter % 5]);
    }

    if (s_gallery_dirty) {
        draw_right_gallery(cam, false);
        s_gallery_dirty = false;
    }

    uint32_t cur_fc   = cam ? cam->frame_count : 0u;
    bool     cur_live = cam ? cam->streaming_live : false;
    if (cur_fc != s_rendered_frame_cnt || cur_live != s_rendered_live_flag ||
        s_flash_timer > 0.0f || flash_changed || reticle_toggled || filter_changed) {
        s_rendered_frame_cnt = cur_fc;
        s_rendered_live_flag = cur_live;
        draw_viewport_and_rails(cam, active_filter);
    }
}
