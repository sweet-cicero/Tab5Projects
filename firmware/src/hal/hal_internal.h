/**
 * @file hal_internal.h
 * @brief Internal subsystem hooks & shared I2C0 bus mutex for DonniesTab5 HAL modules
 */

#pragma once

#include "tab5_hal.h"

void hal_i2c_lock(void);
void hal_i2c_unlock(void);

void hal_imu_init(void);
void hal_imu_update(uint32_t dt_ms);

void hal_wireless_init(void);
void hal_wireless_update(void);

void hal_camera_init(void);
void hal_camera_update(uint32_t dt_ms);

typedef struct {
    bool     hw_streaming;
    uint32_t csi_isr_frames;
    uint8_t  raw_min;
    uint8_t  raw_max;
    uint8_t  raw_mean;
    uint16_t distinct_colors;
    uint16_t exposure_lines;
    uint16_t gain_x100;
    float    motion_pct;
} hal_camera_diag_t;

void hal_camera_get_diag(hal_camera_diag_t* out_diag);

void hal_audio_init(void);
void hal_audio_update(void);

void hal_power_storage_init(void);
void hal_power_storage_update(uint32_t now_ms);
void hal_storage_notify_snapshot(void);
void hal_power_set_grove_i2c_active(bool active);

void hal_ghost_init(void);
void hal_ghost_fast_imu_hook(void);
