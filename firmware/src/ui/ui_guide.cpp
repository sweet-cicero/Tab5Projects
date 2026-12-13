#include "ui_guide.h"

namespace {

using Icon = TraceIcon;
struct Lesson {
    Icon icon;
    const char* screen;
    int reference = 0;
};

constexpr Lesson lessons[] = {
    {Icon::Home, "Home"},         {Icon::Camera, "Trap Cam"},   {Icon::Card, "Home"},
    {Icon::Timer, "Set timer"},   {Icon::Grid, "Options"},      {Icon::Pke, "Capture"},
    {Icon::Timer, "Capture"},     {Icon::Night, "Capture"},     {Icon::Folder, "Review"},
    {Icon::Pke, "Review"},        {Icon::Camera, "Motion replay"}, {Icon::Mic, "Review"},
    {Icon::Grid, "All readings"}, {Icon::Pke, "Alert limits"},  {Icon::Pke, "PKE Meter"},
    {Icon::Mic, "EVP Lab"},       {Icon::Camera, "Trap Cam"},   {Icon::Note, "Music Box"},
    {Icon::Radio, "RF & Drain"},  {Icon::Port, "Optional sensor"}, {Icon::Temp, "Optional U016 camera"},
    {Icon::Port, "Optional U172 doorway sensor"}, {Icon::Temp, "Optional U028 thermometer"}, {Icon::Folder, "Review"}
};

constexpr Lesson reference(int n) {
    return {lessons[n - 1].icon, lessons[n - 1].screen, n};
}

constexpr Lesson huntSteps[] = {
    {Icon::Home, "One minute"},    {Icon::Pke, "Home"},      {Icon::Mic, "Sound"},
    reference(2),                 reference(4),            {Icon::Grid, "Options"},
    reference(6),                 reference(7),            {Icon::Folder, "Review"},
    reference(11),                reference(12),           {Icon::Mic, "Review"},
    {Icon::Pke, "Two tests"},     {Icon::Folder, "Review"}, reference(8),
    {Icon::Home, "Home"}
};

constexpr Lesson loreSteps[] = {
    reference(16), reference(18), reference(11), reference(13),
    {Icon::Radio, "Radio signals"}, {Icon::Power, "Power drain"}, {Icon::Temp, "Chip temperature"}, reference(15),
    {Icon::Port, "Optional magnetic sensor"}, reference(21), reference(23), reference(22)
};

// A fixed drawing area keeps the controls at the same size when the tablet turns.
constexpr int width = 550;
constexpr int height = 370;

struct Example {
    int x, y;

    UiRect box(int left, int top, int w, int h) const {
        return {int16_t(x + left), int16_t(y + top), int16_t(w), int16_t(h)};
    }

    void text(int left, int top, const char* str, uint16_t color = g_pal.text_primary,
              BmFontId size = BM_FONT_24, BmTextAlign align = BM_ALIGN_MID_LEFT) const {
        bm_draw_string(x + left, y + top, str, color, BM_TRANSPARENT_BG, size, align);
    }

    void icon(Icon id, int left, int top, uint16_t color = g_pal.primary) const {
        ui_trace_icon(id, x + left, y + top, color, g_pal.bg_panel);
    }

    void button(int left, int top, int w, const char* title, bool selected = false) const {
        const auto font = bm_text_width(title, BM_FONT_24) <= w - 24 ? BM_FONT_24 : BM_FONT_18;
        ui_draw_pill(box(left, top, w, 66), title, g_pal.primary, selected, font);
    }

    void playSound(int left) const {
        ui_draw_button(box(left, 299, 268, 66), "Play sound", g_pal.primary, g_pal.text_dark, false, BM_FONT_24);
        bm_fill_triangle(x + left + 26, y + 319, x + left + 26, y + 345, x + left + 46, y + 332, g_pal.text_dark);
    }

    void media() const {
        playSound(0);
        button(282, 299, 268, "View photo");
        icon(Icon::Camera, 306, 332);
    }

    void options(bool clips) const {
        const Icon icons[] = {Icon::Camera, Icon::Camera, Icon::Mic};
        const char* labels[] = {"Save motion frames", "Save photos", "Save sound clips"};
        for (int i = 0; i < 3; ++i) {
            const int top = i * 98;
            ui_draw_inset(box(0, top, width, 86));
            icon(icons[i], 34, top + 43);
            text(70, top + 43, labels[i]);
            const bool enabled = i == 0 || (i == 2 && clips);
            button(394, top + 10, 132, enabled ? "ON" : "OFF", enabled);
        }
        button(0, 299, 268, "Cancel");
        button(282, 299, 268, "Apply", true);
    }

