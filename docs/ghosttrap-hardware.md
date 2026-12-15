# GhostTrap overnight Capture on the Tab5

The [Tab5 firmware](../firmware/src/main.cpp) uses the Trace View design. The [background logger](../firmware/src/hal/hal_capture.cpp) saves one summary row per second. [Review](../firmware/src/ui/ui_review.cpp) opens the saved readings, motion replays, photos, sound clips and `STARS.TXT` bookmarks. On a computer, both the [browser review app](../mockups/index.html) (`Open Tab5 SD folder` / `Open log`) and the [offline motion viewer](../tools/motion-viewer.html) can open real Tab5 microSD hunt folders, `LOG.CSV` logs and standalone `.GRD` or `.RGB` motion files. See the [field guide](ghosttrap-field-guide.md) for a one-minute test with a partner.

The [M5Stack reference code](https://github.com/m5stack/M5Tab5-UserDemo/blob/main/platforms/tab5/components/m5stack_tab5/m5stack_tab5.c#L516-L584) uses SDMMC slot 0 and LDO channel 4. The card worker first tries four data lines. If the first attempt fails, the worker tries one data line at 10 MHz. Any FatFS/SDMMC I/O error clears the mounted flag immediately so reinserting a card allows automatic remounting without a reboot. The firmware never formats the card.

## Camera and motion replay

The [camera](../firmware/src/hal/hal_camera.cpp) supplies 1280 × 720 raw frames. The [exposure control](../firmware/src/hal/camera_rate.h) selects 15 frames per second in dim light or up to 30 in bright light. The preview and photos use 640 × 360 pixels. In a dim room, one Tab5 showed about 13 frames per second in **Motion glow** and 15 in **Live view**. These preview measurements apply to that test.

The [motion detector](../firmware/src/hal/hal_capture.cpp) samples 16 positions in each cell of a 24 × 14 grid. The detector uses the same positions with or without color recording. The detector waits two seconds after startup, a frame gap over one second, or a change in orientation. Below 8% brightness, the detector skips the grid reading. If most cells brighten or darken together, the detector subtracts the common change before measuring local movement.

The preview, photos, motion frames and grid use the same [camera orientation](../firmware/src/hal/camera_view.h). The sensor on this Tab5 is 180 degrees from the display reference. The firmware corrects the direction as it reads the pixels. The correction keeps the mirror effect of the front camera.

During Capture, the camera task reads the grid and the small color image from the same sensor frame. If a frame has the strongest motion so far in that second, the photo option keeps a raw copy. The card task converts the selected photo to BMP. The camera task has priority over card writes.

On one Tab5, a test with generated sensor data took about 17 to 18 milliseconds per motion image. The test included the grid and checksum. With a full photo copy, the longest time was 59.3 milliseconds. The test used 16 images in each of two orientations. These times exclude sensor delivery, display updates and card writes. At 15 frames per second, the time between frames is about 66.7 milliseconds.

### How long does a motion recording last?

With **Save motion frames** on, [Capture](../firmware/src/hal/hal_capture.cpp) saves 160 × 90 color pictures and motion grids at 15 steps per second. Each step keeps the largest measured change and its matching picture when available. The camera can supply a picture during a gap in grid readings.

1. The first change that reaches the motion limit in the finding second starts the recording. Capture includes up to two seconds before that change.
2. Each reading at or above half the limit extends the recording by two seconds from that reading. Capture rounds the half limit up to a whole percent. For the default 10% limit, 5% keeps the recording open.
3. After two seconds without another qualifying reading, Capture closes the recording. The timer or **Stop and save** can end the recording sooner.

While the recording stays open, further motion belongs to the same finding. After the wait time, another sensor can start a separate finding. At an eight-hour session boundary, continued movement can start a new finding in the next session.

Capture also writes a separate four-second grid for the start of a motion recording. The grid has 60 steps numbered from zero. Step 30 marks the trigger. With color recording off, the grid centers on the largest change in the finding second.

### What Review shows

In [Motion replay](../firmware/src/ui/ui_review.cpp), **Trails** marks current changes in orange and earlier changes in blue. The red night display uses different colors. **Camera** shows the pictures alone. **Grid** shows brightness changes. Review draws the trails from the grid during playback. A shadow can leave a path like a moving hand.

If the card needs more time, Review pauses the playback clock. During a camera gap, Review can hold the last picture and show the time of that picture. **No reading** means the selected step has no grid. A gap does not establish that the scene stayed still.

If the color recording is unavailable, Review can use the separate grid with a saved BMP photo. **STILL PHOTO** identifies this view. Without a picture, Review shows **GRID ONLY**.

### JOBY tripod

The [JOBY GorillaPod Custom 1K Kit](https://www.ldlc.com/en/product/PB00561509.html), model JB01766-BWW, has black legs and blue feet. The [ball head](https://www.bhphotovideo.com/lit_files/396654.pdf#page=7) uses the same 1/4″-20 thread as the [Tab5 tripod socket](https://docs.m5stack.com/en/core/Tab5).

1. Spread the three feet on a steady table away from the edge.
2. Ask an adult to support the Tab5 while attaching the screw to the brass socket beside the card slot.
3. Check that all three feet stay on the table. Leave enough slack in the power cable.
4. Open **Trap Cam**. Tap **Live view** to check the camera angle. Return to **Home** before Capture.

## Existing hardware and firmware

The [M5Stack Tab5 specifications](https://docs.m5stack.com/en/core/Tab5) list the built-in onboard sensors that run every core hunt and mission out of the box. Red **Port A** is left empty by default and accepts **optional future add-on sensors** (with built-in **Bench sim** available to preview optional tools without extra hardware).

| Source | Available readings | Limits in this build |
| --- | --- | --- |
| [BMI270](../firmware/src/hal/hal_imu.cpp) | Tablet acceleration, rotation, chip temperature | Heat from the tablet affects chip temperature. Room temperature needs a separate sensor. |
| [ES7210 microphones](../firmware/src/hal/hal_audio.cpp) | Relative sound level, spectrum, channel balance | [EVP Lab](../firmware/src/ui/ui_audio.cpp) records five-second clips to `/sdcard/EVP_*.WAV` and plays any saved clip at `1x`, `0.5x`, or `Reverse`. Capture saves up to five seconds of mono audio per finding. Plugging in 3.5 mm headphones (`PI4IOE1 P7`) mutes the built-in 1 W speaker (`PI4IOE1 P1`) and unlocks **Headphone boost off** / **Headphone boost on** playback volume boost. Playback stops microphone input. |
| [SC2356 camera](../firmware/src/hal/hal_camera.cpp) | Image changes, 160 × 90 motion frames, 640 × 360 photos | The camera runs during Capture and in Trap Cam (tapping any of the 4 Trap Cam thumbnails opens a full `640 × 360` preview; standalone snapshots save to `/sdcard/EVID_*.BMP`). Poor light and exposure changes can distort the result. |
| [ESP32-C6 radio](../firmware/src/hal/hal_wireless.cpp) | Wi-Fi and Bluetooth Low Energy (BLE) counts and per-BSSID signal changes | The worker requests scans about every 25 seconds. Each list holds up to 16 results. Capture tracks per-device adaptive RSSI baselines and excludes simulated devices. A missing reading leaves a gap. |
| [INA226 and RX8130CE](../firmware/src/hal/hal_power_storage.cpp) | Voltage, current, date and time | A failed clock check (`VLF=1`) selects elapsed time until reset via `!GTCYYYY-MM-DD HH:MM:SS`. Capture excludes power and chip temperature. |
| Optional [Port A](../firmware/src/hal/hal_ghost.cpp) add-ons | Optional magnetic field (`mG`), air temperature, humidity, surface temperature or distance (empty out of the box; not required) | When an optional add-on sensor is connected, Capture accepts live magnetic field (`capture::Emf`), thermal camera (`capture::Thermal`), single-point thermometer (`capture::Ncir`) and distance (`capture::Distance`) readings. Optional ambient air temperature and humidity (`SHT40` `U174` `ENV-IV`) stay on the live Port A screen. |

**Radio test.** The test tablet reported ESP-Hosted version 1.4.1 on the ESP32-C6. Wi-Fi supplied live readings. The BLE channel was unavailable during Capture.

**Optional Port A add-on compatibility.** All Port A sensors are **optional future add-ons** (never required; leave Port A empty out of the box, or use **Bench sim** for practice). If connecting an optional add-on unit, connect **one optional unit at a time** (do not use a passive 1-to-3 Grove Hub splitter, which mixes `100 kHz` SMBus `U028` with `400 kHz` I2C devices). For optional magnetic EMF measurements, the firmware supports **MEMSIC `MMC5603NJ` at `0x30`** (optional [M5Stack Unit-Compass U134](https://docs.m5stack.com/en/unit/Unit-Compass)) and **Bosch `BMM150` at `0x13`**. (The [Mini IMU-Pro](https://docs.m5stack.com/en/unit/Unit_Mini_IMU-Pro) puts its BMM150 at `0x10` on a [second bus](https://docs.m5stack.com/en/product_i2c_addr).) For optional ambient room air temperature and relative humidity, the firmware supports **Sensirion `SHT40` at `0x44`** (optional [M5Stack Unit ENV-IV U174](https://docs.m5stack.com/en/unit/ENV%E2%85%A3%20Unit)). Do **not** substitute **Unit Thermal2 (`U149`, `0x32` MCU protocol)** for optional **Unit Thermal (`U016`, `0x33` raw `MLX90640`)**.

**Shared resources.** The [input task](../firmware/src/hal/hal_core.cpp), audio, camera, radio and optional Port A share core 0. The camera and display share PSRAM. The logger checks write lengths and synchronizes each batch. During Capture, the camera supplies motion grids and optional images to the card task. The manual tools stay closed.

<a id="port-a-findings"></a>
## Optional Port A add-on findings

Port A devices are **optional future add-ons**—Capture runs completely on the built-in sensors when Port A is left unplugged. If using an optional Port A add-on, connect one optional unit at a time, turn off **Bench sim**, check the [Port A panel](../firmware/src/ui/ui_hardware.cpp) for a live reading, return to Home, and tap **Arm all sensors**.

The [sensor task](../firmware/src/hal/hal_ghost.cpp) sends fresh readings from a connected optional sensor to Capture automatically. The optional manual tripwire can stay off.

| Optional Port A add-on unit | Live reading | Capture summary for each second (when connected) |
| --- | --- | --- |
| Optional [Unit-Compass U134](https://docs.m5stack.com/en/unit/Unit-Compass) / Mini Magnetometer | `MMC5603NJ` at `0x30` or `BMM150` at `0x13`. Scalar magnitude change `\|\|B\| - \|B_tare\|\|` in milligauss (`mG`). | Peak magnetic field change (`emfMg`, `capture::Emf = 256`). |
| Optional [Unit Thermal U016](https://docs.m5stack.com/en/unit/Unit_Thermal) | MLX90640 at `0x33`. The [driver](../firmware/src/hal/grove_thermal.cpp) reads factory calibration data, combines two fresh subpages, corrects bad pixels and clamps outliers. | Lowest and highest surface temperatures (`capture::Thermal = 32`). The log omits the 32 × 24 heat map. |
| Optional [Unit NCIR U028](https://docs.m5stack.com/en/unit/Unit_NCIR) | MLX90614 at `0x5A`. The [driver](../firmware/src/hal/grove_thermal.cpp) uses 100 kHz SMBus (pausing 400 kHz scans while active) and checks the packet checksum. A single surface reading cannot supply a heat map. | Lowest reading in the first second, then the reading farthest from the starting level (`capture::Ncir = 64`). |
| Optional [Unit ToF4M U172](https://docs.m5stack.com/en/unit/Unit_ToF4M) / [Unit ToF U010](https://docs.m5stack.com/en/unit/Unit_ToF) | `VL53L1X` or `VL53L0X` at `0x29`. The [driver](../firmware/src/hal/grove_tof.h) checks sensor model/status and clamps close `< 40 mm` / `< 30 mm` valid reflections instead of dropping to `0 mm`. | Shortest valid distance in millimeters (`capture::Distance = 128`). |
| Optional [Unit ENV-IV U174](https://docs.m5stack.com/en/unit/ENV%E2%85%A3%20Unit) | `SHT40` at `0x44`. Live room air temperature (°C) and relative humidity (%) on Port A. | Live Port A display only (not a Capture trigger). |

The optional U016 calculation assumes an emissivity of 0.95 and uses the sensor temperature for reflected radiation. Compare matte surfaces at the same angle. The optional [NCIR U028](https://docs.m5stack.com/en/unit/Unit_NCIR) averages a 90° view. Keep the target close enough to fill the view. The optional [U172 range](https://www.st.com/resource/en/datasheet/vl53l1x.pdf#page=10) depends on light, target and timing. The 4 m rating requires a white target in the dark and long-distance mode.

### Starting levels and limits (optional Port A add-ons)

When an optional Port A add-on is connected, the [logger](../firmware/src/hal/hal_capture.cpp) averages three consecutive seconds to set each starting level. During setup, a change above 1 °C or 10% of the distance restarts the average. Each starting distance must be at least 400 mm. The doorway baseline tolerates up to two missed seconds before resetting so brief close-pass dropouts do not erase an armed baseline.

| Optional Port A input | First change that can start a finding | Condition before another trigger |
| --- | --- | --- |
| Optional EMF magnetic change (`U134` / `BMM150`) | Magnetic field delta at or above 25 mG (`capture::Emf`) | Return below hysteresis threshold / wait interval |
| Optional U016 low or high temperature | Rise or fall of at least 3 °C from its own starting level | Return within 1.5 °C of that level |
| Optional U028 object temperature | Rise or fall of at least 3 °C from its starting level | Return within 1.5 °C of that level |
| Optional ToF distance (`U172` / `U010`) | Less than 72% of the starting distance | Return to at least 90% of that distance |

The optional U016 low and high temperatures have separate starting levels. Either change counts as one thermal camera input. At an 800 mm starting distance, the optional [distance limit](../firmware/src/hal/grove_tof.h) is below 576 mm. A reading of at least 720 mm permits another trigger.

These optional Port A limits are fixed. **Wait time** applies to all findings. A change during the wait can appear in the readings without a new finding. Let the reading return to its starting level before the next test. The optional [manual tripwire](../firmware/src/hal/hal_ghost.cpp) can sound an alarm and request a photo outside Capture. Capture keeps the speaker silent.

In [Review](../firmware/src/ui/ui_review.cpp), the **Port A** filter appears only when a finding includes an optional Port A trigger. **All readings** shows available optional U016, U028, ToF and EMF values above the other readings when present. **2+ sensors** counts distinct inputs that reached their limits in the same second. The peak score uses sound, vibration, motion and radio only. An optional Port A finding can have a low peak score.

## Power and clock checks

The [standard Tab5](https://docs.m5stack.com/en/core/Tab5?id=specifications) comes without a battery. M5Stack reports about six hours for the kit battery at 50% brightness with Wi-Fi on. Capture has a different load.

- **Power.** Have an adult connect a tested USB-C supply for an eight-hour session. Check the supply under the full sensor load. The firmware detects a USB data connection. The [pin map](https://docs.m5stack.com/en/core/Tab5) identifies expander 2 pin 6 as charge status. Neither check proves that USB power is present.
- **Clock.** Check the [real-time clock](https://docs.m5stack.com/en/arduino/m5tab5/rtc) against local time before Capture. If the [Epson VLF flag](https://download.epsondevice.com/td/pdf/app/RX8130CE_en.pdf#page=40) indicates possible data loss, set the clock over USB-C serial using `!GTCYYYY-MM-DD HH:MM:SS`. Verify the date. Record elapsed time with each reading. If the clock fails, show elapsed time only.

## Capture operation

1. **Privacy.** Get permission from everyone before using the microphones or camera. On **Home**, tap [Options](../firmware/src/ui/ui_trace.cpp). Check all three switches. Tap **Apply**. Motion frames can show people even with **Save photos** off.
2. **Card.** The [card worker](../firmware/src/hal/hal_capture.cpp) checks free space before each log. It writes the header and reads the header back before sampling. If the check fails, Capture reports a card error.
3. **Sensors.** Place the tablet on a steady surface. Check Wi-Fi and BLE separately. The logger skips findings for the first three seconds. The default wait between findings is eight seconds.
4. **Display.** After 30 seconds without a touch, the [screen](../firmware/src/ui/ui_manager.cpp) dims. Readings continue. Tap once to brighten the screen.
5. **Save.** The logger synchronizes the log every five seconds and after each finding. A failed log write stops Capture. A failed color write stops color recording. **Saved on card** shows the last confirmed log duration.
6. **Review.** Tap **Stop and save** or let the timer finish. Wait for Review before removing the card. A sensor change cannot identify its cause.

**Save motion frames**, **Save photos** and **Save sound clips** start **ON**. Tap **Apply** to store all three choices together in the tablet's nonvolatile memory. The choices stay in effect across hunts, restarts and card changes. Tap **Cancel** to discard changes. If the tablet cannot save your choices, the Options screen stays open. Tap **Apply** to try again.

With all three switches off, Capture can still save readings and motion grids. The log omits network names, device names and addresses. A low card space warning can stop new recordings during a hunt. The warning does not change the saved options.

The [Home screen](../firmware/src/ui/ui_trace.cpp) calls [`capture::start(seconds, photos, clips, motionFrames)`](../firmware/include/tab5_capture.h) with the selected options. Other callers must pass `true` for the fourth argument to request color frames. The one-minute memory test saves no files.

## GT3 card files

The first session on an empty card starts at `GT/00000001/LOG.CSV` (with starred finding timestamps stored alongside it in `GT/00000001/STARS.TXT`). Standalone manual clips and snapshots outside Capture live at the card root as `/sdcard/EVP_*.WAV` (EVP Lab) and `/sdcard/EVID_*.BMP` (Trap Cam, Music Box, and optional Port A Tripwire). The [logger](../firmware/src/hal/hal_capture.cpp) starts a new session folder every eight hours. Each ten-minute interval with new media has a folder such as `M00` or `M01`. The file name gives the finding second within that session.

For example, `M01/00610.GRD` holds the short grid for second 610. The matching color recording starts in `M01/00610.RGB`. Longer recordings keep the original folder and five digits for all parts.

The [source flags](../firmware/include/tab5_capture.h) identify fresh readings in `available` and finding triggers in `sources` (including optional Port A `Emf = 256`). Check `available` before you use a zero value. New 22-column GT3 logs include optional Port A `cool_C10`, `warm_C10`, `spot_C10`, `distance_mm` and `emf_mG` columns before `crc32` (all `0` when Port A is left unplugged; temperature fields use tenths of a degree Celsius, distance uses millimeters and `emf_mG` uses integer milligauss `0..50000`). Legacy 21-column GT3 logs without `emf_mG` remain 100% readable.

Review checks the 64 newest numbered folders. Review reads GT1, GT2 and GT3 logs (with or without the optional EMF column). Earlier logs (and hunts recorded with optional Port A empty) have no Port A triggers. An interrupted log retains complete rows with valid checksums, and whole-session **Delete hunt** can remove interrupted or empty crash folders directly on the tablet.

Keep the original log, grid and all color parts together. The tablet checks the separate GRD file before opening a color recording. If a later part is missing, playback can stop at the end of the previous part.

### Color motion files

The GT3 column `grid` records the GRD file only. The CSV has no separate RGB flag. Both current and earlier color recordings use the `.RGB` extension. The first four bytes identify the format. The [offline motion viewer](../tools/motion-viewer.html) reads `GTC2` `.RGB`+`.RG1..RG8` clips, `RGB1` `.RGB` clips, standalone `.GRD` motion-grid files, and `LOG.CSV` / session folders. See the [Windows and Linux instructions](ghosttrap-computer-review.md#color-motion-frames-on-windows-and-linux).

#### GTC2 recordings

Each [GTC2 part](../firmware/src/hal/motion_clip.h) holds up to 54,000 steps, or one hour. The first part uses `.RGB`. Further parts use `.RG1` through `.RG8` in order. Select all parts together in the viewer. Each part includes the grid readings for its own steps. The viewer can draw trails without the separate GRD file.

All numbers use little-endian byte order. The following offsets start at zero in each 512-byte header.

| Offset | Bytes | Header contents |
| ---: | ---: | --- |
| 0 | 4 | Format identifier `GTC2` |
| 4 | 4 | Session number |
| 8 | 4 | Finding second in this session |
| 12 | 4 | CRC32 of the separate grid data |
| 16 | 8 | Four 16-bit values for width, height, steps per second and trigger step. The first three values are 160, 90 and 15. |
| 24 | 4 | First step in this part, counted from the start of the recording |
| 28 | 480 | Reserved bytes, all zero |
| 508 | 4 | CRC32 of the first 508 bytes |

Each step uses 29,184 bytes. These offsets start at zero in each step.

| Offset | Bytes | Step contents |
| ---: | ---: | --- |
| 0 | 4 | Step number from the start of the recording |
| 4 | 4 | Bit 0 marks a valid picture. Bit 1 marks a valid grid. |
| 8 | 336 | Grid cells in row order from the top left |
| 344 | 2 | Motion percentage, then brightness percentage |
| 346 | 34 | Reserved bytes, all zero |
| 380 | 28,800 | RGB565 pixels in row order from the top left |
| 29,180 | 4 | CRC32 of the preceding bytes in this step |

Read the two flags separately. A step can contain only a picture, only a grid, both or neither. A missing picture takes the same space as a valid one. The viewer checks each step and skips an incomplete final step.

#### Earlier RGB1 recordings

Each RGB1 recording covers four seconds. For trails in the viewer, select **Add GRD file**. Choose the matching `.GRD` file. A full RGB1 file uses 1,728,036 bytes. Each missing picture reduces the size by 28,800 bytes.

The [RGB1 file](../firmware/src/hal/hal_capture.cpp) uses little-endian numbers. All offsets count bytes from zero.

| Offset | Size in bytes | Contents |
| ---: | ---: | --- |
| 0 | 4 | Format identifier `RGB1` |
| 4 | 4 | Session number |
| 8 | 4 | Elapsed second in this session |
| 12 | 4 | CRC32 of the matching grid data |
| 16 | 8 | Four 16-bit values for width, height, steps per second and total steps. The values are 160, 90, 15 and 60. |
| 24 | 8 | One bit per step. A set bit marks a saved color frame. |
| 32 | Variable | RGB565 pixels for saved frames in step order. Each frame uses 28,800 bytes. |
| End | 4 | CRC32 of all preceding bytes in the RGB file |

## Eight-hour microSD estimate

The [card worker](../firmware/src/hal/hal_capture.cpp) checks free space before it writes files. One MiB is 1,048,576 bytes.

| Free space | Effect |
| --- | --- |
| At least 11 MiB | Capture can save color frames with motion grids. |
| At least 9 MiB but less than 11 MiB | Capture can save grids, photos and sound clips without new color frames. |
| At least 8 MiB but less than 9 MiB | Capture can start a log. The media check stops new media for that log. |
| Less than 8 MiB | Capture cannot start a new log. |

Low memory or insufficient card space can stop color recording for the rest of the hunt. The [Home screen](../firmware/src/ui/ui_trace.cpp) can show **Motion frames unavailable**. The message **Low space. Saving readings only.** means Capture will save no new media for that log.

With the [minimum wait](../firmware/include/tab5_capture.h) of eight seconds, one eight-hour log can contain up to 3,600 findings. Only motion triggers request grids and color recordings. Any finding can include a photo or sound clip if you enabled the option and the sensor supplied data.

| File | Calculation | Bytes |
| --- | --- | ---: |
| GRD motion grid | 60 [steps](../firmware/include/tab5_capture.h) of 338 bytes, 8 validity bytes and 4 checksum bytes | 20,292 |
| GTC2 part header | One per RGB or numbered part | 512 |
| GTC2 data per second | 15 steps of 29,184 bytes | 437,760 |
| BMP photo | 640 × 360 pixels at 3 bytes each and a 54-byte header | 691,254 |
| Full WAV clip | 5 seconds of 16 kHz mono audio at 2 bytes per sample and a 44-byte header | 160,044 |

The [card worker](../firmware/src/hal/hal_capture.cpp) checks free space each second during color recording. A minute of color recording uses about 26.3 MB. A full one-hour part uses 1,575,936,512 bytes. A WAV clip ends with the finding second. An early finding or a gap in audio can shorten the clip.

The estimates allow 160 bytes per summary for 28,800 seconds. Each color recording includes a separate grid. Each sound clip lasts five seconds. The durations include the pictures before and after motion.

| Saved data for eight hours | Bytes | MB |
| --- | ---: | ---: |
| Summaries only | 4,608,000 | 4.61 |
| Summaries and 100 grids without color | 6,637,200 | 6.64 |
| Summaries and 100 ten-second color recordings | 444,448,400 | 444.45 |
| Summaries, 100 ten-second color recordings and 100 sound clips | 460,452,800 | 460.45 |
| Summaries, 100 ten-second color recordings, 100 photos and 100 sound clips | 529,578,200 | 529.58 |
| Summaries and 100 one-minute color recordings | 2,633,248,400 | 2,633.25 |
| Summaries and eight hours of color in one recording with eight parts | 12,612,120,388 | 12,612.12 |

One MB equals 1,000,000 bytes. The last row estimates the space for continuous movement. Allow extra space for the free space checks, log headers, folders and file allocation. More findings add more headers and grids.

## Bench tests before overnight use

The [host tests](../tests/firmware/run.py) use simulated hardware. The optional Port A add-on units still need hardware bench tests when available. A supervised overnight run also remains open.

| Test | Pass condition |
| --- | --- |
| Move an object near the top of the image in each of the four orientations | The preview, new photo, color replay and motion grid show the change near the top. |
| Table tap, clap and visible movement at known times | Each change appears with the correct time and source. The tablet stays silent. |
| All three switches off, then each option on separately | Grids still work with all switches off. Only the selected camera images and sound clips appear. No radio identifiers appear. |
| Two hunts with color off, then a restart | The second hunt keeps color off. After the restart, **Save motion frames** stays off. |
| Move a book for ten seconds. Stop the book. | One recording covers the movement and about two more seconds. |
| Select a long recording with its numbered parts in the viewer | The pictures and trails continue across the hour boundary. |
| A valid grid with no color file | Review shows trails on the matching photo if available. Otherwise Review shows the grid. |
| Optional Port A disconnection or failed radio scan | Missing readings produce status changes. No simulated findings appear. |
| Optional U016 hand test, U028 book test and U172 doorway test from the [field guide](ghosttrap-field-guide.md) | When connected, each optional unit gives fresh readings. Review shows changes with the correct unit. The optional U028 supplies one value without a heat map. |
| Full card, short write or restart during Capture | Review recovers complete records and marks the interruption. Earlier sessions remain intact. |
| Supervised eight-hour run across midnight with all selected sensors | The supply stays stable. The log accounts for every interval. Review opens after restart with the correct dates and times. |
