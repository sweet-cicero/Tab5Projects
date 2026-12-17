#pragma once

#include <stdint.h>

namespace capture {
// Each GT4 row stores one second. A missing sample differs from a measured zero.
enum Measurement {
    Ambient, Humidity, ImuTemp, Millivolts, Milliamps, Milliwatts, Battery, Charging,
    AccelX, AccelY, AccelZ, GyroX, GyroY, GyroZ, Pitch, Roll, Yaw,
    FieldX, FieldY, FieldZ, WifiRssi, BleRssi, Balance, SoundRise, ToneHz, AudioLead,
    MeasurementCount
};
constexpr int16_t MissingValue = INT16_MIN;
constexpr int LogFields = 21 + MeasurementCount;
constexpr char MeasurementColumns[] =
    "cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,ambient_C10,rh10,imu_C10,mV,mA,mW,battery_pct,charging,"
    "ax_mg,ay_mg,az_mg,gx_dps10,gy_dps10,gz_dps10,pitch10,roll10,yaw10,"
    "mx_uT10,my_uT10,mz_uT10,wifi_rssi,ble_rssi,balance_pct,rise_dB10,tone_Hz,audio_lead_ms,crc32\n";

struct Measurements {
    int16_t data[MeasurementCount];
    Measurements() { for (auto &value : data) value = MissingValue; }
    bool any() const {
        for (auto value : data) if (value != MissingValue) return true;
        return false;
    }
};
} // namespace capture
