#include "capture.cpp"

using namespace capture;

void vTaskDelay(int ms) {
    nowUs += ms * 1000;
}

static void run() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

static void restart() {
    // Simulate a cold boot. Only the Preferences store and the card keep their data.
    requests = nullptr;
    savedOptions = {};
    limits = {};
    state = {};
    init();
    run();
}

static void check(const Options &expected) {
    const auto value = options();
    assert(value.motionFrames == expected.motionFrames);
    assert(value.bright30 == expected.bright30);
    assert(value.fahrenheit == expected.fahrenheit);
    assert(value.photos == expected.photos);
    assert(value.soundClips == expected.soundClips);
    assert(start(1));
    assert(status().motionFrames == expected.motionFrames);
    assert(needsFastExposure() == (expected.motionFrames && expected.bright30));
    assert(wantPhotos == expected.photos && wantAudio == expected.soundClips);
    assert(!setOptions({!expected.motionFrames, expected.photos, expected.soundClips}));
    run();
}

int main() {
    restart();
    check({true, true, true});
    assert(Preferences::mediaWrites == 0);
    assert(setOptions({false, false, false}));
    restart();
    check({false, false, false});
    assert(setThresholds(MaxThresholds));

    for (int mask = 0; mask < 32; ++mask) {
        Options value{bool(mask & 1), bool(mask & 2), bool(mask & 4), bool(mask & 8), bool(mask & 16)};
        assert(setOptions(value));
        const auto writes = Preferences::mediaWrites;
        assert(setOptions(value));
        check(value);
        check(value);
        restart();
        check(value);
        assert(Preferences::mediaWrites == writes);
        assert(thresholds().motion == MaxThresholds.motion);
    }

    assert(setOptions({false, true, false}));
    Preferences::writable = false;
    assert(!setOptions({}));
    Preferences::writable = true;
    Preferences::failMediaWrite = true;
    assert(!setOptions({}));
    Preferences::failMediaWrite = false;
    check({false, true, false});
    restart();
    check({false, true, false});
    assert(setOptions({}));
    SD_MMC.free = 10 << 20;
    check({});
    assert(!status().motionFrames && options().motionFrames);
    SD_MMC.free = 100 << 20;
    check({});
    assert(status().motionFrames);
    puts("All 32 option combinations persisted across hunts and restarts.");
}
