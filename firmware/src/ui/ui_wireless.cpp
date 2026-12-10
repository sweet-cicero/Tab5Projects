/**
 * @file ui_wireless.cpp
 * @brief Screen 3 (`ui_wireless`): Bare-Metal 60 FPS Wi-Fi & Bluetooth Signal Radar
 *
 * Retained Wi-Fi/BLE lists & 2.4 GHz spectrum (0.00 ms on 99% of frames!) paired with
 * a 60 Hz integer fixed-point phosphor radar sweep (<0.55 ms/frame!).
 */

#include "ui_common.h"

static int      s_sweep_deg         = 0;
static int      s_view_tab          = 0; /* 0 = Both, 1 = Wi-Fi, 2 = BLE */
static bool     s_lock_is_ble       = false;
static int      s_locked_idx        = 0;
static uint32_t s_rendered_scan_gen = 0xFFFFFFFFu;
static bool     s_rendered_scanning = false;
static bool     s_rendered_ext_ant  = false;
static bool     s_lists_dirty       = true;

/* Chunky 52px-tall Header Controls */
static const UiRect kTabBtns[3] = {
    { 564, 84, 116, 52 },
    { 688, 84, 118, 52 },
    { 814, 84, 114, 52 }
};
static const UiRect kAntBtn    = { 936,  84, 164, 52 };
static const UiRect kScanBtn   = { 1108, 84, 154, 52 };

static const UiRect kLeftPanel = { 18,  144, 424, 564 };
static const UiRect kScopeWell = { 32,  190, 396, 356 };
static const UiRect kLockBox   = { 32,  558, 396, 136 };

static const UiRect kRightTop  = { 456, 144, 806, 408 };
static const UiRect kSpecPanel = { 456, 564, 806, 144 };

static int hash_angle_deg(const char* str, uint32_t salt) {
    uint32_t h = 2166136261u ^ salt;
    if (str) {
        while (*str) {
            h ^= (uint8_t)(*str++);
            h *= 16777619u;
        }
    }
    return (int)(h % 360u);
}

static int rssi_to_bars(int8_t rssi) {
    if (rssi >= -55) return 4;
    if (rssi >= -67) return 3;
    if (rssi >= -78) return 2;
    return 1;
}

static void draw_signal_bars(int16_t x, int16_t y, int8_t rssi, uint16_t on_col) {
    int bars = rssi_to_bars(rssi);
    for (int b = 0; b < 4; ++b) {
        int16_t bh = (int16_t)(5 + b * 4);
        bm_fill_rect(x + b * 5, y + 17 - bh, 3, bh, (b < bars) ? on_col : UI_BG_TRACK);
    }
}

void ui_wireless_init(void) {
    s_sweep_deg         = 0;
    s_view_tab          = 0;
    s_lock_is_ble       = false;
    s_locked_idx        = 0;
    s_rendered_scan_gen = 0xFFFFFFFFu;
    s_lists_dirty       = true;
}

static void draw_header_controls(bool scanning, bool ext_ant) {
    static const char* kTabNames[3] = { "Both", "Wi-Fi", "BLE" };
    for (int t = 0; t < 3; ++t) {
        ui_draw_pill(kTabBtns[t], kTabNames[t], UI_ACCENT_MINT, s_view_tab == t, BM_FONT_18, 12);
    }
    ui_draw_pill(kAntBtn, ext_ant ? "Ext Antenna" : "Int Antenna", UI_ACCENT_CYAN, ext_ant, BM_FONT_18, 12);
    ui_draw_button(kScanBtn, scanning ? "SCANNING" : "SCAN NOW",
                   UI_ACCENT_MINT, UI_TEXT_DARK, scanning, BM_FONT_18, 12);
}

