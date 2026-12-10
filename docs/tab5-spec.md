# M5Stack Tab5 Hardware & Toolchain Specification (`DonniesTab5`)

> **Hardware Status on Host Machine:** Physically attached, verified live via USB-C (`USB-Serial/JTAG`), and **authorized by user for direct firmware flashing & serial boot verification**.

---

## 1. Attached Device & Host Environment Summary

### 1.1 Physically Attached M5Stack Tab5 (Probed Live)
| Property | Verified Value |
| :--- | :--- |
| **USB VID:PID** | `303a:1001` (`Espressif USB JTAG/serial debug unit`) |
| **Serial Port Device** | `/dev/ttyACM1` *(Note: `/dev/ttyACM0` is an HP HyperX wireless headset — **always target `/dev/ttyACM1` or the `by-id` symlink!**)* |
| **Stable `by-id` Symlink** | `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00` |
| **Permissions** | Current user (`sweet_cicero`) is in `uucp` group and has `rw-` ACL on `/dev/ttyACM1` (no `sudo` required) |
| **Detected SoC & Silicon Rev** | **ESP32-P4 (`revision v1.3` — pre-rev.300 silicon!)**, Dual-Core RISC-V + LP Core, 40 MHz crystal |
| **MAC Address** | `e8:f6:0a:e2:f7:1b` |
| **Onboard Flash** | **16 MB** QIO (`Manufacturer: 46, Device: 4018`) |
| **Onboard PSRAM** | **32 MB** Octal / Hex PSRAM (200 MHz) |

> **CRITICAL SILICON REVISION NOTE FOR `fw-hal`:**
> `esptool` confirmed this physical unit is **ESP32-P4 revision `v1.3`** (i.e. `< v3.0`, pre-rev.300 silicon).
> - **In PlatformIO (`pioarduino/platform-espressif32` v55.03.313, pre-installed locally):** Use `board = m5stack-tab5-p4` (`chip_variant = esp32p4_es`, 360 MHz, 16 MB QIO Flash, `variant = m5stack_tab5`). Do **not** use `esp32-p4_r3` (`rev.300/301`), or the rev v1.3 ROM bootloader will reject the binary!
> - **In ESP-IDF v5.5:** Ensure `CONFIG_ESP32P4_REV_MIN_1=y` / `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` (do not set `REV_MIN_300`).

### 1.2 Installed Toolchains & Tools on This Linux Host
| Tool / Package | Path / Version | Notes |
| :--- | :--- | :--- |
| **PlatformIO Core (`pio`)** | `/home/sweet_cicero/.local/bin/pio` (`6.2.0`) | Ready to run immediately |
| **Platform `espressif32` (`pioarduino`)** | `~/.platformio/platforms/espressif32` (`55.03.313`) | Pre-installed! Includes `boards/m5stack-tab5-p4.json` and both `arduino` + `espidf` builders |
| **RISC-V Toolchain** | `~/.platformio/packages/toolchain-riscv32-esp/bin/riscv32-esp-elf-gcc` (`14.4.0`) | Pre-installed |
| **ESP-IDF Framework (via PIO)** | `~/.platformio/packages/framework-espidf` (`v5.5` / `3.50506`) | Pre-installed with ESP32-P4 support |
| **Arduino-ESP32 Framework (via PIO)** | `~/.platformio/packages/framework-arduinoespressif32` (`3.3.13`) + `framework-arduinoespressif32-libs/esp32p4_es` | Pre-installed! Has `variants/m5stack_tab5/pins_arduino.h` and `hosted` (ESP-Hosted C6) |
| **`esptool`** | `~/.platformio/penv/bin/python ~/.platformio/packages/tool-esptoolpy/esptool.py` (`v5.6.0`) | Pre-installed & tested against `/dev/ttyACM1` |
| **CMake & Ninja** | `/usr/bin/cmake` (`4.5.1`), `/usr/bin/ninja` (`1.13.2`), `~/.platformio/packages/tool-cmake`, `tool-ninja` | Pre-installed |
| **Python / Node** | `python3` `3.15.2` (plus `~/.platformio/penv/bin/python`), `node` `v26.13.1`, `npm`/`npx` `11.20.0` | Network & GitHub HTTPS (`git` `2.56.1`, `curl`) verified online |
| **Headless Browser (for QA)** | `/usr/bin/chromium` (`Chromium 158.0`) | Available for headless screenshots/DOM checks |

