# GhostTrap overnight Capture on the Tab5

The [four mockups](../mockups/index.html) simulate Capture. The [firmware](../firmware/src/main.cpp) saves individual photos and audio clips. It cannot yet save and reopen an overnight session. This review covers source code and specifications only.

## Existing hardware and firmware

The [M5Stack Tab5 specifications](https://docs.m5stack.com/en/core/Tab5) list the onboard devices. Port A accepts optional sensors.

| Source | Available readings | Limits in this build |
| --- | --- | --- |
| [BMI270](../firmware/src/hal/hal_imu.cpp) | Tablet acceleration, rotation, chip temperature | Heat from the tablet affects chip temperature. Room temperature needs a separate sensor. |
| [ES7210 microphones](../firmware/src/hal/hal_audio.cpp) | Relative sound level, spectrum, channel balance | The recorder mixes two channels into one mono WAV of up to eight seconds. Playback stops microphone input even at zero volume. |
| [SC2356 camera](../firmware/src/hal/hal_camera.cpp) | Image changes, 640 × 360 photos | Outside Trap Cam, the camera normally sleeps between photos. A single frame cannot show motion. Poor light and exposure changes can distort the result. |
| [ESP32-C6 radio](../firmware/src/hal/hal_wireless.cpp) | Wi-Fi and Bluetooth Low Energy (BLE) counts and signal strength | The worker requests scans about every 25 seconds. Each list holds up to 16 results. Wi-Fi can work while BLE shows simulated devices. |
| [INA226 and RX8130CE](../firmware/src/hal/hal_power_storage.cpp) | Voltage, current, date and time | Failed reads can produce fixed power values or a preset date. The firmware can set the clock to the build time. |
| [Port A](../firmware/src/hal/hal_ghost.cpp) | Magnetic field, air temperature, humidity, surface temperature or distance | The firmware draws a grid from a single MLX90614 temperature. It estimates temperatures from raw [MLX90640 pixels](https://docs.m5stack.com/en/unit/Unit_Thermal) without full calibration. |

**Port A compatibility.** The firmware checks for a BMM150 at `0x13`. The [Mini IMU-Pro](https://docs.m5stack.com/en/unit/Unit_Mini_IMU-Pro) uses `0x10` on a [second bus](https://docs.m5stack.com/en/product_i2c_addr). Test the exact unit before enabling its channel.

**Shared resources.** The [input task](../firmware/src/hal/hal_core.cpp), audio, camera, radio and Port A share core 0. The camera and display share PSRAM. The camera has one pending save slot. Its success flag can indicate a photo in RAM alone. Neither media writer checks for short writes.

## Power and clock checks

The [standard Tab5](https://docs.m5stack.com/en/core/Tab5?id=specifications) comes without a battery. M5Stack reports about six hours for the kit battery at 50% brightness with Wi-Fi on. Capture has a different load.

- **Power.** Have an adult connect a tested USB-C supply for an eight-hour session. Check the supply under the full sensor load. The firmware can report USB power when battery voltage exceeds 4.5 V. The [pin map](https://docs.m5stack.com/en/core/Tab5) identifies expander 2 pin 6 as charge status. Neither check proves that USB power is present.
- **Clock.** Check the [real-time clock](https://docs.m5stack.com/en/arduino/m5tab5/rtc) against local time before Capture. If the [Epson VLF flag](https://download.epsondevice.com/td/pdf/app/RX8130CE_en.pdf#page=40) indicates possible data loss, reset the clock. Verify the date. Record elapsed time with each reading. If the clock fails, show elapsed time only.

## Proposed device operation

1. **Privacy.** Get permission from everyone in the area before using the microphones or camera. Process sound and images in memory. By default, save only sensor levels on the card. Let an adult enable photos and audio clips separately for each session. Exclude network names, device names and addresses.
2. **Card.** Mount the microSD card without formatting. Check free space. Write a test record. Read the record back. If the check fails, block Capture with a card error.
3. **Sensors.** Place the tablet on a stable surface. Establish a baseline for each working sensor. Check Wi-Fi and BLE separately. Exclude simulated readings, test spikes and old samples. Mark missing channels as unavailable.
4. **Scan.** Dim the display. Keep the processor awake. Sample the camera independently of the selected screen. After exposure stabilizes, compare fresh frames. Suppress playback requests, including the shutter sound.
5. **Save.** Use a separate card task with a fixed queue outside the I²C lock. Check each byte count. Flush records regularly. If space runs low, stop saving media first. If a write fails, stop Capture. Show the last confirmed save time.
6. **Review.** Stop sampling before moving the tablet. After pending writes finish, close the files. Read the session from the card in elapsed time order. For each possible finding, show the time, sensor and change. A sensor change cannot identify its cause.

## Eight-hour microSD estimate

The example allows 256 bytes per second for summaries. Each optional photo uses 691,254 bytes in 24-bit BMP format. Each five-second mono WAV uses 160,044 bytes at 16 kHz and 16 bits per sample.

| Saved data | Bytes | MB |
| --- | ---: | ---: |
| 28,800 summaries only | 7,372,800 | 7.37 |
| Summaries and 100 clips | 23,377,200 | 23.38 |
| Summaries and 100 photos | 76,498,200 | 76.50 |
| Summaries, 100 clips and 100 photos | 92,502,600 | 92.50 |

One MB equals 1,000,000 bytes. Reserve extra space for the session index, file allocation and pending writes. The event count is an example.

## Bench tests before overnight use

| Test | Pass condition |
| --- | --- |
| Table tap, clap and visible movement at known times | Each change appears with the correct time and source. The tablet stays silent. |
| Media off, then each option on | Only the selected media files appear on the card. No radio identifiers appear. |
| Port A disconnection or failed radio scan | Missing readings produce status changes. No simulated findings appear. |
| Full card, short write or restart during Capture | Review recovers complete records and marks the interruption. Earlier sessions remain intact. |
| Supervised eight-hour run across midnight with all selected sensors | The supply stays stable. The log accounts for every interval. Review opens after restart with the correct dates and times. |
