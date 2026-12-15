"""Structured kid-friendly manual content for Donnie's GhostTrap Field Handbook.

Written specifically for an 8-year-old explorer (Donnie — Donald Lloyd Massey III)
at a warm, exciting 2nd/3rd-grade reading level. Every button label, sensor rule,
file name, and behavior is cross-checked against the real M5Stack Tab5 GhostTrap
firmware (`firmware/src/ui/*.cpp`, `firmware/src/hal/*.cpp`) and offline computer
review tools (`mockups/dist/GhostTrap.html` and `tools/motion-viewer.html`).

Inline rich-text tokens (`**bold**` and `` `Button` ``) are formatted cleanly for
ReportLab's `PagePainter` in `docs/manual/build_manual.py`, with spaced dashes (` — `)
so every paragraph wraps smoothly even in narrow twin comparison cards.

Exported data structures for `docs/manual/build_manual.py`:
- MANUAL_META: Cover, dedication, branding, and startup overview.
- PARTS_OVERVIEW: Ordered 7-part chapter directory.
- DETECTIVE_METHOD_STEPS: 3-step kid scientific method cards.
- GOLDEN_RULES: The Ghost Detective's 4 Golden Rules.
- LORE_COMPENDIUM: 6 illustrated Ghost-Hunting Lore vs. Detective Science topics.
- HARDWARE_TOUR: 9 numbered M5Stack Tab5 hardware & port callouts.
- TRIPOD_SETUP: Step-by-step JOBY GorillaPod Custom 1K mounting guide.
- HUNT_ORIENTATIONS: Vertical Handheld Tricorder vs. Wide Stakeout Console modes.
- TOP_BAR_CONTROLS: Top-bar buttons including Padlock (Auto/Locked) & Moon (Green/Red).
- FIRST_PRACTICE_HUNT: No-card `1 min test` step-by-step walkthrough.
- REAL_STAKEOUT_GUIDE: Full microSD `Arm all sensors` hunt steps.
- OPTIONS_AND_LIMITS: `Options` switches, `Apply` memory rule, and `Alert limits` guide.
- SD_SPACE_GUIDE: Kid-friendly microSD memory card space rules.
- SCREEN_GUIDES: Complete button-by-button tours & `"Try This Right Now!"` tests for all 7 screens.
- PORT_A_WARNING: Optional future Port A one-sensor-at-a-time safety box (no splitter hubs, NOT Thermal2).
- PORT_A_UPGRADES: Detailed guide to built-in `Bench sim` plus optional future Port A add-ons (`U016`, `U172`, `U028`, `U134`, `U174` `ENV-IV`).
- REVIEW_GUIDE: Using `Review`, `2+ sensors`, `All readings`, `Timeline`, and `Star` bookmarks.
- MOTION_REPLAY_GUIDE: How the `-2 s` pre-roll Motion Trap works, `Trails/Camera/Grid`, and gap holds.
- DELETE_CLEANUP_GUIDE: Safe grown-up backup + `Delete finding` and `Delete hunt` steps.
- COMPUTER_REVIEW_GUIDE: 1-click Windows 11 & Linux SD card copy + `GhostTrap.html` & `motion-viewer.html`.
- COMPUTER_TROUBLESHOOTING: Quick kid & grown-up troubleshooting table.
- DETECTIVE_MISSIONS: 5 official step-by-step house missions.
- KID_GLOSSARY: Plain-English definitions of paranormal & sensor words.
- CASE_LOG_TEMPLATE: Printable back-page Official Ghost Detective Case Log fields.
- MANUAL_CONTENT: Master dictionary bundling every constant above in chapter order.
"""

from __future__ import annotations

from typing import Any, TypedDict


class ArtRef(TypedDict):
    sheet: str  # "visitors", "activities", or "sensors" in docs/guide/art/
    quadrant: int  # 0=top-left, 1=top-right, 2=bottom-left, 3=bottom-right
    caption: str


class GoldenRule(TypedDict):
    number: int
    title: str
    badge: str
    summary: str
    why_it_matters: str


class LoreTopic(TypedDict):
    number: int
    slug: str
    title: str
    subtitle: str
    art: ArtRef
    the_legend: str
    real_science: str
    how_ghosttrap_tests_it: str
    try_this_title: str
    try_this_steps: list[str]
    detective_tip: str


class HardwareCallout(TypedDict):
    pin: int
    name: str
    edge: str
    photo: str
    what_it_does: str
    kid_tip: str


class ScreenCallout(TypedDict):
    pin: int
    label: str
    button_or_zone: str
    explanation: str


class ButtonExplain(TypedDict):
    button: str
    what_happens: str


class ScreenGuide(TypedDict):
    order: int
    id: str
    tab_label: str
    short_tab_label: str
    title: str
    tagline: str
    primary_screen: str
    extra_screens: list[str]
    intro: str
    callouts: list[ScreenCallout]
    buttons: list[ButtonExplain]
    try_this_title: str
    try_this_steps: list[str]
    detective_tip: str


class PortASensor(TypedDict):
    model: str
    name: str
    tab_on_screen: str
    photo: str | None
    art: ArtRef | None
    what_it_senses: str
    capture_trigger: str
    how_to_test: list[str]
    watch_out: str


class Mission(TypedDict):
    number: int
    title: str
    codename: str
    gear_needed: str
    screen_used: str
    goal: str
    steps: list[str]
    clue_question: str
    detective_tip: str


class GlossaryItem(TypedDict):
    term: str
    pronunciation: str
    meaning: str


MANUAL_META: dict[str, Any] = {
    "brand": "Official DON-tech",
    "device": "M5Stack Tab5",
    "title": "GHOST TRAP",
    "handbook_title": "Donnie's GhostTrap Field Handbook",
    "subtitle": "The Official Ghost Detective Manual, Lore Compendium & Mission Guide",
    "prepared_for": "Donald Lloyd Massey III (Donnie)",
    "explorer_rank": "Lead Ghost Detective",
    "cover_question": "Who made that midnight knock?",
    "cover_hook": (
        "One table tap leaves **two real clues** at once: **Sound (dB)** AND **Vibration (mg)**! "
        "Your dual mics, shake sensor, motion camera, radio radar, power monitor, and headphone jack are **already built inside** — **zero extra parts** needed!"
    ),
    "boot_welcome": (
        "Press the square side power button once. "
        "Glowing lines sweep across the screen to trace **GHOST TRAP** with the **Ice Cut** chime, and `Home` opens with all built-in sensors ready — no extra add-ons needed!"
    ),
    "built_in_tablet_guide": (
        "Want a helper right on your tablet screen? Tap `How to use` on Home's top bar! "
        "It opens a 16-step `First hunt` guide, 12 `Ghost lore` stories, and 24 `Topics` lessons. "
        "You can also tap `Help` on any screen to learn every button."
    ),
    "honest_detective_motto": (
        "GhostTrap catches real changes in sound, shakes, light, and radio waves right out of the box (plus optional Port A add-ons later). "
        "No machine can prove a ghost was there — testing everyday suspects first makes unexplained clues twice as exciting!"
    ),
}


PARTS_OVERVIEW: list[dict[str, Any]] = [
    {
        "part": 1,
        "tab_title": "Lore & Rules",
        "title": "Welcome, Ghost Detective! & The Lore of Ghost Hunting",
        "summary": "All main sensors are built right in! Your 4 Golden Rules and 6 ghost legends tested out of the box.",
    },
    {
        "part": 2,
        "tab_title": "Gear & Tripod",
        "title": "Meet Your Built-In GhostTrap Gear & Tripod Setup",
        "summary": "Built-in mics, camera, silent headphone jack, optional Port A socket, and two ways to hold.",
    },
    {
        "part": 3,
        "tab_title": "First Hunt",
        "title": "Your First 1-Minute Practice Hunt & Real Room Stakeouts",
        "summary": "Zero extra parts needed! Run a 1-minute no-card test, then arm all built-in sensors with microSD.",
    },
    {
        "part": 4,
        "tab_title": "7 Tools & Optional Port A",
        "title": "All 7 Tools & Optional Port A Add-Ons",
        "summary": "Every button and a Day-1 test for Home, PKE, EVP, Music Box, Cam, RF, and optional Port A (Bench sim).",
    },
    {
        "part": 5,
        "tab_title": "Review & Replay",
        "title": "Reviewing Clues, Motion Replay & Cleaning Up Practice Findings",
        "summary": "Filter built-in clues by 2+ sensors, scrub the 2-second Motion Trap time machine, star clues, and clean up.",
    },
    {
        "part": 6,
        "tab_title": "PC Big Screen",
        "title": "Big-Screen Computer Review (Windows & Linux in 1 Click!)",
        "summary": "Copy your microSD card safely and open full hunts in one click with zero math.",
    },
    {
        "part": 7,
        "tab_title": "Missions & Log",
        "title": "5 Official Out-of-the-Box Missions, Kid Glossary & Case Log",
        "summary": "Five Day-1 house missions (no add-ons needed!), every ghost-hunting word explained, and your Case Log.",
    },
]


DETECTIVE_METHOD_STEPS: list[dict[str, str]] = [
    {
        "step": "1",
        "title": "Make a Smart Guess",
        "body": (
            "Suppose a shadow slides across the hall at 7:00 PM. "
            "Could it be a real visitor walking past, or a car headlight outside?"
        ),
    },
    {
        "step": "2",
        "title": "Watch and Listen Together",
        "body": (
            "Aim your steady GhostTrap before 7:00 PM. "
            "Real footsteps make **Sound** and **Vibration**. A headlight shadow is silent!"
        ),
    },
    {
        "step": "3",
        "title": "Test One Thing at a Time",
        "body": (
            "Wave a flashlight shadow, then walk past the doorway yourself. "
            "Compare your test clues with the 7:00 PM mystery clue!"
        ),
    },
]


GOLDEN_RULES: list[GoldenRule] = [
    {
        "number": 1,
        "title": "Permission First!",
        "badge": "RESPECT",
        "summary": (
            "Always ask **every person** in the house before you record sound, video, or photos."
        ),
        "why_it_matters": (
            "Great detectives respect everyone's privacy. If anyone says no, wait for later. "
            "Or open `Options` and turn all three media switches `OFF`!"
        ),
    },
    {
        "number": 2,
        "title": "Explore Safely with a Grown-Up!",
        "badge": "SAFETY",
        "summary": (
            "Team up with a grown-up partner and keep lamps on near stairs. "
            "Tuck USB power cords safely out of walkways."
        ),
        "why_it_matters": (
            "Never poke sensors near wall outlets, heaters, or dark staircases. "
            "Two detectives working together spot way more clues anyway!"
        ),
    },
    {
        "number": 3,
        "title": "Hold Super Still (Use Your Tripod)!",
        "badge": "STEADY",
        "summary": (
            "Set your Tab5 on a sturdy table or use your **JOBY GorillaPod 1K** tripod."
        ),
        "why_it_matters": (
            "Wobbly hands shake the tablet and slide the camera view. "
            "A rock-steady tablet only alerts when the room truly changes!"
        ),
    },
    {
        "number": 4,
        "title": "Check Ordinary Suspects First!",
        "badge": "SCIENCE",
        "summary": (
            "Test air vents, cooling pipes, pets, fans, and passing car headlights first."
        ),
        "why_it_matters": (
            "Rule out ordinary house tricks one by one. "
            "Any clue that **STILL** stays mysterious is extra cool!"
        ),
    },
]


