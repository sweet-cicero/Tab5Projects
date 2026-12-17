#pragma once

#include "tab5_capture.h"

// Keep sensor values and alert thresholds in Celsius. Convert only for display.
struct UiTemperature {
    bool fahrenheit = capture::options().fahrenheit;
    char unit() const { return fahrenheit ? 'F' : 'C'; }
    double value(double celsius) const { return fahrenheit ? celsius * 1.8 + 32 : celsius; }
    double change(double celsius) const { return fahrenheit ? celsius * 1.8 : celsius; }
};
