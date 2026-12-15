# GhostTrap interface design

Give each tool one main display. When a signal arrives, mark the result on the display. If sound is on, play one short cue at the same time. Keep the result visible after the cue stops.

## Metal Gear references

| Feature | Source observation |
| --- | --- |
| Tool menu | The [Metal Gear Solid 3 Survival Viewer](https://metalgear.konami.net/manual/mc1/mgs3/pc/en/img/15_01.png) puts six short rows beside a large preview. A bright row marks the selection. A line below explains the action. |
| Radio display | The [Metal Gear Solid Codec](https://metalgear.konami.net/manual/mc1/mgs1/pc/en/img/05_01.png) shows bright digits and a segmented meter between two green portraits. White captions occupy a separate black area. |
| Radio controls | The [Konami Codec manual](https://metalgear.konami.net/manual/mc1/mgs1/pc/en/page05.html) separates frequency selection from transmission. A memory window lists previous contacts. If the frequency is incorrect, the display shows `No response`. |
| Radio variations | [Metal Gear Solid 2](https://metalgear.konami.net/manual/mc1/mgs2/pc/en/img/07_01.png) frames the captions below a row of instruments and portraits. [Metal Gear Solid 3](https://metalgear.konami.net/manual/mc1/mgs3/pc/en/img/07_01.png) uses a small portrait above a long horizontal scale. |
| Motion and sound | [Konami’s Metal Gear Solid 2 notes](https://www.konami.com/mg/archive/mgs2/english/mr/secret_en.html) describe camera movement and zoom during calls. On the title screen, one button pairs a flash with thunder. |
| Incoming signal | In the [original Metal Gear](https://metalgear.konami.net/manual/mc1/mg1_msx/pc/en/page06.html), a sound accompanies a flashing call indicator. [Metal Gear Solid 3](https://metalgear.konami.net/manual/mc1/mgs3/pc/en/page07.html) uses a white indicator for ordinary calls. For priority calls, the game shows a red indicator and opens the Codec automatically. |
| Radio sound | [Konami’s Xperia description](https://www.konami.com/mg/mgs5/tpp/jp/goods/item_xperia_j1.html) lists the Metal Gear Solid V radio call sound as a phone ringtone. The description lists two music tracks separately. |
| Artwork | [Yoji Shinkawa](https://www.konami.com/mg/archive/mgs2/art/second.html) describes leaving gaps in an illustration so the viewer can imagine the missing detail. He used photocopies to give ink a rough texture. |
| Opening titles | [Konami](https://www.konami.com/mg/archive/mgs2/english/topic/topic_index.html) credits Kyle Cooper for the opening movie. [Art of the Title](https://www.artofthetitle.com/title/metal-gear-solid-2-sons-of-liberty/) presents the sequence and identifies typography and montage as design elements. |

## YouTube motion and sound study

I reviewed the picture and sound together. Times are approximate and start at the beginning of each linked clip.

| Clip | Observation |
| --- | --- |
| [Radio call](https://www.youtube.com/watch?v=BaL2ZnuNihM) | During the first three seconds, two short groups of high pulses accompany the call indicator. A pause separates the groups. |
| [Game Over on a black background](https://www.youtube.com/watch?v=MS8OawQegYE&t=1s) | At 0:01, thin lines enter from several directions. A blue light moves to the right. The lines form the outlines of the letters behind the light. A high metallic sound fades as the light moves. |
| [End of the title drawing](https://www.youtube.com/watch?v=MS8OawQegYE&t=4s) | From 0:04 to 0:05, the last lines stop. A short musical phrase emphasizes the change. The choices appear below the title. A radio call follows. |
| [Original gameplay sequence](https://www.youtube.com/watch?v=37JEydAlN0s&t=106s) | Around 1:46 to 1:51, the scene goes dark as the lines form the title. The call continues after the choices appear. |
| [Metal Gear Solid 2 audio example](https://www.youtube.com/watch?v=2VHoS_C5Quc) | The image stays still. A bright noise changes into a lower sound. Short rhythmic notes follow. |

## Design decisions

The [field guide](ghosttrap-field-guide.md) describes the six investigation tools alongside Home, Capture, and Review. The default interface is [Trace View](../mockups/index.html#night/home). The [Tab5 display](tab5-spec.md) uses 1280 × 720 pixels in landscape mode and 720 × 1280 pixels in portrait mode.

| Design | Main display | Purpose |
| --- | --- | --- |
| Signal Scope | Green level history with a moving endpoint | See the size and duration of a change |
| Peak Dial | Amber arc with a white peak marker | Compare the present and highest levels |
| Field Meter | Large digits and a linear scale | Read the level from a distance |
| Trace View | Separate sound, vibration, motion, and radio traces | Find changes that occur at the same time |

Home puts **Arm all sensors** beside the measurements. Select **Until I stop** for an open-ended session. Select **Set timer** for a timed session. Use **Help** to highlight each item. Capture silences the speaker to avoid recording its own alerts.

The [display notes](ghosttrap-art.md) describe the graphs and camera grids. The [hardware review](ghosttrap-hardware.md) identifies the remaining work on the tablet.

## Current startup sequence

The new startup sequence uses the line collapse, light sweep, and original synthesized sound from the earlier connection test. The lines trace **Ghost Trap**. The owner line stays visible throughout the three seconds. Home opens automatically. Help replaces the two-part guide.

Press **B** in the browser to replay the animation with sound. The device plays the [PCM file](../firmware/src/hal/boot.pcm) at startup.

## Earlier prototype timing and sound

An earlier 33-second Trace View prototype walkthrough tested the initial cue timing below before `How to use`, `Delete`, and `GTC2` motion clips were added (see [ghosttrap-boot.mp4](ghosttrap-boot.mp4) for the current startup animation and sound).

| Time | Action |
| --- | --- |
| 00:00 | Open Home. Select Help to see the main control. |
| 00:03 | Set an eight-hour timer. |
| 00:06 | Arm the sensors. |
| 00:09 | Skip to the end of the simulated night. |
| 00:11 | Replay movement. Compare the trigger with a later grid. |
| 00:16 | Star a finding. Filter the list for changes on two or more sensors. |
| 00:19 | Read the two-part radio guide. |
| 00:26 | Run the signal loss test. |
| 00:32 | Reconnect. |

The [sound engine](../mockups/ghosttrap/sound.js) generates the audio locally. The [title animation](../mockups/ghosttrap/loss.js) draws original letter outlines. The review uses no game files.

| Event | Visual cue | Sound cue |
| --- | --- | --- |
| Tool selection | The active tool changes. | A short radio tone confirms the selection. |
| Radio call | The indicator pulses twice. At 1.08 s, the first caption appears beside the signal bars. | Two trills precede a burst of static. Each trill uses eight pulses. |
| Word scan | The frequency changes for about half a second. The selected word stays on the screen. | Filtered noise moves through the band. Two short tones mark the result. |
| Signal loss, 0 to 0.42 s | Horizontal lines collapse toward the center. | A low impact accompanies a short burst of noise. |
| Signal loss, 0.42 to 3.62 s | Lines form the letters of **Signal Lost**. A light follows the lines. | A metallic tone falls in pitch and moves from left to right. |
| Signal loss, 3.68 to 5.60 s | **Reconnect** and **Replay** appear. | Three synthesized brass chords mark the choices. A radio trill and a faint echo follow. |

Sound starts when you enable sound or play a saved test clip. During EVP recording and playback, the sound engine suppresses interface cues. With reduced motion, the title and controls appear immediately. Signal loss is a manual test. Reconnect returns to the selected screen.
