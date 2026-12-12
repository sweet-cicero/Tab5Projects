#include "camera_view.h"
#include <cassert>
#include <cstdio>

int main() {
    // Top left and bottom right in sensor blocks, with the lens at each edge.
    const struct {
        tab5_orientation_t angle;
        int leftX, topY, rightX, bottomY;
    } views[] = {
        {TAB5_ORIENT_PORTRAIT,      219,   0, 421, 359},
        {TAB5_ORIENT_LANDSCAPE,       0, 359, 639,   0},
        {TAB5_ORIENT_PORTRAIT_INV,  421, 359, 219,   0},
        {TAB5_ORIENT_LANDSCAPE_INV, 639,   0,   0, 359},
    };
    for (const auto &v : views) {
        const CameraView view(v.angle);
        if (view.portrait) {
            assert(view.portraitX(0) == v.leftX && view.portraitY(0) == v.topY);
            assert(view.portraitX(359) == v.rightX && view.portraitY(639) == v.bottomY);
        } else {
            assert(view.landscapeX(0) == v.leftX && view.landscapeY(0) == v.topY);
            assert(view.landscapeX(639) == v.rightX && view.landscapeY(359) == v.bottomY);
            for (int x = 0; x < 640; ++x)
                assert(view.landscapeX(view.landscapeX(x)) == x);
        }
    }
    puts("Camera orientation checks passed");
}
