# DonniesTab5 — M5Stack Tab5 Explorer Lab

An interactive **6-screen hardware capability showcase & idea playground** for the **M5Stack Tab5** (`ESP32-P4` + `ESP32-C6`, 5-inch `1280×720` HD capacitive touch tablet), built as an exciting gift for an 8-year-old explorer!

Designed for a kid who has never seen code, **the Explorer Lab shows zero code on screen**—instead, it lets him touch, tilt, shake, clap, scan, and play with every sensor on his Tab5 to spark fun ideas for games and gadgets that he and his parent can simply ask AI to build for them in plain English.

This repository contains **two matching experiences**:
1. **Interactive Web Mockup Showcase (`mockups/`)** — A browsable showcase website (`http://127.0.0.1:8765`) with a realistic `1280×720` M5Stack Tab5 bezel viewer, hardware callout pins, *"Cool Things to Build With This!"* idea cards, gallery grid view, and **6 playable standalone HTML5/Canvas/WebAudio mockup pages**.
2. **Real On-Device M5Stack Tab5 Firmware (`firmware/`)** — Compilable ESP32-P4 firmware implementing the full **6-screen `1280×720` touch UI** across every onboard sensor and peripheral, ready to flash straight onto the attached M5Stack Tab5.

---

## 1. Quick Start: Browse the Interactive Mockup Website

Start the zero-dependency local mockup web server:

```bash
python3 mockups/serve.py
```

