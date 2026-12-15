"""Check the print size, images, links, and page references in the field guide."""

import io
import re
from pathlib import Path

from PIL import Image
import pdfplumber
from pypdf import PdfReader
from reportlab.lib.utils import ImageReader

folder = Path(__file__).resolve().parents[2]
file = folder / "output/pdf/Ghost-Trap-Field-Guide.pdf"
size_bytes = file.stat().st_size
assert size_bytes < 3_500_000, f"Expected slimmed PDF < 3.5 MB, got {size_bytes} bytes"
book = PdfReader(file, strict=True)
assert len(book.pages) == len(book.outline) == 44
titles = {
    1: "Donald Lloyd Massey III", 2: "How ghost hunting works",
    3: "Signs of a visitor", 4: "Where did the energy go?", 5: "A shadow at seven",
    6: "The knock in the empty room", 10: "Find your way",
    12: "JOBY GorillaPod Custom 1K (JB01766)", 16: "Delete finding", 17: "Play sound", 18: "Trails",
    24: "Connect to Port A", 25: "U016", 26: "U172", 27: "U028",
    29: "electronic voice", 30: "Tripwire", 31: "cold spot", 32: "Radio",
    35: "Windows", 37: "Linux", 40: "Read the log", 44: "My hunt log",
}
contents = [2, 3, 4, 5, *range(11, 22), *range(24, 30), 33, 35, 37, 39, 40, 42, 44]
# The four new pages move the old references by four pages. The contents page has a new introduction.
references = {
    8: [14], 10: [2, 11], 11: [24], 19: [44], 30: [26], 31: [27],
    36: [34, 39], 38: [33, 39], 40: [41],
}
details = {
    4: ["speaker or running fan"],
    12: ["1/4-20 screw", "Brass socket", "Card slot", "blue feet"],
    14: ["Ask everyone before you record", "All three switches start ON",
         "Save motion frames, Save photos and Save sound clips",
         "Tap Apply. The tablet keeps your choices for later hunts, even after a restart",
         "Turn all three switches OFF. Tap Apply"],
    16: ["Saved hunts keep your stars on the card"],
    17: ["ask everyone for permission", "If Save sound clips is OFF, turn it ON"],
    18: ["Tap Resume", "During a gap, the last picture stays on screen",
         "up to two seconds before the first motion trigger", "low for about two seconds"],
    20: ["Ask everyone before you record", "Check the card and all three switches"],
    21: ["Geiger off to Geiger on", "Headphone boost off and on", "Browse saved clips"],
    22: ["four photo thumbnails"],
    23: ["speaker or fan"],
    24: ["Sensor connected", "portrait view"],
    32: ["speaker or fan"],
    34: ["00010.GRD", "Four-second grid", "00010.RGB", "/sdcard/EVP_*.WAV", "/sdcard/EVID_*.BMP"],
    35: ["EVP_*.WAV", "EVID_*.BMP"],
    37: ["EVP_*.WAV", "EVID_*.BMP"],
    39: ["tools/motion-viewer.html", "Open hunt folder", "Open clip or GRD",
         "standalone .GRD grid", ".RG1 to .RG8", "Only older clips need Add GRD file", "Save Link As"],
    40: ["Open Tab5 SD folder"],
    41: ["emf_mG", "EMF 256"],
    43: ["160 x 90 pixels", "15 frames per second", "26 megabytes per minute", "JOBY tripod photo"],
}
mounted = ["photos/joby.jpg", "photos/C145_02.webp", "screens/home.png"]
image_sources = {
    1: mounted,
    12: [*mounted, "photos/C145_07.webp"],
    14: ["screens/timer.png", "screens/options.png"],
    18: ["screens/motion-replay.png"],
}
links = images = 0
definitions = {
    "PKE": "psychokinetic energy", "EVP": "electronic voice phenomenon",
    "RF": "radio frequency", "BLE": "Bluetooth Low Energy", "EMF": "electromagnetic field",
    "ToF": "time of flight", "NCIR": "non-contact infrared",
}
optional = {25: "U016 thermal camera", 26: "U172 doorway sensor", 27: "U028 non-contact infrared"}
port_a_re = re.compile(r"\b(?:port\s*a|u016|u172|u028|u134|u174|env-iv|tripwire)\b", re.I)
seen = set()
with pdfplumber.open(file) as pages:
    for i, (page, target) in enumerate(zip(book.pages, book.outline), 1):
        assert (page.mediabox.width, page.mediabox.height) == (612, 792)
        assert book.get_destination_page_number(target) == i - 1
        text = page.extract_text()
        words_in_order = " ".join(text.split())
        for name, meaning in definitions.items():
            match = re.search(r"\b" + name + r"\b", words_in_order)
            if match and name not in seen:
                assert meaning.lower() in words_in_order[:match.start()].lower(), (i, name)
                seen.add(name)
        if i in optional:
            assert "If you have an optional " + optional[i] in words_in_order, i
        if port_a_re.search(words_in_order):
            assert "optional" in words_in_order.lower(), (i, words_in_order)
        assert titles.get(i, "") in text, (i, titles.get(i))
        for phrase in details.get(i, []):
            assert phrase in words_in_order, (i, phrase)
        images += len(pages.pages[i-1].images)
        if i in image_sources:
            # ReportLab keeps JPEG streams for .jpg/.webp photos and raw RGB pixels for lossless .png screens.
            xobjs = [obj.get_object() for obj in page["/Resources"]["/XObject"].values()]
            streams = [xobj.get_data() for xobj in xobjs]
            assert len(streams) == len(image_sources[i]), i
            for source in image_sources[i]:
                path = Path(__file__).parent / source
                if path.suffix == ".jpg":
                    assert path.read_bytes() in streams, (i, source)
                elif path.suffix == ".webp":
                    with Image.open(path) as orig:
                        expected_size = orig.size
                    assert any(
                        "/DCTDecode" in str(xobj.get("/Filter"))
                        and (int(xobj["/Width"]), int(xobj["/Height"])) == expected_size
                        for xobj in xobjs
                    ), (i, source)
                else:
                    assert ImageReader(str(path)).getRGBData() in streams, (i, source)
        assert "\ufffd" not in text
        if i > 1:
            assert f"{i:02d}   /   44" in text, i
            assert "CONTENTS   10" in text, i
        if i >= 6:
            printed = [int(n) for n in re.findall(r"\bpages?\s+(\d+)\b", text, re.I)]
            assert printed == references.get(i, []), (i, printed, references.get(i, []))
        words = pages.pages[i-1].extract_words()
        for word in words:
            assert 35 <= word["x0"] < word["x1"] <= 577, (i, word)
            assert 30 <= word["top"] < word["bottom"] <= 759, (i, word)
        targets = []
        for annot in page.get("/Annots", []):
            obj = annot.get_object()
            links += 1
            if "/Dest" in obj:
                index = book.get_page_number(obj["/Dest"][0].get_object())
                assert index is not None, (i, obj)
                targets.append(index + 1)
                # PDF rectangles start at the bottom. Text coordinates start at the top.
                left, bottom, right, top = obj["/Rect"]
                label = [w["text"] for w in words
                         if left <= (w["x0"] + w["x1"]) / 2 <= right
                         and bottom <= 792 - (w["top"] + w["bottom"]) / 2 <= top]
                expected = ["CONTENTS", "10"] if index + 1 == 10 else [f"{index + 1:02d}"]
                assert label[:len(expected)] == expected, (i, expected, label)
            else:
                uri = obj["/A"]["/URI"]
                assert uri.startswith("https://"), (i, uri)
                assert "/raw/" not in uri, (i, uri)
        expected = [10] if i > 1 else []
        if i == 10:
            expected.extend(contents)
        assert targets == expected, (i, targets, expected)
assert seen == set(definitions)
assert links == 43 + 28 + 21, links
assert images == 62, images
print(
    f"Checked {len(book.pages)} Letter pages, {len(book.outline)} bookmarks, "
    f"{links} links and {images} image placements ({size_bytes:,} bytes / {size_bytes / 1_000_000:.2f} MB)."
)
