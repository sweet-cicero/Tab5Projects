#include "capture.cpp"
#include <filesystem>
#include <fstream>
#include <vector>

using namespace capture;
namespace fs = std::filesystem;

enum class SyncScenario {
    HeadShakeAndShout9s,
    MidSecondMotion,
    OverlapMidMotion,
    DarkRoomLongShout
};

static SyncScenario scenario = SyncScenario::HeadShakeAndShout9s;
static uint32_t micSeq = 0;
static uint32_t camSeq = 0;

static int16_t expectedSample(uint32_t globalSampleIdx, bool loud) {
    if (!loud) return int16_t(1 + (globalSampleIdx / 800) * 2 + (globalSampleIdx % 53));
    const int16_t mag = int16_t(15000 + (globalSampleIdx / 800) * 5 + (globalSampleIdx % 97));
    return (globalSampleIdx & 1) ? -mag : mag;
}

// Feed deterministic 16 kHz stereo microphone frames (800 frames per 50 ms = 16,000 samples/s)
// where each sample encodes a unique sequence value so tests prove zero gaps, zero ringbuffer
// overwrites, and exact start-to-finish sample continuity!
static void feedDeterministicMic(bool loud) {
    int16_t stereo[800 * 2];
    for (int i = 0; i < 800; ++i) {
        const int16_t val = expectedSample(micSeq++, loud);
        stereo[i * 2] = val;
        stereo[i * 2 + 1] = val;
    }
    microphone(stereo, 800);
}

void vTaskDelay(int ms) {
    if (ms <= 1) return;
    nowUs += 50 * 1000; // Deterministic 20 Hz (50 ms) hardware clock step
    if (state.phase != Phase::Running) return;

    const uint64_t curMs = elapsedMs();
    const uint32_t sec = uint32_t(curMs / 1000);
    const uint32_t tick = uint32_t(curMs * GridRate / 1000);
    const uint8_t activeLuma = (++camSeq & 1) ? 160 : 30; // Mean 95 -> zero background drift!
    static uint16_t small[MotionWidth * MotionHeight];
    static uint16_t fullImg[Width * Height];
    uint8_t levels[24 * 14];

    if (scenario == SyncScenario::HeadShakeAndShout9s) {
        // User arms all sensors, waits 4s, shakes head + shouts "captured!" for 5 full seconds (t=4.0s..9.0s -> ticks 60..134).
        // Pre-roll starts at tick 30 (t=2.0s); 2s quiet post-roll ends at tick 165 (t=11.0s) -> 135 steps = 9.000s!
        memset(levels, 95, sizeof(levels));
        if (tick >= 60 && tick < 135) memset(levels, activeLuma, 80);
        small[0] = uint16_t(tick);
        fullImg[0] = uint16_t(tick);
        camera(needsPhoto() ? fullImg : nullptr, levels, 0, small);
        feedDeterministicMic(sec >= 4 && sec < 9);
    } else if (scenario == SyncScenario::MidSecondMotion) {
        // Motion begins mid-second at tick 66 (4.400s) and stops at tick 128 (8.533s) -> quietEnd = 159 (10.600s).
        // firstTick = 36 (2.400s), endTick = 159 (10.600s) -> 123 steps = 8.200s = 131,200 samples!
        memset(levels, 95, sizeof(levels));
        if (tick >= 66 && tick <= 128) memset(levels, activeLuma, 75);
        small[0] = uint16_t(tick);
        camera(nullptr, levels, 0, small);
        feedDeterministicMic(sec >= 4 && sec <= 8);
    } else if (scenario == SyncScenario::OverlapMidMotion) {
        // Continuous 12s motion (ticks 45..224 -> clip spans ticks 15..255 = 16.0s = 256,000 samples).
        // At s=11, Wi-Fi jumps by 22 dB mid-motion: 00003.WAV MUST NOT be clobbered or truncated!
        memset(levels, 95, sizeof(levels));
        if (tick >= 45 && tick < 225) memset(levels, activeLuma, 75);
        small[0] = uint16_t(tick);
        camera(nullptr, levels, 0, small);
        radio(false, true, 3, sec == 11 ? -30 : -52);
        feedDeterministicMic(sec >= 3 && sec < 15);
    } else if (scenario == SyncScenario::DarkRoomLongShout) {
        // Pitch-dark room (light ~2% < 8% -> no motion). User shouts across 4 seconds (s=4..7).
        // AudioRecording must include 2s pre-roll (s=2..3) + 4s shout (s=4..7) + 2s post-roll (s=8..9) = 8.0s (128,000 samples)!
        memset(levels, 5, sizeof(levels));
        camera(nullptr, levels, 0, small);
        feedDeterministicMic(sec >= 4 && sec <= 7);
    }
    update();
}

static void runWorker() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

