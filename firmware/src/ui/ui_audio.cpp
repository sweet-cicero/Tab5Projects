/**
 * @file ui_audio.cpp
 * @brief EVP Lab sound spectrum, microphone balance, and clip controls.
 */

#include "ui_trace.h"

static uint16_t s_spectrum[256];
static int16_t s_wf_wiper_x;

struct EvpLayout {
    UiRect display, plot, recorder;
    UiRect record, play[3], boost;
};

static EvpLayout get_evp_layout() {
    if (ui_is_portrait()) {
        return {
            {16, 96, 688, 524}, {36, 158, 648, 280}, {16, 636, 688, 540},
            {36, 872, 648, 94},
            {{36, 980, 208, 80}, {256, 980, 208, 80}, {476, 980, 208, 80}},
            {36, 1074, 648, 80}
        };
    }
    return {
        {18, 96, 772, 606}, {38, 158, 732, 362}, {806, 96, 456, 606},
        {826, 374, 416, 102},
        {{826, 490, 130, 88}, {968, 490, 132, 88}, {1112, 490, 130, 88}},
        {826, 592, 416, 88}
    };
}

void ui_evp_init(void) {
    s_wf_wiper_x = 0;
}

// Rebuild the palette only when the screen or the theme changes.
static void set_spectrum_colors() {
    const uint16_t stops[] = {
        g_pal.bg_inset, bm_blend565(g_pal.primary, g_pal.bg_inset, 96),
        g_pal.primary, g_pal.secondary, g_pal.text_primary
    };
    for (int i = 0; i < 256; ++i) {
        s_spectrum[i] = bm_blend565(stops[i / 64 + 1], stops[i / 64], (i % 64) * 4);
    }
}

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
    const uint16_t* lut = s_spectrum;

    // Frequency increases from the bottom to the top.
    int16_t write_w = (s_wf_wiper_x + 2 <= iw) ? 2 : 1;
    for (int16_t dy = 0; dy < ih; ++dy) {
        int inv_y   = (ih - 1) - dy;
        int band_fp = (inv_y * ((TAB5_AUDIO_FFT_BANDS - 1) << 8)) / (ih - 1);
        int b0      = band_fp >> 8;
        int frac    = band_fp & 0xFF;
        int b1      = (b0 + 1 < TAB5_AUDIO_FFT_BANDS) ? (b0 + 1) : b0;
        float v0 = aud->fft_bands[b0];
        float v1 = aud->fft_bands[b1];
        float v = v0 + (v1 - v0) * ((float)frac * (1.0f / 256.0f));
        int cidx = (int)(ui_clampf(v, 0, 1) * 255.f);
        uint16_t col = lut[cidx];

        uint16_t* row = fb + (size_t)(iy + dy) * g_fb_w + wx;
        row[0] = col;
        if (write_w > 1) row[1] = col;
    }

    // Clear a narrow gap ahead of the next column.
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

static const tab5_evp_mode_t kPlayModes[] = {
    TAB5_EVP_PLAY_NORMAL, TAB5_EVP_PLAY_HALF_SPEED, TAB5_EVP_PLAY_REVERSE
};

static void draw_transport(const EvpLayout& l, tab5_evp_mode_t mode, bool clip, bool mic) {
    bool recording = mode == TAB5_EVP_RECORDING;
    const char* rec = recording ? "Stop" : (mic ? "Record 5 s" : "Mic unavailable");
    ui_draw_button(l.record, rec, recording ? g_pal.alert : (mic ? g_pal.primary : g_pal.bg_track),
                   mic || recording ? g_pal.text_dark : g_pal.text_muted, false, BM_FONT_24);
    ui_mark_rect_dirty(l.record);
    const char* labels[] = {"Play 1x", "Play 0.5x", "Reverse"};
    for (int i = 0; i < 3; ++i) {
        bool playing = mode == kPlayModes[i];
        if (clip && !recording) {
            ui_draw_pill(l.play[i], playing ? "Stop" : labels[i], g_pal.primary, playing);
        } else {
            ui_draw_button(l.play[i], labels[i], g_pal.bg_track, g_pal.text_muted);
        }
        ui_mark_rect_dirty(l.play[i]);
    }
}

