"""ReportLab layout engine & typesetter for Donnie's Illustrated GhostTrap Field Handbook."""

from __future__ import annotations

import argparse
import io
import os
import re
import sys
from pathlib import Path
from typing import Any, Sequence

from reportlab import rl_config
from reportlab.lib.colors import HexColor
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen.canvas import Canvas

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import content as manual_content  # noqa: E402
from diagrams import (  # noqa: E402
    CHAPTER_COLORS,
    PALETTE,
    draw_annotated_screen,
    draw_case_log_sheet,
    draw_contained_reader,
    draw_cover_hero,
    draw_hardware_diagram,
    draw_kii_and_compass,
    draw_lore_art,
    draw_motion_time_machine,
    draw_port_a_lineup,
    draw_two_ways_to_hold,
    load_cropped_photo,
    load_ui_screen,
)

# Keep compressed photos and subsetted fonts in binary streams for a compact 2-5 MB PDF.
rl_config.useA85 = False

REPO_ROOT = HERE.parents[1]
DEFAULT_OUT = REPO_ROOT / "output/pdf/Donnies-Ghost-Trap-Manual.pdf"
FONT_DIR = Path(os.getenv("GUIDE_FONTS", "/usr/share/fonts/TTF"))

PAGE_W = 612.0
PAGE_H = 792.0
MARGIN_X = 40.0
CONTENT_W = PAGE_W - 2 * MARGIN_X  # 532.0 pt
SAFE_MIN_X = 36.0
SAFE_MAX_X = 576.0
SAFE_MIN_Y = 32.0
SAFE_MAX_Y = 758.0
BODY_TOP = 122.0
BODY_BOTTOM = 724.0

_FONTS_REGISTERED = False


def _find_font(*candidates: str | Path | None) -> str:
    for cand in candidates:
        if cand and Path(cand).is_file():
            return str(cand)
    raise FileNotFoundError(f"Missing required font; checked: {[str(c) for c in candidates if c]}")


def register_fonts() -> None:
    global _FONTS_REGISTERED
    if _FONTS_REGISTERED:
        return
    opensans = {
        "R": "OpenSans-Regular",
        "S": "OpenSans-SemiBold",
        "B": "OpenSans-Bold",
        "X": "OpenSans-ExtraBold",
        "I": "OpenSans-Italic",
        "C": "OpenSans-CondensedExtraBold",
    }
    for alias, stem in opensans.items():
        pdfmetrics.registerFont(
            TTFont(
                alias,
                _find_font(
                    FONT_DIR / f"{stem}.ttf",
                    Path("/usr/share/fonts/TTF") / f"{stem}.ttf",
                    Path("/usr/share/fonts/open-sans") / f"{stem}.ttf",
                ),
            )
        )
    pdfmetrics.registerFont(
        TTFont(
            "M",
            _find_font(
                os.getenv("GUIDE_MONO_FONT"),
                Path("/usr/share/fonts/ttf-ia-writer/iAWriterMonoS-Bold.ttf"),
                Path("/usr/share/fonts/liberation/LiberationMono-Bold.ttf"),
                Path("/usr/share/fonts/noto/NotoSansMono-Bold.ttf"),
                FONT_DIR / "JetBrainsMono-Bold.ttf",
            ),
        )
    )
    _FONTS_REGISTERED = True


_INLINE_TOKEN_RE = re.compile(r"(`[^`]+`|\*\*[^*]+\*\*)")


def strip_md(text: str) -> str:
    s = re.sub(r"\*\*([^*]+)\*\*", r"\1", str(text))
    return re.sub(r"`([^`]+)`", r"\1", s)


