"""Custom vector illustrations, hardware photo callouts, and UI screen overlays for Donnie's GhostTrap Manual."""

from __future__ import annotations

import io
import json
import math
from functools import lru_cache
from pathlib import Path
from typing import Iterable

from PIL import Image, ImageDraw
from reportlab.lib.colors import Color, HexColor
from reportlab.lib.utils import ImageReader

MANUAL_DIR = Path(__file__).resolve().parent
DOCS_DIR = MANUAL_DIR.parent
GUIDE_DIR = DOCS_DIR / "guide"
PHOTOS_DIR = GUIDE_DIR / "photos"
ART_DIR = GUIDE_DIR / "art"
SCREENS_DIR = MANUAL_DIR / "screens"

# "Ghost Detective Field Handbook" Color System
PALETTE = {
    "page_bg": "#FAF7F0",        # Warm off-white parchment-slate (easy on home ink, crisp on screen)
    "card_bg": "#FFFFFF",        # Pure crisp card white
    "panel_bg": "#F1F5F4",       # Cool pale field-slate card fill
    "obsidian": "#0D1B2A",       # Deep midnight-obsidian header banner
    "obsidian_mid": "#162B40",   # Secondary dark slate-navy
    "ink": "#182838",            # Primary body ink (high contrast on parchment & white)
    "muted": "#4A6074",          # Secondary caption/label slate
    "line": "#CBD7DF",           # Crisp rule / card border
    "line_soft": "#E2E8EC",      # Subtle divider line
    "emerald": "#008770",        # Printable high-contrast emerald-phosphor
    "emerald_bright": "#12C4A3", # Glowing emerald-phosphor for dark banners
    "emerald_tint": "#E6F6F2",   # Soft emerald card tint ("Try This!" cards)
    "amber": "#B86B00",          # Printable amber-gold
    "amber_bright": "#F5A623",   # Glowing amber-gold for dark banners & badges
    "amber_tint": "#FFF5E1",     # Soft warm amber card tint
    "crimson": "#C0352B",        # Alert / Port A warning red
    "crimson_tint": "#FDECEB",   # Soft red warning card tint
    "violet": "#5B4B9E",         # Lore card accent
    "violet_tint": "#F1EFFA",    # Soft lore card background
    "cyan": "#0E7C9E",           # Science / radio accent
    "cyan_tint": "#E7F5FA",      # Soft science card background
    "white": "#FFFFFF",
}

CHAPTER_COLORS = [
    "#008770",  # Ch 1: Emerald — Welcome & Lore
    "#0E7C9E",  # Ch 2: Cyan-Teal — Meet Your Gear & Setup
    "#B86B00",  # Ch 3: Amber-Gold — First Practice Hunt & Stakeouts
    "#1D5D9B",  # Ch 4: Cobalt — All 7 Screens & Port A Upgrades
    "#5B4B9E",  # Ch 5: Indigo-Violet — Reviewing Clues & Motion Replay
    "#2B7A4B",  # Ch 6: Forest — Big-Screen Computer Review
    "#C0352B",  # Ch 7: Signal Red — 5 Detective Missions, Glossary & Case Log
]


def _to_rgb_image(img: Image.Image, bg_rgb: tuple[int, int, int] = (255, 255, 255)) -> Image.Image:
    if img.mode == "RGB":
        return img
    if "A" in img.getbands():
        rgba = img.convert("RGBA")
        bg = Image.new("RGB", rgba.size, bg_rgb)
        bg.paste(rgba, mask=rgba.getchannel("A"))
        return bg
    return img.convert("RGB")


def _jpeg_reader(img: Image.Image, cache_name: str, quality: int = 84, max_px: int | None = None) -> ImageReader:
    rgb = _to_rgb_image(img)
    if max_px and max(rgb.size) > max_px:
        scale = max_px / float(max(rgb.size))
        nw = max(1, int(round(rgb.width * scale)))
        nh = max(1, int(round(rgb.height * scale)))
        rgb = rgb.resize((nw, nh), Image.Resampling.LANCZOS)
    buf = io.BytesIO()
    buf.name = cache_name
    rgb.save(buf, format="JPEG", quality=quality, optimize=True)
    buf.seek(0)
    reader = ImageReader(buf)
    reader.fileName = cache_name
    return reader


@lru_cache(maxsize=64)
def load_cropped_photo(
    filename: str,
    crop: tuple[int, int, int, int] | None = None,
    rotate_deg: int = 0,
    max_px: int = 960,
    quality: int = 84,
    mask_grove_labels: bool = False,
    tint_white_to: tuple[int, int, int] | None = None,
) -> tuple[ImageReader, int, int]:
    """Load, pre-crop, optionally rotate, and JPEG-compress a hardware photo in memory."""
    path = PHOTOS_DIR / filename
    if not path.is_file():
        raise FileNotFoundError(f"Missing hardware photo: {path}")
    with Image.open(path) as raw:
        img = _to_rgb_image(raw.copy())
        if mask_grove_labels:
            draw = ImageDraw.Draw(img)
            # Cleanly paint white over the M5Stack catalog size text & corner triangle in grove_cable_01.webp
            draw.polygon([(0, 0), (500, 0), (0, 268)], fill=(255, 255, 255))
            draw.rectangle([580, 0, img.width, 200], fill=(255, 255, 255))
            draw.rectangle([470, 580, img.width, img.height], fill=(255, 255, 255))
        if crop:
            img = img.crop(crop)
        if rotate_deg:
            img = img.rotate(rotate_deg, expand=True)
        if tint_white_to is not None:
            px = img.load()
            tr, tg, tb = tint_white_to
            for yy in range(img.height):
                for xx in range(img.width):
                    r, g, b = px[xx, yy]
                    if r >= 242 and g >= 242 and b >= 242:
                        px[xx, yy] = (tr, tg, tb)
        w, h = img.size
        key = f"photo-{filename}-{crop}-{rotate_deg}-{max_px}-{mask_grove_labels}-{tint_white_to}.jpg"
        reader = _jpeg_reader(img, key, quality=quality, max_px=max_px)
        return reader, w, h


@lru_cache(maxsize=32)
def load_lore_quadrant(sheet: str, quadrant: int | None = 0, max_px: int = 627, quality: int = 82) -> tuple[ImageReader, int, int]:
    """Pre-crop a 627x627 quadrant (0..3) from docs/guide/art/{visitors,activities,sensors}.png."""
    path = ART_DIR / f"{sheet}.png"
    if not path.is_file():
        raise FileNotFoundError(f"Missing lore artwork: {path}")
    with Image.open(path) as raw:
        if quadrant is not None:
            if quadrant not in (0, 1, 2, 3):
                raise ValueError(f"Invalid art quadrant {quadrant} for {sheet}")
            col, row = quadrant % 2, quadrant // 2
            tile = raw.crop((627 * col, 627 * row, 627 * (col + 1), 627 * (row + 1)))
        else:
            tile = raw.copy()
        w, h = tile.size
        reader = _jpeg_reader(tile, f"art-{sheet}-q{quadrant}.jpg", quality=quality, max_px=max_px)
        return reader, w, h


@lru_cache(maxsize=48)
def load_ui_screen(
    filename: str,
    crop: tuple[int, int, int, int] | None = None,
) -> tuple[ImageReader, int, int]:
    """Load a crisp UI screenshot from docs/manual/screens/ (falling back to docs/guide/screens/ only in standalone tests)."""
    path = SCREENS_DIR / filename
    if not path.is_file():
        alt = GUIDE_DIR / "screens" / filename
        if alt.is_file():
            path = alt
        else:
            raise FileNotFoundError(f"Missing UI screenshot: {SCREENS_DIR / filename}")
    with Image.open(path) as raw:
        img = _to_rgb_image(raw.copy(), bg_rgb=(13, 27, 42))
        if crop:
            img = img.crop(crop)
        w, h = img.size
        # Keep UI screenshots lossless PNG via BytesIO so pixel text stays razor-sharp while zlib-compressed
        buf = io.BytesIO()
        buf.name = f"screen-{filename}-{crop}.png"
        img.save(buf, format="PNG", optimize=True)
        buf.seek(0)
        reader = ImageReader(buf)
        reader.fileName = buf.name
        return reader, w, h


def draw_contained_reader(kit, reader: ImageReader, sw: int, sh: int, x: float, y: float, w: float, h: float, radius: float = 0) -> tuple[float, float, float, float]:
    """Draw an ImageReader fitted proportionally inside (x, y, w, h) and return (left, top, pw, ph)."""
    scale = min(w / float(sw), h / float(sh))
    pw, ph = sw * scale, sh * scale
    left = x + (w - pw) / 2.0
    top = y + (h - ph) / 2.0
    c = kit.c
    if radius > 0:
        c.saveState()
        p = c.beginPath()
        p.roundRect(left, kit.H - top - ph, pw, ph, radius)
        c.clipPath(p, stroke=0)
        c.drawImage(reader, left, kit.H - top - ph, pw, ph)
        c.restoreState()
    else:
        c.drawImage(reader, left, kit.H - top - ph, pw, ph)
    return left, top, pw, ph