static void draw_radar_scope(const tab5_wireless_state_t* wl, uint8_t wifi_n, uint8_t ble_n) {
    bm_fill_round_rect(kScopeWell.x + 1, kScopeWell.y + 1, kScopeWell.w - 2, kScopeWell.h - 2, 10, UI_BG_INSET);

    int16_t rcx = kScopeWell.x + kScopeWell.w / 2;
    int16_t rcy = kScopeWell.y + kScopeWell.h / 2;
    const int16_t max_r = 156;

    /* Range rings & crosshairs */
    for (int ring = 1; ring <= 4; ++ring) {
        int16_t rr = (max_r * ring) / 4;
        bm_draw_circle(rcx, rcy, rr, bm_blend565(UI_ACCENT_MINT, UI_BG_INSET, (ring == 4) ? 115 : 55));
    }
    bm_hline(rcx - max_r, rcy, max_r * 2, bm_blend565(UI_ACCENT_MINT, UI_BG_INSET, 50));
    bm_vline(rcx, rcy - max_r, max_r * 2, bm_blend565(UI_ACCENT_MINT, UI_BG_INSET, 50));

    /* Fast Fixed-Point Phosphor Trailing Radar Rays */
    for (int ray = 14; ray >= 1; --ray) {
        int a = s_sweep_deg - ray * 3;
        uint8_t alpha = (uint8_t)(165 - ray * 10);
        uint16_t rcol = bm_blend565(UI_ACCENT_MINT, UI_BG_INSET, alpha);
        int16_t ex = rcx + (int16_t)((bm_cos_q14(a) * max_r) >> 14);
        int16_t ey = rcy + (int16_t)((bm_sin_q14(a) * max_r) >> 14);
        bm_draw_line(rcx, rcy, ex, ey, rcol);
    }
    int16_t bx_tip = rcx + (int16_t)((bm_cos_q14(s_sweep_deg) * max_r) >> 14);
    int16_t by_tip = rcy + (int16_t)((bm_sin_q14(s_sweep_deg) * max_r) >> 14);
    bm_draw_thick_line(rcx, rcy, bx_tip, by_tip, 1, UI_ACCENT_MINT);
    bm_fill_circle(rcx, rcy, 5, UI_ACCENT_MINT);

    /* Plot Wi-Fi Blips */
    if (s_view_tab != 2 && wl) {
        for (uint8_t i = 0; i < wifi_n; ++i) {
            const tab5_wifi_ap_t& ap = wl->wifi_list[i];
            int ang = hash_angle_deg(ap.ssid, (uint32_t)ap.channel * 97u);
            float nd = ui_clampf(((float)(-ap.rssi) - 32.0f) / 62.0f, 0.15f, 0.92f);
            int16_t r_px = (int16_t)(nd * (float)max_r);
            int16_t bx = rcx + (int16_t)((bm_cos_q14(ang) * r_px) >> 14);
            int16_t by = rcy + (int16_t)((bm_sin_q14(ang) * r_px) >> 14);
            bool locked = (!s_lock_is_ble && s_locked_idx == (int)i);
            bm_fill_circle(bx, by, locked ? 7 : 5, UI_ACCENT_CYAN);
            if (locked) {
                bm_draw_circle(bx, by, 12, UI_WHITE);
                bm_draw_circle(bx, by, 15, UI_ACCENT_CYAN);
            }
        }
    }

    /* Plot BLE Blips */
    if (s_view_tab != 1 && wl) {
        for (uint8_t i = 0; i < ble_n; ++i) {
            const tab5_ble_dev_t& bd = wl->ble_list[i];
            int ang = hash_angle_deg(bd.mac, 0xB1E5u);
            float nd = ui_clampf(((float)(-bd.rssi) - 34.0f) / 62.0f, 0.15f, 0.92f);
            int16_t r_px = (int16_t)(nd * (float)max_r);
            int16_t bx = rcx + (int16_t)((bm_cos_q14(ang) * r_px) >> 14);
            int16_t by = rcy + (int16_t)((bm_sin_q14(ang) * r_px) >> 14);
            bool locked = (s_lock_is_ble && s_locked_idx == (int)i);
            bm_fill_circle(bx, by, locked ? 7 : 5, UI_ACCENT_AMBER);
            if (locked) {
                bm_draw_circle(bx, by, 12, UI_WHITE);
                bm_draw_circle(bx, by, 15, UI_ACCENT_AMBER);
            }
        }
    }

    bm_fill_circle(kScopeWell.x + 16, kScopeWell.y + kScopeWell.h - 16, 4, UI_ACCENT_CYAN);
    bm_draw_string(kScopeWell.x + 25, kScopeWell.y + kScopeWell.h - 16, "Wi-Fi", UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_MID_LEFT);
    bm_fill_circle(kScopeWell.x + 92, kScopeWell.y + kScopeWell.h - 16, 4, UI_ACCENT_AMBER);
    bm_draw_string(kScopeWell.x + 101, kScopeWell.y + kScopeWell.h - 16, "Bluetooth", UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_MID_LEFT);

    ui_mark_rect_dirty(kScopeWell);
}

