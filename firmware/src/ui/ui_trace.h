#pragma once

#include "ui_common.h"

enum class TracePanel { Main, Timer, Options, Accessories, Limits, Review };
TracePanel ui_trace_panel();
void ui_trace_home();
void ui_trace_review(bool latest);
void ui_trace_frame(const tab5_touch_state_t* touch, bool full);

enum class TraceIcon {
    Home,
    Pke,
    Mic,
    Note,
    Camera,
    Radio,
    Port,
    Folder,
    Help,
    Night,
    Padlock,
    Timer,
    Grid,
    Card,
    Power,
    Temp,
    Next
};

void ui_trace_icon(TraceIcon icon, int x, int y, uint16_t color, uint16_t bg);