class PagePainter:
    """Top-down coordinate ReportLab painter with hard mathematical overflow & collision guards."""

    def __init__(self, canvas: Canvas, total_pages: int = 36, toc_page: int = 2):
        self.c = canvas
        self.W = PAGE_W
        self.H = PAGE_H
        self.total_pages = total_pages
        self.toc_page = toc_page
        self.page_no = 0
        self.toc_entries: list[dict[str, Any]] = []
        self._text_boxes: list[tuple[float, float, float, float, str]] = []

    def str_w(self, text: str, font: str = "R", size: float = 12.0) -> float:
        return float(pdfmetrics.stringWidth(text, font, size))

    def check_y(self, y_val: float, context: str, limit: float = BODY_BOTTOM) -> None:
        if y_val > limit + 0.5:
            raise ValueError(
                f"Page {self.page_no}: vertical overflow in {context} ({y_val:.1f} > {limit:.1f} pt)"
            )

    def _record_text_bbox(
        self,
        x0: float,
        y_baseline: float,
        x1: float,
        size: float,
        text: str,
        check_bounds: bool = True,
        check_overlap: bool = True,
    ) -> None:
        if not text.strip():
            return
        y0 = y_baseline - size * 0.78
        y1 = y_baseline + size * 0.20
        if check_bounds:
            if x0 < SAFE_MIN_X - 0.6 or x1 > SAFE_MAX_X + 0.6 or y0 < SAFE_MIN_Y - 0.6 or y1 > SAFE_MAX_Y + 0.6:
                raise ValueError(
                    f"Page {self.page_no}: margin breach ({x0:.1f}..{x1:.1f}, {y0:.1f}..{y1:.1f}) for {text!r}"
                )
        if check_overlap:
            for px0, py0, px1, py1, ptxt in self._text_boxes:
                ox = min(x1, px1) - max(x0, px0)
                oy = min(y1, py1) - max(y0, py0)
                if ox > 1.6 and oy > 2.2:
                    raise ValueError(
                        f"Page {self.page_no}: text overlap ({ox:.1f}x{oy:.1f} pt) between {ptxt!r} and {text!r}"
                    )
        self._text_boxes.append((x0, y0, x1, y1, text))

    # --- Basic Vector Primitives ---
    def box(self, x: float, y: float, w: float, h: float, color: str, radius: float = 0.0) -> None:
        self.c.setFillColor(HexColor(color))
        if radius > 0:
            self.c.roundRect(x, self.H - y - h, w, h, radius, stroke=0, fill=1)
        else:
            self.c.rect(x, self.H - y - h, w, h, stroke=0, fill=1)

    def stroke_box(
        self,
        x: float,
        y: float,
        w: float,
        h: float,
        stroke: str,
        weight: float = 1.0,
        radius: float = 0.0,
        fill: str | None = None,
    ) -> None:
        if fill:
            self.c.setFillColor(HexColor(fill))
        self.c.setStrokeColor(HexColor(stroke))
        self.c.setLineWidth(weight)
        has_fill = 1 if fill else 0
        if radius > 0:
            self.c.roundRect(x, self.H - y - h, w, h, radius, stroke=1, fill=has_fill)
        else:
            self.c.rect(x, self.H - y - h, w, h, stroke=1, fill=has_fill)

    def card(
        self,
        x: float,
        y: float,
        w: float,
        h: float,
        fill: str = PALETTE["card_bg"],
        stroke: str = PALETTE["line"],
        radius: float = 8.0,
        weight: float = 1.0,
    ) -> None:
        self.stroke_box(x, y, w, h, stroke=stroke, weight=weight, radius=radius, fill=fill)

    def rule(self, x0: float, y0: float, x1: float, y1: float, color: str = PALETTE["line"], weight: float = 1.0) -> None:
        self.c.setStrokeColor(HexColor(color))
        self.c.setLineWidth(weight)
        self.c.line(x0, self.H - y0, x1, self.H - y1)

    def dot(self, x: float, y: float, r: float = 3.0, color: str = PALETTE["emerald"]) -> None:
        self.c.setFillColor(HexColor(color))
        self.c.circle(x, self.H - y, r, stroke=0, fill=1)

    def pulse(self, x: float, y: float, scale: float = 1.0, color: str = PALETTE["emerald_bright"], end_col: str = PALETTE["amber_bright"]) -> None:
        pts = [(0, 0), (9, 0), (13, -5), (17, 8), (22, -11), (27, 4), (31, 0), (41, 0)]
        for (a, b), (d, e) in zip(pts, pts[1:]):
            self.rule(x + a * scale, y + b * scale, x + d * scale, y + e * scale, color, 1.9 * scale)
        self.dot(x + 41 * scale, y, 2.3 * scale, end_col)

    # --- Strict Typography Primitives ---
    def label(
        self,
        x: float,
        y: float,
        text: str,
        size: float = 12.0,
        font: str = "R",
        color: str = PALETTE["ink"],
        align: str = "left",
        limit: float | None = None,
        check_bounds: bool = True,
        check_overlap: bool = True,
    ) -> float:
        s = strip_md(text)
        tw = self.str_w(s, font, size)
        if limit is not None and tw > limit + 0.35:
            raise ValueError(
                f"Page {self.page_no}: wide label (+{tw - limit:.1f} pt over {limit:.1f} pt): {s!r}"
            )
        if align == "left":
            x0, x1 = x, x + tw
            draw_fn = self.c.drawString
        elif align == "center":
            x0, x1 = x - tw / 2.0, x + tw / 2.0
            draw_fn = self.c.drawCentredString
        elif align == "right":
            x0, x1 = x - tw, x
            draw_fn = self.c.drawRightString
        else:
            raise ValueError(f"Unknown align: {align}")

        self._record_text_bbox(x0, y, x1, size, s, check_bounds=check_bounds, check_overlap=check_overlap)
        self.c.setFillColor(HexColor(color))
        self.c.setFont(font, size)
        draw_fn(x, self.H - y, s)
        return tw

    def fit_label(
        self,
        x: float,
        y: float,
        text: str,
        size: float,
        limit: float,
        min_size: float = 8.0,
        font: str = "X",
        color: str = PALETTE["ink"],
        align: str = "left",
    ) -> float:
        s = strip_md(text)
        cur_sz = size
        while cur_sz > min_size and self.str_w(s, font, cur_sz) > limit:
            cur_sz = round(cur_sz - 0.3, 2)
        return self.label(x, y, s, size=cur_sz, font=font, color=color, align=align, limit=limit)

    def tag(self, x: float, y: float, text: str, color: str = PALETTE["emerald"], size: float = 9.0) -> float:
        return self.label(x, y, text.upper(), size=size, font="M", color=color, limit=SAFE_MAX_X - x)

    def wrap_lines(self, text: str, font: str, size: float, max_w: float) -> list[str]:
        rows: list[str] = []
        for raw_para in str(text).split("\n"):
            clean = strip_md(raw_para)
            words = clean.split()
            if not words:
                rows.append("")
                continue
            cur = ""
            for word in words:
                if self.str_w(word, font, size) > max_w + 0.35:
                    raise ValueError(f"Page {self.page_no}: word {word!r} wider than {max_w:.1f} pt")
                trial = f"{cur} {word}".strip() if cur else word
                if cur and self.str_w(trial, font, size) > max_w:
                    rows.append(cur)
                    cur = word
                else:
                    cur = trial
            rows.append(cur)
        return rows

    def _tokenize_rich(
        self,
        text: str,
        base_font: str,
        base_color: str,
        bold_color: str | None = None,
        code_color: str | None = None,
    ) -> list[list[tuple[str, str, str, bool]]]:
        """Parse paragraphs into tokens (word, font, color, attach_prev), handling **bold**, `button`, & tight punctuation."""
        b_col = bold_color or base_color
        c_col = code_color or PALETTE["obsidian"]
        paragraphs: list[list[tuple[str, str, str, bool]]] = []
        for raw_line in str(text).split("\n"):
            tokens: list[tuple[str, str, str, bool]] = []
            prev_ended_ws = True
            for part in _INLINE_TOKEN_RE.split(raw_line):
                if not part:
                    continue
                if part.startswith("`") and part.endswith("`") and len(part) >= 2:
                    inner = part[1:-1]
                    words = inner.split()
                    for idx, w in enumerate(words):
                        att = (idx == 0 and bool(tokens) and not prev_ended_ws)
                        tokens.append((w, "B", c_col, att))
                    prev_ended_ws = False
                elif part.startswith("**") and part.endswith("**") and len(part) >= 4:
                    inner = part[2:-2].replace("`", "")
                    words = inner.split()
                    for idx, w in enumerate(words):
                        att = (idx == 0 and bool(tokens) and not prev_ended_ws)
                        tokens.append((w, "B", b_col, att))
                    prev_ended_ws = False
                else:
                    starts_ws = part[0].isspace()
                    ends_ws = part[-1].isspace()
                    words = part.split()
                    for idx, w in enumerate(words):
                        att = (idx == 0 and bool(tokens) and not prev_ended_ws and not starts_ws)
                        tokens.append((w, base_font, base_color, att))
                    prev_ended_ws = ends_ws if words else (prev_ended_ws or starts_ws)
            paragraphs.append(tokens)
        return paragraphs

    def layout_rich_lines(
        self,
        spans_or_text: str | Sequence[tuple[str, str, str]],
        max_w: float,
        size: float = 11.6,
        base_font: str = "R",
        base_color: str = PALETTE["ink"],
        bold_color: str | None = None,
        code_color: str | None = None,
    ) -> list[list[tuple[str, str, str, bool]]]:
        """Wrap rich tokens into measured lines; tokens with attach_prev=True glue tightly to the preceding token."""
        if isinstance(spans_or_text, str):
            para_tokens = self._tokenize_rich(spans_or_text, base_font, base_color, bold_color, code_color)
        else:
            flat: list[tuple[str, str, str, bool]] = []
            prev_ws = True
            for seg_text, seg_font, seg_col in spans_or_text:
                if not seg_text:
                    continue
                starts_ws = seg_text[0].isspace()
                ends_ws = seg_text[-1].isspace()
                sub_paras = self._tokenize_rich(seg_text, seg_font, seg_col, seg_col, seg_col)
                for p_idx, sub_p in enumerate(sub_paras):
                    for t_idx, (w, fnt, col, att) in enumerate(sub_p):
                        if p_idx == 0 and t_idx == 0:
                            att = bool(flat) and not prev_ws and not starts_ws
                        flat.append((w, fnt, col, att))
                prev_ws = ends_ws
            para_tokens = [flat]

        space_w = self.str_w(" ", base_font, size)
        lines: list[list[tuple[str, str, str, bool]]] = []
        for tokens in para_tokens:
            if not tokens:
                lines.append([])
                continue
            clusters: list[list[tuple[str, str, str, bool]]] = []
            for tok in tokens:
                if tok[3] and clusters:
                    clusters[-1].append(tok)
                else:
                    clusters.append([tok])

            cur_line: list[tuple[str, str, str, bool]] = []
            cur_w = 0.0
            for cluster in clusters:
                cw = sum(self.str_w(w, fnt, size) for w, fnt, _, _ in cluster)
                if cw > max_w + 0.35:
                    joined = "".join(w for w, _, _, _ in cluster)
                    raise ValueError(f"Page {self.page_no}: token {joined!r} wider than {max_w:.1f} pt")
                needed = cw if not cur_line else (cur_w + space_w + cw)
                if cur_line and needed > max_w:
                    lines.append(cur_line)
                    first_w, first_f, first_c, _ = cluster[0]
                    cur_line = [(first_w, first_f, first_c, False), *cluster[1:]]
                    cur_w = cw
                else:
                    if not cur_line:
                        first_w, first_f, first_c, _ = cluster[0]
                        cur_line.extend([(first_w, first_f, first_c, False), *cluster[1:]])
                    else:
                        cur_line.extend(cluster)
                    cur_w = needed
            lines.append(cur_line)
        return lines

    def _draw_rich_lines(
        self,
        x: float,
        y: float,
        max_w: float,
        lines: list[list[tuple[str, str, str, bool]]],
        size: float,
        leading: float,
        base_font: str = "R",
        max_lines: int | None = None,
        max_y: float = SAFE_MAX_Y,
    ) -> float:
        if max_lines is not None and len(lines) > max_lines:
            sample = " ".join(w for tok in lines[:2] for w, _, _, _ in tok)
            raise ValueError(
                f"Page {self.page_no}: paragraph exceeded max_lines ({len(lines)} > {max_lines}): {sample!r}"
            )
        space_w = self.str_w(" ", base_font, size)
        for idx, line in enumerate(lines):
            ly = y + idx * leading
            if ly + size * 0.2 > max_y + 0.5:
                sample = " ".join(w for w, _, _, _ in line)
                raise ValueError(
                    f"Page {self.page_no}: paragraph overflowed max_y ({ly:.1f} > {max_y:.1f} pt): {sample!r}"
                )
            if not line:
                continue
            cx = x
            runs: list[tuple[str, str, str, bool]] = []
            for word, fnt, col, att in line:
                if runs and runs[-1][1] == fnt and runs[-1][2] == col:
                    sep = "" if att else " "
                    runs[-1] = (runs[-1][0] + sep + word, fnt, col, runs[-1][3])
                else:
                    runs.append((word, fnt, col, att))
            total_w = 0.0
            line_parts: list[str] = []
            for r_i, (r_txt, r_fnt, r_col, r_att) in enumerate(runs):
                if r_i > 0 and not r_att:
                    cx += space_w
                    total_w += space_w
                    line_parts.append(" ")
                rw = self.str_w(r_txt, r_fnt, size)
                self.c.setFillColor(HexColor(r_col))
                self.c.setFont(r_fnt, size)
                self.c.drawString(cx, self.H - ly, r_txt)
                cx += rw
                total_w += rw
                line_parts.append(r_txt)
            line_text = "".join(line_parts)
            if total_w > max_w + 0.6:
                raise ValueError(f"Page {self.page_no}: wrapped line exceeded {max_w:.1f} pt: {line_text!r}")
            self._record_text_bbox(x, ly, x + total_w, size, line_text)
        return y + len(lines) * leading

    def para(
        self,
        x: float,
        y: float,
        w: float,
        text: str,
        size: float = 11.6,
        leading: float = 16.2,
        font: str = "R",
        color: str = PALETTE["ink"],
        bold_color: str | None = None,
        code_color: str | None = None,
        max_lines: int | None = None,
        max_y: float = BODY_BOTTOM,
    ) -> float:
        lines = self.layout_rich_lines(
            text,
            max_w=w,
            size=size,
            base_font=font,
            base_color=color,
            bold_color=bold_color,
            code_color=code_color,
        )
        return self._draw_rich_lines(x, y, w, lines, size, leading, base_font=font, max_lines=max_lines, max_y=max_y)

    def rich_inline_para(
        self,
        x: float,
        y: float,
        w: float,
        spans: Sequence[tuple[str, str, str]],
        size: float = 9.5,
        leading: float = 13.0,
        max_lines: int | None = None,
        max_y: float = BODY_BOTTOM,
    ) -> float:
        lines = self.layout_rich_lines(spans, max_w=w, size=size)
        return self._draw_rich_lines(x, y, w, lines, size, leading, max_lines=max_lines, max_y=max_y)

    # --- Page Chrome, Chapter Tabs, Bookmarks & Running Footers ---
    def start_page(
        self,
        title: str,
        chapter_num: int = 0,
        chapter_name: str = "",
        subtitle: str = "",
        in_toc: bool = True,
        is_cover: bool = False,
        toc_title: str | None = None,
    ) -> float:
        if self.page_no > 0:
            self.c.showPage()
        self.page_no += 1
        self._text_boxes.clear()

        dest = f"p{self.page_no}"
        self.c.bookmarkPage(dest)
        clean_title = strip_md(title)
        outline_title = clean_title if not chapter_num else f"Part {chapter_num}: {clean_title}"
        self.c.addOutlineEntry(outline_title, dest, level=0)

        if in_toc and not is_cover and self.page_no != self.toc_page:
            self.toc_entries.append(
                {
                    "page": self.page_no,
                    "chapter_num": chapter_num,
                    "chapter_name": chapter_name,
                    "title": strip_md(toc_title or title),
                }
            )

        self.box(0, 0, self.W, self.H, PALETTE["page_bg"])
        if is_cover:
            return 0.0

        ch_color = CHAPTER_COLORS[(chapter_num - 1) % len(CHAPTER_COLORS)] if chapter_num >= 1 else PALETTE["emerald"]

        # Color-coded outer-margin thumb-index chapter tab (pure vector in right bleed x=586..612)
        if chapter_num >= 1:
            tab_slot = min(6, max(0, chapter_num - 1))
            tab_y = 124.0 + tab_slot * 82.0
            self.box(586.0, tab_y, 26.0, 68.0, ch_color, radius=5.0)
            self.box(598.0, tab_y, 14.0, 68.0, ch_color)
            for p_i in range(chapter_num):
                py = tab_y + 11.0 + p_i * 7.0
                self.box(592.0, py, 12.0, 3.0, PALETTE["white"], radius=1.2)

        # Deep midnight-obsidian top header banner
        ban_x, ban_y, ban_w, ban_h = MARGIN_X, 36.0, CONTENT_W, 74.0
        self.box(ban_x, ban_y, ban_w, ban_h, PALETTE["obsidian"], radius=9.0)
        self.box(ban_x, ban_y, 6.0, ban_h, ch_color, radius=3.0)

        self.pulse(ban_x + 16.0, ban_y + 16.0, scale=0.66, color=PALETTE["emerald_bright"], end_col=PALETTE["amber_bright"])
        eyebrow = f"PART {chapter_num}  /  {chapter_name}" if chapter_num else (chapter_name or "FIELD HANDBOOK")
        self.fit_label(
            ban_x + 50.0,
            ban_y + 19.0,
            eyebrow.upper(),
            size=8.4,
            limit=365.0,
            min_size=6.8,
            font="M",
            color=PALETTE["amber_bright"],
        )
        self.label(
            ban_x + ban_w - 14.0,
            ban_y + 19.0,
            f"PAGE {self.page_no:02d} / {self.total_pages:02d}",
            size=8.6,
            font="M",
            color="#CBD5E1",
            align="right",
            limit=120.0,
        )

        # Adaptive title size so longer page titles always fit cleanly inside the dark banner
        for candidate_sz in (19.5, 18.0, 16.5, 15.0, 13.8):
            if self.str_w(clean_title, "X", candidate_sz) <= ban_w - 28.0:
                title_size = candidate_sz
                break
        else:
            title_size = 13.0
        self.label(
            ban_x + 16.0,
            ban_y + 43.0,
            clean_title,
            size=title_size,
            font="X",
            color=PALETTE["white"],
            limit=ban_w - 28.0,
        )
        if subtitle:
            clean_sub = strip_md(subtitle)
            self.fit_label(
                ban_x + 16.0,
                ban_y + 61.5,
                clean_sub,
                size=9.6,
                limit=ban_w - 28.0,
                min_size=7.4,
                font="S",
                color="#A7F3D0",
            )

        # Running footer with clickable CONTENTS jump link
        self.rule(MARGIN_X, 732.0, MARGIN_X + CONTENT_W, 732.0, PALETTE["line"], 1.0)
        footer_left = (
            f"DONNIE'S GHOST TRAP HANDBOOK   /   PART {chapter_num}: {chapter_name.upper()}"
            if chapter_num
            else "DONNIE'S GHOST TRAP HANDBOOK   /   OFFICIAL DON-TECH"
        )
        self.fit_label(MARGIN_X, 747.0, footer_left, size=8.2, limit=395.0, min_size=6.8, font="B", color=PALETTE["muted"])

        if self.page_no != self.toc_page:
            toc_label = f"CONTENTS  P.{self.toc_page:02d}"
            self.label(
                MARGIN_X + CONTENT_W,
                747.0,
                toc_label,
                size=8.6,
                font="M",
                color=PALETTE["emerald"],
                align="right",
                limit=120.0,
            )
            lw = self.str_w(toc_label, "M", 8.6)
            self.c.linkRect(
                "",
                f"p{self.toc_page}",
                (MARGIN_X + CONTENT_W - lw - 6, self.H - 753.0, MARGIN_X + CONTENT_W + 4, self.H - 735.0),
                relative=0,
                thickness=0,
            )
        else:
            self.label(
                MARGIN_X + CONTENT_W,
                747.0,
                "CLICK ANY TOPIC TO JUMP",
                size=8.4,
                font="M",
                color=PALETTE["emerald"],
                align="right",
                limit=160.0,
            )

        return BODY_TOP

    # --- High-Level Handbook Components ---
    def section_heading(self, y: float, title: str, accent: str = PALETTE["obsidian"], size: float = 13.5, x: float = MARGIN_X, w: float = CONTENT_W) -> float:
        self.box(x, y + 1.5, 4.5, size + 1.0, accent, radius=2.0)
        self.label(x + 11.0, y + size - 0.5, title, size=size, font="X", color=PALETTE["obsidian"], limit=w - 14.0)
        return y + size + 6.5

    def steps_list(
        self,
        y: float,
        items: Sequence[str],
        start: int = 1,
        x: float = MARGIN_X,
        w: float = CONTENT_W,
        size: float = 11.5,
        leading: float = 16.0,
        gap: float = 6.0,
        accent: str = PALETTE["emerald"],
        alternate_amber: bool = False,
    ) -> float:
        cur = y
        for i, item in enumerate(items):
            badge_col = PALETTE["amber"] if (alternate_amber and i % 2 == 1) else accent
            num_val = start + i
            self.dot(x + 10.0, cur + 8.2, 9.6, badge_col)
            self.label(x + 10.0, cur + 11.6, str(num_val), size=9.6, font="X", color=PALETTE["white"], align="center")
            end_y = self.para(
                x + 26.5,
                cur + 11.8,
                w - 26.5,
                item,
                size=size,
                leading=leading,
                bold_color=PALETTE["obsidian"],
            )
            cur = max(cur + 20.5, end_y - leading + 9.0) + gap
        self.check_y(cur - gap, "steps_list")
        return cur - gap + 2.0

    def bullet_list(
        self,
        y: float,
        items: Sequence[str],
        x: float = MARGIN_X,
        w: float = CONTENT_W,
        size: float = 11.3,
        leading: float = 15.6,
        gap: float = 5.0,
        accent: str = PALETTE["emerald"],
    ) -> float:
        cur = y
        for item in items:
            self.dot(x + 5.5, cur + 7.8, 3.2, accent)
            end_y = self.para(x + 16.0, cur + 11.4, w - 16.0, item, size=size, leading=leading)
            cur = end_y - leading + 8.5 + gap
        self.check_y(cur - gap, "bullet_list")
        return cur - gap + 2.0

    def twin_lore_science_card(
        self,
        y: float,
        lore_title: str,
        lore_body: str,
        science_title: str,
        science_body: str,
        x: float = MARGIN_X,
        w: float = CONTENT_W,
        size: float = 10.8,
        leading: float = 14.8,
    ) -> float:
        """Side-by-side equal-height 'Spooky Lore' vs. 'Detective Science' comparison cards."""
        gap = 12.0
        cw = (w - gap) / 2.0
        inner_w = cw - 22.0

        lore_lines = self.layout_rich_lines(lore_body, max_w=inner_w, size=size, base_color=PALETTE["ink"])
        sci_lines = self.layout_rich_lines(science_body, max_w=inner_w, size=size, base_color=PALETTE["ink"])
        lt_lines = self.wrap_lines(lore_title, "X", 11.2, inner_w)
        st_lines = self.wrap_lines(science_title, "X", 11.2, inner_w)

        title_rows = max(len(lt_lines), len(st_lines))
        body_rows = max(len(lore_lines), len(sci_lines))
        card_h = 26.0 + title_rows * 14.0 + 5.0 + body_rows * leading + 9.0
        self.check_y(y + card_h, f"twin_lore_science_card({lore_title})")

        # Left: Spooky Lore Card
        self.card(x, y, cw, card_h, fill=PALETTE["violet_tint"], stroke=PALETTE["violet"], radius=8.0, weight=1.2)
        self.box(x, y, cw, 20.0, PALETTE["violet"], radius=8.0)
        self.box(x, y + 10.0, cw, 10.0, PALETTE["violet"])
        self.label(x + 11.0, y + 14.0, "GHOST LORE & STORY LEGEND", size=8.0, font="M", color=PALETTE["white"], limit=inner_w)

        ty = y + 33.5
        for row in lt_lines:
            self.label(x + 11.0, ty, row, size=11.2, font="X", color=PALETTE["violet"], limit=inner_w)
            ty += 14.0
        self._draw_rich_lines(x + 11.0, y + 26.0 + title_rows * 14.0 + 12.0, inner_w, lore_lines, size, leading, max_y=BODY_BOTTOM)

        # Right: Detective Science Card
        rx = x + cw + gap
        self.card(rx, y, cw, card_h, fill=PALETTE["emerald_tint"], stroke=PALETTE["emerald"], radius=8.0, weight=1.2)
        self.box(rx, y, cw, 20.0, PALETTE["emerald"], radius=8.0)
        self.box(rx, y + 10.0, cw, 10.0, PALETTE["emerald"])
        self.label(rx + 11.0, y + 14.0, "REAL DETECTIVE SCIENCE", size=8.0, font="M", color=PALETTE["white"], limit=inner_w)

        ty = y + 33.5
        for row in st_lines:
            self.label(rx + 11.0, ty, row, size=11.2, font="X", color=PALETTE["emerald"], limit=inner_w)
            ty += 14.0
        self._draw_rich_lines(rx + 11.0, y + 26.0 + title_rows * 14.0 + 12.0, inner_w, sci_lines, size, leading, max_y=BODY_BOTTOM)

        return y + card_h

    def callout_card(
        self,
        y: float,
        title: str,
        body: str | Sequence[str],
        kind: str = "try",
        badge: str | None = None,
        x: float = MARGIN_X,
        w: float = CONTENT_W,
        size: float = 10.8,
        leading: float = 14.8,
    ) -> float:
        """Pre-measured 'Try This!', 'Detective Tip!', or 'Safety First!' card with zero overflow."""
        styles = {
            "try": (PALETTE["emerald_tint"], PALETTE["emerald"], PALETTE["obsidian"], PALETTE["emerald_bright"], "TRY THIS!"),
            "tip": (PALETTE["amber_tint"], PALETTE["amber"], PALETTE["amber"], PALETTE["white"], "DETECTIVE TIP!"),
            "safety": (PALETTE["crimson_tint"], PALETTE["crimson"], PALETTE["crimson"], PALETTE["white"], "SAFETY & PERMISSION"),
            "info": (PALETTE["cyan_tint"], PALETTE["cyan"], PALETTE["cyan"], PALETTE["white"], "HOW GHOSTTRAP TESTS IT"),
        }
        fill, border, pill_bg, pill_fg, default_badge = styles.get(kind, styles["try"])
        badge_txt = strip_md(badge or default_badge).upper()

        inner_w = w - 26.0
        pill_w = self.str_w(badge_txt, "M", 8.0) + 14.0
        clean_title = strip_md(title)
        if badge_txt == "TRY THIS!":
            clean_title = re.sub(r"^Try This(?:\s+Right\s+Now)?!\s*", "", clean_title, flags=re.I)
        has_title = bool(clean_title.strip())
        title_avail = inner_w - pill_w - 8.0
        title_lines = self.wrap_lines(clean_title, "X", 11.4, title_avail) if has_title else []

        if isinstance(body, str):
            body_blocks = [self.layout_rich_lines(body, max_w=inner_w, size=size)]
            is_steps = False
        else:
            body_blocks = [self.layout_rich_lines(step, max_w=inner_w - 20.0, size=size) for step in body]
            is_steps = True

        header_h = max(18.0, len(title_lines) * 14.2)
        body_h = sum(len(blk) * leading + (3.0 if is_steps else 0.0) for blk in body_blocks)
        card_h = 9.0 + header_h + 5.0 + body_h + 6.0
        self.check_y(y + card_h, f"callout_card({clean_title or badge_txt})")

        self.card(x, y, w, card_h, fill=fill, stroke=border, radius=7.5, weight=1.15)
        self.box(x, y + 7.0, 4.2, card_h - 14.0, border, radius=2.0)

        self.box(x + 13.0, y + 8.5, pill_w, 16.5, pill_bg, radius=3.8)
        self.label(x + 13.0 + pill_w / 2.0, y + 19.6, badge_txt, size=8.0, font="M", color=pill_fg, align="center")

        if has_title:
            ty = y + 20.2
            for r_txt in title_lines:
                self.label(x + 13.0 + pill_w + 8.0, ty, r_txt, size=11.4, font="X", color=PALETTE["obsidian"], limit=title_avail)
                ty += 14.2

        by = y + 9.0 + header_h + 13.5
        if not is_steps:
            self._draw_rich_lines(x + 13.0, by, inner_w, body_blocks[0], size, leading, max_y=BODY_BOTTOM)
        else:
            for idx, blk in enumerate(body_blocks, 1):
                self.dot(x + 20.0, by - 3.3, 7.2, border)
                self.label(x + 20.0, by - 0.5, str(idx), size=8.1, font="X", color=PALETTE["white"], align="center")
                by = self._draw_rich_lines(x + 33.0, by, inner_w - 20.0, blk, size, leading, max_y=BODY_BOTTOM) + 3.0

        return y + card_h


