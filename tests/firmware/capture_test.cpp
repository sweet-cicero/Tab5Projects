#include "capture.cpp"
#include <filesystem>
#include <fstream>
using namespace capture;
using namespace std::filesystem;
bool fast = false, low = false, rotate = false;
int cutoff = -1;
bool dense = false;
uint16_t pixels[640 * 360];
int16_t noise[512];
void vTaskDelay(int ms) {
    if (ms == 1)
        return;
    nowUs += (fast ? 1000000 : ms * 1000);
    if (state.phase != Phase::Running)
        return;
    int s = elapsedMs() / 1000;
    if (dense) {
        acceleration(0, 0, (s % 2) ? 2 : 1);
        if (s == 4 || s == 5) radio(true, true, 2, s == 4 ? -60 : -30);
        return;
    }
    if (fast) {
        acceleration(1, 0, 0);
        if (s == 28805)
            stop();
        return;
    }
    if (s >= 1 && s < 4)
        radio(false, true, 5, -55);
    if (s == 4)
        radio(false, true, 7, -35);
    if (s == 6)
        radio(true, false, 5, -35);
    for (int i = 0; i < 512; ++i)
        noise[i] = s == 4 ? (i & 2 ? 30000 : -30000) : 0;
    microphone(noise, 256);
    acceleration(0, 0, s == 4 ? 2 : 1);
    if (low && s >= 3)
        SD_MMC.free = 8 << 20;
    if (needsPhoto()) {
        for (int i = 0; i < 640 * 360; ++i)
            pixels[i] = (s == 4 && i < 640 * 160) ? 0xffff : 0x7bef;
        camera(pixels);
    } else {
        uint8_t levels[24 * 14];
        for (int i = 0; i < 24 * 14; ++i)
            levels[i] = (rotate ? s >= 4 : s == 4) && i < 24 * 6 ? 255 : 125;
        camera(nullptr, levels, rotate && s >= 4 ? 1 : 0);
    }
    update();
    if (cutoff >= 0) {
        batterySample(3, -500, false);
        batterySample(-1, -500, false);
        batterySample(2, 0, false);
        batterySample(2, -10, false);
        batterySample(2, 250, true);
        batterySample(2, -500, true);
        assert(state.phase == Phase::Running);
        if (elapsedMs() >= 5500) {
            batterySample(cutoff, -500, false);
            assert(state.phase == Phase::Stopping);
        }
    }
}
void waitWorker() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    printf("State %d, ID %u, elapsed %u, saved %u, findings %u, sessions %d. %s\n", int(state.phase),
           state.id, state.elapsed, state.saved, state.findings, sessionTotal, state.error);
    fflush(stdout);
}
void checkReplay() {
    Replay clip{};
    assert(replay(0, clip) == ReplayState::Ready);
    assert(clip.steps == 60 && clip.fps == 15 && clip.trigger == 30);
    Frame g;
    assert(!frame(0, -1, g) && !frame(0, clip.steps, g));
    assert(frame(0, clip.trigger, g) && g.level > 10);
    assert(g.cells[0] > g.cells[24 * 14 - 1]);
    assert(frame(0, 2, g) && g.level == 0);
    assert(frame(0, 59, g) && g.level == 0);
    // The camera can still adjust the exposure in the first replay step.
    for (int step = 1; step < clip.steps; ++step)
        assert(frame(0, step, g));
}
static void checkSensorWaits() {
    SensorWaits waits;
    assert(!waits.filter(Sound, 2, 8, false, false));
    assert(waits.filter(Ble, 3, 8, false, false) == Ble);
    assert(waits.filter(Ble | Sound | Wifi, 4, 8, false, false) == (Sound | Wifi));
    assert(waits.filter(Sound | Vibration, 5, 8, false, false) == Vibration);
    assert(waits.filter(Motion | Emf | Thermal, 6, 8, false, false) == (Motion | Emf | Thermal));
    assert(waits.filter(Distance | Ncir | Motion, 7, 8, false, false) == (Distance | Ncir));
    assert(waits.filter(Ncir, 8, 8, true, false) == Ncir);
    assert(!waits.filter(511, 10, 8, false, false));
    assert(waits.filter(511, 11, 8, false, false) == Ble);
    assert(waits.filter(511, 12, 8, false, false) == (Sound | Wifi));
    SensorWaits fastest;
    for (unsigned second = 3; second < 60; ++second)
        assert(fastest.filter(511, second, 1, false, false) == 511);
}

