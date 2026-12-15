/**
 * @file ui_usb_banner.cpp
 * @brief Bare-metal child-friendly USB connection & transfer indicator (`ui_gfx.*` only, 0 M5GFX calls).
 */

#include "ui_usb_banner.h"
#include <atomic>

namespace {

/* Lock-free seqlock snapshot bridge between Core-0 USB worker and Core-1 60 FPS UI loop */
std::atomic<uint32_t> s_seq{0};
UiUsbBannerSnapshot   s_shared{};
std::atomic<void (*)(void)> s_cancel_cb{nullptr};

bool s_was_visible = false;

void draw_usb_icon(int16_t cx, int16_t cy, uint16_t col, uint16_t bg, gtx::BannerState st) {
    if (st == gtx::BannerState::CheckCard) {
        /* Simple microSD card silhouette */
        bm_draw_thick_line(cx - 9, cy - 4, cx - 2, cy - 11, 1, col);
        bm_draw_thick_line(cx - 2, cy - 11, cx + 9, cy - 11, 1, col);
        bm_draw_thick_line(cx + 9, cy - 11, cx + 9, cy + 11, 1, col);
        bm_draw_thick_line(cx - 9, cy - 4, cx - 9, cy + 11, 1, col);
        bm_draw_thick_line(cx - 9, cy + 11, cx + 9, cy + 11, 1, col);
        bm_draw_thick_line(cx - 7, cy + 4, cx + 7, cy + 4, 1, col);
        return;
    }
    if (st == gtx::BannerState::HuntActive) {
        /* Friendly pause/shield circle */
        bm_draw_circle(cx, cy, 12, col);
        bm_draw_circle(cx, cy, 11, col);
        bm_fill_rect(cx - 5, cy - 6, 3, 12, col);
        bm_fill_rect(cx + 2, cy - 6, 3, 12, col);
        return;
    }
    /* Crisp computer monitor + USB link icon */
    bm_stroke_round_rect2(cx - 14, cy - 11, 28, 18, 3, col);
    bm_fill_rect(cx - 10, cy - 7, 20, 10, bg);
    bm_draw_thick_line(cx - 4, cy + 7, cx + 4, cy + 7, 1, col);
    bm_draw_thick_line(cx, cy + 7, cx, cy + 11, 1, col);
    bm_draw_thick_line(cx - 8, cy + 11, cx + 8, cy + 11, 1, col);
    if (st == gtx::BannerState::Copying) {
        /* Up-right transfer arrow inside monitor */
        bm_draw_thick_line(cx - 4, cy, cx + 4, cy - 4, 1, col);
        bm_draw_thick_line(cx + 4, cy - 4, cx + 1, cy - 4, 1, col);
        bm_draw_thick_line(cx + 4, cy - 4, cx + 4, cy - 1, 1, col);
    } else if (st == gtx::BannerState::Complete) {
        /* Checkmark inside monitor */
        bm_draw_thick_line(cx - 5, cy - 2, cx - 1, cy + 2, 1, col);
        bm_draw_thick_line(cx - 1, cy + 2, cx + 6, cy - 5, 1, col);
    } else {
        bm_fill_circle(cx, cy - 2, 2, col);
    }
}

void format_bytes(uint64_t bytes, char* out, size_t cap) {
    if (bytes >= 1024ULL * 1024ULL) {
        const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
        snprintf(out, cap, "%.1f MB", mb);
    } else if (bytes >= 1024ULL) {
        snprintf(out, cap, "%llu KB", static_cast<unsigned long long>(bytes / 1024ULL));
    } else {
        snprintf(out, cap, "%llu B", static_cast<unsigned long long>(bytes));
    }
}

} // namespace

void ui_usb_banner_set_state(const UiUsbBannerSnapshot& snap) {
    const uint32_t seq = s_seq.load(std::memory_order_relaxed);
    s_seq.store(seq + 1u, std::memory_order_release);
    s_shared = snap;
    s_seq.store(seq + 2u, std::memory_order_release);
}

UiUsbBannerSnapshot ui_usb_banner_get_state(void) {
    UiUsbBannerSnapshot out{};
    for (int tries = 0; tries < 4; ++tries) {
        const uint32_t s0 = s_seq.load(std::memory_order_acquire);
        if (s0 & 1u) continue;
        out = s_shared;
        const uint32_t s1 = s_seq.load(std::memory_order_acquire);
        if (s0 == s1) return out;
    }
    return s_shared;
}

