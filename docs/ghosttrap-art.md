# GhostTrap displays and capture files

[Open Home](../mockups/index.html#night/home) · [See all four displays](ghosttrap-overview.webp) · [Check the Tab5 hardware](ghosttrap-hardware.md)

## Display sources

The [four thumbnails](../mockups/ghosttrap/assets) show the actual Home screens. The [app icon](../mockups/ghosttrap/assets/ghost.svg) and [control icons](../mockups/ghosttrap/icons.js) use SVG paths. The [graphs](../mockups/ghosttrap/signals.js) use the same sample buffer as the meter.

The radio guide shows signal bars, a waveform, and two captions. The RF screen shows signal changes over time. The optional Port A tripwire (or built-in `Bench sim` preview) shows a distance scale. No screen estimates a source position from radio strength.

## Sensor inputs

The [simulation](../mockups/ghosttrap/readings.js) updates the meter at 25 Hz. The graph holds eight seconds. The meter uses the weights in [hal_ghost.cpp](../firmware/src/hal/hal_ghost.cpp). The five indicator levels change at 17, 36, 58, and 80.

The [capture model](../mockups/ghosttrap/capture.js) stores one row per second. The following values trigger example findings. A real installation needs tests for the surface, lighting, and sound levels.

| Input | Example trigger | What to check |
| --- | --- | --- |
| Sound | 62 relative dB | A short rise can indicate a tap or a closing door. The microphones need calibration for absolute sound levels. |
| Vibration | 45 mg | Check whether the tablet moved. |
| Camera | 20% motion | Inspect the cells that changed. Check for a change in lighting. |
| Radio | 5.5 dB change | Check the timing of Wi-Fi scans. A delayed scan cannot locate a person. |
| Power | Context only | Check power changes against screen and radio activity. |
| Chip temperature | Context only | The chip can warm up while the tablet runs. |
| Optional Port A add-on | 40 mG change, below 15 °C, or below 1.8 m | Optional future add-on (not needed to start); select one compatible sensor or preview with `Bench sim`. |

The simulator groups triggers less than eight seconds from the latest peak. The list shows the peak time and all contributing sensors. The **2+ sensors** filter shows changes in more than one input. The night example includes a possible bump and a change in room lighting. These labels describe test cases.

## Camera movement

The [motion analyzer](../mockups/ghosttrap/motion.js) compares image brightness on a 320 × 180 grid. The [Tab5 camera code](../firmware/src/hal/hal_camera.cpp) also uses a brightness grid. The firmware weights and smooths its motion score. The browser camera test reports the percentage of pixels that changed.

- **Motion trail** shows the live camera picture with fading marks over recent changes. Without camera access, the browser shows a simulated grid.
- **Motion only** uses a high-contrast mask.
- **Red night** changes the display color. The camera still needs light.
- **Thermal** uses `Bench sim` practice mode (or an optional Port A thermal add-on on Tab5).
- **Live view** shows the current picture only during a local camera test.

The local camera test checks brightness up to 15 times per second. A change in the same direction across more than 75% of the image can indicate an exposure change. The test excludes that frame from motion triggers. The test also flags low light.

### Color replay in the browser tab

With **Save motion frames** on, the [camera log](../mockups/ghosttrap/camera-log.js) keeps 160 × 90 RGB565 pictures for automatic motion findings. A replay starts up to two seconds before the trigger. Each motion reading at or above half the selected limit extends the recording for another two seconds. Stopping Capture ends the recording.

The tab keeps up to eight automatic color replays in about 30 MB of shared memory. The limit of 900 pictures allows about one minute in total at 15 frames per second. When space runs out, the tab removes the oldest color replay first. For a single long recording, the tab can keep fewer pictures per second. Each picture keeps its original time.

**Trails** shows changes over the pictures. **Camera** hides the marks. **Grid** shows changes alone. During a gap, the last picture keeps its original time. Keep the tab visible during Capture. Leaving the tab stops the camera. Reloading clears the color pictures.

### Short grids in saved browser logs

The first 100 findings in each log can include a short grid replay. Later findings keep their times and readings. Each replay has 15 or 16 steps at quarter-second intervals. Seven steps precede the trigger. Seven or eight follow the trigger.

Each grid has 24 × 14 cells, a motion percentage and a brightness value. A missing grid stays empty.

Manual marks use grids only. The browser saves the short grids in checkpoints and exports. A local camera log contains no camera pictures, audio or simulated Tab5 readings. To open a real Tab5 microSD hunt folder or `LOG.CSV` on a computer, use **Open Tab5 SD folder** / **Open log** in the browser review page or open `.RGB` / `.GRD` / `LOG.CSV` files in the [offline motion viewer](../tools/motion-viewer.html).

## Capture files

The [archive module](../mockups/ghosttrap/archive.js) reads both real Tab5 microSD hunt folders (`GT/000000XX/LOG.CSV` in `GT1`/`GT2`/`GT3` format, 24-bit `.BMP` photos, `.WAV` sound clips, 60-step 15 fps `.GRD` grids, `GTC2`/`RGB1` `.RGB` + `.RG1..RG8` color motion recordings, and card-root `EVP_*.WAV` / `EVID_*.BMP` files) and its own exported browser `session.json` / ZIP archives. Browser ZIP exports write 24-bit `.BMP` images and 60-step 15 fps grids matching the Tab5 format.

| Path | Contents |
| --- | --- |
| `session.json` | Start time, offset, duration, part number, settings, readings, findings, selected stars, and available change grids |
| `readings.csv` | Timestamp, elapsed seconds, data status, and sensor values. A gap has empty readings. |
| `events.csv` | Timestamp, sources, peak, star, test flag, optional file paths, and note |
| `clips/*.wav` | Optional simulated five-second mono sound, 16 kHz, 16 bits per sample |
| `frames/*.bmp` | Optional 24-bit color BMP image of a motion frame or snapshot |
| `README.txt` | File descriptions |

The simulated Tab5 row contains the PKE score, sound, vibration, motion, radio change, chip temperature, power, Wi-Fi count, BLE count, and optional Port A value. The CSV omits the last column when optional Port A has no sensor. The local camera row contains only changed area and brightness.

The browser saves checkpoints during Capture. It starts a new log every eight hours. A duration of zero means **Until I stop**. The simulator does not manufacture readings while the browser pauses sampling. **Night demo** and **Skip to end** explicitly generate example readings.

The browser uses local storage. If storage fails, export the session before you leave the page. The [Tab5 firmware](ghosttrap-hardware.md#gt3-card-files) saves separate logs and media on a microSD card.
