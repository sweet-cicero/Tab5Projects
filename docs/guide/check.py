"""Check the print size, links, and required pages in the field guide."""

from pathlib import Path

import pdfplumber
from pypdf import PdfReader

folder = Path(__file__).resolve().parents[2]
file = folder / "output/pdf/Ghost-Trap-Field-Guide.pdf"
book = PdfReader(file, strict=True)
assert len(book.pages) == len(book.outline) == 40
titles = {
    1: "Donald Lloyd Massey III", 2: "The knock in the empty room",
    6: "Find your way", 8: "already has a metal ring", 13: "Play sound",
    20: "Connect to Port A", 21: "U016", 22: "U172", 23: "U028",
    25: "electronic voice", 26: "Tripwire", 27: "cold spot", 28: "Radio",
    31: "Windows", 33: "Linux", 36: "Read the log", 40: "My hunt log",
}
links = 0
with pdfplumber.open(file) as pages:
    for i, (page, target) in enumerate(zip(book.pages, book.outline), 1):
        assert (page.mediabox.width, page.mediabox.height) == (612, 792)
        assert book.get_destination_page_number(target) == i - 1
        text = page.extract_text()
        assert titles.get(i, "") in text, (i, titles.get(i))
        assert "\ufffd" not in text
        if i > 1:
            assert f"{i:02d}   /   40" in text, i
        for word in pages.pages[i-1].extract_words():
            assert 35 <= word["x0"] < word["x1"] <= 577, (i, word)
            assert 30 <= word["top"] < word["bottom"] <= 759, (i, word)
        for annot in page.get("/Annots", []):
            obj = annot.get_object()
            links += 1
            if "/Dest" in obj:
                assert book.get_page_number(obj["/Dest"][0].get_object()) is not None
            else:
                assert obj["/A"]["/URI"].startswith("https://")
assert links == 39 + 24 + 18, links
print(f"Checked {len(book.pages)} Letter pages, {len(book.outline)} bookmarks and {links} links.")
