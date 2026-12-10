/**
 * @file hal_audio.cpp
 * @brief M5Stack Tab5 Audio HAL: ES7210 Dual-Mic Stereo Capture, 128-Point Radix-2 FFT -> 32 Bands,
 *        dB SPL & Clap Detector, ES8388 + NS4150B 1W Speaker Tone/Arcade SFX Synth, and 3.5mm HP Detect
 *
 * Note on Tab5 hardware architecture:
 *   ES7210 (Dual-Mic ADC, DIN=GPIO28) and ES8388 (Speaker/HP DAC, DOUT=GPIO26) share I2S_NUM_0
 *   clocks (MCLK=30, BCLK=27, LRCK=29). A dedicated FreeRTOS audio manager task on Core 0 cleanly
 *   multiplexes I2S_NUM_0 between continuous ES7210 stereo capture and low-latency ES8388 synth playback.
 */

#include "hal_internal.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <math.h>
#include <string.h>

typedef struct {
    bool       is_sfx;
    uint16_t   freq_hz;
    uint16_t   duration_ms;
    tab5_sfx_t sfx;
} audio_cmd_t;

static tab5_audio_state_t s_audio;
static QueueHandle_t      s_audio_queue = nullptr;
static int16_t            s_dma_rec_buf[TAB5_AUDIO_WAVEFORM_SAMPLES * 2];
static float              s_hann_win[TAB5_AUDIO_WAVEFORM_SAMPLES];

static uint8_t            s_target_volume    = 170;
static volatile bool      s_volume_dirty     = false;
static uint32_t           s_last_clap_ms     = 0;
static uint32_t           s_clap_hold_until  = 0;
static uint32_t           s_last_hp_poll_ms  = 0;

