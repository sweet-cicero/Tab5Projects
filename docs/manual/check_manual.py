"""Automated PDF geometry, typography, link, bookmark, size, and factual accuracy verifier for Donnie's GhostTrap Manual."""

from __future__ import annotations

import argparse
import re
from pathlib import Path

import pdfplumber
from pypdf import PdfReader

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_PDF = REPO_ROOT / "output/pdf/Donnies-Ghost-Trap-Manual.pdf"


def check_geometry_and_overlaps(pdf_path: Path, max_bytes: int = 6_000_000) -> tuple[int, int, int, int]:
    """Verify US Letter size, bookmarks, links, image DPI, safe print margins, and zero overlapping words."""
    if not pdf_path.is_file():
        raise FileNotFoundError(f"Missing manual PDF: {pdf_path}")

    size_bytes = pdf_path.stat().st_size
    assert size_bytes < max_bytes, f"PDF too large: {size_bytes:,} bytes (limit {max_bytes:,})"
    assert size_bytes > 100_000, f"PDF unexpectedly tiny: {size_bytes:,} bytes"

    reader = PdfReader(str(pdf_path), strict=True)
    num_pages = len(reader.pages)
    assert num_pages >= 6, f"Expected multi-page manual, got {num_pages} pages"
    assert len(reader.outline) == num_pages, (
        f"Expected 1 bookmark per page ({num_pages}), got {len(reader.outline)} outline entries"
    )

    total_links = 0
    total_images = 0

    with pdfplumber.open(str(pdf_path)) as plumber_pdf:
        for page_idx, (py_page, outline_item) in enumerate(zip(reader.pages, reader.outline), start=1):
            w_pt = float(py_page.mediabox.width)
            h_pt = float(py_page.mediabox.height)
            assert (w_pt, h_pt) == (612.0, 792.0), f"Page {page_idx}: expected (612, 792), got ({w_pt}, {h_pt})"

            dest_zero = reader.get_destination_page_number(outline_item)
            assert dest_zero == page_idx - 1, (
                f"Bookmark {page_idx} points to page {dest_zero + 1 if dest_zero is not None else None}"
            )

            pl_page = plumber_pdf.pages[page_idx - 1]
            raw_text = py_page.extract_text() or ""
            assert "\ufffd" not in raw_text, f"Page {page_idx}: contains Unicode replacement char U+FFFD"
            assert "**" not in raw_text, f"Page {page_idx}: leaked raw Markdown bold '**' in rendered text"
            assert "`" not in raw_text, f"Page {page_idx}: leaked raw Markdown backtick '`' in rendered text"

            # Check raster image placements & effective print DPI
            xobjs = {}
            res = py_page.get("/Resources")
            if res and "/XObject" in res:
                for k, v in res["/XObject"].items():
                    obj = v.get_object()
                    if obj.get("/Subtype") == "/Image":
                        xobjs[str(k).lstrip("/")] = (int(obj["/Width"]), int(obj["/Height"]))

            for img in pl_page.images:
                total_images += 1
                disp_w = float(img["width"])
                disp_h = float(img["height"])
                assert disp_w > 4 and disp_h > 4, f"Page {page_idx}: degenerate image placement {img}"
                name = str(img.get("name", "")).lstrip("/")
                if name in xobjs and disp_w >= 36 and disp_h >= 36:
                    px_w, px_h = xobjs[name]
                    dpi_x = px_w / (disp_w / 72.0)
                    dpi_y = px_h / (disp_h / 72.0)
                    assert min(dpi_x, dpi_y) >= 95.0, (
                        f"Page {page_idx}: low-DPI image {name} ({dpi_x:.0f}x{dpi_y:.0f} DPI at {disp_w:.0f}x{disp_h:.0f} pt)"
                    )

            # Extract word bounding boxes and verify safe margins + zero overlapping words
            words = pl_page.extract_words(x_tolerance=1.8, y_tolerance=2.0)
            for wd in words:
                x0, x1 = float(wd["x0"]), float(wd["x1"])
                top, bottom = float(wd["top"]), float(wd["bottom"])
                assert 35.0 <= x0 < x1 <= 577.0, f"Page {page_idx}: horizontal margin breach: {wd}"
                assert 30.0 <= top < bottom <= 760.0, f"Page {page_idx}: vertical margin breach: {wd}"

            for i in range(len(words)):
                a = words[i]
                for j in range(i + 1, len(words)):
                    b = words[j]
                    ox = min(float(a["x1"]), float(b["x1"])) - max(float(a["x0"]), float(b["x0"]))
                    oy = min(float(a["bottom"]), float(b["bottom"])) - max(float(a["top"]), float(b["top"]))
                    if ox > 2.0 and oy > 2.6:
                        raise AssertionError(
                            f"Page {page_idx}: overlapping words ({ox:.1f}x{oy:.1f} pt): {a['text']!r} vs {b['text']!r}"
                        )

            # Verify links resolve cleanly
            for annot in py_page.get("/Annots", []) or []:
                obj = annot.get_object()
                if obj.get("/Subtype") != "/Link":
                    continue
                total_links += 1
                rect = [float(v) for v in obj["/Rect"]]
                left, bottom, right, top = rect
                assert 0 <= left < right <= 612 and 0 <= bottom < top <= 792, (
                    f"Page {page_idx}: invalid link rect {rect}"
                )
                if "/Dest" in obj:
                    target_page = reader.get_page_number(obj["/Dest"][0].get_object())
                    assert target_page is not None and 0 <= target_page < num_pages, (
                        f"Page {page_idx}: broken internal link destination {obj}"
                    )
                elif "/A" in obj and "/URI" in obj["/A"]:
                    uri = str(obj["/A"]["/URI"])
                    assert uri.startswith("https://") and "/raw/" not in uri, (
                        f"Page {page_idx}: invalid external URI {uri!r}"
                    )
                else:
                    raise AssertionError(f"Page {page_idx}: unsupported link annotation {obj}")

    return num_pages, total_links, total_images, size_bytes


