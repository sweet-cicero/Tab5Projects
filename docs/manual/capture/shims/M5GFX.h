#pragma once
#include <stdint.h>

#ifndef PROGMEM
#define PROGMEM
#endif

class M5GFX;
class M5Canvas;

namespace lgfx {

struct GFXglyph {
    uint32_t bitmapOffset;
    uint8_t  width, height;
    uint8_t  xAdvance;
    int8_t   xOffset, yOffset;
};

struct GFXfont {
    const uint8_t*  bitmap;
    const GFXglyph* glyph;
    uint16_t        first, last;
    uint8_t         yAdvance;
};

namespace fonts {
#include "lgfx/Fonts/Custom/DejaVu12.h"
#include "lgfx/Fonts/GFXFF/FreeSansBold9pt7b.h"
#include "lgfx/Fonts/GFXFF/FreeSansBold12pt7b.h"
#include "lgfx/Fonts/Custom/DejaVu40.h"
} // namespace fonts

} // namespace lgfx

namespace fonts = lgfx::fonts;
