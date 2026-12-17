// RF & Drain page: every draw stays inside its panel in 1280x720 and 720x1280 for the
// Traces, Wi-Fi and BLE tabs; no "BLE" text or tab appears without a BLE controller; the
// controls and tabs stay >= 56 px tall; Lock/Rescan reach the HAL.
#include "ui_common.h"
#include "tab5_capture.h"

capture::Options capture::options() { return {}; }
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

int16_t g_fb_w = 1280, g_fb_h = 720;
UiGhostPalette g_pal{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};

static uint32_t now = 1000;
static tab5_touch_state_t touch;
static tab5_wireless_state_t W;
static tab5_ghost_sensors_t G;
static tab5_power_state_t P;
static tab5_imu_state_t I;
static int lockCalls, resetCalls, scanCalls;

struct Box {
    int x, y, w, h;
    std::string what;
};
static std::vector<Box> boxes;
static std::vector<std::string> strings;
struct Pill {
    UiRect r;
    std::string label;
};
static std::vector<Pill> pills;

static void box(int x, int y, int w, int h, const std::string& what) { boxes.push_back({x, y, w, h, what}); }

static int charW(BmFontId f) { return f == BM_FONT_14 ? 8 : f == BM_FONT_18 ? 11 : f == BM_FONT_24 ? 14 : 24; }
static int fontH(BmFontId f) { return f == BM_FONT_14 ? 14 : f == BM_FONT_18 ? 18 : f == BM_FONT_24 ? 24 : 40; }

int16_t bm_text_width(const char* s, BmFontId f) { return (int16_t)(strlen(s) * charW(f)); }
int16_t bm_font_ascent(BmFontId f) { return (int16_t)fontH(f); }
void bm_draw_string(int16_t x, int16_t y, const char* s, uint16_t, uint32_t, BmFontId f, BmTextAlign a) {
    strings.push_back(s);
    const int w = bm_text_width(s, f), h = fontH(f);
    int left = x, top = y;
    if (a == BM_ALIGN_MID_CENTER || a == BM_ALIGN_TOP_CENTER || a == BM_ALIGN_BOT_CENTER) left = x - w / 2;
    if (a == BM_ALIGN_MID_RIGHT || a == BM_ALIGN_TOP_RIGHT) left = x - w;
    if (a == BM_ALIGN_MID_LEFT || a == BM_ALIGN_MID_CENTER || a == BM_ALIGN_MID_RIGHT) top = y - h / 2;
    box(left, top, w, h, std::string("text '") + s + "'");
}
void bm_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t) { box(x, y, w, h, "fill"); }
void bm_fill_round_rect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t, uint16_t) { box(x, y, w, h, "round"); }
void bm_hline(int16_t x, int16_t y, int16_t w, uint16_t) { box(x, y, w, 1, "hline"); }
void bm_vline(int16_t x, int16_t y, int16_t h, uint16_t) { box(x, y, 1, h, "vline"); }
void bm_fill_circle(int16_t x, int16_t y, int16_t r, uint16_t) { box(x - r, y - r, 2 * r + 1, 2 * r + 1, "circle"); }
void bm_draw_thick_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t r, uint16_t) {
    box((x0 < x1 ? x0 : x1) - r, (y0 < y1 ? y0 : y1) - r, abs(x1 - x0) + 2 * r + 1, abs(y1 - y0) + 2 * r + 1, "line");
}
void tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h) { box(x, y, w, h, "dirty"); }

bool ui_rect_tapped(const UiRect& r, const tab5_touch_state_t* t, int16_t pad) {
    return t && t->primary_just_pressed && r.contains_padded(t->primary_x, t->primary_y, pad);
}
void ui_draw_panel(const UiRect& r, uint16_t, bool, int16_t) { box(r.x, r.y, r.w, r.h, "panel"); }
void ui_draw_inset(const UiRect& r, int16_t) { box(r.x, r.y, r.w, r.h, "inset"); }
void ui_draw_button(const UiRect& r, const char* label, uint16_t, uint16_t, BmFontId f, int16_t) {
    pills.push_back({r, label});
    box(r.x, r.y, r.w, r.h, "button");
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, 0, 0, f, BM_ALIGN_MID_CENTER);
}
void ui_draw_pill(const UiRect& r, const char* label, uint16_t, bool, BmFontId f, int16_t) {
    pills.push_back({r, label});
    box(r.x, r.y, r.w, r.h, "pill");
    bm_draw_string(r.x + r.w / 2, r.y + r.h / 2, label, 0, 0, f, BM_ALIGN_MID_CENTER);
}
void ui_draw_gauge_bar(int16_t x, int16_t y, int16_t w, int16_t h, float, uint16_t, uint16_t) { box(x, y, w, h, "bar"); }

