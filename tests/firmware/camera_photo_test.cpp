#include "capture.cpp"
#include <fstream>

using namespace capture;

static unsigned tick, trigger;
static uint8_t angle;
static uint8_t raw[1280 * 720];
static CameraColors colors;

static void sample() {
    assert(needsPhoto() && needsMotionFrame());
    const CameraCrop view{!(angle & 1), angle < 2};
    const CameraSource source{raw, view, colors};
    uint8_t levels[24 * 14];
    memset(levels, 95, sizeof(levels));
    // The strongest change follows the trigger by two samples.
    if (tick == trigger) memset(levels, 165, 40);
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
    if (ms == 1) return;
    const int64_t until = nowUs + ms * 1000;
    while (state.phase == Phase::Running && startUs + tick * 1000000LL / 15 <= until) {
        nowUs = startUs + tick * 1000000LL / 15;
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
    for (angle = 0; angle < 4; ++angle) {
        tick = 0;
        const unsigned at = 3 + angle;
        trigger = at * GridRate;
        assert(start(at + 4, true, false, true));
        run();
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
        for (unsigned i = 0; i < 60; ++i) {
            static ClipStep step;
            assert(clip.read(reinterpret_cast<char *>(&step), sizeof(step)));
            assert((step.flags & 1) && step.pixels[0] == trigger - 30 + i);
        }
    }
    puts("Full photos and 15 fps motion samples passed in all four orientations.");
}