LORE_COMPENDIUM: list[LoreTopic] = [
    {
        "number": 1,
        "slug": "apparitions-and-shadows",
        "title": "Apparitions & Hallway Shadows",
        "subtitle": "Corner-of-the-eye shapes vs. your 2-second time-machine camera",
        "art": {
            "sheet": "visitors",
            "quadrant": 1,
            "caption": "A glowing doorway visitor story vs. a hallway beam and camera test.",
        },
        "the_legend": (
            "Old stories tell of misty shapes called **apparitions** gliding down dark halls. "
            "People often spot a quick shadow darting past a doorway from the corner of one eye."
        ),
        "real_science": (
            "The outer edges of your eyes use fast night-vision helpers called **rod cells**. "
            "Rod cells spot tiny flickers right away, before you see clear shapes! "
            "A car headlight or tree branch shadow can look just like a darting figure."
        ),
        "how_ghosttrap_tests_it": (
            "Your Motion Trap works like a **2-second time machine**! "
            "Capture saves color video starting up to **2 seconds BEFORE** the motion trigger. "
            "It keeps recording until the room stays quiet for **2 full seconds**. "
            "In `Motion replay`, switch between `Trails` and `Camera` to see what really moved!"
        ),
        "try_this_title": "Try This! The Hand vs. Shadow Test (No Extra Parts Needed!)",
        "try_this_steps": [
            "Open built-in `Trap Cam` and tap `Motion glow` while aiming at a plain, lit wall.",
            "Wave your hand across the camera view and watch the bright cyan trail.",
            "Now step back and wave **ONLY** your hand's shadow across that same wall.",
            "Both leave trails! On `Home`, real footsteps also trigger built-in **Sound + Vibration** while shadows stay silent (an **optional** future `U172` Port A tripwire add-on only drops for solid objects too).",
        ],
        "detective_tip": (
            "Does a mystery shadow show up at 7:00 PM every night? "
            "Close the window curtains tomorrow evening and run the exact same hunt!"
        ),
    },
    {
        "number": 2,
        "slug": "cold-spots-and-energy",
        "title": "Cold Spots & Missing Energy",
        "subtitle": "Chilly air legends vs. sneaky drafts and invisible heat prints",
        "art": {
            "sheet": "visitors",
            "quadrant": 2,
            "caption": "Testing cold-spot stories with Bench sim or an optional thermal add-on.",
        },
        "the_legend": (
            "Classic ghost lore says an invisible spirit needs energy to knock or appear. "
            "Hunters believe it pulls heat out of the air, leaving an icy **cold spot**!"
        ),
        "real_science": (
            "Cold air is heavier than warm air, so chilly drafts sink near the floor. "
            "Cool breezes sneak under doors, around window glass, or out of vents. "
            "Warm hands and sleepy cats also leave invisible heat prints on chairs and books!"
        ),
        "how_ghosttrap_tests_it": (
            "Right out of the box, open `Port A`, tap `Bench sim`, and explore `Thermal sensor` to practice reading a **32 by 24 heat map**! "
            "If you add an **optional** `U016` Thermal Camera or **optional** `U028` Cold-Spot Pointer to `Port A` later, a **3 °C** jump marks a finding!"
        ),
        "try_this_title": "Try This! Tablet Warmth & Practice Heat Map (Zero Add-Ons Needed!)",
        "try_this_steps": [
            "Open built-in `RF & Drain` and check `Chip temperature` (C and F) while your Tab5 rests on a table.",
            "Now open `Port A` (leave the optional red socket empty!), tap `Bench sim`, and tap `Thermal sensor`.",
            "Tap `Test spike` to watch cool blue and warm gold patches shift on the **32 by 24** practice heat map!",
            "Tap `Overlay on` -> `Trap Cam` to preview thermal vision! (Optional future `U016` or `U028` Port A add-ons can test real book handprints later.)",
        ],
        "detective_tip": (
            "Don't mix up built-in `Chip temperature` on `RF & Drain` with room air! "
            "It measures the Tab5's busy computer chip inside its case — tap `Bench sim` OFF when done practicing."
        ),
    },
    {
        "number": 3,
        "slug": "knocks-and-music-boxes",
        "title": "Knocks, Footsteps & The Haunted Music Box",
        "subtitle": "1800s rapping legends & wind-up chimes vs. floor ripples in milli-g",
        "art": {
            "sheet": "visitors",
            "quadrant": 0,
            "caption": "One table knock makes both Sound and Vibration jump together!",
        },
        "the_legend": (
            "In the 1800s, spooky stories told of unseen visitors tapping coded knocks on walls. "
            "Today, ghost hunters leave wind-up **music boxes** inside quiet, empty rooms. "
            "They listen from down the hall to hear if footsteps chime the melody!"
        ),
        "real_science": (
            "Wooden floors and tables carry tiny shakes like ripples across a pond! "
            "Old floorboards and warm pipes also pop softly as they cool at night. "
            "Meanwhile, a loud clap in the air barely shakes a heavy table at all."
        ),
        "how_ghosttrap_tests_it": (
            "`Music Box` uses a motion chip that feels tiny shakes in **milli-g (mg)**. "
            "Pick `Light` (18 mg), `Medium` (45 mg), or `Heavy` (110 mg) and tap `Arm music box`. "
            "After a 3-second countdown, any shake past your line plays the haunted chime. "
            "It even snaps an automatic `EVID_*.BMP` photo!"
        ),
        "try_this_title": "Try This! Table Knock vs. Air Clap",
        "try_this_steps": [
            "Set your Tab5 on a table and watch `SOUND` and `VIBRATION` on `Home`.",
            "Tap the table gently once. Both **Sound (dB)** AND **Vibration (mg)** jump together!",
            "Now step back from the table and clap once in the air.",
            "Sound jumps high, while Vibration stays almost flat! That separates footsteps from air noises.",
        ],
        "detective_tip": (
            "Always tap the top-bar **padlock icon** to **Locked** BEFORE laying the Tab5 flat on a floor. "
            "That keeps the screen from spinning sideways!"
        ),
    },
    {
        "number": 4,
        "slug": "evp-and-pareidolia",
        "title": "EVP Whispers & Brain Pattern Tricks",
        "subtitle": "1950s mystery tape voices vs. pareidolia in fan static",
        "art": {
            "sheet": "activities",
            "quadrant": 3,
            "caption": "Two detectives writing down what they hear before comparing notes!",
        },
        "the_legend": (
            "In the 1950s, investigators recorded quiet rooms on spinning tape machines. "
            "During playback, some heard faint mystery whispers they never heard live! "
            "They called those sounds **Electronic Voice Phenomena**, or **EVP**."
        ),
        "real_science": (
            "Your brain loves finding familiar patterns — like spotting a dragon in fluffy clouds! "
            "When you hear fan static or rustling leaves, your brain turns whooshes into words. "
            "Scientists call that amazing brain trick **pareidolia**!"
        ),
        "how_ghosttrap_tests_it": (
            "`EVP Lab` paints every pitch on a live color **Sound Spectrum** waterfall. "
            "Its `Left` / `Right` dot points toward whichever microphone heard a sound louder! "
            "Record 5-second WAV clips and flip clips with `< Prev clip` and `Next clip >`. "
            "Then listen at `Play 1x`, `Play 0.5x` half-speed, or `Reverse`!"
        ),
        "try_this_title": "Try This! The Secret Two-Notebook Listening Test",
        "try_this_steps": [
            "Ask permission, plug in 3.5 mm headphones, and tap `Record 5 s` in `EVP Lab`.",
            "Stay super quiet while a fan hums softly across the room.",
            "Listen at `Play 1x` and `Play 0.5x`, then secretly write down any word you hear.",
            "Let your partner listen without hints. Did both notebooks match, or did **pareidolia** trick you?",
        ],
        "detective_tip": (
            "A word you only hear in `Reverse` usually comes from normal sounds played backward!"
        ),
    },
    {
        "number": 5,
        "slug": "emf-radio-and-battery-drain",
        "title": "K-II Meters, Radio Waves & Battery-Drain Legends",
        "subtitle": "5-light magnetic spikes, bouncing Wi-Fi waves, and hungry batteries",
        "art": {
            "sheet": "visitors",
            "quadrant": 3,
            "caption": "Invisible 2.4 GHz Wi-Fi radio ripples changing near a router.",
        },
        "the_legend": (
            "TV ghost hunters wave 5-light **K-II meters** watching for red magnetic spikes. "
            "Stories also claim a spirit can disturb radio waves or drain fresh batteries flat!"
        ),
        "real_science": (
            "Speakers, spinning fan motors, and magnets create real invisible magnetic fields! "
            "And human bodies are mostly water, so walking past a router bounces **2.4 GHz Wi-Fi** waves. "
            "What really drains batteries fast? Cold rooms, bright screens, and busy radio scans!"
        ),
        "how_ghosttrap_tests_it": (
            "Built-in `PKE Meter` lights all **5 K-II bars** with Geiger clicks using your 4 built-in sensors! "
            "Built-in `RF & Drain` tracks Wi-Fi shifts (dB) beside `Power drain` (mW), while `Port A` offers `Bench sim` or an **optional** future `U134` EMF add-on."
        ),
        "try_this_title": "Try This! See What Really Uses Battery Power",
        "try_this_steps": [
            "Open `RF & Drain` and check `Power drain` in milliwatts (mW) while resting still.",
            "Tap `Rescan 2.4 GHz`, then tap `Lock baseline` once Wi-Fi appears.",
            "Watch the `Power drain` graph jump — the radio scan uses extra power all by itself!",
            "Tap the top-bar **Moon icon** for Red night mode and watch screen power drop!",
        ],
        "detective_tip": (
            "Preview `EMF meter` anytime with `Port A` -> `Bench sim`! "
            "If you get an **optional** `U134` Port A EMF add-on later, tap `Zero magnetic field` and test near a **speaker, running fan, or fridge magnet** (never by twisting in empty air)."
        ),
    },
    {
        "number": 6,
        "slug": "orbs-stone-tape-and-multi-sensor",
        "title": "Camera 'Orbs', Repeat-Hour Legends & Multi-Sensor Proof",
        "subtitle": "Dust circles, 7:00 PM house timers, and the 2+ sensors rule",
        "art": {
            "sheet": "activities",
            "quadrant": 2,
            "caption": "A steady tripod stakeout waiting to catch two sensors firing together!",
        },
        "the_legend": (
            "Flash photos in old rooms sometimes show floating glowing circles called **orbs**. "
            "And the **Stone-Tape** legend wonders if old walls replay footsteps at the same hour nightly!"
        ),
        "real_science": (
            "A tiny speck of dust right near the camera lens sits too close to focus. "
            "Lamp light makes that out-of-focus dust glow like a round orb! "
            "And sounds that repeat at 7:00 PM sharp often match furnace timers or streetlamps."
        ),
        "how_ghosttrap_tests_it": (
            "One lone sensor can be fooled by dust, a cooling pipe, or car lights. "
            "Your Tab5 watches **4 built-in sensors** every second right out of the box (plus an **optional** `Port A` add-on later)! "
            "Tap `2+ sensors` in `Review` to spot double-sensor clues."
        ),
        "try_this_title": "Try This! Build a 2-Sensor Coincidence Clue",
        "try_this_steps": [
            "Start a 1-minute hunt on `Home` (`1 min test` or `ARM ALL SENSORS`).",
            "Stay quiet for 10 seconds, then clap once **RIGHT IN FRONT** of the camera!",
            "When `Review` opens, tap the `2+ sensors` filter button at the top.",
            "Your clap appears because **Sound** AND **Motion** fired in the exact same second!",
        ],
        "detective_tip": (
            "One sensor jumping is a hint. **Two or more sensors** jumping together is a Ghost Detective's best clue!"
        ),
    },
]