---

## 2. Official M5Stack Tab5 Hardware Architecture & Capabilities

The **M5Stack Tab5** (`SKU: K145` / `C145`) is a 5-inch portable smart IoT tablet terminal powered by a dual-SoC architecture (**ESP32-P4** + **ESP32-C6**). In **Donnie's PKE Meter & EVP Evidence Tablet**, every onboard subsystem—plus hot-pluggable **Grove Port A (`GPIO 53/54`)** paranormal sensor upgrades—is driven at **50–60 FPS** across the 6 interactive web mockups and the bare-metal on-device firmware.

### 2.1 Compute & Memory
- **Main Application MCU:** **Espressif ESP32-P4**
  - Dual-core 32-bit RISC-V HP processor (360 MHz on rev v1.3; up to 400 MHz on rev v3.0+) + Single-core 32-bit RISC-V LP core (40 MHz).
  - Hardware accelerators: 2D-DMA, PPA (Pixel Processing Accelerator), JPEG codec, H.264 encoder, MIPI-DSI host, MIPI-CSI host + ISP, USB 2.0 OTG High-Speed.
  - **Flash:** 16 MB SPI Flash (QIO, 80 MHz).
  - **PSRAM:** 32 MB High-Speed PSRAM (200 MHz) — ample room for double/triple 1280×720 RGB565 framebuffers (`1280 * 720 * 2 = 1.84 MB` each), camera buffers, and audio FFT buffers.
- **Wireless Co-Processor:** **Espressif ESP32-C6-MINI-1U** (connected to ESP32-P4 over 4-bit SDIO via `ESP-Hosted` / `esp_wifi_remote`)
  - **2.4 GHz Wi-Fi 6** (802.11ax / b / g / n)
  - **Bluetooth 5 (BLE)** + **802.15.4 (Thread / Zigbee)**
  - Software-switchable antenna path via IO Expander (`PI4IOE1 P0`): internal 3D antenna or external MMCX antenna connector.

### 2.2 5-Inch HD Display & Multi-Touch (4-Way Rotatable `1280×720` <-> `720×1280`)
- **Display Panel:** **5.0-inch IPS LCD**, native portrait **`720 × 1280`** MIPI-DSI scanout supporting zero-reallocation **4-way dynamic orientation** (`rot=0` Portrait `720×1280`, `rot=1` Landscape `1280×720` boot default, `rot=2` Inverted Portrait `720×1280`, `rot=3` Inverted Landscape `1280×720`) with a single shared `1,843,200`-byte RGB565 working backbuffer and `40×40` `32×32` SRAM dirty-tile bitmap.
- **Display Interface:** 2-lane **MIPI-DSI** powered by ESP32-P4 internal LDO (`VO3` / 2.5V MIPI PHY).
- **Display & Touch Controller Revisions (Auto-Detected by `M5GFX` / `M5Unified` & `esp-bsp`):**
  1. **Batch 1 (Early units):** **ILI9881C** MIPI-DSI LCD driver + **GT911** capacitive 5-point multi-touch controller (`I2C0` addr `0x14` or `0x5D`).
  2. **Batch 2:** **ST7123** TDDI (integrated display + multi-touch, `I2C0` addr `0x55`).
  3. **Batch 3:** **ST7121** TDDI (integrated display + multi-touch).
  *(Using `M5Unified` / `M5GFX` automatically probes and initializes all three Tab5 panel/touch revisions out of the box!)*
