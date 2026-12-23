/**
 * @file tab5_hal.h
 * @brief M5Stack Tab5 (ESP32-P4 + ESP32-C6) Hardware Abstraction Layer Contract
 *
 * Project DonniesTab5 — Full-Capability Hardware Showcase & Kid AI Coding Playground
 *
 * Hardware covered:
 *  - 5.0" 1280x720 MIPI-DSI IPS Display (ILI9881C / ST7123 / ST7121) + PSRAM M5Canvas backbuffer
 *  - 5-Point Capacitive Multi-Touch (GT911 / ST7123 / ST7121)
 *  - 6-Axis IMU (Bosch BMI270: 3-axis Accel in g, 3-axis Gyro in deg/s, Pitch/Roll/Yaw, Shake detector)
 *  - Dual-Band Wireless via ESP32-C6 co-processor (ESP-Hosted SDIO): Wi-Fi 6 & BLE 5 scanners + MMCX antenna switch
 *  - 2MP MIPI-CSI Front Camera (SC2356 / SC202CS): RGB565 live/procedural preview, 5 Kid Filters, MicroSD BMP snapshots
 *  - Audio Subsystem (ES7210 Dual-Mic ADC + ES8388 DAC + NS4150B 1W Speaker + 3.5mm Headphone Detect):
 *    live stereo/mono PCM waveform, 32-band FFT spectrum, dB SPL & clap detector, poly/tone synth & arcade SFX
 *  - Power, RTC, Storage & Maker Expansion: INA226 V/mA/mW & IP2326 charger, RX8130CE RTC,
 *    MicroSD (4-bit SDMMC0), USB-A Host 5V control, Grove HY2.0-4P (GPIO 53/54) digital/ADC & SIT3088 RS-485
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
#include <M5Unified.h>
#include <M5GFX.h>
extern "C" {
#endif

/* ==========================================================================
 * 1. DISPLAY & 5-POINT MULTI-TOUCH CONSTANTS AND TYPES
 * ========================================================================== */

#define TAB5_SCREEN_W               1280
#define TAB5_SCREEN_H               720
#define TAB5_MAX_TOUCH_POINTS       5
#define TAB5_ORIENTATION_API        1

#ifndef TAB5_ORIENT_CONTRACT_DEFINED
#define TAB5_ORIENT_CONTRACT_DEFINED 1
/* Matches M5.Display.setRotation(0..3) on Tab5 Panel_ST7123 (native 720x1280): */
typedef enum {
    TAB5_ORIENT_PORTRAIT      = 0, /* 720 x 1280 (camera TOP, USB-C BOTTOM) */
    TAB5_ORIENT_LANDSCAPE     = 1, /* 1280 x 720 (camera LEFT, tripod socket TOP) */
    TAB5_ORIENT_PORTRAIT_INV  = 2, /* 720 x 1280 (USB-C TOP, camera BOTTOM) */
    TAB5_ORIENT_LANDSCAPE_INV = 3  /* 1280 x 720 (tripod socket BOTTOM, boot default when flat) */
} tab5_orientation_t;
#define TAB5_ORIENT_BOOT_DEFAULT TAB5_ORIENT_LANDSCAPE_INV
#endif

typedef struct {
    uint8_t  id;            /* Finger tracking ID (0..4) */
    bool     valid;         /* Slot active in current frame */
    bool     pressed;       /* Finger currently touching */
    bool     just_pressed;  /* Touch began this frame */
    bool     just_released; /* Touch ended this frame */
    int16_t  x;             /* Landscape X coordinate (0..1279) */
    int16_t  y;             /* Landscape Y coordinate (0..719) */
    uint16_t size;          /* Contact radius / pressure estimate */
} tab5_touch_point_t;

typedef struct {
    uint8_t            count;                            /* Number of active touches (0..5) */
    tab5_touch_point_t points[TAB5_MAX_TOUCH_POINTS];    /* Indexed by tracking slot 0..4 */
    bool               primary_down;                     /* True if at least 1 finger is touching */
    bool               primary_just_pressed;             /* True on first contact frame */
    bool               primary_just_released;            /* True on release frame */
    int16_t            primary_x;                        /* Primary pointer X (0..1279) */
    int16_t            primary_y;                        /* Primary pointer Y (0..719) */
} tab5_touch_state_t;