HARDWARE_TOUR: list[HardwareCallout] = [
    {
        "pin": 1,
        "name": "Front Night-Watch Camera Lens",
        "edge": "Front bezel (right side in wide view, top center in tall view)",
        "photo": "C145_02.webp",
        "what_it_does": (
            "Watches **24 by 14** picture zones for movement and records 15 fps color motion clips. "
            "Also snaps crisp **640 by 360** color BMP photos."
        ),
        "kid_tip": "Keep fingers off the lens and leave a lamp on — the camera needs room light to see!",
    },
    {
        "pin": 2,
        "name": "Dual EVP Microphones (Left & Right)",
        "edge": "Front and top edge",
        "photo": "C145_02.webp",
        "what_it_does": (
            "Two tiny digital ears measure sound rises in **decibels (dB)** and record 5-second WAV clips. "
            "They also point EVP Lab's `Left` / `Right` whisper compass toward the louder side!"
        ),
        "kid_tip": "Keep your thumbs clear of the tiny mic holes when holding the tablet tall!",
    },
    {
        "pin": 3,
        "name": "Square Power / Reset Button",
        "edge": "Side port edge",
        "photo": "C145_10.webp",
        "what_it_does": (
            "Press once to turn on your GhostTrap and watch the 3-second **Ice Cut** startup title. "
            "Ask a grown-up to double-press when powering off."
        ),
        "kid_tip": "Always power off before sliding out the microSD card after a hunt!",
    },
    {
        "pin": 4,
        "name": "USB-A & USB-C Power Ports",
        "edge": "Side port edge",
        "photo": "C145_10.webp",
        "what_it_does": (
            "**USB-C** charges the battery and keeps your Tab5 powered during long overnight stakeouts."
        ),
        "kid_tip": "Ask a grown-up to connect USB-C power for long hunts and tuck the cord safely away.",
    },
    {
        "pin": 5,
        "name": "3.5 mm Silent Headphone Jack (HEADSET)",
        "edge": "Side port edge (beside optional red Port A)",
        "photo": "C145_10.webp",
        "what_it_does": (
            "Plugging in wired 3.5 mm headphones **AUTOMATICALLY mutes** the built-in speaker! "
            "It also unlocks `Headphone boost off` / `Headphone boost on` inside `EVP Lab`."
        ),
        "kid_tip": "Great for silent night sweeps with Geiger clicks in your ears!",
    },
    {
        "pin": 6,
        "name": "Optional Port A Socket (PORT.A)",
        "edge": "Side port edge (bright red 4-pin socket)",
        "photo": "C145_10.webp",
        "what_it_does": (
            "**Leave empty at first!** Socket (`G53`/`G54`) for **ONE** optional future add-on sensor at a time."
        ),
        "kid_tip": "Not needed to hunt! Power OFF before plugging in; no splitter hubs, never `Thermal2`.",
    },
    {
        "pin": 7,
        "name": "MicroSD Memory Card Slot",
        "edge": "Bottom tripod edge (narrow black slot)",
        "photo": "C145_11.webp",
        "what_it_does": (
            "Holds a FAT32 or exFAT microSD card to store up to 64 eight-hour hunts under `GT/`. "
            "Also stores root `EVP_*.WAV` clips and `EVID_*.BMP` snapshots."
        ),
        "kid_tip": (
            "GhostTrap never erases your card! Reinsert a card while on? Open `Review` and tap `Refresh`."
        ),
    },
    {
        "pin": 8,
        "name": "Brass 1/4-20 Tripod Socket",
        "edge": "Bottom center edge (round gold metal threads)",
        "photo": "C145_11.webp",
        "what_it_does": (
            "Screws onto your **JOBY GorillaPod Custom 1K** tripod for rock-steady camera and shake tests."
        ),
        "kid_tip": "Ask a grown-up to hold the tablet safely while turning the tripod screw!",
    },
    {
        "pin": 9,
        "name": "Built-In 1 W Speaker",
        "edge": "Bottom right grille holes",
        "photo": "C145_11.webp",
        "what_it_does": (
            "Plays startup music, Geiger clicks, Music Box chimes, and saved voice clips. "
            "Stays **100% silent** during Capture so it never triggers its own microphones!"
        ),
        "kid_tip": "Silent Capture means your GhostTrap never scares itself with a beep!",
    },
]


TRIPOD_SETUP: dict[str, Any] = {
    "title": "Mounting Your JOBY GorillaPod Custom 1K Tripod",
    "model_note": "Black bendy legs with bright blue rubber feet and a 1/4-20 ball-head screw.",
    "photos": ["joby.jpg", "C145_07.webp", "C145_02.webp"],
    "steps": [
        "Turn the Tab5 off first. Spread all **three blue tripod feet** wide on a low, sturdy table.",
        "Find the round gold **brass socket** on the bottom edge beside the narrow microSD slot.",
        "Have a grown-up hold the Tab5 while turning the screw wheel gently by hand. Never force a crooked screw!",
        "Aim the camera lens, tighten the side ball-head knob snug, and check `Trap Cam` -> `Live view`.",
    ],
    "safety_caution": (
        "Keep one hand under the tablet until all three blue feet sit flat and steady. "
        "Leave extra slack in any USB charging or optional `Port A` add-on cable so cords never pull the tripod!"
    ),
}


HUNT_ORIENTATIONS: list[dict[str, Any]] = [
    {
        "mode_name": "Tall Handheld PKE Tricorder",
        "resolution": "720 by 1280 Portrait",
        "screen_image": "fw_pke_portrait.png",
        "companion_screen": "fw_home_portrait.png",
        "best_for": "Walking sweeps with built-in `PKE Meter`, `EVP Lab`, `RF & Drain`, or all 3 optional `Port A` `Bench sim` panels stacked!",
        "how_it_works": (
            "Turn your Tab5 upright like a sci-fi tricorder! `Home` keeps its tool row below the top bar, "
            "while `PKE` and the other 5 live tools move all 7 buttons (`HOME` .. optional `PORT A`) to a **bottom thumb dock**."
        ),
    },
    {
        "mode_name": "Wide Tripod & Table Stakeout Console",
        "resolution": "1280 by 720 Landscape",
        "screen_image": "fw_home_landscape.png",
        "companion_screen": "fw_music_box.png",
        "best_for": "Doorway stakeouts on your JOBY tripod, `Trap Cam` watching, and flat floor `Music Box` traps!",
        "how_it_works": (
            "Turn your Tab5 wide! Live sensor graphs fill the left side and big controls sit on the right. "
            "It even flips 180 degrees upside-down if a charging cable fits better on top!"
        ),
    },
]


TOP_BAR_CONTROLS: list[dict[str, str]] = [
    {
        "control": "How to use",
        "icon_look": "Glowing cyan pill button on Home's top bar",
        "what_it_does": (
            "Opens the 16-step `First hunt` tutorial! Tap `Ghost lore` for 12 story tests or `Topics` for 24 lessons."
        ),
    },
    {
        "control": "Review (with hunt count)",
        "icon_look": "Folder icon + REVIEW 02",
        "what_it_does": (
            "Opens your saved microSD hunt library (up to 64 eight-hour sessions) anytime."
        ),
    },
    {
        "control": "Help",
        "icon_look": "Question-mark circle + HELP",
        "what_it_does": (
            "Explains the exact screen or popup window open right now. Tap `Help` again to close it."
        ),
    },
    {
        "control": "Night-Watch Mode (Green / Red Colors)",
        "icon_look": "Crescent Moon icon",
        "what_it_does": (
            "Switches between daytime emerald-cyan colors and dim **Red Night-Watch** mode for dark rooms!"
        ),
    },
    {
        "control": "Rotation Lock (Auto / Locked)",
        "icon_look": "Padlock icon (white = Auto, amber = Locked)",
        "what_it_does": (
            "Freezes screen rotation! **ALWAYS** tap the padlock to **Locked** BEFORE laying the Tab5 flat on a floor or step!"
        ),
    },
]


FIRST_PRACTICE_HUNT: dict[str, Any] = {
    "title": "Your First 1-Minute Practice Hunt (No Card Needed!)",
    "subtitle": "Try a real wave-and-knock mystery right in temporary memory!",
    "intro": (
        "All your main sensors are **already built inside** — you need **zero extra add-ons** and not even a microSD card to start! "
        "With an empty card slot, `Home` shows `1 min test` (**Memory only**) to run a real 60-second hunt right away."
    ),
    "steps": [
        "Pick a well-lit room with a grown-up or friend. Ask everyone's permission first!",
        "Set your Tab5 wide on a steady table aimed at a wall. Check `Trap Cam` -> `Live view`, then tap `HOME`.",
        "Tap `1 min test` at the bottom right of `Home`. (Have a card in? Set a 1-minute timer and tap `ARM ALL SENSORS` instead!)",
        "Hands off! Stay super quiet for **10 seconds** so GhostTrap learns the room's normal calm levels.",
        "At **00:00:50** left, wave your hand once across the camera view, then freeze still!",
        "At **00:00:30** left, keep your hand OUT of camera view and tap the table once.",
        "Let the timer reach zero (or tap `END TEST` early). `Review` opens automatically!",
        "Open `Motion replay` on your wave! Then tap `Findings` -> `2+ sensors` to see your knock on **Sound** AND **Vibration**!",
    ],
    "detective_tip": (
        "`1 min test` lives in temporary memory only and vanishes when you leave `Review`. "
        "Insert a microSD card and tap `ARM ALL SENSORS` whenever you want to save files!"
    ),
}


REAL_STAKEOUT_GUIDE: dict[str, Any] = {
    "title": "Running a Real MicroSD Room Stakeout",
    "subtitle": "Save built-in motion video, photos, 5-second audio & logs (no optional Port A add-ons needed)!",
    "steps": [
        "Turn the Tab5 off. Ask a grown-up to click a FAT32 or exFAT microSD card into the slot, then power on.",
        "Look for green `Card ready` on `Home`. (See `Check card` or `Check SD`? Tap `REVIEW` -> `Refresh`, then return to `HOME`!)",
        "Mount the Tab5 steady on your JOBY tripod in a lit room. Ask everyone before recording!",
        "Pick `Until I stop` for an open hunt, OR tap `Set timer`. Choose a preset or set 1 min to 24 hours, then tap `Use timer`.",
        "Tap `Options`, check your three media switches (`Save motion frames`, `Save photos`, `Save sound clips`), and tap `Apply`.",
        "Tap `ARM ALL SENSORS` and step back quietly! GhostTrap skips the first **3 seconds** while your steps fade.",
        "The speaker stays **100% silent**, and the screen dims after **30 seconds** while logging continues! Tap once anytime to wake the screen.",
        "Let the timer finish or tap `STOP AND SAVE`. Wait for `Review` to open before touching the card!",
    ],
    "wait_time_note": (
        "GhostTrap waits **8 seconds** between findings by default so one knock doesn't make duplicate rows. "
        "Every single second of sensor numbers is still recorded in `All readings`!"
    ),
}


