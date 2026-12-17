# M5Stack Tab5 Hardware & Build Specification (`GhostTrap`)

Reference hardware, pinout, I2C address map, optional Port A add-on sensor compatibility, and PlatformIO build configuration for the GhostTrap firmware on the **M5Stack Tab5** (`SKU: K145` / `C145`).

---

## 1. System Architecture Summary

The **M5Stack Tab5** is a 5-inch portable IoT tablet powered by a dual-SoC architecture (**ESP32-P4** application processor + **ESP32-C6** wireless co-processor):

| Subsystem | Hardware Details |
| :--- | :--- |
| **Main MCU** | **Espressif ESP32-P4** dual-core 32-bit RISC-V HP processor (360 MHz on rev `v1.3` silicon) + LP RISC-V core (40 MHz), 2D-DMA, PPA (Pixel Processing Accelerator), MIPI-DSI, MIPI-CSI + ISP, USB 2.0 OTG / USB-Serial-JTAG (`303a:1001`) |
| **Memory** | **16 MB** QIO SPI Flash (80 MHz) + **32 MB** Octal/Hex PSRAM (200 MHz) |
| **Wireless Co-Processor** | **ESP32-C6-MINI-1U** over 4-bit SDIO (`ESP-Hosted` / `esp_wifi_remote`): 2.4 GHz Wi-Fi 6 + Bluetooth 5 (BLE), with software-switched internal 3D or external MMCX antenna (`PI4IOE1 P0`) |
| **Display & Touch** | **5.0-inch IPS LCD** (`720 × 1280` native portrait MIPI-DSI 2-lane panel; 4-way dynamic rotation between `1280 × 720` landscape and `720 × 1280` portrait using a shared `1,843,200`-byte RGB565 backbuffer and `32 × 32` dirty-tile tracking). Auto-detects `ILI9881C + GT911`, `ST7123`, and `ST7121` panel/touch batches via `M5GFX` / `M5Unified`. |
| **Front Camera** | **SmartSens SC2356** (or batch-equivalent `SC202CS`) 2 MP MIPI-CSI camera (`1280 × 720` raw sensor stream, `640 × 360` preview & 24-bit `.BMP` snapshots, `160 × 90` 15 fps (default) or 30 fps `GTC2` color motion clips, `24 × 14` motion grid) |
| **Audio** | **Everest ES7210** dual-microphone ADC (`I2C0 0x40`) + **Everest ES8388** stereo DAC (`I2C0 0x10`) sharing half-duplex `I2S0`; built-in 1 W speaker via **NS4150B** (`PI4IOE1 P1`, automatically muted when 3.5 mm headphones are detected on `PI4IOE1 P7`) |
| **IMU** | **Bosch BMI270** 6-axis accelerometer + gyroscope (`I2C0 0x68` / `0x69`) for vibration detection (`mg`), chip temperature, and 4-way gravity auto-rotation (`350 ms` hysteresis, flat-surface deadzone `|az| > 0.78g`, 1-tap orientation lock) |
| **Power & Clock** | **TI INA226** bus voltage/current/power monitor (`I2C0 0x41`), **IP2326** 2S NP-F550 Li-ion charger, and **Epson RX8130CE** RTC (`I2C0 0x32`) with rechargeable backup supercapacitor |
| **Storage** | **4-bit SDMMC Slot 0** microSD card reader supporting FAT32 and exFAT (read-only formatting policy: firmware never formats cards) |

> **ESP32-P4 Silicon Revision Note:** Early production Tab5 units use **ESP32-P4 revision `v1.3`** (pre-`rev.300` silicon). Always build with `board = m5stack-tab5-p4` (`chip_variant = esp32p4_es`), which boots reliably on `v1.3` silicon. Binaries compiled exclusively for `rev.300+` (`CONFIG_ESP32P4_REV_MIN_300`) are rejected by the `v1.3` ROM bootloader.

---

## 2. Master Pinout & System `I2C0` Map

### 2.1 ESP32-P4 Direct GPIO Assignments

