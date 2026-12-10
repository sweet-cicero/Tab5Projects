/**
 * @file ui_home.cpp
 * @brief Screen 1 (`PKE HUB` / `TAB5_SCREEN_HOME`): 60 FPS Auto-Rotating Ghostbuster PKE Hub
 *        - Landscape (`1280x720`): Wide Tactical Console (K-II + Spirit-Box + 5 Tool Cards)
 *        - Portrait (`720x1280`): Classic Handheld Vertical PKE Tricorder (Full-Width K-II 5-LED Bar,
 *          Spirit-Box Scanner & Mystery Word Log, and 2x3 Big Thumb Cards)!
 */

#include "ui_common.h"

static bool     s_geiger_enabled = true;
static bool     s_spirit_box_on  = false;
static uint32_t s_next_geiger_ms = 0;
static uint32_t s_next_sweep_ms  = 0;
static uint32_t s_last_word_ms   = 0;
static float    s_fm_freq_mhz    = 88.1f;

static constexpr int kWordLogSlots = 4;
static const char* kMysteryWords[10] = {
    "HELLO", "UPSTAIRS", "COLD SPOT", "FOOTSTEPS", "ATTIC",
    "BEHIND YOU", "LISTEN", "FRIENDLY GHOST", "CREAK", "FLASHLIGHT"
};

static int      s_word_log[kWordLogSlots] = { 0, 6, 2, -1 };
static uint32_t s_word_rng                = 0x6057BEEFu;
static bool     s_word_log_dirty          = true;

static int      s_drawn_kii_lvl    = -1;
static int      s_drawn_pke_int    = -1;
static int      s_drawn_mg_int     = -1;
static int      s_drawn_emf_mode   = -1;
static int      s_drawn_port_mode  = -1;
static int      s_drawn_ev_total   = -1;
static int      s_prev_held_card   = -1;
static uint32_t s_last_card_ms     = 0;

struct HomeLayout {
    UiRect kii_panel;
    int16_t led_x0, led_y, led_w, led_h, led_step;
    UiRect kii_readout;
    UiRect geiger_btn;
    UiRect spike_btn;
    UiRect night_btn;
    UiRect base_btn;
    UiRect ev_badge;

    UiRect spirit_panel;
    UiRect spirit_btn;
    UiRect spirit_ping;
    UiRect fm_dial;
    UiRect word_log;
};

static HomeLayout get_home_layout(bool port) {
    if (!port) {
        return HomeLayout{
            { 18,  88,  724, 288 },
            34, 132, 130, 90, 140,
            { 34,  232, 330, 70 },
            { 380, 240, 170, 56 },
            { 558, 240, 168, 56 },
            { 34,  308, 224, 54 },
            { 268, 308, 224, 54 },
            { 502, 308, 224, 54 },

            { 754, 88,  508, 288 },
            { 930, 100, 164, 50 },
            { 1102,100, 146, 50 },
            { 770, 160, 476, 36 },
            { 770, 204, 476, 158 }
        };
    }
    /* Portrait 720x1280 Handheld Vertical PKE Tricorder */
    return HomeLayout{
        { 16,  86,  688, 296 },
        32, 130, 122, 92, 133,
        { 32,  232, 318, 68 },
        { 362, 236, 158, 58 },
        { 530, 236, 158, 58 },
        { 32,  312, 210, 54 },
        { 255, 312, 210, 54 },
        { 478, 312, 210, 54 },

        { 16,  394, 688, 250 },
        { 348, 406, 168, 48 },
        { 526, 406, 162, 48 },
        { 32,  464, 656, 36 },
        { 32,  508, 656, 124 }
    };
}

struct GhostToolCard {
    Tab5ScreenId target;
    const char*  title;
    const char*  line1;
    const char*  line2;
    uint16_t     accent_green;
};

