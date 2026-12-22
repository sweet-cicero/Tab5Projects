#include "capture.cpp"
#include <filesystem>
#include <fstream>

using namespace capture;
namespace fs = std::filesystem;

enum class Scene { Sustained, Changes, Stop, Low, RadioFirst, Rollover };
static Scene scene;

void vTaskDelay(int ms) {
    if (ms == 1) return;
    if (scene == Scene::Rollover && state.phase == Phase::Running && elapsedMs() < (Part - 8) * 1000)
        ms = 1000;
    nowUs += ms * 1000;
    if (state.phase != Phase::Running) return;
    const uint32_t tick = elapsedMs() * GridRate / 1000;
    static uint16_t pixels[MotionWidth * MotionHeight];
    uint8_t levels[24 * 14];
    memset(levels, 95, sizeof(levels));
    // The first change is smaller than the peak. The last changes reach only half of the trigger limit.
    const uint32_t start = scene == Scene::Rollover ? (Part - 4) * GridRate : 45;
    if (scene == Scene::RadioFirst) {
        radio(true, true, 2, tick / GridRate == 3 ? -30 : -50);
        if (tick / GridRate == 8 || tick / GridRate == 16)
            memset(levels, tick % 2 ? 185 : 40, 120);
        if (tick / GridRate == 11) acceleration(0, 0, 2);
        else acceleration(0, 0, 1);
    } else if (tick >= start && tick < start + 180) {
        const int cells = tick < start + 6 ? 40 : tick < start + 120 ? 70 : 21;
        memset(levels, tick % 2 ? 185 : 40, cells);
    }
    if (scene == Scene::Changes) {
        radio(false, true, 2, tick / GridRate == 11 ? -30 : -50);
        if (tick == 94) for (auto &level : levels) level += 40;
        if (tick == 110) memset(levels, 0, sizeof(levels));
        if (tick == 140) return;
    }
    pixels[0] = tick;
    pixels[1] = tick >> 16;
    camera(nullptr, levels, 0, pixels);
    if (scene == Scene::Stop && tick == 119) stop();
    if (scene == Scene::Low && tick >= 130) SD_MMC.free = 10 << 20;
}

static void run() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

static uint32_t recordScene(Scene type, uint32_t seconds) {
    scene = type;
    SD_MMC.free = 100 << 20;
    assert(start(seconds, false, false, true));
    run();
    assert(status().phase == Phase::Done && !active());
    if (type != Scene::Stop) assert(status().saved == seconds);
    for (const auto &slot : motionSlots) assert(!slot.pinned);
    return status().id;
}

static uint32_t checkClip(uint32_t id, uint32_t at, uint32_t firstTick) {
    char path[48];
    filePath(id, at, "RGB", path);
    const auto bytes = fs::file_size(path);
    assert((bytes - sizeof(ClipHeader)) % sizeof(ClipStep) == 0);
    const uint32_t count = (bytes - sizeof(ClipHeader)) / sizeof(ClipStep);
    std::ifstream input(path, std::ios::binary);
    ClipHeader header;
    assert(input.read(reinterpret_cast<char *>(&header), sizeof(header)));
    assert(validClipHeader(header, id, at, 0) && header.trigger == 30);
    Trail grid;
    assert(loadGrid(id, at, grid) && header.gridCrc == crc(&grid, sizeof(grid)));
    for (uint32_t i = 0; i < count; ++i) {
        static ClipStep sample;
        assert(input.read(reinterpret_cast<char *>(&sample), sizeof(sample)));
        assert(sample.step == i && sample.checksum == crc(&sample, offsetof(ClipStep, checksum)));
        const uint32_t tick = firstTick + i;
        if (scene == Scene::Changes && tick == 140) {
            assert(!sample.flags && !sample.pixels[0] && !sample.grid.level);
            continue;
        }
        assert(sample.flags & 1);
        assert((uint32_t(sample.pixels[1]) << 16 | sample.pixels[0]) == tick);
        if ((tick < 30) || (scene == Scene::Changes && tick == 110)) assert(!(sample.flags & 2));
        if (scene == Scene::Changes && tick == 94) assert(sample.grid.level >= 10);
        if (tick == 45) assert(sample.grid.level >= 10 && sample.grid.level < 20);
    }
    assert(input.peek() == EOF);
    return count;
}

int main() {
    init();
    run();
    const auto sustained = recordScene(Scene::Sustained, 20);
    Finding row;
    assert(finding(0, row) && row.at == 3 && row.trail && !row.photo && !row.audio);
    assert(checkClip(sustained, 3, 15) == 240 && findingCount() == 1);
    assert(reading(12, row) && row.motion >= 5 && !row.sources);

    const auto changed = recordScene(Scene::Changes, 20);
    assert(checkClip(changed, 3, 15) == 240 && findingCount() == 2);
    assert(finding(1, row) && row.at == 11 && row.sources == Wifi && !row.trail);

    const auto timed = recordScene(Scene::Sustained, 5);
    assert(checkClip(timed, 3, 15) == 60);
    const auto stopped = recordScene(Scene::Stop, 20);
    assert(checkClip(stopped, 3, 15) == 105 && status().saved == 8);
    const auto low = recordScene(Scene::Low, 20);
    const uint32_t length = checkClip(low, 3, 15);
    assert(length >= 115 && length <= 130 && !status().motionFrames);
    assert(reading(19, row));

    // A BLE finding at 3 s and vibration at 11 s must not hide either movement (spaced by limits.interval = 8 s).
    const auto radioFirst = recordScene(Scene::RadioFirst, 21);
    assert(finding(0, row) && row.at == 3 && (row.sources & Ble));
    assert(finding(1, row) && row.at == 8 && row.sources == Motion && row.trail);
    assert(checkClip(radioFirst, 8, 6 * GridRate) >= 4 * GridRate);
    assert(finding(2, row) && row.at == 11 && (row.sources & Vibration));
    assert(finding(3, row) && row.at == 16 && row.sources == Motion && row.trail);
    assert(checkClip(radioFirst, 16, 14 * GridRate) >= 4 * GridRate);

    const auto last = recordScene(Scene::Rollover, Part + 6);
    assert(checkClip(last - 1, Part - 4, (Part - 6) * GridRate) == 6 * GridRate);
    assert(checkClip(last, 0, (Part - 2) * GridRate) == 8 * GridRate);
    assert(finding(0, row) && row.at == 0 && row.sources == Motion);
    puts("Continuous camera recording checks passed");
}