| Subsystem | Signal | ESP32-P4 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **System I2C (`I2C0`)** | `SYS_I2C_SDA` / `SYS_I2C_SCL` | **GPIO 31** / **GPIO 32** | 400 kHz internal bus (`hal_i2c_lock()` protected across cores) |
| **Grove `Port A` (`HY2.0-4P`, optional)** | `EXT_I2C_SDA` / `EXT_I2C_SCL` | **GPIO 53** / **GPIO 54** | Dedicated external I2C bus (`Wire1`) for optional future add-on sensors (empty out of the box); `+5V` enabled via `PI4IOE1 P2` |
| **ExtPort1** | `KB_SDA` / `KB_SCL` / `KB_INT` | **GPIO 0** / **GPIO 1** / **GPIO 50** | External expansion / keyboard header |
| **Display & Touch** | `LCD_BL` / `TP_INT` | **GPIO 22** / **GPIO 23** | PWM backlight (`GPIO 22`), touch IRQ (`GPIO 23`), MIPI-DSI 2-lane PHY |
| **Camera** | `CAM_XCLK` | **GPIO 36** | 24 MHz LEDC clock output; MIPI-CSI PHY |
| **Audio `I2S0` Clocks** | `MCLK` / `BCLK` / `LRCK` | **GPIO 30** / **GPIO 27** / **GPIO 29** | Shared half-duplex clock lines for `ES8388` & `ES7210` |
| **Audio `I2S0` Data** | `DOUT` / `DIN` | **GPIO 26** / **GPIO 28** | `GPIO 26` -> `ES8388` DAC; `GPIO 28` <- `ES7210` dual-mic ADC |
| **MicroSD (`SDMMC0`)** | `CLK` / `CMD` / `D0..D3` | **GPIO 43** / **GPIO 44** / **GPIO 39..42** | 4-bit SDMMC Slot 0 (1-bit 10 MHz fallback on mount retry) |
| **ESP32-C6 (`SDIO`)** | `CLK` / `CMD` / `D0..D3` / `RST` | **GPIO 12** / **GPIO 13** / **GPIO 11..8** / **GPIO 15** | `ESP-Hosted` Wi-Fi 6 + BLE 5 link |
| **RS-485 (`SIT3088`)** | `TX` / `RX` / `DE` | **GPIO 20** / **GPIO 21** / **GPIO 34** | Onboard transceiver (not used by GhostTrap) |

### 2.2 Internal System `I2C0` (`GPIO 31 / 32`) Address Map

| 7-Bit Addr | Device | Function |
| :--- | :--- | :--- |
| `0x10` | **ES8388** | Stereo audio DAC (1 W speaker & 3.5 mm headphone jack) |
| `0x14` / `0x5D` / `0x55` | **GT911** / **ST7123** / **ST7121** | 5-point capacitive touch controller (batch-dependent, auto-detected) |
| `0x32` | **RX8130CE** | Real-time clock (supercapacitor-backed; `VLF` power-loss check) |
| `0x36` | **SC2356 / SC202CS** | 2 MP MIPI-CSI camera SCCB control |
| `0x40` | **ES7210** | 4-channel microphone ADC (front dual-microphone array) |
| `0x41` | **INA226** | Battery / bus voltage, current, and power monitor |
| `0x43` | **PI4IOE5V6408 #1 (`PI4IOE1`)** | `P0` RF antenna (`0`=Internal 3D, `1`=External MMCX), `P1` `SPK_EN` (NS4150B), `P2` `EXT5V_EN`, `P4` `LCD_RST` (open-drain 1.8 V safe), `P5` `TP_RST`, `P6` `CAM_RST`, `P7` `HP_DET` (3.5 mm jack detect) |
| `0x44` | **PI4IOE5V6408 #2 (`PI4IOE2`)** | `P0` `WLAN_PWR_EN` (ESP32-C6), `P3` `USB5V_EN`, `P4` `PWROFF_PULSE`, `P5` `CHG_QC_EN`, `P6` `USBC_DET`, `P7` `CHG_EN` |
| `0x68` / `0x69` | **BMI270** | 6-axis IMU |

---

## 3. Optional External Grove `Port A` (`GPIO 53 / 54`) Add-On Sensor Compatibility

All core GhostTrap sensors (dual microphones, BMI270 IMU, SC2356 camera, ESP32-C6 2.4 GHz radio, INA226 power monitor, and RX8130CE RTC) are built into the Tab5—`Port A` is **completely optional** and left unplugged out of the box. `Port A` (`HY2.0-4P` red socket beside the 3.5 mm headphone jack) runs on a separate external I2C controller (`GPIO 53` = `SDA`, `GPIO 54` = `SCL`, `+5V` supplied via `PI4IOE1 P2`), so optional external addresses such as `0x44` (`SHT40`) do not conflict with internal `PI4IOE2` (`0x44`).

### 3.1 Operating Rules (Optional Add-Ons & `Bench sim`)

1. **Optional add-ons, one sensor at a time (no passive Grove hubs):** No Port A device is needed for normal operation. If connecting an optional add-on sensor later, connect **only one** optional Grove sensor to `Port A` at a time, and turn off the Tab5 while swapping cables. Do **not** use a passive 1-to-3 Grove Hub splitter: optional `U028` (`MLX90614`) requires a `100 kHz` SMBus clock while other optional units run at `400 kHz` I2C, and combining unswitched pull-ups or bus speeds causes read errors.
2. **`Bench sim` defaults to OFF (`sim_enabled = false`):** When `Port A` is left unplugged (the default out-of-the-box setup), the firmware cleanly reports no optional add-on connected rather than fabricating readings. Users may explicitly toggle **`Bench sim off`** -> **`Bench sim on`** on the **Port A** screen to preview optional tools without extra hardware, and **`Capture` (`Arm all sensors`) always ignores simulated readings**.

