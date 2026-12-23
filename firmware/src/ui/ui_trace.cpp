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
capture::RoomConfig draftRoom;
bool saveFailed;
bool learnFromLimits;
uint32_t lastDraw;
constexpr uint8_t kVolSteps[11] = {0, 26, 51, 77, 102, 128, 153, 179, 204, 230, 255};
uint8_t origVol = 204;
uint8_t draftVol = 204;
bool volEditing;
bool origMotionSound = true;
bool draftMotionSound = true;

int volumeStep(uint8_t vol) {
    return ui_clampi((int(vol) * 10 + 127) / 255, 0, 10);
}

void formatVolume(char* out, size_t cap, int step) {
    if (step <= 0) snprintf(out, cap, "Muted");
    else snprintf(out, cap, "%d%%", step * 10);
}

uint16_t channelMuteBit(int idx) {
    switch (idx) {
    case 0: return capture::Sound;
    case 1: return capture::Vibration;
    case 2: return capture::Motion;
    case 3: return uint16_t(capture::Wifi | capture::Ble);
    default: return 0;
    }
}

bool thresholdsMatch(const capture::Thresholds& a, const capture::Thresholds& b) {
    return a.sound == b.sound && a.vibration == b.vibration && a.motion == b.motion &&
           a.radio == b.radio && a.interval == b.interval;
}

capture::RoomPreset detectPreset(const capture::Thresholds& lim) {
    if (thresholdsMatch(lim, capture::presetThresholds(capture::RoomPreset::Quiet))) return capture::RoomPreset::Quiet;
    if (thresholdsMatch(lim, capture::presetThresholds(capture::RoomPreset::Normal))) return capture::RoomPreset::Normal;
    if (thresholdsMatch(lim, capture::presetThresholds(capture::RoomPreset::Noisy))) return capture::RoomPreset::Noisy;
    return capture::RoomPreset::Custom;
}

const char* shortSourceLabel(uint16_t mask) {
    int groups = 0;
    const char* name = "";
    if (mask & capture::Sound) { ++groups; name = "Sound"; }
    if (mask & capture::Vibration) { ++groups; name = "Vib"; }
    if (mask & capture::Motion) { ++groups; name = "Motion"; }
    if (mask & (capture::Wifi | capture::Ble)) { ++groups; name = "Radio"; }
    if (mask & (capture::Thermal | capture::Ncir | capture::Distance | capture::Emf)) { ++groups; name = "Port A"; }
    return groups > 1 ? "2+ sensors" : name;
}

bool anyChannelNoisy(const capture::LiveSnapshot& snap) {
    for (int i = 0; i < capture::ChCount; ++i) {
        if (!snap.ch[i].muted && snap.ch[i].state >= 2) return true;
    }
    return false;
}

bool isCustomLimitsOrRoom(const capture::Thresholds& lim, const capture::RoomConfig& rc) {
    return !thresholdsMatch(lim, capture::Thresholds{}) || rc.mutedMask != 0 || !rc.autoQuiet || !rc.learnOnArm;
}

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

void button(const UiRect& r, const char* label, bool active, TraceIcon icon, bool warn = false) {
    auto c = warn ? g_pal.amber : (active ? g_pal.primary : g_pal.text_primary);
    auto bg = (active || warn) ? g_pal.bg_elevated : g_pal.bg_panel;
    bm_fill_rect(r.x, r.y, r.w, r.h, bg);
    bm_draw_rect(r.x, r.y, r.w, r.h, (active || warn) ? c : g_pal.line);
    int x = r.x + (r.w - 32 - bm_text_width(label, BM_FONT_18)) / 2;
    if (x < r.x + 8) x = r.x + 8;
    ui_trace_icon(icon, x + 12, r.y + r.h / 2, c, bg);
    text(x + 34, r.y + r.h / 2, label, c);
}

