/**
 * @file ui_audio.cpp
 * @brief Screen 5 (`ui_audio`): Bare-Metal 60 FPS Stereo Mics & Synth Soundboard
 *
 * Retained piano keyboard & arcade FX pads (only touched keys redraw!) + fast integer
 * oscilloscope & 32-band rainbow spectrum wells (<0.75 ms/frame total!).
 */

#include "ui_common.h"

static constexpr uint16_t PIANO_NOTES[8] = {
    262, 294, 330, 349, 392, 440, 494, 523
};
static constexpr uint16_t TONE_DURATION_MS  = 210;
static constexpr float    CLAP_THRESHOLD_DB = 76.0f;

static constexpr uint16_t LASER_FX_HZ[4]   = { 1480, 1040, 620, 290 };
static constexpr uint16_t ROBOT_FX_HZ[4]   = { 320,  640,  260, 520 };
static constexpr uint16_t POWERUP_FX_HZ[4] = { 523,  659,  784, 1047 };
static constexpr uint16_t SIREN_FX_HZ[4]   = { 680,  960,  680, 960 };

static bool     s_clap_guard_armed = false;
static float    s_clap_alarm_flash = 0.0f;
static uint32_t s_prev_claps       = 0;
static int      s_prev_held_key    = -1;
static int      s_active_fx_pad    = -1;
static int      s_prev_lit_pad     = -1;
static float    s_fx_pad_flash     = 0.0f;

static int      s_drawn_db_int     = -999;
static uint32_t s_drawn_claps      = 999999u;
static bool     s_drawn_hp         = false;
static bool     s_drawn_alarm      = false;
static uint8_t  s_drawn_vol        = 255;

/* Chunky 52px-tall Header Controls */
static const UiRect kGuardBtn   = { 792,  84, 178, 52 };
static const UiRect kVolDnBtn   = { 978,  84, 68,  52 };
static const UiRect kVolBarArea = { 1054, 84, 132, 52 };
static const UiRect kVolUpBtn   = { 1194, 84, 68,  52 };

static const UiRect kScopePanel = { 18,   144, 404, 266 };
static const UiRect kScopeWell  = { 32,   190, 376, 204 };

static const UiRect kRainPanel  = { 436,  144, 556, 266 };
static const UiRect kRainWell   = { 450,  190, 528, 204 };

static const UiRect kDbPanel    = { 1006, 144, 256, 266 };
static const UiRect kDbReadout  = { 1020, 190, 228, 152 };
static const UiRect kRstClaps   = { 1152, 350, 96,  46 };

static const UiRect kPianoPanel = { 18,   422, 824, 286 };
static const UiRect kFxPanel    = { 856,  422, 406, 286 };

static const char*    kNoteNames[8]  = { "C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5" };
static const uint16_t kKeyAccents[8] = {
    UI_ACCENT_CORAL, UI_ACCENT_AMBER, UI_ACCENT_LIME, UI_ACCENT_MINT,
    UI_ACCENT_CYAN,  UI_ACCENT_SKY,   UI_ACCENT_VIOLET, BM_RGB565(255, 122, 229)
};

struct FxPadSpec {
    const char* title;
    const char* sub;
    uint16_t    col;
};

static const FxPadSpec kPads[4] = {
    { "LASER",     "Space Blaster", UI_ACCENT_CORAL },
    { "ROBOT",     "Droid Voice",   UI_ACCENT_CYAN  },
    { "POWER-UP!", "Victory Tune",  UI_ACCENT_MINT  },
    { "SIREN",     "Space Alarm",   UI_ACCENT_AMBER }
};

static inline UiRect piano_key_rect(int k) {
    return UiRect{ (int16_t)(34 + k * 99), 472, 91, 220 };
}

static inline UiRect fx_pad_rect(int p) {
    return UiRect{ (int16_t)(872 + (p % 2) * 192), (int16_t)(472 + (p / 2) * 114), 180, 102 };
}

static void play_arcade_fx_tones(int pad_idx) {
    const uint16_t* seq = LASER_FX_HZ;
    uint16_t step_ms = 55;
    switch (pad_idx) {
        case 0: seq = LASER_FX_HZ;   step_ms = 48; break;
        case 1: seq = ROBOT_FX_HZ;   step_ms = 65; break;
        case 2: seq = POWERUP_FX_HZ; step_ms = 68; break;
        default:seq = SIREN_FX_HZ;   step_ms = 80; break;
    }
    for (int i = 0; i < 4; ++i) {
        tab5_audio_play_tone(seq[i], step_ms);
    }
    s_active_fx_pad = pad_idx;
    s_fx_pad_flash  = 0.32f;
}