def draw_pin_callout(
    kit,
    tx: float,
    ty: float,
    bx: float,
    by: float,
    num: int | str,
    text: str | None = None,
    color: str = PALETTE["emerald"],
    elbow_x: float | None = None,
    elbow_y: float | None = None,
    text_side: str = "right",
    text_limit: float = 110,
    badge_r: float = 8.5,
):
    """Draw a high-contrast target pin at (tx, ty), leader line to badge center (bx, by), numbered badge, and optional tag."""
    c = kit.c
    # White halo under leader line so it pops cleanly over photos and dark bezels
    pts = [(tx, ty)]
    if elbow_x is not None and elbow_y is not None:
        pts.append((elbow_x, elbow_y))
    elif elbow_x is not None:
        pts.append((elbow_x, ty))
    elif elbow_y is not None:
        pts.append((tx, elbow_y))
    pts.append((bx, by))

    for stroke_col, lw in [(PALETTE["white"], 2.8), (color, 1.5)]:
        c.setStrokeColor(HexColor(stroke_col))
        c.setLineWidth(lw)
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            c.line(x0, kit.H - y0, x1, kit.H - y1)

    # Target bullseye pin
    kit.dot(tx, ty, 3.8, PALETTE["white"])
    kit.dot(tx, ty, 2.5, color)

    # Numbered circular badge
    kit.dot(bx, by, badge_r + 1.1, PALETTE["white"])
    kit.dot(bx, by, badge_r, color)
    kit.label(
        bx,
        by + 3.4,
        str(num),
        size=9.2,
        font="B",
        color=PALETTE["white"],
        align="center",
        check_bounds=True,
    )

    if text:
        if text_side == "right":
            kit.label(bx + badge_r + 4, by + 3.5, text, size=8.8, font="B", color=PALETTE["ink"], align="left", limit=text_limit)
        elif text_side == "left":
            kit.label(bx - badge_r - 4, by + 3.5, text, size=8.8, font="B", color=PALETTE["ink"], align="right", limit=text_limit)
        elif text_side == "below":
            kit.label(bx, by + badge_r + 10.5, text, size=8.6, font="B", color=PALETTE["ink"], align="center", limit=text_limit)
        elif text_side == "above":
            kit.label(bx, by - badge_r - 4.5, text, size=8.6, font="B", color=PALETTE["ink"], align="center", limit=text_limit)


# ============================================================================
# 1. COVER HERO ILLUSTRATION (Mounted Tab5 + Live Home Screen + Radar Pulse)
# ============================================================================
def draw_cover_hero(kit, cx: float, top: float, w: float, home_screen: str = "fw_home_landscape.png"):
    """Draw the Tab5 mounted on the blue-footed JOBY GorillaPod 1K with active Home screen."""
    c = kit.c
    # Subtle glowing radar rings behind the mounted GhostTrap
    for r, alpha in [(w * 0.62, 0.10), (w * 0.48, 0.16), (w * 0.34, 0.22)]:
        c.saveState()
        c.setStrokeColor(Color(0.07, 0.77, 0.64, alpha=alpha))
        c.setLineWidth(1.2)
        c.circle(cx, kit.H - (top + w * 0.32), r, stroke=1, fill=0)
        c.restoreState()

    tab_reader, tw0, th0 = load_cropped_photo("C145_02.webp", (320, 132, 872, 1066), rotate_deg=-90, max_px=900)
    joby_reader, jw0, jh0 = load_cropped_photo(
        "joby.jpg",
        (180, 80, 1460, 1460),
        max_px=900,
        tint_white_to=(250, 247, 240),
    )

    tab_w = w
    tab_h = tab_w * (th0 / float(tw0))
    tab_left = cx - tab_w / 2.0

    # JOBY stand positioned so the 1/4-20 rubber mount pad tucks cleanly under the bottom bezel
    stand_w = tab_w * 1.04
    stand_h = stand_w * (jh0 / float(jw0))
    stand_left = cx - stand_w * (644.0 / 1280.0)
    stand_top = top + tab_h - stand_h * (72.0 / 1380.0)
    c.drawImage(joby_reader, stand_left, kit.H - stand_top - stand_h, stand_w, stand_h)

    # Rounded Tab5 body
    draw_contained_reader(kit, tab_reader, tw0, th0, tab_left, top, tab_w, tab_h, radius=tab_w * 0.032)

    # Overlay live Home screen onto the active 16:9 display window
    lcd_x = tab_left + tab_w * (91.0 / 934.0)
    lcd_y = top + tab_h * (58.0 / 552.0)
    lcd_w = tab_w * (775.0 / 934.0)
    lcd_h = tab_h * (437.0 / 552.0)
    try:
        scr_reader, sw, sh = load_ui_screen(home_screen)
        c.drawImage(scr_reader, lcd_x, kit.H - lcd_y - lcd_h, lcd_w, lcd_h)
    except FileNotFoundError:
        kit.box(lcd_x, lcd_y, lcd_w, lcd_h, PALETTE["obsidian"], radius=2)


# ============================================================================
# 2. DIAGRAM 1: ANNOTATED TAB5 + JOBY GORILLAPOD 1K HARDWARE DIAGRAM
# ============================================================================
def draw_hardware_diagram(kit, x: float, y: float, w: float, h: float, home_screen: str = "fw_home_landscape.png") -> float:
    """Full-spread technical explorer diagram combining C145_02, C145_10, C145_07, and joby.jpg + [1]..[10] legend."""
    if h < 530:
        raise ValueError(f"Hardware diagram requires at least 530 pt height, got {h}")

    left_w = 216.0
    gap = 12.0
    right_x = x + left_w + gap
    right_w = w - left_w - gap
    top_panels_h = 358.0
    sub_h = (top_panels_h - gap) / 2.0

    # --- Panel A: Front & JOBY Tripod Stand ---
    kit.card(x, y, left_w, top_panels_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=8)
    kit.tag(x + 12, y + 18, "A  /  FRONT & TRIPOD", PALETTE["emerald"])

    tab_reader, tw0, th0 = load_cropped_photo("C145_02.webp", (320, 132, 872, 1066), rotate_deg=-90, max_px=800)
    joby_reader, jw0, jh0 = load_cropped_photo("joby.jpg", (180, 80, 1460, 1460), max_px=800)

    tw = 152.0
    th = tw * (th0 / float(tw0))
    tx = x + 22.0
    ty = y + 58.0

    jw = 154.0
    jh = jw * (jh0 / float(jw0))
    jx = tx + tw / 2.0 - jw * (644.0 / 1280.0)
    jy = ty + th - jh * (72.0 / 1380.0)
    kit.c.drawImage(joby_reader, jx, kit.H - jy - jh, jw, jh)
    draw_contained_reader(kit, tab_reader, tw0, th0, tx, ty, tw, th, radius=5)

    lcd_x = tx + tw * (91.0 / 934.0)
    lcd_y = ty + th * (58.0 / 552.0)
    lcd_w = tw * (775.0 / 934.0)
    lcd_h = th * (437.0 / 552.0)
    try:
        scr_reader, _, _ = load_ui_screen(home_screen)
        kit.c.drawImage(scr_reader, lcd_x, kit.H - lcd_y - lcd_h, lcd_w, lcd_h)
    except FileNotFoundError:
        kit.box(lcd_x, lcd_y, lcd_w, lcd_h, PALETTE["obsidian"], radius=2)

    # [1] Front Night Camera (right bezel center — straight horizontal pin, label cleanly below badge)
    cam_px = tx + tw * (900.0 / 934.0)
    cam_py = ty + th * 0.50
    draw_pin_callout(kit, cam_px, cam_py, x + left_w - 22, cam_py, 1, None, PALETTE["emerald"])
    kit.label(x + left_w - 22, cam_py + 18, "Camera", size=8.1, font="B", color=PALETTE["emerald"], align="center", limit=44)

    # [2] Dual EVP Mics (top edge of landscape tablet)
    mic1_x = tx + tw * (191.0 / 934.0)
    mic2_x = tx + tw * (431.0 / 934.0)
    mic_y = ty + 3.0
    kit.rule(mic2_x, mic_y, mic2_x, ty - 14, PALETTE["emerald"], 1.4)
    kit.dot(mic2_x, mic_y, 2.5, PALETTE["emerald"])
    draw_pin_callout(kit, mic1_x, mic_y, tx + 46, ty - 18, 2, "Dual Mics", PALETTE["emerald"], elbow_y=ty - 14, text_side="right", text_limit=72)

    # [10] JOBY GorillaPod 1K Stand
    draw_pin_callout(kit, jx + jw * 0.72, jy + jh * 0.72, x + left_w - 52, y + top_panels_h - 24, 10, "Tripod", PALETTE["cyan"], text_side="right", text_limit=42)

    # --- Panel B: Side Edge Ports (C145_10.webp) ---
    kit.card(right_x, y, right_w, sub_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=8)
    kit.tag(right_x + 12, y + 18, "B  /  SIDE PORTS & POWER", PALETTE["amber"])

    side_reader, sw0, sh0 = load_cropped_photo("C145_10.webp", (230, 515, 1005, 660), max_px=900)
    sw = right_w - 24.0
    sh = sw * (sh0 / float(sw0))
    sx = right_x + 12.0
    sy = y + 66.0
    kit.c.drawImage(side_reader, sx, kit.H - sy - sh, sw, sh)

    # Exact port x positions inside crop (230..1005 -> width 775)
    p_pwr = sx + sw * (117.0 / 775.0)
    p_usba = sx + sw * (242.0 / 775.0)
    p_usbc = sx + sw * (388.0 / 775.0)
    p_hp = sx + sw * (515.0 / 775.0)
    p_porta = sx + sw * (642.0 / 775.0)

    draw_pin_callout(kit, p_pwr, sy + sh * 0.35, p_pwr - 4, y + 42, 3, "Power/Reset", PALETTE["amber"], text_side="right", text_limit=76)
    draw_pin_callout(kit, p_usbc, sy + sh * 0.68, p_usbc - 16, y + sub_h - 22, 4, "USB-C", PALETTE["amber"], text_side="right", text_limit=48)
    draw_pin_callout(kit, p_hp, sy + sh * 0.35, p_hp - 12, y + 42, 5, "3.5mm Jack", PALETTE["emerald"], text_side="right", text_limit=76)
    draw_pin_callout(kit, p_porta, sy + sh * 0.72, p_porta - 36, y + sub_h - 22, 6, "Optional Port A", PALETTE["crimson"], text_side="right", text_limit=82)

    # --- Panel C: Bottom Edge (C145_07.webp) ---
    by0 = y + sub_h + gap
    kit.card(right_x, by0, right_w, sub_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=8)
    kit.tag(right_x + 12, by0 + 18, "C  /  CARD SLOT, SOCKET & SPEAKER", PALETTE["cyan"])

    bot_reader, bw0, bh0 = load_cropped_photo("C145_07.webp", (320, 510, 1090, 745), max_px=900)
    bw = right_w - 28.0
    bh = bw * (bh0 / float(bw0))
    bx0 = right_x + 14.0
    by_img = by0 + 48.0
    kit.c.drawImage(bot_reader, bx0, kit.H - by_img - bh, bw, bh)

    sd_x = bx0 + bw * (320.0 / 770.0)
    sd_y = by_img + bh * (152.0 / 235.0)
    brass_x = bx0 + bw * (438.0 / 770.0)
    brass_y = by_img + bh * (126.0 / 235.0)
    spk_x = bx0 + bw * (645.0 / 770.0)
    spk_y = by_img + bh * (98.0 / 235.0)

    draw_pin_callout(kit, sd_x, sd_y, right_x + 38, by0 + sub_h - 20, 7, "MicroSD Slot", PALETTE["cyan"], elbow_x=sd_x, text_side="right", text_limit=86)
    draw_pin_callout(kit, brass_x, brass_y, brass_x - 16, by0 + 36, 8, "1/4-20 Brass", PALETTE["amber"], text_side="right", text_limit=86)
    draw_pin_callout(kit, spk_x, spk_y, right_x + right_w - 92, by0 + sub_h - 20, 9, "1W Speaker", PALETTE["emerald"], elbow_x=spk_x, text_side="right", text_limit=76)

    # --- Legend Grid [1]..[10] ---
    leg_y = y + top_panels_h + 10.0
    leg_h = h - top_panels_h - 10.0
    kit.card(x, leg_y, w, leg_h, fill=PALETTE["panel_bg"], stroke=PALETTE["line"], radius=8)

    items = [
        (1, PALETTE["emerald"], "Front Camera", "Watches 24x14 motion squares & snaps photos."),
        (2, PALETTE["emerald"], "Dual EVP Mics", "Left & Right microphones hear whispers & knocks."),
        (3, PALETTE["amber"], "Power / Reset", "Press once to wake; double-press to power off."),
        (4, PALETTE["amber"], "USB-C Power", "Ask a grown-up to plug in power for long hunts."),
        (5, PALETTE["emerald"], "3.5mm Headphone Jack", "Auto-mutes the speaker & unlocks EVP boost!"),
        (6, PALETTE["crimson"], "Optional Port A", "Optional Port A Socket — leave empty at first! For 1 optional future add-on."),
        (7, PALETTE["cyan"], "MicroSD Card Slot", "Saves GT/ hunts, EVP_*.WAV & EVID_*.BMP."),
        (8, PALETTE["amber"], "Brass 1/4-20 Socket", "Screws onto the JOBY GorillaPod 1K mount."),
        (9, PALETTE["emerald"], "1W Built-In Speaker", "Plays Music Box chimes & saved EVP clips."),
        (10, PALETTE["cyan"], "JOBY GorillaPod 1K", "Blue-footed stand keeps the camera rock-steady."),
    ]
    col_w = (w - 28.0) / 2.0
    row_h = (leg_h - 16.0) / 5.0
    for idx, (num, col, title, desc) in enumerate(items):
        c_idx = idx // 5
        r_idx = idx % 5
        ix = x + 14.0 + c_idx * col_w
        iy = leg_y + 11.0 + r_idx * row_h
        kit.dot(ix + 8, iy + 8, 8.0, col)
        kit.label(ix + 8, iy + 11.2, str(num), size=8.6, font="B", color=PALETTE["white"], align="center")
        kit.label(ix + 21, iy + 9.5, title, size=9.4, font="B", color=PALETTE["ink"], limit=col_w - 26)
        kit.para(ix + 21, iy + 20.5, col_w - 26, desc, size=8.0, leading=10.0, font="R", color=PALETTE["muted"], max_lines=2)

    return y + h


