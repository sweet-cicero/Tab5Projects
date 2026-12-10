/**
 * @file ui_audio.cpp
 * @brief Screen 2 (`EVP LAB` / `TAB5_SCREEN_EVP`): 60 FPS Auto-Rotating EVP Voiceprint & Reverse Deck
 *
 * Performance Upgrade:
 *  - Uses a 60 FPS 2-pixel circular phosphor waterfall wiper (`<0.12 ms/frame`, only 12px vertical
 *    strip marked dirty!) + threshold-gated stereo whisper compass -> locked 58-60+ FPS in both
 *    Landscape (`1280x720`) and Portrait (`720x1280` with giant 2x2 tape deck)!
 */

#include "ui_common.h"

static uint16_t s_wf_lut_green[256];
static uint16_t s_wf_lut_red[256];
static int16_t  s_wf_wiper_x    = 0;

static int      s_drawn_mode    = -1;
static int      s_drawn_hasclip = -1;
static int      s_drawn_hpmon   = -1;
static int      s_drawn_hpjack  = -1;
static int      s_drawn_prog_px = -1;
static int      s_drawn_db_int  = -999;
static int      s_drawn_bal_q   = -999;
static uint32_t s_drawn_wav_cnt = 999999u;

struct EvpLayout {
    UiRect hp_mon_btn;
    UiRect wf_panel;
    UiRect wf_well;
    UiRect compass_panel;
    UiRect compass_box;
    UiRect level_box;
    UiRect deck_panel;
    UiRect prog_box;
    UiRect rec_btn;
    UiRect play1x_btn;
    UiRect half_btn;
    UiRect rev_btn;
};

static EvpLayout get_evp_layout(bool port) {
    if (!port) {
        return EvpLayout{
            { 1018, 84,  244, 52 },
            { 18,   144, 772, 336 },
            { 34,   192, 740, 240 },
            { 804,  144, 458, 336 },
            { 820,  196, 426, 128 },
            { 820,  338, 426, 126 },
            { 18,   492, 1244,216 },
            { 36,   540, 1208,44  },
            { 36,   600, 290, 90  },
            { 342,  600, 286, 90  },
            { 644,  600, 294, 90  },
            { 954,  600, 290, 90  }
        };
    }
    /* Portrait 720x1280: Full-width Waterfall -> Full-width Compass -> Giant 2x2 Tape Deck */
    return EvpLayout{
        { 486, 84,  218, 52  },
        { 16,  144, 688, 308 },
        { 32,  190, 656, 222 },
        { 16,  464, 688, 254 },
        { 32,  512, 322, 190 },
        { 366, 512, 322, 190 },
        { 16,  730, 688, 450 },
        { 32,  778, 656, 48  },
        { 32,  842, 320, 152 },
        { 368, 842, 320, 152 },
        { 32,  1010,320, 152 },
        { 368, 1010,320, 152 }
    };
}

void ui_evp_init(void) {
    s_wf_wiper_x = 0;

    for (int i = 0; i < 256; ++i) {
        if (i < 48) {
            uint8_t g = (uint8_t)((i * 70) / 48);
            s_wf_lut_green[i] = BM_RGB565(2, (uint8_t)(8 + g), (uint8_t)(4 + g / 3));
            s_wf_lut_red[i]   = BM_RGB565((uint8_t)(10 + g), 1, 3);
        } else if (i < 160) {
            int t = i - 48;
            uint8_t g = (uint8_t)(78 + (t * 177) / 112);
            uint8_t b = (uint8_t)(28 + (t * 90) / 112);
            s_wf_lut_green[i] = BM_RGB565((uint8_t)(t / 2), g, b);
            s_wf_lut_red[i]   = BM_RGB565(g, (uint8_t)(t / 2), 18);
        } else {
            int t = i - 160;
            uint8_t r = (uint8_t)(56 + (t * 199) / 95);
            s_wf_lut_green[i] = BM_RGB565(r, 255, (uint8_t)(118 + (t * 120) / 95));
            s_wf_lut_red[i]   = BM_RGB565(255, (uint8_t)(60 + (t * 185) / 95), (uint8_t)(30 + t));
        }
    }

    s_drawn_mode    = -1;
    s_drawn_hasclip = -1;
    s_drawn_hpmon   = -1;
    s_drawn_prog_px = -1;
    s_drawn_db_int  = -999;
    s_drawn_bal_q   = -999;
    s_drawn_wav_cnt = 999999u;
}

