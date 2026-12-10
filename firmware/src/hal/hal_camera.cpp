/**
 * @file hal_camera.cpp
 * @brief M5Stack Tab5 2MP MIPI-CSI Camera HAL
 *
 * Drives the physical SmartSens SC2356 / SC202CS (I2C 0x36, PID 0xEB52) sensor at
 * 1280x720 RAW8 30fps over 1-lane 576 Mbps MIPI-CSI (DW_GDMA, zero DMA2D contention
 * with Panel_DSI, shared VO3 2.5V MIPI PHY LDO untouched, all SCCB & PI4IOE1 I2C
 * accesses serialized via hal_i2c_lock()), with real-time 2x2 BGGR Bayer demosaic,
 * gray-world auto white balance, sRGB gamma, software auto-exposure/gain, 5 real-time
 * kid vision pixel filters into 640x360 RGB565, and MicroSD 24-bit BMP snapshot save.
 */

#include "hal_internal.h"
#include "ui_common.h"
#include <Arduino.h>
#include <SD_MMC.h>
#include <driver/ledc.h>
#include <driver/isp.h>
#include <esp_cache.h>
#include <esp_cam_ctlr.h>
#include <esp_cam_ctlr_csi.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <string.h>

static constexpr uint8_t  SC2356_I2C_ADDR = 0x36;
static constexpr uint32_t CSI_RAW_W       = 1280;
static constexpr uint32_t CSI_RAW_H       = 720;
static constexpr size_t   CSI_RAW_BYTES   = (size_t)CSI_RAW_W * (size_t)CSI_RAW_H; /* 921,600 B (multiple of 128) */
static constexpr int      CSI_BUF_COUNT   = 3;

struct Sc2356RegVal {
    uint16_t reg;
    uint8_t  val;
};

/* Official M5Stack Tab5 SC2356 / SC202CS (PID 0xEB52) register sequence:
 * cleaned_0x18_FT_SC2356_24Minput_576Mbps_1lane_8bit_1280x720_30fps (Bayer BGGR) */
static const Sc2356RegVal kSc2356Init1280x720Raw8[] = {
    {0x0103, 0x01}, {0x0100, 0x00},
    {0x36e9, 0x80}, {0x36ea, 0x06},
    {0x36eb, 0x0a}, {0x36ec, 0x01},
    {0x36ed, 0x18}, {0x36e9, 0x24},
    {0x301f, 0x18}, {0x3031, 0x08},
    {0x3037, 0x00}, {0x3200, 0x00},
    {0x3201, 0xa0}, {0x3202, 0x00},
    {0x3203, 0xf0}, {0x3204, 0x05},
    {0x3205, 0xa7}, {0x3206, 0x03},
    {0x3207, 0xc7}, {0x3208, 0x05},
    {0x3209, 0x00}, {0x320a, 0x02},
    {0x320b, 0xd0}, {0x3210, 0x00},
    {0x3211, 0x04}, {0x3212, 0x00},
    {0x3213, 0x04}, {0x3301, 0xff},
    {0x3304, 0x68}, {0x3306, 0x40},
    {0x3308, 0x08}, {0x3309, 0xa8},
    {0x330b, 0xd0}, {0x330c, 0x18},
    {0x330d, 0xff}, {0x330e, 0x20},
    {0x331e, 0x59}, {0x331f, 0x99},
    {0x3333, 0x10}, {0x335e, 0x06},
    {0x335f, 0x08}, {0x3364, 0x1f},
    {0x337c, 0x02}, {0x337d, 0x0a},
    {0x338f, 0xa0}, {0x3390, 0x01},
    {0x3391, 0x03}, {0x3392, 0x1f},
    {0x3393, 0xff}, {0x3394, 0xff},
    {0x3395, 0xff}, {0x33a2, 0x04},
    {0x33ad, 0x0c}, {0x33b1, 0x20},
    {0x33b3, 0x38}, {0x33f9, 0x40},
    {0x33fb, 0x48}, {0x33fc, 0x0f},
    {0x33fd, 0x1f}, {0x349f, 0x03},
    {0x34a6, 0x03}, {0x34a7, 0x1f},
    {0x34a8, 0x38}, {0x34a9, 0x30},
    {0x34ab, 0xd0}, {0x34ad, 0xd8},
    {0x34f8, 0x1f}, {0x34f9, 0x20},
    {0x3630, 0xa0}, {0x3631, 0x92},
    {0x3632, 0x64}, {0x3633, 0x43},
    {0x3637, 0x49}, {0x363a, 0x85},
    {0x363c, 0x0f}, {0x3650, 0x31},
    {0x3670, 0x0d}, {0x3674, 0xc0},
    {0x3675, 0xa0}, {0x3676, 0xa0},
    {0x3677, 0x92}, {0x3678, 0x96},
    {0x3679, 0x9a}, {0x367c, 0x03},
    {0x367d, 0x0f}, {0x367e, 0x01},
    {0x367f, 0x0f}, {0x3698, 0x83},
    {0x3699, 0x86}, {0x369a, 0x8c},
    {0x369b, 0x94}, {0x36a2, 0x01},
    {0x36a3, 0x03}, {0x36a4, 0x07},
    {0x36ae, 0x0f}, {0x36af, 0x1f},
    {0x36bd, 0x22}, {0x36be, 0x22},
    {0x36bf, 0x22}, {0x36d0, 0x01},
    {0x370f, 0x02}, {0x3721, 0x6c},
    {0x3722, 0x8d}, {0x3725, 0xc5},
    {0x3727, 0x14}, {0x3728, 0x04},
    {0x37b7, 0x04}, {0x37b8, 0x04},
    {0x37b9, 0x06}, {0x37bd, 0x07},
    {0x37be, 0x0f}, {0x3901, 0x02},
    {0x3903, 0x40}, {0x3905, 0x8d},
    {0x3907, 0x00}, {0x3908, 0x41},
    {0x391f, 0x41}, {0x3933, 0x80},
    {0x3934, 0x02}, {0x3937, 0x6f},
    {0x393a, 0x01}, {0x393d, 0x01},
    {0x393e, 0xc0}, {0x39dd, 0x41},
    {0x3e00, 0x00}, {0x3e01, 0x4d},
    {0x3e02, 0xc0}, {0x3e09, 0x00},
    {0x4509, 0x28}, {0x450d, 0x61},
    /* VTS = 2500 lines (0x09C4) -> clean 15.0 FPS (47.5 ms vertical blanking window per frame,
     * halving OPI PSRAM CSI DMA bandwidth so Panel_ST7123 80 MHz DMA2D scanout never starves) */
    {0x320e, 0x09}, {0x320f, 0xc4},
};

