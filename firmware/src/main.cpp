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
#include "tab5_capture.h"
#include "tab5_serial.h"
#include "tab5_accessories.h"
#include "tab5_usb_transfer.h"
#include "hal/gtx_protocol.h"
#include "ui/ui_boot.h"
#include <stdarg.h>

extern uint32_t g_prof_pres_us;
extern "C" void tab5_display_log_fb_health(uint32_t frame_num);

static uint32_t s_last_heartbeat_ms = 0;
static uint32_t s_win_frames        = 0;
static uint64_t s_win_hal_us        = 0;
static uint64_t s_win_ui_us         = 0;
static uint64_t s_win_pres_us       = 0;

static void diag_printf(const char* fmt, ...) {
    if (tab5_usb_diag_muted()) return;
    char buf[512];
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n <= 0) return;
    tab5_usb_tx_lock();
    if (!tab5_usb_diag_muted()) {
        Serial.write(reinterpret_cast<const uint8_t*>(buf),
                     (size_t)((n < (int)sizeof(buf)) ? n : (int)(sizeof(buf) - 1)));
    }
    tab5_usb_tx_unlock();
}

static void diag_println(const char* msg) {
    if (!msg || tab5_usb_diag_muted()) return;
    tab5_usb_tx_lock();
    if (!tab5_usb_diag_muted()) {
        Serial.println(msg);
    }
    tab5_usb_tx_unlock();
}

/* Send !GT and one command character on a line. For example, !GT6 opens Home.
 *   '6'      : Home
 *   '0'..'5' : navigate to PKE HUB, EVP LAB, MUSIC BOX, TRAP CAM, RF & DRAIN, PORT A
 *   'R'      : cycle display orientation 0 (Portrait 720x1280) -> 1 (Landscape 1280x720) -> 2 (Inv Portrait) -> 3 (Inv Landscape)
 *   'L'      : toggle 1-tap orientation lock (AUTO <-> LOCKED)
 *   'F'      : cycle Trap Cam filters (0=Motion glow, 1=Motion only, 2=Red night, 3=Thermal, 4=Live view)
 *   'S'      : trigger timestamped Trap Cam evidence snapshot (160x90 PSRAM thumb + SD BMP)
 *   'T'      : trigger Paranormal Test Spike (EMF + Cold Spot + Laser Breach) + Spirit-Box FM sweep burst
 *   'M'      : play Haunted Music-Box chime melody
 *   'E'      : record 2-second live 16 kHz EVP clip
 *   'V' / 'H': play back EVP clip in Reverse ('V') or 0.5x Half-Speed ('H')
 *   'P'      : fire Geiger click + trigger ESP32-C6 Wi-Fi RF scan
 *   'G'      : toggle Port A Grove Bench-Sim on/off
 *   'C'      : set RX8130CE RTC clock (!GTCYYYY-MM-DD HH:MM:SS)
 *   !GTX ... : Protocol v1 read-only USB file transfer commands (always accepted, even during capture). */
