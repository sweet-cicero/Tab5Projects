#pragma once

#include "camera_source.h"
#include "tab5_hal.h"

struct CameraView : CameraCrop {
    // The sensor is 180 degrees from the display reference on this Tab5.
    explicit CameraView(tab5_orientation_t angle)
        : CameraCrop{angle == TAB5_ORIENT_PORTRAIT || angle == TAB5_ORIENT_PORTRAIT_INV,
                     angle == TAB5_ORIENT_PORTRAIT || angle == TAB5_ORIENT_LANDSCAPE} {}
};