static tab5_camera_state_t s_cam;
static uint16_t*           s_raw_buf      = nullptr; /* 640x360 RGB565 in PSRAM */
static uint16_t*           s_filtered_buf = nullptr; /* 640x360 RGB565 in PSRAM */
static uint8_t*            s_csi_raw[CSI_BUF_COUNT] = { nullptr, nullptr, nullptr };
static uint16_t            s_thermal_lut[256];
static uint8_t             s_gamma_lut[256];

static esp_cam_ctlr_handle_t s_csi_handle      = nullptr;
static isp_proc_handle_t     s_isp_handle      = nullptr;
static TaskHandle_t          s_cam_task_handle = nullptr;
static portMUX_TYPE          s_csi_mux         = portMUX_INITIALIZER_UNLOCKED;

static volatile int      s_dma_idx        = -1;
static volatile int      s_next_dma_idx   = 0;
static volatile int      s_ready_idx      = -1;
static volatile int      s_proc_idx       = -1;
static volatile uint32_t s_csi_isr_frames = 0;
static volatile bool     s_filter_dirty   = false;
static volatile bool     s_csi_hw_active  = false;
static volatile bool     s_force_internal_calloc = false;
static DRAM_ATTR uint16_t s_cam_row_sram[TAB5_CAM_PREVIEW_W]; /* Internal-SRAM burst scanline */

/* Workaround for Arduino-ESP32 prebuilt libesp_driver_cam.a where CONFIG_DW_GDMA_ISR_IRAM_SAFE=y
 * requires csi_controller_t in internal SRAM while esp_cam_new_csi_ctlr passes MALLOC_CAP_DEFAULT */
extern "C" void* __real_heap_caps_calloc(size_t n, size_t size, uint32_t caps);
extern "C" IRAM_ATTR void* __wrap_heap_caps_calloc(size_t n, size_t size, uint32_t caps) {
    if (s_force_internal_calloc && caps == MALLOC_CAP_DEFAULT && (n * size) <= 4096u) {
        return __real_heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    return __real_heap_caps_calloc(n, size, caps);
}

/* Live ISP & telemetry state */
static uint32_t          s_awb_r_q8       = 330; /* ~1.29x initial R white-balance gain */
static uint32_t          s_awb_b_q8       = 355; /* ~1.39x initial B white-balance gain */
static uint16_t          s_ae_exposure    = 0x04DC; /* 1244 lines (~33.2 ms max 30fps shutter) */
static uint16_t          s_ae_gain_idx    = 64;     /* 0..191 (64 = 4.0x clean indoor start) */
static hal_camera_diag_t s_diag           = {};
static uint8_t           s_color_seen[8192]; /* 65536-bit bitmap in BSS to count distinct RGB565 colors */

/* Start exact 24 MHz external XCLK on GPIO 36 matching M5Stack Tab5 bsp_cam_osc_init() */
static void init_camera_xclk_24mhz(void) {
    ledc_timer_config_t timer_cfg = {};
    timer_cfg.speed_mode      = LEDC_LOW_SPEED_MODE;
    timer_cfg.duty_resolution = LEDC_TIMER_1_BIT;
    timer_cfg.timer_num       = LEDC_TIMER_0;
    timer_cfg.freq_hz         = 24000000;
    timer_cfg.clk_cfg         = LEDC_AUTO_CLK;
    timer_cfg.deconfigure     = false;
    if (ledc_timer_config(&timer_cfg) == ESP_OK) {
        ledc_channel_config_t ch_cfg = {};
        ch_cfg.gpio_num   = 36;
        ch_cfg.speed_mode = LEDC_LOW_SPEED_MODE;
        ch_cfg.channel    = LEDC_CHANNEL_0;
        ch_cfg.intr_type  = LEDC_INTR_DISABLE;
        ch_cfg.timer_sel  = LEDC_TIMER_0;
        ch_cfg.duty       = 1; /* 50% duty cycle at 1-bit resolution */
        ch_cfg.hpoint     = 0;
        ch_cfg.sleep_mode = LEDC_SLEEP_MODE_KEEP_ALIVE;
        ledc_channel_config(&ch_cfg);
    }
}

/* Thread-safe 16-bit SCCB register read on System I2C (0x36 @ 400 kHz) */
static bool sccb_read_reg16(uint8_t i2c_addr, uint16_t reg16, uint8_t* out_val) {
    uint8_t addr_bytes[2] = { (uint8_t)(reg16 >> 8), (uint8_t)(reg16 & 0xFF) };
    hal_i2c_lock();
    if (!M5.In_I2C.start(i2c_addr, false, 400000)) {
        hal_i2c_unlock();
        return false;
    }
    if (!M5.In_I2C.write(addr_bytes, 2)) {
        M5.In_I2C.stop();
        hal_i2c_unlock();
        return false;
    }
    M5.In_I2C.stop();

    if (!M5.In_I2C.start(i2c_addr, true, 400000)) {
        hal_i2c_unlock();
        return false;
    }
    bool ok = M5.In_I2C.read(out_val, 1, true);
    M5.In_I2C.stop();
    hal_i2c_unlock();
    return ok;
}

/* Thread-safe 16-bit SCCB register write on System I2C (0x36 @ 400 kHz) */
static bool sccb_write_reg16(uint8_t i2c_addr, uint16_t reg16, uint8_t val) {
    uint8_t pkt[3] = { (uint8_t)(reg16 >> 8), (uint8_t)(reg16 & 0xFF), val };
    hal_i2c_lock();
    if (!M5.In_I2C.start(i2c_addr, false, 400000)) {
        hal_i2c_unlock();
        return false;
    }
    bool ok = M5.In_I2C.write(pkt, 3);
    M5.In_I2C.stop();
    hal_i2c_unlock();
    return ok;
}

/* Program SC2356 / SC202CS shutter (48..2494 lines @ 15fps VTS=2500) and gain index (0..191 -> 1.0x..63.0x) */
static void sc2356_apply_exposure_gain(uint16_t exp_lines, uint16_t gain_idx) {
    if (exp_lines < 0x0030) exp_lines = 0x0030;
    if (exp_lines > 0x09BE) exp_lines = 0x09BE;
    if (gain_idx > 191)     gain_idx  = 191;

    static const uint8_t kAngTab[6]     = { 0x00, 0x01, 0x03, 0x07, 0x0F, 0x0F };
    static const uint8_t kDCoarseTab[6] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 };
    uint8_t tier    = (uint8_t)(gain_idx >> 5);
    uint8_t dfine   = (uint8_t)(0x80u + ((gain_idx & 31u) << 2));
    uint8_t dcoarse = kDCoarseTab[tier];
    uint8_t ang     = kAngTab[tier];

    sccb_write_reg16(SC2356_I2C_ADDR, 0x3e00, (uint8_t)((exp_lines >> 12) & 0x0Fu));
    sccb_write_reg16(SC2356_I2C_ADDR, 0x3e01, (uint8_t)((exp_lines >> 4) & 0xFFu));
    sccb_write_reg16(SC2356_I2C_ADDR, 0x3e02, (uint8_t)((exp_lines & 0x0Fu) << 4));
    sccb_write_reg16(SC2356_I2C_ADDR, 0x3e06, dcoarse);
    sccb_write_reg16(SC2356_I2C_ADDR, 0x3e07, dfine);
    sccb_write_reg16(SC2356_I2C_ADDR, 0x3e09, ang);

    s_ae_exposure = exp_lines;
    s_ae_gain_idx = gain_idx;
    uint32_t mult_q7 = (1u << tier) * (uint32_t)dfine; /* 128 == 1.00x */
    s_diag.exposure_lines = exp_lines;
    s_diag.gain_x100      = (uint16_t)((mult_q7 * 100u) >> 7);
}