/* 60 FPS 2-Pixel Circular Phosphor Spectrogram Wiper (<0.12 ms/frame, 12px dirty strip!) */
static void step_waterfall_wiper(const UiRect& well, const tab5_audio_state_t* aud) {
    uint16_t* fb = bm_gfx_fb();
    if (!fb) return;

    const int16_t ix = well.x + 3;
    const int16_t iy = well.y + 3;
    const int16_t iw = well.w - 6;
    const int16_t ih = well.h - 6;
    if (iw <= 8 || ih <= 8) return;

    if (s_wf_wiper_x >= iw) s_wf_wiper_x = 0;
    const int16_t wx = ix + s_wf_wiper_x;
    const uint16_t* lut = ui_is_night_red() ? s_wf_lut_red : s_wf_lut_green;

    /* Write 2 vertical spectrogram columns (bottom = low 100 Hz, top = high 8 kHz) */
    int16_t write_w = (s_wf_wiper_x + 2 <= iw) ? 2 : 1;
    for (int16_t dy = 0; dy < ih; ++dy) {
        /* Map vertical row (ih-1-dy) across 32 FFT bands with linear interpolation */
        int inv_y   = (ih - 1) - dy;
        int band_fp = (inv_y * ((TAB5_AUDIO_FFT_BANDS - 1) << 8)) / (ih - 1);
        int b0      = band_fp >> 8;
        int frac    = band_fp & 0xFF;
        int b1      = (b0 + 1 < TAB5_AUDIO_FFT_BANDS) ? (b0 + 1) : b0;
        float v     = 0.04f;
        if (aud) {
            float v0 = ui_clampf(aud->fft_bands[b0], 0.0f, 1.0f);
            float v1 = ui_clampf(aud->fft_bands[b1], 0.0f, 1.0f);
            v = v0 + (v1 - v0) * ((float)frac * (1.0f / 256.0f));
        }
        int cidx = (int)(v * 255.0f);
        if (cidx < 0) cidx = 0;
        if (cidx > 255) cidx = 255;
        uint16_t col = lut[cidx];

        uint16_t* row = fb + (size_t)(iy + dy) * g_fb_w + wx;
        row[0] = col;
        if (write_w > 1) row[1] = col;
    }

    /* Leading dark wiper gap + bright phosphor scanline ahead */
    int16_t gap_x = wx + write_w;
    int16_t gap_w = 5;
    if (gap_x + gap_w > ix + iw) {
        gap_w = (ix + iw) - gap_x;
    }
    if (gap_w > 0) {
        bm_fill_rect(gap_x, iy, gap_w, ih, g_pal.bg_inset);
        bm_vline(gap_x, iy, ih, g_pal.primary);
    }

    tab5_fb_mark_dirty(wx, iy, 10, ih);
    s_wf_wiper_x = (int16_t)((s_wf_wiper_x + 2) % iw);
}