/* ==========================================================================
 * 2. 6-AXIS IMU (BOSCH BMI270)
 * ========================================================================== */

typedef struct {
    bool     available;      /* BMI270 initialized on System I2C0 (0x68/0x69) */
    float    accel_x;        /* X acceleration in g */
    float    accel_y;        /* Y acceleration in g */
    float    accel_z;        /* Z acceleration in g */
    float    gyro_x;         /* X angular rate in deg/s */
    float    gyro_y;         /* Y angular rate in deg/s */
    float    gyro_z;         /* Z angular rate in deg/s */
    float    total_g;        /* Magnitude sqrt(ax^2 + ay^2 + az^2) in g */
    float    pitch_deg;      /* Filtered pitch angle (-90..+90 deg) */
    float    roll_deg;       /* Filtered roll angle (-180..+180 deg) */
    float    yaw_deg;        /* Integrated yaw heading (0..360 deg) */
    float    temp_c;         /* IMU sensor temperature in Celsius */
    bool     shake_detected; /* True briefly when a shake impulse (>1.85g) occurs */
    uint32_t shake_count;    /* Cumulative shake counter */
} tab5_imu_state_t;

/* ==========================================================================
 * 3. WIRELESS RADAR (ESP32-C6 CO-PROCESSOR: WI-FI 6 + BLE 5)
 * ========================================================================== */

#define TAB5_MAX_WIFI_NETWORKS      16
#define TAB5_MAX_BLE_DEVICES        16

typedef struct {
    char     ssid[33];        /* Null-terminated Wi-Fi SSID */
    int8_t   rssi;            /* Signal strength in dBm (e.g. -35..-92) */
    uint8_t  channel;         /* 2.4 GHz channel (1..14) */
    uint8_t  auth_mode;       /* Raw wifi_auth_mode_t value */
    bool     encrypted;       /* False if open network, true if locked */
    char     auth_name[12];   /* Human-readable label: "OPEN", "WPA2", "WPA3", "WPA2/3" */
    uint64_t bssid_key;       /* Packed BSSID (or SSID+channel hash when the BSSID is unknown) */
    int8_t   delta_db;        /* Signed RSSI change vs the locked baseline (0 when unlocked/new) */
    bool     is_new;          /* Visible now but absent when the baseline was locked */
} tab5_wifi_ap_t;

typedef struct {
    char     name[32];        /* Advertised name, or "Brand 3F:1A" / "BLE-3F:1A" when unnamed */
    char     mac[18];         /* Formatted address "AA:BB:CC:DD:EE:FF" */
    int8_t   rssi;            /* Signal strength in dBm */
    float    est_distance_m;  /* Estimated proximity in meters from RSSI */
    bool     has_name;        /* True if advertisement carried an explicit name */
    char     vendor[16];      /* Bluetooth SIG Company ID brand ("Apple", "Samsung", ...) or "" */
    uint16_t company_id;      /* Raw little-endian Company ID (0xFFFF when not advertised) */
    int8_t   delta_db;        /* Signed RSSI change vs the locked baseline (0 when unlocked/new) */
    bool     is_new;          /* Visible now but absent when the baseline was locked */
} tab5_ble_dev_t;

