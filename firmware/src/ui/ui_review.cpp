#include "ui_review.h"
#include "ui_trace.h"
#include "ui_temperature.h"
#include "ui_usb_banner.h"
#include "tab5_audio_gain.h"
#include "tab5_fft.h"
#include <atomic>
#include <math.h>
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <time.h>

namespace {
using capture::Finding;
using capture::ReplayState;
using capture::Session;

enum class View {
    Scan, Open, Library, Findings, Readings, Motion, Photo, Trends, Temperature, Spectrum, Sensors,
    Delete, Preview, Confirm, Deleting, DeletingAll, Canceling
};
enum class Action {
    Home, Refresh, Page, Open, Sessions, Filter, Timeline, Select, Star,
    Readings, Findings, Shift, Motion, Position, Pause, Play, PlayMode, Volume, MotionSound, Photo, Back, Trends, Temperature, Spectrum, Sensors, SoundPage, Mode, Seek,
    Delete, DeleteFinding, DeleteHunt, Cancel, Confirm, DeleteAll, DeleteAllCancel, Retune
};
enum class Mode { Trails, Camera, Grid };
enum class Playback { Idle, LoadSound, LoadPhoto, Playing, Switching };
enum class MotionAudioLoad : uint8_t { Idle, Loading, Ready, Failed };
enum class MotionAudioPlay : uint8_t { Idle, Started, Finished };
enum Filter { All, Sound, Vibration, Motion, Radio, Linked, Starred, PortA, FilterCount };

constexpr uint16_t RadioMask = capture::Wifi | capture::Ble;
constexpr uint16_t PortMask = capture::Thermal | capture::Ncir | capture::Distance | capture::Emf;
constexpr uint16_t SoundColor = BM_RGB565(0x61, 0xea, 0xc1);
constexpr uint16_t VibrationColor = BM_RGB565(0xf9, 0xc1, 0x5f);
constexpr uint16_t MotionColor = BM_RGB565(0x72, 0xbe, 0xff);
constexpr uint16_t RadioColor = BM_RGB565(0xc1, 0xa0, 0xfc);

struct Channel {
    const char* name;
    const char* unit;
    uint16_t mask;
    TraceIcon icon;
    uint16_t color;
    float Finding::*value;
    float low, high;
};
constexpr Channel channels[] = {
    {"Sound",     "dB", capture::Sound,     TraceIcon::Mic,    SoundColor,     &Finding::db,        30, 90},
    {"Vibration", "mg", capture::Vibration, TraceIcon::Pke,    VibrationColor, &Finding::mg,         0, 150},
    {"Motion",    "%",  capture::Motion,    TraceIcon::Camera, MotionColor,    &Finding::motion,     0, 100},
    {"Wi-Fi",     "dB", capture::Wifi,      TraceIcon::Radio,  RadioColor,     &Finding::wifiDelta,  0, 12},
    {"BLE",       "dB", capture::Ble,       TraceIcon::Radio,  RadioColor,     &Finding::bleDelta,   0, 12}
};

struct Target {
    UiRect area;
    Action action;
    int value;
};

// An eight-hour file fits in 16 bits. Filter changes rebuild the index once.
struct Match { uint16_t index, at; };
static Match* matches;
static int count, cursor;
static uint8_t peaks[320];
static Session run;
static Finding selected;
static time_t start;
static View view;
static capture::DeletePreview deletion;
static uint32_t confirmStart;
static bool confirmReady;
static UiRect confirmArea;
static Filter filter;
static bool hasPortFindings;
static int firstSession, sessionIndex, sessions;
static uint32_t second;
static bool latest, redraw, playing;
static char error[96];
static Target targets[40];
static int targetCount;
static UiRect grid, seekBar;
static Mode mode;
static bool seeking;
static capture::Replay replay;
static ReplayState replayState;
static capture::Media media;
static capture::Media cachedSound;
static bool soundExpanded;
static uint32_t soundTargetAt = UINT32_MAX;
static tab5_evp_mode_t activeClipMode = TAB5_EVP_IDLE;
static tab5_evp_mode_t pendingSwitchMode = TAB5_EVP_IDLE;
static Playback playback;
static View photoSource;
static const char* mediaError;
static MotionAudioLoad motionAudioLoad;
static MotionAudioPlay motionAudioPlay;
static const char* motionAudioError;
static int step, imageStep;
static ReplayState frameState;
static uint32_t lastFrame, frameRemainder;
static capture::SessionNote sessionNoteInfo;
static bool retuneApplied;
static char retuneConfirmText[64];
static uint8_t deleteAllTaps;
static uint32_t deleteAllTapAt;
static bool deleteAllWaitRelease;
static UiRect deleteAllBtnArea;
static char libraryNotice[96];
static bool libraryNoticeWarn;
static uint32_t lastDeleteAllDone = UINT32_MAX;
static std::atomic<bool> s_review_open{false};
static std::atomic<bool> s_review_delete_busy{false};
static std::atomic<bool> s_external_change_pending{false};
static std::atomic<uint32_t> s_external_change_id{0};

void syncReviewDeleteFlag() {
    const bool busyDelete = s_review_open.load(std::memory_order_relaxed) &&
                            (view == View::Delete || view == View::Preview ||
                             view == View::Confirm || view == View::Deleting ||
                             view == View::DeletingAll || view == View::Canceling);
    s_review_delete_busy.store(busyDelete, std::memory_order_release);
}

UiRect box(int x, int y, int w, int h) {
    return {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
}

UiRect column(UiRect row, int i, int n, int gap = 12) {
    int left = (row.w + gap) * i / n;
    int right = (row.w + gap) * (i + 1) / n;
    return box(row.x + left, row.y, right - left - gap, row.h);
}

UiRect footer() {
    return ui_is_portrait() ? box(24, 1165, 672, 92) : box(33, 618, 1214, 78);
}

void fill(UiRect r, uint16_t color) {
    bm_fill_rect(r.x, r.y, r.w, r.h, color);
}

void label(int x, int y, const char* text, uint16_t color,
           BmFontId font = BM_FONT_18, BmTextAlign align = BM_ALIGN_MID_LEFT) {
    bm_draw_string(x, y, text, color, g_pal.bg_ink, font, align);
}

void center(int y, const char* text, uint16_t color, BmFontId font = BM_FONT_24) {
    label(g_fb_w / 2, y, text, color, font, BM_ALIGN_MID_CENTER);
}

void target(UiRect r, Action action, int value = 0) {
    if (targetCount < (int)(sizeof(targets) / sizeof(targets[0]))) {
        targets[targetCount++] = {r, action, value};
    }
}

enum Style { Plain, Active, Primary, Disabled, Warning, Danger };

void drawButton(UiRect r, const char* text, Style style) {
    const uint16_t bg = style == Primary ? g_pal.primary :
                        style == Danger  ? g_pal.alert :
                        style == Active  ? g_pal.bg_elevated : g_pal.bg_panel;
    const uint16_t fg = style == Primary ? g_pal.bg_ink :
                        style == Danger  ? g_pal.text_dark :
                        style == Active  ? g_pal.primary :
                        style == Disabled ? g_pal.line :
                        style == Warning ? g_pal.alert : g_pal.text_primary;
    fill(r, bg);
    bm_draw_rect(r.x, r.y, r.w, r.h, (style == Warning || style == Danger) ? g_pal.alert :
                 style == Active || style == Primary ? g_pal.primary : g_pal.line);
    BmFontId font = r.h > 60 && bm_text_width(text, BM_FONT_24) < r.w - 16 ? BM_FONT_24 : BM_FONT_18;
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, text, fg, bg, font, BM_ALIGN_MID_CENTER);
}

void button(UiRect r, const char* text, Action action, int value = 0, Style style = Plain) {
    drawButton(r, text, style);
    if (style != Disabled) target(r, action, value);
}

void mediaButton(UiRect r, Action action, uint32_t at, bool primary) {
    const bool stop = playback == Playback::Playing || playback == Playback::LoadSound;
    const char* text = action == Action::Photo ? "View photo" : action == Action::Motion ? "Motion replay" :
                       stop ? "Stop sound" : "Play sound";
    const auto fg = primary ? g_pal.bg_ink : g_pal.text_primary;
    const auto bg = primary ? g_pal.primary : g_pal.bg_panel;
    const auto font = bm_text_width(text, BM_FONT_24) + 60 < r.w ? BM_FONT_24 : BM_FONT_18;
    const int x = r.x + (r.w - bm_text_width(text, font) - 42) / 2;
    const int y = r.y + r.h / 2;
    fill(r, bg);
    bm_draw_rect(r.x, r.y, r.w, r.h, primary ? g_pal.primary : g_pal.line);
    if (action == Action::Photo) ui_trace_icon(TraceIcon::Camera, x + 14, y, fg, bg);
    else if (action == Action::Motion) ui_trace_icon(TraceIcon::Grid, x + 14, y, fg, bg);
    else if (stop) bm_fill_rect(x + 4, y - 10, 20, 20, fg);
    else bm_fill_triangle(x + 5, y - 13, x + 5, y + 13, x + 25, y, fg);
    bm_draw_string(x + 42, y, text, fg, bg, font, BM_ALIGN_MID_LEFT);
    target(r, action, at);
}

void drawMotionSoundStatus();

void stopMotionAudio() {
    if (motionAudioPlay == MotionAudioPlay::Started || tab5_audio_clip_playing()) tab5_audio_stop_clip();
    motionAudioPlay = MotionAudioPlay::Idle;
    if (motionAudioLoad == MotionAudioLoad::Ready && motionAudioError) {
        motionAudioError = nullptr;
        if (grid.w) drawMotionSoundStatus();
    }
}

void stopSoundPlaybackOnly() {
    if (playback == Playback::Playing || playback == Playback::Switching) tab5_audio_stop_clip();
    activeClipMode = TAB5_EVP_IDLE;
    pendingSwitchMode = TAB5_EVP_IDLE;
    if (playback == Playback::Playing || playback == Playback::Switching) playback = Playback::Idle;
}

void stopMedia() {
    if (playback == Playback::Playing || playback == Playback::Switching ||
        motionAudioPlay == MotionAudioPlay::Started) tab5_audio_stop_clip();
    if (playback == Playback::LoadSound || playback == Playback::LoadPhoto) capture::cancelMedia();
    media = {};
    cachedSound = {};
    soundExpanded = false;
    soundTargetAt = UINT32_MAX;
    activeClipMode = TAB5_EVP_IDLE;
    pendingSwitchMode = TAB5_EVP_IDLE;
    mediaError = nullptr;
    playback = Playback::Idle;
    motionAudioLoad = MotionAudioLoad::Idle;
    motionAudioPlay = MotionAudioPlay::Idle;
    motionAudioError = nullptr;
}

void requestMedia(uint32_t at, bool sound) {
    if (capture::requestMedia(at, sound)) {
        playback = sound ? Playback::LoadSound : Playback::LoadPhoto;
    } else {
        if (sound) activeClipMode = TAB5_EVP_IDLE;
        mediaError = "The card is busy. Try again.";
    }
}

void startCachedPlayback(tab5_evp_mode_t clipMode) {
    if (!cachedSound.samples || !cachedSound.count) return;
    mediaError = nullptr;
    const bool ok = clipMode == TAB5_EVP_PLAY_NORMAL
        ? tab5_audio_play_clip(cachedSound.samples.get(), cachedSound.count)
        : tab5_audio_play_clip_mode(cachedSound.samples.get(), cachedSound.count, clipMode);
    if (!ok) {
        activeClipMode = TAB5_EVP_IDLE;
        pendingSwitchMode = TAB5_EVP_IDLE;
        playback = Playback::Idle;
        mediaError = "Cannot play the sound clip. Try again.";
    } else {
        activeClipMode = clipMode;
        pendingSwitchMode = TAB5_EVP_IDLE;
        playback = Playback::Playing;
    }
    redraw = true;
}

constexpr uint8_t kVolSteps[11] = {0, 26, 51, 77, 102, 128, 153, 179, 204, 230, 255};

int volumeStep(uint8_t vol) {
    return ui_clampi((int(vol) * 10 + 127) / 255, 0, 10);
}

void formatVolume(char* out, size_t cap, int step) {
    if (step <= 0) snprintf(out, cap, "Muted");
    else snprintf(out, cap, "%d%%", step * 10);
}

void drawVolStepButton(UiRect r, const char* sym, int delta, bool enabled) {
    const uint16_t bg = g_pal.bg_panel;
    const uint16_t fg = enabled ? g_pal.text_primary : g_pal.line;
    fill(r, bg);
    bm_draw_rect(r.x, r.y, r.w, r.h, enabled ? g_pal.primary : g_pal.line);
    const BmFontId font = r.h >= 60 ? BM_FONT_40 : BM_FONT_24;
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, sym, fg, bg, font, BM_ALIGN_MID_CENTER);
    if (enabled) target(r, Action::Volume, delta);
}

void drawVolumeControl(UiRect r) {
    const int step = volumeStep(tab5_audio_get_volume());
    char volStr[12];
    formatVolume(volStr, sizeof(volStr), step);
    const uint16_t fillCol = step > 0 ? g_pal.primary : g_pal.text_muted;

    if (r.w >= 460) {
        fill(r, g_pal.bg_panel);
        bm_draw_rect(r.x, r.y, r.w, r.h, g_pal.line);
        bm_draw_string(r.x + 18, r.y + r.h / 2, "Vol", g_pal.text_primary, g_pal.bg_panel,
                       BM_FONT_24, BM_ALIGN_MID_LEFT);
        const int btnW = 76;
        const int readW = 112;
        const int gap = 8;
        const int pad = 6;
        const int rightEdge = r.x + r.w - 8;
        const UiRect plusR = box(rightEdge - btnW, r.y + pad, btnW, r.h - 2 * pad);
        const UiRect readR = box(plusR.x - gap - readW, r.y + pad, readW, r.h - 2 * pad);
        const UiRect minusR = box(readR.x - gap - btnW, r.y + pad, btnW, r.h - 2 * pad);
        const int barX = r.x + 76;
        const int barW = minusR.x - barX - 16;
        if (barW >= 40) {
            ui_draw_gauge_bar(barX, r.y + r.h / 2 - 7, barW, 14, step / 10.0f, fillCol);
        }
        drawVolStepButton(minusR, "-", -1, step > 0);
        fill(readR, g_pal.bg_inset);
        bm_draw_rect(readR.x, readR.y, readR.w, readR.h, g_pal.line);
        bm_draw_string(readR.x + readR.w / 2, readR.y + readR.h / 2, volStr,
                       fillCol, g_pal.bg_inset, BM_FONT_24, BM_ALIGN_MID_CENTER);
        drawVolStepButton(plusR, "+", 1, step < 10);
        return;
    }

    label(r.x, r.y + r.h / 2, "Vol", g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_LEFT);
    const int left = r.x + 42;
    const int rw = r.w - 42;
    const int gap = 6;
    const int btnW = rw >= 256 ? 68 : 64;
    const int readW = rw - 2 * btnW - 2 * gap;
    const UiRect minusR = box(left, r.y, btnW, r.h);
    const UiRect readR = box(minusR.x + btnW + gap, r.y, readW, r.h);
    const UiRect plusR = box(readR.x + readW + gap, r.y, btnW, r.h);
    drawVolStepButton(minusR, "-", -1, step > 0);
    fill(readR, g_pal.bg_inset);
    bm_draw_rect(readR.x, readR.y, readR.w, readR.h, g_pal.line);
    const BmFontId vf = (readR.h >= 60 && bm_text_width(volStr, BM_FONT_24) <= readR.w - 10)
                      ? BM_FONT_24 : BM_FONT_18;
    const int barH = readR.h >= 60 ? 10 : (readR.h >= 50 ? 8 : 6);
    const int barY = readR.y + readR.h - barH - (readR.h >= 60 ? 8 : 5);
    const int txtY = readR.y + (barY - readR.y) / 2;
    bm_draw_string(readR.x + readR.w / 2, txtY, volStr, fillCol, g_pal.bg_inset, vf, BM_ALIGN_MID_CENTER);
    ui_draw_gauge_bar(readR.x + 8, barY, readR.w - 16, barH, step / 10.0f, fillCol);
    drawVolStepButton(plusR, "+", 1, step < 10);
}