def check_manual_content(pdf_path: Path) -> None:
    """Verify full manual page structure, TOC links, Case Log back page, and code-accurate GhostTrap facts."""
    num_pages, total_links, total_images, size_bytes = check_geometry_and_overlaps(pdf_path, max_bytes=6_000_000)
    assert num_pages >= 20, f"Expected complete manual (>= 20 pages), got {num_pages}"
    assert total_images >= 25, f"Expected rich illustrations & screens (>= 25 placements), got {total_images}"
    assert total_links >= num_pages + 10, f"Expected TOC + footer links, got {total_links}"

    reader = PdfReader(str(pdf_path), strict=True)
    pages_text = [" ".join((p.extract_text() or "").split()) for p in reader.pages]
    full_text = "\n".join(pages_text)
    full_lower = full_text.lower()

    # Cover & Printable Case Log checks
    assert "donnie" in pages_text[0].lower(), "Cover page must be personalized for Donnie"
    assert "case log" in pages_text[-1].lower(), "Final page must be the printable Official Ghost Detective Case Log"
    assert "verdict" in pages_text[-1].lower(), "Final Case Log page must include Detective Verdict section"

    # Required accurate UI labels, hardware facts, lore concepts, and 1-click computer buttons
    required_phrases = [
        "permission",
        "grown-up",
        "JOBY",
        "1/4-20",
        "Port A",
        "microSD",
        "Locked",
        "How to use",
        "Arm all sensors",
        "1 min test",
        "Options",
        "Save motion frames",
        "Save photos",
        "Save sound clips",
        "Apply",
        "Alert limits",
        "PKE Meter",
        "Geiger",
        "EVP Lab",
        "Headphone boost",
        "Prev clip",
        "Next clip",
        "Reverse",
        "Music Box",
        "Trap Cam",
        "RF & Drain",
        "Lock baseline",
        "Bench sim",
        "U016",
        "U172",
        "U028",
        "U134",
        "Review",
        "2+ sensors",
        "Motion replay",
        "Trails",
        "Star",
        "Delete finding",
        "Delete hunt",
        "GhostTrap.html",
        "Open Tab5 SD folder",
        "motion-viewer.html",
        "Open hunt folder",
        "Open clip or GRD",
        "pareidolia",
    ]
    missing = [p for p in required_phrases if p.lower() not in full_lower]
    assert not missing, f"Manual PDF is missing required accurate terms: {missing}"

    # EMF test must teach testing near a speaker or fan (not twisting/tilting in empty air)
    assert "speaker" in full_lower and "fan" in full_lower, "Manual must explain EMF testing near a speaker or fan"

    # Forbidden leftover terms or dangerous misconceptions
    assert "spirit box" not in full_lower, "Manual must not mention 'Spirit box' on Tab5"
    for forbidden_jargon in ("math.floor", "elapsed_s / 600", "base-600", "bitmask"):
        assert forbidden_jargon not in full_lower, f"Manual must not contain raw math/jargon: {forbidden_jargon!r}"

    # Every mention of Thermal2 must be an explicit warning NOT to use/buy it
    for match in re.finditer(r"thermal\s*2", full_lower):
        window = full_lower[max(0, match.start() - 80) : min(len(full_lower), match.end() + 80)]
        assert any(neg in window for neg in ("not", "never", "incompatible", "don't", "do not", "avoid", "won't")), (
            f"Unwarned Thermal2 mention found: {window!r}"
        )

    # Every mention of a Grove hub / splitter must be an explicit warning NOT to use one
    for match in re.finditer(r"(grove\s+hub|splitter)", full_lower):
        window = full_lower[max(0, match.start() - 80) : min(len(full_lower), match.end() + 80)]
        assert any(neg in window for neg in ("no ", "not", "never", "don't", "do not", "avoid", "one sensor")), (
            f"Unwarned Grove hub/splitter mention found: {window!r}"
        )

    # Every single page mentioning Port A or any Port A add-on device/tool must explicitly contain "optional"
    port_a_terms_re = re.compile(
        r"\b(?:port\s*a|u016|u172|u028|u134|u174|env-iv|tripwire)\b",
        re.IGNORECASE,
    )
    opt_checked_pages = 0
    for page_idx, page_txt in enumerate(pages_text, start=1):
        hits = sorted({m.group(0) for m in port_a_terms_re.finditer(page_txt)})
        if hits:
            opt_checked_pages += 1
            assert "optional" in page_txt.lower(), (
                f"Page {page_idx} mentions Port A device/term {hits} without 'optional': {page_txt[:220]!r}"
            )
    assert opt_checked_pages >= 5, (
        f"Expected multiple pages mentioning optional Port A devices, found {opt_checked_pages}"
    )

    print(
        f"PASS: Checked {num_pages} US Letter pages, {len(reader.outline)} bookmarks, "
        f"{total_links} links, {total_images} image placements, and 100% 'optional' Port A compliance across "
        f"{opt_checked_pages} mentioning pages "
        f"({size_bytes:,} bytes / {size_bytes / 1_000_000:.2f} MB) with 0 margin breaches and 0 overlaps."
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--pdf", type=Path, default=DEFAULT_PDF)
    ap.add_argument("--geometry-only", action="store_true")
    args = ap.parse_args()
    if args.geometry_only:
        pages, links, imgs, sz = check_geometry_and_overlaps(args.pdf)
        print(f"PASS (geometry-only): {pages} pages, {links} links, {imgs} images, {sz:,} bytes.")
    else:
        check_manual_content(args.pdf)
