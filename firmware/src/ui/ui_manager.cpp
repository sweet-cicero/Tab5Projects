#include "tab5_accessories.h"
#include "ui_common.h"
#include "ui_trace.h"
#include "ui_help.h"
#include "ui_review.h"
#include "ui_usb_banner.h"
#include "tab5_capture.h"
#include <atomic>

UiGhostPalette g_pal;

static Tab5ScreenId s_active_screen = TAB5_SCREEN_TRACE;
static std::atomic<bool> s_full_redraw_pending{true};
static bool s_night_red_mode;
static bool s_help;
static bool s_dim;
static uint32_t s_last_touch;
static tab5_orientation_t s_last_orient;
static int16_t s_last_fb_w, s_last_fb_h;

static void apply_palette(bool night_red) {
    if (!night_red) {
        g_pal = UiGhostPalette{BM_RGB565(6, 15, 25),    BM_RGB565(11, 25, 39),    BM_RGB565(15, 32, 47),
                               BM_RGB565(20, 45, 65),   BM_RGB565(6, 17, 28),     BM_RGB565(24, 51, 69),
                               BM_RGB565(43, 72, 94),   BM_RGB565(235, 246, 255), BM_RGB565(161, 187, 206),
                               BM_RGB565(4, 20, 32),    BM_RGB565(107, 214, 255), BM_RGB565(98, 235, 198),
                               BM_RGB565(255, 194, 97), BM_RGB565(255, 105, 120)};
        tab5_display_set_brightness(235);
    } else {
        g_pal =
            UiGhostPalette{BM_RGB565(0x0B, 0x02, 0x04), BM_RGB565(0x18, 0x04, 0x07), BM_RGB565(0x21, 0x06, 0x0A),
                           BM_RGB565(0x36, 0x0B, 0x12), BM_RGB565(0x06, 0x01, 0x02), BM_RGB565(0x2D, 0x09, 0x0F),
                           BM_RGB565(0x62, 0x15, 0x20), BM_RGB565(0xFF, 0xD4, 0xD8), BM_RGB565(0xC8, 0x64, 0x70),
                           BM_RGB565(0x10, 0x02, 0x03), BM_RGB565(0xFF, 0x2E, 0x44), BM_RGB565(0xFF, 0x70, 0x24),
                           BM_RGB565(0xFF, 0x9E, 0x18), BM_RGB565(0xFF, 0x48, 0x62)};
        tab5_display_set_brightness(65);
    }
}

bool ui_is_night_red(void) {
    return s_night_red_mode;
}

bool ui_is_dimmed(void) {
    return s_dim;
}

void ui_set_night_red(bool night_red) {
    if (s_night_red_mode != night_red) {
        s_night_red_mode = night_red;
        apply_palette(night_red);
        s_full_redraw_pending.store(true, std::memory_order_release);
    }
}

void ui_toggle_night_red(void) {
    ui_set_night_red(!s_night_red_mode);
    tab5_audio_play_tone(s_night_red_mode ? 330 : 660, 55);
}

Tab5ScreenId ui_get_active_screen(void) {
    return s_active_screen;
}

void ui_request_full_redraw(void) {
    s_full_redraw_pending.store(true, std::memory_order_release);
}

static bool nav_locked(void) {
    return accessories::busy() || capture::active() || capture::status().loading ||
           capture::learnStatus().phase != capture::LearnPhase::Idle ||
           (ui_trace_panel() == TracePanel::Review && ui_review_busy());
}

void ui_navigate(Tab5ScreenId screen, bool play_click) {
    if (screen < TAB5_SCREEN_HOME || screen >= TAB5_SCREEN_COUNT || nav_locked()) return;
    if (s_active_screen != screen || s_help || ui_trace_panel() != TracePanel::Main) {
        s_active_screen = screen;
        s_full_redraw_pending.store(true, std::memory_order_release);
        s_help = false;
        ui_trace_home();
        if (play_click) tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
}

bool ui_rect_tapped(const UiRect& r, const tab5_touch_state_t* touch, int16_t pad) {
    if (!touch) return false;
    if (touch->primary_just_pressed && r.contains_padded(touch->primary_x, touch->primary_y, pad)) {
        return true;
    }
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const tab5_touch_point_t& pt = touch->points[i];
        if (pt.valid && pt.just_pressed && r.contains_padded(pt.x, pt.y, pad)) {
            return true;
        }
    }
    return false;
}

