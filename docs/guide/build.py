"""Build the US Letter edition with the original artwork and native Trace View screens."""
import io
import os
from functools import lru_cache
from pathlib import Path

from PIL import Image
from reportlab import rl_config
from reportlab.lib.colors import HexColor
from reportlab.lib.utils import ImageReader
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen.canvas import Canvas

HERE = Path(__file__).resolve().parent
# Keep the compressed photos and fonts in binary streams for a smaller print file.
rl_config.useA85 = False
OUT = HERE.parents[1] / "output/pdf/Ghost-Trap-Field-Guide.pdf"
OUT.parent.mkdir(exist_ok=True, parents=True)
FONT = Path(os.getenv("GUIDE_FONTS", "/usr/share/fonts/TTF"))


def find_font(*candidates):
    for candidate in candidates:
        if candidate and Path(candidate).is_file():
            return str(candidate)
    raise FileNotFoundError(f"Missing required guide font; checked: {[str(p) for p in candidates if p]}")


for name, file in {
    "R": "OpenSans-Regular", "B": "OpenSans-Bold", "X": "OpenSans-ExtraBold",
    "C": "OpenSans-CondensedExtraBold",
}.items():
    pdfmetrics.registerFont(TTFont(name, find_font(
        FONT / (file + ".ttf"),
        Path("/usr/share/fonts/TTF") / (file + ".ttf"),
        Path("/usr/share/fonts/open-sans") / (file + ".ttf"),
    )))

pdfmetrics.registerFont(TTFont("M", find_font(
    os.getenv("GUIDE_MONO_FONT"),
    Path("/usr/share/fonts/ttf-ia-writer/iAWriterMonoS-Bold.ttf"),
    Path("/usr/share/fonts/liberation/LiberationMono-Bold.ttf"),
    Path("/usr/share/fonts/noto/NotoSansMono-Bold.ttf"),
    FONT / "JetBrainsMono-Bold.ttf",
    FONT / "JetBrainsMonoNerdFont-Bold.ttf",
)))
c = Canvas(str(OUT), pagesize=(612, 792), invariant=1, pageCompression=1, lang="en-US")
c.setTitle("Ghost Trap | Field guide for the M5Stack Tab5")
c.setAuthor("Official DON-tech")
c.setSubject("How ghost hunting works, ghost stories, sensor tests, Capture, Review, Windows and Linux")
c.setViewerPreference("Duplex", "DuplexFlipLongEdge")
navy, ink, teal = "#092B43", "#16394D", "#006E71"
slate, line, ice = "#446172", "#BAD3D8", "#E8F6F4"
gold, wheat, white, red = "#995000", "#FFF2D6", "#FFFFFF", "#B0372B"
n = 0
X, W = 42, 528
PAGE_COUNT, CONTENTS = 44, 10


def width(s, f, size):
    return pdfmetrics.stringWidth(s, f, size)


def label(x, y, s, size=13, f="R", color=ink, align="left", limit=None):
    if limit and width(s, f, size) > limit + .2:
        raise ValueError(f"Wide text on page {n} (+{width(s, f, size) - limit:.1f} pt): {s!r}")
    c.setFillColor(HexColor(color))
    c.setFont(f, size)
    draw = {"left": c.drawString, "center": c.drawCentredString, "right": c.drawRightString}
    draw[align](x, 792-y, s)


def box(x, y, w, h, color, radius=0):
    c.setFillColor(HexColor(color))
    c.roundRect(x, 792-y-h, w, h, radius, stroke=0, fill=1)


def rule(x, y, end, top, color=line, weight=1):
    c.setStrokeColor(HexColor(color))
    c.setLineWidth(weight)
    c.line(x, 792-y, end, 792-top)


def dot(x, y, r=3, color=teal):
    c.setFillColor(HexColor(color))
    c.circle(x, 792-y, r, stroke=0, fill=1)


def pulse(x, y, scale=1, color=teal, end=gold):
    points = [(0, 0), (10, 0), (15, -6), (19, 9), (25, -13), (30, 4), (34, 0), (46, 0)]
    for (a, b), (d, e) in zip(points, points[1:]):
        rule(x+a*scale, y+b*scale, x+d*scale, y+e*scale, color, 2*scale)
    dot(x+46*scale, y, 2.5*scale, end)


def para(x, y, w, s, size=13.4, leading=19.8, f="R", color=ink, lines=0):
    rows = []
    for text in s.split("\n"):
        row = ""
        for word in text.split():
            trial = (row + " " + word).strip()
            if row and width(trial, f, size) > w:
                rows.append(row)
                row = word
            else:
                row = trial
        rows.append(row)
    if lines and len(rows) > lines:
        raise ValueError(f"Tall paragraph on page {n} ({len(rows)} > {lines} lines): {s[:60]!r}")
    for i, row in enumerate(rows):
        label(x, y+leading*i, row, size, f, color, limit=w)
    return y + len(rows)*leading


def h(x, y, s, size=19):
    label(x, y, s, size, "X", navy, limit=571-x)


def tag(x, y, s, color=teal):
    label(x, y, s.upper(), 10.8, "M", color)


def num(x, y, val):
    dot(x+11, y-5, 11, teal)
    label(x+11, y-1, str(val), 11.5, "B", white, "center")


def steps(y, items, start=1, x=X, w=W, gap=10, size=13.3, lead=19, bottom=None):
    for i, text in enumerate(items):
        num(x, y, i+start)
        y = para(x+34, y, w-34, text, size, lead) + gap
    if bottom and y-gap-lead > bottom:
        raise ValueError(f"Long steps on page {n} (+{y-gap-lead-bottom:.1f} pt): {items[0][:60]!r}")
    return y


def note(title, text, y=624, warm=False, size=13.2):
    color = gold if warm else teal
    box(X, y, W, 715-y, wheat if warm else ice, 7)
    box(X, y+10, 4, 695-y, color)
    label(X+16, y+24, title, 14.5, "X", color, limit=W-28)
    end = para(X+16, y+46, W-32, text, size, 18.5)
    if end-18.5 > 705:
        raise ValueError(f"Long note on page {n}: {title!r}")


def to_rgb_jpeg_reader(img, cache_name, quality=80):
    if img.mode != "RGB":
        bg = Image.new("RGB", img.size, (255, 255, 255))
        if "A" in img.getbands():
            bg.paste(img, mask=img.getchannel("A"))
        else:
            bg.paste(img)
        img = bg
    buf = io.BytesIO()
    buf.name = cache_name
    img.save(buf, format="JPEG", quality=quality, optimize=True)
    buf.seek(0)
    reader = ImageReader(buf)
    reader.fileName = cache_name
    return reader


@lru_cache(None)
def source(name):
    path = HERE / name
    if path.suffix.lower() == ".webp":
        with Image.open(path) as img:
            return to_rgb_jpeg_reader(img.copy(), f"photo-{name}.jpg", quality=82)
    return ImageReader(str(path))


