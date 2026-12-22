#include "ui_plots.h"
#include "tab5_capture.h"
#include "ui_common.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

static uint32_t nowMs = 1000;
static bool previewOn;
static int previewRequests, sfxClicks;
static capture::LiveSnapshot mockSnap{};
static capture::Finding mockLive{};
static std::vector<std::string> drawnStrings;

int16_t g_fb_w = 1280, g_fb_h = 720;
static uint16_t fb[TAB5_SCREEN_W * TAB5_SCREEN_H];
UiGhostPalette g_pal{
    BM_RGB565(6, 15, 25), BM_RGB565(11, 25, 39), BM_RGB565(15, 32, 47), BM_RGB565(20, 45, 65),
    BM_RGB565(6, 17, 28), BM_RGB565(24, 51, 69), BM_RGB565(43, 72, 94), BM_RGB565(235, 246, 255),
    BM_RGB565(161, 187, 206), BM_RGB565(4, 20, 32), BM_RGB565(107, 214, 255), BM_RGB565(98, 235, 198),
    BM_RGB565(255, 194, 97), BM_RGB565(255, 105, 120)
};

uint16_t *bm_gfx_fb() { return fb; }
bool ui_is_night_red() { return false; }
bool ui_is_dimmed() { return false; }
uint32_t tab5_hal_millis() { return nowMs; }
void tab5_audio_play_sfx(tab5_sfx_t) { ++sfxClicks; }
void tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h) {
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= g_fb_w && y + h <= g_fb_h);
}
void bm_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
    assert(x >= 0 && y >= 0 && w >= 0 && h >= 0 && x + w <= g_fb_w && y + h <= g_fb_h);
    for (int r = y; r < y + h; ++r) std::fill_n(fb + r * g_fb_w + x, w, c);
}
void bm_fill_round_rect(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_circle(int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_ring(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_thick_line(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_hline(int16_t, int16_t, int16_t, uint16_t) {}
int16_t bm_text_width(const char *s, BmFontId f) {
    constexpr int widths[] = {7, 9, 12, 21};
    return int16_t(widths[f] * strlen(s));
}
int16_t bm_font_ascent(BmFontId f) {
    constexpr int asc[] = {11, 14, 18, 30};
    return int16_t(asc[f]);
}
void bm_draw_string(int16_t x, int16_t y, const char *s, uint16_t, uint32_t, BmFontId, BmTextAlign) {
    assert(x >= 0 && y >= 0 && x < g_fb_w && y < g_fb_h);
    drawnStrings.emplace_back(s);
}
bool ui_rect_tapped(const UiRect &r, const tab5_touch_state_t *touch, int16_t pad) {
    return touch && touch->primary_just_pressed && r.contains_padded(touch->primary_x, touch->primary_y, pad);
}

namespace accessories {
bool usingCamera() { return false; }
} // namespace accessories

namespace capture {
Options options() { return {}; }
Finding live() { return mockLive; }
LiveSnapshot liveSnapshot() { return mockSnap; }
void requestCameraPreview(bool enable) {
    previewOn = enable;
    if (enable) ++previewRequests;
}
bool cameraPreviewActive() { return previewOn; }
} // namespace capture

static bool hasLabel(const char *sub) {
    for (const auto &s : drawnStrings)
        if (s.find(sub) != std::string::npos) return true;
    return false;
}

int main() {
    mockSnap = {};
    mockSnap.ch[capture::ChSound] = {3.0f, 29.0f, 4.0f, 15.0f, true, false, false, 1};
    mockSnap.ch[capture::ChVibration] = {4.0f, 3.0f, 5.0f, 45.0f, true, false, false, 1};
    mockSnap.ch[capture::ChMotion] = {0.0f, 0.0f, 0.0f, 10.0f, false, false, true, 0};
    mockSnap.ch[capture::ChRadio] = {1.2f, 4.5f, 1.5f, 6.0f, true, false, false, 1};

    for (bool portrait : {false, true}) {
        g_fb_w = portrait ? 720 : 1280;
        g_fb_h = portrait ? 1280 : 720;
        const UiRect area = portrait ? UiRect{20, 176, 680, 460} : UiRect{28, 171, 786, 450};
        drawnStrings.clear();
        std::fill_n(fb, g_fb_w * g_fb_h, 0);
        ui_plots_frame(area, true, false);
        assert(hasLabel("Floor 29 dB"));
        assert(hasLabel("Tap to check"));
        assert(hasLabel("Camera standby"));
        assert(hasLabel("Jitter +/-4.5 dB"));

        // Verify amber dashed threshold pixels were painted into the graph region.
        int amberPixels = 0;
        for (int y = area.y + 45; y < area.y + area.h; ++y) {
            for (int x = area.x + 164; x < area.x + area.w - 10; ++x) {
                if (fb[y * g_fb_w + x] == g_pal.amber) ++amberPixels;
            }
        }
        assert(amberPixels > 200);

        // Verify tapping the Motion row triggers camera preview when disarmed (and ignored when armed).
        const int motionY = area.y + 45 + (area.h - 45) * 2 / 4 + 30;
        tab5_touch_state_t t{};
        t.primary_just_pressed = t.primary_down = true;
        t.primary_x = area.x + 100;
        t.primary_y = int16_t(motionY);
        const int beforeReq = previewRequests;
        assert(ui_plots_touch(area, &t, false));
        assert(previewOn && previewRequests == beforeReq + 1);
        assert(!ui_plots_touch(area, &t, true));

        // Advance time & check dynamic update with muted Sound channel.
        nowMs += 32;
        mockSnap.ch[capture::ChSound].muted = true;
        drawnStrings.clear();
        ui_plots_frame(area, false, false);
        assert(hasLabel("Muted"));
        mockSnap.ch[capture::ChSound].muted = false;
    }
    puts("The Home plots and readiness tests passed in both orientations.");
}
