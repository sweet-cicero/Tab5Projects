#include "tab5_hal.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static uint32_t now, stopAt, captureAt, volChangeAt;
static uint8_t volChangeTarget;
static bool capturing, outOfMemory, queueFull;
static uint32_t millis() { return now; }
static void vTaskDelay(unsigned ms) {
    now += ms;
    if (volChangeAt && now >= volChangeAt) {
        volChangeAt = 0;
        tab5_audio_set_volume(volChangeTarget);
    }
    if (stopAt && now >= stopAt) tab5_audio_stop_clip();
    if (captureAt && now >= captureAt) capturing = true;
}

struct AudioDevice {
    struct Config { int task_pinned_core = 0, task_priority = 0; uint8_t magnification = 4; };
    Config cfg{};
    Config config() { return cfg; }
    void config(Config c) { cfg = c; }
    bool running = false, available = true;
    bool begin() { return running = available; }
    void end() { running = false; }
};
struct MicStub : AudioDevice {
    void setSampleRate(unsigned rate) { assert(rate == 16000); }
    size_t isRecording() { return 0; }
    bool record(int16_t*, size_t, unsigned, bool) { return false; }
};
struct SpeakerStub : AudioDevice {
    bool reject = false, stall = false;
    int plays = 0;
    int clipsStarted = 0;
    uint8_t lastVol = 0;
    uint32_t slotEnd[2]{};
    const int16_t* slotPtr[2]{};
    std::vector<int16_t> output;

    void prune() {
        if (stall) return;
        while (slotEnd[0] && now >= slotEnd[0]) {
            slotEnd[0] = slotEnd[1];
            slotPtr[0] = slotPtr[1];
            slotEnd[1] = 0;
            slotPtr[1] = nullptr;
        }
    }
    void stop() {
        slotEnd[0] = slotEnd[1] = 0;
        slotPtr[0] = slotPtr[1] = nullptr;
    }
    void end() {
        stop();
        AudioDevice::end();
    }
    void tone(float, unsigned, int, bool) {}
    void setVolume(uint8_t v) { lastVol = v; }
    size_t isPlaying(int = -1) {
        prune();
        return (slotEnd[0] != 0) + (slotEnd[1] != 0);
    }
    bool playRaw(const int16_t* pcm, size_t n, unsigned rate, bool stereo, unsigned repeat, int, bool stopCurrent) {
        assert(!capturing && running && rate == 16000 && repeat == 1 && !stereo && pcm && n > 0);
        if (reject) return false;
        prune();
        if (stopCurrent) {
            stop();
            output.clear();
            ++clipsStarted;
        }
        ++plays;
        const uint32_t dur = std::max<uint32_t>(1u, uint32_t((uint64_t(n) * 1000u) / rate));
        if (!slotEnd[0]) {
            slotEnd[0] = stall ? UINT32_MAX : now + dur;
            slotPtr[0] = pcm;
        } else {
            // Double-buffered caller must never overwrite the currently active buffer!
            assert(!slotEnd[1] && pcm != slotPtr[0]);
            slotEnd[1] = stall ? UINT32_MAX : slotEnd[0] + dur;
            slotPtr[1] = pcm;
        }
        output.insert(output.end(), pcm, pcm + n);
        return true;
    }
};
struct InI2CStub {
    bool spkBit = false;
    void bitOn(uint8_t addr, uint8_t reg, uint8_t mask, uint32_t) {
        if (addr == 0x43 && reg == 0x05 && mask == 0x02) spkBit = true;
    }
    void bitOff(uint8_t addr, uint8_t reg, uint8_t mask, uint32_t) {
        if (addr == 0x43 && reg == 0x05 && mask == 0x02) spkBit = false;
    }
};
struct {
    MicStub Mic;
    SpeakerStub Speaker;
    InI2CStub In_I2C;
    bool hpInserted = false;
    bool ampPin = false;
    bool sawAmpOnDuringPlay = false;
    bool digitalRead(int pin) { return pin == 7 ? hpInserted : false; }
    void digitalWrite(int pin, bool val) {
        if (pin == 1) {
            ampPin = val;
            if (val) sawAmpOnDuringPlay = true;
        }
    }
    auto& getIOExpander(int) { return *this; }
} M5;
struct {
    void println(const char*) {}
    void printf(const char*, ...) {}
} Serial;