void open_panel(TracePanel next, bool click = true) {
    panel = next;
    ui_request_full_redraw();
    if (click && !capture::active()) tab5_audio_play_sfx(TAB5_SFX_CLICK);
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
    const int cardH = timer ? 544 : 616;
    const int x = g_fb_w / 2 - 328, y = (g_fb_h + UI_TOPBAR_H - cardH) / 2;
    const int footerY = y + (timer ? 442 : 520);
    const UiRect cancel = rect(x + 24, footerY, 296, 76), apply = rect(x + 336, footerY, 296, 76);
    const UiRect usb = rect(x + 353, y + 14, 279, 58);
    const UiRect quickTest = rect(x + 412, y + 16, 220, 64);
    if (!timer && ui_rect_tapped(usb, t)) { open_panel(TracePanel::Accessories); return; }
    if (timer && ui_rect_tapped(quickTest, t) && !capture::status().loading) {
        if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
            tab5_grove_ghost_arm_tripwire(false);
        }
        capture::testSensors();
        open_panel(TracePanel::Main, false);
        return;
    }
    const bool cancelled = ui_rect_tapped(cancel, t);
    const bool save = !cancelled && ui_rect_tapped(apply, t);
    if (cancelled) {
        if (!timer && volEditing) {
            volEditing = false;
            tab5_audio_set_volume(origVol);
        }
        open_panel(TracePanel::Main);
        return;
    }
    if (save) {
        if (timer) {
            minutes = draft;
            open_panel(TracePanel::Main);
            return;
        }
        if (capture::setOptions(draftOptions)) {
            if (volEditing) {
                volEditing = false;
                tab5_audio_set_volume(draftVol);
            }
            if (draftMotionSound != origMotionSound) {
                tab5_audio_set_motion_sound(draftMotionSound);
            }
            open_panel(TracePanel::Main);
            return;
        }
        saveFailed = true;
    }
    if (full) {
        bm_fill_rect(x, y, 656, cardH, g_pal.bg_panel);
        bm_fill_rect(x, y, 656, 3, g_pal.primary);
        text(x + 24, y + (timer ? 50 : 44), timer ? "SET TIMER" : "CAPTURE OPTIONS", g_pal.text_primary, BM_FONT_24);
        if (!timer) button(usb, "USB accessories", false, TraceIcon::Port);
        else button(quickTest, "1 min test", false, TraceIcon::Timer);
        text(x + 24, y + (timer ? 95 : 86),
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
            const auto r = rect(x + 24, y + 104 + 76 * i, 608, 70);
            const Option& option = settings[i];
            bool& on = option.enabled;
            const bool tap = ui_rect_tapped(r, t, 0);
            if (tap) on = !on;
            if (full || tap) {
                bm_fill_rect(r.x, r.y, r.w, r.h, g_pal.bg_inset);
                ui_trace_icon(option.icon, r.x + 38, r.y + 35, g_pal.primary, g_pal.bg_inset);
                text(r.x + 74, r.y + 22, option.name, g_pal.text_primary, BM_FONT_24);
                text(r.x + 74, r.y + 52, option.hint, g_pal.text_muted);
                ui_draw_pill(rect(r.x + 472, r.y + 6, 118, 58), on ? "ON" : "OFF", g_pal.primary, on);
                ui_mark_rect_dirty(r);
            }
        }
        const UiRect volRow = rect(x + 24, y + 334, 608, 76);
        const UiRect volMinus = rect(volRow.x + 286, volRow.y + 8, 70, 60);
        const UiRect volReadout = rect(volRow.x + 364, volRow.y + 8, 154, 60);
        const UiRect volPlus = rect(volRow.x + 526, volRow.y + 8, 70, 60);
        const int oldVolStep = volumeStep(draftVol);
        bool volChanged = false;
        if (ui_rect_tapped(volMinus, t, 0) && oldVolStep > 0) {
            draftVol = kVolSteps[oldVolStep - 1];
            tab5_audio_set_volume(draftVol);
            if (draftVol > 0 && !capture::active()) tab5_audio_play_sfx(TAB5_SFX_CLICK);
            volChanged = true;
        } else if (ui_rect_tapped(volPlus, t, 0) && oldVolStep < 10) {
            draftVol = kVolSteps[oldVolStep + 1];
            tab5_audio_set_volume(draftVol);
            if (!capture::active()) tab5_audio_play_sfx(TAB5_SFX_CLICK);
            volChanged = true;
        }
        if (full || volChanged) {
            const int step = volumeStep(draftVol);
            char volStr[12];
            formatVolume(volStr, sizeof(volStr), step);
            bm_fill_rect(volRow.x, volRow.y, volRow.w, volRow.h, g_pal.bg_inset);
            ui_trace_icon(TraceIcon::Note, volRow.x + 38, volRow.y + 38, g_pal.primary, g_pal.bg_inset);
            text(volRow.x + 74, volRow.y + 24, "Speaker volume", g_pal.text_primary, BM_FONT_24);
            text(volRow.x + 74, volRow.y + 54, "Clips & alerts", g_pal.text_muted);
            if (step > 0) ui_draw_pill(volMinus, "-", g_pal.primary, false, BM_FONT_40);
            else ui_draw_button(volMinus, "-", g_pal.bg_track, g_pal.text_muted, BM_FONT_40);
            if (step < 10) ui_draw_pill(volPlus, "+", g_pal.primary, false, BM_FONT_40);
            else ui_draw_button(volPlus, "+", g_pal.bg_track, g_pal.text_muted, BM_FONT_40);
            text(volReadout.x + volReadout.w / 2, volRow.y + 24, volStr,
                 step > 0 ? g_pal.primary : g_pal.text_muted, BM_FONT_24, BM_ALIGN_MID_CENTER);
            ui_draw_gauge_bar(volReadout.x + 10, volRow.y + 48, volReadout.w - 20, 12,
                              step / 10.0f, step > 0 ? g_pal.primary : g_pal.text_muted);
            ui_mark_rect_dirty(volRow);
        }
        const auto celsius = rect(x + 24, y + 448, 94, 54);
        const auto fahrenheit = rect(x + 126, y + 448, 116, 54);
        const auto slow = rect(x + 258, y + 448, 89, 54);
        const auto fast = rect(x + 355, y + 448, 89, 54);
        const auto replaySound = rect(x + 460, y + 448, 172, 54);
        const bool chooseC = !saveFailed && ui_rect_tapped(celsius, t, 0);
        const bool chooseF = !saveFailed && ui_rect_tapped(fahrenheit, t, 0);
        if (chooseC || chooseF) draftOptions.fahrenheit = chooseF;
        const bool chooseSlow = !saveFailed && ui_rect_tapped(slow, t, 0);
        const bool chooseFast = !saveFailed && ui_rect_tapped(fast, t, 0);
        if (chooseSlow || chooseFast) draftOptions.bright30 = chooseFast;
        const bool toggleReplaySound = !saveFailed && ui_rect_tapped(replaySound, t, 0);
        if (toggleReplaySound) draftMotionSound = !draftMotionSound;
        if (full || save || chooseSlow || chooseFast || chooseC || chooseF || toggleReplaySound) {
            bm_fill_rect(x + 24, y + 418, 608, 88, g_pal.bg_panel);
            if (saveFailed) {
                text(x + 24, y + 468, "The tablet could not save these choices.", g_pal.amber);
            } else {
                text(x + 24, y + 432, "Temperature", g_pal.text_primary);
                text(x + 258, y + 432, "Motion video", g_pal.text_primary);
                text(x + 460, y + 432, "Replay sound", g_pal.text_primary);
                ui_draw_pill(celsius, "Celsius", g_pal.primary, !draftOptions.fahrenheit);
                ui_draw_pill(fahrenheit, "Fahrenheit", g_pal.primary, draftOptions.fahrenheit);
                ui_draw_pill(slow, "15 fps", g_pal.primary, !draftOptions.bright30);
                ui_draw_pill(fast, "30 fps", g_pal.primary, draftOptions.bright30);
                ui_draw_pill(replaySound, draftMotionSound ? "Sound: ON" : "Sound: OFF",
                             g_pal.primary, draftMotionSound);
            }
            tab5_fb_mark_dirty(x + 24, y + 418, 608, 88);
        }
    }
}