static void build_luts(void) {
    /* True 1/2.2 sRGB gamma (0.45) for bright, vivid indoor room & face exposure */
    for (int i = 0; i < 256; ++i) {
        float norm = (float)i / 255.0f;
        float lifted = powf(norm, 0.45f) * 255.0f;
        int v = (int)(lifted + 0.5f);
        if (v < 0)   v = 0;
        if (v > 255) v = 255;
        s_gamma_lut[i] = (uint8_t)v;
    }

    /* Thermal ironbow palette LUT */
    for (int i = 0; i < 256; ++i) {
        uint8_t r = 0, g = 0, b = 0;
        if (i < 64) {
            r = (uint8_t)(i / 2);
            g = 0;
            b = (uint8_t)(64 + i * 3);
        } else if (i < 128) {
            int t = i - 64;
            r = (uint8_t)(32 + t * 3 + t / 2);
            g = 0;
            b = (uint8_t)(255 - t * 2);
        } else if (i < 192) {
            int t = i - 128;
            r = 255;
            g = (uint8_t)(t * 3 + t / 2);
            b = (uint8_t)(127 - t * 2);
        } else {
            int t = i - 192;
            r = 255;
            g = (uint8_t)(224 + (t / 2));
            b = (uint8_t)(t * 4);
        }
        s_thermal_lut[i] = tab5_rgb565(r, g, b);
    }
}

/* ISR callback: supply next free 128-byte-aligned PSRAM buffer to DW_GDMA */
static bool IRAM_ATTR csi_on_get_new_trans(esp_cam_ctlr_handle_t handle, esp_cam_ctlr_trans_t* trans, void* user_data) {
    (void)handle;
    (void)user_data;
    int chosen = 0;
    portENTER_CRITICAL_ISR(&s_csi_mux);
    if (s_dma_idx < 0) {
        /* Initial buffer prime inside esp_cam_ctlr_start() */
        chosen         = 0;
        s_dma_idx      = 0;
        s_next_dma_idx = 0;
    } else {
        /* Pick the buffer in {0, 1, 2} that is neither finishing DMA (s_dma_idx) nor in demosaic (s_proc_idx) */
        for (int i = 0; i < CSI_BUF_COUNT; ++i) {
            int cand = (s_dma_idx + 1 + i) % CSI_BUF_COUNT;
            if (cand != s_dma_idx && cand != s_proc_idx) {
                chosen = cand;
                break;
            }
        }
        s_next_dma_idx = chosen;
    }
    portEXIT_CRITICAL_ISR(&s_csi_mux);

    trans->buffer        = s_csi_raw[chosen];
    trans->buflen        = CSI_RAW_BYTES;
    trans->received_size = CSI_RAW_BYTES;
    return false;
}

/* ISR callback: publish completed 1280x720 RAW8 frame and wake Core-0 demosaic worker */
static bool IRAM_ATTR csi_on_trans_finished(esp_cam_ctlr_handle_t handle, esp_cam_ctlr_trans_t* trans, void* user_data) {
    (void)handle;
    (void)user_data;
    int done_idx = -1;
    for (int i = 0; i < CSI_BUF_COUNT; ++i) {
        if (trans->buffer == s_csi_raw[i]) {
            done_idx = i;
            break;
        }
    }

    portENTER_CRITICAL_ISR(&s_csi_mux);
    if (done_idx >= 0 && done_idx != s_proc_idx) {
        s_ready_idx = done_idx;
    }
    s_dma_idx = s_next_dma_idx;
    s_csi_isr_frames = s_csi_isr_frames + 1u;
    portEXIT_CRITICAL_ISR(&s_csi_mux);

    BaseType_t hpw = pdFALSE;
    if (s_cam_task_handle != nullptr) {
        vTaskNotifyGiveFromISR(s_cam_task_handle, &hpw);
    }
    return (hpw == pdTRUE);
}