using portMUX_TYPE = int;
constexpr portMUX_TYPE portMUX_INITIALIZER_UNLOCKED = 0;
static inline void portENTER_CRITICAL(portMUX_TYPE*) {}
static inline void portEXIT_CRITICAL(portMUX_TYPE*) {}

using QueueHandle_t = void*;
static unsigned char queued[64];
static size_t queuedSize;
static bool toneFirst;
struct QueueEmpty {};
constexpr int MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
constexpr int pdTRUE = 1, pdPASS = 1;
static unsigned pdMS_TO_TICKS(unsigned ms) { return ms; }
static void* heap_caps_malloc(size_t bytes, int) { return outOfMemory ? nullptr : malloc(bytes); }
static QueueHandle_t xQueueCreate(int, size_t) { return queued; }
static int xQueueSend(QueueHandle_t, void* p, unsigned);
static int xQueuePeek(QueueHandle_t, void*, unsigned);
static int xQueueReceive(QueueHandle_t, void*, unsigned);
static size_t uxQueueMessagesWaiting(QueueHandle_t) { return queuedSize > 0; }
static void vQueueDelete(QueueHandle_t) {}
static int xTaskCreatePinnedToCore(void (*)(void*), const char*, int, void*, int, void*, int) { return pdPASS; }

static bool nvsHasVolume = false;
static uint8_t nvsStoredVolume = 0;
static int nvsSaveCount = 0;
static bool nvsHasMotionSound = false;
static bool nvsStoredMotionSound = true;
static int nvsMotionSoundSaveCount = 0;
static bool tab5_test_nvs_load_volume(uint8_t* out) {
    if (!nvsHasVolume) return false;
    *out = nvsStoredVolume;
    return true;
}
static void tab5_test_nvs_save_volume(uint8_t vol) {
    nvsHasVolume = true;
    nvsStoredVolume = vol;
    ++nvsSaveCount;
}
static bool tab5_test_nvs_load_motion_sound(bool* out) {
    if (!nvsHasMotionSound) return false;
    *out = nvsStoredMotionSound;
    return true;
}
static void tab5_test_nvs_save_motion_sound(bool enabled) {
    nvsHasMotionSound = true;
    nvsStoredMotionSound = enabled;
    ++nvsMotionSoundSaveCount;
}
#define TAB5_AUDIO_TEST_NVS 1

#include "hal_audio.cpp"
const int16_t boot_pcm[] = {0}, boot_pcm_end[] = {0};
void hal_i2c_lock() {}
void hal_i2c_unlock() {}
void hal_storage_mark_unmounted() {}
const tab5_rtc_time_t* tab5_rtc_get_time() { return nullptr; }
const tab5_storage_state_t* tab5_storage_get_state() { return nullptr; }
Tab5ScreenId ui_get_active_screen() { return TAB5_SCREEN_TRACE; }
namespace capture {
bool active() { return capturing; }
bool silenceAudio() { return capturing; }
void microphone(const int16_t*, uint32_t) {}
void measure(std::initializer_list<Sample>) {}
}

static int xQueueSend(QueueHandle_t, void* p, unsigned) {
    if (queueFull) return 0;
    static_assert(sizeof(audio_cmd_t) <= sizeof(queued));
    assert(!queuedSize);
    queuedSize = sizeof(audio_cmd_t);
    memcpy(queued, p, queuedSize);
    return pdTRUE;
}

static int xQueuePeek(QueueHandle_t, void* p, unsigned) {
    if (toneFirst) {
        audio_cmd_t tone{};
        tone.type = ACMD_TONE;
        tone.freq_hz = 440;
        tone.duration_ms = 30;
        memcpy(p, &tone, sizeof(tone));
    } else {
        if (!queuedSize) return 0;
        memcpy(p, queued, queuedSize);
    }
    return pdTRUE;
}

static int xQueueReceive(QueueHandle_t q, void* p, unsigned wait) {
    if (!xQueuePeek(q, p, wait)) throw QueueEmpty{};
    if (toneFirst) toneFirst = false;
    else queuedSize = 0;
    return pdTRUE;
}

