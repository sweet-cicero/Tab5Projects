#pragma once

#include "tab5_hal.h"

struct UiRect;

void ui_plots_frame(const UiRect &area, bool full, bool armed);
bool ui_plots_touch(const UiRect &area, const tab5_touch_state_t *touch, bool armed);