typedef struct {
    bool           c6_power_on;                         /* PI4IOE2 P0 WLAN_PWR_EN state */
    bool           c6_link_ready;                       /* ESP-Hosted SDIO link active */
    bool           ble_available;                       /* True only when C6 BLE VHCI controller synced */
    bool           using_fallback_demo;                 /* True if showing safe fallback beacons */
    bool           external_antenna;                    /* PI4IOE1 P0: false=Internal 3D, true=MMCX */
    bool           wifi_scanning;                       /* Background Wi-Fi scan in progress */
    bool           ble_scanning;                        /* Background BLE scan in progress */
    uint8_t        wifi_count;                          /* Discovered Wi-Fi AP count */
    tab5_wifi_ap_t wifi_list[TAB5_MAX_WIFI_NETWORKS];   /* Sorted strongest RSSI first */
    uint8_t        ble_count;                           /* Discovered BLE device count */
    tab5_ble_dev_t ble_list[TAB5_MAX_BLE_DEVICES];      /* Sorted strongest RSSI first */
    uint32_t       last_scan_ms;                        /* Timestamp (millis) of latest scan */
    uint32_t       scan_generation;                     /* Increments whenever scan results update */
    char           status_msg[64];                      /* Short human-readable radio status */
    uint32_t       wifi_generation;                     /* Increments after every finished Wi-Fi scan */
    uint32_t       ble_generation;                      /* Increments after every finished real BLE scan */
    uint16_t       wifi_seen;                           /* APs heard in the last scan (before the 16 cap) */
    uint16_t       ble_seen;                            /* BLE devices heard in the last scan (before the 16 cap) */
    bool           baseline_annotated;                  /* delta_db / is_new filled from a locked baseline */
} tab5_wireless_state_t;

/* Bluetooth SIG Company ID (little-endian first 2 bytes of Manufacturer Specific Data) -> brand */
static inline const char* tab5_ble_company_name(uint16_t company_id) {
    switch (company_id) {
        case 0x004C: return "Apple";
        case 0x0075: return "Samsung";
        case 0x00E0: return "Google";
        case 0x0006: return "Microsoft";
        case 0x012D: return "Sony";
        case 0x0087: return "Garmin";
        case 0x0059: return "Nordic";
        case 0x02E5: return "Espressif";
        case 0x067C: return "Tile";
        case 0x0171: return "Amazon";
        case 0x000F: return "Broadcom";
        case 0x0157:
        case 0x038F: return "Xiaomi";
        case 0x009E: return "Bose";
        case 0x0046: return "MediaTek";
        case 0x000D: return "TI";
        default:     return "";
    }
}

/* Decode the 16-bit little-endian Company ID; 0xFFFF when fewer than 2 bytes were advertised */
static inline uint16_t tab5_ble_company_id(const uint8_t* mfg_data, size_t len) {
    if (!mfg_data || len < 2) return 0xFFFFu;
    return (uint16_t)((uint16_t)mfg_data[0] | ((uint16_t)mfg_data[1] << 8));
}

/* ==========================================================================
 * 4. FRONT MIPI-CSI CAMERA (SC2356 / SC202CS 2MP + KID PIXEL FILTERS)
 * ========================================================================== */

#define TAB5_CAM_PREVIEW_W          640
#define TAB5_CAM_PREVIEW_H          360
#define TAB5_CAM_THUMB_W            160
#define TAB5_CAM_THUMB_H            90
#define TAB5_CAM_EVIDENCE_SLOTS     4
#define TAB5_GHOST_HAL_CONTRACT     1

/* Camera filter modes (keep enum name tab5_cam_filter_t):
 *  0 = NIGHT_MOTION (color camera view with fading motion trails)
 *  1 = MOTION_XRAY  (pure glowing motion delta silhouette X-ray)
 *  2 = RED_NIGHT    (blood-red low-glare night watch)
 *  3 = THERMAL      (Grove 32x24 Cold-Spot IR overlay on live camera)
 *  4 = NORMAL       (63x full-color raw night boost) */
typedef enum {
    TAB5_CAM_FILTER_NIGHT_MOTION = 0,
    TAB5_CAM_FILTER_MOTION_XRAY  = 1,
    TAB5_CAM_FILTER_RED_NIGHT    = 2,
    TAB5_CAM_FILTER_THERMAL      = 3,
    TAB5_CAM_FILTER_NORMAL       = 4,
    TAB5_CAM_FILTER_COUNT        = 5,
    /* Legacy enumerator aliases */
    TAB5_CAM_FILTER_NIGHT_VISION = TAB5_CAM_FILTER_NIGHT_MOTION,
    TAB5_CAM_FILTER_CYBER_EDGE   = TAB5_CAM_FILTER_MOTION_XRAY,
    TAB5_CAM_FILTER_PIXEL_BOT    = TAB5_CAM_FILTER_RED_NIGHT
} tab5_cam_filter_t;

