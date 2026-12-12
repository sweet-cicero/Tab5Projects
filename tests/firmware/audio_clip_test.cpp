#include "tab5_hal.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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
    uint32_t until = 0;
    const int16_t* data = nullptr;
    size_t count = 0;
    void stop() { until = 0; }
    void end() {
        // The worker must keep the samples until the speaker exits.
        if (data) assert(data[0] == 123 && data[count - 1] == -321);
        data = nullptr;
        AudioDevice::end();
    }
    void tone(float, unsigned, int, bool) {}
    void setVolume(uint8_t) {}
    size_t isPlaying(int = 0) { return now < until; }
    bool playRaw(const int16_t* pcm, size_t n, unsigned rate, bool stereo, unsigned repeat, int, bool) {
        assert(!capturing && running && rate == 16000 && repeat == 1 && !stereo);
        if (reject) return false;
        ++plays;
        data = pcm;
        count = n;
        until = stall ? UINT32_MAX : now + n * 1000 / rate;
        return true;
    }
};
struct {
    MicStub Mic;
    SpeakerStub Speaker;
    bool digitalRead(int) { return false; }
    auto& getIOExpander(int) { return *this; }
} M5;
struct {
    void println(const char*) {}
    void printf(const char*, ...) {}
} Serial;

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
const tab5_rtc_time_t* tab5_rtc_get_time() { return nullptr; }
const tab5_storage_state_t* tab5_storage_get_state() { return nullptr; }
Tab5ScreenId ui_get_active_screen() { return TAB5_SCREEN_TRACE; }
namespace capture {
bool active() { return capturing; }
void microphone(const int16_t*, uint32_t) {}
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
    int16_t data[80000] = {123};
    data[79999] = -321;
    assert(!tab5_audio_play_clip(nullptr, 10));
    assert(!tab5_audio_play_clip(data, 0));
    assert(!tab5_audio_play_clip(data, 80001));
    capturing = true;
    assert(!tab5_audio_play_clip(data, 80000));
    capturing = false;
    s_evp.mode = TAB5_EVP_RECORDING;
    assert(!tab5_audio_play_clip(data, 80000));
    s_evp.mode = TAB5_EVP_IDLE;
    queueFull = true;
    assert(!tab5_audio_play_clip(data, 80000) && !tab5_audio_clip_playing());
    queueFull = false;
    outOfMemory = true;
    assert(!tab5_audio_play_clip(data, 80000) && !tab5_audio_clip_playing());
    outOfMemory = false;

    assert(tab5_audio_play_clip(data, 80000));
    assert(!tab5_audio_play_clip(data, 80000));
    tab5_audio_play_tone(440, 40);
    tab5_evp_start_record(5);
    tab5_evp_play(TAB5_EVP_PLAY_NORMAL);
    data[0] = 0;
    assert(!now && !M5.Speaker.plays);
    play();
    assert(now >= 5000 && now < 5100 && M5.Speaker.plays == 1);
    data[0] = 123;
    assert(tab5_audio_play_clip(data, 80000));
    tab5_audio_stop_clip();
    play();
    assert(M5.Speaker.plays == 1);
    stopAt = now + 100;
    assert(tab5_audio_play_clip(data, 80000));
    play();
    assert(now < stopAt + 20 && M5.Speaker.plays == 2);
    stopAt = 0;
    captureAt = now + 50;
    assert(tab5_audio_play_clip(data, 80000));
    play();
    assert(capturing && now < captureAt + 20 && M5.Speaker.plays == 3);
    captureAt = 0;
    capturing = false;
    M5.Speaker.available = false;
    assert(tab5_audio_play_clip(data, 80000));
    play(true);
    M5.Speaker.available = true;
    M5.Speaker.reject = true;
    assert(tab5_audio_play_clip(data, 80000));
    play(true);
    M5.Speaker.reject = false;
    M5.Speaker.stall = true;
    assert(tab5_audio_play_clip(data, 80000));
    play(true);
    M5.Speaker.stall = false;
    data[255] = -321;
    assert(tab5_audio_play_clip(data, 256));
    play();

    // A tone can be in the queue when Review requests playback.
    const int before = M5.Speaker.plays;
    toneFirst = true;
    assert(tab5_audio_play_clip(data, 256));
    try {
        audio_worker_task(nullptr);
    } catch (const QueueEmpty&) {
        assert(!tab5_audio_clip_playing() && !tab5_audio_clip_failed());
        assert(M5.Speaker.plays == before + 1);
    }
    free(s_evp_pcm);
    puts("Review audio checks passed");
}