static void draw_clip(const UiRect& panel, const tab5_evp_state_t* evp, tab5_evp_mode_t mode) {
    const char* caption = "No clip";
    uint16_t color = g_pal.primary;
    if (mode == TAB5_EVP_RECORDING) {
        caption = "Recording";
        color = g_pal.alert;
    } else if (mode == TAB5_EVP_PLAY_NORMAL) {
        caption = "Playing at 1x";
    } else if (mode == TAB5_EVP_PLAY_HALF_SPEED) {
        caption = "Playing at 0.5x";
    } else if (mode == TAB5_EVP_PLAY_REVERSE) {
        caption = "Playing in reverse";
    } else if (evp && evp->has_clip) {
        caption = "Clip ready";
    }

    UiRect r = { (int16_t)(panel.x + 20), (int16_t)(panel.y + 68), (int16_t)(panel.w - 40),
                 (int16_t)(ui_is_portrait() ? 148 : 188) };
    ui_draw_inset(r, 6);
    bm_draw_string(r.x + 16, r.y + 20, caption, color, g_pal.bg_inset, BM_FONT_24);
    bool idle = mode == TAB5_EVP_IDLE;
    const char* file = "Tap Record to make a clip.";
    if (!idle) file = "Tap Stop to finish.";
    else if (evp && evp->has_clip) {
        file = strncmp(evp->last_wav_name, "RAM:", 4) == 0 ? "Clip in memory only" : evp->last_wav_name;
    }
    BmFontId font = bm_text_width(file, BM_FONT_18) < r.w - 32 ? BM_FONT_18 : BM_FONT_14;
    bm_draw_string(r.x + 16, r.y + r.h - 28, file, g_pal.text_primary, g_pal.bg_inset,
                   font, BM_ALIGN_MID_LEFT);
    ui_mark_rect_dirty(r);
}

