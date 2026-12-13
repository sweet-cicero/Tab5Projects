# GhostTrap for the M5Stack Tab5

[Open the illustrated print guide](output/pdf/Ghost-Trap-Field-Guide.pdf) · [Read the field guide](docs/ghosttrap-field-guide.md) · [Check results in Windows or Linux](docs/ghosttrap-computer-review.md) · [Compare the six boot screens](mockups/boots.html)

[Open Trace View](mockups/index.html#night/home) · [Watch the boot animation with sound](docs/ghosttrap-boot.mp4) · [Read the hardware review](docs/ghosttrap-hardware.md) · [See the motion and sound references](docs/ghosttrap-research.md)

GhostTrap has four interactive interface designs. **Home** opens in **Trace View**. The browser simulates the Tab5 sensors and microSD card. **Trap Cam** also has a separate test for a real browser camera.

The [Tab5 firmware](firmware) opens **Trace View** after the three-second **Ice Cut** title. The tablet plays the startup sound automatically. On Home, **How to use** starts a 16-step practice hunt. **Ghost lore** explains 12 ghost-hunting beliefs and tests. **Topics** opens 24 illustrated reference lessons. **Help** explains the current screen.

## Use the Tab5

1. With the Tab5 off, insert a microSD card. Turn on the Tab5. If Home shows **Check card**, open **Review** and select **Refresh**.
2. Put the tablet on a steady surface. If you use the [JOBY tripod](docs/ghosttrap-hardware.md#joby-tripod), ask an adult to attach the Tab5. Aim the camera in steady light.
3. Select **Until I stop** or **Set timer**. The timer accepts one minute to 24 hours.
4. Ask everyone in the room before you record. Select **Options**. Check **Save motion frames**, **Save photos**, and **Save sound clips**. Tap **Apply**.
5. Tap **Arm all sensors**. The tablet checks the card before the timer starts.
6. After 30 seconds, the screen dims. The timer and readings stay current. Tap once to brighten the screen.
7. To finish early, tap **Stop and save**. Wait for Review. Before you remove the card, turn off the tablet.

All three recording switches start **ON**. Tap **Apply** to save your choices on the tablet. The tablet keeps them across hunts, restarts and card changes. Tap **Cancel** to discard a change.

A color recording starts up to two seconds before the motion trigger. It continues until motion stays below half the alert limit for two seconds or Capture ends. A person who walks across the room can appear in one recording from start to finish.

To keep only readings and short motion grids, turn off all three switches. Tap **Apply**. Capture keeps the speaker silent. Use a reliable power supply for a long session. The physical tablet still needs a supervised overnight test.

If the card is unavailable, tap **1 min test**. Move your hand in front of the camera. Tap **End test** or wait for Review. The test uses live sensors and temporary memory. The test does not write files.

**Review** lists the latest 64 session folders. Select a time or filter by sensor. **All readings** shows the saved data for each second. Stars clear when you switch sessions or restart the tablet.

Open **Motion replay**. **Trails** marks current changes in orange and earlier changes in blue. Drag the time bar to pause at one step. Tap **Resume** to continue. At the end, tap **Replay** to start again. Tap **Camera** to hide the trails or **Grid** to see changes alone.

On a computer, open the [offline motion viewer](tools/motion-viewer.html). Select the `.RGB` file and any matching `.RG1` through `.RG8` parts together. New GTC2 recordings include the grids for trails. For older RGB1 recordings, select **Add GRD file**. Choose the matching `.GRD` file. See the [Windows and Linux instructions](docs/ghosttrap-computer-review.md#color-motion-frames-on-windows-and-linux).

To hear a sound, tap a finding with a **Sound clip** label. Tap **Play sound**. To stop early, tap **Stop sound**. Tap **View photo** to open a saved picture. **Sound level only** means there is no clip for that finding. For your next hunt, ask everyone first. Go to **Home**. Tap **Options**. Turn on **Save sound clips**. Tap **Apply**.

### Clear practice findings on the Tab5

1. In **Review**, open the saved hunt. Select a finding. Tap **Delete**.
2. To remove one finding and its files, tap **Delete finding**. All sensor readings and the other findings stay on the card.
3. To remove the selected hunt and its files, tap **Delete hunt** instead. This option also works for a hunt with no findings.
4. Check the date, time, finding count, and file count. To keep everything, tap **Cancel**.
5. To confirm, tap the same delete option again. You cannot undo a deletion. Leave the card in place until Review updates.

Each eight-hour folder counts as a separate hunt. Review checks the log and files before deletion. If the check fails, copy the folder to a computer before you inspect the files.

### Card space

The first session on an empty card uses `GT/00000001/LOG.CSV`. Capture starts another folder every eight hours. Each minute of color recording uses about 26.3 MB. Eight hours of continuous color need about 12.6 GB. Allow [extra space](docs/ghosttrap-hardware.md#eight-hour-microsd-estimate) for photos, sound clips and other files.

Below 11 MiB free, Capture stops color recording. Below 9 MiB free, Capture stops saving new media for that log. Each new log needs 8 MiB free. The tablet does not format cards.

![Signal Scope, Peak Dial, Field Meter, and Trace View on Home](docs/ghosttrap-overview.webp)

## 1. Use the review page

Open `mockups/index.html` in a current browser. Keep the `mockups/ghosttrap` folder beside the page. The controls, fonts, graphs, and sounds work offline.

### Start a capture

1. Open **Home**.
2. For continuous operation, select **Until I stop**. For a timed session, select **Set timer**.
3. If you use a timer, choose a preset or adjust the hours and minutes. Select **Use timer**.
4. Select **Options** to check the inputs and select test clips, image files, or automatic dimming.
5. On Home, select **Arm all sensors**. On the options screen, select **Start capture**.
6. Keep the page open. Select **Test spike** to check the simulated sensors.
7. To finish early, select **Stop and review**. A timer opens the findings automatically.

The browser starts all Capture switches in the **ON** position. It saves changes in local browser storage. The camera still needs your permission. If you clear browser storage, the switches return to **ON**.

The timer accepts one minute through 24 hours. A continuous capture has no time limit. Each eight-hour interval starts a new log. A full browser store can prevent new saves. Export the log if the screen shows **Memory only**.

Capture keeps the speaker silent. If the screen dims, tap the screen to wake the display. A dim screen does not stop Capture.

### Review an overnight example

1. On Home, select **Night demo**. The example covers 10 p.m. to 6 a.m.
2. Select a time in the list or a diamond on the time line.
3. Select **Motion replay**. Compare **Before**, **At trigger**, and **After**.
4. Select **Findings**. Select **All readings** to inspect each second.
5. Select **2+ sensors** to find changes that occurred together. Select **Star** to keep a finding in the **Starred** list.
6. Select **Export** to save a ZIP file. To reopen the file, select **Review**, then **Open log**.

The example contains 28,800 readings and ten findings. At 22:19:31, sound and motion change together. At 01:14:31, the readings suggest a possible tablet bump. A finding identifies a change. The sensors cannot establish the cause.

The browser keeps completed sessions if local storage is available. A reload marks an unfinished session as interrupted. Missing seconds stay empty. Manual tool files clear on reload. See the [log format and display notes](docs/ghosttrap-art.md).

### Try a real camera

1. Ask everyone in the area before you start.
2. Open **Trap Cam**. Select **Use camera**. Give the browser camera access for the test.
3. Move a hand across the view. **Motion trail** shows the path over the live picture.
4. Select **Capture**. Set the smallest area change to record. Check **Save motion frames**.
5. Select **Start camera capture**. Keep the browser tab visible and the device awake.
6. Select **Stop and review**. Open a motion finding. Compare **Trails**, **Camera**, and **Grid**.

The browser can save short change grids for the first 100 findings in each log. With **Save motion frames** on, an automatic replay can start up to two seconds before motion. The replay ends after two seconds of low motion or when Capture stops.

The tab holds up to eight automatic color replays in memory. The replays share about 30 MB, enough for about one minute at 15 frames per second. Longer recordings can use fewer frames per second.

Reloading clears the color pictures. Manual marks and exported camera logs keep no camera images or audio. Leaving the tab stops the local camera. **Home** always uses the simulated sensor set. See the [browser recording limits](docs/ghosttrap-art.md#camera-movement).

### Review controls

| Control | Key | Function |
| --- | --- | --- |
| Help | `H` or `?` | Highlight a control. Select a topic or use **Back** and **Next**. |
| Concept thumbnails | `1` to `4`, left or right arrow | Change the design. Keep the tool and session. |
| Compare | `C` | Show the same tool in four designs. Select a preview. |
| Notes | `N` | Add notes for each design. Mark a favorite. Download all notes. |
| Sound | `S` | Enable the original sound effects. Sound starts off. |
| Replay boot with sound | `B` | Play the three-second title animation with sound. |
| Rotate | `R` | Rotate the display. The padlock locks the orientation. |
| Expand | `F` | Hide the review header and thumbnails. |
| Return | `Esc` | Close the current popup or leave a view. |

### Portable file and local server

From the project folder, build a single HTML file.

```bash
python3 mockups/export.py
```

Open `mockups/dist/GhostTrap.html`. To use a local server, run the following command. Open [the local review page](http://127.0.0.1:8765/).

```bash
python3 mockups/serve.py
```

Browser storage can differ between files, browsers, and server addresses. Use **Export** and **Open log** to move a session.

## 2. Designs and tools

| Design | Main display |
| --- | --- |
| [01 Signal Scope](mockups/index.html#radio/home) | Green PKE graph over eight seconds |
| [02 Peak Dial](mockups/index.html#radar/home) | Amber arc and white peak marker |
| [03 Field Meter](mockups/index.html#kit/home) | Large digits on a light display |
| [04 Trace View](mockups/index.html#night/home) | Four synchronized traces and a blue control panel |

| Tool | Main controls | Hardware or data source |
| --- | --- | --- |
| [Home](mockups/index.html#night/home) | Timer, all sensors, options, last capture, review | Six simulated inputs and one optional Port A input |
| [PKE Meter](mockups/index.html#night/pke) | Five levels, hold, zero, test spike, Geiger clicks, spirit box | Combined readings. The spirit box uses a separate word list. |
| [EVP Lab](mockups/index.html#night/evp) | Stereo display, five-second test clip, normal, half-speed, and reverse playback | ES7210 microphones and ES8388 codec on the tablet |
| [Music Box](mockups/index.html#night/music) | Vibration trigger, three-second countdown, chime, peak reset | BMI270 accelerometer |
| [Trap Cam](mockups/index.html#night/camera) | Motion trail, camera test, change grids, motion trigger, recent frames | SC2356 camera on the tablet or an optional browser camera test |
| [RF & Drain](mockups/index.html#night/rf) | Signal baseline, antenna, scan, power, chip temperature | ESP32-C6 radio, INA226 power monitor, BMI270 |
| [Port A](mockups/index.html#night/port) | Magnetic field, thermal display, distance trigger | Optional external sensors |

## 3. Project files

| Path | Contents |
| --- | --- |
| [mockups/index.html](mockups/index.html) | Browser designs and simulated hunts |
| [tools/motion-viewer.html](tools/motion-viewer.html) | Offline viewer for Tab5 color recordings |
| [mockups/ghosttrap](mockups/ghosttrap) | Displays, controls, motion analysis, logs, audio, and local fonts |
| [mockups/previous.html](mockups/previous.html) | Previous viewer for the original firmware |
| [firmware](firmware) | Ghost Trap firmware for the Tab5 |

Run the browser model tests with Node.js. The tests need no additional packages.

```bash
node --test tests/ghosttrap*.test.js
```

To test the firmware logger on a computer, use Python 3, g++, and zlib. The tests use temporary folders and a simulated clock.

```bash
python3 tests/firmware/run.py
```

---

## 4. Building & Flashing the M5Stack Tab5 Firmware

The project uses matching Arduino and ESP-IDF FatFS headers. [The build script](firmware/exfat.py) enables exFAT in the build directory. The script leaves the SDK files unchanged.

The [audio generator](firmware/generate_boot_audio.js) uses Playwright and Chromium to render the startup sound. The project includes the 24 kHz mono PCM file. Normal builds use the file directly.

The firmware uses an RGB565 framebuffer and a 60 Hz main loop. The display driver updates changed 32 × 32 pixel tiles. The pixel processing accelerator rotates full screens. A background task writes the log to the card. A separate task polls the ST7123 touch panel. The BMI270 supplies orientation data. When the tablet lies flat, the firmware keeps the current orientation. A change in orientation must persist for 350 ms.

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

For a diagnostic command, send `!GT` followed by one command character and a line break. For example, `!GT6` opens Home. The tablet ignores individual characters so a USB echo cannot start a recording.
```bash
cd firmware
pio device monitor --port /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_E8:F6:0A:E2:F7:1B-if00 --baud 115200
```

---

## 5. Field Manual & Hardware Reference

- [Ghost Trap field guide](docs/ghosttrap-field-guide.md) with a practice hunt and instructions for the six tools.
- [Tab5 hardware and card reference](docs/ghosttrap-hardware.md) with the tripod setup, sensor limits and recording formats.
- [Tab5 hardware specification](docs/tab5-spec.md) with pin assignments and sensor addresses.
- [Earlier field manual](docs/kid-coding-guide.md) for the original firmware.