Then open **[http://127.0.0.1:8765/](http://127.0.0.1:8765/)** in your browser!
*(Optional flags: `python3 mockups/serve.py --host 127.0.0.1 --port 8765`)*

- **Interactive Device Bezel View:** Click & play through all 6 screens inside a scaled `1280×720` M5Stack Tab5 frame (with `1:1 Native 1280×720` toggle, hardware chip callouts, and synchronized capability & project-idea cards).
- **All-Screens Grid View:** Compare all 6 mockup pages side-by-side.
- **Standalone 1280×720 Pages:** Open any screen directly:
  - [`http://127.0.0.1:8765/screens/home.html`](http://127.0.0.1:8765/screens/home.html) — Explorer Mission Control Launcher (5 capability lab cards + live sensor ticker)
  - [`http://127.0.0.1:8765/screens/imu-lab.html`](http://127.0.0.1:8765/screens/imu-lab.html) — Gyroscope & Accelerometer Motion & Physics Lab
  - [`http://127.0.0.1:8765/screens/wireless-radar.html`](http://127.0.0.1:8765/screens/wireless-radar.html) — Wi-Fi 6 & Bluetooth (BLE 5) Signal Radar
  - [`http://127.0.0.1:8765/screens/camera-studio.html`](http://127.0.0.1:8765/screens/camera-studio.html) — 2MP Camera Viewfinder & Kid Filter Studio
  - [`http://127.0.0.1:8765/screens/sound-lab.html`](http://127.0.0.1:8765/screens/sound-lab.html) — Dual-Mic Spectrum & Speaker Synth Soundboard
  - [`http://127.0.0.1:8765/screens/hardware-deck.html`](http://127.0.0.1:8765/screens/hardware-deck.html) — Multi-Touch, Power, RTC, Storage & Expansion Deck

---

## 2. The 6 Interactive Screens & M5Stack Tab5 Hardware Matrix

Every capability of the M5Stack Tab5 is showcased across Mission Control and its 5 hands-on labs:

| Explorer Screen | Web Mockup | Firmware UI Module | Onboard M5Stack Tab5 Chips & Hardware Exercised |
| :--- | :--- | :--- | :--- |
| **1. Explorer Mission Control** | `mockups/screens/home.html` | `ui_home.cpp` | `ESP32-P4` (Dual-Core RISC-V + 32MB PSRAM), 5" `1280×720` MIPI-DSI IPS LCD, status bar (`ESP32-C6` Wi-Fi/BLE, `RX8130CE` RTC clock, `INA226` battery %), 5 capability cards, live sensor ticker |
| **2. Motion & Physics Lab** | `mockups/screens/imu-lab.html` | `ui_imu.cpp` | **Bosch `BMI270` 6-Axis IMU** (3-axis accelerometer + 3-axis gyroscope): 3D attitude slab/horizon, tilt gravity marble physics arena (Earth / Moon / Pinball), live G-force & deg/s bars, shake combo counter |
| **3. Wireless Radar** | `mockups/screens/wireless-radar.html` | `ui_wireless.cpp` | **`ESP32-C6-MINI-1U`** (over SDIO `GPIO 8..13, 15` + `PI4IOE1` antenna switch): animated polar radar sweep, live **2.4 GHz Wi-Fi 6** SSID/RSSI/channel scanner, **BLE 5** device/RSSI tracker & Hot/Cold target beacon |
| **4. Camera Filter Studio** | `mockups/screens/camera-studio.html` | `ui_camera.cpp` | **`SC2356` 2MP MIPI-CSI Camera** (`0x36` / `PID 0xEB52`, 24 MHz `GPIO 36` XCLK + ESP32-P4 CSI/ISP): live `640×360` RGB565 camera stream, Normal / Thermal / Cyber-Edge / Pixel-Bot / Night-Vision real-time filters, snapshot gallery |
| **5. Sound & Synth Lab** | `mockups/screens/sound-lab.html` | `ui_audio.cpp` | **`ES7210` Dual-Mic Array** + **`ES8388` Audio Codec** + **`NS4150B` 1W Speaker** + **3.5mm Headphone Detect**: live stereo waveform oscilloscope, 32-band rainbow FFT spectrum, clap dB meter, 8-key touch synth piano (C4–C5) & 4 arcade FX pads |
| **6. Hardware & Expansion Deck** | `mockups/screens/hardware-deck.html` | `ui_hardware.cpp` | **5-Point Multi-Touch** (`ST7123` / `GT911` / `ST7121`) neon finger-paint & fireworks pad, **`INA226`** voltage/current/charging gauges, **`RX8130CE`** RTC & stopwatch, **MicroSD** (`SDMMC0`), **USB-A Host**, **Grove `HY2.0-4P` (`GPIO 53/54`)** & **`SIT3088` RS-485** |

---

## 3. Repository Layout

```text
DonniesTab5/
├── README.md                     # Project overview, mockup server, firmware build & flash guide
├── docs/
│   ├── kid-coding-guide.md       # No-Code Tab5 Game & Gadget Ideas Guide (12 kid-friendly AI project ideas)
│   └── tab5-spec.md              # Verified M5Stack Tab5 chip specs, pinouts, I2C map & host toolchain report
├── mockups/
│   ├── serve.py                  # Local HTTP server (default http://127.0.0.1:8765, no-cache headers)
│   ├── index.html                # Showcase website: 1280x720 Tab5 bezel viewer + 6-screen gallery grid
│   ├── site.css                  # Showcase website & hardware bezel styling
│   ├── site.js                   # Screen switcher, iframe postMessage sync & project-idea inspector
│   ├── shared/
│   │   ├── theme.css             # Shared "Tab5 Explorer Lab" 1280x720 dark-neon design system
│   │   └── sim.js                # Shared simulated live telemetry & navigation helpers
│   └── screens/                  # 6 standalone 1280x720 interactive mockup pages
│       ├── home.html
│       ├── imu-lab.html
│       ├── wireless-radar.html
│       ├── camera-studio.html
│       ├── sound-lab.html
│       └── hardware-deck.html
└── firmware/                     # Real compilable M5Stack Tab5 (ESP32-P4) firmware
    ├── platformio.ini            # PlatformIO build config targeting m5stack-tab5-p4 (ESP32-P4 rev v1.3)
    ├── flash.sh                  # Safe USB-JTAG auto-detecting flash helper (--yes for non-interactive)
    ├── include/
    │   └── tab5_hal.h            # Hardware abstraction contract for all onboard Tab5 subsystems
    └── src/
        ├── main.cpp              # Firmware entry point (HAL init + UI main loop)
        ├── hal/                  # Real M5Stack Tab5 hardware drivers (Display/Touch, IMU, Wi-Fi/BLE, CSI Cam, Audio, Power/RTC/SD/GPIO)
        └── ui/                   # 6 active 1280x720 M5GFX touch screens (Home, Motion, Radar, Camera, Sound, Deck)
```

---

## 4. Building & Flashing the M5Stack Tab5 Firmware

### 4.1 Attached Hardware & Toolchain Notes
- **Target Board:** M5Stack Tab5 (`ESP32-P4` revision `v1.3`, 16 MB QIO Flash, 32 MB PSRAM + `ESP32-C6` SDIO wireless co-processor).
- **USB-C Serial/JTAG Port:**
  - VID:PID `303a:1001` (`Espressif USB JTAG/serial debug unit`)
  - Symlink: `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00` (currently `/dev/ttyACM1`)
  - *Note:* Always use the `by-id` path or `/dev/ttyACM1` (on this Linux host, `/dev/ttyACM0` belongs to an HP HyperX wireless headset dongle).
- **Pre-Installed Build System:** PlatformIO Core (`pio` `6.2.0`) with `espressif32` (`pioarduino` `55.03.313`, `board = m5stack-tab5-p4`, `riscv32-esp-elf-gcc` `14.4.0`, `M5Unified` & `M5GFX`).

### 4.2 Compile Offline
```bash
cd firmware
pio run
```
Compiled `.elf` and `.bin` firmware artifacts are written to `firmware/.pio/build/m5stack-tab5/`.

### 4.3 Flash to the M5Stack Tab5
Connect the M5Stack Tab5 via USB-C and run the flashing helper from the repository root:

```bash
./firmware/flash.sh
```
- `firmware/flash.sh` automatically locates the `Espressif USB JTAG/serial debug unit` (`303a:1001`) serial port and asks for confirmation before flashing (pass `./firmware/flash.sh --yes` for non-interactive flashing).

### 4.4 View Live Serial Diagnostics
To inspect hardware boot telemetry from the Tab5 over USB-C:

```bash
cd firmware
pio device monitor --port /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00 --baud 115200
```

---

## 5. Guides & Specifications

- **[`docs/kid-coding-guide.md`](docs/kid-coding-guide.md)** — **No-Code Tab5 Game & Gadget Ideas Guide**: plain-English overview of every Tab5 superpower plus **12 ready-to-ask AI game, spy-tool, music, and gadget ideas** for an 8-year-old explorer (zero code required!).
- **[`docs/tab5-spec.md`](docs/tab5-spec.md)** — Complete hardware engineering reference for the M5Stack Tab5 (chipset architecture, ESP32-P4 GPIO pinout, System `I2C0` address map, dual `PI4IOE5V6408` I/O expander bit tables, display revision notes, and local host toolchain verification).