# ============================================================================
# 3. DIAGRAM 2: TWO WAYS TO HOLD & AIM + FLAT FLOOR PADLOCK RULE
# ============================================================================
def draw_two_ways_to_hold(
    kit,
    x: float,
    y: float,
    w: float,
    h: float,
    portrait_screen: str = "fw_pke_portrait.png",
    landscape_screen: str = "fw_home_landscape.png",
) -> float:
    """Three-mode visual diagram: (1) Handheld 720x1280 Tricorder, (2) 1280x720 Tripod Stakeout, (3) Flat Floor Padlock Rule."""
    c = kit.c
    col_gap = 10.0
    card_w = (w - 2 * col_gap) / 3.0

    # --- Card 1: Vertical Handheld PKE Tricorder (720x1280) ---
    kit.card(x, y, card_w, h, fill=PALETTE["card_bg"], stroke=PALETTE["emerald"], radius=8)
    kit.box(x, y, card_w, 26, PALETTE["obsidian"], radius=8)
    kit.box(x, y + 14, card_w, 12, PALETTE["obsidian"])
    kit.label(x + card_w / 2, y + 17.5, "1. HANDHELD TRICORDER", size=9.2, font="X", color=PALETTE["emerald_bright"], align="center", limit=card_w - 12)

    # Vector portrait Tab5 bezel + thumb dock highlight
    pw, ph = 70.0, 118.0
    px = x + (card_w - pw) / 2.0
    py = y + 46.0
    # Radar sweep arcs cleanly in white space above portrait tablet
    for rad in (9, 15):
        c.saveState()
        c.setStrokeColor(HexColor(PALETTE["emerald"]))
        c.setLineWidth(1.3)
        c.arc(px + pw / 2 - rad, kit.H - (py - 2) - rad, px + pw / 2 + rad, kit.H - (py - 2) + rad, 35, 110)
        c.restoreState()

    kit.box(px, py, pw, ph, PALETTE["obsidian"], radius=7)
    sx, sy, sw, sh = px + 5, py + 8, pw - 10, ph - 16
    try:
        pr, _, _ = load_ui_screen(portrait_screen)
        c.drawImage(pr, sx, kit.H - sy - sh, sw, sh)
    except FileNotFoundError:
        kit.box(sx, sy, sw, sh, "#112538")
        # Stylized K-II LEDs & bottom 6-button thumb dock
        for i, col in enumerate(["#12C4A3", "#6EE7B7", "#FBBF24", "#F97316", "#EF4444"]):
            kit.box(sx + 6 + i * 10.8, sy + 18, 9, 8, col, radius=1.5)
        kit.box(sx + 2, sy + sh - 16, sw - 4, 14, "#1C3B57", radius=2)

    # Glowing amber bracket pointing to bottom thumb dock
    dock_y = sy + sh - 8
    c.setStrokeColor(HexColor(PALETTE["amber"]))
    c.setLineWidth(1.6)
    c.roundRect(sx - 2, kit.H - (sy + sh + 2), sw + 4, 18, 3, stroke=1, fill=0)
    kit.label(x + card_w / 2, py + ph + 15, "720 x 1280 Portrait", size=9.5, font="B", color=PALETTE["emerald"], align="center", limit=card_w - 14)
    kit.para(x + 10, py + ph + 29, card_w - 20, "Turn tall to walk and sweep! In PKE & live tools, all 7 tabs drop to the bottom thumb dock.", size=8.6, leading=11.8, max_lines=4)

    # --- Card 2: Wide Tripod Stakeout (1280x720) ---
    x2 = x + card_w + col_gap
    kit.card(x2, y, card_w, h, fill=PALETTE["card_bg"], stroke=PALETTE["cyan"], radius=8)
    kit.box(x2, y, card_w, 26, PALETTE["obsidian"], radius=8)
    kit.box(x2, y + 14, card_w, 12, PALETTE["obsidian"])
    kit.label(x2 + card_w / 2, y + 17.5, "2. TRIPOD STAKEOUT", size=9.2, font="X", color="#67E8F9", align="center", limit=card_w - 12)

    lw, lh = 122.0, 72.0
    lx = x2 + (card_w - lw) / 2.0
    ly = y + 48.0
    kit.box(lx, ly, lw, lh, PALETTE["obsidian"], radius=6)
    lsx, lsy, lsw, lsh = lx + 6, ly + 5, lw - 14, lh - 10
    try:
        lr, _, _ = load_ui_screen(landscape_screen)
        c.drawImage(lr, lsx, kit.H - lsy - lsh, lsw, lsh)
    except FileNotFoundError:
        kit.box(lsx, lsy, lsw, lsh, "#112538")
    # Lens dot on right bezel
    kit.dot(lx + lw - 4, ly + lh / 2, 2.2, "#67E8F9")

    # Vector GorillaPod legs below wide bezel
    cx2 = x2 + card_w / 2.0
    base_y = ly + lh
    kit.box(cx2 - 7, base_y, 14, 10, "#243447", radius=2)
    for dx_foot in (-34, 0, 34):
        c.setStrokeColor(HexColor("#243447"))
        c.setLineWidth(4.5)
        c.line(cx2, kit.H - (base_y + 10), cx2 + dx_foot, kit.H - (base_y + 42))
        kit.dot(cx2 + dx_foot, base_y + 43, 4.5, "#38BDF8")

    kit.label(x2 + card_w / 2, py + ph + 15, "1280 x 720 Wide Console", size=9.5, font="B", color=PALETTE["cyan"], align="center", limit=card_w - 14)
    kit.para(x2 + 10, py + ph + 29, card_w - 20, "Mount on the blue-footed JOBY tripod aimed at a doorway so motion stays rock-still.", size=8.8, leading=12.2, max_lines=4)

    # --- Card 3: Flat Floor Seismograph + Locked Padlock ---
    x3 = x2 + card_w + col_gap
    kit.card(x3, y, card_w, h, fill=PALETTE["amber_tint"], stroke=PALETTE["amber"], radius=8)
    kit.box(x3, y, card_w, 26, PALETTE["obsidian"], radius=8)
    kit.box(x3, y + 14, card_w, 12, PALETTE["obsidian"])
    kit.label(x3 + card_w / 2, y + 17.5, "3. FLAT FLOOR + LOCK!", size=9.2, font="X", color=PALETTE["amber_bright"], align="center", limit=card_w - 12)

    # Prominent "Auto -> Locked" padlock pill badge
    pill_w = card_w - 28.0
    pill_x = x3 + 14.0
    pill_y = y + 40.0
    kit.box(pill_x, pill_y, pill_w, 34, PALETTE["obsidian"], radius=6)
    # Vector closed padlock icon
    lk_x, lk_y = pill_x + 18, pill_y + 19
    c.setStrokeColor(HexColor(PALETTE["amber_bright"]))
    c.setLineWidth(2.0)
    c.arc(lk_x - 5, kit.H - (lk_y - 3) - 6, lk_x + 5, kit.H - (lk_y - 3) + 5, 0, 180)
    kit.box(lk_x - 7, lk_y - 3, 14, 11, PALETTE["amber_bright"], radius=2)
    kit.label(pill_x + 33, pill_y + 15, "Tap Lock -> Locked", size=9.2, font="B", color=PALETTE["amber_bright"], limit=pill_w - 38)
    kit.label(pill_x + 33, pill_y + 27, "BEFORE laying flat!", size=8.2, font="R", color=PALETTE["white"], limit=pill_w - 38)

    # Vector side-profile floorboard + flat Tab5 + vibration ripples
    fl_y = y + 132.0
    kit.rule(x3 + 12, fl_y, x3 + card_w - 12, fl_y, "#8C5A2B", 2.5)
    # Flat Tab5 resting on floor
    kit.box(x3 + 38, fl_y - 11, card_w - 76, 10, PALETTE["obsidian"], radius=2.5)
    kit.box(x3 + 44, fl_y - 12.5, card_w - 88, 2.5, PALETTE["emerald_bright"], radius=1)
    # Seismic vibration wave zig-zag along floor
    wave_pts = [(-54, 0), (-46, -7), (-40, 6), (-34, -10), (-28, 4), (-22, 0)]
    cx3 = x3 + card_w / 2.0
    c.setStrokeColor(HexColor(PALETTE["amber"]))
    c.setLineWidth(1.6)
    for (a, b), (d, e) in zip(wave_pts, wave_pts[1:]):
        c.line(cx3 + a, kit.H - (fl_y - 18 + b), cx3 + d, kit.H - (fl_y - 18 + e))
    kit.label(cx3, fl_y + 14, "Floor Footstep Waves (mg)", size=8.2, font="B", color=PALETTE["amber"], align="center", limit=card_w - 16)

    kit.label(x3 + card_w / 2, py + ph + 15, "Lock Rotation First", size=9.5, font="B", color=PALETTE["amber"], align="center", limit=card_w - 14)
    kit.para(x3 + 10, py + ph + 29, card_w - 20, "Hold upright the way you want, tap the lock icon to Locked, then set flat for Music Box!", size=8.8, leading=12.2, max_lines=4)

    return y + h