# ============================================================================
# EXACT MANIFEST CALLOUT MAPS FOR ALL ON-DEVICE & COMPUTER UI SCREENS
# ============================================================================
SCREEN_REGION_MAP: dict[str, list[tuple[str, str]]] = {
    "home": [
        ("how_to_use_btn", "top"),
        ("tab_music_box", "top"),
        ("vibration_trace", "left"),
        ("options_btn", "right"),
        ("arm_all_sensors_btn", "right"),
        ("last_capture_btn", "bottom"),
    ],
    "pke": [
        ("vibration_row", "left"),
        ("pke_score_readout", "top"),
        ("kii_5led_bar", "right"),
        ("geiger_btn", "right"),
        ("port_a_btn", "bottom"),
    ],
    "evp": [
        ("waterfall_plot", "left"),
        ("lr_whisper_compass", "bottom"),
        ("saved_clip_box", "top"),
        ("next_clip_btn", "right"),
        ("play_05x_btn", "right"),
        ("headphone_boost_btn", "bottom"),
    ],
    "music": [
        ("seismograph_plot", "left"),
        ("metrics_row", "bottom"),
        ("medium_45mg_btn", "top"),
        ("arm_disarm_btn", "right"),
        ("test_chime_btn", "bottom"),
    ],
    "camera": [
        ("camera_viewport", "left"),
        ("motion_meter", "left"),
        ("filter_red_night_btn", "right"),
        ("arm_trap_btn", "right"),
        ("thumb_1", "bottom"),
    ],
    "rf": [
        ("wifi_plot", "left"),
        ("reset_baseline_btn", "bottom"),
        ("power_drain_panel", "right"),
        ("chip_temp_panel", "right"),
    ],
    "port": [
        ("status_badge", "top"),
        ("bench_sim_btn", "top"),
        ("thermal_tab", "right"),
        ("overlay_btn", "bottom"),
    ],
}