static void poll_serial_diag_commands(void) {
    static Tab5Command command;
    static gtx::LineReader gtx_reader;
    char gtx_line[gtx::kMaxCmdLine + 1];
    unsigned budget = 512u;
    while (Serial.available() > 0 && budget-- > 0u) {
        const int byte = Serial.read();
        if (byte < 0) break;

        /* Always parse !GTX protocol lines (even during active capture so HELLO/STATUS/CANCEL/BYE work
         * and data commands cleanly return BUSY instead of being silently dropped). */
        const gtx::LineEvent gev = gtx_reader.feed(byte, gtx_line);
        if (gev == gtx::LineEvent::GtxCommand) {
            tab5_usb_transfer_submit_line(gtx_line, false);
            command = {};
            continue;
        }
        if (gev == gtx::LineEvent::GtxTooLong) {
            tab5_usb_transfer_submit_line(nullptr, true);
            command = {};
            continue;
        }

        if (capture::active()) {
            command = {};
            continue;
        }
        const int ch = command.read(byte);
        if (ch < 0 || ch == 'X') continue;
        if (ch >= '0' && ch <= '6') {
            Tab5ScreenId target = (Tab5ScreenId)(ch - '0');
            ui_navigate(target, true);
            diag_printf("[TAB5-DIAG] Navigated to screen=%d\n", (int)ui_get_active_screen());
        } else if (ch == 'U') {
            accessories::request(accessories::Action::Power);
        } else if (ch == 'W') {
            accessories::request(accessories::Action::TestCamera);
        } else if (ch == 'I') {
            const auto usb = accessories::status();
            diag_printf("[USB-A] power=%d busy=%d devices=%d id=%04x:%04x %s | %s | %s | %s | %s\n",
                        usb.powered, usb.starting, usb.devices, unsigned(usb.deviceId >> 16),
                        unsigned(usb.deviceId & 0xffff), usb.host, usb.video, usb.audio, usb.storage, usb.result);
        } else if (ch == 'R' || ch == 'r') {
            tab5_orientation_t next_o = (tab5_orientation_t)(((int)tab5_display_get_orientation() + 1) & 3);
            tab5_display_set_orientation(next_o);
            ui_request_full_redraw();
            diag_printf("[TAB5-DIAG] Rotated orientation=%d (%ux%u, portrait=%d, locked=%d)\n",
                        (int)tab5_display_get_orientation(),
                        (unsigned)tab5_display_width(),
                        (unsigned)tab5_display_height(),
                        (int)tab5_display_is_portrait(),
                        (int)tab5_display_is_orientation_locked());
        } else if (ch == 'L' || ch == 'l') {
            bool new_lock = !tab5_display_is_orientation_locked();
            tab5_display_set_orientation_lock(new_lock);
            diag_printf("[TAB5-DIAG] Orientation lock=%d (%s at orient=%d %ux%u)\n",
                        (int)new_lock,
                        new_lock ? "LOCKED" : "AUTO",
                        (int)tab5_display_get_orientation(),
                        (unsigned)tab5_display_width(),
                        (unsigned)tab5_display_height());
        } else if (ch == 'F' || ch == 'f') {
            int next_f = ((int)tab5_camera_get_filter() + 1) % (int)TAB5_CAM_FILTER_COUNT;
            tab5_camera_set_filter((tab5_cam_filter_t)next_f);
            diag_printf("[TAB5-DIAG] Trap Cam mode=%d (%s)\n",
                        next_f, tab5_camera_filter_name((tab5_cam_filter_t)next_f));
        } else if (ch == 'S' || ch == 's') {
            uint32_t id = tab5_camera_trigger_evidence_snap("EVID");
            diag_printf("[TAB5-DIAG] Evidence snap #%u thumbs=%u path=%s\n",
                        (unsigned)id,
                        (unsigned)tab5_camera_get_evidence_count(),
                        tab5_camera_get_state()->last_snapshot_path);
        } else if (ch == 'T' || ch == 't') {
            tab5_grove_ghost_trigger_sim_spike();
            tab5_ghost_play_spirit_sweep_burst();
            diag_println("[TAB5-DIAG] Triggered Paranormal Test Spike + Spirit-Box FM Sweep");
        } else if (ch == 'M' || ch == 'm') {
            tab5_ghost_play_music_box();
            diag_println("[TAB5-DIAG] Playing Haunted Music-Box chime");
        } else if (ch == 'E' || ch == 'e') {
            tab5_evp_start_record(2);
            diag_println("[TAB5-DIAG] Started 2s 16kHz EVP recording");
        } else if (ch == 'V' || ch == 'v') {
            tab5_evp_play(TAB5_EVP_PLAY_REVERSE);
            diag_println("[TAB5-DIAG] Playing Reversed EVP clip");
        } else if (ch == 'H' || ch == 'h') {
            tab5_evp_play(TAB5_EVP_PLAY_HALF_SPEED);
            diag_println("[TAB5-DIAG] Playing Half-Speed 0.5x EVP clip");
        } else if (ch == 'P' || ch == 'p') {
            tab5_ghost_play_geiger_click(4);
            tab5_wireless_trigger_wifi_scan();
            diag_println("[TAB5-DIAG] Triggered Geiger click + C6 RF scan");
        } else if (ch == 'G' || ch == 'g') {
            const tab5_grove_ghost_state_t* grv = tab5_grove_ghost_get_state();
            bool next_sim = !(grv && grv->sim_enabled);
            tab5_grove_module_t mod = grv ? grv->active_module : TAB5_GROVE_MODULE_EMF;
            tab5_grove_ghost_set_sim(next_sim, mod);
            diag_printf("[TAB5-DIAG] Toggled Grove Bench-Sim=%d\n", (int)next_sim);
        } else if (ch == 'C' || ch == 'c') {
            int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
            if (command.parseClock(yr, mo, dy, hr, mn, sc)) {
                tab5_rtc_time_t t = {};
                t.available = true;
                t.year      = (uint16_t)yr;
                t.month     = (uint8_t)mo;
                t.day       = (uint8_t)dy;
                t.hour      = (uint8_t)hr;
                t.minute    = (uint8_t)mn;
                t.second    = (uint8_t)sc;
                bool ok = tab5_rtc_set_time(&t);
                diag_printf("[TAB5-DIAG] RTC set %04d-%02d-%02d %02d:%02d:%02d -> %s\n",
                            yr, mo, dy, hr, mn, sc, ok ? "OK" : "FAILED");
            } else {
                const tab5_rtc_time_t* rtc = tab5_rtc_get_time();
                diag_printf("[TAB5-DIAG] Usage: !GTCYYYY-MM-DD HH:MM:SS (current: %s %04u-%02u-%02u %02u:%02u:%02u)\n",
                            (rtc && rtc->available) ? "VALID" : "UNSET",
                            (unsigned)(rtc ? rtc->year : 0), (unsigned)(rtc ? rtc->month : 0),
                            (unsigned)(rtc ? rtc->day : 0), (unsigned)(rtc ? rtc->hour : 0),
                            (unsigned)(rtc ? rtc->minute : 0), (unsigned)(rtc ? rtc->second : 0));
            }
        }
    }
}