@lru_cache(None)
def art_source(name, index):
    with Image.open(HERE / f"art/{name}.png") as img:
        if index is not None:
            a, b = 627 * (index % 2), 627 * (index // 2)
            tile = img.crop((a, b, a + 627, b + 627))
        else:
            tile = img.copy()
        return to_rgb_jpeg_reader(tile, f"art-{name}-{index}.jpg", quality=78)


def pic(name, x, y, w, ht, crop=None, outline=None):
    # Clip the page to the selected detail. Preserve the original image data.
    src = source(name)
    sw, sh = src.getSize()
    a, b, d, e = crop if crop else (0, 0, sw, sh)
    k = min(w/(d-a), ht/(e-b))
    pw, ph = (d-a)*k, (e-b)*k
    left, top = x+(w-pw)/2, y+(ht-ph)/2
    c.saveState()
    path = c.beginPath()
    if outline:
        for i, (px, py) in enumerate(outline):
            move = path.moveTo if i == 0 else path.lineTo
            move(left+(px-a)*k, 792-top-(py-b)*k)
        path.close()
    else:
        path.rect(left, 792-top-ph, pw, ph)
    c.clipPath(path, stroke=0)
    c.drawImage(src, left-a*k, 792-top-(sh-b)*k, sw*k, sh*k, mask="auto")
    c.restoreState()
    return left, top, k


def art(name, x, y, w, ht, index=None):
    src = art_source(name, index)
    sw, sh = src.getSize()
    k = min(w / sw, ht / sh)
    pw, ph = sw * k, sh * k
    left, top = x + (w - pw) / 2, y + (ht - ph) / 2
    c.drawImage(src, left, 792 - top - ph, pw, ph)
    return left, top, k


def screen(name, x=X, y=126, w=W, crop=None):
    a, b, d, e = crop or (0, 0, 1280, 720)
    ht = w*(e-b)/(d-a)
    box(x-2, y-2, w+4, ht+4, navy, 3)
    pic("screens/"+name+".png", x, y, w, ht, crop)
    return y+ht


def mounted_tab5(cx, top, w):
    # The screw at x=831 in the JOBY photo sits under the center of the tablet.
    tablet = w / 880
    base = top + 549 * tablet
    stand = w / 794
    pic("photos/joby.jpg", cx-651*stand, base-24*stand, 1280*stand, 1354*stand,
        (180, 147, 1460, 1501))

    # Turn the original product photo clockwise. The right bezel contains the lens.
    left = cx - w/2
    c.saveState()
    frame = c.beginPath()
    frame.roundRect(left, 792-base, w, base-top, 28*tablet)
    c.clipPath(frame, stroke=0)
    c.translate(left-161*tablet, 792-top+320*tablet)
    c.rotate(-90)
    c.drawImage(source("photos/C145_02.webp"), 0, 0, 1200*tablet, 1200*tablet)
    c.restoreState()

    # Fill only the active display area with the native Home screen.
    c.drawImage(source("screens/home.png"), left+59*tablet, 792-top-492*tablet,
                758*tablet, 431*tablet)


def page(title, section, sub):
    global n
    if n:
        c.showPage()
    n += 1
    c.bookmarkPage("p"+str(n))
    c.addOutlineEntry(title, "p"+str(n))
    if n == 1:
        return
    pulse(42, 44, .8)
    tag(92, 48, "Ghost Trap   /   "+section)
    label(570, 48, f"{n:02d}   /   {PAGE_COUNT}", 10.8, "M", slate, "right")
    label(41, 89, title, 30, "X", navy, limit=W)
    label(42, 115, sub, 13, "B", teal, limit=W)
    rule(42, 735, 570, 735)
    label(42, 752, "Official DON-tech     /     M5Stack Tab5", 9.6, "B", slate)
    label(570, 752, f"CONTENTS   {CONTENTS:02d}", 9.6, "M", teal, "right")
    c.linkRect("", f"p{CONTENTS}", (471, 36, 571, 57), relative=0, thickness=0)


def pair(y, title, body, right=False, size=13.1, lines=5):
    x = 318 if right else X
    h(x, y, title, 16.5)
    para(x, y+25, 251, body, size, 19, lines=lines)


def key(x, y, text, color=navy):
    w = width(text, "M", 12.5)+24
    box(x, y, w, 30, color, 5)
    label(x+12, y+20, text, 12.5, "M", white)
    return x+w


def sequence(y, *names):
    x = X
    for i, s in enumerate(names):
        if i:
            label(x+9, y+21, ">", 15, "M", slate)
            x += 28
        x = key(x, y, s, teal if i == len(names)-1 else navy)
    if x > 571:
        raise ValueError(f"Wide sequence path on page {n}: {names!r}")


page("Ghost Trap field guide", "", "")
cyan, amber = "#73E6E4", "#FFC66D"
box(0, 0, 612, 295, navy)
pulse(43, 51, 1.1, cyan, amber)
label(109, 55, "Official DON-tech", 12.7, "M", white)
label(569, 55, "M5Stack Tab5", 12.7, "M", cyan, "right")
rule(42, 75, 570, 75, "#397086", .8)
label(306, 178, "GHOST TRAP", 106, "C", white, "center", 533)
label(42, 244, "Field guide", 38, "X", cyan, limit=247)
mounted_tab5(433, 203, 221)
rule(43, 373, 87, 373, "#E89825", 5)
label(41, 422, "Who made", 32, "X", navy)
label(41, 460, "that knock?", 32, "X", navy)
para(43, 505, 220, "One tap can leave two clues. Listen for a sound. Look for a shake. Can you catch both on your tablet?", 16, 24, lines=5)
rule(43, 719, 569, 719, teal, 1.5)
tag(43, 749, "Prepared for")
label(569, 750, "Donald Lloyd Massey III", 16, "X", navy, "right")


page("How ghost hunting works", "Introduction", "Every evening at seven, a shadow slides across the hall. Who’s there?")
art("visitors", 40, 138, 246, 243, 1)
tag(307, 165, "The hallway mystery", gold)
para(307, 198, 263, "Your friend thinks a ghost walks through the doorway. You think a light outside might be moving.", 14.3, 21, "B", navy, 5)
para(307, 286, 263, "Ghost hunters visit the place where a story happened. They look for clues, write down the time and test their ideas. Here’s how you can do it.", 13.7, 19.6, lines=5)
rule(42, 402, 570, 402)
for i, (title, text) in enumerate([
    ("Make a guess", "If someone walks through the door, you might hear a footstep. A shadow alone won’t make a sound."),
    ("Watch and listen", "Ask first. Set the trap by the door before seven. Its sensors check the room for changes. The trap saves the times."),
    ("Try it again", "Cast a shadow. Then move a book through the doorway. Compare both tests with the clues from seven o’clock."),
]):
    x = X+181*i
    num(x, 437, i+1)
    h(x+30, 437, title, 15.5)
    para(x, 468, 161, text, 13.15, 18.6, lines=8)
note("What can you catch?", "Ghost Trap catches clues. It can tell you when the picture changed or the room got louder. No sensor can tell you for sure that a ghost was there.", 612)


page("Signs of a visitor", "Introduction", "What clues would you expect if a ghost tried to get your attention?")
for i, (image, scene, heading, theory, observation) in enumerate([
    ("visitors", 0, "A whisper or a knock",
     "Some hunters believe a ghost can leave a message too soft to hear at first.",
     "The microphones pick up sounds. If you saved a clip, tap Play sound in Review. A knock can shake the table too. Look for Sound and Vibration at the same time."),
    ("activities", 0, "A flash or a shadow",
     "Some stories describe a ghost as a shape made of light or shadow.",
     "The camera checks which parts of the picture change. Motion shows how much changed. Brightness tells you how light the picture was. A passing car can make both numbers jump."),
    ("sensors", 1, "A step through the door",
     "A hunter who spots a shadow might wonder if something crossed the doorway.",
     "If you have an optional U172 doorway sensor, aim it across the door. A book in its path gives a shorter distance. A shadow changes the picture and leaves the distance the same."),
]):
    top = 144+158*i
    if i:
        rule(42, top-10, 570, top-10)
    art(image, 41, top+1, 137, 133, scene)
    h(195, top+16, heading, 16.5)
    para(195, top+39, 375, theory, 12.7, 17.6, "B", teal, 2)
    para(195, top+80, 375, observation, 12.55, 17.3, lines=4)
note("Why the meter lights up", "In stories, psychokinetic energy (PKE) can move things without a touch. Your PKE Meter adds up sensor changes. Look for the line that made the score rise.", 619, True, 12.9)


page("Where did the energy go?", "Introduction", "One ghost-hunting theory says a spirit needs energy to make a sound or move.")
art("visitors", 333, 136, 237, 226, 2)
tag(42, 158, "The cold spot theory", gold)
para(42, 191, 275, "Some hunters think a ghost could borrow heat from nearby objects. If that happened, a patch of wall might cool down just as a knock sounded.", 13.9, 20.2, lines=6)
para(42, 318, 275, "A cold window can cool a wall too. Check the same spot on a quiet night.", 13, 18.8, "B", teal, 3)
rule(42, 379, 570, 379)
pair(411, "Heat on a surface", "If you have an optional U016 thermal camera, look for cool patches. With an optional U028 non-contact infrared (NCIR) thermometer, check one spot before and after a touch.", False, 12.9, 7)
pair(411, "Power in a battery", "Some stories say a spirit borrows battery power. Power drain shows how much power the Tab5 uses. Chip temperature tells you how warm the tablet gets inside as it works.", True, 12.9, 7)
rule(42, 566, 570, 566)
h(42, 596, "Signals you can’t see", 17)
para(42, 625, W, "Some hunters think a visitor can disturb radio signals. Radio frequency (RF) tells how fast a wave repeats. Nearby devices can change Wi-Fi and Bluetooth Low Energy (BLE) signals.", 13.3, 19, lines=3)
para(42, 684, W, "With an optional magnetic sensor (or Bench sim), try the electromagnetic field (EMF) meter. Move it near a speaker or running fan to see it rise.", 13.3, 19, lines=2)


page("A shadow at seven", "Introduction", "Here’s how one hunt might go. These are example readings.")
tag(42, 155, "Before the shadow")
para(42, 182, W, "Aim the camera at the door. You can try the curtain test with just the tablet (no add-on needed!). Here an optional U172 doorway sensor also watches a 900 millimeter (mm) opening.", 13.6, 20, lines=3)
box(42, 243, W, 32, navy, 4)
for x, name in [(55, "What happened"), (254, "Motion"), (395, "Distance")]:
    label(x, 264, name, 12.7, "B", white)
for i, (name, when, motion, distance) in enumerate([
    ("Quiet hallway", "Just before seven", 0, 900),
    ("Mystery shadow", "Seven o’clock", 24, 900),
    ("Book in the doorway", "Our test a minute later", 24, 450),
]):
    top = 275+66*i
    if i == 1:
        box(42, top, W, 66, wheat)
    label(55, top+26, name, 13.1, "B", navy, limit=191)
    label(55, top+46, when, 11.5, "R", slate)
    for x, span, value, fraction, color in [
        (254, 105, f"{motion}%", motion/100, teal),
        (395, 145, f"{distance} mm", distance/900, navy),
    ]:
        label(x, top+28, value, 14.5, "M", color)
        box(x, top+40, span, 6, line, 3)
        if fraction:
            box(x, top+40, span*fraction, 6, color, 3)
    rule(42, top+66, 570, top+66)
h(42, 509, "Same picture change, different clues", 18)
para(42, 539, W, "Both times, about a quarter of the picture changed. Only the book made the distance drop. At seven, the sensor still saw the far side. A moving light could explain the shadow.", 13.65, 20, lines=4)
note("The next evening", "Close the curtains before seven. Keep the tablet in the same spot. If the shadow disappears, you’ve found a good reason to check the lights outside.", 621)


page("The knock in the empty room", "First hunt", "Imagine you hear a knock. You look inside. Nobody’s there.")
art("activities", 42, 136, 271, 265, 2)
h(337, 176, "You have a mystery.", 17.6)
para(337, 208, 231, "Did the door move? Did a book slip? Could a ghost have come to visit?", 14.4, 21, lines=5)
para(337, 309, 231, "Your Ghost Trap can watch the room while you’re away. It leaves a trail of times and clues for you to follow.", 13.6, 19, lines=5)
rule(42, 422, 570, 422)
for i, (title, text) in enumerate([
    ("Watch", "Set the tablet where it can see the door. Give the room a few quiet seconds."),
    ("Catch", "The trap marks the time of a big change. This is a finding. It’s a clue to check."),
    ("Review", "Look at the clues from that second. Try to make the same thing happen again."),
]):
    x = X+i*181
    num(x, 458, i+1)
    h(x+31, 460, title, 16)
    para(x, 487, 158, text, 12.9, 18.4, lines=7)
note("Let’s make a mystery we can solve", "First, you’ll wave and tap the table. You know what made those clues. Once you can spot them, you’re ready to look for something new.", 614)


page("How the trap notices", "First hunt", "A sensor is a part of the tablet that can notice a change.")
screen("first-hunt-2", 42, 150, 290, (660, 115, 1252, 593))
h(355, 173, "Read the lines", 17)
para(355, 203, 214, "Each line shows one kind of change. Time moves from left to right. A tall point is a jump.", 13.5, 20, lines=6)
para(355, 323, 214, "In the example, two lines jump at the same time.", 13.5, 20, "B", teal, 4)
for i, (name, body) in enumerate([
    ("Sound", "The microphones listen. Sound uses decibels (dB). A louder clap gives a bigger number."),
    ("Vibration", "A tiny part called an accelerometer feels the tablet shake. A stronger shake gives a bigger number in milli-g (mg)."),
    ("Motion", "The camera looks for changes in the picture. A hand or a shadow can change part of the view."),
    ("Radio", "The tablet checks signals from nearby devices. A device that moves can change how strong a signal is."),
]):
    pair(425+155*(i//2), name, body, i % 2, 13.1, 6)


page("When does a clue count?", "First hunt", "A quiet room still makes sounds. The trap learns what’s usual there.")
screen("first-hunt-3", 42, 143, 330, (660, 115, 1252, 593))
tag(397, 181, "Quiet room")
label(396, 219, "36 dB", 29, "X", navy)
tag(397, 270, "Table knock", gold)
label(396, 310, "69 dB", 29, "X", navy)
para(397, 353, 166, "dB is short for decibels. Here it tells us the sound level.", 12.8, 18, lines=5)
h(42, 457, "A finding gets a time")
para(42, 488, W, "The knock was 33 dB above the quiet room. The trap was set to mark a jump of 15 dB. That’s called an alert limit. Our knock went past it.", 13.8, 20.5, lines=4)
para(42, 566, W, "The time 19:31:30 means 7:31 in the evening, plus 30 seconds. If we began at 19:31:00, the knock came half a minute into the hunt.", 13.5, 19, lines=3)
note("A number and a sound are different clues", "The number tells you how loud the knock was. To hear it later, save sound clips. Get permission first. Page 14 shows the switches.", 627, True)


page("Solve it with a second test", "First hunt", "A good test changes one thing. Keep the tablet and the light in place.")
art("activities", 42, 138, 245, 236, 3)
screen("first-hunt-13", 312, 158, 257, (660, 115, 1252, 593))
pair(416, "Test 1   /   Tap", "Tap the table. Sound jumps because the tablet hears the knock. Vibration jumps because the table shakes.", False, 13.4, 6)
pair(416, "Test 2   /   Clap", "Stand away from the table. Clap once. Sound jumps again. This time the Vibration line barely moves.", True, 13.4, 6)
para(42, 568, W, "That’s a useful difference. If a mystery knock looks like the first test, check what touched the table.", 14, 20, "B", teal, 3)
note("If the cause is still a mystery", "Keep the time and your best guess. Try again tomorrow. A clue can’t prove there’s a ghost, but it can give you a great reason to keep looking.", 631)


page("Find your way", "Contents", "Start with the story on page 2. For your first hands-on hunt, turn to page 11.")
assert n == CONTENTS
for i, (dest, title) in enumerate([
    (2, "How ghost hunting works"), (3, "Signs of a visitor"),
    (4, "Where did the energy go?"), (5, "A shadow at seven"),
    (11, "Find the card and ports"), (12, "Set up the tripod"), (13, "Find the controls on Home"),
    (14, "Set the timer and files"), (15, "Try a one-minute hunt"), (16, "Open or delete a finding"),
    (17, "Play sound and view photos"), (18, "Follow a motion trail"), (19, "Read two clues together"),
    (20, "Plan a longer hunt"), (21, "Try the extra tools"), (24, "Optional Port A sensors"),
    (25, "Optional U016 thermal camera"), (26, "Optional U172 doorway sensor"), (27, "Optional U028 thermometer"),
    (28, "Optional Port A findings"), (29, "Explore ghost lore"), (33, "Get the card ready"),
    (35, "Copy a hunt in Windows"), (37, "Copy a hunt in Linux"), (39, "Play a file on a computer"),
    (40, "Read the log"), (42, "Fix a problem"), (44, "Write in the hunt log"),
]):
    xx, yy = X+274*(i//14), 146+23*(i % 14)
    label(xx, yy, f"{dest:02d}", 11.6, "M", teal)
    label(xx+29, yy, title, 12.4, "B", ink, limit=225)
    c.linkRect("", "p"+str(dest), (xx, 786-yy, xx+252, 808-yy), thickness=0)
rule(42, 467, 570, 467)
screen("first-hunt", 43, 498, 279)
h(343, 509, "On the tablet", 18)
para(343, 535, 227, "Tap How to use on Home. Next takes you through First hunt. Ghost lore explores the stories. Topics lists the tools. Close keeps your place.", 13.3, 19.5, lines=7)
para(42, 687, W, "The screens show sample readings. Your readings can differ. The drawings show where to put the equipment.", 12, 17, color=slate, lines=2)


page("Find the ports", "Set up", "Turn the Tab5 until the red socket is on the right, as in the photo.")
tag(42, 159, "Universal Serial Bus (USB) ports and power button")
x, y, k = pic("photos/C145_10.webp", 42, 182, 528, 98, (225, 514, 1010, 662))
for a, title in [(346, "Power"), (472, "USB-A"), (619, "USB-C"), (745, "Headphones"), (872, "Port A")]:
    px = x+(a-225)*k
    color = red if title == "Port A" else teal
    rule(px, 266, px, 298, color, 1.3)
    dot(px, 266, 3, color)
    label(px, 315, title, 11.2, "B", color, "center")
para(42, 354, W, "Ask a grown-up to check the power. Leave the red Port A socket empty at first—it is only for optional future add-on sensors. See page 24.", lines=2)
rule(42, 403, 570, 403)
tag(42, 437, "Tiny Secure Digital memory card (microSD) slot")
x, y, k = pic("photos/C145_11.webp", 42, 459, 528, 71, (88, 534, 1091, 668))
for a, title, offset in [(469, "microSD card", -32), (589, "Tripod socket", 41)]:
    px = x+(a-88)*k
    dot(px, 505)
    rule(px, 505, px+offset, 541, teal)
    rule(px+offset, 541, px+offset, 554, teal)
    label(px+offset, 572, title, 12.2, "B", teal, "center")
note("Use the narrow black slot", "With the tablet off, ask a grown-up to insert the microSD card in the narrow slot. The round brass socket beside the slot takes the tripod screw.", 616)


page("Set up the tripod", "Set up", "Use the JOBY GorillaPod Custom 1K (JB01766) with the blue feet.")
x, y, k = pic("photos/joby.jpg", 42, 170, 192, 142, (572, 37, 1060, 398))
px, py = x+(831-572)*k, y+(135-37)*k
label(px, 156, "1/4-20 screw", 13, "B", teal, "center")
c.linkURL("https://www.bhphotovideo.com/c/product/1889283-REG/joby_jb01766_gorillapod_custom_1k_flexible.html",
          (px-44, 632, px+44, 650), relative=0, thickness=0)
rule(px, 166, px, py-5, teal, 1.4)
dot(px, py-5, 3)
x, y, k = pic("photos/C145_07.webp", 249, 168, 321, 137, (292, 443, 1115, 794))
px, py = x+(764-292)*k, y+(646-443)*k
label(499, 156, "Brass socket", 13, "B", gold, "center")
c.linkURL("https://shop.m5stack.com/products/m5stack-tab5-iot-development-kit-esp32-p4",
          (455, 632, 543, 650), relative=0, thickness=0)
rule(499, 166, 499, 183, gold, 1.4)
rule(499, 183, px+9, py-10, gold, 1.4)
dot(px+9, py-10, 3, gold)
px, py = x+(661-292)*k, y+(679-443)*k
rule(px, py+4, px-23, 295, teal, 1.4)
rule(px-23, 295, px-23, 304, teal, 1.4)
dot(px, py+4, 3)
label(px-23, 321, "Card slot", 12, "B", teal, "center")
rule(42, 343, 570, 343)
mounted_tab5(479, 369, 150)
h(42, 380, "Ask a grown-up for help", 17.5)
steps(416, [
    "Turn off the Tab5. Set the tripod on a low, steady table. Spread all three legs.",
    "Find the brass socket on the bottom edge of the Tab5. Match the screw to the socket.",
    "Ask a grown-up to hold the tablet. Turn the top wheel by hand. If the screw sticks, stop.",
    "Aim the lens beside the screen. Tighten the side knob. Check all three feet on the table.",
], w=316, gap=13, size=12.8, lead=17.6, bottom=622)
box(42, 641, 319, 74, wheat, 6)
label(56, 663, "Caution", 13.5, "X", gold)
para(56, 684, 292, "Keep a hand under the tablet until it stays steady. A loose tablet can fall.", 12.4, 17.4, lines=2)


page("Start on Home", "First hunt", "Press the power button. After the three-second title, Home opens.")
screen("home", y=139)
h(42, 474, "Top bar", 17)
h(318, 474, "Capture panel", 17)
para(42, 499, 250, "Tap How to use for lessons. Tap Review for saved hunts. The moon turns the screen red. The lock keeps the screen from turning.", 13, 18.8, lines=6)
para(318, 499, 252, "Look on the right when the screen is wide. Check for Card ready. Motion says On arm until you start the camera.", 13, 18.8, lines=6)
note("Read from left to right", "The lines show the last eight seconds. The newest readings appear on the right. Compare each line with its own quiet start.", 614)


page("Set up one minute", "First hunt", "Choose your files before you tap Arm all sensors.")
screen("timer", 42, 151, 243, (305, 116, 975, 671))
h(311, 164, "1   Set the timer", 17.5)
para(311, 194, 257, "On Home, tap Set timer. Tap + or - beside Hours and Minutes. Set 00 hours and 01 minute. Tap Use timer.", lines=5)
para(311, 307, 257, "For a longer hunt, choose any time from one minute to 24 hours.", 12.7, 18, color=slate, lines=3)
rule(42, 379, 570, 379)
screen("options", 42, 403, 243, (305, 116, 975, 671))
h(311, 416, "2   Choose your files", 17.5)
para(311, 445, 257, "Ask everyone before you record. On Home, tap Options. All three switches start ON. Check Save motion frames, Save photos and Save sound clips. Tap a switch to change it.", 13, 18.6, lines=5)
para(311, 550, 257, "Tap Apply. The tablet keeps your choices for later hunts, even after a restart.", 12.8, 18, "B", teal, 3)
note("To save readings without pictures or sound clips", "Turn all three switches OFF. Tap Apply. The tablet can still save readings and a grid of changes. Check the switches before each hunt.", 621, True)


page("A wave and a tap", "First hunt", "After you aim the camera, tap Arm all sensors. Watch Time left.")
art("activities", 42, 135, 215, 205, 2)
h(281, 163, "Before you start")
para(281, 194, 286, "Pick a quiet room with a grown-up. Aim the lens beside the screen at a door. Leave a lamp on. Keep pets and fans out of the view.", lines=5)
para(281, 303, 286, "Tap Trap Cam. Tap Live view to check the door. Go back to Home.", 13, 19, "B", teal, 3)
rule(42, 361, 570, 361)
for x, seconds, title, line1, i in [
    (42, "00:00:50", "Wave once", "Move your hand across the view. Then stand still.", 0),
    (316, "00:00:30", "Tap once", "Tap the table gently. Keep your hand out of the view.", 1),
]:
    art("activities", x, 378, 250, 160, i)
    label(x, 570, seconds, 16, "M", teal)
    label(x+99, 570, title, 15.4, "X", navy)
    para(x, 594, 251, line1, 12.7, 18, lines=3)
note("Start with ten quiet seconds", "Tap Arm all sensors. Stay still for ten seconds. Then wave and tap at the times above. Review opens at the end.", 635)


page("Open a finding", "Review", "Our hunt began at 19:31:00. At 19:31:10, the wave changed 24% of the view.")
screen("review", y=140)
steps(468, ["Tap Last capture for the newest hunt. Or tap Review and pick a start time.",
            "Tap the Motion row for your wave. Tap Timeline. A diamond marks each clue.",
            "Tap Star to bookmark a clue. Tap Starred to see your picks. Saved hunts keep your stars on the card."],
      gap=11, size=12.7, lead=17.5, bottom=565)
rule(42, 567, 570, 567)
screen("delete-finding", 43, 587, 164, (273, 105, 1007, 673))
h(227, 599, "Clear a test with a grown-up", 15.8)
para(227, 623, 341, "Make a backup first. Tap Delete. Delete finding removes one clue and its files but keeps the readings. Delete hunt removes the selected hunt folder. Check the time and file count.", 12.3, 16.8, lines=4)
para(227, 694, 341, "Tap Cancel to keep everything. To confirm, tap your choice again. You cannot undo a deletion.", 12, 16.3, "B", gold, 2)


page("Listen to a finding", "Review", "A sound level tells you how loud a sound was. A clip lets you hear it.")
screen("linked", y=141)
steps(473, ["Tap a row with a saved sound. Tap Play sound. Tap Stop sound to stop early. Listen once before you compare notes.",
            "If View photo appears, tap it to see the picture for that second. Check the edges for a hand, a pet or a shadow.",
            "Tap All readings for the numbers. Write down the time, the sound level and what you heard."],
      gap=9, bottom=607)
note("If you only have a sound level", "Before your next hunt, ask everyone for permission. On Home, tap Options. If Save sound clips is OFF, turn it ON. Tap Apply.", 615, True)


page("Follow the motion", "Review", "In this test a book moves. Orange marks new changes. Blue trails fade.")
screen("motion-replay", y=140)
pair(479, "Trace the path", "Tap a Motion row. Tap Motion replay. Trails shows the path. Tap Pause. Drag the bar to follow the book. Tap Resume. At the end, tap Replay to start again.", lines=6)
pair(479, "Look behind the trail", "Tap Camera to hide the trails. A shadow can make a trail too. During a gap, the last picture stays on screen. A label gives its time.", True, lines=6)
note("When does the clip start and stop?", "A clip can start up to two seconds before the first motion trigger. It ends when motion stays low for about two seconds. It can end sooner if you stop the hunt, the log ends or the card runs low on space.", 611)


page("One tap, two clues", "Review", "Use the same second to compare Sound and Vibration.")
screen("all-readings", y=139)
steps(472, ["Tap Findings. Tap 2+ sensors. Pick the tap at 19:31:30. Tap All readings. Use -1 s and +1 s to check the seconds on each side.",
            "Sound rose to 69 dB. Vibration reached 99 mg. Motion stayed at 0%. A single table tap can make both lines jump.",
            "Try a clap away from the table. Keep your hands out of the view. Compare the shake from the clap with the shake from the tap."],
      size=13, lead=18.4, bottom=608)
note("A clue worth keeping", "If the clap makes a loud sound with little shake, you found a way to tell two sounds apart. Write the difference on page 44.", 623)


page("Plan a longer hunt", "Capture", "Keep the tablet still. Use steady light. Let a grown-up check the power.")
screen("capture", 43, 148, 243, (833, 152, 1268, 711))
h(310, 169, "Leave the trap", 18)
para(310, 197, 258, "Ask everyone before you record. On Home, tap Until I stop or set a timer. Check the card and all three switches. Tap Arm all sensors.", lines=5)
para(310, 303, 258, "After 30 seconds, the screen dims. The hunt continues. Tap once to brighten the screen.", lines=5)
para(310, 401, 258, "To finish early, tap Stop and save. Wait for Review.", 13, 19, "B", teal, 3)
rule(42, 477, 570, 477)
h(42, 504, "Adjust one limit", 17)
para(42, 531, 273, "Tap Alert limits on Home. For fewer findings, tap + on one row. For smaller changes, tap -. Tap Apply. Try the same test again.", 12.9, 18, lines=6)
screen("alert-limits", 339, 493, 227, (287, 78, 993, 701))
para(42, 647, 272, "The usual wait is eight seconds. Two quick taps can give one finding. The tablet still saves readings during the wait.", 12.4, 17.5, color=teal, lines=5)


def tools(title, sub, items, tip, msg):
    page(title, "Tools", sub)
    for i, (image, name, body, result) in enumerate(items):
        y = 150+i*241
        if i:
            rule(42, y-21, 570, y-21)
        screen(image, 43, y, 249)
        para(43, y+164, 249, result, 12.1, 17.2, "B", teal, 3)
        h(314, y+16, name, 18)
        para(314, y+45, 255, body, 13, 18, lines=10)
    note(tip, msg, 622)


tools("Watch and listen", "An electronic voice phenomenon (EVP) is a mystery voice in a recording.", [
    ("pke-meter", "A sensor score", "In stories, psychokinetic energy (PKE) moves things. Tap PKE Meter. Tap Zero. Move a book past the lens. Tap Hold to pause, or Resume for new readings. Turn Geiger off to Geiger on for faster clicks as the score rises.",
     "The score is 36 out of 100. Peak shows the highest score so far."),
    ("evp-lab", "EVP Lab", "Ask before you record. Tap Record 5 s. Hum a low note, then a high note. Try Play 1x, Play 0.5x and Reverse. Browse saved clips to replay older tests. Headphones unlock Headphone boost off and on.",
     "High notes leave marks near the top. Loud notes leave bright marks."),
], "Listen like a partner", "Write your answers before you share them. A word that appears only in reverse can come from the way the sound plays.")


tools("Catch a wave or a shake", "Ask everyone first. Both tools can take a photo.", [
    ("trap-cam", "Trap Cam", "Use Live view to aim. Motion glow marks changes. Motion only hides the room. Red night tints the camera view. Tap Take photo or Arm trap. Tap any of the four photo thumbnails to inspect it full-size.",
     "At 20% motion, the armed trap takes a photo. Tap Disarm to stop."),
    ("music-box", "Music Box", "Set the tablet on a steady table. Choose Medium. Tap Arm music box. Wait three seconds. Tap the table gently. A strong tap can start a chime and a photo. Tap Disarm to stop.",
     "A 102 mg peak is above the Medium limit of 45 mg."),
], "Try a lighter tap", "Light responds to a smaller shake. Heavy takes a bigger shake. Reset peak clears the peak and count. Test chime plays the sound.")


tools("Check nearby signals", "Radio frequency (RF) tells how fast radio waves repeat.", [
    ("rf-drain", "RF & Drain", "Use Internal 3D. To check signals at 2.4 gigahertz (GHz), tap Rescan 2.4 GHz. Wait for Wi-Fi. Tap Lock baseline. Scan again. Watch the power use. Move a nearby device. Try one more scan.",
     "The signal changed by 1 decibel (dB). The tablet uses 3137 milliwatts (mW)."),
    ("port-a", "Optional Port A", "Port A sensors are optional (leave Port A empty at first, or tap Bench sim to practice!). With an optional magnetic sensor, tap Zero magnetic field and move near a speaker or fan to watch the electromagnetic field (EMF) rise.",
     "Practice or optional sensor: 10.4 milligauss (mG)."),
], "Know which number to use", "Chip temperature tells you how warm the tablet gets inside. Optional Port A thermal add-ons (or Bench sim practice) check wall surfaces.")


page("Connect to Port A", "Optional sensors", "Optional future add-on sensors (not needed at first! Use one at a time).")
tag(42, 154, "Tab5 edge")
tag(391, 154, "Sensor end")
pic("photos/C145_10.webp", 42, 166, 286, 124, (653, 516, 1007, 667))
pic("photos/U172_04.webp", 380, 161, 143, 139, (190, 140, 610, 675))
for px, tx, end in [(218, 274, 312), (452, 289, 312)]:
    rule(px, tx, px, end, red, 1.3)
    dot(px, tx, 3, red)
    label(px, 329, "Red socket", 12.5, "B", red, "center")
pic("photos/grove_cable_01.webp", 43, 348, 229, 160, (110, 255, 689, 666),
    [(110, 255), (689, 255), (689, 590), (470, 590), (470, 666), (110, 666)])
label(158, 524, "Grove cable with two white plugs", 11, "B", slate, "center")
steps(368, ["Turn the tablet off. Find the red socket beside the round headphone jack.",
            "Line up the ridges on the plug with the slots. Push the plug in gently.",
            "Fit the other plug into the red socket on the sensor. Keep the cable loose."],
      x=291, w=279, gap=9, size=12.4, lead=17.1, bottom=534)
rule(42, 548, 570, 548)
for i, (model, name) in enumerate([("U016", "Optional thermal"), ("U172", "Optional doorway"), ("U028", "Optional spot IR")]):
    x = 46+177*i
    pic("photos/"+model+"_03.webp", x, 558, 74, 84, (120, 129, 679, 667))
    label(x+80, 594, model, 14, "M", navy)
    label(x+80, 614, name, 10, "B", teal)
para(42, 672, W, "No add-on yet? Leave Port A empty and tap Bench sim to practice! With an optional sensor connected, keep Bench sim off, tap its tab (in portrait view, all three stack) and check Sensor connected.", 13, 18.8, lines=3)


def sensor_page(title, sub, model, mode, shot, scenes, actions, tip, msg):
    page(title, "Optional Port A   /   "+model, sub)
    if model == "U016":
        pic("photos/U016_06.webp", 43, 135, 77, 79, (253, 126, 520, 419))
    else:
        pic("photos/"+model+"_03.webp", 43, 139, 77, 72, (130, 135, 675, 665))
    key(138, 160, "Port A")
    label(222, 181, ">", 16, "M", slate)
    key(247, 160, mode, teal)
    label(568, 181, model, 18, "M", navy, "right")
    if len(scenes) == 1:
        art("sensors", 42, 217, 220, 210, scenes[0])
        screen(shot, 280, 236, 288)
    else:
        for i, index in enumerate(scenes):
            art("sensors", 41+i*126, 244, 124, 124, index)
        screen(shot, 302, 236, 266)
    steps(458, actions, gap=10, size=13.1, lead=18.5, bottom=605)
    note(tip, msg, 621)


sensor_page("See a warm hand", "If you have an optional U016 thermal camera, try making a heat map.",
            "U016", "Thermal sensor", "u016", [0], [
    "Connect the optional camera (or turn Bench sim on to practice). Tap Port A. Tap Thermal sensor.",
    "Aim at a wall. Hold up a hand. Read the temperature in degrees Celsius (°C).",
    "Move your hand slowly. Watch the yellow patch move across the heat map.",
    "For a second test, take your hand away. Watch the patch disappear.",
], "Example   /   A hand moves to the right",
    "The lowest spot reads 20.9 °C. The yellow hand is warmer. Capture keeps the lowest and highest readings each second. You see the map only during the live test.")


sensor_page("Watch a doorway", "If you have an optional U172 doorway sensor, try the book test.",
            "U172", "Tripwire", "tripwire-crossing", [1], [
    "Ask first. Optional Tripwire can sound an alarm and take a photo. Have a grown-up keep cables outside the path.",
    "Aim the two small windows across the doorway. Tap Port A. Tap Tripwire. Start at 400 millimeters (mm) or more.",
    "Tap Arm tripwire. Hold a book partway across the opening. Look for Crossing detected. Tap Disarm tripwire. Move the book away.",
], "Example   /   The book comes closer",
    "The far side was 1250 mm away. The book was 550 mm away. That is 700 mm closer. A door that swings open can make the distance change too.")


sensor_page("Find a warm spot", "If you have an optional U028 non-contact infrared thermometer, try a book.",
            "U028", "Thermal sensor", "u028", [2, 3], [
    "With the optional U028 connected, tap Port A, then Thermal sensor. Hold the silver end close to a book cover.",
    "Write down Object temperature. Rest a hand on the cover for one minute.",
    "Lift your hand. Aim at the same spot from the same distance. Write down the new number. Check again after another minute.",
], "Example   /   The book keeps some heat",
    "The cover reads 26.7 °C. Ambient reads 22.4 °C near the sensor. Compare the cover with its first reading. A warm spot can last after a hand moves.")


page("Read a Port A finding", "Optional Port A", "If you have an optional U172 doorway sensor, try a hunt with the alarm off.")
screen("port-findings", y=141)
steps(473, ["Keep Bench sim off and check for Sensor connected. Go to Home. Tap Arm all sensors. Keep the view clear for at least three seconds.",
            "Open Review. Tap Port A if you see it. Time of flight (ToF) tells how long light takes to go out and back. The tablet uses that time to find the distance.",
            "Tap All readings to check any second. A missing sensor name means the tablet has no reading from that sensor for that second."],
      size=12.9, lead=18, gap=10, bottom=605)
note("Example   /   Two sensors saw one change", "Motion reached 24%. At the same time, the distance fell to 550 mm. A book moving into view could explain both changes. Try the test again.", 618)


def story(title, sub, quadrant, intro, entries):
    page(title, "Ghost lore", sub)
    art("visitors", 41, 132, 232, 222, quadrant)
    tag(296, 172, "From the storybook", gold)
    para(296, 206, 268, intro, 14.2, 21, "B", navy, 7)
    for i, (name, clue) in enumerate(entries):
        y = 372+i*119
        rule(42, y, 570, y)
        h(42, y+26, name, 16.5)
        para(42, y+51, W, clue, 13.1, 18.3, lines=4)


story("The visitor who knocked", "A mystery sound is a good reason to check more than one line.", 0,
      "Some ghost hunters listen for a soft reply or a knock from an empty room. Imagine a visitor who can only tap a message on the table.", [
    ("Sound   /   A voice in the noise",
     "Some hunters call a mystery voice on a recording an electronic voice phenomenon (EVP). Use EVP Lab to record a quiet room. Write what you hear before you swap notes. A fan can sound like a whisper."),
    ("Vibration   /   Footsteps on the floor",
     "In ghost stories, footsteps cross empty rooms. A real step can shake the table. Music Box feels the shake. Try a step near the table, then a step farther away. More milli-g (mg) means a stronger shake."),
    ("Sensor changes   /   A rising score",
     "In stories, psychokinetic energy (PKE) can move a book without a touch. Your PKE Meter adds up changes in sound, shakes, motion and radio signals. A score of 73 is not a 73% chance of a ghost."),
])


story("A shadow in the doorway", "If the picture changes, see whether the distance changes too.", 1,
      "Some hunters watch a doorway because people report seeing shapes pass from one room to another. They hope two sensors will catch the same crossing.", [
    ("Motion   /   A passing shape",
     "A moving shape can leave a path on the grid. Move a book across the camera view. Then hold the book out of view and let only its shadow cross. Compare the two replays. Both can show a path."),
    ("Brightness   /   A mysterious flash",
     "Some stories describe floating lights. Brightness tells you how light the picture is. A passing car can light up a wall. Close the curtains and try again. A flash can make many motion squares light up together."),
    ("Optional Tripwire   /   An unseen visitor",
     "You only need the camera for doorway hunts! If you have an optional U172 doorway sensor (or try Bench sim), see page 26. A book or swinging door makes the light pulse return sooner."),
])


story("Where did the heat go?", "A cold patch, a warm mark and a hot chip tell three different stories.", 2,
      "One ghost story says a spirit borrows heat to make a sound or move. That’s why some hunters look for a cold spot just when they hear a knock.", [
    ("Optional thermal camera   /   A cold spot",
     "If you have an optional U016 thermal camera (or try Bench sim), compare the wall near a window with the wall farther away. A cool patch beside the glass is an ordinary cold wall surface."),
    ("Optional spot thermometer   /   A warm touch",
     "Some hunters look for heat where a visitor might have touched an object. If you have an optional U028 non-contact infrared thermometer, try page 27 to time how long a handprint lasts."),
    ("Chip temperature   /   A warm tablet",
     "A hunter who suspects a warm spot needs to know where the heat came from. The chip is the tiny computer inside the tablet. Compare its reading at startup and later. A busy chip can warm up in a cool room."),
])


story("The curious case of the signal", "Try these tests with the tablet in the same place each time.", 3,
      "Some people tell stories about radios crackling or batteries running down when a ghost comes near. That gives us three different things to check.", [
    ("Radio   /   A signal changes",
     "Wi-Fi and Bluetooth Low Energy (BLE) use radio waves. The counts tell you how many networks and devices a scan found. Move a nearby device. Scan again. A change in dB can mean a stronger or weaker signal."),
    ("Power drain   /   A hungry battery",
     "One idea is that a spirit takes power from a battery. The tablet shows its own power use in milliwatts, or mW. Compare readings before and after a scan. A busy tablet can use more power all by itself."),
    ("Optional EMF add-on   /   An invisible field",
     "Some hunters think a ghost disturbs a magnetic field. With an optional Port A magnetic sensor (or Bench sim), open the electromagnetic field (EMF) meter, tap Zero magnetic field, and test near a speaker or fan."),
])


page("Take a hunt to a computer", "Computer   /   Prepare", "Work with a grown-up. Use a microSD reader that fits your computer.")
screen("all-readings", y=139)
steps(472, ["Stop the hunt. Wait for Review. Tap the finding. Tap All readings. Write down the session number from Sessions and the elapsed time.",
            "Copy the path for the wave sound file (WAV) if you see one. A path tells you which folders to open. For a picture, tap View photo.",
            "Return to Home. Ask a grown-up to turn the tablet off. Take out the microSD card. Fit the card in the reader."],
      size=13, lead=18.3, gap=10, bottom=609)
note("Caution", "If the computer asks to format or erase the card, select Cancel. Formatting can remove every hunt on the card.", 624, True)


def filetree(y):
    box(42, y, W, 204, ice, 8)
    entries = [
        (0, "GT", "All hunts on the card"),
        (1, "00000003", "Session 3"),
        (2, "LOG.CSV", "Comma-separated values (CSV)"),
        (2, "M00", "First ten minutes"),
        (3, "00010.GRD", "Four-second grid of changes"),
        (3, "00010.RGB", "Red, green and blue (RGB) frames"),
        (3, "00010.BMP", "Bitmap photo at 10 seconds"),
        (3, "00030.WAV", "Sound clip at 30 seconds"),
    ]
    for i, (level, name, desc) in enumerate(entries):
        yy = y+23+22*i
        xx = 60+26*level
        if level:
            rule(xx-15, yy-19, xx-15, yy-4, teal)
            rule(xx-15, yy-4, xx-4, yy-4, teal)
        label(xx, yy, name, 13, "M", navy)
        label(290, yy, desc, 12.6, "R", ink)
    rule(97, y+60, 97, y+83, teal)
    rule(123, y+105, 123, y+155, teal)


page("Match the time to a file", "Computer   /   Prepare", "Read from left to right. Start in the Ghost Trap (GT) folder.")
filetree(145)
h(42, 389, "Follow the tap at 19:31:30")
para(42, 418, W, "The hunt began at 19:31:00. The tap came 30 seconds later. The file name uses five digits for the seconds. The folder uses eight digits for the session.", lines=3)
sequence(479, "GT", "00000003", "M00", "00030.WAV")
para(42, 546, W, "The Tab5 calls the card /sdcard. Manual EVP Lab clips (/sdcard/EVP_*.WAV) and Trap Cam photos (/sdcard/EVID_*.BMP) sit at the card root outside GT.", 12.9, 18.6, lines=3)
note("One-click folder reader or manual lookup", "GhostTrap.html and tools/motion-viewer.html open hunt folders directly. Manually, each M folder covers 10 minutes: 610 seconds is in M01 as 00610.WAV.", 614)


def shortcut(y, a, b, meaning):
    x = key(42, y, a)
    label(x+10, y+20, "+", 15, "B", slate)
    x = key(x+28, y, b)
    label(x+18, y+20, meaning, 12.8, "B", teal, limit=570-x-18)


def computer(title, section, sub, shortcut_data, steps_list, note_title, note_body, start=1):
    page(title, section, sub)
    shortcut(146, *shortcut_data)
    steps(216, steps_list, start=start, gap=14, size=13.2, lead=19.2, bottom=597)
    note(note_title, note_body, 610, size=13)


computer("Copy a hunt in Windows", "Windows 11   /   1 of 2",
         "First make a private folder on the computer. Keep the card unchanged.",
         ("Windows", "E", "Open File Explorer."), [
    "Plug in the reader. Press the Windows key and E together. File Explorer opens.",
    "Click This PC on the left. Under Devices and drives, find the new card. Check its size with a grown-up.",
    "Double-click the card. Look for a folder named GT. If you do not see GT, check that you opened the card.",
    "Select GT (hold Ctrl to include any EVP_*.WAV or EVID_*.BMP files at the top of the card). Press Ctrl and C together to copy them.",
    "Click Documents on the left. If Documents syncs online, ask a grown-up to choose a private folder on the computer.",
    "Click New. Select Folder. Type Hunt 01. Press Enter. If the name is in use, choose a new number.",
    "Double-click Hunt 01. Press Ctrl and V together. Let the copy finish.",
], "Check your copy before you eject the card",
    "Look for GT inside Hunt 01. The address bar should show Hunt 01. If Windows asks to replace files, cancel. Try an empty folder.")


computer("Find the Windows copy", "Windows 11   /   2 of 2",
         "Work in the folder you made on the computer.",
         ("Ctrl", "V", "Paste the folder you copied."), [
    "In Hunt 01, double-click GT. Open the folder for your session. For session 3, double-click 00000003.",
    "On the File Explorer toolbar, click View. Choose Show. Select File name extensions. Look for LOG.CSV.",
    "If you saved a clip, open the M folder from page 34. Look for the WAV file. Check that the file size is more than zero.",
    "Close any windows that show the card. Wait for all copy progress bars to finish.",
    "Near the clock, click the up arrow if needed. Right-click Safely Remove Hardware and Eject Media.",
    "Select Eject for your card reader. Wait for the safe removal message. Then unplug the reader.",
    "Open your copy of Hunt 01 again. Continue on page 39 to hear a clip or see a photo.",
], "If you cannot find the eject control",
    "In File Explorer, open This PC. Right-click the card. If Eject appears, select it. If Windows says the card is busy, leave the reader connected.", 8)


computer("Copy a hunt in Linux", "Linux   /   1 of 2",
         "Use Files on GNOME, Dolphin on KDE or Thunar on Xfce.",
         ("Ctrl", "C", "Copy the selected folder."), [
    "Plug in the reader. Open your file manager from the applications menu.",
    "Look in the left sidebar. In Dolphin or Thunar, look under Devices. Click the card name or size. Ask a grown-up to check the size.",
    "Select the GT folder (plus any root EVP_*.WAV or EVID_*.BMP files you recorded outside a hunt). Press Ctrl and C together to copy them.",
    "Click Home on the left. Choose a private folder on the computer. Keep the copy out of shared folders.",
    "Right-click an empty space. Choose New Folder or Create New, then Folder. Type Hunt 01. Press Enter.",
    "Open Hunt 01. Press Ctrl and V together. Wait for the copy to finish. A folder named GT should appear.",
    "Open GT in Hunt 01. Open your session folder. Look for LOG.CSV and any M folders.",
], "Keep the card as your original",
    "Copy the whole GT folder. If a copy already exists, use a new folder name. If the card is hard to identify, stop and ask a grown-up.")


computer("Check the Linux copy", "Linux   /   2 of 2",
         "Find your copy under Home. Then disconnect the card safely.",
         ("Ctrl", "L", "Show the location in the file manager."), [
    "Press Ctrl and L together. Check that the location points to your Hunt 01 folder. Press Esc to return to the files.",
    "For the sample tap, open GT, then 00000003, then M00. Find 00030.WAV. For your hunt, use the path from page 33.",
    "Right-click the file. Choose Properties. Check that the file has data. Close Properties.",
    "Close any files or windows that use the card. Wait for the copy to finish.",
    "In Files, click the eject icon beside the card. In Dolphin or Thunar, right-click the card. Choose Safely Remove, Eject or Unmount.",
    "Wait for the computer to say you can remove the card or for the card to disconnect. Then unplug the reader.",
    "Return to Hunt 01 under Home. Open your copy of GT. Continue on page 39.",
], "If Linux says the card is busy",
    "Cancel the request. Close any app that has a file open on the card. Try again. Leave the card connected until the computer releases it.", 8)


page("Play your saved clues", "Computer   /   Playback", "Use the copy on the computer. Open your session and the correct M folder.")
sequence(143, "Hunt 01", "GT", "00000003", "M00")
h(42, 215, "Sound clip")
steps(246, ["Turn the volume down. Double-click 00030.WAV. If nothing plays, right-click the file. Choose Open with.",
            "In Windows, choose Media Player. In Linux, choose an installed audio player. Click Play.",
            "Write what you hear before your partner listens. Play the clip again. Listen for a second sound just before the tap."], gap=11, bottom=393)
rule(42, 410, 570, 410)
h(42, 447, "Photo")
steps(478, ["For the wave, double-click 00010.BMP. If a list appears, choose Photos in Windows or an image viewer in Linux.",
            "Zoom in on the edges. Check for a hand or a shadow. Compare the picture with the Motion replay on the Tab5."], start=4, gap=11, bottom=596)
note("Motion replay on Windows or Linux", "Open local tools/motion-viewer.html in a browser (Ctrl+O). Click Open hunt folder, or click Open clip or GRD for a standalone .GRD grid or 00010.RGB (plus .RG1 to .RG8). Only older clips need Add GRD file.", 576, size=12.6)
viewer = "Get tools/motion-viewer.html on GitHub (download ZIP or Save Link As)"
label(58, 697, viewer, 11.1, "B", teal)
end = 58 + width(viewer, "B", 11.1)
rule(58, 700, end, 700, teal, .65)
c.linkURL("https://github.com/sweet-cicero/Tab5Projects",
          (58, 88, end, 109), relative=0, thickness=0)

page("Read the log", "Computer   /   LOG.CSV", "GhostTrap.html opens LOG.CSV in one click, or inspect the text directly.")
h(42, 157, "One-click browser view or quick text look", 18)
steps(191, [
    "For a 1-click view with zero math, open GhostTrap.html (or tools/motion-viewer.html) and select Open Tab5 SD folder or LOG.CSV.",
    "To inspect raw text, right-click LOG.CSV and select Open with (Notepad on Windows, or Text Editor / Kate on Linux).",
    "Line 1 shows the start time, line 2 names the columns, and the first number on each row is seconds since start. Close without saving.",
], gap=10, size=12.9, lead=18.2, bottom=344)
rule(42, 361, 570, 361)
h(42, 398, "Easier to read in a grid", 18)
steps(430, [
    "If you have LibreOffice Calc, open it. Choose File, then Open. Select the copy of LOG.CSV. Wait for Text Import.",
    "Set From row to 2. Select Separated by. Check Comma only. Leave Merge delimiters off. Choose Text for the last column.",
    "Check the preview. The first box should say elapsed_s. Click OK. Find 30 in column A. Use page 41 to read across.",
], gap=10, size=13, lead=18.5, bottom=587)
note("Check the time, not the row number", "In a complete log, time starts at zero. The row number also counts the headings. Use elapsed_s to match the reading to a file.", 620)


page("Decode a reading", "Computer   /   For grown-ups", "These are the columns in a GT3 log. Read across a single row.")
columns = [
    ("A", "elapsed_s", "Seconds from the start of this session."),
    ("B", "available", "Sensors with fresh readings. Check this before using a zero."),
    ("C", "sources", "Sensors that started this finding. Zero means no new finding."),
    ("D", "sound_dB10", "Divide by 10. A value of 690 means 69 dB."),
    ("E", "vibration_mg", "Shake in mg. Compare with the quiet seconds."),
    ("F / G", "motion / light", "Percent of the view that changed and picture brightness."),
    ("H / I", "Wi-Fi / BLE", "Size of each signal change in dB. Either direction counts."),
    ("J / K", "counts", "Wi-Fi networks and Bluetooth devices found in a scan."),
    ("L", "peak", "The combined score from 0 to 100."),
    ("M / N / O", "grid / bmp / wav", "A 1 marks a saved grid, photo or sound clip."),
    ("P", "findings", "Total findings so far in this session."),
    ("Q / R", "cool / warm", "Optional Port A thermal camera: divide by 10 for °C."),
    ("S / T", "spot / dist", "Optional spot IR (°C x 10) & doorway distance (mm)."),
    ("U", "emf_mG", "Optional Port A magnetic sensor: milligauss (0 if empty)."),
    ("V", "crc32", "A cyclic redundancy check helps spot a damaged row."),
]
for i, (letter, name, meaning) in enumerate(columns):
    top = 139+i*27
    if not i % 2:
        box(42, top, 528, 27, ice)
    label(49, top+17.8, letter, 10.8, "M", teal)
    label(118, top+17.8, name, 10.6, "M", navy)
    label(235, top+17.8, meaning, 10.4, "R", ink, limit=331)
tag(42, 570, "Add the sensor codes in columns B and C")
para(42, 594, W, "Sound 1   /   Vibration 2   /   Motion 4   /   Wi-Fi 8   /   BLE 16\nOptional   /   Thermal 32   /   Spot IR 64   /   Doorway 128   /   EMF 256", 12.2, 18, "B", navy, 2)
note("Example   /   The tap at 30 seconds", "If C is 3, Sound and Vibration reached their limits together. Add 1 and 2 to get 3. If O is 1, look for 00030.WAV in M00.", 634, size=12.4)


page("When something looks odd", "Field checks", "Try one change at a time. Repeat the same test after each change.")
for i, (name, reply) in enumerate([
    ("Check card", "Open Review. Tap Refresh. Go back to Home. Without a card, use 1 min test. Read the results before you leave. The test saves no files."),
    ("The screen went dim", "During a hunt, the screen dims after 30 seconds. Tap once to brighten it. The timer keeps running. If the screen stays dark, ask a grown-up to check the power."),
    ("No findings", "Tap All readings. You now have a quiet test to compare with the next hunt. Try a wider wave. Leave at least eight seconds between tests."),
    ("Too many findings", "Look for fans, pets and flickering lights. On Home, tap Alert limits. Tap + beside the line that jumps too often. Tap Apply."),
    ("No motion clip", "If the hunt has a grid, tap Grid to see four seconds of changes. If you have only a photo and a grid, tap Trails to see changes over the photo. Check Options and free card space."),
    ("No sensor on Port A", "Port A is optional—leave it empty at first, or turn Bench sim on to practice! With an optional add-on sensor, connect one at a time, keep Bench sim off and look for Sensor connected."),
]):
    top = 151+96*i
    rule(42, top-15, 570, top-15)
    h(42, top+9, name, 15.6)
    para(42, top+32, W, reply, 12.45, 17.4, lines=3)


page("Notes for grown-ups", "Reference", "Use these checks before a long hunt. Links open in a digital copy.")
for i, (name, body) in enumerate([
    ("Power and privacy", "Start with a supervised short test. Check the tripod and power. Keep cables out of the walkway. Ask everyone before using the camera or microphones. Keep the files private."),
    ("The long hunt", "New motion clips use 160 x 90 pixels at 15 frames per second. Allow about 26 megabytes per minute of motion. Below 11 mebibytes (MiB) free, color recording stops. Below 9 MiB, new media stops. Every eight hours the tablet needs 8 MiB for a new log."),
    ("Optional Port A add-on sensors", "No extra sensors are needed—all core hunts work out of the box, and Bench sim previews Port A tools. With an optional U016 or U028 add-on, a 3 °C change starts a finding; an optional U172 triggers below 72% distance; an optional U134 triggers at 25 mG."),
    ("Pictures and measurements", "The cover and setup page combine photos of the Tab5 and the tripod. The screens show sample readings. The ghost drawings illustrate stories. The sensors cannot identify a ghost."),
]):
    y = 154+i*102
    h(42, y, name, 15.8)
    para(42, y+23, W, body, 12.15, 16.7, lines=4)
rule(42, 545, 570, 545)
tag(42, 570, "Photo credits, product information and further reading")
links = [
    ("M5Stack  /  Tab5 photos", "https://docs.m5stack.com/en/core/Tab5"),
    ("M5Stack  /  Grove cable", "https://docs.m5stack.com/en/accessory/cable/Grove_Cable"),
    ("M5Stack  /  U016 thermal", "https://docs.m5stack.com/en/unit/Unit_Thermal"),
    ("M5Stack  /  U172 doorway", "https://docs.m5stack.com/en/unit/Unit_ToF4M"),
    ("M5Stack  /  U028 infrared", "https://docs.m5stack.com/en/unit/Unit_NCIR"),
    ("LDLC  /  JOBY tripod photo", "https://www.ldlc.com/en/product/PB00561509.html"),
    ("Microsoft  /  Explorer", "https://support.microsoft.com/en-us/windows/experience/fileexplorer/file-explorer-in-windows"),
    ("Microsoft  /  Eject", "https://support.microsoft.com/en-us/windows/hardware/safely-remove-hardware-in-windows"),
    ("GNOME  /  Copy files", "https://help.gnome.org/gnome-help/files-copy.html"),
    ("GNOME  /  Eject", "https://help.gnome.org/gnome-help/files-removedrive.html"),
    ("KDE  /  Dolphin", "https://docs.kde.org/stable_kf6/en/dolphin/dolphin/command-reference.html"),
    ("LibreOffice  /  CSV", "https://help.libreoffice.org/latest/en-US/text/shared/00/00000208.html"),
    ("D. Wise  /  Ghost hunting", "https://libraetd.lib.virginia.edu/downloads/2b88qc97p?filename=1_Wise_Daniel_2020_PHD.pdf#page=73"),
    ("Frontiers  /  Cold spots", "https://www.frontiersin.org/journals/psychology/articles/10.3389/fpsyg.2020.01328/full"),
    ("Wiley  /  Hearing voices", "https://onlinelibrary.wiley.com/doi/full/10.1002/acp.3068"),
    ("McGill  /  Field tests", "https://www.mcgill.ca/oss/article/critical-thinking-pseudoscience-technology/how-be-better-ghost-hunter"),
    ("B. Radford  /  Batteries", "https://skepticalinquirer.org/2021/01/do-blinky-batteries-prove-ghosts/"),
    ("Project Zero  /  Observation", "https://pz.harvard.edu/resources/see-think-wonder"),
]
for i, (name, url) in enumerate(links):
    x, y = 42 + 179*(i//6), 595 + (i % 6)*22
    label(x, y, name, 10.45, "B", teal, limit=168)
    w = width(name, "B", 10.45)
    rule(x, y+2, x+w, y+2, line, .75)
    c.linkURL(url, (x, 789-y, x+w, 805-y), relative=0, thickness=0)


page("My hunt log", "Field notes", "Make a copy of this page for each hunt. Write down quiet tests too.")
for y, a, b in [(160, "My name", "Date"), (205, "Room", "Start time"), (250, "Partner", "Session")]:
    for x, name in [(42, a), (315, b)]:
        label(x, y, name, 12, "B", teal)
        rule(x+77, y+2, x+250, y+2, slate, .8)
h(42, 298, "What I plan to test", 16)
rule(42, 334, 570, 334, slate, .8)
box(42, 361, W, 30, ice)
for i, (x, name) in enumerate([(50, "Time"), (145, "What changed"), (326, "What I heard or saw")]):
    label(x, 381, name, 11.8, "B", navy)
for i in range(5):
    rule(42, 391+41*i, 570, 391+41*i)
for x in [136, 317]:
    rule(x, 361, x, 555)
h(42, 591, "My best guess", 16)
rule(42, 627, 570, 627, slate, .8)
h(42, 669, "One thing I’ll change next time", 16)
rule(42, 708, 570, 708, slate, .8)

assert n == PAGE_COUNT
c.save()
print(f"{n} pages in {OUT.name}")