# ============================================================================
# 4. DIAGRAM 3: HOW THE MOTION TRAP TIME-MACHINE WORKS
# ============================================================================
def draw_motion_time_machine(kit, x: float, y: float, w: float, h: float) -> float:
    """Visual timeline (-2s Pre-Roll -> Trigger Peak! -> Keeps Recording -> 2s Quiet Stop) + Trails/Camera/Grid layer cards."""
    c = kit.c
    kit.card(x, y, w, h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=9)
    kit.box(x, y, w, 28, PALETTE["obsidian"], radius=9)
    kit.box(x, y + 16, w, 12, PALETTE["obsidian"])
    kit.label(x + 14, y + 19, "HOW THE MOTION TRAP TIME-MACHINE WORKS", size=10.2, font="X", color=PALETTE["emerald_bright"], limit=w - 28)
    kit.label(x + w - 14, y + 19, "15 FPS  /  160x90 RGB + 24x14 GRID", size=8.4, font="M", color=PALETTE["amber_bright"], align="right", limit=220)

    # Timeline track coordinates
    tx0 = x + 18.0
    tw = w - 36.0
    bar_y = y + 92.0
    bar_h = 23.0

    # Four proportional phases across [-2s .. 0s .. +4s .. +6s] (total 8s span)
    w_pre = tw * 0.25     # -2s to 0s
    w_act = tw * 0.47     # 0s to +4s (active movement >= half limit)
    w_cool = tw - w_pre - w_act  # +4s to +6s (2s quiet stop)

    # Motion curve area above timeline bar
    curve_base = bar_y - 5.0
    limit_y = bar_y - 28.0
    half_y = bar_y - 16.0
    # Dashed limit & half-limit lines
    c.saveState()
    c.setDash(3, 3)
    c.setStrokeColor(HexColor(PALETTE["amber"]))
    c.setLineWidth(1.0)
    c.line(tx0, kit.H - limit_y, tx0 + tw, kit.H - limit_y)
    c.setStrokeColor(HexColor(PALETTE["emerald"]))
    c.line(tx0 + w_pre, kit.H - half_y, tx0 + tw, kit.H - half_y)
    c.restoreState()
    kit.label(tx0 + 4, limit_y - 4, "Alert Limit (10%)", size=7.8, font="B", color=PALETTE["amber"], limit=110)
    kit.label(tx0 + tw - 4, half_y - 4, "Half Limit (5% keeps clip open)", size=7.8, font="B", color=PALETTE["emerald"], align="right", limit=170)

    # Motion waveform polyline (stays below y = curve_base - 33 so label above is 100% clear)
    pts = [
        (0.00, 2), (0.10, 3), (0.19, 7), (0.25, 23), (0.31, 31),
        (0.40, 19), (0.50, 25), (0.60, 17), (0.72, 12), (0.76, 3), (0.88, 2), (1.00, 2),
    ]
    c.setStrokeColor(HexColor(PALETTE["obsidian"]))
    c.setLineWidth(2.0)
    for (f0, h0), (f1, h1) in zip(pts, pts[1:]):
        c.line(tx0 + tw * f0, kit.H - (curve_base - h0), tx0 + tw * f1, kit.H - (curve_base - h1))

    # Phase bars
    kit.box(tx0, bar_y, w_pre - 2, bar_h, PALETTE["cyan"], radius=4)
    kit.box(tx0 + w_pre + 2, bar_y, w_act - 4, bar_h, PALETTE["emerald"], radius=4)
    kit.box(tx0 + w_pre + w_act + 2, bar_y, w_cool - 2, bar_h, PALETTE["obsidian_mid"], radius=4)

    kit.label(tx0 + w_pre / 2, bar_y + 15.0, "-2 s PRE-ROLL LOOP", size=8.6, font="B", color=PALETTE["white"], align="center", limit=w_pre - 8)
    kit.label(tx0 + w_pre + w_act / 2, bar_y + 15.0, "KEEPS RECORDING WHILE MOVING", size=9.0, font="B", color=PALETTE["white"], align="center", limit=w_act - 12)
    kit.label(tx0 + w_pre + w_act + w_cool / 2, bar_y + 15.0, "2 s QUIET -> STOP", size=8.4, font="B", color=PALETTE["white"], align="center", limit=w_cool - 8)

    # Trigger Peak pin at x = tx0 + w_pre, label placed cleanly above the highest curve peak
    trig_x = tx0 + w_pre
    kit.rule(trig_x, curve_base - 40, trig_x, bar_y + bar_h + 3, PALETTE["amber_bright"], 2.0)
    kit.dot(trig_x, curve_base - 23, 4.8, PALETTE["amber_bright"])
    kit.box(trig_x + 5, curve_base - 48, 118, 14, PALETTE["amber_tint"], radius=3)
    kit.label(trig_x + 9, curve_base - 38, "TRIGGER PEAK! (0.0 s)", size=8.2, font="X", color=PALETTE["amber"], limit=112)

    # Time ticks & phase captions below bar
    cap_y = bar_y + bar_h + 14
    kit.para(tx0, cap_y, w_pre - 6, "Secretly remembers 2 seconds BEFORE the jump!", size=8.3, leading=11.4, color=PALETTE["ink"], max_lines=3)
    kit.para(tx0 + w_pre + 6, cap_y, w_act - 12, "Snaps a photo at peak & extends clip by 2 s every time motion stays >= half limit.", size=8.3, leading=11.4, color=PALETTE["ink"], max_lines=3)
    kit.para(tx0 + w_pre + w_act + 4, cap_y, w_cool - 4, "2 calm seconds closes & saves .RGB + .GRD.", size=8.3, leading=11.4, color=PALETTE["ink"], max_lines=3)

    # --- Three Layer Mini-Cards: Trails / Camera / Grid ---
    ly = y + 158.0
    lh = h - 168.0
    lgap = 10.0
    lw = (w - 36.0 - 2 * lgap) / 3.0
    layers = [
        ("Trails", PALETTE["amber"], "Shows color camera + bright orange new changes & fading blue trail path."),
        ("Camera", PALETTE["cyan"], "Hides the trail squares so you can check for a shadow, pet, or curtain."),
        ("Grid", PALETTE["emerald"], "24 x 14 change squares alone — works even when Save motion frames is OFF!"),
    ]
    for idx, (name, accent, desc) in enumerate(layers):
        lx = tx0 + idx * (lw + lgap)
        kit.card(lx, ly, lw, lh, fill=PALETTE["panel_bg"], stroke=accent, radius=6)
        # Mini screen icon on left of subcard
        mx, my, mw, mh = lx + 8, ly + 8, 46, 30
        kit.box(mx, my, mw, mh, "#142434", radius=3)
        if name in ("Trails", "Camera"):
            # Doorframe silhouette in mini camera view
            kit.box(mx + 15, my + 5, 16, 25, "#2C4B68")
            kit.dot(mx + 25, my + 13, 3.5, "#67E8F9")
        if name == "Trails":
            kit.box(mx + 10, my + 14, 6, 6, "#38BDF8")
            kit.box(mx + 17, my + 12, 6, 6, "#60A5FA")
            kit.box(mx + 24, my + 10, 7, 7, "#F97316")
        if name == "Grid":
            for gx in range(6):
                for gy in range(4):
                    col = "#F97316" if (gx, gy) in ((3, 1), (4, 1)) else ("#38BDF8" if (gx, gy) in ((1, 2), (2, 2)) else "#22384E")
                    kit.box(mx + 4 + gx * 6.5, my + 4 + gy * 5.8, 5.2, 4.6, col)

        kit.label(mx + mw + 8, ly + 19, name, size=10.2, font="X", color=accent, limit=lw - mw - 20)
        kit.label(mx + mw + 8, ly + 32, "Replay button", size=8.0, font="M", color=PALETTE["muted"], limit=lw - mw - 20)
        kit.para(lx + 8, ly + 46, lw - 16, desc, size=8.3, leading=11.3, color=PALETTE["ink"], max_lines=3)

    return y + h


