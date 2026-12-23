/**
 * @file hal_audio.cpp
 * @brief M5Stack Tab5 Ghost-Hunter Audio & EVP HAL (Core 0):
 *  - ES7210 Dual-Mic Stereo Capture, Dual-Mic Left/Right Sound Origin Compass (lr_balance -1..+1),
 *    128-Point Radix-2 FFT -> 32 Spectrum Bands (for 60 FPS EVP Frequency Waterfall), dB Anomaly Delta
 *  - Real 16 kHz 16-bit PSRAM EVP Recorder (up to 8s), Timestamped MicroSD RIFF/WAVE (.WAV) Auto-Save,
 *    Saved /sdcard/EVP_*.WAV Clip Browser, and Live 1x, 0.5x Half-Speed, and Sample-Accurate Reverse Playback
 *  - True 3.5mm Headphone Speaker Mute (PI4IOE1 P1 NS4150B SPK_EN off on PI4IOE1 P7 HP_DET) & Headphone Boost
 *  - Non-blocking Core-0 Ghost Audio Synth: Accelerated Geiger Clicks, Haunted Music-Box Chime Melody,
 *    Ovilus/Spirit-Box FM Radio-Sweep Static Bursts, and Hallway Laser Tripwire Breach Klaxon
 */

#include "hal_internal.h"
#include "tab5_audio_gain.h"
#include "tab5_capture.h"
#include "tab5_accessories.h"
#include "tab5_fft.h"
#include "tab5_usb_transfer.h"
#include "ui_common.h"
#include <Arduino.h>
#ifdef ARDUINO
#include <Preferences.h>
#endif
#include <algorithm>
#include <atomic>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <esp_heap_caps.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static constexpr uint32_t EVP_SAMPLE_RATE         = 16000u;
static constexpr uint32_t EVP_MAX_SEC             = 8u;
static constexpr uint32_t EVP_MAX_SAMPLES         = EVP_SAMPLE_RATE * EVP_MAX_SEC; /* 128,000 samples = 256 KB PSRAM */
static constexpr uint32_t REVIEW_CLIP_MAX_SAMPLES = EVP_SAMPLE_RATE * 600u;        /* 10 min @ 16 kHz = 9.6M samples */
static constexpr int      REC_BLOCK_FRAMES        = 512;  /* 32 ms stereo DMA block */
static constexpr int      PLAY_CHUNK_LEN          = 1024; /* 64 ms mono playback block */
static constexpr int      REVIEW_CHUNK_LEN        = 4096; /* 256 ms Review clip double-buffer block */
static constexpr int      EVP_MAX_SAVED_LIST      = 64;
static constexpr uint8_t  PI4IOE1_I2C_ADDR        = 0x43u;
static constexpr uint32_t VOLUME_SAVE_DEBOUNCE_MS = 350u;
#ifdef ARDUINO
static constexpr char     AUDIO_NVS_NAMESPACE[]   = "ghosttrap";
static constexpr char     AUDIO_NVS_KEY[]         = "audio1";
static constexpr char     MOTION_SOUND_NVS_KEY[]  = "msnd1";
#endif

// PlatformIO links the mono samples from generate_boot_audio.js into flash.
extern const int16_t boot_pcm[] asm("_binary_src_hal_boot_pcm_start");
extern const int16_t boot_pcm_end[] asm("_binary_src_hal_boot_pcm_end");

typedef enum {
    ACMD_TONE = 0,
    ACMD_SFX,
    ACMD_GEIGER,
    ACMD_MUSIC_BOX,
    ACMD_SPIRIT_SWEEP,
    ACMD_TRIPWIRE_ALARM,
    ACMD_EVP_RECORD,
    ACMD_EVP_PLAY,
    ACMD_EVP_STOP,
    ACMD_EVP_LOAD_SAVED,
    ACMD_REVIEW_CLIP
} audio_cmd_type_t;

typedef struct {
    audio_cmd_type_t type;
    uint16_t         freq_hz;
    uint16_t         duration_ms;
    uint8_t          level;
    int16_t          saved_index;
    tab5_sfx_t       sfx;
    tab5_evp_mode_t  evp_mode;
    int16_t*         samples;
    uint32_t         count;
    float            clip_gain;
} audio_cmd_t;

static tab5_audio_state_t s_audio;
static tab5_evp_state_t   s_evp;
static QueueHandle_t      s_audio_queue = nullptr;

enum class ClipState { Idle, Playing, Stopping, Failed };
static std::atomic<uint32_t> s_clip_started_ms{0};
static std::atomic<ClipState> s_clip_state{ClipState::Idle};

static int16_t*           s_evp_pcm         = nullptr; /* PSRAM active 16 kHz mono playback/record buffer */
static uint32_t           s_evp_clip_len    = 0;
static int16_t*           s_evp_latest_pcm  = nullptr; /* PSRAM latest in-session recording (-1) */
static uint32_t           s_evp_latest_len  = 0;
static char               s_evp_latest_name[40];

static char               s_saved_evp_names[EVP_MAX_SAVED_LIST][40];
static int                s_saved_evp_count = 0;
static int                s_selected_evp_idx = -1;
static portMUX_TYPE       s_evp_mux         = portMUX_INITIALIZER_UNLOCKED;

static int16_t            s_rec_pp[2][REC_BLOCK_FRAMES * 2];
static int16_t            s_play_pp[2][PLAY_CHUNK_LEN];
static int16_t            s_review_pp[2][REVIEW_CHUNK_LEN];
static int16_t            s_synth_pp[2][2560];
static float              s_hann_win[TAB5_AUDIO_WAVEFORM_SAMPLES];

static std::atomic<uint8_t>  s_target_volume{audio_gain::kDefaultUserVolume};
static std::atomic<bool>     s_volume_dirty{false};
static std::atomic<bool>     s_volume_save_pending{false};
static std::atomic<uint32_t> s_volume_changed_ms{0};
static uint8_t               s_persisted_volume = audio_gain::kDefaultUserVolume;
static std::atomic<bool>     s_motion_sound_enabled{true};
static std::atomic<bool>     s_motion_sound_save_pending{false};
static bool                  s_persisted_motion_sound = true;
static volatile bool      s_evp_abort        = false;
static volatile bool      s_geiger_queued    = false;
static volatile bool      s_spk_hw_active    = false;
static uint32_t           s_last_clap_ms     = 0;
static uint32_t           s_clap_hold_until  = 0;
static uint32_t           s_last_hp_poll_ms  = 0;
static float              s_ambient_db_base  = 33.0f;
static uint32_t           s_prng_state       = 0xA57F1337u;

static bool audio_cancelled(void) {
    return s_evp_abort || capture::silenceAudio();
}