# ============================================================================
# FULL HANDBOOK DOCUMENT RENDERER (CALLED IN 2 PASSES FOR EXACT TOC & PAGES)
# ============================================================================
def render_all_pages(kit: PagePainter, toc_snapshot: list[dict[str, Any]] | None = None) -> list[dict[str, Any]]:
    meta = manual_content.MANUAL_META
    parts = manual_content.PARTS_OVERVIEW

    # ------------------------------------------------------------------------
    # PAGE 1: COVER
    # ------------------------------------------------------------------------
    kit.start_page(meta["handbook_title"], is_cover=True)
    kit.box(0, 0, PAGE_W, 298, PALETTE["obsidian"])
    kit.pulse(MARGIN_X, 48, scale=1.05)
    kit.label(96, 52, f"{meta['brand'].upper()}  /  {meta['explorer_rank'].upper()} EDITION", size=10.2, font="M", color=PALETTE["amber_bright"], limit=350)
    kit.label(PAGE_W - MARGIN_X, 52, meta["device"].upper(), size=10.5, font="M", color=PALETTE["emerald_bright"], align="right", limit=120)
    kit.rule(MARGIN_X, 68, PAGE_W - MARGIN_X, 68, "#264653", 1.0)
    kit.label(306, 166, meta["title"], size=96, font="C", color=PALETTE["white"], align="center", limit=532)
    kit.label(MARGIN_X, 222, "Field Handbook", size=34, font="X", color=PALETTE["emerald_bright"], limit=295)
    kit.para(
        MARGIN_X,
        250,
        282,
        meta["subtitle"],
        size=11.4,
        leading=15.8,
        color="#E2E8F0",
    )
    draw_cover_hero(kit, 456, 198, 212, home_screen="fw_home_landscape.png")

    kit.box(MARGIN_X, 326, 54, 5, PALETTE["amber_bright"], radius=2.5)
    q_lines = kit.wrap_lines(meta["cover_question"], "X", 23.0, 286)
    qy = 358.0
    for ql in q_lines:
        kit.label(MARGIN_X, qy, ql, size=23.0, font="X", color=PALETTE["obsidian"], limit=286)
        qy += 28.5
    kit.para(MARGIN_X, qy + 2.0, 278, meta["cover_hook"], size=11.8, leading=16.8, color=PALETTE["ink"])

    kit.callout_card(
        566,
        "A True Ghost Detective's Promise",
        meta["honest_detective_motto"],
        kind="try",
        badge=meta["explorer_rank"],
        size=10.8,
        leading=15.0,
    )
    kit.rule(MARGIN_X, 718, PAGE_W - MARGIN_X, 718, PALETTE["emerald"], 1.5)
    kit.tag(MARGIN_X, 744, "INVESTIGATOR BADGE ISSUED TO")
    kit.label(PAGE_W - MARGIN_X, 745, meta["prepared_for"], size=14.2, font="X", color=PALETTE["obsidian"], align="right", limit=345)

    # ------------------------------------------------------------------------
    # PAGE 2: CLICKABLE TABLE OF CONTENTS & ON-DEVICE HELPER PREVIEW
    # ------------------------------------------------------------------------
    y = kit.start_page("Find Your Way, Ghost Detective!", 0, "Contents", "Tap any topic below (or tap How to use right on your Tab5 screen!)", in_toc=False)
    entries = toc_snapshot or []
    toc_box_h = 414.0
    kit.card(MARGIN_X, y, CONTENT_W, toc_box_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=8)

    if entries:
        col_gap = 16.0
        col_w = (CONTENT_W - 24.0 - col_gap) / 2.0
        half = (len(entries) + 1) // 2
        row_step = min(21.5, (toc_box_h - 18.0) / float(max(1, half)))
        for idx, ent in enumerate(entries):
            c_idx = idx // half
            r_idx = idx % half
            ex = MARGIN_X + 12.0 + c_idx * (col_w + col_gap)
            ey = y + 19.0 + r_idx * row_step
            ch_num = ent["chapter_num"]
            ch_col = CHAPTER_COLORS[(ch_num - 1) % len(CHAPTER_COLORS)] if ch_num >= 1 else PALETTE["emerald"]
            p_num = ent["page"]
            kit.box(ex, ey - 10.0, 22.0, 13.5, ch_col, radius=3.0)
            kit.label(ex + 11.0, ey - 0.5, f"{p_num:02d}", size=8.4, font="M", color=PALETTE["white"], align="center")

            # Fit TOC title cleanly
            t_str = ent["title"]
            while kit.str_w(t_str, "B", 9.0) > col_w - 30.0 and len(t_str) > 12:
                t_str = t_str[:-4].rstrip() + "..."
            kit.label(ex + 28.0, ey - 0.3, t_str, size=9.0, font="B", color=PALETTE["ink"], limit=col_w - 28.0)
            kit.c.linkRect(
                "",
                f"p{p_num}",
                (ex, kit.H - (ey + 4.0), ex + col_w, kit.H - (ey - 12.0)),
                relative=0,
                thickness=0,
            )

    # Bottom row on TOC: On-Device Guide Screen (`fw_guide_lesson.png`) + Startup & Built-in Helper Card
    gy = y + toc_box_h + 10.0
    rem_h = BODY_BOTTOM - gy
    kit.card(MARGIN_X, gy, CONTENT_W, rem_h, fill=PALETTE["panel_bg"], stroke=PALETTE["emerald"], radius=8)
    scr_r, sw, sh = load_ui_screen("fw_guide_lesson.png")
    kit.box(MARGIN_X + 10, gy + 10, 224, 130, PALETTE["obsidian"], radius=5)
    draw_contained_reader(kit, scr_r, sw, sh, MARGIN_X + 13, gy + 13, 218, 124)
    kit.label(MARGIN_X + 122, gy + 153, "On-Device How to use & Ghost lore", size=8.4, font="B", color=PALETTE["emerald"], align="center", limit=220)

    tx = MARGIN_X + 246.0
    tw_right = CONTENT_W - 258.0
    kit.label(tx, gy + 22, "Power On & Built-In Tablet Helper", size=12.4, font="X", color=PALETTE["obsidian"], limit=tw_right)
    ny = kit.para(tx, gy + 39, tw_right, meta["boot_welcome"], size=9.6, leading=13.4)
    kit.para(tx, ny + 4, tw_right, meta["built_in_tablet_guide"], size=9.6, leading=13.4)

    # ------------------------------------------------------------------------
    # PART 1: WELCOME, 4 GOLDEN RULES & LORE COMPENDIUM (Pages 3-9)
    # ------------------------------------------------------------------------
    p1_name = parts[0]["tab_title"]
    y = kit.start_page(
        "Welcome, Ghost Detective! & Your 4 Golden Rules",
        1,
        p1_name,
        parts[0]["summary"],
        toc_title="Welcome & The 4 Golden Rules",
    )
    y = kit.section_heading(y, "How a Ghost Detective Solves a Mystery in 3 Steps", PALETTE["emerald"])
    m_gap = 10.0
    mw = (CONTENT_W - 2 * m_gap) / 3.0
    mh = 114.0
    for idx, m_step in enumerate(manual_content.DETECTIVE_METHOD_STEPS):
        mx = MARGIN_X + idx * (mw + m_gap)
        kit.card(mx, y, mw, mh, fill=PALETTE["card_bg"], stroke=PALETTE["emerald"], radius=8)
        kit.dot(mx + 16, y + 18, 9.5, PALETTE["emerald"] if idx != 1 else PALETTE["amber"])
        kit.label(mx + 16, y + 21.4, m_step["step"], size=9.6, font="X", color=PALETTE["white"], align="center")
        kit.fit_label(mx + 30, y + 21.5, m_step["title"], size=10.0, limit=mw - 36, min_size=8.4, font="X", color=PALETTE["obsidian"])
        kit.para(mx + 10, y + 40, mw - 20, m_step["body"], size=9.7, leading=13.6)
    y += mh + 12.0

    y = kit.section_heading(y, "The Ghost Detective's 4 Golden Rules", PALETTE["amber"])
    rgap = 10.0
    rw = (CONTENT_W - rgap) / 2.0
    rh = 140.0
    rule_accents = [PALETTE["crimson"], PALETTE["amber"], PALETTE["cyan"], PALETTE["emerald"]]
    for idx, rule in enumerate(manual_content.GOLDEN_RULES):
        col = idx % 2
        row = idx // 2
        rx = MARGIN_X + col * (rw + rgap)
        ry = y + row * (rh + rgap)
        acc = rule_accents[idx]
        kit.card(rx, ry, rw, rh, fill=PALETTE["card_bg"], stroke=acc, radius=8, weight=1.2)
        kit.box(rx, ry, rw, 24, acc, radius=8)
        kit.box(rx, ry + 12, rw, 12, acc)
        kit.label(rx + 10, ry + 16, f"RULE {rule['number']}  •  {rule['badge']}", size=8.4, font="M", color=PALETTE["white"], limit=rw - 20)
        kit.label(rx + 10, ry + 40, rule["title"], size=11.0, font="X", color=PALETTE["obsidian"], limit=rw - 20)
        ny = kit.para(rx + 10, ry + 57, rw - 20, rule["summary"], size=9.7, leading=13.4)
        kit.para(rx + 10, ny + 3, rw - 20, rule["why_it_matters"], size=9.3, leading=12.8, color=PALETTE["muted"])
    y += 2 * rh + rgap + 10.0

    kit.callout_card(y, "Ready for Spooky Stories & Real Science?", "Turn the page to explore **6 classic ghost-hunting legends** — and test every single one with your Tab5 sensors!", kind="tip", badge="NEXT UP", size=10.2, leading=14.2)

    # Pages 4-9: 6 Illustrated Ghost-Hunting Lore & Science Pages
    lore_toc_titles = [
        "Lore #1: Apparitions & Hallway Shadows",
        "Lore #2: Cold Spots & Missing Energy",
        "Lore #3: Knocks & Haunted Music Box",
        "Lore #4: EVP Whispers & Pareidolia",
        "Lore #5: K-II, Radio & Battery Legends",
        "Lore #6: Orbs & 2+ Sensors Proof",
    ]
    for lore, l_toc in zip(manual_content.LORE_COMPENDIUM, lore_toc_titles):
        y = kit.start_page(
            f"Lore #{lore['number']}: {lore['title']}",
            1,
            p1_name,
            lore["subtitle"],
            toc_title=l_toc,
        )
        # Top row: Storybook watercolor art on left + "How GhostTrap Tests It" card on right
        art_w, art_h = 166.0, 166.0
        draw_lore_art(
            kit,
            MARGIN_X,
            y,
            art_w,
            art_h,
            lore["art"]["sheet"],
            lore["art"]["quadrant"],
            caption=None,
            accent=PALETTE["emerald"],
        )
        hx = MARGIN_X + art_w + 12.0
        hw = CONTENT_W - art_w - 12.0
        kit.card(hx, y, hw, art_h, fill=PALETTE["cyan_tint"], stroke=PALETTE["cyan"], radius=8, weight=1.15)
        kit.box(hx, y, hw, 22, PALETTE["obsidian"], radius=8)
        kit.box(hx, y + 12, hw, 10, PALETTE["obsidian"])
        kit.label(hx + 12, y + 15, "HOW YOUR GHOSTTRAP TESTS THIS STORY", size=8.4, font="M", color=PALETTE["emerald_bright"], limit=hw - 24)
        ny = kit.para(hx + 12, y + 38, hw - 24, lore["how_ghosttrap_tests_it"], size=10.6, leading=14.8)
        kit.rule(hx + 12, art_h + y - 28, hx + hw - 12, art_h + y - 28, PALETTE["line"], 0.8)
        kit.para(hx + 12, art_h + y - 15, hw - 24, f"Scene: {lore['art']['caption']}", size=8.6, leading=11.6, font="I", color=PALETTE["muted"], max_lines=2)
        y += art_h + 10.0

        # Middle row: "Lore vs. Science" Twin Comparison Cards
        y = kit.twin_lore_science_card(
            y,
            "The Classic Ghost Story",
            lore["the_legend"],
            "What Science Notices",
            lore["real_science"],
            size=10.4,
            leading=14.4,
        )
        y += 9.0

        # Hands-on "Try This!" Experiment Card
        y = kit.callout_card(
            y,
            lore["try_this_title"],
            lore["try_this_steps"],
            kind="try",
            badge="TRY THIS!",
            size=10.1,
            leading=13.9,
        )
        y += 8.0

        # Bottom Detective Tip
        kit.callout_card(
            y,
            "Ghost Detective Field Clue",
            lore["detective_tip"],
            kind="tip",
            badge="DETECTIVE TIP!",
            size=10.1,
            leading=13.8,
        )

    # ------------------------------------------------------------------------
    # PART 2: MEET YOUR GHOSTTRAP GEAR & TRIPOD SETUP (Pages 10-12)
    # ------------------------------------------------------------------------
    p2_name = parts[1]["tab_title"]

    # Page 10: Full-Spread Annotated Hardware Blueprint
    y = kit.start_page(
        "Meet Your GhostTrap Hardware & Tripod Map",
        2,
        p2_name,
        "Match every numbered pin [1]–[10] to your M5Stack Tab5 and blue-footed JOBY GorillaPod!",
        toc_title="Annotated Tab5 & Tripod Diagram",
    )
    draw_hardware_diagram(kit, MARGIN_X, y + 4, CONTENT_W, 582, home_screen="fw_home_landscape.png")

    # Page 11: Detailed Hardware Pin Tour & JOBY Tripod Mounting Steps
    y = kit.start_page(
        "Every Port, Silent Jack & JOBY Tripod Setup",
        2,
        p2_name,
        "Learn what every port does and mount your JOBY GorillaPod Custom 1K safely!",
        toc_title="Ports, Silent Headphones & Tripod Setup",
    )
    y = kit.section_heading(y, "Detective Guide to Your 9 Tab5 Hardware Parts", PALETTE["cyan"], size=12.6)
    # Compact 3x3 card grid for all 9 HARDWARE_TOUR pins so every single pin & tip is crystal clear
    h_gap_x, h_gap_y = 8.0, 7.0
    hw_w = (CONTENT_W - 2 * h_gap_x) / 3.0
    hw_h = 112.0
    for idx, item in enumerate(manual_content.HARDWARE_TOUR):
        col = idx % 3
        row = idx // 3
        cx = MARGIN_X + col * (hw_w + h_gap_x)
        cy = y + row * (hw_h + h_gap_y)
        p_col = PALETTE["crimson"] if item["pin"] == 6 else (PALETTE["amber"] if item["pin"] in (3, 4, 8) else PALETTE["emerald"])
        kit.card(cx, cy, hw_w, hw_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=6.5)
        kit.dot(cx + 12, cy + 13, 8.0, p_col)
        kit.label(cx + 12, cy + 16.0, str(item["pin"]), size=8.4, font="X", color=PALETTE["white"], align="center")
        t_lines = kit.wrap_lines(item["name"], "B", 8.8, hw_w - 30)
        for t_i, tl in enumerate(t_lines[:2]):
            kit.label(cx + 24, cy + 13 + t_i * 10.5, tl, size=8.8, font="B", color=PALETTE["obsidian"], limit=hw_w - 28)
        body_y = cy + 16 + len(t_lines[:2]) * 10.5 + 6.0
        ny = kit.para(cx + 8, body_y, hw_w - 16, item["what_it_does"], size=8.1, leading=10.8, max_y=cy + hw_h - 4)
        if ny + 10 <= cy + hw_h - 3:
            kit.para(cx + 8, ny + 1, hw_w - 16, f"**Tip:** {item['kid_tip']}", size=7.7, leading=10.2, color=PALETTE["muted"], max_y=cy + hw_h - 2)
    y += 3 * hw_h + 2 * h_gap_y + 10.0

    ts = manual_content.TRIPOD_SETUP
    y = kit.section_heading(y, ts["title"], PALETTE["amber"], size=12.6)
    y = kit.steps_list(y, ts["steps"], size=10.2, leading=14.0, gap=4.0, accent=PALETTE["amber"])
    kit.callout_card(y + 4, "Hold Underneath Until Steady!", ts["safety_caution"], kind="safety", badge="TRIPOD CAUTION", size=9.8, leading=13.4)

    # Page 12: Two Ways to Hold & Top-Bar Quick Controls
    y = kit.start_page(
        "Two Ways to Hunt & Top-Bar Quick Controls",
        2,
        p2_name,
        "Walk tall in Portrait Tricorder mode, mount wide in Landscape, or Lock flat on the floor!",
        toc_title="Two Ways to Hold & Top-Bar Icons",
    )
    y = draw_two_ways_to_hold(
        kit,
        MARGIN_X,
        y + 2,
        CONTENT_W,
        246,
        portrait_screen="fw_pke_portrait.png",
        landscape_screen="fw_home_landscape.png",
    )
    y += 10.0

    # Showcase Portrait Home (`fw_home_portrait.png`) alongside the 5 Top-Bar Quick Controls
    pw_box = 132.0
    ph_box = 236.0
    kit.card(MARGIN_X, y, pw_box, ph_box + 26, fill=PALETTE["card_bg"], stroke=PALETTE["emerald"], radius=7)
    hp_r, hpw, hph = load_ui_screen("fw_home_portrait.png")
    kit.box(MARGIN_X + 8, y + 8, pw_box - 16, ph_box - 12, PALETTE["obsidian"], radius=5)
    draw_contained_reader(kit, hp_r, hpw, hph, MARGIN_X + 11, y + 11, pw_box - 22, ph_box - 18)
    kit.label(MARGIN_X + pw_box / 2, y + ph_box + 10, "Portrait Home", size=8.6, font="B", color=PALETTE["emerald"], align="center", limit=pw_box - 10)
    kit.label(MARGIN_X + pw_box / 2, y + ph_box + 21, "(720 x 1280)", size=7.8, font="M", color=PALETTE["muted"], align="center", limit=pw_box - 10)

    tx = MARGIN_X + pw_box + 12.0
    tw_ctrl = CONTENT_W - pw_box - 12.0
    cy = kit.section_heading(y, "Your 5 Top-Bar Detective Buttons", PALETTE["obsidian"], size=12.4, x=tx, w=tw_ctrl)
    for ctrl in manual_content.TOP_BAR_CONTROLS:
        lines = kit.layout_rich_lines(ctrl["what_it_does"], max_w=tw_ctrl - 20, size=9.3)
        ch = 21.0 + len(lines) * 12.6 + 5.0
        is_lock = "Locked" in ctrl["control"]
        kit.card(tx, cy, tw_ctrl, ch, fill=PALETTE["amber_tint"] if is_lock else PALETTE["card_bg"], stroke=PALETTE["amber"] if is_lock else PALETTE["line"], radius=6)
        kit.fit_label(tx + 10, cy + 13.5, ctrl["control"], size=9.5, limit=tw_ctrl * 0.46, min_size=7.8, font="X", color=PALETTE["amber"] if is_lock else PALETTE["obsidian"])
        kit.fit_label(tx + tw_ctrl - 10, cy + 13.5, ctrl["icon_look"], size=7.6, limit=tw_ctrl * 0.44, min_size=6.6, font="S", color=PALETTE["muted"], align="right")
        kit._draw_rich_lines(tx + 10, cy + 26.5, tw_ctrl - 20, lines, 9.3, 12.6, max_y=BODY_BOTTOM)
        cy += ch + 5.0

    # ------------------------------------------------------------------------
    # PART 3: FIRST 1-MIN PRACTICE HUNT & REAL ROOM STAKEOUTS (Pages 13-15)
    # ------------------------------------------------------------------------
    p3_name = parts[2]["tab_title"]

    # Page 13: First 1-Minute Practice Hunt (No Card Needed!)
    fp = manual_content.FIRST_PRACTICE_HUNT
    y = kit.start_page(fp["title"], 3, p3_name, fp["subtitle"], toc_title="1-Minute Practice Hunt (No Card)")
    y = kit.para(MARGIN_X, y + 12, CONTENT_W, fp["intro"], size=11.4, leading=16.0) + 4.0

    # Twin watercolor illustrations: Wave at 00:00:50 & Table Tap at 00:00:30
    aw = (CONTENT_W - 12.0) / 2.0
    draw_lore_art(kit, MARGIN_X, y, aw, 156, "activities", 0, caption="00:00:50 Left — Wave Once Across Camera View!", accent=PALETTE["emerald"])
    draw_lore_art(kit, MARGIN_X + aw + 12.0, y, aw, 156, "activities", 1, caption="00:00:30 Left — Tap Table Out of Camera View!", accent=PALETTE["amber"])
    y += 166.0

    y = kit.steps_list(y, fp["steps"], size=10.6, leading=14.6, gap=4.5, accent=PALETTE["emerald"], alternate_amber=True)
    kit.callout_card(y + 6, "Temporary Memory Practice vs. Saved MicroSD Hunts", fp["detective_tip"], kind="tip", badge="DETECTIVE TIP!", size=10.2, leading=14.0)

    # Page 14: Running a Real MicroSD Room Stakeout + MicroSD Space Rules
    rs = manual_content.REAL_STAKEOUT_GUIDE
    sd = manual_content.SD_SPACE_GUIDE
    y = kit.start_page(rs["title"], 3, p3_name, rs["subtitle"], toc_title="Real MicroSD Room Stakeouts")
    y = kit.steps_list(y + 2, rs["steps"], size=10.6, leading=14.8, gap=5.0, accent=PALETTE["emerald"])
    y = kit.callout_card(y + 6, "Why GhostTrap Waits 8 Seconds Between Findings", rs["wait_time_note"], kind="info", badge="8-SECOND RULE", size=10.2, leading=14.0)
    y += 10.0

    y = kit.section_heading(y, sd["title"], PALETTE["amber"], size=12.8)
    y = kit.para(MARGIN_X, y + 10, CONTENT_W, sd["summary"], size=10.5, leading=14.6) + 2.0
    kit.bullet_list(y, sd["smart_space_rules"], size=10.2, leading=14.2, gap=4.0, accent=PALETTE["amber"])

    # Page 15: Capture Options & Tuning Alert Limits
    ol = manual_content.OPTIONS_AND_LIMITS
    opt_m = ol["options_modal"]
    lim_m = ol["alert_limits_modal"]
    y = kit.start_page(
        "Capture Options & Tuning Alert Limits",
        3,
        p3_name,
        "Pick which files to save (remembered after restarts!) and tune how sensitive each line is.",
        toc_title="Capture Options & Alert Limits",
    )
    half_w = (CONTENT_W - 14.0) / 2.0

    # Top side-by-side annotated modal screenshots
    y_left = draw_annotated_screen(
        kit,
        MARGIN_X,
        y,
        half_w,
        opt_m["screen_image"],
        [
            {"num": 1, "region": "save_motion_frames_toggle", "side": "right", "title": "3 Media Switches", "desc": "All start ON."},
            {"num": 2, "region": "apply_btn", "side": "bottom", "title": "Apply", "desc": "Saves across restarts!"},
        ],
        crop=(290, 110, 990, 685),
        max_screen_h=156.0,
        legend_cols=1,
        accent=PALETTE["emerald"],
    )
    y_right = draw_annotated_screen(
        kit,
        MARGIN_X + half_w + 14.0,
        y,
        half_w,
        lim_m["screen_image"],
        [
            {"num": 1, "region": "sound_plus_btn", "side": "right", "title": "- / + Buttons", "desc": "Smaller or bigger jump."},
            {"num": 2, "region": "defaults_btn", "side": "bottom", "title": "Defaults & Apply", "desc": "Reset or save limits."},
        ],
        crop=(285, 85, 995, 708),
        max_screen_h=156.0,
        legend_cols=1,
        accent=PALETTE["amber"],
    )
    y = max(y_left, y_right) + 8.0

    # Left column: Options details; Right column: Alert limits table
    ly = kit.section_heading(y, "1. Capture Options", PALETTE["emerald"], size=11.8, x=MARGIN_X, w=half_w)
    ly = kit.para(MARGIN_X, ly + 9, half_w, opt_m["intro"], size=9.4, leading=13.0) + 3.0
    for sw_item in opt_m["switches"]:
        lines = kit.layout_rich_lines(sw_item["what_it_saves"], max_w=half_w - 18, size=8.9)
        sh_box = 18.0 + len(lines) * 12.2 + 5.0
        kit.card(MARGIN_X, ly, half_w, sh_box, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=5.5)
        kit.label(MARGIN_X + 9, ly + 12.5, sw_item["name"], size=9.4, font="X", color=PALETTE["emerald"], limit=half_w - 64)
        kit.label(MARGIN_X + half_w - 9, ly + 12.5, f"Default: {sw_item['default']}", size=8.0, font="M", color=PALETTE["obsidian"], align="right", limit=58)
        kit._draw_rich_lines(MARGIN_X + 9, ly + 24.5, half_w - 18, lines, 8.9, 12.2, max_y=BODY_BOTTOM)
        ly += sh_box + 4.5

    rx = MARGIN_X + half_w + 14.0
    ry = kit.section_heading(y, "2. Alert Limits", PALETTE["amber"], size=11.8, x=rx, w=half_w)
    ry = kit.para(rx, ry + 9, half_w, lim_m["intro"], size=9.4, leading=13.0) + 3.0
    for row_item in lim_m["rows"]:
        lines = kit.layout_rich_lines(row_item["meaning"], max_w=half_w - 18, size=8.7)
        rh_box = 17.0 + len(lines) * 11.8 + 4.0
        kit.card(rx, ry, half_w, rh_box, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=5.5)
        kit.label(rx + 9, ry + 12.0, f"{row_item['name']}  ({row_item['default']})", size=9.2, font="X", color=PALETTE["amber"], limit=half_w - 92)
        kit.label(rx + half_w - 9, ry + 12.0, row_item["range"], size=7.8, font="M", color=PALETTE["muted"], align="right", limit=84)
        kit._draw_rich_lines(rx + 9, ry + 23.5, half_w - 18, lines, 8.7, 11.8, max_y=BODY_BOTTOM)
        ry += rh_box + 3.5

    y_bot = max(ly, ry) + 4.0
    kit.callout_card(y_bot, "Numbers-Only Privacy Mode", opt_m["privacy_mode_tip"], kind="tip", badge="PRIVACY SWITCH", size=9.4, leading=12.8)

    # ------------------------------------------------------------------------
    # PART 4: ALL 7 ON-DEVICE SCREENS & OPTIONAL PORT A ADD-ONS (Pages 16-25)
    # ------------------------------------------------------------------------
    p4_name = parts[3]["tab_title"]
    if "optional" not in p4_name.lower():
        p4_name = "All 7 Tools & Optional Port A"
    screen_accents = [
        PALETTE["emerald"], PALETTE["amber"], PALETTE["cyan"], PALETTE["amber"],
        PALETTE["emerald"], PALETTE["cyan"], PALETTE["violet"],
    ]
    screen_toc_titles = [
        "Screen 1: Home (Trace View Control)",
        "Screen 2: PKE Meter & 5-Bar K-II",
        "Screen 3: EVP Lab & Reverse Voice",
        "Screen 4: Music Box Seismograph",
        "Screen 5: Trap Cam (5 Vision Modes)",
        "Screen 6: RF & Drain (Radio & Power)",
        "Screen 7: Optional Port A & Bench Sim",
    ]

    for s_idx, (sg, s_toc) in enumerate(zip(manual_content.SCREEN_GUIDES, screen_toc_titles)):
        acc = screen_accents[s_idx % len(screen_accents)]
        y = kit.start_page(
            sg["title"],
            4,
            p4_name,
            sg["tagline"],
            toc_title=s_toc,
        )
        y = kit.para(MARGIN_X, y + 9, CONTENT_W, sg["intro"], size=9.8, leading=13.5) + 1.0

        # Map exact manifest regions to numbered callouts
        reg_pairs = SCREEN_REGION_MAP[sg["id"]]
        callouts = []
        for c_item, (reg_key, side) in zip(sg["callouts"], reg_pairs):
            callouts.append(
                {
                    "num": c_item["pin"],
                    "region": reg_key,
                    "side": side,
                    "title": c_item["label"],
                    "desc": c_item["explanation"],
                    "color": acc,
                }
            )

        # If screen has an important extra view (Trap Cam 640x360 preview modal or Port A 3-panel portrait), show inset!
        if sg["id"] == "camera":
            main_w = 362.0
            inset_x = MARGIN_X + main_w + 10.0
            inset_w = CONTENT_W - main_w - 10.0
            kit.card(inset_x, y + 3, inset_w, 152, fill=PALETTE["card_bg"], stroke=acc, radius=7)
            pr_r, pr_w, pr_h = load_ui_screen("fw_trap_cam_preview.png", crop=(270, 118, 1010, 682))
            kit.box(inset_x + 7, y + 9, inset_w - 14, 96, PALETTE["obsidian"], radius=4)
            draw_contained_reader(kit, pr_r, pr_w, pr_h, inset_x + 9, y + 11, inset_w - 18, 92)
            kit.label(inset_x + inset_w / 2, y + 118, "Tap Photo 1..4!", size=8.8, font="X", color=acc, align="center", limit=inset_w - 12)
            kit.para(inset_x + 8, y + 130, inset_w - 16, "Opens full 640x360 view with `< Prev`, `Next >`, and `Close`.", size=7.9, leading=10.4, max_lines=3)
            y_scr = draw_annotated_screen(kit, MARGIN_X, y, main_w, sg["primary_screen"], callouts, max_screen_h=156.0, legend_cols=1, show_legend=False, accent=acc)
            y = max(y_scr, y + 157.0) + 3.0
            y = _draw_standalone_legend(kit, MARGIN_X, y, CONTENT_W, callouts, cols=2, accent=acc) + 4.0
        elif sg["id"] == "port":
            main_w = 386.0
            inset_x = MARGIN_X + main_w + 10.0
            inset_w = CONTENT_W - main_w - 10.0
            kit.card(inset_x, y + 4, inset_w, 174, fill=PALETTE["card_bg"], stroke=acc, radius=7)
            pr_r, pr_w, pr_h = load_ui_screen("fw_port_a_portrait.png")
            kit.box(inset_x + 26, y + 10, inset_w - 52, 132, PALETTE["obsidian"], radius=4)
            draw_contained_reader(kit, pr_r, pr_w, pr_h, inset_x + 28, y + 12, inset_w - 56, 128)
            kit.label(inset_x + inset_w / 2, y + 154, "Bench Sim 3-Panel", size=8.6, font="X", color=acc, align="center", limit=inset_w - 10)
            kit.label(inset_x + inset_w / 2, y + 166, "Optional Tools Preview!", size=7.8, font="R", color=PALETTE["muted"], align="center", limit=inset_w - 10)
            y_scr = draw_annotated_screen(kit, MARGIN_X, y, main_w, sg["primary_screen"], callouts, max_screen_h=178.0, legend_cols=1, show_legend=False, accent=acc)
            y = max(y_scr, y + 180.0) + 3.0
            y = _draw_standalone_legend(kit, MARGIN_X, y, CONTENT_W, callouts, cols=2, accent=acc) + 4.0
        else:
            scr_h = 166.0 if len(sg["buttons"]) >= 5 else 180.0
            y = draw_annotated_screen(
                kit,
                MARGIN_X,
                y,
                CONTENT_W,
                sg["primary_screen"],
                callouts,
                max_screen_h=scr_h,
                legend_cols=2,
                accent=acc,
            ) + 4.0

        # Compact 2-column Button Quick-Guide + "Try This Right Now!" card + Detective Tip
        y = _draw_buttons_grid(kit, MARGIN_X, y, CONTENT_W, sg["buttons"], accent=acc) + 4.0
        y = kit.callout_card(
            y,
            sg["try_this_title"],
            sg["try_this_steps"],
            kind="try",
            badge="TRY THIS!",
            size=9.1,
            leading=12.3,
        )
        kit.callout_card(y + 3.5, "", sg["detective_tip"], kind="tip", badge="TIP", size=8.8, leading=11.8)

    # Page 23: Optional Port A Add-Ons & Field Geometry + 5-LED K-II & Sound Wave Compass
    y = kit.start_page(
        "Optional Port A Add-Ons (Not Needed to Start!)",
        4,
        p4_name,
        "Bench sim Built-In Practice Mode, Optional Add-On Beams, 5-LED K-II Bar & Sound Compass!",
        toc_title="Optional Port A Add-Ons & K-II Bar",
    )
    y = draw_port_a_lineup(kit, MARGIN_X, y + 2, CONTENT_W, 380)
    draw_kii_and_compass(kit, MARGIN_X, y + 8, CONTENT_W, 204)

    # Pages 24-25: Detailed Optional Port A Add-On Guides (3 on p.24, 2 + Bench sim callout on p.25)
    pw_warn = manual_content.PORT_A_WARNING
    p24_sub = pw_warn["badge"] if "optional" in pw_warn["badge"].lower() else f"OPTIONAL ADD-ONS: {pw_warn['badge']}"
    for pg_i, chunk in enumerate((manual_content.PORT_A_UPGRADES[:3], manual_content.PORT_A_UPGRADES[3:]), start=1):
        y = kit.start_page(
            f"Optional Port A Add-Ons ({pg_i} of 2) — Not Needed to Start!",
            4,
            p4_name,
            p24_sub if pg_i == 1 else "Bench sim (Built-In Practice Mode — Try Optional Tools Without Extra Hardware!)",
            toc_title=f"Optional Port A Add-Ons ({pg_i} of 2)",
        )
        if pg_i == 1:
            y = kit.callout_card(
                y,
                pw_warn["title"],
                f"{pw_warn['rule_one_at_a_time']} {pw_warn['rule_incompatible_models']}",
                kind="safety",
                badge=pw_warn["badge"],
                size=9.1,
                leading=12.4,
            ) + 6.0

        for upg in chunk:
            y = _draw_port_a_upgrade_card(kit, MARGIN_X, y, CONTENT_W, upg, compact=(pg_i == 1)) + 6.0

        if pg_i == 2 and BODY_BOTTOM - y >= 76.0:
            kit.callout_card(
                y + 2.0,
                "Bench sim — Built-In Practice Mode (No Extra Hardware Needed!)",
                "**Try Optional Tools Without Extra Hardware!** Your Tab5 already has every core ghost-hunting sensor built inside. Leave red `Port A` empty and tap `Bench sim` on `Port A` anytime to test-drive optional EMF, thermal heat-map, and doorway laser tripwire screens!",
                kind="try",
                badge="DAY-1 PRACTICE MODE",
                size=9.1,
                leading=12.4,
            )

    # ------------------------------------------------------------------------
    # PART 5: REVIEWING CLUES, MOTION REPLAY & CLEANUP (Pages 26-28)
    # ------------------------------------------------------------------------
    p5_name = parts[4]["tab_title"]

    # Page 26: Review Findings, 2+ Sensors & Star Bookmarks
    rv = manual_content.REVIEW_GUIDE
    y = kit.start_page(rv["title"], 5, p5_name, "Filter by 2+ sensors, star your best clues to STARS.TXT, and play clips!", toc_title=rv["title"])
    y = kit.para(MARGIN_X, y + 11, CONTENT_W, rv["intro"], size=10.8, leading=15.0) + 4.0
    y = draw_annotated_screen(
        kit,
        MARGIN_X,
        y,
        CONTENT_W,
        rv["primary_screen"],
        [
            {"num": 1, "region": "filter_2plus_btn", "side": "top", "title": "2+ sensors Filter", "desc": "Shows seconds where 2 or more sensors jumped together!"},
            {"num": 2, "region": "star_bookmark_btn", "side": "right", "title": "Star / Starred", "desc": "Saves your favorite stars on the microSD card (STARS.TXT)."},
            {"num": 3, "region": "selected_finding_row", "side": "left", "title": "Findings List", "desc": "Tap any timestamped clue row to inspect it."},
            {"num": 4, "region": "play_sound_btn", "side": "right", "title": "Play sound", "desc": "Plays the saved 5-second WAV clip for that clue."},
            {"num": 5, "region": "motion_replay_btn", "side": "bottom", "title": "Photo & Motion replay", "desc": "View 640x360 photo or open the 2-second pre-roll video!"},
            {"num": 6, "region": "all_readings_btn", "side": "bottom", "title": "All readings & Timeline", "desc": "Step second-by-second or tap diamond pins on Timeline."},
        ],
        max_screen_h=228.0,
        legend_cols=2,
        accent=PALETTE["violet"],
    ) + 8.0
    kit.bullet_list(y, rv["detective_workflow"], size=9.8, leading=13.6, gap=4.0, accent=PALETTE["violet"])

    # Page 27: Motion Trap Time-Machine & Motion Replay Screen
    mr = manual_content.MOTION_REPLAY_GUIDE
    y = kit.start_page(mr["title"], 5, p5_name, "Starts 2 seconds BEFORE the trigger and keeps rolling until 2 quiet seconds!", toc_title="Motion Replay Time-Machine")
    y = draw_motion_time_machine(kit, MARGIN_X, y + 2, CONTENT_W, 250) + 8.0
    y = draw_annotated_screen(
        kit,
        MARGIN_X,
        y,
        CONTENT_W,
        mr["primary_screen"],
        [
            {"num": 1, "region": "video_frame_box", "side": "left", "title": "Color Trail View", "desc": "Orange = new movement; Blue = earlier trail path."},
            {"num": 2, "region": "trails_mode_btn", "side": "top", "title": "Trails / Camera / Grid", "desc": "Peel back trails or inspect the 24x14 grid."},
            {"num": 3, "region": "at_trigger_btn", "side": "bottom", "title": "Before / At trigger / After", "desc": "Jump straight around the 0.00 s trigger peak."},
            {"num": 4, "region": "pause_resume_btn", "side": "bottom", "title": "Pause / Resume & Bar", "desc": "Freeze and drag the scrub bar frame by frame!"},
        ],
        max_screen_h=176.0,
        legend_cols=2,
        accent=PALETTE["amber"],
    ) + 5.0
    kit.bullet_list(y, mr["controls_and_gaps"], size=9.4, leading=12.8, gap=3.0, accent=PALETTE["amber"])

    # Page 28: Cleaning Up Practice Bumps Safely (Delete Finding vs Delete Hunt)
    dc = manual_content.DELETE_CLEANUP_GUIDE
    y = kit.start_page(dc["title"], 5, p5_name, "Remove one accidental bump or clear an entire practice session safely!", toc_title="Delete Finding vs. Delete Hunt")
    y = kit.callout_card(y + 2, "Permanent Deletion Rule", dc["caution"], kind="safety", badge="BACK UP FIRST!", size=10.4, leading=14.4) + 10.0
    y = draw_annotated_screen(
        kit,
        MARGIN_X,
        y,
        CONTENT_W,
        dc["primary_screen"],
        [
            {"num": 1, "region": "session_header", "side": "top", "title": "Session & Date Check", "desc": "Confirm session number and start time before deleting."},
            {"num": 2, "region": "delete_finding_btn", "side": "right", "title": "Delete finding", "desc": "Deletes JUST one clue's files; keeps readings & other clues!"},
            {"num": 3, "region": "delete_hunt_btn", "side": "right", "title": "Delete hunt", "desc": "Removes the whole session folder (even interrupted hunts)."},
            {"num": 4, "region": "cancel_btn", "side": "bottom", "title": "Cancel", "desc": "Keeps every single file untouched."},
        ],
        max_screen_h=242.0,
        legend_cols=2,
        accent=PALETTE["crimson"],
    ) + 10.0
    kit.steps_list(y, dc["steps"], size=10.4, leading=14.4, gap=4.5, accent=PALETTE["crimson"])

    # ------------------------------------------------------------------------
    # PART 6: BIG-SCREEN COMPUTER REVIEW (WINDOWS 11 & LINUX) (Pages 29-31)
    # ------------------------------------------------------------------------
    p6_name = parts[5]["tab_title"]
    cr = manual_content.COMPUTER_REVIEW_GUIDE

    # Page 29: MicroSD Card Map, Safe Copy Steps & Troubleshooting
    y = kit.start_page(
        "Copy Your MicroSD Card Safely (Windows 11 & Linux)",
        6,
        p6_name,
        cr["subtitle"],
        toc_title="MicroSD Card Map & Safe Copy",
    )
    y = kit.section_heading(y, "What Lives Where on Your MicroSD Card", PALETTE["emerald"], size=12.4)
    for cm in cr["card_map"]:
        lines = kit.layout_rich_lines(cm["what_lives_inside"], max_w=CONTENT_W - 22, size=9.6)
        ch = 19.0 + len(lines) * 13.0 + 5.0
        kit.card(MARGIN_X, y, CONTENT_W, ch, fill=PALETTE["panel_bg"], stroke=PALETTE["emerald"], radius=6)
        kit.label(MARGIN_X + 11, y + 13.5, cm["location"], size=9.6, font="M", color=PALETTE["obsidian"], limit=CONTENT_W - 22)
        kit._draw_rich_lines(MARGIN_X + 11, y + 26.0, CONTENT_W - 22, lines, 9.6, 13.0, max_y=BODY_BOTTOM)
        y += ch + 4.5

    y = kit.section_heading(y + 4, "5 Safe Steps to Copy Your Card (Never Cut or Format!)", PALETTE["cyan"], size=12.4)
    y = kit.steps_list(y, cr["safe_copy_steps"], size=9.9, leading=13.6, gap=3.5, accent=PALETTE["cyan"]) + 6.0

    y = kit.section_heading(y, "Quick Detective Troubleshooting", PALETTE["amber"], size=12.2)
    for tr in manual_content.COMPUTER_TROUBLESHOOTING:
        lines = kit.layout_rich_lines(f"**{tr['what_you_see']}:** {tr['quick_fix']}", max_w=CONTENT_W - 20, size=9.0)
        th = len(lines) * 12.2 + 7.0
        kit.card(MARGIN_X, y, CONTENT_W, th, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=5)
        kit._draw_rich_lines(MARGIN_X + 10, y + 12.5, CONTENT_W - 20, lines, 9.0, 12.2, max_y=BODY_BOTTOM)
        y += th + 3.0

    # Page 30: Option A — 1-Click Full Hunt Review in GhostTrap.html
    oa = cr["option_a_ghosttrap_html"]
    y = kit.start_page(
        oa["name"],
        6,
        p6_name,
        "Click Open Tab5 SD folder in GhostTrap.html — 100% offline with zero math!",
        toc_title="1-Click Review in GhostTrap.html",
    )
    y = draw_annotated_screen(
        kit,
        MARGIN_X,
        y + 2,
        CONTENT_W,
        oa["screen_image"],
        [
            {"num": 1, "region": "open_tab5_sd_folder_btn", "side": "top", "title": "Open Tab5 SD folder", "desc": "Pick your copied hunt folder, GT folder, or whole card backup!"},
            {"num": 2, "region": "open_log_btn", "side": "top", "title": "Open log", "desc": "Or open a single LOG.CSV summary file directly."},
            {"num": 3, "region": "filter_bar", "side": "left", "title": "Sensor & 2+ Filters", "desc": "Filter by Sound, Motion, 2+ sensors, Starred, or optional Port A."},
            {"num": 4, "region": "findings_list", "side": "left", "title": "Multi-Sensor Findings", "desc": "Click any clue row (Sound + Motion, Sound + Vibration, WAV & BMP)."},
            {"num": 5, "region": "play_sound_btn", "side": "right", "title": "PLAY SOUND", "desc": "See the decoded 16 kHz WAV waveform and listen."},
            {"num": 6, "region": "motion_replay_btn", "side": "bottom", "title": "VIEW PHOTO & MOTION REPLAY", "desc": "Zoom 24-bit BMP photos or watch color GTC2 trails!"},
        ],
        max_screen_h=254.0,
        legend_cols=2,
        accent=PALETTE["emerald"],
    ) + 8.0
    y = kit.steps_list(y, oa["steps"], size=10.3, leading=14.4, gap=4.5, accent=PALETTE["emerald"])
    kit.callout_card(
        y + 6,
        "100% Private & Offline in Your Browser",
        "`GhostTrap.html` runs right off your computer in Chrome, Edge, or Firefox without uploading a single photo or voice clip to the internet!",
        kind="tip",
        badge="OFFLINE PRIVACY",
        size=10.0,
        leading=13.8,
    )

    # Page 31: Option B — Standalone Motion Viewer (tools/motion-viewer.html)
    ob = cr["option_b_motion_viewer"]
    y = kit.start_page(
        ob["name"],
        6,
        p6_name,
        "Click Open hunt folder or Open clip or GRD to play color trails or standalone .GRD grids!",
        toc_title="Motion Viewer (tools/motion-viewer.html)",
    )
    y = draw_annotated_screen(
        kit,
        MARGIN_X,
        y + 2,
        CONTENT_W,
        ob["screen_image"],
        [
            {"num": 1, "region": "open_hunt_folder_btn", "side": "top", "title": "Open hunt folder", "desc": "Lists every motion event in GT/00000007 or GT."},
            {"num": 2, "region": "open_clip_or_grd_btn", "side": "top", "title": "Open clip or GRD", "desc": "Opens .RGB color clips OR standalone .GRD grids!"},
            {"num": 3, "region": "screen_canvas", "side": "left", "title": "Color Trail Player", "desc": "Shows orange current changes & blue fading trails."},
            {"num": 4, "region": "hunt_events_panel", "side": "right", "title": "Hunt events", "desc": "Click any Color clip or GRD grid event to jump."},
            {"num": 5, "region": "jump_to_trigger_btn", "side": "bottom", "title": "Play & Jump to trigger", "desc": "Jumps straight to Time from trigger = 0.00 s!"},
            {"num": 6, "region": "motion_trails_toggle", "side": "right", "title": "Motion trails Box", "desc": "Hide or show trail squares over the camera frame."},
        ],
        max_screen_h=262.0,
        legend_cols=2,
        accent=PALETTE["cyan"],
    ) + 8.0
    y = kit.steps_list(y, ob["steps"], size=10.4, leading=14.5, gap=4.5, accent=PALETTE["cyan"])
    kit.callout_card(
        y + 6,
        "Even Works When Save Motion Frames Was OFF!",
        "Recorded a numbers-only hunt? Click `Open clip or GRD` and pick any `00010.GRD` file to watch its 4-second (60-step) motion grid!",
        kind="try",
        badge="PRO DETECTIVE TRICK",
        size=10.0,
        leading=13.8,
    )

    # ------------------------------------------------------------------------
    # PART 7: 5 OFFICIAL MISSIONS, KID GLOSSARY & CASE LOG (Pages 32-36)
    # ------------------------------------------------------------------------
    p7_name = parts[6]["tab_title"]
    missions = manual_content.DETECTIVE_MISSIONS

    # Page 32: Missions 1 & 2
    y = kit.start_page("Official Ghost Detective Missions 1 & 2", 7, p7_name, "Step-by-step house experiments for Donnie and a partner!", toc_title="Missions 1 & 2: Music Box & EVP")
    y = _draw_mission_card(kit, MARGIN_X, y + 2, CONTENT_W, missions[0], PALETTE["amber"]) + 10.0
    _draw_mission_card(kit, MARGIN_X, y, CONTENT_W, missions[1], PALETTE["cyan"])

    # Page 33: Missions 3 & 4
    y = kit.start_page("Official Ghost Detective Missions 3 & 4", 7, p7_name, "Vanish in Motion only mode and bend 2.4 GHz Wi-Fi waves with your body!", toc_title="Missions 3 & 4: Shadows & Wi-Fi")
    y = _draw_mission_card(kit, MARGIN_X, y + 2, CONTENT_W, missions[2], PALETTE["emerald"]) + 10.0
    _draw_mission_card(kit, MARGIN_X, y, CONTENT_W, missions[3], PALETTE["violet"])

    # Page 34: Mission 5 + Kid Glossary (Part 1: A-F)
    glossary = manual_content.KID_GLOSSARY
    y = kit.start_page("Official Mission 5 & Ghost Detective Glossary (A–F)", 7, p7_name, "Catch a 2-sensor knock clue, then master every ghost-hunting word!", toc_title="Mission 5 & Kid Glossary (A–F)")
    y = _draw_mission_card(kit, MARGIN_X, y + 2, CONTENT_W, missions[4], PALETTE["crimson"]) + 10.0
    y = kit.section_heading(y, "Ghost Detective Kid Glossary (A – F)", PALETTE["obsidian"], size=12.4)
    _draw_glossary_grid(kit, MARGIN_X, y, CONTENT_W, glossary[:8])

    # Page 35: Kid Glossary (Part 2: K-T) + Official Graduation Certificate Card
    y = kit.start_page("Ghost Detective Kid Glossary (K–T)", 7, p7_name, "Every sensor unit and paranormal word explained in plain English!", toc_title="Kid Glossary (K–T)")
    y = _draw_glossary_grid(kit, MARGIN_X, y + 2, CONTENT_W, glossary[8:]) + 12.0
    kit.callout_card(
        y,
        f"Certified {meta['explorer_rank']}: {meta['prepared_for']}",
        "You now know how every built-in sensor, camera time-machine clip, whisper waterfall, and optional Port A preview works! Print or photocopy the **Official Case Log** on the next page for every stakeout.",
        kind="try",
        badge="MISSION READY!",
        size=10.4,
        leading=14.4,
    )

    # Page 36: Full-Page Printable Official Ghost Detective Case Log
    cl = manual_content.CASE_LOG_TEMPLATE
    y = kit.start_page(
        "Official Ghost Detective Case Log",
        7,
        p7_name,
        cl["subtitle"],
        toc_title="Printable Ghost Detective Case Log",
    )
    draw_case_log_sheet(kit, MARGIN_X, y + 4, CONTENT_W, BODY_BOTTOM - (y + 8))

    return kit.toc_entries


