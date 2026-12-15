#pragma once

#include "tab5_hal.h"

// Set latest to open the newest session after the card scan.
void ui_review_open(bool latest);
void ui_review_close();
bool ui_review_busy();
bool ui_review_delete_busy();
void ui_review_notify_external_change(uint32_t id);
bool ui_review_frame(const tab5_touch_state_t* touch, bool full);
const char* ui_review_help(int page);