void ui_audio_init(void) {
    s_clap_guard_armed = false;
    s_clap_alarm_flash = 0.0f;
    s_prev_claps       = 0;
    s_prev_held_key    = -1;
    s_active_fx_pad    = -1;
    s_prev_lit_pad     = -1;
    s_fx_pad_flash     = 0.0f;
    s_drawn_db_int     = -999;
    s_drawn_claps      = 999999u;
}

static void draw_vol_bar(uint8_t vol) {
    bm_fill_rect(kVolBarArea.x, kVolBarArea.y, kVolBarArea.w, kVolBarArea.h, UI_BG_INK);
    char vstr[20];
    snprintf(vstr, sizeof(vstr), "Vol %u%%", (unsigned)((vol * 100u) / 255u));
    bm_draw_string(kVolBarArea.x + kVolBarArea.w / 2, kVolBarArea.y + 12,
                   vstr, UI_TEXT_PRIMARY, UI_BG_INK, BM_FONT_14, BM_ALIGN_TOP_CENTER);
    ui_draw_gauge_bar(kVolBarArea.x + 4, kVolBarArea.y + 32, kVolBarArea.w - 8, 14,
                      (float)vol / 255.0f, UI_ACCENT_CYAN);
}

static void draw_single_piano_key(int k, bool active) {
    UiRect kr = piano_key_rect(k);
    uint16_t acc  = kKeyAccents[k];
    uint16_t fill = active ? acc : bm_blend565(acc, UI_BG_INSET, 42);

    bm_fill_round_rect(kr.x, kr.y, kr.w, kr.h, 10, fill);
    bm_fill_round_rect(kr.x, kr.y, kr.w, 12, 6, acc);
    bm_stroke_round_rect(kr.x, kr.y, kr.w, kr.h, 10, active ? UI_WHITE : acc);

    bm_draw_string(kr.x + kr.w / 2, kr.y + kr.h - 42, kNoteNames[k],
                   active ? UI_TEXT_DARK : UI_TEXT_PRIMARY, fill, BM_FONT_24, BM_ALIGN_MID_CENTER);

    char fstr[16];
    snprintf(fstr, sizeof(fstr), "%u Hz", (unsigned)PIANO_NOTES[k]);
    bm_draw_string(kr.x + kr.w / 2, kr.y + kr.h - 16, fstr,
                   active ? UI_TEXT_DARK : acc, fill, BM_FONT_14, BM_ALIGN_MID_CENTER);

    /* Restore adjacent decorative dark sharp caps overlapping this key */
    static const int kSharpAfter[5] = { 0, 1, 3, 4, 5 };
    for (int s = 0; s < 5; ++s) {
        int sk = kSharpAfter[s];
        if (sk == k || sk + 1 == k) {
            UiRect left_k = piano_key_rect(sk);
            int16_t sx = left_k.x + left_k.w - 19;
            bm_fill_round_rect(sx, 472, 30, 102, 6, UI_BG_INK);
            bm_stroke_round_rect(sx, 472, 30, 102, 6, UI_LINE);
        }
    }
    tab5_fb_mark_dirty(kr.x - 16, kr.y, kr.w + 32, kr.h);
}