/* In-place 128-point Radix-2 Cooley-Tukey FFT */
static void fft128_radix2(float re[128], float im[128]) {
    const int N = 128;
    int j = 0;
    for (int i = 1; i < N; ++i) {
        int bit = N >> 1;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if (i < j) {
            float tr = re[i]; re[i] = re[j]; re[j] = tr;
            float ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }

    for (int len = 2; len <= N; len <<= 1) {
        float ang = -2.0f * (float)M_PI / (float)len;
        float wlen_r = cosf(ang);
        float wlen_i = sinf(ang);
        for (int i = 0; i < N; i += len) {
            float wr = 1.0f;
            float wi = 0.0f;
            int half = len >> 1;
            for (int k = 0; k < half; ++k) {
                float ur = re[i + k];
                float ui = im[i + k];
                float vr = re[i + k + half] * wr - im[i + k + half] * wi;
                float vi = re[i + k + half] * wi + im[i + k + half] * wr;
                re[i + k]        = ur + vr;
                im[i + k]        = ui + vi;
                re[i + k + half] = ur - vr;
                im[i + k + half] = ui - vi;
                float next_wr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = next_wr;
            }
        }
    }
}

static void compute_spectrum_and_levels(const int16_t mono[TAB5_AUDIO_WAVEFORM_SAMPLES]) {
    float re[TAB5_AUDIO_WAVEFORM_SAMPLES];
    float im[TAB5_AUDIO_WAVEFORM_SAMPLES];

    /* Compute DC offset & RMS loudness */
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

    float rms = sqrtf(sum_sq / (float)TAB5_AUDIO_WAVEFORM_SAMPLES);
    float norm = sqrtf(rms * 6.0f);
    if (norm > 1.0f) norm = 1.0f;
    s_audio.mic_level_norm = s_audio.mic_level_norm * 0.65f + norm * 0.35f;

    /* Map RMS to human-friendly ~28..98 dB SPL meter */
    float db = 28.0f + 20.0f * log10f(rms * 180.0f + 1.0f);
    if (db < 28.0f) db = 28.0f;
    if (db > 99.0f) db = 99.0f;
    s_audio.mic_db = s_audio.mic_db * 0.70f + db * 0.30f;

    uint32_t now = millis();
    if (rms > 0.14f && !s_audio.playing_tone && (now - s_last_clap_ms) > 280u) {
        s_audio.clap_count++;
        s_last_clap_ms    = now;
        s_clap_hold_until = now + 240u;
    }
    s_audio.clap_detected = (now < s_clap_hold_until);

    fft128_radix2(re, im);

    /* Aggregate bins 1..64 into 32 spectrum bands (2 FFT bins per band) */
    for (int b = 0; b < TAB5_AUDIO_FFT_BANDS; ++b) {
        int b0 = 1 + b * 2;
        int b1 = b0 + 1;
        if (b1 >= 64) b1 = 63;

        float m0 = sqrtf(re[b0] * re[b0] + im[b0] * im[b0]);
        float m1 = sqrtf(re[b1] * re[b1] + im[b1] * im[b1]);
        /* Slight high-frequency tilt compensation so higher bands stay lively */
        float gain = 0.16f + 0.012f * (float)b;
        float val  = (m0 + m1) * gain;
        if (val > 1.0f) val = 1.0f;

        float smoothed = s_audio.fft_bands[b] * 0.55f + val * 0.45f;
        s_audio.fft_bands[b] = smoothed;

        if (smoothed >= s_audio.fft_peaks[b]) {
            s_audio.fft_peaks[b] = smoothed;
        } else {
            s_audio.fft_peaks[b] -= 0.025f;
            if (s_audio.fft_peaks[b] < 0.0f) s_audio.fft_peaks[b] = 0.0f;
        }
    }
}

/* Feed synthetic tone waveform into visualizer while Speaker owns I2S_NUM_0 */
static void synthesize_visual_tone(uint16_t freq_hz, float phase_rad) {
    float step = 2.0f * (float)M_PI * (float)freq_hz / 16000.0f;
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        float ph = phase_rad + step * (float)i;
        int16_t s = (int16_t)(sinf(ph) * 14500.0f);
        s_audio.waveform_left[i]  = s;
        s_audio.waveform_right[i] = (int16_t)(cosf(ph) * 14500.0f);
        s_audio.waveform_mono[i]  = s;
    }
    compute_spectrum_and_levels(s_audio.waveform_mono);
}

static void play_step_blocking(uint16_t freq_hz, uint16_t dur_ms, float* io_phase) {
    if (freq_hz == 0 || dur_ms == 0) {
        vTaskDelay(pdMS_TO_TICKS(dur_ms > 0 ? dur_ms : 5));
        return;
    }
    s_audio.current_tone_hz = freq_hz;
    M5.Speaker.tone((float)freq_hz, dur_ms, 0, true);
    uint32_t start = millis();
    while ((millis() - start) < dur_ms) {
        /* Check if a newer sound command preempted this note */
        if (uxQueueMessagesWaiting(s_audio_queue) > 0) {
            return;
        }
        *io_phase += 0.45f;
        synthesize_visual_tone(freq_hz, *io_phase);
        vTaskDelay(pdMS_TO_TICKS(16));
    }
}

