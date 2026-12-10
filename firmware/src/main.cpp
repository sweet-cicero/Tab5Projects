/**
 * @file main.cpp
 * @brief DonniesTab5 — M5Stack Tab5 (ESP32-P4 + ESP32-C6) Bare-Metal 60 FPS Explorer Firmware Entry
 */

#include <Arduino.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "tab5_hal.h"
#include "hal/hal_internal.h"
#include "ui/ui_common.h"

extern uint32_t g_prof_hal_us;
extern uint32_t g_prof_pres_us;
extern uint32_t g_prof_pres_c0_us;
extern "C" void tab5_display_log_fb_health(uint32_t frame_num);

static uint32_t s_last_heartbeat_ms = 0;
static uint32_t s_win_frames        = 0;
static uint64_t s_win_hal_us        = 0;
static uint64_t s_win_ui_us         = 0;
static uint64_t s_win_pres_us       = 0;

/* Non-blocking single-byte serial test commands for automated 6-screen QA verification:
 *   '0'..'5' : navigate to Home, Motion, Radar, Camera, Sound, Deck
 *   'F'      : cycle active camera superpower vision filter (0..4)
 *   'S'      : trigger live camera snapshot
 *   'P'      : play synth piano note + trigger Wi-Fi radar scan */
static void poll_serial_diag_commands(void) {
    while (Serial.available() > 0) {
        int ch = Serial.read();
        if (ch >= '0' && ch <= '5') {
            Tab5ScreenId target = (Tab5ScreenId)(ch - '0');
            ui_navigate(target, true);
            Serial.printf("[TAB5-DIAG] Navigated to screen=%d\n", (int)ui_get_active_screen());
        } else if (ch == 'F' || ch == 'f') {
            int next_f = ((int)tab5_camera_get_filter() + 1) % (int)TAB5_CAM_FILTER_COUNT;
            tab5_camera_set_filter((tab5_cam_filter_t)next_f);
            Serial.printf("[TAB5-DIAG] Camera filter=%d (%s)\n",
                          next_f, tab5_camera_filter_name((tab5_cam_filter_t)next_f));
        } else if (ch == 'S' || ch == 's') {
            bool ok = tab5_camera_take_snapshot();
            Serial.printf("[TAB5-DIAG] Camera snapshot ok=%d path=%s\n",
                          (int)ok, tab5_camera_get_state()->last_snapshot_path);
        } else if (ch == 'P' || ch == 'p') {
            tab5_audio_play_tone(523, 160);
            tab5_wireless_trigger_wifi_scan();
            Serial.println("[TAB5-DIAG] Triggered synth tone 523Hz + Wi-Fi scan");
        }
    }
}

void setup() {
    /* Configure non-blocking USB-Serial-JTAG TX before & after Serial.begin so closing
     * /dev/ttyACM* on the host PC never stalls loop() on HWCDC TX ringbuffer timeouts! */
    Serial.setTxBufferSize(1024);
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);
    delay(80);

    Serial.println();
    Serial.println("============================================================");
    Serial.println("  DonniesTab5 — M5Stack Tab5 Explorer Lab (Bare-Metal 60Hz) ");
    Serial.println("  5\" 1280x720 250Hz Touch | BMI270 | WiFi6/BLE | CSI | Synth");
    Serial.println("============================================================");

    tab5_hal_init();
    Serial.setTxTimeoutMs(0);

    tab5_ui_init();

    /* Render & present UI Frame #1 immediately, then play cheerful boot power-up chime */
    tab5_hal_update();
    tab5_ui_update();
    tab5_audio_play_sfx(TAB5_SFX_POWERUP);

    /* Render & present UI Frame #2 and verify live MIPI-DSI framebuffer pixel scanout */
    tab5_hal_update();
    tab5_ui_update();
    tab5_display_log_fb_health(2);

    Serial.printf("[TAB5-BOOT] Explorer Lab UI ready! rst=%d | Free PSRAM: %u KB | Free SRAM: %u KB\n",
                  (int)esp_reset_reason(),
                  (unsigned)tab5_hal_free_psram_kb(),
                  (unsigned)tab5_hal_free_sram_kb());
    s_last_heartbeat_ms = millis();
}