static void draw_single_fx_pad(int p, bool lit) {
    UiRect pr = fx_pad_rect(p);
    uint16_t pcol = kPads[p].col;
    uint16_t fill = lit ? pcol : bm_blend565(pcol, UI_BG_INSET, 46);

    bm_fill_round_rect(pr.x, pr.y, pr.w, pr.h, 12, fill);
    bm_stroke_round_rect2(pr.x, pr.y, pr.w, pr.h, 12, lit ? UI_WHITE : pcol);

    bm_draw_string(pr.x + pr.w / 2, pr.y + 38, kPads[p].title,
                   lit ? UI_TEXT_DARK : pcol, fill, BM_FONT_18, BM_ALIGN_MID_CENTER);
    bm_draw_string(pr.x + pr.w / 2, pr.y + 72, kPads[p].sub,
                   lit ? UI_TEXT_DARK : UI_TEXT_MUTED, fill, BM_FONT_14, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(pr);
}

static void draw_db_meter_contents(int db_int, uint32_t claps, bool hp, bool alarm_on) {
    bm_fill_rect(kDbReadout.x, kDbReadout.y, kDbReadout.w, kDbReadout.h, UI_BG_PANEL);

    char db_str[20];
    snprintf(db_str, sizeof(db_str), "%d dB", db_int);
    uint16_t db_col = (db_int >= (int)CLAP_THRESHOLD_DB) ? UI_ACCENT_CORAL :
                      (db_int >= 60)                     ? UI_ACCENT_AMBER : UI_ACCENT_MINT;
    bm_draw_string(kDbReadout.x + 2, kDbReadout.y + 4, db_str, db_col, UI_BG_PANEL, BM_FONT_40, BM_ALIGN_TOP_LEFT);

    float db_norm = ui_clampf(((float)db_int - 25.0f) / 70.0f, 0.0f, 1.0f);
    ui_draw_gauge_bar(kDbReadout.x + 2, kDbReadout.y + 56, kDbReadout.w - 4, 18, db_norm, db_col);

    int16_t th_x = kDbReadout.x + 2 + (int16_t)(ui_clampf((CLAP_THRESHOLD_DB - 25.0f) / 70.0f, 0.0f, 1.0f) * (float)(kDbReadout.w - 4));
    bm_vline(th_x, kDbReadout.y + 53, 24, UI_WHITE);

    bm_draw_string(kDbReadout.x + 2, kDbReadout.y + 84,
                   alarm_on ? "CLAP SPIKE HEARD!" : "Clap hands to test!",
                   alarm_on ? UI_ACCENT_CORAL : UI_TEXT_MUTED, UI_BG_PANEL, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    UiRect hp_box = { kDbReadout.x, (int16_t)(kDbReadout.y + 110), kDbReadout.w, 36 };
    ui_draw_inset(hp_box, 8);
    bm_draw_string(hp_box.x + hp_box.w / 2, hp_box.y + 18,
                   hp ? "Out: Headphones" : "Out: Built-In Speaker",
                   hp ? UI_ACCENT_CYAN : UI_ACCENT_LIME, UI_BG_INSET, BM_FONT_14, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(kDbReadout);

    UiRect cbox = { (int16_t)(kDbPanel.x + 14), 354, 130, 38 };
    bm_fill_rect(cbox.x, cbox.y, cbox.w, cbox.h, UI_BG_PANEL);
    char cbuf[28];
    snprintf(cbuf, sizeof(cbuf), "Claps: %u", (unsigned)claps);
    bm_draw_string(cbox.x + 2, cbox.y + 19, cbuf, UI_ACCENT_AMBER, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_MID_LEFT);
    ui_mark_rect_dirty(cbox);
}

void ui_audio_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const tab5_audio_state_t* aud = tab5_audio_get_state();

    if (s_clap_alarm_flash > 0.0f) {
        s_clap_alarm_flash -= dt_sec;
        if (s_clap_alarm_flash < 0.0f) s_clap_alarm_flash = 0.0f;
    }
    if (s_fx_pad_flash > 0.0f) {
        s_fx_pad_flash -= dt_sec;
        if (s_fx_pad_flash <= 0.0f) { s_fx_pad_flash = 0.0f; s_active_fx_pad = -1; }
    }

    bool guard_toggled = false;
    if (ui_rect_tapped(kGuardBtn, touch, 6)) {
        s_clap_guard_armed = !s_clap_guard_armed;
        guard_toggled      = true;
        tab5_audio_play_tone(s_clap_guard_armed ? 880 : 440, 65);
    }
    if (ui_rect_tapped(kVolDnBtn, touch, 6)) {
        int v = (int)tab5_audio_get_volume() - 26;
        if (v < 0) v = 0;
        tab5_audio_set_volume((uint8_t)v);
        tab5_audio_play_tone(440, 40);
    }
    if (ui_rect_tapped(kVolUpBtn, touch, 6)) {
        int v = (int)tab5_audio_get_volume() + 26;
        if (v > 255) v = 255;
        tab5_audio_set_volume((uint8_t)v);
        tab5_audio_play_tone(660, 40);
    }
    if (ui_rect_tapped(kRstClaps, touch, 6)) {
        tab5_audio_reset_claps();
        s_prev_claps = 0;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    uint32_t claps = aud ? aud->clap_count : 0u;
    float    db    = aud ? aud->mic_db     : 34.0f;
    if (claps > s_prev_claps) {
        s_prev_claps = claps;
        if (s_clap_guard_armed && !(aud && aud->playing_tone)) {
            s_clap_alarm_flash = 1.2f;
            play_arcade_fx_tones(3);
        }
    } else if (s_clap_guard_armed && db >= CLAP_THRESHOLD_DB && s_clap_alarm_flash <= 0.0f && !(aud && aud->playing_tone)) {
        s_clap_alarm_flash = 1.2f;
        play_arcade_fx_tones(3);
    }

    /* Piano Key Touch & Slide Glissando */
    int held_key = -1;
    for (int k = 0; k < 8; ++k) {
        UiRect kr = piano_key_rect(k);
        if (ui_rect_tapped(kr, touch, 2)) {
            tab5_audio_play_tone(PIANO_NOTES[k], TONE_DURATION_MS);
            held_key = k;
        } else if (ui_rect_held(kr, touch, nullptr, nullptr, 0)) {
            held_key = k;
            if (s_prev_held_key != k) {
                tab5_audio_play_tone(PIANO_NOTES[k], TONE_DURATION_MS);
            }
        }
    }

    /* 4 Arcade FX Pads */
    int lit_pad = s_active_fx_pad;
    for (int p = 0; p < 4; ++p) {
        UiRect pr = fx_pad_rect(p);
        if (ui_rect_tapped(pr, touch, 4)) {
            play_arcade_fx_tones(p);
            lit_pad = p;
        } else if (ui_rect_held(pr, touch, nullptr, nullptr, 2)) {
            lit_pad = p;
        }
    }

    uint8_t vol      = tab5_audio_get_volume();
    int     db_int   = (int)(db + 0.5f);
    bool    hp       = aud && aud->headphones_inserted;
    bool    alarm_on = (s_clap_alarm_flash > 0.0f) || (aud && aud->clap_detected);

    if (full_redraw) {
        ui_draw_lab_header("Stereo Mics & Synth Soundboard",
                           "Clap or talk into the mics, play piano notes & blast arcade FX!",
                           UI_ACCENT_SKY);
        ui_draw_pill(kGuardBtn, s_clap_guard_armed ? "Clap Alarm: ON" : "Clap Alarm: OFF",
                     UI_ACCENT_CORAL, s_clap_guard_armed, BM_FONT_18, 12);
        ui_draw_pill(kVolDnBtn, "Vol-", UI_ACCENT_CYAN, false, BM_FONT_18, 12);
        draw_vol_bar(vol);
        ui_draw_pill(kVolUpBtn, "Vol+", UI_ACCENT_CYAN, false, BM_FONT_18, 12);

        ui_draw_panel(kScopePanel, UI_ACCENT_CYAN);
        bm_draw_string(kScopePanel.x + 14, kScopePanel.y + 14, "Stereo Mic Waveforms",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(kScopeWell, 10);

        ui_draw_panel(kRainPanel, UI_ACCENT_SKY);
        bm_draw_string(kRainPanel.x + 14, kRainPanel.y + 14, "32-Color Sound Rainbow",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_inset(kRainWell, 10);

        ui_draw_panel(kDbPanel, UI_ACCENT_MINT);
        bm_draw_string(kDbPanel.x + 14, kDbPanel.y + 14, "Loudness & Claps",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_pill(kRstClaps, "Reset", UI_ACCENT_CORAL, false, BM_FONT_18, 10);
        draw_db_meter_contents(db_int, claps, hp, alarm_on);

        ui_draw_panel(kPianoPanel, UI_ACCENT_AMBER);
        bm_draw_string(kPianoPanel.x + 16, kPianoPanel.y + 14, "8-Key Touch Synth Piano (Tap or Slide!)",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        for (int k = 0; k < 8; ++k) {
            draw_single_piano_key(k, held_key == k);
        }

        ui_draw_panel(kFxPanel, UI_ACCENT_CORAL);
        bm_draw_string(kFxPanel.x + 16, kFxPanel.y + 14, "Arcade Sound FX Pads",
                       UI_TEXT_PRIMARY, UI_BG_PANEL, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        for (int p = 0; p < 4; ++p) {
            draw_single_fx_pad(p, lit_pad == p);
        }

        s_prev_held_key = held_key;
        s_prev_lit_pad  = lit_pad;
        s_drawn_vol     = vol;
        s_drawn_db_int  = db_int;
        s_drawn_claps   = claps;
        s_drawn_hp      = hp;
        s_drawn_alarm   = alarm_on;
    } else {
        if (guard_toggled) {
            ui_draw_pill(kGuardBtn, s_clap_guard_armed ? "Clap Alarm: ON" : "Clap Alarm: OFF",
                         UI_ACCENT_CORAL, s_clap_guard_armed, BM_FONT_18, 12);
            ui_mark_rect_dirty(kGuardBtn);
        }
        if (vol != s_drawn_vol) {
            s_drawn_vol = vol;
            draw_vol_bar(vol);
            ui_mark_rect_dirty(kVolBarArea);
        }
        if (held_key != s_prev_held_key) {
            int old_k = s_prev_held_key;
            s_prev_held_key = held_key;
            if (old_k >= 0 && old_k < 8) draw_single_piano_key(old_k, false);
            if (held_key >= 0 && held_key < 8) draw_single_piano_key(held_key, true);
        }
        if (lit_pad != s_prev_lit_pad) {
            int old_p = s_prev_lit_pad;
            s_prev_lit_pad = lit_pad;
            if (old_p >= 0 && old_p < 4) draw_single_fx_pad(old_p, false);
            if (lit_pad >= 0 && lit_pad < 4) draw_single_fx_pad(lit_pad, true);
        }
        if (db_int != s_drawn_db_int || claps != s_drawn_claps || hp != s_drawn_hp || alarm_on != s_drawn_alarm) {
            s_drawn_db_int = db_int;
            s_drawn_claps  = claps;
            s_drawn_hp     = hp;
            s_drawn_alarm  = alarm_on;
            draw_db_meter_contents(db_int, claps, hp, alarm_on);
        }
    }

    /* 60 Hz Live Stereo Oscilloscope Well (<0.18ms!) */
    bm_fill_rect(kScopeWell.x + 2, kScopeWell.y + 2, kScopeWell.w - 4, kScopeWell.h - 4, UI_BG_INSET);
    int16_t smid = kScopeWell.y + kScopeWell.h / 2;
    bm_hline(kScopeWell.x + 6, smid, kScopeWell.w - 12, UI_BG_TRACK);

    if (aud) {
        int32_t peak = 1800;
        for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
            int32_t al = (aud->waveform_left[i] < 0) ? -aud->waveform_left[i] : aud->waveform_left[i];
            int32_t ar = (aud->waveform_right[i] < 0) ? -aud->waveform_right[i] : aud->waveform_right[i];
            if (al > peak) peak = al;
            if (ar > peak) peak = ar;
        }
        int32_t span_w = kScopeWell.w - 16;
        bm_set_clip(kScopeWell.x + 2, kScopeWell.y + 2, kScopeWell.w - 4, kScopeWell.h - 4);
        for (int i = 1; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
            int16_t x0 = (int16_t)(kScopeWell.x + 8 + ((i - 1) * span_w) / (TAB5_AUDIO_WAVEFORM_SAMPLES - 1));
            int16_t x1 = (int16_t)(kScopeWell.x + 8 + (i * span_w) / (TAB5_AUDIO_WAVEFORM_SAMPLES - 1));

            int16_t ly0 = (int16_t)(smid - ((int32_t)aud->waveform_left[i - 1] * 86) / peak);
            int16_t ly1 = (int16_t)(smid - ((int32_t)aud->waveform_left[i]     * 86) / peak);
            int16_t ry0 = (int16_t)(smid - ((int32_t)aud->waveform_right[i - 1]* 86) / peak);
            int16_t ry1 = (int16_t)(smid - ((int32_t)aud->waveform_right[i]    * 86) / peak);

            bm_draw_line(x0, ly0, x1, ly1, UI_ACCENT_CYAN);
            bm_draw_line(x0, ry0, x1, ry1, UI_ACCENT_MINT);
        }
        bm_reset_clip();
    }
    ui_mark_rect_dirty(kScopeWell);

    /* 60 Hz Live 32-Band Sound Rainbow Well (<0.22ms!) */
    bm_fill_rect(kRainWell.x + 2, kRainWell.y + 2, kRainWell.w - 4, kRainWell.h - 4, UI_BG_INSET);
    int16_t f_bot  = kRainWell.y + kRainWell.h - 10;
    int16_t max_fh = kRainWell.h - 22;
    int16_t bx0    = kRainWell.x + 10;
    for (int b = 0; b < TAB5_AUDIO_FFT_BANDS; ++b) {
        float mag  = aud ? ui_clampf(aud->fft_bands[b], 0.0f, 1.0f) : 0.06f;
        float peak = aud ? ui_clampf(aud->fft_peaks[b], 0.0f, 1.0f) : 0.10f;
        uint16_t bcol = bm_rainbow565((uint8_t)((b * 220) / TAB5_AUDIO_FFT_BANDS));
        int16_t bx = (int16_t)(bx0 + b * 16);
        int16_t bh = (int16_t)(mag * (float)max_fh);
        if (bh < 3) bh = 3;
        bm_fill_rect(bx, f_bot - bh, 12, bh, bcol);

        int16_t py = (int16_t)(f_bot - (int16_t)(peak * (float)max_fh) - 3);
        if (py < kRainWell.y + 4) py = kRainWell.y + 4;
        bm_fill_rect(bx, py, 12, 3, UI_WHITE);
    }
    ui_mark_rect_dirty(kRainWell);
}
