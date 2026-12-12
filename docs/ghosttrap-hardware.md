# GhostTrap overnight Capture on the Tab5

The [Tab5 firmware](../firmware/src/main.cpp) uses the Trace View design. The [background logger](../firmware/src/hal/hal_capture.cpp) saves one GT3 summary per second. [Review](../firmware/src/ui/ui_review.cpp) opens the saved summaries and motion grids. The [browser designs](../mockups/index.html) use separate test data. See the [field guide](ghosttrap-field-guide.md) for a one-minute test with a partner.

The [M5Stack reference code](https://github.com/m5stack/M5Tab5-UserDemo/blob/main/platforms/tab5/components/m5stack_tab5/m5stack_tab5.c#L516-L584) uses SDMMC slot 0 and LDO channel 4. The card worker first tries four data lines. If the first attempt fails, the worker tries one data line at 10 MHz. The firmware never formats the card.

## Camera and motion replay

The [camera](../firmware/src/hal/hal_camera.cpp) supplies 1280 × 720 raw frames. The [exposure control](../firmware/src/hal/camera_rate.h) selects 15 frames per second in dim light or up to 30 in bright light. The preview and photos use 640 × 360 pixels. In a dim room, one Tab5 showed about 13 frames per second in **Motion glow** and 15 in **Live view**. These preview measurements apply to that test.

The [motion detector](../firmware/src/hal/hal_capture.cpp) samples 16 positions in each cell of a 24 × 14 grid. With photos off, the detector reads the green pixels directly from the camera buffer. With photos on, the detector uses the same positions in the full image. The detector waits two seconds after startup, a frame gap over one second, or a change in orientation. It skips frames below 8% brightness and frames with a large change in light across most of the view.

The preview, photos, and motion grid use the same [camera orientation](../firmware/src/hal/camera_view.h). The sensor on this Tab5 is 180 degrees from the display reference. The firmware corrects the direction as it reads the pixels. The correction keeps the mirror effect of the front camera.

For a motion finding, [Capture](../firmware/src/hal/hal_capture.cpp) saves four seconds of change grids at 15 steps per second. Each step keeps the largest change in that interval. Step 30 of 60 marks the largest change in the trigger second, with steps numbered from zero. A missing step shows **No reading**. The grid records image changes. A shadow can leave a path like a moving hand.

## Existing hardware and firmware

The [M5Stack Tab5 specifications](https://docs.m5stack.com/en/core/Tab5) list the onboard devices. Port A accepts optional sensors.

| Source | Available readings | Limits in this build |
| --- | --- | --- |
| [BMI270](../firmware/src/hal/hal_imu.cpp) | Tablet acceleration, rotation, chip temperature | Heat from the tablet affects chip temperature. Room temperature needs a separate sensor. |
| [ES7210 microphones](../firmware/src/hal/hal_audio.cpp) | Relative sound level, spectrum, channel balance | [EVP Lab](../firmware/src/ui/ui_audio.cpp) requests five seconds. Capture saves up to five seconds of mono audio per finding. Playback stops microphone input. |
| [SC2356 camera](../firmware/src/hal/hal_camera.cpp) | Image changes, 640 × 360 photos | The camera runs during Capture and in Trap Cam. A single frame cannot show motion. Poor light and exposure changes can distort the result. |
| [ESP32-C6 radio](../firmware/src/hal/hal_wireless.cpp) | Wi-Fi and Bluetooth Low Energy (BLE) counts and signal strength | The worker requests scans about every 25 seconds. Each list holds up to 16 results. Capture excludes simulated devices. A missing reading leaves a gap. |
| [INA226 and RX8130CE](../firmware/src/hal/hal_power_storage.cpp) | Voltage, current, date and time | A failed clock check selects elapsed time. Capture excludes power and chip temperature. |
| [Port A](../firmware/src/hal/hal_ghost.cpp) | Magnetic field, air temperature, humidity, surface temperature or distance | Capture accepts live thermal camera, single-point thermometer and distance readings. Magnetic field, air temperature and humidity stay on the manual screens. |

**Radio test.** The test tablet reported ESP-Hosted version 1.4.1 on the ESP32-C6. Wi-Fi supplied live readings. The BLE channel was unavailable during Capture.

**Port A compatibility.** The firmware checks for a BMM150 at `0x13`. The [Mini IMU-Pro](https://docs.m5stack.com/en/unit/Unit_Mini_IMU-Pro) uses `0x10` on a [second bus](https://docs.m5stack.com/en/product_i2c_addr). Test the exact unit before enabling its channel.

**Shared resources.** The [input task](../firmware/src/hal/hal_core.cpp), audio, camera, radio and Port A share core 0. The camera and display share PSRAM. The logger checks write lengths and synchronizes each batch. During Capture, the camera supplies motion grids to the card task. The manual tools stay closed.

## Port A findings

Connect one unit at a time. Turn off **Bench sim**. Check the [Port A panel](../firmware/src/ui/ui_hardware.cpp) for a live reading. Return to Home. Tap **Arm all sensors**.

The [sensor task](../firmware/src/hal/hal_ghost.cpp) sends fresh readings to Capture automatically. The manual tripwire can stay off.

| Unit | Live reading | GT3 summary for each second |
| --- | --- | --- |
| [Unit Thermal U016](https://docs.m5stack.com/en/unit/Unit_Thermal) | MLX90640 at `0x33`. The [driver](../firmware/src/hal/grove_thermal.cpp) reads factory calibration data, combines two fresh subpages and corrects bad pixels. | Lowest and highest surface temperatures. The log omits the 32 × 24 heat map. |
| [Unit NCIR U028](https://docs.m5stack.com/en/unit/Unit_NCIR) | MLX90614 at `0x5A`. The [driver](../firmware/src/hal/grove_thermal.cpp) uses 100 kHz and checks the packet checksum. A single surface reading cannot supply a heat map. | Lowest reading in the first second. Then the reading farthest from the starting level. |
| [Unit ToF4M U172](https://docs.m5stack.com/en/unit/Unit_ToF4M) | VL53L1X at `0x29`. The [driver](../firmware/src/hal/grove_tof.h) checks the sensor model and measurement status. | Shortest valid distance in millimeters. |

The U016 calculation assumes an emissivity of 0.95 and uses the sensor temperature for reflected radiation. Compare matte surfaces at the same angle. The [NCIR](https://docs.m5stack.com/en/unit/Unit_NCIR) averages a 90° view. Keep the target close enough to fill the view. The [U172 range](https://www.st.com/resource/en/datasheet/vl53l1x.pdf#page=10) depends on light, target and timing. The 4 m rating requires a white target in the dark and long-distance mode.

### Starting levels and limits

The [logger](../firmware/src/hal/hal_capture.cpp) averages three consecutive seconds to set each starting level. During setup, a change above 1 °C or 10% of the distance restarts the average. Each starting distance must be at least 400 mm. A second without a valid reading clears the starting level for that input. The next readings must establish a new level.

| Input | First change that can start a finding | Condition before another trigger |
| --- | --- | --- |
| U016 low or high temperature | Rise or fall of at least 3 °C from its own starting level | Return within 1.5 °C of that level |
| U028 object temperature | Rise or fall of at least 3 °C from its starting level | Return within 1.5 °C of that level |
| ToF distance | Less than 72% of the starting distance | Return to at least 90% of that distance |

The U016 low and high temperatures have separate starting levels. Either change counts as one thermal camera input. At an 800 mm starting distance, the [distance limit](../firmware/src/hal/grove_tof.h) is below 576 mm. A reading of at least 720 mm permits another trigger.

These Port A limits are fixed. **Wait time** applies to all findings. A change during the wait can appear in the readings without a new finding. Let the reading return to its starting level before the next test. The [manual tripwire](../firmware/src/hal/hal_ghost.cpp) can sound an alarm and request a photo outside Capture. Capture keeps the speaker silent.

In [Review](../firmware/src/ui/ui_review.cpp), the **Port A** filter appears only when a finding includes a Port A trigger. **All readings** shows available U016, U028 and ToF values above the other readings. **2+ sensors** counts distinct inputs that reached their limits in the same second. The peak score uses sound, vibration, motion and radio only. A Port A finding can have a low peak score.

## Power and clock checks

The [standard Tab5](https://docs.m5stack.com/en/core/Tab5?id=specifications) comes without a battery. M5Stack reports about six hours for the kit battery at 50% brightness with Wi-Fi on. Capture has a different load.

- **Power.** Have an adult connect a tested USB-C supply for an eight-hour session. Check the supply under the full sensor load. The firmware detects a USB data connection. The [pin map](https://docs.m5stack.com/en/core/Tab5) identifies expander 2 pin 6 as charge status. Neither check proves that USB power is present.
- **Clock.** Check the [real-time clock](https://docs.m5stack.com/en/arduino/m5tab5/rtc) against local time before Capture. If the [Epson VLF flag](https://download.epsondevice.com/td/pdf/app/RX8130CE_en.pdf#page=40) indicates possible data loss, reset the clock. Verify the date. Record elapsed time with each reading. If the clock fails, show elapsed time only.

## Capture operation

1. **Privacy.** Get permission from everyone in the area before using the microphones or camera. By default, Capture saves sensor levels and motion grids. An adult can enable photos and audio clips separately for one capture in [Options](../firmware/src/ui/ui_trace.cpp). The log omits network names, device names and addresses.
2. **Card.** The [card worker](../firmware/src/hal/hal_capture.cpp) checks free space before each log. It writes the header and reads the header back before sampling. If the check fails, Capture reports a card error.
3. **Sensors.** Place the tablet on a steady surface. Check Wi-Fi and BLE separately. The logger skips findings for the first three seconds. The default wait between findings is eight seconds.
4. **Display.** After 30 seconds without a touch, the [screen](../firmware/src/ui/ui_manager.cpp) dims. Readings continue. Tap once to brighten the screen.
5. **Save.** The logger synchronizes the card every five seconds and after each finding. A write failure stops Capture. **Saved on card** shows the last confirmed duration.
6. **Review.** Tap **Stop and save** or let the timer finish. Wait for Review before removing the card. A sensor change cannot identify its cause.

## GT3 card files

The first session on an empty card starts at `GT/00000001/LOG.CSV`. The [logger](../firmware/src/hal/hal_capture.cpp) starts a new session folder every eight hours. Each ten-minute interval with media has a folder such as `M00` or `M01`. The file name gives elapsed seconds within that session. For example, `M01/00610.GRD` holds the replay for second 610.

The [source flags](../firmware/include/tab5_capture.h) identify fresh readings in `available` and finding triggers in `sources`. Check `available` before you use a zero value. GT3 adds `cool_C10`, `warm_C10`, `spot_C10` and `distance_mm`. The three temperature fields use tenths of a degree Celsius. The fourth field uses millimeters.

Review checks the 64 newest numbered folders. It reads GT1, GT2 and GT3 logs. Earlier logs have no Port A fields. An interrupted log can retain complete rows with valid checksums. A failed grid checksum makes that replay unavailable.

## Eight-hour microSD estimate

The [card worker](../firmware/src/hal/hal_capture.cpp) requires at least 8 MiB free to start each log. Before saving media, it checks for at least 9 MiB free. Below 9 MiB, Capture stops saving new grids, photos and clips for that log. It continues saving readings. One MiB is 1,048,576 bytes.

The tablet has no fixed limit of 100 media sets. The [host test](../tests/firmware/media_test.cpp) saves 101 replays. With the [minimum wait](../firmware/include/tab5_capture.h) of eight seconds, one eight-hour log can contain up to 3,600 findings. Only motion triggers request grids. Any finding can include an optional photo or clip if the camera or microphone supplies data.

| File | Calculation | Bytes |
| --- | --- | ---: |
| GT3 motion replay | 60 [frames](../firmware/include/tab5_capture.h) of 338 bytes, 8 validity bytes and 4 checksum bytes | 20,292 |
| BMP photo | 640 × 360 pixels at 3 bytes each and a 54-byte header | 691,254 |
| Full WAV clip | 5 seconds of 16 kHz mono audio at 2 bytes per sample and a 44-byte header | 160,044 |

Each grid has 336 cells, a motion value and a brightness value. The clip ends with the finding second. An early finding or a gap in audio can shorten the clip.

The estimates allow 160 bytes per summary for 28,800 seconds. Each set in the table includes a replay. The 100-set rows illustrate one possible hunt.

| Saved data | Bytes | MB |
| --- | ---: | ---: |
| Summaries only | 4,608,000 | 4.61 |
| Summaries and 100 replays | 6,637,200 | 6.64 |
| Summaries, 100 replays and 100 full clips | 22,641,600 | 22.64 |
| Summaries, 100 replays and 100 photos | 75,762,600 | 75.76 |
| Summaries and 100 sets with photos and full clips | 91,767,000 | 91.77 |
| Summaries and 3,600 sets with photos and full clips | 3,142,332,000 | 3,142.33 |

One MB equals 1,000,000 bytes. Allow extra space for the free space checks, log headers, folders and file allocation. File allocation can use more space than the file sizes shown here.

## Bench tests before overnight use

The [host tests](../tests/firmware/run.py) use simulated hardware. The three Port A units still need tests on the Tab5. A supervised overnight run also remains open.

| Test | Pass condition |
| --- | --- |
| Move an object near the top of the image in each of the four orientations | The preview, new photo, and motion grid show the object near the top. |
| Table tap, clap and visible movement at known times | Each change appears with the correct time and source. The tablet stays silent. |
| Media off, then each option on | Only the selected media files appear on the card. No radio identifiers appear. |
| Port A disconnection or failed radio scan | Missing readings produce status changes. No simulated findings appear. |
| U016 hand test, U028 book test and U172 doorway test from the [field guide](ghosttrap-field-guide.md) | Each unit gives fresh readings. Review shows changes with the correct unit. The U028 supplies one value without a heat map. |
| Full card, short write or restart during Capture | Review recovers complete records and marks the interruption. Earlier sessions remain intact. |
| Supervised eight-hour run across midnight with all selected sensors | The supply stays stable. The log accounts for every interval. Review opens after restart with the correct dates and times. |
