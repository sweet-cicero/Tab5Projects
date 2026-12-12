# GhostTrap for the M5Stack Tab5

[Open the interface review](mockups/index.html) · [Watch the preview with sound](docs/ghosttrap-preview.mp4) · [Research and YouTube timing](docs/ghosttrap-research.md) · [Artwork and prompts](docs/ghosttrap-art.md)

GhostTrap gives Donnie's ghost hunting tablet four new interface concepts. Each concept includes all six tools. The concepts share one simulated investigation. The Tab5 firmware still uses the existing interface.

![Radio Link, Echo Radar, Field Kit, and Night Watch with PKE Hub selected](docs/ghosttrap-overview.webp)

## 1. Review the four concepts

Open `mockups/index.html` in a current browser. Keep the `mockups/ghosttrap` folder beside the page. The page loads all fonts, images, scripts, and audio locally.

| Concept | Main display | Try these controls |
| --- | --- | --- |
| [01 Radio Link](mockups/index.html#radio/pke) | Two green radio portraits, a frequency dial, and a signal trace | Select **Scan word**. Open **Word log**. |
| [02 Echo Radar](mockups/index.html#radar/pke) | An amber radar sweep over a sample floor plan | Select **Vibration**. Select **Test spike**. The marker positions are simulated. |
| [03 Field Kit](mockups/index.html#kit/pke) | An equipment list and a light instrument panel | Select **Music Box**. Select **Arm music box**. After three seconds, select **Test step**. |
| [04 Night Watch](mockups/index.html#night/pke) | A low-light camera view with a central reticle | Select **Test spike**. When the ghost appears, select **Take photo**. Open **Evidence**. |

### Motion and sound

Press **S** or select the speaker button to turn on sound. Select **Radio call** for a two-part guide to the selected tool. The operator uses captions, radio tones, and static.

Select **Signal loss** to see the original **Signal Lost** sequence. A blue light traces the letters as a metallic tone falls in pitch. A short musical phrase marks the two choices. Select **Reconnect** to return to the tool with your evidence. If you prefer a still title, enable reduced motion in your system settings.

### Review controls

| Control | Key | Function |
| --- | --- | --- |
| Concept thumbnails | `1` to `4`, left or right arrow | Change the concept. Keep the selected tool. |
| Compare | `C` | Show the same tool in all four concepts. Select a preview to continue. |
| Notes | `N` | Add notes for each concept. Mark one favorite. Download all notes as text. |
| Sound | `S` | Turn all generated audio on or off. Sound starts off. |
| Radio call | `G` | Play the guide for the selected tool. |
| Signal loss | `L` | Play the title animation and the sound sequence. |
| Rotate | `R` | Turn the tablet 90°. Use the padlock on the tablet to lock the orientation. |
| Expand | `F` | Hide the review header and the concept thumbnails. |
| Return | `Esc` | Close the active view. |

If the browser permits local storage, the browser saves notes and the favorite on the device. If the browser blocks storage, download the notes before you close the page.

### Portable file and local server

To make a single HTML file, run the following command from the project folder. Open `mockups/dist/GhostTrap.html`. You can copy the file to another device.

```bash
python3 mockups/export.py
```

If you prefer a local server, run the following command. Open [the local review page](http://127.0.0.1:8765/).

```bash
python3 mockups/serve.py
```

## 2. Tools and hardware

The review simulates the sensors, camera, microphone, and microSD card. The browser requests no device permissions. **Evidence** shows the last four photos and the latest playable EVP clip. The total includes photos, simulated WAV files, and tripwire crossings. Reloading the page resets the investigation.

| Tool | Mockup functions | Firmware screen | Tab5 hardware |
| --- | --- | --- | --- |
| [PKE Hub](mockups/index.html#radio/pke) | Five lights, Geiger clicks, spirit box, word log, baseline reset, test spike | `TAB5_SCREEN_HOME` | ESP32-P4, ST7123 touch panel, ES8388 audio codec, NS4150B speaker amplifier, RX8130CE clock |
| [EVP Lab](mockups/index.html#radio/evp) | Stereo waterfall, sound direction, headphone monitor, five-second recording, normal, half-speed, and reverse playback | `TAB5_SCREEN_EVP` | ES7210 microphones, 3.5 mm headphone jack, ES8388 codec, microSD |
| [Music Box](mockups/index.html#kit/music) | Vibration trace, three thresholds, three-second countdown, chime, photo trigger, peak reset | `TAB5_SCREEN_SEISMO` | BMI270 accelerometer, NS4150B amplifier, SC2356 camera |
| [Trap Cam](mockups/index.html#night/camera) | Five filters, motion trigger, manual photos, four photo slots | `TAB5_SCREEN_CAMERA` | SC2356 camera, ESP32-P4 image processor, microSD |
| [RF & Drain](mockups/index.html#radar/rf) | Radio baseline, antenna selection, Wi-Fi and Bluetooth scan, power and chip temperature traces | `TAB5_SCREEN_RF` | ESP32-C6, 3D and MMCX antennas, INA226 power monitor, BMI270 temperature sensor |
| [Port A](mockups/index.html#kit/port) | Bench simulation, magnetic field, thermal map, camera overlay, doorway tripwire | `TAB5_SCREEN_GROVE` | Optional Grove sensors on GPIO 53 and 54. See the [hardware reference](docs/tab5-spec.md). |

The tablet uses 1280 × 720 pixels in landscape mode and 720 × 1280 pixels in portrait mode. Text stays upright in all four orientations. The moon button activates red night mode.

## 3. Project files

| Path | Contents |
| --- | --- |
| [mockups/index.html](mockups/index.html) | GhostTrap review page |
| [mockups/ghosttrap](mockups/ghosttrap) | Four layouts, shared tools, simulated readings, artwork, local fonts, animation, and Web Audio |
| [mockups/previous.html](mockups/previous.html) | Previous viewer for the existing firmware |
| [firmware](firmware) | Existing PlatformIO project for the M5Stack Tab5 |

To check the simulator with Node.js, run the following command. The tests need no additional packages.

```bash
node tests/ghosttrap.test.js
```

---

## 4. Building & Flashing the M5Stack Tab5 Firmware

The following steps apply to the existing firmware. The HTML review requires no firmware changes.

The firmware uses an RGB565 framebuffer and a 60 Hz main loop. The display driver updates changed 32 × 32 pixel tiles. A separate task polls the ST7123 touch panel. The BMI270 supplies orientation data. When the tablet lies flat, the firmware keeps the current orientation. A change in orientation must persist for 350 ms.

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