### 3.2 Supported Optional M5Stack Grove Add-On Units

| 7-Bit Addr | Bus Clock | Sensor IC | Optional M5Stack Add-On Unit | Live Tool & `Capture` (`LOG.CSV`) Support (Optional) |
| :--- | :--- | :--- | :--- | :--- |
| `0x13` | 400 kHz | **Bosch `BMM150`** | Optional M5Stack Mini Magnetometer | **EMF meter** (`Zero magnetic field`, scalar `||B| - |B_tare||` in `mG`); logged in Capture as `capture::Emf` (`256`) |
| `0x30` | 400 kHz | **MEMSIC `MMC5603NJ`** | Optional **M5Stack Unit-Compass (`U134`)** | **EMF meter** (`Zero magnetic field`, scalar `||B| - |B_tare||` in `mG`); logged in Capture as `capture::Emf` (`256`) |
| `0x33` | 400 kHz | **Melexis `MLX90640`** | Optional **M5Stack Unit Thermal (`U016`)** | **Thermal sensor** (`32 × 24` heat map + **`Overlay off`** / **`Overlay on`** in Trap Cam); logged in Capture as `capture::Thermal` (`32`, min/max °C) |
| `0x5A` | 100 kHz | **Melexis `MLX90614`** | Optional **M5Stack Unit NCIR (`U028`)** | **Thermal sensor** (single-spot object & ambient °C; no heat map); logged in Capture as `capture::Ncir` (`64`, spot °C) |
| `0x44` | 400 kHz | **Sensirion `SHT40`** | Optional **M5Stack Unit ENV-IV (`U174`)** | **Port A air reading** (live ambient air temperature °C & relative humidity % display; not a Capture trigger) |
| `0x29` | 400 kHz | **ST `VL53L1X` / `VL53L0X`** | Optional **M5Stack Unit ToF4M (`U172`)** / **Unit ToF (`U010`)** | **Tripwire** (`Arm tripwire` / `Disarm tripwire` distance in `mm`); logged in Capture as `capture::Distance` (`128`, shortest valid `mm`) |

> **Incompatible Optional Add-On Models — Do Not Substitute:**
> - If purchasing an optional thermal camera add-on later, **M5Stack Unit Thermal2 (`U149`)** wraps its sensor behind an internal MCU protocol at `0x32` instead of exposing raw `MLX90640` registers at `0x33`. It **will not work** with `grove_thermal.cpp` — choose optional **Unit Thermal (`U016`)**.
> - **M5Stack Unit NCIR 2 (`U150`)** uses a different internal MCU register protocol and is **not** interchangeable with optional **Unit NCIR (`U028`)**.

---

## 4. Firmware Build, Embedded Assets & Flashing

### 4.1 PlatformIO Configuration (`firmware/platformio.ini`)

`firmware/platformio.ini` configures `pioarduino/platform-espressif32` (`ESP-IDF v5.5.6` + Arduino-ESP32 `3.3.13`) with three project-specific build hooks that must remain intact:

- `extra_scripts = pre:exfat.py` — copies and patches FatFS headers inside `.pio/build/` so exFAT and FAT32 microSD cards share identical struct layouts across Arduino and ESP-IDF without modifying global SDK packages.
- `board_build.embed_files` — embeds `src/hal/boot.pcm` (24 kHz mono startup audio) and `src/ui/ice.rgb` (**Ice Cut** startup artwork) directly into flash `.rodata`.
- `-Wl,--wrap=heap_caps_calloc` — wraps `heap_caps_calloc` alongside `-O3 -DBOARD_HAS_PSRAM -DARDUINO_USB_CDC_ON_BOOT=1 -DARDUINO_USB_MODE=1`.

```bash
# Compile firmware offline
cd firmware
pio run

# Auto-detect attached M5Stack Tab5 (VID:PID 303a:1001) and flash safely
cd ..
./firmware/flash.sh
```

`./firmware/flash.sh` automatically discovers `/dev/serial/by-id/*Espressif_USB_JTAG*` (or falls back to `udevadm` VID:PID `303a:1001` matching so non-Espressif `/dev/ttyACM*` devices such as USB headsets are never touched). Pass `--yes` for non-interactive flashing or `--port /dev/ttyACM*` to override port selection.

### 4.2 Automated Host Verification

```bash
# C++ firmware logger, UI, and storage tests (compiled on host with ASan + UBSan)
python3 -B tests/firmware/run.py

# Browser model, guide sync, SD reader, and offline motion viewer tests
node --test tests/ghosttrap*.test.js
```
