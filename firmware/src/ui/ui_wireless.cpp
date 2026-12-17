/** @file ui_wireless.cpp
 * RF & Drain: first-class Wi-Fi AND Bluetooth LE radio tools plus INA226 power drain and
 * BMI270 chip temperature. The RF panel has three chunky tabs:
 *   Traces : two live rolling wiper graphs (Wi-Fi signal change + BLE signal change)
 *   Wi-Fi  : ranked nearby networks (SSID, channel + security, bar, dBm, +/- dB or NEW)
 *   BLE    : ranked nearby BLE devices (name/brand + short MAC, ~distance, bar, dBm, +/- dB or NEW)
 * When the C6 has no BLE controller the BLE tab and BLE trace are hidden (no "BLE --").
 * Pure ui_gfx drawing with incremental dirty rects at a 10 Hz data cadence.
 */

#include "ui_common.h"
#include "ui_temperature.h"
#include <atomic>

namespace {

enum class Mode : uint8_t { Traces = 0, Wifi = 1, Ble = 2 };

std::atomic<int> g_wireless_active_tab{0};

struct Layout {
    UiRect radio, power, chip;
    UiRect content;          /* RF area under the tabs */
    int16_t tab_y, tab_h;    /* Chunky mode tabs */
    UiRect lock, antenna, scan;
};

Layout layout(bool portrait) {
    if (portrait) {
        return {{16, 94, 688, 646}, {16, 754, 688, 208}, {16, 976, 688, 208},
                {36, 172, 648, 404}, 106, 56,
                {36, 588, 318, 62}, {366, 588, 318, 62}, {36, 662, 648, 62}};
    }
    return {{16, 94, 688, 610}, {720, 94, 544, 298}, {720, 406, 544, 298},
            {36, 172, 648, 366}, 106, 56,
            {36, 548, 318, 62}, {366, 548, 318, 62}, {36, 622, 648, 62}};
}

constexpr int kListRows = 6;
constexpr int kListHeaderH = 28;
constexpr int kMaxCols = 400; /* >= (648 - 4) / 2 columns */

/* Rolling wiper graph whose history survives tab switches and rotation. */
struct Wiper {
    bool    drawnValid;
    bool    drawn;
    int16_t head;
    int16_t hist[kMaxCols]; /* Fraction 0..1000 per 2-px column, -1 = empty */
    uint32_t msgSig;
};

struct State {
    Mode mode;
    bool bleTabs;          /* BLE tab currently shown */
    Wiper wifi, ble, power, chip;
    uint32_t wifiHdr, bleHdr, powerHdr, chipHdr;
    uint32_t rowSig[kListRows];
    uint32_t listMsgSig;
    bool contentDrawn;
    int powerBase, chipBase;
    bool baseSet;
    bool locked, lockEnabled, external, scanning, scanBle;
    bool ctrlDrawn;
    bool rescanPending;
    uint32_t rescanWifiGen, rescanBleGen, rescanAt;
    uint32_t lastSample;
};

State st;

uint32_t fnv(uint32_t h, const void* data, size_t n) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}
uint32_t fnvs(uint32_t h, const char* s) { return fnv(h, s, strlen(s) + 1); }
uint32_t fnvi(uint32_t h, int v) { return fnv(h, &v, sizeof(v)); }

/* Copy printable ASCII only (the baked fonts cover 0x20..0x7E). */
void ascii(char* out, size_t cap, const char* in) {
    size_t n = 0;
    for (const char* p = in ? in : ""; *p && n + 1 < cap; ++p) {
        const unsigned char c = (unsigned char)*p;
        out[n++] = (c >= 0x20 && c <= 0x7E) ? (char)c : '?';
    }
    out[n] = 0;
}

/* Shorten text with ".." until it fits maxw pixels. */
void fit(char* s, BmFontId font, int maxw) {
    if (bm_text_width(s, font) <= maxw) return;
    size_t len = strlen(s);
    char tmp[72];
    while (len > 0) {
        --len;
        if (len >= sizeof(tmp) - 3) len = sizeof(tmp) - 3;
        memcpy(tmp, s, len);
        tmp[len] = '.';
        tmp[len + 1] = '.';
        tmp[len + 2] = 0;
        if (bm_text_width(tmp, font) <= maxw) {
            memcpy(s, tmp, len + 3);
            return;
        }
    }
    s[0] = 0;
}

void text(int x, int y, const char* s, uint16_t fg, uint16_t bg, BmFontId font, BmTextAlign align) {
    bm_draw_string(x, y, s, fg, bg, font, align);
}

/* ------------------------------------------------------------------ wiper */

int cols(const UiRect& box) {
    int c = (box.w - 4) / 2;
    return c < 2 ? 2 : (c > kMaxCols ? kMaxCols : c);
}

int colY(const UiRect& box, int frac) {
    return box.y + box.h - 8 - frac * (box.h - 16) / 1000;
}