- **Backlight Control:** PWM on **GPIO 22** (`BSP_LCD_BACKLIGHT`).
- **Touch Interrupt:** **GPIO 23** (`BSP_LCD_TOUCH_INT`).

### 2.3 Motion Sensor (6-Axis IMU)
- **Chip:** **Bosch BMI270** 6-axis Inertial Measurement Unit on System `I2C0` (`0x68` / `0x69`).
- **Capabilities:**
  - 3-Axis Accelerometer ($\pm 2g / \pm 4g / \pm 8g / \pm 16g$) — drives both the high-pass `±2g` (`0.001g`) Footstep Seismograph and **4-way gravity auto-rotation** (`350 ms` hysteresis, flat-surface deadzone `|az| > 0.78g` so laying the tablet flat preserves orientation, and user-controllable one-tap Orientation Lock).
  - 3-Axis Gyroscope ($\pm 125^\circ/\text{s}$ to $\pm 2000^\circ/\text{s}$) — angular velocity, 3D attitude rotation.
  - Configurable motion interrupt wake-up.

### 2.4 Front MIPI-CSI Camera
- **Sensor:** **SmartSens SC2356** (or **SC202CS** depending on batch), **2-Megapixel** CMOS camera (`1600 × 1200` max, `1280 × 720` HD streaming) over **MIPI-CSI** + `I2C0` SCCB (`0x36`).
- **Camera Clock & Enable:**
  - External 24 MHz XCLK output generated via LEDC PWM on **GPIO 36** (`bsp_cam_osc_init()`).
  - Camera Enable / Reset on `PI4IOE1 P6` (`BSP_CAMERA_EN`, active HIGH).
- **Pipeline:** ESP32-P4 MIPI-CSI receiver + hardware ISP (`esp_video` / `esp_cam_sensor` -> RGB565).

### 2.5 Dual-Microphone & Hi-Fi Speaker / Headphone Audio
- **Audio Playback Codec:** **Everest ES8388** low-power stereo DAC/ADC (`I2C0` addr `0x10`).
- **Dual-Microphone AEC ADC:** **Everest ES7210** 4-channel microphone ADC (`I2C0` addr `0x40`) connected to a **front dual-microphone array** for stereo/beamforming capture, live waveform & FFT spectrum analysis, and voice/clap detection.
- **Speaker & Amplifier:** Built-in **1W @ 8Ω speaker** driven by **NS4150B** Class-D amplifier (`SPK_EN` on `PI4IOE1 P1`, active HIGH).
- **Headphone Output:** **3.5 mm stereo headphone jack** with hardware insertion detection (`HP_DET` on `PI4IOE1 P7`).
- **Shared I2S Bus (`I2S0`):**
  - `MCLK`: **GPIO 30**
  - `BCLK / SCLK`: **GPIO 27**
  - `LRCK / WS`: **GPIO 29**
  - `DOUT` (ESP32-P4 -> ES8388 Speaker/HP): **GPIO 26**
  - `DIN / DSIN` (ES7210 Dual-Mic -> ESP32-P4): **GPIO 28**

### 2.6 Battery, Power Management & Real-Time Telemetry
- **Battery Slot:** Removable **NP-F550** 2S Lithium-Ion battery pack (`7.4 V` nominal, `2000 mAh` / `14.8 Wh`) or USB-C 5V/PD power.
- **Power Monitor IC:** **Texas Instruments INA226** high-precision bi-directional current/voltage/power monitor on `I2C0` (`0x41`). Measures real-time Bus Voltage (V), Shunt Voltage, Current (mA), and Power (mW).
- **Charger & Regulator:** **IP2326** 2S Li-ion charge controller + **MP4560** buck converter, with software charge enable (`PI4IOE2 P7`), QC fast-charge toggle (`PI4IOE2 P5`), USB-C VBUS detect (`PI4IOE2 P6`), and soft power-off pulse (`PI4IOE2 P4`).