OPTIONS_AND_LIMITS: dict[str, Any] = {
    "options_modal": {
        "screen_image": "fw_options_modal.png",
        "title": "Capture Options (Remembered Across Restarts!)",
        "intro": (
            "Tap `Options` on `Home` to open **CAPTURE OPTIONS**. All three switches start `ON`. "
            "Tap `Apply` to store your choices inside permanent memory. "
            "Your Tab5 remembers them across hunts, card swaps, and restarts! Tap `Cancel` to discard edits."
        ),
        "switches": [
            {
                "name": "Save motion frames",
                "default": "ON",
                "what_it_saves": (
                    "Saves 15 fps color video (`.RGB`) from **2 seconds before** motion until **2 quiet seconds** after. "
                    "Also saves a 4-second `.GRD` trail grid."
                ),
            },
            {
                "name": "Save photos",
                "default": "ON",
                "what_it_saves": (
                    "Saves one crisp **640 by 360** color still picture (`.BMP`) at the strongest moment of a finding."
                ),
            },
            {
                "name": "Save sound clips",
                "default": "ON",
                "what_it_saves": (
                    "Saves up to **5 seconds** of 16 kHz room audio (`.WAV`) so you can tap `Play sound` in `Review`."
                ),
            },
        ],
        "privacy_mode_tip": (
            "Want a numbers-only hunt with zero photos or voice clips? Turn all three switches `OFF` and tap `Apply`! "
            "GhostTrap still logs all sensor numbers and 4-second `.GRD` motion grids."
        ),
    },
    "alert_limits_modal": {
        "screen_image": "fw_alert_limits.png",
        "title": "Tuning Alert Limits (Catch Tiptoes or Quiet a Noisy Fan!)",
        "intro": (
            "Tap `Alert limits` on `Home` to choose how big a jump starts a finding. "
            "Getting too many alerts from a fan? Tap `+` on that row! "
            "Want to catch tinier tiptoes? Tap `-`! Tap `Defaults` to reset, and tap `Apply` to save."
        ),
        "rows": [
            {
                "name": "Sound",
                "default": "15 dB",
                "range": "5 to 40 dB",
                "meaning": "How many decibels louder than normal quiet room hum a sound must rise.",
            },
            {
                "name": "Vibration",
                "default": "45 mg",
                "range": "5 to 500 mg",
                "meaning": "How hard the table or floor must shake in milli-g.",
            },
            {
                "name": "Motion",
                "default": "10 %",
                "range": "1 to 80 %",
                "meaning": "What percent of the camera's 24 by 14 zones must change at once.",
            },
            {
                "name": "Radio",
                "default": "6 dB",
                "range": "1 to 40 dB",
                "meaning": "How much nearby Wi-Fi or Bluetooth strength must shift up or down.",
            },
            {
                "name": "Wait time",
                "default": "8 s",
                "range": "8 to 120 s",
                "meaning": "Shortest pause in seconds between two separate finding badges.",
            },
        ],
    },
}


SD_SPACE_GUIDE: dict[str, Any] = {
    "title": "How Much Fits on Your MicroSD Card?",
    "summary": (
        "One minute of non-stop color motion video uses about **26 MB**. Quiet minutes use tiny text rows! "
        "Every **8 hours**, GhostTrap starts a fresh numbered hunt folder (`GT/00000001`, up to 64 hunts in `Review`)."
    ),
    "smart_space_rules": [
        "**11 MiB or more free**: Color motion clips, grids, photos, sound clips, and readings all save!",
        "**Under 11 MiB free**: Color frames pause while 4-second `.GRD` grids, photos, and sound clips keep saving.",
        "**Under 9 MiB free**: Home shows `Low space. Saving readings only.` so your sensor log continues safely!",
        "**Under 8 MiB free**: Back up old hunts to a computer with a grown-up before starting a new hunt.",
    ],
}


