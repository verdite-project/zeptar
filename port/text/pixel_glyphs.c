/* Kana and kanji for the pixel fonts (port/include/port/pixel_glyphs.h) */
#include <stddef.h>

#include <port/pixel_glyphs.h>

typedef struct {
    unsigned short character;
    unsigned short rows[PORT_PIXEL_GLYPH_SIDE]; /* the leftmost pixel the highest of PORT_PIXEL_GLYPH_SIDE bits */
} PixelGlyph;

static const PixelGlyph glyphs[] = {
#include "pixel_glyphs_japanese.inc"
};

int port_pixel_glyph_count(void) {
    return (int)(sizeof glyphs / sizeof glyphs[0]);
}

unsigned int port_pixel_glyph_character(int index) {
    return glyphs[index].character;
}

static const PixelGlyph *find(unsigned int character) {
    int low = 0, high = port_pixel_glyph_count() - 1;

    while (low <= high) {
        const int middle = (low + high) / 2;

        if (glyphs[middle].character == character) {
            return &glyphs[middle];
        }
        if (glyphs[middle].character < character) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return NULL;
}

int port_pixel_glyph(unsigned int character, unsigned short out[PORT_PIXEL_GLYPH_SIDE * PORT_PIXEL_GLYPH_SIDE]) {
    const PixelGlyph *glyph = find(character);
    int x, y;

    if (glyph == NULL) {
        return -1;
    }
    for (y = 0; y < PORT_PIXEL_GLYPH_SIDE; y++) {
        const unsigned int shade = 24u - (unsigned int)y; /* (the disc's letters are light at the top) */

        for (x = 0; x < PORT_PIXEL_GLYPH_SIDE; x++) {
            const int is_ink = glyph->rows[y] >> (PORT_PIXEL_GLYPH_SIDE - 1 - x) & 1;

            out[y * PORT_PIXEL_GLYPH_SIDE + x] = (unsigned short)(is_ink ? shade | shade << 5 | shade << 10 : 0);
        }
    }
    return 0;
}