static const GhostToolCard kToolCards[6] = {
    { TAB5_SCREEN_EVP,    "EVP LAB",      "Waterfall voiceprint,", "L/R compass & reverse!", KII_LED_1_GREEN  },
    { TAB5_SCREEN_SEISMO, "MUSIC BOX",    "Footstep seismograph",  "& haunted chime trap!",  KII_LED_2_LIME   },
    { TAB5_SCREEN_CAMERA, "TRAP CAM",     "63x night-glow motion", "trap & cold-spot cam!",  KII_LED_3_YELLOW },
    { TAB5_SCREEN_RF,     "RF & DRAIN",   "2.4 GHz shadow radar",  "& battery drain watch!", KII_LED_4_ORANGE },
    { TAB5_SCREEN_GROVE,  "PORT A GEAR",  "Snap-in EMF, thermal",  "& 4m laser tripwire!",   KII_LED_5_RED    },
    { TAB5_SCREEN_CAMERA, "EVIDENCE LOG", "View captured night",   "trap photos & clips!",   KII_LED_3_YELLOW }
};

static inline int num_tool_cards(bool port) {
    return port ? 6 : 5;
}

static UiRect tool_card_rect(int idx, bool port) {
    if (!port) {
        return UiRect{ (int16_t)(18 + idx * (236 + 16)), 390, 236, 318 };
    }
    /* Portrait: 2 cols x 3 rows inside y = 656..1182 (each 336 x 166, gapX=16, gapY=12) */
    int col = idx % 2;
    int row = idx / 2;
    return UiRect{
        (int16_t)(16 + col * (336 + 16)),
        (int16_t)(656 + row * (166 + 12)),
        336,
        166
    };
}

static UiRect tool_pill_rect(const UiRect& r, bool port) {
    if (!port) {
        return UiRect{ (int16_t)(r.x + 12), (int16_t)(r.y + 158), (int16_t)(r.w - 24), 40 };
    }
    return UiRect{ (int16_t)(r.x + 14), (int16_t)(r.y + 110), 178, 42 };
}

static void push_mystery_word(void) {
    s_word_rng = s_word_rng * 1664525u + 1013904223u;
    int pick = (int)((s_word_rng >> 16) % 10u);
    if (pick == s_word_log[0]) pick = (pick + 3) % 10;
    for (int i = kWordLogSlots - 1; i > 0; --i) {
        s_word_log[i] = s_word_log[i - 1];
    }
    s_word_log[0]    = pick;
    s_word_log_dirty = true;
}

static void draw_kii_leds(const HomeLayout& L, int active_lvl) {
    static const uint16_t kCols[5] = {
        KII_LED_1_GREEN, KII_LED_2_LIME, KII_LED_3_YELLOW, KII_LED_4_ORANGE, KII_LED_5_RED
    };
    static const char* kTags[5] = {
        "1 SAFE", "2 LOW", "3 ACTIVE", "4 HIGH", "5 SPIKE!"
    };

    for (int i = 0; i < 5; ++i) {
        int16_t lx = (int16_t)(L.led_x0 + i * L.led_step);
        int16_t ly = L.led_y;
        bool lit = (active_lvl >= (i + 1));
        uint16_t c    = kCols[i];
        uint16_t fill = lit ? c : bm_blend565(c, g_pal.bg_inset, 28);

        bm_fill_round_rect(lx, ly, L.led_w, L.led_h, 12, fill);
        bm_stroke_round_rect2(lx, ly, L.led_w, L.led_h, 12, lit ? UI_WHITE : bm_blend565(c, g_pal.line, 110));
        if (lit) {
            bm_fill_round_rect(lx + 14, ly + 10, L.led_w - 28, 10, 4, UI_WHITE);
        }
        bm_draw_string(lx + L.led_w / 2, ly + L.led_h - 22, kTags[i],
                       lit ? g_pal.text_dark : g_pal.text_muted,
                       fill, BM_FONT_14, BM_ALIGN_MID_CENTER);
    }
    tab5_fb_mark_dirty(L.led_x0 - 2, L.led_y - 2, L.led_step * 4 + L.led_w + 4, L.led_h + 4);
}