SCREEN_GUIDES: list[ScreenGuide] = [
    {
        "order": 1,
        "id": "home",
        "tab_label": "HOME",
        "short_tab_label": "HOME",
        "title": "Screen 1: Home (Trace View Mission Control)",
        "tagline": "Watch your 4 built-in 8-second sensor lines at once and arm your whole room trap!",
        "primary_screen": "fw_home_landscape.png",
        "extra_screens": ["fw_home_portrait.png", "fw_options_modal.png", "fw_alert_limits.png", "fw_guide_lesson.png"],
        "intro": (
            "`Home` is your Ghost Detective headquarters — **100% ready out of the box** with four built-in sensors! "
            "`SIGNAL ACTIVITY` scrolls **8 seconds** of **Sound (dB)**, **Vibration (mg)**, **Motion (%)**, and **Radio (dB)**. "
            "`Motion` shows `On arm` while idle, and an **optional** `Port A` badge only appears if you plug in an optional add-on later."
        ),
        "callouts": [
            {"pin": 1, "label": "Top Bar & How to use", "button_or_zone": "How to use / REVIEW / HELP / Moon / Padlock", "explanation": "Open built-in lessons, saved hunts, screen help, Red night mode, or Rotation Lock."},
            {"pin": 2, "label": "7 Tool Tabs", "button_or_zone": "HOME .. PORT A", "explanation": "6 built-in labs + optional Port A (drops to a bottom dock inside tools!)."},
            {"pin": 3, "label": "4 Built-In 8-Second Traces", "button_or_zone": "SOUND / VIBRATION / MOTION / RADIO", "explanation": "All 4 built-in sensors scroll left. Spot jumps at the exact same second!"},
            {"pin": 4, "label": "Timer & Settings", "button_or_zone": "Until I stop / Set timer / Options / Alert limits", "explanation": "Set hunt length, pick saved media switches, and tune trigger sizes."},
            {"pin": 5, "label": "Main Arm Button", "button_or_zone": "ARM ALL SENSORS", "explanation": "Starts silent room logging (changes to STOP AND SAVE while capturing)."},
            {"pin": 6, "label": "Quick Practice / Latest Hunt", "button_or_zone": "1 min test / Last capture", "explanation": "Runs a 1-minute memory test without a card, or opens your newest card hunt."},
        ],
        "buttons": [
            {"button": "Until I stop / Set timer", "what_happens": "Watch continuously (new folder every 8 hours) or set a timer from 1 minute to 24 hours."},
            {"button": "Options -> Apply", "what_happens": "Turn `Save motion frames`, `Save photos`, and `Save sound clips` ON or OFF — remembered after restarts!"},
            {"button": "Alert limits -> Apply", "what_happens": "Tap `-` or `+` on Sound, Vibration, Motion, Radio, and Wait time, or tap `Defaults`."},
            {"button": "ARM ALL SENSORS / STOP AND SAVE", "what_happens": "Arms silent logging (dims after 30 s; tap once to wake) and opens `Review` when stopped."},
            {"button": "1 min test / Last capture", "what_happens": "Practices in memory without a card, or opens your latest saved hunt."},
        ],
        "try_this_title": "Try This Right Now! Read the 8-Second Time Strip",
        "try_this_steps": [
            "Rest your Tab5 on a table on `Home`. Watch green `SOUND` and gold `VIBRATION` scroll left.",
            "Whisper 'boo!' from two feet away — only the green `SOUND` line bumps up.",
            "Tap two fingers on the table — watch **BOTH** `SOUND` and `VIBRATION` spike together!",
        ],
        "detective_tip": (
            "Check the bottom strip below the graphs! It shows live power (mW), chip warmth (C), "
            "Wi-Fi / BLE counts, and microSD card health."
        ),
    },
    {
        "order": 2,
        "id": "pke",
        "tab_label": "PKE METER",
        "short_tab_label": "PKE",
        "title": "Screen 2: PKE Meter (Tricorder & 5-Bar K-II Sweeper)",
        "tagline": "Combine your 4 built-in sensors into one 0–100 detective score with Geiger clicks!",
        "primary_screen": "fw_pke_landscape.png",
        "extra_screens": ["fw_pke_portrait.png"],
        "intro": (
            "In ghost stories, **PKE** means Psychokinetic Energy — invisible energy that moves objects! "
            "Right out of the box, `PKE Meter` blends your **4 built-in sensors** (plus **optional** `Port A` EMF if added later) "
            "into one **0–100** `SIGNAL LEVEL` and a 5-bar **K-II** color gauge!"
        ),
        "callouts": [
            {"pin": 1, "label": "4 Built-In Sensor Rows", "button_or_zone": "SOUND / VIBRATION / MOTION / RADIO", "explanation": "Live 8-second mini-graphs. Tap ANY row to jump straight to that built-in lab!"},
            {"pin": 2, "label": "0–100 Score & Peak", "button_or_zone": "SIGNAL LEVEL & Peak", "explanation": "Current change score plus the highest real Peak since you tapped Zero."},
            {"pin": 3, "label": "5-Bar K-II Indicator", "button_or_zone": "Green -> Lime -> Yellow -> Orange -> Red", "explanation": "Lights up more colored bars as room changes climb higher!"},
            {"pin": 4, "label": "Sweep Controls", "button_or_zone": "Hold / Zero / Test spike / Geiger off-on", "explanation": "Freeze readings, re-zero baselines, test the meter, or turn on Geiger clicks."},
            {"pin": 5, "label": "Optional Port A Box", "button_or_zone": "Optional Port A", "explanation": "Stays empty out of the box! Tap to try Bench sim (or optional U134 EMF later)."},
        ],
        "buttons": [
            {"button": "Zero", "what_happens": "Sets fresh quiet baselines across built-in sensors (and optional Port A EMF) and clears `Peak` to 0."},
            {"button": "Hold / Resume", "what_happens": "Freezes the score and graphs so you can show your partner, then resumes sweeping."},
            {"button": "Geiger off / Geiger on", "what_happens": "Plays crisp clicks that speed up faster and faster as the K-II bar climbs!"},
            {"button": "Test spike", "what_happens": "Fires a 3.5-second practice burst (marked `Test signal`) without changing your real `Peak`."},
        ],
        "try_this_title": "Try This Right Now! Stealth Headphone Tricorder Sweep",
        "try_this_steps": [
            "Turn your Tab5 tall into **Portrait Tricorder** mode and plug in wired 3.5 mm headphones.",
            "Stand still in a quiet spot, tap `Zero`, and switch `Geiger off` to `Geiger on`.",
            "Walk near a humming fridge or speaker, tap `Hold` on a spike, and see which row jumped!",
        ],
        "detective_tip": (
            "A PKE score of 75 is **NOT** a '75% ghost chance'! "
            "Look at the four sensor rows to see which real change raised the score."
        ),
    },
    {
        "order": 3,
        "id": "evp",
        "tab_label": "EVP LAB",
        "short_tab_label": "EVP",
        "title": "Screen 3: EVP Lab (Waterfall Spectrogram & Reverse Voice Lab)",
        "tagline": "See sound pitches in color, spot which side whispered, and replay at 0.5x or Reverse!",
        "primary_screen": "fw_evp_lab.png",
        "extra_screens": [],
        "intro": (
            "`EVP Lab` paints sound waves as a scrolling color waterfall! Low rumbles draw near the bottom, "
            "high whistles draw near the top, and louder sounds glow brighter. "
            "Below it, the `Left` / `Right` dot slides toward whichever microphone heard the sound louder!"
        ),
        "callouts": [
            {"pin": 1, "label": "Sound Spectrum Waterfall", "button_or_zone": "SOUND SPECTRUM (0 - 8 kHz)", "explanation": "Scrolling pitch map with high tones at the top and soft-to-loud glow."},
            {"pin": 2, "label": "Left / Right Whisper Compass", "button_or_zone": "Left <---o---> Right", "explanation": "Uses both microphones to point toward the louder side of the tablet!"},
            {"pin": 3, "label": "Clip Box & Saved Counter", "button_or_zone": "EVP RECORDER / Clip X / Y", "explanation": "Shows recording progress and your active /sdcard/EVP_*.WAV filename."},
            {"pin": 4, "label": "Saved Clip Browser", "button_or_zone": "< Prev clip / Next clip >", "explanation": "Browse and reload every saved EVP_*.WAV clip right from your microSD card!"},
            {"pin": 5, "label": "Record & 3 Playback Modes", "button_or_zone": "Record 5 s / Play 1x / Play 0.5x / Reverse", "explanation": "Record a 5-second clip (or tap Stop) and play it normal, half-speed, or backward!"},
            {"pin": 6, "label": "Headphone Volume Boost", "button_or_zone": "Headphone boost off / Headphone boost on", "explanation": "Unlocks extra playback volume as soon as 3.5 mm headphones plug in!"},
        ],
        "buttons": [
            {"button": "Record 5 s / Stop", "what_happens": "Records 5 seconds of audio and saves `/sdcard/EVP_*.WAV` at the top of your card."},
            {"button": "< Prev clip / Next clip >", "what_happens": "Selects any older saved `EVP_*.WAV` clip on the card so you can replay it anytime!"},
            {"button": "Play 1x / Play 0.5x / Reverse", "what_happens": "Plays the clip at normal speed, slow-motion half-speed, or backward."},
            {"button": "Headphone boost off / on", "what_happens": "Shows `Plug in headphones for boost` until headphones plug in and mute the speaker!"},
        ],
        "try_this_title": "Try This Right Now! Whistle High, Hum Low & Whisper Left",
        "try_this_steps": [
            "Open `EVP Lab`. Hum a low note, then whistle high — watch marks jump to the top!",
            "Snap fingers on the left side, then the right side, to slide the `Left` / `Right` dot!",
            "Ask permission, tap `Record 5 s`, say your detective name, and try `Play 0.5x` and `Reverse`!",
        ],
        "detective_tip": (
            "No card inserted? `EVP Lab` holds `Clip in memory only` so you can still test all three speeds!"
        ),
    },
    {
        "order": 4,
        "id": "music",
        "tab_label": "MUSIC BOX",
        "short_tab_label": "BOX",
        "title": "Screen 4: Music Box (Haunted Footstep Seismograph)",
        "tagline": "Set a floor vibration trap that rings an eerie chime and snaps a photo on a tiptoe!",
        "primary_screen": "fw_music_box.png",
        "extra_screens": [],
        "intro": (
            "Inspired by classic ghost-hunting music boxes, this tool turns your Tab5 into a floor seismograph! "
            "It graphs tiny shakes from **0 to 150 mg** and tracks `Now`, `Peak`, and `Triggers`."
        ),
        "callouts": [
            {"pin": 1, "label": "Live Seismograph Plot", "button_or_zone": "VIBRATION (0 - 150 mg)", "explanation": "Scrolling amber shake wave with a dashed cyan trigger line."},
            {"pin": 2, "label": "Shake Scoreboard", "button_or_zone": "Now / Peak / Triggers", "explanation": "Live shake in mg, highest Peak held until reset, and total chime triggers."},
            {"pin": 3, "label": "3 Sensitivity Cards", "button_or_zone": "Light (18 mg) / Medium (45 mg) / Heavy (110 mg)", "explanation": "Pick Light for tiptoes, Medium for table taps, or Heavy for big bumps."},
            {"pin": 4, "label": "3-Second Armed Trap", "button_or_zone": "Arm music box / Disarm", "explanation": "Counts down 3..2..1 seconds after your tap, then guards the surface!"},
            {"pin": 5, "label": "Chime & Peak Helpers", "button_or_zone": "Test chime / Reset peak", "explanation": "Play the spooky melody anytime, or clear Peak and Triggers to zero."},
        ],
        "buttons": [
            {"button": "Light / Medium / Heavy", "what_happens": "Moves the dashed trigger line to **18 mg** (`Light`), **45 mg** (`Medium`), or **110 mg** (`Heavy`)."},
            {"button": "Arm music box / Cancel / Disarm", "what_happens": "Waits 3 seconds, then rings the haunted chime and snaps `/sdcard/EVID_*.BMP` on a shake!"},
            {"button": "Test chime", "what_happens": "Plays the Haunted Music Box melody right away for fun."},
            {"button": "Reset peak", "what_happens": "Resets the held `Peak` mg value and `Triggers` count back to 0."},
        ],
        "try_this_title": "Try This Right Now! The Tiptoe Sneak Test",
        "try_this_steps": [
            "Ask permission first! Place the Tab5 on a table and tap the top-bar **padlock** to lock rotation.",
            "Open `Music Box`, tap `Light` (18 mg), and tap `Arm music box`.",
            "Wait 3 seconds until it says `Armed`, then tap the table softly to ring the haunted chime!",
            "Tap `Disarm`, then open `Trap Cam` to inspect your automatic snapshot thumbnail!",
        ],
        "detective_tip": (
            "Does a rumbling fridge set off `Light` (18 mg)? Switch to `Medium` (45 mg) and tap `Reset peak`!"
        ),
    },
    {
        "order": 5,
        "id": "camera",
        "tab_label": "TRAP CAM",
        "short_tab_label": "CAM",
        "title": "Screen 5: Trap Cam (5 Vision Modes & Motion Photo Trap)",
        "tagline": "Spot movement in neon trails, arm a 20% photo trap, and tap thumbnails full-screen!",
        "primary_screen": "fw_trap_cam.png",
        "extra_screens": ["fw_trap_cam_preview.png"],
        "intro": (
            "`Trap Cam` gives you a live **640 by 360** camera view with five detective vision modes! "
            "Watch the `Motion %` bar, snap instant photos, or arm the automatic **20% motion trap**. "
            "Then tap any of the four bottom photo thumbnails to zoom in full-screen!"
        ),
        "callouts": [
            {"pin": 1, "label": "Live Viewfinder", "button_or_zone": "Live camera (640 by 360)", "explanation": "Corner brackets turn amber at 20% motion and flash white when taking a photo!"},
            {"pin": 2, "label": "Motion Bar & 20% Mark", "button_or_zone": "Motion % / Armed at 20%", "explanation": "Live movement bar with an amber line marking the 20% auto-photo trigger."},
            {"pin": 3, "label": "5 Vision Filter Pills", "button_or_zone": "Motion glow / Motion only / Red night / Thermal / Live view", "explanation": "Switch between all five detective camera filters (01 / 05 to 05 / 05)."},
            {"pin": 4, "label": "Shutter & Auto-Trap", "button_or_zone": "Take photo / Arm trap (Disarm)", "explanation": "Snap one photo now, or automatically snap photos whenever motion reaches 20%!"},
            {"pin": 5, "label": "4 Tappable Thumbnails", "button_or_zone": "Photo 1 .. Photo 4", "explanation": "Tap ANY thumbnail to inspect it at full 640 by 360 size with < Prev, Next >, and Close!"},
        ],
        "buttons": [
            {"button": "Motion glow", "what_happens": "Live color camera view with bright cyan trails painting over moving shapes."},
            {"button": "Motion only", "what_happens": "Hides the still room completely dark so **ONLY** moving shapes light up!"},
            {"button": "Red night", "what_happens": "Tints just the camera view night-red without locking other tools red (still needs room light)."},
            {"button": "Thermal / Thermal (U016)", "what_happens": "Blends `Bench sim` heat colors (or optional `U016` add-on); opens `Port A` if off."},
            {"button": "Live view", "what_happens": "Clean normal camera view — use this to aim your JOBY tripod before a hunt!"},
            {"button": "Take photo & Arm trap / Disarm", "what_happens": "Saves `/sdcard/EVID_*.BMP` photos manually or automatically at **20% motion**."},
            {"button": "Photo 1..4 Thumbnails -> Close", "what_happens": "Opens full-size **640 by 360** preview with `< Prev`, `Next >`, and `Close`!"},
        ],
        "try_this_title": "Try This Right Now! Thumbnail Zoom Detective Check",
        "try_this_steps": [
            "Ask permission, set your Tab5 steady, open `Trap Cam`, and tap `Motion glow`.",
            "Tap `Arm trap` (`Armed at 20%`), then wave a book across the view to trigger a flash!",
            "Tap `Disarm`, then tap the `Photo 1` thumbnail at the bottom left.",
            "Check your full-size 640 by 360 snapshot for sneaky fingers, then tap `Close`!",
        ],
        "detective_tip": (
            "`Trap Cam` and `Music Box` photos (plus optional `Port A` `Tripwire`) all appear here as `/sdcard/EVID_*.BMP`!"
        ),
    },
    {
        "order": 6,
        "id": "rf",
        "tab_label": "RF & DRAIN",
        "short_tab_label": "RF",
        "title": "Screen 6: RF & Drain (2.4 GHz Radio, Battery Drain & Chip Warmth)",
        "tagline": "Test Wi-Fi & Bluetooth signal shifts right beside live battery power and chip warmth!",
        "primary_screen": "fw_rf_drain.png",
        "extra_screens": [],
        "intro": (
            "Do ghosts bend radio waves or drain batteries? `RF & Drain` tests both stories side by side! "
            "It scans **2.4 GHz Wi-Fi** and **Bluetooth Low Energy (BLE)** signals. "
            "At the same time, it graphs live `Power drain` (mW) and internal `Chip temperature` (C / F)."
        ),
        "callouts": [
            {"pin": 1, "label": "Wi-Fi & BLE Signal Panel", "button_or_zone": "Wi-Fi signal change (dB)", "explanation": "Counts nearby Wi-Fi networks and BLE devices and plots decibel shifts from baseline."},
            {"pin": 2, "label": "Baseline & Antenna Controls", "button_or_zone": "Lock baseline / Internal 3D / Rescan 2.4 GHz", "explanation": "Lock or reset your starting radio level, pick antenna mode, and run a 2.4 GHz scan."},
            {"pin": 3, "label": "Live Battery Power Graph", "button_or_zone": "Power drain (mW & V)", "explanation": "Shows exact milliwatts used by the tablet so you spot normal scan or screen spikes!"},
            {"pin": 4, "label": "Tablet Brain Thermometer", "button_or_zone": "Chip temperature (C & F)", "explanation": "Shows internal chip warmth — proving warm electronics are NOT room air temperature!"},
        ],
        "buttons": [
            {"button": "Rescan 2.4 GHz", "what_happens": "Starts a fresh 2.4 GHz Wi-Fi and Bluetooth scan (shows `Scanning` while working)."},
            {"button": "Lock baseline / Reset baseline", "what_happens": "Locks your quiet Wi-Fi starting level across `RF & Drain`, `PKE Meter`, and `Home`!"},
            {"button": "Internal 3D / External MMCX", "what_happens": "Keep on `Internal 3D` unless a grown-up connects a snap-on `External MMCX` antenna!"},
        ],
        "try_this_title": "Try This Right Now! Bend Wi-Fi Waves Without Touching Anything",
        "try_this_steps": [
            "Rest the Tab5 on a table on `RF & Drain` (`Internal 3D`) and tap `Rescan 2.4 GHz`.",
            "When Wi-Fi appears, tap `Lock baseline` so the signal change starts near **0.0 dB**.",
            "Stand right between your Wi-Fi router and the Tab5, then tap `Rescan 2.4 GHz` again!",
            "Watch the **dB** reading jump — your body blocked part of the invisible radio wave!",
        ],
        "detective_tip": (
            "Leave `Internal 3D` selected unless an external antenna is plugged in, so signals stay strong!"
        ),
    },
    {
        "order": 7,
        "id": "port",
        "tab_label": "PORT A",
        "short_tab_label": "PORT A",
        "title": "Screen 7: Optional Port A (Bench Sim & Future Add-On Lab)",
        "tagline": "Leave red Port A empty on Day 1 — test-drive all 3 optional tools right now with Bench sim!",
        "primary_screen": "fw_port_a_landscape.png",
        "extra_screens": ["fw_port_a_portrait.png"],
        "intro": (
            "You need **zero extra parts** plugged into red `Port A` to hunt! "
            "Tap built-in `Bench sim` right now to test-drive all three **optional** future add-on tools (`EMF meter`, `Thermal sensor`, `Tripwire`) — "
            "or flip tall to see all three stacked! `Bench sim` starts **OFF** so real hunts stay 100% honest."
        ),
        "callouts": [
            {"pin": 1, "label": "Optional Port A Status", "button_or_zone": "Optional Port A empty / Port A: Bench sim preview / Optional sensor connected", "explanation": "Shows Optional Port A empty, Port A: Bench sim preview, or Optional sensor connected."},
            {"pin": 2, "label": "Built-In Bench Sim", "button_or_zone": "Bench sim & Test spike", "explanation": "Tap Bench sim ON to try optional tools with zero hardware (ignored during Capture!)."},
            {"pin": 3, "label": "3 Optional Tool Tabs", "button_or_zone": "EMF meter / Thermal sensor / Tripwire", "explanation": "Explore each optional tool in wide view, or turn tall to watch all three stacked!"},
            {"pin": 4, "label": "Practice & Add-On Controls", "button_or_zone": "Zero magnetic field / Overlay off-on / Arm tripwire", "explanation": "Test-drive in Bench sim now, or run one optional future Port A add-on later!"},
        ],
        "buttons": [
            {"button": "Bench sim + Test spike", "what_happens": "Toggles built-in practice signals ON or OFF and fires a surge with **zero extra hardware**."},
            {"button": "Zero magnetic field (EMF meter)", "what_happens": "Zeros practice signals (or an **optional** future `U134` EMF add-on) at **0.0 mG**."},
            {"button": "Overlay off / Overlay on + Trap Cam", "what_happens": "Sends `Bench sim` practice heat colors (or an **optional** `U016` add-on) straight onto `Trap Cam`!"},
            {"button": "Arm tripwire / Disarm tripwire", "what_happens": "Practices crossings in `Bench sim` (or arms an **optional** `U172` doorway add-on **400 mm+** wide)."},
        ],
        "try_this_title": "Try This Right Now! Day-1 Bench Sim Test-Drive (Optional Port A Empty!)",
        "try_this_steps": [
            "Leave optional red `Port A` empty and open `PORT A` — no extra hardware is needed!",
            "Tap `Bench sim` so the badge shows `Port A: Bench sim preview`, then tap `Test spike`!",
            "Try optional `EMF meter`, `Thermal sensor` (`Overlay on` -> `Trap Cam`), and `Tripwire` (or rotate tall!).",
            "Tap `Bench sim` again to turn it **OFF** when finished practicing.",
        ],
        "detective_tip": (
            "Add an **optional** `Port A` sensor later? Keep `Bench sim` **OFF**, plug **ONE** optional add-on in while powered off, "
            "then tap `ARM ALL SENSORS` on `Home`!"
        ),
    },
]


