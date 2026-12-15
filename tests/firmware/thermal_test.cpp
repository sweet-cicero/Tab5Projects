#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

struct ThermalBus {
    uint16_t registers[0x8010] = {};
    uint16_t reg;
    bool connected = true;
    uint8_t packet[3] = {0xD2, 0x3A, 0x30};

    bool readRegister(uint8_t addr, uint8_t cmd, uint8_t* data, size_t len, uint32_t hz) {
        assert(addr == 0x5A && cmd == 7 && len == 3 && hz == 100000);
        memcpy(data, packet, 3);
        return connected;
    }
    bool start(uint8_t addr, bool read, uint32_t hz) {
        assert(addr == 0x33 && !read && hz == 400000);
        return connected;
    }
    bool restart(uint8_t addr, bool read, uint32_t hz) {
        assert(addr == 0x33 && read && hz == 400000);
        return connected;
    }
    bool stop() { return connected; }
    bool write(const uint8_t* bytes, size_t n) {
        assert(n == 2 || n == 4);
        reg = (bytes[0] << 8) | bytes[1];
        if (n == 4) registers[reg] = (bytes[2] << 8) | bytes[3];
        return connected;
    }
    bool read(uint8_t* bytes, size_t n, bool nack) {
        assert(n <= 64 && n % 2 == 0 && nack);
        for (size_t i = 0; i < n; i += 2) {
            bytes[i] = registers[reg] >> 8;
            bytes[i + 1] = registers[reg++];
        }
        return connected;
    }
};

struct { ThermalBus Ex_I2C; } M5;
constexpr int MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
void* heap_caps_calloc(size_t n, size_t size, int) { return calloc(n, size); }

#include "grove_thermal.cpp"
extern "C" {
#include <MLX90640_API.c>
}

int main() {
    auto& bus = M5.Ex_I2C;
    // The MLX90614 datasheet gives this packet in Figure 6.
    assert(fabsf(ncir_temperature(NCIR_OBJECT) - 28.01f) < 0.001f);
    bus.packet[2] ^= 1;
    assert(isnan(ncir_temperature(NCIR_OBJECT)));

    tab5_grove_ghost_state_t state{};
    assert(!thermal_probe());
    // A uniform 25 C test target has zero net infrared signal at 25 C ambient.
    auto* ee = bus.registers + 0x2400;
    ee[7] = 123;
    ee[33] = 32000;
    ee[48] = 1;
    ee[49] = 16384;
    ee[50] = 8;
    ee[51] = 0x0100;
    ee[52] = 0x1111;
    for (int i = 0; i < 768; ++i) ee[64 + i] = 2;
    auto* frame = bus.registers + 0x0400;
    frame[768] = 8000;
    frame[778] = 1;
    frame[800] = 1000;
    frame[810] = 0xC000;
    assert(thermal_probe());
    assert(!thermal_read_grid(state, 1));
    bus.registers[0x8000] = 8;
    assert(!thermal_read_grid(state, 125));
    bus.registers[0x8000] = 9;
    assert(thermal_read_grid(state, 250));
    assert(fabsf(state.ambient_temp_c - 25) < 0.001f);
    for (float c : state.thermal_grid_c) assert(fabsf(c - 25) < 0.001f);
    assert(thermal_read_grid(state, 300));
    assert(!thermal_read_grid(state, 1100));
    bus.registers[0x8000] = 8;
    assert(!thermal_read_grid(state, 1250));
    bus.registers[0x8000] = 9;
    assert(!thermal_read_grid(state, 2250));
    bus.registers[0x8000] = 8;
    assert(thermal_read_grid(state, 2375));
    // Single clear-sky (< -40 C) or hot-spot (> 300 C) pixels clamp rather than dropping the frame.
    camera->calibration.gainEE = 200;
    frame[0] = uint16_t(-900); // ~ -75 C on subpage 0 -> clamps to -40 C
    frame[32] = 20000;         // ~ +348 C on subpage 1 -> clamps to +300 C
    float warm = NAN;
    bus.registers[0x8000] = 8;
    assert(!thermal_read_grid(state, 3200, &warm));
    bus.registers[0x8000] = 9;
    assert(thermal_read_grid(state, 3325, &warm));
    assert(state.spot_temp_c == -40.0f && warm == 300.0f);
    assert(fabsf(state.thermal_grid_c[100] - 25.0f) < 0.001f);
    bus.connected = false;
    assert(!thermal_read_grid(state, 2400));
    assert(isnan(ncir_temperature(NCIR_OBJECT)));
    puts("Port A thermal checks passed");
}
