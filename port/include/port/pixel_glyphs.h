/*
 * Kana and kanji for the disc's pixel fonts, which lack most of the ones the Japanese menus use, and with the North American
 * disc all of them: Fusion Pixel's (third_party/fusion_pixel), only the characters the translations have
 * (tools/fonts/japanese.py). st_names_font_glyph (names.h) gives them where the disc's font has none. Pure. Any thread.
 */
#ifndef PORT_PIXEL_GLYPHS_H
#define PORT_PIXEL_GLYPHS_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_PIXEL_GLYPH_SIDE 12

/* `character`'s colours into `out`, a row after the other, in the shades of the disc's letters (15-bit, 0 transparent).
 * 0 found, -1 none */
int port_pixel_glyph(unsigned int character, unsigned short out[PORT_PIXEL_GLYPH_SIDE * PORT_PIXEL_GLYPH_SIDE]);

/* how many there are, and the one at `index`, in the characters' order */
int port_pixel_glyph_count(void);
unsigned int port_pixel_glyph_character(int index);

#ifdef __cplusplus
}
#endif

#endif