### 2.7 Real-Time Clock (RTC)
- **Chip:** **Epson RX8130CE** high-precision I2C Real-Time Clock on `I2C0` (`0x32`).
- **Backup Power:** Onboard rechargeable supercapacitor (`70,000 µF / 3.3V`) keeps calendar date & wall-clock time running across power cycles and supports timed alarm wake-up interrupts.

### 2.8 Storage, USB & Industrial / Maker Expansion
- **MicroSD Card Slot (4-bit SDMMC Slot 0):**
  - `CLK`: **GPIO 43**, `CMD`: **GPIO 44**, `D0`: **GPIO 39**, `D1`: **GPIO 40**, `D2`: **GPIO 41**, `D3`: **GPIO 42** (supports high-speed FAT32/exFAT MicroSD cards for camera snapshots, audio assets, and data logs).
- **USB Ports:**
  - **USB Type-C (USB 2.0 OTG / USB-Serial-JTAG):** Flashing, serial console, USB device/OTG, and 5V/QC charging.
  - **USB Type-A (USB 2.0 Host):** `D+` = **GPIO 20**, `D-` = **GPIO 19** (or ESP32-P4 High-Speed USB Host PHY), 5V VBUS switched via `PI4IOE2 P3` (`USB5V_EN`) — supports USB keyboards, mice, MIDI controllers, and flash drives.
- **Grove Port A (`HY2.0-4P` External I2C / GPIO):**
  - `SDA / IO`: **GPIO 53** (`BSP_EXT_I2C_SDA`), `SCL / IO`: **GPIO 54** (`BSP_EXT_I2C_SCL`), 5V rail controlled by `PI4IOE1 P2` (`EXT5V_EN`). Can be used as external I2C (`I2C1`) for M5Stack Units or toggled/read as digital/analog Maker GPIOs!
- **ExtPort1 (Snap-on Tab5 Keyboard / Expansion):**
  - `SDA`: **GPIO 0**, `SCL`: **GPIO 1**, `INT`: **GPIO 50** (TCA8418 / Tab5 Keyboard at `0x6D`).
- **RS-485 Industrial Bus (`SIT3088` Transceiver + switchable 120Ω termination):**
  - `TX`: **GPIO 20**, `RX`: **GPIO 21**, `DE (Direction)`: **GPIO 34**.
- **Rear 30-Pin M5-Bus Header & Stamp Pad:** Full M5Stack module stacking bus + Stamp wireless expansion pads.

---

## 3. Master Pinout & I2C Expander Reference Table

### 3.1 ESP32-P4 Direct GPIO Map
| Subsystem | Signal | ESP32-P4 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **System I2C (`I2C0`)** | `SYS_I2C_SDA` / `SYS_I2C_SCL` | **GPIO 31** / **GPIO 32** | 400 kHz internal bus for Touch, IMU, RTC, INA226, ES8388, ES7210, Camera SCCB, PI4IOE1/2 |
| **Grove HY2.0-4P (`Port A`)** | `EXT_I2C_SDA` / `EXT_I2C_SCL` | **GPIO 53** / **GPIO 54** | External M5 Unit I2C (`I2C1`) or general digital/ADC GPIO |
| **ExtPort1 (Keyboard)** | `KB_SDA` / `KB_SCL` / `KB_INT` | **GPIO 0** / **GPIO 1** / **GPIO 50** | Snap-on keyboard / external interrupt |
| **Display & Touch** | `LCD_BL` / `TP_INT` | **GPIO 22** / **GPIO 23** | Backlight PWM (GPIO 22), Touch IRQ (GPIO 23); MIPI-DSI 2-lane dedicated PHY |
| **Camera** | `CAM_XCLK` | **GPIO 36** | 24 MHz LEDC clock output; MIPI-CSI dedicated PHY |
| **Audio I2S (`I2S0`)** | `MCLK` / `BCLK` / `LRCK` | **GPIO 30** / **GPIO 27** / **GPIO 29** | Shared clock lines for ES8388 & ES7210 |
| **Audio I2S Data** | `DOUT` (Spk) / `DIN` (Dual-Mic) | **GPIO 26** / **GPIO 28** | `GPIO 26` -> ES8388 DAC; `GPIO 28` <- ES7210 Dual-Mic ADC |
| **MicroSD (`SDMMC0`)** | `CLK` / `CMD` / `D0..D3` | **GPIO 43** / **GPIO 44** / **GPIO 39, 40, 41, 42** | 4-bit native SDMMC |
| **ESP32-C6 (`SDIO`)** | `CLK` / `CMD` / `D0..D3` / `RST` | **GPIO 12** / **GPIO 13** / **GPIO 11, 10, 9, 8** / **GPIO 15** | `ESP-Hosted` Wi-Fi 6 + BLE 5 link |
| **RS-485 (`SIT3088`)** | `RS485_TX` / `RS485_RX` / `RS485_DE` | **GPIO 20** / **GPIO 21** / **GPIO 34** | Industrial UART1 transceiver |