void drawLimitLiveRow(int index, const UiRect& liveBox, const capture::LiveSnapshot& snap,
                      int draftVal, bool muted, bool port) {
    bm_fill_rect(liveBox.x, liveBox.y, liveBox.w, liveBox.h, g_pal.bg_panel);
    if (index >= capture::ChCount) {
        text(liveBox.x, liveBox.y + liveBox.h / 2, "Per sensor pause", g_pal.text_muted, BM_FONT_14);
        ui_mark_rect_dirty(liveBox);
        return;
    }
    const auto& ch = snap.ch[index];
    char status[64];
    uint16_t statusCol = g_pal.text_muted;
    bool showBar = false;
    float fillNorm = 0.0f;
    uint16_t barCol = g_pal.secondary;

    if (muted) {
        snprintf(status, sizeof(status), "Muted for hunts");
    } else if (index == capture::ChMotion && ch.standby) {
        snprintf(status, sizeof(status), "Camera standby - tap Match Room");
    } else if (!ch.available) {
        snprintf(status, sizeof(status), "Waiting for sensor...");
    } else {
        showBar = true;
        const float peak = ch.peak8s;
        const float nowVal = ch.current;
        const bool willTrig = peak >= float(draftVal);
        const bool nearLim = !willTrig && peak >= float(draftVal) * 0.7f;
        if (index == capture::ChRadio) {
            snprintf(status, sizeof(status), willTrig ? "Now %.1f | Pk %.1f - Will trigger!" : "Now %.1f | 8s Pk %.1f",
                     double(nowVal), double(peak));
        } else {
            snprintf(status, sizeof(status), willTrig ? "Now %d | Pk %d - Will trigger!" : "Now %d | 8s Pk %d",
                     int(lroundf(nowVal)), int(lroundf(peak)));
        }
        statusCol = willTrig ? g_pal.amber : (nearLim ? g_pal.amber : g_pal.secondary);
        barCol = willTrig ? g_pal.alert : (nearLim ? g_pal.amber : g_pal.secondary);
        const float denom = draftVal > 0 ? float(draftVal) * 1.25f : 1.0f;
        fillNorm = ui_clampf(peak / denom, 0.0f, 1.0f);
    }

    const int textY = showBar ? (liveBox.y + (port ? 12 : 16)) : (liveBox.y + liveBox.h / 2);
    text(liveBox.x, textY, status, statusCol, BM_FONT_14);
    if (showBar) {
        const int barY = liveBox.y + (port ? 28 : 34);
        const int barW = liveBox.w - 6;
        ui_draw_gauge_bar(liveBox.x, barY, barW, 12, fillNorm, barCol);
        // Mark the draft limit at 80% of the bar (1.0 / 1.25).
        const int tickX = liveBox.x + (barW * 4) / 5;
        bm_vline(tickX, barY - 3, 18, g_pal.text_primary);
    }
    ui_mark_rect_dirty(liveBox);
}