void wiperClear(Wiper& w) {
    w.head = -1;
    for (int i = 0; i < kMaxCols; ++i) w.hist[i] = -1;
    w.drawn = false;
}

void grid(const UiRect& box, int offset, int width) {
    const int x = box.x + offset, y = box.y + 1;
    const int height = box.h - 2;
    if (width <= 0) return;
    const uint16_t line = bm_blend565(g_pal.primary, g_pal.bg_inset, 28);
    bm_fill_rect(x, y, width, height, g_pal.bg_inset);
    for (int row = 1; row < 6; ++row) bm_hline(x, y + row * height / 6, width, line);
    for (int col = 1; col < 10; ++col) {
        const int cx = box.x + col * box.w / 10;
        if (cx >= x && cx < x + width) bm_vline(cx, y, height, line);
    }
}

/* Full repaint: grid + retained history, or a centered message when not valid. */
void wiperRedraw(const UiRect& box, Wiper& w, bool valid, uint16_t color, const char* msg) {
    ui_draw_inset(box, 2);
    if (valid) {
        grid(box, 1, box.w - 2);
        const int n = cols(box);
        if (w.head >= n) w.head = n - 1;
        for (int c = 1; c < n; ++c) {
            const int a = w.hist[c - 1], b = w.hist[c];
            if (a < 0 || b < 0) continue;
            if (w.head >= 0 && c - 1 >= w.head && c - 1 <= w.head + 5) continue; /* wiper gap */
            bm_draw_thick_line(box.x + 2 + (c - 1) * 2, colY(box, a), box.x + 2 + c * 2, colY(box, b), 1, color);
        }
        if (w.head >= 0) {
            const int cx = box.x + 2 + w.head * 2 + 4;
            if (cx < box.x + box.w - 2) bm_vline(cx, box.y + 1, box.h - 2, color);
        }
    } else {
        char m[64];
        ascii(m, sizeof(m), msg);
        fit(m, BM_FONT_18, box.w - 24);
        text(box.x + box.w / 2, box.y + box.h / 2, m, g_pal.text_muted, g_pal.bg_inset, BM_FONT_18, BM_ALIGN_MID_CENTER);
    }
    ui_mark_rect_dirty(box);
    w.drawn = true;
    w.drawnValid = valid;
}

/* Record one sample; draw it only when the graph is on screen. */
void wiperPush(const UiRect& box, Wiper& w, float fraction, uint16_t color, bool visible) {
    const int n = cols(box);
    int head = w.head + 1;
    if (head >= n || head < 0) head = 0;
    const int prev = w.head;
    w.head = (int16_t)head;
    const int frac = (int)(ui_clampf(fraction, 0, 1) * 1000.0f);
    w.hist[head] = (int16_t)frac;
    if (!visible) return;
    const int x = 2 + head * 2;
    int width = box.w - 1 - x;
    if (width > 12) width = 12;
    grid(box, x, width);
    if (width > 4) bm_vline(box.x + x + 4, box.y + 1, box.h - 2, color);
    const int y = colY(box, frac);
    if (head > 0 && prev == head - 1 && w.hist[prev] >= 0) {
        bm_draw_thick_line(box.x + x - 2, colY(box, w.hist[prev]), box.x + x, y, 1, color);
    } else {
        bm_fill_circle(box.x + x, y, 1, color);
    }
    const int dx = box.x + (x > 3 ? x - 3 : 0);
    int dw = (box.x + x + width) - dx;
    if (dx + dw > box.x + box.w) dw = box.x + box.w - dx;
    if (dw > 0) tab5_fb_mark_dirty((int16_t)dx, box.y, (int16_t)dw, box.h);
}

/* ------------------------------------------------------------------ panels */

UiRect plotBox(const UiRect& panel) {
    return {(int16_t)(panel.x + 20), (int16_t)(panel.y + 122), (int16_t)(panel.w - 40), (int16_t)(panel.h - 142)};
}