PORT_A_WARNING: dict[str, str] = {
    "badge": "OPTIONAL PORT A: 1 AT A TIME (NOT THERMAL2)",
    "title": "Future Upgrade Rules for Optional Port A Add-Ons",
    "rule_one_at_a_time": (
        "Leave red `Port A` empty at first! If you add an **optional** sensor later, turn Tab5 **OFF** and plug **ONLY ONE** optional sensor in at a time — "
        "never use a passive 1-to-3 splitter hub."
    ),
    "rule_incompatible_models": (
        "Ordering an **optional** thermal camera later with a grown-up? Get **M5Stack Unit Thermal (`U016`)**! "
        "Do **NOT** buy `Unit Thermal2` (`U149`) or `Unit NCIR 2` (`U150`) — their inner chips are incompatible."
    ),
}


PORT_A_UPGRADES: list[PortASensor] = [
    {
        "model": "Built-In Day-1 Sim",
        "name": "Bench Sim (Try Optional Port A Tools — Zero Extra Parts!)",
        "tab_on_screen": "All 3 Optional Tabs",
        "photo": None,
        "art": None,
        "what_it_senses": "Built right into your Tab5! Simulates optional EMF spikes, 32 by 24 heat maps, and doorway crossings with `Port A` empty.",
        "capture_trigger": "Practice only — never saved in Capture so real built-in hunts stay 100% honest!",
        "how_to_test": [
            "Leave optional red `Port A` empty, tap `PORT A`, tap `Bench sim` so it glows amber, and tap `Test spike`.",
            "Tap `Thermal sensor` -> `Overlay on` -> `Trap Cam` to preview practice thermal vision!",
            "Tap `Bench sim` off again when you finish practicing.",
        ],
        "watch_out": "`Bench sim` always resets to **OFF** at startup so fake readings never sneak into real hunts.",
    },
    {
        "model": "Optional U016",
        "name": "Optional Thermal Camera Add-On (Unit Thermal U016)",
        "tab_on_screen": "Thermal sensor",
        "photo": "U016_03.webp",
        "art": {"sheet": "sensors", "quadrant": 0, "caption": "Waving a warm hand in front of the optional U016 thermal camera."},
        "what_it_senses": "**Optional future Port A add-on** (not needed at first!). Reads 768 spots to paint a **32 by 24 heat map** from cool blue to warm gold (°C / °F).",
        "capture_trigger": "When this optional add-on is connected, Capture marks a `Port A` finding on a **3 °C** warm jump or cold drop!",
        "how_to_test": [
            "If you add optional `U016` later, power off and plug **ONLY** `U016` into red `Port A`. Power on to `PORT A` -> `Thermal sensor`.",
            "Aim at a plain wall, hold up your warm hand, and watch the gold hand shape move!",
            "Tap `Overlay off` (to `Overlay on`), then tap `Trap Cam` to blend heat colors over the camera!",
        ],
        "watch_out": "Optional add-on must be original **Unit Thermal (`U016`)** — do **NOT** buy `Unit Thermal2` (`U149`)!",
    },
    {
        "model": "Optional U172",
        "name": "Optional Doorway Tripwire Add-On (Unit ToF4M U172 / U010)",
        "tab_on_screen": "Tripwire",
        "photo": "U172_03.webp",
        "art": {"sheet": "sensors", "quadrant": 1, "caption": "Sliding a book halfway across an optional doorway beam."},
        "what_it_senses": "**Optional future Port A add-on** (not needed at first!). Bounces a safe invisible light pulse up to **4 m** across a doorway (**Time of Flight**, mm & ft).",
        "capture_trigger": "When this optional add-on is connected, Capture marks a `Port A` `ToF` finding closer than **72%** of doorway width!",
        "how_to_test": [
            "If you add optional `U172` later, ask permission and aim across a doorway **400 mm+** wide with cords tucked safely away.",
            "Open `PORT A` -> `Tripwire`, check for a steady distance (like 900 mm), and tap `Arm tripwire`.",
            "Slide a book halfway in — watch mm drop and `Crossing detected` snap `EVID_*.BMP`! Tap `Disarm tripwire` after.",
        ],
        "watch_out": "Optional add-on note: bright sunlight shortens range, and a swinging door shortens distance too!",
    },
    {
        "model": "Optional U028",
        "name": "Optional Cold-Spot Pointer Add-On (Unit NCIR U028)",
        "tab_on_screen": "Thermal sensor",
        "photo": "U028_03.webp",
        "art": {"sheet": "sensors", "quadrant": 3, "caption": "Checking a book cover for a warm handprint with optional U028."},
        "what_it_senses": "**Optional future Port A add-on** (not needed at first!). Reads one `Object temperature` (°C / °F) without touching it, plus `Ambient` temperature.",
        "capture_trigger": "When this optional add-on is connected, Capture marks a `Port A` finding on a **3 °C** surface shift!",
        "how_to_test": [
            "If you add optional `U028` later, open `PORT A` -> `Thermal sensor` (shows `U028 NCIR` / `One spot`).",
            "Hold optional `U028` close to a book cover and write down `Object temperature`.",
            "Rest your warm hand on the book for 1 minute, lift it, and re-check that exact spot!",
        ],
        "watch_out": "Hold close so your target fills its view. Optional add-on must be **Unit NCIR (`U028`)**, NOT `NCIR 2` (`U150`).",
    },
    {
        "model": "Optional U134",
        "name": "Optional EMF Magnetic Add-On (Unit-Compass U134)",
        "tab_on_screen": "EMF meter",
        "photo": "grove_cable_01.webp",
        "art": None,
        "what_it_senses": "**Optional future Port A add-on** (not needed — `PKE Meter` works built-in!). Measures magnetic changes in **milligauss (mG — capital G!)** on a 1–5 **K-II** bar.",
        "capture_trigger": "When this optional add-on is connected, Capture marks a `Port A` `EMF` finding at **25 mG** or more!",
        "how_to_test": [
            "If you add optional `U134` later, plug into red `Port A` and open `PORT A` -> `EMF meter`.",
            "Hold the optional sensor completely still away from metal and tap `Zero magnetic field`.",
            "Move toward or away from a **speaker, running fan, or fridge magnet** — watch mG and bars 1..5 climb!",
        ],
        "watch_out": (
            "Do **NOT** test optional `U134` by twisting or tilting it in empty air! "
            "Tilting in empty air barely changes total magnetic strength — move near a speaker or fan instead!"
        ),
    },
    {
        "model": "Optional U174 (ENV-IV)",
        "name": "Optional Room Air & Humidity Add-On (Unit ENV-IV U174)",
        "tab_on_screen": "Thermal sensor",
        "photo": None,
        "art": None,
        "what_it_senses": "**Optional future Port A add-on** (not needed at first!). Shows live room air `Ambient temperature` (°C / °F) and `Humidity` (%) right on `Port A`!",
        "capture_trigger": "Optional live room weather check on `Port A` (not a Capture trigger).",
        "how_to_test": [
            "If you add optional `ENV-IV` later, connect to red `Port A` and open `PORT A` -> `Thermal sensor`.",
            "Compare hallway air warmth and humidity % with air beside a chilly window!",
        ],
        "watch_out": "Keep this optional add-on dry and away from wet window sills.",
    },
]


REVIEW_GUIDE: dict[str, Any] = {
    "title": "Finding Your Best Clues in Review",
    "primary_screen": "fw_review_findings.png",
    "intro": (
        "`Review` opens right after every hunt! Tap `Last capture` on `Home` or `REVIEW` on the top bar for up to **64 saved 8-hour sessions** — "
        "showing built-in **Sound**, **Vibration**, **Motion**, and **Radio** clues (optional `Port A` readings appear only if an optional add-on was plugged in)."
    ),
    "detective_workflow": [
        "**Filter by 2+ sensors**: Tap `2+ sensors` at the top to spotlight built-in double clues like **Sound + Motion** or **Sound + Vibration**! Tap `All` to see everything.",
        "**Star Your Favorites**: Tap `Star` on a great clue so it says `Starred` (*)! On a microSD card, stars save inside `STARS.TXT` and stay marked across restarts!",
        "**Play Sound & View Photos**: Tap `Play sound` (or `Stop sound`) and `View photo`. (`Sound level only` means `Save sound clips` was OFF.)",
        "**Jump Across Timeline**: Tap `Timeline` to see diamond pins for every clue (orange bars mark sensor gaps). Tap any diamond to inspect it!",
        "**Step Through All Readings**: Tap `All readings` and use `-60 s`, `-1 s`, `+1 s`, and `+60 s`. A `0%` means zero change, while a dash (`-`) means no reading arrived!",
    ],
}


MOTION_REPLAY_GUIDE: dict[str, Any] = {
    "title": "How the Motion Trap Time-Machine Works (Motion Replay)",
    "primary_screen": "fw_review_motion_replay.png",
    "timeline_stages": [
        {
            "stage": "-2.00 s Pre-Roll",
            "badge": "BEFORE",
            "detail": "GhostTrap keeps a rolling 2-second memory, so video starts **UP TO 2 SECONDS BEFORE** the trigger!",
        },
        {
            "stage": "0.00 s Trigger Peak!",
            "badge": "AT TRIGGER",
            "detail": "The exact instant movement hit your Motion limit (marked by an amber tick on the time bar!).",
        },
        {
            "stage": "Keeps Rolling While Moving",
            "badge": "ACTIVE",
            "detail": "Video keeps recording as long as movement stays at or above **half** of your Motion limit!",
        },
        {
            "stage": "+2.00 s Quiet Stop",
            "badge": "AFTER",
            "detail": "After about **2 calm seconds** without movement (or when the hunt ends), the clip finishes neatly.",
        },
    ],
    "three_view_layers": [
        {
            "button": "Trails",
            "meaning": "Paints bright **ORANGE** marks on current changes and cool **BLUE** fading trails on earlier movement!",
        },
        {
            "button": "Camera (or Photo)",
            "meaning": "Hides the trail marks so you see the clean picture underneath — was it a hand, pet, or shadow?",
        },
        {
            "button": "Grid",
            "meaning": "Shows the **24 by 14** bright change squares alone — even when `Save motion frames` was `OFF`!",
        },
    ],
    "controls_and_gaps": [
        "Tap `Pause` to freeze the picture, then drag the time bar to scrub frame by frame! Tap `Resume` or `Replay` to play again.",
        "Tap `Before`, `At trigger`, or `After` to jump right around the trigger moment.",
        "**Gap Frame Hold**: During a tiny card or camera gap, `Review` holds the last real frame and notes `Gap. Showing the frame at -0.20 s.` so timestamps stay honest!",
    ],
}