static void play(bool fail = false) {
    audio_cmd_t cmd;
    assert(queuedSize == sizeof(cmd));
    memcpy(&cmd, queued, queuedSize);
    queuedSize = 0;
    assert(cmd.type == ACMD_REVIEW_CLIP && tab5_audio_clip_playing());
    bool mic = true, speaker = false;
    run_review_clip(cmd, &mic, &speaker);
    assert(!tab5_audio_clip_playing() && tab5_audio_clip_failed() == fail);
    assert(mic && !speaker && !s_audio.playing_tone);
    assert(s_evp.has_clip && s_evp_clip_len == 1234 && s_evp_pcm[0] == 42);
}

int main() {
    hal_audio_init();
    assert(M5.Speaker.cfg.magnification == audio_gain::kSpeakerMagnification);
    assert(tab5_audio_get_volume() == audio_gain::kDefaultUserVolume);
    assert(s_audio.volume == audio_gain::kDefaultUserVolume);
    assert(nvsSaveCount == 0);
    s_evp.has_clip = true;
    s_evp_clip_len = 1234;
    s_evp_pcm[0] = 42;

    // 10-second (> 5s!) motion-synced audio clip = 160,000 samples at 16 kHz.
    constexpr uint32_t LongCount = 160000;
    std::vector<int16_t> data(LongCount);
    for (uint32_t i = 0; i < LongCount; ++i) {
        data[i] = int16_t((int32_t(i * 7 + 123) % 60000) - 30000);
    }
    data[0] = 123;
    data[LongCount - 1] = -321;

    assert(!tab5_audio_play_clip(nullptr, 10));
    assert(!tab5_audio_play_clip(data.data(), 0));
    assert(!tab5_audio_play_clip(data.data(), REVIEW_CLIP_MAX_SAMPLES + 1));
    assert(!tab5_audio_play_clip_mode(data.data(), 100, TAB5_EVP_IDLE));
    assert(!tab5_audio_play_clip_mode(data.data(), 100, TAB5_EVP_RECORDING));
    capturing = true;
    assert(!tab5_audio_play_clip(data.data(), LongCount));
    capturing = false;
    s_evp.mode = TAB5_EVP_RECORDING;
    assert(!tab5_audio_play_clip(data.data(), LongCount));
    s_evp.mode = TAB5_EVP_IDLE;
    queueFull = true;
    assert(!tab5_audio_play_clip(data.data(), LongCount) && !tab5_audio_clip_playing());
    queueFull = false;
    outOfMemory = true;
    assert(!tab5_audio_play_clip(data.data(), LongCount) && !tab5_audio_clip_playing());
    outOfMemory = false;

    // 1. Play full 10-second (> 5s) clip at 1x normal speed; verify exact gain-processed samples,
    //    direct speaker clip volume (204 @ 80%), and timing!
    const float loudGain = audio_gain::computeClipPlaybackGain(data.data(), LongCount);
    assert(loudGain == 1.0f);
    std::vector<int16_t> expected(LongCount);
    audio_gain::processClipBlock(data.data(), expected.data(), LongCount, loudGain);
    assert(tab5_audio_play_clip(data.data(), LongCount));
    assert(!tab5_audio_play_clip(data.data(), LongCount));
    tab5_audio_play_tone(440, 40);
    tab5_evp_start_record(5);
    tab5_evp_play(TAB5_EVP_PLAY_NORMAL);
    data[0] = 0; // Caller mutation after return must not affect worker's PSRAM copy!
    assert(!now && !M5.Speaker.clipsStarted);
    play();
    assert(now >= 10000 && now < 10200 && M5.Speaker.clipsStarted == 1);
    assert(M5.Speaker.lastVol == audio_gain::kDefaultUserVolume);
    assert(M5.Speaker.output == expected);
    data[0] = 123;

    // 2. Verify 0.5x half-speed (2x linear-interpolated slow-mo) on multi-chunk clip (6000 samples -> 12000 samples)!
    constexpr uint32_t ModeCount = 6000;
    const float modeGain = audio_gain::computeClipPlaybackGain(data.data(), ModeCount);
    uint32_t t0 = now;
    assert(tab5_audio_play_clip_mode(data.data(), ModeCount, TAB5_EVP_PLAY_HALF_SPEED));
    play();
    assert(M5.Speaker.output.size() == ModeCount * 2);
    for (uint32_t i = 0; i < ModeCount; ++i) {
        const int16_t s0 = data[i];
        const int16_t s1 = (i + 1 < ModeCount) ? data[i + 1] : s0;
        const int16_t mid = int16_t((int32_t(s0) + int32_t(s1)) >> 1);
        assert(M5.Speaker.output[i * 2] == audio_gain::applyGainSoftLimit(s0, modeGain));
        assert(M5.Speaker.output[i * 2 + 1] == audio_gain::applyGainSoftLimit(mid, modeGain));
    }
    assert(now - t0 >= 750 && now - t0 < 850);

    // 3. Verify Reverse sample-accurate backwards playback on multi-chunk clip (6000 samples)!
    t0 = now;
    assert(tab5_audio_play_clip_mode(data.data(), ModeCount, TAB5_EVP_PLAY_REVERSE));
    play();
    assert(M5.Speaker.output.size() == ModeCount);
    for (uint32_t i = 0; i < ModeCount; ++i) {
        assert(M5.Speaker.output[i] == audio_gain::applyGainSoftLimit(data[ModeCount - 1 - i], modeGain));
    }
    assert(now - t0 >= 375 && now - t0 < 475);

    // 4. Pre-play stop & mid-stream < 20 ms responsive stop / capture cancellation on 10s clip!
    const int startedBeforeStop = M5.Speaker.clipsStarted;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    tab5_audio_stop_clip();
    play();
    assert(M5.Speaker.clipsStarted == startedBeforeStop);

    stopAt = now + 600;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    play();
    assert(now < stopAt + 20 && M5.Speaker.clipsStarted == startedBeforeStop + 1);
    stopAt = 0;

    captureAt = now + 550;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    play();
    assert(capturing && now < captureAt + 20 && M5.Speaker.clipsStarted == startedBeforeStop + 2);
    captureAt = 0;
    capturing = false;

    // 5. Speaker hardware unavailable / reject / stall failure handling.
    M5.Speaker.available = false;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    play(true);
    M5.Speaker.available = true;
    M5.Speaker.reject = true;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    play(true);
    M5.Speaker.reject = false;
    M5.Speaker.stall = true;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    play(true);
    M5.Speaker.stall = false;

    M5.sawAmpOnDuringPlay = false;
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(M5.sawAmpOnDuringPlay && !M5.ampPin && !M5.In_I2C.spkBit);

    // 6. 3.5mm headphone insertion MUST gate NS4150B speaker amp OFF (P1=0, 0x43 reg 0x05 bit 1=0)
    // and apply ear-safe mag=16 scaled headphone volume (77/99 at 80%, 96/124 at 100%, 0 at mute)
    // without inflating mic_db!
    M5.hpInserted = true;
    now += 300;
    hal_audio_update();
    assert(s_audio.headphones_inserted && !M5.ampPin && !M5.In_I2C.spkBit);
    M5.sawAmpOnDuringPlay = false;
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(!M5.sawAmpOnDuringPlay && !M5.ampPin && !M5.In_I2C.spkBit &&
           M5.Speaker.lastVol == audio_gain::computeSpeakerVolume(204, true, false, true));

    int16_t stereoFrame[512];
    for (int i = 0; i < 256; ++i) {
        int16_t v = (i & 8) ? 2400 : -2400;
        stereoFrame[i * 2] = v;
        stereoFrame[i * 2 + 1] = v;
    }
    s_audio.mic_db = 32.0f;
    ingest_stereo_mic_frames(stereoFrame, 256);
    const float dbUnboosted = s_audio.mic_db;

    tab5_evp_set_hp_monitor(true);
    assert(s_evp.live_hp_monitor);
    s_audio.mic_db = 32.0f;
    ingest_stereo_mic_frames(stereoFrame, 256);
    assert(s_audio.mic_db == dbUnboosted);

    M5.sawAmpOnDuringPlay = false;
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(!M5.sawAmpOnDuringPlay &&
           M5.Speaker.lastVol == audio_gain::computeSpeakerVolume(204, true, true, true));

    // At 100% (255), headphones hit exact ear-safe ceilings (96 normal, 124 boosted).
    tab5_audio_set_volume(255);
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(!M5.sawAmpOnDuringPlay && M5.Speaker.lastVol == audio_gain::kHpBoostMaxVolume);
    tab5_evp_set_hp_monitor(false);
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(!M5.sawAmpOnDuringPlay && M5.Speaker.lastVol == audio_gain::kHpNormalMaxVolume);

    // At 0% (Muted), headphones and speaker both apply volume 0 cleanly.
    tab5_audio_set_volume(0);
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(M5.Speaker.lastVol == 0);

    // Unplugging headphones must auto-reset live_hp_monitor to false.
    tab5_evp_set_hp_monitor(true);
    M5.hpInserted = false;
    now += 300;
    hal_audio_update();
    assert(!s_audio.headphones_inserted && !s_evp.live_hp_monitor);

    // 7. Quiet whisper auto-normalization in BOTH Review and EVP Lab without mutating source PCM!
    tab5_audio_set_volume(204);
    constexpr uint32_t WhisperCount = 4096;
    std::vector<int16_t> whisper(WhisperCount);
    for (uint32_t i = 0; i < WhisperCount; ++i) {
        const int16_t v = static_cast<int16_t>(((i & 16) ? 1 : -1) * 900);
        whisper[i] = v;
    }
    const std::vector<int16_t> whisperOrig = whisper;
    assert(tab5_audio_play_clip(whisper.data(), WhisperCount));
    play();
    assert(whisper == whisperOrig);
    int32_t revWhisperPeak = 0;
    for (int16_t s : M5.Speaker.output) {
        const int32_t a = std::abs(static_cast<int32_t>(s));
        assert(a <= audio_gain::kLimiterMaxInt16);
        if (a > revWhisperPeak) revWhisperPeak = a;
    }
    assert(revWhisperPeak >= 6000); // Quiet whisper boosted generously in Review!

    // EVP Lab playback (1x, 0.5x, Reverse) normalizes whisper without mutating s_evp_pcm!
    memcpy(s_evp_pcm, whisper.data(), WhisperCount * sizeof(int16_t));
    s_evp_clip_len = WhisperCount;
    s_evp.has_clip = true;
    for (tab5_evp_mode_t mode : {TAB5_EVP_PLAY_NORMAL, TAB5_EVP_PLAY_HALF_SPEED, TAB5_EVP_PLAY_REVERSE}) {
        M5.Speaker.output.clear();
        bool mic = true, spk = false;
        run_evp_playback_job(mode, &mic, &spk);
        assert(mic && !spk && s_evp.mode == TAB5_EVP_IDLE);
        assert(M5.Speaker.lastVol == 204);
        assert(memcmp(s_evp_pcm, whisperOrig.data(), WhisperCount * sizeof(int16_t)) == 0);
        int32_t evpPeak = 0;
        for (int16_t s : M5.Speaker.output) {
            const int32_t a = std::abs(static_cast<int32_t>(s));
            assert(a <= audio_gain::kLimiterMaxInt16);
            if (a > evpPeak) evpPeak = a;
        }
        assert(evpPeak >= 6000);
    }

    // 7b. Live mid-playback volume changes (including mute=0 and max=255) work smoothly
    //     in BOTH Review clip playback and EVP Lab playback without interrupting the clip!
    s_evp.has_clip = true;
    s_evp_clip_len = 1234;
    s_evp_pcm[0] = 42;
    tab5_audio_set_volume(204);
    volChangeAt = now + 180;
    volChangeTarget = 255;
    assert(tab5_audio_play_clip(data.data(), ModeCount)); // 375 ms clip
    play();
    assert(volChangeAt == 0 && M5.Speaker.lastVol == 255 && tab5_audio_get_volume() == 255);

    volChangeAt = now + 120;
    volChangeTarget = 0; // Mute mid-clip!
    assert(tab5_audio_play_clip(data.data(), ModeCount));
    play();
    assert(volChangeAt == 0 && M5.Speaker.lastVol == 0 && tab5_audio_get_volume() == 0);

    // Live mid-playback volume change during EVP Lab playback (0 -> 230 mid-clip!)
    memcpy(s_evp_pcm, whisper.data(), WhisperCount * sizeof(int16_t));
    s_evp_clip_len = WhisperCount; // 256 ms @ 1x
    s_evp.has_clip = true;
    volChangeAt = now + 80;
    volChangeTarget = 230;
    {
        bool mic = true, spk = false;
        run_evp_playback_job(TAB5_EVP_PLAY_NORMAL, &mic, &spk);
        assert(mic && !spk && s_evp.mode == TAB5_EVP_IDLE);
    }
    assert(volChangeAt == 0 && M5.Speaker.lastVol == 230 && tab5_audio_get_volume() == 230);

    // 8. Debounced NVS volume persistence: rapid taps coalesce and persist ONCE after >= 350 ms,
    //    and reload on next hal_audio_init() (including mute = 0)!
    nvsHasVolume = false;
    nvsSaveCount = 0;
    s_persisted_volume = 204;
    tab5_audio_set_volume(179);
    now += 100;
    maybe_flush_persisted_volume();
    assert(nvsSaveCount == 0);
    tab5_audio_set_volume(153);
    now += 200;
    maybe_flush_persisted_volume();
    assert(nvsSaveCount == 0); // Still within 350 ms of last tap!
    tab5_audio_set_volume(128);
    now += 349;
    maybe_flush_persisted_volume();
    assert(nvsSaveCount == 0);
    now += 1;
    maybe_flush_persisted_volume();
    assert(nvsSaveCount == 1 && nvsHasVolume && nvsStoredVolume == 128);
    // Calling flush again does not rewrite unchanged volume.
    now += 500;
    maybe_flush_persisted_volume();
    assert(nvsSaveCount == 1);

    // Re-init restores persisted volume (128), and mute (0) also persists cleanly!
    free(s_evp_pcm);
    free(s_evp_latest_pcm);
    hal_audio_init();
    assert(tab5_audio_get_volume() == 128 && s_audio.volume == 128);
    tab5_audio_set_volume(0);
    now += 400;
    maybe_flush_persisted_volume();
    assert(nvsSaveCount == 2 && nvsStoredVolume == 0);
    free(s_evp_pcm);
    free(s_evp_latest_pcm);
    hal_audio_init();
    assert(tab5_audio_get_volume() == 0 && s_audio.volume == 0);

    // Restore 80% (204) and preserve s_evp markers before queue-preemption check.
    tab5_audio_set_volume(204);
    s_evp.has_clip = true;
    s_evp_clip_len = 1234;
    s_evp_pcm[0] = 42;

    // A tone can be in the queue when Review requests playback.
    const int before = M5.Speaker.clipsStarted;
    toneFirst = true;
    assert(tab5_audio_play_clip(data.data(), 256));
    try {
        audio_worker_task(nullptr);
    } catch (const QueueEmpty&) {
        assert(!tab5_audio_clip_playing() && !tab5_audio_clip_failed());
        assert(M5.Speaker.clipsStarted == before + 1);
    }
    // Verify speaker SFX volume scales cleanly to 112 at 80% (204).
    assert(compute_output_volume(false) == 112);
    assert(compute_output_volume(true) == 204);

    // 9. Sliced playback: invalid bounds rejected cleanly without touching state.
    assert(!tab5_audio_play_clip_slice(nullptr, 100, 0));
    assert(!tab5_audio_play_clip_slice(data.data(), 0, 0));
    assert(!tab5_audio_play_clip_slice(data.data(), REVIEW_CLIP_MAX_SAMPLES + 1, 0));
    assert(!tab5_audio_play_clip_slice(data.data(), 100, 100));
    assert(!tab5_audio_play_clip_slice(data.data(), 100, 101));
    capturing = true;
    assert(!tab5_audio_play_clip_slice(data.data(), 100, 10));
    capturing = false;
    assert(!tab5_audio_clip_playing() && !tab5_audio_clip_failed());

    // 10. Sliced playback computes clipGain over the ENTIRE clip so seeking to a quiet tail
    //     matches the exact same per-sample loudness as playing from sample 0!
    constexpr uint32_t SliceClipLen = 16000;
    std::vector<int16_t> loudHeadQuietTail(SliceClipLen, 0);
    for (uint32_t i = 0; i < SliceClipLen; ++i) {
        const int16_t amp = (i < 8000) ? 16000 : 800; // Loud first half, quiet second half!
        loudHeadQuietTail[i] = static_cast<int16_t>(((i & 16) ? 1 : -1) * amp);
    }
    const std::vector<int16_t> sliceClipSnap = loudHeadQuietTail;
    const float fullGain = audio_gain::computeClipPlaybackGain(loudHeadQuietTail.data(), SliceClipLen);
    const float tailOnlyGain = audio_gain::computeClipPlaybackGain(loudHeadQuietTail.data() + 8000, 8000);
    assert(tailOnlyGain > fullGain * 3.0f); // Proves tail-only normalization WOULD jump loudly!

    // Full playback from sample 0:
    assert(tab5_audio_play_clip_slice(loudHeadQuietTail.data(), SliceClipLen, 0));
    play();
    const std::vector<int16_t> fullOut = M5.Speaker.output;
    assert(fullOut.size() == SliceClipLen);

    // Sliced playback starting halfway into the quiet tail (sample 10000):
    constexpr uint32_t startOff = 10000;
    assert(tab5_audio_play_clip_slice(loudHeadQuietTail.data(), SliceClipLen, startOff));
    loudHeadQuietTail[startOff] = 0; // Caller mutation after return must not affect worker copy!
    play();
    loudHeadQuietTail[startOff] = sliceClipSnap[startOff];
    assert(loudHeadQuietTail == sliceClipSnap);
    assert(M5.Speaker.output.size() == SliceClipLen - startOff);
    for (uint32_t i = 0; i < SliceClipLen - startOff; ++i) {
        assert(M5.Speaker.output[i] == fullOut[startOff + i]);
    }

    // 1-sample tail boundary slice (start_sample == full_count - 1) works cleanly!
    assert(tab5_audio_play_clip_slice(loudHeadQuietTail.data(), SliceClipLen, SliceClipLen - 1));
    play();
    assert(M5.Speaker.output.size() == 1 && M5.Speaker.output[0] == fullOut[SliceClipLen - 1]);

    // Live mid-playback volume update during sliced playback!
    tab5_audio_set_volume(204);
    volChangeAt = now + 100;
    volChangeTarget = 255;
    assert(tab5_audio_play_clip_slice(loudHeadQuietTail.data(), SliceClipLen, 8000)); // 500 ms tail
    play();
    assert(volChangeAt == 0 && M5.Speaker.lastVol == 255 && tab5_audio_get_volume() == 255);
    tab5_audio_set_volume(204);

    // 11. Motion sound ON/OFF NVS persistence (default ON, save OFF, reload OFF, save ON, reload ON,
    //     and capture::active() defers NVS write until capture ends!).
    assert(tab5_audio_get_motion_sound() == true);
    assert(nvsMotionSoundSaveCount == 0);
    tab5_audio_set_motion_sound(false);
    assert(tab5_audio_get_motion_sound() == false);
    capturing = true;
    maybe_flush_persisted_motion_sound();
    assert(nvsMotionSoundSaveCount == 0); // Deferred during active capture!
    capturing = false;
    maybe_flush_persisted_motion_sound();
    assert(nvsMotionSoundSaveCount == 1 && nvsHasMotionSound && nvsStoredMotionSound == false);
    // Repeated flush with unchanged value does not rewrite NVS.
    maybe_flush_persisted_motion_sound();
    assert(nvsMotionSoundSaveCount == 1);

    // Re-init reloads OFF from NVS!
    free(s_evp_pcm);
    free(s_evp_latest_pcm);
    hal_audio_init();
    assert(tab5_audio_get_motion_sound() == false);

    // Toggle back ON, flush, re-init reloads ON!
    tab5_audio_set_motion_sound(true);
    maybe_flush_persisted_motion_sound();
    assert(nvsMotionSoundSaveCount == 2 && nvsStoredMotionSound == true);
    free(s_evp_pcm);
    free(s_evp_latest_pcm);
    hal_audio_init();
    assert(tab5_audio_get_motion_sound() == true);

    free(s_evp_pcm);
    free(s_evp_latest_pcm);
    puts("Review audio checks passed");
}