uint32_t tab5_hal_millis() { return now; }
bool tab5_wireless_copy_state(tab5_wireless_state_t* out) {
    *out = W;
    return true;
}
const tab5_wireless_state_t* tab5_wireless_get_state() { return &W; }
void tab5_wireless_trigger_full_scan() { ++scanCalls; }
void tab5_wireless_set_external_antenna(bool on) { W.external_antenna = on; }
const tab5_ghost_sensors_t* tab5_ghost_get_sensors() { return &G; }
void tab5_ghost_lock_baselines() {
    ++lockCalls;
    G.rf_baseline_locked = G.wifi_baseline_locked = true;
    G.ble_baseline_locked = W.ble_available;
}
void tab5_ghost_reset_baselines() {
    ++resetCalls;
    G.rf_baseline_locked = G.wifi_baseline_locked = G.ble_baseline_locked = false;
}
const tab5_power_state_t* tab5_power_get_state() { return &P; }
const tab5_imu_state_t* tab5_imu_get_state() { return &I; }
void tab5_audio_play_tone(uint16_t, uint16_t) {}
void tab5_audio_play_sfx(tab5_sfx_t) {}

struct Panels {
    UiRect radio, power, chip;
};
static Panels panels() {
    if (g_fb_h > g_fb_w) return {{16, 94, 688, 646}, {16, 754, 688, 208}, {16, 976, 688, 208}};
    return {{16, 94, 688, 610}, {720, 94, 544, 298}, {720, 406, 544, 298}};
}
static bool inside(const Box& b, const UiRect& r) {
    return b.x >= r.x && b.y >= r.y && b.x + b.w <= r.x + r.w && b.y + b.h <= r.y + r.h;
}

static void checkBounds() {
    const Panels p = panels();
    const int bottom = g_fb_h > g_fb_w ? g_fb_h - UI_PORTRAIT_DOCK_H : g_fb_h;
    for (const Box& b : boxes) {
        const bool ok = b.x >= 0 && b.y >= UI_TOPBAR_H && b.x + b.w <= g_fb_w && b.y + b.h <= bottom &&
                        (inside(b, p.radio) || inside(b, p.power) || inside(b, p.chip));
        if (!ok) {
            fprintf(stderr, "%dx%d out of panel: %s at %d,%d %dx%d\n", g_fb_w, g_fb_h, b.what.c_str(), b.x, b.y, b.w, b.h);
            assert(false);
        }
    }
}

static bool drew(const char* needle) {
    for (const auto& s : strings)
        if (s.find(needle) != std::string::npos) return true;
    return false;
}

static void frame(bool full, int tapX = -1, int tapY = -1) {
    boxes.clear();
    strings.clear();
    pills.clear();
    touch = {};
    if (tapX >= 0) {
        touch.primary_just_pressed = true;
        touch.primary_x = (int16_t)tapX;
        touch.primary_y = (int16_t)tapY;
    }
    now += 120;
    ui_rf_update(&touch, 0.016f, full);
    checkBounds();
}

static UiRect pill(const char* label) {
    for (const auto& p : pills)
        if (p.label == label) return p.r;
    return {0, 0, 0, 0};
}

static void tap(const char* label) {
    UiRect r = pill(label);
    if (!r.w) { // Not redrawn this frame: redraw everything to learn the hit box.
        frame(true);
        r = pill(label);
    }
    assert(r.w > 0);
    frame(false, r.x + r.w / 2, r.y + r.h / 2);
}