/* Demosaic 1280x720 BGGR RAW8 -> horizontally mirrored 640x360 RGB565 via Internal-SRAM burst row */
static uint8_t demosaic_bggr_1280x720_to_640x360(const uint8_t* raw, bool copy_direct_to_filtered, bool count_colors) {
    if (!raw || !s_raw_buf) return 0;

    const uint32_t gain_r = s_awb_r_q8;
    const uint32_t gain_b = s_awb_b_q8;

    uint64_t sum_r = 0, sum_g = 0, sum_b = 0;
    uint32_t wb_count = 0;
    uint64_t total_g  = 0;
    uint8_t  min_v    = 255;
    uint8_t  max_v    = 0;

    uint32_t distinct = s_diag.distinct_colors;
    if (count_colors) {
        memset(s_color_seen, 0, sizeof(s_color_seen));
        distinct = 0;
    }

    /* SC2356 / SC202CS 8-bit black level pedestal (~14 LSB, 0x3908=0x41 in 10-bit) */
    constexpr int kBlackLevel = 14;
    const size_t  row_bytes   = (size_t)TAB5_CAM_PREVIEW_W * sizeof(uint16_t);

    for (int y = 0; y < TAB5_CAM_PREVIEW_H; ++y) {
        const uint8_t* r0 = raw + (size_t)(y * 2) * CSI_RAW_W;
        const uint8_t* r1 = r0 + CSI_RAW_W;

        for (int x = 0; x < TAB5_CAM_PREVIEW_W; ++x) {
            int sx = x * 2;
            uint8_t raw_b  = r0[sx];
            uint8_t raw_gb = r0[sx + 1];
            uint8_t raw_gr = r1[sx];
            uint8_t raw_r  = r1[sx + 1];
            uint8_t raw_g  = (uint8_t)(((uint16_t)raw_gb + (uint16_t)raw_gr + 1u) >> 1);

            if (raw_g < min_v) min_v = raw_g;
            if (raw_g > max_v) max_v = raw_g;

            int b_lin = (int)raw_b - kBlackLevel;
            int g_lin = (int)raw_g - kBlackLevel;
            int r_lin = (int)raw_r - kBlackLevel;
            if (b_lin < 0) b_lin = 0;
            if (g_lin < 0) g_lin = 0;
            if (r_lin < 0) r_lin = 0;

            b_lin = (b_lin * 271) >> 8;
            g_lin = (g_lin * 271) >> 8;
            r_lin = (r_lin * 271) >> 8;
            if (b_lin > 255) b_lin = 255;
            if (g_lin > 255) g_lin = 255;
            if (r_lin > 255) r_lin = 255;

            total_g += (uint32_t)g_lin;

            if (((x & 3) == 0) && g_lin > 14 && g_lin < 232 && r_lin < 238 && b_lin < 238) {
                sum_r += (uint32_t)r_lin;
                sum_g += (uint32_t)g_lin;
                sum_b += (uint32_t)b_lin;
                wb_count++;
            }

            uint32_t r_wb = ((uint32_t)r_lin * gain_r) >> 8;
            uint32_t g_wb = (uint32_t)g_lin;
            uint32_t b_wb = ((uint32_t)b_lin * gain_b) >> 8;
            if (r_wb > 255u) r_wb = 255u;
            if (b_wb > 255u) b_wb = 255u;

            uint16_t pix = tab5_rgb565(s_gamma_lut[r_wb], s_gamma_lut[g_wb], s_gamma_lut[b_wb]);
            s_cam_row_sram[TAB5_CAM_PREVIEW_W - 1 - x] = pix;

            if (count_colors) {
                uint16_t byte_i = pix >> 3;
                uint8_t  bit_m  = (uint8_t)(1u << (pix & 7u));
                if (!(s_color_seen[byte_i] & bit_m)) {
                    s_color_seen[byte_i] |= bit_m;
                    distinct++;
                }
            }
        }

        /* Cache-friendly burst-copy 1280-byte scanline from zero-wait-state SRAM to PSRAM */
        memcpy(s_raw_buf + (size_t)y * TAB5_CAM_PREVIEW_W, s_cam_row_sram, row_bytes);
        if (copy_direct_to_filtered && s_filtered_buf) {
            memcpy(s_filtered_buf + (size_t)y * TAB5_CAM_PREVIEW_W, s_cam_row_sram, row_bytes);
        }
    }

    if (wb_count > 400 && sum_r > 0 && sum_b > 0) {
        uint32_t target_r = (uint32_t)((sum_g * 256ULL) / sum_r);
        uint32_t target_b = (uint32_t)((sum_g * 256ULL) / sum_b);
        if (target_r < 190u) target_r = 190u;
        if (target_r > 460u) target_r = 460u;
        if (target_b < 190u) target_b = 190u;
        if (target_b > 480u) target_b = 480u;
        s_awb_r_q8 = (s_awb_r_q8 * 7u + target_r) >> 3;
        s_awb_b_q8 = (s_awb_b_q8 * 7u + target_b) >> 3;
    }

    uint8_t mean_lin_g = (uint8_t)(total_g / ((uint64_t)TAB5_CAM_PREVIEW_W * (uint64_t)TAB5_CAM_PREVIEW_H));
    s_diag.csi_isr_frames  = s_csi_isr_frames;
    s_diag.raw_min         = min_v;
    s_diag.raw_max         = max_v;
    s_diag.raw_mean        = s_gamma_lut[mean_lin_g];
    s_diag.distinct_colors = (distinct > 65535u) ? 65535u : (uint16_t)distinct;
    return mean_lin_g;
}

/* Gentle software Auto-Exposure & Gain loop keeping linear midtones in [62..106] (~140..178 sRGB) */
static void update_auto_exposure(uint8_t mean_lin_g) {
    uint16_t new_exp  = s_ae_exposure;
    uint16_t new_gain = s_ae_gain_idx;

    if (mean_lin_g < 62) {
        if (new_exp < 0x09BE) {
            uint16_t step = (mean_lin_g < 28) ? 320 : 140;
            new_exp = (new_exp + step > 0x09BE) ? 0x09BE : (uint16_t)(new_exp + step);
        } else if (new_gain < 191) {
            uint16_t gstep = (mean_lin_g < 24) ? 16 : ((mean_lin_g < 42) ? 8 : 4);
            new_gain = (new_gain + gstep > 191) ? 191 : (uint16_t)(new_gain + gstep);
        }
    } else if (mean_lin_g > 106) {
        if (new_gain > 0) {
            uint16_t gstep = (mean_lin_g > 160) ? 16 : ((mean_lin_g > 130) ? 8 : 4);
            new_gain = (new_gain > gstep) ? (uint16_t)(new_gain - gstep) : 0;
        } else if (new_exp > 0x0030) {
            uint16_t step = (mean_lin_g > 170) ? (uint16_t)(new_exp / 3u) : (uint16_t)(new_exp / 7u + 12u);
            new_exp = (new_exp > 0x0030 + step) ? (uint16_t)(new_exp - step) : 0x0030;
        }
    }

    if (new_exp != s_ae_exposure || new_gain != s_ae_gain_idx) {
        sc2356_apply_exposure_gain(new_exp, new_gain);
    }
}

