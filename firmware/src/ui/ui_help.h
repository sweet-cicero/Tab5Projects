#pragma once

#include "ui_common.h"

// Home uses page 1 for the timer and page 2 for Options.
void ui_help_open(Tab5ScreenId screen, bool review, bool armed, int page = 0);
void ui_help_open_guide();
bool ui_help_is_guide();

// Return true when the user closes Help.
bool ui_help_frame(const tab5_touch_state_t* touch, bool full);