void ui_usb_banner_set_cancel_callback(void (*cb)(void)) {
    s_cancel_cb.store(cb, std::memory_order_release);
}

const char* ui_usb_banner_title(gtx::BannerState state) {
    switch (state) {
        case gtx::BannerState::Connected:    return "Computer connected";
        case gtx::BannerState::Copying:      return "Copying findings";
        case gtx::BannerState::Complete:     return "Copy complete";
        case gtx::BannerState::Disconnected: return "Computer disconnected";
        case gtx::BannerState::HuntActive:   return "Finish the hunt before copying";
        case gtx::BannerState::CheckCard:    return "Check the memory card";
        default:                             return nullptr;
    }
}

UiRect ui_usb_banner_rect(bool on_main_screen) {
    const bool port = ui_is_portrait();
    if (!port) {
        /* Landscape 1280x720: sits cleanly over the bottom-left footer strip, never overlapping
         * the 78px top bar, nav tabs, live plots, or the right-hand Capture panel. */
        const int16_t h = 72;
        const int16_t w = (g_fb_w >= 840) ? 786 : (int16_t)(g_fb_w - 40);
        const int16_t x = (g_fb_w >= 840) ? 28 : 20;
        int16_t y = (int16_t)(g_fb_h - h - 22);
        if (y < UI_TOPBAR_H + 8) y = UI_TOPBAR_H + 8;
        return {x, y, w, h};
    }
    /* Portrait 720x1280: on Home sits cleanly between plots and capture card; on tools sits
     * safely above the 86px portrait bottom dock. Always well below UI_TOPBAR_H (78px). */
    const int16_t h = 76;
    const int16_t x = 20;
    const int16_t w = (g_fb_w > 40) ? (int16_t)(g_fb_w - 40) : g_fb_w;
    int16_t y = on_main_screen ? 634 : (int16_t)(g_fb_h - UI_PORTRAIT_DOCK_H - h - 12);
    if (y < UI_TOPBAR_H + 8) y = UI_TOPBAR_H + 8;
    return {x, y, w, h};
}

UiRect ui_usb_banner_cancel_rect(const UiRect& banner_rect) {
    /* Kid-friendly Cancel button: >= 48 px tall (52 px landscape, 56 px portrait) */
    const int16_t btn_h = (banner_rect.h >= 76) ? 56 : 52;
    const int16_t btn_w = 132;
    const int16_t btn_x = (int16_t)(banner_rect.x + banner_rect.w - btn_w - 12);
    const int16_t btn_y = (int16_t)(banner_rect.y + (banner_rect.h - btn_h) / 2);
    return {btn_x, btn_y, btn_w, btn_h};
}

bool ui_usb_banner_touch(const tab5_touch_state_t* touch, bool on_main_screen) {
    const UiUsbBannerSnapshot snap = ui_usb_banner_get_state();
    if (snap.state == gtx::BannerState::Hidden || !snap.can_cancel || !touch) {
        return false;
    }
    const UiRect r = ui_usb_banner_rect(on_main_screen);
    const UiRect cancel = ui_usb_banner_cancel_rect(r);
    if (ui_rect_tapped(cancel, touch, 4)) {
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
        void (*cb)(void) = s_cancel_cb.load(std::memory_order_acquire);
        if (cb) cb();
        return true;
    }
    return false;
}