# ============================================================================
# 5. DIAGRAM 4: PORT A SENSOR LINEUP & FIELD GEOMETRY + WARNING BADGE
# ============================================================================
def draw_port_a_lineup(kit, x: float, y: float, w: float, h: float) -> float:
    """Combines Bench sim built-in practice callout + Optional Port A add-on photos, vector cones/beams & Not Thermal2 warning."""
    c = kit.c
    # Top banner: "OPTIONAL PORT A ADD-ONS (NOT NEEDED TO START!)" + Bench sim practice highlight + 1-at-a-time safety rule
    top_h = 78.0
    kit.card(x, y, w, top_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=8)
    kit.box(x, y, w, 22, PALETTE["obsidian"], radius=8)
    kit.box(x, y + 12, w, 10, PALETTE["obsidian"])
    kit.fit_label(
        x + 12,
        y + 14.8,
        "OPTIONAL PORT A ADD-ONS (NOT NEEDED TO START!)",
        size=9.4,
        limit=342,
        min_size=8.0,
        font="X",
        color=PALETTE["emerald_bright"],
    )
    kit.label(x + w - 12, y + 14.8, "LEAVE PORT A EMPTY ON DAY 1!", size=7.8, font="M", color=PALETTE["amber_bright"], align="right", limit=172)

    by_sub = y + 25.0
    bh_sub = 48.0
    bw_l = 250.0
    kit.card(x + 6, by_sub, bw_l, bh_sub, fill=PALETTE["emerald_tint"], stroke=PALETTE["emerald"], radius=5.5)
    kit.box(x + 12, by_sub + 4.5, bw_l - 12, 14.5, PALETTE["obsidian"], radius=3.5)
    kit.fit_label(
        x + 6 + bw_l / 2,
        by_sub + 14.5,
        "Bench sim — Built-In Practice Mode",
        size=8.1,
        limit=bw_l - 18,
        min_size=7.2,
        font="X",
        color=PALETTE["emerald_bright"],
        align="center",
    )
    kit.para(
        x + 12,
        by_sub + 29.0,
        bw_l - 12,
        "**Try Optional Tools Without Extra Hardware!** Tap `Bench sim` on `Port A` with Port A empty.",
        size=7.5,
        leading=9.6,
        color=PALETTE["ink"],
        max_lines=2,
    )

    bx_r = x + bw_l + 12.0
    bw_r = w - bw_l - 18.0
    kit.card(bx_r, by_sub, bw_r, bh_sub, fill=PALETTE["crimson_tint"], stroke=PALETTE["crimson"], radius=5.5)
    cable_reader, cw0, ch0 = load_cropped_photo("grove_cable_01.webp", (150, 260, 740, 640), max_px=500, mask_grove_labels=True)
    kit.box(bx_r + 5, by_sub + 5, 48, bh_sub - 10, PALETTE["white"], radius=4)
    draw_contained_reader(kit, cable_reader, cw0, ch0, bx_r + 7, by_sub + 7, 44, bh_sub - 14)

    rx_txt = bx_r + 58.0
    rw_txt = bw_r - 64.0
    kit.box(rx_txt, by_sub + 4.5, rw_txt, 14.5, PALETTE["crimson"], radius=3.5)
    kit.fit_label(
        rx_txt + rw_txt / 2,
        by_sub + 14.5,
        "1 OPTIONAL ADD-ON — NOT Thermal2!",
        size=7.8,
        limit=rw_txt - 8,
        min_size=6.8,
        font="X",
        color=PALETTE["white"],
        align="center",
    )
    kit.para(
        rx_txt,
        by_sub + 29.0,
        rw_txt,
        "Power OFF first! No splitter hubs. Optional U016 (not Thermal2) & U028 (not NCIR 2).",
        size=7.4,
        leading=9.6,
        color=PALETTE["ink"],
        max_lines=2,
    )

    # 2x2 Grid of Optional Port A Add-On Sensors with Field Geometry
    gy0 = y + top_h + 8.0
    gh = (h - top_h - 16.0) / 2.0
    gw = (w - 12.0) / 2.0

    cards = [
        ("U016", "Optional Thermal (32x24)", "U016_03.webp", PALETTE["amber"], "Optional future heat-map add-on (+/- 3 C trigger; or preview via Bench sim!)."),
        ("U172", "Optional Laser (ToF 4m)", "U172_03.webp", PALETTE["emerald"], "Optional future doorway beam (< 72% distance drop; or preview via Bench sim!)."),
        ("U028", "Optional Spot IR (NCIR)", "U028_03.webp", PALETTE["cyan"], "Optional future cold-spot pointer: hold close to read 1 spot + ambient (+/- 3 C)."),
        ("U134", "Optional EMF Compass", None, PALETTE["violet"], "Optional future magnetic add-on: tap Zero magnetic field, test near speaker or fan!"),
    ]

    for idx, (code, title, photo, accent, desc) in enumerate(cards):
        col = idx % 2
        row = idx // 2
        cx = x + col * (gw + 12.0)
        cy = gy0 + row * (gh + 8.0)
        kit.card(cx, cy, gw, gh, fill=PALETTE["card_bg"], stroke=accent, radius=8)

        # Header badge
        kit.box(cx + 10, cy + 8, 56, 17, accent, radius=4)
        kit.label(cx + 38, cy + 19.5, f"OPT {code}", size=8.2, font="M", color=PALETTE["white"], align="center", limit=52)
        kit.fit_label(cx + 72, cy + 19.5, title, size=9.6, limit=gw - 82, min_size=8.2, font="X", color=PALETTE["ink"])

        # Left side: Hardware photo (or crisp vector U134 module)
        px, py, pw, ph = cx + 10, cy + 29, 62, 55
        kit.box(px, py, pw, ph, PALETTE["panel_bg"], radius=5)
        if photo:
            p_reader, pw0, ph0 = load_cropped_photo(photo, (120, 130, 680, 665), max_px=420)
            draw_contained_reader(kit, p_reader, pw0, ph0, px + 3, py + 3, pw - 6, ph - 6)
        else:
            # Crisp vector illustration of M5Stack Unit-Compass U134 (white Grove unit + red socket + X/Y/Z compass rose)
            kit.box(px + 13, py + 8, 36, 42, PALETTE["white"], radius=5)
            kit.stroke_box(px + 13, py + 8, 36, 42, PALETTE["line"], 1.2, radius=5)
            kit.box(px + 23, py + 6, 16, 7, PALETTE["crimson"], radius=1.5)
            kit.dot(px + 31, py + 30, 10, PALETTE["violet_tint"])
            kit.rule(px + 31, py + 21, px + 31, py + 39, accent, 1.4)
            kit.rule(px + 22, py + 30, px + 40, py + 30, accent, 1.4)
            kit.dot(px + 31, py + 30, 2.5, accent)

        # Right side: Vector Beam / Field Geometry Diagram
        vx, vy, vw, vh = px + pw + 8, py, gw - pw - 28, ph
        kit.box(vx, vy, vw, vh, "#102132", radius=5)
        mid_y = vy + vh / 2.0

        if code == "U016":
            # Wide 55 deg cone projecting onto 32x24 thermal grid
            c.saveState()
            c.setFillColor(Color(0.96, 0.65, 0.14, alpha=0.26))
            p = c.beginPath()
            p.moveTo(vx + 12, kit.H - mid_y)
            p.lineTo(vx + vw - 44, kit.H - (vy + 7))
            p.lineTo(vx + vw - 44, kit.H - (vy + vh - 7))
            p.close()
            c.drawPath(p, stroke=0, fill=1)
            c.restoreState()
            kit.dot(vx + 12, mid_y, 4, PALETTE["amber_bright"])
            # Mini heatmap grid on right
            gx0, gy_hm = vx + vw - 42, vy + 8
            heat = [
                ["#1E3A8A", "#1D4ED8", "#38BDF8", "#FBBF24", "#1D4ED8"],
                ["#1E3A8A", "#0284C7", "#F59E0B", "#EF4444", "#38BDF8"],
                ["#172554", "#1D4ED8", "#FBBF24", "#F97316", "#0284C7"],
                ["#172554", "#1E3A8A", "#0284C7", "#38BDF8", "#1E3A8A"],
            ]
            for r_i, row_cols in enumerate(heat):
                for c_i, hc in enumerate(row_cols):
                    kit.box(gx0 + c_i * 6.8, gy_hm + r_i * 10.2, 6.0, 9.2, hc)
            kit.label(vx + 16, vy + 14, "32x24 Map", size=7.6, font="B", color=PALETTE["amber_bright"], limit=74)

        elif code == "U172":
            # Narrow laser beam across doorway to far wall / passing book
            kit.box(vx + vw - 14, vy + 6, 6, vh - 12, "#475569")  # Far doorframe
            kit.box(vx + vw * 0.56, vy + 12, 10, vh - 20, "#12C4A3", radius=2)  # Passing object
            c.setStrokeColor(HexColor("#34D399"))
            c.setLineWidth(2.2)
            c.line(vx + 12, kit.H - mid_y, vx + vw * 0.56, kit.H - mid_y)
            c.saveState()
            c.setDash(2, 2)
            c.setStrokeColor(HexColor("#64748B"))
            c.line(vx + vw * 0.56 + 10, kit.H - mid_y, vx + vw - 14, kit.H - mid_y)
            c.restoreState()
            kit.dot(vx + 12, mid_y, 4, "#34D399")
            kit.label(vx + 16, vy + 14, "Up to 4 m beam", size=7.6, font="B", color="#6EE7B7", limit=95)
            kit.label(vx + 16, vy + vh - 7, "550 mm < 72%!", size=7.4, font="M", color=PALETTE["white"], limit=95)

        elif code == "U028":
            # Close-range 90-deg spot cone onto nearby book surface
            kit.box(vx + vw * 0.54, vy + 9, 8, vh - 18, "#38BDF8", radius=2)
            c.saveState()
            c.setFillColor(Color(0.22, 0.74, 0.97, alpha=0.28))
            p = c.beginPath()
            p.moveTo(vx + 18, kit.H - mid_y)
            p.lineTo(vx + vw * 0.54, kit.H - (vy + 11))
            p.lineTo(vx + vw * 0.54, kit.H - (vy + vh - 11))
            p.close()
            c.drawPath(p, stroke=0, fill=1)
            c.restoreState()
            kit.dot(vx + 18, mid_y, 4, "#38BDF8")
            kit.label(vx + vw * 0.62, vy + 22, "1 Spot C", size=8.0, font="B", color="#7DD3FC", limit=62)
            kit.label(vx + vw * 0.62, vy + 36, "Hold close!", size=7.5, font="R", color=PALETTE["white"], limit=62)

        else:
            # U134 EMF magnetic field rings around a speaker/fan (clipped cleanly inside dark box)
            sp_x = vx + vw - 28
            kit.box(sp_x - 9, mid_y - 14, 18, 28, "#334155", radius=3)
            kit.dot(sp_x, mid_y - 6, 4.0, "#94A3B8")
            kit.dot(sp_x, mid_y + 6, 5.8, "#94A3B8")
            kit.dot(sp_x, mid_y + 6, 2.2, "#1E293B")
            for rad in (11, 17, 22):
                c.saveState()
                c.setStrokeColor(Color(0.67, 0.55, 0.98, alpha=0.65))
                c.setLineWidth(1.2)
                c.circle(sp_x, kit.H - mid_y, rad, stroke=1, fill=0)
                c.restoreState()
            kit.dot(vx + 18, mid_y, 4.5, "#C4B5FD")
            kit.rule(vx + 24, mid_y, vx + 44, mid_y, "#C4B5FD", 1.8)
            kit.label(vx + 10, vy + 13.5, "Speaker / Fan", size=7.6, font="B", color="#DDD6FE", limit=95)
            kit.label(vx + 10, vy + vh - 6.5, "+25 mG spike", size=7.4, font="M", color=PALETTE["white"], limit=95)

        kit.para(cx + 10, py + ph + 11, gw - 20, desc, size=8.3, leading=11.2, color=PALETTE["ink"], max_lines=2)

    return y + h