### 3.2 System `I2C0` (`GPIO 31 / 32`) Device Address Map
| 7-Bit I2C Addr | Chip | Function |
| :--- | :--- | :--- |
| `0x10` | **ES8388** | Stereo Audio DAC/Codec (Speaker & 3.5mm Headphone output) |
| `0x14` / `0x5D` *(or `0x55`)* | **GT911** *(or **ST7123/ST7121**)* | 5-Point Capacitive Multi-Touch Controller (batch-dependent; auto-detected by `M5GFX`) |
| `0x32` | **RX8130CE** | Real-Time Clock (RTC) with supercapacitor backup |
| `0x36` | **SC2356 / SC202CS** | 2MP MIPI-CSI Camera SCCB control |
| `0x40` | **ES7210** | 4-Channel Microphone ADC (Dual-Mic array) |
| `0x41` *(or `0x40`)* | **INA226** | Battery / Bus Voltage & Current Power Monitor |
| `0x43` | **PI4IOE5V6408 #1 (`PI4IOE1`)** | System I/O Expander 1 (Audio, Display, Touch, Camera, Antenna, 5V Ext, Headphone Det) |
| `0x44` | **PI4IOE5V6408 #2 (`PI4IOE2`)** | System I/O Expander 2 (ESP32-C6 Power, USB-A 5V, Charger, Power-Off, USB-C Det) |
| `0x68` / `0x69` | **BMI270** | 6-Axis IMU (3-Axis Accelerometer + 3-Axis Gyroscope) |

### 3.3 Dual `PI4IOE5V6408` I/O Expander Bit Map (`0x43` & `0x44`)
- **`PI4IOE1` (`0x43`):**
  - `P0` (Out): `RF_ANT_SW` — Wi-Fi/BLE Antenna Switch (`0` = Internal 3D Antenna, `1` = External MMCX)
  - `P1` (Out): `SPK_EN` — NS4150B Speaker Amplifier Enable (`1` = Enabled)
  - `P2` (Out): `EXT5V_EN` — Grove / M5-Bus 5V Output Rail Enable (`1` = Enabled)
  - `P4` (Out/In): `LCD_RST` — Display Reset *(Hardware safety: latch output `0`, pulse direction=output low for 10 ms, then set direction=input with pull-up enabled so 3.3V is never push-pulled onto the 1.8V panel reset pin!)*
  - `P5` (Out): `TP_RST` — Touch Controller Reset/Enable (`1` = Active)
  - `P6` (Out): `CAM_RST` — MIPI-CSI Camera Enable/Reset (`1` = Active)
  - `P7` (In): `HP_DET` — 3.5mm Headphone Insertion Detect (`1` = Inserted)