typedef struct {
    bool              available;              /* Always true when PSRAM preview buffer is ready */
    bool              sensor_detected;        /* True when camera SCCB responds on I2C0 0x36 */
    bool              streaming_live;         /* True if live MIPI-CSI DMA stream is active */
    uint16_t          sensor_pid;             /* Probed SmartSens sensor ID */
    char              sensor_name[28];        /* e.g. "SC2356 2MP CSI" or "Procedural Sim" */
    uint16_t          width;                  /* Preview buffer width (640) */
    uint16_t          height;                 /* Preview buffer height (360) */
    const uint16_t*   frame_rgb565;           /* Filtered RGB565 buffer (native little-endian uint16_t) */
    const uint16_t*   raw_rgb565;             /* Unfiltered RGB565 source buffer */
    tab5_cam_filter_t active_filter;          /* Currently selected kid filter */
    float             fps;                    /* Camera preview update rate */
    union {
        uint32_t      frame_count;            /* Total frames rendered */
        uint32_t      frame_seq;              /* Frame sequence counter alias for dirty-rect UI */
    };
    uint32_t          snapshot_count;         /* Number of snapshots captured this session */
    bool              last_snapshot_ok;       /* True if last snapshot succeeded */
    char              last_snapshot_path[64]; /* Saved MicroSD path or RAM capture note */
} tab5_camera_state_t;

/* ==========================================================================
 * 5. AUDIO (ES7210 DUAL-MIC + ES8388 CODEC + NS4150B SPEAKER + HP DETECT)
 * ========================================================================== */

#define TAB5_AUDIO_WAVEFORM_SAMPLES 128
#define TAB5_AUDIO_FFT_BANDS        32

typedef enum {
    TAB5_SFX_LASER = 0,
    TAB5_SFX_ROBOT,
    TAB5_SFX_POWERUP,
    TAB5_SFX_SIREN,
    TAB5_SFX_SHUTTER,
    TAB5_SFX_CLICK,
    TAB5_SFX_COUNT
} tab5_sfx_t;

typedef struct {
    bool     mic_available;                                 /* ES7210 dual-mic capture active */
    bool     speaker_available;                             /* ES8388 + NS4150B playback ready */
    bool     headphones_inserted;                           /* PI4IOE1 P7 3.5mm jack detect */
    bool     speaker_amp_enabled;                           /* PI4IOE1 P1 NS4150B amp enable */
    bool     playing_tone;                                  /* True while synth tone/SFX is active */
    uint8_t  volume;                                        /* Master volume (0..255) */
    uint16_t current_tone_hz;                               /* Currently playing frequency (0 if idle) */
    int16_t  waveform_left[TAB5_AUDIO_WAVEFORM_SAMPLES];    /* Left mic PCM samples (-32768..32767) */
    int16_t  waveform_right[TAB5_AUDIO_WAVEFORM_SAMPLES];   /* Right mic PCM samples (-32768..32767) */
    int16_t  waveform_mono[TAB5_AUDIO_WAVEFORM_SAMPLES];    /* Mixed mono PCM samples */
    float    fft_bands[TAB5_AUDIO_FFT_BANDS];               /* 32-band normalized spectrum (0.0..1.0) */
    float    fft_peaks[TAB5_AUDIO_FFT_BANDS];               /* 32-band decaying peak-hold (0.0..1.0) */
    float    mic_db;                                        /* Approximate dB SPL gauge (25..100 dB) */
    float    mic_level_norm;                                /* Normalized RMS loudness (0.0..1.0) */
    bool     clap_detected;                                 /* True briefly on loud clap/snap transient */
    uint32_t clap_count;                                    /* Cumulative clap counter */
} tab5_audio_state_t;

/* ==========================================================================
 * 6. POWER (INA226 + IP2326), RTC (RX8130CE), STORAGE (SDMMC) & EXPANSION
 * ========================================================================== */

