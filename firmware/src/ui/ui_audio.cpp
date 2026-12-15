/**
 * @file ui_audio.cpp
 * @brief EVP Lab sound spectrum, microphone balance, and saved EVP clip browser/controls.
 */

#include "ui_trace.h"
#include "tab5_capture.h"

static uint16_t s_spectrum[256];
static int16_t s_wf_wiper_x;

struct EvpLayout {
    UiRect display, plot, recorder;
    UiRect clip_box, prev_clip, next_clip;
    UiRect record, play[3], boost;
};

static EvpLayout get_evp_layout() {
    if (ui_is_portrait()) {
        return {
            {16, 96, 688, 524}, {36, 158, 648, 280}, {16, 636, 688, 540},
            {36, 696, 648, 130}, {36, 836, 318, 58}, {366, 836, 318, 58},
            {36, 904, 648, 82},
            {{36, 996, 208, 76}, {256, 996, 208, 76}, {476, 996, 208, 76}},
            {36, 1082, 648, 74}
        };
    }
    return {
        {18, 96, 772, 606}, {38, 158, 732, 362}, {806, 96, 456, 606},
        {826, 156, 416, 146}, {826, 312, 202, 58}, {1040, 312, 202, 58},
        {826, 382, 416, 92},
        {{826, 486, 130, 88}, {968, 486, 132, 88}, {1112, 486, 130, 88}},
        {826, 586, 416, 86}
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

static void draw_transport(const EvpLayout& l, tab5_evp_mode_t mode, bool clip, bool mic,
                           bool sd_busy, bool can_browse) {
    if (can_browse) {
        ui_draw_pill(l.prev_clip, "< Prev clip", g_pal.primary, false);
        ui_draw_pill(l.next_clip, "Next clip >", g_pal.primary, false);
    } else {
        ui_draw_button(l.prev_clip, "< Prev clip", g_pal.bg_track, g_pal.text_muted);
        ui_draw_button(l.next_clip, "Next clip >", g_pal.bg_track, g_pal.text_muted);
    }
    ui_mark_rect_dirty(l.prev_clip);
    ui_mark_rect_dirty(l.next_clip);

    bool recording = mode == TAB5_EVP_RECORDING;
    bool rec_ready = recording || (mic && !sd_busy);
    const char* rec = recording ? "Stop"
                    : sd_busy   ? (capture::active() ? "Capture in progress" : "Card busy")
                    : mic       ? "Record 5 s"
                                : "Mic unavailable";
    ui_draw_button(l.record, rec, recording ? g_pal.alert : (rec_ready ? g_pal.primary : g_pal.bg_track),
                   rec_ready ? g_pal.text_dark : g_pal.text_muted, BM_FONT_24);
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

static void draw_progress(const UiRect& box, int percent, bool recording) {
    int x = box.x + 16;
    int y = box.y + box.h / 2 + 2;
    uint16_t color = recording ? g_pal.alert : g_pal.primary;
    ui_draw_gauge_bar(x, y - 8, box.w - 116, 16, percent / 100.f, color);
    char text[16];
    snprintf(text, sizeof(text), "%d%%", percent);
    bm_fill_rect(box.x + box.w - 94, y - 16, 80, 32, g_pal.bg_inset);
    bm_draw_string(box.x + box.w - 16, y, text, color, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    tab5_fb_mark_dirty(x, y - 16, box.w - 30, 32);
}

static void draw_clip(const UiRect& r, const tab5_evp_state_t* evp, tab5_evp_mode_t mode,
                      int saved_count, int selected_idx, const char* selected_name, int progress) {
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
    } else if (selected_idx >= 0 && evp && evp->has_clip) {
        caption = "Saved clip";
    } else if (evp && evp->has_clip) {
        caption = "Clip ready";
    }

    ui_draw_inset(r, 6);
    bm_draw_string(r.x + 16, r.y + 14, caption, color, g_pal.bg_inset, BM_FONT_24);

    char badge[32] = {};
    uint16_t badge_col = g_pal.text_muted;
    if (selected_idx >= 0 && saved_count > 0) {
        snprintf(badge, sizeof(badge), "Clip %d / %d", selected_idx + 1, saved_count);
        badge_col = g_pal.secondary;
    } else if (evp && evp->has_clip) {
        snprintf(badge, sizeof(badge), "Latest");
        badge_col = g_pal.primary;
    } else if (saved_count > 0) {
        snprintf(badge, sizeof(badge), "%d on card", saved_count);
    }
    if (badge[0]) {
        bm_draw_string(r.x + r.w - 16, r.y + 26, badge, badge_col, g_pal.bg_inset,
                       BM_FONT_18, BM_ALIGN_MID_RIGHT);
    }

    draw_progress(r, progress, mode == TAB5_EVP_RECORDING);

    bool idle = mode == TAB5_EVP_IDLE;
    const char* file = saved_count > 0 ? "Tap Prev clip or Next clip to load." : "Tap Record 5 s to make a clip.";
    if (!idle) {
        file = "Tap Stop to finish.";
    } else if (selected_idx >= 0 && selected_name && selected_name[0]) {
        file = selected_name;
    } else if (evp && evp->has_clip) {
        file = strncmp(evp->last_wav_name, "RAM:", 4) == 0 ? "Clip in memory only" : evp->last_wav_name;
    }
    BmFontId font = bm_text_width(file, BM_FONT_18) < r.w - 32 ? BM_FONT_18 : BM_FONT_14;
    bm_draw_string(r.x + 16, r.y + r.h - 23, file, g_pal.text_primary, g_pal.bg_inset,
                   font, BM_ALIGN_MID_LEFT);
    ui_mark_rect_dirty(r);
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
    const bool sd_busy = capture::active() || capture::status().loading;
    bool mic = aud && aud->mic_available;
    bool jack = aud && aud->headphones_inserted;
    bool boost = evp && evp->live_hp_monitor;
    bool clip = evp && evp->has_clip;
    auto mode = evp ? evp->mode : TAB5_EVP_IDLE;
    bool recording = mode == TAB5_EVP_RECORDING;
    int saved_count = tab5_evp_saved_count();
    int selected_idx = tab5_evp_selected_index();
    bool can_browse = saved_count > 0 && !recording && !sd_busy;

    if (ui_rect_tapped(l.boost, touch) && (boost || jack)) {
        boost = !boost;
        tab5_evp_set_hp_monitor(boost);
    } else if (can_browse && ui_rect_tapped(l.prev_clip, touch)) {
        if (mode != TAB5_EVP_IDLE) tab5_evp_stop();
        int target = (selected_idx <= 0) ? (saved_count - 1) : (selected_idx - 1);
        if (tab5_evp_select_saved(target)) tab5_audio_play_sfx(TAB5_SFX_CLICK);
    } else if (can_browse && ui_rect_tapped(l.next_clip, touch)) {
        if (mode != TAB5_EVP_IDLE) tab5_evp_stop();
        int target = (selected_idx < 0 || selected_idx + 1 >= saved_count) ? 0 : (selected_idx + 1);
        if (tab5_evp_select_saved(target)) tab5_audio_play_sfx(TAB5_SFX_CLICK);
    } else if (ui_rect_tapped(l.record, touch)) {
        if (recording) tab5_evp_stop();
        else if (mic && !sd_busy) tab5_evp_start_record(5);
    } else if (clip && !recording) {
        for (int i = 0; i < 3; ++i) {
            if (!ui_rect_tapped(l.play[i], touch)) continue;
            if (mode == kPlayModes[i]) tab5_evp_stop();
            else tab5_evp_play(kPlayModes[i]);
            break;
        }
    }

    evp = tab5_evp_get_state();
    clip = evp && evp->has_clip;
    mode = evp ? evp->mode : TAB5_EVP_IDLE;
    recording = mode == TAB5_EVP_RECORDING;
    saved_count = tab5_evp_saved_count();
    selected_idx = tab5_evp_selected_index();
    can_browse = saved_count > 0 && !recording && !sd_busy;
    bool output = (aud && aud->playing_tone) || (mode != TAB5_EVP_IDLE && !recording);

    char selected_name[40] = {};
    if (selected_idx >= 0 && !tab5_evp_saved_name(selected_idx, selected_name) && evp) {
        strncpy(selected_name, evp->last_wav_name, sizeof(selected_name) - 1);
    } else if (selected_idx < 0 && evp) {
        strncpy(selected_name, evp->last_wav_name, sizeof(selected_name) - 1);
    }

    bool input = mic && !output;
    int db = input ? (int)(aud->mic_db + 0.5f) : -1;
    int rise = input && evp ? (int)(evp->anomaly_db_delta + 0.5f) : 0;
    int balance = input && evp ? (int)(ui_clampf(evp->lr_balance, -1, 1) * 50) : 0;
    int progress = evp ? (int)(100 * ui_clampf(evp->progress_0_1, 0, 1)) : 0;
    unsigned saved = saved_count > 0 ? (unsigned)saved_count : (evp ? evp->saved_wav_count : 0u);

    static int last_db, last_rise, last_balance, last_progress, last_saved_count = -1, last_selected_idx = -2;
    static bool last_output, last_jack, last_boost, last_mic, last_clip, last_sd_busy, last_can_browse;
    static tab5_evp_mode_t last_mode;
    static unsigned last_saved;
    static char last_name[40];
    bool changed = full_redraw || mode != last_mode || clip != last_clip || saved != last_saved ||
                   saved_count != last_saved_count || selected_idx != last_selected_idx ||
                   sd_busy != last_sd_busy || strcmp(selected_name, last_name) != 0;

    if (full_redraw) draw_panels(l);
    if (changed || mic != last_mic || can_browse != last_can_browse) {
        draw_transport(l, mode, clip, mic, sd_busy, can_browse);
    }
    if (changed) {
        draw_clip(l.clip_box, evp, mode, saved_count, selected_idx, selected_name, progress);
    } else if (last_progress != progress) {
        draw_progress(l.clip_box, progress, recording);
    }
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
    last_saved_count = saved_count;
    last_selected_idx = selected_idx;
    last_sd_busy = sd_busy;
    last_can_browse = can_browse;
    strcpy(last_name, selected_name);
    if (aud && (input || output)) step_waterfall_wiper(l.plot, aud);
}
