# DonniesTab5 — Ghostbuster PKE Meter & EVP Evidence Tablet

A **bare-metal 60 FPS paranormal investigation field rig ("Donnie's PKE Meter & EVP Evidence Tablet")** built on the **M5Stack Tab5** (`ESP32-P4` + `ESP32-C6`, 5-inch `1280×720` HD capacitive touch tablet) as an unforgettable gift for an 8-year-old ghost hunter!

Engineered with **performance and kid ergonomics as Priority #1**:
- **50–60 FPS Bare-Metal Direct-Framebuffer Engine:** Zero runtime `M5Canvas`/`LGFX` draw overhead—custom `IRAM_ATTR` 32-bit unrolled RGB565 software rasterizer, internal-SRAM anti-aliased glyph blitter, retained static chrome, and zero-hash / zero-byteswap `32×32` dirty-tile presenter across all 4 screen orientations.
- **4-Way Gravity Auto-Rotation + One-Tap Orientation Lock:** Automatically rearranges every tool between **`1280×720` Wide Landscape Field Console** and **`720×1280` Handheld Portrait PKE Tricorder** (with a `86 px` bottom thumb dock!), including 180° inverted Portrait & Landscape cable-relief orientations and upright live `SC2356` camera demosaic—with a flat-desk deadzone (`|az| > 0.78g`), `350 ms` hysteresis, and a chunky top-bar **`[AUTO / LOCK]`** padlock button to lock orientation before laying the tablet down for a `MUSIC BOX` seismograph stakeout.
- **`< 5 ms` Zero-Drop Touch Response & Giant Navigation:** Dedicated Core-0 `200–250 Hz` `ST7123` touch polling with atomic tap latching, a tall **`78 px` tactical navigation bar**, chunky screen tabs / bottom Portrait thumb dock, and an unmistakable **`184×58 px` (`206×92 px` corner hit-zone) `[House + HOME]`** button on every tool screen.
- **Zero Code Shown Anywhere:** Pure spooky-cool tactical **Phosphor-Green** and **Red Night-Watch** (dimmed-backlight) field gear—no C++ or code views on screen!

This repository delivers **two synchronized experiences**:
1. **Interactive Web Mockup Showcase (`mockups/`)** — Browsable at `http://127.0.0.1:8765` inside a realistic, **4-way rotatable (`1280×720` Landscape <-> `720×1280` Portrait)** M5Stack Tab5 bezel with hardware callout pins (including Grove Port A upgrades & 3.5mm EVP headphones), `3×2` gallery grid, WebAudio Geiger/Music-Box/EVP playback, and 6 responsive standalone pages.
2. **Compilable & Live-Flashed M5Stack Tab5 Firmware (`firmware/`)** — Real ESP32-P4 + ESP32-C6 firmware driving every onboard sensor, 4-way `BMI270` auto-rotation + orientation lock, and hot-pluggable Grove Port A paranormal upgrade modules.

---

## 1. Quick Start: Browse the Interactive Mockup Website

Start the zero-dependency local web server:

```bash
python3 mockups/serve.py
```