void drawSoundControls(UiRect r, uint32_t at, bool primary) {
    if (!soundExpanded || soundTargetAt != at) {
        mediaButton(r, Action::Play, at, primary);
        return;
    }
    constexpr tab5_evp_mode_t kModes[3] = {
        TAB5_EVP_PLAY_NORMAL, TAB5_EVP_PLAY_HALF_SPEED, TAB5_EVP_PLAY_REVERSE
    };
    constexpr const char* kIdleLabels[3] = {"1x", "0.5x", "Reverse"};
    constexpr const char* kStopLabels[3] = {"Stop 1x", "Stop 0.5x", "Stop Rev"};
    const tab5_evp_mode_t busyMode =
        playback == Playback::Switching ? pendingSwitchMode :
        (playback == Playback::Playing || playback == Playback::LoadSound) ? activeClipMode :
        TAB5_EVP_IDLE;
    const int gap = r.w < 460 ? 8 : 12;
    for (int i = 0; i < 3; ++i) {
        const bool isActive = busyMode == kModes[i];
        button(column(r, i, 3, gap), isActive ? kStopLabels[i] : kIdleLabels[i],
               Action::PlayMode, int(kModes[i]), isActive ? Primary : Active);
    }
}

void pollMedia() {
    if (playback == Playback::Idle) return;
    if (playback == Playback::Switching) {
        if (tab5_audio_clip_playing()) return;
        const auto nextMode = pendingSwitchMode;
        pendingSwitchMode = TAB5_EVP_IDLE;
        playback = Playback::Idle;
        if (nextMode != TAB5_EVP_IDLE && cachedSound.samples) {
            startCachedPlayback(nextMode);
            return;
        }
    } else if (playback == Playback::Playing) {
        if (tab5_audio_clip_playing()) return;
        if (tab5_audio_clip_failed()) mediaError = "The speaker stopped. Try again.";
        activeClipMode = TAB5_EVP_IDLE;
    } else if (playback == Playback::LoadPhoto) {
        const ReplayState state = capture::pollMedia(media);
        if (state == ReplayState::Loading) return;
        if (state != ReplayState::Ready || !media.pixels) {
            media = {};
            mediaError = "Cannot read the photo. Check the card.";
        } else if (view == View::Motion) {
            mode = Mode::Trails;
        }
    } else {
        capture::Media loaded{};
        const ReplayState state = capture::pollMedia(loaded);
        if (state == ReplayState::Loading) return;
        if (state != ReplayState::Ready || !loaded.samples || !loaded.count) {
            activeClipMode = TAB5_EVP_IDLE;
            if (view == View::Motion) {
                motionAudioLoad = MotionAudioLoad::Failed;
                motionAudioError = "Sound clip unavailable";
                lastFrame = tab5_hal_millis();
                frameRemainder = 0;
            } else {
                mediaError = "Cannot read the sound clip. Check the card.";
            }
        } else {
            cachedSound = std::move(loaded);
            playback = Playback::Idle;
            if (view == View::Motion) {
                motionAudioLoad = MotionAudioLoad::Ready;
                motionAudioError = nullptr;
                motionAudioPlay = MotionAudioPlay::Idle;
                lastFrame = tab5_hal_millis();
                frameRemainder = 0;
                redraw = true;
                return;
            }
            if (activeClipMode != TAB5_EVP_IDLE) {
                const auto chosen = activeClipMode;
                activeClipMode = TAB5_EVP_IDLE;
                startCachedPlayback(chosen);
                return;
            }
            redraw = true;
            return;
        }
    }
    playback = Playback::Idle;
    redraw = true;
}

bool motionVisualReady() {
    return view == View::Motion &&
           replayState == ReplayState::Ready &&
           playback != Playback::LoadPhoto &&
           (!replay.motionFrames || imageStep >= 0);
}

void pollMotionAudioLoad() {
    if (!motionVisualReady()) return;
    if (!selected.audio || !tab5_audio_get_motion_sound()) return;
    if (cachedSound.samples && cachedSound.count > 0 && soundTargetAt == selected.at) {
        if (motionAudioLoad != MotionAudioLoad::Ready) {
            motionAudioLoad = MotionAudioLoad::Ready;
            motionAudioError = nullptr;
        }
        return;
    }
    if (motionAudioLoad != MotionAudioLoad::Idle) return;
    if (frameState == ReplayState::Loading || playback != Playback::Idle) return;
    if (capture::requestMedia(selected.at, true)) {
        playback = Playback::LoadSound;
        soundTargetAt = selected.at;
        motionAudioLoad = MotionAudioLoad::Loading;
        motionAudioError = nullptr;
        redraw = true;
    } else {
        motionAudioLoad = MotionAudioLoad::Failed;
        motionAudioError = "Sound clip unavailable";
        redraw = true;
    }
}

int32_t motionTimeMs() {
    if (replay.fps <= 0) return 0;
    const int64_t diff = static_cast<int64_t>(step) - static_cast<int64_t>(replay.trigger);
    const int64_t num = diff * 1000LL;
    const int64_t ms = (num >= 0) ? (num + replay.fps / 2) / replay.fps
                                  : (num - replay.fps / 2) / replay.fps;
    if (ms > INT32_MAX) return INT32_MAX;
    if (ms < INT32_MIN) return INT32_MIN;
    return static_cast<int32_t>(ms);
}

int32_t motionAudioLeadMs() {
    const int16_t raw = selected.readings.data[capture::AudioLead];
    return (raw == capture::MissingValue || raw < 0) ? 0 : static_cast<int32_t>(raw);
}

