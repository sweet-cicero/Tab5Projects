"""Check the print size, images, links, and page references in the field guide."""

import re
from pathlib import Path

import pdfplumber
from pypdf import PdfReader
from reportlab.lib.utils import ImageReader

folder = Path(__file__).resolve().parents[2]
file = folder / "output/pdf/Ghost-Trap-Field-Guide.pdf"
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
    12: ["1/4-20 screw", "Brass socket", "Card slot", "blue feet"],
    14: ["Ask everyone before you record", "All three switches start ON",
         "Save motion frames, Save photos and Save sound clips",
         "Tap Apply. The tablet keeps your choices for later hunts, even after a restart",
         "Turn all three switches OFF. Tap Apply"],
    17: ["ask everyone for permission", "If Save sound clips is OFF, turn it ON"],
    18: ["Tap Resume", "During a gap, the last picture stays on screen",
         "up to two seconds before the first motion trigger", "low for about two seconds"],
    20: ["Ask everyone before you record", "Check the card and all three switches"],
    34: ["00010.GRD", "Four-second grid", "00010.RGB"],
    39: ["Open RGB file", ".RG1 to .RG8", "Only older clips need Add GRD file"],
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
            assert "If you have a " + optional[i] in words_in_order, i
        assert titles.get(i, "") in text, (i, titles.get(i))
        for phrase in details.get(i, []):
            assert phrase in words_in_order, (i, phrase)
        images += len(pages.pages[i-1].images)
        if i in image_sources:
            # ReportLab keeps JPEG bytes. Other images use decoded pixels.
            streams = [obj.get_object().get_data() for obj in page["/Resources"]["/XObject"].values()]
            assert len(streams) == len(image_sources[i]), i
            for source in image_sources[i]:
                path = Path(__file__).parent / source
                expected_data = path.read_bytes() if path.suffix == ".jpg" else ImageReader(str(path)).getRGBData()
                assert expected_data in streams, (i, source)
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
                assert obj["/A"]["/URI"].startswith("https://")
        expected = [10] if i > 1 else []
        if i == 10:
            expected.extend(contents)
        assert targets == expected, (i, targets, expected)
assert seen == set(definitions)
assert links == 43 + 28 + 21, links
assert images == 62, images
print(f"Checked {len(book.pages)} Letter pages, {len(book.outline)} bookmarks, {links} links and {images} image placements.")