Open **[http://127.0.0.1:8765/](http://127.0.0.1:8765/)** in your browser!
*(Optional flags: `python3 mockups/serve.py --host 127.0.0.1 --port 8765`)*

- **Rotatable Bezel Stage (`Landscape 0°` / `Portrait 90°` / `Inv. Landscape 180°` / `Inv. Portrait 270°`):** Rotate the virtual Tab5 between wide `1280×720` Landscape Console mode and tall `720×1280` Handheld Portrait Tricorder mode—and test the top-bar **`[AUTO / LOCK]`** padlock button!

### Standalone Ghost-Hunting Screens (Responsive `1280×720` Landscape & `720×1280` Portrait)
- [`http://127.0.0.1:8765/screens/home.html`](http://127.0.0.1:8765/screens/home.html) — **`PKE HUB`**: 5-Segment K-II LED Meter, Geiger Clicks, Spirit-Box Word Sweep, Phosphor-Green / Night-Red Theme Toggle & Evidence Locker
- [`http://127.0.0.1:8765/screens/evp-lab.html`](http://127.0.0.1:8765/screens/evp-lab.html) — **`EVP LAB`**: 60 FPS Scrolling Frequency Waterfall, Dual-Mic L/R Sound Origin Compass, 3.5mm Headphone Monitor & 5s EVP Recorder (`1x`, `0.5x Half-Speed`, `Reverse EVP`)
- [`http://127.0.0.1:8765/screens/seismo-box.html`](http://127.0.0.1:8765/screens/seismo-box.html) — **`MUSIC BOX`**: High-Sensitivity `±2g` Micro-Vibration Footstep Seismograph, 3s Armed Watch, Haunted Music-Box Chime & Auto-Photo Trigger
- [`http://127.0.0.1:8765/screens/trap-camera.html`](http://127.0.0.1:8765/screens/trap-camera.html) — **`TRAP CAM`**: `63×`-Gain Low-Light `SC2356` MIPI-CSI Motion-Trap Camera (Phosphor + Motion Glow, Motion Delta X-Ray, Red Night Watch, Cold-Spot IR Overlay, Raw Night Boost) + 4-Slot Evidence Strip
- [`http://127.0.0.1:8765/screens/rf-drain.html`](http://127.0.0.1:8765/screens/rf-drain.html) — **`RF & DRAIN`**: `ESP32-C6` 2.4 GHz RF Baseline Lock & Multipath Shadow Radar, 3D/MMCX Antenna Switch, `INA226` Battery Drain Spike & `BMI270` Temp Drop Curves
- [`http://127.0.0.1:8765/screens/grove-upgrades.html`](http://127.0.0.1:8765/screens/grove-upgrades.html) — **`PORT A`**: Snap-In Grove Port A (`GPIO 53/54`) Auto-Detect & Bench Simulator (True K-II 3-Axis EMF, `32×24` Cold-Spot Thermal Imager, 4m Invisible Laser Doorway Tripwire)

---

## 2. The 6 Ghost-Hunting Tools & M5Stack Tab5 Hardware Matrix

| Field Tool | Web Mockup | Firmware UI | Real M5Stack Tab5 Chips & Sensors Driven |
| :--- | :--- | :--- | :--- |
| **1. `PKE HUB`** | `mockups/screens/home.html` | `TAB5_SCREEN_HOME` | `ESP32-P4` (360 MHz RISC-V + 32MB PSRAM), 5" `1280×720` `ST7123` MIPI-DSI LCD + `GPIO 22` Night-Red PWM dimmer, `ES8388`/`NS4150B` Geiger & Spirit-Box synth, `RX8130CE` RTC, combined PKE / K-II 5-LED fusion |
| **2. `EVP LAB`** | `mockups/screens/evp-lab.html` | `TAB5_SCREEN_EVP` | **`ES7210` Dual-Mic Array** (60 FPS FFT waterfall + stereo L/R sound origin compass), **`PI4IOE1 P7` 3.5mm Headphone Detect**, **`ES8388` Codec** (5s 16 kHz PCM capture + `1x` / `0.5x` / `Reverse` playback), **MicroSD (`SDMMC0`)** timestamped `.WAV` archiving |
| **3. `MUSIC BOX`** | `mockups/screens/seismo-box.html` | `TAB5_SCREEN_SEISMO` | **Bosch `BMI270` 6-Axis IMU** (`±2g` high-pass `0.001g` micro-vibration 60 FPS circular-wiper seismograph), **`NS4150B` 1W Speaker** Haunted Music-Box chime, automatic **`SC2356`** evidence snapshot trigger |
| **4. `TRAP CAM`** | `mockups/screens/trap-camera.html` | `TAB5_SCREEN_CAMERA` | **`SC2356` 2MP MIPI-CSI Camera** (`0x36` / `PID 0xEB52`, 24 MHz `GPIO 36` XCLK, `15 fps` gated CSI -> ESP32-P4 ISP/GDMA, up to **`63×` night gain**): real-time `|frame[t]-frame[t-1]|` motion-delta neon glow, `32×24` IR thermal overlay, armed motion auto-snap & `.BMP` SD storage |
| **5. `RF & DRAIN`** | `mockups/screens/rf-drain.html` | `TAB5_SCREEN_RF` | **`ESP32-C6-MINI-1U`** (SDIO `GPIO 8..13, 15` + `PI4IOE1 P0` 3D/MMCX antenna switch) room RF baseline lock & multipath `|RSSI - baseline|` dB radar, **`INA226`** (`0x41`) mW/V drain surge monitor, **`BMI270`** die temperature drop tracker |
| **6. `PORT A`** | `mockups/screens/grove-upgrades.html` | `TAB5_SCREEN_GROVE` | **Grove `HY2.0-4P` Port A (`SDA=GPIO 53, SCL=GPIO 54`, `+5V` via `PI4IOE1 P2`)** 1 Hz hot-plug I2C auto-detect + Bench Sim: **`BMM150` (`0x13`) / `MMC5603` (`0x30`)** 3-axis EMF mG meter, **`MLX90640` (`0x33`) / `MLX90614` (`0x5A`) + `SHT40` (`0x44`)** cold-spot thermal imager, **`VL53L1X`/`VL53L0X` (`0x29`)** 4m invisible laser doorway tripwire |

---

## 3. Repository Layout

```text
DonniesTab5/
├── README.md                     # Project overview, mockup server, firmware build & flash guide
├── docs/
│   ├── kid-coding-guide.md       # Ghost-Hunter Field Manual & Snap-In Grove Port A Shopping/Setup Guide (zero code!)
│   └── tab5-spec.md              # Verified M5Stack Tab5 chip specs, pinouts, System I2C0 & Grove Port A I2C map
├── mockups/
│   ├── serve.py                  # Local HTTP server (default http://127.0.0.1:8765, no-cache headers)
│   ├── index.html                # Showcase website: 1280x720 Tab5 Ghost-Hunter bezel viewer + 3x2 gallery grid
│   ├── site.css                  # Showcase website & tactical hardware bezel styling
│   ├── site.js                   # 6-screen switcher, iframe postMessage sync & hardware callout inspector
│   ├── shared/
│   │   ├── theme.css             # Shared 1280x720 Phosphor-Green / Night-Red tactical field-gear design system
│   │   └── sim.js                # Shared WebAudio Geiger/Music-Box/EVP synth & telemetry helpers
│   └── screens/                  # 6 standalone 1280x720 interactive Ghost-Hunter mockup pages
│       ├── home.html             # PKE HUB (K-II 5-LED meter, Geiger clicks, Spirit-Box, Night-Red toggle)
│       ├── evp-lab.html          # EVP LAB (60 FPS waterfall, L/R mic compass, 5s rec, 1x / 0.5x / Reverse)
│       ├── seismo-box.html       # MUSIC BOX (micro-vibration seismograph, armed watch, haunted chime)
│       ├── trap-camera.html      # TRAP CAM (63x night boost, motion-delta glow, cold-spot overlay, auto-snap)
│       ├── rf-drain.html         # RF & DRAIN (2.4 GHz RF baseline radar, 3D/MMCX switch, battery/temp drain)
│       └── grove-upgrades.html   # PORT A (snap-in EMF, 32x24 thermal cold-spot & 4m laser tripwire + bench sim)
└── firmware/                     # Bare-metal 60 FPS M5Stack Tab5 (ESP32-P4 + ESP32-C6) firmware
    ├── platformio.ini            # PlatformIO build config targeting m5stack-tab5-p4 (ESP32-P4 rev v1.3)
    ├── flash.sh                  # Safe USB-JTAG auto-detecting flash helper (--yes for non-interactive)
    ├── include/
    │   └── tab5_hal.h            # Bare-metal 4-orientation dirty-tile FB, 250 Hz touch, orientation lock, EVP, Ghost synth & Port A contract
    └── src/
        ├── main.cpp              # 60 Hz main loop + non-blocking serial QA commands (screens, 4-way rotation, lock, EVP & camera)
        ├── hal/                  # Core-0 touch/IMU auto-rotate/Grove/EVP/synth workers, upright 4-way SC2356 63x CSI, dirty-tile presenter
        └── ui/                   # Dynamic-stride IRAM_ATTR RGB565 rasterizer + 6 responsive Landscape/Portrait 60 FPS Ghost-Hunter screens
```

---

## 4. Building & Flashing the M5Stack Tab5 Firmware

### 4.1 Attached Hardware & Toolchain Notes
- **Target Board:** M5Stack Tab5 (`ESP32-P4` revision `v1.3`, 16 MB QIO Flash, 32 MB PSRAM + `ESP32-C6` SDIO wireless co-processor).
- **USB-C Serial/JTAG Port:**
  - VID:PID `303a:1001` (`Espressif USB JTAG/serial debug unit`)
  - Symlink: `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00` (currently `/dev/ttyACM1`)
  - *Note:* Always target the `by-id` symlink or `/dev/ttyACM1` (on this Linux host, `/dev/ttyACM0` belongs to an HP HyperX wireless headset dongle).
- **Pre-Installed Build System:** PlatformIO Core (`pio` `6.2.0`) with `espressif32` (`pioarduino` `55.03.313`, `board = m5stack-tab5-p4`, `riscv32-esp-elf-gcc` `14.4.0`).

### 4.2 Compile Offline
```bash
cd firmware
pio run
```
Compiled `.elf` and `.bin` firmware artifacts are written to `firmware/.pio/build/m5stack-tab5/`.

### 4.3 Flash to the M5Stack Tab5
Connect the M5Stack Tab5 via USB-C and run:

```bash
./firmware/flash.sh
```
- `firmware/flash.sh` automatically locates the `Espressif USB JTAG/serial debug unit` (`303a:1001`) serial port and prompts for confirmation before flashing (pass `./firmware/flash.sh --yes` for non-interactive flashing).

### 4.4 View Live Serial Telemetry
```bash
cd firmware
pio device monitor --port /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00 --baud 115200
```

---

## 5. Field Manual & Hardware Reference

- **[`docs/kid-coding-guide.md`](docs/kid-coding-guide.md)** — **Donnie's Ghost-Hunter Field Manual & Snap-In Grove Port A Shopping/Setup Guide** (kid-friendly walkthrough of all 6 tools, 5 ghost-hunting house missions, and plug-and-play M5Stack Grove sensor upgrades—zero code!).
- **[`docs/tab5-spec.md`](docs/tab5-spec.md)** — Complete M5Stack Tab5 hardware & pinout engineering specification, including onboard System `I2C0` (`GPIO 31/32`), dual `PI4IOE5V6408` expanders, and external **Grove Port A (`GPIO 53/54`) Ghost-Hunting Upgrade I2C addresses**.