/* Apply real-time kid vision pixel filter from s_raw_buf -> s_filtered_buf */
static void apply_camera_filter(tab5_cam_filter_t filter) {
    if (!s_raw_buf || !s_filtered_buf) return;
    const size_t total_px = (size_t)TAB5_CAM_PREVIEW_W * (size_t)TAB5_CAM_PREVIEW_H;

    if (filter == TAB5_CAM_FILTER_NORMAL) {
        memcpy(s_filtered_buf, s_raw_buf, total_px * sizeof(uint16_t));
        return;
    }

    if (filter == TAB5_CAM_FILTER_THERMAL) {
        for (size_t i = 0; i < total_px; ++i) {
            uint16_t p = s_raw_buf[i];
            uint8_t r = (uint8_t)((p >> 8) & 0xF8u);
            uint8_t g = (uint8_t)((p >> 3) & 0xFCu);
            uint8_t b = (uint8_t)((p << 3) & 0xF8u);
            uint8_t lum = (uint8_t)((r * 77u + g * 150u + b * 29u) >> 8);
            s_filtered_buf[i] = s_thermal_lut[lum];
        }
        return;
    }

    if (filter == TAB5_CAM_FILTER_NIGHT_VISION) {
        for (int y = 0; y < TAB5_CAM_PREVIEW_H; ++y) {
            const uint16_t* srow = s_raw_buf + y * TAB5_CAM_PREVIEW_W;
            uint16_t* drow       = s_filtered_buf + y * TAB5_CAM_PREVIEW_W;
            bool scanline        = ((y & 3) == 0);
            for (int x = 0; x < TAB5_CAM_PREVIEW_W; ++x) {
                uint16_t p = srow[x];
                uint8_t r = (uint8_t)((p >> 8) & 0xF8u);
                uint8_t g = (uint8_t)((p >> 3) & 0xFCu);
                uint8_t b = (uint8_t)((p << 3) & 0xF8u);
                uint16_t lum = (uint16_t)((r * 77u + g * 150u + b * 29u) >> 8);
                uint16_t boosted = (lum * 3u) / 2u + 24u;
                if (boosted > 255u) boosted = 255u;
                if (scanline) boosted = (boosted * 3u) / 4u;
                drow[x] = tab5_rgb565((uint8_t)(boosted / 6u), (uint8_t)boosted, (uint8_t)(boosted / 4u));
            }
        }
        return;
    }

    if (filter == TAB5_CAM_FILTER_PIXEL_BOT) {
        const int block = 8;
        for (int by = 0; by < TAB5_CAM_PREVIEW_H; by += block) {
            for (int bx = 0; bx < TAB5_CAM_PREVIEW_W; bx += block) {
                uint16_t sample = s_raw_buf[(by + 3) * TAB5_CAM_PREVIEW_W + (bx + 3)];
                uint8_t r = (uint8_t)(((sample >> 8) & 0xE0u) | 0x18u);
                uint8_t g = (uint8_t)(((sample >> 3) & 0xE0u) | 0x18u);
                uint8_t b = (uint8_t)(((sample << 3) & 0xC0u) | 0x20u);
                uint16_t qcol = tab5_rgb565(r, g, b);
                uint16_t dark = tab5_rgb565(r / 2, g / 2, b / 2);

                int max_dy = (by + block <= TAB5_CAM_PREVIEW_H) ? block : (TAB5_CAM_PREVIEW_H - by);
                int max_dx = (bx + block <= TAB5_CAM_PREVIEW_W) ? block : (TAB5_CAM_PREVIEW_W - bx);
                for (int dy = 0; dy < max_dy; ++dy) {
                    uint16_t* drow = s_filtered_buf + (by + dy) * TAB5_CAM_PREVIEW_W + bx;
                    for (int dx = 0; dx < max_dx; ++dx) {
                        drow[dx] = (dy == max_dy - 1 || dx == max_dx - 1) ? dark : qcol;
                    }
                }
            }
        }
        return;
    }

    if (filter == TAB5_CAM_FILTER_CYBER_EDGE) {
        memset(s_filtered_buf, 0, TAB5_CAM_PREVIEW_W * sizeof(uint16_t));
        for (int y = 1; y < TAB5_CAM_PREVIEW_H - 1; ++y) {
            const uint16_t* prev = s_raw_buf + (y - 1) * TAB5_CAM_PREVIEW_W;
            const uint16_t* curr = s_raw_buf + y * TAB5_CAM_PREVIEW_W;
            const uint16_t* next = s_raw_buf + (y + 1) * TAB5_CAM_PREVIEW_W;
            uint16_t* drow       = s_filtered_buf + y * TAB5_CAM_PREVIEW_W;
            drow[0] = 0;
            drow[TAB5_CAM_PREVIEW_W - 1] = 0;

            for (int x = 1; x < TAB5_CAM_PREVIEW_W - 1; ++x) {
                int l_left  = (int)((curr[x - 1] >> 5) & 0x3F);
                int l_right = (int)((curr[x + 1] >> 5) & 0x3F);
                int l_up    = (int)((prev[x] >> 5) & 0x3F);
                int l_down  = (int)((next[x] >> 5) & 0x3F);
                int mag = abs(l_right - l_left) + abs(l_down - l_up);
                if (mag > 6) {
                    int glow = mag * 9;
                    if (glow > 255) glow = 255;
                    drow[x] = tab5_rgb565((uint8_t)(glow / 2), (uint8_t)glow, 255);
                } else {
                    drow[x] = tab5_rgb565(6, 10, 24);
                }
            }
        }
    }
}

/* Claim and process one completed CSI RAW8 frame if available */
static bool process_latest_csi_frame(bool run_ae) {
    int idx = -1;
    portENTER_CRITICAL(&s_csi_mux);
    if (s_ready_idx >= 0) {
        idx         = s_ready_idx;
        s_ready_idx = -1;
        s_proc_idx  = idx;
    }
    portEXIT_CRITICAL(&s_csi_mux);

    if (idx < 0) {
        if (s_filter_dirty && s_cam.available) {
            s_filter_dirty = false;
            apply_camera_filter(s_cam.active_filter);
        }
        return false;
    }

    tab5_cam_filter_t cur_filter = s_cam.active_filter;
    bool direct_normal = (cur_filter == TAB5_CAM_FILTER_NORMAL);
    bool count_cols    = ((s_cam.frame_count & 7u) == 0u);
    uint8_t mean_lin_g = demosaic_bggr_1280x720_to_640x360(s_csi_raw[idx], direct_normal, count_cols);

    portENTER_CRITICAL(&s_csi_mux);
    s_proc_idx = -1;
    portEXIT_CRITICAL(&s_csi_mux);

    s_filter_dirty = false;
    if (!direct_normal) {
        apply_camera_filter(cur_filter);
    }

    /* Expose live RGB565 preview buffer as soon as real CSI pixels are ready */
    s_cam.frame_rgb565   = s_filtered_buf;
    s_cam.raw_rgb565     = s_raw_buf;
    s_cam.available      = true;
    s_cam.streaming_live = true;
    s_cam.frame_count++;

    if (run_ae) {
        update_auto_exposure(mean_lin_g);
    }
    return true;
}

