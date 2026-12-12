#pragma once

#include "tab5_hal.h"

constexpr uint32_t NCIR_I2C_HZ = 100000u;
constexpr uint8_t NCIR_AMBIENT = 0x06;
constexpr uint8_t NCIR_OBJECT = 0x07;

float ncir_temperature(uint8_t reg);
bool thermal_probe();
void thermal_reset();
bool thermal_read_grid(tab5_grove_ghost_state_t& state, uint32_t now, float* warm = nullptr);
