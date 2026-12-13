# GhostTrap displays and capture files

[Open Home](../mockups/index.html#night/home) · [See all four displays](ghosttrap-overview.webp) · [Check the Tab5 hardware](ghosttrap-hardware.md)

## Display sources

The [four thumbnails](../mockups/ghosttrap/assets) show the actual Home screens. The [app icon](../mockups/ghosttrap/assets/ghost.svg) and [control icons](../mockups/ghosttrap/icons.js) use SVG paths. The [graphs](../mockups/ghosttrap/signals.js) use the same sample buffer as the meter.

The radio guide shows signal bars, a waveform, and two captions. The RF screen shows signal changes over time. The tripwire shows a distance scale. No screen estimates a source position from radio strength.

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
| Optional Port A | 40 mG change, below 15 °C, or below 1.8 m | Select one compatible sensor for the test. |

The simulator groups triggers less than eight seconds from the latest peak. The list shows the peak time and all contributing sensors. The **2+ sensors** filter shows changes in more than one input. The night example includes a possible bump and a change in room lighting. These labels describe test cases.

## Camera movement

The [motion analyzer](../mockups/ghosttrap/motion.js) compares image brightness on a 320 × 180 grid. The [Tab5 camera code](../firmware/src/hal/hal_camera.cpp) also uses a brightness grid. The firmware weights and smooths its motion score. The browser camera test reports the percentage of pixels that changed.

- **Motion trail** shows the live camera picture with fading marks over recent changes. Without camera access, the browser shows a simulated grid.
- **Motion only** uses a high-contrast mask.
- **Red night** changes the display color. The camera still needs light.
- **Thermal** uses a simulated Port A sensor.
- **Live view** shows the current picture only during a local camera test.

The local test checks brightness about ten times per second. A change in the same direction across more than 75% of the image can indicate an exposure change. The test excludes that frame from motion triggers. The test also flags low light.

The [camera log](../mockups/ghosttrap/camera-log.js) checks motion every quarter second. Each replay holds 15 or 16 grids of 24 × 14 cells. Seven grids precede the trigger. Seven or eight follow the trigger. Each grid stores change strength, motion percentage, and brightness. A missing grid stays empty.

The first 100 findings in each log can include a replay. Later findings keep their times and readings. The tab must stay visible. Leaving the tab releases the camera. A local camera log contains no simulated Tab5 readings.

With **Save motion frames** on, the tab keeps up to four seconds of color images for each of the last eight automatic replays. **Trails** shows changes over the pictures. **Camera** hides the marks. **Grid** shows changes alone. Manual marks use grids only. Reloading the tab clears the pictures. The browser excludes camera images from storage and exports.

## Capture files

The [ZIP writer](../mockups/ghosttrap/archive.js) uses the original time zone offset. Each row also has an elapsed time. The browser can read its own ZIP file or the enclosed JSON file. The browser does not extract media files during import.

| Path | Contents |
| --- | --- |
| `session.json` | Start time, offset, duration, part number, settings, readings, findings, selected stars, and available change grids |
| `readings.csv` | Timestamp, elapsed seconds, data status, and sensor values. A gap has empty readings. |
| `events.csv` | Timestamp, sources, peak, star, test flag, optional file paths, and note |
| `clips/*.wav` | Optional simulated five-second mono sound, 16 kHz, 16 bits per sample |
| `frames/*.bmp` | Optional grayscale image of a simulated motion grid |
| `README.txt` | File descriptions |

The simulated Tab5 row contains the PKE score, sound, vibration, motion, radio change, chip temperature, power, Wi-Fi count, BLE count, and Port A value. The CSV omits the last column when Port A has no sensor. The local camera row contains only changed area and brightness.

The browser saves checkpoints during Capture. It starts a new log every eight hours. A duration of zero means **Until I stop**. The simulator does not manufacture readings while the browser pauses sampling. **Night demo** and **Skip to end** explicitly generate example readings.

The browser uses local storage. If storage fails, export the session before you leave the page. The proposed tablet implementation needs separate microSD write checks and recovery tests.
