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

Inspect the rendered pages after a change to the text, screen captures, fonts or pictures. The check verifies page size, text margins, key phrases, images, bookmarks and link targets within the guide. It does not test external sites.

## Images and sources

- The cover and page 12 combine the original Tab5 and JOBY GorillaPod Custom 1K (JB01766) photos with the Home screen. ReportLab rotates the Tab5 photo and clips the photos on the page.
- Page 12 shows the 1/4-20 screw and the brass socket beside the card slot. [Photo sources](photos.tsv) lists the product images and their sources.
- The illustrations in `art` use OpenAI image generation. The visitors illustrate stories.
- The images in `screens` use the native [Trace View renderer](../../firmware/src/ui) with simulated readings. They contain no personal recordings.
- Page 39 explains how to open a motion clip in the [offline viewer](../../tools/motion-viewer.html). Select the clip and any matching hourly parts together.
- The [hardware guide](../ghosttrap-hardware.md) lists the sensor limits. The [computer guide](../ghosttrap-computer-review.md) explains the log columns.
- Page 43 links to the research on ghost-hunting beliefs, sound perception and ordinary causes. The project has no validated method to identify ghosts.
