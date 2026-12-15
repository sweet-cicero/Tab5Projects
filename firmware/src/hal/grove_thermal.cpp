#include "grove_thermal.h"
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

extern "C" {
#include <MLX90640_I2C_Driver.h>
}

float ncir_temperature(uint8_t reg) {
    uint8_t data[3];
    if (!M5.Ex_I2C.readRegister(0x5A, reg, data, sizeof(data), NCIR_I2C_HZ)) return NAN;
    // The SMBus checksum includes both address bytes and the command.
    const uint8_t packet[] = {0xB4, reg, 0xB5, data[0], data[1]};
    uint8_t crc = 0;
    for (uint8_t byte : packet) {
        crc ^= byte;
        for (int i = 0; i < 8; ++i) {
            crc = (crc << 1) ^ ((crc & 0x80u) ? 0x07u : 0u);
        }
    }
    if (crc != data[2] || (data[1] & 0x80u)) return NAN;
    const float c = (data[0] | (data[1] << 8)) * 0.02f - 273.15f;
    if (reg == NCIR_AMBIENT) return c >= -40 && c <= 125 ? c : NAN;
    return c >= -70 && c <= 380 ? c : NAN;
}

static constexpr uint8_t kThermal = 0x33;
static constexpr uint32_t kThermalHz = 400000u;

extern "C" int MLX90640_I2CRead(uint8_t address, uint16_t reg, uint16_t count, uint16_t* out) {
    auto& bus = M5.Ex_I2C;
    while (count) {
        const uint16_t words = count > 32 ? 32 : count;
        const uint8_t command[] = {uint8_t(reg >> 8), uint8_t(reg)};
        uint8_t bytes[64];
        if (!bus.start(address, false, kThermalHz)) return -MLX90640_I2C_NACK_ERROR;
        const bool ok = bus.write(command, 2) && bus.restart(address, true, kThermalHz) &&
                        bus.read(bytes, words * 2, true);
        if (!bus.stop() || !ok) return -MLX90640_I2C_NACK_ERROR;
        for (int i = 0; i < words; ++i) *out++ = (bytes[2*i] << 8) | bytes[2*i+1];
        reg += words;
        count -= words;
    }
    return 0;
}

extern "C" int MLX90640_I2CWrite(uint8_t address, uint16_t reg, uint16_t value) {
    const uint8_t bytes[] = {uint8_t(reg >> 8), uint8_t(reg), uint8_t(value >> 8), uint8_t(value)};
    auto& bus = M5.Ex_I2C;
    if (!bus.start(address, false, kThermalHz)) return -MLX90640_I2C_NACK_ERROR;
    const bool ok = bus.write(bytes, sizeof(bytes));
    return bus.stop() && ok ? 0 : -MLX90640_I2C_NACK_ERROR;
}

extern "C" int MLX90640_I2CGeneralReset() {
    // A general reset would also reset other Port A devices.
    return -MLX90640_I2C_WRITE_ERROR;
}

struct ThermalCamera {
    paramsMLX90640 calibration;
    uint16_t serial[3];
    uint16_t frame[834];
    float grid[MLX90640_PIXEL_NUM];
    uint8_t pages;
    uint32_t last_page;
    uint32_t last_frame;
    bool ready;
};

static ThermalCamera* camera;

void thermal_reset() {
    if (camera) camera->ready = false;
}

bool thermal_probe() {
    uint16_t serial[3];
    if (MLX90640_I2CRead(kThermal, 0x2407, 3, serial)) return false;
    if (camera && camera->ready && !memcmp(serial, camera->serial, sizeof(serial))) return true;
    if (!camera) {
        camera = static_cast<ThermalCamera*>(heap_caps_calloc(1, sizeof(ThermalCamera),
                                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!camera) return false;
    }
    camera->ready = false;
    // Use the frame buffer for the factory calibration data during setup.
    auto* ee = camera->frame;
    if (MLX90640_DumpEE(kThermal, ee) || memcmp(serial, ee + 7, sizeof(serial)) ||
        !ee[48] || ee[48] == 0xFFFF || !(ee[51] >> 8) || !(ee[50] & 0x3FF) ||
        MLX90640_ExtractParameters(ee, &camera->calibration)) return false;
    // At 8 Hz the bus can transfer a full subpage before the next conversion.
    if (MLX90640_SetRefreshRate(kThermal, 4) ||
        MLX90640_I2CWrite(kThermal, MLX90640_STATUS_REG, MLX90640_INIT_STATUS_VALUE)) return false;
    memcpy(camera->serial, serial, sizeof(serial));
    camera->pages = 0;
    camera->last_frame = 0;
    camera->ready = true;
    return true;
}

bool thermal_read_grid(tab5_grove_ghost_state_t& state, uint32_t now, float* warm) {
    // A previous frame can stay on screen. Only a new full frame supplies a log entry.
    if (warm) *warm = NAN;
    if (!camera || !camera->ready) return false;
    auto& sensor = *camera;
    uint16_t status;
    if (MLX90640_I2CRead(kThermal, MLX90640_STATUS_REG, 1, &status)) {
        thermal_reset();
        return false;
    }
    // Never combine a delayed subpage with an old half of the image.
    if (now - sensor.last_page >= 500) sensor.pages = 0;
    const bool fresh = sensor.last_frame && now - sensor.last_frame < 750;
    if (!MLX90640_GET_DATA_READY(status)) return fresh;

    auto* frame = sensor.frame;
    const int page = MLX90640_GetFrameData(kThermal, frame);
    if (page < 0 || !frame[778] ||
        MLX90640_I2CRead(kThermal, MLX90640_STATUS_REG, 1, &status) ||
        MLX90640_GET_DATA_READY(status)) {
        sensor.pages = 0;
        sensor.last_frame = 0;
        return false;
    }

    auto& calibration = sensor.calibration;
    const float ambient = MLX90640_GetTa(frame, &calibration);
    // Assume a matte surface and reflected radiation at the sensor ambient temperature.
    MLX90640_CalculateTo(frame, &calibration, 0.95f, ambient, sensor.grid);
    sensor.last_page = now;
    sensor.pages |= 1u << page;
    if (sensor.pages != 3) return fresh;
    sensor.pages = 0;
    const int chess = (frame[832] & MLX90640_CTRL_MEAS_MODE_MASK) != 0;
    MLX90640_BadPixelsCorrection(calibration.brokenPixels, sensor.grid, chess, &calibration);
    MLX90640_BadPixelsCorrection(calibration.outlierPixels, sensor.grid, chess, &calibration);
    sensor.last_frame = 0;
    if (!isfinite(ambient)) return false;
    float minimum = 300.0f, maximum = -40.0f;
    for (float& pixel : sensor.grid) {
        if (!isfinite(pixel)) return false;
        if (pixel < -40.0f) pixel = -40.0f;
        if (pixel > 300.0f) pixel = 300.0f;
        if (pixel < minimum) minimum = pixel;
        if (pixel > maximum) maximum = pixel;
    }
    memcpy(state.thermal_grid_c, sensor.grid, sizeof(sensor.grid));
    state.ambient_temp_c = ambient;
    state.spot_temp_c = minimum;
    if (warm) *warm = maximum;
    sensor.last_frame = now;
    return true;
}