void setup() {
    /* Configure non-blocking USB-Serial-JTAG TX before & after Serial.begin so closing
     * /dev/ttyACM* on the host PC never stalls loop() on HWCDC TX ringbuffer timeouts!
     * 8192 B TX buffer comfortably holds a full 4124 B !GTX DATA binary frame without blocking. */
    Serial.setTxBufferSize(8192);
    Serial.setRxBufferSize(1024);
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);
    tab5_usb_transfer_init_locks();
    delay(80);

    Serial.println();
    Serial.println("============================================================");
    Serial.println("  Ghost Trap  /  Trace View  /  M5Stack Tab5");
    Serial.println("============================================================");

    tab5_hal_init();
    Serial.setTxTimeoutMs(0);

    capture::init();
    tab5_usb_transfer_start();
    const auto options = capture::options();
    Serial.printf("[TRACE] Capture options motion=%u photos=%u sound=%u fps=%u\n",
                  unsigned(options.motionFrames), unsigned(options.photos), unsigned(options.soundClips),
                  options.bright30 ? 30u : 15u);
    ui_boot_run(ui_prepare_home);
    tab5_hal_update();
    capture::update();
    tab5_ui_update();

    tab5_display_log_fb_health(2);

    Serial.printf("[TAB5-BOOT] Home ready. rst=%d | Free PSRAM: %u KB | Free SRAM: %u KB\n",
                  (int)esp_reset_reason(),
                  (unsigned)tab5_hal_free_psram_kb(),
                  (unsigned)tab5_hal_free_sram_kb());
    s_last_heartbeat_ms = millis();
}