# ============================================================================
# SPECIALIZED CARD LAYOUT HELPERS (100% PRE-MEASURED AGAINST OVERFLOW)
# ============================================================================
def _draw_standalone_legend(kit: PagePainter, x: float, y: float, w: float, callouts: list[dict], cols: int = 2, accent: str = PALETTE["emerald"]) -> float:
    col_gap = 12.0
    col_w = (w - 16.0 - (cols - 1) * col_gap) / float(cols)
    rows_count = (len(callouts) + cols - 1) // cols
    row_heights = []
    grouped = []
    for r_i in range(rows_count):
        row_items = []
        max_rh = 16.0
        for c_i in range(cols):
            idx = r_i * cols + c_i
            if idx >= len(callouts):
                continue
            it = callouts[idx]
            lines = kit.layout_rich_lines(
                [(it["title"] + ": ", "B", PALETTE["ink"]), (it.get("desc", ""), "R", PALETTE["muted"])],
                max_w=col_w - 20.0,
                size=8.5,
            )
            max_rh = max(max_rh, len(lines) * 11.2 + 2.8)
            row_items.append((it, lines))
        row_heights.append(max_rh)
        grouped.append(row_items)

    th = sum(row_heights) + 8.5
    kit.card(x, y, w, th, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=6.5)
    ry = y + 5.2
    for r_i, row_items in enumerate(grouped):
        for c_i, (it, lines) in enumerate(row_items):
            lx = x + 8.0 + c_i * (col_w + col_gap)
            kit.dot(lx + 7.0, ry + 6.4, 7.0, it.get("color", accent))
            kit.label(lx + 7.0, ry + 9.3, str(it["num"]), size=8.0, font="B", color=PALETTE["white"], align="center")
            kit._draw_rich_lines(lx + 18.0, ry + 9.4, col_w - 20.0, lines, 8.5, 11.2, max_y=BODY_BOTTOM)
        ry += row_heights[r_i]
    return y + th


