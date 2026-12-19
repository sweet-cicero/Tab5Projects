#include "tab5_accessories.h"
#include "ui_trace.h"
#include "ui_plots.h"
#include "ui_review.h"
#include "ui_temperature.h"

namespace {
TracePanel panel;
int minutes, draft;
capture::Options draftOptions;
capture::Thresholds draftLimits;
bool saveFailed;
uint32_t lastDraw;

UiRect rect(int x, int y, int w, int h) {
    return {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
}

void text(int x, int y, const char* str, uint16_t color, BmFontId size = BM_FONT_18,
          BmTextAlign align = BM_ALIGN_MID_LEFT) {
    bm_draw_string(x, y, str, color, BM_TRANSPARENT_BG, size, align);
}

void center(const UiRect& r, const char* str, uint16_t color, BmFontId size = BM_FONT_18) {
    text(r.x + r.w / 2, r.y + r.h / 2, str, color, size, BM_ALIGN_MID_CENTER);
}

void button(const UiRect& r, const char* label, bool active, TraceIcon icon) {
    auto c = active ? g_pal.primary : g_pal.text_primary;
    auto bg = active ? g_pal.bg_elevated : g_pal.bg_panel;
    bm_fill_rect(r.x, r.y, r.w, r.h, bg);
    bm_draw_rect(r.x, r.y, r.w, r.h, active ? c : g_pal.line);
    int x = r.x + (r.w - 32 - bm_text_width(label, BM_FONT_18)) / 2;
    ui_trace_icon(icon, x + 12, r.y + r.h / 2, c, bg);
    text(x + 34, r.y + r.h / 2, label, c);
}

void open_panel(TracePanel next) {
    panel = next;
    ui_request_full_redraw();
    if (!capture::active()) tab5_audio_play_sfx(TAB5_SFX_CLICK);
}

void usbAccessories(const tab5_touch_state_t* t, bool full) {
    using accessories::Action;
    const auto usb = accessories::status();
    const int x = g_fb_w / 2 - 328, y = (g_fb_h + UI_TOPBAR_H) / 2 - 295;
    const UiRect back = rect(x + 488, y + 13, 144, 64);
    const UiRect test = rect(x + 302, y + 13, 174, 64);
    const UiRect power = rect(x + 24, y + 92, 608, 80);
    const UiRect camera = rect(x + 24, y + 182, 608, 80);
    const UiRect mic = rect(x + 24, y + 272, 608, 80);
    const UiRect drive = rect(x + 24, y + 362, 608, 80);
    if (!usb.starting) {
        if (ui_rect_tapped(back, t)) { open_panel(TracePanel::Options); return; }
        if (usb.hasCamera && ui_rect_tapped(test, t)) accessories::request(Action::TestCamera);
        if (ui_rect_tapped(power, t)) accessories::request(Action::Power);
        if (ui_rect_tapped(camera, t)) accessories::request(Action::Camera);
        if (ui_rect_tapped(mic, t)) accessories::request(Action::Microphone);
        if (usb.drive && ui_rect_tapped(drive, t)) accessories::request(Action::Export);
    }
    static uint32_t updated;
    const auto now = tab5_hal_millis();
    if (!full && now - updated < 250) return;
    updated = now;
    bm_fill_rect(x, y, 656, 590, g_pal.bg_panel);
    bm_fill_rect(x, y, 656, 3, g_pal.primary);
    text(x + 24, y + 45, "USB ACCESSORIES", g_pal.text_primary, BM_FONT_24);
    if (usb.hasCamera && !usb.starting) ui_draw_pill(test, "Test camera", g_pal.primary, true, BM_FONT_18);
    if (!usb.starting) ui_draw_pill(back, "Back", g_pal.primary, false, BM_FONT_18);
    auto row = [&](UiRect r, TraceIcon icon, const char* title, const char* hint, const char* value, bool on) {
        bm_fill_rect(r.x, r.y, r.w, r.h, g_pal.bg_inset);
        ui_trace_icon(icon, r.x + 34, r.y + 40, g_pal.primary, g_pal.bg_inset);
        text(r.x + 66, r.y + 24, title, g_pal.text_primary, BM_FONT_24);
        text(r.x + 66, r.y + 57, hint, g_pal.text_muted);
        ui_draw_pill(rect(r.x + 463, r.y + 12, 133, 56), value, g_pal.primary, on, BM_FONT_18);
    };
    row(power, TraceIcon::Power, "USB-A power", usb.host, usb.powered ? "On" : "Off", usb.powered);
    row(camera, TraceIcon::Camera, "Camera", usb.video, usb.camera ? "Use USB" : "Built-in", usb.camera);
    row(mic, TraceIcon::Mic, "Microphone", usb.audio, usb.microphone ? "Use USB" : "Built-in", usb.microphone);
    row(drive, TraceIcon::Card, "Copy latest session", usb.storage,
        usb.copying ? "Copying" : usb.drive ? "Copy" : "No drive", usb.drive && !usb.copying);
    if (usb.testing) {
        text(x + 24, y + 482, "Testing USB video. The Tab5 saves no images.", g_pal.primary);
    } else if (usb.copying) {
        text(x + 24, y + 482, "Keep the drive connected until the copy ends.", g_pal.amber);
    } else if (usb.result[0]) {
        text(x + 24, y + 482, usb.result, g_pal.primary);
    } else {
        text(x + 24, y + 482, "Arm all sensors uses each available USB input.", g_pal.text_primary);
    }
    text(x + 24, y + 520, "If USB fails, capture uses the built-in input.", g_pal.text_muted);
    text(x + 24, y + 555, "USB settings apply now and reset at restart.", g_pal.text_muted);
    tab5_fb_mark_dirty(x, y, 656, 590);
}

void settings(const tab5_touch_state_t* t, bool full) {
    const bool timer = panel == TracePanel::Timer;
    const int x = g_fb_w / 2 - 328, y = (g_fb_h + UI_TOPBAR_H) / 2 - 272;
    const UiRect cancel = rect(x + 24, y + 442, 296, 76), apply = rect(x + 336, y + 442, 296, 76);
    const UiRect usb = rect(x + 353, y + 16, 279, 64);
    if (!timer && ui_rect_tapped(usb, t)) { open_panel(TracePanel::Accessories); return; }
    const bool save = ui_rect_tapped(apply, t);
    if (ui_rect_tapped(cancel, t) || (save && (timer || capture::setOptions(draftOptions)))) {
        if (save && timer) minutes = draft;
        open_panel(TracePanel::Main);
        return;
    }
    if (save) saveFailed = true;
    if (full) {
        bm_fill_rect(x, y, 656, 544, g_pal.bg_panel);
        bm_fill_rect(x, y, 656, 3, g_pal.primary);
        text(x + 24, y + 50, timer ? "SET TIMER" : "CAPTURE OPTIONS", g_pal.text_primary, BM_FONT_24);
        if (!timer) button(usb, "USB accessories", false, TraceIcon::Port);
        text(x + 24, y + 95,
             timer ? "Choose a time from 1 minute to 24 hours." : "Ask everyone before you save photos or sound.",
             g_pal.text_muted);
        ui_draw_pill(cancel, "Cancel", g_pal.primary, false, BM_FONT_24);
        ui_draw_button(apply, timer ? "Use timer" : "Apply", g_pal.primary, g_pal.text_dark, BM_FONT_24);
    }
    if (timer) {
        const int old = draft;
        static const int presets[] = {15, 60, 240, 480};
        static const char* names[] = {"15 min", "1 hour", "4 hours", "8 hours"};
        for (int i = 0; i < 4; i++) {
            if (ui_rect_tapped(rect(x + 24 + i * 155, y + 136, 143, 66), t, 0)) draft = presets[i];
            int j = i / 2;
            if (ui_rect_tapped(rect(x + 24 + j * 312 + (i % 2) * 220, y + 280, 76, 102), t, 0)) {
                int delta = (i % 2 ? 1 : -1) * (j ? 1 : 60);
                draft = ui_clampi(draft + delta, 1, 1440);
            }
        }
        if (full || draft != old) {
            for (int i = 0; i < 4; i++) {
                ui_draw_pill(rect(x + 24 + i * 155, y + 136, 143, 66), names[i], g_pal.primary,
                             draft == presets[i]);
            }
            for (int i = 0; i < 2; i++) {
                int a = x + 24 + i * 312;
                text(a + 148, y + 249, i ? "Minutes" : "Hours", g_pal.text_muted, BM_FONT_18,
                     BM_ALIGN_MID_CENTER);
                ui_draw_pill(rect(a, y + 280, 76, 102), "-", g_pal.primary, false, BM_FONT_40);
                ui_draw_pill(rect(a + 220, y + 280, 76, 102), "+", g_pal.primary, false, BM_FONT_40);
                char value[10];
                snprintf(value, sizeof value, "%02d", i ? draft % 60 : draft / 60);
                bm_fill_rect(a + 80, y + 280, 136, 102, g_pal.bg_inset);
                text(a + 148, y + 331, value, g_pal.primary, BM_FONT_40, BM_ALIGN_MID_CENTER);
            }
            tab5_fb_mark_dirty(x + 22, y + 132, 612, 258);
        }
    } else {
        struct Option {
            const char* name;
            const char* hint;
            TraceIcon icon;
            bool& enabled;
        };
        const Option settings[] = {
            {"Save motion frames", "Use 30 fps in bright light.", TraceIcon::Camera, draftOptions.motionFrames},
            {"Save photos", "One still picture per finding.", TraceIcon::Camera, draftOptions.photos},
            {"Save sound clips", "Listen with Play sound in Review.", TraceIcon::Mic, draftOptions.soundClips},
        };
        for (int i = 0; i < 3; i++) {
            const auto r = rect(x + 24, y + 114 + 81 * i, 608, 74);
            const Option& option = settings[i];
            bool& on = option.enabled;
            const bool tap = ui_rect_tapped(r, t, 0);
            if (tap) on = !on;
            if (full || tap) {
                bm_fill_rect(r.x, r.y, r.w, r.h, g_pal.bg_inset);
                ui_trace_icon(option.icon, r.x + 38, r.y + 39, g_pal.primary, g_pal.bg_inset);
                text(r.x + 74, r.y + 24, option.name, g_pal.text_primary, BM_FONT_24);
                text(r.x + 74, r.y + 56, option.hint, g_pal.text_muted);
                ui_draw_pill(rect(r.x + 472, r.y + 6, 118, 62), on ? "ON" : "OFF", g_pal.primary, on);
                ui_mark_rect_dirty(r);
            }
        }
        const auto celsius = rect(x + 24, y + 380, 138, 54);
        const auto fahrenheit = rect(x + 172, y + 380, 138, 54);
        const auto slow = rect(x + 350, y + 380, 132, 54);
        const auto fast = rect(x + 492, y + 380, 140, 54);
        const bool chooseC = !saveFailed && ui_rect_tapped(celsius, t, 0);
        const bool chooseF = !saveFailed && ui_rect_tapped(fahrenheit, t, 0);
        if (chooseC || chooseF) draftOptions.fahrenheit = chooseF;
        const bool chooseSlow = !saveFailed && ui_rect_tapped(slow, t, 0);
        const bool chooseFast = !saveFailed && ui_rect_tapped(fast, t, 0);
        if (chooseSlow || chooseFast) draftOptions.bright30 = chooseFast;
        if (full || save || chooseSlow || chooseFast || chooseC || chooseF) {
            bm_fill_rect(x + 24, y + 351, 608, 90, g_pal.bg_panel);
            if (saveFailed) {
                text(x + 24, y + 406, "The tablet could not save these choices.", g_pal.amber);
            } else {
                text(x + 24, y + 365, "Temperature", g_pal.text_primary);
                text(x + 350, y + 365, "Motion video", g_pal.text_primary);
                ui_draw_pill(celsius, "Celsius", g_pal.primary, !draftOptions.fahrenheit);
                ui_draw_pill(fahrenheit, "Fahrenheit", g_pal.primary, draftOptions.fahrenheit);
                ui_draw_pill(slow, "15 fps", g_pal.primary, !draftOptions.bright30);
                ui_draw_pill(fast, "30 fps", g_pal.primary, draftOptions.bright30);
            }
            tab5_fb_mark_dirty(x + 24, y + 351, 608, 90);
        }
    }
}

void alertLimits(const tab5_touch_state_t* t, bool full) {
    using capture::Thresholds;
    static constexpr struct {
        TraceIcon icon;
        const char *name, *hint, *unit;
        int Thresholds::*field;
        int step;
    } rows[] = {
        {TraceIcon::Mic, "Sound", "Above background noise", "dB", &Thresholds::sound, 1},
        {TraceIcon::Pke, "Vibration", "Tablet movement", "mg", &Thresholds::vibration, 5},
        {TraceIcon::Camera, "Motion", "Change in the picture", "%", &Thresholds::motion, 1},
        {TraceIcon::Radio, "Radio", "Wi-Fi or Bluetooth change", "dB", &Thresholds::radio, 1},
        {TraceIcon::Timer, "Wait time", "Per sensor", "s", &Thresholds::interval, 1},
    };
    const int x = (g_fb_w - 680) / 2, y = (g_fb_h + UI_TOPBAR_H - 606) / 2;
    const UiRect cancel = rect(x + 24, y + 506, 200, 76);
    const UiRect defaults = rect(x + 240, y + 506, 200, 76);
    const UiRect apply = rect(x + 456, y + 506, 200, 76);
    const bool save = ui_rect_tapped(apply, t, 0);
    if (ui_rect_tapped(cancel, t, 0) || (save && capture::setThresholds(draftLimits))) {
        open_panel(TracePanel::Main);
        return;
    }
    if (save) saveFailed = true;
    const bool reset = ui_rect_tapped(defaults, t, 0);
    if (reset) {
        draftLimits = {};
        saveFailed = false;
    }
    if (full) {
        bm_fill_rect(x, y, 680, 606, g_pal.bg_panel);
        bm_fill_rect(x, y, 680, 3, g_pal.primary);
        text(x + 24, y + 37, "ALERT LIMITS", g_pal.text_primary, BM_FONT_24);
        ui_draw_pill(cancel, "Cancel", g_pal.primary, false, BM_FONT_24);
        ui_draw_pill(defaults, "Defaults", g_pal.primary, false, BM_FONT_24);
        ui_draw_button(apply, "Apply", g_pal.primary, g_pal.text_dark, BM_FONT_24);
    }
    if (full || save || reset) {
        bm_fill_rect(x + 24, y + 57, 632, 36, g_pal.bg_panel);
        text(x + 24, y + 75,
             saveFailed ? "The tablet could not save the limits. Tap Apply to try again."
                        : "For fewer alerts, tap +. Hold + or - to change a number faster.",
             saveFailed ? g_pal.amber : g_pal.text_muted);
        tab5_fb_mark_dirty(x + 24, y + 57, 632, 36);
    }

    // Repeat only on the button where the touch started.
    static int held;
    static uint32_t last, delay;
    if (full || reset || save) held = 0;
    const auto now = tab5_hal_millis();
    auto pressed = [&](const UiRect& r, int key) {
        if (ui_rect_tapped(r, t, 0)) {
            held = key;
            last = now;
            delay = 450;
            return true;
        }
        if (held != key) return false;
        if (!ui_rect_held(r, t, nullptr, nullptr, 0)) held = 0;
        if (!held || now - last < delay) return false;
        last = now;
        delay = 80;
        return true;
    };
    int index = 0;
    for (const auto& row : rows) {
        const int top = y + 104 + 78 * index;
        ++index;
        const UiRect minus = rect(x + 308, top, 88, 66), plus = rect(x + 568, top, 88, 66);
        int& value = draftLimits.*row.field;
        const int low = capture::MinThresholds.*row.field, high = capture::MaxThresholds.*row.field;
        const int old = value;
        if (pressed(minus, -index)) value = ui_clampi(value - row.step, low, high);
        if (pressed(plus, index)) value = ui_clampi(value + row.step, low, high);
        if (full) {
            bm_hline(x + 24, top - 6, 632, g_pal.line);
            ui_trace_icon(row.icon, x + 38, top + 33, g_pal.primary, g_pal.bg_panel);
            text(x + 64, top + 19, row.name, g_pal.text_primary, BM_FONT_24);
            text(x + 64, top + 47, row.hint, g_pal.text_muted);
        }
        if (!full && !reset && value == old) continue;
        auto stepButton = [](const UiRect& r, const char* label, bool enabled) {
            if (enabled)
                ui_draw_pill(r, label, g_pal.primary, false, BM_FONT_40);
            else
                ui_draw_button(r, label, g_pal.bg_inset, g_pal.text_muted, BM_FONT_40);
        };
        stepButton(minus, "-", value > low);
        stepButton(plus, "+", value < high);
        char digits[12];
        snprintf(digits, sizeof digits, "%d", value);
        const int width = bm_text_width(digits, BM_FONT_40);
        const int left = x + 482 - (width + 8 + bm_text_width(row.unit, BM_FONT_18)) / 2;
        bm_fill_rect(x + 408, top, 148, 66, g_pal.bg_inset);
        text(left, top + 33, digits, g_pal.primary, BM_FONT_40);
        text(left + width + 8, top + 41, row.unit, g_pal.text_primary);
        tab5_fb_mark_dirty(minus.x, top, plus.x + plus.w - minus.x, minus.h);
    }
}

void footer(const UiRect& r) {
    auto p = tab5_power_get_state();
    auto imu = tab5_imu_get_state();
    const auto live = capture::live();
    const UiTemperature units;
    char power[24] = "-- mW", temp[24] = "--", radio[48], wifi[8] = "--";
    if (p->ina226_available) snprintf(power, sizeof power, "%.0f mW", p->power_mw);
    if (imu->available) snprintf(temp, sizeof temp, "%.1f %c", units.value(imu->temp_c), units.unit());
    if (live.available & capture::Wifi) snprintf(wifi, sizeof wifi, "%u", live.wifiCount);
    if (live.available & capture::Ble) {
        snprintf(radio, sizeof radio, "Wi-Fi %s  /  BLE %u", wifi, (unsigned)live.bleCount);
    } else {
        snprintf(radio, sizeof radio, "Wi-Fi %s", wifi);
    }
    bm_fill_rect(r.x, r.y, r.w, r.h, g_pal.bg_ink);
    bm_hline(r.x, r.y, r.w, g_pal.line);
    bm_hline(r.x, r.y + r.h - 1, r.w, g_pal.line);
    int y = r.y + r.h / 2;
    ui_trace_icon(TraceIcon::Power, r.x + 16, y, g_pal.primary, g_pal.bg_ink);
    text(r.x + 40, y, power, g_pal.text_primary);
    ui_trace_icon(TraceIcon::Temp, r.x + r.w / 4, y, g_pal.primary, g_pal.bg_ink);
    text(r.x + r.w / 4 + 24, y, temp, g_pal.text_primary);
    text(r.x + r.w * 45 / 100, y, radio, g_pal.text_primary);
    const auto status = capture::status();
    const bool sd = tab5_storage_get_state()->sd_mounted && !status.error[0] && status.phase != capture::Phase::Error;
    ui_trace_icon(TraceIcon::Card, r.x + r.w - 112, y, sd ? g_pal.primary : g_pal.amber, g_pal.bg_ink);
    text(r.x + r.w - 88, y, sd ? "microSD" : "Check SD", sd ? g_pal.text_primary : g_pal.amber);
    ui_mark_rect_dirty(r);
}

void duration(int x, int y, unsigned seconds, bool withSeconds) {
    char value[28];
    if (withSeconds)
        snprintf(value, sizeof value, "%02u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        snprintf(value, sizeof value, "%02u h  %02u min", seconds / 3600, seconds / 60 % 60);
    text(x, y, value, g_pal.primary, BM_FONT_40, BM_ALIGN_MID_CENTER);
}

void dashboard(const tab5_touch_state_t* t, bool full) {
    const bool armed = capture::active(), port = ui_is_portrait();
    const UiRect area = port ? rect(20, 176, 680, 460) : rect(28, 171, 786, 450);
    const UiRect r = port ? rect(20, 716, 680, 540) : rect(840, 171, 410, 522);
    const int x = r.x + 22, y = r.y, w = r.w - 44, mid = x + w / 2;
    const UiRect indefinite = rect(x, y + 188, w / 2 - 6, 62);
    const UiRect timer = rect(mid + 6, y + 188, w / 2 - 6, 62);
    const UiRect options = rect(x, y + 265, w / 2 - 6, 62);
    const UiRect limits = rect(mid + 6, y + 265, w / 2 - 6, 62);
    const UiRect arm = rect(x, y + 345, w, 82);
    const UiRect latest = rect(x, y + 444, w, 76);
    auto state = capture::status();
    const auto selected = capture::options();
    const bool card = tab5_storage_get_state()->sd_mounted;
    const bool hasError = state.error[0] != '\0' || state.phase == capture::Phase::Error;
    const bool cardReady = card && !hasError;
    const bool dimmed = ui_is_dimmed();
    if (!armed) {
        if (ui_rect_tapped(timer, t, 0)) {
            draft = minutes ? minutes : 60;
            open_panel(TracePanel::Timer);
            return;
        }
        if (ui_rect_tapped(indefinite, t, 0) && minutes) {
            minutes = 0;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
            full = true;
        }
        if (ui_rect_tapped(options, t, 0)) {
            draftOptions = selected;
            saveFailed = false;
            open_panel(TracePanel::Options);
            return;
        }
        if (ui_rect_tapped(limits, t, 0)) {
            draftLimits = capture::thresholds();
            saveFailed = false;
            open_panel(TracePanel::Limits);
            return;
        }
        if (ui_rect_tapped(rect(mid, y + 14, w / 2, 54), t, 0) && !state.loading && !cardReady) {
            capture::refresh();
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
            ui_request_full_redraw();
            return;
        }
        if (ui_rect_tapped(latest, t, 0) && !state.loading) {
            if (!card) {
                if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
                    tab5_grove_ghost_arm_tripwire(false);
                }
                capture::testSensors();
                ui_request_full_redraw();
            } else if (hasError) {
                capture::refresh();
                tab5_audio_play_sfx(TAB5_SFX_CLICK);
                ui_request_full_redraw();
            } else {
                ui_trace_review(capture::sessionCount() > 0);
            }
            return;
        }
        if (ui_rect_tapped(arm, t, 0) && !state.loading) {
            if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
                tab5_grove_ghost_arm_tripwire(false);
            }
            capture::start(minutes * 60);
            ui_request_full_redraw();
            return;
        }
    } else if (ui_rect_tapped(arm, t, 0)) {
        capture::stop();
        state = capture::status();
    }

    ui_plots_frame(area, full, armed);
    const auto now = tab5_hal_millis();
    static capture::Phase phase;
    static int count = -1;
    static uint32_t elapsed, saved, findings;
    static uint16_t sources;
    static bool loading, mediaFull, savingFrames, lastCard, lastDim;
    static char lastError[sizeof(state.error)];
    static bool hadUsbCamera, hadUsbMic;
    const bool usbCamera = armed && accessories::usingCamera();
    const bool usbMic = armed && accessories::usingMic();
    const int sessions = capture::sessionCount();
    const bool changed = full || usbCamera != hadUsbCamera || usbMic != hadUsbMic ||
                         phase != state.phase || loading != state.loading || count != sessions ||
                         mediaFull != state.mediaFull || savingFrames != state.motionFrames ||
                         card != lastCard || dimmed != lastDim ||
                         strncmp(lastError, state.error, sizeof(lastError)) != 0;
    if (changed || now - lastDraw >= 1000) {
        footer(rect(area.x, area.y + area.h + 6, area.w, port ? 58 : 66));
        lastDraw = now;
    }
    auto accent = g_pal.primary, fg = g_pal.text_primary, bg = g_pal.bg_panel;
    char buf[60];
    if (!changed && armed) {
        // Keep the stop control and fixed labels in the display buffer.
        auto clear = [bg](const UiRect& field) {
            bm_fill_rect(field.x, field.y, field.w, field.h, bg);
            ui_mark_rect_dirty(field);
        };
        if (sources != state.available) {
            sources = state.available;
            clear(rect(x + w - 104, y + 20, 104, 42));
            snprintf(buf, sizeof buf, "%d live", __builtin_popcount(sources));
            text(x + w, y + 41, buf, g_pal.secondary, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        if (elapsed != state.elapsed) {
            elapsed = state.elapsed;
            clear(rect(mid - 130, y + 107, 260, 62));
            duration(mid, y + 137, state.duration ? state.duration - elapsed : elapsed, true);
            if (state.duration) {
                bm_fill_rect(x, y + 181, w * elapsed / state.duration, 4, accent);
                tab5_fb_mark_dirty(x, y + 181, w, 4);
            }
        }
        if (findings != state.findings) {
            findings = state.findings;
            clear(rect(x + w - 150, y + 206, 150, 38));
            snprintf(buf, sizeof buf, "%u", unsigned(findings));
            text(x + w, y + 224, buf, g_pal.secondary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        }
        if (saved != state.saved) {
            saved = state.saved;
            clear(rect(x + w - 150, y + 260, 150, 40));
            snprintf(buf, sizeof buf, "%u s", unsigned(saved));
            text(x + w, y + 280, buf, fg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        return;
    }
    if (!changed) return;
    hadUsbCamera = usbCamera;
    hadUsbMic = usbMic;
    phase = state.phase;
    count = sessions;
    loading = state.loading;
    elapsed = state.elapsed;
    mediaFull = state.mediaFull;
    savingFrames = state.motionFrames;
    sources = state.available;
    findings = state.findings;
    saved = state.saved;
    lastCard = card;
    lastDim = dimmed;
    memcpy(lastError, state.error, sizeof(lastError));
    bm_fill_rect(r.x, r.y, r.w, r.h, bg);
    bm_fill_rect(r.x, r.y, r.w, 3, accent);
    ui_mark_rect_dirty(r);
    text(x, y + 41, armed ? (state.temporary ? "SENSOR TEST" : "CAPTURING") : "CAPTURE", fg, BM_FONT_24);
    const char* motionMode = selected.bright30 ? "Motion at 30 fps" : "Motion at 15 fps";
    if (armed) {
        const bool timed = state.duration > 0;
        const auto activeCount = __builtin_popcount(state.available);
        snprintf(buf, sizeof buf, "%d live", activeCount);
        text(x + w, y + 41, buf, g_pal.secondary, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        text(mid, y + 90, timed ? "TIME LEFT" : "TIME RUNNING", g_pal.text_muted, BM_FONT_18,
             BM_ALIGN_MID_CENTER);
        duration(mid, y + 137, timed ? state.duration - state.elapsed : state.elapsed, true);
        bm_fill_rect(x, y + 181, w, 4, g_pal.line);
        if (timed) bm_fill_rect(x, y + 181, w * state.elapsed / state.duration, 4, accent);
        text(x, y + 224, "Findings", fg, BM_FONT_24);
        snprintf(buf, sizeof buf, "%u", unsigned(state.findings));
        text(x + w, y + 224, buf, g_pal.secondary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        if (state.temporary) {
            text(x, y + 280, "Memory only", g_pal.amber);
            text(x + w, y + 280, "No files", fg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        } else {
            text(x, y + 280, "Saved on card", g_pal.text_muted);
            snprintf(buf, sizeof buf, "%u s", unsigned(state.saved));
            text(x + w, y + 280, buf, fg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        if (state.mediaFull) text(x, y + 317, "Low space. Saving readings only.", g_pal.amber);
        else if (phase == capture::Phase::Running && (usbCamera || usbMic)) {
            text(x, y + 317, usbCamera && usbMic ? "USB camera and mic" :
                 usbCamera ? "USB camera" : "USB microphone", accent);
        } else if (!state.temporary && phase == capture::Phase::Running) {
            if (savingFrames) text(x, y + 317, motionMode, accent);
            else if (selected.motionFrames) text(x, y + 317, "Motion frames unavailable", g_pal.amber);
        }
        const bool saving = phase == capture::Phase::Stopping;
        const char* action = state.temporary ? "END TEST" : saving ? "SAVING" : "STOP AND SAVE";
        ui_draw_button(arm, action, saving ? g_pal.text_muted : g_pal.amber, g_pal.text_dark, BM_FONT_24);
        if (dimmed) center(latest, "Tap to brighten the dim screen.", g_pal.text_muted);
        if (changed) {
            bm_fill_rect(0, 78, g_fb_w, 70, g_pal.bg_topbar);
            center(rect(0, 78, g_fb_w, 70),
                   state.temporary                     ? "Test the sensors. Review shows the results once."
                   : phase == capture::Phase::Starting ? "Checking the microSD card"
                   : saving ? "Saving the capture"
                            : "Keep the tablet still. The screen dims after 30 seconds.",
                   fg);
            tab5_fb_mark_dirty(0, 78, g_fb_w, 70);
        }
        return;
    }

    text(x + w, y + 41,
         loading     ? "Reading card"
         : cardReady ? "Card ready"
                     : "Check card",
         (!loading && cardReady) ? g_pal.secondary : g_pal.amber, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    if (minutes)
        duration(mid, y + 100, minutes * 60, false);
    else {
        for (int i = 0; i < 360; i += 2) {
            int dx = 36 * bm_cos_q14(i) / 16384, dy = 16 * bm_sin_q14(i * 2) / 16384;
            bm_fill_circle(mid - 77 + dx, y + 99 + dy, 2, accent);
        }
        text(mid - 22, y + 100, "No timer", accent, BM_FONT_24);
    }
    const bool anyMedia = selected.motionFrames || selected.photos || selected.soundClips;
    const char* mode = selected.motionFrames ? motionMode : "Motion frames OFF";
    snprintf(buf, sizeof buf, "%s%s%s", mode, selected.photos ? " + photos" : "", selected.soundClips ? " + sound" : "");
    text(mid, y + 153, buf, anyMedia ? g_pal.amber : g_pal.text_muted,
         BM_FONT_18, BM_ALIGN_MID_CENTER);
    button(indefinite, "Until I stop", !minutes, TraceIcon::Next);
    button(timer, "Set timer", minutes, TraceIcon::Timer);
    button(options, "Options", anyMedia, TraceIcon::Grid);
    button(limits, "Alert limits", false, TraceIcon::Pke);
    ui_draw_button(arm, loading ? "READING CARD" : "ARM ALL SENSORS", loading ? g_pal.text_muted : accent,
                   g_pal.text_dark, BM_FONT_24);
    if (!loading) bm_fill_circle(mid - 140, arm.y + 41, 9, g_pal.text_dark);
    bm_hline(x, latest.y, w, g_pal.line);
    if (loading) {
        center(latest, "Reading card...", g_pal.text_muted);
    } else if (!card) {
        ui_trace_icon(TraceIcon::Timer, x + 16, latest.y + 38, accent, bg);
        text(x + 42, latest.y + 38, "1 min test", fg);
        text(x + w - 34, latest.y + 38, "Memory only", g_pal.amber, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        ui_trace_icon(TraceIcon::Next, x + w - 10, latest.y + 38, accent, bg);
    } else if (hasError) {
        const char* err = state.error[0] ? state.error : "Check the microSD card.";
        center(rect(x, latest.y + 6, w, 34), err, g_pal.amber,
               bm_text_width(err, BM_FONT_18) > w ? BM_FONT_14 : BM_FONT_18);
        center(rect(x, latest.y + 38, w, 32), "Tap to check the card", accent, BM_FONT_18);
    } else {
        ui_trace_icon(TraceIcon::Folder, x + 16, latest.y + 38, accent, bg);
        text(x + 48, latest.y + 38, count ? "Last capture" : "No captures yet", fg);
        capture::Session recent{};
        if (count && capture::session(0, recent)) {
            snprintf(buf, sizeof buf, "%u found", unsigned(recent.findings));
            text(x + w - 36, latest.y + 38, buf, accent, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        ui_trace_icon(TraceIcon::Next, x + w - 10, latest.y + 38, g_pal.text_muted, bg);
    }
}
} // namespace

TracePanel ui_trace_panel() {
    return panel;
}

void ui_trace_home() {
    if (panel == TracePanel::Review) ui_review_close();
    panel = TracePanel::Main;
    ui_request_full_redraw();
}

void ui_trace_review(bool latest) {
    panel = TracePanel::Review;
    ui_review_open(latest);
    ui_request_full_redraw();
}

void ui_trace_frame(const tab5_touch_state_t* touch, bool full) {
    switch (panel) {
    case TracePanel::Main:
        dashboard(touch, full);
        break;
    case TracePanel::Timer:
    case TracePanel::Options:
        settings(touch, full);
        break;
    case TracePanel::Accessories:
        usbAccessories(touch, full);
        break;
    case TracePanel::Limits:
        alertLimits(touch, full);
        break;
    case TracePanel::Review:
        if (ui_review_frame(touch, full)) ui_trace_home();
        break;
    }
}
