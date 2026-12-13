# Ghost Trap print edition

[Open the field guide](../../output/pdf/Ghost-Trap-Field-Guide.pdf). Print at actual size on US Letter paper. For two-sided printing, flip on the long edge. Page 44 is a blank hunt log.

Pages 2 through 5 introduce ghost hunting. They connect ghost stories with sensor readings and a test for a shadow in a hallway. Pages 6 through 9 introduce the first practice hunt. Page 10 links to the instructions. Pages 29 through 32 explore the ghost stories in more detail. The computer instructions start on page 33.

## Build and check

Use Python 3 with ReportLab, Pillow, pypdf and pdfplumber. Pillow needs WebP support. Put Open Sans and JetBrains Mono Nerd Font in the directory that `GUIDE_FONTS` specifies. The default directory is `/usr/share/fonts/TTF`. See the font file names in [build.py](build.py).

From the project root, run the following commands.

```sh
python3 docs/guide/build.py
python3 docs/guide/check.py
pdftoppm -scale-to 1000 -png output/pdf/Ghost-Trap-Field-Guide.pdf /tmp/ghost-trap-page
```

Inspect the rendered pages after a change to the text, screen captures, fonts or pictures. The check verifies page size, text margins, key phrases, bookmarks and link targets within the guide. It does not test external sites.

## Images and sources

- The original illustrations in `art` use OpenAI image generation. The cover and examples show the Lamicall tripod. The Tab5 already has its mounting ring. The visitors illustrate stories.
- The images in `screens` use the native [Trace View renderer](../../firmware/src/ui) with simulated readings. They contain no personal recordings.
- [Photo sources](photos.tsv) lists each product image and its original URL. The PDF uses page clipping to show the connectors and the tripod. The product photo shows a phone. Verify the grip on the Tab5 before each use.
- The [hardware guide](../ghosttrap-hardware.md) lists the sensor limits. The [computer guide](../ghosttrap-computer-review.md) explains the log columns.
- Page 43 links to the research on ghost-hunting beliefs, sound perception and ordinary causes. The project has no validated method to identify ghosts.