def _draw_buttons_grid(kit: PagePainter, x: float, y: float, w: float, buttons: Sequence[dict[str, str]], accent: str) -> float:
    cols = 2
    col_gap = 12.0
    col_w = (w - 16.0 - col_gap) / 2.0
    rows_count = (len(buttons) + 1) // 2
    row_heights = []
    grouped = []
    for r_i in range(rows_count):
        row_items = []
        max_rh = 16.0
        for c_i in range(cols):
            idx = r_i * cols + c_i
            if idx >= len(buttons):
                continue
            b = buttons[idx]
            lines = kit.layout_rich_lines(
                [(f"{b['button']}: ", "B", PALETTE["obsidian"]), (b["what_happens"], "R", PALETTE["ink"])],
                max_w=col_w - 11.0,
                size=8.4,
            )
            max_rh = max(max_rh, len(lines) * 11.1 + 3.4)
            row_items.append(lines)
        row_heights.append(max_rh)
        grouped.append(row_items)

    th = 18.0 + sum(row_heights) + 4.5
    kit.check_y(y + th, "_draw_buttons_grid")
    kit.card(x, y, w, th, fill=PALETTE["panel_bg"], stroke=PALETTE["line"], radius=7)
    kit.label(x + 10, y + 13.0, "BUTTONS & WHAT THEY DO", size=7.9, font="M", color=accent, limit=w - 20)
    ry = y + 19.0
    for r_i, row_items in enumerate(grouped):
        for c_i, lines in enumerate(row_items):
            lx = x + 8.0 + c_i * (col_w + col_gap)
            kit.dot(lx + 3.0, ry + 5.4, 2.2, accent)
            kit._draw_rich_lines(lx + 9.0, ry + 8.6, col_w - 11.0, lines, 8.4, 11.1, max_y=BODY_BOTTOM)
        ry += row_heights[r_i]
    return y + th