DELETE_CLEANUP_GUIDE: dict[str, Any] = {
    "title": "Cleaning Up Practice Bumps Safely (Delete Finding vs. Delete Hunt)",
    "primary_screen": "fw_review_delete.png",
    "caution": (
        "**ASK A GROWN-UP TO BACK UP YOUR CARD FIRST!** Deletions on the Tab5 are permanent and cannot be undone."
    ),
    "steps": [
        "Open the session in `Review` and double-check the `Session` number and start time.",
        "Tap the accidental bump row you want to remove, then tap the red `Delete` button.",
        "Tap `Delete finding` to remove **JUST** that one clue and its media files (all readings and other clues stay!).",
        "Or tap `Delete hunt` to remove that whole session folder (including empty or interrupted practice hunts) while keeping other hunts!",
        "Check the finding and file counts on screen. Tap `Cancel` to keep everything, or tap delete again to confirm.",
    ],
}


COMPUTER_REVIEW_GUIDE: dict[str, Any] = {
    "title": "Big-Screen Computer Review (Windows 11 & Linux in 1 Click!)",
    "subtitle": "Watch color replays, zoom 24-bit photos, and play WAV clips offline — zero math needed!",
    "screens": ["pc_sd_review.png", "pc_motion_viewer.png"],
    "card_map": [
        {
            "location": "GT/ folder (GT/00000001, GT/00000002, ...)",
            "what_lives_inside": "Holds all armed Capture hunts: `LOG.CSV` readings, `STARS.TXT` stars, and `M00..M47` media folders (`.WAV`, `.BMP`, `.GRD`, `.RGB`).",
        },
        {
            "location": "EVP_*.WAV at the TOP of the card (outside GT/)",
            "what_lives_inside": "Every manual 5-second voice clip recorded inside `EVP Lab`!",
        },
        {
            "location": "EVID_*.BMP at the TOP of the card (outside GT/)",
            "what_lives_inside": "Every snapshot taken inside built-in `Trap Cam` or `Music Box` (plus any **optional** `Port A` `Tripwire` add-on)!",
        },
    ],
    "safe_copy_steps": [
        "Wait for saving to stop, then have a grown-up turn **OFF** the Tab5 before sliding out the microSD card.",
        "Insert the card into your Windows 11 or Linux reader. (If a popup asks to **Format** or **Erase**, click `Cancel`!)",
        "Create a private folder on the computer (like `Ghost Trap Hunts`) that does not auto-share online.",
        "Select `GT` plus any `EVP_*.WAV` and `EVID_*.BMP` files at the top of the card. **Copy** (`Ctrl+C`) and **Paste** (`Ctrl+V`) them — never Cut!",
        "Use `Eject` / `Safely Remove Hardware` before pulling the card out. (Reinsert while Tab5 is on? Tap `REVIEW` -> `Refresh`!)",
    ],
    "option_a_ghosttrap_html": {
        "name": "Option A: Full Big-Screen Hunt Review (GhostTrap.html)",
        "screen_image": "pc_sd_review.png",
        "button_to_click": "Open Tab5 SD folder",
        "steps": [
            "Open `GhostTrap.html` (or `mockups/index.html`) in Edge, Firefox, or Chrome — **100% offline**!",
            "Click `Review` on the top bar, then click `Open Tab5 SD folder` (or `Open log` for one `LOG.CSV`).",
            "Pick your copied session folder (like `GT/00000007`), the `GT` folder, or your whole card backup folder!",
            "Click any built-in clue (like **Sound + Motion**) to play `.WAV` audio, zoom `.BMP` photos, stream `Motion replay`, or filter `2+ sensors` (optional `Port A` readings appear only if an optional add-on was used)!",
            "Your card-root `EVP_*.WAV` clips and `EVID_*.BMP` photos appear right at the bottom for 1-click playback too!",
        ],
    },
    "option_b_motion_viewer": {
        "name": "Option B: Dedicated Offline Motion Viewer (tools/motion-viewer.html)",
        "screen_image": "pc_motion_viewer.png",
        "buttons_to_click": "Open hunt folder  /  Open clip or GRD",
        "steps": [
            "Open `tools/motion-viewer.html` in your browser (press `Ctrl + O` to open the local file).",
            "Click `Open hunt folder` and pick `GT/00000007` (or `GT`) for a clickable list of every motion clue!",
            "Or click `Open clip or GRD` to play a `.RGB` clip (include `.RG1..RG8` on multi-hour clips) or a standalone `.GRD` grid!",
            "Use `Play`, `Jump to trigger`, the `Clip time` slider (or Left/Right keys!), and the `Motion trails` checkbox!",
        ],
    },
}


COMPUTER_TROUBLESHOOTING: list[dict[str, str]] = [
    {
        "what_you_see": "No GT folder on the microSD card",
        "quick_fix": "`1 min test` runs in memory only! Check `Card ready` on `Home`, set a 1-minute timer, and tap `ARM ALL SENSORS`.",
    },
    {
        "what_you_see": "Where are my EVP Lab clips or Trap Cam photos?",
        "quick_fix": "Look right at the **TOP** of the microSD card outside `GT/` for `EVP_*.WAV` and `EVID_*.BMP`!",
    },
    {
        "what_you_see": "Tab5 says Check card after reinserting",
        "quick_fix": "Open `REVIEW` on the Tab5 top bar and tap `Refresh` to remount the card!",
    },
    {
        "what_you_see": "Finding has a .GRD file but no .RGB video",
        "quick_fix": "`Save motion frames` was OFF. Click `Open clip or GRD` in `tools/motion-viewer.html` to play the 4-second `.GRD` grid!",
    },
    {
        "what_you_see": "Hunt says Interrupted",
        "quick_fix": "Power stopped early. Both Tab5 and `GhostTrap.html` recover every complete second saved before power loss!",
    },
]


DETECTIVE_MISSIONS: list[Mission] = [
    {
        "number": 1,
        "title": "The Staircase Music-Box Stakeout",
        "codename": "OPERATION CREAKY STEP",
        "gear_needed": "Your Tab5 only — built-in shake sensor & camera (microSD optional; zero Port A add-ons needed!)",
        "screen_used": "MUSIC BOX + Padlock Locked",
        "goal": "See how far away your GhostTrap can feel a sneaky tiptoe on a floor or hallway table!",
        "steps": [
            "Ask everyone's permission first — when `Music Box` triggers, it snaps an `EVID_*.BMP` photo too!",
            "Set the Tab5 wide on a hallway table or safe side step. Tap the top-bar **padlock** so it glows amber (**Locked**).",
            "Open `MUSIC BOX`, tap `Light` (18 mg), and tap `Arm music box`.",
            "Freeze still for the 3-second countdown until the top right says `Armed`.",
            "Have your partner tiptoe closer from 10 feet, 5 feet, and 2 feet until the haunted chime plays!",
        ],
        "clue_question": "What `Peak` mg did a tiptoe reach? Tap `Disarm`, then open `TRAP CAM` and tap `Photo 1` to see who triggered it!",
        "detective_tip": "Compare a wooden floor with a carpeted room — which surface carries vibration ripples farther?",
    },
    {
        "number": 2,
        "title": "The Backwards Whisper & Pareidolia Challenge",
        "codename": "OPERATION PHANTOM RADIO",
        "gear_needed": "Tab5 (built-in dual mics) + wired 3.5 mm headphones + 2 notebooks + microSD card (zero add-ons needed!)",
        "screen_used": "EVP LAB",
        "goal": "Test if two detectives hear the exact same word in fan static — and crack a backward code!",
        "steps": [
            "Ask permission, plug in 3.5 mm headphones (the speaker mutes!), and open `EVP LAB`.",
            "Tap `Headphone boost off` so it turns to `Headphone boost on`.",
            "**Round 1**: Aim toward a quiet humming fan and tap `Record 5 s`. Both detectives listen separately at `Play 1x` and `Play 0.5x` and write notes BEFORE talking!",
            "**Round 2**: Record a second 5-second clip whispering a 2-word code, then tap `Reverse` for your partner to guess!",
            "Tap `< Prev clip` and `Next clip >` to flip between Round 1 and Round 2 on your card!",
        ],
        "clue_question": "Did both notebooks match in Round 1, or did **pareidolia** make you hear two different words?",
        "detective_tip": "Watch the `Left` / `Right` dot while whispering — can you see which side of the room spoke?",
    },
    {
        "number": 3,
        "title": "The Invisible Statue & Shadow Detective Test",
        "codename": "OPERATION HALLWAY PHANTOM",
        "gear_needed": "Tab5 (built-in camera) + JOBY GorillaPod 1K tripod + book + flashlight (optional Port A empty!)",
        "screen_used": "TRAP CAM (Motion only & Motion glow)",
        "goal": "Make yourself vanish in Motion only mode, then compare a solid book with a moving shadow!",
        "steps": [
            "Ask permission and have a grown-up aim your Tab5 on the JOBY tripod at a lit wall.",
            "Open `TRAP CAM` and tap `Motion only`. Freeze like a statue — watch yourself vanish completely!",
            "Wiggle one finger, tap `Take photo`, and tap `Photo 1` to inspect it at full 640 by 360 size (then tap `Close`).",
            "Tap `Motion glow`: move a book across the view, then stand aside and sweep **ONLY** a flashlight shadow across the wall.",
        ],
        "clue_question": "Could passing car headlights cast a shadow through a window that looks like a hallway visitor?",
        "detective_tip": "**Optional Future Add-On Bonus** (preview anytime in `Port A` -> `Bench sim`!): if you get an optional `U172` Port A tripwire later, only solid objects drop mm distance.",
    },
    {
        "number": 4,
        "title": "The Wi-Fi Water-Body Shadow Walk",
        "codename": "OPERATION INVISIBLE RIPPLE",
        "gear_needed": "Your Tab5 only in a room with home Wi-Fi (built-in 2.4 GHz radio radar — optional Port A empty!)",
        "screen_used": "RF & DRAIN",
        "goal": "Prove that a person walking across a room bends 2.4 GHz radio waves without touching the tablet!",
        "steps": [
            "Set your Tab5 on a table with optional `Port A` empty, open built-in `RF & DRAIN`, and check `Internal 3D`.",
            "Everyone freeze still! Tap `Rescan 2.4 GHz`, then tap `Lock baseline` when Wi-Fi appears.",
            "**Quiet Check**: Stay still and tap `Rescan 2.4 GHz` twice more to see normal quiet shifts (around 0 to 2 dB).",
            "**Body Walk**: Stand directly between your home Wi-Fi router and the Tab5, then tap `Rescan 2.4 GHz`!",
        ],
        "clue_question": "How many **dB** did Wi-Fi shift when your body blocked the path — and how many **mW** did built-in `Power drain` rise during scans?",
        "detective_tip": "Tap `Reset baseline` in new spots! **Optional Future Add-On Bonus** (if you get an optional `U134` Port A EMF sensor later): test speaker mG too — or preview it now in `Bench sim`!",
    },
    {
        "number": 5,
        "title": "The Night-Watch Tricorder & 2-Sensor Doorway Case",
        "codename": "OPERATION DOUBLE PROOF",
        "gear_needed": "Tab5 + microSD card + wired 3.5 mm headphones (optional Port A empty — zero add-ons needed!)",
        "screen_used": "PKE METER -> HOME -> REVIEW (2+ sensors)",
        "goal": "Sweep appliances in Red Night-Watch mode, then catch built-in doorway & 2-sensor knock clues!",
        "steps": [
            "Hold the Tab5 tall in Portrait mode (optional `Port A` empty!), tap the **Moon icon** for Red Night-Watch colors, and plug in headphones.",
            "Open built-in `PKE` (tools sit on the bottom dock!), tap `Zero`, turn `Geiger on`, and sweep a humming speaker vs. a quiet corner!",
            "Aim the Tab5 at a doorway on a steady table, tap `HOME`, set a 2-minute timer (`Set timer` -> `02` min -> `Use timer`), ask permission, and tap `ARM ALL SENSORS`.",
            "Leave 15 quiet seconds between three tests! Wave silently in the doorway, clap in the air out of view, and knock on the table out of view.",
            "In `Review`, tap `2+ sensors`, tap `Star` on your built-in **Sound + Vibration** knock, and watch `Motion replay` on your doorway wave!",
        ],
        "clue_question": "Which of your three tests showed up under `2+ sensors` — and how could you tell the knock from the clap?",
        "detective_tip": "Open your card on a PC via `Open Tab5 SD folder` in `GhostTrap.html`! **Optional Future Add-On Bonus**: add an optional `U172` or `U134` on `Port A` later (or preview in `Bench sim`).",
    },
]


