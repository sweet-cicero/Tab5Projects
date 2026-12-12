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

The [field manual](kid-coding-guide.md) describes six tools. Each concept supports the same tools and the same evidence. The [Tab5 display](tab5-spec.md) uses 1280 × 720 pixels in landscape mode. Portrait mode uses 720 × 1280 pixels. In portrait mode, all six tool buttons move below the controls.

| Concept | Main display | Interaction |
| --- | --- | --- |
| Radio Link | A green dial and a signal trace between two radio portraits | Change the frequency. Select **Scan word**. The operator responds as static covers the other portrait. Open **Word log** for the last four results. |
| Echo Radar | An amber radar sweep above an illustrative floor plan | Select a radio, sound, or vibration marker. The side panel shows the selected reading. The positions are simulated. |
| Field Kit | A light equipment sheet with an analog meter and a dark inventory list | Select a tool in the list. The selection moves with the tool. The primary reading stays separate from the controls. |
| Night Watch | A low-light camera view with controls near the edges | Select **Test spike**. Take a photo while the ghost is visible. Open **Evidence** to check the photo. |

The [Konami iDroid manual](https://www.konami.com/mg/mgs5/gz/webmanual/ps4/en/p0090.html) describes a map that stays visible during movement. Echo Radar applies that idea to signal selection. The floor plan represents a sample room. The firmware does not locate radio sources on a floor plan.

## Original timing and sound

The [19-second preview](ghosttrap-preview.mp4) shows Radio Link at 1280 × 720 pixels. The word scan starts at 0:00.8. The operator calls at 0:02.3. Signal loss starts at 0:12.2. The tablet reconnects at 0:18.

The [sound engine](../mockups/ghosttrap/sound.js) generates the audio locally. The [title animation](../mockups/ghosttrap/loss.js) draws custom letter outlines. The artwork, letter shapes, sound effects, and music use no game files.

| Event | Visual cue | Sound cue |
| --- | --- | --- |
| Tool selection | The active tool changes. | A short radio connection sound confirms the selection. |
| Radio call | The call indicator pulses twice. At 1.08 s, the operator appears. Select **Next** to read the second caption. | Two short trills precede a burst of static. Each trill uses eight pulses. Captions give the instructions. The operator has no recorded voice. |
| Word scan | The frequency changes for about half a second. The operator responds. The new word stays on the screen. | Filtered noise moves through the band. Two short tones mark the result. |
| Signal loss, 0 to 0.42 s | Horizontal lines collapse toward the center. | A low impact accompanies a short burst of noise. |
| Signal loss, 0.42 to 3.62 s | Lines form the letters of **Signal Lost**. A light follows the lines. | A metallic tone falls in pitch and moves from left to right. |
| Signal loss, 3.68 to 5.60 s | A thin horizontal light reveals **Reconnect** and **Replay**. | Three synthesized brass chords mark the choices. A radio trill and a faint echo follow. |

Sound starts only after you enable sound. During EVP capture or playback, the sound engine suppresses interface cues. With reduced motion, the title and controls appear immediately.

Signal loss is a manual preview. Reconnect returns to the selected tool. The preview preserves the evidence in the browser session.