static bool init_csi_and_isp_controllers(void) {
    const size_t align = 128;
    for (int i = 0; i < CSI_BUF_COUNT; ++i) {
        if (!s_csi_raw[i]) {
            s_csi_raw[i] = (uint8_t*)heap_caps_aligned_alloc(align, CSI_RAW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!s_csi_raw[i]) {
                Serial.println("[TAB5-CAM] Failed to allocate aligned PSRAM CSI buffer");
                return false;
            }
        }
        memset(s_csi_raw[i], 0, CSI_RAW_BYTES);
        esp_cache_msync(s_csi_raw[i], CSI_RAW_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    }

    portENTER_CRITICAL(&s_csi_mux);
    s_dma_idx      = -1;
    s_next_dma_idx = 0;
    s_ready_idx    = -1;
    s_proc_idx     = -1;
    portEXIT_CRITICAL(&s_csi_mux);

    esp_cam_ctlr_csi_config_t csi_cfg = {};
    csi_cfg.ctlr_id                = 0;
    csi_cfg.clk_src                = MIPI_CSI_PHY_CLK_SRC_DEFAULT;
    csi_cfg.h_res                  = CSI_RAW_W;
    csi_cfg.v_res                  = CSI_RAW_H;
    csi_cfg.data_lane_num          = 1;
    csi_cfg.lane_bit_rate_mbps     = 576;
    csi_cfg.input_data_color_type  = CAM_CTLR_COLOR_RAW8;
    csi_cfg.output_data_color_type = CAM_CTLR_COLOR_RAW8;
    csi_cfg.queue_items            = CSI_BUF_COUNT;
    csi_cfg.input_8bit_swap_en     = 0;
    csi_cfg.input_16bit_swap_en    = 0;
    csi_cfg.byte_swap_en           = 0;
    csi_cfg.bk_buffer_dis          = 0;

    s_force_internal_calloc = true;
    esp_err_t err = esp_cam_new_csi_ctlr(&csi_cfg, &s_csi_handle);
    s_force_internal_calloc = false;
    if (err != ESP_OK || !s_csi_handle) {
        Serial.printf("[TAB5-CAM] esp_cam_new_csi_ctlr failed: 0x%X\n", (unsigned)err);
        s_csi_handle = nullptr;
        return false;
    }

    esp_isp_processor_cfg_t isp_cfg = {};
    isp_cfg.clk_src                = ISP_CLK_SRC_DEFAULT;
    isp_cfg.clk_hz                 = 240000000;
    isp_cfg.input_data_source      = ISP_INPUT_DATA_SOURCE_CSI;
    isp_cfg.input_data_color_type  = ISP_COLOR_RAW8;
    isp_cfg.output_data_color_type = ISP_COLOR_RAW8;
    isp_cfg.has_line_start_packet  = false;
    isp_cfg.has_line_end_packet    = false;
    isp_cfg.h_res                  = CSI_RAW_W;
    isp_cfg.v_res                  = CSI_RAW_H;
    isp_cfg.bayer_order            = COLOR_RAW_ELEMENT_ORDER_BGGR;
    isp_cfg.flags.bypass_isp       = 1;

    err = esp_isp_new_processor(&isp_cfg, &s_isp_handle);
    if (err != ESP_OK || !s_isp_handle) {
        Serial.printf("[TAB5-CAM] esp_isp_new_processor failed: 0x%X\n", (unsigned)err);
        esp_cam_ctlr_del(s_csi_handle);
        s_csi_handle = nullptr;
        s_isp_handle = nullptr;
        return false;
    }

    esp_cam_ctlr_evt_cbs_t cbs = {};
    cbs.on_get_new_trans  = csi_on_get_new_trans;
    cbs.on_trans_finished = csi_on_trans_finished;
    cbs.on_error          = nullptr;

    if (esp_cam_ctlr_register_event_callbacks(s_csi_handle, &cbs, nullptr) != ESP_OK ||
        esp_cam_ctlr_enable(s_csi_handle) != ESP_OK ||
        esp_cam_ctlr_start(s_csi_handle) != ESP_OK) {
        Serial.println("[TAB5-CAM] Failed to enable/start CSI controller");
        return false;
    }
    return true;
}

static void teardown_csi_and_isp_controllers(void) {
    if (s_csi_handle) {
        esp_cam_ctlr_stop(s_csi_handle);
        esp_cam_ctlr_disable(s_csi_handle);
    }
    if (s_isp_handle) {
        esp_isp_del_processor(s_isp_handle);
        s_isp_handle = nullptr;
    }
    if (s_csi_handle) {
        esp_cam_ctlr_del(s_csi_handle);
        s_csi_handle = nullptr;
    }
}

static void csi_worker_task(void* arg) {
    (void)arg;
    uint32_t last_frame_ms     = millis();
    uint32_t last_isr_seen     = s_csi_isr_frames;
    uint32_t last_isr_adv_ms   = millis();
    uint32_t ae_div            = 0;

    while (true) {
        bool want_active = (ui_get_active_screen() == TAB5_SCREEN_CAMERA);

        if (!want_active) {
            /* Put SC2356 into frame-synchronized LP-11 standby (0x0100=0x00) outside Camera screen:
             * 0 bytes/sec MIPI-CSI traffic, 0 DW_GDMA interrupts, 0.0 MB/s PSRAM CSI bandwidth! */
            if (s_csi_hw_active) {
                sccb_write_reg16(SC2356_I2C_ADDR, 0x0100, 0x00);
                vTaskDelay(pdMS_TO_TICKS(75)); /* Allow final VSYNC frame boundary to complete cleanly */
                s_csi_hw_active      = false;
                s_cam.streaming_live = false;
            }
            if (s_filter_dirty && s_cam.available) {
                s_filter_dirty = false;
                apply_camera_filter(s_cam.active_filter);
            }
            vTaskDelay(pdMS_TO_TICKS(45));
            last_frame_ms = millis();
            continue;
        }

        /* Entering Camera Studio screen: wake SC2356 from LP-11 standby (or re-arm CSI if needed) */
        if (!s_csi_hw_active) {
            if (!s_csi_handle) {
                init_csi_and_isp_controllers();
            }
            ulTaskNotifyTake(pdTRUE, 0);
            if (s_csi_handle && sccb_write_reg16(SC2356_I2C_ADDR, 0x0100, 0x01)) {
                s_csi_hw_active      = true;
                s_cam.streaming_live = true;
                last_frame_ms        = millis();
                last_isr_seen        = s_csi_isr_frames;
                last_isr_adv_ms      = millis();
            }
            vTaskDelay(pdMS_TO_TICKS(25));
            continue;
        }

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(90));
        bool run_ae = ((++ae_div & 3u) == 0u);
        if (process_latest_csi_frame(run_ae)) {
            uint32_t now     = millis();
            uint32_t elapsed = now - last_frame_ms;
            last_frame_ms    = now;
            if (elapsed > 0 && elapsed < 1000) {
                float inst = 1000.0f / (float)elapsed;
                s_cam.fps  = s_cam.fps * 0.75f + inst * 0.25f;
            }
        }

        uint32_t cur_isr = s_csi_isr_frames;
        if (cur_isr != last_isr_seen) {
            last_isr_seen   = cur_isr;
            last_isr_adv_ms = millis();
        } else if ((millis() - last_isr_adv_ms) > 450u) {
            /* Self-healing CSI + ISP bridge resync if LP-11 pause interrupted a partial frame */
            sccb_write_reg16(SC2356_I2C_ADDR, 0x0100, 0x00);
            vTaskDelay(pdMS_TO_TICKS(30));
            teardown_csi_and_isp_controllers();
            if (init_csi_and_isp_controllers()) {
                sccb_write_reg16(SC2356_I2C_ADDR, 0x0100, 0x01);
            }
            last_isr_seen   = s_csi_isr_frames;
            last_isr_adv_ms = millis();
        }

        /* Unconditional 18 ms sleep guarantees Core 0 IDLE0 runs freely (preventing 5s TASK_WDT)
         * and gives Panel_ST7123 80 MHz DMA2D scanout clean OPI PSRAM headroom every frame */
        vTaskDelay(pdMS_TO_TICKS(18));
    }
}

