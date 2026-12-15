#include "grove_tof.h"
#include <cassert>
#include <cstdio>
#include <cstring>

struct TestBus {
    uint8_t regs[512]{};
    uint16_t index = 0;
    bool active = false;
    bool failed = false;
    bool reading = false;
    bool addressed = false;

    bool start(uint8_t address, bool read, uint32_t hz) {
        assert(address == 0x29 && !read && hz == 400000 && !active);
        active = true;
        addressed = reading = false;
        return true;
    }
    bool write(const uint8_t* p, size_t n) {
        assert(active && !reading);
        if (!addressed) {
            assert(n == 2);
            index = (uint16_t(p[0]) << 8) | p[1];
            addressed = true;
        } else {
            assert(index + n <= sizeof(regs));
            memcpy(regs + index, p, n);
            if (index == 0x86 && *p == 1) regs[0x31] = 0;
        }
        return true;
    }
    bool restart(uint8_t address, bool read, uint32_t hz) {
        assert(address == 0x29 && read && hz == 400000 && active && addressed);
        reading = true;
        return true;
    }
    bool read(uint8_t* p, size_t n, bool nack) {
        assert(reading && nack && index + n <= sizeof(regs));
        if (failed) return false;
        memcpy(p, regs + index, n);
        return true;
    }
    bool stop() {
        assert(active);
        active = false;
        return true;
    }
    bool readRegister(uint8_t address, uint8_t reg, uint8_t* p, size_t n, uint32_t hz) {
        assert(address == 0x29 && hz == 400000 && !active);
        memcpy(p, regs + reg, n);
        return !failed;
    }
    bool writeRegister8(uint8_t address, uint8_t reg, uint8_t value, uint32_t hz) {
        assert(address == 0x29 && hz == 400000 && regs[0xc0] == 0xee);
        regs[reg] = value;
        if (reg == 0x0b && value == 1) regs[0x13] = 0;
        return !failed;
    }
};

int main() {
    TestBus bus;
    using Tof = GroveTof<TestBus>;
    Tof tof(bus, 400000);
    auto& r = bus.regs;
    r[0xc0] = r[0x10f] = 0xea;
    assert(tof.probe(true) == Tof::None);
    r[0x110] = 0xcc;
    assert(tof.probe(true) == Tof::VL53L1X);
    assert(tof.poll(0) && tof.poll(40) && r[0x87] != 0x40);
    r[0xe5] = 1;
    assert(tof.poll(80) && r[0x87] == 0x40 && r[0x4b] == 0x0a && r[0x2e] == 1);
    r[0x31] = r[0xde] = 1;
    assert(tof.poll(200) && !tof.distance() && r[8] == 9 && r[0x6e] == 129 && !r[0x31]);
    uint32_t now = 200;
    auto measure = [&](uint16_t mm, uint8_t status) {
        r[0x31] = 1;
        r[0x89] = status;
        r[0x96] = mm >> 8;
        r[0x97] = mm;
        now += 120;
        assert(tof.poll(now) && !r[0x31]);
        return tof.distance();
    };
    assert(measure(4000, 0xe9) == 4000);
    assert(tof.measured(now));
    assert(tof.poll(now + 40) && tof.distance() == 4000);
    assert(!tof.measured(now + 40));
    assert(tof.probe(true) == Tof::VL53L1X && tof.distance() == 4000);
    assert(!measure(700, 4));
    assert(measure(0, 9) == 40 && measure(12, 9) == 40 && measure(39, 9) == 40 &&
           measure(40, 9) == 40 && !measure(4001, 9));
    assert(measure(900, 9) == 900);
    assert(!tof.poll(now + 401) && !tof.distance() && tof.model() == Tof::None);
    assert(tof.probe(true) == Tof::VL53L1X && tof.poll(1000));
    bus.failed = true;
    assert(!tof.poll(1040) && !bus.active && tof.model() == Tof::None);
    bus.failed = false;

    r[0xc0] = 0xee;
    assert(tof.probe(true) == Tof::VL53L0X && tof.poll(1200) && r[0] == 0x41);
    r[0x13] = 4;
    assert(tof.poll(1240) && r[0] == 1);
    r[0x13] = 4;
    assert(tof.poll(1280) && r[0] == 2);
    r[0x13] = 4;
    r[0x14] = 11 << 3;
    r[0x1e] = 0;
    r[0x1f] = 18;
    assert(tof.poll(1300) && tof.distance() == 30 && !r[0x13]);
    r[0x13] = 4;
    r[0x14] = 11 << 3;
    r[0x1e] = 2;
    r[0x1f] = 88;
    assert(tof.poll(1320) && tof.distance() == 600 && !r[0x13]);
    r[0x13] = 4;
    r[0x14] = 4 << 3;
    assert(tof.poll(1360) && !tof.distance());
    assert(tof.probe(false) == Tof::None && !tof.distance());
    assert(!tripwireCrossed(399, 100) && !tripwireCrossed(400, 0));
    assert(!tripwireCrossed(400, 288) && tripwireCrossed(400, 287));
    puts("Port A distance and tripwire checks passed");
}