static inline int16_t clamp_i16(int32_t v) {
    if (v >  32767) return  32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static inline float next_white_noise(void) {
    uint32_t x = s_prng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_prng_state = x;
    return ((float)(int32_t)(x & 0xFFFFu) - 32768.0f) / 32768.0f;
}

static uint8_t load_persisted_volume(void) {
#ifdef ARDUINO
    Preferences prefs;
    if (prefs.begin(AUDIO_NVS_NAMESPACE, true)) {
        const uint8_t saved = prefs.getUChar(AUDIO_NVS_KEY, audio_gain::kDefaultUserVolume);
        prefs.end();
        return saved;
    }
#elif defined(TAB5_AUDIO_TEST_NVS)
    uint8_t saved = audio_gain::kDefaultUserVolume;
    if (tab5_test_nvs_load_volume(&saved)) return saved;
#endif
    return audio_gain::kDefaultUserVolume;
}

static void save_persisted_volume(uint8_t vol) {
#ifdef ARDUINO
    Preferences prefs;
    if (prefs.begin(AUDIO_NVS_NAMESPACE, false)) {
        prefs.putUChar(AUDIO_NVS_KEY, vol);
        prefs.end();
    }
#elif defined(TAB5_AUDIO_TEST_NVS)
    tab5_test_nvs_save_volume(vol);
#else
    (void)vol;
#endif
}

static bool load_persisted_motion_sound(void) {
#ifdef ARDUINO
    Preferences prefs;
    if (prefs.begin(AUDIO_NVS_NAMESPACE, true)) {
        const uint8_t saved = prefs.getUChar(MOTION_SOUND_NVS_KEY, 1u);
        prefs.end();
        return saved != 0u;
    }
#elif defined(TAB5_AUDIO_TEST_NVS)
    bool saved = true;
    if (tab5_test_nvs_load_motion_sound(&saved)) return saved;
#endif
    return true;
}

static void save_persisted_motion_sound(bool enabled) {
#ifdef ARDUINO
    Preferences prefs;
    if (prefs.begin(AUDIO_NVS_NAMESPACE, false)) {
        prefs.putUChar(MOTION_SOUND_NVS_KEY, enabled ? 1u : 0u);
        prefs.end();
    }
#elif defined(TAB5_AUDIO_TEST_NVS)
    tab5_test_nvs_save_motion_sound(enabled);
#else
    (void)enabled;
#endif
}

static void maybe_flush_persisted_motion_sound(void) {
    if (capture::active()) return;
    if (!s_motion_sound_save_pending.exchange(false)) return;
    const bool enabled = s_motion_sound_enabled.load();
    if (enabled != s_persisted_motion_sound) {
        save_persisted_motion_sound(enabled);
        s_persisted_motion_sound = enabled;
    }
}

static void maybe_flush_persisted_volume(void) {
    if (capture::active() || !s_volume_save_pending.load()) return;
    const uint32_t changed_ms = s_volume_changed_ms.load();
    if (static_cast<int32_t>(millis() - changed_ms) < static_cast<int32_t>(VOLUME_SAVE_DEBOUNCE_MS)) return;
    const uint8_t vol = s_target_volume.load();
    if (s_volume_changed_ms.load() != changed_ms) return;
    s_volume_save_pending.store(false);
    if (s_volume_changed_ms.load() != changed_ms) {
        s_volume_save_pending.store(true);
        return;
    }
    if (vol != s_persisted_volume) {
        save_persisted_volume(vol);
        s_persisted_volume = vol;
    }
}

static uint8_t compute_output_volume(bool clip_playback) {
    return audio_gain::computeSpeakerVolume(
        s_target_volume.load(),
        s_audio.headphones_inserted,
        s_evp.live_hp_monitor,
        clip_playback);
}

/* Gate PI4IOE1 P1 (NS4150B 1W speaker amp SPK_EN) OFF whenever 3.5mm headphones (PI4IOE1 P7) are inserted.
 * Caller MUST hold hal_i2c_lock(). Synchronizes both M5.getIOExpander(0) shadow state and 0x43 reg 0x05 bit 1. */
static void apply_speaker_amp_gate_locked(bool spk_running) {
    const bool hp = M5.getIOExpander(0).digitalRead(7);
    s_audio.headphones_inserted = hp;
    if (!hp && s_evp.live_hp_monitor) {
        s_evp.live_hp_monitor = false;
        s_volume_dirty.store(true);
    }
    const bool amp_on = spk_running && !hp;
    M5.getIOExpander(0).digitalWrite(1, amp_on);
    if (amp_on) {
        M5.In_I2C.bitOn(PI4IOE1_I2C_ADDR, 0x05, 0b00000010, 400000);
    } else {
        M5.In_I2C.bitOff(PI4IOE1_I2C_ADDR, 0x05, 0b00000010, 400000);
    }
    s_audio.speaker_amp_enabled = amp_on;
}

static void apply_pending_volume_if_dirty(bool spk_running, bool clip_playback) {
    if (s_volume_dirty.exchange(false)) {
        s_audio.volume = s_target_volume.load();
        if (spk_running) {
            hal_i2c_lock();
            apply_speaker_amp_gate_locked(true);
            M5.Speaker.setVolume(compute_output_volume(clip_playback));
            hal_i2c_unlock();
        }
    }
    maybe_flush_persisted_volume();
    maybe_flush_persisted_motion_sound();
}

static void compute_spectrum_and_levels(const int16_t mono[TAB5_AUDIO_WAVEFORM_SAMPLES], bool is_mic_input) {
    float re[TAB5_AUDIO_WAVEFORM_SAMPLES];
    float im[TAB5_AUDIO_WAVEFORM_SAMPLES];

    int32_t mean_acc = 0;
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        mean_acc += mono[i];
    }
    float dc = (float)mean_acc / (float)TAB5_AUDIO_WAVEFORM_SAMPLES;

    float sum_sq = 0.0f;
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        float centered = ((float)mono[i] - dc) / 32768.0f;
        sum_sq += centered * centered;
        re[i] = centered * s_hann_win[i];
        im[i] = 0.0f;
    }

    float rms  = sqrtf(sum_sq / (float)TAB5_AUDIO_WAVEFORM_SAMPLES);
    float norm = sqrtf(rms * 6.5f);
    if (norm > 1.0f) norm = 1.0f;
    s_audio.mic_level_norm = s_audio.mic_level_norm * 0.60f + norm * 0.40f;

    float db = 28.0f + 20.0f * log10f(rms * 195.0f + 1.0f);
    if (db < 28.0f) db = 28.0f;
    if (db > 99.0f) db = 99.0f;
    s_audio.mic_db = s_audio.mic_db * 0.68f + db * 0.32f;

    if (is_mic_input) {
        if (s_audio.mic_db < s_ambient_db_base + 3.0f) {
            s_ambient_db_base = s_ambient_db_base * 0.98f + s_audio.mic_db * 0.02f;
        } else {
            s_ambient_db_base = s_ambient_db_base * 0.996f + s_audio.mic_db * 0.004f;
        }
        float delta = s_audio.mic_db - s_ambient_db_base;
        if (delta < 0.0f) delta = 0.0f;
        s_evp.anomaly_db_delta = s_evp.anomaly_db_delta * 0.65f + delta * 0.35f;
    }

    uint32_t now = millis();
    if (is_mic_input && rms > 0.13f && !s_audio.playing_tone && (now - s_last_clap_ms) > 260u) {
        s_audio.clap_count++;
        s_last_clap_ms    = now;
        s_clap_hold_until = now + 240u;
    }
    s_audio.clap_detected = (now < s_clap_hold_until);

    fft128_radix2(re, im);
    if (is_mic_input && capture::active()) {
        int peak = 1;
        for (int i = 2; i < 64; ++i) {
            if (re[i] * re[i] + im[i] * im[i] > re[peak] * re[peak] + im[peak] * im[peak]) peak = i;
        }
        // capture::microphone() owns SoundRise during active Capture so LOG.CSV matches Capture's true trigger rise.
        capture::measure({{capture::Balance, 100 * s_evp.lr_balance},
                          {capture::ToneHz, rms > 0.0001f ? float(125 * peak) : 0.f}});
    }

    for (int b = 0; b < TAB5_AUDIO_FFT_BANDS; ++b) {
        int b0 = 1 + b * 2;
        int b1 = b0 + 1;
        if (b1 >= 64) b1 = 63;

        float m0 = sqrtf(re[b0] * re[b0] + im[b0] * im[b0]);
        float m1 = sqrtf(re[b1] * re[b1] + im[b1] * im[b1]);
        float gain = 0.17f + 0.013f * (float)b;
        float val  = (m0 + m1) * gain;
        if (val > 1.0f) val = 1.0f;

        float smoothed = s_audio.fft_bands[b] * 0.48f + val * 0.52f;
        s_audio.fft_bands[b] = smoothed;

        if (smoothed >= s_audio.fft_peaks[b]) {
            s_audio.fft_peaks[b] = smoothed;
        } else {
            s_audio.fft_peaks[b] -= 0.025f;
            if (s_audio.fft_peaks[b] < 0.0f) s_audio.fft_peaks[b] = 0.0f;
        }
    }
}

/* Analyze ES7210 interleaved stereo block -> L/R Sound Origin Compass + 128-pt waveform & FFT.
 * Never scales mic_db by live_hp_monitor so PKE & Sound Rise remain 100% honest! */
static void ingest_stereo_mic_frames(const int16_t* stereo_interleaved, int frames) {
    if (!stereo_interleaved || frames <= 0) return;
    capture::microphone(stereo_interleaved, frames);

    int64_t sum_l = 0, sum_r = 0;
    for (int i = 0; i < frames; ++i) {
        sum_l += stereo_interleaved[i * 2 + 0];
        sum_r += stereo_interleaved[i * 2 + 1];
    }
    float dc_l = (float)sum_l / (float)frames;
    float dc_r = (float)sum_r / (float)frames;

    float sq_l = 0.0f, sq_r = 0.0f;
    for (int i = 0; i < frames; ++i) {
        float fl = ((float)stereo_interleaved[i * 2 + 0] - dc_l) / 32768.0f;
        float fr = ((float)stereo_interleaved[i * 2 + 1] - dc_r) / 32768.0f;
        sq_l += fl * fl;
        sq_r += fr * fr;
    }
    float rms_l = sqrtf(sq_l / (float)frames);
    float rms_r = sqrtf(sq_r / (float)frames);
    float tot   = rms_l + rms_r;

    if (tot > 0.0045f) {
        float raw_bal = ((rms_r - rms_l) / (tot + 0.0004f)) * 2.6f;
        if (raw_bal < -1.0f) raw_bal = -1.0f;
        if (raw_bal >  1.0f) raw_bal =  1.0f;
        s_evp.lr_balance = s_evp.lr_balance * 0.70f + raw_bal * 0.30f;
    } else {
        s_evp.lr_balance *= 0.93f;
    }

    int start = (frames >= TAB5_AUDIO_WAVEFORM_SAMPLES) ? (frames - TAB5_AUDIO_WAVEFORM_SAMPLES) : 0;
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        int idx = (start + i) < frames ? (start + i) : (frames - 1);
        int16_t cl = stereo_interleaved[idx * 2 + 0];
        int16_t cr = stereo_interleaved[idx * 2 + 1];
        s_audio.waveform_left[i]  = cl;
        s_audio.waveform_right[i] = cr;
        s_audio.waveform_mono[i]  = (int16_t)(((int32_t)cl + (int32_t)cr) >> 1);
    }
    compute_spectrum_and_levels(s_audio.waveform_mono, true);
}

static void feed_mono_visualizer(const int16_t* mono_samples, int count) {
    if (!mono_samples || count <= 0) return;
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        int16_t s = mono_samples[(i < count) ? i : (count - 1)];
        s_audio.waveform_left[i]  = s;
        s_audio.waveform_right[i] = s;
        s_audio.waveform_mono[i]  = s;
    }
    compute_spectrum_and_levels(s_audio.waveform_mono, false);
}