static void draw_kii_readout(const UiRect& box, int pke_int, int mg_int, int active_lvl, int emf_mode) {
    /* emf_mode: 0 = Port A unplugged & Sim OFF (100% real onboard RF+VIB+MIC),
     *           1 = Bench Sim / Test Spike EMF active,
     *           2 = Live Port A Magnetometer connected */
    ui_draw_inset(box, 10);
    uint16_t vcol = (active_lvl >= 5) ? KII_LED_5_RED :
                    (active_lvl >= 3) ? KII_LED_3_YELLOW : g_pal.primary;

    char pbuf[24];
    snprintf(pbuf, sizeof(pbuf), "PKE %02d", pke_int);
    bm_draw_string(box.x + 12, box.y + box.h / 2, pbuf,
                   vcol, g_pal.bg_inset, BM_FONT_40, BM_ALIGN_MID_LEFT);

    if (emf_mode == 0) {
        bm_draw_string(box.x + box.w - 12, box.y + 22, "RF+VIB+MIC",
                       g_pal.secondary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_RIGHT);
        bm_draw_string(box.x + box.w - 12, box.y + box.h - 18,
                       (active_lvl >= 4) ? "REAL SPIKE!" : "NO EMF PROBE",
                       (active_lvl >= 4) ? g_pal.alert : g_pal.text_muted,
                       g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    } else {
        char mbuf[28];
        snprintf(mbuf, sizeof(mbuf), "%d.%d mG", mg_int / 10, abs(mg_int % 10));
        bm_draw_string(box.x + box.w - 12, box.y + 22, mbuf,
                       g_pal.amber, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        bm_draw_string(box.x + box.w - 12, box.y + box.h - 18,
                       (active_lvl >= 4) ? "EMF SPIKE!" : ((emf_mode == 2) ? "PORT A EMF" : "SIM EMF"),
                       (active_lvl >= 4) ? g_pal.alert : g_pal.text_muted,
                       g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    }
    ui_mark_rect_dirty(box);
}

static void draw_evidence_badge(const UiRect& box, int total_ev) {
    ui_draw_inset(box, 10);
    char ebuf[36];
    snprintf(ebuf, sizeof(ebuf), "EVIDENCE: %d", total_ev);
    bm_draw_string(box.x + box.w / 2, box.y + box.h / 2,
                   ebuf, g_pal.amber, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
    ui_mark_rect_dirty(box);
}

static void draw_fm_dial(const UiRect& box) {
    ui_draw_inset(box, 8);
    char fbuf[36];
    snprintf(fbuf, sizeof(fbuf), s_spirit_box_on ? "SWEEP %.1f MHz" : "RADIO STANDBY", s_fm_freq_mhz);
    bm_draw_string(box.x + 12, box.y + 18, fbuf,
                   s_spirit_box_on ? g_pal.primary : g_pal.text_muted,
                   g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_LEFT);

    int16_t track_x = box.x + 176;
    int16_t track_w = box.w - 190;
    bm_fill_round_rect(track_x, box.y + 11, track_w, 14, 6, g_pal.bg_track);
    float norm = ui_clampf((s_fm_freq_mhz - 87.5f) / 20.5f, 0.0f, 1.0f);
    int16_t cx = track_x + 8 + (int16_t)(norm * (float)(track_w - 16));
    bm_fill_round_rect(cx - 8, box.y + 8, 16, 20, 4, s_spirit_box_on ? g_pal.amber : g_pal.text_muted);
    ui_mark_rect_dirty(box);
}

static void draw_word_log(const UiRect& box) {
    ui_draw_inset(box, 10);
    bm_draw_string(box.x + 14, box.y + 10, "OVILUS SPIRIT WORD LOG:",
                   g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    const char* latest = (s_word_log[0] >= 0) ? kMysteryWords[s_word_log[0] % 10] : "---";
    bm_draw_string(box.x + 14, box.y + 34, latest,
                   g_pal.primary, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_TOP_LEFT);

    int16_t sep_y = box.y + box.h - 38;
    bm_hline(box.x + 12, sep_y, box.w - 24, g_pal.line);
    int16_t col_step = (box.w - 28) / 3;
    for (int i = 1; i < kWordLogSlots; ++i) {
        if (s_word_log[i] < 0) continue;
        char hbuf[32];
        snprintf(hbuf, sizeof(hbuf), "- %s", kMysteryWords[s_word_log[i] % 10]);
        bm_draw_string(box.x + 14 + ((i - 1) * col_step), sep_y + 12, hbuf,
                       g_pal.text_muted, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    }
    ui_mark_rect_dirty(box);
}

static void draw_tool_live_pill(int idx, const UiRect& pb, int ev_total) {
    const tab5_audio_state_t*       aud = tab5_audio_get_state();
    const tab5_ghost_sensors_t*     gs  = tab5_ghost_get_sensors();
    const tab5_grove_ghost_state_t* gr  = tab5_grove_ghost_get_state();

    ui_draw_inset(pb, 8);
    char buf[40];
    switch (idx) {
        case 0: snprintf(buf, sizeof(buf), "Mic: %.0f dB", aud ? aud->mic_db : 36.0f); break;
        case 1: snprintf(buf, sizeof(buf), "Tremor: %.0f mg", gs ? gs->vibration_mg : 4.0f); break;
        case 2: snprintf(buf, sizeof(buf), "Motion: %.0f%%", tab5_camera_get_motion_score()); break;
        case 3: snprintf(buf, sizeof(buf), "RF: %.1f dB", gs ? gs->rf_disturbance_db : 0.8f); break;
        case 4:
            snprintf(buf, sizeof(buf),
                     (gr && gr->live_hw_connected) ? "PORT A: LIVE" :
                     ((gr && gr->sim_enabled) ? "BENCH SIM: ON" : "PORT A: EMPTY"));
            break;
        default:snprintf(buf, sizeof(buf), "%d Saved Items", ev_total); break;
    }
    bm_draw_string(pb.x + pb.w / 2, pb.y + pb.h / 2, buf,
                   g_pal.primary, g_pal.bg_inset, BM_FONT_14, BM_ALIGN_MID_CENTER);
}

static void draw_tool_card(int idx, bool port, bool held, int ev_total) {
    const GhostToolCard& c = kToolCards[idx];
    UiRect r = tool_card_rect(idx, port);
    uint16_t acc = ui_is_night_red() ? g_pal.primary : c.accent_green;
    uint16_t bg  = held ? g_pal.bg_elevated : g_pal.bg_panel;

    ui_draw_panel(r, acc, held, 14);
    bm_draw_string(r.x + 14, r.y + 14, c.title, g_pal.text_primary, bg, BM_FONT_18, BM_ALIGN_TOP_LEFT);
    bm_draw_string(r.x + 14, r.y + (port ? 46 : 60), c.line1, g_pal.text_muted, bg, BM_FONT_14, BM_ALIGN_TOP_LEFT);
    bm_draw_string(r.x + 14, r.y + (port ? 66 : 82), c.line2, g_pal.text_muted, bg, BM_FONT_14, BM_ALIGN_TOP_LEFT);

    draw_tool_live_pill(idx, tool_pill_rect(r, port), ev_total);

    UiRect open_btn = port
        ? UiRect{ (int16_t)(r.x + 202), (int16_t)(r.y + 108), 120, 46 }
        : UiRect{ (int16_t)(r.x + 14),  (int16_t)(r.y + r.h - 66), (int16_t)(r.w - 28), 50 };
    ui_draw_button(open_btn, "OPEN ->", acc, g_pal.text_dark, held, BM_FONT_18, 11);
}

void ui_home_init(void) {
    s_geiger_enabled = true;
    s_spirit_box_on  = false;
    s_next_geiger_ms = 0;
    s_next_sweep_ms  = 0;
    s_last_word_ms   = 0;
    s_fm_freq_mhz    = 88.1f;
    s_word_log_dirty = true;
    s_drawn_kii_lvl   = -1;
    s_drawn_pke_int   = -1;
    s_drawn_mg_int    = -1;
    s_drawn_emf_mode  = -1;
    s_drawn_port_mode = -1;
    s_drawn_ev_total  = -1;
    s_prev_held_card  = -1;
}

void ui_home_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    const bool                      port = ui_is_portrait();
    const HomeLayout                L    = get_home_layout(port);
    const tab5_ghost_sensors_t*     gs   = tab5_ghost_get_sensors();
    const tab5_grove_ghost_state_t* gr   = tab5_grove_ghost_get_state();
    const tab5_evp_state_t*         evp  = tab5_evp_get_state();
    uint32_t now = tab5_hal_millis();

    bool geiger_toggled = false;
    if (ui_rect_tapped(L.geiger_btn, touch, 6)) {
        s_geiger_enabled = !s_geiger_enabled;
        geiger_toggled   = true;
        if (s_geiger_enabled) tab5_ghost_play_geiger_click(2);
    }
    if (ui_rect_tapped(L.spike_btn, touch, 6)) {
        tab5_grove_ghost_trigger_sim_spike();
        push_mystery_word();
        tab5_ghost_play_spirit_sweep_burst();
    }
    if (ui_rect_tapped(L.night_btn, touch, 6)) {
        ui_toggle_night_red();
        return;
    }
    if (ui_rect_tapped(L.base_btn, touch, 6)) {
        tab5_ghost_lock_baselines();
        tab5_grove_ghost_tare_emf();
        tab5_audio_play_tone(784, 55);
    }

    bool spirit_toggled = false;
    if (ui_rect_tapped(L.spirit_btn, touch, 6)) {
        s_spirit_box_on = !s_spirit_box_on;
        spirit_toggled  = true;
        if (s_spirit_box_on) tab5_ghost_play_spirit_sweep_burst();
    }
    if (ui_rect_tapped(L.spirit_ping, touch, 6)) {
        push_mystery_word();
        tab5_ghost_play_spirit_sweep_burst();
    }

    const int ncards = num_tool_cards(port);
    int held_card = -1;
    for (int i = 0; i < ncards; ++i) {
        UiRect cr = tool_card_rect(i, port);
        if (ui_rect_tapped(cr, touch, 4)) {
            ui_navigate(kToolCards[i].target, true);
            return;
        }
        if (ui_rect_held(cr, touch, nullptr, nullptr, 2)) {
            held_card = i;
        }
    }

    int kii_lvl = gs ? (int)gs->kii_level_0_5 : 1;
    if (kii_lvl < 1) kii_lvl = 1;
    if (kii_lvl > 5) kii_lvl = 5;
    int   pke_int   = gs ? (int)(gs->pke_index_0_100 + 0.5f) : 8;
    int   emf_mode  = (gr && gr->live_hw_connected) ? 2 :
                      ((gr && (gr->sim_enabled || gr->emf_delta_mg > 0.05f)) ? 1 : 0);
    int   port_mode = (gr && gr->live_hw_connected) ? 2 : ((gr && gr->sim_enabled) ? 1 : 0);
    float mg_val    = (emf_mode > 0 && gr) ? gr->emf_delta_mg : 0.0f;
    int   mg_int    = (int)(mg_val * 10.0f);

    if (s_geiger_enabled && now >= s_next_geiger_ms) {
        static const uint32_t kGeigerPeriods[6] = { 1200, 1100, 560, 310, 175, 95 };
        tab5_ghost_play_geiger_click((uint8_t)kii_lvl);
        s_next_geiger_ms = now + kGeigerPeriods[kii_lvl];
    }

    bool dial_moved = false;
    if (s_spirit_box_on) {
        s_fm_freq_mhz += dt_sec * 16.5f;
        if (s_fm_freq_mhz > 108.0f) s_fm_freq_mhz = 87.5f;
        dial_moved = true;
        if (now >= s_next_sweep_ms) {
            tab5_ghost_play_spirit_sweep_burst();
            s_next_sweep_ms = now + 420u;
        }
        if (kii_lvl >= 3 && (now - s_last_word_ms) >= 1800u) {
            s_last_word_ms = now;
            push_mystery_word();
        }
    }

    int ev_total = (int)tab5_camera_get_evidence_count() +
                   (int)(evp ? evp->saved_wav_count : 0u) +
                   (int)(gr ? gr->tripwire_breach_count : 0u);

    if (full_redraw) {
        ui_draw_panel(L.kii_panel, g_pal.primary);
        bm_draw_string(L.kii_panel.x + 16, L.kii_panel.y + 14,
                       port ? "HANDHELD K-II PKE & EMF METER" : "K-II PKE & EMF ANOMALY METER",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        draw_kii_leds(L, kii_lvl);
        draw_kii_readout(L.kii_readout, pke_int, mg_int, kii_lvl, emf_mode);

        ui_draw_pill(L.geiger_btn, s_geiger_enabled ? "GEIGER: ON" : "GEIGER: OFF",
                     g_pal.primary, s_geiger_enabled, BM_FONT_18, 12);
        ui_draw_button(L.spike_btn, "TEST SPIKE!", KII_LED_5_RED, UI_WHITE, false, BM_FONT_18, 12);
        ui_draw_pill(L.night_btn, ui_is_night_red() ? "NIGHT RED: ON" : "NIGHT RED: OFF",
                     KII_LED_5_RED, ui_is_night_red(), BM_FONT_14, 11);
        ui_draw_pill(L.base_btn, "ZERO BASELINE", g_pal.secondary, false, BM_FONT_14, 11);
        draw_evidence_badge(L.ev_badge, ev_total);

        ui_draw_panel(L.spirit_panel, g_pal.amber);
        bm_draw_string(L.spirit_panel.x + 16, L.spirit_panel.y + 16, "SPIRIT BOX SCANNER",
                       g_pal.text_primary, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_TOP_LEFT);
        ui_draw_pill(L.spirit_btn, s_spirit_box_on ? "SWEEP: ON" : "SWEEP: OFF",
                     g_pal.amber, s_spirit_box_on, BM_FONT_18, 11);
        ui_draw_button(L.spirit_ping, "SCAN WORD!", g_pal.primary, g_pal.text_dark, false, BM_FONT_14, 11);
        draw_fm_dial(L.fm_dial);
        draw_word_log(L.word_log);

        for (int i = 0; i < ncards; ++i) {
            draw_tool_card(i, port, held_card == i, ev_total);
        }

        s_drawn_kii_lvl   = kii_lvl;
        s_drawn_pke_int   = pke_int;
        s_drawn_mg_int    = mg_int;
        s_drawn_emf_mode  = emf_mode;
        s_drawn_port_mode = port_mode;
        s_drawn_ev_total  = ev_total;
        s_prev_held_card = held_card;
        s_word_log_dirty = false;
        s_last_card_ms   = now;
        return;
    }

    if (geiger_toggled) {
        ui_draw_pill(L.geiger_btn, s_geiger_enabled ? "GEIGER: ON" : "GEIGER: OFF",
                     g_pal.primary, s_geiger_enabled, BM_FONT_18, 12);
        ui_mark_rect_dirty(L.geiger_btn);
    }
    if (spirit_toggled) {
        ui_draw_pill(L.spirit_btn, s_spirit_box_on ? "SWEEP: ON" : "SWEEP: OFF",
                     g_pal.amber, s_spirit_box_on, BM_FONT_18, 11);
        ui_mark_rect_dirty(L.spirit_btn);
        draw_fm_dial(L.fm_dial);
    }
    if (kii_lvl != s_drawn_kii_lvl) {
        s_drawn_kii_lvl = kii_lvl;
        draw_kii_leds(L, kii_lvl);
    }
    if (pke_int != s_drawn_pke_int || emf_mode != s_drawn_emf_mode ||
        (emf_mode > 0 && abs(mg_int - s_drawn_mg_int) >= 2)) {
        s_drawn_pke_int  = pke_int;
        s_drawn_mg_int   = mg_int;
        s_drawn_emf_mode = emf_mode;
        draw_kii_readout(L.kii_readout, pke_int, mg_int, kii_lvl, emf_mode);
    }
    if (port_mode != s_drawn_port_mode) {
        s_drawn_port_mode = port_mode;
        UiRect pb = tool_pill_rect(tool_card_rect(4, port), port);
        draw_tool_live_pill(4, pb, ev_total);
        ui_mark_rect_dirty(pb);
    }
    if (ev_total != s_drawn_ev_total) {
        s_drawn_ev_total = ev_total;
        draw_evidence_badge(L.ev_badge, ev_total);
    }
    if (dial_moved) {
        draw_fm_dial(L.fm_dial);
    }
    if (s_word_log_dirty) {
        s_word_log_dirty = false;
        draw_word_log(L.word_log);
    }
    if (held_card != s_prev_held_card) {
        int old_c = s_prev_held_card;
        s_prev_held_card = held_card;
        if (old_c >= 0 && old_c < ncards) {
            draw_tool_card(old_c, port, false, ev_total);
            ui_mark_rect_dirty(tool_card_rect(old_c, port));
        }
        if (held_card >= 0 && held_card < ncards) {
            draw_tool_card(held_card, port, true, ev_total);
            ui_mark_rect_dirty(tool_card_rect(held_card, port));
        }
    }
    if (now - s_last_card_ms >= 350u) {
        s_last_card_ms = now;
        for (int i = 0; i < ncards; ++i) {
            UiRect pb = tool_pill_rect(tool_card_rect(i, port), port);
            draw_tool_live_pill(i, pb, ev_total);
            ui_mark_rect_dirty(pb);
        }
    }
}