void alertLimits(const tab5_touch_state_t* t, bool full) {
    using capture::RoomPreset;
    using capture::Thresholds;
    static constexpr struct {
        TraceIcon icon;
        const char *name, *unit;
        int Thresholds::*field;
        int step;
    } rows[] = {
        {TraceIcon::Mic, "Sound", "dB", &Thresholds::sound, 1},
        {TraceIcon::Pke, "Vibration", "mg", &Thresholds::vibration, 5},
        {TraceIcon::Camera, "Motion", "%", &Thresholds::motion, 1},
        {TraceIcon::Radio, "Radio", "dB", &Thresholds::radio, 1},
        {TraceIcon::Timer, "Wait time", "s", &Thresholds::interval, 1},
    };
    const bool port = ui_is_portrait();
    const int cardW = port ? 684 : 960;
    const int cardH = port ? 900 : 618;
    const int x = (g_fb_w - cardW) / 2;
    const int y = (g_fb_h + UI_TOPBAR_H - cardH) / 2;
    const UiRect autoQuietBtn = rect(x + cardW - 376, y + 12, 184, 44);
    const UiRect matchBtn = rect(x + cardW - 182, y + 12, 162, 44);
    const int presetW = (cardW - 60) / 3;
    const UiRect presetBtn[3] = {
        rect(x + 20, y + 64, presetW, 44),
        rect(x + 20 + (presetW + 10), y + 64, presetW, 44),
        rect(x + 20 + 2 * (presetW + 10), y + 64, presetW, 44),
    };
    const int fy = y + (port ? 804 : 540);
    const int fh = port ? 76 : 66;
    const int fcolW = (cardW - 64) / 3;
    const UiRect cancel = rect(x + 20, fy, fcolW, fh);
    const UiRect defaults = rect(x + 20 + fcolW + 12, fy, fcolW, fh);
    const UiRect apply = rect(x + 20 + 2 * (fcolW + 12), fy, fcolW, fh);

    if (ui_rect_tapped(cancel, t, 0)) {
        open_panel(TracePanel::Main);
        return;
    }
    const bool save = ui_rect_tapped(apply, t, 0);
    if (save) {
        draftRoom.preset = detectPreset(draftLimits);
        if (capture::setThresholds(draftLimits) && capture::setRoomConfig(draftRoom)) {
            open_panel(TracePanel::Main);
            return;
        }
        saveFailed = true;
    }
    if (ui_rect_tapped(matchBtn, t, 0) && !capture::status().loading) {
        learnFromLimits = true;
        // Suppress click SFX before entering Learn Room.
        capture::startLearn(false);
        ui_request_full_redraw();
        return;
    }
    bool topDirty = false;
    bool allRowsDirty = false;
    if (ui_rect_tapped(autoQuietBtn, t, 0)) {
        draftRoom.autoQuiet = !draftRoom.autoQuiet;
        topDirty = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
    static constexpr RoomPreset kPresets[3] = {RoomPreset::Quiet, RoomPreset::Normal, RoomPreset::Noisy};
    static constexpr const char* kPresetNames[3] = {"Quiet", "Normal", "Noisy"};
    for (int i = 0; i < 3; ++i) {
        if (ui_rect_tapped(presetBtn[i], t, 0)) {
            draftLimits = capture::presetThresholds(kPresets[i]);
            draftRoom.preset = kPresets[i];
            saveFailed = false;
            topDirty = true;
            allRowsDirty = true;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        }
    }
    const bool reset = ui_rect_tapped(defaults, t, 0);
    if (reset) {
        draftLimits = {};
        draftRoom = {};
        saveFailed = false;
        topDirty = true;
        allRowsDirty = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }

    if (full) {
        bm_fill_rect(x, y, cardW, cardH, g_pal.bg_panel);
        bm_fill_rect(x, y, cardW, 3, g_pal.primary);
        text(x + 20, y + 34, "ALERT LIMITS", g_pal.text_primary, BM_FONT_24);
        ui_draw_button(matchBtn, "Match Room", g_pal.primary, g_pal.text_dark, BM_FONT_18);
        ui_draw_pill(cancel, "Cancel", g_pal.primary, false, BM_FONT_24);
        ui_draw_pill(defaults, "Defaults", g_pal.primary, false, BM_FONT_24);
        ui_draw_button(apply, "Apply", g_pal.primary, g_pal.text_dark, BM_FONT_24);
        ui_mark_rect_dirty(rect(x, y, cardW, cardH));
    }
    if (full || topDirty || save) {
        ui_draw_pill(autoQuietBtn, draftRoom.autoQuiet ? "Auto-Quiet ON" : "Auto-Quiet OFF",
                     g_pal.primary, draftRoom.autoQuiet, BM_FONT_18);
        ui_mark_rect_dirty(autoQuietBtn);
        const RoomPreset activePreset = detectPreset(draftLimits);
        for (int i = 0; i < 3; ++i) {
            ui_draw_pill(presetBtn[i], kPresetNames[i], g_pal.primary, activePreset == kPresets[i], BM_FONT_18);
            ui_mark_rect_dirty(presetBtn[i]);
        }
        bm_fill_rect(x + 20, y + 112, cardW - 40, 24, g_pal.bg_panel);
        text(x + 20, y + 124,
             saveFailed ? "The tablet could not save the limits. Tap Apply to try again."
                        : "For fewer alerts, tap +. Tap ON/OFF to mute a channel.",
             saveFailed ? g_pal.amber : g_pal.text_muted, BM_FONT_14);
        tab5_fb_mark_dirty(x + 20, y + 112, cardW - 40, 24);
    }

    // Repeat only on the button where the touch started.
    static int held;
    static uint32_t last, delay, lastLive;
    if (full || reset || save || allRowsDirty) held = 0;
    const auto now = tab5_hal_millis();
    const bool liveTick = full || (now - lastLive >= 200u);
    if (liveTick) lastLive = now;
    const auto snap = capture::liveSnapshot();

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

    const int rowStart = y + 140;
    const int rowH = port ? 128 : 78;
    for (int index = 0; index < 5; ++index) {
        const auto& row = rows[index];
        const int top = rowStart + rowH * index;
        const UiRect minus = port ? rect(x + 18, top + 64, 148, 52) : rect(x + 624, top + 8, 78, 62);
        const UiRect valBox = port ? rect(x + 178, top + 64, 328, 52) : rect(x + 710, top + 8, 144, 62);
        const UiRect plus = port ? rect(x + 518, top + 64, 148, 52) : rect(x + 862, top + 8, 78, 62);
        const UiRect muteBtn = port ? rect(x + 572, top + 8, 92, 46) : rect(x + 530, top + 12, 82, 54);
        const UiRect liveBox = port ? rect(x + 196, top + 6, 366, 50) : rect(x + 210, top + 10, 312, 58);

        int& value = draftLimits.*row.field;
        const int low = capture::MinThresholds.*row.field, high = capture::MaxThresholds.*row.field;
        const int old = value;
        if (pressed(minus, -(index + 1))) value = ui_clampi(value - row.step, low, high);
        if (pressed(plus, index + 1)) value = ui_clampi(value + row.step, low, high);

        bool muteTapped = false;
        const uint16_t bit = channelMuteBit(index);
        if (bit && ui_rect_tapped(muteBtn, t, 0)) {
            draftRoom.mutedMask ^= bit;
            muteTapped = true;
            tab5_audio_play_sfx(TAB5_SFX_CLICK);
        }
        const bool muted = bit && ((draftRoom.mutedMask & bit) == bit);

        if (value != old) {
            draftRoom.preset = detectPreset(draftLimits);
            const RoomPreset activePreset = draftRoom.preset;
            for (int i = 0; i < 3; ++i) {
                ui_draw_pill(presetBtn[i], kPresetNames[i], g_pal.primary, activePreset == kPresets[i], BM_FONT_18);
                ui_mark_rect_dirty(presetBtn[i]);
            }
        }

        if (full) {
            bm_hline(x + 18, top, cardW - 36, g_pal.line);
            ui_trace_icon(row.icon, x + 32, top + (port ? 30 : 38), g_pal.primary, g_pal.bg_panel);
            text(x + 56, top + (port ? 30 : 38), row.name, g_pal.text_primary, BM_FONT_24);
        }
        if (full || allRowsDirty || muteTapped || liveTick || value != old) {
            drawLimitLiveRow(index, liveBox, snap, value, muted, port);
        }
        if (bit && (full || allRowsDirty || muteTapped)) {
            ui_draw_pill(muteBtn, muted ? "OFF" : "ON", muted ? g_pal.line : g_pal.primary, !muted, BM_FONT_18);
            ui_mark_rect_dirty(muteBtn);
        }
        if (!full && !allRowsDirty && value == old) continue;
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
        const int left = valBox.x + valBox.w / 2 - (width + 8 + bm_text_width(row.unit, BM_FONT_18)) / 2;
        bm_fill_rect(valBox.x, valBox.y, valBox.w, valBox.h, g_pal.bg_inset);
        text(left, valBox.y + valBox.h / 2, digits, g_pal.primary, BM_FONT_40);
        text(left + width + 8, valBox.y + valBox.h / 2 + 8, row.unit, g_pal.text_primary);
        tab5_fb_mark_dirty(minus.x, minus.y, plus.x + plus.w - minus.x, minus.h);
    }
}

void learnView(const tab5_touch_state_t* t, bool full) {
    const auto ls = capture::learnStatus();
    if (ls.phase == capture::LearnPhase::Idle) {
        ui_request_full_redraw();
        return;
    }
    const bool port = ui_is_portrait();
    const int cardW = port ? 672 : 960;
    const int cardH = port ? 780 : 584;
    const int x = (g_fb_w - cardW) / 2;
    const int y = (g_fb_h + UI_TOPBAR_H - cardH) / 2;
    const int by = y + cardH - 100;
    const int bh = 76;

    // Handle taps per phase before drawing.
    if (ls.phase == capture::LearnPhase::StepBack) {
        const int bw = (cardW - 84) / 2;
        const UiRect cancelBtn = rect(x + 32, by, bw, bh);
        const UiRect skipBtn = rect(x + 52 + bw, by, bw, bh);
        if (ui_rect_tapped(cancelBtn, t, 0)) {
            capture::cancelLearn();
            open_panel(learnFromLimits ? TracePanel::Limits : TracePanel::Main);
            return;
        }
        if (ui_rect_tapped(skipBtn, t, 0)) {
            // Suppress click SFX right before Sampling so I2S stays silent.
            capture::skipStepBack();
            ui_request_full_redraw();
            return;
        }
    } else if (ls.phase == capture::LearnPhase::Sampling) {
        const UiRect cancelBtn = rect(x + 32, by, cardW - 64, bh);
        if (ui_rect_tapped(cancelBtn, t, 0)) {
            capture::cancelLearn();
            open_panel(learnFromLimits ? TracePanel::Limits : TracePanel::Main);
            return;
        }
    } else {
        const int colW = (cardW - 88) / 3;
        const UiRect b0 = rect(x + 32, by, colW, bh);
        const UiRect b1 = rect(x + 32 + colW + 12, by, colW, bh);
        const UiRect b2 = rect(x + 32 + 2 * (colW + 12), by, colW, bh);
        if (ls.armAfter) {
            if (ui_rect_tapped(b0, t, 0)) {
                capture::cancelLearn();
                open_panel(TracePanel::Main);
                return;
            }
            if (ui_rect_tapped(b1, t, 0)) {
                draftLimits = ls.suggested;
                draftRoom = capture::roomConfig();
                draftRoom.preset = detectPreset(draftLimits);
                saveFailed = false;
                capture::cancelLearn();
                open_panel(TracePanel::Limits);
                return;
            }
            if (ui_rect_tapped(b2, t, 0)) {
                capture::skipVerdictArmNow();
                open_panel(TracePanel::Main, false);
                return;
            }
        } else {
            if (ui_rect_tapped(b0, t, 0)) {
                capture::cancelLearn();
                open_panel(learnFromLimits ? TracePanel::Limits : TracePanel::Main);
                return;
            }
            if (ui_rect_tapped(b1, t, 0)) {
                if (learnFromLimits) {
                    draftLimits = ls.suggested;
                    draftRoom.preset = detectPreset(draftLimits);
                    capture::cancelLearn();
                    open_panel(TracePanel::Limits);
                } else {
                    capture::setThresholds(ls.suggested);
                    auto rc = capture::roomConfig();
                    rc.preset = detectPreset(ls.suggested);
                    capture::setRoomConfig(rc);
                    capture::cancelLearn();
                    open_panel(TracePanel::Main);
                }
                return;
            }
            if (ui_rect_tapped(b2, t, 0)) {
                capture::cancelLearn();
                open_panel(learnFromLimits ? TracePanel::Limits : TracePanel::Main);
                return;
            }
        }
    }

    static capture::LearnPhase prevPhase = capture::LearnPhase::Idle;
    static uint32_t prevRedrawMs = 0;
    const uint32_t now = tab5_hal_millis();
    if (!full && ls.phase == prevPhase && now - prevRedrawMs < 100u) return;
    prevPhase = ls.phase;
    prevRedrawMs = now;

    const auto snap = capture::liveSnapshot();
    const uint16_t accent = ls.phase == capture::LearnPhase::StepBack ? g_pal.amber
                          : ls.phase == capture::LearnPhase::Sampling ? g_pal.primary
                          : ls.anyNoisy                               ? g_pal.amber
                                                                      : g_pal.secondary;
    bm_fill_rect(x, y, cardW, cardH, g_pal.bg_panel);
    bm_fill_rect(x, y, cardW, 4, accent);
    bm_draw_rect(x, y, cardW, cardH, g_pal.line);

    if (ls.phase == capture::LearnPhase::StepBack) {
        const int remSec = ls.phaseDurationMs > ls.elapsedMs
                         ? int((ls.phaseDurationMs - ls.elapsedMs + 999u) / 1000u)
                         : 0;
        const float frac = ls.phaseDurationMs ? ui_clampf(float(ls.elapsedMs) / float(ls.phaseDurationMs), 0.f, 1.f) : 1.f;
        text(x + cardW / 2, y + 54, "STEP BACK", g_pal.amber, BM_FONT_40, BM_ALIGN_MID_CENTER);
        text(x + cardW / 2, y + 108, "Step back and stay still...", g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_CENTER);
        char big[16];
        snprintf(big, sizeof(big), "%d s", remSec);
        text(x + cardW / 2, y + 205, big, g_pal.amber, BM_FONT_40, BM_ALIGN_MID_CENTER);
        ui_draw_gauge_bar(x + 48, y + 264, cardW - 96, 22, frac, g_pal.amber);
        text(x + cardW / 2, y + 324,
             ls.elapsedMs >= 3500u ? "Muting speaker before listening..." : "Waking camera and radio...",
             g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_CENTER);
        const int bw = (cardW - 84) / 2;
        ui_draw_pill(rect(x + 32, by, bw, bh), "Cancel", g_pal.primary, false, BM_FONT_24);
        ui_draw_button(rect(x + 52 + bw, by, bw, bh), "Skip", g_pal.primary, g_pal.text_dark, BM_FONT_24);
        ui_mark_rect_dirty(rect(x, y, cardW, cardH));
        return;
    }

    static constexpr const char* kChNames[4] = {"Sound", "Vibration", "Motion", "Radio"};
    static constexpr const char* kChUnits[4] = {"dB", "mg", "%", "dB"};
    static constexpr TraceIcon kChIcons[4] = {TraceIcon::Mic, TraceIcon::Pke, TraceIcon::Camera, TraceIcon::Radio};

    if (ls.phase == capture::LearnPhase::Sampling) {
        const float frac = ls.phaseDurationMs ? ui_clampf(float(ls.elapsedMs) / float(ls.phaseDurationMs), 0.f, 1.f) : 0.f;
        text(x + 32, y + 48, "LEARNING ROOM", g_pal.primary, BM_FONT_40);
        char secText[24];
        snprintf(secText, sizeof(secText), "%u / %u s", unsigned(ls.elapsedMs / 1000u), unsigned(ls.phaseDurationMs / 1000u));
        text(x + cardW - 32, y + 48, secText, g_pal.text_muted, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        text(x + 32, y + 96,
             ls.waitingForRadio ? "Waiting for radio scan..." : "Stay quiet while GhostTrap listens...",
             ls.waitingForRadio ? g_pal.amber : g_pal.text_primary, BM_FONT_24);
        ui_draw_gauge_bar(x + 32, y + 132, cardW - 64, 18, frac, ls.waitingForRadio ? g_pal.amber : g_pal.primary);

        const int gridY = y + 174;
        const int cellW = (cardW - 80) / 2;
        const int cellH = (by - gridY - 36) / 2;
        for (int i = 0; i < 4; ++i) {
            const UiRect c = rect(x + 32 + (i % 2) * (cellW + 16), gridY + (i / 2) * (cellH + 16), cellW, cellH);
            const auto& ch = snap.ch[i];
            const bool muted = ch.muted;
            const uint16_t badgeCol = muted ? g_pal.text_muted
                                    : ch.state >= 2 ? g_pal.amber
                                    : ch.state == 1 ? g_pal.secondary
                                                    : g_pal.primary;
            bm_fill_rect(c.x, c.y, c.w, c.h, g_pal.bg_inset);
            bm_draw_rect(c.x, c.y, c.w, c.h, badgeCol);
            ui_trace_icon(kChIcons[i], c.x + 26, c.y + 32, badgeCol, g_pal.bg_inset);
            text(c.x + 50, c.y + 32, kChNames[i], g_pal.text_primary, BM_FONT_24);
            const char* pill = muted ? "Muted" : ch.state >= 2 ? "Busy" : ch.state == 1 ? "Calm" : "Listening";
            text(c.x + c.w - 16, c.y + 32, pill, badgeCol, BM_FONT_18, BM_ALIGN_MID_RIGHT);
            char detail[48];
            if (muted) snprintf(detail, sizeof(detail), "Off for capture");
            else if (i == 0) snprintf(detail, sizeof(detail), "Floor %d dB | Now +%d dB", int(lroundf(ch.floor)), int(lroundf(ch.current)));
            else if (i == 1) snprintf(detail, sizeof(detail), "Floor %d mg | Now %d mg", int(lroundf(ch.floor)), int(lroundf(ch.current)));
            else if (i == 2) snprintf(detail, sizeof(detail), ch.available ? "Now %d%% changed" : "Warming camera...", int(lroundf(ch.current)));
            else snprintf(detail, sizeof(detail), "Wi-Fi %u scans | BLE %u scans", unsigned(ls.wifiScans), unsigned(ls.bleScans));
            text(c.x + 16, c.y + c.h - 30, detail, g_pal.text_muted, BM_FONT_18);
        }
        ui_draw_pill(rect(x + 32, by, cardW - 64, bh), "Cancel", g_pal.primary, false, BM_FONT_24);
        ui_mark_rect_dirty(rect(x, y, cardW, cardH));
        return;
    }

    // Verdict (armAfter == true) or Done (standalone Room Check / Match Room).
    text(x + 32, y + 46, ls.anyNoisy ? "ROOM CHECKED" : "ROOM CALM!", accent, BM_FONT_40);
    if (ls.armAfter) {
        const int rem = ls.phaseDurationMs > ls.elapsedMs ? int((ls.phaseDurationMs - ls.elapsedMs + 999u) / 1000u) : 0;
        char armTxt[28];
        snprintf(armTxt, sizeof(armTxt), "Arming in %d s...", rem);
        text(x + cardW - 32, y + 46, armTxt, g_pal.amber, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    }
    const char* sum = ls.summary[0] ? ls.summary : (ls.anyNoisy ? "Some sensors are busy." : "All sensors look calm.");
    const BmFontId sumFont = bm_text_width(sum, BM_FONT_24) <= cardW - 64 ? BM_FONT_24 : BM_FONT_18;
    text(x + 32, y + 92, sum, ls.anyNoisy ? g_pal.amber : g_pal.secondary, sumFont);
    if (ls.armAfter && ls.phaseDurationMs) {
        const float frac = ui_clampf(float(ls.elapsedMs) / float(ls.phaseDurationMs), 0.f, 1.f);
        ui_draw_gauge_bar(x + 32, y + 124, cardW - 64, 14, frac, accent);
    }

    const int gridY = y + (ls.armAfter ? 156 : 132);
    const int cellW = (cardW - 80) / 2;
    const int cellH = (by - gridY - 36) / 2;
    for (int i = 0; i < 4; ++i) {
        const UiRect c = rect(x + 32 + (i % 2) * (cellW + 16), gridY + (i / 2) * (cellH + 16), cellW, cellH);
        const auto& v = ls.ch[i];
        const bool muted = snap.ch[i].muted;
        const uint16_t col = muted ? g_pal.text_muted
                           : v.tooDark || v.noisy ? g_pal.amber
                           : v.sampled ? g_pal.secondary
                                       : g_pal.text_muted;
        bm_fill_rect(c.x, c.y, c.w, c.h, g_pal.bg_inset);
        bm_draw_rect(c.x, c.y, c.w, c.h, col);
        ui_trace_icon(kChIcons[i], c.x + 26, c.y + 30, col, g_pal.bg_inset);
        text(c.x + 50, c.y + 30, kChNames[i], g_pal.text_primary, BM_FONT_24);
        const char* statusTag = muted ? "Muted"
                              : v.tooDark ? "Too dark"
                              : v.noisy ? (ls.autoAdjusted ? "Auto-tuned" : "Noisy")
                              : v.sampled ? "Calm"
                                          : "No data";
        text(c.x + c.w - 16, c.y + 30, statusTag, col, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        char line1[48], line2[48];
        if (muted) {
            snprintf(line1, sizeof(line1), "Off for capture");
            line2[0] = 0;
        } else if (v.tooDark) {
            snprintf(line1, sizeof(line1), "Turn on a lamp for Motion!");
            snprintf(line2, sizeof(line2), "Limit %d%%", v.suggestedLimit);
        } else {
            snprintf(line1, sizeof(line1), "Peak %.1f %s", double(v.residualPeak), kChUnits[i]);
            snprintf(line2, sizeof(line2), "Limit %d %s", v.suggestedLimit, kChUnits[i]);
        }
        text(c.x + 16, c.y + c.h - 48, line1, g_pal.text_primary, BM_FONT_18);
        if (line2[0]) text(c.x + 16, c.y + c.h - 22, line2, g_pal.text_muted, BM_FONT_14);
    }

    const int colW = (cardW - 88) / 3;
    const UiRect b0 = rect(x + 32, by, colW, bh);
    const UiRect b1 = rect(x + 32 + colW + 12, by, colW, bh);
    const UiRect b2 = rect(x + 32 + 2 * (colW + 12), by, colW, bh);
    const BmFontId bfont = port ? BM_FONT_18 : BM_FONT_24;
    if (ls.armAfter) {
        ui_draw_pill(b0, "Cancel", g_pal.primary, false, bfont);
        ui_draw_pill(b1, "Adjust", g_pal.amber, false, bfont);
        ui_draw_button(b2, "Arm now", g_pal.primary, g_pal.text_dark, bfont);
    } else {
        ui_draw_pill(b0, "Keep mine", g_pal.primary, false, bfont);
        ui_draw_pill(b1, "Use room limits", g_pal.amber, false, BM_FONT_18);
        ui_draw_button(b2, "Done", g_pal.primary, g_pal.text_dark, bfont);
    }
    ui_mark_rect_dirty(rect(x, y, cardW, cardH));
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
    const int lastW = w * 56 / 100 - 4;
    const UiRect lastCaptureBtn = rect(x, y + 452, lastW, 60);
    const UiRect roomCheckBtn = rect(x + lastW + 8, y + 452, w - lastW - 8, 60);
    auto state = capture::status();
    const auto selected = capture::options();
    const bool card = tab5_storage_get_state()->sd_mounted;
    const bool hasError = state.error[0] != '\0' || state.phase == capture::Phase::Error;
    const bool cardReady = card && !hasError;
    const bool dimmed = ui_is_dimmed();
    if (!armed) {
        if (ui_plots_touch(area, t, false)) return;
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
            origVol = tab5_audio_get_volume();
            draftVol = origVol;
            volEditing = true;
            origMotionSound = tab5_audio_get_motion_sound();
            draftMotionSound = origMotionSound;
            saveFailed = false;
            open_panel(TracePanel::Options);
            return;
        }
        if (ui_rect_tapped(limits, t, 0)) {
            draftLimits = capture::thresholds();
            draftRoom = capture::roomConfig();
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
        if (!state.loading && card && !hasError) {
            if (ui_rect_tapped(roomCheckBtn, t, 0)) {
                learnFromLimits = false;
                capture::startLearn(false);
                ui_request_full_redraw();
                return;
            }
            if (ui_rect_tapped(lastCaptureBtn, t, 0)) {
                ui_trace_review(capture::sessionCount() > 0);
                return;
            }
        } else if (ui_rect_tapped(latest, t, 0) && !state.loading) {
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
            }
            return;
        }
        if (ui_rect_tapped(arm, t, 0) && !state.loading) {
            if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
                tab5_grove_ghost_arm_tripwire(false);
            }
            if (capture::roomConfig().learnOnArm) {
                learnFromLimits = false;
                capture::startLearn(true, minutes * 60);
            } else {
                capture::start(minutes * 60);
            }
            ui_request_full_redraw();
            return;
        }
    } else if (ui_rect_tapped(arm, t, 0)) {
        capture::stop();
        state = capture::status();
    }

    ui_plots_frame(area, full, armed);
    const auto now = tab5_hal_millis();
    const auto diag = armed ? capture::armedDiagnostics() : capture::ArmedDiagnostics{};
    const auto liveSnap = !armed ? capture::liveSnapshot() : capture::LiveSnapshot{};
    const bool noisyNow = !armed && anyChannelNoisy(liveSnap);
    static capture::Phase phase;
    static int count = -1;
    static uint32_t elapsed, saved, findings;
    static uint16_t sources, lastCulprit, lastEarly, lastGuarded;
    static bool loading, mediaFull, savingFrames, lastCard, lastDim, lastNoisy;
    static char lastError[sizeof(state.error)];
    static bool hadUsbCamera, hadUsbMic;
    const bool usbCamera = armed && accessories::usingCamera();
    const bool usbMic = armed && accessories::usingMic();
    const int sessions = capture::sessionCount();
    const bool changed = full || usbCamera != hadUsbCamera || usbMic != hadUsbMic ||
                         phase != state.phase || loading != state.loading || count != sessions ||
                         mediaFull != state.mediaFull || savingFrames != state.motionFrames ||
                         card != lastCard || dimmed != lastDim || noisyNow != lastNoisy ||
                         (armed && (lastEarly != diag.earlyFloodMask || lastGuarded != diag.floodGuardedMask)) ||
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
        if (findings != state.findings || lastCulprit != diag.lastSources) {
            findings = state.findings;
            lastCulprit = diag.lastSources;
            clear(rect(x + 112, y + 206, w - 112, 38));
            const char* who = shortSourceLabel(lastCulprit);
            if (findings && who[0]) snprintf(buf, sizeof buf, "%u (%s)", unsigned(findings), who);
            else snprintf(buf, sizeof buf, "%u", unsigned(findings));
            const BmFontId f = bm_text_width(buf, BM_FONT_24) <= w - 120 ? BM_FONT_24 : BM_FONT_18;
            text(x + w, y + 224, buf, g_pal.secondary, f, BM_ALIGN_MID_RIGHT);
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
    lastCulprit = diag.lastSources;
    lastEarly = diag.earlyFloodMask;
    lastGuarded = diag.floodGuardedMask;
    saved = state.saved;
    lastCard = card;
    lastDim = dimmed;
    lastNoisy = noisyNow;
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
        const char* who = shortSourceLabel(diag.lastSources);
        if (state.findings && who[0]) snprintf(buf, sizeof buf, "%u (%s)", unsigned(state.findings), who);
        else snprintf(buf, sizeof buf, "%u", unsigned(state.findings));
        const BmFontId ff = bm_text_width(buf, BM_FONT_24) <= w - 120 ? BM_FONT_24 : BM_FONT_18;
        text(x + w, y + 224, buf, g_pal.secondary, ff, BM_ALIGN_MID_RIGHT);
        if (state.temporary) {
            text(x, y + 280, "Memory only", g_pal.amber);
            text(x + w, y + 280, "No files", fg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        } else {
            text(x, y + 280, "Saved on card", g_pal.text_muted);
            snprintf(buf, sizeof buf, "%u s", unsigned(state.saved));
            text(x + w, y + 280, buf, fg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
        if (state.mediaFull) {
            text(x, y + 317, "Low space. Saving readings only.", g_pal.amber);
        } else if (diag.earlyFloodMask && state.elapsed <= 45u) {
            snprintf(buf, sizeof buf, "Noisy %s! Stop & Match Room", shortSourceLabel(diag.earlyFloodMask));
            text(x, y + 317, buf, g_pal.amber);
        } else if (diag.floodGuardedMask) {
            snprintf(buf, sizeof buf, "Auto-quieted steady %s", shortSourceLabel(diag.floodGuardedMask));
            text(x, y + 317, buf, g_pal.amber);
        } else if (phase == capture::Phase::Running && (usbCamera || usbMic)) {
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
    const bool customLimits = isCustomLimitsOrRoom(capture::thresholds(), capture::roomConfig());
    button(limits, "Alert limits", customLimits, TraceIcon::Pke, noisyNow);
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
        capture::Session recent{};
        if (count && capture::session(0, recent)) {
            snprintf(buf, sizeof buf, "Last (%u)", unsigned(recent.findings));
        } else {
            snprintf(buf, sizeof buf, "Review");
        }
        button(lastCaptureBtn, buf, false, TraceIcon::Folder);
        button(roomCheckBtn, "Room check", false, TraceIcon::Pke, noisyNow);
    }
}
} // namespace

TracePanel ui_trace_panel() {
    return panel;
}

void ui_trace_home() {
    if (panel == TracePanel::Review) ui_review_close();
    if (volEditing) {
        volEditing = false;
        tab5_audio_set_volume(origVol);
    }
    panel = TracePanel::Main;
    ui_request_full_redraw();
}

void ui_trace_review(bool latest) {
    panel = TracePanel::Review;
    ui_review_open(latest);
    ui_request_full_redraw();
}

void ui_trace_frame(const tab5_touch_state_t* touch, bool full) {
    if (capture::learnStatus().phase != capture::LearnPhase::Idle) {
        learnView(touch, full);
        return;
    }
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
