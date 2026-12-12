#include "ui_trace.h"
#include <initializer_list>

void ui_trace_icon(TraceIcon icon, int x, int y, uint16_t c, uint16_t bg) {
    auto line = [=](int ax, int ay, int bx, int by) { bm_draw_thick_line(x + ax, y + ay, x + bx, y + by, 1, c); };
    auto box = [=](int ax, int ay, int w, int h) { bm_stroke_round_rect2(x + ax, y + ay, w, h, 3, c); };
    auto ring = [=](int r) {
        bm_draw_circle(x, y, r, c);
        bm_draw_circle(x, y, r - 1, c);
    };
    switch (icon) {
    case TraceIcon::Home:
        line(-13, -1, 0, -12);
        line(0, -12, 13, -1);
        line(-9, -3, -9, 10);
        line(9, -3, 9, 10);
        line(-9, 10, -3, 10);
        line(3, 10, 9, 10);
        line(-3, 10, -3, 2);
        line(-3, 2, 3, 2);
        line(3, 2, 3, 10);
        break;
    case TraceIcon::Pke:
        line(-13, 0, -8, 0);
        line(-8, 0, -4, -11);
        line(-4, -11, 2, 11);
        line(2, 11, 7, -4);
        line(7, -4, 9, 0);
        line(9, 0, 13, 0);
        break;
    case TraceIcon::Mic:
        bm_stroke_round_rect2(x - 4, y - 12, 9, 15, 4, c);
        line(-9, -2, -9, 2);
        line(-9, 2, -5, 6);
        line(-5, 6, 5, 6);
        line(5, 6, 9, 2);
        line(9, 2, 9, -2);
        line(0, 7, 0, 11);
        line(-4, 11, 4, 11);
        break;
    case TraceIcon::Note:
        line(-5, 7, -5, -8);
        line(-5, -8, 10, -12);
        line(-5, -5, 10, -9);
        line(10, -12, 10, 4);
        bm_fill_circle(x - 8, y + 7, 4, c);
        bm_fill_circle(x + 7, y + 4, 4, c);
        break;
    case TraceIcon::Camera:
        box(-13, -8, 27, 19);
        line(-6, -10, 6, -10);
        line(-4, -12, 4, -12);
        bm_draw_circle(x, y + 1, 5, c);
        bm_draw_circle(x, y + 1, 4, c);
        break;
    case TraceIcon::Radio:
        ring(12);
        ring(7);
        bm_fill_circle(x, y, 2, c);
        line(0, 0, 10, -10);
        break;
    case TraceIcon::Port: {
        // The red HY2.0-4P socket has four contacts and two key slots along its lower edge.
        constexpr uint16_t shell = BM_RGB565(255, 85, 88);
        bm_fill_rect(x - 14, y - 8, 28, 16, shell);
        bm_fill_rect(x - 11, y - 5, 22, 10, BM_RGB565(77, 11, 20));
        for (int i : {-9, -3, 3, 9}) bm_fill_rect(x + i - 1, y - 2, 2, 4, UI_WHITE);
        for (int i : {-8, 5}) bm_fill_rect(x + i, y + 5, 3, 3, bg);
        break;
    }
    case TraceIcon::Folder:
        box(-11, -6, 23, 16);
        line(-10, -7, -10, -10);
        line(-10, -10, -3, -10);
        line(-3, -10, 1, -6);
        line(-10, -1, 10, -1);
        break;
    case TraceIcon::Help:
        ring(12);
        bm_draw_string(x, y, "?", c, bg, BM_FONT_18, BM_ALIGN_MID_CENTER);
        break;
    case TraceIcon::Night:
        bm_fill_circle(x, y, 11, c);
        bm_fill_circle(x + 4, y - 4, 10, bg);
        break;
    case TraceIcon::Padlock:
        bm_draw_lock_icon(x, y, tab5_display_is_orientation_locked(), c, bg);
        break;
    case TraceIcon::Timer:
        ring(10);
        line(0, -6, 0, 0);
        line(0, 0, 5, 3);
        break;
    case TraceIcon::Grid:
        for (int i : {-10, 2})
            for (int j : {-10, 2}) box(i, j, 9, 9);
        break;
    case TraceIcon::Card:
        line(-9, -4, -2, -11);
        line(-2, -11, 9, -11);
        line(9, -11, 9, 11);
        line(-9, -4, -9, 11);
        line(-9, 11, 9, 11);
        line(-8, 4, 8, 4);
        for (int i = 0; i <= 6; i += 3) line(i, -7, i, -4);
        break;
    case TraceIcon::Power:
        line(4, -11, -7, 1);
        line(-7, 1, 1, 1);
        line(1, 1, -4, 11);
        line(-4, 11, 7, -1);
        line(7, -1, -1, -1);
        line(-1, -1, 4, -11);
        break;
    case TraceIcon::Temp:
        box(-3, -11, 7, 18);
        bm_fill_circle(x, y + 7, 5, c);
        for (int i = -8; i < 2; i += 4) line(6, i, 8, i);
        break;
    case TraceIcon::Next:
        line(-4, -7, 3, 0);
        line(3, 0, -4, 7);
        break;
    }
}