static void synthesize_visual_tone(uint16_t freq_hz, float phase_rad) {
    float step = 2.0f * (float)M_PI * (float)freq_hz / (float)EVP_SAMPLE_RATE;
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        float ph = phase_rad + step * (float)i;
        int16_t s = (int16_t)(sinf(ph) * 14500.0f);
        s_audio.waveform_left[i]  = s;
        s_audio.waveform_right[i] = (int16_t)(cosf(ph) * 14500.0f);
        s_audio.waveform_mono[i]  = s;
    }
    compute_spectrum_and_levels(s_audio.waveform_mono, false);
}

static void ensure_mic_stopped(bool* io_mic_running) {
    if (*io_mic_running) {
        uint32_t t0 = millis();
        while (M5.Mic.isRecording() && (millis() - t0) < 80u) {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        hal_i2c_lock();
        M5.Mic.end();
        hal_i2c_unlock();
        *io_mic_running = false;
    }
}

static void ensure_speaker_started(bool* io_spk_running, bool* io_mic_running, bool clip_playback = false) {
    ensure_mic_stopped(io_mic_running);
    if (!*io_spk_running) {
        hal_i2c_lock();
        bool ok = M5.Speaker.begin();
        s_audio.speaker_available = ok;
        if (ok) {
            *io_spk_running = true;
            s_spk_hw_active = true;
            apply_speaker_amp_gate_locked(true);
            M5.Speaker.setVolume(compute_output_volume(clip_playback));
        } else {
            s_spk_hw_active = false;
            apply_speaker_amp_gate_locked(false);
        }
        hal_i2c_unlock();
    } else {
        hal_i2c_lock();
        apply_speaker_amp_gate_locked(true);
        M5.Speaker.setVolume(compute_output_volume(clip_playback));
        hal_i2c_unlock();
    }
}

static void ensure_speaker_stopped(bool* io_spk_running) {
    if (*io_spk_running) {
        uint32_t t0 = millis();
        while (M5.Speaker.isPlaying() && !audio_cancelled() && (millis() - t0) < 120u) {
            vTaskDelay(pdMS_TO_TICKS(3));
        }
        hal_i2c_lock();
        s_spk_hw_active = false;
        apply_speaker_amp_gate_locked(false);
        M5.Speaker.stop();
        M5.Speaker.end();
        hal_i2c_unlock();
        // Give the idle task time to release the old I2S stack before Mic.begin().
        vTaskDelay(2);
        *io_spk_running             = false;
        s_audio.playing_tone        = false;
        s_audio.current_tone_hz     = 0;
        s_audio.speaker_amp_enabled = false;
    }
}

static void ensure_mic_started(bool* io_mic_running, bool* io_spk_running) {
    ensure_speaker_stopped(io_spk_running);
    if (!*io_mic_running) {
        hal_i2c_lock();
        M5.Mic.setSampleRate(EVP_SAMPLE_RATE);
        bool ok = M5.Mic.begin();
        hal_i2c_unlock();
        *io_mic_running = ok;
        s_audio.mic_available = ok;
    }
}

static void play_step_blocking(uint16_t freq_hz, uint16_t dur_ms, float* io_phase) {
    if (audio_cancelled()) return;
    if (freq_hz == 0 || dur_ms == 0) {
        vTaskDelay(pdMS_TO_TICKS(dur_ms > 0 ? dur_ms : 5));
        return;
    }
    s_audio.current_tone_hz = freq_hz;
    M5.Speaker.tone((float)freq_hz, dur_ms, 0, true);
    uint32_t start = millis();
    while ((millis() - start) < dur_ms) {
        if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) {
            return;
        }
        *io_phase += 0.45f;
        synthesize_visual_tone(freq_hz, *io_phase);
        vTaskDelay(pdMS_TO_TICKS(14));
    }
}

