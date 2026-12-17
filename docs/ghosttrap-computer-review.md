# Ghost Trap on a Computer

## Review a Hunt Together (For Kids & Grown-Ups)

Can a single clap make two sensors react at the same second? On a computer, you and a grown-up can open your saved Tab5 hunts in one click to watch motion replays, listen to sound clips, zoom in on photos, and compare clues side by side.

**Your job** is to pick a clue and write down what you see and hear. **Your grown-up's job** is to handle the microSD memory card and keep your recordings in a private folder.

You need:
- Your **M5Stack Tab5** and its **microSD card**
- A computer (Windows 11 or Linux) with a microSD reader (or full-size SD adapter)
- Either `mockups/dist/GhostTrap.html` (`mockups/index.html`) or [`tools/motion-viewer.html`](../tools/motion-viewer.html) from this project (both work **100% offline** in your browser and never upload your files)

---

## 1. Pick a Saved Hunt on the Tab5

> **Tip:** **1 min test** on Home is for quick practice in temporary memory and saves no files on the card. To save files you can open on a computer, look for **Card ready** on Home, set a 1-minute timer, and tap **Arm all sensors**.

### Quick 1-Minute Practice Hunt (Optional)

1. Ask everyone in the room before you record.
2. On **Home**, check for **Card ready** (if you see **Check card** or **Check SD**, open **Review** and tap **Refresh**).
3. Tap **Set timer**. Set **Hours** to `00` and **Minutes** to `01`. Tap **Use timer**.
4. With permission, tap **Options**. Make sure **Save motion frames**, **Save photos**, and **Save sound clips** are **ON**, then tap **Apply**. (The Tab5 remembers your choices across hunts and restarts.)
5. Set the Tab5 on a steady table in steady light (or ask your grown-up to attach the [JOBY tripod](ghosttrap-hardware.md#joby-tripod)).
6. Tap **Arm all sensors**. Stay quiet for ten seconds.
7. At `50` seconds left, clap once in view of the camera.
8. At `30` seconds left, clap once outside the camera view at the same distance.
9. Let the timer finish and wait for **Review** to open.

### Note Your Clue Before Ejecting the Card

If a hunt is still running, tap **Stop and save** and wait for [Review](../firmware/src/ui/ui_review.cpp) to finish loading.

1. Tap **Star** on any interesting clue to bookmark it. Starred clues are saved on the card (`STARS.TXT` inside that hunt folder), so they stay starred across hunts and restarts.
2. Tap **Sessions** if you want to check the session number (for example, Session `7` is stored in folder `00000007`) and start time.
3. Tap **Play sound**, **View photo**, or **Motion replay** on the Tab5 if you want a quick preview first.

| Write on paper | Example from a hunt | Your hunt |
| --- | --- | --- |
| Session number | `7` (`GT/00000007`) | __________ |
| Start date and time | `2026-12-12 23:55:00` | __________ |
| Clue time | `00:10:10` | __________ |
| Sensors that changed | Sound and Motion | __________ |
| What I noticed | One short clap | __________ |

**CAUTION:** Wait until saving and playback stop, then let your grown-up **turn off the Tab5** before removing the microSD card so the newest files cannot be damaged.

---

## 2. Copy Your Files to a Private Folder on the Computer

Always **Copy** files from the card (do not **Cut** or **Move**) so the original files stay intact on the microSD card. Choose a private folder on your computer that does not automatically sync to cloud storage, because photos, motion clips, and audio recordings can identify people.

If the computer asks to **format, erase, or repair** the card, click **Cancel** right away.

### What Lives Where on the MicroSD Card

- **`GT/` folder** — Holds all **Capture** hunts (`GT/00000001/`, `GT/00000002/`, ...), including `LOG.CSV`, `STARS.TXT`, `.WAV` finding clips, `.BMP` finding photos, `.GRD` motion grids, and `.RGB` (`.RG1..RG8`) color motion clips.
- **`EVP_*.WAV` at the top of the card** (outside `GT/`) — Five-second voice clips recorded manually in **EVP Lab**.
- **`EVID_*.BMP` at the top of the card** (outside `GT/`) — Manual or armed snapshots taken in **Trap Cam** or **Music Box** (or optional **Port A Tripwire** if an optional doorway add-on was connected).

> Copy **`GT`** to get all Capture hunts. If you also recorded clips in **EVP Lab** or snapped photos in **Trap Cam** / **Music Box** (or optional **Port A Tripwire**), select any **`EVP_*.WAV`** and **`EVID_*.BMP`** files at the top of the card and copy them into your folder too!

### Windows 11 (File Explorer)

1. Press **Windows + E** to open [File Explorer](https://support.microsoft.com/en-us/windows/experience/fileexplorer/file-explorer-in-windows), then choose **View → Show → File name extensions**.
2. Open a private folder on your computer, press **Ctrl + Shift + N**, name the new folder `Ghost Trap 2026-12-12` (add a number if that name already exists), and open it.
3. Press **Windows + E** for a second window, click **This PC**, and double-click your microSD card under **Devices and drives**.
4. Select the **`GT`** folder (and hold **Ctrl** to also click any **`EVP_*.WAV`** or **`EVID_*.BMP`** files you want at the top of the card), then press **Ctrl + C**.
5. Click inside your empty `Ghost Trap 2026-12-12` folder in the first window and press **Ctrl + V**. Wait for the copy progress bar to finish.

### Linux (GNOME Files, KDE Dolphin, or Xfce Thunar)

1. Open your file manager (**Files** on GNOME, **Dolphin** on KDE, or **Thunar** on Xfce) and create a new private folder under **Home** named `Ghost Trap 2026-12-12`.
2. Open a second file-manager window (**Ctrl + N**) and click your microSD card in the left sidebar / **Devices** list (in Thunar, right-click and choose **Mount** if needed).
3. Select **`GT`** (plus any **`EVP_*.WAV`** or **`EVID_*.BMP`** files at the top of the card) and press **Ctrl + C** (or right-click → **Copy**).
4. Paste (**Ctrl + V**) into `Ghost Trap 2026-12-12` and wait for the copy to finish.

---

## 3. Check the Copy & Safely Eject the Card

1. Open your copied `Ghost Trap 2026-12-12/GT` folder on the computer and verify your session folder (for example, `00000007`) contains `LOG.CSV` and any `M00`..`M47` media subfolders with non-zero file sizes.
2. Close all windows showing the microSD card.
3. Eject the card safely before pulling it out:

| System | How to safely eject | When to remove the card |
| --- | --- | --- |
| **[Windows 11](https://support.microsoft.com/en-us/windows/hardware/safely-remove-hardware-in-windows)** | Near the clock (or **Show hidden icons**), right-click **Safely Remove Hardware and Eject Media** → **Eject** (or right-click the drive in **This PC** → **Eject**). | Wait for **Safe To Remove Hardware**. |
| **[GNOME Files](https://help.gnome.org/gnome-help/files-removedrive.html)** | Click the eject icon beside the card in the sidebar. | Wait for the card to disappear or show safe removal. |
| **[KDE Dolphin](https://docs.kde.org/stable_kf6/en/plasma-desktop/plasma-desktop/panel.html)** | Right-click the card in **Places** → **Safely Remove** or **Unmount**. | Wait for Plasma to confirm unmount. |
| **[Xfce Thunar](https://docs.xfce.org/xfce/thunar/using-removable-media)** | Click the eject triangle beside the card in the side pane. | Wait for write notifications to clear. |

Keep the Tab5 turned off while reinserting the card (if you reinsert a card while the Tab5 is already on, open **Review** and tap **Refresh** so the tablet remounts it cleanly).

---

## 4. Open Your Hunt in One Click (No Math or Spreadsheets Needed!)

Both HTML viewers run straight from your computer in Microsoft Edge, Firefox, or Chromium/Chrome with **zero internet connection** and **zero server setup**.

> **Downloading tip:** Do not open a raw GitHub code URL directly, because GitHub serves raw files as plain text code. Instead, open the local file from your downloaded/cloned project folder (or right-click the file download link and choose **Save Link As** so it saves as an `.html` file on your computer, then press **Ctrl + O** in your browser to open it).

### Option A: Full Hunt Review (`GhostTrap.html` / `mockups/index.html`)

Use the main GhostTrap review app when you want the full Tab5 **Review** experience on a big screen—findings list, sensor filters, timeline, sound playback, 24-bit photos, motion trails, color replays, and root `EVP_*.WAV` / `EVID_*.BMP` files all together:

1. Open `mockups/index.html` in your browser (or run `python3 mockups/export.py` once to build the standalone single-file `mockups/dist/GhostTrap.html` and open that).
2. Open **Review** and click **Open Tab5 SD folder** (or **Open log** for a single `LOG.CSV`).
3. Select your copied session folder (such as `Ghost Trap 2026-12-12/GT/00000007`), the `GT` folder, or the whole `Ghost Trap 2026-12-12` backup folder.
4. Click any finding row to:
   - Open the sound clip to see its spectrogram and waveform. The playback line follows the sound.
   - Select **All readings** and scroll to see the additional sensor measurements.
   - View its 24-bit `.BMP` photo,
   - Watch its `.GRD` motion-grid trails or `.RGB` (`.RG1..RG8`) color motion replay,
   - Filter by sensor (including **2+ sensors** and—if an optional Port A add-on sensor was plugged in during that hunt—**optional Port A** `ToF` / `Thermal` / `NCIR` / `EMF`), or step second-by-second in **All readings**.

### Option B: Offline Motion Viewer (`tools/motion-viewer.html`)

Use [`tools/motion-viewer.html`](../tools/motion-viewer.html) to inspect color motion recordings, **standalone `.GRD` motion grids** (even from hunts recorded with **Save motion frames: OFF**!), or step through every motion event in a hunt folder:

1. Open `tools/motion-viewer.html` in Edge, Firefox, or Chrome (**Ctrl + O**).
2. Load your recording in any of three ways:
   - **Open a hunt folder (`Open hunt folder`):** Select `GT/00000007` (or `GT`) to get a clickable list of every motion finding in that hunt.
   - **Open a color clip (`Open clip or GRD`):** Select `00610.RGB` (and hold **Ctrl** to include `.RG1`..`.RG8` for clips longer than one hour at 15 fps or 30 minutes at 30 fps) or `LOG.CSV`. New `GTC2` clips include built-in motion trails; for older `RGB1` clips, click **Add GRD file** if you want trails overlaid.
   - **Open a grid-only clip (`Open clip or GRD`):** Select any `00610.GRD` file directly to play back its 4-second (60-step, 15 fps) motion trail grid even when color frames were turned off!
3. Click **Play** / **Pause**, drag the **Clip time** slider (or use the Left/Right arrow keys for single-frame stepping), click **Jump to trigger** (`Time from trigger = 0.0 s`), and toggle **Motion trails** to compare orange/blue movement paths against the camera image.

### Option C: Play Individual `.WAV` and `.BMP` Files in Desktop Apps

You can also double-click any `.WAV` clip (inside `GT/.../M00..M47/` or `EVP_*.WAV` from EVP Lab) or `.BMP` photo (`GT/.../M00..M47/` or `EVID_*.BMP` from Trap Cam, Music Box, or optional Port A Tripwire) directly:

| Desktop | Built-in Sound App | Built-in Photo App |
| --- | --- | --- |
| **Windows 11** | Media Player | Photos |
| **GNOME** | [Audio Player (Decibels)](https://apps.gnome.org/Decibels/) | [Image Viewer (Loupe)](https://apps.gnome.org/Loupe/) |
| **KDE Plasma** | [Elisa](https://apps.kde.org/elisa/) | [Gwenview](https://apps.kde.org/gwenview/) |
| **Xfce** | Installed audio player | Installed image viewer |

- **Sound clips (`.WAV`):** Turn volume down first. Capture saves 16 kHz mono audio. Motion clips can extend beyond five seconds. Have each listener write what they heard *before* comparing notes!
- **Photos (`.BMP`):** Full `640 × 360` 24-bit color camera images. Check the edges of the frame for a hand, pet, curtain, or shadow!

---

## 5. Delete Practice Clues Safely on the Tab5

**CAUTION:** Back up your microSD card to the computer first and check that your copy opens. Deletions on the Tab5 cannot be undone.

1. With the card back in the Tab5, open **Review** and select the saved session.
2. Tap a finding row, then tap **Delete** (navigation and camera/audio card writes stay locked until deletion finishes or cancels).
3. Choose **Delete finding** (removes that one finding and its media files while keeping all sensor readings and other findings) or **Delete hunt** (removes the entire selected session folder, including interrupted or 0-row crash hunts).
4. Check the date, time, finding count, and file count. Tap **Cancel** to keep everything, or tap the delete button a second time to confirm.

---

## 6. Troubleshooting (`If Something Is Missing`)

| What you see | What to check |
| --- | --- |
| **No card in the computer window** | Check the USB reader and microSD adapter. Always **Cancel** any format prompt. |
| **No `GT` folder on the card** | **1 min test** runs in RAM only. Set a 1-minute timer on Home and tap **Arm all sensors** to write to `GT/`. |
| **Where are my EVP Lab clips or Trap Cam photos?** | Manual **EVP Lab** recordings (`EVP_*.WAV`) and **Trap Cam** / **Music Box** (or optional **Port A Tripwire**) snapshots (`EVID_*.BMP`) are saved at the **top of the card** outside `GT/`. |
| **Sound level shown, but no `.WAV` clip** | Check **Options → Save sound clips** on Home before the next hunt (`wav = 0` in `LOG.CSV` means only the dB level was logged). |
| **Motion finding has `.GRD` only (no `.RGB`)** | **Save motion frames** was OFF or free card space dropped below `11 MiB`. Open the `.GRD` file directly in `tools/motion-viewer.html` or `GhostTrap.html`! |
| **Playback stops at 1 hour** | Hold **Ctrl** and select `.RGB` together with all matching `.RG1`..`.RG8` hourly parts from the same `M` folder. |
| **No new media late in a long hunt** | Below `11 MiB` free (`1 MiB = 1,048,576 bytes`), color frames stop; below `9 MiB` free, all new media stops while readings continue; starting a new log requires `8 MiB` free. |
| **Tab5 says `Check card` after reinserting** | Open **Review** and tap **Refresh** (the Tab5 automatically remounts a reinserted card). |
| **Session marked `Interrupted` (no final `END`)** | Keep the backup unchanged. Both the Tab5 and `GhostTrap.html` recover all valid checksummed rows before the interruption, and **Delete hunt** on the Tab5 can clean up unwanted interrupted sessions. |

---

## 7. Write Your Investigation Notes

| Question | Example | Your notes |
| --- | --- | --- |
| What did I measure? | Sound reached 60.0 dB. Motion reached 25%. | __________________ |
| What did I hear? | One short clap near the end of the clip. | __________________ |
| What did I see? | Two hands near the edge of the frame. | __________________ |
| What could explain both changes? | Someone clapped inside the camera view. | __________________ |
| What single thing will I change next test? | Clap from the same distance *outside* the camera view. | __________________ |

---

## Appendix: Technical File & `LOG.CSV` Reference (For Grown-Ups)

You never need these formulas to use `GhostTrap.html` or `tools/motion-viewer.html`—both decode everything automatically. This appendix documents the on-card layout for curiosity, custom scripts, or spreadsheet inspection.

### A.1 Folder & Timestamp Layout

```text
/sdcard/
  EVP_*.WAV              (Manual 5 s 16 kHz mono clips from EVP Lab)
  EVID_*.BMP             (Manual/armed 640×360 24-bit photos from Trap Cam, Music Box, or optional Port A Tripwire)
  GT/
    00000007/            (8-digit session folder, 8 hours at 15 fps or 4 hours at 30 fps)
      LOG.CSV            (1-Hz sensor summary with per-line CRC32)
      STARS.TXT          (Saved starred finding seconds for this session)
      M01/               (10-minute media bucket: folder = floor(elapsed_s / 600), M00..M47)
        00610.GRD        (60-step 15 fps 24×14 motion grid around trigger, 20,292 bytes)
        00610.RGB        (GTC2 160×90 RGB565 + grid at 15 or 30 fps, .RG1..RG8 for additional parts)
        00610.BMP        (640×360 24-bit color still photo, 691,254 bytes)
        00610.WAV        (Up to 5 s 16 kHz mono audio ending at trigger second, <= 160,044 bytes)
```

To map an elapsed timestamp `HH:MM:SS` manually: `elapsed_s = hours * 3600 + minutes * 60 + seconds`, five-digit file prefix = `00610` (for `00:10:10` = `610 s`), and ten-minute folder = `M` + two-digit `Math.floor(elapsed_s / 600)` (`M00` for `0..599 s`, `M01` for `600..1199 s`, ..., `M47` for `28200..28799 s`).

### A.2 `LOG.CSV` Header & Bitmask Codes

Line 1 records session metadata (`format,session_id,planned_s,start_local_or_dash,sound_dB,vib_mg,motion_pct,radio_dB,wait_s,crc32`), Line 2 lists column names, Lines 3+ store one row per elapsed second (`0..28799`), and a completed session ends with `END`. (To inspect in LibreOffice Calc without modifying the original copy, import **From Row: 2** with **Comma** delimiter only, set the final `crc32` column type to **Text**, and close without saving over `LOG.CSV`.)

Columns **`available`** (fresh reading present this second—always check before treating `0` as a real measurement!) and **`sources`** (sensors that triggered a finding this second) sum these power-of-two bit flags (`firmware/include/tab5_capture.h`):

| Flag Value | Source Name | Hardware Input |
| ---: | :--- | :--- |
| `1` | `Sound` | ES7210 dual microphones (`sound_dB10 / 10.0` dB) |
| `2` | `Vibration` | BMI270 accelerometer (`vibration_mg` mg) |
| `4` | `Motion` | SC2356 24×14 grid (`motion_pct` %, `light_pct` %) |
| `8` | `Wifi` | ESP32-C6 2.4 GHz Wi-Fi delta (`wifi_dB`, `wifi_count`) |
| `16` | `Ble` | ESP32-C6 BLE delta (`ble_dB`, `ble_count`) |
| `32` | `Thermal` | Optional Port A add-on `U016` MLX90640 (`cool_C10 / 10.0`, `warm_C10 / 10.0` °C) |
| `64` | `Ncir` | Optional Port A add-on `U028` MLX90614 (`spot_C10 / 10.0` °C) |
| `128` | `Distance` | Optional Port A add-on `U172`/`U010` VL53L1X/L0X (`distance_mm` mm) |
| `256` | `Emf` | Optional Port A add-on `U134`/`BMM150` magnetic delta (`mG`) |

### A.3 `GT3` Row Columns

| Column | Field Name | Description |
| :--- | :--- | :--- |
| 1 (`A`) | `elapsed_s` | Seconds since session start (`0` = first second) |
| 2 (`B`) | `available` | Bitmask of inputs with fresh data in this second |
| 3 (`C`) | `sources` | Bitmask of inputs that triggered a finding (`0` = no trigger) |
| 4 (`D`) | `sound_dB10` | Peak relative sound level × 10 (`600` = `60.0 dB`) |
| 5 (`E`) | `vibration_mg` | Peak acceleration delta in milli-g (`1000 mg = 1 g`) |
| 6 (`F`) | `motion_pct` | Peak percentage of changed `24 × 14` camera cells |
| 7 (`G`) | `light_pct` | Frame brightness percentage (`0..100`) |
| 8 (`H`) | `wifi_dB` | Absolute Wi-Fi RSSI baseline change in dB |
| 9 (`I`) | `ble_dB` | Absolute BLE RSSI baseline change in dB |
| 10 (`J`) | `wifi_count` | Visible Wi-Fi networks in scan (up to 16) |
| 11 (`K`) | `ble_count` | Visible BLE beacons in scan (up to 16) |
| 12 (`L`) | `peak` | Combined `0..100` score (sound, vibration, motion, radio) |
| 13 (`M`) | `grid` | `1` if `.GRD` saved (check folder for `.RGB` color clip), else `0` |
| 14 (`N`) | `bmp` | `1` if `.BMP` photo saved, else `0` |
| 15 (`O`) | `wav` | `1` if `.WAV` audio clip saved, else `0` |
| 16 (`P`) | `findings` | Cumulative findings count in this session so far |
| 17 (`Q`) | `cool_C10` | Optional Port A `U016` minimum surface temperature × 10 (°C; `0` when unplugged) |
| 18 (`R`) | `warm_C10` | Optional Port A `U016` maximum surface temperature × 10 (°C; `0` when unplugged) |
| 19 (`S`) | `spot_C10` | Optional Port A `U028` object surface temperature × 10 (°C; `0` when unplugged) |
| 20 (`T`) | `distance_mm` | Optional Port A `U172`/`U010` shortest valid distance in millimeters (`0` when unplugged) |
| 21 (`U`) | `emf_mG` | Optional Port A `U134`/`BMM150` peak magnetic delta in integer `mG` (`0..50000`, `0` when unplugged; legacy 21-column `GT3` and 17-column `GT1`/`GT2` logs omit this column and remain 100% supported) |
| 22 (`V`) | `crc32` | 8-hex-digit CRC32 checksum of all preceding characters on the line |


### A.4 Extended GT4 logs

The extended GT4 format keeps columns 1 through 21 of the GT3 table. The last column (48) contains the CRC32 checksum. A value of `-32768` in columns 22 through 47 indicates a missing measurement. The current readers also accept earlier logs.

| Columns | Measurements | Units |
| --- | --- | --- |
| 22–24 | Ambient temperature, relative humidity, IMU temperature | 0.1 °C, 0.1%, 0.1 °C |
| 25–29 | Voltage, current, power, battery level, charging | mV, mA, mW, %, 1 for charging or 0 for no charge |
| 30–32 | Acceleration X, Y, Z at peak vibration | mg |
| 33–35 | Gyroscope X, Y, Z | 0.1 °/s |
| 36–38 | Pitch, roll, yaw | 0.1° |
| 39–41 | Magnetic field X, Y, Z | 0.1 µT |
| 42–43 | Strongest Wi-Fi and BLE signals | dBm |
| 44–46 | Microphone balance, sound rise, dominant frequency | % (negative for left), 0.1 dB, Hz |
| 47 | Time from the start of the clip to the finding second | ms |

Each row summarizes one second. The dominant frequency comes from the latest microphone analysis in that second. The computer review app calculates the spectrogram from the WAV file. It samples one 128-sample window per display column. Short sounds can fall between windows in long clips. Earlier clips can show a spectrum without a finding marker.