    void row(int top, const char* name, const char* value, uint16_t color = g_pal.text_primary) const {
        text(8, top, name, g_pal.text_muted);
        text(width - 8, top, value, color, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        bm_hline(x, y + top + 34, width, g_pal.line);
    }

    void reading(int left, int top, int w, const char* name, const char* value, uint16_t color) const {
        ui_draw_inset(box(left, top, w, 130));
        text(left + w / 2, top + 32, name, g_pal.text_muted, BM_FONT_24, BM_ALIGN_MID_CENTER);
        const auto font = bm_text_width(value, BM_FONT_40) <= w - 18 ? BM_FONT_40 : BM_FONT_24;
        text(left + w / 2, top + 84, value, color, font, BM_ALIGN_MID_CENTER);
    }

    void plot(int left, int top, int w, int h, uint16_t color, int peak, int trend = 0) const {
        const auto r = box(left, top, w, h);
        ui_draw_inset(r);
        for (int i = 1; i < 8; ++i) bm_vline(r.x + w * i / 8, r.y + 1, h - 2, g_pal.bg_track);
        for (int i = 1; i < 4; ++i) bm_hline(r.x + 1, r.y + h * i / 4, w - 2, g_pal.bg_track);
        bm_vline(r.x + w / 2, r.y + 1, h - 2, g_pal.text_muted);
        int lastX = 0, lastY = 0;
        for (int i = 0; i <= 120; ++i) {
            const int dx = r.x + 4 + (w - 8) * i / 120;
            const int noise = (i * 29 + (i / 7) * 3) % 11;
            const int distance = abs(i - 60);
            const int rise = distance < 5 ? (5 - distance) * peak / 5 : 0;
            const int dy = r.y + h - 5 - (h - 10) * (7 + noise + rise + trend * i / 120) / 100;
            if (i) bm_draw_thick_line(lastX, lastY, dx, dy, 1, color);
            lastX = dx;
            lastY = dy;
        }
    }

    void home() const;
    void camera(bool motion) const;
    void tripod(int cx, int top) const;
    void motionReplay() const;
    void thermal() const;
    void spectrum() const;
    void socket() const;
    void drawHunt(int step) const;
    void drawLore(int step) const;
    void draw(int lesson) const;
};

void Example::home() const {
    button(0, 0, 184, "How to use");
    icon(Icon::Folder, 233, 33);
    text(259, 33, "Review");
    icon(Icon::Help, 425, 33);
    text(450, 33, "Help");
    const char* names[] = {"Home", "Score", "Voice", "Music", "Camera", "Radio", "Port A"};
    for (int i = 0; i < 7; ++i) {
        const int cx = 39 + 78 * i;
        const auto color = i ? g_pal.text_primary : g_pal.primary;
        icon(Icon(i), cx, 103, color);
        text(cx, 134, names[i], color, BM_FONT_18, BM_ALIGN_MID_CENTER);
        if (i) bm_vline(x + cx - 39, y + 84, 64, g_pal.line);
    }
    bm_fill_rect(x, y + 151, 78, 4, g_pal.primary);
    const uint16_t colors[] = {g_pal.secondary, g_pal.amber, g_pal.primary, g_pal.text_muted};
    const char* signals[] = {"SOUND", "VIBRATION", "MOTION", "RADIO"};
    for (int i = 0; i < 4; ++i) {
        text(4, 188 + i * 48, signals[i], colors[i], BM_FONT_18);
        plot(114, 168 + i * 48, 216, 39, colors[i], i < 2 ? 76 : 0);
    }
    text(447, 202, "CAPTURE", g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_CENTER);
    icon(Icon::Card, 447, 256, g_pal.secondary);
    text(447, 315, "Card ready", g_pal.secondary, BM_FONT_24, BM_ALIGN_MID_CENTER);
}

void Example::tripod(int cx, int top) const {
    const auto black = BM_RGB565(8, 11, 16), rim = BM_RGB565(108, 122, 136);
    const auto cyan = BM_RGB565(87, 222, 243), red = BM_RGB565(242, 67, 63);
    const auto screen = BM_RGB565(4, 20, 33), panel = BM_RGB565(21, 56, 77);
    // The front foot is below the other feet in the camera view.
    constexpr int sides[] = {-1, 1, 0};
    for (int side : sides) {
        const int foot = cx + side * 59, base = top + (side ? 191 : 205);
        bm_draw_thick_line(cx, top + 137, foot, base, 4, black);
        for (int i = 0; i < 8; ++i) {
            const int a = cx + side * (10 + i * 6);
            const int b = top + 141 + i * (side ? 6 : 8);
            bm_fill_circle(a, b, 6, rim);
            bm_fill_circle(a, b + 1, 5, black);
            bm_hline(a - 3, b - 2, 5, rim);
        }
        bm_fill_circle(foot, base, 7, black);
        bm_fill_circle(foot, base + 1, 6, cyan);
        bm_hline(foot - 3, base - 1, 5, 0xffff);
    }
    bm_fill_rect(cx - 12, top + 111, 24, 6, black);
    bm_fill_circle(cx, top + 126, 11, rim);
    bm_fill_circle(cx, top + 127, 10, black);
    bm_fill_round_rect(cx - 19, top + 120, 9, 13, 3, rim);
    bm_fill_rect(cx - 12, top + 134, 24, 3, red);

    bm_fill_round_rect(cx - 84, top + 8, 168, 104, 5, 0xffff);
    bm_fill_round_rect(cx - 81, top + 11, 162, 98, 3, black);
    bm_fill_rect(cx - 69, top + 21, 138, 78, screen);
    bm_fill_circle(cx + 75, top + 60, 5, rim);
    bm_fill_circle(cx + 75, top + 60, 3, black);
    bm_fill_circle(cx + 74, top + 59, 1, 0xffff);
    for (int i = 0; i < 7; ++i)
        bm_fill_rect(cx - 66 + i * 15, top + 24, 8, 4, i == 6 ? red : g_pal.text_muted);
    const uint16_t colors[] = {g_pal.secondary, g_pal.amber, cyan, BM_RGB565(202, 147, 250)};
    for (int i = 0; i < 4; ++i) {
        const int y = top + 42 + 16 * i;
        bm_draw_rect(cx - 67, y - 10, 99, 14, panel);
        bm_fill_rect(cx + 36, y - 10, 29, 14, i == 3 ? cyan : panel);
        bm_fill_circle(cx + 50, y - 3, 3, i == 3 ? black : cyan);
        bm_hline(cx - 64, y, 43, colors[i]);
        bm_draw_line(cx - 21, y, cx - 17, y - 8, colors[i]);
        bm_hline(cx - 17, y - 8, i == 3 ? 29 : 2, colors[i]);
        const int end = i == 3 ? cx + 12 : cx - 15;
        bm_draw_line(end, y - 8, end + 4, y, colors[i]);
        bm_hline(end + 4, y, cx + 25 - end, colors[i]);
    }
}

void Example::camera(bool motion) const {
    button(0, 0, 268, motion ? "Motion glow" : "Trap Cam", motion);
    button(282, 0, 268, motion ? "Arm trap" : "Live view", !motion);
    const int left = x + 2, top = y + 87;
    const auto wall = g_pal.bg_elevated, edge = g_pal.text_muted;
    bm_fill_rect(left, top, 546, 218, wall);
    bm_fill_rect(left, top + 172, 546, 46, g_pal.bg_inset);
    bm_hline(left, top + 172, 546, edge);
    const int door = left + (motion ? 276 : 354);
    bm_fill_rect(door, top + 19, 120, 155, g_pal.bg_topbar);
    bm_draw_rect(door, top + 19, 120, 155, edge);
    bm_draw_rect(door + 10, top + 29, 100, 145, g_pal.line);
    bm_fill_circle(door + 96, top + 103, 5, g_pal.amber);
    for (int i = 0; i < 2; ++i)
        bm_draw_rect(door + 26, top + 42 + 63 * i, 68, 53, g_pal.line);
    const int lamp = left + (motion ? 192 : 275);
    for (int i = 5; i > 0; --i)
        bm_fill_circle(lamp, top + 84, 12 * i, bm_blend565(g_pal.amber, wall, 74 - i * 12));
    bm_fill_rect(lamp - 2, top + 72, 5, 106, edge);
    bm_fill_rect(lamp - 24, top + 176, 48, 5, edge);
    bm_fill_triangle(lamp - 35, top + 78, lamp + 35, top + 78, lamp, top + 20, g_pal.amber);
    bm_fill_rect(lamp - 10, top + 20, 21, 18, wall);
    for (int i = 0; i < 4; ++i) {
        const int a = left + (i & 1 ? 534 : 12), b = top + (i & 2 ? 206 : 12);
        bm_fill_rect(a - (i & 1 ? 22 : 0), b, 24, 3, g_pal.primary);
        bm_fill_rect(a, b - (i & 2 ? 22 : 0), 3, 24, g_pal.primary);
    }
    if (motion) {
        const auto glow = g_pal.secondary;
        bm_fill_round_rect(left + 262, top + 95, 99, 91, 20, glow);
        bm_fill_rect(left + 286, top + 159, 56, 59, glow);
        for (int i = 0; i < 4; ++i) {
            const int tip = top + 30 + (i * 2 - 3) * (i * 2 - 3) * 3;
            bm_draw_thick_line(left + 273 + i * 25, tip, left + 273 + i * 25, top + 116, 9, glow);
        }
        bm_draw_thick_line(left + 241, top + 119, left + 285, top + 168, 12, glow);
        text(0, 344, "Motion  20%", g_pal.amber);
        ui_draw_gauge_bar(x + 185, y + 339, 192, 10, 0.20f, g_pal.amber);
        text(width, 344, "Photo", g_pal.primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    } else {
        tripod(left + 123, top);
        icon(Icon::Camera, 20, 344);
        text(46, 344, "Live camera");
        text(width, 344, "Manual", g_pal.text_muted, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    }
}

void Example::motionReplay() const {
    button(0, 0, 171, "Trails", true);
    button(183, 0, 184, "Camera");
    button(379, 0, 171, "Grid");
    const int top = y + 82;
    const auto wall = BM_RGB565(99, 90, 84), shadow = BM_RGB565(48, 37, 35);
    const auto wood = BM_RGB565(151, 101, 71), light = BM_RGB565(255, 213, 143);
    bm_fill_rect(x, top, width, 168, wall);
    bm_fill_rect(x, top + 168, width, 32, shadow);
    bm_fill_rect(x, top + 161, width, 7, BM_RGB565(184, 156, 131));
    for (int i = -3; i <= 3; ++i)
        bm_draw_line(x + 275 + i * 67, top + 168, x + 275 + i * 85, top + 199, wood);
    const int door = x + 379;
    bm_fill_rect(door - 9, top + 6, 120, 162, BM_RGB565(201, 180, 155));
    bm_fill_rect(door - 3, top + 12, 108, 156, shadow);
    bm_fill_rect(door, top + 15, 102, 152, wood);
    for (int i = 0; i < 4; ++i) {
        const int a = door + 11 + (i % 2) * 44, b = top + 26 + (i / 2) * 72;
        bm_draw_rect(a + 1, b + 1, 34, 58, BM_RGB565(208, 151, 103));
        bm_draw_rect(a, b, 34, 58, shadow);
    }
    bm_fill_circle(door + 90, top + 92, 6, shadow);
    bm_fill_circle(door + 89, top + 91, 4, light);
    const int lamp = x + 72;
    for (int r = 70; r > 0; r -= 2)
        bm_fill_circle(lamp, top + 77, r, bm_blend565(light, wall, 144 - r * 2));
    bm_fill_rect(lamp - 3, top + 82, 6, 93, shadow);
    bm_fill_round_rect(lamp - 28, top + 173, 56, 6, 3, shadow);
    for (int i = 0; i < 45; ++i)
        bm_hline(lamp - 22 - i / 3, top + 46 + i, 44 + 2 * (i / 3), bm_blend565(0xffff, light, i * 3));

    // The fading curves show the direction of the wave.
    const auto cyan = BM_RGB565(40, 232, 255);
    for (int i = 0; i < 145; ++i) {
        const int rise = (i - 85) * (i - 85) / 285;
        for (int j = 0; j < 3; ++j) {
            const int a = x + 144 + i, b = top + 47 + j * 38 + rise;
            for (int d = 0; d <= 10; ++d) {
                const int alpha = i * (11 - d) / 4;
                const auto color = bm_blend565(cyan, wall, alpha > 255 ? 255 : alpha);
                bm_hline(a, b - d, 1, color);
                bm_hline(a, b + d, 1, color);
            }
        }
    }
    const uint16_t colors[] = {BM_RGB565(38, 144, 165), cyan, BM_RGB565(197, 252, 255), BM_RGB565(218, 154, 116)};
    const int tips[] = {40, 25, 33, 52};
    for (int i = 0; i < 4; ++i) {
        const int pad = (3 - i) * 2;
        const auto color = colors[i];
        bm_fill_round_rect(x + 254 - pad, top + 86 - pad, 91 + pad * 2, 81 + pad * 2, 25 + pad, color);
        bm_fill_rect(x + 273 - pad, top + 145, 53 + pad * 2, 55, color);
        for (int k = 0; k < 4; ++k)
            bm_draw_thick_line(x + 255 + k * 30, top + tips[k], x + 264 + k * 24, top + 102, 9 + pad, color);
        bm_draw_thick_line(x + 224, top + 100, x + 271, top + 148, 11 + pad, color);
    }
    const auto crease = BM_RGB565(189, 122, 88);
    bm_draw_line(x + 267, top + 108, x + 307, top + 114, crease);
    bm_draw_line(x + 272, top + 131, x + 331, top + 119, crease);
    bm_draw_line(x + 265, top + 121, x + 285, top + 147, crease);
    button(0, 299, 171, "Before");
    button(183, 299, 184, "At trigger", true);
    button(379, 299, 171, "After");
}

void Example::thermal() const {
    const int cols = 32, rows = 24, cell = 11;
    const int left = x + (width - cols * cell) / 2, top = y + 3;
    auto spot = [](float u, float v) { return expf(-u * u - v * v); };
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            const float u = (i - cols / 2) * 24.0f / rows;
            const float v = j * 24.0f / rows;
            float heat = spot(u / 4, (v - 14) / 5) + 0.65f * spot(u / 2.4f, (v - 22) / 6);
            heat += 0.6f * spot((u + 0.6f * v - 2) / 1.3f, (v - 12) / 3);
            for (int k = 0; k < 4; ++k)
                heat += 0.8f * spot((u + 3.3f - k * 2.1f) / 0.9f, (v - 7 - (k == 3)) / (3.6f + k % 2));
            const auto color = heat < 0.06f ? bm_blend565(g_pal.primary, g_pal.bg_track, 44) :
                               bm_blend565(g_pal.amber, g_pal.bg_track, uint8_t(ui_clampf(heat * 325, 0, 255)));
            bm_fill_rect(left + i * cell, top + j * cell, cell - 1, cell - 1, color);
        }
    }
    text(0, 325, "Lowest temperature");
    text(width, 325, "20.9 C", g_pal.primary, BM_FONT_40, BM_ALIGN_MID_RIGHT);
}

void Example::spectrum() const {
    ui_draw_inset(box(0, 0, width, 174));
    for (int i = 0; i < 134; ++i) {
        const int band = (i < 67 ? 129 : 50) + bm_sin_q14(i * 6) * 7 / 16384;
        const int gain = i % 67 < 5 || i % 67 > 59 ? 68 : 235;
        for (int j = -6; j <= 6; ++j) {
            const auto color = bm_blend565(abs(j) < 2 ? g_pal.secondary : g_pal.primary,
                                           g_pal.bg_inset, gain * (7 - abs(j)) / 7);
            bm_fill_rect(x + 7 + i * 4, y + band + 4 * j, 4, 4, color);
        }
    }
    button(0, 208, width, "Record 5 s", true);
    button(0, 299, 171, "Play 1x");
    button(183, 299, 184, "Play 0.5x");
    button(379, 299, 171, "Reverse");
}

void Example::socket() const {
    const auto red = BM_RGB565(246, 57, 68);
    ui_draw_inset(box(0, 0, width, 158));
    bm_draw_circle(x + 115, y + 79, 40, g_pal.text_muted);
    bm_draw_circle(x + 115, y + 79, 36, g_pal.line);
    bm_fill_circle(x + 115, y + 79, 22, g_pal.bg_track);
    bm_fill_rect(x + 220, y + 26, 226, 106, red);
    bm_fill_rect(x + 232, y + 38, 202, 82, BM_RGB565(77, 11, 20));
    for (int i = 0; i < 4; ++i) bm_fill_rect(x + 252 + i * 48, y + 62, 16, 34, g_pal.text_primary);
    for (int i = 0; i < 2; ++i) bm_fill_rect(x + 260 + i * 122, y + 106, 24, 26, g_pal.bg_inset);
    icon(Icon::Port, 20, 216);
    text(54, 216, "Sensor connected", g_pal.secondary);
    button(312, 181, 164, "Bench sim");
    text(542, 214, "OFF", g_pal.text_muted, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    button(0, 294, width, "Port A", true);
}

void Example::drawLore(int step) const {
    if (step == 5) {
        reading(0, 0, width, "Wi-Fi signal change", "1 dB", g_pal.primary);
        plot(0, 152, width, 124, g_pal.primary, 52);
        text(8, 331, "Wi-Fi networks   5");
        text(542, 331, "BLE devices   3", g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        return;
    }
    if (step == 6 || step == 7) {
        const bool power = step == 6;
        const auto color = power ? g_pal.amber : g_pal.secondary;
        reading(0, 0, width, power ? "Power drain" : "Chip temperature", power ? "3137 mW" : "31.8 C", color);
        plot(0, 152, width, 124, color, power ? 57 : 0, power ? 0 : 59);
        text(8, 331, power ? "Before a scan" : "At startup");
        text(542, 331, power ? "After the scan" : "Later", g_pal.text_primary, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        return;
    }
    button(0, 0, 184, "EMF meter", true);
    button(196, 0, 354, "Zero magnetic field");
    text(6, 139, "Magnetic field change");
    text(546, 139, "10.4 mG", g_pal.secondary, BM_FONT_40, BM_ALIGN_MID_RIGHT);
    for (int i = 0; i < 5; ++i) {
        const int left = i * 112;
        const char level[] = {char('1' + i), 0};
        bm_fill_round_rect(x + left, y + 211, 102, 132, 3, i < 2 ? g_pal.secondary : g_pal.bg_track);
        text(left + 51, 277, level, i < 2 ? g_pal.text_dark : g_pal.text_muted, BM_FONT_24, BM_ALIGN_MID_CENTER);
    }
}

void Example::drawHunt(int step) const {
    const auto blue = g_pal.primary, green = g_pal.secondary, gold = g_pal.amber;
    const auto muted = g_pal.text_muted;
    switch (step) {
    case 1: {
        const Icon icons[] = {Icon::Camera, Icon::Timer, Icon::Folder};
        const char* actions[] = {"Watch the room", "Mark a time", "Review the clues"};
        const uint16_t colors[] = {green, gold, blue};
        bm_fill_rect(x + 37, y + 57, 4, 256, g_pal.line);
        for (int i = 0; i < 3; ++i) {
            const int top = 57 + i * 128;
            bm_fill_circle(x + 39, y + top, 35, g_pal.bg_panel);
            bm_draw_circle(x + 39, y + top, 34, colors[i]);
            icon(icons[i], 39, top, colors[i]);
            text(99, top, actions[i]);
        }
        plot(338, 17, 212, 80, green, 74);
        text(534, 185, "19:31:30", gold, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        button(338, 280, 212, "2 findings", true);
        break;
    }
    case 2: {
        const uint16_t colors[] = {green, gold, blue, muted};
        const char* labels[] = {"Sound", "Vibration", "Motion", "Radio"};
        const char* signals[] = {"Noise", "Shakes", "Picture changes", "Wireless signals"};
        for (int i = 0; i < 4; ++i) {
            const int top = i * 96;
            text(0, top + 21, labels[i], colors[i]);
            text(0, top + 55, signals[i]);
            plot(230, top, 320, 76, colors[i], i < 2 ? 76 : 0);
        }
        break;
    }
    case 3:
        reading(0, 0, 268, "Quiet room", "36 dB", green);
        reading(282, 0, 268, "Knock", "69 dB", gold);
        plot(0, 158, width, 138, green, 76);
        bm_fill_circle(x + 275, y + 182, 7, gold);
        icon(Icon::Timer, 25, 338);
        text(60, 338, "Finding");
        text(543, 338, "19:31:30", gold, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        break;
    case 6:
        options(true);
        break;
    case 9:
        button(0, 0, 268, "Findings", true);
        button(282, 0, 268, "All readings");
        for (int i = 0; i < 2; ++i) {
            const int top = 94 + 95 * i;
            ui_draw_inset(box(0, top, width, 80));
            if (!i) bm_fill_rect(x, y + top, 5, 80, blue);
            icon(i ? Icon::Mic : Icon::Camera, 36, top + 40, i ? green : blue);
            text(72, top + 40, i ? "19:31:30" : "19:31:10", i ? muted : blue);
            text(215, top + 40, i ? "Sound + Vibration" : "Motion");
            if (!i) text(526, top + 40, "24%", blue, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        }
        button(0, 299, width, "Motion replay", true);
        break;
    case 12:
        icon(Icon::Mic, 24, 35, green);
        text(62, 35, "19:31:30", blue, BM_FONT_40);
        text(540, 35, "69 dB", green, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        row(111, "Sound level", "69 dB", green);
        text(8, 220, "Sound clip");
        for (int i = 0; i < 112; ++i) {
            const int envelope = 70 - 5 * abs(i - 44);
            const int amplitude = 2 + i % 4 + (envelope > 0 ? envelope * (4 + i * 7 % 8) / 14 : 0);
            bm_fill_rect(x + 210 + 3 * i, y + 220 - amplitude, 2, amplitude * 2, green);
        }
        media();
        break;
    case 13:
        text(233, 27, "Tap", blue, BM_FONT_24, BM_ALIGN_MID_CENTER);
        text(449, 27, "Clap", blue, BM_FONT_24, BM_ALIGN_MID_CENTER);
        for (int i = 0; i < 2; ++i) {
            const int top = 75 + i * 153;
            const auto color = i ? gold : green;
            text(0, top + 63, i ? "Vibration" : "Sound", color);
            plot(134, top, 199, 126, color, 76);
            plot(350, top, 199, 126, color, i ? 0 : 76);
        }
        break;
    case 14:
        text(275, 36, "No findings", blue, BM_FONT_40, BM_ALIGN_MID_CENTER);
        button(0, 101, width, "All readings", true);
        reading(0, 221, 268, "Sound", "36 dB", green);
        reading(282, 221, 268, "Motion", "0%", blue);
        break;
    case 16: {
        const char* actions[] = {"Set timer", "Options", "ARM ALL SENSORS", "Review"};
        bm_fill_rect(x + 31, y + 36, 4, 294, g_pal.line);
        for (int i = 0; i < 4; ++i) {
            const int top = i * 99;
            bm_fill_circle(x + 33, y + top + 33, 25, blue);
            const char number[] = {char('1' + i), 0};
            text(33, top + 33, number, g_pal.text_dark, BM_FONT_24, BM_ALIGN_MID_CENTER);
            button(95, top, 455, actions[i], i == 2);
        }
        break;
    }
    }
}

void Example::draw(int lesson) const {
    const auto fg = g_pal.text_primary, muted = g_pal.text_muted;
    const auto blue = g_pal.primary, green = g_pal.secondary, gold = g_pal.amber;
    switch (lesson) {
    case 1:
        home();
        break;
    case 2:
        camera(false);
        break;
    case 3:
        icon(Icon::Card, 28, 38, green);
        text(60, 38, "Card ready", green);
        button(322, 5, 228, "Review");
        bm_hline(x, y + 102, width, g_pal.line);
        icon(Icon::Card, 28, 164, gold);
        text(60, 164, "Check card", gold);
        button(322, 131, 228, "Refresh", true);
        ui_draw_inset(box(0, 254, width, 102));
        icon(Icon::Timer, 32, 305);
        text(64, 305, "1 min test");
        text(480, 305, "Memory only", gold, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        icon(Icon::Next, 518, 305);
        break;
    case 4:
        button(0, 0, 268, "Until I stop");
        button(282, 0, 268, "Set timer", true);
        for (int i = 0; i < 2; ++i) {
            const int left = 286 * i;
            text(left + 132, 124, i ? "Minutes" : "Hours", muted, BM_FONT_24, BM_ALIGN_MID_CENTER);
            button(left, 163, 68, "-");
            text(left + 132, 196, i ? "01" : "00", blue, BM_FONT_40, BM_ALIGN_MID_CENTER);
            button(left + 196, 163, 68, "+");
        }
        button(0, 299, 268, "Cancel");
        button(282, 299, 268, "Use timer", true);
        break;
    case 5:
        options(false);
        break;
    case 6:
        row(30, "CAPTURE", "Card ready", green);
        button(0, 91, width, "ARM ALL SENSORS", true);
        bm_fill_circle(x + 130, y + 124, 8, g_pal.text_dark);
        text(275, 204, "TIME LEFT", muted, BM_FONT_18, BM_ALIGN_MID_CENTER);
        text(275, 254, "00:00:24", blue, BM_FONT_40, BM_ALIGN_MID_CENTER);
        ui_draw_gauge_bar(x, y + 292, width, 6, 0.6f, blue);
        text(8, 340, "Findings");
        text(542, 340, "2", green, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        break;
    case 7: {
        button(0, 0, width, "ARM ALL SENSORS", true);
        const char* times[] = {"10 s", "30 s", "60 s"};
        const char* actions[] = {"Wave", "Tap the table", "Review"};
        const Icon icons[] = {Icon::Camera, Icon::Pke, Icon::Folder};
        text(78, 109, "Elapsed", muted, BM_FONT_18);
        bm_fill_rect(x + 36, y + 163, 4, 164, g_pal.line);
        for (int i = 0; i < 3; ++i) {
            const int top = 163 + 82 * i;
            bm_fill_circle(x + 38, y + top, 10, blue);
            text(78, top, times[i], blue, BM_FONT_40);
            icon(icons[i], 260, top);
            text(296, top, actions[i]);
        }
        break;
    }
    case 8:
        button(0, 0, 268, "Until I stop", true);
        button(282, 0, 268, "Set timer");
        icon(Icon::Night, 144, 142);
        text(180, 142, "TIME RUNNING", muted);
        text(275, 211, "01:08:16", blue, BM_FONT_40, BM_ALIGN_MID_CENTER);
        ui_draw_button(box(0, 290, width, 76), "STOP AND SAVE", gold, g_pal.text_dark, false, BM_FONT_24);
        break;
    case 9:
        button(0, 0, 268, "Last capture");
        button(282, 0, 268, "Review");
        icon(Icon::Folder, 28, 140);
        text(64, 140, "19:31:00", blue, BM_FONT_40);
        icon(Icon::Next, 526, 140);
        reading(0, 207, 268, "Length", "00:01:00", fg);
        reading(282, 207, 268, "Findings", "2", green);
        button(319, 106, 174, "Sessions", true);
        break;
    case 10:
    case 24:
        text(8, 35, lesson == 10 ? "19:31:10" : "19:25:10", blue, BM_FONT_40);
        if (lesson == 10) {
            button(222, 0, 176, "Timeline");
            button(412, 0, 138, "Star");
        } else {
            button(358, 0, 192, "Port A", true);
        }
        plot(0, 95, width, 102, blue, 65);
        bm_fill_triangle(x + 263, y + 99, x + 287, y + 99, x + 275, y + 87, gold);
        bm_fill_triangle(x + 263, y + 99, x + 287, y + 99, x + 275, y + 111, gold);
        row(241, "Motion", "24%", blue);
        if (lesson == 10) {
            media();
        } else {
            icon(Icon::Port, 22, 328);
            text(56, 328, "ToF");
            text(542, 328, "550 mm", gold, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        }
        break;
    case 11:
        motionReplay();
        break;
    case 12:
        button(0, 0, 207, "2+ sensors", true);
        text(536, 33, "19:31:30", blue, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        for (int i = 0; i < 2; ++i) {
            const int top = 98 + 100 * i;
            text(0, top + 15, i ? "Vibration" : "Sound", i ? gold : green);
            text(0, top + 54, i ? "99 mg" : "69 dB");
            plot(160, top, 390, 74, i ? gold : green, 77);
        }
        button(0, 299, 268, "All");
        playSound(282);
        break;
    case 13:
        button(0, 0, 268, "All readings", true);
        button(282, 0, 268, "Findings");
        reading(0, 116, 268, "Motion", "0%", blue);
        reading(282, 116, 268, "Brightness", "55%", fg);
        button(0, 299, 268, "-1 s");
        button(282, 299, 268, "+1 s");
        break;
    case 14:
        for (int i = 0; i < 2; ++i) {
            const int top = 24 + 124 * i;
            icon(i ? Icon::Timer : Icon::Mic, 18, top + 33);
            text(50, top + 33, i ? "Wait time" : "Sound");
            button(226, top, 66, "-");
            text(388, top + 33, i ? "8 s" : "15 dB", blue, BM_FONT_40, BM_ALIGN_MID_CENTER);
            button(484, top, 66, "+");
            bm_hline(x, y + top + 94, width, g_pal.line);
        }
        button(0, 299, 171, "Cancel");
        button(183, 299, 184, "Defaults");
        button(379, 299, 171, "Apply", true);
        break;
    case 15:
        text(6, 28, "36 / 100", blue, BM_FONT_40);
        text(542, 28, "Peak  73", fg, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        for (int i = 0; i < 5; ++i)
            bm_fill_rect(x + 112 * i, y + 83, 102, 24, i < 2 ? green : g_pal.bg_track);
        plot(0, 132, width, 125, blue, 65);
        button(0, 299, 268, "Hold");
        button(282, 299, 268, "Zero");
        break;
    case 16:
        spectrum();
        break;
    case 17:
        camera(true);
        break;
    case 18:
        button(0, 0, 171, "Light");
        button(183, 0, 184, "Medium", true);
        button(379, 0, 171, "Heavy");
        text(275, 99, "45 mg", blue, BM_FONT_24, BM_ALIGN_MID_CENTER);
        plot(0, 139, width, 88, gold, 77);
        for (int i = 4; i < width - 12; i += 18) bm_hline(x + i, y + 187, 10, muted);
        text(0, 260, "Peak  102 mg", gold);
        text(width, 260, "3 s timer", muted, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        button(0, 299, width, "Arm music box", true);
        break;
    case 19:
        row(34, "Wi-Fi signal change", "1 dB", blue);
        row(119, "Power drain", "3137 mW", gold);
        row(204, "Chip temperature (Celsius)", "31.8 C", green);
        button(0, 299, 268, "Rescan 2.4 GHz");
        button(282, 299, 268, "Lock baseline", true);
        break;
    case 20:
        socket();
        break;
    case 21:
        thermal();
        break;
    case 22:
        button(0, 0, 268, "Tripwire", true);
        button(282, 0, 268, "Arm tripwire");
        text(8, 143, "Base  1250 mm", blue);
        text(542, 143, "550 mm", gold, BM_FONT_40, BM_ALIGN_MID_RIGHT);
        bm_fill_rect(x + 16, y + 225, 518, 5, g_pal.line);
        bm_fill_rect(x + 16, y + 225, 142, 5, gold);
        bm_fill_circle(x + 158, y + 227, 12, gold);
        bm_fill_rect(x + 338, y + 194, 4, 66, blue);
        text(275, 323, "Crossing detected", gold, BM_FONT_24, BM_ALIGN_MID_CENTER);
        break;
    case 23:
        button(0, 0, 268, "Thermal sensor", true);
        text(542, 35, "U028 NCIR", blue, BM_FONT_24, BM_ALIGN_MID_RIGHT);
        reading(0, 112, width, "Object temperature", "26.7 C", blue);
        row(310, "Ambient", "22.4 C");
        break;
    }
}
} // namespace

TraceIcon ui_guide_icon(int lesson) {
    return lessons[lesson - 1].icon;
}

void ui_guide_example(const UiRect& panel, int lesson, GuideSection section) {
    ui_draw_panel(panel, g_pal.secondary);
    const int x = panel.x + (panel.w - width) / 2;
    const auto* entries = section == GuideSection::FirstHunt ? huntSteps :
                          section == GuideSection::GhostLore ? loreSteps : lessons;
    const auto& info = entries[lesson - 1];
    ui_trace_icon(info.icon, x + 16, panel.y + 38, g_pal.secondary, g_pal.bg_panel);
    bm_draw_string(x + 48, panel.y + 38, "Example", g_pal.secondary, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_LEFT);
    bm_draw_string(x + width, panel.y + 38, info.screen, g_pal.text_muted, g_pal.bg_panel, BM_FONT_24, BM_ALIGN_MID_RIGHT);
    bm_hline(x, panel.y + 70, width, g_pal.line);
    const Example example{x, panel.y + 70 + (panel.h - 70 - height) / 2};
    if (info.reference)
        example.draw(info.reference);
    else if (section == GuideSection::FirstHunt)
        example.drawHunt(lesson);
    else if (section == GuideSection::GhostLore)
        example.drawLore(lesson);
    else
        example.draw(lesson);
}