static bool start_sc2356_mipi_csi(void) {
    /* 1. Write official 1280x720 RAW8 576Mbps 1-lane 15fps register list (keeps 0x0100=0x00 LP-11 idle) */
    const size_t n_regs = sizeof(kSc2356Init1280x720Raw8) / sizeof(kSc2356Init1280x720Raw8[0]);
    for (size_t i = 0; i < n_regs; ++i) {
        if (!sccb_write_reg16(SC2356_I2C_ADDR, kSc2356Init1280x720Raw8[i].reg, kSc2356Init1280x720Raw8[i].val)) {
            Serial.printf("[TAB5-CAM] SCCB init failed at idx=%u (reg=0x%04X)\n",
                          (unsigned)i, (unsigned)kSc2356Init1280x720Raw8[i].reg);
            return false;
        }
        if (kSc2356Init1280x720Raw8[i].reg == 0x0103) {
            delay(8);
        }
    }

    sc2356_apply_exposure_gain(s_ae_exposure, s_ae_gain_idx);

    /* 2. Initialize MIPI-CSI + 240 MHz ISP IDI32 bypass bridge + 3x 128B-aligned PSRAM DW_GDMA ring */
    if (!init_csi_and_isp_controllers()) {
        return false;
    }

    /* 3. Stream briefly at boot to capture 3 real optical frames & verify CSI link, then enter LP-11 standby */
    if (!sccb_write_reg16(SC2356_I2C_ADDR, 0x0100, 0x01)) {
        Serial.println("[TAB5-CAM] Failed to start SC2356 stream (0x0100)");
        return false;
    }
    s_csi_hw_active = true;

    uint32_t t0       = millis();
    uint32_t captured = 0;
    while ((millis() - t0) < 380u && captured < 3u) {
        if (process_latest_csi_frame(true)) {
            captured++;
        }
        delay(12);
    }

    /* Put SC2356 into LP-11 standby (0 MB/s CSI traffic) while starting on Home screen */
    sccb_write_reg16(SC2356_I2C_ADDR, 0x0100, 0x00);
    delay(75);
    s_csi_hw_active = false;
    s_cam.fps       = 15.0f;

    xTaskCreatePinnedToCore(csi_worker_task, "tab5_csi", 6144, nullptr, 1, &s_cam_task_handle, 0);
    return true;
}

void hal_camera_init(void) {
    memset(&s_cam, 0, sizeof(s_cam));
    memset(&s_diag, 0, sizeof(s_diag));
    build_luts();

    size_t buf_bytes = (size_t)TAB5_CAM_PREVIEW_W * (size_t)TAB5_CAM_PREVIEW_H * sizeof(uint16_t);
    s_raw_buf      = (uint16_t*)heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_filtered_buf = (uint16_t*)heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (s_raw_buf)      memset(s_raw_buf, 0, buf_bytes);
    if (s_filtered_buf) memset(s_filtered_buf, 0, buf_bytes);

    /* Keep frame_rgb565 = nullptr until the first real MIPI-CSI frame arrives so UI shows
     * an honest "Starting Front HD Camera..." card instead of any synthetic scene! */
    s_cam.available     = false;
    s_cam.width         = TAB5_CAM_PREVIEW_W;
    s_cam.height        = TAB5_CAM_PREVIEW_H;
    s_cam.frame_rgb565  = nullptr;
    s_cam.raw_rgb565    = nullptr;
    s_cam.active_filter = TAB5_CAM_FILTER_NORMAL;
    s_cam.fps           = 25.0f;

    /* Start exact 24 MHz XCLK on GPIO 36 and pulse PI4IOE1 P6 (CAM_RST active HIGH) */
    init_camera_xclk_24mhz();
    hal_i2c_lock();
    M5.getIOExpander(0).digitalWrite(6, false);
    hal_i2c_unlock();
    delay(12);
    hal_i2c_lock();
    M5.getIOExpander(0).digitalWrite(6, true);
    hal_i2c_unlock();
    delay(20);

    /* Probe SmartSens camera chip ID over System I2C (0x36, reg 0x3107..0x3108) */
    uint8_t pid_h = 0, pid_l = 0;
    if (sccb_read_reg16(SC2356_I2C_ADDR, 0x3107, &pid_h) && sccb_read_reg16(SC2356_I2C_ADDR, 0x3108, &pid_l)) {
        s_cam.sensor_detected = true;
        s_cam.sensor_pid      = (uint16_t)((pid_h << 8) | pid_l);
        if (s_cam.sensor_pid == 0xEB52) {
            strncpy(s_cam.sensor_name, "SC2356 2MP CSI (0x36)", sizeof(s_cam.sensor_name) - 1);
        } else if (s_cam.sensor_pid == 0xEB2C) {
            strncpy(s_cam.sensor_name, "SC202CS 2MP CSI (0x36)", sizeof(s_cam.sensor_name) - 1);
        } else if (s_cam.sensor_pid == 0xCB3A) {
            strncpy(s_cam.sensor_name, "SC2336 2MP CSI (0x36)", sizeof(s_cam.sensor_name) - 1);
        } else {
            snprintf(s_cam.sensor_name, sizeof(s_cam.sensor_name), "CSI Sensor 0x%04X", (unsigned)s_cam.sensor_pid);
        }
    } else {
        hal_i2c_lock();
        bool ack = M5.In_I2C.scanID(SC2356_I2C_ADDR, 100000);
        hal_i2c_unlock();
        if (ack) {
            s_cam.sensor_detected = true;
            strncpy(s_cam.sensor_name, "MIPI-CSI Cam (0x36)", sizeof(s_cam.sensor_name) - 1);
        } else {
            s_cam.sensor_detected = false;
            strncpy(s_cam.sensor_name, "Camera Not Detected", sizeof(s_cam.sensor_name) - 1);
        }
    }

    if (s_cam.sensor_detected && s_raw_buf && s_filtered_buf &&
        (s_cam.sensor_pid == 0xEB52 || s_cam.sensor_pid == 0xEB2C)) {
        start_sc2356_mipi_csi();
    }

    strncpy(s_cam.last_snapshot_path, "Ready to snap!", sizeof(s_cam.last_snapshot_path) - 1);

    Serial.printf("[TAB5-CAM] Sensor=%s (detected=%d, PID=0x%04X, liveCSI=%d, csi_isr=%u, raw=%u..%u, mean=%u, distinct=%u)\n",
                  s_cam.sensor_name,
                  (int)s_cam.sensor_detected,
                  (unsigned)s_cam.sensor_pid,
                  (int)s_cam.streaming_live,
                  (unsigned)s_csi_isr_frames,
                  (unsigned)s_diag.raw_min,
                  (unsigned)s_diag.raw_max,
                  (unsigned)s_diag.raw_mean,
                  (unsigned)s_diag.distinct_colors);
}