typedef struct {
    bool    ina226_available;   /* TI INA226 power monitor online (I2C0 0x41) */
    float   battery_voltage_v;  /* Bus/Battery voltage in Volts (2S NP-F550 ~7.4V or USB ~5V) */
    float   battery_current_ma; /* Current in mA */
    float   power_mw;           /* Instantaneous power in mW */
    int32_t battery_percent;    /* Estimated battery percentage (0..100) */
    bool    is_charging;        /* Charging active flag */
    bool    charge_enabled;     /* PI4IOE2 P7 CHG_EN */
    bool    qc_fast_charge;     /* PI4IOE2 P5 CHG_QC_EN (active low) */
    bool    usbc_connected;     /* A USB data connection is active. */
} tab5_power_state_t;

typedef struct {
    bool     available; /* Epson RX8130CE RTC online (I2C0 0x32) */
    uint16_t year;      /* e.g. 2026 */
    uint8_t  month;     /* 1..12 */
    uint8_t  day;       /* 1..31 */
    uint8_t  weekday;   /* 0=Sun .. 6=Sat */
    uint8_t  hour;      /* 0..23 */
    uint8_t  minute;    /* 0..59 */
    uint8_t  second;    /* 0..59 */
} tab5_rtc_time_t;

typedef struct {
    bool     sd_mounted;      /* MicroSD mounted via 4-bit SDMMC0 (CLK=43, CMD=44, D0..3=39..42) */
    char     card_type[16];   /* "SDHC", "SDSC", "MMC", or "No Card" */
    uint32_t total_mb;        /* Total capacity in MB */
    uint32_t used_mb;         /* Used capacity in MB */
    uint32_t free_mb;         /* Free capacity in MB */
    uint32_t snapshot_files;  /* Count of saved TAB5_*.BMP snapshots */
} tab5_storage_state_t;

typedef struct {
    bool     usb_host_5v_enabled;   /* PI4IOE2 P3 USB5V_EN (USB-A Host VBUS) */
    bool     usb_device_detected;   /* USB-A D+/D- line activity indicator */
    char     usb_status_str[32];    /* Human-readable USB-A Host status */
    bool     ext_5v_enabled;        /* PI4IOE1 P2 EXT5V_EN (Grove HY2.0-4P / M5-Bus 5V) */
    bool     grove_gpio53_output;   /* Port A pin 53 direction (true=OUT, false=IN) */
    bool     grove_gpio53_level;    /* Port A pin 53 logic level */
    bool     grove_gpio54_output;   /* Port A pin 54 direction (true=OUT, false=IN) */
    bool     grove_gpio54_level;    /* Port A pin 54 logic level */
    uint16_t grove_gpio53_adc_mv;   /* Port A pin 53 analog reading in mV (when input) */
    uint16_t grove_gpio54_adc_mv;   /* Port A pin 54 analog reading in mV (when input) */
    bool     rs485_tx_active;       /* SIT3088 RS-485 transceiver status */
    uint32_t rs485_tx_count;        /* Number of RS-485 test packets transmitted */
    uint8_t  i2c0_device_count;     /* Count of onboard chips detected on System I2C0 */
} tab5_expansion_state_t;

/* ==========================================================================
 * 7. HAL LIFECYCLE & SUBSYSTEM APIs (Implemented in firmware/src/hal/)
 * ========================================================================== */

bool     tab5_hal_init(void);
void     tab5_hal_update(void);
uint32_t tab5_hal_millis(void);
uint32_t tab5_hal_frame_dt_ms(void);
float    tab5_hal_fps(void);
uint32_t tab5_hal_free_psram_kb(void);
uint32_t tab5_hal_free_sram_kb(void);