def _draw_port_a_upgrade_card(kit: PagePainter, x: float, y: float, w: float, upg: dict[str, Any], compact: bool = False) -> float:
    has_visual = bool(upg.get("art") or upg.get("photo"))
    vis_w = 88.0 if has_visual else 0.0
    tx = x + 12.0 + (vis_w + 10.0 if has_visual else 0.0)
    tw = w - 24.0 - (vis_w + 10.0 if has_visual else 0.0)
    sz = 8.7 if compact else 9.1
    ld = 11.6 if compact else 12.3

    l_senses = kit.layout_rich_lines(f"**Senses:** {upg['what_it_senses']}", max_w=tw, size=sz)
    l_trig = kit.layout_rich_lines(f"**Capture:** {upg['capture_trigger']}", max_w=tw, size=sz)
    l_steps = [kit.layout_rich_lines(f"{i}. {st}", max_w=tw, size=sz) for i, st in enumerate(upg["how_to_test"], 1)]
    l_watch = kit.layout_rich_lines(f"**Watch out:** {upg['watch_out']}", max_w=tw, size=sz - 0.2, base_color=PALETTE["crimson"])

    text_h = (
        len(l_senses) * ld
        + len(l_trig) * ld
        + sum(len(s) * ld for s in l_steps)
        + len(l_watch) * (ld - 0.4)
        + 10.0
    )
    body_h = max(text_h, 88.0 if has_visual else 0.0)
    card_h = 24.0 + body_h + 8.0
    kit.check_y(y + card_h, f"PortA({upg['model']})")

    accent = PALETTE["crimson"] if "U134" in upg["model"] else (PALETTE["amber"] if "U016" in upg["model"] else PALETTE["emerald"])
    kit.card(x, y, w, card_h, fill=PALETTE["card_bg"], stroke=accent, radius=7.5, weight=1.15)
    kit.box(x, y, w, 21.0, PALETTE["obsidian"], radius=7.5)
    kit.box(x, y + 11.0, w, 10.0, PALETTE["obsidian"])
    hdr_title = f"{upg['model']}  —  {upg['name']}"
    if "bench sim" in hdr_title.lower() and "practice" not in hdr_title.lower():
        hdr_title = f"Built-In Practice Mode  —  {upg['name']}"
    elif "bench sim" not in hdr_title.lower() and "optional" not in hdr_title.lower():
        hdr_title = f"Optional {hdr_title}"
    kit.fit_label(x + 11.0, y + 14.5, hdr_title, size=9.4, limit=w - 135, min_size=8.0, font="X", color=PALETTE["emerald_bright"])
    kit.label(x + w - 11.0, y + 14.5, f"Tab: {upg['tab_on_screen']}", size=8.0, font="M", color=PALETTE["amber_bright"], align="right", limit=120)

    if has_visual:
        vx, vy = x + 10.0, y + 26.0
        vh = card_h - 33.0
        if upg.get("art"):
            draw_lore_art(kit, vx, vy, vis_w, min(vh, 96.0), upg["art"]["sheet"], upg["art"]["quadrant"])
        elif upg.get("photo"):
            kit.card(vx, vy, vis_w, min(vh, 88.0), fill=PALETTE["white"], stroke=PALETTE["line"], radius=6)
            pr, pw0, ph0 = load_cropped_photo(upg["photo"], (140, 250, 740, 640) if "cable" in upg["photo"] else (120, 130, 680, 665), max_px=400, mask_grove_labels=("cable" in upg["photo"]))
            draw_contained_reader(kit, pr, pw0, ph0, vx + 4, vy + 4, vis_w - 8, min(vh, 88.0) - 8)

    cy = y + 33.5
    cy = kit._draw_rich_lines(tx, cy, tw, l_senses, sz, ld, max_y=BODY_BOTTOM) + 1.5
    cy = kit._draw_rich_lines(tx, cy, tw, l_trig, sz, ld, max_y=BODY_BOTTOM) + 2.0
    for st_lines in l_steps:
        cy = kit._draw_rich_lines(tx, cy, tw, st_lines, sz, ld, max_y=BODY_BOTTOM) + 0.5
    kit._draw_rich_lines(tx, cy + 1.5, tw, l_watch, sz - 0.2, ld - 0.4, max_y=BODY_BOTTOM)
    return y + card_h