void loop() {
    const int64_t frame_start_us = esp_timer_get_time();

    poll_serial_diag_commands();
    tab5_hal_update();

    const int64_t t_ui0 = esp_timer_get_time();
    tab5_ui_update();
    const uint32_t tot_ui_us  = (uint32_t)(esp_timer_get_time() - t_ui0);
    const uint32_t draw_ui_us = (tot_ui_us > g_prof_pres_us) ? (tot_ui_us - g_prof_pres_us) : 0u;

    s_win_frames++;
    s_win_hal_us  += g_prof_hal_us;
    s_win_ui_us   += draw_ui_us;
    s_win_pres_us += g_prof_pres_us;

    const uint32_t now = millis();
    const uint32_t win_ms = now - s_last_heartbeat_ms;
    if (win_ms >= 5000u) {
        const uint32_t n = (s_win_frames > 0u) ? s_win_frames : 1u;
        const float    win_fps     = ((float)s_win_frames * 1000.0f) / (float)win_ms;
        const uint32_t avg_hal_us  = (uint32_t)(s_win_hal_us / n);
        const double   avg_ui_ms   = (double)(s_win_ui_us / n) / 1000.0;
        const double   avg_pres_ms = (double)(s_win_pres_us / n) / 1000.0;
        s_last_heartbeat_ms = now;
        s_win_frames  = 0;
        s_win_hal_us  = 0;
        s_win_ui_us   = 0;
        s_win_pres_us = 0;

        const tab5_imu_state_t*      imu = tab5_imu_get_state();
        const tab5_power_state_t*    pwr = tab5_power_get_state();
        const tab5_wireless_state_t* wls = tab5_wireless_get_state();
        const tab5_camera_state_t*   cam = tab5_camera_get_state();
        hal_camera_diag_t            cdiag = {};
        hal_camera_get_diag(&cdiag);

        Serial.printf("[TAB5-LIVE] up=%lus rst=%d scr=%d | FPS=%.1f (hal=%uus ui=%.2fms pres=%.2fms) | Touch=%u | IMU=(%.2f,%.2f,%.2fg | P=%.1f,R=%.1f) | Cam=%s(csi=%u,ui=%u,raw=%u..%u,lum=%u,cols=%u) | C6=%s(%u APs,g=%u) | Batt=%.2fV (%d%%) | PSRAM=%uKB SRAM=%uKB\n",
                      (unsigned long)(now / 1000u),
                      (int)esp_reset_reason(),
                      (int)ui_get_active_screen(),
                      win_fps,
                      (unsigned)avg_hal_us,
                      avg_ui_ms,
                      avg_pres_ms,
                      (unsigned)tab5_touch_get_state()->count,
                      imu->accel_x, imu->accel_y, imu->accel_z,
                      imu->pitch_deg, imu->roll_deg,
                      cdiag.hw_streaming ? "LIVE" : "STBY",
                      (unsigned)cdiag.csi_isr_frames,
                      (unsigned)(cam ? cam->frame_count : 0u),
                      (unsigned)cdiag.raw_min,
                      (unsigned)cdiag.raw_max,
                      (unsigned)cdiag.raw_mean,
                      (unsigned)cdiag.distinct_colors,
                      wls->c6_link_ready ? "LIVE" : "SIM",
                      (unsigned)wls->wifi_count,
                      (unsigned)wls->scan_generation,
                      pwr->battery_voltage_v, (int)pwr->battery_percent,
                      (unsigned)tab5_hal_free_psram_kb(),
                      (unsigned)tab5_hal_free_sram_kb());
    }

    /* Smooth 60 Hz (16,667 us) frame pacing with guaranteed >= 1 tick yield for WDT & Panel_DSI */
    const int64_t elapsed_us = esp_timer_get_time() - frame_start_us;
    int32_t remain_ticks = 1;
    if (elapsed_us < 16000) {
        remain_ticks = (int32_t)((16667 - elapsed_us) / 1000);
        if (remain_ticks < 1) remain_ticks = 1;
    }
    vTaskDelay((TickType_t)remain_ticks);
}