KID_GLOSSARY: list[GlossaryItem] = [
    {
        "term": "Alert Limit",
        "pronunciation": "uh-LERT LIM-it",
        "meaning": "**Built-in** setting: the jump size a sensor must reach before GhostTrap marks an official finding.",
    },
    {
        "term": "Apparition",
        "pronunciation": "ap-uh-RISH-un",
        "meaning": "A ghost-story word for a mystery shape or figure seen in a dim room or hallway.",
    },
    {
        "term": "Baseline",
        "pronunciation": "BAYSS-lyne",
        "meaning": "**Built-in** calm check: a room's normal quiet level measured first before watching for jumps.",
    },
    {
        "term": "Cold Spot",
        "pronunciation": "KOHLD SPOT",
        "meaning": "A chilly patch of air or wall — in lore from spirits pulling heat, in science often from window or door drafts!",
    },
    {
        "term": "Decibel (dB)",
        "pronunciation": "DESS-ih-bel",
        "meaning": "**Built-in** unit measuring how strong a microphone sound rise or 2.4 GHz radio signal change is.",
    },
    {
        "term": "EMF & Milligauss (mG)",
        "pronunciation": "ee-em-ef / MIL-ih-gowss",
        "meaning": "**Optional Port A add-on** (`U134`, not needed at first — try `Bench sim`!): reads magnetic field strength in mG (capital G!) near speakers or fans.",
    },
    {
        "term": "EVP (Electronic Voice Phenomenon)",
        "pronunciation": "ee-vee-pee",
        "meaning": "**Built-in** `EVP Lab` recording: a faint sound on a voice clip that sounds like a whisper during playback.",
    },
    {
        "term": "Finding",
        "pronunciation": "FYNE-ding",
        "meaning": "**Built-in** Capture clue: a timestamped event saved whenever one or more sensors jump past their limits.",
    },
    {
        "term": "K-II Meter",
        "pronunciation": "KAY-TOO MEE-ter",
        "meaning": "**Built-in** 5-bar light gauge (green to red) in `PKE Meter` — also shown in `Port A` `Bench sim` or with an optional `U134` add-on!",
    },
    {
        "term": "Laser Tripwire (U172)",
        "pronunciation": "LAY-zer TRIP-wyre",
        "meaning": "**Optional Port A add-on** (`U172` / `U010`, not needed at first — try `Bench sim`!): uses **Time of Flight (ToF)** light pulses to measure doorway mm.",
    },
    {
        "term": "Milli-g (mg)",
        "pronunciation": "MIL-ih-jee",
        "meaning": "**Built-in** shake unit (thousandths of gravity, lowercase g!) used by `Music Box` and `Home` for floor shakes.",
    },
    {
        "term": "Milliwatt (mW)",
        "pronunciation": "MIL-ih-wot",
        "meaning": "**Built-in** power unit showing how fast your tablet uses electrical energy on `RF & Drain`.",
    },
    {
        "term": "Motion Grid & Trails",
        "pronunciation": "MOH-shun GRID",
        "meaning": "**Built-in** 24 by 14 camera grid; orange marks current changes and blue trails mark earlier movement.",
    },
    {
        "term": "NCIR (U028)",
        "pronunciation": "en-see-eye-ar",
        "meaning": "**Optional Port A add-on** (Cold-Spot Pointer `U028`, not needed at first!): Non-Contact Infrared sensor reading one surface spot without touching it.",
    },
    {
        "term": "Orb",
        "pronunciation": "ORB",
        "meaning": "A glowing round circle in a photo — usually a tiny dust speck floating right near the lens!",
    },
    {
        "term": "Pareidolia",
        "pronunciation": "pair-ih-DOH-lee-uh",
        "meaning": "Your brain's cool trick of seeing shapes in clouds or hearing words inside random fan static!",
    },
    {
        "term": "PKE (Psychokinetic Energy)",
        "pronunciation": "sy-koh-kih-NET-ik",
        "meaning": "**Built-in** `PKE Meter` score (0 to 100) combining real Sound, Vibration, Motion, and Radio jumps!",
    },
    {
        "term": "Port A",
        "pronunciation": "PORT AY",
        "meaning": "**Optional** red side socket (`PORT.A`) — leave empty at first! Use built-in `Bench sim` to practice, or plug in **ONE** optional add-on sensor later.",
    },
    {
        "term": "Pre-Roll Time Machine",
        "pronunciation": "PREE-rohl",
        "meaning": "**Built-in** camera memory saving up to **2 seconds** of video BEFORE a motion trigger even starts!",
    },
    {
        "term": "Rod Cells",
        "pronunciation": "ROD SELZ",
        "meaning": "Fast night-vision cells around the edges of your eyes that spot dim flickers quickly.",
    },
    {
        "term": "Thermal Camera (U016)",
        "pronunciation": "THUR-mul KAM-ruh",
        "meaning": "**Optional Port A add-on** (`U016`, not needed at first — try `Bench sim`!): paints a 32 by 24 heat map (never buy incompatible `Thermal2`!).",
    },
]


CASE_LOG_TEMPLATE: dict[str, Any] = {
    "title": "OFFICIAL GHOST DETECTIVE CASE LOG",
    "subtitle": "Print or photocopy this page for every stakeout — write down quiet baseline tests too!",
    "badge_header": "OFFICIAL DON-TECH  •  LEAD INVESTIGATOR FIELD REPORT",
    "top_fields": [
        {"left_label": "Lead Detective", "left_hint": "Donnie / ________________", "right_label": "Date", "right_hint": "____ / ____ / 20__"},
        {"left_label": "Partner / Grown-Up", "left_hint": "________________________", "right_label": "Start & End Time", "right_hint": "______ to ______"},
        {"left_label": "Room / Location", "left_hint": "________________________", "right_label": "Session Folder", "right_hint": "GT / 000000____"},
    ],
    "pre_flight_checks": [
        "Permission asked from everyone in the house!",
        "Steady table or JOBY tripod checked (Padlock Locked if flat!)",
        "Lamp / room light checked",
        "Windows, vents, fans & pets noted before arming",
    ],
    "tools_armed_choices": [
        "Home Capture (Built-In Sound / Vibration / Motion / Radio)",
        "PKE Meter (Built-In)",
        "EVP Lab (Built-In)",
        "Music Box (Built-In)",
        "Trap Cam (Built-In)",
        "RF & Drain (Built-In)",
        "Optional Port A Add-On (leave blank if none)",
    ],
    "clues_table_columns": [
        "Clue Time",
        "Sensors (Sound / Vib / Mot / RADIO / OPT. PORT A)",
        "2+ Sensors?",
        "Star?",
        "What I Saw, Heard, or Measured",
    ],
    "clues_table_rows": 5,
    "ordinary_suspects_checklist": [
        "Window draft / heater vent",
        "Car headlights / streetlamp",
        "Floorboard / cooling pipe",
        "Family pet / person walking",
        "Wi-Fi scan / speaker magnet",
        "Dust speck near lens",
    ],
    "follow_up_prompt": "One Everyday Suspect Test I Tried (and What Changed):",
    "verdict_choices": [
        "CASE SOLVED! Matched an everyday cause with a repeat test.",
        "CLUES DON'T MATCH YET! Mystery stays open for our next stakeout.",
    ],
    "sketch_box_title": "Crime-Scene & Tripod Map Sketch Box (Draw Doorways, Lamps, Windows & Sensor Aim!)",
}


MANUAL_CONTENT: dict[str, Any] = {
    "meta": MANUAL_META,
    "parts": PARTS_OVERVIEW,
    "part1": {
        "detective_method": DETECTIVE_METHOD_STEPS,
        "golden_rules": GOLDEN_RULES,
        "lore_compendium": LORE_COMPENDIUM,
    },
    "part2": {
        "hardware_tour": HARDWARE_TOUR,
        "tripod_setup": TRIPOD_SETUP,
        "orientations": HUNT_ORIENTATIONS,
        "top_bar_controls": TOP_BAR_CONTROLS,
    },
    "part3": {
        "first_practice_hunt": FIRST_PRACTICE_HUNT,
        "real_stakeout": REAL_STAKEOUT_GUIDE,
        "options_and_limits": OPTIONS_AND_LIMITS,
        "sd_space_guide": SD_SPACE_GUIDE,
    },
    "part4": {
        "screens": SCREEN_GUIDES,
        "port_a_warning": PORT_A_WARNING,
        "port_a_upgrades": PORT_A_UPGRADES,
    },
    "part5": {
        "review": REVIEW_GUIDE,
        "motion_replay": MOTION_REPLAY_GUIDE,
        "delete_cleanup": DELETE_CLEANUP_GUIDE,
    },
    "part6": {
        "computer_review": COMPUTER_REVIEW_GUIDE,
        "troubleshooting": COMPUTER_TROUBLESHOOTING,
    },
    "part7": {
        "missions": DETECTIVE_MISSIONS,
        "glossary": KID_GLOSSARY,
        "case_log": CASE_LOG_TEMPLATE,
    },
}


__all__ = [
    "MANUAL_META",
    "PARTS_OVERVIEW",
    "DETECTIVE_METHOD_STEPS",
    "GOLDEN_RULES",
    "LORE_COMPENDIUM",
    "HARDWARE_TOUR",
    "TRIPOD_SETUP",
    "HUNT_ORIENTATIONS",
    "TOP_BAR_CONTROLS",
    "FIRST_PRACTICE_HUNT",
    "REAL_STAKEOUT_GUIDE",
    "OPTIONS_AND_LIMITS",
    "SD_SPACE_GUIDE",
    "SCREEN_GUIDES",
    "PORT_A_WARNING",
    "PORT_A_UPGRADES",
    "REVIEW_GUIDE",
    "MOTION_REPLAY_GUIDE",
    "DELETE_CLEANUP_GUIDE",
    "COMPUTER_REVIEW_GUIDE",
    "COMPUTER_TROUBLESHOOTING",
    "DETECTIVE_MISSIONS",
    "KID_GLOSSARY",
    "CASE_LOG_TEMPLATE",
    "MANUAL_CONTENT",
]
