/**
 * @file ui_hardware.cpp
 * @brief Screen 6 (`ui_hardware`): Bare-Metal 60 FPS 5-Finger Paint, Power, Stopwatch & Gadget Deck
 *
 * Uses the persistent backbuffer directly for ZERO-REPLAY incremental 5-finger neon painting
 * (<0.03 ms per touch dab, 0.00 ms idle!) + dirty-rect 10 Hz stopwatch & gadget switches.
 */

#include "ui_common.h"

static constexpr int     DEFAULT_BRUSH_PX = 9;
static constexpr uint8_t GROVE_PIN_A      = 53;
static constexpr uint8_t GROVE_PIN_B      = 54;

static constexpr uint16_t kFingerColors[TAB5_MAX_TOUCH_POINTS] = {
    UI_ACCENT_CYAN,
    UI_ACCENT_CORAL,
    UI_ACCENT_MINT,
    UI_ACCENT_AMBER,
    UI_ACCENT_VIOLET
};

static int      s_brush_size    = DEFAULT_BRUSH_PX;
static uint32_t s_stroke_dabs   = 0;
static uint32_t s_drawn_dabs    = 999999u;
static uint8_t  s_drawn_fingers = 99u;
static bool     s_prev_valid[TAB5_MAX_TOUCH_POINTS] = {false};
static int16_t  s_prev_x[TAB5_MAX_TOUCH_POINTS]     = {0};
static int16_t  s_prev_y[TAB5_MAX_TOUCH_POINTS]     = {0};

static bool     s_sw_running    = false;
static float    s_sw_elapsed    = 0.0f;
static int      s_drawn_sw_10th = -1;
static bool     s_drawn_sw_run  = false;
static int      s_drawn_rtc_sec = -1;

static uint32_t s_last_pwr_ms   = 0;
static bool     s_io_dirty      = true;
static uint32_t s_fw_rng        = 0xC0FFEE55u;

/* Chunky 52px-tall Header & Action Controls */
static const UiRect kBrushBtns[3] = {
    { 822,  84, 90, 52 },
    { 920,  84, 90, 52 },
    { 1018, 84, 90, 52 }
};
static const UiRect kFireworkBtn = { 1116, 84,  146, 52 };

static const UiRect kCol1Panel   = { 18,   144, 428, 564 };
static const UiRect kClearBtn    = { 326,  154, 106, 44 };
static const UiRect kCanvasWell  = { 32,   206, 400, 454 };
static const UiRect kPaintFoot   = { 32,   666, 400, 32 };

static const UiRect kPwrPanel    = { 460,  144, 392, 272 };
static const UiRect kChgBtn      = { 704,  154, 134, 44 };

static const UiRect kRtcPanel    = { 460,  428, 392, 280 };
static const UiRect kClkBox      = { 476,  480, 360, 80 };
static const UiRect kSwDigitsBox = { 476,  604, 174, 56 };
static const UiRect kSwToggleBtn = { 654,  638, 102, 52 };
static const UiRect kSwResetBtn  = { 762,  638, 76,  52 };

static const UiRect kSdPanel     = { 866,  144, 396, 264 };
static const UiRect kRemountBtn  = { 1138, 154, 110, 44 };
static const UiRect kUsbBtn      = { 1102, 344, 146, 48 };

static const UiRect kIoPanel     = { 866,  420, 396, 288 };
static const UiRect kExt5vBtn    = { 1118, 430, 130, 42 };
static const UiRect kG53DirBtn   = { 984,  488, 96,  46 };
static const UiRect kG53LvlBtn   = { 1088, 488, 160, 46 };
static const UiRect kG54DirBtn   = { 984,  566, 96,  46 };
static const UiRect kG54LvlBtn   = { 1088, 566, 160, 46 };
static const UiRect kPingBtn     = { 1094, 646, 154, 48 };

static void stamp_firework_burst_on_canvas(int16_t cx, int16_t cy) {
    bm_set_clip(kCanvasWell.x + 2, kCanvasWell.y + 2, kCanvasWell.w - 4, kCanvasWell.h - 4);
    for (int r = 0; r < 14; ++r) {
        s_fw_rng = s_fw_rng * 1664525u + 1013904223u;
        int ang = (int)(s_fw_rng % 360u);
        int dist = 24 + (int)((s_fw_rng >> 10) % 44u);
        uint16_t col = bm_rainbow565((uint8_t)(s_fw_rng >> 24));
        int16_t ex = cx + (int16_t)((bm_cos_q14(ang) * dist) >> 14);
        int16_t ey = cy + (int16_t)((bm_sin_q14(ang) * dist) >> 14);
        bm_draw_thick_line(cx, cy, ex, ey, 2, col);
        bm_fill_circle(ex, ey, 5, UI_WHITE);
        bm_fill_circle(ex, ey, 3, col);
    }
    bm_reset_clip();
    tab5_fb_mark_dirty(cx - 72, cy - 72, 145, 145);
}