def _draw_mission_card(kit: PagePainter, x: float, y: float, w: float, m: dict[str, Any], accent: str) -> float:
    inner_w = w - 24.0
    sz, ld = 9.2, 12.5
    l_goal = kit.layout_rich_lines(
        f"**Goal:** {m['goal']}\n**Screen:** `{m['screen_used']}`   •   **Gear:** {m['gear_needed']}",
        max_w=inner_w,
        size=sz,
    )
    l_steps = [kit.layout_rich_lines(st, max_w=inner_w - 20.0, size=sz) for st in m["steps"]]
    l_clue = kit.layout_rich_lines(f"**Clue Question:** {m['clue_question']}", max_w=inner_w, size=sz, base_color=PALETTE["obsidian"])
    l_tip = kit.layout_rich_lines(f"**Tip:** {m['detective_tip']}", max_w=inner_w, size=8.8, base_color=PALETTE["muted"])

    body_h = (
        len(l_goal) * ld
        + 4.0
        + sum(len(s) * ld + 2.2 for s in l_steps)
        + 4.0
        + len(l_clue) * ld
        + 2.0
        + len(l_tip) * 11.8
    )
    card_h = 25.0 + body_h + 9.0
    kit.check_y(y + card_h, f"Mission {m['number']}")

    kit.card(x, y, w, card_h, fill=PALETTE["card_bg"], stroke=accent, radius=8, weight=1.25)
    kit.box(x, y, w, 23.0, PALETTE["obsidian"], radius=8)
    kit.box(x, y + 12.0, w, 11.0, PALETTE["obsidian"])
    kit.box(x + 10, y + 4.5, 22, 14, accent, radius=3)
    kit.label(x + 21, y + 14.5, f"M{m['number']}", size=8.2, font="M", color=PALETTE["white"], align="center")
    kit.fit_label(x + 38, y + 15.0, m["title"], size=10.0, limit=w - 200, min_size=8.2, font="X", color=PALETTE["white"])
    kit.fit_label(x + w - 10, y + 14.8, m["codename"], size=8.0, limit=152, min_size=7.0, font="M", color=PALETTE["amber_bright"], align="right")

    cy = y + 36.0
    cy = kit._draw_rich_lines(x + 12, cy, inner_w, l_goal, sz, ld, max_y=BODY_BOTTOM) + 4.0
    for idx, st_l in enumerate(l_steps, 1):
        kit.dot(x + 19.0, cy - 3.2, 6.8, accent)
        kit.label(x + 19.0, cy - 0.5, str(idx), size=7.9, font="X", color=PALETTE["white"], align="center")
        cy = kit._draw_rich_lines(x + 31.0, cy, inner_w - 20.0, st_l, sz, ld, max_y=BODY_BOTTOM) + 2.2
    kit.rule(x + 12, cy - 4.8, x + w - 12, cy - 4.8, PALETTE["line_soft"], 0.8)
    cy = kit._draw_rich_lines(x + 12, cy + 5.0, inner_w, l_clue, sz, ld, max_y=BODY_BOTTOM) + 2.0
    kit._draw_rich_lines(x + 12, cy, inner_w, l_tip, 8.8, 11.8, max_y=BODY_BOTTOM)
    return y + card_h


def _draw_glossary_grid(kit: PagePainter, x: float, y: float, w: float, items: Sequence[dict[str, str]]) -> float:
    cols = 2
    col_gap = 10.0
    col_w = (w - col_gap) / 2.0
    rows_count = (len(items) + 1) // 2
    cur = y
    for r_i in range(rows_count):
        pair = items[r_i * 2 : r_i * 2 + 2]
        measured = []
        max_h = 34.0
        for it in pair:
            lines = kit.layout_rich_lines(it["meaning"], max_w=col_w - 18.0, size=8.7)
            t_lines = kit.wrap_lines(f"{it['term']} ({it['pronunciation']})", "X", 9.0, col_w - 18.0)
            ch = 10.0 + len(t_lines) * 11.8 + 2.0 + len(lines) * 11.6 + 5.0
            max_h = max(max_h, ch)
            measured.append((it, t_lines, lines))
        kit.check_y(cur + max_h, "glossary_grid")
        for c_i, (it, t_lines, lines) in enumerate(measured):
            gx = x + c_i * (col_w + col_gap)
            kit.card(gx, cur, col_w, max_h, fill=PALETTE["card_bg"], stroke=PALETTE["line"], radius=6)
            ty = cur + 13.0
            for tl in t_lines:
                kit.label(gx + 9.0, ty, tl, size=9.0, font="X", color=PALETTE["emerald"], limit=col_w - 18.0)
                ty += 11.8
            kit._draw_rich_lines(gx + 9.0, ty + 1.5, col_w - 18.0, lines, 8.7, 11.6, max_y=BODY_BOTTOM)
        cur += max_h + 5.0
    return cur


def build_manual(out_pdf: Path = DEFAULT_OUT) -> Path:
    """Two-pass PDF build resolving exact page counts, clickable TOC entries, and full PDF bookmarks."""
    register_fonts()
    out_pdf.parent.mkdir(parents=True, exist_ok=True)

    # Pass 1: Measure exact total page count & collect every TOC destination
    dummy_buf = io.BytesIO()
    c1 = Canvas(dummy_buf, pagesize=(PAGE_W, PAGE_H), invariant=1, pageCompression=1, lang="en-US")
    kit1 = PagePainter(c1, total_pages=99, toc_page=2)
    toc_entries = render_all_pages(kit1, toc_snapshot=None)
    exact_pages = kit1.page_no

    # Pass 2: Write final compressed US Letter PDF with exact page counters & clickable TOC
    c2 = Canvas(str(out_pdf), pagesize=(PAGE_W, PAGE_H), invariant=1, pageCompression=1, lang="en-US")
    meta = manual_content.MANUAL_META
    c2.setTitle(f"{meta['handbook_title']} | {meta['device']}")
    c2.setAuthor(meta["brand"])
    c2.setSubject(meta["subtitle"])
    c2.setViewerPreference("Duplex", "DuplexFlipLongEdge")

    kit2 = PagePainter(c2, total_pages=exact_pages, toc_page=2)
    render_all_pages(kit2, toc_snapshot=toc_entries)
    assert kit2.page_no == exact_pages, f"Two-pass page mismatch: {kit2.page_no} != {exact_pages}"
    c2.save()
    return out_pdf


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()
    built = build_manual(args.out)
    sz = built.stat().st_size
    print(f"Built {built} ({sz:,} bytes / {sz / 1_000_000:.2f} MB)")
