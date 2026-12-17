#include "capture.cpp"
#include <filesystem>
#include <fstream>

using namespace capture;
namespace fs = std::filesystem;

void vTaskDelay(int ms) {
    if (ms == 1) return;
    if (GridRate == 30) ms = 10;
    nowUs += ms * 1000;
    if (state.phase != Phase::Running) return;
    const uint32_t tick = elapsedMs() * GridRate / 1000;
    static uint16_t pixels[MotionWidth * MotionHeight];
    uint8_t levels[24 * 14];
    memset(levels, 95, sizeof(levels));
    if (tick >= 3 * GridRate && tick < 15 * GridRate) memset(levels, tick % 2 ? 185 : 40, 70);
    if (GridRate == 30) {
        static int16_t stereo[320];
        microphone(stereo, 160);
        if ((elapsedMs() - 10) * GridRate / 1000 == tick) return;
    } else if (tick == 110) return;
    pixels[0] = tick;
    camera(nullptr, levels, 0, pixels);
}

static void run() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

static uint16_t pixels[MotionWidth * MotionHeight];

static ReplayState fetch(int step) {
    const uint16_t before = pixels[0];
    for (int i = 0; i < 3; ++i) {
        auto result = fetchMotionFrame(0, step, pixels);
        if (result != ReplayState::Ready) assert(pixels[0] == before);
        if (result != ReplayState::Loading) return result;
        assert(queued);
        run();
    }
    abort();
}

int main() {
    init();
    run();
    assert(start(20, false, false, true));
    run();
    Replay clip;
    assert(replay(0, clip) == ReplayState::Ready && clip.streamed && clip.motionFrames);
    assert(clip.steps == 240 && clip.first == 0 && clip.last == 239 && clip.trigger == 30);
    Frame grid;
    assert(fetchMotionFrame(0, 0, pixels) == ReplayState::Loading && queued);
    assert(!frame(0, 0, grid));
    run();
    for (int step = 0; step < clip.steps; ++step) {
        if (step == 95) {
            assert(fetch(step) == ReplayState::Missing && !frame(0, step, grid));
            continue;
        }
        assert(fetch(step) == ReplayState::Ready && pixels[0] == step + 15);
        if (step >= 15) assert(frame(0, step, grid));
        if (step >= 20 && step <= 90) assert(frame(0, step - 5, grid));
        if (queued) run();
    }
    assert(fetch(-1) == ReplayState::Missing && fetch(240) == ReplayState::Missing);
    assert(fetch(180) == ReplayState::Ready && pixels[0] == 195);
    assert(fetch(0) == ReplayState::Ready && pixels[0] == 15);
    if (queued) run();

    const uint32_t id = status().id;
    char path[48], continuation[48];
    filePath(id, 3, "RGB", path);
    filePath(id, 3, "RG1", continuation);
    // Close the read cursor. An interrupted last sample must not hide earlier images.
    refresh();
    run();
    const auto size = fs::file_size(path);
    fs::resize_file(path, size - 1);
    {
        std::fstream out(path, std::ios::binary | std::ios::in | std::ios::out);
        out.seekp(sizeof(ClipHeader) + 10 * sizeof(ClipStep) + offsetof(ClipStep, pixels));
        out.put(0);
        assert(out);
    }
    assert(capture::open(id));
    run();
    assert(replay(0, clip) == ReplayState::Ready && clip.steps == 239);
    assert(fetch(9) == ReplayState::Ready && pixels[0] == 24);
    assert(fetch(10) == ReplayState::Missing && !frame(0, 10, grid));
    assert(fetch(11) == ReplayState::Ready && pixels[0] == 26);
    if (queued) run();
    refresh();
    run();

    // Exercise a real seek beyond one hour with a sparse first file.
    fs::resize_file(path, sizeof(ClipHeader) + ClipPartSteps * sizeof(ClipStep));
    ClipHeader header{};
    std::ifstream input(path, std::ios::binary);
    assert(input.read(reinterpret_cast<char *>(&header), sizeof(header)));
    header = clipHeader(id, 3, header.gridCrc, header.trigger, ClipPartSteps);
    auto writePart = [&] {
        std::ofstream out(continuation, std::ios::binary);
        out.write(reinterpret_cast<char *>(&header), sizeof(header));
        static ClipStep sample{};
        sample.step = ClipPartSteps;
        sample.flags = 3;
        sample.pixels[0] = 456;
        sample.checksum = crc(&sample, offsetof(ClipStep, checksum));
        out.write(reinterpret_cast<char *>(&sample), sizeof(sample));
        assert(out);
    };
    writePart();
    assert(capture::open(id));
    run();
    assert(replay(0, clip) == ReplayState::Ready && clip.last == int(ClipPartSteps));
    assert(fetch(ClipPartSteps - 1) == ReplayState::Missing);
    assert(fetch(ClipPartSteps) == ReplayState::Ready && pixels[0] == 456);
    refresh();
    run();
    header.checksum ^= 1;
    writePart();
    assert(capture::open(id));
    run();
    assert(replay(0, clip) == ReplayState::Ready && clip.steps == int(ClipPartSteps));
    assert(fetch(ClipPartSteps) == ReplayState::Missing);
    assert(setOptions({true, false, true, true}));
    assert(start(20));
    run();
    const auto fastId = status().id;
    assert(logSeconds() == 4 * 3600);
    assert(replay(0, clip) == ReplayState::Ready && clip.streamed);
    assert(clip.fps == 30 && clip.trigger == 60 && clip.steps == 480);
    for (int step = 0; step < clip.steps; ++step) {
        assert(fetch(step) == ReplayState::Ready && pixels[0] == step + 30);
        if (queued) run();
    }
    mediaPath(fastId, 3, true, path);
    assert(fs::file_size(path) == 44 + 16 * Rate * 2);
    assert(setOptions({}));
    assert(start(1));
    run();
    assert(capture::open(fastId));
    run();
    assert(replay(0, clip) == ReplayState::Ready && clip.fps == 30);
    puts("Motion playback, missing images, seeks and continuation checks passed");
}
