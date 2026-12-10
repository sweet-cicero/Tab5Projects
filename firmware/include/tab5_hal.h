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
    char    ssid[33];        /* Null-terminated Wi-Fi SSID */
    int8_t  rssi;            /* Signal strength in dBm (e.g. -35..-92) */
    uint8_t channel;         /* 2.4 GHz channel (1..14) */
    uint8_t auth_mode;       /* Raw wifi_auth_mode_t value */
    bool    encrypted;       /* False if open network, true if locked */
    char    auth_name[12];   /* Human-readable label: "OPEN", "WPA2", "WPA3", "WPA2/3" */
} tab5_wifi_ap_t;

typedef struct {
    char    name[32];        /* Advertised BLE device name (or "BLE Beacon") */
    char    mac[18];         /* Formatted address "AA:BB:CC:DD:EE:FF" */
    int8_t  rssi;            /* Signal strength in dBm */
    float   est_distance_m;  /* Estimated proximity in meters from RSSI */
    bool    has_name;        /* True if advertisement carried an explicit name */
} tab5_ble_dev_t;

typedef struct {
    bool           c6_power_on;                         /* PI4IOE2 P0 WLAN_PWR_EN state */
    bool           c6_link_ready;                       /* ESP-Hosted SDIO link active */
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
} tab5_wireless_state_t;

/* ==========================================================================
 * 4. FRONT MIPI-CSI CAMERA (SC2356 / SC202CS 2MP + KID PIXEL FILTERS)
 * ========================================================================== */

#define TAB5_CAM_PREVIEW_W          640
#define TAB5_CAM_PREVIEW_H          360

typedef enum {
    TAB5_CAM_FILTER_NORMAL = 0,
    TAB5_CAM_FILTER_THERMAL,
    TAB5_CAM_FILTER_CYBER_EDGE,
    TAB5_CAM_FILTER_PIXEL_BOT,
    TAB5_CAM_FILTER_NIGHT_VISION,
    TAB5_CAM_FILTER_COUNT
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
    bool    usbc_connected;     /* PI4IOE2 P6 USBC_DET */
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

/* Display, Bare-Metal Native Little-Endian RGB565 Framebuffer & 250Hz 5-Point Touch */
void                      tab5_display_set_brightness(uint8_t brightness_0_255);
uint8_t                   tab5_display_get_brightness(void);
void                      tab5_display_present(void);
uint16_t*                 tab5_fb_get_backbuffer(void);
void                      tab5_fb_mark_dirty(int16_t x, int16_t y, int16_t w, int16_t h);
void                      tab5_fb_mark_all_dirty(void);
void                      tab5_fb_present_dirty(void);
const tab5_touch_state_t* tab5_touch_get_state(void);
uint8_t                   tab5_touch_get_points(tab5_touch_point_t out_points[TAB5_MAX_TOUCH_POINTS]);

/* 6-Axis IMU (BMI270) */
const tab5_imu_state_t*   tab5_imu_get_state(void);
void                      tab5_imu_reset_shakes(void);
void                      tab5_imu_calibrate(void);

/* Wireless Radar (ESP32-C6 Wi-Fi 6 + BLE 5) */
const tab5_wireless_state_t* tab5_wireless_get_state(void);
void                         tab5_wireless_trigger_wifi_scan(void);
void                         tab5_wireless_trigger_ble_scan(void);
void                         tab5_wireless_trigger_full_scan(void);
void                         tab5_wireless_set_external_antenna(bool use_external_mmcx);

/* MIPI-CSI Camera & Kid Filter Studio */
const tab5_camera_state_t* tab5_camera_get_state(void);
void                       tab5_camera_set_filter(tab5_cam_filter_t filter);
tab5_cam_filter_t          tab5_camera_get_filter(void);
const char*                tab5_camera_filter_name(tab5_cam_filter_t filter);
bool                       tab5_camera_take_snapshot(void);

/* Dual-Mic Spectrum & Speaker Synth */
const tab5_audio_state_t* tab5_audio_get_state(void);
void                      tab5_audio_play_tone(uint16_t freq_hz, uint16_t duration_ms);
void                      tab5_audio_play_sfx(tab5_sfx_t sfx);
void                      tab5_audio_set_volume(uint8_t volume_0_255);
uint8_t                   tab5_audio_get_volume(void);
void                      tab5_audio_reset_claps(void);

/* Power, RTC, MicroSD & Grove/USB/RS-485 Expansion */
const tab5_power_state_t*     tab5_power_get_state(void);
void                          tab5_power_set_charging(bool enable);
const tab5_rtc_time_t*        tab5_rtc_get_time(void);
bool                          tab5_rtc_set_time(const tab5_rtc_time_t* new_time);
const tab5_storage_state_t*   tab5_storage_get_state(void);
bool                          tab5_storage_remount_sd(void);
const tab5_expansion_state_t* tab5_expansion_get_state(void);
void                          tab5_usb_host_set_5v(bool enable);
void                          tab5_ext_set_5v(bool enable);
void                          tab5_grove_set_pin_mode(uint8_t gpio_53_or_54, bool is_output);
void                          tab5_grove_write_pin(uint8_t gpio_53_or_54, bool high);
bool                          tab5_grove_toggle_pin(uint8_t gpio_53_or_54);
bool                          tab5_grove_read_pin(uint8_t gpio_53_or_54);
void                          tab5_rs485_send_ping(const char* message);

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