static void execute_sfx(tab5_sfx_t sfx, float* io_phase) {
    switch (sfx) {
        case TAB5_SFX_LASER: {
            const uint16_t freqs[] = {1680, 1420, 1180, 960, 760, 580, 420, 310};
            for (size_t i = 0; i < sizeof(freqs) / sizeof(freqs[0]); ++i) {
                play_step_blocking(freqs[i], 24, io_phase);
                if (uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_ROBOT: {
            const uint16_t notes[] = {523, 784, 659, 1047, 587, 880};
            for (size_t i = 0; i < sizeof(notes) / sizeof(notes[0]); ++i) {
                play_step_blocking(notes[i], 48, io_phase);
                if (uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_POWERUP: {
            const uint16_t notes[] = {523, 659, 784, 1047, 1319, 1568};
            for (size_t i = 0; i < sizeof(notes) / sizeof(notes[0]); ++i) {
                play_step_blocking(notes[i], 52, io_phase);
                if (uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_SIREN: {
            for (int c = 0; c < 3; ++c) {
                play_step_blocking(660, 85, io_phase);
                if (uxQueueMessagesWaiting(s_audio_queue) > 0) break;
                play_step_blocking(988, 85, io_phase);
                if (uxQueueMessagesWaiting(s_audio_queue) > 0) break;
            }
            break;
        }
        case TAB5_SFX_SHUTTER:
            play_step_blocking(1900, 18, io_phase);
            play_step_blocking(1100, 26, io_phase);
            break;

        case TAB5_SFX_CLICK:
        default:
            play_step_blocking(1250, 16, io_phase);
            break;
    }
}

static void audio_worker_task(void* arg) {
    (void)arg;
    bool mic_running = false;
    bool spk_running = false;
    float vis_phase  = 0.0f;

    hal_i2c_lock();
    bool mic_ok = M5.Mic.begin();
    hal_i2c_unlock();
    if (mic_ok) {
        mic_running = true;
        s_audio.mic_available = true;
    }

    while (true) {
        if (s_volume_dirty) {
            s_volume_dirty = false;
            s_audio.volume = s_target_volume;
            if (spk_running) {
                hal_i2c_lock();
                M5.Speaker.setVolume(s_target_volume);
                hal_i2c_unlock();
            }
        }

        audio_cmd_t cmd;
        if (xQueueReceive(s_audio_queue, &cmd, 0) == pdTRUE) {
            /* Switch I2S_NUM_0 cleanly from ES7210 Mic -> ES8388 Speaker under shared I2C0 mutex */
            if (mic_running) {
                while (M5.Mic.isRecording()) {
                    vTaskDelay(pdMS_TO_TICKS(2));
                }
                hal_i2c_lock();
                M5.Mic.end();
                hal_i2c_unlock();
                mic_running = false;
            }
            if (!spk_running) {
                hal_i2c_lock();
                bool spk_ok = M5.Speaker.begin();
                if (spk_ok) {
                    spk_running = true;
                    s_audio.speaker_available   = true;
                    s_audio.speaker_amp_enabled = true;
                    M5.Speaker.setVolume(s_audio.volume);
                }
                hal_i2c_unlock();
            }

            if (spk_running) {
                s_audio.playing_tone = true;
                do {
                    if (cmd.is_sfx) {
                        execute_sfx(cmd.sfx, &vis_phase);
                    } else {
                        play_step_blocking(cmd.freq_hz, cmd.duration_ms, &vis_phase);
                    }
                } while (xQueueReceive(s_audio_queue, &cmd, pdMS_TO_TICKS(20)) == pdTRUE);

                while (M5.Speaker.isPlaying()) {
                    vTaskDelay(pdMS_TO_TICKS(4));
                }
                hal_i2c_lock();
                M5.Speaker.stop();
                M5.Speaker.end();
                hal_i2c_unlock();
                spk_running = false;
                s_audio.playing_tone        = false;
                s_audio.current_tone_hz     = 0;
                s_audio.speaker_amp_enabled = false;
            }

            /* Resume ES7210 Dual-Mic stereo capture on I2S_NUM_0 */
            if (!mic_running) {
                hal_i2c_lock();
                bool resumed = M5.Mic.begin();
                hal_i2c_unlock();
                if (resumed) {
                    mic_running = true;
                    s_audio.mic_available = true;
                }
            }
        }

        if (mic_running) {
            if (M5.Mic.record(s_dma_rec_buf, TAB5_AUDIO_WAVEFORM_SAMPLES * 2, 16000, true)) {
                uint32_t wait_t0 = millis();
                while (M5.Mic.isRecording() && (millis() - wait_t0) < 40u) {
                    if (uxQueueMessagesWaiting(s_audio_queue) > 0) {
                        break;
                    }
                    vTaskDelay(pdMS_TO_TICKS(2));
                }
                if (!M5.Mic.isRecording()) {
                    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
                        int16_t l = s_dma_rec_buf[i * 2 + 0];
                        int16_t r = s_dma_rec_buf[i * 2 + 1];
                        s_audio.waveform_left[i]  = l;
                        s_audio.waveform_right[i] = r;
                        s_audio.waveform_mono[i]  = (int16_t)(((int32_t)l + (int32_t)r) / 2);
                    }
                    compute_spectrum_and_levels(s_audio.waveform_mono);
                }
            } else {
                vTaskDelay(pdMS_TO_TICKS(15));
            }
        } else {
            /* Gentle ambient floor if mic bus is unavailable */
            for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
                s_audio.waveform_left[i]  = 0;
                s_audio.waveform_right[i] = 0;
                s_audio.waveform_mono[i]  = 0;
            }
            compute_spectrum_and_levels(s_audio.waveform_mono);
            vTaskDelay(pdMS_TO_TICKS(25));
        }

        vTaskDelay(pdMS_TO_TICKS(24));
    }
}

void hal_audio_init(void) {
    memset(&s_audio, 0, sizeof(s_audio));
    for (int i = 0; i < TAB5_AUDIO_WAVEFORM_SAMPLES; ++i) {
        s_hann_win[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * (float)i / (float)(TAB5_AUDIO_WAVEFORM_SAMPLES - 1)));
    }

    s_audio.volume            = s_target_volume;
    s_audio.speaker_available = true;
    s_audio.mic_db            = 30.0f;

    /* Check PI4IOE1 P7 (HP_DET: 1 = 3.5mm headphones inserted) */
    s_audio.headphones_inserted = M5.getIOExpander(0).digitalRead(7);

    s_audio_queue = xQueueCreate(8, sizeof(audio_cmd_t));
    xTaskCreatePinnedToCore(audio_worker_task, "tab5_audio", 8192, nullptr, 2, nullptr, 0);

    Serial.printf("[TAB5-AUDIO] ES7210 Dual-Mic + ES8388/NS4150B Audio Engine started (3.5mm HP=%s)\n",
                  s_audio.headphones_inserted ? "INSERTED" : "SPEAKER");
}

void hal_audio_update(void) {
    uint32_t now = millis();
    if ((now - s_last_hp_poll_ms) >= 500u) {
        s_last_hp_poll_ms = now;
        s_audio.headphones_inserted = M5.getIOExpander(0).digitalRead(7);
    }
}

extern "C" const tab5_audio_state_t* tab5_audio_get_state(void) {
    return &s_audio;
}

extern "C" void tab5_audio_play_tone(uint16_t freq_hz, uint16_t duration_ms) {
    if (!s_audio_queue || freq_hz == 0 || duration_ms == 0) return;
    if (duration_ms > 2500) duration_ms = 2500;
    audio_cmd_t cmd = {};
    cmd.is_sfx      = false;
    cmd.freq_hz     = freq_hz;
    cmd.duration_ms = duration_ms;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_audio_play_sfx(tab5_sfx_t sfx) {
    if (!s_audio_queue) return;
    audio_cmd_t cmd = {};
    cmd.is_sfx = true;
    cmd.sfx    = sfx;
    xQueueSend(s_audio_queue, &cmd, 0);
}

extern "C" void tab5_audio_set_volume(uint8_t volume_0_255) {
    s_target_volume = volume_0_255;
    s_audio.volume  = volume_0_255;
    s_volume_dirty  = true;
}

extern "C" uint8_t tab5_audio_get_volume(void) {
    return s_audio.volume;
}

extern "C" void tab5_audio_reset_claps(void) {
    s_audio.clap_count    = 0;
    s_audio.clap_detected = false;
}