void header(const UiRect& panel, const char* title, const char* detail,
            const char* value, const char* delta, uint16_t color) {
    const int x = panel.x + 20, right = panel.x + panel.w - 20;
    /* Include 2 px horizontal padding so right-aligned FreeSansBold AA halos are always cleared */
    bm_fill_rect(x - 2, panel.y + 12, (right - x) + 4, 104, g_pal.bg_panel);
    text(x, panel.y + 32, title, g_pal.text_primary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);
    text(right, panel.y + 32, detail, g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    text(x, panel.y + 82, value, color, g_pal.bg_panel, BM_FONT_40, BM_ALIGN_MID_LEFT);
    text(right, panel.y + 84, delta, g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    tab5_fb_mark_dirty(x - 2, panel.y + 12, (right - x) + 4, 104);
}

/* Radio sub-panel header (title + counts, big dB value + detail). */
constexpr int kSubHeaderH = 84;

void subHeader(const UiRect& s, const char* title, const char* counts, const char* value,
               uint16_t valueColor, const char* detail) {
    bm_fill_rect(s.x, s.y, s.w, kSubHeaderH - 4, g_pal.bg_panel);
    char c[48], d[72];
    ascii(c, sizeof(c), counts);
    ascii(d, sizeof(d), detail);
    const int titleW = bm_text_width(title, BM_FONT_24);
    fit(c, BM_FONT_18, s.w - titleW - 24);
    const int valueW = bm_text_width(value, BM_FONT_40);
    fit(d, BM_FONT_18, s.w - valueW - 28);
    text(s.x + 4, s.y + 16, title, g_pal.text_primary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);
    text(s.x + s.w - 4, s.y + 16, c, g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    text(s.x + 4, s.y + 56, value, valueColor, g_pal.bg_panel, BM_FONT_40, BM_ALIGN_MID_LEFT);
    text(s.x + s.w - 4, s.y + 58, d, g_pal.text_muted, g_pal.bg_panel, BM_FONT_18, BM_ALIGN_MID_RIGHT);
    tab5_fb_mark_dirty(s.x, s.y, s.w, kSubHeaderH - 4);
}

UiRect subPlot(const UiRect& s) {
    return {s.x, (int16_t)(s.y + kSubHeaderH), s.w, (int16_t)(s.h - kSubHeaderH)};
}

void traceRects(const Layout& l, bool ble, UiRect& wifi, UiRect& bleRect) {
    const UiRect& c = l.content;
    if (!ble) {
        wifi = c;
        bleRect = {0, 0, 0, 0};
        return;
    }
    const int16_t h = (int16_t)((c.h - 10) / 2);
    wifi = {c.x, c.y, c.w, h};
    bleRect = {c.x, (int16_t)(c.y + h + 10), c.w, (int16_t)(c.h - h - 10)};
}

/* ------------------------------------------------------------------ tabs & controls */

int tabCount() { return st.bleTabs ? 3 : 2; }

UiRect tabRect(const Layout& l, int i) {
    const int n = tabCount();
    const int gap = 10;
    const int w = (l.content.w - gap * (n - 1)) / n;
    return {(int16_t)(l.content.x + i * (w + gap)), l.tab_y, (int16_t)w, l.tab_h};
}

void drawTabs(const Layout& l) {
    static const char* const names[3] = {"Traces", "Wi-Fi", "BLE"};
    bm_fill_rect(l.content.x, l.tab_y, l.content.w, l.tab_h, g_pal.bg_panel);
    for (int i = 0; i < tabCount(); ++i) {
        const UiRect r = tabRect(l, i);
        const uint16_t accent = i == 2 ? g_pal.secondary : g_pal.primary;
        ui_draw_pill(r, names[i], accent, (int)st.mode == i, BM_FONT_24, 6);
    }
    tab5_fb_mark_dirty(l.content.x, l.tab_y, l.content.w, l.tab_h);
}

void controls(const Layout& l, bool locked, bool enabled, bool external, bool scanning, bool ble, bool redraw) {
    if (redraw || !st.ctrlDrawn || locked != st.locked || enabled != st.lockEnabled) {
        if (locked) {
            ui_draw_pill(l.lock, "Reset baseline", g_pal.primary, false, BM_FONT_18, 6);
        } else {
            ui_draw_button(l.lock, "Lock baseline", enabled ? g_pal.primary : g_pal.bg_track,
                           enabled ? g_pal.text_dark : g_pal.text_muted, BM_FONT_18, 6);
        }
        ui_mark_rect_dirty(l.lock);
    }
    if (redraw || !st.ctrlDrawn || external != st.external) {
        ui_draw_pill(l.antenna, external ? "External MMCX" : "Internal 3D", g_pal.primary, external, BM_FONT_18, 6);
        ui_mark_rect_dirty(l.antenna);
    }
    if (redraw || !st.ctrlDrawn || scanning != st.scanning || ble != st.scanBle) {
        const char* busy = ble ? "Scanning Wi-Fi + BLE..." : "Scanning Wi-Fi...";
        ui_draw_pill(l.scan, scanning ? busy : "Rescan 2.4 GHz", g_pal.secondary, scanning, BM_FONT_18, 6);
        ui_mark_rect_dirty(l.scan);
    }
    st.scanBle = ble;
    st.locked = locked;
    st.lockEnabled = enabled;
    st.external = external;
    st.scanning = scanning;
    st.ctrlDrawn = true;
}

/* ------------------------------------------------------------------ lists */

struct Row {
    char name[40];
    char sub[40];
    char mid[16];
    char mid2[16];
    int rssi;
    int badge;         /* 0 none, 1 NEW, 2 delta */
    int delta;
};

void distanceText(char* out, size_t n, float m) {
    if (!(m > 0.0f)) snprintf(out, n, "--");
    else if (m < 10.0f) snprintf(out, n, "~%.1fm", (double)m);
    else snprintf(out, n, "~%dm", (int)lroundf(m));
}

uint32_t rowSig(const Row& r, int index, bool used) {
    uint32_t h = fnvi(2166136261u, used ? 1 : 0);
    h = fnvi(h, index & 1);
    if (!used) return h;
    h = fnvs(h, r.name);
    h = fnvs(h, r.sub);
    h = fnvs(h, r.mid);
    h = fnvs(h, r.mid2);
    h = fnvi(h, r.rssi);
    h = fnvi(h, r.badge);
    h = fnvi(h, r.delta);
    return h;
}

void drawRow(const UiRect& c, int rowH, int index, const Row* r, uint16_t accent, bool bigMid) {
    const int16_t y = (int16_t)(c.y + kListHeaderH + index * rowH);
    const uint16_t bg = (index & 1) ? bm_blend565(g_pal.line, g_pal.bg_panel, 48) : g_pal.bg_panel;
    bm_fill_rect(c.x, y, c.w, rowH, bg);
    if (r) {
        const int x0 = c.x;
        const int mid = y + rowH / 2;
        char name[40];
        snprintf(name, sizeof(name), "%s", r->name);
        fit(name, BM_FONT_24, 256);
        if (r->sub[0]) {
            char sub[40];
            snprintf(sub, sizeof(sub), "%s", r->sub);
            fit(sub, BM_FONT_14, 256);
            text(x0 + 12, mid - 10, name, g_pal.text_primary, bg, BM_FONT_24, BM_ALIGN_MID_LEFT);
            text(x0 + 12, mid + 15, sub, g_pal.text_muted, bg, BM_FONT_14, BM_ALIGN_MID_LEFT);
        } else {
            text(x0 + 12, mid, name, g_pal.text_primary, bg, BM_FONT_24, BM_ALIGN_MID_LEFT);
        }
        if (bigMid) {
            text(x0 + 320, mid, r->mid, g_pal.text_primary, bg, BM_FONT_24, BM_ALIGN_MID_CENTER);
        } else {
            text(x0 + 320, mid - 9, r->mid, g_pal.text_primary, bg, BM_FONT_18, BM_ALIGN_MID_CENTER);
            text(x0 + 320, mid + 13, r->mid2, g_pal.text_muted, bg, BM_FONT_14, BM_ALIGN_MID_CENTER);
        }
        const float frac = ui_clampf((float)(r->rssi + 100) / 70.0f, 0.0f, 1.0f);
        const uint16_t barColor = r->rssi < -82 ? g_pal.text_muted : accent;
        ui_draw_gauge_bar(x0 + 376, mid - 7, 90, 14, frac, barColor, g_pal.bg_track);
        char dbm[16];
        snprintf(dbm, sizeof(dbm), "%d dBm", r->rssi);
        text(x0 + 556, mid, dbm, g_pal.text_primary, bg, BM_FONT_18, BM_ALIGN_MID_RIGHT);
        if (r->badge) {
            const UiRect b = {(int16_t)(x0 + 566), (int16_t)(mid - 17), 74, 34};
            char label[12];
            uint16_t fill, fg;
            if (r->badge == 1) {
                snprintf(label, sizeof(label), "NEW");
                fill = g_pal.amber;
                fg = g_pal.text_dark;
            } else {
                const int ad = r->delta < 0 ? -r->delta : r->delta;
                if (r->delta == 0) snprintf(label, sizeof(label), "0 dB");
                else snprintf(label, sizeof(label), "%+d dB", r->delta);
                if (ad >= 6) {
                    fill = g_pal.amber;
                    fg = g_pal.text_dark;
                } else if (ad >= 3) {
                    fill = bm_blend565(accent, bg, 90);
                    fg = g_pal.text_primary;
                } else {
                    fill = g_pal.bg_track;
                    fg = g_pal.text_muted;
                }
            }
            bm_fill_round_rect(b.x, b.y, b.w, b.h, 6, fill);
            const BmFontId bf = bm_text_width(label, BM_FONT_18) <= b.w - 6 ? BM_FONT_18 : BM_FONT_14;
            text(b.x + b.w / 2, b.y + b.h / 2, label, fg, fill, bf, BM_ALIGN_MID_CENTER);
        }
    }
    tab5_fb_mark_dirty(c.x, y, c.w, rowH);
}

void listHeader(const UiRect& c, bool ble) {
    bm_fill_rect(c.x, c.y, c.w, kListHeaderH, g_pal.bg_panel);
    const uint16_t m = g_pal.text_muted, bg = g_pal.bg_panel;
    const int y = c.y + kListHeaderH / 2;
    text(c.x + 12, y, ble ? "Device (closest first)" : "Network (strongest first)", m, bg, BM_FONT_14, BM_ALIGN_MID_LEFT);
    text(c.x + 320, y, ble ? "Distance" : "Ch / Lock", m, bg, BM_FONT_14, BM_ALIGN_MID_CENTER);
    text(c.x + 421, y, "Signal", m, bg, BM_FONT_14, BM_ALIGN_MID_CENTER);
    text(c.x + 556, y, "dBm", m, bg, BM_FONT_14, BM_ALIGN_MID_RIGHT);
    text(c.x + 603, y, "Change", m, bg, BM_FONT_14, BM_ALIGN_MID_CENTER);
    bm_hline(c.x, c.y + kListHeaderH - 1, c.w, g_pal.line);
    tab5_fb_mark_dirty(c.x, c.y, c.w, kListHeaderH);
}

void drawList(const Layout& l, const tab5_wireless_state_t* w, bool wifiOk,
              bool wifiLocked, bool bleLocked, bool force) {
    const UiRect& c = l.content;
    const bool ble = st.mode == Mode::Ble;
    const int rowH = (c.h - kListHeaderH) / kListRows;
    if (force) {
        bm_fill_rect(c.x, c.y, c.w, c.h, g_pal.bg_panel);
        listHeader(c, ble);
        for (int i = 0; i < kListRows; ++i) st.rowSig[i] = 0;
        st.listMsgSig = 0;
        tab5_fb_mark_dirty(c.x, c.y, c.w, c.h);
    }
    Row rows[kListRows];
    int n = 0;
    const char* empty = nullptr;
    if (!ble) {
        if (!wifiOk) empty = "Waiting for a live Wi-Fi scan...";
        for (int i = 0; wifiOk && i < w->wifi_count && n < kListRows; ++i) {
            const tab5_wifi_ap_t& ap = w->wifi_list[i];
            Row& r = rows[n++];
            memset(&r, 0, sizeof(r));
            ascii(r.name, sizeof(r.name), ap.ssid[0] ? ap.ssid : "<Hidden Network>");
            snprintf(r.mid, sizeof(r.mid), "Ch %u", (unsigned)ap.channel);
            ascii(r.mid2, sizeof(r.mid2), ap.auth_name[0] ? ap.auth_name : (ap.encrypted ? "WPA2" : "OPEN"));
            r.rssi = ap.rssi;
            if (wifiLocked && w->baseline_annotated) {
                r.badge = ap.is_new ? 1 : 2;
                r.delta = ap.delta_db;
            }
        }
        if (wifiOk && n == 0) empty = "No Wi-Fi networks heard";
    } else {
        const bool scanned = w->ble_available && w->ble_generation > 0;
        if (!scanned) empty = "Scanning for BLE devices...";
        for (int i = 0; scanned && i < w->ble_count && n < kListRows; ++i) {
            const tab5_ble_dev_t& d = w->ble_list[i];
            Row& r = rows[n++];
            memset(&r, 0, sizeof(r));
            ascii(r.name, sizeof(r.name), d.name);
            const size_t ml = strlen(d.mac);
            const char* tail = ml >= 5 ? d.mac + ml - 5 : d.mac;
            if (d.has_name && d.vendor[0]) snprintf(r.sub, sizeof(r.sub), "%s  %s", d.vendor, tail);
            else if (d.has_name) snprintf(r.sub, sizeof(r.sub), "%s", ml >= 8 ? d.mac + ml - 8 : d.mac);
            else if (d.vendor[0]) snprintf(r.sub, sizeof(r.sub), "%s", ml >= 8 ? d.mac + ml - 8 : d.mac);
            else if (d.company_id != 0xFFFFu) snprintf(r.sub, sizeof(r.sub), "Company 0x%04X", (unsigned)d.company_id);
            else snprintf(r.sub, sizeof(r.sub), "No name advertised");
            distanceText(r.mid, sizeof(r.mid), d.est_distance_m);
            r.rssi = d.rssi;
            if (bleLocked && w->baseline_annotated) {
                r.badge = d.is_new ? 1 : 2;
                r.delta = d.delta_db;
            }
        }
        if (scanned && n == 0) empty = "No BLE devices heard";
    }
    const uint16_t accent = ble ? g_pal.secondary : g_pal.primary;
    const uint32_t msgSig = empty ? fnvs(2166136261u, empty) : 1u;
    if (msgSig != st.listMsgSig) {
        st.listMsgSig = msgSig;
        for (int i = 0; i < kListRows; ++i) st.rowSig[i] = 0;
        const int16_t top = (int16_t)(c.y + kListHeaderH);
        bm_fill_rect(c.x, top, c.w, c.h - kListHeaderH, g_pal.bg_panel);
        if (empty) text(c.x + c.w / 2, top + (c.h - kListHeaderH) / 2, empty, g_pal.text_muted, g_pal.bg_panel,
                        BM_FONT_24, BM_ALIGN_MID_CENTER);
        tab5_fb_mark_dirty(c.x, top, c.w, c.h - kListHeaderH);
    }
    if (empty) return;
    for (int i = 0; i < kListRows; ++i) {
        const bool used = i < n;
        const uint32_t sig = rowSig(rows[i < n ? i : 0], i, used) | 1u;
        if (sig == st.rowSig[i]) continue;
        st.rowSig[i] = sig;
        drawRow(c, rowH, i, used ? &rows[i] : nullptr, accent, ble);
    }
}

} // namespace

void ui_rf_init(void) {
    memset(&st, 0, sizeof(st));
    st.mode = Mode::Traces;
    g_wireless_active_tab.store((int)st.mode, std::memory_order_relaxed);
    wiperClear(st.wifi);
    wiperClear(st.ble);
    wiperClear(st.power);
    wiperClear(st.chip);
}

int ui_wireless_active_tab(void) {
    return g_wireless_active_tab.load(std::memory_order_relaxed);
}

void ui_rf_update(const tab5_touch_state_t* touch, float dt_sec, bool full_redraw) {
    (void)dt_sec;
    const Layout l = layout(ui_is_portrait());
    const bool toggleBase = ui_rect_tapped(l.lock, touch, 4);
    const bool antenna = ui_rect_tapped(l.antenna, touch, 4);
    const bool rescan = ui_rect_tapped(l.scan, touch, 4);
    int tabTap = -1;
    for (int i = 0; i < tabCount(); ++i) {
        if (ui_rect_tapped(tabRect(l, i), touch, 4)) tabTap = i;
    }
    const uint32_t now = tab5_hal_millis();
    if (!full_redraw && !toggleBase && !antenna && !rescan && tabTap < 0 && now - st.lastSample < 100u) return;
    st.lastSample = now;

    static tab5_wireless_state_t wireless_snap;
    tab5_wireless_copy_state(&wireless_snap);
    const tab5_wireless_state_t* w = &wireless_snap;
    const auto* power = tab5_power_get_state();
    const auto* imu = tab5_imu_get_state();
    const auto* gs = tab5_ghost_get_sensors();
    const bool wifi = !w->using_fallback_demo && w->wifi_count > 0 && w->wifi_list[0].rssi < 0;
    const bool bleAvail = w->ble_available;
    const bool bleData = bleAvail && w->ble_generation > 0;
    const bool powered = power && power->ina226_available && isfinite(power->power_mw) && isfinite(power->battery_voltage_v);
    const bool temp = imu && imu->available && isfinite(imu->temp_c);
    const int mw = powered ? (int)lroundf(fabsf(power->power_mw)) : 0;
    const int volts = powered ? (int)lroundf(power->battery_voltage_v * 100) : 0;
    const int chip = temp ? (int)lroundf(imu->temp_c * 10) : 0;
    bool external = w->external_antenna;
    bool locked = gs && gs->rf_baseline_locked;
    const bool canLock = wifi || bleData;

    /* ---- input */
    bool contentReset = full_redraw || !st.contentDrawn;
    if (bleAvail != st.bleTabs) {
        st.bleTabs = bleAvail;
        if (!bleAvail && st.mode == Mode::Ble) {
            st.mode = Mode::Traces;
            g_wireless_active_tab.store((int)st.mode, std::memory_order_relaxed);
        }
        contentReset = true;
    }
    bool tabsDirty = full_redraw || contentReset;
    if (tabTap >= 0 && tabTap < tabCount() && tabTap != (int)st.mode) {
        st.mode = (Mode)tabTap;
        g_wireless_active_tab.store((int)st.mode, std::memory_order_relaxed);
        contentReset = tabsDirty = true;
        tab5_audio_play_sfx(TAB5_SFX_CLICK);
    }
    bool clearRf = false;
    if (antenna) {
        external = !external;
        tab5_wireless_set_external_antenna(external);
        tab5_ghost_reset_baselines();
        locked = false;
        clearRf = true;
        tab5_audio_play_tone(external ? 784 : 587, 60);
    }
    if (antenna || (rescan && !st.rescanPending)) {
        tab5_wireless_trigger_full_scan();
        st.rescanPending = true;
        st.rescanWifiGen = w->wifi_generation;
        st.rescanBleGen = w->ble_generation;
        st.rescanAt = now;
        if (!antenna) tab5_audio_play_tone(988, 70);
    }
    if (toggleBase) {
        if (locked) {
            tab5_ghost_reset_baselines();
            locked = false;
            clearRf = true;
            tab5_audio_play_tone(587, 65);
        } else if (canLock) {
            tab5_ghost_lock_baselines();
            gs = tab5_ghost_get_sensors();
            locked = gs && gs->rf_baseline_locked;
            clearRf = true;
            tab5_audio_play_tone(880, 75);
            tab5_wireless_copy_state(&wireless_snap); /* Fresh delta/NEW annotations */
        }
    }
    if (st.rescanPending) {
        const bool wifiDone = w->wifi_generation != st.rescanWifiGen;
        const bool bleDone = !bleAvail || w->ble_generation != st.rescanBleGen;
        if ((wifiDone && bleDone) || now - st.rescanAt > 7000u) st.rescanPending = false;
    }
    if (clearRf) {
        wiperClear(st.wifi);
        wiperClear(st.ble);
    }
    const bool wifiLocked = locked && gs && gs->wifi_baseline_locked;
    const bool bleLocked = locked && gs && gs->ble_baseline_locked;

    /* ---- static chrome */
    if (full_redraw) {
        ui_draw_panel(l.radio, g_pal.primary);
        ui_draw_panel(l.power, g_pal.amber);
        ui_draw_panel(l.chip, g_pal.secondary);
        ui_mark_rect_dirty(l.radio);
        ui_mark_rect_dirty(l.power);
        ui_mark_rect_dirty(l.chip);
        st.wifiHdr = st.bleHdr = st.powerHdr = st.chipHdr = 0;
        st.power.drawn = st.chip.drawn = false;
    }
    if (tabsDirty) drawTabs(l);
    controls(l, locked, canLock, external, st.rescanPending, bleAvail, full_redraw);
    if (contentReset) {
        bm_fill_rect(l.content.x, l.content.y, l.content.w, l.content.h, g_pal.bg_panel);
        if (st.mode == Mode::Traces && bleAvail) {
            const int16_t divY = (int16_t)(l.content.y + (l.content.h - 10) / 2 + 5);
            bm_hline(l.content.x, divY, l.content.w, g_pal.line);
        }
        ui_mark_rect_dirty(l.content);
        st.wifiHdr = st.bleHdr = 0;
        st.wifi.drawn = st.ble.drawn = false;
        st.contentDrawn = true;
    }

    /* ---- RF content */
    const bool traces = st.mode == Mode::Traces;
    UiRect wifiRect, bleRect;
    traceRects(l, bleAvail, wifiRect, bleRect);
    const bool wifiValid = wifi && wifiLocked;
    const bool bleValid = bleData && bleLocked;
    char counts[48], value[24], detail[80];
    if (traces) {
        /* Wi-Fi signal change */
        const int wdb = wifiValid ? (int)lroundf(gs->wifi_disturbance_db * 10.0f) : -1;
        const unsigned wseen = w->wifi_seen > w->wifi_count ? w->wifi_seen : w->wifi_count;
        if (!wifi) snprintf(counts, sizeof(counts), "No Wi-Fi reading");
        else if (wifiLocked && gs->wifi_new_count) snprintf(counts, sizeof(counts), "%u APs  +%u new", wseen, (unsigned)gs->wifi_new_count);
        else snprintf(counts, sizeof(counts), "%u APs", wseen);
        if (wifiValid) snprintf(value, sizeof(value), "%d.%d dB", wdb / 10, wdb % 10);
        else snprintf(value, sizeof(value), "-- dB");
        char ssid[34];
        ascii(ssid, sizeof(ssid), wifi ? w->wifi_list[0].ssid : "");
        if (!wifi) snprintf(detail, sizeof(detail), "Waiting for a live scan");
        else if (wifiValid && gs->wifi_top_mover[0] && (gs->wifi_top_delta_db >= 3 || gs->wifi_top_delta_db <= -3)) {
            char mover[34];
            ascii(mover, sizeof(mover), gs->wifi_top_mover);
            snprintf(detail, sizeof(detail), "%s %+d dB", mover, (int)gs->wifi_top_delta_db);
        } else if (!locked) {
            snprintf(detail, sizeof(detail), "%d dBm %s  (tap Lock)", (int)w->wifi_list[0].rssi, ssid);
        } else {
            snprintf(detail, sizeof(detail), "Strongest %d dBm %s", (int)w->wifi_list[0].rssi, ssid);
        }
        const uint16_t wcol = wdb >= 60 ? g_pal.amber : g_pal.primary;
        uint32_t h = fnvs(fnvs(fnvs(2166136261u, counts), value), detail);
        h = fnvi(fnvi(h, wifiRect.h), wcol);
        if (h != st.wifiHdr) {
            st.wifiHdr = h;
            subHeader(wifiRect, "Wi-Fi signal change", counts, value, wcol, detail);
        }
        const char* wmsg = !wifi ? "Waiting for a live Wi-Fi scan" : "Tap Lock baseline to start";
        const UiRect wp = subPlot(wifiRect);
        const uint32_t wms = fnvs(2166136261u, wmsg);
        if (!st.wifi.drawn || st.wifi.drawnValid != wifiValid || (!wifiValid && wms != st.wifi.msgSig)) {
            st.wifi.msgSig = wms;
            wiperRedraw(wp, st.wifi, wifiValid, g_pal.primary, wmsg);
        }
        if (wifiValid) wiperPush(wp, st.wifi, gs->wifi_disturbance_db / 20.0f, wcol, true);

        /* BLE signal change (hidden entirely without a BLE controller) */
        if (bleAvail) {
            const int bdb = bleValid ? (int)lroundf(gs->ble_disturbance_db * 10.0f) : -1;
            const unsigned bseen = w->ble_seen > w->ble_count ? w->ble_seen : w->ble_count;
            if (!bleData) snprintf(counts, sizeof(counts), "Scanning...");
            else if (bleLocked && gs->ble_new_count) snprintf(counts, sizeof(counts), "%u BLE  +%u new", bseen, (unsigned)gs->ble_new_count);
            else snprintf(counts, sizeof(counts), "%u BLE", bseen);
            if (bleValid) snprintf(value, sizeof(value), "%d.%d dB", bdb / 10, bdb % 10);
            else snprintf(value, sizeof(value), "-- dB");
            if (!bleData) {
                snprintf(detail, sizeof(detail), "Listening for BLE beacons");
            } else if (bleValid && gs->ble_top_mover[0] && (gs->ble_top_delta_db >= 3 || gs->ble_top_delta_db <= -3)) {
                char mover[34];
                ascii(mover, sizeof(mover), gs->ble_top_mover);
                snprintf(detail, sizeof(detail), "%s %+d dB", mover, (int)gs->ble_top_delta_db);
            } else if (w->ble_count > 0) {
                char nm[34], dist[16];
                ascii(nm, sizeof(nm), w->ble_list[0].name);
                distanceText(dist, sizeof(dist), w->ble_list[0].est_distance_m);
                snprintf(detail, sizeof(detail), "Closest %s %s%s", dist, nm, locked ? "" : "  (tap Lock)");
            } else {
                snprintf(detail, sizeof(detail), "No BLE devices heard");
            }
            const uint16_t bcol = bdb >= 60 ? g_pal.amber : g_pal.secondary;
            h = fnvs(fnvs(fnvs(2166136261u, counts), value), detail);
            h = fnvi(fnvi(h, bleRect.h), bcol);
            if (h != st.bleHdr) {
                st.bleHdr = h;
                subHeader(bleRect, "BLE signal change", counts, value, bcol, detail);
            }
            const char* bmsg = !bleData ? "Scanning for BLE devices..." :
                               (locked ? "Locks on the next BLE scan" : "Tap Lock baseline to start");
            const UiRect bp = subPlot(bleRect);
            const uint32_t ms = fnvs(2166136261u, bmsg);
            if (!st.ble.drawn || st.ble.drawnValid != bleValid || (!bleValid && ms != st.ble.msgSig)) {
                st.ble.msgSig = ms;
                wiperRedraw(bp, st.ble, bleValid, g_pal.secondary, bmsg);
            }
            if (bleValid) wiperPush(bp, st.ble, gs->ble_disturbance_db / 20.0f, bcol, true);
        }
    } else {
        /* Keep both traces rolling in the background so Traces resumes with history */
        if (wifiValid) wiperPush(subPlot(wifiRect), st.wifi, gs->wifi_disturbance_db / 20.0f, g_pal.primary, false);
        if (bleAvail && bleValid) wiperPush(subPlot(bleRect), st.ble, gs->ble_disturbance_db / 20.0f, g_pal.secondary, false);
        drawList(l, w, wifi, wifiLocked, bleLocked, contentReset);
    }

    /* ---- Power drain (INA226) */
    if (!st.baseSet || toggleBase) {
        st.powerBase = mw;
        st.chipBase = chip;
        st.baseSet = powered || temp;
    }
    {
        char pv[24], pd[24], pc[24];
        snprintf(pd, sizeof(pd), "%.2f V", volts / 100.0);
        snprintf(pv, sizeof(pv), "%d mW", mw);
        snprintf(pc, sizeof(pc), "%+d mW", mw - st.powerBase);
        const uint32_t h = fnvs(fnvs(fnvs(fnvi(2166136261u, powered), pv), pd), pc);
        if (h != st.powerHdr) {
            st.powerHdr = h;
            header(l.power, "Power drain", powered ? pd : "No reading", powered ? pv : "-- mW", powered ? pc : "", g_pal.amber);
        }
        const UiRect pb = plotBox(l.power);
        if (!st.power.drawn || st.power.drawnValid != powered) wiperRedraw(pb, st.power, powered, g_pal.amber, "Waiting for data");
        if (powered) wiperPush(pb, st.power, mw / 10000.0f, g_pal.amber, true);
    }
    /* ---- Chip temperature (BMI270) */
    {
        const UiTemperature units;
        char tv[24], tc[24];
        snprintf(tv, sizeof(tv), "%.1f %c", units.value(chip / 10.0), units.unit());
        snprintf(tc, sizeof(tc), "%+.1f %c", units.change((chip - st.chipBase) / 10.0), units.unit());
        const uint32_t h = fnvs(fnvs(fnvi(2166136261u, temp), tv), tc);
        if (h != st.chipHdr) {
            st.chipHdr = h;
            header(l.chip, "Chip temperature", temp ? "BMI270" : "No reading", temp ? tv : "--", temp ? tc : "", g_pal.secondary);
        }
        const UiRect cb = plotBox(l.chip);
        if (!st.chip.drawn || st.chip.drawnValid != temp) wiperRedraw(cb, st.chip, temp, g_pal.secondary, "Waiting for data");
        if (temp) wiperPush(cb, st.chip, chip / 700.0f, g_pal.secondary, true);
    }
}
