/** @file ui_camera.cpp
 * Trap Cam uses the same 640 x 360 preview in both orientations.
 */

#include "ui_common.h"
#include "tab5_capture.h"

static constexpr int16_t kViewX = 40;
static constexpr int16_t kViewY = 146;
static constexpr UiRect kPreview = {16, 94, 688, 610};
static constexpr UiRect kMotion = {40, 510, 640, 41};
static const char* const kFilters[TAB5_CAM_FILTER_COUNT] = {
    "Motion glow", "Motion only", "Red night", "Thermal", "Live view"
};

struct CameraLayout {
    UiRect controls;
    UiRect snap;
    UiRect arm;
};

static CameraLayout camera_layout(bool portrait) {
    if (portrait) {
        return {{16, 718, 688, 462}, {40, 940, 640, 70}, {40, 1024, 640, 64}};
    }
    return {{720, 94, 544, 610}, {744, 496, 496, 68}, {744, 576, 496, 58}};
}

static UiRect filter_button(int index, bool portrait) {
    if (!portrait) return {744, (int16_t)(156 + index * 66), 496, 56};
    if (index < 3) return {(int16_t)(40 + index * 217), 784, 206, 60};
    return {(int16_t)(40 + (index - 3) * 326), 856, 314, 60};
}

static UiRect thumb_rect(uint8_t index) {
    return {(int16_t)(28 + index * 168), 558, TAB5_CAM_THUMB_W, 130};
}

static bool slot_has_photo(uint8_t slot, char out_label[24] = nullptr) {
    char tmp[24] = {};
    char* dst = out_label ? out_label : tmp;
    const uint16_t* thumb = tab5_camera_get_evidence_thumb(slot, dst);
    const uint16_t* full = tab5_camera_get_evidence_full(slot);
    return (full != nullptr) || (thumb != nullptr);
}

static bool s_armed;
static float s_cooldown;
static float s_flash;
static uint32_t s_frame;
static uint32_t s_photos;
static int s_motion;
static int s_limit = -1;
static bool s_live;
static bool s_busy;
static int s_thermal;
static bool s_overlay;
static tab5_cam_filter_t s_filter;
static int s_preview_slot = -1;

void ui_camera_init(void) {
    s_armed = false;
    s_cooldown = 0;
    s_flash = 0;
    s_filter = TAB5_CAM_FILTER_COUNT;
    s_preview_slot = -1;
}

static void draw_preview(const tab5_camera_state_t* cam, bool live, bool motion, bool full) {
    constexpr int16_t w = TAB5_CAM_PREVIEW_W, h = TAB5_CAM_PREVIEW_H;
    bool direct = false;
    if (live) {
        // The corner marks need the first and last 34 rows. Send complete
        // tile rows between the marks directly from the camera to the panel.
        constexpr int top = (kViewY + 34 + 31) & ~31;
        constexpr int bottom = (kViewY + h - 34) & ~31;
        const uint16_t* frame = cam->frame_rgb565;
        direct = !full && s_flash <= 0 &&
                 tab5_fb_present_preview(frame + (top - kViewY) * w, kViewX, top, w, bottom - top);
        if (direct) {
            bm_blit_rgb565(kViewX, kViewY, w, top - kViewY, frame);
            bm_blit_rgb565(kViewX, bottom, w, kViewY + h - bottom, frame + (bottom - kViewY) * w);
            tab5_fb_mark_dirty(kViewX, kViewY, w, top - kViewY);
            tab5_fb_mark_dirty(kViewX, bottom, w, kViewY + h - bottom);
        } else {
            bm_blit_rgb565(kViewX, kViewY, w, h, frame);
        }
        uint16_t color = s_flash > 0 ? UI_WHITE : (motion ? g_pal.amber : g_pal.primary);
        for (int i = 0; i < 4; ++i) {
            int16_t x = kViewX + ((i & 1) ? w - 12 : 10);
            int16_t y = kViewY + ((i & 2) ? h - 12 : 10);
            bm_fill_rect(x - ((i & 1) ? 22 : 0), y, 24, 2, color);
            bm_fill_rect(x, y - ((i & 2) ? 22 : 0), 2, 24, color);
        }
        if (s_flash > 0) bm_draw_rect(kViewX, kViewY, w, h, UI_WHITE);
    } else {
        bm_fill_rect(kViewX, kViewY, w, h, g_pal.bg_inset);
        bm_draw_string(kViewX + w / 2, kViewY + h / 2,
                       cam && cam->sensor_detected ? "Waiting for a camera frame" : "No camera detected",
                       g_pal.text_muted, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_MID_CENTER);
    }
    if (!direct) tab5_fb_mark_dirty(kViewX, kViewY, w, h);
}