- **`PI4IOE2` (`0x44`):**
  - `P0` (Out): `WLAN_PWR_EN` — ESP32-C6 Module Power Enable (`1` = Powered ON)
  - `P3` (Out): `USB5V_EN` — USB-A Host 5V VBUS Enable (`1` = Enabled)
  - `P4` (Out): `PWROFF_PULSE` — Soft Power-Off Pulse (toggle `1 -> 0` 3× to shut down on battery)
  - `P5` (Out): `CHG_QC_EN` — Quick-Charge Enable (`0` = Enabled, `1` = Disabled)
  - `P6` (In): `USBC_DET` — USB-C Cable / Power Detect
  - `P7` (Out): `CHG_EN` — IP2326 Battery Charging Enable (`1` = Charging Enabled)

### 3.4 External Grove `Port A` (`HY2.0-4P`, `SDA = GPIO 53 / SCL = GPIO 54`, `+5V` via `PI4IOE1 P2`) Ghost-Hunting Upgrade I2C Map
External Grove `Port A` runs on an independent I2C controller (`Wire1` / external I2C master on **GPIO 53 = SDA, GPIO 54 = SCL**, with `+5V` enabled via `PI4IOE1 P2` `EXT5V_EN`). Because it is electrically separate from internal System `I2C0` (`GPIO 31/32`), addresses such as `0x44` (`SHT40`) never collide with internal `PI4IOE2` (`0x44`).

Core 0 probes these 7-bit I2C addresses at **1 Hz** for live hot-plug auto-detection (defaulting to Bench Sim mode when no physical Grove unit is attached):

| 7-Bit I2C Addr | Sensor Chip | Official M5Stack Grove Unit | Ghost-Hunting Field Role (`TAB5_SCREEN_GROVE` / `PORT A`) |
| :--- | :--- | :--- | :--- |
| `0x13` | **Bosch `BMM150`** | M5Stack Mini Magnetometer / ENV+BMM150 | **True K-II 3-Axis EMF Meter** (`Bx/By/Bz` in `µT` & `mG`, Earth-field Tare, drives 5-LED K-II bar) |
| `0x30` | **MEMSIC `MMC5603NJ`** | M5Stack Unit-Compass (`MMC5603`) | **True K-II 3-Axis EMF Meter** (high-sensitivity 3D Milligauss magnetic anomaly detector) |
| `0x33` | **Melexis `MLX90640`** | M5Stack Unit Thermal / Thermal2 (`32×24` IR) | **Cold-Spot Thermal Imager** (`32×24` temperature matrix `thermal_grid_c[24*32]`, `-Δ°F` chill alarm, live `TRAP CAM` IR overlay) |
| `0x5A` | **Melexis `MLX90614`** | M5Stack Unit NCIR | **Non-Contact Spot IR Thermometer** (spot surface cold-anomaly beam & `-Δ°F` drop alert) |
| `0x44` | **Sensirion `SHT40`** | M5Stack Unit ENV-IV | **Ambient Cold-Draft & Humidity Monitor** (precision room temperature & relative humidity baseline) |
| `0x29` | **ST `VL53L1X` / `VL53L0X`** | M5Stack Unit ToF4M / Unit ToF | **4-Meter Invisible Hallway Laser Tripwire** (`0..4000 mm` Class-1 940 nm IR beam, breach alarm + auto `TRAP CAM` snapshot) |

---

## 4. Recommended Firmware Build & Flash Setup for `fw-hal`

### Option A (Strongly Recommended — Fastest, Pre-Cached & Auto-Detects All Tab5 Display Batches): PlatformIO + `M5Unified` / `M5GFX`
Everything required for PlatformIO + Arduino-ESP32 (`pioarduino` `55.03.313`) on **ESP32-P4 rev v1.3** is **already installed locally** in `~/.platformio/`!