# ============================================================================
# 6. DIAGRAM 5: 5-LED K-II METER & DUAL-MIC LEFT/RIGHT SOUND WAVE COMPASS
# ============================================================================
def draw_kii_and_compass(kit, x: float, y: float, w: float, h: float) -> float:
    """Twin vector diagram: (Left) 5-LED K-II Style PKE Meter thresholds; (Right) Dual-Mic Left/Right Sound Wave Compass."""
    c = kit.c
    gap = 12.0
    cw = (w - gap) / 2.0

    # --- Left: 5-LED K-II PKE Bar ---
    kit.card(x, y, cw, h, fill=PALETTE["card_bg"], stroke=PALETTE["emerald"], radius=8)
    kit.box(x, y, cw, 26, PALETTE["obsidian"], radius=8)
    kit.box(x, y + 14, cw, 12, PALETTE["obsidian"])
    kit.label(x + 12, y + 17.5, "5-LED K-II STYLE PKE BAR", size=9.6, font="X", color=PALETTE["emerald_bright"], limit=cw - 24)

    leds = [
        ("LED 1", "1 - 16", "Quiet room baseline", "#10B981"),
        ("LED 2", "17 - 35", "Small stir or whisper", "#84CC16"),
        ("LED 3", "36 - 57", "Active clue! Check lines", "#EAB308"),
        ("LED 4", "58 - 79", "Strong jump nearby", "#F97316"),
        ("LED 5", "80 - 100", "Big multi-sensor spike!", "#EF4444"),
    ]
    lx0 = x + 12.0
    lw_seg = (cw - 24.0 - 4 * 6.0) / 5.0
    ly0 = y + 36.0
    for i, (name, rng, _, col) in enumerate(leds):
        sx = lx0 + i * (lw_seg + 6.0)
        kit.box(sx, ly0, lw_seg, 24, PALETTE["obsidian"], radius=4)
        kit.box(sx + 3, ly0 + 3, lw_seg - 6, 18, col, radius=2.5)
        kit.label(sx + lw_seg / 2, ly0 + 36, rng, size=8.0, font="M", color=PALETTE["ink"], align="center", limit=lw_seg + 4)

    ry = ly0 + 48.0
    for name, rng, meaning, col in leds:
        kit.dot(lx0 + 5, ry - 3, 4.0, col)
        kit.label(lx0 + 14, ry, f"{name} ({rng}):", size=8.5, font="B", color=PALETTE["ink"], limit=82)
        kit.label(lx0 + 92, ry, meaning, size=8.5, font="R", color=PALETTE["muted"], limit=cw - 106)
        ry += 15.0

    kit.box(lx0, y + h - 34, cw - 24, 24, PALETTE["emerald_tint"], radius=5)
    kit.label(lx0 + 8, y + h - 18.5, "Rule: Score 73 = sensor change, NOT 73% ghost!", size=8.0, font="B", color=PALETTE["emerald"], limit=cw - 36)

    # --- Right: Dual-Mic Left / Right Sound Wave Compass ---
    rx = x + cw + gap
    kit.card(rx, y, cw, h, fill=PALETTE["card_bg"], stroke=PALETTE["cyan"], radius=8)
    kit.box(rx, y, cw, 26, PALETTE["obsidian"], radius=8)
    kit.box(rx, y + 14, cw, 12, PALETTE["obsidian"])
    kit.label(rx + 12, y + 17.5, "DUAL-MIC SOUND COMPASS (EVP LAB)", size=9.6, font="X", color="#67E8F9", limit=cw - 24)

    # Vector diagram of sound waves hitting MIC-L before MIC-R + balance meter bar
    bx, by, bw, bh = rx + 12, y + 36, cw - 24, 76
    kit.box(bx, by, bw, bh, "#102132", radius=6)

    # Whisper wave arcs arriving from the left (kept cleanly below "Knock / Whisper" label at by+13)
    src_x, src_y = bx + 20, by + 30
    kit.dot(src_x, src_y, 4.2, PALETTE["amber_bright"])
    for rad in (9, 16, 23):
        c.saveState()
        c.setStrokeColor(HexColor(PALETTE["amber_bright"]))
        c.setLineWidth(1.4)
        c.arc(src_x - rad, kit.H - src_y - rad, src_x + rad, kit.H - src_y + rad, -30, 60)
        c.restoreState()
    kit.label(bx + 10, by + 12.5, "Knock / Whisper", size=7.8, font="B", color=PALETTE["amber_bright"], limit=90)

    # Top edge of Tab5 with MIC-L and MIC-R pins
    tab_x, tab_y, tab_w = bx + 74, by + 22, bw - 86
    kit.box(tab_x, tab_y, tab_w, 16, "#243B53", radius=3)
    mic_l_x = tab_x + 24
    mic_r_x = tab_x + tab_w - 24
    kit.dot(mic_l_x, tab_y + 4, 3.5, "#12C4A3")
    kit.dot(mic_r_x, tab_y + 4, 3.5, "#38BDF8")
    kit.label(mic_l_x, tab_y + 13.5, "MIC-L", size=7.2, font="M", color="#6EE7B7", align="center")
    kit.label(mic_r_x, tab_y + 13.5, "MIC-R", size=7.2, font="M", color="#7DD3FC", align="center")

    # Left / Right balance gauge bar inside dark box
    gx, gy, gw_bar = bx + 16, by + 46, bw - 32
    kit.box(gx, gy, gw_bar, 10, "#1E293B", radius=5)
    mid_gx = gx + gw_bar / 2.0
    kit.box(mid_gx - gw_bar * 0.36, gy + 1.5, gw_bar * 0.36, 7, "#12C4A3", radius=3.5)
    kit.rule(mid_gx, gy - 2, mid_gx, gy + 12, PALETTE["white"], 1.5)
    kit.label(gx + 2, gy + 21, "< LEFT LOUDER", size=7.3, font="B", color="#6EE7B7", limit=85)
    kit.label(gx + gw_bar - 2, gy + 21, "RIGHT >", size=7.3, font="B", color="#94A3B8", align="right", limit=65)

    kit.para(
        rx + 12,
        by + bh + 12,
        cw - 24,
        "Two front microphones compare left and right loudness so you can tell which side of the room made a whisper or knock.",
        size=8.6,
        leading=12.0,
        color=PALETTE["ink"],
        max_lines=3,
    )
    kit.box(rx + 12, y + h - 34, cw - 24, 24, PALETTE["cyan_tint"], radius=5)
    kit.label(rx + 20, y + h - 18.5, "3.5mm headphones unlock Headphone boost on!", size=8.0, font="B", color=PALETTE["cyan"], limit=cw - 36)

    return y + h