bool ui_rect_held(const UiRect& r, const tab5_touch_state_t* touch, int16_t* out_x, int16_t* out_y, int16_t pad) {
    if (!touch || !touch->primary_down) return false;
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const tab5_touch_point_t& pt = touch->points[i];
        if (pt.valid && pt.pressed && r.contains_padded(pt.x, pt.y, pad)) {
            if (out_x) *out_x = pt.x;
            if (out_y) *out_y = pt.y;
            return true;
        }
    }
    if (r.contains_padded(touch->primary_x, touch->primary_y, pad)) {
        if (out_x) *out_x = touch->primary_x;
        if (out_y) *out_y = touch->primary_y;
        return true;
    }
    return false;
}

void ui_draw_screen_bg(void) {
    bm_fill_rect(0, UI_TOPBAR_H, g_fb_w, g_fb_h - UI_TOPBAR_H, g_pal.bg_ink);
}

void ui_draw_panel(const UiRect& r, uint16_t top_accent, bool highlighted, int16_t radius) {
    uint16_t fill = highlighted ? g_pal.bg_elevated : g_pal.bg_panel;
    uint16_t border = highlighted ? (top_accent ? top_accent : g_pal.primary) : g_pal.line;
    bm_draw_card(r.x, r.y, r.w, r.h, radius, fill, border, top_accent);
    if (highlighted) {
        bm_stroke_round_rect2(r.x, r.y, r.w, r.h, radius, border);
    }
}

void ui_draw_inset(const UiRect& r, int16_t radius) {
    bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, g_pal.bg_inset);
    bm_stroke_round_rect(r.x, r.y, r.w, r.h, radius, g_pal.line);
}

void ui_draw_button(const UiRect& r, const char* label, uint16_t bg_col, uint16_t text_col,
                    BmFontId font, int16_t radius) {
    bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, bg_col);
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, text_col, bg_col, font, BM_ALIGN_MID_CENTER);
}

void ui_draw_pill(const UiRect& r, const char* label, uint16_t accent_col, bool selected, BmFontId font,
                  int16_t radius) {
    if (selected) {
        bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, accent_col);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, g_pal.text_dark, accent_col, font,
                       BM_ALIGN_MID_CENTER);
    } else {
        uint16_t fill = bm_blend565(accent_col, g_pal.bg_panel, 30);
        uint16_t border = bm_blend565(accent_col, g_pal.line, 135);
        bm_fill_round_rect(r.x, r.y, r.w, r.h, radius, fill);
        bm_stroke_round_rect(r.x, r.y, r.w, r.h, radius, border);
        bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, g_pal.text_primary, fill, font, BM_ALIGN_MID_CENTER);
    }
}

void ui_draw_gauge_bar(int16_t x, int16_t y, int16_t w, int16_t h, float norm_0_1, uint16_t fill_col,
                       uint16_t track_col) {
    uint16_t trk = (track_col != 0) ? track_col : g_pal.bg_track;
    float n = ui_clampf(norm_0_1, 0.0f, 1.0f);
    int16_t rad = h / 2;
    bm_fill_round_rect(x, y, w, h, rad, trk);
    int16_t fw = (int16_t)(n * (float)w + 0.5f);
    if (fw > 0) {
        if (fw < h) fw = h;
        if (fw > w) fw = w;
        bm_fill_round_rect(x, y, fw, h, rad, fill_col);
    }
}