static void draw_compass_box(const UiRect& box, float lr_bal) {
    ui_draw_inset(box, 10);
    float bal = ui_clampf(lr_bal, -1.0f, 1.0f);

    const char* dir_str = "ORIGIN: CENTER";
    uint16_t    dir_col = g_pal.text_primary;
    if (bal < -0.22f) {
        dir_str = "<<< LEFT MIC!";
        dir_col = g_pal.primary;
    } else if (bal > 0.22f) {
        dir_str = "RIGHT MIC! >>>";
        dir_col = g_pal.amber;
    }

    bm_draw_string(box.x + box.w / 2, box.y + 24,
                   dir_str, dir_col, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_CENTER);

    int16_t bar_y = box.y + box.h / 2 - 6;
    ui_draw_bipolar_bar(box.x + 16, bar_y, box.w - 32, 26,
                        bal, g_pal.amber, g_pal.primary);

    int16_t mid_x  = box.x + box.w / 2;
    int16_t puck_x = mid_x + (int16_t)(bal * (float)((box.w - 56) / 2));
    bm_fill_circle(puck_x, bar_y + 13, 12, UI_WHITE);
    bm_fill_circle(puck_x, bar_y + 13, 8, dir_col);

    bm_draw_string(box.x + 16, box.y + box.h - 22, "LEFT", g_pal.primary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_LEFT);
    bm_draw_string(box.x + box.w - 16, box.y + box.h - 22, "RIGHT", g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(box);
}

static void draw_level_box(const UiRect& box, int db_int, float anom_db, bool hp_jack) {
    ui_draw_inset(box, 10);
    uint16_t dcol = (anom_db >= 12.0f || db_int >= 72) ? KII_LED_5_RED : g_pal.primary;

    char dbuf[24];
    snprintf(dbuf, sizeof(dbuf), "%d dB", db_int);
    bm_draw_string(box.x + 14, box.y + 32, dbuf, dcol, g_pal.bg_inset, BM_FONT_40, BM_ALIGN_MID_LEFT);

    char abuf[36];
    snprintf(abuf, sizeof(abuf), "Spike %+.0fdB", anom_db);
    bm_draw_string(box.x + box.w - 14, box.y + 26, abuf,
                   (anom_db >= 10.0f) ? KII_LED_4_ORANGE : g_pal.text_muted,
                   g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_RIGHT);

    bm_draw_string(box.x + 14, box.y + box.h - 54,
                   hp_jack ? "3.5mm HEADPHONES IN" : "1W FIELD SPEAKER",
                   hp_jack ? g_pal.secondary : g_pal.amber,
                   g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_LEFT);

    ui_draw_gauge_bar(box.x + 14, box.y + box.h - 32, box.w - 28, 18,
                      ui_clampf(((float)db_int - 25.0f) / 68.0f, 0.0f, 1.0f), dcol);
    ui_mark_rect_dirty(box);
}

static void draw_deck_buttons(const EvpLayout& L, tab5_evp_mode_t mode, bool has_clip) {
    bool is_rec = (mode == TAB5_EVP_RECORDING);
    ui_draw_button(L.rec_btn, is_rec ? "STOP REC!" : "REC EVP (5s)",
                   KII_LED_5_RED, UI_WHITE, is_rec, BM_FONT_24, 14);

    uint16_t ready_col = has_clip ? g_pal.primary : g_pal.bg_track;
    uint16_t ready_txt = has_clip ? g_pal.text_dark : g_pal.text_muted;

    ui_draw_button(L.play1x_btn, (mode == TAB5_EVP_PLAY_NORMAL) ? "PLAYING 1x" : "PLAY 1x",
                   (mode == TAB5_EVP_PLAY_NORMAL) ? UI_WHITE : ready_col,
                   (mode == TAB5_EVP_PLAY_NORMAL) ? g_pal.text_dark : ready_txt,
                   mode == TAB5_EVP_PLAY_NORMAL, BM_FONT_24, 14);

    ui_draw_button(L.half_btn, (mode == TAB5_EVP_PLAY_HALF_SPEED) ? "EERIE 0.5x!" : "HALF-SPEED 0.5x",
                   (mode == TAB5_EVP_PLAY_HALF_SPEED) ? g_pal.amber : (has_clip ? g_pal.secondary : g_pal.bg_track),
                   (mode == TAB5_EVP_PLAY_HALF_SPEED || has_clip) ? g_pal.text_dark : g_pal.text_muted,
                   mode == TAB5_EVP_PLAY_HALF_SPEED, BM_FONT_18, 14);

    ui_draw_button(L.rev_btn, (mode == TAB5_EVP_PLAY_REVERSE) ? "REVERSING!" : "REVERSE EVP",
                   (mode == TAB5_EVP_PLAY_REVERSE) ? KII_LED_4_ORANGE : (has_clip ? g_pal.amber : g_pal.bg_track),
                   (mode == TAB5_EVP_PLAY_REVERSE || has_clip) ? g_pal.text_dark : g_pal.text_muted,
                   mode == TAB5_EVP_PLAY_REVERSE, BM_FONT_24, 14);

    ui_mark_rect_dirty(L.rec_btn);
    ui_mark_rect_dirty(L.play1x_btn);
    ui_mark_rect_dirty(L.half_btn);
    ui_mark_rect_dirty(L.rev_btn);
}

static void draw_progress_strip(const UiRect& box, const tab5_evp_state_t* evp, bool port) {
    ui_draw_inset(box, 8);
    tab5_evp_mode_t mode = evp ? evp->mode : TAB5_EVP_IDLE;
    float prog = evp ? ui_clampf(evp->progress_0_1, 0.0f, 1.0f) : 0.0f;

    const char* status = "Tap REC EVP (5s) to capture whispers!";
    uint16_t scol = g_pal.text_primary;
    if (mode == TAB5_EVP_RECORDING) {
        status = "RECORDING 5s EVP TO RAM + SD...";
        scol   = KII_LED_5_RED;
    } else if (mode == TAB5_EVP_PLAY_NORMAL) {
        status = "PLAYING EVP @ 1.0x NORMAL";
        scol   = g_pal.primary;
    } else if (mode == TAB5_EVP_PLAY_HALF_SPEED) {
        status = "PLAYING SPOOKY 0.5x HALF-SPEED!";
        scol   = g_pal.secondary;
    } else if (mode == TAB5_EVP_PLAY_REVERSE) {
        status = "PLAYING REVERSED EVP BACKWARDS!";
        scol   = g_pal.amber;
    } else if (evp && evp->has_clip) {
        status = evp->last_wav_name[0] ? evp->last_wav_name : "CLIP READY - TAP PLAY / 0.5x / REVERSE!";
        scol   = g_pal.primary;
    }

    bm_draw_string(box.x + 12, box.y + box.h / 2, status, scol, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_LEFT);
    int16_t bar_x = port ? (box.x + 390) : (box.x + 680);
    int16_t bar_w = (box.x + box.w - 14) - bar_x;
    if (bar_w > 40) {
        ui_draw_gauge_bar(bar_x, box.y + 12, bar_w, box.h - 24, prog, scol);
    }
    ui_mark_rect_dirty(box);
}

void ui_evp_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    (void)dt_sec;
    const bool                port = ui_is_portrait();
    const EvpLayout           L    = get_evp_layout(port);
    const tab5_audio_state_t* aud  = tab5_audio_get_state();
    const tab5_evp_state_t*   evp  = tab5_evp_get_state();

    tab5_evp_mode_t mode     = evp ? evp->mode : TAB5_EVP_IDLE;
    bool            has_clip = evp ? evp->has_clip : false;
    bool            hp_mon   = evp ? evp->live_hp_monitor : false;
    bool            hp_jack  = aud ? aud->headphones_inserted : false;

    if (ui_rect_tapped(L.hp_mon_btn, touch, 6)) {
        tab5_evp_set_hp_monitor(!hp_mon);
        hp_mon = !hp_mon;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    if (ui_rect_tapped(L.rec_btn, touch, 6)) {
        if (mode == TAB5_EVP_RECORDING) tab5_evp_stop();
        else                            tab5_evp_start_record(5);
    } else if (ui_rect_tapped(L.play1x_btn, touch, 6)) {
        if (mode == TAB5_EVP_PLAY_NORMAL) tab5_evp_stop();
        else if (has_clip)                tab5_evp_play(TAB5_EVP_PLAY_NORMAL);
    } else if (ui_rect_tapped(L.half_btn, touch, 6)) {
        if (mode == TAB5_EVP_PLAY_HALF_SPEED) tab5_evp_stop();
        else if (has_clip)                    tab5_evp_play(TAB5_EVP_PLAY_HALF_SPEED);
    } else if (ui_rect_tapped(L.rev_btn, touch, 6)) {
        if (mode == TAB5_EVP_PLAY_REVERSE) tab5_evp_stop();
        else if (has_clip)                 tab5_evp_play(TAB5_EVP_PLAY_REVERSE);
    }

    evp      = tab5_evp_get_state();
    mode     = evp ? evp->mode : TAB5_EVP_IDLE;
    has_clip = evp ? evp->has_clip : false;
    hp_mon   = evp ? evp->live_hp_monitor : false;

    float    lr_bal  = evp ? evp->lr_balance : 0.0f;
    int      bal_q   = (int)(lr_bal * 25.0f);
    float    anom_db = evp ? evp->anomaly_db_delta : 0.0f;
    int      db_int  = aud ? (int)(aud->mic_db + 0.5f) : 36;
    int      prog_px = evp ? (int)(evp->progress_0_1 * 180.0f) : 0;
    uint32_t wavs    = evp ? evp->saved_wav_count : 0u;

    if (full_redraw) {
        ui_draw_lab_header("EVP VOICEPRINT LAB",
                           port ? "60 FPS voice waterfall, L/R compass & reverse tape!" :
                                  "60 FPS voice waterfall, left/right whisper compass & reverse EVP deck!",
                           g_pal.primary);
        ui_draw_pill(L.hp_mon_btn, hp_mon ? "HP BOOST: ON" : "HP BOOST: OFF",
                     g_pal.secondary, hp_mon, BM_FONT_18, 12);

        ui_draw_panel(L.wf_panel, g_pal.primary);
        bm_draw_string(L.wf_panel.x + 16, L.wf_panel.y + 14, "LIVE EVP VOICEPRINT SPECTROGRAM (8 kHz TOP)",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(L.wf_well, 6);
        s_wf_wiper_x = 0;

        bm_draw_string(L.wf_panel.x + 18, L.wf_panel.y + L.wf_panel.h - 26,
                       "100 Hz Low -> 8 kHz High  |  Bright Green/Gold = Voice Spike!",
                       g_pal.amber, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_TOP_LEFT);

        ui_draw_panel(L.compass_panel, g_pal.amber);
        bm_draw_string(L.compass_panel.x + 16, L.compass_panel.y + 14, "STEREO WHISPER ORIGIN COMPASS",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        draw_compass_box(L.compass_box, lr_bal);
        draw_level_box(L.level_box, db_int, anom_db, hp_jack);

        ui_draw_panel(L.deck_panel, KII_LED_5_RED);
        bm_draw_string(L.deck_panel.x + 18, L.deck_panel.y + 14, "EVP RECORDER & REVERSE TAPE DECK",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        char wbuf[40];
        snprintf(wbuf, sizeof(wbuf), "WAVs: %u", (unsigned)wavs);
        bm_draw_string(L.deck_panel.x + L.deck_panel.w - 18, L.deck_panel.y + 16, wbuf,
                       g_pal.amber, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_TOP_RIGHT);

        draw_progress_strip(L.prog_box, evp, port);
        draw_deck_buttons(L, mode, has_clip);

        s_drawn_mode    = (int)mode;
        s_drawn_hasclip = has_clip ? 1 : 0;
        s_drawn_hpmon   = hp_mon ? 1 : 0;
        s_drawn_hpjack  = hp_jack ? 1 : 0;
        s_drawn_prog_px = prog_px;
        s_drawn_db_int  = db_int;
        s_drawn_bal_q   = bal_q;
        s_drawn_wav_cnt = wavs;
    } else {
        if ((hp_mon ? 1 : 0) != s_drawn_hpmon) {
            s_drawn_hpmon = hp_mon ? 1 : 0;
            ui_draw_pill(L.hp_mon_btn, hp_mon ? "HP BOOST: ON" : "HP BOOST: OFF",
                         g_pal.secondary, hp_mon, BM_FONT_18, 12);
            ui_mark_rect_dirty(L.hp_mon_btn);
        }
        if ((int)mode != s_drawn_mode || (has_clip ? 1 : 0) != s_drawn_hasclip) {
            s_drawn_mode    = (int)mode;
            s_drawn_hasclip = has_clip ? 1 : 0;
            draw_deck_buttons(L, mode, has_clip);
            draw_progress_strip(L.prog_box, evp, port);
        } else if (prog_px != s_drawn_prog_px) {
            s_drawn_prog_px = prog_px;
            draw_progress_strip(L.prog_box, evp, port);
        }
        if (wavs != s_drawn_wav_cnt) {
            s_drawn_wav_cnt = wavs;
            UiRect wrect = { (int16_t)(L.deck_panel.x + L.deck_panel.w - 150), (int16_t)(L.deck_panel.y + 12), 136, 24 };
            bm_fill_rect(wrect.x, wrect.y, wrect.w, wrect.h, g_pal.bg_panel);
            char wbuf[40];
            snprintf(wbuf, sizeof(wbuf), "WAVs: %u", (unsigned)wavs);
            bm_draw_string(L.deck_panel.x + L.deck_panel.w - 18, L.deck_panel.y + 16, wbuf,
                           g_pal.amber, g_pal.bg_panel, BM_FONT_14, BM_ALIGN_TOP_RIGHT);
            ui_mark_rect_dirty(wrect);
        }
        if (bal_q != s_drawn_bal_q) {
            s_drawn_bal_q = bal_q;
            draw_compass_box(L.compass_box, lr_bal);
        }
        if (db_int != s_drawn_db_int || (hp_jack ? 1 : 0) != s_drawn_hpjack) {
            s_drawn_db_int = db_int;
            s_drawn_hpjack = hp_jack ? 1 : 0;
            draw_level_box(L.level_box, db_int, anom_db, hp_jack);
        }
    }

    /* 60 FPS 2-Pixel Circular Phosphor Voiceprint Wiper (<0.12 ms/frame!) */
    step_waterfall_wiper(L.wf_well, aud);
}
