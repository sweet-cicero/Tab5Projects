/** @file ui_hardware.cpp
 * Port A shows readings from the selected sensor or from Bench sim.
 */

#include "ui_common.h"
#include "ui_temperature.h"

namespace {
/* Landscape (1280x720) Geometry */
static const UiRect kLandStatusBadge = { 464,  84,  384, 52  };
static const UiRect kLandSimBtn      = { 856,  84,  204, 52  };
static const UiRect kLandSpikeBtn    = { 1068, 84,  194, 52  };
static const UiRect kLandModTabs[3]  = {
    { 18,  146, 404, 58 },
    { 438, 146, 404, 58 },
    { 858, 146, 404, 58 }
};
static const UiRect kLandWorkPanel   = { 18,   216, 1244,492 };

static const UiRect kLandEmfAxes     = { 40,   274, 560, 324 };
static const UiRect kLandEmfTareBtn  = { 40,   614, 560, 72  };
static const UiRect kLandEmfKiiBox   = { 624,  274, 614, 412 };
static const UiRect kLandEmfMgRect   = { 640,  318, 360, 68  };

static const UiRect kLandThermGrid   = { 40,   270, 520, 392 }; /* 512x384 inner (16x16 cell) */
static const UiRect kLandThermInfo   = { 584,  270, 654, 256 };
static const UiRect kLandOverlayBtn  = { 584,  542, 416, 64  };
static const UiRect kLandGoCamBtn    = { 1014, 542, 224, 64  };

static const UiRect kLandLaserBeam   = { 40,   274, 1198,186 };
static const UiRect kLandLaserStat   = { 40,   476, 740, 210 };
static const UiRect kLandTripArmBtn  = { 800,  476, 438, 120 };
static const UiRect kLandTripNote    = { 800,  610, 438, 76  };

/* Portrait shows all three sensors at the same time. */
static const UiRect kPortSimBtn      = { 316,  84,  198, 52  };
static const UiRect kPortSpikeBtn    = { 522,  84,  182, 52  };
static const UiRect kPortStatusBadge = { 16,   142, 688, 38  };

static const UiRect kPortEmfPanel    = { 16,   186, 688, 324 };
static const UiRect kPortEmfAxes     = { 32,   228, 322, 214 };
static const UiRect kPortEmfTareBtn  = { 32,   450, 322, 48  };
static const UiRect kPortEmfKiiBox   = { 366,  228, 322, 270 };
static const UiRect kPortEmfMgRect   = { 378,  236, 298, 60  };

static const UiRect kPortThermPanel  = { 16,   518, 688, 328 };
static const UiRect kPortThermGrid   = { 32,   560, 328, 248 }; /* 320x240 inner (10x10 cell) */
static const UiRect kPortThermInfo   = { 372,  560, 316, 152 };
static const UiRect kPortOverlayBtn  = { 372,  720, 316, 52  };
static const UiRect kPortGoCamBtn    = { 372,  780, 316, 52  };

static const UiRect kPortTripPanel   = { 16,   854, 688, 328 };
static const UiRect kPortLaserBeam   = { 32,   896, 656, 120 };
static const UiRect kPortLaserStat   = { 32,   1024,376, 146 };
static const UiRect kPortTripArmBtn  = { 420,  1024,268, 146 };

constexpr const char* kNames[] = {"EMF meter", "Thermal sensor", "Tripwire"};

struct PortState {
    tab5_grove_module_t selected;
    bool sim, overlay, gridValid, armed, crossed, canArm, sdBusy;
    uint8_t mask;
    uint32_t sampleTime, thermalTime;
    int field[4], level, change;
    unsigned distance, count;
};

PortState state;

void text(int x, int y, const char* value, uint16_t color, BmFontId font = BM_FONT_18,
          BmTextAlign align = BM_ALIGN_MID_LEFT, bool inset = true) {
    bm_draw_string(x, y, value, color, inset ? g_pal.bg_inset : g_pal.bg_panel, font, align);
}

void action(const UiRect& area, const char* label, bool enabled, bool armed = false) {
    ui_draw_button(area, label, enabled ? (armed ? g_pal.amber : g_pal.primary) : g_pal.bg_track,
                   enabled ? g_pal.text_dark : g_pal.text_muted, BM_FONT_18, 6);
    ui_mark_rect_dirty(area);
}

void controls(bool portrait) {
    const UiRect& badge = portrait ? kPortStatusBadge : kLandStatusBadge;
    const UiRect& sim = portrait ? kPortSimBtn : kLandSimBtn;
    const UiRect& spike = portrait ? kPortSpikeBtn : kLandSpikeBtn;
    ui_draw_inset(badge);
    const char* source = state.sim ? (portrait ? "Bench sim preview (try optional add-ons!)" : "Port A: Bench sim preview")
                       : state.mask ? "Optional sensor connected"
                       : (portrait ? "Optional Port A empty (no add-on needed — tap Bench sim!)"
                                   : "Optional Port A empty");
    const BmFontId badgeFont = bm_text_width(source, BM_FONT_18) <= badge.w - 20 ? BM_FONT_18 : BM_FONT_14;
    text(badge.x + badge.w / 2, badge.y + badge.h / 2, source,
         state.sim ? g_pal.amber : (state.mask ? g_pal.secondary : g_pal.text_primary),
         badgeFont, BM_ALIGN_MID_CENTER);
    ui_draw_pill(sim, "Bench sim", g_pal.amber, state.sim);
    action(spike, "Test spike", state.sim);
    ui_mark_rect_dirty(sim);
    ui_mark_rect_dirty(badge);
    if (!portrait) {
        for (int i = 0; i < 3; ++i) {
            ui_draw_pill(kLandModTabs[i], kNames[i], g_pal.primary, i == state.selected);
            ui_mark_rect_dirty(kLandModTabs[i]);
        }
    }
}

void panel(const UiRect& box, int index, bool connected) {
    ui_draw_panel(box, g_pal.primary);
    text(box.x + 18, box.y + 24, kNames[index], g_pal.text_primary, BM_FONT_18, BM_ALIGN_MID_LEFT, false);
    const char* status = state.sim ? "Bench sim preview" : (connected ? "Optional add-on live" : "Optional add-on");
    text(box.x + box.w - 18, box.y + 24, status, state.sim ? g_pal.amber :
         (connected ? g_pal.secondary : g_pal.text_muted), BM_FONT_18, BM_ALIGN_MID_RIGHT, false);
    ui_mark_rect_dirty(box);
}

void empty(const UiRect& box, const char* sensor) {
    ui_draw_inset(box);
    const BmFontId f1 = bm_text_width(sensor, BM_FONT_18) <= box.w - 20 ? BM_FONT_18 : BM_FONT_14;
    const char* hint = "No add-on needed! Tap Bench sim.";
    const BmFontId f2 = bm_text_width(hint, BM_FONT_18) <= box.w - 20 ? BM_FONT_18 : BM_FONT_14;
    text(box.x + box.w / 2, box.y + box.h / 2 - 18, sensor, g_pal.text_primary, f1, BM_ALIGN_MID_CENTER);
    text(box.x + box.w / 2, box.y + box.h / 2 + 18, hint, g_pal.text_muted, f2, BM_ALIGN_MID_CENTER);
}

void magnetic(const tab5_grove_ghost_state_t& g, bool portrait, bool full) {
    const UiRect& axes = portrait ? kPortEmfAxes : kLandEmfAxes;
    const UiRect& meter = portrait ? kPortEmfKiiBox : kLandEmfKiiBox;
    const UiRect& number = portrait ? kPortEmfMgRect : kLandEmfMgRect;
    const bool connected = state.sim || (state.mask & 1u);
    if (full) {
        panel(portrait ? kPortEmfPanel : kLandWorkPanel, 0, connected);
        action(portrait ? kPortEmfTareBtn : kLandEmfTareBtn, "Zero magnetic field", connected);
        ui_draw_inset(meter);
        ui_draw_inset(axes);
        if (!portrait) text(meter.x + 20, meter.y + 26, "Change from zero", g_pal.text_muted);
        if (!connected) empty(axes, "Optional Port A EMF add-on");
    }
    if (!connected && !full) return;
    const float field[] = {g.emf_bx_ut, g.emf_by_ut, g.emf_bz_ut, g.emf_mag_ut};
    const char* axis[] = {"X", "Y", "Z"};
    char buffer[48];
    if (connected) {
        for (int i = 0; i < 4; ++i) {
            int value = (int)lroundf(field[i] * 10);
            if (!full && state.field[i] == value) continue;
            state.field[i] = value;
            int y = axes.y + (portrait ? 20 : 34) + i * (portrait ? 56 : 82);
            bm_fill_rect(axes.x + 8, y - 14, axes.w - 16, 32, g_pal.bg_inset);
            if (i < 3) {
                text(axes.x + 16, y, axis[i], g_pal.text_muted);
                snprintf(buffer, sizeof(buffer), "%+.1f uT", field[i]);
                text(axes.x + axes.w - 16, y, buffer, g_pal.text_primary, BM_FONT_18, BM_ALIGN_MID_RIGHT);
                ui_draw_bipolar_bar(axes.x + 16, y + 20, axes.w - 32, portrait ? 10 : 16,
                                    field[i] / 120, g_pal.primary, g_pal.secondary);
            } else {
                snprintf(buffer, sizeof(buffer), "Field  %.1f uT", field[i]);
                text(axes.x + 16, y, buffer, g_pal.secondary);
            }
            tab5_fb_mark_dirty(axes.x + 8, y - 14, axes.w - 16, i == 3 ? 32 : 52);
        }
    }

    const float mg = g.emf_delta_mg;
    const int level = !connected ? 0 : mg >= 75 ? 5 : mg >= 40 ? 4 : mg >= 18 ? 3 : mg >= 7 ? 2 : 1;
    const uint16_t kii_day[] = {KII_LED_1_GREEN, KII_LED_2_LIME, KII_LED_3_YELLOW, KII_LED_4_ORANGE, KII_LED_5_RED};
    const uint16_t kii_night[] = {g_pal.secondary, g_pal.secondary, g_pal.primary, g_pal.amber, g_pal.alert};
    const uint16_t* colors = ui_is_night_red() ? kii_night : kii_day;
    int change = (int)lroundf(mg * 10);
    if (!full && level == state.level && change == state.change) return;
    state.change = change;
    bm_fill_rect(number.x, number.y, number.w, number.h, g_pal.bg_inset);
    snprintf(buffer, sizeof(buffer), "%.1f mG", mg);
    text(number.x + 4, number.y + number.h / 2, connected ? buffer : "-- mG",
         connected ? colors[level - 1] : g_pal.text_muted, BM_FONT_40);
    ui_mark_rect_dirty(number);

    if (!full && state.level == level) return;
    state.level = level;
    const int step = (meter.w - 26) / 5;
    const int height = portrait ? 128 : 174;
    const int y = meter.y + (portrait ? 80 : 140);
    for (int i = 0; i < 5; ++i) {
        int x = meter.x + 16 + i * step;
        uint16_t fill = i < level ? colors[i] : g_pal.bg_track;
        bm_fill_round_rect(x, y, step - 6, height, 3, fill);
        snprintf(buffer, sizeof(buffer), "%d", i + 1);
        bm_draw_string(x + (step - 6) / 2, y + height / 2, buffer,
                       i < level ? g_pal.text_dark : g_pal.text_muted, fill, BM_FONT_18, BM_ALIGN_MID_CENTER);
    }
    const int caption = meter.y + meter.h - 30;
    bm_fill_rect(meter.x + 8, caption - 15, meter.w - 16, 30, g_pal.bg_inset);
    text(meter.x + 16, caption, level >= 4 ? "Large field change" : "Magnetic field change",
         level >= 4 ? g_pal.amber : g_pal.text_muted);
    ui_mark_rect_dirty(meter);
}

uint16_t heat_color(float delta) {
    if (!isfinite(delta)) return g_pal.bg_track;
    const float fraction = ui_clampf(fabsf(delta) / 5, 0, 1);
    const uint16_t color = delta < 0 ? g_pal.primary : g_pal.amber;
    return bm_blend565(color, g_pal.bg_track, (uint8_t)(fraction * 255));
}

void thermal(const tab5_grove_ghost_state_t& g, bool portrait, bool full) {
    const UiRect& grid = portrait ? kPortThermGrid : kLandThermGrid;
    const UiRect& info = portrait ? kPortThermInfo : kLandThermInfo;
    const UiRect& overlay = portrait ? kPortOverlayBtn : kLandOverlayBtn;
    const bool connected = state.sim || (state.mask & 2u);
    if (full) {
        panel(portrait ? kPortThermPanel : kLandWorkPanel, 1, connected);
        ui_draw_pill(overlay, state.overlay ? "Overlay on" : "Overlay off",
                     state.gridValid ? g_pal.secondary : g_pal.line, state.overlay);
        action(portrait ? kPortGoCamBtn : kLandGoCamBtn, "Trap Cam", state.gridValid);
        ui_draw_inset(info);
        if (!connected) {
            empty(grid, "Optional Port A thermal add-on");
            text(info.x + 18, info.y + 36, "Temperature  --", g_pal.text_muted);
            return;
        }
        ui_draw_inset(grid);
        if (state.gridValid) {
            int x = portrait ? grid.x : info.x, y = portrait ? 826 : 642;
            text(x, y, "Cooler", g_pal.primary, BM_FONT_18, BM_ALIGN_MID_LEFT, false);
            for (int i = 0; i < 32; ++i) bm_fill_rect(x + 76 + i * 5, y - 5, 5, 10, heat_color((i - 16) / 3.1f));
            text(x + 248, y, "Warmer", g_pal.amber, BM_FONT_18, BM_ALIGN_MID_LEFT, false);
        }
    }
    if (!connected) return;
    const int size = portrait ? 10 : 16;
    const float base = g.ambient_temp_c;
    if (state.gridValid) {
        for (int i = 0; i < 768; ++i) {
            bm_fill_rect(grid.x + 4 + i % 32 * size, grid.y + 4 + i / 32 * size, size - 1, size - 1,
                         heat_color(g.thermal_grid_c[i] - base));
        }
    } else {
        ui_draw_inset(grid);
        const int cx = grid.x + grid.w / 2, cy = grid.y + grid.h / 2;
        if (g.ncir_connected) {
            text(cx, cy - 20, "U028 NCIR", g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_CENTER);
            text(cx, cy + 20, "One spot", g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_CENTER);
        } else {
            text(cx, cy, "No thermal map", g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
    }
    ui_mark_rect_dirty(grid);
    ui_draw_inset(info);
    char buffer[56];
    const int x = info.x + 16, y = info.y + (portrait ? 24 : 44), step = portrait ? 34 : 56;
    const bool hasSpot = state.gridValid || g.ncir_connected;
    const UiTemperature units;
    const float reading = hasSpot ? g.spot_temp_c : base;
    const char* label = state.gridValid ? "Lowest temperature" :
                        (g.ncir_connected ? "Object temperature" : "Ambient temperature");
    text(x, y, label, g_pal.text_primary);
    if (isfinite(reading)) snprintf(buffer, sizeof(buffer), "%.1f %c", units.value(reading), units.unit());
    else snprintf(buffer, sizeof(buffer), "Waiting for data");
    text(x, y + step, buffer, g_pal.primary, portrait ? BM_FONT_24 : BM_FONT_40);
    if (hasSpot) {
        if (isfinite(base)) snprintf(buffer, sizeof(buffer), "%s  %.1f %c", state.gridValid ? "Reference" : "Ambient", units.value(base), units.unit());
        else snprintf(buffer, sizeof(buffer), "Ambient  --");
        text(x, y + 2 * step, buffer, g_pal.text_primary);
    }
    if (hasSpot && isfinite(reading) && isfinite(base)) {
        snprintf(buffer, sizeof(buffer), "Drop  %.1f %c", units.change(g.cold_drop_c), units.unit());
        text(x, y + 3 * step, buffer, g.cold_spot_alert ? g_pal.amber : g_pal.text_muted);
    }
    if (isfinite(g.humidity_pct)) {
        snprintf(buffer, sizeof(buffer), "Humidity  %.0f%%", g.humidity_pct);
        text(info.x + info.w - 16, y + 3 * step, buffer, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    }
    ui_mark_rect_dirty(info);
}

void tripwire(const tab5_grove_ghost_state_t& g, bool portrait, bool full, bool sdBusy) {
    const UiRect& beam = portrait ? kPortLaserBeam : kLandLaserBeam;
    const UiRect& info = portrait ? kPortLaserStat : kLandLaserStat;
    const bool connected = state.sim || (state.mask & 4u);
    const bool crossed = connected && g.tripwire_breached;
    const unsigned distance = connected ? g.tof_distance_mm : 0;
    const bool canArm = distance >= 400 && !sdBusy;
    if (full) {
        panel(portrait ? kPortTripPanel : kLandWorkPanel, 2, connected);
        if (!portrait) {
            ui_draw_inset(kLandTripNote);
            text(1019, 648, "Start at least 400 mm from the wall.", g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
    }
    if (full || state.canArm != canArm || state.armed != g.tripwire_armed || state.sdBusy != sdBusy) {
        state.armed = g.tripwire_armed;
        state.canArm = canArm;
        state.sdBusy = sdBusy;
        const char* btnLabel = state.armed ? "Disarm tripwire"
                             : sdBusy      ? (capture::active() ? "Capture active" : "Card busy")
                                           : "Arm tripwire";
        action(portrait ? kPortTripArmBtn : kLandTripArmBtn, btnLabel,
               state.armed || canArm, state.armed);
    } else if (distance == state.distance && crossed == state.crossed && state.count == g.tripwire_breach_count) return;
    state.distance = distance;
    state.count = g.tripwire_breach_count;
    state.crossed = crossed;
    const uint16_t color = crossed ? g_pal.amber : g_pal.primary;
    char buffer[56];
    if (!connected) empty(beam, "Optional Port A doorway add-on");
    else {
        ui_draw_inset(beam);
        const int left = beam.x + 40, span = beam.w - 80, mid = beam.y + beam.h / 2;
        for (int i = 0; i <= 4; ++i) {
            const int x = left + i * span / 4;
            bm_vline(x, beam.y + 34, beam.h - 68, g_pal.line);
            snprintf(buffer, sizeof(buffer), "%d m", i);
            text(x, beam.y + beam.h - 18, buffer, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
        bm_hline(left, mid, span, g_pal.line);
        if (state.armed) {
            const int x = left + span * ui_clampf(g.tof_baseline_mm / 4000.f, 0, 1);
            bm_fill_rect(x - 1, beam.y + 34, 3, beam.h - 68, g_pal.amber);
            text(x, beam.y + 18, "Base", g_pal.amber, BM_FONT_18, BM_ALIGN_MID_CENTER);
        }
        if (distance) {
            const int width = span * ui_clampf(distance / 4000.f, 0, 1);
            bm_fill_rect(left, mid - 2, width, 4, color);
            bm_fill_circle(left + width, mid, 9, color);
        }
    }
    ui_mark_rect_dirty(beam);
    ui_draw_inset(info);
    const int x = info.x + 16, y = info.y + (portrait ? 24 : 36), step = portrait ? 34 : 48;
    snprintf(buffer, sizeof(buffer), "%u mm   %.1f ft", distance, distance * 0.00328084);
    text(x, y, distance ? buffer : "No distance reading", distance ? color : g_pal.text_muted,
         portrait ? BM_FONT_24 : BM_FONT_40);
    snprintf(buffer, sizeof(buffer), "Base  %u mm", (unsigned)g.tof_baseline_mm);
    text(x, y + step, state.armed ? buffer : "Base  --", g_pal.text_primary);
    snprintf(buffer, sizeof(buffer), "Crossings  %u", state.count);
    text(x, y + 2 * step, buffer, g_pal.text_primary);
    const char* status = crossed ? "Crossing detected" : (state.armed ? "Armed" :
                         (sdBusy ? "Card busy" : (canArm ? "Ready" : "Start at 400 mm or more.")));
    text(x, y + 3 * step, status, crossed ? g_pal.amber : g_pal.text_muted);
    ui_mark_rect_dirty(info);
}
} // namespace

void ui_grove_init(void) {
    state = {};
}

void ui_grove_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    (void)dt_sec;
    const bool portrait = ui_is_portrait();
    const auto* g = tab5_grove_ghost_get_state();
    if (!g) return;
    bool changed = false;
    const auto tapped = [&](const UiRect& area) { return ui_rect_tapped(area, touch, 4); };
    if (tapped(portrait ? kPortSimBtn : kLandSimBtn)) {
        if (g->tripwire_armed) tab5_grove_ghost_arm_tripwire(false);
        tab5_grove_ghost_set_sim(!g->sim_enabled, state.selected);
        changed = true;
    } else if (g->sim_enabled && tapped(portrait ? kPortSpikeBtn : kLandSpikeBtn)) {
        tab5_grove_ghost_trigger_sim_spike();
        tab5_ghost_play_geiger_click(5);
    } else if (!portrait) {
        for (int i = 0; i < 3; ++i) {
            if (!tapped(kLandModTabs[i])) continue;
            state.selected = (tab5_grove_module_t)i;
            tab5_grove_ghost_set_sim(g->sim_enabled, state.selected);
            changed = true;
            break;
        }
    }
    const uint8_t active = g->sim_enabled ? 7u : g->detected_i2c_mask;
    if (!g->thermal_grid_valid) {
        if (g->overlay_on_camera) tab5_grove_ghost_set_cam_overlay(false);
        if (tab5_camera_get_filter() == TAB5_CAM_FILTER_THERMAL) tab5_camera_set_filter(TAB5_CAM_FILTER_NORMAL);
    }
    if (!(active & 4u) && g->tripwire_armed) tab5_grove_ghost_arm_tripwire(false);
    if ((portrait || state.selected == TAB5_GROVE_MODULE_EMF) && (active & 1u) &&
        tapped(portrait ? kPortEmfTareBtn : kLandEmfTareBtn)) {
        tab5_grove_ghost_tare_emf();
        tab5_audio_play_tone(784, 65);
    }
    if ((portrait || state.selected == TAB5_GROVE_MODULE_THERMAL) && g->thermal_grid_valid) {
        if (tapped(portrait ? kPortOverlayBtn : kLandOverlayBtn)) {
            bool show = !g->overlay_on_camera;
            tab5_grove_ghost_set_cam_overlay(show);
            tab5_camera_set_filter(show ? TAB5_CAM_FILTER_THERMAL : TAB5_CAM_FILTER_NORMAL);
            changed = true;
        }
        if (tapped(portrait ? kPortGoCamBtn : kLandGoCamBtn)) {
            tab5_grove_ghost_set_cam_overlay(true);
            tab5_camera_set_filter(TAB5_CAM_FILTER_THERMAL);
            ui_navigate(TAB5_SCREEN_CAMERA, true);
            return;
        }
    }
    const bool sdBusy = capture::active() || capture::status().loading;
    if ((portrait || state.selected == TAB5_GROVE_MODULE_TRIPWIRE) &&
        tapped(portrait ? kPortTripArmBtn : kLandTripArmBtn) &&
        (g->tripwire_armed || (!sdBusy && (active & 4u) && g->tof_distance_mm >= 400))) {
        // The sensor task already sounds the alarm and requests the photo.
        tab5_grove_ghost_arm_tripwire(!g->tripwire_armed);
        tab5_audio_play_tone(g->tripwire_armed ? 880 : 392, 70);
    }
    if (changed) tab5_audio_play_sfx(TAB5_SFX_CLICK);
    const bool full = full_redraw || changed || state.mask != g->detected_i2c_mask ||
                      state.sim != g->sim_enabled || state.overlay != g->overlay_on_camera ||
                      state.gridValid != g->thermal_grid_valid;
    const uint32_t now = tab5_hal_millis();
    if (full_redraw) ui_draw_lab_header("Optional Port A", "Optional add-on sensors", g_pal.primary);
    if (full) {
        state.mask = g->detected_i2c_mask;
        state.sim = g->sim_enabled;
        state.overlay = g->overlay_on_camera;
        state.gridValid = g->thermal_grid_valid;
        controls(portrait);
    }
    if (full || now - state.sampleTime >= 100 || state.armed != g->tripwire_armed || state.sdBusy != sdBusy) {
        state.sampleTime = now;
        if (portrait || state.selected == TAB5_GROVE_MODULE_EMF) magnetic(*g, portrait, full);
        if (portrait || state.selected == TAB5_GROVE_MODULE_TRIPWIRE) tripwire(*g, portrait, full, sdBusy);
    }
    if ((portrait || state.selected == TAB5_GROVE_MODULE_THERMAL) && (full || now - state.thermalTime >= 166)) {
        state.thermalTime = now;
        thermal(*g, portrait, full);
    }
}
