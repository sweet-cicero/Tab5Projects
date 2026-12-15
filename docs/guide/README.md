# Ghost Trap print edition

[Open the field guide](../../output/pdf/Ghost-Trap-Field-Guide.pdf). Print at actual size on US Letter paper. For two-sided printing, flip on the long edge. Page 44 is a blank hunt log.

Pages 2 through 5 introduce ghost hunting. They connect ghost stories with built-in sensor readings (plus optional Port A add-on sensors) and a test for a shadow in a hallway. Pages 6 through 9 introduce the first practice hunt (using only built-in sensors). Page 10 links to the instructions. Pages 24 through 28 cover optional Port A add-on sensors and built-in `Bench sim` practice mode. Pages 29 through 32 explore the ghost stories in more detail. The computer instructions start on page 33.

## Build and check

Install the Python dependencies listed in [`requirements.txt`](requirements.txt) (`reportlab`, `Pillow` with WebP support, `pypdf`, and `pdfplumber`). `build.py` loads `OpenSans` from `GUIDE_FONTS` (default `/usr/share/fonts/TTF`) and automatically selects a compact bold monospace TrueType font (`iAWriterMonoS-Bold` or `LiberationMono-Bold` under `/usr/share/fonts/`, falling back cleanly if unavailable) while pre-cropping `627 × 627` art quadrants in memory to keep the 44-page PDF compact. Any text or margin overflow raises `ValueError` and fails the build.

From the project root, run the following commands:

```sh
python3 docs/guide/build.py
python3 docs/guide/check.py
pdftoppm -scale-to 1000 -png output/pdf/Ghost-Trap-Field-Guide.pdf /tmp/ghost-trap-page
```

Inspect the rendered pages after a change to the text, screen captures, fonts or pictures. The check verifies page size, text margins, key phrases, images, bookmarks and link targets within the guide. It does not test external sites.

## Images and sources

- The cover and page 12 combine the original Tab5 and JOBY GorillaPod Custom 1K (JB01766) photos with the Home screen. ReportLab rotates the Tab5 photo and clips the photos on the page.
- Page 12 shows the 1/4-20 screw and the brass socket beside the card slot. [Photo sources](photos.tsv) lists the product images and their sources.
- The illustrations in `art` use OpenAI image generation (`1254 × 1254` 2×2 sheets cropped per quadrant at build time). The visitors illustrate stories.
- The images in `screens` use the native [Trace View renderer](../../firmware/src/ui) with simulated readings. They contain no personal recordings.
- Page 39 explains how to open color `.RGB` (`.RG1..RG8`) clips, standalone `.GRD` motion grids, or hunt folders locally in [`tools/motion-viewer.html`](../../tools/motion-viewer.html) or `GhostTrap.html`.
- The [hardware guide](../ghosttrap-hardware.md) lists the sensor limits. The [computer guide](../ghosttrap-computer-review.md) explains the 1-click computer readers and `LOG.CSV` columns.
- Page 43 links to the research on ghost-hunting beliefs, sound perception and ordinary causes. The project has no validated method to identify ghosts.