1. **Why `M5Unified` + `M5GFX` on `board = m5stack-tab5-p4` is ideal here:**
   - `board = m5stack-tab5-p4` is already present in `~/.platformio/platforms/espressif32/boards/m5stack-tab5-p4.json` and specifically targets **`esp32p4_es` (revision v1.3)** with 16 MB QIO Flash, 32 MB PSRAM (`-DBOARD_HAS_PSRAM`), and USB-CDC-on-boot (`-DARDUINO_USB_CDC_ON_BOOT=1 -DARDUINO_USB_MODE=1`).
   - Latest **`M5Unified`** + **`M5GFX`** natively support `board_M5Tab5`: `M5.begin()` automatically initializes `PI4IOE1`/`PI4IOE2`, safely resets and auto-detects **all three Tab5 MIPI-DSI display/touch revisions (`ILI9881C+GT911`, `ST7123`, `ST7121`)**, initializes **ES8388 + NS4150B speaker (`M5.Speaker`)**, **ES7210 dual-mic (`M5.Mic`)**, **BMI270 IMU (`M5.Imu`)**, **RX8130CE RTC (`M5.Rtc`)**, and **INA226 Battery/Power (`M5.Power`)**!
   - Furthermore, Arduino-ESP32 `3.3.13` on `m5stack_tab5` includes `WiFi.h` / `BLEDevice.h` backed by `esp_wifi_remote` + `esp_hosted` over the Tab5's SDIO pins (`CLK=12, CMD=13, D0..D3=11..8, RST=15`), plus `SD_MMC.h` for the 4-bit MicroSD slot, plus direct ESP-IDF headers (`driver/i2c.h`, `esp_lcd_*`, `esp_cam_sensor` / graceful CSI probe) in the same compilation unit!
   - For the 1280×720 UI (`fw-ui`), either **LVGL** (e.g. `lvgl/lvgl@^8.4.0` or `^9.2.0` flushed via `M5.Display.pushPixelsDMA`) OR full-screen PSRAM **`M5Canvas` (`LGFX_Sprite`)** double-buffered hardware-accelerated sprites work smoothly at high FPS on 32 MB PSRAM.

2. **Reference `platformio.ini`:**
   ```ini
   [env:m5stack-tab5]
   platform = espressif32
   board = m5stack-tab5-p4
   framework = arduino
   upload_port = /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00
   monitor_port = /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00
   upload_speed = 1500000
   monitor_speed = 115200
   build_flags =
       -DBOARD_HAS_PSRAM
       -DARDUINO_USB_CDC_ON_BOOT=1
       -DARDUINO_USB_MODE=1
   lib_deps =
       https://github.com/m5stack/M5GFX.git
       https://github.com/m5stack/M5Unified.git
   ```

### Option B (Alternative): Native ESP-IDF v5.5 (`framework = espidf` or `espressif/esp-bsp` `m5stack_tab5`)
- `~/.platformio/packages/framework-espidf` (ESP-IDF v5.5) + `~/.platformio/packages/tool-cmake` + `tool-ninja` + `toolchain-riscv32-esp` are also installed locally.
- If using native ESP-IDF / `m5stack_tab5` BSP, remember to configure for **ESP32-P4 revision v1.3 (`< v3.0`)** (`board = m5stack-tab5-p4` in PIO `framework = espidf`, or `CONFIG_ESP32P4_REV_MIN_1=y`) and include display auto-detection for `ILI9881C` / `ST7123` / `ST7121`.

### Direct Flashing & Serial Verification (Authorized!)
- Target port: `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00` (currently `/dev/ttyACM1`).
- Never touch `/dev/ttyACM0` (HP HyperX wireless headset dongle).
- Build: `pio run` (in `firmware/`)
- Flash: `pio run -t upload --upload-port /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00` (and provide `firmware/flash.sh` auto-detecting `303a:1001` via `/dev/serial/by-id/*Espressif_USB_JTAG*`).