/* Display, 4-Way Auto-Rotation / Lock, Bare-Metal RGB565 Framebuffer & 250Hz 5-Point Touch */
void                      tab5_display_set_brightness(uint8_t brightness_0_255);
uint8_t                   tab5_display_get_brightness(void);
void                      tab5_display_present(void);
uint16_t                  tab5_display_width(void);          /* 1280 in Landscape, 720 in Portrait */
uint16_t                  tab5_display_height(void);         /* 720 in Landscape, 1280 in Portrait */
tab5_orientation_t        tab5_display_get_orientation(void);
bool                      tab5_display_is_portrait(void);    /* true for PORTRAIT & PORTRAIT_INV */
bool                      tab5_display_is_orientation_locked(void);
void                      tab5_display_set_orientation_lock(bool locked);
void                      tab5_display_set_orientation(tab5_orientation_t orient);
uint16_t*                 tab5_fb_get_backbuffer(void);
void                      tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h);
void                      tab5_fb_mark_all_dirty(void);
// Use only for a preview with no overlays. Redraw all pixels on a screen change.
bool                      tab5_fb_present_preview(const uint16_t* pixels, int x, int y, int w, int h);
void                      tab5_fb_present_dirty(void);
const tab5_touch_state_t* tab5_touch_get_state(void);
uint8_t                   tab5_touch_get_points(tab5_touch_point_t out_points[TAB5_MAX_TOUCH_POINTS]);

/* 6-Axis IMU (BMI270) */
const tab5_imu_state_t*   tab5_imu_get_state(void);
void                      tab5_imu_reset_shakes(void);
void                      tab5_imu_calibrate(void);

/* Wireless Radar (ESP32-C6 Wi-Fi 6 + BLE 5) */
const tab5_wireless_state_t* tab5_wireless_get_state(void);
bool                         tab5_wireless_copy_state(tab5_wireless_state_t* out);
void                         tab5_wireless_trigger_wifi_scan(void);
void                         tab5_wireless_trigger_ble_scan(void);
void                         tab5_wireless_trigger_full_scan(void);
void                         tab5_wireless_set_external_antenna(bool use_external_mmcx);

/* MIPI-CSI Low-Light Motion-Trap Camera & Evidence Locker */
const tab5_camera_state_t* tab5_camera_get_state(void);
void                       tab5_camera_set_filter(tab5_cam_filter_t filter);
tab5_cam_filter_t          tab5_camera_get_filter(void);
const char*                tab5_camera_filter_name(tab5_cam_filter_t filter);
bool                       tab5_camera_take_snapshot(void);
float                      tab5_camera_get_motion_score(void); /* 0..100 motion % */
uint32_t                   tab5_camera_trigger_evidence_snap(const char* tag); /* saves 160x90 PSRAM thumb + SD BMP */
const uint16_t*            tab5_camera_get_evidence_thumb(uint8_t slot_0_3, char out_label[24]);
const uint16_t*            tab5_camera_get_evidence_full(uint8_t slot_0_3);
uint8_t                    tab5_camera_get_evidence_count(void);

/* Dual-Mic Spectrum & Speaker Synth */
const tab5_audio_state_t* tab5_audio_get_state(void);
void                      tab5_audio_play_tone(uint16_t freq_hz, uint16_t duration_ms);
void                      tab5_audio_play_sfx(tab5_sfx_t sfx);
void                      tab5_audio_set_volume(uint8_t volume_0_255);
uint8_t                   tab5_audio_get_volume(void);
void                      tab5_audio_reset_claps(void);

/* EVP Recorder, Dual-Mic L/R Balance & Reverse/Half-Speed Playback */
typedef enum {
    TAB5_EVP_IDLE = 0,
    TAB5_EVP_RECORDING,
    TAB5_EVP_PLAY_NORMAL,
    TAB5_EVP_PLAY_HALF_SPEED,
    TAB5_EVP_PLAY_REVERSE
} tab5_evp_mode_t;

// Review copies up to ten minutes of 16 kHz mono PCM before this call returns.
// A true result means the audio worker accepted the clip.
bool tab5_audio_play_clip(const int16_t* samples, uint32_t count);
bool tab5_audio_play_clip_mode(const int16_t* samples, uint32_t count, tab5_evp_mode_t mode);
// Plays [start_sample .. full_count) at 1x while computing clip normalization gain over [0 .. full_count).
bool tab5_audio_play_clip_slice(const int16_t* full_samples, uint32_t full_count, uint32_t start_sample);
bool tab5_audio_get_motion_sound(void);
void tab5_audio_set_motion_sound(bool enabled);
void tab5_audio_stop_clip(void);
// Playback includes the time in the queue and the return to microphone input.
uint32_t tab5_audio_clip_elapsed_ms(void);
bool tab5_audio_clip_playing(void);
bool tab5_audio_clip_failed(void);