void ui_draw_bipolar_bar(int16_t x, int16_t y, int16_t w, int16_t h, float norm_neg1_to_1, uint16_t pos_col,
                         uint16_t neg_col) {
    float n = ui_clampf(norm_neg1_to_1, -1.0f, 1.0f);
    int16_t rad = h / 2;
    int16_t mid = x + w / 2;
    bm_fill_round_rect(x, y, w, h, rad, g_pal.bg_track);
    if (n >= 0.01f) {
        int16_t fw = (int16_t)(n * (float)(w / 2));
        if (fw > 0) bm_fill_rect(mid, y + 1, fw, h - 2, pos_col);
    } else if (n <= -0.01f) {
        int16_t fw = (int16_t)((-n) * (float)(w / 2));
        if (fw > 0) bm_fill_rect(mid - fw, y + 1, fw, h - 2, neg_col);
    }
    bm_vline(mid, y, h, g_pal.text_muted);
}

void ui_draw_lab_header(const char* title, const char* subtitle, uint16_t accent_col) {
    bm_fill_round_rect(16, 86, 6, 48, 3, accent_col);
    bm_draw_string(30, 85, title, g_pal.text_primary, g_pal.bg_ink, BM_FONT_24, BM_ALIGN_TOP_LEFT);
    bm_draw_string(31, 117, subtitle, g_pal.text_muted, g_pal.bg_ink, BM_FONT_14, BM_ALIGN_TOP_LEFT);
}

// Home has a separate navigation row. Tools keep the full drawing area below the header.
static bool main_screen() {
    return s_active_screen == TAB5_SCREEN_TRACE && ui_trace_panel() == TracePanel::Main;
}

static const char* const tools[] = {"HOME",     "PKE METER",  "EVP LAB", "MUSIC BOX",
                                    "TRAP CAM", "RF & DRAIN", "PORT A"};
static const char* const short_names[] = {"HOME", "PKE", "EVP", "BOX", "CAM", "RF", "PORT A"};

static UiRect tab_rect(int i) {
    const bool compact = !main_screen() && !ui_is_portrait();
    const int w = compact ? 772 : g_fb_w;
    const int top =
        compact ? 0 : (ui_is_portrait() && !main_screen() ? g_fb_h - UI_PORTRAIT_DOCK_H : UI_TOPBAR_H);
    const int h = compact ? UI_TOPBAR_H : (ui_is_portrait() ? UI_PORTRAIT_DOCK_H : 70);
    return {(int16_t)(w * i / 7), (int16_t)top, (int16_t)(w * (i + 1) / 7 - w * i / 7), (int16_t)h};
}

static void draw_tabs() {
    for (int i = 0; i < 7; ++i) {
        const auto r = tab_rect(i);
        const bool short_tab = r.w < 150;
        const bool active = (i == 0 ? TAB5_SCREEN_TRACE : (Tab5ScreenId)(i - 1)) == s_active_screen;
        const uint16_t bg = active ? g_pal.bg_elevated : g_pal.bg_ink;
        const uint16_t c = active ? g_pal.primary : g_pal.text_primary;
        bm_fill_rect(r.x, r.y, r.w, r.h, bg);
        bm_hline(r.x, r.y + r.h - 1, r.w, g_pal.line);
        bm_vline(r.x + r.w - 1, r.y + 12, r.h - 24, g_pal.line);
        if (active) bm_fill_rect(r.x, r.y + r.h - 4, r.w, 4, g_pal.primary);
        const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        const char* name = short_tab ? short_names[i] : tools[i];
        int offset = short_tab ? 0 : bm_text_width(name, BM_FONT_18) / 2 + 6;
        ui_trace_icon((TraceIcon)i, cx - offset, cy - (short_tab ? 13 : 0), c, bg);
        bm_draw_string(cx + (short_tab ? 0 : 19), cy + (short_tab ? 17 : 0), name, c, bg, BM_FONT_18,
                       BM_ALIGN_MID_CENTER);
    }
}

enum class Key { Help, Night, Lock, Review, Guide, Home };
static UiRect key(Key k) {
    int x = g_fb_w - (ui_is_portrait() ? 374 : 470);
    switch (k) {
    case Key::Help:
        return {(int16_t)x, 0, 112, 78};
    case Key::Night:
        return {(int16_t)(x + 112), 0, 72, 78};
    case Key::Lock:
        return {(int16_t)(x + 184), 0, 72, 78};
    case Key::Review:
        return {(int16_t)(x - 156), 0, 156, 78};
    case Key::Guide:
        return ui_is_portrait() ? UiRect{54, 9, 126, 60} : UiRect{452, 9, 176, 60};
    default:
        return {0, 0, 152, 78};
    }
}