static void draw_progress(const UiRect& panel, int percent, bool recording) {
    int x = panel.x + 36;
    int y = panel.y + (ui_is_portrait() ? 142 : 162);
    uint16_t color = recording ? g_pal.alert : g_pal.primary;
    ui_draw_gauge_bar(x, y - 8, panel.w - 160, 16, percent / 100.f, color);
    char text[16];
    snprintf(text, sizeof(text), "%d%%", percent);
    bm_fill_rect(panel.x + panel.w - 118, y - 18, 84, 36, g_pal.bg_inset);
    bm_draw_string(panel.x + panel.w - 36, y, text, color, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    tab5_fb_mark_dirty(x, y - 18, panel.w - 70, 36);
}

static void draw_balance(const UiRect& p, int balance, bool active) {
    int x = p.x + 106;
    int y = p.y + p.h - 112;
    int w = p.w - 212;
    bm_fill_rect(x - 8, y - 20, w + 16, 40, g_pal.bg_panel);
    ui_draw_bipolar_bar(x, y - 6, w, 12, balance / 50.f, g_pal.primary, g_pal.secondary);
    if (active) {
        int cx = x + w / 2 + balance * (w - 20) / 100;
        bm_fill_circle(cx, y, 11, g_pal.text_primary);
        bm_fill_circle(cx, y, 7, g_pal.primary);
    }
    tab5_fb_mark_dirty(x - 8, y - 20, w + 16, 40);
}

static void draw_sound(const UiRect& p, int db, int rise, bool output) {
    int x = p.x + 20;
    int y = p.y + p.h - 47;
    bm_fill_rect(x, y - 30, 386, 60, g_pal.bg_panel);
    char text[32];
    snprintf(text, sizeof(text), "%d dB", db);
    bm_draw_string(x, y, db < 0 ? "-- dB" : text, g_pal.secondary, g_pal.bg_panel,
                   BM_FONT_40, BM_ALIGN_MID_LEFT);
    snprintf(text, sizeof(text), "Rise  +%d dB", rise);
    const char* label = output ? "Audio output" : (db < 0 ? "No input" : text);
    bm_draw_string(x + 166, y, label, g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
    tab5_fb_mark_dirty(x, y - 30, 386, 60);
}

static void draw_panels(const EvpLayout& l) {
    const auto& p = l.display;
    const auto& r = l.recorder;
    ui_draw_panel(p, g_pal.secondary);
    ui_trace_icon(TraceIcon::Mic, p.x + 34, p.y + 32, g_pal.secondary, g_pal.bg_panel);
    bm_draw_string(p.x + 60, p.y + 32, "SOUND SPECTRUM", g_pal.text_primary, g_pal.bg_panel,
                   BM_FONT_24, BM_ALIGN_MID_LEFT);
    bm_draw_string(p.x + p.w - 20, p.y + 32, "0 - 8 kHz", g_pal.text_muted, g_pal.bg_panel,
                   BM_FONT_18, BM_ALIGN_MID_RIGHT);
    ui_draw_inset(l.plot, 5);
    s_wf_wiper_x = 0;
    set_spectrum_colors();
    int y = p.y + p.h - 154;
    bm_draw_string(p.x + 20, y, "High tones at the top", g_pal.text_muted, g_pal.bg_panel,
                   BM_FONT_18, BM_ALIGN_MID_LEFT);
    bm_draw_string(p.x + p.w - 163, y, "Soft", g_pal.text_muted, g_pal.bg_panel,
                   BM_FONT_18, BM_ALIGN_MID_RIGHT);
    for (int i = 0; i < 80; ++i) bm_vline(p.x + p.w - 150 + i, y - 6, 12, s_spectrum[i * 255 / 79]);
    bm_draw_string(p.x + p.w - 20, y, "Loud", g_pal.text_muted, g_pal.bg_panel,
                   BM_FONT_18, BM_ALIGN_MID_RIGHT);
    bm_draw_string(p.x + 20, y + 42, "Left", g_pal.text_primary, g_pal.bg_panel,
                   BM_FONT_18, BM_ALIGN_MID_LEFT);
    bm_draw_string(p.x + p.w - 20, y + 42, "Right", g_pal.text_primary, g_pal.bg_panel,
                   BM_FONT_18, BM_ALIGN_MID_RIGHT);
    bm_hline(p.x + 20, y + 74, p.w - 40, g_pal.line);
    ui_draw_panel(r, g_pal.primary);
    bm_draw_string(r.x + 20, r.y + 32, "EVP RECORDER", g_pal.text_primary, g_pal.bg_panel,
                   BM_FONT_24, BM_ALIGN_MID_LEFT);
}

void ui_evp_update(const tab5_touch_state_t* touch, float, bool full_redraw) {
    const EvpLayout l = get_evp_layout();
    const auto* aud = tab5_audio_get_state();
    const auto* evp = tab5_evp_get_state();
    bool mic = aud && aud->mic_available;
    bool jack = aud && aud->headphones_inserted;
    bool boost = evp && evp->live_hp_monitor;
    bool clip = evp && evp->has_clip;
    auto mode = evp ? evp->mode : TAB5_EVP_IDLE;
    bool recording = mode == TAB5_EVP_RECORDING;
    bool output = (aud && aud->playing_tone) || (mode != TAB5_EVP_IDLE && !recording);

    if (ui_rect_tapped(l.boost, touch) && (boost || jack)) {
        boost = !boost;
        tab5_evp_set_hp_monitor(boost);
    } else if (ui_rect_tapped(l.record, touch)) {
        if (recording) tab5_evp_stop();
        else if (mic) tab5_evp_start_record(5);
    } else if (clip && !recording) {
        for (int i = 0; i < 3; ++i) {
            if (!ui_rect_tapped(l.play[i], touch)) continue;
            if (mode == kPlayModes[i]) tab5_evp_stop();
            else tab5_evp_play(kPlayModes[i]);
            break;
        }
    }

    bool input = mic && !output;
    int db = input ? (int)(aud->mic_db + 0.5f) : -1;
    int rise = input && evp ? (int)(evp->anomaly_db_delta + 0.5f) : 0;
    int balance = input && evp ? (int)(ui_clampf(evp->lr_balance, -1, 1) * 50) : 0;
    int progress = evp ? (int)(100 * ui_clampf(evp->progress_0_1, 0, 1)) : 0;
    unsigned saved = evp ? evp->saved_wav_count : 0;

    static int last_db, last_rise, last_balance, last_progress;
    static bool last_output, last_jack, last_boost, last_mic, last_clip;
    static tab5_evp_mode_t last_mode;
    static unsigned last_saved;
    bool changed = full_redraw || mode != last_mode || clip != last_clip || saved != last_saved;

    if (full_redraw) draw_panels(l);
    if (changed || mic != last_mic) draw_transport(l, mode, clip, mic);
    if (changed) draw_clip(l.recorder, evp, mode);
    if (changed || last_progress != progress) draw_progress(l.recorder, progress, recording);
    if (full_redraw || saved != last_saved) {
        int x = l.recorder.x + l.recorder.w - 20;
        int y = l.recorder.y + 32;
        char label[32];
        snprintf(label, sizeof(label), "%u saved", saved);
        bm_fill_rect(x - 176, y - 18, 176, 36, g_pal.bg_panel);
        bm_draw_string(x, y, label, g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        tab5_fb_mark_dirty(x - 176, y - 18, 176, 36);
    }
    if (full_redraw || jack != last_jack || boost != last_boost) {
        const char* label = boost ? "Headphone boost on" : "Headphone boost off";
        if (jack || boost) ui_draw_pill(l.boost, label, g_pal.primary, boost);
        else ui_draw_button(l.boost, "Plug in headphones for boost", g_pal.bg_track, g_pal.text_muted);
        ui_mark_rect_dirty(l.boost);
        int x = l.display.x + l.display.w - 20;
        int y = l.display.y + l.display.h - 47;
        bm_fill_rect(x - 180, y - 20, 180, 40, g_pal.bg_panel);
        bm_draw_string(x, y, jack ? "Headphones" : "Speaker", g_pal.text_primary,
                       g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        tab5_fb_mark_dirty(x - 180, y - 20, 180, 40);
    }
    if (full_redraw || balance != last_balance || output != last_output || mic != last_mic) {
        draw_balance(l.display, balance, input);
    }
    if (full_redraw || db != last_db || rise != last_rise || output != last_output) {
        draw_sound(l.display, db, rise, output);
    }
    last_db = db;
    last_rise = rise;
    last_balance = balance;
    last_progress = progress;
    last_output = output;
    last_jack = jack;
    last_boost = boost;
    last_mic = mic;
    last_clip = clip;
    last_mode = mode;
    last_saved = saved;
    if (aud && (input || output)) step_waterfall_wiper(l.plot, aud);
}
