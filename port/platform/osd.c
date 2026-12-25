/*
 * The on-screen line (port/platform/osd.h): the save states' and quick saves' messages ("State
 * saved: slot 1"), drawn into the picture before it is shown, at the display's own resolution,
 * in a 5x7 font with a shadow. Minimal on purpose: the M2 renderer will draw its own.
 */
#include "osd.h"

#include <string.h>

#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/savestate.h>
#include <port/screen_pictures.h>
#include <port/screen_texts.h>

extern unsigned int port_vblank_count;

/* 5x7 glyphs, a row per byte (bit 4 the left column), for ' ' .. 'Z'; lower case is drawn as upper */
static const unsigned char font[59][7] = {
    { 0, 0, 0, 0, 0, 0, 0 },                     /* ' ' */
    { 4, 4, 4, 4, 4, 0, 4 },                     /* ! */
    { 10, 10, 0, 0, 0, 0, 0 },                   /* " */
    { 10, 31, 10, 10, 10, 31, 10 },              /* # */
    { 4, 15, 20, 14, 5, 30, 4 },                 /* $ */
    { 24, 25, 2, 4, 8, 19, 3 },                  /* % */
    { 8, 20, 20, 8, 21, 18, 13 },                /* & */
    { 4, 4, 0, 0, 0, 0, 0 },                     /* ' */
    { 2, 4, 8, 8, 8, 4, 2 },                     /* ( */
    { 8, 4, 2, 2, 2, 4, 8 },                     /* ) */
    { 0, 4, 21, 14, 21, 4, 0 },                  /* * */
    { 0, 4, 4, 31, 4, 4, 0 },                    /* + */
    { 0, 0, 0, 0, 0, 4, 8 },                     /* , */
    { 0, 0, 0, 31, 0, 0, 0 },                    /* - */
    { 0, 0, 0, 0, 0, 0, 4 },                     /* . */
    { 1, 1, 2, 4, 8, 16, 16 },                   /* / */
    { 14, 17, 19, 21, 25, 17, 14 },              /* 0 */
    { 4, 12, 4, 4, 4, 4, 14 },                   /* 1 */
    { 14, 17, 1, 2, 4, 8, 31 },                  /* 2 */
    { 31, 2, 4, 2, 1, 17, 14 },                  /* 3 */
    { 2, 6, 10, 18, 31, 2, 2 },                  /* 4 */
    { 31, 16, 30, 1, 1, 17, 14 },                /* 5 */
    { 6, 8, 16, 30, 17, 17, 14 },                /* 6 */
    { 31, 1, 2, 4, 8, 8, 8 },                    /* 7 */
    { 14, 17, 17, 14, 17, 17, 14 },              /* 8 */
    { 14, 17, 17, 15, 1, 2, 12 },                /* 9 */
    { 0, 0, 4, 0, 0, 4, 0 },                     /* : */
    { 0, 0, 4, 0, 0, 4, 8 },                     /* ; */
    { 2, 4, 8, 16, 8, 4, 2 },                    /* < */
    { 0, 0, 31, 0, 31, 0, 0 },                   /* = */
    { 8, 4, 2, 1, 2, 4, 8 },                     /* > */
    { 14, 17, 1, 2, 4, 0, 4 },                   /* ? */
    { 14, 17, 1, 13, 21, 21, 14 },               /* @ */
    { 14, 17, 17, 31, 17, 17, 17 },              /* A */
    { 30, 17, 17, 30, 17, 17, 30 },              /* B */
    { 14, 17, 16, 16, 16, 17, 14 },              /* C */
    { 28, 18, 17, 17, 17, 18, 28 },              /* D */
    { 31, 16, 16, 30, 16, 16, 31 },              /* E */
    { 31, 16, 16, 30, 16, 16, 16 },              /* F */
    { 14, 17, 16, 23, 17, 17, 15 },              /* G */
    { 17, 17, 17, 31, 17, 17, 17 },              /* H */
    { 14, 4, 4, 4, 4, 4, 14 },                   /* I */
    { 7, 2, 2, 2, 2, 18, 12 },                   /* J */
    { 17, 18, 20, 24, 20, 18, 17 },              /* K */
    { 16, 16, 16, 16, 16, 16, 31 },              /* L */
    { 17, 27, 21, 21, 17, 17, 17 },              /* M */
    { 17, 17, 25, 21, 19, 17, 17 },              /* N */
    { 14, 17, 17, 17, 17, 17, 14 },              /* O */
    { 30, 17, 17, 30, 16, 16, 16 },              /* P */
    { 14, 17, 17, 17, 21, 18, 13 },              /* Q */
    { 30, 17, 17, 30, 20, 18, 17 },              /* R */
    { 15, 16, 16, 14, 1, 1, 30 },                /* S */
    { 31, 4, 4, 4, 4, 4, 4 },                    /* T */
    { 17, 17, 17, 17, 17, 17, 14 },              /* U */
    { 17, 17, 17, 17, 17, 10, 4 },               /* V */
    { 17, 17, 17, 21, 21, 21, 10 },              /* W */
    { 17, 17, 10, 4, 10, 17, 17 },               /* X */
    { 17, 17, 17, 10, 4, 4, 4 },                 /* Y */
    { 31, 1, 2, 4, 8, 16, 31 },                  /* Z */
};