static bool shell_touch(const tab5_touch_state_t* t) {
    if (!t || (s_help && ui_help_is_guide())) return false;
    const bool armed = capture::active();
    auto tapped = [&](Key k) { return ui_rect_tapped(key(k), t, 0); };
    if (tapped(Key::Help)) {
        if (s_help) {
            s_help = false;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        } else {
            s_help = true;
            const auto panel = ui_trace_panel();
            ui_help_open(s_active_screen, panel == TracePanel::Review, armed,
                         panel == TracePanel::Timer     ? 1
                         : panel == TracePanel::Options ? 2
                         : panel == TracePanel::Limits  ? 3
                                                        : 0);
        }
        ui_request_full_redraw();
        return true;
    }
    if (tapped(Key::Night)) {
        ui_toggle_night_red();
        return true;
    }
    if (tapped(Key::Lock)) {
        tab5_display_set_orientation_lock(!tab5_display_is_orientation_locked());
        return true;
    }
    if (s_help || nav_locked()) return false;
    if (main_screen() && tapped(Key::Guide)) {
        s_help = true;
        ui_help_open_guide();
        ui_request_full_redraw();
        return true;
    }
    if (main_screen() && tapped(Key::Review)) {
        ui_trace_review(false);
        return true;
    }
    if (!main_screen() && (s_active_screen == TAB5_SCREEN_TRACE || ui_is_portrait()) && tapped(Key::Home)) {
        ui_navigate(TAB5_SCREEN_TRACE);
        return true;
    }
    if (main_screen() || s_active_screen != TAB5_SCREEN_TRACE) {
        for (int i = 0; i < 7; ++i)
            if (ui_rect_tapped(tab_rect(i), t, 0)) {
                ui_navigate(i == 0 ? TAB5_SCREEN_TRACE : (Tab5ScreenId)(i - 1));
                return true;
            }
    }
    return false;
}

