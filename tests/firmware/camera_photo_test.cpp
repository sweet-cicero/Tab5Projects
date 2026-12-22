#include "capture.cpp"
#include <fstream>

using namespace capture;

static unsigned tick, trigger, pauses;
static uint8_t angle;
static uint8_t raw[1280 * 720];
static CameraColors colors;

static void sample() {
    assert(needsPhoto() && needsMotionFrame());
    const CameraCrop view{!(angle & 1), angle < 2};
    const CameraSource source{raw, view, colors};
    uint8_t levels[24 * 14];
    memset(levels, 95, sizeof(levels));
    // Sustained movement: 2 consecutive frames satisfy Tier 1 dwell; strongest change at trigger + 2.
    if (tick == trigger || tick == trigger + 1) memset(levels, 165, 40);
    if (tick == trigger + 2) memset(levels, 165, 112);
    static uint16_t pixels[MotionWidth * MotionHeight];
    pixels[0] = tick;
    for (unsigned i = 0; i < 256; ++i) {
        colors.red[i] = ((i + tick) & 31) << 11;
        colors.green[i] = (i & 63) << 5;
        colors.blue[i] = i & 31;
    }
    memset(raw, tick, sizeof(raw));
    const int x = view.portrait ? view.portraitX(0) : view.landscapeX(0);
    const int y = view.portrait ? view.portraitY(0) : view.landscapeY(0);
    raw[2 * (1280 * y + x)] = 31;
    camera(nullptr, levels, angle, pixels, &source);
    // The camera can reuse the DMA buffer before the card worker saves the photo.
    memset(raw, 0, sizeof(raw));
    colors = {};
}

void vTaskDelay(int ms) {
    if (ms == 1) { ++pauses; return; }
    const int64_t until = nowUs + ms * 1000;
    while (state.phase == Phase::Running && startUs + tick * 1000000LL / GridRate <= until) {
        nowUs = startUs + tick * 1000000LL / GridRate;
        sample();
        ++tick;
    }
    nowUs = until;
}

static void run() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

int main() {
    init();
    run();
    for (unsigned fps : {15u, 30u}) {
        assert(setOptions({true, true, true, fps == 30}));
        for (angle = 0; angle < 4; ++angle) {
            pauses = 0;
            tick = 0;
            const unsigned at = 3 + angle;
            trigger = at * fps;
            assert(start(at + 4, true, false, true));
            run();
            assert(GridRate == fps && pauses >= 2);
            Finding row;
            assert(finding(0, row) && row.at == at && row.photo && row.trail);
            char path[48];
            mediaPath(status().id, at, false, path);
            std::ifstream bmp(path, std::ios::binary);
            bmp.seekg(54 + (Height - 1) * Width * 3);
            const int best = trigger + 2;
            assert(bmp.get() == 255);
            assert(bmp.get() == (best & 63) * 255 / 63);
            assert(bmp.get() == ((2 * best) & 31) * 255 / 31);
            // In portrait mode, the first two pixels use the same sensor block.
            bmp.seekg(3, std::ios::cur);
            assert(bmp.get() == (best & 31) * 255 / 31);
            filePath(status().id, at, "RGB", path);
            std::ifstream clip(path, std::ios::binary);
            clip.seekg(sizeof(ClipHeader));
            for (unsigned i = 0; i < 4 * fps; ++i) {
                static ClipStep step;
                assert(clip.read(reinterpret_cast<char *>(&step), sizeof(step)));
                assert((step.flags & 1) && step.pixels[0] == trigger - 2 * fps + i);
            }
        }
    }
    puts("Full photos and motion at 15 and 30 fps passed in all four orientations.");
}