static void fillRadio(bool ble) {
    W = {};
    W.c6_link_ready = true;
    W.c6_power_on = true;
    W.ble_available = ble;
    W.wifi_count = 9;
    W.wifi_seen = 23;
    W.wifi_generation = 4;
    const char* ssids[] = {"Home-Network-With-A-Very-Long-SSID-Name", "Neighbor", "Cafe Guest", "", "PrinterDirect",
                           "Mesh-Node-2", "Library", "Garage", "Attic"};
    for (int i = 0; i < W.wifi_count; ++i) {
        tab5_wifi_ap_t& ap = W.wifi_list[i];
        snprintf(ap.ssid, sizeof(ap.ssid), "%s", ssids[i]);
        ap.rssi = (int8_t)(-38 - i * 7);
        ap.channel = (uint8_t)(1 + (i * 5) % 13);
        snprintf(ap.auth_name, sizeof(ap.auth_name), "%s", i == 2 ? "OPEN" : i == 1 ? "WPA2/3" : "WPA2");
        ap.bssid_key = 0x100 + i;
        ap.delta_db = (int8_t)(i == 0 ? -12 : i);
        ap.is_new = i == 4;
    }
    if (ble) {
        W.ble_generation = 3;
        W.ble_count = 8;
        W.ble_seen = 31;
        const char* names[] = {"Apple 3F:1A", "Galaxy Buds2 Pro Extra Long Name", "BLE-99:00", "Tile 01:02",
                               "Google 10:20", "Xiaomi 55:66", "Bose QC45", "Garmin 77:88"};
        const char* vendors[] = {"Apple", "Samsung", "", "Tile", "Google", "Xiaomi", "Bose", "Garmin"};
        for (int i = 0; i < W.ble_count; ++i) {
            tab5_ble_dev_t& d = W.ble_list[i];
            snprintf(d.name, sizeof(d.name), "%s", names[i]);
            snprintf(d.vendor, sizeof(d.vendor), "%s", vendors[i]);
            snprintf(d.mac, sizeof(d.mac), "C8:69:CD:9C:%02X:1A", i);
            d.has_name = i == 1 || i == 6;
            d.company_id = i == 2 ? 0x1234 : 0x004C;
            d.rssi = (int8_t)(-45 - i * 6);
            d.est_distance_m = 0.4f + i * 2.5f;
            d.delta_db = (int8_t)(i == 3 ? 9 : -i);
            d.is_new = i == 5;
        }
    }
    W.baseline_annotated = true;
    G = {};
    P = {};
    P.ina226_available = true;
    P.power_mw = 4321.0f;
    P.battery_voltage_v = 7.62f;
    I = {};
    I.available = true;
    I.temp_c = 41.3f;
}

static void lockedSensors(bool ble) {
    G.rf_baseline_locked = G.wifi_baseline_locked = true;
    G.ble_baseline_locked = ble;
    G.wifi_disturbance_db = 7.4f;
    G.ble_disturbance_db = 2.1f;
    G.rf_disturbance_db = 7.4f;
    G.wifi_new_count = 1;
    G.ble_new_count = 2;
    snprintf(G.wifi_top_mover, sizeof(G.wifi_top_mover), "%.31s", "Home-Network-With-A-Very-Long-SSID-Name");
    G.wifi_top_delta_db = -12;
    snprintf(G.ble_top_mover, sizeof(G.ble_top_mover), "Tile 01:02");
    G.ble_top_delta_db = 9;
}

static void checkControls() {
    for (const char* label : {"Traces", "Wi-Fi"}) assert(pill(label).h >= 56);
    const UiRect lock = pill("Lock baseline").w ? pill("Lock baseline") : pill("Reset baseline");
    assert(lock.h >= 56);
    const UiRect ant = pill("Internal 3D").w ? pill("Internal 3D") : pill("External MMCX");
    assert(ant.h >= 56);
    assert(pill("Rescan 2.4 GHz").h >= 56 || pill("Scanning Wi-Fi...").h >= 56 ||
           pill("Scanning Wi-Fi + BLE...").h >= 56);
}