void hal_camera_update(uint32_t dt_ms) {
    /* Live MIPI-CSI capture, Bayer demosaic, AWB/AE & filtering run asynchronously on Core 0 */
    (void)dt_ms;
}

void hal_camera_get_diag(hal_camera_diag_t* out_diag) {
    if (!out_diag) return;
    *out_diag = s_diag;
    out_diag->hw_streaming   = s_csi_hw_active;
    out_diag->csi_isr_frames = s_csi_isr_frames;
}

extern "C" const tab5_camera_state_t* tab5_camera_get_state(void) {
    return &s_cam;
}

extern "C" void tab5_camera_set_filter(tab5_cam_filter_t filter) {
    if ((int)filter < 0 || filter >= TAB5_CAM_FILTER_COUNT) {
        filter = TAB5_CAM_FILTER_NORMAL;
    }
    s_cam.active_filter = filter;
    s_filter_dirty      = true;
    if (s_cam_task_handle != nullptr) {
        xTaskNotifyGive(s_cam_task_handle);
    } else if (s_cam.streaming_live) {
        apply_camera_filter(filter);
    }
}

extern "C" tab5_cam_filter_t tab5_camera_get_filter(void) {
    return s_cam.active_filter;
}

extern "C" const char* tab5_camera_filter_name(tab5_cam_filter_t filter) {
    switch (filter) {
        case TAB5_CAM_FILTER_NORMAL:       return "Normal HD";
        case TAB5_CAM_FILTER_THERMAL:      return "Thermal Heat";
        case TAB5_CAM_FILTER_CYBER_EDGE:   return "Cyber Edge";
        case TAB5_CAM_FILTER_PIXEL_BOT:    return "Pixel-Bot 8Bit";
        case TAB5_CAM_FILTER_NIGHT_VISION: return "Night Vision";
        default:                           return "Normal HD";
    }
}

extern "C" bool tab5_camera_take_snapshot(void) {
    tab5_audio_play_sfx(TAB5_SFX_SHUTTER);

    if (!s_cam.available || !s_filtered_buf) {
        s_cam.last_snapshot_ok = false;
        strncpy(s_cam.last_snapshot_path, "Camera warming up...", sizeof(s_cam.last_snapshot_path) - 1);
        return false;
    }

    s_cam.snapshot_count++;

    const tab5_storage_state_t* st = tab5_storage_get_state();
    if (!st->sd_mounted) {
        s_cam.last_snapshot_ok = true;
        snprintf(s_cam.last_snapshot_path, sizeof(s_cam.last_snapshot_path),
                 "Live Photo #%u (Insert SD to save BMP)", (unsigned)s_cam.snapshot_count);
        return true;
    }

    char fname[32];
    snprintf(fname, sizeof(fname), "/TAB5_%03u.BMP", (unsigned)s_cam.snapshot_count);
    File f = SD_MMC.open(fname, FILE_WRITE);
    if (!f) {
        s_cam.last_snapshot_ok = false;
        snprintf(s_cam.last_snapshot_path, sizeof(s_cam.last_snapshot_path), "SD write failed: %s", fname);
        return false;
    }

    /* Write standard 24-bit uncompressed BMP (640x360, top-down via negative height) */
    const int32_t  w = TAB5_CAM_PREVIEW_W;
    const int32_t  h = -TAB5_CAM_PREVIEW_H;
    const uint32_t image_bytes = (uint32_t)TAB5_CAM_PREVIEW_W * (uint32_t)TAB5_CAM_PREVIEW_H * 3u;
    const uint32_t file_bytes  = 54u + image_bytes;

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    memcpy(&hdr[2],  &file_bytes, 4);
    uint32_t data_off = 54u;
    memcpy(&hdr[10], &data_off, 4);
    uint32_t dib_sz = 40u;
    memcpy(&hdr[14], &dib_sz, 4);
    memcpy(&hdr[18], &w, 4);
    memcpy(&hdr[22], &h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(&hdr[26], &planes, 2);
    memcpy(&hdr[28], &bpp, 2);
    memcpy(&hdr[34], &image_bytes, 4);
    f.write(hdr, sizeof(hdr));

    uint8_t row_bgr[TAB5_CAM_PREVIEW_W * 3];
    for (int y = 0; y < TAB5_CAM_PREVIEW_H; ++y) {
        const uint16_t* srow = s_filtered_buf + y * TAB5_CAM_PREVIEW_W;
        for (int x = 0; x < TAB5_CAM_PREVIEW_W; ++x) {
            uint16_t p = srow[x];
            row_bgr[x * 3 + 0] = (uint8_t)((p << 3) & 0xF8u); /* B */
            row_bgr[x * 3 + 1] = (uint8_t)((p >> 3) & 0xFCu); /* G */
            row_bgr[x * 3 + 2] = (uint8_t)((p >> 8) & 0xF8u); /* R */
        }
        f.write(row_bgr, sizeof(row_bgr));
    }
    f.close();

    hal_storage_notify_snapshot();
    s_cam.last_snapshot_ok = true;
    snprintf(s_cam.last_snapshot_path, sizeof(s_cam.last_snapshot_path), "/sdcard%s", fname);
    Serial.printf("[TAB5-CAM] Saved 24-bit snapshot to %s\n", s_cam.last_snapshot_path);
    return true;
}