static void header(bool full) {
    static int last_min = -1, last_pct = -1, last_count = -1, last_lock = -1;
    const auto* rtc = tab5_rtc_get_time();
    const auto* p = tab5_power_get_state();
    int minute = rtc->available ? rtc->hour * 60 + rtc->minute : -1;
    int pct = p->ina226_available ? p->battery_percent : -1;
    bool port = ui_is_portrait(), locked = tab5_display_is_orientation_locked();
    int count = capture::sessionCount();
    auto bg = g_pal.bg_topbar, fg = g_pal.text_primary, accent = g_pal.primary;
    const bool learning = capture::learnStatus().phase != capture::LearnPhase::Idle;
    const bool busyMode = capture::active() || learning;
    if (full) {
        bm_fill_rect(0, 0, g_fb_w, UI_TOPBAR_H, bg);
        bm_hline(0, UI_TOPBAR_H - 1, g_fb_w, g_pal.line);
        if (main_screen()) {
            const bool armed = capture::active();
            const bool showGuide = !busyMode && !s_help;
            ui_trace_icon(TraceIcon::Home, 32, 38, accent, bg);
            if (showGuide) {
                ui_draw_pill(key(Key::Guide), "How to use", accent, false, port ? BM_FONT_18 : BM_FONT_24);
            }
            if (!port || !showGuide) {
                bm_draw_string(56, 38, port ? "TRAP" : "GHOST TRAP", accent, bg, BM_FONT_24, BM_ALIGN_MID_LEFT);
            }
            if (!port || busyMode) {
                int x = port ? 150 : 264;
                auto c = busyMode ? g_pal.amber : g_pal.secondary;
                bm_fill_circle(x, 38, 5, c);
                bm_draw_string(x + 16, 38, armed ? "ARMED" : learning ? "LEARNING" : "READY", c, bg, BM_FONT_18,
                               BM_ALIGN_MID_LEFT);
            }
        } else if (s_active_screen == TAB5_SCREEN_TRACE || port) {
            ui_trace_icon(TraceIcon::Home, 30, 38, accent, bg);
            bm_draw_string(54, 38, "HOME", accent, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
            auto panel = ui_trace_panel();
            const char* title = s_active_screen != TAB5_SCREEN_TRACE ? short_names[s_active_screen + 1]
                                : learning                           ? "LEARN ROOM"
                                : panel == TracePanel::Review        ? "REVIEW"
                                : panel == TracePanel::Timer         ? "TIMER"
                                : panel == TracePanel::Accessories   ? "USB-A"
                                : panel == TracePanel::Limits        ? "ALERT LIMITS"
                                                                     : "OPTIONS";
            bm_draw_string(165, 38, title, fg, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
        }
        auto h = key(Key::Help);
        ui_trace_icon(TraceIcon::Help, h.x + 18, 38, accent, bg);
        bm_draw_string(h.x + 42, 38, "HELP", fg, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
        ui_trace_icon(TraceIcon::Night, key(Key::Night).x + 36, 38, fg, bg);
        if (!busyMode && (main_screen() || s_active_screen != TAB5_SCREEN_TRACE) &&
            (!s_help || (!main_screen() && !port))) {
            draw_tabs();
        }
    }
    if ((full || last_count != count) && main_screen() && !busyMode) {
        const auto r = key(Key::Review);
        bm_fill_rect(r.x, 8, r.w, 60, bg);
        ui_trace_icon(TraceIcon::Folder, r.x + 17, 38, fg, bg);
        bm_draw_string(r.x + 38, 38, "REVIEW", fg, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
        char buf[12];
        snprintf(buf, sizeof buf, "%02d", count);
        if (count < 100) bm_draw_string(r.x + 115, 38, buf, accent, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
        ui_mark_rect_dirty(r);
    }
    if (full || last_lock != locked) {
        auto r = key(Key::Lock);
        bm_fill_rect(r.x, 8, r.w, 60, bg);
        ui_trace_icon(TraceIcon::Padlock, r.x + 36, 38, locked ? g_pal.amber : fg, bg);
        ui_mark_rect_dirty(r);
    }
    if (full || last_min != minute || last_pct != pct) {
        int x = key(Key::Lock).x + 72;
        bm_fill_rect(x, 8, g_fb_w - x, 60, bg);
        bm_vline(x, 22, 32, g_pal.line);
        ui_trace_icon(TraceIcon::Power, x + 24, 38, accent, bg);
        char buf[20];
        snprintf(buf, sizeof buf, "%d%%", pct);
        bm_draw_string(x + 44, 38, pct < 0 ? "--" : buf, pct >= 0 && pct <= 20 ? g_pal.alert : fg, bg, BM_FONT_18,
                       BM_ALIGN_MID_LEFT);
        if (!port) {
            snprintf(buf, sizeof buf, "%02d:%02d", minute / 60, minute % 60);
            bm_draw_string(g_fb_w - 30, 38, minute < 0 ? "--:--" : buf, fg, bg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        tab5_fb_mark_dirty(x, 8, g_fb_w - x, 60);
    }
    last_min = minute;
    last_pct = pct;
    last_count = count;
    last_lock = locked;
}

extern "C" void tab5_ui_init(void) {
    bm_gfx_init();
    s_night_red_mode = false;
    apply_palette(false);
    s_active_screen = TAB5_SCREEN_TRACE;
    s_full_redraw_pending.store(true, std::memory_order_release);
    s_last_orient = tab5_display_get_orientation();
    s_last_fb_w = 0;
    s_last_fb_h = 0;

    ui_home_init();
    ui_evp_init();
    ui_seismo_init();
    ui_camera_init();
    ui_rf_init();
    ui_grove_init();
}

static void draw_frame(bool prepare) {
    int16_t cur_w = (int16_t)tab5_display_width();
    int16_t cur_h = (int16_t)tab5_display_height();
    if (cur_w <= 0 || cur_h <= 0) {
        cur_w = 1280;
        cur_h = 720;
    }

    if (!bm_gfx_begin_frame(cur_w, cur_h)) {
        return;
    }

    tab5_orientation_t cur_orient = tab5_display_get_orientation();
    if (cur_orient != s_last_orient || cur_w != s_last_fb_w || cur_h != s_last_fb_h) {
        s_last_orient = cur_orient;
        s_last_fb_w = cur_w;
        s_last_fb_h = cur_h;
        s_full_redraw_pending.store(true, std::memory_order_release);
    }

    const tab5_touch_state_t* touch = tab5_touch_get_state();
    const tab5_touch_state_t* const raw_touch = touch;
    uint32_t dt_ms = tab5_hal_frame_dt_ms();
    if (dt_ms == 0) dt_ms = 16;
    if (dt_ms > 80) dt_ms = 80;
    float dt_sec = (float)dt_ms * 0.001f;

    static bool was_active;
    static capture::LearnPhase was_learn = capture::LearnPhase::Idle;
    bool armed = capture::active();
    const capture::LearnPhase learnPhase = capture::learnStatus().phase;
    const uint32_t now = tab5_hal_millis();
    if (was_active != armed) {
        s_last_touch = now;
        s_help = false;
        s_full_redraw_pending.store(true, std::memory_order_release);
        if (!armed && capture::status().phase == capture::Phase::Done) ui_trace_review(true);
        was_active = armed;
    }
    if ((was_learn == capture::LearnPhase::Idle) != (learnPhase == capture::LearnPhase::Idle)) {
        s_help = false;
        s_full_redraw_pending.store(true, std::memory_order_release);
    }
    was_learn = learnPhase;
    if (touch && (touch->primary_down || touch->primary_just_pressed)) s_last_touch = now;
    static const tab5_touch_state_t empty{};
    const bool dim = armed && !s_help && now - s_last_touch >= 30000;
    if (dim != s_dim) {
        s_dim = dim;
        if (dim) capture::notifyScreenDim();
        tab5_display_set_brightness(dim ? 5 : (s_night_red_mode ? 65 : 235));
        // The first tap restores the backlight. It must not stop Capture.
        if (!dim) touch = &empty;
    }
    const bool on_main = main_screen() && !s_help && learnPhase == capture::LearnPhase::Idle;
    /* The USB delete modal must see real finger state (to know when every finger has lifted)
     * even on frames where the wake tap was swallowed; strip presses so nothing fires. */
    const tab5_touch_state_t* banner_touch = touch;
    tab5_touch_state_t held_only;
    if (touch == &empty && raw_touch) {
        held_only = *raw_touch;
        held_only.primary_just_pressed = false;
        for (auto& p : held_only.points) p.just_pressed = false;
        banner_touch = &held_only;
    }
    if (prepare || ui_usb_banner_touch(banner_touch, on_main) || shell_touch(touch)) touch = &empty;
    const bool full = s_full_redraw_pending.exchange(false, std::memory_order_acq_rel);
    if (full) ui_draw_screen_bg();
    if (s_help) {
        if (!ui_help_is_guide()) header(full);
        if (ui_help_frame(touch, full)) {
            s_help = false;
            ui_request_full_redraw();
        }
    } else {
        header(full);
        switch (s_active_screen) {
        case TAB5_SCREEN_HOME:
            ui_home_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_EVP:
            ui_evp_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_SEISMO:
            ui_seismo_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_CAMERA:
            ui_camera_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_RF:
            ui_rf_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_GROVE:
            ui_grove_update(touch, dt_sec, full);
            break;
        case TAB5_SCREEN_TRACE:
            ui_trace_frame(touch, full);
            break;
        default:
            break;
        }
    }
    if (!prepare) ui_usb_banner_draw(full, on_main);
    if (full) tab5_fb_mark_all_dirty();
    if (!prepare) tab5_fb_present_dirty();
}

void ui_prepare_home() {
    tab5_ui_init();
    draw_frame(true);
}

extern "C" void tab5_ui_update(void) {
    draw_frame(false);
}
