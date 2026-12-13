# Ghost Trap on a computer

## Find one clue with a grown-up

Can a single clap make two sensors react? Match a finding on your Tab5 with its readings, color replay, sound clip and photo. Some findings have only readings.

**Your job** is to pick a clue. Write down what you see and hear. **Your grown-up's job** is to handle the card and keep the files private.

The tablet uses a small Secure Digital (SD) memory card called a microSD card. You need the Tab5, the card and a computer with a card reader. If the reader has a full-size SD slot, use a microSD adapter. Keep a pencil and paper nearby.

1. Pick a finding on the Tab5.
2. Follow the copy steps for **one** computer below.
3. Check the copy before you eject the card.
4. Open the copy on the computer.
5. Compare the clue with the seconds before and after it.

## 1. Pick a finding on the Tab5

### If you need a saved hunt

The [one-minute sensor test](../firmware/include/tab5_capture.h) uses memory only. **1 min test** leaves no files on the card. For a short hunt with files, use the [Home controls](../firmware/src/ui/ui_trace.cpp).

1. Ask everyone in the room before you record.
2. On **Home**, look for **Card ready**.
3. Tap **Set timer**. Set **Hours** to 00. Set **Minutes** to 01. Tap **Use timer**.
4. With permission, tap **Options**. Check that **Save motion frames** is on. Turn on **Save photos**. Turn on **Save sound clips**. Tap **Apply**.
5. Put the Tab5 on a steady table in steady light. If you use the [JOBY tripod](ghosttrap-hardware.md#joby-tripod), ask your grown-up to attach the Tab5.
6. Tap **Arm all sensors**. Keep the room quiet for ten seconds.
7. At 50 seconds left, clap once in view of the camera.
8. At 30 seconds left, clap once outside the view. Keep the same distance from the tablet.
9. Let the timer finish. Wait for **Review**.

Look for Sound and Motion in the first test. Did the second clap change the picture too? A quiet second also gives you information.

**Save motion frames** starts on after each restart. The Tab5 keeps your choice for later hunts while the tablet stays on. **Save photos** and **Save sound clips** start off for each hunt. To keep only readings and motion grids, turn all three switches off. Tap **Apply**.

### File names on the card

The [Ghost Trap (GT) folder](../firmware/src/hal/hal_capture.cpp) holds your saved hunts. The letters after the dot in a file name tell you what the file holds.

| What the name means | What to look for |
| --- | --- |
| [Comma-separated values (CSV)](https://www.loc.gov/preservation/digital/formats/fdd/fdd000323.shtml) | `LOG.CSV` has the readings. |
| [Waveform audio (WAV)](https://www.loc.gov/preservation/digital/formats/fdd/fdd000001.shtml) | A sound clip |
| [Bitmap (BMP)](https://support.microsoft.com/en-us/windows/experience/storage-filemanagement/common-file-name-extensions-in-windows) | One still photo |
| Red, green and blue (RGB) | The color motion recording starts in the `.RGB` file. |
| Numbered parts (`.RG1` through `.RG8`) | Each file continues a long color recording. |
| Grid (GRD) | Changes in the picture |

### Your clue card

If a hunt is still running, tap **Stop and save**. Wait for [Review](../firmware/src/ui/ui_review.cpp) to finish loading. For an older hunt, tap **Review** on Home.

1. If a finding is open, tap **Sessions**. Write down the session number and start time.
2. Open the session. If the session has no findings, skip to step 8.
3. Tap **All** to clear a filter. Tap a finding.
4. If **Play sound** appears, listen at low volume. Tap **Stop sound** to stop early.
5. If **View photo** appears, copy the path below the picture. Tap **Back**.
6. If **Motion replay** appears, check for **CAMERA FRAMES**, **STILL PHOTO** or **GRID ONLY**. Tap **Findings** to return.
7. To see trends across the session, tap **Timeline**. Tap **Findings** to return.
8. Tap **All readings**. Copy the **Elapsed** time. If a sound clip path appears, copy the path.
9. The time buttons use seconds (s). Tap **−1 s** to check the second before the finding. Tap **+1 s** twice to check the next second.

Use a separate line for each clue. **Star** marks a finding temporarily. Opening another session clears the stars.

| Write on paper | Example from a longer hunt | Your hunt |
| --- | --- | --- |
| Session | 7 | __________ |
| Start date and time | 2026-12-12 23:55:00 | __________ |
| Elapsed time | 00:10:10 | __________ |
| Sensors that changed | Sound and Motion | __________ |
| File name | `00610.WAV` | __________ |
| What I heard | One short clap | __________ |

**CAUTION**
Wait until saving and playback stop. Let your grown-up turn off the Tab5 before removing the card. Early removal can damage the last files.

## 2. Copy the hunt to the computer

Keep the original files on the card. Use **Copy**. Avoid **Cut**, **Move** and dragging. Pick a private folder that does not upload files to the internet. Color motion frames, photos and sound clips can identify people.

Use a new folder for each copy. The example folder is `Ghost Trap 2026-12-12`. If the folder exists, add a number to the new name. If the computer asks to replace or merge files, cancel the copy. Start again with an empty folder.

Ask your grown-up to put the card in the reader. If the computer offers to format, erase or repair the card, cancel the prompt. Keep the card unchanged.

If you use a Windows personal computer (PC), follow the first set of steps. On Linux, choose the steps for your desktop. The GNOME desktop uses Files. The KDE Plasma desktop uses Dolphin. The Xfce desktop uses Thunar. On the keyboard, **Ctrl** means the Control key.

### Windows 11 with File Explorer

1. Press **Windows key + E** to open [File Explorer](https://support.microsoft.com/en-us/windows/experience/fileexplorer/file-explorer-in-windows).
2. Choose **View → Show → File name extensions**. Now you can tell [file types](https://support.microsoft.com/en-us/windows/experience/storage-filemanagement/common-file-name-extensions-in-windows) apart.
3. Open the private folder on the computer. Press [Ctrl + Shift + N](https://support.microsoft.com/en-us/accessibility/windows/keyboard-shortcuts-in-windows) for a new folder.
4. Type `Ghost Trap 2026-12-12`. Press **Enter**. Open the new folder.
5. Press **Windows key + E** again. You now have two windows.
6. In the second window, choose **This PC**. Find the card under **Devices and drives**.
7. Check the card name and size with your grown-up. Write down the drive letter, such as `E:`.
8. Double-click the card. Find the folder named `GT`.
9. Click `GT` once. Press **Ctrl + C** to [copy the folder](https://support.microsoft.com/en-us/windows/experience/backup-recovery/move-your-files-to-a-new-windows-pc-using-an-external-storage-device).
10. Return to the first window. Check the name of the new folder.
11. Click an empty space inside the folder. Press **Ctrl + V**.
12. Wait for the copy to finish. Continue with **3. Check the copy**.

### Linux with GNOME Files

1. Open **Files**. If the sidebar is hidden, click [Show Sidebar](https://help.gnome.org/gnome-help/files-browse.html) at the top left.
2. Choose **Home**. Open your private folder on the computer.
3. Right-click an empty space. Choose **New Folder**.
4. Type `Ghost Trap 2026-12-12`. Confirm the name. Open the new folder.
5. Press **Ctrl + N** for another window.
6. In the new window, find the card in the sidebar. Check its name and size.
7. Click the card. Find `GT` in the main part of the window.
8. Right-click `GT`. Choose **Copy**.
9. Return to the first window. Check the name of the empty folder.
10. Right-click an empty space. Choose **Paste**.
11. Wait for [Files to finish copying](https://help.gnome.org/gnome-help/files-copy.html). Continue with **3. Check the copy**.

### Linux with KDE Dolphin

1. Open **Dolphin**. If the [Places panel](https://docs.kde.org/stable_kf6/en/dolphin/dolphin/panels.html) is hidden, press **F9**.
2. Choose **Home**. Open your private folder on the computer.
3. Right-click an empty space. Choose **Create New → Folder**.
4. Type `Ghost Trap 2026-12-12`. Confirm the name. Open the new folder.
5. Press **Ctrl + N** for another window.
6. In **Places**, find the card under the devices. Check its name and size.
7. Click the card. Right-click the `GT` folder. Choose **Copy**.
8. Return to the first window. Check the name of the empty folder.
9. Click an empty space. Press **Ctrl + V** to [paste the folder](https://docs.kde.org/stable_kf6/en/dolphin/dolphin/command-reference.html).
10. Wait for the copy to finish. Continue with **3. Check the copy**.

### Linux with Xfce Thunar

1. Open **Thunar**. Open a private folder under **Home**.
2. Choose **File → Create Folder**. Type `Ghost Trap 2026-12-12`. Confirm the name.
3. Open the new folder. Open a second Thunar window.
4. In the second window, find the card in the side pane. Check the name and size.
5. Click the card. If the card stays gray, right-click the card. Choose [Mount](https://docs.xfce.org/xfce/thunar/using-removable-media).
6. Right-click `GT`. Choose **Copy**.
7. In the first window, check the name of the empty folder.
8. Choose [Edit → Paste](https://docs.xfce.org/xfce/thunar/working-with-files-and-folders). Wait for the copy to finish.

## 3. Check the copy

1. In the computer window, open the copied `GT` folder.
2. Look for the session number from your clue card. Session 7 has the folder name `00000007`.
3. Open that folder. Look for `LOG.CSV`.
4. In the card window, open the same session. Compare the file names in both windows.
5. In each window, right-click `LOG.CSV`. Choose **Properties**. Compare the file sizes in bytes.
6. Compare the RGB, GRD, BMP and WAV files. Check the sizes of all numbered parts, such as `.RG1`, too.
7. If files are missing from the copy, leave the card in place. Ask your grown-up to check the free space.
8. When the copies agree, close the card window. Keep the computer window open.

The [manual camera](../firmware/src/hal/hal_camera.cpp) can also save BMP files at the top of the card. Their names start with `EVID_`. Ghost hunters call a sound that seems like a recorded voice an electronic voice phenomenon (EVP). [EVP Lab](../firmware/src/hal/hal_audio.cpp) can save WAV files there with names that start with `EVP_`. These files are outside `GT`. If you want these files, copy them separately before you eject the card.

## 4. Eject the card

**CAUTION**
Wait for the computer to finish using the card. Early removal can damage files. If the computer reports a busy card, close any open card files. Try again. Do not force removal.

| Computer | How to eject | When to remove the card |
| --- | --- | --- |
| [Windows 11](https://support.microsoft.com/en-us/windows/hardware/safely-remove-hardware-in-windows) | Near the clock, open **Show hidden icons** if necessary. Right-click **Safely Remove Hardware and Eject Media**. Choose **Eject** for the correct reader. | Wait for **Safe To Remove Hardware**. Check that the reader disappears from the eject menu. |
| [GNOME Files](https://help.gnome.org/gnome-help/files-removedrive.html) | In the sidebar, click the eject symbol beside the card. If **Volume is busy** appears, click **Cancel**. | Wait for the card to disappear or for a safe removal message. |
| [KDE Dolphin](https://github.com/KDE/kio/blob/master/src/filewidgets/kfileplacesmodel.cpp#L1317-L1331) | In **Places**, right-click the card. Choose **Safely Remove** or **Unmount**. | Wait for [Plasma](https://docs.kde.org/stable_kf6/en/plasma-desktop/plasma-desktop/panel.html) to confirm success. A card can stay on the list after a successful unmount. |
| [Xfce Thunar](https://docs.xfce.org/xfce/thunar/using-removable-media) | Click the triangle beside the card in the side pane. | Wait for any write message to clear. The card icon turns gray or disappears. |

If Windows hides the eject icon, ask your grown-up to follow [these Microsoft steps](https://support.microsoft.com/en-us/windows/hardware/safely-remove-hardware-in-windows).

1. Open **Settings → Bluetooth & devices → Devices**.
2. Under **Other devices**, find the card reader. If you cannot identify the reader, leave the card connected.
3. Select the correct reader. Beside **Remove this device**, choose **Remove**.
4. Wait for the reader to disappear from **Other devices**.

Let your grown-up remove the card. Keep the Tab5 off while your grown-up puts the card back. Use the computer copy for the next steps.

## 5. Find your session and its files

The [card writer](../firmware/src/hal/hal_capture.cpp) uses the same folder layout on Windows and Linux. A slash separates one folder from the next. Windows usually shows a backslash. On the tablet, `/sdcard/` means the top of the card. Start at `GT` on the computer.

```text
Ghost Trap 2026-12-12
  GT
    00000007
      LOG.CSV
      M01
        00610.WAV
        00610.BMP
        00610.GRD
        00610.RGB
```

Some findings have only readings. Two sessions can use the same file name. Check the session number before you open a file.

| File | What you can check |
| --- | --- |
| `00610.RGB` | The color pictures and, for new recordings, the motion grids. Open this file in the [offline motion viewer](../tools/motion-viewer.html). |
| `00610.GRD` | Four seconds of grid readings around the trigger. Keep this file for the tablet and older color recordings. |
| `00610.BMP` | One still photo. The photo can exist without a color recording. |
| `00610.WAV` | Up to five seconds of sound. The RGB file has no sound. |

For a recording longer than one hour, look for `00610.RG1` in the same folder. A third part uses `00610.RG2`. The number increases for each additional hour, up to `.RG8`. The names keep the original finding second. Copy the whole session folder so all parts stay together.

### From the tablet time to a file name

1. Read **Elapsed** as hours, minutes and seconds. For this example, use `00:10:10`.
2. Count the seconds. Ten minutes gives 600 seconds. Add 10 seconds to get **610**.
3. Count the full ten-minute periods. One full period gives folder **M01**.
4. Write the whole elapsed second with five digits. For second 610, write **00610**.
5. Look in `GT/00000007/M01` for names that start with `00610`.

| Elapsed time | Seconds | Folder | Example file |
| --- | ---: | --- | --- |
| 00:00:10 | 10 | `M00` | `00010.BMP` |
| 00:09:59 | 599 | `M00` | `00599.WAV` |
| 00:10:00 | 600 | `M01` | `00600.GRD` |
| 00:10:10 | 610 | `M01` | `00610.WAV` |
| 01:02:03 | 3,723 | `M06` | `03723.BMP` |
| 07:59:59 | 28,799 | `M47` | `28799.WAV` |

For any time, multiply the hours by 3,600. Add 60 times the minutes. Add the seconds. Divide the total by 600 for the folder number. Drop the remainder.

After eight hours, [Capture](../firmware/src/hal/hal_capture.cpp) starts a new numbered session if the hunt continues. Elapsed time starts at zero again. For a nine-hour hunt, check both folders. Review checks the 64 newest numbered folders. Older ones can still be on the card.

## 6. Open LOG.CSV without changing the log

### First look with a text editor

A CSV file stores values in text. Commas separate the values. A text editor shows the exact lines. Open the copy inside your new folder.

1. Right-click the copied `LOG.CSV`.
2. Follow the row for your computer.
3. Read the first two lines. Write your notes on paper.
4. Press **Ctrl + F**. For the example, search for `610,`.
5. Check that `610` is the first number on the line. Another number can contain the same digits.
6. When you finish, close the editor. If the editor asks to save changes, discard the changes.

| Computer | How to open the copy |
| --- | --- |
| [Windows 11](https://support.microsoft.com/en-us/accessibility/windows/use-a-screen-reader-to-explore-and-navigate-file-explorer-in-windows) | Choose **Open with → Notepad**. If necessary, choose **Choose another app**. Select **Notepad** for this file only. |
| [GNOME Files](https://help.gnome.org/gnome-help/files-open.html) | Choose **Open With**. Select **Text Editor**. If necessary, choose **View All Apps**. |
| [KDE Dolphin](https://docs.kde.org/stable_kf6/en/dolphin/dolphin/dolphin-view.html) | Choose **Open With**. Select **Kate** or another text editor. |
| [Xfce Thunar](https://docs.xfce.org/xfce/thunar/working-with-files-and-folders) | Choose **Open With**. Select **Mousepad** or another text editor. |

### What the lines mean

The [Ghost Trap log, version 3 (GT3)](../firmware/src/hal/hal_capture.cpp) starts with the session settings. Sound and radio changes use decibels (dB). Vibration uses thousandths of gravity (mg). This example uses a 15-minute timer.

```text
GT3,7,900,2026-12-12 23:55:00,15,45,10,6,8,a12fbbd4
```

| Part of line 1 | Meaning |
| --- | --- |
| `GT3` | File format |
| `7` | Session number |
| `900` | Planned seconds for this part. A zero means **Until I stop**. |
| `2026-12-12 23:55:00` | Local start date and time on the Tab5. A dash means the clock was unavailable. |
| `15,45,10,6` | Sound rise in dB, vibration in mg, motion in percent and radio change in dB |
| `8` | Minimum wait in seconds between findings |
| `a12fbbd4` | Checksum that helps the tablet detect changes to this line |

Line 2 names the columns. Line 3 starts with second 0. Each following data line adds one second. For a complete log, the last line says `END`. The last data second plus one gives the recorded duration. A hunt can stop before the timer ends.

**Across midnight.** The example starts on December 12 at 23:55:00. Add 610 seconds. The finding occurred on December 13 at **00:05:10**. Use the start time inside the log. A computer file date can show a different time.

If the clock was wrong or the start field shows `-`, use the session number and elapsed time. The log cannot supply a reliable clock time in that case.

### Optional table view with LibreOffice Calc

These steps work on Windows and Linux with Calc installed. Keep the original CSV unchanged. The tablet checks the order and checksums of the lines.

1. Open **LibreOffice Calc**. Choose **File → Open**.
2. Select the copied `LOG.CSV`. If needed, choose the file type **Text CSV**.
3. If the import window did not appear last time, select **Edit filter settings**. Click **Open**.
4. In [Text Import](https://help.libreoffice.org/latest/en-US/text/shared/00/00000208.html), set **From Row** to **2**. This skips the session settings.
5. Choose **Separated by**. Select **Comma** only. Clear **Merge delimiters**.
6. Check the preview. The first column is `elapsed_s`. The last column is `crc32`.
7. Click the last column in the preview. Set **Column type** to **Text** to keep leading zeros.
8. Click **OK**. Check that cell A1 contains `elapsed_s` and A2 contains `0`.
9. For second 610, go to row 612. Check that A612 contains `610`.
10. Compare rows 611, 612 and 613. Ignore the final `END` row.
11. If you want to add notes, use **File → Save As**. Save a separate spreadsheet with a different name, such as `Clap test`.
12. If you only read the file, close Calc without saving.

If the whole line appears in one column, reopen the copy with **Comma** selected. If A1 contains `GT3`, the import included line 1. Set **From Row** to **2** before you use the row numbers above.

## 7. Read the numbers together

### Which sensors worked?

First look at columns **B** and **C**. The [sensor flags](../firmware/include/tab5_capture.h) give each input a number. The tablet adds the numbers for all the inputs in each group.

- **B — `available`** tells you which sensors gave a fresh reading in this second.
- **C — `sources`** tells you which sensors triggered a finding in this second.

| Number | Sensor | Columns to read if the number is in B |
| ---: | --- | --- |
| 1 | Sound | D |
| 2 | Vibration | E |
| 4 | Camera | F and G |
| 8 | Wi-Fi network | H and J |
| 16 | Bluetooth Low Energy (BLE) | I and K |
| 32 | If you have a U016 thermal camera | Q and R |
| 64 | If you have a U028 non-contact infrared (NCIR) thermometer | S |
| 128 | If you have a U172 doorway distance sensor | T |

For a large number, start with the largest value in the table that fits. Subtract that value once. Repeat with the remainder until you reach zero.

If you have a U172 doorway distance sensor, try this example. The value `available = 135` gives 128 + 4 + 2 + 1. The four inputs gave readings. If `sources = 128`, only the doorway distance sensor triggered the finding.

**A missing reading is different from zero.** If B includes 4 and F is 0, the camera saw little or no change. If B excludes 4, ignore F and G. A zero there tells you nothing about the room. On the Tab5, a dash means no reading.

If C is 0, the log has no new finding for that second. Readings can still change. [Capture](../firmware/src/hal/hal_capture.cpp) skips findings during the first three seconds of a hunt and during **Wait time**. While a color recording continues, more motion belongs to the same finding. A deleted finding also leaves a zero in C.

### All 21 GT3 columns

The [GT3 writer](../firmware/src/hal/hal_capture.cpp) saves one summary per second. Use the letters below when Calc shows `elapsed_s` in column A. Temperatures use degrees Celsius (°C). A 32-bit cyclic redundancy check (CRC32) helps the tablet detect a damaged line.

| Column | Name in LOG.CSV | How to read the value |
| --- | --- | --- |
| A | `elapsed_s` | Seconds from the start of this session. The first second is 0. |
| B | `available` | Sum of the numbers for fresh inputs. Zero means no fresh inputs. |
| C | `sources` | Sum of the numbers for triggers. A nonzero value marks one finding. |
| D | `sound_dB10` | Divide by 10 for the highest relative sound level in dB. The alert uses the rise above background sound. |
| E | `vibration_mg` | Largest vibration in mg. Here 1,000 mg is one unit of gravity. |
| F | `motion_pct` | Largest percentage of camera grid cells that changed. |
| G | `light_pct` | Image brightness in percent for the motion reading. |
| H | `wifi_dB` | Size of the change in the strongest Wi-Fi signal from its reference level, in dB. |
| I | `ble_dB` | Size of the change in the strongest BLE signal from its reference level, in dB. |
| J | `wifi_count` | Wi-Fi results in the scan, up to 16. |
| K | `ble_count` | BLE results in the scan, up to 16. |
| L | `peak` | Score from 0 to 100 for sound, vibration, motion and radio only. |
| M | `grid` | 1 if Capture saved a GRD grid. Otherwise 0. Check the folder for a separate RGB file. |
| N | `bmp` | 1 if Capture saved a photo. Otherwise 0. |
| O | `wav` | 1 if Capture saved a sound clip. Otherwise 0. |
| P | `findings` | Total findings in this session through this second. The count stays the same between findings. |
| Q | `cool_C10` | If you have a U016 thermal camera, divide by 10 for the lowest surface temperature in °C. |
| R | `warm_C10` | If you have a U016 thermal camera, divide by 10 for the highest surface temperature in °C. |
| S | `spot_C10` | If you have a U028 non-contact infrared thermometer, divide by 10 for the surface temperature in °C. |
| T | `distance_mm` | If you have a U172 doorway distance sensor, read the shortest distance in millimeters. |
| U | `crc32` | Eight characters that help the tablet detect a changed or damaged row. |

The [radio](../firmware/src/hal/hal_wireless.cpp) requests scans about every 25 seconds. Gaps between scans are normal. The change values show the size of a change. They do not show whether the signal got stronger or weaker.

### If you have an extra sensor

If you have a sensor for the red [Port A socket](ghosttrap-hardware.md#port-a-findings), turn off **Bench sim** before the hunt. Check column B before you use columns Q through T.

- If you have a U016 thermal camera, the log gives two temperatures. The heat map stays on the live screen.
- If you have a U028 non-contact infrared thermometer, the log keeps the lowest temperature in the first second. Then the log keeps the reading farthest from the starting level.
- If you have a U172 doorway distance sensor, the tablet measures how long light takes to travel out and back. The tablet calls this travel time **time of flight (ToF)**. **ToF** in Review shows the distance.
- If you have a magnetic sensor, the electromagnetic field (EMF) meter shows magnetic changes on the tablet. The log leaves out those readings.

### Solve the example

Here is one example data line from session 7. The numbers illustrate a possible finding.

```text
610,7,5,600,2,25,55,0,0,0,0,54,1,1,1,2,0,0,0,0,230027c9
```

1. **A is 610.** Find the files in `M01` with names that start with `00610`.
2. **B is 7.** The sum is 4 + 2 + 1. The camera, vibration sensor and microphones gave readings.
3. **C is 5.** The sum is 4 + 1. Motion and Sound triggered one finding together.
4. **D is 600.** The relative sound level reached 60.0 dB. Vibration reached 2 mg. Motion reached 25%.
5. **M, N and O are all 1.** Capture saved a grid, a photo and a sound clip. The CSV has no RGB column.
6. **P is 2.** This was the second finding in the session.

The score of 54 cannot tell you what caused the change. One clap in front of the camera can change both the sound and the picture.

## 8. Watch motion, listen to a clip and open a photo

Open the copied `GT/00000007/M01` folder for the example. For your own hunt, use your session folder and elapsed second. App names can differ from the examples below.

### Color motion frames on Windows and Linux

Look for `00610.RGB` beside `00610.GRD`. A color replay can exist with **Save photos** off. If you have only the grid, use [Motion replay on the Tab5](#motion-replay-on-the-tab5).

Use the [Ghost Trap motion viewer](../tools/motion-viewer.html) from the project folder. The tablet saves recordings on the card. The viewer is a separate web page in [HyperText Markup Language (HTML)](https://developer.mozilla.org/en-US/docs/Web/HTML). The viewer reads files on your computer without a server or an internet connection. It does not upload your files.

**Open the viewer first**

1. Ask your grown-up to find `tools/motion-viewer.html` in the Ghost Trap project on the computer.
2. On Windows 11, open [Microsoft Edge](https://support.microsoft.com/en-us/microsoft-edge/keyboard-shortcuts-in-microsoft-edge-50d3edab-30d9-c7e4-21ce-37fe2713cfad). On Linux, open [Firefox](https://support.mozilla.org/en-US/kb/keyboard-shortcuts-perform-firefox-tasks-quickly). You can also use [Chrome](https://support.google.com/chrome/answer/157179?hl=en) on either system.
3. Press **Ctrl + O** in the browser. Select `motion-viewer.html`. Click **Open**.
4. Check that the page says **Motion viewer**. If you see computer code, open the local HTML file in the browser.

**Open one color recording**

1. On the viewer page, click **Open RGB file**.
2. In the file window, open your copy of `Ghost Trap 2026-12-12`.
3. Open `GT`. Open `00000007`. Open `M01`.
4. Select `00610.RGB`. If the folder also has `00610.RG1`, hold **Ctrl** and select all numbered parts with the same five digits.
5. Click **Open**. Under **Recording details**, check **Session** and **Elapsed second**. For this example, look for `00000007` and `610`.
6. Click **Play**. Watch the hands. Click **Pause** to stop on one picture.
7. Drag the **Clip time** slider below the picture. To move one step, select the slider. Press the left or right arrow key.
8. Click **Jump to trigger**. Check **Time from trigger**. At the trigger, the value is zero.
9. Click **Stop** to return to the start.

**Find the start and end of a movement**

A [new GTC2 recording](ghosttrap-hardware.md#gtc2-recordings) starts up to two seconds before the first change that reaches the motion limit. The recording continues until motion stays below half the limit for two seconds. The timer or **Stop and save** can end the recording sooner.

Check **Elapsed second** against your clue card. In this example, the trigger occurred during second 610 of the session. **Clip time** starts at the first step in the recording. **Time from trigger** starts below zero for pictures before the trigger.

Look at **Frame position**. Each second has 15 steps. If you see **No frame**, that step has no usable picture. During a short gap, the viewer can hold the previous picture. A gap cannot tell you whether anything moved.

**Compare the trails with the pictures**

1. For a new recording, leave **Motion trails** on. The recording already contains the grid readings.
2. If **Add GRD file** appears, you have an [earlier RGB1 recording](ghosttrap-hardware.md#earlier-rgb1-recordings). Click **Add GRD file**. In the same folder, select `00610.GRD`. Click **Open**.
3. Click **Play**. Orange marks current changes. Blue marks earlier changes. Check **Motion** and **Brightness**.
4. Clear **Motion trails** to see the pictures alone. Did the marks follow a hand or a shadow?
5. To check another finding, click **Open RGB file** again. Choose the other recording.

An earlier RGB1 recording holds up to 60 pictures in four seconds. Its trigger marks the largest change in the finding second. The viewer checks that the grid matches the recording. You can still view the pictures without the grid.

### Sound and photo apps

| Computer | Sound app | Photo app |
| --- | --- | --- |
| [Windows 11](https://support.microsoft.com/en-us/windows/experience/storage-filemanagement/common-file-name-extensions-in-windows) | Media Player | Photos |
| GNOME | [Audio Player](https://apps.gnome.org/Decibels/) | [Image Viewer](https://apps.gnome.org/Loupe/) |
| KDE | [Elisa](https://apps.kde.org/elisa/) | [Gwenview](https://apps.kde.org/gwenview/) |
| Xfce | Your installed audio player | Your installed image viewer |

### Sound clip — 00610.WAV

1. Check that the `wav` column is 1 for second 610.
2. Turn the computer volume down.
3. Right-click `00610.WAV`. Choose **Open With**. Select a sound app.
4. If the clip does not start, click **Play**.
5. Listen once at normal speed. Write down the number and length of the sounds.
6. Let your partner listen before you share your notes. Compare your notes.

The [WAV clip](../firmware/src/hal/hal_capture.cpp) holds up to five seconds of sound on one channel. The tablet saves 16,000 sound samples per second. The clip ends with the finding second. Listen near the end. A finding near the start or a gap in the sound can give you a shorter clip.

### Photo — 00610.BMP

1. Check that the `bmp` column is 1 for the same second.
2. Right-click `00610.BMP`. Choose **Open With**. Select a photo app.
3. Look at the whole picture first. Check the edges for a hand, a pet or a shadow.
4. Compare the picture with your notes. Check `light_pct` in the nearby seconds.
5. Close the picture without saving changes.

The [BMP photo](../firmware/src/hal/hal_capture.cpp) shows one 640 × 360 camera image. The photo and sound clip share a finding second. The two files cannot tell you the exact order of changes within that second.

### Motion replay on the Tab5

The [tablet](../firmware/src/ui/ui_review.cpp) checks `00610.GRD` before opening the matching color recording. Keep the grid, color files and any photo together. Keep the original names. Changing a file extension cannot convert a recording into a movie.

1. With the original card back in the Tab5, turn on the tablet.
2. Tap **Review**. If necessary, tap **Refresh**.
3. Open session 7. Tap **Motion**. Select the finding at the time on your clue card.
4. Tap **Motion replay**. Tap **Before**, **At trigger** and **After** in turn.
5. Tap **Resume** to continue. Tap **Pause** to inspect one step. Drag the time bar to another step.
6. At the end, tap **Replay** to start again. Check the label above the controls. Tap **Findings** to return.

| Label | What you see |
| --- | --- |
| **CAMERA FRAMES** | **Trails** shows fading marks on moving color pictures. Tap **Camera** to see the pictures alone. |
| **STILL PHOTO** | The picture stays still while the marks move. Tap **Photo** to see that one picture alone. |
| **GRID ONLY** | The tablet has no usable picture for this replay. Bright squares show where the image changed. |

Tap **Grid** to compare the picture with the changes. Each grid has 24 × 14 cells. **No reading** means the step has no grid. During a camera gap, Review can hold the last picture. The gap message gives the time of the picture on the screen.

A new color recording can cover a long movement. If the color recording is unavailable, Review can use the separate four-second grid.

### Delete a finding or hunt on the Tab5

**CAUTION**
First, ask your grown-up to back up the card. Check that the computer copy opens. You cannot undo a deletion on the tablet.

1. Follow sections 2 through 4 for the backup. With the Tab5 off, ask your grown-up to put the card back.
2. Turn on the Tab5. Tap [Review](../firmware/src/ui/ui_review.cpp). Open the saved session.
3. Check the session number and start time against your clue card. For one finding, tap its row.
4. Tap **Delete**. Tap **Delete finding** or **Delete hunt**. Wait for the tablet to check the files.
5. Check the date, time and counts of findings and files. If the clock failed, check the session number and elapsed time.
6. To keep everything, tap **Cancel**. To confirm, tap the same delete option again.
7. Leave the card in the tablet until Review returns. Check the remaining findings or sessions.

| Option | What the [tablet changes](../firmware/src/hal/hal_capture.cpp) |
| --- | --- |
| **Delete finding** | Removes one finding and its media files. The readings for that second and all other findings stay in the log. |
| **Delete hunt** | Removes the log and files in the selected session folder only. If a long hunt used two folders, the other folder stays. |

The files for second 610 start with `00610`. One long recording can include several numbered parts. After **Delete finding**, the row for second 610 stays in `LOG.CSV`. Columns C, M, N and O change to zero. The count in column P decreases by one from that row onward. Your earlier computer copy stays unchanged.

## 9. If something is missing

Check the [card writer](../firmware/src/hal/hal_capture.cpp) rules and the [Review controls](../firmware/src/ui/ui_review.cpp) before you repeat a hunt. Card space here uses mebibytes (MiB). One MiB is 1,048,576 bytes.

| What you see | What to check |
| --- | --- |
| No card in the computer window | Ask your grown-up to check the reader and adapter. Cancel any format prompt. Try another reader with the card safely removed. |
| No `GT` folder | Check the card and drive name. **1 min test** saves no files. For a saved test, set a one-minute timer. Tap **Arm all sensors**. |
| A different session number | Check **Sessions**. For a hunt longer than eight hours, check the next folder too. |
| Only `LOG.CSV` | Check column C for findings. The tablet creates media folders only when it tries to save media. |
| Sound level without a WAV file | Check O. If O is 0, there is no saved clip for that row. A sound level cannot recreate a voice. |
| Motion without a photo | Check N. Photos start off. A photo also needs a camera image in the finding second. |
| A clip or photo for a different trigger | Any finding can have a clip or photo if you enabled the option and the input supplied data. |
| No RGB file | Look for a Motion trigger. Check **Save motion frames** before your next hunt. An older hunt can have a grid alone. |
| A color recording with no trails | Check **Motion trails**. If **Add GRD file** appears, select the matching grid from the same folder. |
| Playback ends at an hour boundary | Open the `.RGB` file and all its numbered parts together. Playback stops before a missing part. |
| An incomplete last frame | The viewer skips that frame. Check your copy against the card. Keep the original files. |
| The viewer rejects a grid | Compare the session folder and five digits in each file name. A damaged or mismatched grid cannot supply trails. |
| The viewer cannot open the RGB file | Check the copy against the original. Try the matching grid in **Review** on the Tab5. |
| No grid | Check column M. The tablet needs the matching GRD file. The computer viewer can read a new GTC2 recording without that file. |
| A file flag is 1 but the file is missing | Check the session and elapsed second again. Compare the copy with the card. A saved file can later go missing. |
| **Motion frames unavailable** | Check the card and the [space estimate](ghosttrap-hardware.md#eight-hour-microsd-estimate). Color recording needs memory and at least 11 MiB free. A write failure can also stop color recording. |
| No new media late in a hunt | Below 9 MiB free, Capture stops saving new media for that log. Readings can continue. Each new log needs 8 MiB free. |
| No BLE readings | Check column B. A Wi-Fi scan can work when the tablet has no BLE reading. |
| No **Port A** filter | If you have an extra sensor, check **All readings**. The filter appears only if an extra sensor triggered a finding. |
| No **Delete finding** | Open a saved session. Tap **All**. Select a finding. **1 min test** has no files to delete. |
| The tablet cannot verify a session | Keep the backup. Check the card with your grown-up. Tap **Refresh** in Review. |
| Different columns | Earlier Ghost Trap logs (GT1 and GT2) omit Q through T. Their checksum follows `findings`. GT1 media files sit beside `LOG.CSV`. |
| **Interrupted** or no final `END` | Keep the original unchanged. Review can read complete rows before a damaged row. Do not add an end marker. |

For the next hunt, check [Home → Options](../firmware/src/ui/ui_trace.cpp). With permission, turn on the media you want. Tap **Apply**. Check **Save motion frames** again after a restart. For a longer hunt, check the [card space estimates](ghosttrap-hardware.md#eight-hour-microsd-estimate).

## 10. Write your finding

| Question | Example | Your notes |
| --- | --- | --- |
| What did I measure? | Sound reached 60.0 dB. Motion reached 25%. | __________________ |
| What did I hear? | I heard one short clap. | __________________ |
| What did I see? | I saw two hands near the edge of the picture. | __________________ |
| What could explain both changes? | A person might have clapped in view. | __________________ |
| What can I change next time? | I will clap outside the view at the same distance. | __________________ |

Keep the light, tablet position and alert limits the same. Record quiet tests too. If you still have two possible causes, write down both. A useful finding can give you a new question for your [next hunt](ghosttrap-field-guide.md).
