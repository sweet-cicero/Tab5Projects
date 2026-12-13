# Ghost Trap field guide for the Tab5

Can you tell a hand wave from a tap on the table? Try a one-minute hunt with a partner. Then trade jobs.

The [Tab5 sensors](https://docs.m5stack.com/en/core/Tab5) can find changes in a room. A [finding](../firmware/include/tab5_capture.h) marks a change that reached an alert limit. The tablet cannot tell you what caused the change or whether a ghost was there.

## Your first hunt

On [Home](../firmware/src/ui/ui_manager.cpp), tap **How to use** for the guide. Start with **First hunt**. Tap **Ghost lore** to compare a ghost story with a sensor reading. Tap **Topics** for a tool. Tap **Help** for the current screen. Use these [Capture controls](../firmware/src/ui/ui_trace.cpp) for your first test.

1. Choose a quiet room with an adult. Ask everyone before you use the camera or microphones.
2. Put the tablet on a steady table. Keep the microphones clear. Aim the camera at a plain wall in steady light.
3. Open **Trap Cam**. Check that you can see your hand against the wall. Go back to **Home**.
4. Check the power and the microSD card. If Home shows **Check card**, open [Review](../firmware/src/ui/ui_review.cpp). Tap **Refresh**. Return to Home.
5. If you have no card, tap **1 min test**. Go to step 9. Review shows the results once. The test saves no files.
6. With the card ready, tap **Options**. Check **Save motion frames**. The tablet starts with this switch on.
7. With permission, set the switch to **ON** for a color replay. For a grid alone, turn all three switches off. Tap **Apply**.
8. Tap **Set timer**. Set one minute. Tap **Use timer**. Tap **Arm all sensors**.
9. Watch the lines for ten quiet seconds. Ask your partner to wave a hand across the view once.
10. At 30 seconds, ask your partner to tap the table gently outside the view. Write down both times.
11. Let the timer finish. To finish early, tap **Stop and save** or **End test**.
12. Wait for **Review** before you move the tablet or remove the card.

[Capture](../firmware/src/hal/hal_capture.cpp) skips findings for the first three seconds. The [default wait](../firmware/include/tab5_capture.h) between findings is eight seconds. During the wait, Capture still keeps readings. A tap or wave can be too small for a finding. If you set a longer wait, leave more time between tests.

## Four lines on Home

Read the [last eight seconds](../firmware/src/ui/ui_plots.cpp) from left to right. The newest reading is on the right. Each line has its own scale. Compare each line with its own quiet start.

| Line | What the tablet measures | A test to try |
| --- | --- | --- |
| **Sound** | The [microphones](../firmware/src/hal/hal_capture.cpp) measure a relative sound level. An alert uses the rise above background noise. | Keep fans away from the microphones. Say one word from the same spot each time. |
| **Vibration** | The [BMI270](https://www.bosch-sensortec.com/en/products/motion-sensors/imus/bmi270) measures acceleration. A higher reading in mg means the tablet shook more. | Keep your hands off the tablet. Tap the table once. Compare the result with a tap on a different table. |
| **Motion** | The [camera](../firmware/src/hal/hal_capture.cpp) checks 24 by 14 small areas. The number shows the percent of areas that changed. | Keep the light steady. Move a book across the view. Try a shadow next. Both can change the picture. |
| **Radio** | [Home](../firmware/src/ui/ui_plots.cpp) shows the larger change in Wi-Fi or Bluetooth Low Energy (BLE) signal strength. | Keep the tablet and antenna in the same position. Compare several scans. Write down any nearby devices that moved. |

**On arm** means the camera starts when you arm the sensors. [Capture](../firmware/src/hal/hal_capture.cpp) waits two seconds after the camera starts or turns. Very low light or a large change in light can leave a gap. If Motion stays blank, add steady light. Try the hand wave again.

A dash means the tablet has no reading. For Motion, zero means the camera found little or no change. The [radio](../firmware/src/hal/hal_wireless.cpp) requests scans about every 25 seconds. Home can hold the last result between scans. Review shows radio readings only for seconds with valid results. Wi-Fi can work when BLE has no reading.

## Capture settings

Use the [Home controls](../firmware/src/ui/ui_trace.cpp) before each hunt.

- **Set timer** accepts one minute to 24 hours. Choose a preset or use **+** and **−**. Tap **Use timer**. For an open session, tap **Until I stop**.
- **Options → Save motion frames** starts on. A motion finding can save four seconds of color pictures. Tap **Apply** to keep your choice for later hunts. After a restart, the switch is on again.
- **Save photos** and **Save sound clips** start off for each hunt. Turn on the switches you want. Tap **Apply**. Even with **Save photos** off, **Save motion frames** can save pictures of people.
- **Alert limits** controls the size of the change that starts a finding. The [defaults](../firmware/include/tab5_capture.h) are a 15 dB sound rise, 45 mg vibration, 10% motion and a 6 dB radio change. For smaller changes, tap **−** on one row. For fewer alerts, tap **+**. To restore the starting limits, tap **Defaults**. Tap **Apply** to save the limits.
- **Wait time** sets the shortest gap between findings. If you increase the gap, allow more time between tests.

Tap the [padlock](../firmware/src/ui/ui_manager.cpp) to keep the screen from turning. Tap the moon for a red screen. During Capture, the [speaker](../firmware/src/hal/hal_audio.cpp) stays quiet. After 30 seconds without a touch, the screen dims. Tap once to brighten the screen.

## Find the clue in Review

After Capture, [Review](../firmware/src/ui/ui_review.cpp) opens automatically. From Home, tap **Last capture** for the latest session. To choose another session, tap **Review**. If the clock failed, use the session number and elapsed time.

1. If there are no findings, tap **All readings**. Quiet readings give you a useful comparison.
2. Tap a finding in the list. Tap **Timeline** for the graph. Each diamond marks a finding. Orange bars show gaps.
3. Tap a sensor to see its findings. Tap **2+ sensors** to find inputs that reached their limits in the same second. Wi-Fi and BLE count separately. One tap can raise both Sound and Vibration. Tap **All** to clear the filter.
4. Tap **All readings**. Use **−1 s** and **+1 s** to check nearby seconds. Tap **Findings** to return.
5. For a motion finding with a replay, tap **Motion replay**. Compare **Before**, **At trigger** and **After**. Tap **Findings** to return.
6. Tap **Star** to mark a clue. Tap **Starred** to find the clue later. Write down the time before you switch sessions. A new session clears the stars.

### Follow your hand in Motion replay

The [four-second replay](../firmware/src/hal/hal_capture.cpp) puts the largest picture change of the trigger second near the center. Try these [replay controls](../firmware/src/ui/ui_review.cpp) with the hand wave from your first hunt.

1. Start with **Trails**. Orange marks current changes. Blue marks earlier changes. The marks fade as the replay moves on. The red night display uses different colors.
2. Tap **Pause**. Drag the bar below the picture to follow the wave one step at a time.
3. Tap **Camera** to see the color pictures without the marks. Which way did the hand move?
4. Tap **Grid**. Bright squares show where the picture changed. Can you still tell which way the hand moved?
5. Tap **Replay** to watch again. Tap **Findings** to return.

**CAMERA FRAMES** means the replay has color pictures. **STILL PHOTO** means the trails move over one photo. Tap **Photo** to see that picture alone. **GRID ONLY** means the tablet has no picture for the replay. A missing color frame can also leave a grid for one step. **No reading** means that step has no grid.

Try moving a shadow across the same wall. Compare **Trails** with **Camera**. A shadow and a hand can leave similar marks. The tablet draws the marks to show changes. The marks alone cannot tell you what moved.

For the color pictures on a computer, ask an adult to open the [offline motion viewer](../tools/motion-viewer.html). Follow the [Windows or Linux steps](ghosttrap-computer-review.md#color-motion-frames-on-windows-and-linux).

### Hear a saved clip

1. Tap the row with the sound. Check the time and the labels below the sensor names.
2. If you see **Sound clip**, tap **Play sound**. Tap **Stop sound** to stop early.
3. If the row has a photo, tap **View photo**. Compare the picture with the sound.
4. For a copy, follow the [Windows or Linux instructions](ghosttrap-computer-review.md).

**Sound level only** means there is no clip for that finding. A reading of 69 dB tells you the sound level. You need the clip to hear the tap. For the next hunt, ask everyone first. Tap **Options** on Home. Turn on **Save sound clips**. Tap **Apply**.

If card space gets low, [Capture](../firmware/src/hal/hal_capture.cpp) can save a grid without color pictures. With less space, the tablet can save readings alone. The [card guide](ghosttrap-hardware.md#eight-hour-microsd-estimate) gives sizes for longer hunts.

## Six tools for a closer look

Use these tools outside Capture. Tap **Home** to return to the four lines.

### [PKE Meter](../firmware/src/ui/ui_home.cpp)

Keep the tablet still. Tap **Zero** to set starting levels and clear **Peak**. **Hold** keeps the display still. **Resume** shows new readings. Tap a sensor row to open its tool.

The [score](../firmware/src/hal/hal_ghost.cpp) combines changes on a scale from 0 to 100. **Geiger** makes clicks that speed up as the level rises. The clicks come from the tablet. **Test spike** makes a practice signal. A high score cannot identify the cause.

### [EVP Lab](../firmware/src/ui/ui_audio.cpp)

Hum a low note and then a high note. High notes appear near the top. Louder sounds make brighter marks. The marker moves toward the louder microphone.

With permission, tap **Record 5 s**. Start with **Play 1x**. Write down what you hear before you compare notes. **Play 0.5x** slows the same clip. **Reverse** plays the clip backward. A word you hear only in reverse may come from the way the clip plays.

Tap **Stop** to finish early. **Headphone boost** increases the volume. [Playback pauses the microphones](../firmware/src/hal/hal_audio.cpp). **Clip in memory only** means the card has no saved copy.

### [Music Box](../firmware/src/ui/ui_imu.cpp)

Ask everyone first. A trigger can request a photo. Choose **Light** for small taps, **Medium** for larger taps or **Heavy** for the largest taps. Tap **Arm music box**. Wait three seconds. Tap the table gently.

Compare **Now**, **Peak** and **Triggers**. **Test chime** plays the sound on purpose. Tap **Disarm** to stop. Tap **Reset peak** to clear the peak and the count.

### [Trap Cam](../firmware/src/ui/ui_camera.cpp)

Use **Live view** to aim. **Motion glow** marks changes. **Motion only** hides the background. **Red night** still needs light. For a live **Thermal** view, connect the U016. **Bench sim** gives you a practice heat map.

Tap **Take photo** for one picture. For automatic photos, tap **Arm trap**. Keep Trap Cam open. Its own limit is 20% motion. Check the last four photos. Tap **Disarm** to stop.

### [RF & Drain](../firmware/src/ui/ui_wireless.cpp)

RF means radio frequency. Some ghost hunters wonder if a visitor could disturb a radio signal or borrow battery power to make a knock. With **RF & Drain**, you can test how much the signals and power change in a quiet room first.

Use **Internal 3D** for the built-in antenna. **External MMCX** needs a separate antenna. Tap **Rescan 2.4 GHz**. Wait for a Wi-Fi reading. Tap **Lock baseline** to set a starting level. To start again, tap **Reset baseline**.

The numbers beside Wi-Fi and BLE count networks and devices the scan found. The graph compares the strongest Wi-Fi signal with the starting level. The strongest network can change between [scans](https://docs.espressif.com/projects/esp-idf/en/release-v6.0/esp32c6/api-reference/network/esp_wifi.html). [Walls and distance](https://www.bluetooth.com/learn-about-bluetooth/key-attributes/range/) can affect radio signals. A change cannot locate a person.

**Power drain** and **Chip temperature** describe the tablet. The chip cannot tell you the room temperature. [Capture](../firmware/src/hal/hal_capture.cpp) sets its own starting levels for Wi-Fi and BLE. A 6 dB change can mean that a signal got stronger or weaker.

Try a scan with everyone still. Watch how much power the scan uses. Move a phone and scan again. Listen for a knock during your next hunt. In Review, compare the time of the knock with any radio change. Capture saves radio readings. The power and chip graphs are live only.

### [Port A](../firmware/src/ui/ui_hardware.cpp)

Ask an adult to connect one optional sensor to Port A. Turn off **Bench sim**. Check for **Connected** on the correct panel. If the panel shows **No sensor**, ask the adult to check the model and cable. **Bench sim** and **Test spike** give practice readings. [Capture](../firmware/src/hal/hal_ghost.cpp) skips practice readings.

For a longer hunt, return to Home. Tap **Arm all sensors**. Keep the view still for at least three seconds. The [tablet](../firmware/src/hal/hal_capture.cpp) uses steady readings to learn the starting level. Each second, Capture keeps new readings from the U016, U028 or U172 automatically. You can leave the manual tripwire off.

In [Review](../firmware/src/ui/ui_review.cpp), look for **Port A**. This filter appears only if a Port A sensor started a finding or helped start one. To check a quiet second, tap **All readings**. Look above the other readings for **U016**, **U028** or **ToF**. If the name is missing, the tablet has no reading from that sensor for that second.

#### Thermal camera

The [M5Stack Unit Thermal U016](https://docs.m5stack.com/en/unit/Unit_Thermal) checks 32 columns and 24 rows of spots. Open **Thermal sensor**. Aim the sensor at a plain wall. Hold your hand in front of the wall. Move your hand slowly to one side. Does a patch of color move too?

Try the test again with your hand out of view. Tap **Overlay** to add the colors to **Trap Cam**. Aim both cameras at the same area. Treat the temperatures as estimates. [Review](../firmware/src/ui/ui_review.cpp) shows the lowest and highest temperatures each second. The heat map stays on the live screen.

#### Single-point thermometer

The [M5Stack Unit NCIR U028](https://docs.m5stack.com/en/unit/Unit_NCIR) gives one average surface temperature for a wide area. Open **Thermal sensor**. Aim the sensor at the center of a large book. Hold the sensor close enough for the book to fill the view. Write down the number.

Rest your hand on the cover for [one minute](../firmware/src/ui/guide_pages.h). Remove your hand. Check **Object temperature** at the same spot from the same distance. Did the number change? How long did the change last? The U028 gives one reading for the view, so it cannot make a heat map.

During [Capture](../firmware/src/hal/hal_capture.cpp), the U016 and U028 can each mark a rise or fall of at least 3 °C. The reading must return within 1.5 °C of its start before the same change can count again. A warm hand can explain a rise.

#### Doorway distance sensor

The [M5Stack Unit ToF4M U172](https://docs.m5stack.com/en/unit/Unit_ToF4M) measures distance. Ask everyone before the test. The [tripwire](../firmware/src/hal/hal_ghost.cpp) can sound an alarm and request a photo.

1. Ask an adult to put the sensor beside an open doorway. Keep the tablet and cable out of the path.
2. Aim at the opposite door frame. Open **Tripwire**. Look for a steady distance of at least 400 mm. Try a doorway about 800 mm wide.
3. Tap **Arm tripwire**. Hold a book halfway across the opening. Does the distance get shorter? Look for **Crossing detected**.
4. Tap **Disarm tripwire**. Remove the book. Repeat the test with the doorway clear.

A shorter distance means the sensor found something closer. A swinging door can make the same change. If the distance keeps changing, try a wall indoors away from direct sunlight.

During [Capture](../firmware/src/hal/hal_capture.cpp), **ToF** shows the shortest distance each second. Suppose the doorway starts at 800 mm. A book at 400 mm can start a finding. Clear the doorway until the distance returns to at least 720 mm. Wait longer than **Wait time** before the next test.

#### Other Port A readings

With a magnetic sensor, **EMF meter** shows magnetic field changes. Keep the sensor still. Tap **Zero magnetic field** before a test. The unit mG measures magnetic field. The vibration unit mg measures acceleration.

A separate [air sensor](../firmware/src/hal/hal_ghost.cpp) can show air temperature and humidity without a heat map. The [Capture log](../firmware/include/tab5_capture.h) leaves out magnetic field, air temperature and humidity.

## Can you solve the mystery?

Try a secret test. Ask your partner to pick a wave, a tap or no action. Keep the tablet, light and limits the same. Write your guess before your partner tells you the answer. Repeat each choice. Count every try, including the misses.

| Question | Example field note |
| --- | --- |
| What changed? | Sound and Vibration rose in the same second. Motion stayed at zero. |
| What could explain the change? | A tap on the table could make both lines rise. |
| How can I check? | I will compare three taps with three quiet tests. |
| What did I learn? | Two taps made both lines rise. The quiet tests made neither line rise. A tap is one possible cause. |

If the pattern changes, keep the case open. Write one new question for your next hunt. Finding out what the tablet can miss is a discovery, too.

## Notes for adults

[Project Zero at Harvard](https://pz.harvard.edu/resources/see-think-wonder) recommends that learners describe observations before they explain them. The Next Generation Science Standards support [recording observations in grades K–2](https://www.nextgenscience.org/topic-arrangement/k-2engineering-design) and [fair tests with repeated trials in grades 3–5](https://www.nextgenscience.org/topic-arrangement/3-5engineering-design). Three trials are a practice choice for this game.

[NIOSH](https://stacks.cdc.gov/view/cdc/137474/cdc_137474_DS1.pdf#page=19) describes how a sound meter uses a known reference for calibration. [Ghost Trap](../firmware/src/hal/hal_capture.cpp) calculates a relative level from microphone samples. Use the sound readings to compare tests on the same tablet.

### Optional sensor models

These checks compare [the firmware](../firmware/src/hal/hal_ghost.cpp) with the M5Stack specifications. The three tests still need physical sensors on a Tab5. Check each model with a known target before a hunt. The [hardware guide](ghosttrap-hardware.md#port-a-findings) gives the exact Capture limits.

| M5Stack unit | Sensor and I²C address | Limit |
| --- | --- | --- |
| [Unit Thermal U016](https://docs.m5stack.com/en/unit/Unit_Thermal) | MLX90640 at `0x33` | The [Melexis temperature calculation](https://github.com/melexis/mlx90640-library/blob/master/functions/MLX90640_API.c) uses calibration data for each pixel. The color grid alone cannot confirm accuracy. |
| [Unit NCIR U028](https://docs.m5stack.com/en/unit/Unit_NCIR) | MLX90614 at `0x5A` | The 90° view can include nearby objects. M5Stack specifies a bus speed of 100 kbit/s. |
| [Unit ToF4M U172](https://docs.m5stack.com/en/unit/Unit_ToF4M) | VL53L1X at `0x29` | The [4 m rating](https://www.st.com/resource/en/datasheet/vl53l1x.pdf#page=10) requires a white target in the dark and long-distance mode. Bright light can reduce the range. |

[Unit Thermal2 U149](https://docs.m5stack.com/en/unit/Unit_Thermal2) and [Unit NCIR2 U150](https://docs.m5stack.com/en/unit/Unit_NCIR2) use their own controllers and protocols. The [distance driver](../firmware/src/hal/grove_tof.h) also checks for the VL53L0X in [Unit ToF U010](https://docs.m5stack.com/en/unit/Unit_ToF). Both distance sensors use `0x29`. A matching address alone cannot confirm compatibility.
