#include "tab5_hal.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static uint32_t now, stopAt, captureAt;
static bool capturing, outOfMemory, queueFull;
static uint32_t millis() { return now; }
static void vTaskDelay(unsigned ms) {
    now += ms;
    if (stopAt && now >= stopAt) tab5_audio_stop_clip();
    if (captureAt && now >= captureAt) capturing = true;
}

struct AudioDevice {
    struct Config { int task_pinned_core, task_priority; };
    Config config() { return {}; }
    void config(Config) {}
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

    // 1. Play full 10-second (> 5s) clip at 1x normal speed; verify exact samples & timing!
    std::vector<int16_t> expected = data;
    assert(tab5_audio_play_clip(data.data(), LongCount));
    assert(!tab5_audio_play_clip(data.data(), LongCount));
    tab5_audio_play_tone(440, 40);
    tab5_evp_start_record(5);
    tab5_evp_play(TAB5_EVP_PLAY_NORMAL);
    data[0] = 0; // Caller mutation after return must not affect worker's PSRAM copy!
    assert(!now && !M5.Speaker.clipsStarted);
    play();
    assert(now >= 10000 && now < 10200 && M5.Speaker.clipsStarted == 1);
    assert(M5.Speaker.output == expected);
    data[0] = 123;

    // 2. Verify 0.5x half-speed (2x linear-interpolated slow-mo) on multi-chunk clip (6000 samples -> 12000 samples)!
    constexpr uint32_t ModeCount = 6000;
    uint32_t t0 = now;
    assert(tab5_audio_play_clip_mode(data.data(), ModeCount, TAB5_EVP_PLAY_HALF_SPEED));
    play();
    assert(M5.Speaker.output.size() == ModeCount * 2);
    for (uint32_t i = 0; i < ModeCount; ++i) {
        const int16_t s0 = data[i];
        const int16_t s1 = (i + 1 < ModeCount) ? data[i + 1] : s0;
        assert(M5.Speaker.output[i * 2] == s0);
        assert(M5.Speaker.output[i * 2 + 1] == int16_t((int32_t(s0) + int32_t(s1)) >> 1));
    }
    assert(now - t0 >= 750 && now - t0 < 850);

    // 3. Verify Reverse sample-accurate backwards playback on multi-chunk clip (6000 samples)!
    t0 = now;
    assert(tab5_audio_play_clip_mode(data.data(), ModeCount, TAB5_EVP_PLAY_REVERSE));
    play();
    assert(M5.Speaker.output.size() == ModeCount);
    for (uint32_t i = 0; i < ModeCount; ++i) {
        assert(M5.Speaker.output[i] == data[ModeCount - 1 - i]);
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
    // and apply 185 normal / 245 boosted headphone volume without inflating mic_db!
    M5.hpInserted = true;
    now += 300;
    hal_audio_update();
    assert(s_audio.headphones_inserted && !M5.ampPin && !M5.In_I2C.spkBit);
    M5.sawAmpOnDuringPlay = false;
    assert(tab5_audio_play_clip(data.data(), 256));
    play();
    assert(!M5.sawAmpOnDuringPlay && !M5.ampPin && !M5.In_I2C.spkBit && M5.Speaker.lastVol == 185);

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
    assert(!M5.sawAmpOnDuringPlay && M5.Speaker.lastVol == 245);

    // Unplugging headphones must auto-reset live_hp_monitor to false.
    M5.hpInserted = false;
    now += 300;
    hal_audio_update();
    assert(!s_audio.headphones_inserted && !s_evp.live_hp_monitor);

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
    free(s_evp_pcm);
    free(s_evp_latest_pcm);
    puts("Review audio checks passed");
}