# ============================================================================
# 7. DIAGRAM 6: CROPPED STORY & LORE ILLUSTRATIONS
# ============================================================================
def draw_lore_art(
    kit,
    x: float,
    y: float,
    w: float,
    h: float,
    sheet: str,
    quadrant: int = 0,
    caption: str | None = None,
    accent: str = PALETTE["emerald"],
) -> float:
    """Embed a pre-cropped 627x627 storybook watercolor quadrant in a crisp Handbook frame."""
    cap_h = 22.0 if caption else 0.0
    img_h = h - cap_h
    kit.card(x, y, w, h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=8)
    reader, sw, sh = load_lore_quadrant(sheet, quadrant)
    draw_contained_reader(kit, reader, sw, sh, x + 5, y + 5, w - 10, img_h - 10, radius=6)
    if caption:
        kit.box(x + 6, y + img_h - 1, w - 12, cap_h - 4, PALETTE["panel_bg"], radius=4)
        kit.label(x + w / 2, y + img_h + 11.5, caption, size=8.3, font="B", color=accent, align="center", limit=w - 20)
    return y + h


@lru_cache(maxsize=1)
def load_screen_manifest() -> dict:
    manifest_path = SCREENS_DIR / "manifest.json"
    if manifest_path.is_file():
        return json.loads(manifest_path.read_text(encoding="utf-8")).get("screens", {})
    return {}


def _spread_positions(vals: list[float], lo: float, hi: float, min_gap: float = 19.5) -> list[float]:
    """Spread sorted 1D badge coordinates within [lo, hi] so adjacent badges never collide."""
    n = len(vals)
    if n == 0:
        return []
    if n == 1:
        return [min(hi, max(lo, vals[0]))]
    eff_gap = min(min_gap, (hi - lo) / float(max(1, n - 1)))
    pos = [min(hi, max(lo, v)) for v in vals]
    for i in range(1, n):
        if pos[i] < pos[i - 1] + eff_gap:
            pos[i] = pos[i - 1] + eff_gap
    if pos[-1] > hi:
        pos[-1] = hi
        for i in range(n - 2, -1, -1):
            if pos[i] > pos[i + 1] - eff_gap:
                pos[i] = pos[i + 1] - eff_gap
    if pos[0] < lo:
        pos[0] = lo
        for i in range(1, n):
            if pos[i] < pos[i - 1] + eff_gap:
                pos[i] = pos[i - 1] + eff_gap
    return pos


# ============================================================================
# 8. DIAGRAM 7: ANNOTATED UI SCREEN TOURS ([1], [2], [3] AROUND BEZEL + LEGEND)
# ============================================================================
def draw_annotated_screen(
    kit,
    x: float,
    y: float,
    w: float,
    screen_file: str,
    callouts: Iterable[dict],
    crop: tuple[int, int, int, int] | None = None,
    max_screen_h: float = 240.0,
    gutter: float = 23.0,
    legend_cols: int = 2,
    accent: str = PALETTE["emerald"],
    show_legend: bool = True,
) -> float:
    """
    Draw a live PNG screenshot inside a dark Tab5 bezel with numbered callout badges placed in a safe
    outer gutter (NEVER covering UI text!) plus an optional multi-column numbered legend underneath.

    Each item in `callouts` supports either `"region": "<manifest_region_key>"` or `"px", "py"`.
    """
    callouts = list(callouts)
    reader, sw, sh = load_ui_screen(screen_file, crop=crop)
    manifest = load_screen_manifest().get(screen_file, {}).get("regions", {})
    crop_x0 = crop[0] if crop else 0.0
    crop_y0 = crop[1] if crop else 0.0

    has_top = any(c.get("side") == "top" for c in callouts)
    has_bot = any(c.get("side") == "bottom" for c in callouts)
    has_left = any(c.get("side") == "left" for c in callouts)
    has_right = any(c.get("side") == "right" for c in callouts)

    pad_l = gutter if has_left else 5.0
    pad_r = gutter if has_right else 5.0
    pad_t = gutter if has_top else 5.0
    pad_b = gutter if has_bot else 5.0

    avail_w = w - pad_l - pad_r - 8.0
    avail_h = max_screen_h - pad_t - pad_b - 8.0
    scale = min(avail_w / float(sw), avail_h / float(sh))
    pw, ph = sw * scale, sh * scale

    bezel_w, bezel_h = pw + 8.0, ph + 8.0
    bezel_x = x + pad_l + (avail_w + 8.0 - bezel_w) / 2.0
    bezel_y = y + pad_t
    img_x, img_y = bezel_x + 4.0, bezel_y + 4.0

    # Bezel & lossless screenshot
    kit.box(bezel_x, bezel_y, bezel_w, bezel_h, PALETTE["obsidian"], radius=6)
    kit.c.drawImage(reader, img_x, kit.H - img_y - ph, pw, ph)

    # Resolve target coordinates & spread badges per side so badges never collide
    resolved = []
    for item in callouts:
        if "region" in item and item["region"] in manifest:
            reg = manifest[item["region"]]
            fx = (float(reg["cx"]) - crop_x0) / float(sw)
            fy = (float(reg["cy"]) - crop_y0) / float(sh)
        else:
            raw_x, raw_y = float(item["px"]), float(item["py"])
            fx = (raw_x - crop_x0) / float(sw) if raw_x > 1.5 else raw_x
            fy = (raw_y - crop_y0) / float(sh) if raw_y > 1.5 else raw_y
        fx = min(0.985, max(0.015, fx))
        fy = min(0.985, max(0.015, fy))
        tx = img_x + fx * pw
        ty = img_y + fy * ph
        resolved.append({**item, "tx": tx, "ty": ty, "side": item.get("side", "top")})

    for side in ("top", "bottom", "left", "right"):
        group = [r for r in resolved if r["side"] == side]
        if not group:
            continue
        if side in ("top", "bottom"):
            group.sort(key=lambda r: r["tx"])
            spread = _spread_positions([r["tx"] for r in group], bezel_x + 9.0, bezel_x + bezel_w - 9.0, 19.5)
            by_val = bezel_y - 11.5 if side == "top" else bezel_y + bezel_h + 11.5
            for r, bx_val in zip(group, spread):
                r["bx"], r["by"] = bx_val, by_val
                r["elbow_y"] = (bezel_y - 3.0) if side == "top" else (bezel_y + bezel_h + 3.0)
                r["elbow_x"] = r["tx"] if abs(bx_val - r["tx"]) > 1.5 else None
        else:
            group.sort(key=lambda r: r["ty"])
            spread = _spread_positions([r["ty"] for r in group], bezel_y + 9.0, bezel_y + bezel_h - 9.0, 19.5)
            bx_val = bezel_x - 11.5 if side == "left" else bezel_x + bezel_w + 11.5
            for r, by_val in zip(group, spread):
                r["bx"], r["by"] = bx_val, by_val
                r["elbow_x"] = (bezel_x - 3.0) if side == "left" else (bezel_x + bezel_w + 3.0)
                r["elbow_y"] = r["ty"] if abs(by_val - r["ty"]) > 1.5 else None

    for r in resolved:
        col = r.get("color", accent)
        ex = r.get("elbow_x")
        ey = r.get("elbow_y") if ex is not None else None
        if r["side"] in ("left", "right") and r.get("elbow_y") is not None:
            ex = r.get("elbow_x")
            ey = r.get("elbow_y")
        draw_pin_callout(
            kit,
            r["tx"],
            r["ty"],
            r["bx"],
            r["by"],
            r["num"],
            None,
            color=col,
            elbow_x=ex if (ex is not None and ey is not None) else None,
            elbow_y=ey if (ex is not None and ey is not None) else None,
            badge_r=8.0,
        )

    cur_y = bezel_y + bezel_h + pad_b + 4.0
    if not callouts or not show_legend:
        return cur_y

    # Multi-column legend box underneath (with 8 pt left & 8 pt right inner padding)
    col_gap = 12.0
    col_w = (w - 16.0 - (legend_cols - 1) * col_gap) / float(legend_cols)
    rows_count = math.ceil(len(callouts) / float(legend_cols))

    row_heights = []
    grouped: list[list[dict]] = []
    for r_idx in range(rows_count):
        row_items = []
        max_rh = 18.0
        for c_i in range(legend_cols):
            idx = r_idx * legend_cols + c_i
            if idx >= len(callouts):
                continue
            it = callouts[idx]
            title_str = it["title"] + (":" if it.get("desc") else "")
            desc_str = (" " + it["desc"]) if it.get("desc") else ""
            lines = kit.layout_rich_lines(
                [(title_str, "B", PALETTE["ink"]), (desc_str, "R", PALETTE["muted"])],
                max_w=col_w - 21.0,
                size=8.7,
            )
            rh = max(17.0, len(lines) * 11.8 + 3.0)
            max_rh = max(max_rh, rh)
            row_items.append(it)
        row_heights.append(max_rh)
        grouped.append(row_items)

    total_leg_h = sum(row_heights) + 10.0
    kit.card(x, cur_y, w, total_leg_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=7)

    ry = cur_y + 6.0
    for r_idx, row_items in enumerate(grouped):
        for c_i, it in enumerate(row_items):
            lx = x + 8.0 + c_i * (col_w + col_gap)
            col = it.get("color", accent)
            kit.dot(lx + 7.2, ry + 6.8, 7.2, col)
            kit.label(lx + 7.2, ry + 9.8, str(it["num"]), size=8.2, font="B", color=PALETTE["white"], align="center")
            title_str = it["title"] + (":" if it.get("desc") else "")
            desc_str = (" " + it["desc"]) if it.get("desc") else ""
            kit.rich_inline_para(
                lx + 19.0,
                ry + 9.9,
                col_w - 21.0,
                [(title_str, "B", PALETTE["ink"]), (desc_str, "R", PALETTE["muted"])],
                size=8.7,
                leading=11.8,
            )
        ry += row_heights[r_idx]

    return cur_y + total_leg_h