int main() {
    init();
    runWorker();

    // 1. User bug reproduction & verification: 9.0-second head-shake + "captured!" shout (> 5s!)
    scenario = SyncScenario::HeadShakeAndShout9s;
    micSeq = camSeq = 0;
    assert(start(14, true, true, true));
    runWorker();
    const uint32_t id1 = status().id;
    Finding f{};
    assert(findingCount() == 1 && finding(0, f));
    assert(f.at == 4 && (f.sources & Motion) && (f.sources & Sound) && f.trail && f.photo && f.audio);

    Replay clip{};
    assert(replay(0, clip) == ReplayState::Ready && clip.streamed && clip.motionFrames);
    assert(clip.steps == 135); // 9.000 seconds @ 15 fps (t=2.0s .. 11.0s)

    char wavPath[48];
    mediaPath(id1, 4, true, wavPath);
    const uint32_t expectedSamples1 = 9 * Rate; // 144,000 samples (> 80,000 old 5s cap!)
    assert(fs::file_size(wavPath) == 44 + expectedSamples1 * 2);

    // Verify loadMedia / readAudio reads all 144,000 samples and every single sample is continuous from 2.0s to 11.0s!
    Media audio{};
    assert(requestMedia(4, true));
    runWorker();
    assert(pollMedia(audio) == ReplayState::Ready && audio.samples && audio.count == expectedSamples1);

    int64_t firstIdx = -1;
    for (uint32_t s = Rate; s < 3 * Rate; ++s) {
        bool match = true;
        for (uint32_t k = 0; k < 16; ++k) {
            if (audio.samples[k] != expectedSample(s + k, false)) {
                match = false;
                break;
            }
        }
        if (match) {
            firstIdx = s;
            break;
        }
    }
    assert(firstIdx >= int64_t(2 * Rate - 800) && firstIdx <= int64_t(2 * Rate));
    bool sawLoudTailAfter5s = false;
    for (uint32_t i = 0; i < audio.count; ++i) {
        const uint32_t gIdx = uint32_t(firstIdx) + i;
        const uint32_t cbMs = (gIdx / 800 + 1) * 50;
        const bool loud = (cbMs / 1000 >= 4) && (cbMs / 1000 < 9);
        assert(audio.samples[i] == expectedSample(gIdx, loud));
        if (i >= 6 * Rate && loud) sawLoudTailAfter5s = true;
    }
    assert(sawLoudTailAfter5s);

    // Verify previewDelete & knownMedia accept the 9-second WAV cleanly!
    DeletePreview dp{};
    assert(previewDelete(id1, 4));
    runWorker();
    assert(deletePreview(dp) && dp.files == 4 && dp.findings == 1);
    cancelDelete();

    // 2. Sub-second fractional firstTick (2.400s) and endTick (10.600s) -> 8.200s = 131,200 samples!
    scenario = SyncScenario::MidSecondMotion;
    micSeq = camSeq = 0;
    assert(start(13, false, true, true));
    runWorker();
    assert(findingCount() == 1 && finding(0, f) && f.at == 4 && f.audio);
    assert(replay(0, clip) == ReplayState::Ready && clip.steps == 123); // 123 / 15 = 8.200s
    Media audio2{};
    assert(requestMedia(4, true));
    runWorker();
    assert(pollMedia(audio2) == ReplayState::Ready && audio2.samples);
    assert(audio2.count >= 130400 && audio2.count <= 132000);

    // 3. Overlapping Wi-Fi trigger mid-motion must NOT clobber or truncate 16-second motion-synced WAV!
    scenario = SyncScenario::OverlapMidMotion;
    micSeq = camSeq = 0;
    assert(start(20, false, true, true));
    runWorker();
    Finding f0{}, f1{};
    assert(findingCount() == 2 && finding(0, f0) && finding(1, f1));
    assert(f0.at == 3 && f0.trail && f0.audio);
    assert(f1.at == 11 && (f1.sources & Wifi) && !f1.trail && !f1.audio);
    assert(replay(0, clip) == ReplayState::Ready && clip.steps == 240); // 16.000s
    Media audio3{};
    assert(requestMedia(3, true));
    runWorker();
    assert(pollMedia(audio3) == ReplayState::Ready && audio3.count == 16 * Rate); // Full 256,000 samples!
    assert(previewDelete(status().id, WholeSession));
    runWorker();
    assert(deletePreview(dp) && dp.findings == 2);
    cancelDelete();

    // 4. Sound-only finding in a dark room: 2s pre-roll + 4s speech + 2s post-roll = 8.0s (128,000 samples)!
    scenario = SyncScenario::DarkRoomLongShout;
    micSeq = camSeq = 0;
    assert(start(12, false, true, true));
    runWorker();
    assert(findingCount() == 1 && finding(0, f) && f.at == 4 && f.sources == Sound && !f.trail && f.audio);
    Media audio4{};
    assert(requestMedia(4, true));
    runWorker();
    assert(pollMedia(audio4) == ReplayState::Ready && audio4.count == 8 * Rate); // Full 128,000 samples!

    puts("Motion-synced audio duration, continuity, overlap, and dark-room post-roll checks passed");
}