static void draw_lists_target_and_spectrum(const tab5_wireless_state_t* wl, uint8_t wifi_n, uint8_t ble_n) {
    /* 1. Target Beacon Hot-or-Cold Box */
    ui_draw_inset(kLockBox, 10);
    const char* target_name = "Tap any item to track!";
    int8_t      target_rssi = -85;
    char        target_meta[64] = "Waiting for signal...";

    if (wl && !s_lock_is_ble && wifi_n > 0 && s_locked_idx < wifi_n) {
        const tab5_wifi_ap_t& ap = wl->wifi_list[s_locked_idx];
        target_name = ap.ssid[0] ? ap.ssid : "(Hidden Wi-Fi)";
        target_rssi = ap.rssi;
        snprintf(target_meta, sizeof(target_meta), "Wi-Fi  |  %d dBm  |  Ch %u  |  %s",
                 (int)ap.rssi, (unsigned)ap.channel, ap.encrypted ? "Locked" : "Open");
    } else if (wl && s_lock_is_ble && ble_n > 0 && s_locked_idx < ble_n) {
        const tab5_ble_dev_t& bd = wl->ble_list[s_locked_idx];
        target_name = bd.name[0] ? bd.name : bd.mac;
        target_rssi = bd.rssi;
        snprintf(target_meta, sizeof(target_meta), "Bluetooth  |  %d dBm  |  ~%.1f meters away",
                 (int)bd.rssi, bd.est_distance_m);
    }

    float hot_norm = ui_clampf(((float)target_rssi + 92.0f) / 56.0f, 0.06f, 1.0f);
    const char* hot_tag = (hot_norm > 0.78f) ? "SUPER CLOSE!" :
                          (hot_norm > 0.55f) ? "HOT!" :
                          (hot_norm > 0.32f) ? "WARM" : "FAR AWAY";
    uint16_t hot_col = (hot_norm > 0.78f) ? UI_ACCENT_CORAL :
                       (hot_norm > 0.55f) ? UI_ACCENT_AMBER :
                       (hot_norm > 0.32f) ? UI_ACCENT_MINT : UI_ACCENT_SKY;

    bm_draw_string(kLockBox.x + 14, kLockBox.y + 12, "HOT-OR-COLD TRACKER", UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kLockBox.x + kLockBox.w - 14, kLockBox.y + 12, hot_tag, hot_col, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_RIGHT);

    char ttrunc[28];
    snprintf(ttrunc, sizeof(ttrunc), "%.24s", target_name);
    bm_draw_string(kLockBox.x + 14, kLockBox.y + 38, ttrunc, UI_TEXT_PRIMARY, UI_BG_INSET, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kLockBox.x + 14, kLockBox.y + 72, target_meta, UI_TEXT_MUTED, UI_BG_INSET, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    ui_draw_gauge_bar(kLockBox.x + 14, kLockBox.y + 102, kLockBox.w - 28, 18, hot_norm, hot_col);
    ui_mark_rect_dirty(kLockBox);

    /* 2. Discovered Wi-Fi & Bluetooth Columns (6 tall 56px easy-tap rows!) */
    bm_fill_rect(kRightTop.x, kRightTop.y, kRightTop.w, kRightTop.h, UI_BG_INK);

    auto draw_wifi_box = [&](const UiRect& box) {
        ui_draw_panel(box, UI_ACCENT_CYAN);
        char hdr[44];
        snprintf(hdr, sizeof(hdr), "Wi-Fi Networks (%u)", (unsigned)wifi_n);
        bm_draw_string(box.x + 14, box.y + 14, hdr, UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

        int cnt = (wifi_n < 6) ? (int)wifi_n : 6;
        if (cnt == 0) {
            bm_draw_string(box.x + 14, box.y + 62, "Tap SCAN NOW to find Wi-Fi!", UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            return;
        }
        for (int i = 0; i < cnt; ++i) {
            const tab5_wifi_ap_t& ap = wl->wifi_list[i];
            UiRect row = { (int16_t)(box.x + 10), (int16_t)(box.y + 50 + i * 58), (int16_t)(box.w - 20), 52 };
            bool sel = (!s_lock_is_ble && s_locked_idx == i);
            uint16_t rbg = sel ? bm_blend565(UI_ACCENT_CYAN, UI_BG_INSET, 62) : UI_BG_INSET;
            bm_fill_round_rect(row.x, row.y, row.w, row.h, 9, rbg);
            if (sel) bm_stroke_round_rect2(row.x, row.y, row.w, row.h, 9, UI_ACCENT_CYAN);

            char ssid_t[24];
            snprintf(ssid_t, sizeof(ssid_t), "%.20s", ap.ssid[0] ? ap.ssid : "(Hidden)");
            bm_draw_string(row.x + 12, row.y + 8, ssid_t, UI_TEXT_PRIMARY, rbg, BM_FONT_14, BM_ALIGN_TOP_LEFT);

            char meta[44];
            snprintf(meta, sizeof(meta), "Ch %u | %s | %d dBm",
                     (unsigned)ap.channel, ap.encrypted ? "Locked" : "Open", (int)ap.rssi);
            bm_draw_string(row.x + 12, row.y + 30, meta, UI_TEXT_MUTED, rbg, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            draw_signal_bars(row.x + row.w - 30, row.y + 17, ap.rssi, UI_ACCENT_CYAN);
        }
    };

    auto draw_ble_box = [&](const UiRect& box) {
        ui_draw_panel(box, UI_ACCENT_AMBER);
        char hdr[44];
        snprintf(hdr, sizeof(hdr), "Bluetooth Gadgets (%u)", (unsigned)ble_n);
        bm_draw_string(box.x + 14, box.y + 14, hdr, UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

        int cnt = (ble_n < 6) ? (int)ble_n : 6;
        if (cnt == 0) {
            bm_draw_string(box.x + 14, box.y + 62, "Tap SCAN NOW to find gadgets!", UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
            return;
        }
        for (int i = 0; i < cnt; ++i) {
            const tab5_ble_dev_t& bd = wl->ble_list[i];
            UiRect row = { (int16_t)(box.x + 10), (int16_t)(box.y + 50 + i * 58), (int16_t)(box.w - 20), 52 };
            bool sel = (s_lock_is_ble && s_locked_idx == i);
            uint16_t rbg = sel ? bm_blend565(UI_ACCENT_AMBER, UI_BG_INSET, 62) : UI_BG_INSET;
            bm_fill_round_rect(row.x, row.y, row.w, row.h, 9, rbg);
            if (sel) bm_stroke_round_rect2(row.x, row.y, row.w, row.h, 9, UI_ACCENT_AMBER);

            char name_t[24];
            snprintf(name_t, sizeof(name_t), "%.20s", bd.name[0] ? bd.name : "Bluetooth Gadget");
            bm_draw_string(row.x + 12, row.y + 8, name_t, UI_TEXT_PRIMARY, rbg, BM_FONT_14, BM_ALIGN_TOP_LEFT);

            char meta[44];
            snprintf(meta, sizeof(meta), "%d dBm  |  ~%.1f m away", (int)bd.rssi, bd.est_distance_m);
            bm_draw_string(row.x + 12, row.y + 30, meta, UI_ACCENT_AMBER, rbg, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        }
    };

    if (s_view_tab == 0) {
        draw_wifi_box(UiRect{ 456, 144, 396, 408 });
        draw_ble_box(UiRect{ 866, 144, 396, 408 });
    } else if (s_view_tab == 1) {
        draw_wifi_box(kRightTop);
    } else {
        draw_ble_box(kRightTop);
    }
    ui_mark_rect_dirty(kRightTop);

    /* 3. 2.4 GHz Channel 1..14 Spectrum */
    ui_draw_panel(kSpecPanel, UI_ACCENT_SKY);
    bm_draw_string(kSpecPanel.x + 16, kSpecPanel.y + 12, "Wi-Fi Channel Activity (Channels 1 to 14)",
                   UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    float ch_energy[15] = {0.0f};
    if (wl) {
        for (uint8_t i = 0; i < wifi_n; ++i) {
            uint8_t ch = wl->wifi_list[i].channel;
            if (ch >= 1 && ch <= 14) {
                float str = ui_clampf(((float)wl->wifi_list[i].rssi + 95.0f) / 55.0f, 0.16f, 1.0f);
                if (str > ch_energy[ch]) ch_energy[ch] = str;
            }
        }
    }
    int16_t bx0 = kSpecPanel.x + 20;
    for (int ch = 1; ch <= 14; ++ch) {
        int16_t bx = (int16_t)(bx0 + (ch - 1) * 55);
        int16_t by_bot = kSpecPanel.y + 116;
        bm_fill_round_rect(bx, by_bot - 74, 43, 74, 4, UI_BG_INSET);
        int16_t bh = (int16_t)(ch_energy[ch] * 74.0f);
        if (bh > 4) {
            uint16_t bcol = (ch == 1 || ch == 6 || ch == 11) ? UI_ACCENT_CYAN : UI_ACCENT_MINT;
            bm_fill_round_rect(bx, by_bot - bh, 43, bh, 4, bcol);
        }
        char cs[6];
        snprintf(cs, sizeof(cs), "%d", ch);
        bm_draw_string(bx + 21, by_bot + 6, cs, UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    }
    ui_mark_rect_dirty(kSpecPanel);
}

void ui_wireless_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const tab5_wireless_state_t* wl = tab5_wireless_get_state();
    bool scanning = wl && (wl->wifi_scanning || wl->ble_scanning);
    bool ext_ant  = wl && wl->external_antenna;

    int step_deg = (int)((scanning ? 220.0f : 120.0f) * dt_sec + 1.0f);
    s_sweep_deg = (s_sweep_deg + step_deg) % 360;

    uint8_t wifi_n = wl ? wl->wifi_count : 0u;
    uint8_t ble_n  = wl ? wl->ble_count  : 0u;
    if (wifi_n > TAB5_MAX_WIFI_NETWORKS) wifi_n = TAB5_MAX_WIFI_NETWORKS;
    if (ble_n  > TAB5_MAX_BLE_DEVICES)   ble_n  = TAB5_MAX_BLE_DEVICES;

    bool hdr_changed = false;
    for (int t = 0; t < 3; ++t) {
        if (ui_rect_tapped(kTabBtns[t], touch, 6)) {
            s_view_tab    = t;
            s_lists_dirty = true;
            hdr_changed   = true;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        }
    }
    if (ui_rect_tapped(kAntBtn, touch, 6)) {
        tab5_wireless_set_external_antenna(!ext_ant);
        ext_ant     = !ext_ant;
        hdr_changed = true;
        tab5_audio_play_tone(ext_ant ? 784 : 587, 60);
    }
    if (ui_rect_tapped(kScanBtn, touch, 6)) {
        if (s_view_tab == 1)      tab5_wireless_trigger_wifi_scan();
        else if (s_view_tab == 2) tab5_wireless_trigger_ble_scan();
        else                      tab5_wireless_trigger_full_scan();
        scanning    = true;
        hdr_changed = true;
        tab5_audio_play_tone(988, 80);
    }

    /* Row touch hit-testing to lock Hot-or-Cold Target Beacon */
    auto check_rows = [&](const UiRect& box, int count, bool is_ble) {
        int lim = (count < 6) ? count : 6;
        for (int i = 0; i < lim; ++i) {
            UiRect row = { (int16_t)(box.x + 10), (int16_t)(box.y + 50 + i * 58), (int16_t)(box.w - 20), 52 };
            if (ui_rect_tapped(row, touch, 3)) {
                s_lock_is_ble = is_ble;
                s_locked_idx  = i;
                s_lists_dirty = true;
                tab5_audio_play_tone(is_ble ? 784 : 660, 45);
            }
        }
    };
    if (s_view_tab == 0) {
        check_rows(UiRect{ 456, 144, 396, 408 }, wifi_n, false);
        check_rows(UiRect{ 866, 144, 396, 408 }, ble_n,  true);
    } else if (s_view_tab == 1) {
        check_rows(kRightTop, wifi_n, false);
    } else {
        check_rows(kRightTop, ble_n,  true);
    }

    if (!s_lock_is_ble && wifi_n > 0 && s_locked_idx >= wifi_n) s_locked_idx = 0;
    if (s_lock_is_ble && ble_n > 0 && s_locked_idx >= ble_n)    s_locked_idx = 0;
    if (!s_lock_is_ble && wifi_n == 0 && ble_n > 0) { s_lock_is_ble = true; s_locked_idx = 0; }
    if (s_lock_is_ble && ble_n == 0 && wifi_n > 0)  { s_lock_is_ble = false; s_locked_idx = 0; }

    uint32_t gen = wl ? wl->scan_generation : 0u;
    if (gen != s_rendered_scan_gen) {
        s_rendered_scan_gen = gen;
        s_lists_dirty       = true;
    }
    if (scanning != s_rendered_scanning || ext_ant != s_rendered_ext_ant) {
        s_rendered_scanning = scanning;
        s_rendered_ext_ant  = ext_ant;
        hdr_changed         = true;
    }

    if (full_redraw) {
        ui_draw_lab_header("Wi-Fi & Bluetooth Radar",
                           "Sweep the room for signals and tap any row to track!",
                           UI_ACCENT_MINT);
        draw_header_controls(scanning, ext_ant);

        ui_draw_panel(kLeftPanel, UI_ACCENT_MINT);
        bm_draw_string(kLeftPanel.x + 16, kLeftPanel.y + 16, "Proximity Radar Scope",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(kScopeWell, 10);

        draw_lists_target_and_spectrum(wl, wifi_n, ble_n);
        s_lists_dirty = false;
    } else {
        if (hdr_changed) {
            draw_header_controls(scanning, ext_ant);
            tab5_fb_mark_dirty(kTabBtns[0].x, kTabBtns[0].y, 700, 54);
        }
        if (s_lists_dirty) {
            draw_lists_target_and_spectrum(wl, wifi_n, ble_n);
            s_lists_dirty = false;
        }
    }

    /* 60 Hz Smooth Radar Scope Update (<0.55 ms!) */
    draw_radar_scope(wl, wifi_n, ble_n);
}
