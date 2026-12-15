# Ghost Trap field guide for the Tab5

Can you tell a hand wave from a tap on the table? Try a one-minute hunt with a partner. Then trade jobs.

The [Tab5 sensors](https://docs.m5stack.com/en/core/Tab5) can find changes in a room. A [finding](../firmware/include/tab5_capture.h) marks a change that reached an alert limit. The tablet cannot tell you what caused the change or whether a ghost was there.

## Your first hunt

On [Home](../firmware/src/ui/ui_manager.cpp), tap **How to use** to open the built-in 16-step **First hunt** guide. Inside that guide window, tap **Ghost lore** to compare 12 ghost stories with real sensor tests, or tap **Topics** to pick any of the 24 tool lessons. Back on Home's top bar, tap **Review** for saved hunts or **Help** to learn about the current screen. Use these [Capture controls](../firmware/src/ui/ui_trace.cpp) for your first test.

The tablet saves hunts on a tiny microSD memory card. You only need the sensors built inside the tablet—all red **Port A** add-on sensors are completely **optional** future add-ons, so leave Port A unplugged when starting out!

If you use the [JOBY GorillaPod Custom 1K tripod](ghosttrap-hardware.md#joby-tripod), ask an adult to help. Spread the three blue feet on a steady table away from the edge. Have the adult support the tablet while fitting the screw into the brass socket beside the card slot. Check that the tablet stays steady.

1. Choose a quiet room with an adult. Ask everyone before you use the camera or microphones.
2. Put the tablet on a steady table. Keep the microphones clear. Aim the camera at a plain wall in steady light.
3. Open **Trap Cam**. Tap **Live view** to check that you can see your hand against the wall. Go back to **Home**.
4. Check the power and the microSD card. If Home shows **Check card** (or **Check SD** at the bottom left), open [Review](../firmware/src/ui/ui_review.cpp), tap **Refresh**, and return to Home.
5. If you have no card, tap **1 min test**. Go to step 9. Review shows the results once. The test saves no files.
6. With the card ready, tap **Options**. The first time you open Options, all three switches are **ON**.
7. With permission, keep all three switches on to save motion, photos and sound. Tap **Apply** to keep your choices.
8. Tap **Set timer**. Set one minute. Tap **Use timer**. Tap **Arm all sensors**.
9. Watch the lines for ten quiet seconds. Ask your partner to wave a hand across the view once.
10. At 30 seconds, ask your partner to tap the table gently outside the view. Write down both times.
11. Let the timer finish. To finish early, tap **Stop and save** or **End test**.
12. Wait for **Review** before you move the tablet. Before you remove the card, turn off the tablet.

[Capture](../firmware/src/hal/hal_capture.cpp) skips findings for the first three seconds. The [default wait](../firmware/include/tab5_capture.h) between findings is eight seconds. During the wait, Capture still keeps readings. A tap or wave can be too small for a finding. If you set a longer wait, leave more time between tests.

## Four lines on Home

Read the [last eight seconds](../firmware/src/ui/ui_plots.cpp) from left to right. The newest reading is on the right. Each line has its own scale. Compare each line with its own quiet start.

| Line | What the tablet measures | A test to try |
| --- | --- | --- |
| **Sound** | The [microphones](../firmware/src/hal/hal_capture.cpp) measure a relative sound level in decibels (dB). An alert uses the rise above background noise. | Keep fans away from the microphones. Say one word from the same spot each time. |
| **Vibration** | The [motion sensor](https://www.bosch-sensortec.com/en/products/motion-sensors/imus/bmi270) measures acceleration in thousandths of gravity (mg). A higher reading means the tablet shook more. | Keep your hands off the tablet. Tap the table once. Compare the result with a tap on a different table. |
| **Motion** | The [camera](../firmware/src/hal/hal_capture.cpp) checks 24 by 14 small areas. The number shows the percent of areas that changed. | Keep the light steady. Move a book across the view. Try a shadow next. Both can change the picture. |
| **Radio** | [Home](../firmware/src/ui/ui_plots.cpp) shows the larger change in Wi-Fi or Bluetooth Low Energy (BLE) signal strength. | Keep the tablet and antenna in the same position. Compare several scans. Write down any nearby devices that moved. |

**On arm** means the camera starts when you arm the sensors. [Capture](../firmware/src/hal/hal_capture.cpp) waits two seconds after the camera starts or turns. Very low light can leave a gap in the readings. If Motion stays blank, add steady light. Try the hand wave again.

A dash means the tablet has no reading. For Motion, zero means the camera found little or no change. The [radio](../firmware/src/hal/hal_wireless.cpp) requests scans about every 25 seconds. Home can hold the last result between scans. Review shows radio readings only for seconds with valid results. Wi-Fi can work when BLE has no reading.

## Capture settings

Use the [Home controls](../firmware/src/ui/ui_trace.cpp) before each hunt.

- **Set timer** accepts one minute to 24 hours. Choose a preset or use **+** and **−**. Tap **Use timer**. For an open session, tap **Until I stop**.
- **Options** has three switches. **Save motion frames** saves color pictures before, during and after movement. **Save photos** keeps a still picture. **Save sound clips** lets you hear a sound again.
- Tap a switch to change it. Tap **Apply** to save your choices. The tablet remembers them even after you turn it off. To keep only readings and motion grids, turn all three switches **OFF**. Tap **Apply**.
- **Alert limits** controls the size of the change that starts a finding. The [defaults](../firmware/include/tab5_capture.h) are a 15 dB sound rise, 45 mg vibration, 10% motion and a 6 dB radio change. For smaller changes, tap **−** on one row. For fewer alerts, tap **+**. To restore the starting limits, tap **Defaults**. Tap **Apply** to save the limits.
- **Wait time** sets the shortest gap between findings. If you increase the gap, allow more time between tests.

Tap the [padlock](../firmware/src/ui/ui_manager.cpp) to keep the screen from turning. Tap the moon for a red screen. During Capture, the [speaker](../firmware/src/hal/hal_audio.cpp) stays quiet. After 30 seconds without a touch, the screen dims. Tap once to brighten the screen.

## Find the clue in Review

After Capture, [Review](../firmware/src/ui/ui_review.cpp) opens automatically. From Home, tap **Last capture** for the latest session. To choose another session, tap **Review**. If the clock failed, use the session number and elapsed time.

The time buttons use seconds (s). For example, **+1 s** moves forward one second.

1. If there are no findings, tap **All readings**. Quiet readings give you a useful comparison.
2. Tap a finding in the list. Tap **Timeline** for the graph. Each diamond marks a finding. Orange bars show gaps.
3. Tap a sensor to see its findings. Tap **2+ sensors** to find inputs that reached their limits in the same second. Wi-Fi and BLE count separately. One tap can raise both Sound and Vibration. Tap **All** to clear the filter.
4. Tap **All readings**. Use **−1 s** and **+1 s** to check nearby seconds. Tap **Findings** to return.
5. For a motion finding with a replay, tap **Motion replay**. Compare **Before**, **At trigger** and **After**. Tap **Findings** to return.
6. Tap **Star** to bookmark an important clue, and tap **Starred** to filter to your starred clues. On a microSD card, stars are saved inside that hunt folder (`STARS.TXT`) so they stay marked even when you switch sessions or restart the tablet.

### Follow your hand in Motion replay

Watch for the first moment your hand changed enough of the picture to start a finding. The tablet calls that moment the **trigger**. The [color recording](../firmware/src/hal/hal_capture.cpp) can start up to two seconds earlier. The recording continues while your hand moves enough to keep the motion reading high. After about two seconds of little or no movement, the recording stops. Ending the hunt also stops the recording.

Try these [replay controls](../firmware/src/ui/ui_review.cpp) with your partner.

1. Start with **Trails**. Orange marks current changes. Blue marks earlier changes. The red night display uses different colors.
2. Tap **Pause**. Drag the time bar below the picture. Find the first picture that shows your hand.
3. Tap **At trigger**. Did your hand enter the picture before the tablet marked the change?
4. Tap **Camera** to hide the marks. Tap **Resume** to follow the wave.
5. Tap **Grid**. Bright squares show where the picture changed. Can you still tell which way the hand moved?
6. At the end, tap **Replay** to watch again. Tap **Findings** to return.

**CAMERA FRAMES** means the replay has color pictures. During a gap, the tablet can keep a picture on the screen. Check the time in the gap message. The picture shows a different moment.

**STILL PHOTO** means the trails move over one photo. Tap **Photo** to see that picture alone. **GRID ONLY** means the tablet has no picture for the replay. **No reading** means that step has no grid. A grid alone covers about four seconds.

Try moving a shadow across the same wall. Compare **Trails** with **Camera**. A shadow and a hand can leave similar marks. The tablet draws the marks to show changes. The marks alone cannot tell you what moved.

For the color pictures, grids or full hunt logs on a computer, ask an adult to open **Open Tab5 SD folder** in `GhostTrap.html` (`mockups/index.html`) or open the [offline motion viewer](../tools/motion-viewer.html). Follow the [Windows or Linux steps](ghosttrap-computer-review.md).

### Hear a saved clip

1. Tap the row with the sound. Check the time and the labels below the sensor names.
2. If you see **Sound clip**, tap **Play sound**. Tap **Stop sound** to stop early.
3. If the row has a photo, tap **View photo**. Compare the picture with the sound.
4. For a copy, follow the [Windows or Linux instructions](ghosttrap-computer-review.md).

**Sound level only** means there is no clip for that finding. A reading of 69 dB tells you the sound level. You need the clip to hear the tap.

For the next hunt, ask everyone first. Tap **Options** on Home. Turn on **Save sound clips**. Tap **Apply**.

One minute of color pictures uses about 26 megabytes (MB). If card space gets low, [Capture](../firmware/src/hal/hal_capture.cpp) can save a short grid without color pictures. With less space, the tablet can save readings alone. See the [card guide](ghosttrap-hardware.md#eight-hour-microsd-estimate) for longer hunts.

### Delete a finding or a saved hunt

**CAUTION**
Ask an adult to [back up the card](ghosttrap-computer-review.md#2-copy-the-hunt-to-the-computer) first. Check the copy together. You cannot undo a deletion.

1. On the tablet, tap [Review](../firmware/src/ui/ui_review.cpp). Open the saved session. Check the session number and start time.
2. To remove one finding, tap its row. Check the time.
3. Tap **Delete**. Tap **Delete finding** or **Delete hunt**. The table below explains the choices.
4. Wait for the tablet to check the files. Check the time and the counts of findings and files.
5. To keep everything, tap **Cancel**. To confirm, tap the same delete option again.
6. Keep the card in the tablet until Review returns.

| Option | What changes on the card |
| --- | --- |
| **Delete finding** | Removes the selected finding and its files. All sensor readings and other findings stay. |
| **Delete hunt** | Removes the log, stars and files in the selected session folder only (including interrupted hunts that stopped early). Other sessions stay on the card. |

If no finding is selected, only **Delete hunt** appears. The temporary **1 min test** has no files to delete.

## Six tools for a closer look

Use these tools outside Capture. Tap **Home** to return to the four lines.

### Psychokinetic energy (PKE)

Psychokinetic energy is a name from ghost stories. On the Tab5, the [PKE Meter](../firmware/src/ui/ui_home.cpp) combines sensor changes into one [score](../firmware/src/hal/hal_ghost.cpp) from 0 to 100. A high score cannot tell you what caused the changes.

Keep the tablet still. Tap **Zero** to set starting levels and clear **Peak**. **Hold** keeps the display still. **Resume** shows new readings. Tap a sensor row to open its tool.

**Geiger off** / **Geiger on** toggles clicks that speed up as the level rises. The clicks come from the tablet (or your headphones when plugged in). **Test spike** makes a practice signal.

### Electronic voice phenomenon (EVP)

Ghost hunters use this name for a sound in a recording that seems like a voice. Open [EVP Lab](../firmware/src/ui/ui_audio.cpp). Hum a low note. Then hum a high note. High notes appear near the top. Louder sounds make brighter marks.

The left-right marker moves toward the louder microphone. Can you move the marker by changing where you stand?

With permission, tap **Record 5 s** (or **Stop** to finish early). Start with **Play 1x**. Write down what you hear before you compare notes. **Play 0.5x** slows the same clip. **Reverse** plays the clip backward. A word you hear only in reverse may come from the way the clip plays.

With a microSD card inserted, EVP Lab saves each recording at the top of the card as `/sdcard/EVP_*.WAV`. Use the clip browser buttons (**< Prev clip** / **Next clip >**) in EVP Lab to select and replay any saved EVP clip at **Play 1x**, **Play 0.5x** or **Reverse** (**Clip in memory only** means no card copy was saved). Plugging wired 3.5 mm headphones into the side jack automatically mutes the built-in speaker and changes **Plug in headphones for boost** to **Headphone boost off** / **Headphone boost on** for louder headphone playback. [Playback pauses the microphones](../firmware/src/hal/hal_audio.cpp).

### [Music Box](../firmware/src/ui/ui_imu.cpp)

Ask everyone first. A trigger can request a `/sdcard/EVID_*.BMP` photo. Choose **Light** for small taps, **Medium** for larger taps or **Heavy** for the largest taps. Tap **Arm music box**. Wait three seconds. Tap the table gently.

Compare **Now**, **Peak** and **Triggers**. **Test chime** plays the sound on purpose. Tap **Disarm** to stop. Tap **Reset peak** to clear the peak and the count.

### [Trap Cam](../firmware/src/ui/ui_camera.cpp)

**Motion glow** starts with the live color picture. Bright cyan trails mark changes. Tap **Live view** to aim without the trails. **Motion only** hides the background. **Red night** tints the camera view red without locking other tools into night mode (it still needs room light).

If you ever get an **optional** U016 thermal camera add-on for Port A, ask an adult to connect it for a live **Thermal** view. With Port A empty out of the box, turning **Bench sim on** in Port A lets you preview a practice heat map with zero extra hardware.

Tap **Take photo** for one picture, or tap **Arm trap** for automatic photos at 20% motion (saved at the top of the card as `/sdcard/EVID_*.BMP`). Keep Trap Cam open while armed, and tap **Disarm** to stop. Tap any of the **four recent photo thumbnails** to inspect a full-size `640 × 360` preview, then tap **Close** to return to the live camera.

### Radio frequency (RF)

Radio frequency tells you how fast a radio wave repeats. Some ghost hunters wonder if a visitor could disturb a radio signal or borrow battery power to make a knock. Open [RF & Drain](../firmware/src/ui/ui_wireless.cpp). Check how much the signals and power change in a quiet room first.

For the [built-in 3D antenna](https://docs.m5stack.com/en/core/Tab5), select **Internal 3D**. If you have an external snap-on [MMCX antenna](https://www.amphenolrf.com/en-us/products/rf-connectors/mmcx-connectors/), ask an adult to connect it and select **External MMCX**.

The tablet checks signals at 2.4 gigahertz (GHz). Tap **Rescan 2.4 GHz**. Wait for a Wi-Fi reading. Tap **Lock baseline** to set a starting level across RF & Drain, PKE Meter and Home. To start again, tap **Reset baseline**.

The numbers beside Wi-Fi and BLE count networks and devices the scan found. The graph compares the strongest Wi-Fi signal with the starting level. The strongest network can change between [scans](https://docs.espressif.com/projects/esp-idf/en/release-v6.0/esp32c6/api-reference/network/esp_wifi.html). [Walls and distance](https://www.bluetooth.com/learn-about-bluetooth/key-attributes/range/) can affect radio signals. A change cannot locate a person.

**Power drain** and **Chip temperature** describe the tablet. The chip cannot tell you the room temperature. [Capture](../firmware/src/hal/hal_capture.cpp) sets its own starting levels for Wi-Fi and BLE. A 6 dB change can mean that a signal got stronger or weaker.

Try a scan with everyone still. Watch how much power the scan uses. Move a phone. Scan again.

Listen for a knock during your next hunt. In Review, compare the time of the knock with any radio change. Capture saves radio readings. The power and chip graphs are live only.

### [Port A](../firmware/src/ui/ui_hardware.cpp) *(optional future add-on sensors & built-in Bench sim)*

Port A is the red side socket for **optional future add-on sensors**—you do **not** need any extra sensors to run hunts, missions, or computer reviews! Leave Port A empty out of the box, or tap **Bench sim off** to switch to **Bench sim on** for built-in practice with simulated EMF, thermal, and doorway tripwire tools. [Capture](../firmware/src/hal/hal_ghost.cpp) always skips practice readings.

If you add an **optional** Port A sensor later, ask an adult to connect **one optional sensor at a time** with the tablet turned off (never use a passive 1-to-3 splitter hub). Turn on the Tab5 and tap **Port A**. Keep **Bench sim** off. In landscape view, tap the tool tab for your optional sensor; in portrait view, all three Port A panels stack vertically on one screen. Check for **Optional sensor connected** at the top and **Optional add-on live** on the sensor panel. If the badge still shows **Optional Port A empty**, ask the adult to check the model and cable.

If you connect an **optional** magnetic sensor, thermal camera, infrared thermometer or doorway distance sensor, you can also use [Capture](../firmware/src/hal/hal_capture.cpp). Return to Home. Tap **Arm all sensors**. Keep the view still for at least three seconds. The tablet learns the starting level and saves fresh readings each second. You can leave the optional manual tripwire off.

If an **optional** Port A sensor helps start a finding, the **Port A** filter appears in [Review](../firmware/src/ui/ui_review.cpp). To check a quiet second, tap **All readings**. Look above the other readings. A missing sensor name means there is no reading from that optional sensor for that second.

#### Can you follow a warm hand? *(Optional U016 add-on)*

If you have an **optional** Port A [U016 thermal camera](https://docs.m5stack.com/en/unit/Unit_Thermal) (or want to preview how heat maps look using **Bench sim on**), open **Thermal sensor**. The heat map has 32 columns and 24 rows. With an optional U016 connected, aim at a plain wall, hold your hand in front of the wall, and move your hand slowly to one side. Does a patch of color move too?

Try the test again with your hand out of view. Tap **Overlay off** (switching it to **Overlay on**) to add the heat colors to **Trap Cam**. Aim both cameras at the same area. Treat the temperatures as estimates. [Review](../firmware/src/ui/ui_review.cpp) shows the lowest and highest temperatures each second when an optional U016 was plugged in. The heat map stays on the live screen.

#### Can you leave a warm spot? *(Optional U028 add-on)*

If you have an **optional** Port A [U028 non-contact infrared (NCIR) thermometer](https://docs.m5stack.com/en/unit/Unit_NCIR), open **Thermal sensor**. You can measure a surface without touching it. Aim at the center of a large book. Hold the optional thermometer close enough for the book to fill the view. Write down the number.

Rest your hand on the cover for [one minute](../firmware/src/ui/guide_pages.h). Remove your hand. Check **Object temperature** at the same spot from the same distance. Did the number change? How long did the change last? One average temperature for the whole view cannot make a heat map.

If you connect either **optional** Port A temperature sensor, [Capture](../firmware/src/hal/hal_capture.cpp) can mark a rise or fall of at least 3 degrees Celsius (°C). The reading must return within 1.5 °C of its start before the same change can count again. A warm hand can explain a rise.

#### What crossed the doorway? *(Optional U172 add-on)*

If you have an **optional** Port A [U172 doorway distance sensor](https://docs.m5stack.com/en/unit/Unit_ToF4M), try the book test below (or preview the doorway gauge first with **Bench sim on**). The optional sensor measures how long light takes to reach an object and come back. This travel time is the **time of flight (ToF)**. The tablet shows distance in millimeters (mm).

Ask everyone before the test. The optional [tripwire](../firmware/src/hal/hal_ghost.cpp) can sound an alarm and request a photo.

1. Ask an adult to put the optional sensor beside an open doorway. Keep the tablet and cable out of the path.
2. Aim at the opposite door frame. Open **Tripwire**. Look for a steady distance of at least 400 mm. Try a doorway about 800 mm wide.
3. Tap **Arm tripwire**. Hold a book halfway across the opening. Does the distance get shorter? Look for **Crossing detected**.
4. Tap **Disarm tripwire**. Remove the book. Repeat the test with the doorway clear.

A shorter distance means the sensor found something closer. A swinging door can make the same change. If the distance keeps changing, try a wall indoors away from direct sunlight.

If you use the **optional** doorway distance sensor during [Capture](../firmware/src/hal/hal_capture.cpp), **ToF** shows the shortest distance each second. Suppose the doorway starts at 800 mm. A book at 400 mm can start a finding. Clear the doorway until the distance returns to at least 720 mm. Wait longer than **Wait time** before the next test.

#### Other optional Port A add-on readings

If you have an **optional** Port A magnetic sensor (such as the **M5Stack Unit-Compass U134**), look for the electromagnetic field (EMF) tool (or preview it with **Bench sim on**). The optional **EMF meter** measures changes in magnetic field strength (`||B| - |B_tare||`) in milligauss (mG; the lowercase `mg` marks vibration). Keep strong magnets from touching the sensor directly. Hold the optional sensor still in a clear spot and tap **Zero magnetic field**. Because total field strength stays almost the same when you simply tilt the sensor in empty air, test it by **moving the sensor toward or away from a speaker, running fan, or fridge magnet** and watch the mG number climb. During **Capture**, large live magnetic changes (25 mG or more) are logged as optional Port A **EMF** findings.

If you have an **optional** Port A [M5Stack Unit ENV-IV (`SHT40`, `U174`)](../firmware/src/hal/hal_ghost.cpp), check the live room air temperature and relative humidity on the **Port A** screen. Ambient air temperature and humidity are live display readings only.

## Can you solve the mystery?

Try a secret test. Ask your partner to pick a wave, a tap or no action. Keep the tablet, light and limits the same. Write your guess before your partner tells you the answer. Repeat each choice. Count every try, including the misses.

| Question | Example field note |
| --- | --- |
| What changed? | Sound and Vibration rose in the same second. Motion stayed at zero. |
| What could explain the change? | A tap on the table could make both lines rise. |
| How can I check? | I will compare three taps with three quiet tests. |
| What did I learn? | Two taps made both lines rise. The quiet tests made neither line rise. A tap is one possible cause. |

If the pattern changes, keep the case open. Write one new question for your next hunt. Finding out what the tablet can miss is a discovery, too.

### Five extra missions to try

1. **Staircase Music-Box Stakeout:** Place the Tab5 in landscape on a steady step or hallway table, tap the top-bar padlock to lock orientation, open **Music Box**, choose **Light**, and tap **Arm music box**. After the three-second countdown, can anyone sneak past without triggering the chime and an `EVID_*.BMP` snapshot?
2. **Backwards Voice Puzzle:** Ask permission, open **EVP Lab**, tap **Record 5 s**, and say a short secret phrase. Play it back with **Reverse** and **Play 0.5x**, then use **< Prev clip** / **Next clip >** to compare two saved recordings.
3. **Motion-Only Statue Challenge:** Open **Trap Cam**, select **Motion only**, and freeze completely still. Notice how still backgrounds disappear—then wave one finger and tap the new photo thumbnail to inspect what moved!
4. **Radio Shadow Walk:** In **RF & Drain**, tap **Rescan 2.4 GHz**, then **Lock baseline**. Walk between the tablet and your home Wi-Fi router and scan again to test how much a person can change the signal.
5. **Portrait Handheld Sweep:** Turn the Tab5 tall into portrait mode, tap the moon icon for night-red mode, plug in wired headphones, open **PKE Meter**, and turn **Geiger off** to **Geiger on** to compare quiet corners with spots near appliances.

## Notes for adults

[Project Zero at Harvard](https://pz.harvard.edu/resources/see-think-wonder) recommends that learners describe observations before they explain them. The Next Generation Science Standards support [recording observations in grades K–2](https://www.nextgenscience.org/topic-arrangement/k-2engineering-design) and [fair tests with repeated trials in grades 3–5](https://www.nextgenscience.org/topic-arrangement/3-5engineering-design). Three trials are a practice choice for this game.

The [National Institute for Occupational Safety and Health](https://stacks.cdc.gov/view/cdc/137474/cdc_137474_DS1.pdf#page=19) describes how a sound meter uses a known reference for calibration. [Ghost Trap](../firmware/src/hal/hal_capture.cpp) calculates a relative level from microphone samples. Use the sound readings to compare tests on the same tablet.

### Optional Port A add-on sensor models *(not needed to start)*

Your Tab5 is complete out of the box with **Port A left empty** (and **Bench sim** lets you try optional Port A screens anytime without extra hardware). If you ever choose to add an **optional** M5Stack Grove sensor later, connect **only one** optional sensor to **Port A** at a time with the Tab5 powered off (do **not** use a passive 1-to-3 Grove Hub splitter, which mixes `100 kHz` SMBus and `400 kHz` I2C devices). Check the model with a known target before a hunt. The [hardware guide](ghosttrap-hardware.md#port-a-findings) gives the exact Capture limits.

| Optional Port A M5Stack add-on | Sensor chip and address | Notes and limits (optional — not required) |
| --- | --- | --- |
| Optional [Unit-Compass U134](https://docs.m5stack.com/en/unit/Unit-Compass) or Mini Magnetometer | `MMC5603NJ` at `0x30` or `BMM150` at `0x13` | Optional magnetic add-on: measures scalar magnetic field changes (`mG`) after **Zero magnetic field** and logs live `EMF` findings during Capture. Keep strong magnets from touching the unit. |
| Optional [U016 thermal camera](https://docs.m5stack.com/en/unit/Unit_Thermal) | `MLX90640` at `0x33` | Optional thermal add-on: streams a `32 × 24` surface heat map and logs lowest/highest °C during Capture. **Do not buy Unit Thermal2 (`U149`, `0x32` MCU protocol — incompatible).** |
| Optional [U028 non-contact infrared thermometer](https://docs.m5stack.com/en/unit/Unit_NCIR) | `MLX90614` at `0x5A` (`100 kHz` SMBus) | Optional spot-temperature add-on: measures average temperature across a 90° spot view (no heat map). **Do not substitute Unit NCIR 2 (`U150`).** |
| Optional [U172 doorway distance sensor](https://docs.m5stack.com/en/unit/Unit_ToF4M) or [U010 ToF](https://docs.m5stack.com/en/unit/Unit_ToF) | `VL53L1X` or `VL53L0X` at `0x29` | Optional doorway tripwire add-on: the [four-meter U172 rating](https://www.st.com/resource/en/datasheet/vl53l1x.pdf#page=10) requires a white target in the dark; bright sunlight shortens range. |
| Optional [Unit ENV-IV U174](https://docs.m5stack.com/en/unit/ENV%E2%85%A3%20Unit) | `SHT40` at `0x44` | Optional ambient air add-on: shows live ambient air temperature (°C) and relative humidity (%) on the Port A screen (not logged as a Capture trigger). |