int main() {
    checkSensorWaits();
    init();
    waitWorker();
    assert(!sessionCount());
    SD_MMC.sd_mounted = false;
    assert(testSensors());
    waitWorker();
    assert(state.temporary && state.phase == Phase::Done && state.elapsed == 60);
    assert(state.saved == 0 && !exists("GT"));
    Finding test;
    assert(finding(0, test) && test.trail && !test.photo && !test.audio);
    checkReplay();
    SD_MMC.sd_mounted = true;
    refresh();
    waitWorker();
    assert(!sessionCount() && !state.temporary);
    assert(options().photos && options().soundClips && options().motionFrames);
    assert(start(10, true, true));
    waitWorker();
    assert(state.phase == Phase::Done);
    assert(sessionCount() == 1);
    assert(findingCount() == 1);
    Session s;
    assert(session(0, s));
    assert(s.elapsed == 10 && s.findings == 1 && !s.interrupted &&
           !strcmp(s.start, "2026-12-12 23:59:57"));
    Finding f;
    assert(finding(0, f));
    printf("First event %u: %u %u %d %d %d\n", f.at, f.available, f.sources, f.audio, f.photo, f.trail);
    assert(f.at == 4 && f.sources == 15 && f.audio && f.photo && f.trail);
    checkReplay();
    char path[48];
    mediaPath(1, 4, true, path);
    assert(file_size(path) > 44);
    mediaPath(1, 4, false, path);
    assert(file_size(path) == 691254);
    // The first BMP row is the bottom of the photo. The bright patch is at the top.
    {
        std::ifstream photo(path, std::ios::binary);
        photo.seekg(54);
        const int bottom = photo.get();
        photo.seekg(54 + 359 * 640 * 3);
        assert(bottom >= 0 && bottom < 255 && photo.get() == 255);
    }
    uint8_t bins[320];
    assert(timeline(bins));
    for (auto x : bins)
        assert(x != 255);
    assert(!reading(10, f));
    rtc.available = false;
    assert(setOptions({false, false, false}));
    assert(start(9));
    waitWorker();
    assert(finding(0, f) && !f.audio && !f.photo && f.trail);
    assert(session(0, s) && !s.start[0] && s.id == 2);
    logPath(2, path);
    resize_file(path, file_size(path) - 15);
    refresh();
    waitWorker();
    assert(session(0, s) && s.interrupted && s.elapsed == 8);
    assert(capture::open(2));
    waitWorker();
    assert(session(0, s) && s.interrupted && s.elapsed == 8 && findingCount() == 1);
    SD_MMC.free = 6 << 20;
    assert(start(10));
    waitWorker();
    assert(state.phase == Phase::Error);
    SD_MMC.free = 20 << 20;
    low = true;
    assert(start(12, true, true));
    waitWorker();
    assert(state.mediaFull && finding(0, f) && !f.trail && !f.audio && !f.photo);
    SD_MMC.free = 100 << 20;
    fast = true;
    assert(start(0));
    waitWorker();
    assert(state.phase == Phase::Done && sessionCount() == 5);
    assert(session(0, s) && s.elapsed == 5);
    assert(session(1, s) && s.elapsed == 28800 && !s.interrupted);
    assert(capture::open(4));
    waitWorker();
    assert(reading(28799, f));
    assert(start(0));
    stop();
    waitWorker();
    assert(state.phase == Phase::Done && state.elapsed == 0);
    fast = low = false;
    rotate = true;
    assert(start(9));
    waitWorker();
    assert(state.phase == Phase::Done && reading(4, f) && !(f.sources & Motion));
    assert(reading(7, f) && (f.available & Motion) && !f.motion);
    rotate = false;
    for (int level : {2, 1, 0}) {
        cutoff = level;
        assert(start(level == 2 ? 0 : 12, true, true));
        assert(!status().lowBatteryStop);
        waitWorker();
        assert(state.phase == Phase::Done && state.lowBatteryStop && state.saved == 6);
        assert(session(0, s) && !s.interrupted && s.elapsed == 6);
        assert(finding(0, f) && f.at == 4 && f.photo && f.audio && f.trail);
        assert(capture::open(s.id));
        waitWorker();
        assert(reading(5, f) && !reading(6, f));
    }
    cutoff = -1;
    dense = true;
    Thresholds everySecond{};
    everySecond.interval = 1;
    assert(setThresholds(everySecond));
    assert(start(12, false, false, false));
    waitWorker();
    assert(state.saved == 12 && state.findings == 9);
    assert(capture::open(state.id));
    waitWorker();
    for (int i = 0; i < 9; ++i) {
        assert(finding(i, f) && f.at == unsigned(i + 3));
        assert(f.sources == (i == 2 ? Vibration | Ble : Vibration));
    }
    puts("Passed");
}