void loop() {
    const int64_t frame_start_us = esp_timer_get_time();

    poll_serial_diag_commands();
    tab5_hal_update();
    capture::update();

    const int64_t t_ui0 = esp_timer_get_time();
    g_prof_pres_us = 0;
    tab5_ui_update();
    const uint32_t tot_ui_us  = (uint32_t)(esp_timer_get_time() - t_ui0);
    const uint32_t draw_ui_us = (tot_ui_us > g_prof_pres_us) ? (tot_ui_us - g_prof_pres_us) : 0u;

    s_win_frames++;
    s_win_hal_us  += t_ui0 - frame_start_us;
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

        const tab5_imu_state_t*         imu = tab5_imu_get_state();
        const tab5_power_state_t*       pwr = tab5_power_get_state();
        const tab5_wireless_state_t*    wls = tab5_wireless_get_state();
        const tab5_camera_state_t*      cam = tab5_camera_get_state();
        const tab5_ghost_sensors_t*     ghs = tab5_ghost_get_sensors();
        const tab5_grove_ghost_state_t* grv = tab5_grove_ghost_get_state();
        const tab5_evp_state_t*         evp = tab5_evp_get_state();
        hal_camera_diag_t               cdiag = {};
        hal_camera_get_diag(&cdiag);

        diag_printf("[TAB5-LIVE] up=%lus rst=%d scr=%d rot=%d(%ux%u,%s) | FPS=%.1f (hal=%uus ui=%.2fms pres=%.2fms) | PKE=%.1f(K%u,vib=%.1fmg,rf=%.1fdB) | EVP=m%d(clip=%d,bal=%.2f) | Cam=%s(csi=%u,ui=%u,mot=%.0f%%,gain=%.1fx,evid=%u,cols=%u) | Grove=%s(m=0x%X,emf=%.0fmG,cold=-%.1fC,tof=%umm) | C6=%s(%u APs) | Batt=%.2fV(%d%%) | PSRAM=%uKB SRAM=%uKB\n",
                    (unsigned long)(now / 1000u),
                    (int)esp_reset_reason(),
                    (int)ui_get_active_screen(),
                    (int)tab5_display_get_orientation(),
                    (unsigned)tab5_display_width(),
                    (unsigned)tab5_display_height(),
                    tab5_display_is_orientation_locked() ? "LOCK" : "AUTO",
                    win_fps,
                    (unsigned)avg_hal_us,
                    avg_ui_ms,
                    avg_pres_ms,
                    ghs ? ghs->pke_index_0_100 : 0.0f,
                    (unsigned)(ghs ? ghs->kii_level_0_5 : 0u),
                    ghs ? ghs->vibration_mg : 0.0f,
                    ghs ? ghs->rf_disturbance_db : 0.0f,
                    (int)(evp ? evp->mode : TAB5_EVP_IDLE),
                    (int)(evp && evp->has_clip ? 1 : 0),
                    evp ? evp->lr_balance : 0.0f,
                    cdiag.hw_streaming ? "LIVE" : "STBY",
                    (unsigned)cdiag.csi_isr_frames,
                    (unsigned)(cam ? cam->frame_count : 0u),
                    cdiag.motion_pct,
                    (float)cdiag.gain_x100 * 0.01f,
                    (unsigned)tab5_camera_get_evidence_count(),
                    (unsigned)cdiag.distinct_colors,
                    (grv && grv->live_hw_connected && !grv->sim_enabled) ? "LIVE" : ((grv && grv->sim_enabled) ? "SIM" : "OFF"),
                    (unsigned)(grv ? grv->detected_i2c_mask : 0u),
                    grv ? grv->emf_delta_mg : 0.0f,
                    grv ? grv->cold_drop_c : 0.0f,
                    (unsigned)(grv ? grv->tof_distance_mm : 0u),
                    wls->c6_link_ready ? "LIVE" : "SIM",
                    (unsigned)wls->wifi_count,
                    pwr->battery_voltage_v, (int)pwr->battery_percent,
                    (unsigned)tab5_hal_free_psram_kb(),
                    (unsigned)tab5_hal_free_sram_kb());
        (void)imu;
        if (grv && grv->ncir_connected && !grv->sim_enabled) {
            diag_printf("[PORT-A] U028 ambient=%.2f C object=%.2f C\n",
                        grv->ambient_temp_c, grv->spot_temp_c);
        }
        const auto log = capture::status();
        diag_printf("[TRACE] phase=%u run=%u saved=%u findings=%u sources=%x sd=%u sessions=%d error=%s\n",
                    (unsigned)log.phase, (unsigned)log.elapsed, (unsigned)log.saved,
                    (unsigned)log.findings, (unsigned)log.available,
                    (unsigned)tab5_storage_get_state()->sd_mounted, capture::sessionCount(), log.error);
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