static void draw_motion(int score, bool armed, int limit) {
    char text[24];
    if (score < 0) snprintf(text, sizeof(text), "Motion  --");
    else snprintf(text, sizeof(text), "Motion  %d%%", score);
    const uint16_t color = score >= limit ? g_pal.amber : g_pal.primary;
    bm_fill_rect(kMotion.x, kMotion.y, kMotion.w, kMotion.h, g_pal.bg_panel);
    bm_draw_string(40, 530, text, color, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
    ui_draw_gauge_bar(194, 525, 324, 10, score / 100.0f, color);
    bm_vline(194 + 324 * ui_clampi(limit, 1, 99) / 100, 518, 24, g_pal.amber);
    char right[24];
    snprintf(right, sizeof(right), "Armed at %d%%", limit);
    bm_draw_string(680, 530, armed ? right : "Manual",
                   armed ? g_pal.amber : g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(kMotion);
}

static void draw_photos() {
    for (uint8_t i = 0; i < TAB5_CAM_EVIDENCE_SLOTS; ++i) {
        int16_t x = 28 + i * 168;
        char label[24] = {};
        const uint16_t* thumb = tab5_camera_get_evidence_thumb(i, label);
        bm_fill_rect(x, 558, TAB5_CAM_THUMB_W, 130, g_pal.bg_panel);
        if (thumb) {
            bm_blit_rgb565(x, 558, TAB5_CAM_THUMB_W, TAB5_CAM_THUMB_H, thumb);
            bm_draw_rect(x, 558, TAB5_CAM_THUMB_W, TAB5_CAM_THUMB_H, i == 0 ? g_pal.secondary : g_pal.line);
            // The HAL puts the trigger name before the time or photo number.
            const char* time = strrchr(label, ' ');
            bm_draw_string(x + 80, 672, time ? time + 1 : "Photo",
                           i == 0 ? g_pal.secondary : g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_CENTER);
        } else {
            ui_draw_inset({x, 558, TAB5_CAM_THUMB_W, TAB5_CAM_THUMB_H}, 4);
            char slot[12];
            snprintf(slot, sizeof(slot), "Photo %u", (unsigned)i + 1);
            bm_draw_string(x + 80, 603, slot, g_pal.text_muted, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
    }
    tab5_fb_mark_dirty(28, 558, 664, 130);
}

static void draw_filters(const CameraLayout& layout, bool portrait, tab5_cam_filter_t filter,
                         int thermal, bool overlay) {
    const UiRect& panel = layout.controls;
    char position[16];
    snprintf(position, sizeof(position), "%02d / %02d", (int)filter + 1, (int)TAB5_CAM_FILTER_COUNT);
    bm_fill_rect(panel.x + panel.w - 150, panel.y + 12, 130, 36, g_pal.bg_panel);
    bm_draw_string(panel.x + panel.w - 24, panel.y + 30, position,
                   g_pal.primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    tab5_fb_mark_dirty(panel.x + panel.w - 150, panel.y + 12, 130, 36);
    for (int i = 0; i < TAB5_CAM_FILTER_COUNT; ++i) {
        const UiRect button = filter_button(i, portrait);
        const bool unavailable = i == TAB5_CAM_FILTER_THERMAL && !thermal;
        const char* label = unavailable
            ? (portrait ? "Thermal (Sim / opt. U016)" : "Thermal (Bench sim / optional U016)")
            : kFilters[i];
        ui_draw_pill(button, label,
                     unavailable ? g_pal.line : g_pal.primary, i == filter, BM_FONT_18, 6);
        ui_mark_rect_dirty(button);
    }
    const char* source = overlay ? (thermal == 2 ? "Bench sim heat map" : "Optional Port A overlay") : kFilters[filter];
    bm_fill_rect(290, 104, 390, 36, g_pal.bg_panel);
    bm_draw_string(680, 120, source, overlay && thermal == 2 ? g_pal.amber : g_pal.text_muted,
                   g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    tab5_fb_mark_dirty(290, 104, 390, 36);
}

static void blit_thumb_upscaled_4x(int16_t dst_x, int16_t dst_y, const uint16_t* thumb) {
    uint16_t* fb = bm_gfx_fb();
    if (!fb || !thumb) return;
    for (int y = 0; y < TAB5_CAM_THUMB_H; ++y) {
        const uint16_t* srow = thumb + y * TAB5_CAM_THUMB_W;
        int16_t py = dst_y + y * 4;
        if (py < 0 || py + 3 >= g_fb_h) continue;
        uint16_t* drow0 = fb + (size_t)py * g_fb_w + dst_x;
        for (int x = 0; x < TAB5_CAM_THUMB_W; ++x) {
            uint16_t px = srow[x];
            int dx = x * 4;
            drow0[dx] = drow0[dx + 1] = drow0[dx + 2] = drow0[dx + 3] = px;
        }
        memcpy(drow0 + g_fb_w, drow0, TAB5_CAM_PREVIEW_W * sizeof(uint16_t));
        memcpy(drow0 + 2 * g_fb_w, drow0, TAB5_CAM_PREVIEW_W * sizeof(uint16_t));
        memcpy(drow0 + 3 * g_fb_w, drow0, TAB5_CAM_PREVIEW_W * sizeof(uint16_t));
    }
}

static bool handle_evidence_overlay(const tab5_touch_state_t* touch, bool portrait, bool full_redraw) {
    uint8_t valid_slots[TAB5_CAM_EVIDENCE_SLOTS] = {};
    int valid_count = 0;
    int current_pos = -1;
    for (uint8_t i = 0; i < TAB5_CAM_EVIDENCE_SLOTS; ++i) {
        if (slot_has_photo(i)) {
            if ((int)i == s_preview_slot) current_pos = valid_count;
            valid_slots[valid_count++] = i;
        }
    }
    if (current_pos < 0 || valid_count == 0) {
        s_preview_slot = -1;
        s_filter = TAB5_CAM_FILTER_COUNT;
        ui_request_full_redraw();
        return true;
    }

    const int16_t body_h = portrait ? (g_fb_h - UI_TOPBAR_H - UI_PORTRAIT_DOCK_H) : (g_fb_h - UI_TOPBAR_H);
    const int16_t panel_w = portrait ? 688 : 720;
    const int16_t panel_h = 548;
    const UiRect panel = {(int16_t)((g_fb_w - panel_w) / 2),
                          (int16_t)(UI_TOPBAR_H + (body_h - panel_h) / 2), panel_w, panel_h};
    const int16_t img_x = (g_fb_w - TAB5_CAM_PREVIEW_W) / 2;
    const int16_t img_y = panel.y + 66;
    const int16_t btn_y = img_y + TAB5_CAM_PREVIEW_H + 18;
    const UiRect prev_btn = {img_x, btn_y, 176, 74};
    const UiRect next_btn = {(int16_t)(img_x + 190), btn_y, 176, 74};
    const UiRect close_btn = {(int16_t)(img_x + 380), btn_y, 260, 74};
    const UiRect body_area = {0, UI_TOPBAR_H, g_fb_w, body_h};

    bool redraw_modal = full_redraw;
    if (ui_rect_tapped(close_btn, touch, 6) ||
        (ui_rect_tapped(body_area, touch, 0) && !ui_rect_tapped(panel, touch, 8))) {
        s_preview_slot = -1;
        s_filter = TAB5_CAM_FILTER_COUNT;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
        ui_request_full_redraw();
        return true;
    }
    if (valid_count > 1 && ui_rect_tapped(prev_btn, touch, 4)) {
        current_pos = (current_pos + valid_count - 1) % valid_count;
        s_preview_slot = valid_slots[current_pos];
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
        redraw_modal = true;
    } else if (valid_count > 1 && ui_rect_tapped(next_btn, touch, 4)) {
        current_pos = (current_pos + 1) % valid_count;
        s_preview_slot = valid_slots[current_pos];
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
        redraw_modal = true;
    }

    if (!redraw_modal) return true;

    bm_fill_rect(body_area.x, body_area.y, body_area.w, body_area.h, g_pal.bg_ink);
    ui_draw_panel(panel, g_pal.primary);

    char title[32];
    snprintf(title, sizeof(title), "Photo %d of %d", current_pos + 1, valid_count);
    bm_draw_string(img_x, panel.y + 34, title, g_pal.primary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);

    char label[24] = {};
    const uint16_t* thumb = tab5_camera_get_evidence_thumb((uint8_t)s_preview_slot, label);
    const uint16_t* full = tab5_camera_get_evidence_full((uint8_t)s_preview_slot);
    bm_draw_string(img_x + TAB5_CAM_PREVIEW_W, panel.y + 34, label[0] ? label : "Evidence snapshot",
                   g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);

    if (full) {
        bm_blit_rgb565(img_x, img_y, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H, full);
    } else if (thumb) {
        blit_thumb_upscaled_4x(img_x, img_y, thumb);
    } else {
        bm_fill_rect(img_x, img_y, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H, g_pal.bg_inset);
    }
    bm_draw_rect(img_x - 1, img_y - 1, TAB5_CAM_PREVIEW_W + 2, TAB5_CAM_PREVIEW_H + 2, g_pal.line);

    if (valid_count > 1) {
        ui_draw_pill(prev_btn, "< Prev", g_pal.primary, false, BM_FONT_24, 6);
        ui_draw_pill(next_btn, "Next >", g_pal.primary, false, BM_FONT_24, 6);
    } else {
        ui_draw_button(prev_btn, "< Prev", g_pal.bg_track, g_pal.text_muted, BM_FONT_24, 6);
        ui_draw_button(next_btn, "Next >", g_pal.bg_track, g_pal.text_muted, BM_FONT_24, 6);
    }
    ui_draw_button(close_btn, "Close", g_pal.primary, g_pal.text_dark, BM_FONT_24, 6);
    ui_mark_rect_dirty(body_area);
    return true;
}

void ui_camera_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const bool portrait = ui_is_portrait();
    if (s_preview_slot >= 0) {
        handle_evidence_overlay(touch, portrait, full_redraw);
        return;
    }

    const CameraLayout layout = camera_layout(portrait);
    const auto* cam = tab5_camera_get_state();
    const auto* grove = tab5_grove_ghost_get_state();
    const bool live = cam && cam->available && cam->streaming_live && cam->frame_rgb565 &&
                      cam->width == TAB5_CAM_PREVIEW_W && cam->height == TAB5_CAM_PREVIEW_H;
    const bool busy = capture::active() || capture::status().loading;
    if (busy && s_armed) s_armed = false;
    const int thermal = grove && grove->thermal_grid_valid ? (grove->sim_enabled ? 2 : 1) : 0;
    tab5_cam_filter_t filter = tab5_camera_get_filter();
    bool overlay = grove && grove->overlay_on_camera;
    if (!thermal && (overlay || filter == TAB5_CAM_FILTER_THERMAL)) {
        if (filter == TAB5_CAM_FILTER_THERMAL) {
            filter = TAB5_CAM_FILTER_NORMAL;
            tab5_camera_set_filter(filter);
        }
        tab5_grove_ghost_set_cam_overlay(false);
        overlay = false;
    }

    for (uint8_t i = 0; i < TAB5_CAM_EVIDENCE_SLOTS; ++i) {
        if (!ui_rect_tapped(thumb_rect(i), touch, 4)) continue;
        if (slot_has_photo(i)) {
            s_preview_slot = i;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
            ui_request_full_redraw();
            return;
        }
    }

    for (int i = 0; i < TAB5_CAM_FILTER_COUNT; ++i) {
        if (!ui_rect_tapped(filter_button(i, portrait), touch, 4)) continue;
        if (i == TAB5_CAM_FILTER_THERMAL && !thermal) {
            ui_navigate(TAB5_SCREEN_GROVE, true);
            return;
        }
        filter = (tab5_cam_filter_t)i;
        overlay = filter == TAB5_CAM_FILTER_THERMAL;
        tab5_grove_ghost_set_cam_overlay(overlay);
        tab5_camera_set_filter(filter);
        tab5_audio_play_tone((uint16_t)(460 + i * 85), 50);
        break;
    }
    bool toggle = (s_armed || (live && !busy)) && ui_rect_tapped(layout.arm, touch, 5);
    if (toggle) {
        s_armed = !s_armed;
        tab5_audio_play_tone(s_armed ? 880 : 440, 65);
    }

    const int motionLimit = ui_clampi(capture::thresholds().motion, capture::MinThresholds.motion, capture::MaxThresholds.motion);
    const bool flashing = s_flash > 0;
    s_flash = fmaxf(0, s_flash - dt_sec);
    s_cooldown = fmaxf(0, s_cooldown - dt_sec);
    const int score = live ? (int)ui_clampf(tab5_camera_get_motion_score(), 0, 100) : -1;
    const bool manual = ui_rect_tapped(layout.snap, touch, 5);
    const bool trigger = s_armed && score >= motionLimit && s_cooldown <= 0;
    if (live && !busy && (manual || trigger)) {
        const uint32_t before = cam->snapshot_count;
        if (tab5_camera_trigger_evidence_snap(manual ? "MANUAL_TRAP" : "MOTION_SPIKE") != before) {
            s_flash = 0.2f;
            s_cooldown = 2.2f;
        }
    }

    if (full_redraw) {
        ui_draw_panel(kPreview, g_pal.primary);
        ui_draw_panel(layout.controls, g_pal.primary);
        bm_draw_string(layout.controls.x + 24, layout.controls.y + 30, "Camera filter",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);
        bm_draw_rect(kViewX - 1, kViewY - 1, TAB5_CAM_PREVIEW_W + 2, TAB5_CAM_PREVIEW_H + 2, g_pal.line);
    }
    if (full_redraw || motionLimit != s_limit) {
        char hint[56];
        snprintf(hint, sizeof(hint), "The trap takes a photo at %d%% motion.", motionLimit);
        const int16_t hy = (int16_t)(layout.arm.y + layout.arm.h + 16);
        bm_fill_rect(layout.controls.x + 20, hy, layout.controls.w - 40, 32, g_pal.bg_panel);
        bm_draw_string(layout.controls.x + 24, hy + 16, hint,
                       g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
        tab5_fb_mark_dirty(layout.controls.x + 20, hy, layout.controls.w - 40, 32);
    }
    if (full_redraw || live != s_live || busy != s_busy || toggle) {
        bm_fill_rect(40, 104, 240, 36, g_pal.bg_panel);
        bm_fill_circle(47, 120, 5, live ? g_pal.secondary : g_pal.text_muted);
        bm_draw_string(64, 120, live ? "Live camera" : "Trap Cam",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);
        tab5_fb_mark_dirty(40, 104, 240, 36);
        const bool ready = live && !busy;
        const char* snap_label = busy ? (capture::active() ? "Capture in progress" : "Card busy") : "Take photo";
        ui_draw_button(layout.snap, snap_label,
                       ready ? g_pal.primary : g_pal.bg_track, ready ? g_pal.text_dark : g_pal.text_muted,
                       BM_FONT_24, 6);
        ui_draw_pill(layout.arm, s_armed ? "Disarm" : "Arm trap",
                     s_armed ? g_pal.amber : (ready ? g_pal.primary : g_pal.line), s_armed, BM_FONT_18, 6);
        ui_mark_rect_dirty(layout.snap);
        ui_mark_rect_dirty(layout.arm);
    }
    if (full_redraw || filter != s_filter || thermal != s_thermal || overlay != s_overlay) {
        draw_filters(layout, portrait, filter, thermal, overlay);
    }
    if (full_redraw || score != s_motion || motionLimit != s_limit || toggle) {
        draw_motion(score, s_armed, motionLimit);
    }
    const uint32_t frame = cam ? cam->frame_count : 0;
    const uint32_t photos = cam ? cam->snapshot_count : 0;
    const uint8_t evid_count = tab5_camera_get_evidence_count();
    static uint8_t s_evid_count;
    if (full_redraw || photos != s_photos || evid_count != s_evid_count) draw_photos();
    if (full_redraw || frame != s_frame || live != s_live || filter != s_filter || flashing != (s_flash > 0)) {
        draw_preview(cam, live, score >= motionLimit, full_redraw);
    }
    s_live = live;
    s_busy = busy;
    s_motion = score;
    s_limit = motionLimit;
    s_frame = frame;
    s_photos = photos;
    s_evid_count = evid_count;
    s_filter = filter;
    s_overlay = overlay;
    s_thermal = thermal;
}