static void runOrientation(bool portrait) {
    g_fb_w = portrait ? 720 : 1280;
    g_fb_h = portrait ? 1280 : 720;

    // 1. No BLE controller: no BLE tab, no BLE trace, no "BLE --" anywhere, Wi-Fi fills the panel.
    ui_rf_init();
    assert(ui_wireless_active_tab() == 0);
    fillRadio(false);
    frame(true);
    checkControls();
    assert(drew("Wi-Fi signal change") && drew("Tap Lock baseline"));
    assert(!drew("BLE"));
    assert(pill("BLE").w == 0);
    const UiRect wifiTab = pill("Wi-Fi");
    const UiRect tracesTab = pill("Traces");
    assert(wifiTab.w > 300); // Two tabs share the full width.
    for (int i = 0; i < 25; ++i) frame(false);
    const int locksBefore = lockCalls;
    tap("Lock baseline");
    assert(lockCalls == locksBefore + 1);
    lockedSensors(false);
    for (int i = 0; i < 40; ++i) frame(false); // Wiper wraps without leaving the plot.
    assert(!drew("BLE"));
    frame(true);
    assert(drew("7.4 dB") && drew("23 APs  +1 new"));
    frame(false, wifiTab.x + wifiTab.w / 2, wifiTab.y + wifiTab.h / 2);
    frame(false);
    frame(true);
    assert(drew("Cafe Guest") && drew("Ch 11") && drew("OPEN") && drew("-38 dBm") && drew("-12 dB") && drew("NEW"));
    assert(drew("<Hidden Network>"));
    assert(!drew("BLE"));
    const int scans = scanCalls;
    tap("Rescan 2.4 GHz");
    assert(scanCalls == scans + 1);
    assert(drew("Scanning Wi-Fi...") && !drew("BLE"));
    W.wifi_generation++;
    frame(false);
    assert(drew("Rescan 2.4 GHz"));
    frame(false, tracesTab.x + 10, tracesTab.y + 10);

    // 2. BLE controller appears: three tabs, both traces.
    W.ble_available = true;
    fillRadio(true);
    lockedSensors(true);
    frame(false);
    frame(true);
    checkControls();
    assert(pill("BLE").h >= 56);
    assert(drew("Wi-Fi signal change") && drew("BLE signal change"));
    assert(drew("31 BLE  +2 new") && drew("Tile 01:02 +9 dB"));
    for (int i = 0; i < 30; ++i) frame(false);
    tap("BLE");
    assert(ui_wireless_active_tab() == 2);
    frame(true);
    assert(drew("Apple 3F:1A") && drew("~0.4m") && drew("-45 dBm") && drew("+9 dB") && drew("NEW"));
    assert(drew("Samsung  01:1A"));
    assert(drew("Company 0x1234"));

    // Per-radio lock isolation: if Wi-Fi is locked while BLE is still pending/unlocked, BLE rows show NO badges.
    G.ble_baseline_locked = false;
    frame(true);
    assert(drew("Apple 3F:1A") && !drew("+9 dB") && !drew("0 dB") && !drew("NEW"));
    G.ble_baseline_locked = true;

    tap("Wi-Fi");
    assert(ui_wireless_active_tab() == 1);
    frame(true);
    assert(drew("Neighbor"));
    tap("Traces");
    assert(ui_wireless_active_tab() == 0);
    frame(true);
    assert(drew("BLE signal change"));

    // Same-frame bleAvail drop while tapping the BLE tab coordinates must NOT enter Mode::Ble.
    const UiRect bleTab = pill("BLE");
    assert(bleTab.w > 0);
    fillRadio(false);
    lockedSensors(false);
    frame(false, bleTab.x + bleTab.w / 2, bleTab.y + bleTab.h / 2);
    frame(true);
    assert(!drew("BLE") && drew("Wi-Fi signal change"));

    // 3. BLE controller lost while on the BLE tab: falls back to Traces with no BLE text.
    fillRadio(true);
    lockedSensors(true);
    frame(true);
    tap("BLE");
    assert(ui_wireless_active_tab() == 2);
    fillRadio(false);
    lockedSensors(false);
    frame(false);
    assert(ui_wireless_active_tab() == 0);
    frame(true);
    assert(!drew("BLE") && drew("Wi-Fi signal change"));

    // 4. Reset baseline from a locked state.
    const int resets = resetCalls;
    tap("Reset baseline");
    assert(resetCalls == resets + 1);
    frame(true);
    assert(drew("Lock baseline"));

    // 5. Demo fallback (no C6 link): no fake readings shown.
    fillRadio(false);
    W.using_fallback_demo = true;
    frame(true);
    assert(drew("No Wi-Fi reading") && drew("-- dB") && !drew("BLE"));
}

int main() {
    runOrientation(false);
    runOrientation(true);
    runOrientation(false); // Rotate back: retained history redraws inside the new layout.
    puts("RF & Drain layout, tabs, and BLE hiding passed in landscape and portrait");
}