static void put(unsigned char *rgba, int w, int h, int x, int y, unsigned char v) {
    if (x >= 0 && y >= 0 && x < w && y < h) {
        unsigned char *p = rgba + ((size_t)y * w + x) * 4;

        p[0] = p[1] = p[2] = v;
    }
}

static void glyph(unsigned char *rgba, int w, int h, int x, int y, char c, unsigned char v) {
    int row, col;

    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 'A');
    }
    if (c < ' ' || c > 'Z') {
        c = '?';
    }
    for (row = 0; row < 7; row++) {
        for (col = 0; col < 5; col++) {
            if (font[c - ' '][row] & (16 >> col)) {
                put(rgba, w, h, x + col, y + row, v);
            }
        }
    }
}

/* white, with a black shadow */
static void letter(unsigned char *rgba, int w, int h, int x, int y, char c) {
    glyph(rgba, w, h, x + 1, y + 1, c, 0);
    glyph(rgba, w, h, x, y, c, 255);
}

/* the message to show now: none in a take (cheats.h, Hide HUD; the camera path). In a free flight they show: they answer
 * the keys pressed */
static const char *message(void) {
    int take = port_cinematic_playing() || (port_cheat_hud_hidden() && !port_cinematic_flying());

    return take ? NULL : port_state_osd_text();
}

/* the mods' texts: one line each, inside the message's margins */
static void draw_texts(unsigned char *rgba, int w, int h) {
    int count, i, at;
    const PortScreenText *texts = port_screen_texts_shown(port_vblank_count, &count);

    for (i = 0; i < count; i++) {
        int length = (int)strlen(texts[i].text);
        int x = 4 + (w - 8 - length * 6) * texts[i].across / PORT_SCREEN_TEXT_WHOLE;
        int y = 6 + (h - 12 - 8) * texts[i].down / PORT_SCREEN_TEXT_WHOLE;

        for (at = 0; at < length; at++) {
            letter(rgba, w, h, x + at * 6, y, texts[i].text[at]);
        }
    }
}

int port_osd_wanted(void) {
    int count;

    port_screen_texts_shown(port_vblank_count, &count);
    return count > 0 || message() != NULL || port_osd_has_pictures();
}

int port_osd_has_pictures(void) {
    return port_screen_texts_in_view(port_vblank_count) && port_screen_pictures_count() > 0;
}

void port_osd_draw(unsigned char *rgba, int w, int h) {
    if (port_osd_has_pictures()) {
        port_screen_pictures_draw(rgba, w, h);
    }
    port_osd_draw_texts(rgba, w, h);
}

void port_osd_draw_texts(unsigned char *rgba, int w, int h) {
    const char *text = message();
    int per_line = (w - 8) / 6;
    int lines, line, len;

    draw_texts(rgba, w, h);
    if (text == NULL || per_line < 8) {
        return;
    }
    len = (int)strlen(text);
    lines = (len + per_line - 1) / per_line;
    if (lines > 4) {
        lines = 4;
    }
    for (line = 0; line < lines; line++) {
        int i, y = 6 + line * 9;

        for (i = 0; i < per_line && line * per_line + i < len; i++) {
            char c = text[line * per_line + i];
            int x = 4 + i * 6;

            letter(rgba, w, h, x, y, c);
        }
    }
}
