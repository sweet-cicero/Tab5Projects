#pragma once

#include <stddef.h>
#include <stdint.h>

// Register settings from M5Stack M5Unit-TOF (MIT).
// https://github.com/m5stack/M5Unit-TOF/tree/main/src/unit
/*
MIT License

Copyright (c) 2024 M5Stack Technology CO LTD

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

template<class Bus>
class GroveTof {
public:
    enum Model { None, VL53L0X, VL53L1X };
    GroveTof(Bus& bus, uint32_t hz) : bus_(bus), hz_(hz) {}

    Model model() const { return model_; }
    uint16_t distance() const { return mm_; }
    bool measured(uint32_t now) const { return mm_ && now == last_ms_; }

    Model probe(bool ack) {
        Model found = None;
        uint8_t id[2];
        // A 16-bit register address would change the VL53L0X sequence register.
        if (ack && bus_.readRegister(Address, 0xc0, id, 1, hz_) && id[0] == 0xee) {
            found = VL53L0X;
        } else if (ack && read16(0x010f, id, 2) && be16(id) == 0xeacc) {
            found = VL53L1X;
        }
        if (found != model_) {
            model_ = found;
            stage_ = Start;
            mm_ = 0;
        }
        return found;
    }

    // Each call checks the sensor once. A timeout forces a new probe.
    bool poll(uint32_t now) {
        if (model_ == None) return false;
        if (stage_ == Start) last_ms_ = now;
        bool ok = model_ == VL53L1X ? pollL1(now) : pollL0(now);
        if (!ok || now - last_ms_ > 400u) {
            probe(false);
            return false;
        }
        return true;
    }

private:
    enum Stage { Start, Boot, Vhv, Phase, Running };
    static constexpr uint8_t Address = 0x29;
    Bus& bus_;
    uint32_t hz_;
    Model model_ = None;
    Stage stage_ = Start;
    uint32_t last_ms_ = 0;
    uint16_t mm_ = 0;
    uint8_t stop_ = 0;

    static uint16_t be16(const uint8_t* p) { return (uint16_t(p[0]) << 8) | p[1]; }

    bool read16(uint16_t reg, uint8_t* data, size_t size) {
        uint8_t index[] = {uint8_t(reg >> 8), uint8_t(reg)};
        if (!bus_.start(Address, false, hz_)) return false;
        bool ok = bus_.write(index, 2) && bus_.restart(Address, true, hz_) && bus_.read(data, size, true);
        return bus_.stop() && ok;
    }

    bool write16(uint16_t reg, const uint8_t* data, size_t size) {
        uint8_t index[] = {uint8_t(reg >> 8), uint8_t(reg)};
        if (!bus_.start(Address, false, hz_)) return false;
        bool ok = bus_.write(index, 2) && bus_.write(data, size);
        return bus_.stop() && ok;
    }

    bool write16(uint16_t reg, uint8_t value) { return write16(reg, &value, 1); }

    bool pollL1(uint32_t now) {
        // Long mode, 2.8 V I/O, active-high data ready and a 100 ms timing budget.
        static constexpr uint8_t config[] = {
            0x00, 0x01, 0x00, 0x01, 0x02, 0x00, 0x02, 0x08, 0x00, 0x08, 0x10, 0x01, 0x01, 0x00,
            0x00, 0x00, 0x00, 0xff, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x0b, 0x00,
            0x00, 0x02, 0x0a, 0x21, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0xc8, 0x00, 0x00,
            0x38, 0xff, 0x01, 0x00, 0x08, 0x00, 0x00, 0x01, 0xcc, 0x0f, 0x01, 0xea, 0x0d, 0x01,
            0x68, 0x00, 0x80, 0x08, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x89, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x01, 0x0f, 0x0d, 0x0e, 0x0e, 0x00, 0x00, 0x02, 0xc7, 0xff,
            0x9B, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
        };
        static_assert(sizeof(config) == 0x87 - 0x2d + 1, "Check the VL53L1X register count.");
        uint8_t status;
        if (stage_ == Start) {
            stage_ = Boot;
            return write16(0x0087, 0x80);
        }
        if (stage_ == Boot) {
            if (!read16(0x00e5, &status, 1)) return false;
            if (!(status & 1)) return true;
            stage_ = Vhv;
            return write16(0x002d, config, sizeof(config)) && write16(0x0087, 0x40);
        }
        if (!read16(0x0031, &status, 1)) return false;
        if (!(status & 1)) return true;
        last_ms_ = now;
        if (stage_ == Vhv) {
            // The first cycle calibrates the sensor. Discard the result.
            uint8_t osc[2];
            if (!write16(0x0086, 1) || !write16(0x0087, 0x80) ||
                !write16(0x0008, 9) || !write16(0x000b, 0) || !read16(0x00de, osc, 2)) return false;
            // The period in oscillator ticks is 120 ms times the oscillator rate times 1.075.
            const uint32_t period = (be16(osc) & 0x3ffu) * 129u;
            const uint8_t ticks[] = {0, uint8_t(period >> 16), uint8_t(period >> 8), uint8_t(period)};
            stage_ = Running;
            return period && write16(0x006c, ticks, 4) && write16(0x0087, 0x40);
        }
        uint8_t data[15];
        if (!read16(0x0089, data, sizeof(data)) || !write16(0x0086, 1)) return false;
        const uint16_t mm = be16(data + 13);
        mm_ = (data[0] & 0x1f) == 9 && mm <= 4000 ? (mm < 40 ? 40 : mm) : 0;
        return true;
    }

    bool write8(uint8_t reg, uint8_t value) { return bus_.writeRegister8(Address, reg, value, hz_); }

    bool change8(uint8_t reg, uint8_t mask, uint8_t value) {
        uint8_t v;
        return bus_.readRegister(Address, reg, &v, 1, hz_) && write8(reg, (v & ~mask) | value);
    }

    bool stopVariable(bool restore) {
        // The VL53L0X stores its factory stop value on a private register page.
        return write8(0x80, 1) && write8(0xff, 1) && write8(0, 0) &&
               (restore ? write8(0x91, stop_) : bus_.readRegister(Address, 0x91, &stop_, 1, hz_)) &&
               write8(0, 1) && write8(0xff, 0) && write8(0x80, 0);
    }

    bool pollL0(uint32_t now) {
        static constexpr uint8_t settings[][2] = {
            {0xFF, 0x01}, {0x00, 0x00}, {0xFF, 0x00}, {0x09, 0x00}, {0x10, 0x00}, {0x11, 0x00},
            {0x24, 0x01}, {0x25, 0xFF}, {0x75, 0x00}, {0xFF, 0x01}, {0x4E, 0x2C}, {0x48, 0x00},
            {0x30, 0x20}, {0xFF, 0x00}, {0x30, 0x09}, {0x54, 0x00}, {0x31, 0x04}, {0x32, 0x03},
            {0x40, 0x83}, {0x46, 0x25}, {0x60, 0x00}, {0x27, 0x00}, {0x50, 0x06}, {0x51, 0x00},
            {0x52, 0x96}, {0x56, 0x08}, {0x57, 0x30}, {0x61, 0x00}, {0x62, 0x00}, {0x64, 0x00},
            {0x65, 0x00}, {0x66, 0xA0}, {0xFF, 0x01}, {0x22, 0x32}, {0x47, 0x14}, {0x49, 0xFF},
            {0x4A, 0x00}, {0xFF, 0x00}, {0x7A, 0x0A}, {0x7B, 0x00}, {0x78, 0x21}, {0xFF, 0x01},
            {0x23, 0x34}, {0x42, 0x00}, {0x44, 0xFF}, {0x45, 0x26}, {0x46, 0x05}, {0x40, 0x40},
            {0x0E, 0x06}, {0x20, 0x1A}, {0x43, 0x40}, {0xFF, 0x00}, {0x34, 0x03}, {0x35, 0x44},
            {0xFF, 0x01}, {0x31, 0x04}, {0x4B, 0x09}, {0x4C, 0x05}, {0x4D, 0x04}, {0xFF, 0x00},
            {0x44, 0x00}, {0x45, 0x20}, {0x47, 0x08}, {0x48, 0x28}, {0x67, 0x00}, {0x70, 0x04},
            {0x71, 0x01}, {0x72, 0xFE}, {0x76, 0x00}, {0x77, 0x00}, {0xFF, 0x01}, {0x0D, 0x01},
            {0xFF, 0x00}, {0x80, 0x01}, {0x01, 0xF8}, {0xFF, 0x01}, {0x8E, 0x01}, {0x00, 0x01},
            {0xFF, 0x00}, {0x80, 0x00},
        };
        if (stage_ == Start) {
            if (!change8(0x89, 1, 1) || !write8(0x88, 0) || !stopVariable(false) ||
                !change8(0x60, 0x12, 0x12)) return false;
            for (const auto& pair : settings) {
                if (!write8(pair[0], pair[1])) return false;
            }
            stage_ = Vhv;
            return write8(0x0a, 4) && change8(0x84, 0x10, 0) && write8(0x0b, 1) &&
                   write8(1, 1) && write8(0, 0x41);
        }
        uint8_t status;
        if (!bus_.readRegister(Address, 0x13, &status, 1, hz_)) return false;
        if (!(status & 7)) return true;
        last_ms_ = now;
        if (stage_ != Running) {
            if (!write8(0x0b, 1) || !write8(0, 0)) return false;
            if (stage_ == Vhv) {
                stage_ = Phase;
                return write8(1, 2) && write8(0, 1);
            }
            stage_ = Running;
            return write8(1, 0xe8) && stopVariable(true) && write8(0, 2) && write8(0x0b, 1);
        }
        uint8_t data[12];
        if (!bus_.readRegister(Address, 0x14, data, sizeof(data), hz_) || !write8(0x0b, 1)) return false;
        const uint16_t mm = be16(data + 10);
        mm_ = ((data[0] >> 3) & 15) == 11 && mm <= 2000 ? (mm < 30 ? 30 : mm) : 0;
        return true;
    }
};

inline bool tripwireCrossed(uint16_t baseline, uint16_t mm) {
    return baseline >= 400 && mm && mm * 100u < baseline * 72u;
}