void pollMotion() {
    if (view != View::Motion || replayState != ReplayState::Loading) return;
    replayState = capture::replay(matches[cursor].index, replay);
    if (replayState == ReplayState::Loading) return;
    redraw = true;
    if (replayState != ReplayState::Ready) return;
    if (!replay.motionFrames) replay.first = 0;
    if (!replay.motionFrames || replay.last < 0) replay.last = replay.steps - 1;
    if (replay.fps <= 0 || replay.first < 0 || replay.last < replay.first || replay.last >= replay.steps) {
        replayState = ReplayState::Missing;
        return;
    }
    frameState = ReplayState::Ready;
    imageStep = -1;
    step = replay.first;
    playing = replay.first < replay.last;
    // The card reader owns the recording. Reserve space for only the displayed frame.
    if (replay.motionFrames) {
        constexpr size_t bytes = capture::MotionWidth * capture::MotionHeight * sizeof(uint16_t);
        media.pixels.reset((uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (media.pixels) {
            mode = Mode::Trails;
            return;
        }
        replay.motionFrames = false;
        mediaError = "Not enough memory for camera frames.";
    }
    if (selected.photo) {
        mediaError = nullptr;
        requestMedia(selected.at, false);
    }
}

void loadFirstImage() {
    if (view != View::Motion || replayState != ReplayState::Ready || !replay.motionFrames || imageStep >= 0)
        return;
    // Limit the search on each pass so the user can leave a damaged recording.
    for (int i = 0; i < 8; ++i) {
        frameState = capture::fetchMotionFrame(matches[cursor].index, step, media.pixels.get());
        if (frameState == ReplayState::Loading) return;
        if (frameState == ReplayState::Ready) {
            imageStep = replay.first = step;
            playing = step < replay.last;
            redraw = true;
            return;
        }
        if (step == replay.last) {
            replayState = ReplayState::Missing;
            redraw = true;
            return;
        }
        ++step;
    }
}

void span(char* out, unsigned t) {
    snprintf(out, 16, "%02u:%02u:%02u", t / 3600, t / 60 % 60, t % 60);
}

time_t localStart(const Session& session) {
    struct tm t = {};
    if (sscanf(session.start, "%4d-%2d-%2d %2d:%2d:%2d", &t.tm_year, &t.tm_mon, &t.tm_mday,
               &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) return (time_t)-1;
    t.tm_year -= 1900;
    t.tm_mon--;
    t.tm_isdst = -1;
    return mktime(&t);
}

void stamp(char* out, unsigned at, bool date = false) {
    time_t when = start + at;
    struct tm t;
    if (start != (time_t)-1 && localtime_r(&when, &t)) {
        strftime(out, 32, date ? "%Y-%m-%d  %H:%M:%S" : "%H:%M:%S", &t);
    } else {
        strcpy(out, date ? "Elapsed  " : "+");
        span(out + strlen(out), at);
    }
}

bool starredAt(uint32_t at) {
    return capture::isStarred(at);
}

int sourceCount(uint16_t sources) {
    int n = __builtin_popcount(sources & PortMask);
    for (const auto& ch : channels) if (sources & ch.mask) ++n;
    return n;
}

bool accepts(const Finding& f) {
    switch (filter) {
        case All: return true;
        case Sound: return f.sources & capture::Sound;
        case Vibration: return f.sources & capture::Vibration;
        case Motion: return f.sources & capture::Motion;
        case Radio: return f.sources & RadioMask;
        case PortA: return f.sources & PortMask;
        case Linked: return sourceCount(f.sources) >= 2;
        case Starred: return starredAt(f.at);
        default: return false;
    }
}

void selectFinding(int position) {
    cursor = position;
    selected = {};
    if (count) capture::finding(matches[cursor].index, selected);
    replayState = selected.trail ? ReplayState::Loading : ReplayState::Missing;
}

void applyFilter(Filter choice, int position = 0) {
    filter = choice;
    count = 0;
    hasPortFindings = false;
    const int total = capture::findingCount();
    for (int i = 0; i < total && i < capture::MaxFindings; ++i) {
        Finding f;
        if (!capture::finding(i, f)) continue;
        if (f.sources & PortMask) hasPortFindings = true;
        if (accepts(f)) {
            matches[count++] = {(uint16_t)i, (uint16_t)f.at};
        }
    }
    selectFinding(position < count ? position : count ? count - 1 : 0);
}

void resetDeleteAllArmed() {
    deleteAllTaps = 0;
    deleteAllWaitRelease = false;
    deleteAllBtnArea = {};
}

bool usbTransferBusy() {
    return ui_usb_banner_get_state().state != gtx::BannerState::Hidden || ui_usb_banner_modal_active();
}

bool canDeleteAll() {
    const auto st = capture::status();
    return sessions > 0 && !st.temporary && !st.loading && !capture::active() &&
           capture::learnStatus().phase == capture::LearnPhase::Idle && !usbTransferBusy();
}

const char* sourceGroupName(uint16_t mask) {
    if (mask & (capture::Wifi | capture::Ble)) return "Radio";
    if (mask & capture::Sound) return "Sound";
    if (mask & capture::Vibration) return "Vibration";
    if (mask & capture::Motion) return "Motion";
    if (mask & (capture::Thermal | capture::Ncir)) return "Thermal";
    if (mask & (capture::Distance | capture::Emf)) return "Port A";
    return "Sensor";
}

const char* sourceGroupUnit(uint16_t mask) {
    if (mask & (capture::Wifi | capture::Ble)) return "dB";
    if (mask & capture::Sound) return "dB";
    if (mask & capture::Vibration) return "mg";
    if (mask & capture::Motion) return "%";
    return "";
}

void formatMaskNames(char* out, size_t cap, uint16_t mask) {
    out[0] = 0;
    auto add = [&](const char* name) {
        size_t n = strlen(out);
        snprintf(out + n, cap - n, "%s%s", n ? ", " : "", name);
    };
    if (mask & capture::Sound) add("Sound");
    if (mask & capture::Vibration) add("Vibration");
    if (mask & capture::Motion) add("Motion");
    if (mask & (capture::Wifi | capture::Ble)) add("Radio");
    if (mask & (capture::Thermal | capture::Ncir | capture::Distance | capture::Emf)) add("Port A");
}

void applyRetune(const capture::SessionNote& note) {
    if (!note.valid || !note.dominantSource || note.recommendedLimit <= 0) return;
    auto lim = capture::thresholds();
    if (note.dominantSource & (capture::Wifi | capture::Ble)) {
        lim.radio = ui_clampi(note.recommendedLimit, capture::MinThresholds.radio, capture::MaxThresholds.radio);
    } else if (note.dominantSource & capture::Sound) {
        lim.sound = ui_clampi(note.recommendedLimit, capture::MinThresholds.sound, capture::MaxThresholds.sound);
    } else if (note.dominantSource & capture::Vibration) {
        lim.vibration = ui_clampi(note.recommendedLimit, capture::MinThresholds.vibration, capture::MaxThresholds.vibration);
    } else if (note.dominantSource & capture::Motion) {
        lim.motion = ui_clampi(note.recommendedLimit, capture::MinThresholds.motion, capture::MaxThresholds.motion);
    } else {
        return;
    }
    if (capture::setThresholds(lim)) {
        retuneApplied = true;
        snprintf(retuneConfirmText, sizeof(retuneConfirmText), "%s limit raised to %d %s",
                 sourceGroupName(note.dominantSource), note.recommendedLimit, sourceGroupUnit(note.dominantSource));
    }
}

void libraryError(const char* message) {
    resetDeleteAllArmed();
    view = View::Library;
    snprintf(error, sizeof(error), "%s", message);
}

void pollDeleteAll() {
    const auto st = capture::deleteAllStatus();
    if (st.running) {
        const uint32_t done = st.deletedCount + st.failedCount;
        if (done != lastDeleteAllDone) {
            lastDeleteAllDone = done;
            redraw = true;
        }
        return;
    }
    if (!st.done && capture::status().loading) return;
    const uint32_t deleted = st.deletedCount;
    const uint32_t failed = st.failedCount;
    const uint32_t total = st.totalCount;
    const auto outcome = st.lastOutcome;
    capture::clearDeleteAllStatus();
    resetDeleteAllArmed();
    run = {};
    selected = {};
    sessionNoteInfo = {};
    retuneApplied = false;
    retuneConfirmText[0] = 0;
    count = firstSession = 0;
    sessions = capture::sessionCount();
    error[0] = 0;
    if (outcome == capture::DeleteOutcome::NoSd) {
        libraryError("Check the microSD card.");
    } else if (failed > 0) {
        snprintf(libraryNotice, sizeof(libraryNotice),
                 "Deleted %lu of %lu hunts. %lu skipped (unexpected files).",
                 (unsigned long)deleted, (unsigned long)total, (unsigned long)failed);
        libraryNoticeWarn = true;
        view = View::Library;
    } else {
        snprintf(libraryNotice, sizeof(libraryNotice), "Deleted all %lu %s.",
                 (unsigned long)deleted, deleted == 1 ? "hunt" : "hunts");
        libraryNoticeWarn = false;
        view = View::Library;
    }
    redraw = true;
}

bool canDelete() {
    const auto status = capture::status();
    return run.id && run.id != UINT32_MAX && run.id == status.selected &&
           !status.temporary && !status.loading && !capture::active();
}

void previewDelete(bool whole) {
    if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
        tab5_grove_ghost_arm_tripwire(false);
    }
    const uint32_t at = whole ? capture::WholeSession : selected.at;
    if ((!whole && !count) || !canDelete() || !capture::previewDelete(run.id, at)) {
        libraryError("Cannot check the files. Tap Refresh.");
        return;
    }
    deletion = {run.id, at, 0, 0};
    view = View::Preview;
}

void openSession(int index) {
    Session next;
    if (!capture::session(index, next) ||
        (capture::status().selected != next.id && !capture::open(next.id))) {
        libraryError("Cannot open the session. Select Refresh.");
        return;
    }
    sessionIndex = index;
    run = next;
    view = View::Open;
}

void pollCard() {
    const auto status = capture::status();
    if (status.loading) return;
    redraw = true;
    if (status.error[0]) {
        if (view == View::Preview) capture::cancelDelete();
        libraryError(status.error);
    } else if (view == View::Canceling) {
        view = View::Findings;
    } else if (view == View::Preview) {
        capture::DeletePreview result;
        if (!canDelete() || !capture::deletePreview(result) ||
            result.id != deletion.id || result.at != deletion.at) {
            capture::cancelDelete();
            libraryError("Cannot verify the files. Tap Refresh.");
            return;
        }
        deletion = result;
        view = View::Confirm;
        confirmReady = false;
        confirmStart = tab5_hal_millis();
    } else if (view == View::Deleting && deletion.at == capture::WholeSession) {
        run = {};
        selected = {};
        count = firstSession = 0;
        sessions = capture::sessionCount();
        view = View::Library;
    } else if (view == View::Scan) {
        sessions = capture::sessionCount();
        view = View::Library;
        if (latest && sessions) openSession(0);
    } else {
        Session next;
        if (!capture::session(sessionIndex, next) || next.id != run.id || status.selected != run.id) {
            libraryError("Cannot read the session. Select Refresh.");
            return;
        }
        const bool removed = view == View::Deleting;
        if (removed && deletion.at != capture::WholeSession && starredAt(deletion.at)) {
            capture::setStarred(deletion.at, false);
        }
        run = next;
        if (!matches) {
            matches = (Match*)heap_caps_malloc(capture::MaxFindings * sizeof(Match),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        if (!matches) {
            libraryError("Review needs more memory. Restart the tablet.");
            return;
        }
        start = localStart(run);
        if (!capture::timeline(peaks)) memset(peaks, 255, sizeof(peaks));
        applyFilter(removed ? filter : All, removed ? cursor : 0);
        if (removed && !count && filter != All) applyFilter(All);
        sessionNoteInfo = {};
        capture::analyzeOpenSession(sessionNoteInfo);
        retuneApplied = false;
        retuneConfirmText[0] = 0;
        view = View::Findings;
    }
}

void drawDeletingAll() {
    const auto st = capture::deleteAllStatus();
    const bool port = ui_is_portrait();
    const uint32_t total = st.totalCount ? st.totalCount : 1u;
    const uint32_t done = st.deletedCount + st.failedCount;
    const float frac = ui_clampf(float(done) / float(total), 0.0f, 1.0f);
    center(g_fb_h / 2 - 76, "Deleting hunts...", g_pal.primary, BM_FONT_40);
    char progress[48];
    snprintf(progress, sizeof(progress), "Deleting %lu / %lu...",
             (unsigned long)done, (unsigned long)st.totalCount);
    center(g_fb_h / 2 - 18, progress, g_pal.text_primary, BM_FONT_24);
    const int barW = port ? 520 : 640;
    ui_draw_gauge_bar((g_fb_w - barW) / 2, g_fb_h / 2 + 20, barW, 20, frac, g_pal.primary);
    center(g_fb_h / 2 + 74, "Keep the card inserted.", g_pal.text_muted, BM_FONT_18);
}

void drawLibrary() {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    const int rows = port ? 10 : 5;
    const int rowH = port ? 99 : 91;
    firstSession = firstSession / rows * rows;
    char buf[96];
    if (libraryNotice[0]) {
        const BmFontId nf = bm_text_width(libraryNotice, BM_FONT_24) <= bar.w - 220 ? BM_FONT_24 : BM_FONT_18;
        label(bar.x, 115, libraryNotice, libraryNoticeWarn ? g_pal.amber : g_pal.secondary, nf);
    } else {
        label(bar.x, 115, "Tap a session to open it.", g_pal.text_primary, BM_FONT_24);
    }
    if (error[0] || !sessions) {
        center(g_fb_h / 2 - 20, error[0] ? "Card error" : "No captures yet", g_pal.primary, BM_FONT_40);
        center(g_fb_h / 2 + 36, error[0] ? error : (libraryNotice[0] ? libraryNotice : "On Home, select Arm all sensors."),
               error[0] ? g_pal.text_muted : (libraryNotice[0] ? (libraryNoticeWarn ? g_pal.amber : g_pal.secondary) : g_pal.text_muted),
               BM_FONT_18);
        button(column(bar, 0, 2), "Home", Action::Home);
        button(column(bar, 1, 2), "Refresh", Action::Refresh, 0, Primary);
        return;
    }
    int end = firstSession + rows;
    if (end > sessions) end = sessions;
    if (capture::status().temporary) strcpy(buf, "Memory only");
    else snprintf(buf, sizeof(buf), "microSD    %d - %d of %d", firstSession + 1, end, sessions);
    label(bar.x + bar.w, 115, buf, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    bm_hline(bar.x, 143, bar.w, g_pal.line);
    for (int i = firstSession; i < end; ++i) {
        Session session;
        if (!capture::session(i, session)) continue;
        const UiRect row = box(bar.x, 144 + (i - firstSession) * rowH, bar.w, rowH);
        const int y = row.y + row.h / 2;
        const int x = row.x + (port ? 26 : 34);
        ui_trace_icon(TraceIcon::Timer, x, y, g_pal.primary, g_pal.bg_ink);
        int left = row.x + (port ? 60 : 90);
        if (session.id == UINT32_MAX) strcpy(buf, "Sensor test");
        else snprintf(buf, sizeof(buf), "Session %lu", (unsigned long)session.id);
        label(left, y - 14, session.start[0] ? session.start : buf, g_pal.text_primary, BM_FONT_24);
        label(left, y + 17, session.start[0] ? buf : "Clock unavailable", g_pal.text_muted);
        int middle = row.x + row.w * 48 / 100;
        span(buf, session.elapsed);
        label(middle, y - 14, buf, g_pal.text_primary, BM_FONT_24);
        label(middle, y + 17, session.id == UINT32_MAX ? "Temporary" : session.interrupted ? "Interrupted" : "Saved",
              session.interrupted ? g_pal.alert : g_pal.text_muted);
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)session.findings);
        int right = row.x + row.w * 75 / 100;
        label(right, y - 14, buf, g_pal.text_primary, BM_FONT_24);
        label(right, y + 17, session.findings == 1 ? "Finding" : "Findings", g_pal.text_muted);
        ui_trace_icon(TraceIcon::Next, row.x + row.w - 24, y, g_pal.primary, g_pal.bg_ink);
        bm_hline(row.x, row.y + row.h - 1, row.w, g_pal.line);
        target(row, Action::Open, i);
    }
    const bool delOk = canDeleteAll();
    if (deleteAllTaps > 0 && delOk) {
        const int cancelW = bar.w / 4 - 6;
        button(box(bar.x, bar.y, cancelW, bar.h), "Cancel", Action::DeleteAllCancel, 0, Primary);
        deleteAllBtnArea = box(bar.x + cancelW + 12, bar.y, bar.w - cancelW - 12, bar.h);
        if (deleteAllTaps == 1) {
            snprintf(buf, sizeof(buf), "Tap 2 more times to delete all %d %s",
                     sessions, sessions == 1 ? "hunt" : "hunts");
        } else {
            snprintf(buf, sizeof(buf), "Tap 1 more time - permanent!");
        }
        drawButton(deleteAllBtnArea, buf, deleteAllTaps == 2 ? Danger : Warning);
        if (!deleteAllWaitRelease) target(deleteAllBtnArea, Action::DeleteAll);
    } else if (sessions <= rows) {
        if (!capture::status().temporary) {
            button(column(bar, 0, 3), "Home", Action::Home);
            button(column(bar, 1, 3), "Delete all", Action::DeleteAll, 0, delOk ? Warning : Disabled);
            button(column(bar, 2, 3), "Refresh", Action::Refresh, 0, Primary);
        } else {
            button(column(bar, 0, 2), "Home", Action::Home);
            button(column(bar, 1, 2), "Refresh", Action::Refresh, 0, Primary);
        }
    } else if (!capture::status().temporary) {
        button(column(bar, 0, 5), "Home", Action::Home);
        button(column(bar, 1, 5), port ? "Prev" : "Previous", Action::Page,
               firstSession - rows, firstSession ? Plain : Disabled);
        button(column(bar, 2, 5), port ? "Next" : "Next page", Action::Page,
               end, end < sessions ? Plain : Disabled);
        button(column(bar, 3, 5), port ? "Del all" : "Delete all", Action::DeleteAll, 0,
               delOk ? Warning : Disabled);
        button(column(bar, 4, 5), "Refresh", Action::Refresh, 0, Primary);
    } else {
        button(column(bar, 0, 4), "Home", Action::Home);
        button(column(bar, 1, 4), port ? "Previous" : "Previous page", Action::Page,
               firstSession - rows, firstSession ? Plain : Disabled);
        button(column(bar, 2, 4), port ? "Next" : "Next page", Action::Page,
               end, end < sessions ? Plain : Disabled);
        button(column(bar, 3, 4), "Refresh", Action::Refresh, 0, Primary);
    }
}

UiRect timelinePlot(UiRect area) {
    // Leave space for the diamonds at both ends of the timeline.
    return box(area.x + 12, area.y, area.w - 24, area.h);
}

int pinX(UiRect track, int index) {
    const unsigned duration = run.elapsed ? run.elapsed : 1;
    unsigned at = matches[index].at;
    if (at > duration) at = duration;
    return track.x + (at * track.w + duration / 2) / duration;
}

void drawTimeline(UiRect area) {
    const UiRect r = timelinePlot(area);
    for (int i = 0; i < 5; ++i) {
        char time[32];
        stamp(time, run.elapsed * i / 4);
        label(r.x + r.w * i / 4, r.y - 19, time, g_pal.text_muted, BM_FONT_18,
              i == 0 ? BM_ALIGN_MID_LEFT : i == 4 ? BM_ALIGN_MID_RIGHT : BM_ALIGN_MID_CENTER);
    }
    fill(area, g_pal.bg_panel);
    const uint16_t accent = ui_is_night_red() ? g_pal.amber : BM_RGB565(255, 157, 112);
    if (run.elapsed) {
        const uint16_t normal = bm_blend565(g_pal.primary, g_pal.bg_panel, 112);
        const uint16_t gap = bm_blend565(accent, g_pal.bg_panel, 104);
        for (int i = 0; i < 320; ++i) {
            const int x = r.w * i / 320;
            int h = peaks[i] == 255 ? r.h : r.h * peaks[i] / 100;
            if (h < 3) h = 3;
            bm_fill_rect(r.x + x, r.y + r.h - h, r.w * (i + 1) / 320 - x - 1, h,
                         peaks[i] == 255 ? gap : normal);
        }
    }
    // Keep the trace visible when findings overlap. Draw the selected pin last.
    int previous = -16;
    for (int i = 0; i <= count && count; ++i) {
        if (i == cursor) continue;
        const bool active = i == count;
        const int x = pinX(r, active ? cursor : i);
        if (!active && x - previous < 16) continue;
        previous = x;
        const uint16_t color = active ? accent : g_pal.primary;
        bm_fill_rect(x - 1, r.y, 2, r.h, color);
        const int y = r.y + 12;
        bm_fill_triangle(x - 7, y, x, y - 7, x + 7, y, color);
        bm_fill_triangle(x - 7, y, x, y + 7, x + 7, y, color);
    }
    bm_hline(area.x, area.y + area.h, area.w, g_pal.line);
    if (count || run.elapsed) target(area, Action::Timeline);
}

void portReadings(char (&out)[96], const Finding& f, uint16_t mask) {
    const UiTemperature units;
    const uint16_t sensors = f.available & mask;
    out[0] = 0;
    if (sensors & capture::Emf) {
        if (fabsf(f.emfMg - roundf(f.emfMg)) >= 0.05f) {
            snprintf(out, sizeof(out), "EMF %.1f mG", f.emfMg);
        } else {
            snprintf(out, sizeof(out), "EMF %.0f mG", f.emfMg);
        }
    }
    if (sensors & capture::Thermal) {
        size_t n = strlen(out);
        snprintf(out + n, sizeof(out) - n, "%sU016 %.1f to %.1f %c", n ? "    " : "", units.value(f.coolC), units.value(f.warmC), units.unit());
    }
    if (sensors & capture::Ncir) {
        size_t n = strlen(out);
        snprintf(out + n, sizeof(out) - n, "%sU028 %.1f %c", n ? "    " : "", units.value(f.spotC), units.unit());
    }
    if (sensors & capture::Distance) {
        size_t n = strlen(out);
        snprintf(out + n, sizeof(out) - n, "%sToF %.0f mm", n ? "    " : "", f.distanceMm);
    }
}

void drawList(UiRect r) {
    int first = cursor / 5 * 5;
    char range[48];
    snprintf(range, sizeof(range), "%d - %d of %d", first + 1, first + 5 < count ? first + 5 : count, count);
    label(r.x, r.y - 31, "Tap a finding.", g_pal.text_primary, BM_FONT_24);
    label(r.x + r.w, r.y - 31, range, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    bm_hline(r.x, r.y, r.w, g_pal.line);
    for (int i = first; i < first + 5 && i < count; ++i) {
        Finding f;
        if (!capture::finding(matches[i].index, f)) continue;
        const UiRect row = box(r.x, r.y + (i - first) * (r.h / 5), r.w, r.h / 5);
        int y = row.y + row.h / 2;
        uint16_t bg = i == cursor ? g_pal.bg_elevated : g_pal.bg_ink;
        if (i == cursor) {
            fill(row, bg);
            bm_fill_rect(row.x, row.y, 5, row.h, g_pal.primary);
        }
        char time[32];
        stamp(time, f.at);
        bm_draw_string(row.x + 54, y, time, g_pal.text_primary, bg, BM_FONT_24, BM_ALIGN_MID_LEFT);
        char names[80] = {};
        uint16_t tint = g_pal.primary;
        TraceIcon icon = TraceIcon::Port;
        for (const auto& ch : channels) {
            if (!(f.sources & ch.mask)) continue;
            if (!names[0]) {
                icon = ch.icon;
                if (!ui_is_night_red()) tint = ch.color;
            }
            if (names[0]) strcat(names, " + ");
            strcat(names, ch.name);
        }
        if (f.sources & capture::Emf) strcat(names, names[0] ? " + EMF" : "EMF");
        if (f.sources & capture::Thermal) strcat(names, names[0] ? " + U016" : "U016");
        if (f.sources & capture::Ncir) strcat(names, names[0] ? " + U028" : "U028");
        if (f.sources & capture::Distance) strcat(names, names[0] ? " + ToF" : "ToF");
        if (starredAt(f.at)) {
            bm_draw_string(row.x + 26, y + 4, "*", g_pal.amber, bg, BM_FONT_40, BM_ALIGN_MID_CENTER);
        } else {
            ui_trace_icon(icon, row.x + 26, y, tint, bg);
        }
        const int x = row.x + 190;
        const int width = row.w - 228;
        if (bm_text_width(names, BM_FONT_18) > width) {
            snprintf(names, sizeof(names), "%d sensors", sourceCount(f.sources));
        }
        const auto font = bm_text_width(names, BM_FONT_24) > width ? BM_FONT_18 : BM_FONT_24;
        bm_draw_string(x, y - 13, names, g_pal.text_primary, bg, font, BM_ALIGN_MID_LEFT);
        char files[48] = {};
        if (f.audio) strcpy(files, "Sound clip");
        if (f.photo) strcat(files, files[0] ? "  /  Photo" : "Photo");
        if (f.trail) strcat(files, files[0] ? "  /  Replay" : "Motion replay");
        bm_draw_string(x, y + 15, files[0] ? files : "Readings only",
                       files[0] ? g_pal.primary : g_pal.text_muted, bg, BM_FONT_18, BM_ALIGN_MID_LEFT);
        ui_trace_icon(TraceIcon::Next, row.x + row.w - 20, y, g_pal.primary, bg);
        bm_hline(row.x, row.y + row.h - 1, row.w, g_pal.line);
        target(row, Action::Select, i);
    }
}

void channelValue(char* out, const Channel& ch, const Finding& f) {
    if (f.available & ch.mask) snprintf(out, 24, "%.1f %s", f.*ch.value, ch.unit);
    else strcpy(out, "-");
}

void drawTraces(UiRect r) {
    Finding samples[17] = {};
    for (int i = 0; i < 17; ++i) {
        int at = (int)selected.at + i - 8;
        if (at >= 0 && at < (int)run.elapsed) capture::reading(at, samples[i]);
    }
    samples[8] = selected;
    const int height = r.h / 5;
    const int x = r.x + 206;
    const int width = r.w - 211;
    int top = r.y;
    bm_hline(r.x, top, r.w, g_pal.line);
    for (const auto& ch : channels) {
        uint16_t color = ui_is_night_red() ? g_pal.primary : ch.color;
        int y = top + height / 2;
        if (selected.sources & ch.mask) bm_fill_rect(r.x, y - 10, 4, 20, color);
        label(r.x + 12, y, ch.name, color);
        char value[24];
        channelValue(value, ch, selected);
        label(r.x + 192, y, value, g_pal.text_primary, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        bm_vline(x + width / 2, top + 3, height - 6, g_pal.text_muted);
        int prevX = 0, prevY = 0;
        for (int i = 0; i < 17; ++i) {
            const auto& f = samples[i];
            if (!(f.available & ch.mask)) {
                prevX = 0;
                continue;
            }
            float level = ui_clampf((f.*ch.value - ch.low) / (ch.high - ch.low), 0.f, 1.f);
            int px = x + width * i / 16;
            int py = top + height - 6 - (int)((height - 12) * level);
            if (prevX) bm_draw_thick_line(prevX, prevY, px, py, 1, color);
            bm_fill_circle(px, py, i == 8 ? 3 : 1, color);
            prevX = px;
            prevY = py;
        }
        top += height;
        bm_hline(r.x, top, r.w, g_pal.line);
    }
}

const char* soundStatus() {
    if (mediaError) return mediaError;
    if (playback == Playback::LoadSound) {
        return activeClipMode == TAB5_EVP_IDLE
            ? "Choose speed: 1x, 0.5x, or Reverse"
            : "Loading the sound clip...";
    }
    if (playback == Playback::Playing || playback == Playback::Switching) {
        const auto m = playback == Playback::Switching ? pendingSwitchMode : activeClipMode;
        if (m == TAB5_EVP_PLAY_HALF_SPEED) return "Playing at 0.5x...";
        if (m == TAB5_EVP_PLAY_REVERSE) return "Playing in Reverse...";
        return "Playing at 1x...";
    }
    if (soundExpanded) return "Choose speed: 1x, 0.5x, or Reverse";
    return nullptr;
}

void drawLevels(UiRect r) {
    // Keep the two radio readings together when all five channels trigger.
    char line[2][96] = {};
    int rows = 0;
    for (const auto& ch : channels) {
        if (!(selected.sources & ch.mask)) continue;
        char value[24];
        channelValue(value, ch, selected);
        int i = ch.mask & RadioMask ? 1 : 0;
        size_t n = strlen(line[i]);
        snprintf(line[i] + n, sizeof(line[i]) - n, "%s%s  %s", n ? "     " : "", ch.name, value);
    }
    char sensors[96];
    portReadings(sensors, selected, selected.sources);
    for (const auto& text : {line[0], line[1], sensors}) {
        if (text[0]) ++rows;
    }
    int y = r.y + r.h / 2 - (rows - 1) * 16;
    for (const auto& text : {line[0], line[1], sensors}) {
        if (!text[0]) continue;
        const auto font = bm_text_width(text, BM_FONT_24) < r.w ? BM_FONT_24 : BM_FONT_18;
        label(r.x, y, text, g_pal.text_primary, font);
        y += 32;
    }
}

bool savedOnLowBattery() {
    const auto st = capture::status();
    return st.lowBatteryStop && st.id == run.id && st.phase == capture::Phase::Done && !run.interrupted;
}

void drawSession(int x, int y) {
    char elapsed[16], status[96];
    span(elapsed, run.elapsed);
    if (run.id == UINT32_MAX) snprintf(status, sizeof(status), "Test    /    Memory only    /    %s", elapsed);
    else if (savedOnLowBattery())
        snprintf(status, sizeof(status), "Saved    /    Low battery    /    %s", elapsed);
    else snprintf(status, sizeof(status), "Session %lu    /    %s    /    %s", (unsigned long)run.id,
             run.interrupted ? "Interrupted" : "Saved", elapsed);
    label(x, y, status, run.interrupted ? g_pal.alert : g_pal.text_muted);
}

constexpr int MaxRadius = 120;
static int temperatureRadius = 8;

struct TemperatureTrace {
    const UiTemperature units{};
    float values[2 * MaxRadius + 1];
    float low = 381, high = -71;
    int radius;

    explicit TemperatureTrace(int seconds) : radius(seconds) {
        for (int i = 0; i <= 2 * radius; ++i) {
            const int at = int(selected.at) + i - radius;
            Finding f{};
            values[i] = NAN;
            if (at < 0 || at >= int(run.elapsed) || !capture::reading(at, f) ||
                !(f.available & capture::Ncir) || !isfinite(f.spotC)) continue;
            values[i] = f.spotC;
            low = fminf(low, f.spotC);
            high = fmaxf(high, f.spotC);
        }
    }

    bool available() const { return low <= high; }

    void draw(UiRect area, bool compact) const {
        const int left = area.x + (compact ? 221 : 104);
        const int right = area.x + area.w - 8;
        const int top = area.y + 10, bottom = area.y + area.h - 32;
        const int mid = (left + right) / 2;
        const auto color = ui_is_night_red() ? g_pal.primary : g_pal.secondary;
        char text[40];
        if (compact) {
            label(area.x, area.y + 12, "U028", color);
            if (isfinite(values[radius])) snprintf(text, sizeof text, "%.1f %c", units.value(values[radius]), units.unit());
            else strcpy(text, "No data");
            label(area.x, area.y + 39, text, g_pal.text_primary, BM_FONT_24);
            label(area.x, area.y + 68, "Tap to enlarge", g_pal.text_muted);
        }
        // Keep a stable scale for small changes and leave gaps for missing samples.
        const float padding = fmaxf(0.f, ceilf((1.f - (high - low)) * 5.f) / 10.f);
        const float upper = high + padding, lower = low - padding;
        const int divisions = compact ? 1 : 4;
        for (int i = 0; i <= divisions; ++i) {
            const int y = top + i * (bottom - top) / divisions;
            snprintf(text, sizeof text, "%.1f %c", units.value(upper - i * (upper - lower) / divisions), units.unit());
            label(left - 12, y, text, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
            bm_hline(left, y, right - left + 1, g_pal.line);
        }
        bm_vline(mid, top, bottom - top + 1, g_pal.primary);
        const int axis = bottom + 21;
        snprintf(text, sizeof text, "-%d s", radius);
        label(left, axis, text, g_pal.text_muted);
        label(mid, axis, "Finding", g_pal.primary, BM_FONT_18, BM_ALIGN_MID_CENTER);
        snprintf(text, sizeof text, "+%d s", radius);
        label(right, axis, text, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        int prevX = -1, prevY = 0;
        for (int i = 0; i <= 2 * radius; ++i) {
            if (!isfinite(values[i])) {
                prevX = -1;
                continue;
            }
            const int x = left + (right - left) * i / (2 * radius);
            const int y = top + lroundf((upper - values[i]) * (bottom - top) / (upper - lower));
            if (prevX >= 0) bm_draw_thick_line(prevX, prevY, x, y, compact ? 2 : 3, color);
            bm_fill_circle(x, y, i == radius ? 5 : 2, i == radius ? g_pal.primary : color);
            prevX = x;
            prevY = y;
        }
    }
};

void drawEvent(UiRect r) {
    const bool saved = starredAt(selected.at);
    char buf[96];
    const int n = sourceCount(selected.sources);
    if (savedOnLowBattery()) snprintf(buf, sizeof(buf), "Finding %d of %d    /    Saved on low battery", cursor + 1, count);
    else snprintf(buf, sizeof(buf), "Finding %d of %d     /     %d %s", cursor + 1, count, n, n == 1 ? "sensor" : "sensors");
    label(r.x, r.y + 12, buf, g_pal.text_muted);
    stamp(buf, selected.at, true);
    label(r.x, r.y + 54, buf, g_pal.primary, BM_FONT_40);
    if (selected.readings.any())
        button(box(r.x + r.w - 142, r.y + 42, 142, 40), "Sensors", Action::Sensors, selected.at);
    button(box(r.x + r.w - 142, r.y, 142, selected.readings.any() ? 38 : 74), saved ? "Starred" : "Star", Action::Star, 0, saved ? Active : Plain);
    bm_hline(r.x, r.y + 88, r.w, g_pal.line);
    const TemperatureTrace trace(8);
    const bool hasTrace = trace.available();
    drawLevels(box(r.x, r.y + (hasTrace ? 90 : 92), r.w, hasTrace ? 84 : 90));
    if (hasTrace) {
        const UiRect plot = box(r.x, r.y + 178, r.w, 80);
        trace.draw(plot, true);
        target(plot, Action::Temperature, 8);
    }
    const int volY = r.y + (hasTrace ? 264 : 190);
    const int volH = hasTrace ? 44 : 52;
    const UiRect volArea = box(r.x + r.w - 288, volY, 288, volH);
    const int top = selected.audio ? (volY + volH + (hasTrace ? 6 : 10))
                                   : (r.y + (hasTrace ? 298 : 218));
    const int avail = r.y + r.h - top;
    const int rowGap = avail < 100 ? 6 : 12;
    const int h = (avail - rowGap) / 2;
    const UiRect first = box(r.x, top, r.w, h);
    const UiRect last = box(r.x, top + h + rowGap, r.w, h);
    if (selected.audio) {
        drawVolumeControl(volArea);
        drawSoundControls(box(first.x, first.y, first.w - 204, h), selected.at, true);
        button(box(first.x + first.w - 192, first.y, 192, h), "Spectrogram", Action::Spectrum);
    } else if (selected.available & capture::Sound) {
        label(r.x, first.y + h / 2 - 16, "Sound level only. No clip for this finding.", g_pal.text_primary, BM_FONT_24);
        label(r.x, first.y + h / 2 + 17, "Next time, tap Home > Options > Save sound clips > Apply.", g_pal.text_muted);
    } else {
        label(r.x, first.y + h / 2, "No sound clip for this finding.", g_pal.text_muted, BM_FONT_24);
    }
    if (selected.photo || selected.trail) {
        const int buttons = selected.photo && selected.trail ? 2 : 1;
        if (selected.photo) mediaButton(column(last, 0, buttons), Action::Photo, selected.at, !selected.audio);
        if (selected.trail) mediaButton(column(last, buttons - 1, buttons), Action::Motion, selected.at,
                                        !selected.audio && !selected.photo);
    } else {
        drawSession(r.x, last.y + h / 2);
    }
    if (const char* message = soundStatus()) {
        const int statusY = selected.audio ? (volY + volH / 2) : (first.y - 22);
        const int maxW = selected.audio ? (volArea.x - r.x - 10) : r.w;
        const BmFontId sf = bm_text_width(message, BM_FONT_18) <= maxW ? BM_FONT_18 : BM_FONT_14;
        label(r.x, statusY, message, mediaError ? g_pal.alert : g_pal.primary, sf);
    }
}

void drawSessionBanner(const UiRect& banner, bool port) {
    const bool hasRetune = sessionNoteInfo.valid && sessionNoteInfo.dominantSource != 0 &&
                           sessionNoteInfo.recommendedLimit > 0;
    const bool hasGuard = sessionNoteInfo.valid && sessionNoteInfo.floodGuardedMask != 0;
    const uint16_t accent = retuneApplied ? g_pal.secondary : g_pal.amber;
    fill(banner, g_pal.bg_panel);
    bm_fill_rect(banner.x, banner.y, 4, banner.h, accent);
    bm_draw_rect(banner.x, banner.y, banner.w, banner.h, g_pal.line);
    const int cy = banner.y + banner.h / 2;
    char msg[112];
    if (retuneApplied) {
        bm_draw_string(banner.x + 14, cy, retuneConfirmText, g_pal.secondary, g_pal.bg_panel,
                       BM_FONT_18, BM_ALIGN_MID_LEFT);
        if (hasGuard && !port) {
            char names[48];
            formatMaskNames(names, sizeof(names), sessionNoteInfo.floodGuardedMask);
            snprintf(msg, sizeof(msg), "Auto-quieted steady %s", names);
            bm_draw_string(banner.x + banner.w - 14, cy, msg, g_pal.text_muted, g_pal.bg_panel,
                           BM_FONT_18, BM_ALIGN_MID_RIGHT);
        }
    } else if (hasRetune) {
        const char* chName = sourceGroupName(sessionNoteInfo.dominantSource);
        const char* unit = sourceGroupUnit(sessionNoteInfo.dominantSource);
        if (port) {
            snprintf(msg, sizeof(msg), "%s: %lu alerts - Raise to %d%s?",
                     chName, (unsigned long)sessionNoteInfo.dominantCount, sessionNoteInfo.recommendedLimit, unit);
        } else if (hasGuard) {
            char names[48];
            formatMaskNames(names, sizeof(names), sessionNoteInfo.floodGuardedMask);
            snprintf(msg, sizeof(msg), "%s made %lu alerts (Auto-quieted %s) - Raise limit to %d %s?",
                     chName, (unsigned long)sessionNoteInfo.dominantCount, names,
                     sessionNoteInfo.recommendedLimit, unit);
        } else {
            snprintf(msg, sizeof(msg), "%s made %lu alerts - Raise limit to %d %s?",
                     chName, (unsigned long)sessionNoteInfo.dominantCount, sessionNoteInfo.recommendedLimit, unit);
        }
        const int btnW = port ? 168 : 196;
        const UiRect btn = box(banner.x + banner.w - btnW - 6, banner.y + 4, btnW, banner.h - 8);
        const BmFontId mf = bm_text_width(msg, BM_FONT_18) <= banner.w - btnW - 28 ? BM_FONT_18 : BM_FONT_14;
        bm_draw_string(banner.x + 14, cy, msg, g_pal.amber, g_pal.bg_panel, mf, BM_ALIGN_MID_LEFT);
        button(btn, "Raise limit", Action::Retune, 0, Primary);
    } else if (hasGuard) {
        char names[48];
        formatMaskNames(names, sizeof(names), sessionNoteInfo.floodGuardedMask);
        snprintf(msg, sizeof(msg), port ? "Auto-quieted steady %s (all readings saved)."
                                        : "Auto-quieted steady %s during this hunt (all readings saved).",
                 names);
        bm_draw_string(banner.x + 14, cy, msg, g_pal.amber, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
    }
}

void drawFindings() {
    const bool port = ui_is_portrait();
    const bool stored = canDelete();
    const UiRect bar = footer();
    const int total = capture::findingCount();
    char all[32];
    snprintf(all, sizeof(all), "All   %d", total);
    const char* labels[] = {all, "Sound", "Vibration", "Motion", "Radio", "2+ sensors", "Starred", "Port A"};
    const int buttons = hasPortFindings ? FilterCount : FilterCount - 1;
    for (int i = 0; i < buttons; ++i) {
        UiRect r = !port ? column(box(33, 92, 1214, 54), i, buttons, 10) :
                    i < 4 ? column(box(24, 96, 672, 68), i, 4, 10) :
                            column(box(24, 174, 672, 68), i - 4, buttons - 4, 10);
        button(r, labels[i], Action::Filter, i, i == filter ? Active : Plain);
    }
    const bool hasRetune = sessionNoteInfo.valid && sessionNoteInfo.dominantSource != 0 &&
                           sessionNoteInfo.recommendedLimit > 0;
    const bool hasGuard = sessionNoteInfo.valid && sessionNoteInfo.floodGuardedMask != 0;
    const bool hasBanner = hasRetune || hasGuard || retuneApplied;
    if (hasBanner) {
        const UiRect banner = port ? box(24, 248, 672, 54) : box(33, 152, 1214, 46);
        drawSessionBanner(banner, port);
    }
    if (count) {
        UiRect list = port ? (hasBanner ? box(24, 348, 672, 290) : box(24, 302, 672, 330))
                           : (hasBanner ? box(33, 250, 506, 350) : box(33, 215, 506, 385));
        UiRect event = port ? (hasBanner ? box(24, 720, 672, 430) : box(24, 738, 672, 410))
                            : (hasBanner ? box(575, 204, 672, 396) : box(575, 173, 672, 427));
        if (!port) bm_vline(557, hasBanner ? 204 : 172, hasBanner ? 396 : 428, g_pal.line);
        drawList(list);
        drawEvent(event);
        UiRect nav = port ? (hasBanner ? box(24, 646, 672, 64) : box(24, 644, 672, 70))
                          : box(list.x, bar.y, list.w, bar.h);
        button(column(nav, 0, 2), "Previous", Action::Select, cursor - 1, cursor ? Plain : Disabled);
        button(column(nav, 1, 2), "Next", Action::Select, cursor + 1, cursor + 1 < count ? Plain : Disabled);
        UiRect links = box(event.x, bar.y, event.w, bar.h);
        const int actions = stored ? 4 : 3;
        button(column(links, 0, actions), "All readings", Action::Readings, selected.at);
        button(column(links, 1, actions), "Timeline", Action::Trends);
        button(column(links, 2, actions), "Sessions", Action::Sessions);
        if (stored) button(column(links, 3, actions), "Delete", Action::Delete, 0, Warning);
    } else {
        const int y = port ? 700 : 380;
        drawTimeline(port ? box(24, hasBanner ? 340 : 302, 672, 84) : box(33, hasBanner ? 236 : 204, 1214, 80));
        center(y, total ? "No matching findings" : "No findings", g_pal.primary, BM_FONT_40);
        if (total || run.elapsed) {
            button(box(g_fb_w / 2 - 148, y + 65, 296, 70), total ? "Show all" : "All readings",
                   total ? Action::Filter : Action::Readings, 0, Primary);
        } else {
            center(y + 55, "The session has no readings.", g_pal.text_muted);
        }
        drawSession(bar.x, bar.y - 36);
        button(column(bar, 0, stored ? 2 : 1), "Sessions", Action::Sessions);
        if (stored) button(column(bar, 1, 2), "Delete", Action::Delete, 0, Warning);
    }
}

void drawDelete() {
    const bool port = ui_is_portrait();
    const bool confirm = view == View::Confirm;
    const bool whole = confirm && deletion.at == capture::WholeSession;
    const int y = port ? 354 : 147;
    const int x = g_fb_w / 2 - 336;
    const int h = port ? 100 : 82;
    const UiRect bar = box(x, y + (port ? 528 : 416), 672, h);
    center(y, !confirm ? "Choose what to delete" :
           whole ? "Delete this hunt?" : "Delete this finding?",
           confirm ? g_pal.alert : g_pal.text_primary, BM_FONT_40);
    char text[96], time[32];
    snprintf(text, sizeof(text), "Session %lu", (unsigned long)run.id);
    label(x, y + 72, text, g_pal.text_muted, BM_FONT_24);
    label(x + 672, y + 72, run.start[0] ? run.start : "Clock unavailable",
          g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    bm_hline(x, y + 106, 672, g_pal.line);
    if (!confirm) {
        const int gap = port ? 58 : 40;
        const int top = y + (port ? 170 : 140);
        if (count) {
            stamp(time, selected.at, true);
            label(x, top + h / 2, time, g_pal.text_primary, BM_FONT_24);
            button(box(x + 376, top, 296, h), "Delete finding", Action::DeleteFinding);
        }
        const int row = top + (count ? h + gap : (h + gap) / 2);
        snprintf(text, sizeof(text), "Entire hunt    /    %lu %s", (unsigned long)run.findings,
                 run.findings == 1 ? "finding" : "findings");
        label(x, row + h / 2, text, g_pal.text_primary, BM_FONT_24);
        button(box(x + 376, row, 296, h), "Delete hunt", Action::DeleteHunt);
        button(bar, "Cancel", Action::Cancel, 0, Primary);
        return;
    }
    const int top = y + (port ? 182 : 150);
    if (!whole) {
        stamp(time, deletion.at, true);
        label(x, top, "Finding", g_pal.text_muted, BM_FONT_24);
        label(x + 672, top, time, g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    }
    snprintf(text, sizeof(text), "%lu %s     /     %lu %s", (unsigned long)deletion.findings,
             deletion.findings == 1 ? "finding" : "findings", (unsigned long)deletion.files,
             deletion.files == 1 ? "file" : "files");
    center(top + 60, text, g_pal.text_primary, bm_text_width(text, BM_FONT_40) <= 672 ? BM_FONT_40 : BM_FONT_24);
    center(top + 124, whole ? "This deletes the hunt log and all its files." :
                      deletion.files ? "This deletes the finding and its files." :
                      "This removes the finding from the list.", g_pal.text_primary);
    center(top + 164, whole ? "Other hunts stay on the card." :
                            "All sensor readings and other findings stay.", g_pal.text_muted);
    center(top + (port ? 248 : 216), "You cannot undo this change.", g_pal.alert);
    confirmArea = column(bar, 1, 2);
    button(column(bar, 0, 2), "Cancel", Action::Cancel, 0, Primary);
    button(confirmArea, whole ? "Delete hunt" : "Delete finding", Action::Confirm, 0,
           confirmReady ? Warning : Disabled);
}

void detailTitle(const char* title, uint32_t at, bool back = false) {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    char time[32];
    stamp(time, at, true);
    label(bar.x, port ? 131 : 120, title, g_pal.primary, BM_FONT_24);
    button(box(bar.x + bar.w - 182, 94, 182, port ? 74 : 54), back ? "Back" : "Findings",
           back ? Action::Back : Action::Findings);
    center(port ? 220 : 120, time, g_pal.text_primary, BM_FONT_40);
}

// The display shows up to eight seconds at 16 kHz. Each column keeps the peak of each FFT bin.
struct Spectrogram {
    static constexpr int Columns = 384, Bands = 64;
    static constexpr uint32_t Page = 8 * 16000;
    uint8_t intensity[Columns][Bands];
    uint16_t palette[256];
    uint32_t offset, length;
    UiRect plot;
    int cursorX, findingX;

    void analyze(const int16_t *samples, uint32_t count, uint32_t start) {
        offset = start;
        length = count - start < Page ? count - start : Page;
        float window[128], re[128], im[128];
        for (int i = 0; i < 128; ++i) window[i] = (1 - cosf(2 * M_PI * i / 127)) / (2 * 32768.f);
        for (int x = 0; x < Columns; ++x) {
            const int first = x * length / Columns;
            const int end = (x + 1) * length / Columns;
            float peak[Bands]{};
            const int windows = 1 + (end - first) / 96;
            for (int w = 0; w < windows; ++w) {
                const int middle = first + (2 * w + 1) * (end - first) / (2 * windows);
                const int limit = length > 128 ? length - 128 : 0;
                const int begin = ui_clampi(middle - 64, 0, limit);
                for (int i = 0; i < 128; ++i) {
                    re[i] = begin + i < int(length) ? samples[start + begin + i] * window[i] : 0;
                    im[i] = 0;
                }
                fft128_radix2(re, im);
                for (int k = 1; k <= Bands; ++k)
                    peak[k - 1] = fmaxf(peak[k - 1], re[k] * re[k] + im[k] * im[k]);
            }
            for (int k = 0; k < Bands; ++k) {
                // A full-scale sine at a bin center has an FFT magnitude near 32.
                float db = 10 * log10f(peak[k] / 1024.f + 1.e-10f);
                intensity[x][k] = ui_clampi(int((db + 84) * 255 / 84), 0, 255);
            }
        }
    }

    void paint(int left, int right) const {
        for (int k = 0; k < Bands; ++k) {
            int y = plot.y + plot.h * k / Bands;
            int h = plot.h * (k + 1) / Bands - plot.h * k / Bands;
            auto *line = bm_gfx_fb() + y * g_fb_w + plot.x;
            for (int x = left; x < right; ++x)
                line[x] = palette[intensity[x * Columns / plot.w][Bands - 1 - k]];
            if (findingX >= left && findingX < right && k % 2 == 0)
                line[findingX] = g_pal.primary;
            for (int i = 1; i < h; ++i)
                memcpy(line + i * g_fb_w + left, line + left, (right - left) * sizeof(uint16_t));
        }
    }
};
static Spectrogram *spectrum;
static uint32_t spectrumPage;

void drawSpectrum() {
    const UiRect bar = footer();
    const bool portrait = ui_is_portrait();
    detailTitle("SPECTROGRAM", selected.at);
    if (!cachedSound.samples || !cachedSound.count) {
        center(g_fb_h / 2, mediaError ? mediaError : "Loading the sound clip...",
               mediaError ? g_pal.alert : g_pal.primary);
        return;
    }
    if (!spectrum) {
        spectrum = static_cast<Spectrogram*>(heap_caps_malloc(sizeof(Spectrogram), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (spectrum) spectrum->length = 0;
    }
    if (!spectrum) {
        center(g_fb_h / 2, "Not enough memory for the graph.", g_pal.alert);
        return;
    }
    auto &s = *spectrum;
    if (!s.length || s.offset != spectrumPage)
        s.analyze(cachedSound.samples.get(), cachedSound.count, spectrumPage);
    const int top = portrait ? 346 : 221;
    s.plot = box(bar.x + 88, top, bar.w - 100, bar.y - top - (portrait ? 182 : 111));
    s.cursorX = -1;
    const uint16_t colors[] = {g_pal.bg_panel, BM_RGB565(39, 62, 146), BM_RGB565(18, 188, 192),
                               BM_RGB565(255, 189, 64), BM_RGB565(255, 252, 232)};
    for (int i = 0; i < 256; ++i) {
        const int j = i / 64;
        s.palette[i] = ui_is_night_red() ? bm_blend565(g_pal.primary, g_pal.bg_panel, i) :
            bm_blend565(colors[j + 1], colors[j], (i % 64) * 4);
    }
    const int legend = top - 37;
    label(bar.x, legend, "Quiet", g_pal.text_muted);
    for (int i = 0; i < 128; ++i) bm_vline(bar.x + 66 + i, legend - 5, 11, s.palette[2 * i]);
    label(bar.x + 207, legend, "Loud", g_pal.text_primary);
    char text[64];
    const int lead = selected.readings.data[capture::AudioLead];
    if (lead != capture::MissingValue) snprintf(text, sizeof text, "Finding at %.2f s", lead * .001);
    else strcpy(text, "Time from clip start");
    label(bar.x + bar.w, legend, text, g_pal.primary, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    const uint32_t findingSample = lead >= 0 ? uint32_t(lead) * 16 : UINT32_MAX;
    s.findingX = findingSample >= s.offset && findingSample < s.offset + s.length
        ? int((findingSample - s.offset) * s.plot.w / s.length) : -1;
    s.paint(0, s.plot.w);
    for (int i = 0; i <= 4; ++i) {
        snprintf(text, sizeof text, "%d kHz", 8 - 2 * i);
        label(bar.x, top + s.plot.h * i / 4, text, g_pal.text_muted);
        snprintf(text, sizeof text, "%.2f s", (s.offset + i * s.length / 4) / 16000.);
        label(s.plot.x + s.plot.w * i / 4, top + s.plot.h + 22, text, g_pal.text_primary,
              BM_FONT_18, i == 0 ? BM_ALIGN_MID_LEFT : i == 4 ? BM_ALIGN_MID_RIGHT : BM_ALIGN_MID_CENTER);
    }
    const int y = bar.y - (portrait ? 114 : 43);
    const bool idle = playback == Playback::Idle;
    if (cachedSound.count > Spectrogram::Page) {
        button(box(bar.x, y - 26, 146, 52), "Earlier", Action::SoundPage, -1,
               idle && s.offset ? Plain : Disabled);
        button(box(bar.x + bar.w - 146, y - 26, 146, 52), "Later", Action::SoundPage, 1,
               idle && s.offset + s.length < cachedSound.count ? Plain : Disabled);
    }
    if (mediaError) center(y, mediaError, g_pal.alert, BM_FONT_18);
    else {
        snprintf(text, sizeof text, "Clip length    %.2f s", cachedSound.count / 16000.);
        center(y, text, g_pal.text_muted, BM_FONT_18);
    }
    if (portrait) {
        drawVolumeControl(box(bar.x, bar.y - 76, bar.w, 64));
        drawSoundControls(bar, selected.at, true);
    } else {
        drawSoundControls(box(bar.x, bar.y, bar.w - 316, bar.h), selected.at, true);
        drawVolumeControl(box(bar.x + bar.w - 304, bar.y, 304, bar.h));
    }
}

void updateSpectrumCursor() {
    if (!spectrum || !cachedSound.count || playback != Playback::Playing) return;
    auto &s = *spectrum;
    const uint32_t elapsed = tab5_audio_clip_elapsed_ms();
    const uint32_t position = elapsed * (activeClipMode == TAB5_EVP_PLAY_HALF_SPEED ? 8 : 16);
    if (position >= cachedSound.count) return;
    const uint32_t sample = activeClipMode == TAB5_EVP_PLAY_REVERSE ? cachedSound.count - 1 - position : position;
    if (sample < s.offset || sample >= s.offset + s.length) {
        spectrumPage = sample / Spectrogram::Page * Spectrogram::Page;
        redraw = true;
        return;
    }
    const int x = (sample - s.offset) * (s.plot.w - 2) / s.length;
    if (x == s.cursorX) return;
    if (s.cursorX >= 0) {
        s.paint(s.cursorX, s.cursorX + 2);
        tab5_fb_mark_dirty(s.plot.x + s.cursorX, s.plot.y, 2, s.plot.h);
    }
    s.cursorX = x;
    bm_fill_rect(s.plot.x + x, s.plot.y, 2, s.plot.h, g_pal.text_primary);
    tab5_fb_mark_dirty(s.plot.x + x, s.plot.y, 2, s.plot.h);
}

void drawSensors() {
    using namespace capture;
    detailTitle("SENSORS", second);
    Finding row{};
    capture::reading(second, row);
    const UiRect bar = footer();
    const bool portrait = ui_is_portrait();
    const int top = portrait ? 270 : 160;
    const int rows = 7, height = (bar.y - top - 10) / rows;
    struct Group { const char *name; Measurement first; int count, scale; };
    const UiTemperature units;
    const Group groups[] = {
        {units.fahrenheit ? "Ambient / humidity   F / %" : "Ambient / humidity   C / %", Ambient, 2, 10},
        {units.fahrenheit ? "IMU temperature   F" : "IMU temperature   C", ImuTemp, 1, 10},
        {"Voltage / current   mV / mA", Millivolts, 2, 1}, {"Power / battery   mW / %", Milliwatts, 2, 1},
        {"Acceleration XYZ   mg", AccelX, 3, 1}, {"Rotation XYZ   deg/s", GyroX, 3, 10},
        {"Pitch / roll / yaw   deg", Pitch, 3, 10}, {"Field XYZ   uT", FieldX, 3, 10},
        {"Wi-Fi / BLE   dBm", WifiRssi, 2, 1}, {"Charging", Charging, 1, 1},
        {"Mic balance   -L / +R %", Balance, 1, 1}, {"Sound rise   dB", SoundRise, 1, 10},
        {"Peak frequency   Hz", ToneHz, 1, 1}, {"Audio before finding   ms", AudioLead, 1, 1}
    };
    for (int i = 0; i < 2 * rows; ++i) {
        const auto &g = groups[i];
        const auto cell = column(box(bar.x, top + i / 2 * height, bar.w, height - 4), i % 2, 2);
        char text[64] = {};
        for (int j = 0; j < g.count; ++j) {
            const int v = row.readings.data[g.first + j];
            if (j) strcat(text, " / ");
            if (v == MissingValue) strcat(text, "-");
            else if (g.first + j == Ambient || g.first + j == ImuTemp)
                snprintf(text + strlen(text), sizeof(text) - strlen(text), "%.1f", units.value(v / 10.0));
            else if (g.first == Charging) strcat(text, v ? "Yes" : "No");
            else snprintf(text + strlen(text), sizeof(text) - strlen(text), "%.*f", g.scale == 1 ? 0 : 1,
                          double(v) / g.scale);
        }
        bm_hline(cell.x, cell.y, cell.w, g_pal.line);
        label(cell.x + 8, cell.y + cell.h / 4, g.name, g_pal.text_muted);
        label(cell.x + 8, cell.y + cell.h * 3 / 4, text, g_pal.primary,
              bm_text_width(text, BM_FONT_24) < cell.w - 12 ? BM_FONT_24 : BM_FONT_18);
    }
    button(column(bar, 0, 3), "-1 s", Action::Shift, -1, second ? Plain : Disabled);
    button(column(bar, 1, 3), "All readings", Action::Readings, second, Primary);
    button(column(bar, 2, 3), "+1 s", Action::Shift, 1, second + 1 < run.elapsed ? Plain : Disabled);
}

void drawTemperature() {
    const UiRect bar = footer();
    const bool portrait = ui_is_portrait();
    detailTitle("U028", selected.at);
    const TemperatureTrace trace(temperatureRadius);
    if (trace.available()) {
        char text[96];
        snprintf(text, sizeof text, "Object temperature    Low %.1f %c    High %.1f %c",
                 trace.units.value(trace.low), trace.units.unit(), trace.units.value(trace.high), trace.units.unit());
        center(portrait ? 316 : 190, text, g_pal.text_primary);
        const int top = portrait ? 392 : 236;
        trace.draw(box(bar.x, top, bar.w, bar.y - top - 58), false);
        if (isfinite(trace.values[temperatureRadius]))
            snprintf(text, sizeof text, "At the finding    %.1f %c", trace.units.value(trace.values[temperatureRadius]), trace.units.unit());
        else strcpy(text, "No reading at the finding");
        center(bar.y - 32, text, g_pal.primary);
    } else center(g_fb_h / 2, "No U028 readings", g_pal.text_muted);
    const int radii[] = {8, 30, MaxRadius};
    const char* names[] = {"16 seconds", "1 minute", "4 minutes"};
    for (int i = 0; i < 3; ++i)
        button(column(bar, i, 3), names[i], Action::Temperature, radii[i],
               temperatureRadius == radii[i] ? Active : Plain);
}

void drawTrends() {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    detailTitle("TIMELINE", selected.at);
    drawTimeline(port ? box(24, 303, 672, 96) : box(33, 198, 1214, 77));
    center(port ? 433 : 302, "Tap a diamond to open a finding. Tap between diamonds for readings.",
           g_pal.text_muted, BM_FONT_18);
    drawTraces(port ? box(24, 475, 672, 585) : box(33, 328, 1214, 240));
    drawSession(bar.x, bar.y - (port ? 52 : 24));
    button(column(bar, 0, 3), "Previous", Action::Select, cursor - 1, cursor ? Plain : Disabled);
    button(column(bar, 1, 3), "Next", Action::Select, cursor + 1, cursor + 1 < count ? Plain : Disabled);
    button(column(bar, 2, 3), "Open finding", Action::Findings, 0, Primary);
}

void drawPhoto() {
    const uint32_t at = photoSource == View::Readings ? second : selected.at;
    detailTitle("PHOTO", at, true);
    if (!media.pixels) {
        center(g_fb_h / 2, mediaError ? mediaError : "Loading the photo...", mediaError ? g_pal.alert : g_pal.primary);
        if (mediaError) button(footer(), "Try again", Action::Photo, at, Primary);
        return;
    }
    const int y = (g_fb_h - TAB5_CAM_PREVIEW_H) / 2;
    bm_blit_rgb565((g_fb_w - TAB5_CAM_PREVIEW_W) / 2, y, TAB5_CAM_PREVIEW_W, TAB5_CAM_PREVIEW_H, media.pixels.get());
    char path[48];
    capture::mediaPath(run.id, at, false, path);
    center(y + TAB5_CAM_PREVIEW_H + 36, path, g_pal.text_muted, BM_FONT_18);
    button(footer(), photoSource == View::Readings ? "Back to readings" : "Back to finding", Action::Back, 0, Primary);
}

void drawReadings() {
    const bool port = ui_is_portrait();
    const UiRect bar = footer();
    detailTitle("ALL READINGS", second);
    Finding f = {};
    const bool valid = capture::reading(second, f);
    if (valid && f.readings.any())
        button(box(bar.x + (port ? 206 : 210), 94, 150, port ? 74 : 54), "Sensors", Action::Sensors, second);
    const char* names[] = {"Peak score", "Sound", "Vibration", "Motion", "Brightness",
                           "Wi-Fi change", "Networks", "BLE change", "BLE devices", "Elapsed"};
    char values[10][24] = {};
    for (auto& value : values) strcpy(value, "-");
    if (valid && f.available) {
        if (f.available & PortMask) {
            char sensors[96];
            portReadings(sensors, f, PortMask);
            center(port ? 257 : 178, sensors, g_pal.primary, BM_FONT_18);
        }
        snprintf(values[0], 24, "%u / 100", (unsigned)f.peak);
        for (int i = 0; i < 5; ++i) {
            const int field[] = {1, 2, 3, 5, 7};
            channelValue(values[field[i]], channels[i], f);
        }
        if (f.available & capture::Motion) snprintf(values[4], 24, "%u %%", (unsigned)f.light);
        if (f.available & capture::Wifi) snprintf(values[6], 24, "%u", (unsigned)f.wifiCount);
        if (f.available & capture::Ble) snprintf(values[8], 24, "%u", (unsigned)f.bleCount);
    }
    span(values[9], second);
    int columns = port ? 2 : 5;
    for (int i = 0; i < 10; ++i) {
        UiRect row = box(bar.x, (port ? 278 : 207) + (i / columns) * (port ? 128 : 127),
                         bar.w, port ? 116 : 114);
        UiRect cell = column(row, i % columns, columns);
        fill(cell, g_pal.bg_panel);
        bm_hline(cell.x, cell.y, cell.w, g_pal.line);
        bm_draw_string(cell.x + 20, cell.y + (port ? 28 : 30), names[i], g_pal.text_muted,
                       g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_LEFT);
        BmFontId font = bm_text_width(values[i], BM_FONT_40) <= cell.w - 38 ? BM_FONT_40 : BM_FONT_24;
        bm_draw_string(cell.x + 20, cell.y + cell.h - (port ? 36 : 39), values[i], g_pal.text_primary,
                       g_pal.bg_panel, font, BM_ALIGN_MID_LEFT);
    }
    const int y = port ? ((valid && f.audio) ? 932 : 980) : 486;
    if (const char* message = soundStatus()) {
        center(y, message, mediaError ? g_pal.alert : g_pal.primary, BM_FONT_18);
    } else if (valid && f.audio) {
        char path[48];
        capture::mediaPath(run.id, second, true, path);
        center(y, path, g_pal.text_muted, BM_FONT_18);
    } else if (valid && (f.available & capture::Sound)) {
        center(y, "Sound level only. No clip for this second.", g_pal.text_primary, BM_FONT_18);
    } else {
        center(y, valid ? "A dash means no reading." : "The log has no readings for this second.",
               g_pal.text_muted, BM_FONT_18);
    }
    if (valid) {
        const auto row = box(bar.x, port ? 1044 : 520, bar.w, port ? 100 : 78);
        if (port && f.audio) {
            drawVolumeControl(box(bar.x, 956, bar.w, 68));
        }
        if (!port && f.audio) {
            if (f.photo) {
                drawSoundControls(box(row.x, row.y, 570, row.h), second, true);
                drawVolumeControl(box(row.x + 582, row.y, 296, row.h));
                mediaButton(box(row.x + 890, row.y, row.w - 890, row.h), Action::Photo, second, false);
            } else {
                drawSoundControls(box(row.x, row.y, row.w - 316, row.h), second, true);
                drawVolumeControl(box(row.x + row.w - 304, row.y, 304, row.h));
            }
        } else if (f.audio && f.photo && port && soundExpanded && soundTargetAt == second) {
            const int soundW = row.w * 63 / 100;
            drawSoundControls(box(row.x, row.y, soundW, row.h), second, true);
            mediaButton(box(row.x + soundW + 10, row.y, row.w - soundW - 10, row.h), Action::Photo, second, false);
        } else {
            if (f.audio) drawSoundControls(column(row, 0, f.photo ? 2 : 1), second, true);
            if (f.photo) mediaButton(column(row, f.audio ? 1 : 0, f.audio ? 2 : 1), Action::Photo, second, !f.audio);
        }
        if (!f.audio && !f.photo) {
            center(row.y + row.h / 2, f.available & capture::Sound ?
                   "Next time, tap Home > Options > Save sound clips > Apply." :
                   "No photo or sound clip for this second.", g_pal.text_muted, BM_FONT_18);
        }
    }
    const char* shifts[] = {"-60 s", "-1 s", "+1 s", "+60 s"};
    const int delta[] = {-60, -1, 1, 60};
    for (int i = 0; i < 4; ++i) {
        bool end = delta[i] < 0 ? second == 0 : second + 1 >= run.elapsed;
        button(column(bar, i, 4), shifts[i], Action::Shift, delta[i], end ? Disabled : Plain);
    }
}

void drawMotionControls(bool full) {
    const UiRect bar = footer();
    const char* names[] = {"Before", "At trigger", "After"};
    // Keep these jumps close to the trigger, even for a recording that lasts hours.
    const int offset = 4 * replay.fps / 3;
    for (int i = 0; i < 3; ++i) {
        int position = replay.trigger + (i - 1) * offset;
        if (position < replay.first) position = replay.first;
        if (position > replay.last) position = replay.last;
        const bool available = i == 0 ? position < replay.trigger :
                               i == 2 ? position > replay.trigger : position == replay.trigger;
        const UiRect r = column(bar, i, 4);
        drawButton(r, names[i], !available ? Disabled : !playing && step == position ? Active : Plain);
        if (full && available) target(r, Action::Position, position);
    }
    const UiRect pause = column(bar, 3, 4);
    drawButton(pause, playing ? "Pause" : step == replay.last ? "Replay" : "Resume", Primary);
    if (full) target(pause, Action::Pause);
    ui_mark_rect_dirty(bar);
}

constexpr uint16_t TrailPast = BM_RGB565(0, 222, 255);
constexpr uint16_t TrailNow = BM_RGB565(255, 162, 20);

int motionValueY(int row) {
    return ui_is_portrait() ? 920 + row * 44 : 362 + row * 46;
}

void drawMotionSoundStatus() {
    const bool port = ui_is_portrait();
    const int x = port ? 24 : 737;
    const int y = motionValueY(2) + (port ? 74 : 78);
    const auto area = box(x, y - 12, g_fb_w - x - footer().x, 24);
    fill(area, g_pal.bg_ink);
    if (selected.audio && tab5_audio_get_motion_sound()) {
        if (motionAudioLoad == MotionAudioLoad::Loading) {
            label(x, y, "Loading sound...", g_pal.primary);
        } else if (motionAudioLoad == MotionAudioLoad::Failed || motionAudioError) {
            label(x, y, motionAudioError ? motionAudioError : "Sound clip unavailable", g_pal.text_muted);
        }
    }
    ui_mark_rect_dirty(area);
}

void syncMotionAudio() {
    if (!motionVisualReady() || !selected.audio) return;
    if (!tab5_audio_get_motion_sound() || !playing) return;
    if (motionAudioLoad != MotionAudioLoad::Ready || !cachedSound.samples || !cachedSound.count) return;
    if (frameState == ReplayState::Loading) return;
    if (motionAudioPlay == MotionAudioPlay::Started) {
        if (!tab5_audio_clip_playing()) {
            if (tab5_audio_clip_failed() && !motionAudioError) {
                motionAudioError = "Sound clip unavailable";
                drawMotionSoundStatus();
            }
            motionAudioPlay = MotionAudioPlay::Finished;
        }
        return;
    }
    if (motionAudioPlay == MotionAudioPlay::Finished) return;
    // Wait cleanly if a prior clip is still finishing Stopping on Core 0.
    if (tab5_audio_clip_playing()) return;

    const auto sync = audio_gain::computeMotionAudioSync(
        motionTimeMs(), motionAudioLeadMs(), cachedSound.count);
    if (sync.state == audio_gain::MotionAudioSyncState::BeforeAudio) return;
    if (sync.state == audio_gain::MotionAudioSyncState::AfterAudio) {
        motionAudioPlay = MotionAudioPlay::Finished;
        return;
    }
    if (tab5_audio_play_clip_slice(cachedSound.samples.get(), cachedSound.count, sync.startSample)) {
        motionAudioPlay = MotionAudioPlay::Started;
        if (motionAudioError) {
            motionAudioError = nullptr;
            drawMotionSoundStatus();
        }
    } else {
        motionAudioPlay = MotionAudioPlay::Finished;
        motionAudioError = "Sound clip unavailable";
        drawMotionSoundStatus();
    }
}

void drawMotion() {
    const bool port = ui_is_portrait();
    detailTitle("MOTION REPLAY", selected.at);
    if (replayState != ReplayState::Ready || playback == Playback::LoadPhoto ||
        (replay.motionFrames && imageStep < 0)) {
        if (replayState == ReplayState::Missing) {
            center(g_fb_h / 2, "Cannot read the replay. Check the card.", g_pal.alert);
            button(footer(), "Try again", Action::Motion, 0, Primary);
        } else {
            center(g_fb_h / 2, "Loading the replay...", g_pal.primary);
        }
        return;
    }
    grid = port ? box(24, 260, 672, 392) : box(33, 158, 672, 392);
    seekBar = box(grid.x, grid.y + grid.h + 4, grid.w, 54);
    target(seekBar, Action::Seek);
    const int x = port ? 24 : 737;
    const int y = port ? 724 : 166;
    const int width = g_fb_w - footer().x - x;
    const bool still = media.pixels && !replay.motionFrames;
    label(x, y, !media.pixels ? "GRID ONLY" : still ? "STILL PHOTO" : "CAMERA FRAMES", g_pal.primary, BM_FONT_24);
    const char* info = !media.pixels ? (mediaError ? mediaError : "No camera image for this finding.") :
                       still ? "The photo stays fixed as the trails move." : "Drag the time bar to inspect a frame.";
    label(x, y + (port ? 26 : 28), info, g_pal.text_muted);
    const int modeY = port ? 768 : 212;
    const int modeH = port ? 56 : 54;
    const UiRect modes = box(x, modeY, width, modeH);
    const char* names[] = {"Trails", still ? "Photo" : "Camera", "Grid"};
    for (int i = 0; i < 3; ++i) {
        button(column(modes, i, 3), names[i], Action::Mode, i,
               i == int(mode) ? Active : media.pixels ? Plain : Disabled);
    }
    const int audioY = port ? 834 : 276;
    const int audioH = port ? 56 : 54;
    const int soundW = port ? 224 : 196;
    const int audioGap = port ? 14 : 12;
    const UiRect soundBtn = box(x, audioY, soundW, audioH);
    const UiRect volArea = box(x + soundW + audioGap, audioY, width - soundW - audioGap, audioH);
    if (selected.audio) {
        const bool soundOn = tab5_audio_get_motion_sound();
        button(soundBtn, soundOn ? "Sound: ON" : "Sound: OFF", Action::MotionSound, 0,
               soundOn ? Active : Plain);
        drawVolumeControl(volArea);
    } else {
        drawButton(soundBtn, "No sound", Disabled);
        label(volArea.x, audioY + audioH / 2, "No sound clip saved", g_pal.text_muted);
    }
    const char* fields[] = {"Time from trigger", "Motion", "Brightness"};
    for (int i = 0; i < 3; ++i) {
        label(x, motionValueY(i), fields[i], g_pal.text_muted, BM_FONT_24);
        bm_hline(x, motionValueY(i) + 22, width, g_pal.line);
    }
    if (mode == Mode::Trails) {
        const int legend = motionValueY(2) + (port ? 46 : 48);
        bm_fill_circle(x + 7, legend, 7, ui_is_night_red() ? g_pal.primary : TrailNow);
        label(x + 24, legend, "Current changes", g_pal.text_primary);
        bm_fill_circle(x + 232, legend, 7, ui_is_night_red() ? g_pal.amber : TrailPast);
        label(x + 249, legend, "Earlier changes", g_pal.text_primary);
    }
    drawMotionSoundStatus();
    char rate[48];
    snprintf(rate, sizeof(rate), "Replay rate    %d frames per second", replay.fps);
    const int metaY = motionValueY(2) + (port ? 134 : 140);
    label(x, metaY, rate, g_pal.text_muted);
    char length[24] = "Length  ";
    span(length + 8, (replay.last - replay.first + replay.fps) / replay.fps);
    label(x + width, metaY, length, g_pal.text_muted, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    drawMotionControls(true);
}

void drawMotionValue(int row, const char* text) {
    const int y = motionValueY(row);
    const UiRect value = box(g_fb_w - footer().x - 148, y - 20, 148, 40);
    fill(value, g_pal.bg_ink);
    label(value.x + value.w - 2, y, text, g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    ui_mark_rect_dirty(value);
}

void drawGrid(const capture::Frame& frame, const capture::Frame& previous, bool valid, bool reset) {
    const int unit = grid.w / 24;
    const uint16_t bg = ui_is_night_red() ? g_pal.bg_inset : BM_RGB565(7, 17, 20);
    if (reset) {
        fill(grid, bg);
        if (!valid) {
            bm_draw_string(grid.x + grid.w / 2, grid.y + grid.h / 2, "No reading",
                           g_pal.text_muted, bg, BM_FONT_18, BM_ALIGN_MID_CENTER);
        } else {
            for (int i = 1; i < 24; ++i) {
                bm_vline(grid.x + i * unit, grid.y, grid.h,
                         bm_blend565(g_pal.primary, bg, i % 4 == 0 ? 55 : 24));
            }
            for (int i = 1; i < 14; ++i) {
                bm_hline(grid.x, grid.y + i * unit, grid.w,
                         bm_blend565(g_pal.primary, bg, i == 7 ? 55 : 24));
            }
        }
        ui_mark_rect_dirty(grid);
    }
    if (valid) {
        const int gap = unit >= 24 ? 2 : 1;
        // During replay, update only the cells that changed.
        for (int i = 0; i < 24 * 14; ++i) {
            const int v = frame.cells[i];
            if (reset ? !v : v == previous.cells[i]) continue;
            const uint16_t tint = ui_is_night_red() ? g_pal.primary :
                v > 208 ? BM_RGB565(255, 196, 91) : v > 162 ? BM_RGB565(188, 255, 196) :
                v > 98 ? BM_RGB565(102, 255, 202) : BM_RGB565(33, 219, 186);
            UiRect cell = box(grid.x + i % 24 * unit + gap, grid.y + i / 24 * unit + gap,
                              unit - gap * 2, unit - gap * 2);
            fill(cell, v >= 210 ? tint : bm_blend565(tint, bg, v * 255 / 210));
            if (!reset) ui_mark_rect_dirty(cell);
        }
    }
}

struct Trails {
    // Keep the current and earlier intensities in separate 16-bit fields for interpolation.
    uint32_t cells[24 * 14];

    void collect(const capture::Frame& current) {
        for (int i = 0; i < 336; ++i) cells[i] = current.cells[i];
        // Read from the recording so a jump cannot leave trails from another time.
        const int duration = (replay.fps * 3 + 3) / 4;
        for (int age = 1; age <= duration && age <= step; ++age) {
            capture::Frame earlier;
            if (!capture::frame(matches[cursor].index, step - age, earlier)) continue;
            const unsigned fade = (duration + 1 - age) * 256 / (duration + 1);
            for (int i = 0; i < 336; ++i) {
                const unsigned level = (earlier.cells[i] * fade) >> 8;
                if (level > cells[i] >> 16) cells[i] = (cells[i] & 255) | (level << 16);
            }
        }
    }

    static uint32_t mix(uint32_t a, uint32_t b, unsigned part) {
        return ((a * (256 - part) + b * part) >> 8) & 0x00ff00ff;
    }

    template<int Width, int Height>
    void tint(uint16_t* out, const uint16_t* src, int y) const {
        // Each sample describes the center of a cell. Extend the edge samples to the image border.
        const int sy = ui_clampi((2 * y + 1) * 14 * 128 / Height - 128, 0, 13 * 256 - 1);
        const auto* top = cells + (sy >> 8) * 24;
        uint32_t row[24];
        for (int i = 0; i < 24; ++i) row[i] = mix(top[i], top[i + 24], sy & 255);
        const auto now = ui_is_night_red() ? g_pal.primary : TrailNow;
        const auto past = ui_is_night_red() ? g_pal.amber : TrailPast;
        for (int x = 0; x < Width; ++x) {
            const int sx = ui_clampi((2 * x + 1) * 24 * 128 / Width - 128, 0, 23 * 256 - 1);
            const int i = sx >> 8;
            const uint32_t level = mix(row[i], row[i + 1], sx & 255);
            const unsigned current = level & 255;
            uint16_t pixel = src[x];
            if (level >> 16) pixel = bm_blend565(past, pixel, (level >> 16) * (255 - current) / 1024);
            if (current) pixel = bm_blend565(now, pixel, current * 3 / 10);
            out[x] = pixel;
        }
    }
};

// Clear the low bit of each RGB565 channel before the shift to prevent color bleed.
inline uint16_t midpoint(uint16_t a, uint16_t b) {
    return (a & b) + (((a ^ b) & 0xf7de) >> 1);
}

static Trails trails;

void drawCamera(bool valid) {
    constexpr int w = capture::MotionWidth, h = capture::MotionHeight;
    constexpr int width = TAB5_CAM_PREVIEW_W, height = TAB5_CAM_PREVIEW_H;
    static_assert(w * 4 == width && h * 4 == height);
    const UiRect image = box(grid.x + 16, grid.y + 16, width, height);
    uint16_t* out = bm_gfx_fb() + image.y * g_fb_w + image.x;
    const auto* source = media.pixels.get();
    const bool overlay = valid && mode == Mode::Trails;
    if (!replay.motionFrames) {
        if (!overlay) {
            bm_blit_rgb565(image.x, image.y, width, height, source);
        } else {
            for (int y = 0; y < height; ++y) {
                trails.tint<width, height>(out + y * g_fb_w, source + y * width, y);
            }
        }
    } else {
        // Tint the camera frame before enlargement. Two scan lines suffice for bilinear interpolation.
        static uint16_t lines[2][width];
        for (int y = 0; y <= h; ++y) {
            auto* current = lines[y & 1];
            auto* prior = lines[1 - (y & 1)];
            if (y < h) {
                uint16_t pixels[w];
                const uint16_t* row = source + y * w;
                if (overlay) {
                    trails.tint<w, h>(pixels, row, y);
                    row = pixels;
                }
                for (int i = 0; i < w; ++i) {
                    const uint16_t a = row[i], b = row[i + 1 < w ? i + 1 : i];
                    const uint16_t mid = midpoint(a, b);
                    current[i * 4] = a;
                    current[i * 4 + 1] = midpoint(a, mid);
                    current[i * 4 + 2] = mid;
                    current[i * 4 + 3] = midpoint(mid, b);
                }
            } else {
                current = prior;
            }
            if (!y) continue;
            for (int x = 0; x < width; ++x) {
                const uint16_t a = prior[x], b = current[x], mid = midpoint(a, b);
                out[x] = a;
                out[g_fb_w + x] = midpoint(a, mid);
                out[2 * g_fb_w + x] = mid;
                out[3 * g_fb_w + x] = midpoint(mid, b);
            }
            out += 4 * g_fb_w;
        }
    }
    ui_mark_rect_dirty(image);
}

void drawSeekBar() {
    const int y = seekBar.y + seekBar.h / 2;
    const int x = seekBar.x + 12;
    const int width = seekBar.w - 24;
    const int range = replay.last > replay.first ? replay.last - replay.first : 1;
    const int pos = (step - replay.first) * width / range;
    fill(seekBar, g_pal.bg_ink);
    bm_fill_rect(x, y - 3, width, 6, g_pal.line);
    bm_fill_rect(x, y - 3, pos, 6, g_pal.primary);
    if (replay.trigger >= replay.first && replay.trigger <= replay.last) {
        bm_fill_rect(x + (replay.trigger - replay.first) * width / range - 2, y - 13, 4, 26, g_pal.amber);
    }
    bm_fill_circle(x + pos, y, 10, g_pal.text_primary);
    ui_mark_rect_dirty(seekBar);
}

void frameTime(char (&text)[20], int position) {
    const int offset = position - replay.trigger;
    if (abs(offset) < 60 * replay.fps) {
        snprintf(text, sizeof(text), "%+.2f s", double(offset) / replay.fps);
    } else {
        text[0] = offset < 0 ? '-' : '+';
        span(text + 1, abs(offset) / replay.fps);
    }
}

void drawFrameStatus(bool valid) {
    const bool port = ui_is_portrait();
    const int x = port ? 24 : 737;
    const int y = motionValueY(2) + (port ? 104 : 108);
    const auto area = box(x, y - 14, g_fb_w - x - footer().x, 28);
    fill(area, g_pal.bg_ink);
    char held[64];
    const char* text;
    if (frameState == ReplayState::Loading) {
        text = "Loading the next frame...";
    } else if (frameState == ReplayState::Missing && imageStep >= 0 && mode != Mode::Grid) {
        char time[20];
        frameTime(time, imageStep);
        snprintf(held, sizeof(held), "Gap. Showing the frame at %s.", time);
        text = held;
    } else {
        text = !valid ? "No reading" :
               mode == Mode::Grid ? "Bright cells show changes in the image." :
               mode == Mode::Camera ? "Tap Trails to see the changes." :
               replay.motionFrames ? "Tap Camera to hide the trails." : "Tap Photo to hide the trails.";
    }
    label(x, y, text, g_pal.text_muted);
    ui_mark_rect_dirty(area);
}

void drawFrame(bool full) {
    static capture::Frame previous;
    static bool hadFrame, imageHasGrid;
    static int pendingStep;
    const int index = matches[cursor].index;
    const ReplayState prior = frameState;
    const bool audioLoading = (motionAudioLoad == MotionAudioLoad::Loading || playback == Playback::LoadSound);
    const bool needFrameFetch = replay.motionFrames && (step != imageStep || prior != ReplayState::Ready);
    const bool deferredFetch = needFrameFetch && audioLoading;
    // Streaming also loads the grids for the selected frame and its trail.
    // Never contend on SD with an in-flight WAV read!
    if (needFrameFetch && !audioLoading) {
        frameState = capture::fetchMotionFrame(index, step, media.pixels.get());
        if (frameState == ReplayState::Loading && prior == frameState && pendingStep == step && !full) return;
        pendingStep = step;
    }
    capture::Frame frame{};
    const bool valid = !deferredFetch && frameState != ReplayState::Loading && capture::frame(index, step, frame);
    const bool reset = full || hadFrame != valid || prior != frameState;
    if (!deferredFetch && frameState == ReplayState::Ready && media.pixels) {
        imageStep = step;
        imageHasGrid = valid;
        if (valid) trails.collect(frame);
    }
    if (mode == Mode::Grid) {
        if ((!deferredFetch && frameState != ReplayState::Loading) || full) drawGrid(frame, previous, valid, reset);
    } else if (full || (!deferredFetch && frameState == ReplayState::Ready)) {
        // Preserve the last picture and its exact trail through a gap, rotation or mode change.
        if (full) fill(grid, g_pal.bg_panel);
        drawCamera(imageHasGrid);
        if (full) ui_mark_rect_dirty(grid);
    }
    if (reset) drawFrameStatus(deferredFetch && frameState == ReplayState::Ready ? imageHasGrid : valid);
    char text[20];
    frameTime(text, step);
    drawMotionValue(0, text);
    if (!deferredFetch && (reset || (valid && frame.level != previous.level))) {
        if (valid) snprintf(text, sizeof(text), "%u %%", (unsigned)frame.level);
        drawMotionValue(1, valid ? text : "-");
    }
    if (!deferredFetch && (reset || (valid && frame.light != previous.light))) {
        if (valid) snprintf(text, sizeof(text), "%u %%", (unsigned)frame.light);
        drawMotionValue(2, valid ? text : "-");
    }
    drawSeekBar();
    if (valid) previous = frame;
    if (!deferredFetch) hadFrame = valid;
}

void seek(int x) {
    const int width = seekBar.w - 24;
    const int pos = ui_clampi(x - seekBar.x - 12, 0, width);
    const int next = replay.first + (pos * (replay.last - replay.first) + width / 2) / width;
    if (!playing && next == step) return;
    step = next;
    playing = false;
    stopMotionAudio();
    drawFrame(false);
    drawMotionControls(false);
}

void timelineTap(UiRect area, int x) {
    // Several findings can share one pixel. Use the time to choose the nearest finding.
    const UiRect track = timelinePlot(area);
    const int pixel = ui_clampi(x - track.x, 0, track.w);
    const int at = (pixel * run.elapsed + track.w / 2) / track.w;
    int nearest = -1;
    int distance = run.elapsed + 1;
    for (int i = 0; i < count; ++i) {
        const int delta = abs(matches[i].at - at);
        if (delta < distance) {
            nearest = i;
            distance = delta;
        }
    }
    if (nearest >= 0 && abs(pinX(track, nearest) - x) < 24) {
        selectFinding(nearest);
        view = View::Findings;
    } else if (run.elapsed) {
        second = (uint32_t)ui_clampi(at, 0, (int32_t)run.elapsed - 1);
        view = View::Readings;
    }
}

bool activate(const Target& item, int x) {
    redraw = true;
    int value = item.value;
    const bool replayControl = item.action == Action::Mode || item.action == Action::Seek ||
                               item.action == Action::Position || item.action == Action::Pause ||
                               item.action == Action::MotionSound;
    const bool soundControl = item.action == Action::Play || item.action == Action::PlayMode ||
                              item.action == Action::Volume || item.action == Action::SoundPage;
    if (!replayControl && !soundControl && (item.action != Action::Star || filter == Starred)) stopMedia();
    switch (item.action) {
        case Action::Delete:
            if (canDelete()) view = View::Delete;
            break;
        case Action::DeleteFinding: previewDelete(false); break;
        case Action::DeleteHunt: previewDelete(true); break;
        case Action::Cancel:
            if (view != View::Delete) capture::cancelDelete();
            view = capture::status().loading ? View::Canceling : View::Findings;
            break;
        case Action::Confirm:
            if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
                tab5_grove_ghost_arm_tripwire(false);
            }
            if (confirmReady && canDelete() && capture::confirmDelete(deletion.id, deletion.at)) {
                view = View::Deleting;
            } else {
                capture::cancelDelete();
                libraryError("Cannot start deletion. Tap Refresh.");
            }
            break;
        case Action::DeleteAllCancel:
            resetDeleteAllArmed();
            break;
        case Action::DeleteAll:
            if (!canDeleteAll()) {
                resetDeleteAllArmed();
                break;
            }
            if (deleteAllTaps == 0) {
                libraryNotice[0] = 0;
                deleteAllTaps = 1;
                deleteAllTapAt = tab5_hal_millis();
                deleteAllWaitRelease = true;
            } else if (deleteAllTaps == 1) {
                if (!deleteAllWaitRelease && tab5_hal_millis() - deleteAllTapAt >= 250u) {
                    deleteAllTaps = 2;
                    deleteAllTapAt = tab5_hal_millis();
                    deleteAllWaitRelease = true;
                }
            } else if (deleteAllTaps == 2) {
                if (!deleteAllWaitRelease && tab5_hal_millis() - deleteAllTapAt >= 250u) {
                    if (const auto* gr = tab5_grove_ghost_get_state(); gr && gr->tripwire_armed) {
                        tab5_grove_ghost_arm_tripwire(false);
                    }
                    resetDeleteAllArmed();
                    if (capture::startDeleteAllSessions()) {
                        lastDeleteAllDone = UINT32_MAX;
                        view = View::DeletingAll;
                    } else {
                        libraryError("Cannot delete hunts right now.");
                    }
                }
            }
            break;
        case Action::Retune:
            applyRetune(sessionNoteInfo);
            break;
        case Action::Play:
            if (soundExpanded && soundTargetAt == (uint32_t)value) {
                stopMedia();
            } else {
                stopMedia();
                soundExpanded = true;
                soundTargetAt = (uint32_t)value;
                requestMedia(value, true);
            }
            break;
        case Action::PlayMode: {
            const auto chosen = static_cast<tab5_evp_mode_t>(value);
            const auto currentBusy =
                playback == Playback::Switching ? pendingSwitchMode :
                (playback == Playback::Playing || playback == Playback::LoadSound) ? activeClipMode :
                TAB5_EVP_IDLE;
            mediaError = nullptr;
            if (currentBusy == chosen && chosen != TAB5_EVP_IDLE) {
                if (playback == Playback::LoadSound) activeClipMode = TAB5_EVP_IDLE;
                else stopSoundPlaybackOnly();
                break;
            }
            if (playback == Playback::LoadSound) {
                activeClipMode = chosen;
                break;
            }
            if (playback == Playback::Playing || playback == Playback::Switching || tab5_audio_clip_playing()) {
                tab5_audio_stop_clip();
                if (!tab5_audio_clip_playing()) {
                    activeClipMode = TAB5_EVP_IDLE;
                    pendingSwitchMode = TAB5_EVP_IDLE;
                    playback = Playback::Idle;
                    startCachedPlayback(chosen);
                } else {
                    pendingSwitchMode = chosen;
                    playback = Playback::Switching;
                }
                break;
            }
            if (cachedSound.samples && cachedSound.count) {
                startCachedPlayback(chosen);
            } else if (soundExpanded && soundTargetAt != UINT32_MAX) {
                activeClipMode = chosen;
                requestMedia(soundTargetAt, true);
            }
            break;
        }
        case Action::Volume: {
            const int cur = volumeStep(tab5_audio_get_volume());
            const int next = ui_clampi(cur + value, 0, 10);
            tab5_audio_set_volume(kVolSteps[next]);
            break;
        }
        case Action::MotionSound: {
            const bool next = !tab5_audio_get_motion_sound();
            tab5_audio_set_motion_sound(next);
            motionAudioError = nullptr;
            if (!next) {
                stopMotionAudio();
                if (motionAudioLoad == MotionAudioLoad::Loading) {
                    capture::cancelMedia();
                    playback = Playback::Idle;
                    motionAudioLoad = MotionAudioLoad::Idle;
                    lastFrame = tab5_hal_millis();
                    frameRemainder = 0;
                }
            } else if (cachedSound.samples && cachedSound.count > 0 && soundTargetAt == selected.at) {
                motionAudioLoad = MotionAudioLoad::Ready;
                motionAudioPlay = MotionAudioPlay::Idle;
            } else {
                motionAudioLoad = MotionAudioLoad::Idle;
                motionAudioPlay = MotionAudioPlay::Idle;
            }
            break;
        }
        case Action::Photo:
            if (view != View::Photo) photoSource = view;
            view = View::Photo;
            requestMedia(value, false);
            break;
        case Action::Back: view = photoSource; break;
        case Action::Sensors:
            second = value;
            view = View::Sensors;
            break;
        case Action::Spectrum:
            view = View::Spectrum;
            spectrumPage = 0;
            if (spectrum) spectrum->length = 0;
            soundExpanded = true;
            soundTargetAt = selected.at;
            requestMedia(selected.at, true);
            break;
        case Action::SoundPage:
            if (value < 0) spectrumPage -= Spectrogram::Page;
            else spectrumPage += Spectrogram::Page;
            break;
        case Action::Temperature:
            temperatureRadius = value;
            view = View::Temperature;
            break;
        case Action::Trends: view = View::Trends; break;
        case Action::Home: resetDeleteAllArmed(); return true;
        case Action::Refresh: resetDeleteAllArmed(); libraryNotice[0] = 0; ui_review_open(false); break;
        case Action::Page: resetDeleteAllArmed(); firstSession = value; break;
        case Action::Open: resetDeleteAllArmed(); libraryNotice[0] = 0; openSession(value); break;
        case Action::Sessions: resetDeleteAllArmed(); view = View::Library; break;
        case Action::Filter: applyFilter((Filter)value); break;
        case Action::Timeline: timelineTap(item.area, x); break;
        case Action::Select: selectFinding(value); break;
        case Action::Star: {
            if (count) {
                capture::setStarred(selected.at, !starredAt(selected.at));
                if (filter == Starred) applyFilter(Starred, cursor);
            }
            break;
        }
        case Action::Readings:
            second = value;
            view = View::Readings;
            break;
        case Action::Findings: view = View::Findings; break;
        case Action::Shift:
            second = run.elapsed ? (uint32_t)ui_clampi((int32_t)second + value, 0, (int32_t)run.elapsed - 1) : 0u;
            break;
        case Action::Motion:
            view = View::Motion;
            replayState = ReplayState::Loading;
            mode = Mode::Grid;
            playing = true;
            step = 0;
            break;
        case Action::Mode:
            mode = Mode(value);
            break;
        case Action::Seek:
            seeking = true;
            seek(x);
            redraw = false;
            break;
        case Action::Position:
        case Action::Pause:
            if (item.action == Action::Position) {
                step = value;
                playing = false;
                stopMotionAudio();
                drawFrame(false);
            } else if (!playing && step == replay.last) {
                step = replay.first;
                playing = replay.first < replay.last;
                stopMotionAudio();
                drawFrame(false);
            } else {
                playing = !playing;
                if (!playing) stopMotionAudio();
            }
            drawMotionControls(false);
            lastFrame = tab5_hal_millis();
            frameRemainder = 0;
            redraw = false;
            break;
    }
    return false;
}
bool tappedAt(const UiRect& r, const tab5_touch_state_t* touch, int16_t pad, int16_t& out_x) {
    if (!ui_rect_tapped(r, touch, pad)) return false;
    for (uint8_t i = 0; i < TAB5_MAX_TOUCH_POINTS; ++i) {
        const auto& pt = touch->points[i];
        if (pt.valid && pt.just_pressed && r.contains_padded(pt.x, pt.y, pad)) {
            out_x = pt.x;
            return true;
        }
    }
    out_x = touch->primary_x;
    return true;
}
} // namespace

bool ui_review_busy() {
    return view == View::Deleting || view == View::DeletingAll || view == View::Canceling;
}

bool ui_review_delete_busy() {
    return s_review_delete_busy.load(std::memory_order_acquire);
}

void ui_review_notify_external_change(uint32_t id) {
    s_external_change_id.store(id, std::memory_order_release);
    s_external_change_pending.store(true, std::memory_order_release);
}

void ui_review_close() {
    s_review_open.store(false, std::memory_order_release);
    s_review_delete_busy.store(false, std::memory_order_release);
    resetDeleteAllArmed();
    if (view == View::Preview || view == View::Confirm) capture::cancelDelete();
    stopMedia();
    playing = false;
    seeking = false;
}

void ui_review_open(bool openLatest) {
    ui_review_close();
    s_review_open.store(true, std::memory_order_release);
    s_external_change_pending.store(false, std::memory_order_release);
    firstSession = 0;
    sessions = 0;
    latest = openLatest;
    view = View::Scan;
    error[0] = 0;
    libraryNotice[0] = 0;
    libraryNoticeWarn = false;
    sessionNoteInfo = {};
    retuneApplied = false;
    retuneConfirmText[0] = 0;
    redraw = true;
    syncReviewDeleteFlag();
    // The card task already loaded the final file when Capture stopped.
    const auto status = capture::status();
    if (!latest || !status.selected || status.selected != status.id ||
        status.phase != capture::Phase::Done) capture::refresh();
}

bool ui_review_frame(const tab5_touch_state_t* touch, bool full) {
    if (s_external_change_pending.exchange(false, std::memory_order_acq_rel)) {
        const uint32_t changedId = s_external_change_id.load(std::memory_order_acquire);
        if (view != View::Scan && view != View::Open && view != View::Deleting &&
            view != View::DeletingAll && view != View::Canceling) {
            stopMedia();
            playing = false;
            seeking = false;
            resetDeleteAllArmed();
            const auto st = capture::status();
            if (view == View::Library) {
                sessions = capture::sessionCount();
                if (firstSession >= sessions) firstSession = 0;
                redraw = true;
            } else if (run.id && (run.id == changedId || st.selected != run.id)) {
                if (st.selected == run.id && !st.loading && !st.temporary) {
                    sessions = capture::sessionCount();
                    Session next{};
                    bool foundSess = false;
                    for (int i = 0; i < sessions; ++i) {
                        if (capture::session(i, next) && next.id == run.id) {
                            sessionIndex = i;
                            run = next;
                            foundSess = true;
                            break;
                        }
                    }
                    if (foundSess && matches) {
                        start = localStart(run);
                        if (!capture::timeline(peaks)) memset(peaks, 255, sizeof(peaks));
                        applyFilter(filter, cursor);
                        if (!count && filter != All) applyFilter(All);
                        if (view == View::Motion || view == View::Photo) view = View::Findings;
                        redraw = true;
                    } else {
                        ui_review_open(false);
                    }
                } else {
                    ui_review_open(false);
                }
            }
        }
    }
    if (full || !touch || !touch->primary_down) seeking = false;
    // Reject a second tap from the choice screen. Wait until the user releases the confirm area.
    if (view == View::Confirm && !confirmReady &&
        !ui_rect_held(confirmArea, touch, nullptr, nullptr, 12) &&
        tab5_hal_millis() - confirmStart >= 500) {
        confirmReady = true;
        redraw = true;
    }
    // Enforce 5 s idle timeout, busy-state cancel, and 250 ms finger-lift debounce on Delete All.
    if (view == View::Library && deleteAllTaps > 0) {
        const uint32_t elapsedTap = tab5_hal_millis() - deleteAllTapAt;
        if (!canDeleteAll() || elapsedTap >= 5000u) {
            resetDeleteAllArmed();
            redraw = true;
        } else if (deleteAllWaitRelease &&
                   !ui_rect_held(deleteAllBtnArea, touch, nullptr, nullptr, 12) &&
                   elapsedTap >= 250u) {
            deleteAllWaitRelease = false;
            redraw = true;
        }
    }
    int16_t seekX = 0;
    if (seeking) {
        if (view == View::Motion && ui_rect_held(seekBar, touch, &seekX, nullptr, 24)) {
            seek(seekX);
        } else {
            seeking = false;
        }
    }
    if (view == View::DeletingAll) {
        pollDeleteAll();
    } else if (view == View::Scan || view == View::Open || view == View::Deleting || view == View::Canceling) {
        pollCard();
    } else if (!seeking && !redraw && !full && touch) {
        int16_t tapX = 0;
        bool handled = false;
        for (int16_t pad : {int16_t(0), int16_t(4)}) {
            for (int i = 0; i < targetCount; ++i) {
                const auto& item = targets[i];
                if (tappedAt(item.area, touch, pad, tapX)) {
                    if (activate(item, tapX)) return true;
                    handled = true;
                    break;
                }
            }
            if (handled) break;
        }
    }

    // Process Cancel even if the card worker finished during the same frame.
    if (view == View::Preview && !redraw) pollCard();
    syncReviewDeleteFlag();
    pollMotion();
    loadFirstImage();
    pollMedia();
    pollMotionAudioLoad();

    const bool bodyChanged = redraw || full;
    if (bodyChanged) {
        redraw = false;
        targetCount = 0;
        grid = {};
        const UiRect body = box(0, UI_TOPBAR_H, g_fb_w, g_fb_h - UI_TOPBAR_H);
        fill(body, g_pal.bg_ink);
        switch (view) {
            case View::Delete:
            case View::Confirm: drawDelete(); break;
            case View::Preview:
                center(g_fb_h / 2, "Counting files...", g_pal.primary);
                button(footer(), "Cancel", Action::Cancel, 0, Primary);
                break;
            case View::Canceling: center(g_fb_h / 2, "Canceling...", g_pal.primary); break;
            case View::Deleting: center(g_fb_h / 2, "Deleting files...", g_pal.primary); break;
            case View::DeletingAll: drawDeletingAll(); break;
            case View::Scan: center(g_fb_h / 2, "Reading the session list...", g_pal.primary); break;
            case View::Open: center(g_fb_h / 2, "Reading the session...", g_pal.primary); break;
            case View::Library: drawLibrary(); break;
            case View::Findings: drawFindings(); break;
            case View::Readings: drawReadings(); break;
            case View::Photo: drawPhoto(); break;
            case View::Sensors: drawSensors(); break;
            case View::Spectrum: drawSpectrum(); break;
            case View::Temperature: drawTemperature(); break;
            case View::Trends: drawTrends(); break;
            case View::Motion: drawMotion(); break;
        }
        tab5_fb_mark_all_dirty();
    }
    if (view == View::Spectrum) updateSpectrumCursor();
    if (!grid.w) return false;
    const uint32_t now = tab5_hal_millis();
    if (bodyChanged) {
        lastFrame = now;
        frameRemainder = 0;
        drawFrame(true);
    } else if (frameState == ReplayState::Loading || motionAudioLoad == MotionAudioLoad::Loading) {
        // Card latency or initial WAV load must not advance the playback clock or skip past a paused seek.
        lastFrame = now;
        if (frameState == ReplayState::Loading && motionAudioLoad != MotionAudioLoad::Loading) drawFrame(false);
    } else if (playing) {
        // Keep the fraction of a frame. At 15 fps, a frame lasts 66 2/3 ms.
        frameRemainder += (now - lastFrame) * replay.fps;
        lastFrame = now;
        if (frameRemainder >= 1000) {
            step += frameRemainder / 1000;
            if (step > replay.last) step = replay.last;
            frameRemainder %= 1000;
            drawFrame(false);
        }
    }
    if (playing && step == replay.last && frameState != ReplayState::Loading &&
        motionAudioLoad != MotionAudioLoad::Loading) {
        playing = false;
        stopMotionAudio();
        drawMotionControls(false);
    }
    syncMotionAudio();
    return false;
}

const char* ui_review_help(int page) {
    if (page < 0 || page > 3) return nullptr;
    if (view == View::Findings && page == 3 && canDelete()) {
        return "Tap Delete to clean up practice files.\n"
               "Delete finding removes just ONE clue\n"
               "and keeps all other clues and readings!\n"
               "Delete hunt removes the whole session.\n"
               "Check the date and counts carefully.\n"
               "Tap Cancel to keep everything safe!";
    }
    if (page > 2) return nullptr;
    switch (view) {
        case View::Delete:
        case View::Preview:
        case View::Confirm:
            if (page) return nullptr;
            return "Delete finding removes one clue's files\n"
                   "while keeping your hunt log intact!\n"
                   "Delete hunt erases the entire session.\n"
                   "Check the date, time, and file counts.\n"
                   "Tap Cancel to keep every file safe.\n"
                   "Wait a moment, then tap delete to confirm.";
        case View::Deleting:
        case View::DeletingAll:
        case View::Canceling:
            if (page) return nullptr;
            return "Hang tight while your Tab5 finishes!\n"
                   "Keep the microSD card inside the slot.";
        case View::Scan:
        case View::Open:
        case View::Library:
            if (page) return nullptr;
            return "Tap any saved hunt to inspect its clues!\n"
                   "Your newest stakeout sits at the top.\n"
                   "Each row shows hunt length and findings.\n"
                   "Swapped cards? Tap Refresh to rescan!";
        case View::Findings:
            if (page == 0) return "Tap any clue row to see what jumped!\n"
                                  "Tap Play sound for 1x, 0.5x, or Reverse!\n"
                                  "Close your eyes and listen before guessing!\n"
                                  "Tap View photo to check for pets or lights.\n"
                                  "Tap Motion replay for 2-second time travel!\n"
                                  "Tap Star to bookmark your favorite clues.";
            if (page == 1) return "Missing a photo or sound clip on a clue?\n"
                                  "Before your next hunt, tap Home > Options.\n"
                                  "Always ask everyone before you record!\n"
                                  "Turn ON Save motion frames, Save photos,\n"
                                  "and Save sound clips, then tap Apply.\n"
                                  "Your choices stay until you change them!";
            return "Tap 2+ sensors for your strongest proof!\n"
                   "One table knock triggers Sound + Vibration.\n"
                   "Tap Starred to see your bookmarked clues.\n"
                   "Tap Timeline to jump along diamond pins!\n"
                   "Tap All readings to check second by second.\n"
                   "Optional Port A tab shows if an add-on ran.";
        case View::Photo:
            if (page) return nullptr;
            return "Here is the camera photo from that clue!\n"
                   "Check the edges for shadows, pets, or hands.\n"
                   "The card file path is shown underneath.\n"
                   "Tap Back to return to your clue.";
        case View::Spectrum:
            if (page) return nullptr;
            return "Time runs from left to right.\n"
                   "Higher sounds appear near the top.\n"
                   "Brighter colors show stronger sounds.\n"
                   "Tap a speed to play the saved clip.\n"
                   "The line follows playback.";
        case View::Sensors:
            if (page) return nullptr;
            return "A dash means no reading that second.\n"
                   "Use the arrows to check nearby seconds.\n"
                   "The IMU measures tablet movement.\n"
                   "Ambient is the Port A temperature.";
        case View::Temperature:
            if (page) return nullptr;
            return "The U028 measures object temperature.\n"
                   "The center line marks the finding.\n"
                   "A gap indicates missing readings.\n"
                   "Tap a time range to change the scale.\n"
                   "Tap Findings to return to the list.";
        case View::Trends:
            if (page) return nullptr;
            return "Diamonds mark every finding on the hunt!\n"
                   "Tap any diamond to jump to that clue.\n"
                   "Tap between diamonds to check quiet seconds.\n"
                   "Orange bars mark any pause in the log.\n"
                   "The center line marks the clue moment\n"
                   "with 8 seconds of graph on each side!";
        case View::Readings:
            if (page == 1) return "Optional Port A thermal add-ons:\n"
                                  "You need no Port A add-ons to hunt!\n"
                                  "If you have an optional U016 thermal camera,\n"
                                  "you can see the lowest and highest values.\n"
                                  "If you have an optional U028 non-contact\n"
                                  "infrared (NCIR) thermometer, read one spot.";
            if (page == 2) return "Optional Port A doorway & EMF add-ons:\n"
                                  "If you have an optional U172 doorway sensor,\n"
                                  "distance shows in millimeters (mm).\n"
                                  "Time of flight (ToF) times a light pulse!\n"
                                  "A sudden drop means something crossed.\n"
                                  "Optional EMF add-ons log milligauss (mG).";
            if (page) return nullptr;
            return "Tap -1 s or +1 s to step through time!\n"
                   "0 means calm. A dash means no data.\n"
                   "Radio and Bluetooth Low Energy (BLE)\n"
                   "changes are measured in decibels (dB).\n"
                   "Brightness tracks lamps or headlights.\n"
                   "Tap Play sound or View photo if saved.\n"
                   "Tap Findings to return to your clue list.";
        case View::Motion:
            if (page == 1) return "Trails paints orange on new movement\n"
                                  "and glowing blue on the earlier path!\n"
                                  "Tap Camera to inspect the clean room view.\n"
                                  "Tap Grid to see the 24 x 14 sensor zones.\n"
                                  "During any card pause, the last frame holds.\n"
                                  "Older hunts may show a Grid replay only.";
            if (page) return nullptr;
            return "Welcome to your 2-second time machine!\n"
                   "0.00 s marks the exact trigger peak.\n"
                   "Drag the scrub bar to inspect any frame!\n"
                   "Tap Before, At trigger, or After to jump.\n"
                   "Tap Pause to freeze, or Resume / Replay.\n"
                   "Tap Findings to return to your clue list.";
    }
    return nullptr;
}
