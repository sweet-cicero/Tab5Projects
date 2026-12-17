#include "camera_rate.h"
#include <cassert>
#include <cstdio>

static void checkExposure(const CameraExposure& e) {
    assert(e.frame == CameraExposure::Fast || e.frame == CameraExposure::Slow);
    assert(e.lines >= CameraExposure::MinLines && e.lines <= e.frame - CameraExposure::Margin);
    assert(e.gain <= CameraExposure::MaxGain);
}

int main() {
    CameraExposure e;
    assert(37500 / e.frame == 30);
    for (int i = 0; i < 40; ++i) {
        e.adjust(0);
        checkExposure(e);
    }
    assert(37500 / e.frame == 15 && e.gain == 191 && e.lines == 2494);
    for (int i = 0; i < 40; ++i) {
        e.adjust(255);
        checkExposure(e);
    }
    assert(37500 / e.frame == 30 && e.gain == 0 && e.lines == 48);

    e = {1250, 1244, 96};
    e.adjust(74);
    assert(e.frame == 1250);
    e.adjust(73);
    assert(e.frame == 2500 && e.lines == 2494 && e.gain == 64);
    for (int i = 0; i < 20; ++i) {
        e.adjust(118);
        assert(e.frame == 2500 && e.gain == 64);
    }
    e.adjust(255);
    e.adjust(118);
    assert(e.frame == 1250 && e.lines == 1244 && e.gain == 80);
    e.adjust(73);
    assert(e.frame == 1250 && e.gain == 85);
    e = {2500, 2494, 191};
    for (int i = 0; i < 40; ++i) {
        e.adjust(0, true);
        checkExposure(e);
        assert(e.frame == CameraExposure::Fast && e.gain == 191);
    }
    e.adjust(0);
    assert(e.frame == CameraExposure::Slow);
    puts("Camera frame rate checks passed");
}
