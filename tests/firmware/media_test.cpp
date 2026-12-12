#include "capture.cpp"
#include <filesystem>
#include <fstream>
#include <set>

using namespace capture;
namespace fs = std::filesystem;

void vTaskDelay(int ms) {
    if (ms == 1)
        return;
    nowUs += ms * 1000;
    if (state.phase != Phase::Running)
        return;

    // Each pulse changes all five sources. The patch size identifies the first and last grids.
    const int second = elapsedMs() / 1000;
    const bool pulse = second % 8 == 4;
    const int rows = pulse ? 2 + (second / 8) % 6 : 0;
    uint8_t levels[24 * 14];
    memset(levels, 125, sizeof(levels));
    memset(levels, 255, rows * 24);
    camera(nullptr, levels);
    acceleration(0, 0, pulse ? 1.125f : 1.f);
    radio(false, true, 1, pulse ? -35 : -55);
    radio(true, true, 1, pulse ? -75 : -55);
    int16_t samples[512]{};
    if (pulse) {
        for (int i = 0; i < 512; ++i)
            samples[i] = i & 2 ? 12000 : -12000;
    }
    microphone(samples, 256);
    update();
}

static void waitWorker() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

static void checkThresholds() {
    assert(thresholds().sound == 40 && thresholds().interval == 120);
    for (auto field : {&Thresholds::sound, &Thresholds::vibration, &Thresholds::motion,
                       &Thresholds::radio, &Thresholds::interval}) {
        Thresholds low = MinThresholds, high = MaxThresholds;
        --(low.*field);
        ++(high.*field);
        assert(!setThresholds(low) && !setThresholds(high));
    }
    Preferences::writable = false;
    assert(!setThresholds(MinThresholds));
    Preferences::writable = true;
    assert(thresholds().interval == 120);
    assert(start(24));
    assert(!setThresholds(MinThresholds));
    waitWorker();
    Finding row;
    assert(!findingCount() && reading(4, row));
    assert(row.db > 62 && row.motion > 10 && row.mg > 45 && !row.sources);

    Thresholds selected = MaxThresholds;
    selected.radio = MinThresholds.radio;
    selected.vibration = MinThresholds.vibration;
    selected.interval = 16;
    assert(setThresholds(selected));
    assert(start(24));
    waitWorker();
    assert(findingCount() == 2);
    assert(finding(0, row) && row.at == 4 && row.sources == (Vibration | Wifi | Ble));
    assert(reading(12, row) && !row.sources);
    assert(finding(1, row) && row.at == 20 && !row.trail);
    Replay clip;
    assert(replay(1, clip) == ReplayState::Missing);

    selected = MaxThresholds;
    selected.sound = MinThresholds.sound;
    assert(setThresholds(selected));
    assert(start(8));
    waitWorker();
    assert(finding(0, row) && row.sources == Sound);
}

static void checkGrids() {
    constexpr int count = 101;
    assert(setThresholds(MinThresholds));
    assert(start(count * 8));
    waitWorker();
    const uint32_t id = status().id;
    assert(status().saved == count * 8 && !status().mediaFull);
    assert(findingCount() == count);
    char path[48];
    logPath(id, path);
    std::ifstream log(path);
    std::string header;
    assert(std::getline(log, header) && header.find("GT2,") == 0);
    assert(header.find(",5,5,1,1,8,") != std::string::npos);
    const auto folder = fs::path(path).parent_path();
    std::set<fs::path> paths;
    Finding row;
    for (int i = 0; i < count; ++i) {
        assert(finding(i, row) && row.at == unsigned(i * 8 + 4) && row.trail);
        assert(row.sources == (Sound | Vibration | Motion | Wifi | Ble));
        gridPath(id, row.at, path);
        assert(fs::path(path).parent_path() == folder / (row.at < 600 ? "M00" : "M01"));
        assert(paths.insert(path).second);
        assert(fs::file_size(path) >= 60 * sizeof(Frame));
    }

    Replay clip;
    Frame g;
    assert(replay(0, clip) == ReplayState::Ready);
    assert(frame(0, clip.trigger, g) && g.level == 14);
    assert(replay(count, clip) == ReplayState::Missing);
    const int last = count - 1;
    assert(replay(last, clip) == ReplayState::Loading);
    assert(!frame(last, 30, g));
    assert(replay(last, clip) == ReplayState::Loading);
    // The user selects the first finding again before the card worker reads the last grid.
    assert(replay(0, clip) == ReplayState::Loading);
    waitWorker();
    assert(replay(last, clip) == ReplayState::Ready);
    assert(clip.steps == 60 && clip.trigger == 30 && clip.fps == 15);
    assert(frame(last, clip.trigger, g) && g.level == 43);
    assert(frame(last, 59, g) && !g.level);
    assert(replay(0, clip) == ReplayState::Loading);
    assert(!frame(0, 30, g));
    waitWorker();
    assert(replay(0, clip) == ReplayState::Ready);
    assert(frame(0, clip.trigger, g) && g.level == 14);

    // Keep the file size intact. Only the checksum can detect the change.
    {
        std::fstream grid(path, std::ios::in | std::ios::out | std::ios::binary);
        const int cell = grid.get();
        assert(cell != EOF);
        grid.seekp(0);
        assert(grid.put(char(cell ^ 1)));
    }
    assert(capture::open(id));
    waitWorker();
    assert(replay(last, clip) == ReplayState::Loading);
    waitWorker();
    assert(replay(last, clip) == ReplayState::Missing && !frame(last, 30, g));
    assert(findingCount() == count && finding(last, row) && row.motion == 43);
}

static void checkLegacyGrid() {
    // The GT1 fixture must stay independent of the current log and grid writers.
    fs::create_directories("GT/12345678");
    std::ofstream log("GT/12345678/LOG.CSV");
    log << "GT1,12345678,4,-,108fd026\n"
           "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
           "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,crc32\n"
           "0,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,0011e8c5\n"
           "1,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,f1cbed6f\n"
           "2,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,38d4e5d0\n"
           "3,4,4,0,0,25,52,0,0,0,0,12,1,0,0,1,0bb28ac3\nEND\n";
    log.close();
    struct {
        Frame steps[15];
        uint16_t valid;
    } old{};
    old.steps[7].level = 25;
    old.steps[7].light = 52;
    old.valid = 1u << 7;
    const uint32_t sum = crc32(0, reinterpret_cast<const uint8_t *>(&old), sizeof(old));
    std::ofstream grid("GT/12345678/00003.GRD", std::ios::binary);
    grid.write(reinterpret_cast<const char *>(&old), sizeof(old));
    grid.write(reinterpret_cast<const char *>(&sum), sizeof(sum));
    grid.close();

    refresh();
    waitWorker();
    assert(capture::open(12345678));
    waitWorker();
    Replay clip;
    Frame g;
    assert(findingCount() == 1 && replay(0, clip) == ReplayState::Ready);
    assert(clip.steps == 15 && clip.fps == 4 && clip.trigger == 7);
    assert(frame(0, 7, g) && g.level == 25 && g.light == 52);
    assert(!frame(0, 6, g) && !frame(0, 15, g));
}

int main() {
    Preferences saved;
    assert(saved.begin("ghosttrap", false));
    assert(saved.putBytes("limits1", &MaxThresholds, sizeof(MaxThresholds)) == sizeof(MaxThresholds));
    saved.end();
    init();
    waitWorker();
    checkThresholds();
    checkGrids();
    checkLegacyGrid();
    puts("Threshold and replay checks passed");
}