/* Power, RTC, MicroSD & Grove/USB/RS-485 Expansion */
const tab5_power_state_t*     tab5_power_get_state(void);
void                          tab5_power_set_charging(bool enable);
const tab5_rtc_time_t*        tab5_rtc_get_time(void);
bool                          tab5_rtc_set_time(const tab5_rtc_time_t* new_time);
const tab5_storage_state_t*   tab5_storage_get_state(void);
bool                          tab5_storage_remount_sd(void);
const tab5_expansion_state_t* tab5_expansion_get_state(void);
bool                          tab5_usb_host_set_5v(bool enable);
void                          tab5_ext_set_5v(bool enable);
void                          tab5_grove_set_pin_mode(uint8_t gpio_53_or_54, bool is_output);
void                          tab5_grove_write_pin(uint8_t gpio_53_or_54, bool high);
bool                          tab5_grove_toggle_pin(uint8_t gpio_53_or_54);
bool                          tab5_grove_read_pin(uint8_t gpio_53_or_54);
void                          tab5_rs485_send_ping(const char* message);

/* ==========================================================================
 * 7B. GHOSTBUSTER PKE METER, EVP RECORDER, SYNTH & GROVE PORT A SUITE
 * ========================================================================== */

typedef struct {
    tab5_evp_mode_t mode;
    bool     has_clip;
    bool     live_hp_monitor;
    float    progress_0_1;
    float    lr_balance;        /* -1.0 Left .. +1.0 Right from ES7210 stereo channels */
    float    anomaly_db_delta;
    uint32_t saved_wav_count;
    char     last_wav_name[40];
} tab5_evp_state_t;

const tab5_evp_state_t* tab5_evp_get_state(void);
void tab5_evp_start_record(uint16_t duration_sec);
void tab5_evp_play(tab5_evp_mode_t play_mode);
void tab5_evp_stop(void);
void tab5_evp_set_hp_monitor(bool enabled);
int  tab5_evp_saved_count(void);
bool tab5_evp_saved_name(int index, char out_name[40]);
int  tab5_evp_selected_index(void);
bool tab5_evp_select_saved(int index);

/* Non-blocking Core-0 Ghost Audio Synth */
void tab5_ghost_play_geiger_click(uint8_t level_1_5);
void tab5_ghost_play_music_box(void);
void tab5_ghost_play_spirit_sweep_burst(void);
void tab5_ghost_play_tripwire_alarm(void);

/* Combined Paranormal Telemetry & Baselines */
typedef struct {
    float   vibration_mg;         /* High-pass ±2g micro-vibration (0..2000 mg) */
    float   peak_vibration_mg;
    float   imu_temp_c;           /* BMI270 die temp °C */
    float   imu_temp_delta_c;
    bool    rf_baseline_locked;
    float   rf_disturbance_db;    /* max(wifi_disturbance_db, ble_disturbance_db) */
    float   batt_drain_spike_mw;  /* Positive mW surge above baseline */
    uint8_t kii_level_0_5;        /* 0..5 K-II LED segments active */
    float   pke_index_0_100;      /* Combined 0..100 paranormal activity score */
    /* Independent, truly-locked Wi-Fi (per BSSID) and BLE (per MAC) baselines */
    bool    wifi_baseline_locked;
    bool    ble_baseline_locked;
    float   wifi_disturbance_db;  /* Smoothed excess |RSSI - locked baseline| over matched APs */
    float   ble_disturbance_db;   /* Smoothed excess |RSSI - locked baseline| over matched BLE devices */
    uint8_t wifi_new_count;       /* Visible APs absent when the baseline was locked */
    uint8_t ble_new_count;        /* Visible BLE devices absent when the baseline was locked */
    char    wifi_top_mover[32];   /* SSID with the largest |delta| ("" when none) */
    int8_t  wifi_top_delta_db;    /* Signed delta of wifi_top_mover */
    char    ble_top_mover[32];    /* BLE name/brand with the largest |delta| ("" when none) */
    int8_t  ble_top_delta_db;     /* Signed delta of ble_top_mover */
} tab5_ghost_sensors_t;