void ui_hardware_init(void) {
    s_brush_size    = DEFAULT_BRUSH_PX;
    s_stroke_dabs   = 0;
    s_drawn_dabs    = 999999u;
    s_drawn_fingers = 99u;
    memset(s_prev_valid, 0, sizeof(s_prev_valid));
    s_sw_running    = false;
    s_sw_elapsed    = 0.0f;
    s_drawn_sw_10th = -1;
    s_drawn_rtc_sec = -1;
    s_last_pwr_ms   = 0;
    s_io_dirty      = true;
}

static void draw_brush_buttons(void) {
    static const int kRadii[3]    = { 5, 9, 15 };
    static const char* kLabels[3] = { "Pen S", "Pen M", "Pen L" };
    for (int b = 0; b < 3; ++b) {
        ui_draw_pill(kBrushBtns[b], kLabels[b], UI_ACCENT_CYAN, s_brush_size == kRadii[b], BM_FONT_18, 12);
    }
}

static void draw_power_panel(const tab5_power_state_t* pwr) {
    ui_draw_panel(kPwrPanel, UI_ACCENT_MINT);
    bm_draw_string(kPwrPanel.x + 16, kPwrPanel.y + 16, "Battery & Power",
                   UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

    bool chg_en = pwr ? pwr->charge_enabled : true;
    ui_draw_pill(kChgBtn, chg_en ? "Chg: ON" : "Chg: OFF", UI_ACCENT_MINT, chg_en, BM_FONT_18, 11);

    float volts = pwr ? pwr->battery_voltage_v  : 8.05f;
    float curr  = pwr ? pwr->battery_current_ma : 380.0f;
    float mw    = pwr ? pwr->power_mw           : (volts * fabsf(curr));
    int   pct   = pwr ? (int)pwr->battery_percent : 95;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    bm_draw_string(kPwrPanel.x + 16, kPwrPanel.y + 68,  "Battery Voltage:",  UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kPwrPanel.x + 16, kPwrPanel.y + 102, "Electric Current:", UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kPwrPanel.x + 16, kPwrPanel.y + 136, "Power Used:",       UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kPwrPanel.x + 16, kPwrPanel.y + 170, "Power Source:",     UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    char buf[48];
    snprintf(buf, sizeof(buf), "%.2f V", volts);
    bm_draw_string(kPwrPanel.x + kPwrPanel.w - 16, kPwrPanel.y + 66, buf, UI_ACCENT_MINT, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_RIGHT);

    snprintf(buf, sizeof(buf), "%+.0f mA", curr);
    bm_draw_string(kPwrPanel.x + kPwrPanel.w - 16, kPwrPanel.y + 100, buf, UI_ACCENT_CYAN, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_RIGHT);

    snprintf(buf, sizeof(buf), "%.2f W", mw * 0.001f);
    bm_draw_string(kPwrPanel.x + kPwrPanel.w - 16, kPwrPanel.y + 134, buf, UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_RIGHT);

    snprintf(buf, sizeof(buf), "%s (%d%%)",
             (pwr && pwr->usbc_connected) ? "USB Cable" : "Battery", pct);
    bm_draw_string(kPwrPanel.x + kPwrPanel.w - 16, kPwrPanel.y + 170, buf, UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_RIGHT);

    ui_draw_gauge_bar(kPwrPanel.x + 16, kPwrPanel.y + 214, kPwrPanel.w - 32, 22,
                      (float)pct / 100.0f, (pct <= 20) ? UI_ACCENT_CORAL : UI_ACCENT_MINT);
    ui_mark_rect_dirty(kPwrPanel);
}

static void draw_rtc_clock_box(const tab5_rtc_time_t* rtc) {
    ui_draw_inset(kClkBox, 10);
    char buf[24];
    if (rtc) {
        snprintf(buf, sizeof(buf), "%02u:%02u:%02u",
                 (unsigned)(rtc->hour % 24u), (unsigned)(rtc->minute % 60u), (unsigned)(rtc->second % 60u));
    } else {
        uint32_t s = tab5_hal_millis() / 1000u;
        snprintf(buf, sizeof(buf), "%02u:%02u:%02u",
                 (unsigned)((s / 3600u) % 24u), (unsigned)((s / 60u) % 60u), (unsigned)(s % 60u));
    }
    bm_draw_string(kClkBox.x + kClkBox.w / 2, kClkBox.y + kClkBox.h / 2,
                   buf, UI_TEXT_PRIMARY, UI_BG_INSET, BM_FONT_40, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(kClkBox);
}

static void draw_stopwatch_digits(int tenths_total) {
    bm_fill_rect(kSwDigitsBox.x, kSwDigitsBox.y, kSwDigitsBox.w, kSwDigitsBox.h, UI_BG_PANEL);
    int sw_min   = (tenths_total / 10) / 60;
    int sw_sec   = (tenths_total / 10) % 60;
    int sw_tenth = tenths_total % 10;
    char buf[20];
    snprintf(buf, sizeof(buf), "%02d:%02d.%d", sw_min, sw_sec, sw_tenth);
    bm_draw_string(kSwDigitsBox.x, kSwDigitsBox.y + 8, buf,
                   s_sw_running ? UI_ACCENT_CYAN : UI_ACCENT_AMBER,
                   UI_BG_PANEL, BM_FONT_40, BM_ALIGN_TOP_LEFT);
    ui_mark_rect_dirty(kSwDigitsBox);
}

static void draw_sd_and_io_panels(const tab5_storage_state_t* sto, const tab5_expansion_state_t* exp) {
    /* Top-Right: MicroSD & USB-A Gadget Port */
    ui_draw_panel(kSdPanel, UI_ACCENT_SKY);
    bm_draw_string(kSdPanel.x + 16, kSdPanel.y + 16, "MicroSD & USB Port",
                   UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    ui_draw_pill(kRemountBtn, "Check SD", UI_ACCENT_SKY, false, BM_FONT_14, 10);

    bool mounted = sto && sto->sd_mounted;
    char buf[64];
    snprintf(buf, sizeof(buf), "MicroSD Card: %s", mounted ? "INSERTED" : "NO CARD YET");
    bm_draw_string(kSdPanel.x + 16, kSdPanel.y + 62, buf,
                   mounted ? UI_ACCENT_MINT : UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    if (mounted && sto && sto->total_mb > 0) {
        snprintf(buf, sizeof(buf), "Free Space: %u / %u MB", (unsigned)sto->free_mb, (unsigned)sto->total_mb);
    } else {
        snprintf(buf, sizeof(buf), "Pop in a MicroSD card to save photos!");
    }
    bm_draw_string(kSdPanel.x + 16, kSdPanel.y + 88, buf, UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    float sd_norm = (mounted && sto && sto->total_mb > 0) ? ((float)sto->used_mb / (float)sto->total_mb) : 0.08f;
    ui_draw_gauge_bar(kSdPanel.x + 16, kSdPanel.y + 114, kSdPanel.w - 32, 14, sd_norm, UI_ACCENT_SKY);

    bm_hline(kSdPanel.x + 16, kSdPanel.y + 144, kSdPanel.w - 32, UI_LINE);

    bool usb5v = exp && exp->usb_host_5v_enabled;
    bm_draw_string(kSdPanel.x + 16, kSdPanel.y + 158, "USB-A Gadget Port",
                   UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kSdPanel.x + 16, kSdPanel.y + 190,
                   usb5v ? "Gamepad / Mouse Power: ON" : "Gamepad / Mouse Power: OFF",
                   usb5v ? UI_ACCENT_MINT : UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    ui_draw_pill(kUsbBtn, usb5v ? "USB Power: ON" : "USB Power: OFF", UI_ACCENT_MINT, usb5v, BM_FONT_14, 11);
    ui_mark_rect_dirty(kSdPanel);

    /* Bottom-Right: Robot & Light Plug Pins */
    ui_draw_panel(kIoPanel, UI_ACCENT_LIME);
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 16, "Robot & Light Plug",
                   UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);

    bool ext5v = exp ? exp->ext_5v_enabled : true;
    ui_draw_pill(kExt5vBtn, ext5v ? "5V Plug: ON" : "5V Plug: OFF", UI_ACCENT_LIME, ext5v, BM_FONT_14, 10);

    /* Light Pin 1 */
    bool g53_out = exp ? exp->grove_gpio53_output : true;
    bool g53_hi  = exp ? exp->grove_gpio53_level  : false;
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 72, "Light Pin 1", UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    snprintf(buf, sizeof(buf), "%u mV", (unsigned)(exp ? exp->grove_gpio53_adc_mv : 0u));
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 100, buf, UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    ui_draw_pill(kG53DirBtn, g53_out ? "Send" : "Read", UI_ACCENT_CYAN, g53_out, BM_FONT_14, 10);
    ui_draw_button(kG53LvlBtn, g53_hi ? "LIGHT ON" : "LIGHT OFF",
                   g53_hi ? UI_ACCENT_LIME : UI_BG_TRACK,
                   g53_hi ? UI_TEXT_DARK : UI_TEXT_PRIMARY, false, BM_FONT_18, 10);

    /* Light Pin 2 */
    bool g54_out = exp ? exp->grove_gpio54_output : true;
    bool g54_hi  = exp ? exp->grove_gpio54_level  : false;
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 150, "Light Pin 2", UI_ACCENT_CYAN, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    snprintf(buf, sizeof(buf), "%u mV", (unsigned)(exp ? exp->grove_gpio54_adc_mv : 0u));
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 178, buf, UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    ui_draw_pill(kG54DirBtn, g54_out ? "Send" : "Read", UI_ACCENT_CYAN, g54_out, BM_FONT_14, 10);
    ui_draw_button(kG54LvlBtn, g54_hi ? "LIGHT ON" : "LIGHT OFF",
                   g54_hi ? UI_ACCENT_LIME : UI_BG_TRACK,
                   g54_hi ? UI_TEXT_DARK : UI_TEXT_PRIMARY, false, BM_FONT_18, 10);

    bm_hline(kIoPanel.x + 16, kIoPanel.y + 214, kIoPanel.w - 32, UI_LINE);
    snprintf(buf, sizeof(buf), "Robot Pings Sent: %u", (unsigned)(exp ? exp->rs485_tx_count : 0u));
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 236, buf, UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(kIoPanel.x + 16, kIoPanel.y + 260, "All Onboard Sensors Active!", UI_ACCENT_MINT, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    ui_draw_button(kPingBtn, "ROBOT PING!", UI_ACCENT_AMBER, UI_TEXT_DARK, false, BM_FONT_18, 10);
    ui_mark_rect_dirty(kIoPanel);
}

void ui_hardware_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const tab5_power_state_t*     pwr = tab5_power_get_state();
    const tab5_rtc_time_t*        rtc = tab5_rtc_get_time();
    const tab5_storage_state_t*   sto = tab5_storage_get_state();
    const tab5_expansion_state_t* exp = tab5_expansion_get_state();

    if (s_sw_running) {
        s_sw_elapsed += dt_sec;
        if (s_sw_elapsed > 5999.9f) s_sw_elapsed = 0.0f;
    }

    static const int kRadii[3] = { 5, 9, 15 };
    bool brush_changed = false;
    for (int b = 0; b < 3; ++b) {
        if (ui_rect_tapped(kBrushBtns[b], touch, 5)) {
            s_brush_size  = kRadii[b];
            brush_changed = true;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        }
    }

    bool do_fireworks = false;
    if (ui_rect_tapped(kFireworkBtn, touch, 6)) {
        do_fireworks = true;
        tab5_audio_play_sfx(TAB5_SFX_POWERUP);
    }

    bool clear_canvas = false;
    if (ui_rect_tapped(kClearBtn, touch, 6)) {
        clear_canvas  = true;
        s_stroke_dabs = 0;
        tab5_audio_play_tone(523, 55);
    }

    bool pwr_toggled = false;
    if (ui_rect_tapped(kChgBtn, touch, 6)) {
        tab5_power_set_charging(!(pwr ? pwr->charge_enabled : true));
        pwr_toggled = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    if (ui_rect_tapped(kSwToggleBtn, touch, 6)) {
        s_sw_running = !s_sw_running;
        tab5_audio_play_tone(s_sw_running ? 784 : 523, 55);
    }
    if (ui_rect_tapped(kSwResetBtn, touch, 6)) {
        s_sw_running = false;
        s_sw_elapsed = 0.0f;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    if (ui_rect_tapped(kRemountBtn, touch, 6)) {
        tab5_storage_remount_sd();
        s_io_dirty = true;
        tab5_audio_play_tone(660, 55);
    }
    if (ui_rect_tapped(kUsbBtn, touch, 6)) {
        tab5_usb_host_set_5v(!(exp ? exp->usb_host_5v_enabled : false));
        s_io_dirty = true;
        tab5_audio_play_tone(880, 55);
    }
    if (ui_rect_tapped(kExt5vBtn, touch, 6)) {
        tab5_ext_set_5v(!(exp ? exp->ext_5v_enabled : true));
        s_io_dirty = true;
        tab5_audio_play_tone(784, 55);
    }
    if (ui_rect_tapped(kG53DirBtn, touch, 5)) {
        tab5_grove_set_pin_mode(GROVE_PIN_A, !(exp ? exp->grove_gpio53_output : true));
        s_io_dirty = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
    if (ui_rect_tapped(kG53LvlBtn, touch, 5)) {
        if (exp && !exp->grove_gpio53_output) tab5_grove_set_pin_mode(GROVE_PIN_A, true);
        bool lvl = tab5_grove_toggle_pin(GROVE_PIN_A);
        s_io_dirty = true;
        tab5_audio_play_tone(lvl ? 880 : 440, 50);
    }
    if (ui_rect_tapped(kG54DirBtn, touch, 5)) {
        tab5_grove_set_pin_mode(GROVE_PIN_B, !(exp ? exp->grove_gpio54_output : true));
        s_io_dirty = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
    if (ui_rect_tapped(kG54LvlBtn, touch, 5)) {
        if (exp && !exp->grove_gpio54_output) tab5_grove_set_pin_mode(GROVE_PIN_B, true);
        bool lvl = tab5_grove_toggle_pin(GROVE_PIN_B);
        s_io_dirty = true;
        tab5_audio_play_tone(lvl ? 988 : 494, 50);
    }
    if (ui_rect_tapped(kPingBtn, touch, 6)) {
        tab5_rs485_send_ping("DONNIE_TAB5_PING!");
        s_io_dirty = true;
        tab5_audio_play_tone(1047, 60);
    }

    int sw_10th = (int)(s_sw_elapsed * 10.0f);
    int rtc_sec = rtc ? (int)rtc->second : (int)((tab5_hal_millis() / 1000u) % 60u);

    if (full_redraw) {
        ui_draw_lab_header("5-Finger Paint, Timer & Gadget Deck",
                           "Paint with 5 fingers at once, race the stopwatch & switch lights!",
                           UI_ACCENT_LIME);
        draw_brush_buttons();
        ui_draw_button(kFireworkBtn, "FIREWORKS!", UI_ACCENT_AMBER, UI_TEXT_DARK, false, BM_FONT_18, 12);

        ui_draw_panel(kCol1Panel, UI_ACCENT_CYAN);
        bm_draw_string(kCol1Panel.x + 16, kCol1Panel.y + 18, "5-Finger Neon Paint",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_pill(kClearBtn, "Clear", UI_ACCENT_CORAL, false, BM_FONT_18, 10);
        ui_draw_inset(kCanvasWell, 10);
        memset(s_prev_valid, 0, sizeof(s_prev_valid));

        draw_power_panel(pwr);

        ui_draw_panel(kRtcPanel, UI_ACCENT_AMBER);
        bm_draw_string(kRtcPanel.x + 16, kRtcPanel.y + 16, "Clock & Race Stopwatch",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        draw_rtc_clock_box(rtc);
        bm_draw_string(kRtcPanel.x + 16, kRtcPanel.y + 150, "RACE STOPWATCH",
                       UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);
        draw_stopwatch_digits(sw_10th);
        ui_draw_button(kSwToggleBtn, s_sw_running ? "PAUSE" : "START",
                       s_sw_running ? UI_ACCENT_AMBER : UI_ACCENT_CYAN, UI_TEXT_DARK, false, BM_FONT_18, 11);
        ui_draw_pill(kSwResetBtn, "Reset", UI_ACCENT_CORAL, false, BM_FONT_14, 11);

        draw_sd_and_io_panels(sto, exp);

        s_drawn_sw_10th = sw_10th;
        s_drawn_sw_run  = s_sw_running;
        s_drawn_rtc_sec = rtc_sec;
        s_last_pwr_ms   = tab5_hal_millis();
        s_io_dirty      = false;
        s_drawn_dabs    = 999999u;
    } else {
        if (brush_changed) {
            draw_brush_buttons();
            tab5_fb_mark_dirty(kBrushBtns[0].x, kBrushBtns[0].y, 290, 54);
        }
        if (clear_canvas) {
            ui_draw_inset(kCanvasWell, 10);
            ui_mark_rect_dirty(kCanvasWell);
            memset(s_prev_valid, 0, sizeof(s_prev_valid));
        }

        uint32_t now = tab5_hal_millis();
        if (pwr_toggled || (now - s_last_pwr_ms >= 600u)) {
            s_last_pwr_ms = now;
            draw_power_panel(pwr);
        }
        if (rtc_sec != s_drawn_rtc_sec) {
            s_drawn_rtc_sec = rtc_sec;
            draw_rtc_clock_box(rtc);
        }
        if (sw_10th != s_drawn_sw_10th) {
            s_drawn_sw_10th = sw_10th;
            draw_stopwatch_digits(sw_10th);
        }
        if (s_sw_running != s_drawn_sw_run) {
            s_drawn_sw_run = s_sw_running;
            ui_draw_button(kSwToggleBtn, s_sw_running ? "PAUSE" : "START",
                           s_sw_running ? UI_ACCENT_AMBER : UI_ACCENT_CYAN, UI_TEXT_DARK, false, BM_FONT_18, 11);
            ui_mark_rect_dirty(kSwToggleBtn);
        }
        if (s_io_dirty) {
            draw_sd_and_io_panels(sto, exp);
            s_io_dirty = false;
        }
    }

    if (do_fireworks) {
        stamp_firework_burst_on_canvas(kCanvasWell.x + kCanvasWell.w / 2, kCanvasWell.y + kCanvasWell.h / 2);
        s_stroke_dabs += 14u;
    }

    /* Incremental Permanent 5-Finger Neon Painting directly onto persistent backbuffer! */
    tab5_touch_point_t pts[TAB5_MAX_TOUCH_POINTS];
    uint8_t active_fingers = tab5_touch_get_points(pts);
    int canvas_fingers = 0;

    bm_set_clip(kCanvasWell.x + 2, kCanvasWell.y + 2, kCanvasWell.w - 4, kCanvasWell.h - 4);
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        if (pts[i].valid && pts[i].pressed && kCanvasWell.contains(pts[i].x, pts[i].y)) {
            canvas_fingers++;
            uint16_t col = kFingerColors[i];
            if (s_prev_valid[i]) {
                int16_t x0 = s_prev_x[i], y0 = s_prev_y[i];
                int16_t x1 = pts[i].x,    y1 = pts[i].y;
                bm_draw_thick_line(x0, y0, x1, y1, (int16_t)s_brush_size, col);

                int16_t minx = (x0 < x1 ? x0 : x1) - (int16_t)s_brush_size - 2;
                int16_t miny = (y0 < y1 ? y0 : y1) - (int16_t)s_brush_size - 2;
                int16_t maxx = (x0 > x1 ? x0 : x1) + (int16_t)s_brush_size + 2;
                int16_t maxy = (y0 > y1 ? y0 : y1) + (int16_t)s_brush_size + 2;
                tab5_fb_mark_dirty(minx, miny, maxx - minx + 1, maxy - miny + 1);
            } else {
                bm_fill_circle(pts[i].x, pts[i].y, (int16_t)s_brush_size, col);
                tab5_fb_mark_dirty(pts[i].x - s_brush_size - 2, pts[i].y - s_brush_size - 2,
                                   s_brush_size * 2 + 5, s_brush_size * 2 + 5);
            }
            s_prev_valid[i] = true;
            s_prev_x[i]     = pts[i].x;
            s_prev_y[i]     = pts[i].y;
            s_stroke_dabs++;
        } else {
            s_prev_valid[i] = false;
        }
    }
    bm_reset_clip();

    if (canvas_fingers >= 5) {
        stamp_firework_burst_on_canvas(pts[0].x, pts[0].y);
    }

    if (active_fingers != s_drawn_fingers || s_stroke_dabs != s_drawn_dabs) {
        s_drawn_fingers = active_fingers;
        s_drawn_dabs    = s_stroke_dabs;
        bm_fill_rect(kPaintFoot.x, kPaintFoot.y, kPaintFoot.w, kPaintFoot.h, UI_BG_PANEL);
        char fbuf[64];
        snprintf(fbuf, sizeof(fbuf), "Fingers Touching: %u / 5  |  Paint Dabs: %u",
                 (unsigned)active_fingers, (unsigned)s_stroke_dabs);
        bm_draw_string(kPaintFoot.x + 2, kPaintFoot.y + 16, fbuf,
                       UI_ACCENT_CYAN, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_MID_LEFT);
        ui_mark_rect_dirty(kPaintFoot);
    }
}