void ui_usb_banner_draw(bool full_redraw, bool on_main_screen) {
    (void)full_redraw;
    const UiUsbBannerSnapshot snap = ui_usb_banner_get_state();
    const bool visible = (snap.state != gtx::BannerState::Hidden);

    if (!visible) {
        if (s_was_visible) {
            s_was_visible = false;
            /* Repaint whatever screen content sat beneath the banner */
            ui_request_full_redraw();
        }
        return;
    }
    s_was_visible = true;

    const UiRect r = ui_usb_banner_rect(on_main_screen);
    uint16_t accent = g_pal.primary;
    switch (snap.state) {
        case gtx::BannerState::Connected:    accent = g_pal.primary;    break;
        case gtx::BannerState::Copying:      accent = g_pal.secondary;  break;
        case gtx::BannerState::Complete:     accent = g_pal.secondary;  break;
        case gtx::BannerState::Disconnected: accent = g_pal.text_muted; break;
        case gtx::BannerState::HuntActive:   accent = g_pal.amber;      break;
        case gtx::BannerState::CheckCard:    accent = g_pal.alert;      break;
        default: break;
    }

    const uint16_t bg = g_pal.bg_elevated;
    bm_draw_card(r.x, r.y, r.w, r.h, 8, bg, accent, accent);
    bm_stroke_round_rect2(r.x, r.y, r.w, r.h, 8, accent);

    draw_usb_icon((int16_t)(r.x + 30), (int16_t)(r.y + r.h / 2), accent, bg, snap.state);

    const int16_t tx = (int16_t)(r.x + 58);
    const UiRect cancel = ui_usb_banner_cancel_rect(r);
    const int16_t right_edge = snap.can_cancel ? (int16_t)(cancel.x - 14) : (int16_t)(r.x + r.w - 16);
    const int16_t tw = (right_edge > tx) ? (int16_t)(right_edge - tx) : 40;

    const char* title = ui_usb_banner_title(snap.state);
    if (!title) title = "";

    if (snap.state == gtx::BannerState::Copying) {
        bm_draw_string(tx, (int16_t)(r.y + 11), title, g_pal.text_primary, bg, BM_FONT_24, BM_ALIGN_TOP_LEFT);

        float frac = 0.0f;
        int pct = 0;
        if (snap.file_size > 0u) {
            frac = static_cast<float>(snap.file_offset) / static_cast<float>(snap.file_size);
            if (frac > 1.0f) frac = 1.0f;
            pct = static_cast<int>(frac * 100.0f + 0.5f);
        } else {
            frac = 1.0f;
            pct = 100;
        }
        char bytes_buf[24];
        format_bytes(snap.session_bytes_copied, bytes_buf, sizeof(bytes_buf));
        char detail[64];
        if (snap.files_completed > 0u) {
            snprintf(detail, sizeof(detail), "%d%%  |  %s  |  %u %s",
                     pct, bytes_buf, unsigned(snap.files_completed),
                     snap.files_completed == 1u ? "file" : "files");
        } else {
            snprintf(detail, sizeof(detail), "%d%%  |  %s", pct, bytes_buf);
        }
        bm_draw_string(right_edge, (int16_t)(r.y + 18), detail, g_pal.text_muted, bg, BM_FONT_14, BM_ALIGN_TOP_RIGHT);

        ui_draw_gauge_bar(tx, (int16_t)(r.y + r.h - 24), tw, 12, frac, accent, g_pal.bg_track);
        ui_draw_button(cancel, "Cancel", g_pal.alert, g_pal.text_dark, BM_FONT_18, 6);
    } else {
        const BmFontId title_font = (snap.state == gtx::BannerState::HuntActive) ? BM_FONT_18 : BM_FONT_24;
        bm_draw_string(tx, (int16_t)(r.y + 14), title, g_pal.text_primary, bg, title_font, BM_ALIGN_TOP_LEFT);

        char sub[64] = "";
        switch (snap.state) {
            case gtx::BannerState::Connected:
                snprintf(sub, sizeof(sub), "Ready to copy");
                break;
            case gtx::BannerState::Complete:
                if (snap.files_completed > 0u) {
                    char bytes_buf[24];
                    format_bytes(snap.session_bytes_copied, bytes_buf, sizeof(bytes_buf));
                    snprintf(sub, sizeof(sub), "%u %s copied (%s)",
                             unsigned(snap.files_completed),
                             snap.files_completed == 1u ? "file" : "files",
                             bytes_buf);
                } else {
                    snprintf(sub, sizeof(sub), "Your findings are ready");
                }
                break;
            case gtx::BannerState::Disconnected:
                snprintf(sub, sizeof(sub), "Safe to unplug the cable");
                break;
            case gtx::BannerState::HuntActive:
                snprintf(sub, sizeof(sub), "Stop capture first to copy findings");
                break;
            case gtx::BannerState::CheckCard:
                snprintf(sub, sizeof(sub), "Put the microSD card in to copy");
                break;
            default:
                break;
        }
        if (sub[0]) {
            bm_draw_string(tx, (int16_t)(r.y + r.h - 24), sub, g_pal.text_muted, bg, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }
    }

    ui_mark_rect_dirty(r);
}