# ============================================================================
# 9. DIAGRAM 8: FULL-PAGE PRINTABLE "OFFICIAL GHOST DETECTIVE CASE LOG"
# ============================================================================
def draw_case_log_sheet(kit, x: float, y: float, w: float, h: float) -> float:
    """Ink-friendly, crisp printable back-page Official Ghost Detective Case Log worksheet."""
    c = kit.c

    def checkbox(cx_box: float, cy_box: float, text: str, size: float = 9.2, limit: float = 150.0):
        kit.stroke_box(cx_box, cy_box - 8.2, 9.5, 9.5, PALETTE["obsidian"], 1.1, radius=1.8, fill=PALETTE["white"])
        kit.label(cx_box + 13.5, cy_box, text, size=size, font="R", color=PALETTE["ink"], limit=limit)

    def write_field(fx: float, fy: float, fw: float, title: str):
        kit.card(fx, fy, fw, 34, fill=PALETTE["white"], stroke=PALETTE["line"], radius=5)
        kit.label(fx + 8, fy + 12, title.upper(), size=7.6, font="M", color=PALETTE["emerald"], limit=fw - 16)
        kit.rule(fx + 8, fy + 27, fx + fw - 8, fy + 27, PALETTE["line"], 0.9)

    # Row 1: Investigator Metadata
    cur = y
    w3 = (w - 16.0) / 3.0
    write_field(x, cur, w3 + 24, "Lead Ghost Detective & Partner")
    write_field(x + w3 + 32, cur, w3 - 24, "Date & Start Time")
    write_field(x + 2 * w3 + 16, cur, w3, "Room & Session # (GT/...)")
    cur += 40.0

    # Row 2: Room Conditions & Built-In Tools / Optional Port A (side-by-side)
    half_w = (w - 10.0) / 2.0
    row2_h = 84.0
    kit.card(x, cur, half_w, row2_h, fill=PALETTE["white"], stroke=PALETTE["line"], radius=6)
    kit.label(x + 10, cur + 14, "1. ROOM & SAFETY CHECK BEFORE HUNT", size=8.6, font="X", color=PALETTE["obsidian"], limit=half_w - 20)
    checks_left = [
        "Asked permission first", "Steady table / tripod",
        "Windows & vents checked", "Pets & fans noted",
        "Steady lamp on", "Card ready on Home",
    ]
    for i, txt in enumerate(checks_left):
        checkbox(x + 10 + (i % 2) * (half_w / 2 - 4), cur + 31 + (i // 2) * 18, txt, size=8.0, limit=half_w / 2 - 20)

    rx = x + half_w + 10.0
    kit.card(rx, cur, half_w, row2_h, fill=PALETTE["white"], stroke=PALETTE["line"], radius=6)
    kit.fit_label(rx + 10, cur + 14, "2. BUILT-IN TOOLS & OPTIONAL PORT A", size=8.6, limit=half_w - 20, min_size=7.6, font="X", color=PALETTE["obsidian"])
    tools_right = [
        "Home (Arm all sensors)", "PKE Meter / Trap Cam",
        "EVP Lab / Headphones", "Music Box (Locked!)",
        "RF & Drain Baseline", "Port A Bench sim",
    ]
    for i, txt in enumerate(tools_right):
        checkbox(rx + 10 + (i % 2) * (half_w / 2 - 4), cur + 29 + (i // 2) * 15, txt, size=8.0, limit=half_w / 2 - 20)
    checkbox(rx + 10, cur + 74, "Optional Port A Add-On (if plugged in)", size=8.0, limit=half_w - 28)
    cur += row2_h + 6.0

    # Row 3: Clues Spotted Table (4 Findings Rows)
    tbl_h = 132.0
    kit.card(x, cur, w, tbl_h, fill=PALETTE["white"], stroke=PALETTE["obsidian"], radius=6)
    kit.box(x, cur, w, 22, PALETTE["obsidian"], radius=6)
    kit.box(x, cur + 12, w, 10, PALETTE["obsidian"])
    cols = [
        (8, "CLUE TIME", 66),
        (78, "SOUND (dB)", 64),
        (146, "SHAKE (mg)", 66),
        (216, "MOTION (%)", 62),
        (284, "RADIO / OPT. PORT A", 96),
        (386, "2+ SENSORS?", 74),
        (464, "STAR?", 58),
    ]
    for dx, cname, clim in cols:
        kit.label(x + dx, cur + 14.5, cname, size=7.8, font="M", color=PALETTE["emerald_bright"], limit=clim)

    for r_i in range(4):
        ry = cur + 22 + r_i * 27.0
        if r_i % 2 == 1:
            kit.box(x + 2, ry, w - 4, 27.0, PALETTE["panel_bg"])
        if r_i > 0:
            kit.rule(x + 2, ry, x + w - 2, ry, PALETTE["line_soft"], 0.8)
        for dx, _, _ in cols[1:]:
            kit.rule(x + dx - 5, ry + 3, x + dx - 5, ry + 24, PALETTE["line_soft"], 0.7)
        checkbox(x + 392, ry + 17, "Yes", size=8.2, limit=30)
        checkbox(x + 430, ry + 17, "No", size=8.2, limit=26)
        checkbox(x + 474, ry + 17, "Star", size=8.2, limit=42)
    cur += tbl_h + 6.0

    # Row 4: Ordinary Suspects Tested
    susp_h = 56.0
    kit.card(x, cur, w, susp_h, fill=PALETTE["amber_tint"], stroke=PALETTE["amber"], radius=6)
    kit.label(x + 10, cur + 14, "3. ORDINARY SUSPECTS WE TESTED (CHANGE ONE THING & COMPARE!)", size=8.6, font="X", color=PALETTE["amber"], limit=w - 20)
    suspects = [
        "Tap table vs. Clap in air",
        "Closed curtains (car lights)",
        "Heater / AC draft / glass",
        "Speaker / fan / router",
        "Book vs. doorway shadow",
        "Wrote EVP notes separately",
    ]
    sw_col = (w - 20.0) / 3.0
    for i, txt in enumerate(suspects):
        checkbox(x + 10 + (i % 3) * sw_col, cur + 30 + (i // 3) * 16, txt, size=8.0, limit=sw_col - 18)
    cur += susp_h + 6.0

    # Row 5: Official Verdict (left) + Room Map & Clue Sketch Box (right)
    rem_h = max(128.0, (y + h) - cur)
    vw = 228.0
    kit.card(x, cur, vw, rem_h, fill=PALETTE["white"], stroke=PALETTE["emerald"], radius=6)
    kit.label(x + 10, cur + 15, "4. DETECTIVE VERDICT", size=9.0, font="X", color=PALETTE["emerald"], limit=vw - 20)
    verdicts = [
        "Solved! Matched an everyday test",
        "Interesting! Repeat same time tomorrow",
        "Unsolved Mystery! 2+ sensors agreed",
    ]
    for i, txt in enumerate(verdicts):
        checkbox(x + 10, cur + 32 + i * 17, txt, size=8.3, limit=vw - 28)

    kit.label(x + 10, cur + 90, "OUR BEST EXPLANATION & NEXT TEST:", size=7.6, font="M", color=PALETTE["muted"], limit=vw - 20)
    line_y = cur + 108.0
    while line_y < cur + rem_h - 8.0:
        kit.rule(x + 10, line_y, x + vw - 10, line_y, PALETTE["line"], 0.8)
        line_y += 18.0

    # Sketch box with light 18 pt engineering dot grid
    sk_x = x + vw + 10.0
    sk_w = w - vw - 10.0
    kit.card(sk_x, cur, sk_w, rem_h, fill=PALETTE["white"], stroke=PALETTE["cyan"], radius=6)
    kit.label(sk_x + 10, cur + 15, "5. ROOM MAP & CLUE SKETCH (TAB5, DOOR & CLUES)", size=8.4, font="X", color=PALETTE["cyan"], limit=sk_w - 20)
    c.setFillColor(HexColor(PALETTE["line"]))
    gx = sk_x + 16.0
    while gx < sk_x + sk_w - 10.0:
        gy = cur + 28.0
        while gy < cur + rem_h - 10.0:
            c.circle(gx, kit.H - gy, 0.75, stroke=0, fill=1)
            gy += 16.0
        gx += 16.0

    return cur + rem_h
