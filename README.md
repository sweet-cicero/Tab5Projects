# GhostTrap for the M5Stack Tab5

[Open Donnie's illustrated handbook](output/pdf/Donnies-Ghost-Trap-Manual.pdf) · [Open the illustrated print guide](output/pdf/Ghost-Trap-Field-Guide.pdf) · [Read the field guide](docs/ghosttrap-field-guide.md) · [Review hunts on a computer](docs/ghosttrap-computer-review.md) · [Hardware & card reference](docs/ghosttrap-hardware.md) · [Tab5 pinout & build spec](docs/tab5-spec.md)

[Open browser review & simulator](mockups/index.html#night/home) · [Open offline motion viewer](tools/motion-viewer.html) · [Compare boot screens](mockups/boots.html) · [Watch startup animation](docs/ghosttrap-boot.mp4) · [Interface research](docs/ghosttrap-research.md)

**GhostTrap** turns the **M5Stack Tab5** (`ESP32-P4` + `ESP32-C6`) into a kid-friendly scientific mystery and paranormal investigation field kit. Every core ghost-hunting sensor—dual microphones, accelerometer, camera motion grid, 2.4 GHz radio scanner, power/temperature telemetry, speaker, and 3.5 mm headphone jack—is **built right inside the Tab5** (no extra hardware required!). Red Grove **Port A** add-on sensors are **optional future add-ons** (leave Port A empty out of the box, or use built-in **Bench sim** to preview optional tools). GhostTrap logs findings to a microSD card and lets kids and grown-ups test hypotheses together on the tablet or on a computer.

---

## 1. Quick Start on the M5Stack Tab5 (For Donnie & Grown-Ups)

The [Tab5 firmware](firmware) boots with the three-second **Ice Cut** title and startup sound, then opens **Home** (**Trace View**).

- On **Home's top bar**, tap **How to use** to launch the built-in 16-step **First hunt** tutorial. Inside that guide window, tap **Ghost lore** for 12 ghost-story science experiments or **Topics** for 24 illustrated tool lessons. Tap **Review** for saved hunts, **Help** for the current screen, the **moon** icon for red night vision, or the **padlock** to lock 4-way screen rotation.

### Run a Timed or Overnight Capture

1. With the Tab5 off, insert a FAT32 or exFAT microSD card and power on. Look for **Card ready** on Home (if you see **Check card** or **Check SD**, open **Review** and tap **Refresh** to remount—or use **1 min test** to practice in memory without a card).
2. Set the Tab5 on a steady table in steady light (or have an adult attach the [JOBY GorillaPod Custom 1K tripod](docs/ghosttrap-hardware.md#joby-tripod) to the bottom brass socket). Open **Trap Cam → Live view** to check your framing, then return to **Home**.
3. Choose **Until I stop** or **Set timer** (1 minute to 24 hours).
4. **Ask everyone in the room before recording.** Tap **Options**, choose **Save motion frames**, **Save photos**, and **Save sound clips** (all three start **ON**), and tap **Apply** (stored in nonvolatile memory across hunts, card swaps, and restarts; tap **Cancel** to discard edits).
5. Tap **Arm all sensors**. Capture stays silent so its own speaker never triggers a sound finding. After 30 seconds without a touch, the screen dims while logging continues—tap once to wake the display.
6. Let the timer finish or tap **Stop and save** to open **Review**.

If the battery supplies power and its estimated level reaches 2% or less, the Tab5 stops capture and saves the session automatically. The Tab5 checks battery current every half second. A weak external supply can still let the battery discharge. The memory-only test does not save files.

### Connect a USB-A accessory

1. Open **Home → Options → USB accessories**.
2. Turn on **USB-A power** and connect an accessory.
3. Check the camera or microphone row for a compatible format.
4. If the Tab5 shows a video mode, tap **Test camera**. Wait for the frame count.
5. Select **Use USB** or **Built-in** for each input.
6. Tap **Back**. Check your capture options and tap **Apply**.
7. Tap **Arm all sensors**. Check the capture screen for the active USB input.

USB settings take effect immediately. A restart turns USB-A power off and resets both input selections to **Use USB**.
Each USB input replaces the corresponding built-in input during capture. The live tools use the built-in inputs.
If the USB stream stops, capture can use the built-in input again. Check **Review → Findings** for the usual photos, motion clips, sound clips, and spectrum.

| Accessory | Formats to look for |
| --- | --- |
| Webcam, infrared camera, or thermal camera | USB Video Class (UVC) with MJPEG or YUY2. The firmware selects a mode near 640 × 360, up to 1280 × 720. |
| Microphone or webcam microphone | USB Audio Class 1.0 (UAC1) with 16-bit PCM. Use mono or stereo at 16, 32, 44.1, or 48 kHz. |
| Flash drive | USB Mass Storage Class (MSC) with FAT32 or exFAT. |

The USB camera runs at its default frame rate for the selected mode. The capture rate and available USB bandwidth can limit the recorded rate.
Thermal video supplies pictures only. For measured temperatures, use a supported Port A sensor.
The firmware converts USB audio to 16 kHz. A mono microphone supplies the same signal to both channels.
A device count confirms detection only. Test the accessory before a hunt.
**Test camera** checks the USB video stream for four seconds. It saves no images and does not start a session.
The test passes if the Tab5 decodes at least ten frames without a stream error.

The N5 webcam supplied 640 × 360 MJPEG video and 16 kHz mono audio in our test.
After you turn on USB-A power, allow about 15 seconds for the N5 to start.
Wait for the camera row to show **UVC 640 x 360 MJPEG**.
During USB video capture, the Tab5 pauses the built-in camera and updates two graphs at a time.
The sensor tasks continue to collect data between screen updates.

To copy the latest saved session, connect a flash drive and tap **Copy** in **USB accessories**.
Keep the drive and microSD card connected until the screen confirms completion.
The Tab5 copies one session folder to `GT` on the drive. It keeps the original on the card.
It does not format the drive or replace an existing session. If a copy fails, check the drive for a partial `.TMP` folder.

### Select a temperature unit

On the Tab5, open **Home → Options**. Under **Temperature**, select **Celsius** (default) or **Fahrenheit**. Tap **Apply**. The Tab5 keeps the setting after a restart. It applies to live readings and previous findings. The card stores Celsius values in either mode. The U028 drop threshold stays at 3 °C (5.4 °F).

### Set the wait between findings

Open **Home → Alert limits → Wait time**. Select 1 to 120 seconds and tap **Apply**. The default is 8 seconds. Each sensor uses the selected time independently. For example, a Bluetooth finding does not delay a sound or Wi-Fi finding. Triggers in the same second share one finding.

Select **1 s** to record each qualifying second after the initial three seconds. Sustained signals can create many findings and use more card space. Motion video and U028 temperature drops keep their separate rules below.

### Inspect sound and sensor readings

**Arm all sensors** saves a summary each second. In **Review → Findings**, select a finding.

- Tap **Spectrogram** to see frequencies up to 8 kHz in a saved WAV clip. Bright colors show stronger signals. Use **1x**, **0.5x**, or **Reverse** to follow playback. A dashed line marks the start of the finding second when the log includes the time offset.
- Tap **Sensors** for microphone balance, sound rise, peak frequency, acceleration, rotation, orientation, IMU temperature, radio signal strength, and power readings. Supported Port A sensors can also supply ambient temperature, humidity, or magnetic field components.
- Use **−1 s** and **+1 s** to compare readings. Open **All readings** for the original measurements, including U028 object temperature. A dash indicates a missing measurement.

Capture uses the saved media options. Enable **Save sound clips** for spectrograms. Capture saves mono audio clips for findings and video for motion events. It does not save continuous audio, separate microphone tracks, raw thermal images, or radio device identities in the log. The additional measurements provide context. They do not create new alert types.

### Review, Star & Clean Up Hunts on the Tab5

- **Review** lists up to 64 saved 8-hour hunt folders (`GT/00000001`, ...). Filter findings by sensor, tap **2+ sensors** for multi-sensor coincidences, or tap **All readings** to step second by second (`-1 s` / `+1 s`).
- **Star bookmarks persist on the card:** Tapping **Star** saves that clue in the hunt folder's `STARS.TXT`, so your starred picks stay marked across session switches and restarts.
- **Motion replay, sound & photos:** Tap **Motion replay** (**Trails**, **Camera**, or **Grid**; clips start up to 2 s before motion and continue until motion stays below half the alert limit for ~2 s), **Play sound** / **Stop sound**, or **View photo**.
- **Delete practice or interrupted hunts:** Select a finding (or a whole hunt), tap **Delete**, choose **Delete finding** or **Delete hunt** (which also cleans up interrupted or 0-row crash sessions), verify the counts, and tap a second time to confirm.

### The Six Live Investigation Tools (Outside Capture)

| Tool | Exact Tab5 Controls | Hardware & Saved Files |
| :--- | :--- | :--- |
| **Home** | `Until I stop`, `Set timer`, `Options` (`Apply`/`Cancel`), `Alert limits`, `1 min test`, `Arm all sensors`, `Last capture` | 4 live 8-second traces (`Sound`, `Vibration`, `Motion`, `Radio`); saves hunts under `/sdcard/GT/000000XX/` |
| **PKE Meter** | `Zero`, `Hold` / `Resume`, `Geiger off` / `Geiger on`, `Test spike` | Combined `0..100` change score and 5-segment K-II bar *(Note: `Spirit box` word sweep exists only in the browser simulator, not on Tab5)* |
| **EVP Lab** | `Record 5 s` / `Stop`, `Play 1x`, `Play 0.5x`, `Reverse`, saved clip browser (`< Prev clip` / `Next clip >`), `Headphone boost off` / `Headphone boost on` (`Plug in headphones for boost` when unplugged) | ES7210 dual mics + ES8388 DAC; saves `/sdcard/EVP_*.WAV` at card root and replays any saved clip; plugging in 3.5 mm headphones auto-mutes the 1 W speaker |
| **Music Box** | `Light` / `Medium` / `Heavy`, `Arm music box` / `Disarm`, `Test chime`, `Reset peak` | BMI270 seismograph; 3-second countdown triggers haunted chime + `/sdcard/EVID_*.BMP` photo |
| **Trap Cam** | `Motion glow`, `Motion only`, `Red night` (camera-scoped), `Thermal` (`Bench sim` practice preview or optional `U016` add-on), `Live view`, `Take photo`, `Arm trap` / `Disarm`, **4 tappable thumbnails** (`640 × 360` preview + `Close`) | SC2356 camera; armed trap triggers at 20% motion and saves `/sdcard/EVID_*.BMP` at card root |
| **RF & Drain** | `Internal 3D` / `External MMCX`, `Rescan 2.4 GHz`, `Lock baseline` / `Reset baseline` | ESP32-C6 Wi-Fi/BLE count & unified baseline delta (`dB`), live INA226 power (`mW`), BMI270 chip temp (`°C`) |
| **Port A** *(optional add-ons & Bench sim)* | `Bench sim off` / `Bench sim on` (off by default; built-in practice mode when Port A is empty), Landscape tool tabs / Portrait 3-panel stack, `Zero magnetic field`, `Overlay off` / `Overlay on`, `Arm tripwire` / `Disarm tripwire` | **Optional future add-on sensors — leave Port A empty out of the box!** Connect **one optional Grove sensor at a time** (never use a passive 1-to-3 hub): optional `U134` (`MMC5603NJ` `0x30`) / `BMM150` (`0x13`) EMF, optional `U016` (`MLX90640` `0x33` — **not** incompatible `Thermal2` `U149`), optional `U028` (`MLX90614` `0x5A`), optional `U172`/`U010` (`VL53L1X`/`L0X` `0x29`) doorway tripwire, optional `U174` (`SHT40` `0x44` `ENV-IV`) |

### U028 temperature findings

Connect the U028 to Port A. Turn off **Bench sim**. Aim the sensor at one surface and tap **Arm all sensors**. Keep the sensor still for three stable seconds to set the reference temperature.

A drop of at least 3 °C below the reference creates a finding, even during the wait time after another finding. The temperature must rise to within 1.5 °C of the reference or higher before another drop can trigger. The log combines triggers in the same second.

In **Review → Findings**, select a finding to see the U028 object temperature for eight seconds on each side. The center line marks the finding. Gaps indicate missing readings. Tap the graph on the Tab5 to select **16 seconds**, **1 minute**, or **4 minutes**. Use **Port A** to filter the list by sensor triggers.

### Motion video

After the first three seconds, motion can start a video during the wait between findings. An open video includes ongoing movement. If color video is off, the wait between motion grids still applies.

In **Capture Options**, enable **Save motion frames**. Select **15 fps** (default) or **30 fps**. Tap **Apply** to save the choice across restarts.

Use 30 fps in bright light. This setting limits the exposure time and uses about 52.5 MB per minute. At 30 fps, Capture starts a new video part every 30 minutes and a new log every four hours. At 15 fps, these intervals are one hour and eight hours. Standalone motion grids stay at 15 fps.

### MicroSD Space Limits

Each minute of `160 × 90` 15 fps `GTC2` color motion video uses ~26.3 MB (~12.6 GB for 8 hours of non-stop movement; typical overnight hunts use far less). Below **11 MiB** free, Capture stops color frames while keeping 4-second `.GRD` grids; below **9 MiB** free, new media stops while `LOG.CSV` readings continue; starting a new log requires **8 MiB** free. The firmware never formats cards.

---

## 2. Computer MicroSD Review & Browser Simulator

### Open Real Tab5 MicroSD Hunts on Windows or Linux

1. Turn off the Tab5, insert the microSD card into your computer, and **Copy** the `GT` folder (plus any root-level `EVP_*.WAV` and `EVID_*.BMP` files) into a private local folder. Safely eject the card. See the full [computer review guide](docs/ghosttrap-computer-review.md).
2. **Full Hunt Review (`mockups/index.html` or `mockups/dist/GhostTrap.html`):** Open the page in Edge, Firefox, or Chrome, open **Review**, and click **Open Tab5 SD folder** (or **Open log**). Select your copied `GT/00000007` folder (or `GT` / card backup folder) to inspect all findings, `LOG.CSV` readings, 24-bit `.BMP` photos, `.WAV` clips, `.GRD` trails, `GTC2`/`RGB1` `.RGB`+`.RG1..8` video replays, and root `EVP_*.WAV` / `EVID_*.BMP` files in one click!
3. **Dedicated Offline Motion Viewer (`tools/motion-viewer.html`):** Open [`tools/motion-viewer.html`](tools/motion-viewer.html) locally (`Ctrl + O`) to play `.RGB` + `.RG1..RG8` color motion recordings, **standalone `.GRD` motion-grid files** (from hunts with `Save motion frames: OFF`), or `LOG.CSV` / hunt folders with a finding selector list.

### Browser Simulator, Webcam Test & Design Workbench

Opening [`mockups/index.html`](mockups/index.html) also provides an offline browser simulator of **Trace View** (`Options` with `Apply`/`Cancel`, `Alert limits`, `1 min test`, `Night demo` 8-hour sample hunt, `Delete finding`/`Delete hunt`, ZIP export/import, and an optional real webcam motion test under **Trap Cam → Use camera**).

![Signal Scope, Peak Dial, Field Meter, and Trace View on Home](docs/ghosttrap-overview.webp)

Keyboard shortcuts in the browser simulator: `H` / `?` (Help), `R` (Rotate), `S` (Sound effects), `B` (Replay startup animation), `F` (Expand), `C` (Compare designs `1`–`4`), `N` (Design notes), and `Esc` (Close modal/view).

To build the self-contained single-file `mockups/dist/GhostTrap.html` or run a local static server (`http://127.0.0.1:8765/`):

```bash
python3 mockups/export.py
python3 mockups/serve.py
```

---

## 3. Project Layout, Tests & Print Guide Pipeline

| Path | Contents |
| :--- | :--- |
| [`firmware/`](firmware) | ESP32-P4 + ESP32-C6 GhostTrap firmware (`src/hal`, `src/ui`, `exfat.py`, `flash.sh`, `generate_guide.py`) |
| [`mockups/index.html`](mockups/index.html) & [`mockups/ghosttrap/`](mockups/ghosttrap) | Offline Tab5 SD card hunt reader, Trace View simulator, webcam motion tester, and `export.py` bundler |
| [`tools/motion-viewer.html`](tools/motion-viewer.html) | Standalone offline viewer for `.RGB` (`.RG1..RG8`), `.GRD` motion grids, and `LOG.CSV` hunt folders |
| [`output/pdf/Donnies-Ghost-Trap-Manual.pdf`](output/pdf/Donnies-Ghost-Trap-Manual.pdf) | 36-page illustrated Ghost Detective handbook built from [`docs/manual/build_manual.py`](docs/manual/build_manual.py) |
| [`output/pdf/Ghost-Trap-Field-Guide.pdf`](output/pdf/Ghost-Trap-Field-Guide.pdf) | 44-page illustrated US Letter printable field guide built from [`docs/guide/build.py`](docs/guide/build.py) |
| [`tests/`](tests) | Node.js browser/viewer/guide tests (`tests/ghosttrap*.test.js`) and host ASan/UBSan C++ tests (`tests/firmware/run.py`) |

```bash
# Run browser, guide sync, SD reader, and motion-viewer tests (Node.js stdlib only)
npm test
# or: node --test tests/ghosttrap*.test.js

# Run host C++ firmware logger, UI, and storage tests (Python 3 + g++ + zlib, ASan/UBSan)
python3 -B tests/firmware/run.py

# Regenerate firmware/src/ui/guide_pages.h after editing mockups/ghosttrap/guide-pages.js
python3 firmware/generate_guide.py

# Rebuild and verify the 44-page US Letter PDF guide (install docs/guide/requirements.txt)
python3 docs/guide/build.py
python3 docs/guide/check.py
```

---

## 4. Building, Flashing & Serial Diagnostics (`!GT`)

See [`docs/tab5-spec.md`](docs/tab5-spec.md) for full ESP32-P4 (`rev v1.3` pre-`rev.300`) GPIO pinouts, internal `I2C0` / optional external `Port A` add-on address tables, `exfat.py` FatFS patching, and embedded boot assets (`boot.pcm`, `ice.rgb`).

### Compile & Flash

```bash
# 1. Compile firmware offline -> firmware/.pio/build/m5stack-tab5/firmware.bin
cd firmware
pio run

# 2. Auto-detect attached M5Stack Tab5 (USB JTAG 303a:1001) and flash safely
cd ..
./firmware/flash.sh
```

`./firmware/flash.sh` automatically locates `/dev/serial/by-id/*Espressif_USB_JTAG*` (or matches USB VID:PID `303a:1001` via `udevadm` so non-Tab5 serial devices are ignored) and asks for confirmation (`--yes` flashes non-interactively; `--port /dev/ttyACM*` overrides the port).

### USB-C Serial Monitor & `!GT` Diagnostic Commands

Monitor live 115200-baud telemetry (`[TAB5-BOOT]`, `[TAB5-LIVE]`, `[TRACE]`):

```bash
pio device monitor --baud 115200
```

While Capture is idle, send `!GT` followed by a command on its own line (single stray bytes are ignored so terminal echo can never trigger actions):

| Serial Command | Action |
| :--- | :--- |
| `!GTU` | Toggle USB-A host power while capture is idle. |
| `!GTI` | Show USB-A power, device count, last device ID, input formats, and test result. |
| `!GTW` | Run the USB webcam test. Use `!GTI` to read the result. |
| `!GT6` | Open **Home** (`Trace View`) |
| `!GT0` .. `!GT5` | Open **PKE Meter** (`0`), **EVP Lab** (`1`), **Music Box** (`2`), **Trap Cam** (`3`), **RF & Drain** (`4`), or **Port A** (`5`, optional add-ons & `Bench sim`) |
| `!GTR` | Cycle display orientation (`0` Portrait `720×1280` → `1` Landscape `1280×720` → `2` Inv. Portrait → `3` Inv. Landscape) |
| `!GTL` | Toggle orientation lock (`AUTO` ↔ `LOCKED`) |
| `!GTF` | Cycle Trap Cam filter (`Motion glow` → `Motion only` → `Red night` → `Thermal` → `Live view`) |
| `!GTS` | Trigger a timestamped Trap Cam snapshot (`/sdcard/EVID_*.BMP`) |
| `!GTT` | Trigger simulated optional Port A spike + synth sweep burst |
| `!GTM` | Play Haunted Music-Box chime melody |
| `!GTE` | Record a 2-second 16 kHz EVP clip |
| `!GTV` / `!GTH` | Play the active EVP clip in **Reverse** (`!GTV`) or **0.5x Half-Speed** (`!GTH`) |
| `!GTP` | Fire a Geiger click and trigger an ESP32-C6 2.4 GHz Wi-Fi scan |
| `!GTG` | Toggle optional Port A **Bench sim** practice mode (`OFF` ↔ `ON`) |
| `!GTCYYYY-MM-DD HH:MM:SS` | Set the RX8130CE real-time clock, clear its `VLF` power-loss flag, and sync system time |

---

## 5. Documentation Index

- **[Donnie's Illustrated GhostTrap Manual (PDF)](output/pdf/Donnies-Ghost-Trap-Manual.pdf)** — 36-page Ghost Detective handbook, lore compendium, screen tours, 5 missions, and printable Case Log.
- **[Illustrated Print Field Guide (PDF)](output/pdf/Ghost-Trap-Field-Guide.pdf)** — 44-page US Letter guide for kids and grown-ups ([build notes](docs/guide/README.md)).
- **[Ghost Trap Field Guide](docs/ghosttrap-field-guide.md)** — Hands-on 1-minute hunt, sensor experiments, five extra missions, and optional future Port A add-on models.
- **[Computer Review Guide](docs/ghosttrap-computer-review.md)** — Windows 11 & Linux microSD backup, 1-click `GhostTrap.html` / `motion-viewer.html` playback, and `LOG.CSV` technical appendix.
- **[Overnight Hardware & Card Reference](docs/ghosttrap-hardware.md)** — Camera/grid timing, `GTC2`/`RGB1` binary formats, microSD space budgets, and bench acceptance checklist.
- **[Tab5 Hardware & Build Specification](docs/tab5-spec.md)** — ESP32-P4 / ESP32-C6 GPIO map, `I2C0` & `PI4IOE` expanders, optional Port A add-on compatibility rules, and PlatformIO build architecture.