const tab5_ghost_sensors_t* tab5_ghost_get_sensors(void);
void tab5_ghost_lock_baselines(void);
void tab5_ghost_reset_baselines(void);
/* Per-entry lookups against the locked baselines (false when that baseline is not locked) */
bool tab5_ghost_wifi_delta(uint64_t bssid_key, int8_t rssi, int8_t* out_delta_db, bool* out_is_new);
bool tab5_ghost_ble_delta(const char* mac, int8_t rssi, int8_t* out_delta_db, bool* out_is_new);
/* Fill delta_db / is_new on every row of a copied wireless snapshot */
bool tab5_ghost_annotate_wireless(tab5_wireless_state_t* inout);

/* Snap-In Grove Port A (GPIO 53=SDA, 54=SCL, +5V) Auto-Detect + Bench Sim */
typedef enum {
    TAB5_GROVE_MODULE_EMF = 0,
    TAB5_GROVE_MODULE_THERMAL,
    TAB5_GROVE_MODULE_TRIPWIRE
} tab5_grove_module_t;

typedef struct {
    bool     live_hw_connected;
    bool     sim_enabled;
    uint8_t  detected_i2c_mask;   /* bit0=EMF(0x13/0x30), bit1=Thermal/ENV(0x33/0x5A/0x44), bit2=ToF(0x29) */
    tab5_grove_module_t active_module;
    float    emf_bx_ut, emf_by_ut, emf_bz_ut, emf_mag_ut, emf_delta_mg;
    float    ambient_temp_c, humidity_pct, spot_temp_c, cold_drop_c;
    bool     cold_spot_alert;
    bool     overlay_on_camera;
    float    thermal_grid_c[24 * 32];
    uint16_t tof_distance_mm, tof_baseline_mm;
    bool     tripwire_armed, tripwire_breached;
    uint32_t tripwire_breach_count;
    bool     thermal_grid_valid;  /* A complete U016 frame or a Bench sim frame. */
    bool     ncir_connected;      /* The U028 supplies one object temperature. */
} tab5_grove_ghost_state_t;

const tab5_grove_ghost_state_t* tab5_grove_ghost_get_state(void);
void tab5_grove_ghost_set_sim(bool sim_on, tab5_grove_module_t focus);
void tab5_grove_ghost_trigger_sim_spike(void);
void tab5_grove_ghost_tare_emf(void);
void tab5_grove_ghost_set_cam_overlay(bool enabled);
void tab5_grove_ghost_arm_tripwire(bool armed);

/* Helper: pack 8-bit R, G, B into native RGB565 uint16_t */
static inline uint16_t tab5_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
}

/* ==========================================================================
 * 8. ON-DEVICE UI ENTRY POINTS (Implemented by fw-ui in firmware/src/ui/)
 * ========================================================================== */

void tab5_ui_init(void);
void tab5_ui_update(void);

#ifdef __cplusplus
} /* extern "C" */

/**
 * @brief Direct C++ accessors to the 1280x720 M5GFX display and pre-allocated
 *        1280x720 16-bit RGB565 PSRAM backbuffer sprite (`M5Canvas`).
 *
 * Typical frame pattern in `tab5_ui_update()`:
 *   M5Canvas& gfx = tab5_display_canvas();
 *   // draw background, widgets, lines, arcs, camera pushImage, text...
 *   tab5_display_present(); // pushes 1280x720 backbuffer tear-free to M5.Display
 *
 * Note: Remember M5Canvas::pushImage(x, y, w, h, (const lgfx::rgb565_t*)buf)
 * or gfx.setSwapBytes(true) when pushing native uint16_t RGB565 buffers!
 */
M5GFX&    tab5_display_gfx(void);
M5Canvas& tab5_display_canvas(void);
#endif