static void execute_sfx(tab5_sfx_t sfx, float* io_phase) {
    switch (sfx) {
        case TAB5_SFX_LASER: {
            const uint16_t freqs[] = {1680, 1420, 1180, 960, 760, 580, 420, 310};
            for (size_t i = 0; i < sizeof(freqs) / sizeof(freqs[0]); ++i) {
                play_step_blocking(freqs[i], 24, io_phase);
                if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_ROBOT: {
            const uint16_t notes[] = {523, 784, 659, 1047, 587, 880};
            for (size_t i = 0; i < sizeof(notes) / sizeof(notes[0]); ++i) {
                play_step_blocking(notes[i], 48, io_phase);
                if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_POWERUP: {
            const size_t count = boot_pcm_end - boot_pcm;
            if (count != 3 * 24000 || !M5.Speaker.playRaw(boot_pcm, count, 24000, false, 1, 0, true)) {
                Serial.println("[TAB5-AUDIO] Cannot play the boot sound.");
                break;
            }
            const uint32_t start = millis();
            // The speaker can release the PCM buffer while DMA still holds the last samples.
            while (!audio_cancelled() && millis() - start < 3000u) {
                apply_pending_volume_if_dirty(true, false);
                vTaskDelay(pdMS_TO_TICKS(4));
            }
            break;
        }
        case TAB5_SFX_SIREN: {
            for (int c = 0; c < 3; ++c) {
                play_step_blocking(660, 85, io_phase);
                if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) break;
                play_step_blocking(988, 85, io_phase);
                if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_SHUTTER:
            play_step_blocking(1900, 16, io_phase);
            play_step_blocking(1100, 22, io_phase);
            break;
        case TAB5_SFX_CLICK:
        default:
            play_step_blocking(1250, 14, io_phase);
            break;
    }
}

/* Crisp high-voltage Geiger-Muller tube tick (scaled by K-II level 1..5) */
static void play_geiger_click_pcm(uint8_t level_1_5, int buf_slot) {
    if (level_1_5 < 1) level_1_5 = 1;
    if (level_1_5 > 5) level_1_5 = 5;
    const int len = 112; /* 7 ms @ 16 kHz */
    int16_t* out = s_synth_pp[buf_slot & 1];
    float freq = 2250.0f + 360.0f * (float)level_1_5;
    float amp  = 13500.0f + 3600.0f * (float)level_1_5;

    for (int i = 0; i < len; ++i) {
        float env  = expf(-(float)i * 0.055f);
        float ring = sinf(2.0f * (float)M_PI * freq * (float)i / (float)EVP_SAMPLE_RATE);
        float snap = (i < 8) ? ((i & 1) ? 1.0f : -1.0f) : (next_white_noise() * 0.35f);
        out[i] = clamp_i16((int32_t)((ring * 0.65f + snap * 0.55f) * amp * env));
    }
    s_audio.current_tone_hz = (uint16_t)freq;
    M5.Speaker.playRaw(out, len, EVP_SAMPLE_RATE, false, 1, 0, true);
    vTaskDelay(pdMS_TO_TICKS(8));
}

/* Ovilus / SB7 Spirit-Box FM Radio-Sweep Static + Heterodyne Whistle Burst (~150 ms) */
static void play_spirit_sweep_pcm(void) {
    const int len = 2400; /* 150 ms @ 16 kHz */
    int16_t* out = s_synth_pp[0];
    float bp = 0.0f;
    float phase = 0.0f;
    float start_f = 680.0f + (float)((s_prng_state >> 4) % 1200u);
    float end_f   = 1850.0f - (float)((s_prng_state >> 11) % 1100u);

    for (int i = 0; i < len; ++i) {
        float t = (float)i / (float)len;
        float env = (t < 0.08f) ? (t / 0.08f) : ((t > 0.86f) ? ((1.0f - t) / 0.14f) : 1.0f);
        float wn = next_white_noise();
        bp = bp * 0.72f + wn * 0.28f;
        float hiss = (wn - bp) * 14500.0f;
        float f_cur = start_f + (end_f - start_f) * t;
        phase += 2.0f * (float)M_PI * f_cur / (float)EVP_SAMPLE_RATE;
        float whistle = sinf(phase) * 7200.0f * (0.4f + 0.6f * sinf(t * 18.0f));
        out[i] = clamp_i16((int32_t)((hiss + whistle) * env));
    }
    s_audio.current_tone_hz = (uint16_t)((start_f + end_f) * 0.5f);
    feed_mono_visualizer(out + 400, TAB5_AUDIO_WAVEFORM_SAMPLES);
    M5.Speaker.playRaw(out, len, EVP_SAMPLE_RATE, false, 1, 0, true);
    uint32_t t0 = millis();
    while (M5.Speaker.isPlaying() && (millis() - t0) < 170u) {
        if (audio_cancelled()) break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* Eerie Haunted Music-Box Plucked Tine Melody (8 minor-key crystalline bell chimes) */
static void play_haunted_music_box_pcm(void) {
    /* E minor / harmonic minor haunted music-box motif: E6, G6, F#6, B5, E6, C7, B6, E6 */
    static const uint16_t kMelodyHz[8] = { 1319, 1568, 1480, 988, 1319, 2093, 1976, 1319 };
    static const uint16_t kDurMs[8]    = {  155,  155,  165, 190,  155,  175,  185,  240 };

    for (int n = 0; n < 8; ++n) {
        if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) break;
        int len = ((int)kDurMs[n] * (int)EVP_SAMPLE_RATE) / 1000;
        if (len > 2560) len = 2560;
        int16_t* out = s_synth_pp[n & 1];
        float f1 = (float)kMelodyHz[n];
        float f2 = f1 * 2.0f;
        float f3 = f1 * 3.015f; /* Slight inharmonic metallic music-box comb overtone */

        for (int i = 0; i < len; ++i) {
            float env1 = expf(-(float)i * 0.00145f);
            float env3 = expf(-(float)i * 0.0045f);
            float att  = (i < 32) ? ((float)i / 32.0f) : 1.0f;
            float w = 2.0f * (float)M_PI * (float)i / (float)EVP_SAMPLE_RATE;
            float s = (sinf(f1 * w) * 0.68f * env1) +
                      (sinf(f2 * w) * 0.20f * env1) +
                      (sinf(f3 * w) * 0.24f * env3);
            out[i] = clamp_i16((int32_t)(s * 23000.0f * att));
        }

        s_audio.current_tone_hz = kMelodyHz[n];
        feed_mono_visualizer(out + 64, TAB5_AUDIO_WAVEFORM_SAMPLES);
        M5.Speaker.playRaw(out, len, EVP_SAMPLE_RATE, false, 1, 0, false);

        uint32_t t0 = millis();
        while ((millis() - t0) < (uint32_t)(kDurMs[n] - 8u)) {
            if (audio_cancelled() || uxQueueMessagesWaiting(s_audio_queue) > 0) return;
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

/* Urgent Hallway Laser Tripwire Breach Klaxon */
static void play_tripwire_alarm_pcm(void) {
    float phase = 0.0f;
    for (int p = 0; p < 4; ++p) {
        if (audio_cancelled()) break;
        play_step_blocking(1865, 65, &phase);
        if (audio_cancelled()) break;
        play_step_blocking(932,  65, &phase);
    }
}

static bool is_evp_wav_filename(const char* name) {
    if (!name) return false;
    const size_t len = strlen(name);
    if (len < 9 || len >= 40) return false;
    if (strncmp(name, "EVP_", 4) != 0 && strncmp(name, "evp_", 4) != 0) return false;
    const char* ext = name + len - 4;
    return ext[0] == '.' &&
           toupper((unsigned char)ext[1]) == 'W' &&
           toupper((unsigned char)ext[2]) == 'A' &&
           toupper((unsigned char)ext[3]) == 'V';
}

static void scan_saved_evp_clips_on_core0(void) {
    char found[EVP_MAX_SAVED_LIST][40];
    int count = 0;
    uint32_t total_found = 0;

    DIR* dir = opendir("/sdcard");
    if (dir) {
        while (dirent* entry = readdir(dir)) {
            const char* nm = entry->d_name;
            if (!is_evp_wav_filename(nm)) continue;
            total_found++;
            /* Keep newest (lexicographically largest) filenames sorted descending */
            int pos = count;
            while (pos > 0 && strcmp(found[pos - 1], nm) < 0) {
                if (pos < EVP_MAX_SAVED_LIST) {
                    memcpy(found[pos], found[pos - 1], 40);
                }
                --pos;
            }
            if (pos < EVP_MAX_SAVED_LIST) {
                memset(found[pos], 0, 40);
                strncpy(found[pos], nm, 39);
            }
            if (count < EVP_MAX_SAVED_LIST) {
                ++count;
            }
        }
        closedir(dir);
    }

    portENTER_CRITICAL(&s_evp_mux);
    s_saved_evp_count = count;
    for (int i = 0; i < count; ++i) {
        memcpy(s_saved_evp_names[i], found[i], 40);
    }
    if (s_selected_evp_idx >= count) {
        s_selected_evp_idx = -1;
    }
    s_evp.saved_wav_count = total_found;
    portEXIT_CRITICAL(&s_evp_mux);
}

static bool load_evp_wav_into_psram_on_core0(int index) {
    if (!s_evp_pcm || capture::active()) return false;

    if (index < 0) {
        if (!s_evp_latest_pcm || s_evp_latest_len < 512u) return false;
        memcpy(s_evp_pcm, s_evp_latest_pcm, s_evp_latest_len * sizeof(int16_t));
        s_evp_clip_len     = s_evp_latest_len;
        s_evp.has_clip     = true;
        s_evp.progress_0_1 = 1.0f;
        portENTER_CRITICAL(&s_evp_mux);
        s_selected_evp_idx = -1;
        memcpy(s_evp.last_wav_name, s_evp_latest_name, sizeof(s_evp.last_wav_name));
        portEXIT_CRITICAL(&s_evp_mux);
        feed_mono_visualizer(s_evp_pcm, (int)std::min<uint32_t>(s_evp_clip_len, TAB5_AUDIO_WAVEFORM_SAMPLES));
        return true;
    }

    char name[40] = {};
    portENTER_CRITICAL(&s_evp_mux);
    if (index >= 0 && index < s_saved_evp_count) {
        memcpy(name, s_saved_evp_names[index], sizeof(name));
    }
    portEXIT_CRITICAL(&s_evp_mux);
    if (!name[0]) return false;

    char path[56];
    snprintf(path, sizeof(path), "/sdcard/%s", name);
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        if (errno != ENOENT) hal_storage_mark_unmounted();
        return false;
    }

    uint8_t riff[12];
    if (read(fd, riff, 12) != 12 || memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        close(fd);
        return false;
    }

    uint16_t audio_fmt = 0, channels = 0, bits_ps = 0;
    uint32_t srate = 0, data_bytes = 0;
    bool got_fmt = false, got_data = false;

    while (!got_data) {
        uint8_t chdr[8];
        if (read(fd, chdr, 8) != 8) break;
        uint32_t csz = 0;
        memcpy(&csz, chdr + 4, 4);
        if (memcmp(chdr, "fmt ", 4) == 0 && csz >= 16u && csz <= 256u) {
            uint8_t fmt[16];
            if (read(fd, fmt, 16) != 16) break;
            memcpy(&audio_fmt, fmt + 0, 2);
            memcpy(&channels,  fmt + 2, 2);
            memcpy(&srate,     fmt + 4, 4);
            memcpy(&bits_ps,   fmt + 14, 2);
            if (csz > 16u && lseek(fd, (off_t)(csz - 16u + (csz & 1u)), SEEK_CUR) < 0) break;
            got_fmt = true;
        } else if (memcmp(chdr, "data", 4) == 0) {
            data_bytes = csz;
            got_data = true;
        } else {
            if (lseek(fd, (off_t)(csz + (csz & 1u)), SEEK_CUR) < 0) break;
        }
    }

    if (!got_fmt || !got_data || audio_fmt != 1u || (channels != 1u && channels != 2u) ||
        bits_ps != 16u || srate < 8000u || srate > 48000u || data_bytes < 1024u) {
        close(fd);
        return false;
    }

    uint32_t loaded = 0;
    bool io_ok = true;
    if (channels == 1u && srate == EVP_SAMPLE_RATE) {
        uint32_t want_samples = data_bytes / sizeof(int16_t);
        if (want_samples > EVP_MAX_SAMPLES) want_samples = EVP_MAX_SAMPLES;
        uint32_t want_bytes = want_samples * sizeof(int16_t);
        uint8_t* dst = (uint8_t*)s_evp_pcm;
        uint32_t got_bytes = 0;
        while (got_bytes < want_bytes && !capture::active()) {
            uint32_t chunk = std::min<uint32_t>(4096u, want_bytes - got_bytes);
            ssize_t r = read(fd, dst + got_bytes, chunk);
            if (r <= 0) {
                io_ok = (r == 0);
                break;
            }
            got_bytes += (uint32_t)r;
        }
        loaded = got_bytes / sizeof(int16_t);
    } else {
        int16_t frame_buf[512];
        const uint32_t frame_bytes = channels * sizeof(int16_t);
        uint32_t frames_left = data_bytes / frame_bytes;
        uint64_t src_index = 0;
        while (frames_left > 0 && loaded < EVP_MAX_SAMPLES && !capture::active()) {
            uint32_t batch = std::min<uint32_t>(256u, frames_left);
            ssize_t r = read(fd, frame_buf, batch * frame_bytes);
            if (r <= 0) {
                io_ok = (r == 0);
                break;
            }
            uint32_t got_frames = (uint32_t)r / frame_bytes;
            frames_left -= got_frames;
            for (uint32_t i = 0; i < got_frames && loaded < EVP_MAX_SAMPLES; ++i) {
                int16_t mono = (channels == 2u)
                    ? (int16_t)(((int32_t)frame_buf[i * 2] + frame_buf[i * 2 + 1]) >> 1)
                    : frame_buf[i];
                uint64_t next_out = ((src_index + 1u) * EVP_SAMPLE_RATE) / srate;
                while (loaded < next_out && loaded < EVP_MAX_SAMPLES) {
                    s_evp_pcm[loaded++] = mono;
                }
                ++src_index;
            }
        }
    }
    close(fd);

    if (!io_ok) {
        hal_storage_mark_unmounted();
        return false;
    }
    if (loaded < 512u) return false;

    s_evp_clip_len     = loaded;
    s_evp.has_clip     = true;
    s_evp.progress_0_1 = 1.0f;
    portENTER_CRITICAL(&s_evp_mux);
    s_selected_evp_idx = index;
    strncpy(s_evp.last_wav_name, name, sizeof(s_evp.last_wav_name) - 1);
    s_evp.last_wav_name[sizeof(s_evp.last_wav_name) - 1] = '\0';
    portEXIT_CRITICAL(&s_evp_mux);
    feed_mono_visualizer(s_evp_pcm, (int)std::min<uint32_t>(loaded, TAB5_AUDIO_WAVEFORM_SAMPLES));
    return true;
}

void hal_evp_on_sd_mounted(void) {
    scan_saved_evp_clips_on_core0();
    int count = 0;
    portENTER_CRITICAL(&s_evp_mux);
    count = s_saved_evp_count;
    portEXIT_CRITICAL(&s_evp_mux);

    if (!s_evp.has_clip && count > 0 && s_audio_queue && !capture::active()) {
        audio_cmd_t cmd = {};
        cmd.type = ACMD_EVP_LOAD_SAVED;
        cmd.saved_index = 0;
        xQueueSend(s_audio_queue, &cmd, 0);
    }
}

void hal_evp_on_sd_unmounted(void) {
    portENTER_CRITICAL(&s_evp_mux);
    s_saved_evp_count = 0;
    s_evp.saved_wav_count = 0;
    if (s_selected_evp_idx >= 0) {
        s_selected_evp_idx = -1;
    }
    portEXIT_CRITICAL(&s_evp_mux);
}

/* Save recorded 16 kHz 16-bit mono EVP clip as standard RIFF/WAVE (.WAV) on MicroSD */
static void save_evp_wav_if_sd_mounted(uint32_t num_samples) {
    strcpy(s_evp.last_wav_name, "RAM:");
    strcpy(s_evp_latest_name, "RAM:");
    const tab5_storage_state_t* st = tab5_storage_get_state();
    if (!st || !st->sd_mounted || !s_evp_pcm || num_samples == 0) return;

    struct EvpSdGuard {
        EvpSdGuard()  { hal_storage_io_lock(); }
        ~EvpSdGuard() { hal_storage_io_unlock(); }
    } sd_guard;

    const tab5_rtc_time_t* rtc = tab5_rtc_get_time();
    char base_name[36];
    char sd_path[48];
    static uint32_t next_clip = 1;
    int fd = -1;
    if (rtc && rtc->available) {
        snprintf(base_name, sizeof(base_name), "EVP_%04u%02u%02u_%02u%02u%02u.WAV",
                 (unsigned)rtc->year, (unsigned)rtc->month, (unsigned)rtc->day,
                 (unsigned)rtc->hour, (unsigned)rtc->minute, (unsigned)rtc->second);
        snprintf(sd_path, sizeof(sd_path), "/sdcard/%s", base_name);
        fd = open(sd_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd < 0 && errno != EEXIST) {
            hal_storage_mark_unmounted();
            return;
        }
    }

    // A clock reset or an unavailable clock must not cause a file overwrite.
    while (fd < 0) {
        if (capture::active()) return;
        snprintf(base_name, sizeof(base_name), "EVP_CLIP_%03u.WAV", (unsigned)next_clip++);
        snprintf(sd_path, sizeof(sd_path), "/sdcard/%s", base_name);
        fd = open(sd_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd < 0 && errno != EEXIST) {
            hal_storage_mark_unmounted();
            return;
        }
    }

    uint32_t data_bytes = num_samples * sizeof(int16_t);
    uint32_t riff_size  = 36u + data_bytes;
    uint32_t fmt_size   = 16u;
    uint16_t audio_fmt  = 1u; /* PCM */
    uint16_t channels   = 1u;
    uint32_t srate      = EVP_SAMPLE_RATE;
    uint32_t byte_rate  = EVP_SAMPLE_RATE * sizeof(int16_t);
    uint16_t block_al   = sizeof(int16_t);
    uint16_t bits_ps    = 16u;

    uint8_t hdr[44];
    memcpy(&hdr[0],  "RIFF", 4);
    memcpy(&hdr[4],  &riff_size, 4);
    memcpy(&hdr[8],  "WAVEfmt ", 8);
    memcpy(&hdr[16], &fmt_size, 4);
    memcpy(&hdr[20], &audio_fmt, 2);
    memcpy(&hdr[22], &channels, 2);
    memcpy(&hdr[24], &srate, 4);
    memcpy(&hdr[28], &byte_rate, 4);
    memcpy(&hdr[32], &block_al, 2);
    memcpy(&hdr[34], &bits_ps, 2);
    memcpy(&hdr[36], "data", 4);
    memcpy(&hdr[40], &data_bytes, 4);
    bool ok = write(fd, hdr, sizeof(hdr)) == sizeof(hdr);

    const uint8_t* raw_bytes = (const uint8_t*)s_evp_pcm;
    uint32_t written = 0;
    while (ok && written < data_bytes) {
        uint32_t chunk = (data_bytes - written > 4096u) ? 4096u : (data_bytes - written);
        ok = !capture::active() && write(fd, raw_bytes + written, chunk) == (ssize_t)chunk;
        written += chunk;
        if ((written & 0x3FFFu) == 0u) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
    ok = ok && fsync(fd) == 0;
    if (close(fd) != 0 || !ok) {
        unlink(sd_path);
        if (!capture::active()) hal_storage_mark_unmounted();
        return;
    }

    strncpy(s_evp.last_wav_name, base_name, sizeof(s_evp.last_wav_name) - 1);
    s_evp.last_wav_name[sizeof(s_evp.last_wav_name) - 1] = '\0';
    memcpy(s_evp_latest_name, s_evp.last_wav_name, sizeof(s_evp_latest_name));
    scan_saved_evp_clips_on_core0();
    hal_storage_notify_snapshot();
    if (!tab5_usb_diag_muted()) {
        tab5_usb_tx_lock();
        if (!tab5_usb_diag_muted()) {
            Serial.printf("[TAB5-EVP] Saved %u-sample WAV to /sdcard/%s\n", (unsigned)num_samples, base_name);
        }
        tab5_usb_tx_unlock();
    }
}

// A second request keeps the ES7210 stream continuous while the worker reads the first block.
// A target of zero selects live monitoring and the optional capture log.
static uint32_t stream_microphone(bool* io_mic_running, uint32_t target_samples) {
    const bool manual = target_samples != 0;
    const int frames = manual ? REC_BLOCK_FRAMES : 256;
    uint32_t written = 0;
    int slot = 0;
    if (!M5.Mic.record(s_rec_pp[slot], frames * 2, EVP_SAMPLE_RATE, true)) {
        ensure_mic_stopped(io_mic_running);
        s_audio.mic_available = false;
        return 0;
    }

    for (;;) {
        const bool save_due = !capture::active() && (
            s_motion_sound_save_pending.load() ||
            (s_volume_save_pending.load() &&
             (static_cast<int32_t>(millis() - s_volume_changed_ms.load()) >=
              static_cast<int32_t>(VOLUME_SAVE_DEBOUNCE_MS))));
        const bool more = manual ? (!audio_cancelled() && written + frames < target_samples)
                                 : (!s_volume_dirty.load() && !save_due && uxQueueMessagesWaiting(s_audio_queue) == 0);
        const bool queued = more && M5.Mic.record(s_rec_pp[slot ^ 1], frames * 2, EVP_SAMPLE_RATE, true);
        const uint32_t started = millis();
        while (M5.Mic.isRecording() > (queued ? 1u : 0u)) {
            if (millis() - started >= 100u) {
                // Never pass a partial block to the capture log or the recorder.
                ensure_mic_stopped(io_mic_running);
                s_audio.mic_available = false;
                return written;
            }
            vTaskDelay(pdMS_TO_TICKS(2));
        }

        int16_t* src = s_rec_pp[slot];
        if (!manual && capture::active()) accessories::audioInput(src, frames);
        ingest_stereo_mic_frames(src, frames);
        if (manual && !capture::active()) {
            uint32_t count = target_samples - written;
            if (count > (uint32_t)frames) count = frames;
            for (uint32_t i = 0; i < count; ++i) {
                const int32_t mono = ((int32_t)src[i * 2] + src[i * 2 + 1]) >> 1;
                s_evp_pcm[written + i] = clamp_i16((mono * 640) >> 8);
            }
            written += count;
            s_evp.progress_0_1 = (float)written / (float)target_samples;
        }
        if (!queued) break;
        slot ^= 1;
    }
    return written;
}

static void run_evp_record_job(uint16_t duration_sec, bool* io_mic_running, bool* io_spk_running) {
    if (!s_evp_pcm || capture::active()) return;
    if (duration_sec < 1) duration_sec = 5;
    if (duration_sec > EVP_MAX_SEC) duration_sec = EVP_MAX_SEC;

    ensure_mic_started(io_mic_running, io_spk_running);
    if (!*io_mic_running) return;

    s_evp_abort = false;
    s_evp.mode = TAB5_EVP_RECORDING;
    s_evp.has_clip = false;
    s_evp_clip_len = 0;
    s_evp.progress_0_1 = 0.0f;
    const uint32_t written = stream_microphone(io_mic_running, duration_sec * EVP_SAMPLE_RATE);
    if (written >= 1600u && !capture::active()) {
        s_evp_clip_len = written;
        if (s_evp_latest_pcm) {
            memcpy(s_evp_latest_pcm, s_evp_pcm, written * sizeof(int16_t));
            s_evp_latest_len = written;
        }
        portENTER_CRITICAL(&s_evp_mux);
        s_selected_evp_idx = -1;
        portEXIT_CRITICAL(&s_evp_mux);
        s_evp.has_clip = true;
        s_evp.progress_0_1 = 1.0f;
        save_evp_wav_if_sd_mounted(written);
    }
    s_evp.mode = TAB5_EVP_IDLE;
}

/* Core-0 Live EVP Playback (1x Normal, 0.5x Eerie Half-Speed, or Sample-Reversed!) */
static void run_evp_playback_job(tab5_evp_mode_t play_mode, bool* io_mic_running, bool* io_spk_running) {
    if (capture::active() || !s_evp_pcm || !s_evp.has_clip || s_evp_clip_len < 512u) {
        s_evp.mode = TAB5_EVP_IDLE;
        return;
    }

    ensure_speaker_started(io_spk_running, io_mic_running, true);
    if (!*io_spk_running) {
        s_evp.mode = TAB5_EVP_IDLE;
        return;
    }

    s_evp_abort          = false;
    s_evp.mode           = play_mode;
    s_evp.progress_0_1   = 0.0f;
    s_audio.playing_tone = true;

    const uint32_t total = s_evp_clip_len;
    const float clip_gain = audio_gain::computeClipPlaybackGain(s_evp_pcm, total);
    uint32_t src_pos = 0;
    int slot = 0;

    while (src_pos < total && !audio_cancelled()) {
        apply_pending_volume_if_dirty(true, true);
        // Channel 0 can hold both buffers. Wait until the speaker releases the older buffer.
        const uint32_t started = millis();
        while (M5.Speaker.isPlaying(0) > 1 && !audio_cancelled()) {
            apply_pending_volume_if_dirty(true, true);
            if (millis() - started >= 140u) s_evp_abort = true;
            vTaskDelay(pdMS_TO_TICKS(3));
        }
        if (audio_cancelled()) break;
        int16_t* out = s_play_pp[slot & 1];
        int out_samples = 0;

        if (play_mode == TAB5_EVP_PLAY_HALF_SPEED) {
            /* 0.5x Eerie Half-Speed: 2x linear interpolation played cleanly at 16 kHz */
            uint32_t step_in = PLAY_CHUNK_LEN / 2;
            if (src_pos + step_in > total) step_in = total - src_pos;
            for (uint32_t i = 0; i < step_in; ++i) {
                int16_t s0 = s_evp_pcm[src_pos + i];
                int16_t s1 = (src_pos + i + 1u < total) ? s_evp_pcm[src_pos + i + 1u] : s0;
                out[i * 2 + 0] = s0;
                out[i * 2 + 1] = (int16_t)(((int32_t)s0 + (int32_t)s1) >> 1);
            }
            out_samples = (int)(step_in * 2u);
            src_pos += step_in;
        } else if (play_mode == TAB5_EVP_PLAY_REVERSE) {
            /* Sample-accurate Reversed EVP audio! */
            uint32_t step_in = PLAY_CHUNK_LEN;
            if (src_pos + step_in > total) step_in = total - src_pos;
            for (uint32_t i = 0; i < step_in; ++i) {
                out[i] = s_evp_pcm[total - 1u - (src_pos + i)];
            }
            out_samples = (int)step_in;
            src_pos += step_in;
        } else {
            /* 1.0x Normal EVP playback */
            uint32_t step_in = PLAY_CHUNK_LEN;
            if (src_pos + step_in > total) step_in = total - src_pos;
            memcpy(out, s_evp_pcm + src_pos, step_in * sizeof(int16_t));
            out_samples = (int)step_in;
            src_pos += step_in;
        }

        if (out_samples <= 0) break;

        if (audio_cancelled()) break;
        audio_gain::processClipBlock(out, out, static_cast<size_t>(out_samples), clip_gain);
        M5.Speaker.playRaw(out, (size_t)out_samples, EVP_SAMPLE_RATE, false, 1, 0, false);
        feed_mono_visualizer(out, out_samples);
        s_evp.progress_0_1 = (float)src_pos / (float)total;
        slot ^= 1;
        vTaskDelay(pdMS_TO_TICKS(6));
    }

    if (audio_cancelled()) {
        hal_i2c_lock();
        M5.Speaker.stop();
        hal_i2c_unlock();
    } else {
        uint32_t drain_t0 = millis();
        while (M5.Speaker.isPlaying() && !audio_cancelled() && (millis() - drain_t0) < 140u) {
            apply_pending_volume_if_dirty(true, true);
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        s_evp.progress_0_1 = 1.0f;
    }

    ensure_speaker_stopped(io_spk_running);
    ensure_mic_started(io_mic_running, io_spk_running);
    s_evp.mode = TAB5_EVP_IDLE;
}

static bool clip_cancelled() {
    return s_clip_state.load() == ClipState::Stopping || capture::active();
}

// Keep the Review clip separate from the last EVP recording. Only the audio
// worker changes the I2S direction or releases the samples after playback.
static void run_review_clip(const audio_cmd_t& cmd, bool* mic_running, bool* spk_running) {
    bool failed = false;
    if (!clip_cancelled()) {
        ensure_speaker_started(spk_running, mic_running, true);
        failed = !*spk_running;
    }
    if (*spk_running && !clip_cancelled()) {
        s_audio.playing_tone = true;
        const tab5_evp_mode_t play_mode = cmd.evp_mode;
        const uint32_t total = cmd.count;
        const float clip_gain = (cmd.clip_gain >= audio_gain::kClipMinGain)
            ? cmd.clip_gain
            : audio_gain::computeClipPlaybackGain(cmd.samples, total);
        uint32_t src_pos = 0;
        int slot = 0;
        int last_out_samples = 0;

        while (src_pos < total && !failed && !clip_cancelled()) {
            apply_pending_volume_if_dirty(true, true);
            const uint32_t wait_t0 = millis();
            while (M5.Speaker.isPlaying(0) > 1 && !clip_cancelled()) {
                apply_pending_volume_if_dirty(true, true);
                if (millis() - wait_t0 >= 550u) {
                    failed = true;
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(4));
            }
            if (failed || clip_cancelled()) break;

            int16_t* out = s_review_pp[slot & 1];
            int out_samples = 0;
            if (play_mode == TAB5_EVP_PLAY_HALF_SPEED) {
                /* 0.5x Half-Speed: 2x linear interpolation played at 16 kHz */
                uint32_t step_in = REVIEW_CHUNK_LEN / 2;
                if (src_pos + step_in > total) step_in = total - src_pos;
                for (uint32_t i = 0; i < step_in; ++i) {
                    const int16_t s0 = cmd.samples[src_pos + i];
                    const int16_t s1 = (src_pos + i + 1u < total) ? cmd.samples[src_pos + i + 1u] : s0;
                    out[i * 2 + 0] = s0;
                    out[i * 2 + 1] = (int16_t)(((int32_t)s0 + (int32_t)s1) >> 1);
                }
                out_samples = (int)(step_in * 2u);
                src_pos += step_in;
            } else if (play_mode == TAB5_EVP_PLAY_REVERSE) {
                /* Sample-accurate Reverse playback */
                uint32_t step_in = REVIEW_CHUNK_LEN;
                if (src_pos + step_in > total) step_in = total - src_pos;
                for (uint32_t i = 0; i < step_in; ++i) {
                    out[i] = cmd.samples[total - 1u - (src_pos + i)];
                }
                out_samples = (int)step_in;
                src_pos += step_in;
            } else {
                /* 1.0x Normal playback */
                uint32_t step_in = REVIEW_CHUNK_LEN;
                if (src_pos + step_in > total) step_in = total - src_pos;
                memcpy(out, cmd.samples + src_pos, step_in * sizeof(int16_t));
                out_samples = (int)step_in;
                src_pos += step_in;
            }
            if (out_samples <= 0 || clip_cancelled()) break;

            audio_gain::processClipBlock(out, out, static_cast<size_t>(out_samples), clip_gain);
            if (!M5.Speaker.playRaw(out, (size_t)out_samples, EVP_SAMPLE_RATE, false, 1, 0, slot == 0)) {
                failed = true;
                break;
            }
            if (!slot) s_clip_started_ms.store(millis());
            feed_mono_visualizer(out, out_samples);
            last_out_samples = out_samples;
            ++slot;
        }

        if (!failed && !clip_cancelled() && slot > 0) {
            const uint32_t drain_t0 = millis();
            const uint32_t max_queued_samples = (slot == 1)
                ? (uint32_t)last_out_samples
                : (uint32_t)(REVIEW_CHUNK_LEN + last_out_samples);
            const uint32_t tail_ms = (max_queued_samples * 1000u + EVP_SAMPLE_RATE - 1) / EVP_SAMPLE_RATE;
            while (!clip_cancelled()) {
                apply_pending_volume_if_dirty(true, true);
                const uint32_t elapsed = millis() - drain_t0;
                if (!M5.Speaker.isPlaying()) {
                    // The speaker can release the slot before DMA clocks out the last ~16 ms block.
                    if (slot == 1 && elapsed < tail_ms + 20u) {
                        vTaskDelay(pdMS_TO_TICKS(5));
                        continue;
                    }
                    break;
                }
                if (elapsed >= tail_ms + 250u) {
                    failed = true;
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(5));
            }
            if (!failed && !clip_cancelled() && slot > 1) {
                for (int d = 0; d < 4 && !clip_cancelled(); ++d) {
                    vTaskDelay(pdMS_TO_TICKS(5));
                }
            }
        }
    }
    if (*spk_running && (failed || clip_cancelled())) {
        hal_i2c_lock();
        M5.Speaker.stop();
        hal_i2c_unlock();
    }
    ensure_mic_started(mic_running, spk_running);
    free(cmd.samples);
    s_clip_state.store(failed && !clip_cancelled() ? ClipState::Failed : ClipState::Idle);
}

static void audio_worker_task(void* arg) {
    (void)arg;
    bool mic_running = false;
    bool spk_running = false;
    float vis_phase  = 0.0f;
    int   geiger_pp  = 0;

    // Prepare the speaker during HAL startup. The first frame starts the boot sound.
    ensure_speaker_started(&spk_running, &mic_running, false);
    audio_cmd_t cmd;
    if (xQueuePeek(s_audio_queue, &cmd, pdMS_TO_TICKS(3000)) != pdTRUE) {
        ensure_mic_started(&mic_running, &spk_running);
    }

    while (true) {
        apply_pending_volume_if_dirty(spk_running, false);

        if (xQueueReceive(s_audio_queue, &cmd, 0) == pdTRUE) {
            if (cmd.type == ACMD_REVIEW_CLIP) {
                run_review_clip(cmd, &mic_running, &spk_running);
                continue;
            }
            if (capture::silenceAudio() || cmd.type == ACMD_EVP_STOP) {
                s_geiger_queued = false;
                s_evp_abort = false;
                s_evp.mode  = TAB5_EVP_IDLE;
                ensure_mic_started(&mic_running, &spk_running);
                vTaskDelay(pdMS_TO_TICKS(5));
                continue;
            }
            if (cmd.type == ACMD_EVP_LOAD_SAVED) {
                s_evp_abort = false;
                s_evp.mode  = TAB5_EVP_IDLE;
                load_evp_wav_into_psram_on_core0(cmd.saved_index);
                ensure_mic_started(&mic_running, &spk_running);
                continue;
            }
            if (cmd.type == ACMD_EVP_RECORD) {
                run_evp_record_job(cmd.duration_ms, &mic_running, &spk_running);
                ensure_mic_started(&mic_running, &spk_running);
                vTaskDelay(pdMS_TO_TICKS(5));
                continue;
            }
            if (cmd.type == ACMD_EVP_PLAY) {
                run_evp_playback_job(cmd.evp_mode, &mic_running, &spk_running);
                vTaskDelay(pdMS_TO_TICKS(5));
                continue;
            }

            /* Synth / Geiger / Music-Box / Spirit-Sweep / Tripwire commands */
            s_evp_abort = false;
            ensure_speaker_started(&spk_running, &mic_running, false);
            if (spk_running) {
                s_audio.playing_tone = true;
                do {
                    if (audio_cancelled()) break;
                    apply_pending_volume_if_dirty(true, false);
                    if (cmd.type == ACMD_GEIGER) {
                        s_geiger_queued = false;
                        play_geiger_click_pcm(cmd.level, geiger_pp++);
                    } else if (cmd.type == ACMD_SPIRIT_SWEEP) {
                        play_spirit_sweep_pcm();
                    } else if (cmd.type == ACMD_MUSIC_BOX) {
                        play_haunted_music_box_pcm();
                    } else if (cmd.type == ACMD_TRIPWIRE_ALARM) {
                        play_tripwire_alarm_pcm();
                    } else if (cmd.type == ACMD_SFX) {
                        execute_sfx(cmd.sfx, &vis_phase);
                    } else if (cmd.type == ACMD_TONE) {
                        play_step_blocking(cmd.freq_hz, cmd.duration_ms, &vis_phase);
                    }

                    /* If another command (e.g. rapid Geiger ticks) arrives within 140 ms outside EVP screen,
                     * keep ES8388 warm so consecutive Geiger clicks fire with zero I2C codec-switch latency! */
                    uint32_t hold_ms = (cmd.type == ACMD_GEIGER && (int)ui_get_active_screen() != 1) ? 140u : 18u;
                    if (audio_cancelled() || xQueuePeek(s_audio_queue, &cmd, pdMS_TO_TICKS(hold_ms)) != pdTRUE) {
                        break;
                    }
                    // Leave recording, clip loading, and playback requests in the queue.
                    if (cmd.type == ACMD_EVP_RECORD || cmd.type == ACMD_EVP_PLAY ||
                        cmd.type == ACMD_EVP_STOP || cmd.type == ACMD_EVP_LOAD_SAVED ||
                        cmd.type == ACMD_REVIEW_CLIP) break;
                    if (xQueueReceive(s_audio_queue, &cmd, 0) != pdTRUE) break;
                } while (true);

                ensure_speaker_stopped(&spk_running);
            }
            s_geiger_queued = false;
            ensure_mic_started(&mic_running, &spk_running);
        }

        if (!mic_running) ensure_mic_started(&mic_running, &spk_running);
        if (mic_running) stream_microphone(&mic_running, 0);
        if (!mic_running) vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void hal_audio_init(void) {
    // Keep I2S task creation and teardown on the audio worker core.
    auto microphone = M5.Mic.config();
    microphone.task_pinned_core = 0;
    microphone.task_priority = 3;
    M5.Mic.config(microphone);
    auto speaker = M5.Speaker.config();
    speaker.task_pinned_core = 0;
    speaker.task_priority = 3;
    speaker.magnification = audio_gain::kSpeakerMagnification;
    M5.Speaker.config(speaker);
    memset(&s_audio, 0, sizeof(s_audio));
    memset(&s_evp,   0, sizeof(s_evp));
    memset(s_saved_evp_names, 0, sizeof(s_saved_evp_names));
    memset(s_evp_latest_name, 0, sizeof(s_evp_latest_name));

    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        s_hann_win[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * (float)i / (float)(TAB5_AUDIO_WAVEFORM_SAMPLES - 1)));
    }

    s_evp_pcm = (int16_t*)heap_caps_malloc(EVP_MAX_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_evp_pcm) {
        memset(s_evp_pcm, 0, EVP_MAX_SAMPLES * sizeof(int16_t));
    }
    s_evp_latest_pcm = (int16_t*)heap_caps_malloc(EVP_MAX_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_evp_latest_pcm) {
        memset(s_evp_latest_pcm, 0, EVP_MAX_SAMPLES * sizeof(int16_t));
    }

    const uint8_t initial_vol = load_persisted_volume();
    s_target_volume.store(initial_vol);
    s_persisted_volume = initial_vol;
    s_volume_dirty.store(false);
    s_volume_save_pending.store(false);
    s_volume_changed_ms.store(0);
    const bool initial_motion_sound = load_persisted_motion_sound();
    s_motion_sound_enabled.store(initial_motion_sound);
    s_persisted_motion_sound = initial_motion_sound;
    s_motion_sound_save_pending.store(false);
    s_audio.volume            = initial_vol;
    s_audio.mic_db            = 32.0f;

    s_evp.mode            = TAB5_EVP_IDLE;
    s_evp.has_clip        = false;
    s_evp.live_hp_monitor = false;
    s_selected_evp_idx    = -1;
    strncpy(s_evp.last_wav_name, "Ready (5s 16kHz EVP)", sizeof(s_evp.last_wav_name) - 1);

    /* Check PI4IOE1 P7 (HP_DET: 1 = 3.5mm headphones inserted) and ensure SPK_EN starts gated */
    hal_i2c_lock();
    apply_speaker_amp_gate_locked(false);
    hal_i2c_unlock();

    s_audio_queue = xQueueCreate(16, sizeof(audio_cmd_t));
    if (!s_audio_queue ||
        xTaskCreatePinnedToCore(audio_worker_task, "tab5_audio", 8192, nullptr, 2, nullptr, 0) != pdPASS) {
        if (s_audio_queue) vQueueDelete(s_audio_queue);
        s_audio_queue = nullptr;
        s_audio.speaker_available = false;
        Serial.println("[TAB5-AUDIO] Cannot start the audio task.");
        return;
    }

    Serial.printf("[TAB5-AUDIO] ES7210 Dual-Mic EVP + ES8388 Ghost Synth started (vol=%u mag=%u 3.5mm HP=%s)\n",
                  (unsigned)initial_vol, (unsigned)audio_gain::kSpeakerMagnification,
                  s_audio.headphones_inserted ? "INSERTED" : "SPEAKER");
}

/* Called on Core 0 from input_poll_task under hal_i2c_lock() */
void hal_audio_update(void) {
    uint32_t now = millis();
    if ((now - s_last_hp_poll_ms) >= 250u) {
        s_last_hp_poll_ms = now;
        const bool prev_hp = s_audio.headphones_inserted;
        const bool hp = M5.getIOExpander(0).digitalRead(7);
        s_audio.headphones_inserted = hp;
        if (!hp && s_evp.live_hp_monitor) {
            s_evp.live_hp_monitor = false;
            s_volume_dirty.store(true);
        }
        if (hp != prev_hp) {
            apply_speaker_amp_gate_locked(s_spk_hw_active);
            s_volume_dirty.store(true);
        }
    }
}

extern "C" const tab5_audio_state_t* tab5_audio_get_state(void) {
    return &s_audio;
}

static bool play_clip_internal(const int16_t* full_samples, uint32_t full_count,
                               uint32_t start_sample, tab5_evp_mode_t mode) {
    if (!full_samples || !full_count || full_count > REVIEW_CLIP_MAX_SAMPLES ||
        start_sample >= full_count || !s_audio_queue ||
        capture::active() || s_evp.mode != TAB5_EVP_IDLE) {
        return false;
    }
    if (mode != TAB5_EVP_PLAY_NORMAL &&
        mode != TAB5_EVP_PLAY_HALF_SPEED &&
        mode != TAB5_EVP_PLAY_REVERSE) {
        return false;
    }
    ClipState state = s_clip_state.load();
    if (state == ClipState::Playing || state == ClipState::Stopping ||
        !s_clip_state.compare_exchange_strong(state, ClipState::Playing)) {
        return false;
    }

    const uint32_t slice_count = full_count - start_sample;
    const float clip_gain = (start_sample > 0u)
        ? audio_gain::computeClipPlaybackGain(full_samples, full_count)
        : 0.0f;

    audio_cmd_t cmd = {};
    s_clip_started_ms.store(0);
    cmd.type = ACMD_REVIEW_CLIP;
    cmd.evp_mode = mode;
    cmd.count = slice_count;
    cmd.clip_gain = clip_gain;
    const size_t bytes = static_cast<size_t>(slice_count) * sizeof(*full_samples);
    cmd.samples = static_cast<int16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (cmd.samples) {
        memcpy(cmd.samples, full_samples + start_sample, bytes);
        if (xQueueSend(s_audio_queue, &cmd, 0) == pdTRUE) return true;
        free(cmd.samples);
    }
    s_clip_state.store(ClipState::Failed);
    return false;
}

extern "C" bool tab5_audio_play_clip_mode(const int16_t* samples, uint32_t count, tab5_evp_mode_t mode) {
    return play_clip_internal(samples, count, 0u, mode);
}

extern "C" bool tab5_audio_play_clip(const int16_t* samples, uint32_t count) {
    return play_clip_internal(samples, count, 0u, TAB5_EVP_PLAY_NORMAL);
}

extern "C" bool tab5_audio_play_clip_slice(const int16_t* full_samples, uint32_t full_count, uint32_t start_sample) {
    return play_clip_internal(full_samples, full_count, start_sample, TAB5_EVP_PLAY_NORMAL);
}

extern "C" bool tab5_audio_get_motion_sound(void) {
    return s_motion_sound_enabled.load();
}

extern "C" void tab5_audio_set_motion_sound(bool enabled) {
    s_motion_sound_enabled.store(enabled);
    s_motion_sound_save_pending.store(true);
}

extern "C" void tab5_audio_stop_clip(void) {
    ClipState state = ClipState::Playing;
    s_clip_state.compare_exchange_strong(state, ClipState::Stopping);
}

extern "C" uint32_t tab5_audio_clip_elapsed_ms(void) {
    const uint32_t start = s_clip_started_ms.load();
    return start ? millis() - start : 0;
}

extern "C" bool tab5_audio_clip_playing(void) {
    const auto state = s_clip_state.load();
    return state == ClipState::Playing || state == ClipState::Stopping;
}

extern "C" bool tab5_audio_clip_failed(void) {
    return s_clip_state.load() == ClipState::Failed;
}

static bool audio_busy() {
    return !s_audio_queue || capture::silenceAudio() || tab5_audio_clip_playing();
}

extern "C" void tab5_audio_play_tone(uint16_t freq_hz, uint16_t duration_ms) {
    if (audio_busy() || freq_hz == 0 || duration_ms == 0) return;
    if (s_evp.mode == TAB5_EVP_RECORDING) return;
    if (duration_ms > 2500) duration_ms = 2500;
    audio_cmd_t cmd = {};
    cmd.type        = ACMD_TONE;
    cmd.freq_hz     = freq_hz;
    cmd.duration_ms = duration_ms;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_audio_play_sfx(tab5_sfx_t sfx) {
    if (audio_busy()) return;
    if (s_evp.mode == TAB5_EVP_RECORDING) return;
    audio_cmd_t cmd = {};
    cmd.type = ACMD_SFX;
    cmd.sfx  = sfx;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_audio_set_volume(uint8_t volume_0_255) {
    s_target_volume.store(volume_0_255);
    s_audio.volume = volume_0_255;
    s_volume_changed_ms.store(millis());
    s_volume_save_pending.store(true);
    s_volume_dirty.store(true);
}

extern "C" uint8_t tab5_audio_get_volume(void) {
    return s_target_volume.load();
}

extern "C" void tab5_audio_reset_claps(void) {
    s_audio.clap_count    = 0;
    s_audio.clap_detected = false;
}

/* ==========================================================================
 * EVP Recorder, Saved Clip Browser & Reverse / Half-Speed Playback C APIs
 * ========================================================================== */

extern "C" const tab5_evp_state_t* tab5_evp_get_state(void) {
    return &s_evp;
}

extern "C" void tab5_evp_start_record(uint16_t duration_sec) {
    if (audio_busy() || !s_evp_pcm) return;
    if (duration_sec < 1) duration_sec = 5;
    if (duration_sec > EVP_MAX_SEC) duration_sec = EVP_MAX_SEC;
    s_evp_abort = true;
    audio_cmd_t cmd = {};
    cmd.type        = ACMD_EVP_RECORD;
    cmd.duration_ms = duration_sec;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_evp_play(tab5_evp_mode_t play_mode) {
    if (audio_busy() || !s_evp.has_clip) return;
    if (play_mode != TAB5_EVP_PLAY_NORMAL &&
        play_mode != TAB5_EVP_PLAY_HALF_SPEED &&
        play_mode != TAB5_EVP_PLAY_REVERSE) {
        play_mode = TAB5_EVP_PLAY_NORMAL;
    }
    s_evp_abort = true;
    audio_cmd_t cmd = {};
    cmd.type     = ACMD_EVP_PLAY;
    cmd.evp_mode = play_mode;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_evp_stop(void) {
    if (!s_audio_queue) return;
    s_evp_abort = true;
    audio_cmd_t cmd = {};
    cmd.type = ACMD_EVP_STOP;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_evp_set_hp_monitor(bool enabled) {
    s_evp.live_hp_monitor = enabled && s_audio.headphones_inserted;
    s_volume_dirty.store(true);
}

extern "C" int tab5_evp_saved_count(void) {
    int count = 0;
    portENTER_CRITICAL(&s_evp_mux);
    count = s_saved_evp_count;
    portEXIT_CRITICAL(&s_evp_mux);
    return count;
}

extern "C" bool tab5_evp_saved_name(int index, char out_name[40]) {
    if (out_name) out_name[0] = '\0';
    if (!out_name || index < 0) return false;
    bool ok = false;
    portENTER_CRITICAL(&s_evp_mux);
    if (index < s_saved_evp_count) {
        memcpy(out_name, s_saved_evp_names[index], 40);
        ok = true;
    }
    portEXIT_CRITICAL(&s_evp_mux);
    return ok;
}

extern "C" int tab5_evp_selected_index(void) {
    int idx = -1;
    portENTER_CRITICAL(&s_evp_mux);
    idx = s_selected_evp_idx;
    portEXIT_CRITICAL(&s_evp_mux);
    return idx;
}

extern "C" bool tab5_evp_select_saved(int index) {
    if (audio_busy() || s_evp.mode == TAB5_EVP_RECORDING || !s_evp_pcm) return false;
    if (index < -1) return false;

    char preview_name[40] = {};
    portENTER_CRITICAL(&s_evp_mux);
    const bool valid = (index == -1)
        ? (s_evp_latest_pcm != nullptr && s_evp_latest_len >= 512u)
        : (index < s_saved_evp_count);
    if (valid) {
        s_selected_evp_idx = index;
        if (index == -1) {
            memcpy(preview_name, s_evp_latest_name, 40);
        } else {
            memcpy(preview_name, s_saved_evp_names[index], 40);
        }
    }
    portEXIT_CRITICAL(&s_evp_mux);
    if (!valid) return false;

    s_evp_abort = true;
    audio_cmd_t cmd = {};
    cmd.type        = ACMD_EVP_LOAD_SAVED;
    cmd.saved_index = (int16_t)index;
    if (xQueueSend(s_audio_queue, &cmd, 0) != pdTRUE) {
        return false;
    }
    if (preview_name[0]) {
        strncpy(s_evp.last_wav_name, preview_name, sizeof(s_evp.last_wav_name) - 1);
        s_evp.last_wav_name[sizeof(s_evp.last_wav_name) - 1] = '\0';
    }
    s_evp.has_clip = true;
    return true;
}

/* ==========================================================================
 * Non-Blocking Core-0 Ghost Audio Synth C APIs
 * ========================================================================== */

extern "C" void tab5_ghost_play_geiger_click(uint8_t level_1_5) {
    if (audio_busy()) return;
    if (s_evp.mode != TAB5_EVP_IDLE || s_geiger_queued) return;
    s_geiger_queued = true;
    audio_cmd_t cmd = {};
    cmd.type  = ACMD_GEIGER;
    cmd.level = (level_1_5 < 1) ? 1 : ((level_1_5 > 5) ? 5 : level_1_5);
    if (xQueueSend(s_audio_queue, &cmd, 0) != pdTRUE) {
        s_geiger_queued = false;
    }
}

extern "C" void tab5_ghost_play_music_box(void) {
    if (audio_busy() || s_evp.mode != TAB5_EVP_IDLE) return;
    audio_cmd_t cmd = {};
    cmd.type = ACMD_MUSIC_BOX;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_ghost_play_spirit_sweep_burst(void) {
    if (audio_busy() || s_evp.mode != TAB5_EVP_IDLE) return;
    audio_cmd_t cmd = {};
    cmd.type = ACMD_SPIRIT_SWEEP;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_ghost_play_tripwire_alarm(void) {
    if (audio_busy() || s_evp.mode == TAB5_EVP_RECORDING) return;
    audio_cmd_t cmd = {};
    cmd.type = ACMD_TRIPWIRE_ALARM;
    xQueueSend(s_audio_queue, &cmd, 0);
}
