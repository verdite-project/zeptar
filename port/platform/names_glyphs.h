/*
 * What the Japanese release's font pictures show (names_glyphs.c, docs/NAMES.md): its five fonts each have their own
 * kanji at their own codes, so a letter is known by its picture instead. Pure. Any thread.
 */
#ifndef NAMES_GLYPHS_H
#define NAMES_GLYPHS_H

/* The character (Unicode) of a cell `count` rows high, bit x of a row set where column x has ink; 0: not a known one */
unsigned int names_glyph_character(const unsigned short *rows, int count);

#endif
