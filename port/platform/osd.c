/*
 * The on-screen line (port/platform/osd.h): the save states' and quick saves' messages ("State
 * saved: slot 1") and the mods' texts, drawn into the picture before it is shown, at the display's own
 * resolution, as the game would write them on its 320 x 240 screen: in its menu font (read from the player's disc,
 * st_names_font_glyph) with a shadow, a pixel of the font to a pixel of the HUD. A character that font does not have,
 * and everything when the disc's font cannot be read, is drawn in a 5x7 font of the port's own.
 *
 * A message is one centred line in the free rows over the HP and MP gauges (which begin at y 16). One too wide to
 * leave the FPS counter alone at the right is broken at its spaces into lines under the gauges, clear of both.
 */
#include "osd.h"

#include <string.h>

#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/line_breaks.h>
#include <port/names.h>
#include <port/ui_text.h>
#include <port/utf8.h>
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

static void put(unsigned char *rgba, int w, int h, int x, int y, int r, int g, int b) {
    if (x >= 0 && y >= 0 && x < w && y < h) {
        unsigned char *p = rgba + ((size_t)y * w + x) * 4;

        p[0] = (unsigned char)r;
        p[1] = (unsigned char)g;
        p[2] = (unsigned char)b;
    }
}

/* ---- The font: 12 x 12 cells, the capitals in their rows 2 .. 10 ------------------------------------------- */
#define CELL 12
#define FIRST ' '
#define CHARS 95
#define SPACE_W 6

typedef struct {
    unsigned short ink[CELL * CELL]; /* 15-bit colour, 0 none */
    signed char w;                   /* how far the next one is; 0: not read yet */
} Glyph;

static Glyph glyphs[CHARS];
/* the Japanese disc's kana and kanji, as they are first drawn */
#define MESSAGE_ROOM 512
#define WIDE_KEPT ST_NAMES_MOST_PAST_ASCII
static struct {
    unsigned int character;
    Glyph glyph;
} wide_glyphs[WIDE_KEPT];
static int wide_count;

/* the character drawn for c: small letters as capitals, as the game writes everything */
static int drawn(unsigned int c) {
    if (c >= 'a' && c <= 'z') {
        return (int)c - 'a' + 'A';
    }
    return c < ' ' || c > '~' ? '?' : (int)c;
}

/* the disc's glyph into `g`; 0 when its font has none */
static int read_glyph(unsigned int character, Glyph *g) {
    unsigned short px[ST_NAMES_PAGE_GLYPH_SIDE * ST_NAMES_PAGE_GLYPH_SIDE];
    int w = 0, h = 0, x, y;

    if (st_names_font_glyph(0, character, px, &w, &h) != 0 || w <= 0 || w > CELL || h <= 0 || h > CELL) {
        return 0;
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            g->ink[y * CELL + x] = px[y * w + x];
        }
    }
    g->w = (signed char)w;
    return 1;
}

/* NULL: not in the disc's font */
static const Glyph *wide_glyph_of(unsigned int character) {
    int i;

    for (i = 0; i < wide_count; i++) {
        if (wide_glyphs[i].character == character) {
            return &wide_glyphs[i].glyph;
        }
    }
    if (wide_count == WIDE_KEPT || !read_glyph(character, &wide_glyphs[wide_count].glyph)) {
        return NULL;
    }
    wide_glyphs[wide_count].character = character;
    return &wide_glyphs[wide_count++].glyph;
}

static const Glyph *glyph_of(unsigned int c) {
    const Glyph *wide = c > '~' ? wide_glyph_of(c) : NULL;
    int k = drawn(c), x, y;
    Glyph *g = &glyphs[k - FIRST];

    if (wide != NULL) {
        return wide;
    }

    if (g->w != 0) {
        return g;
    }
    g->w = SPACE_W;
    if (k == ' ') {
        return g;
    }
    if (read_glyph((unsigned int)k, g)) {
        return g;
    }
    if (k > 'Z') {
        k = '?';
    }
    for (y = 0; y < 7; y++) {
        for (x = 0; x < 5; x++) {
            if (font[k - ' '][y] & (16 >> x)) {
                g->ink[(y + 3) * CELL + x] = 0x7fff;
            }
        }
    }
    return g;
}

static int width_of(const char *s, int length) {
    int i, bytes, w = 0;

    for (i = 0; i < length; i += bytes) {
        w += glyph_of(port_utf8_character(s + i, (unsigned int)(length - i), &bytes))->w;
    }
    return w;
}

/* a line with its cells' top left at x, y, `scale` pixels a pixel of the font, over its black shadow */
static void line_at(unsigned char *rgba, int w, int h, int x, int y, int scale, const char *s, int length) {
    int pass, i, at, gx, gy, k, bytes;

    for (pass = 0; pass < 2; pass++) {
        int off = pass == 0 ? scale : 0;

        for (i = 0, at = x; i < length; i += bytes) {
            const Glyph *g = glyph_of(port_utf8_character(s + i, (unsigned int)(length - i), &bytes));

            for (gy = 0; gy < CELL; gy++) {
                for (gx = 0; gx < CELL; gx++) {
                    unsigned int c = g->ink[gy * CELL + gx];

                    if (c == 0) {
                        continue;
                    }
                    /* (the menus' ink is a pale grey-green; white is the 5x7 font's) */
                    for (k = 0; k < scale * scale; k++) {
                        put(rgba, w, h, at + gx * scale + k % scale + off, y + gy * scale + k / scale + off,
                            pass == 0 ? 0 : (int)(c & 31) * 255 / 31, pass == 0 ? 0 : (int)(c >> 5 & 31) * 255 / 31,
                            pass == 0 ? 0 : (int)(c >> 10 & 31) * 255 / 31);
                    }
                }
            }
            at += g->w * scale;
        }
    }
}

/* the display's pixels a pixel of the game's 320 x 240 screen (its menus' displays are up to 640 x 480) */
static int scale_of(int w, int h) {
    int s = w / 320 < h / 240 ? w / 320 : h / 240;

    return s < 1 ? 1 : s;
}

/* the message to show now, in the menus' language (docs/F1_MENU.md, "Languages"): none in a take (cheats.h, Hide HUD; the camera path). In a free flight they show: they answer
 * the keys pressed */
static const char *message(void) {
    int take = port_cinematic_playing() || (port_cheat_hud_hidden() && !port_cinematic_flying());

    static char shown[MESSAGE_ROOM];
    const char *english = take ? NULL : port_state_osd_text();

    return english != NULL ? port_ui_text(shown, sizeof shown, english) : NULL;
}

/* the mods' texts: one line each, inside the message's margins */
static void draw_texts(unsigned char *rgba, int w, int h) {
    int count, i, s = scale_of(w, h);
    const PortScreenText *texts = port_screen_texts_shown(port_vblank_count, &count);

    for (i = 0; i < count; i++) {
        int length = (int)strlen(texts[i].text);
        int x = 4 * s + (w - 8 * s - width_of(texts[i].text, length) * s) * texts[i].across / PORT_SCREEN_TEXT_WHOLE;
        int y = 3 * s + (h - 6 * s - CELL * s) * texts[i].down / PORT_SCREEN_TEXT_WHOLE;

        line_at(rgba, w, h, x, y, s, texts[i].text, length);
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

static void (*draw_menu)(unsigned char *rgba, int w, int h);

void port_osd_set_menu(void (*draw)(unsigned char *rgba, int w, int h)) {
    draw_menu = draw;
}

void port_osd_draw(unsigned char *rgba, int w, int h) {
    if (port_osd_has_pictures()) {
        port_screen_pictures_draw(rgba, w, h);
    }
    port_osd_draw_texts(rgba, w, h);
    if (draw_menu != NULL) {
        draw_menu(rgba, w, h);
    }
}

/* a message's place, in pixels of the 320 x 240 screen */
#define TOP_Y 3      /* over the gauges */
#define TOP_W 216    /* a line this wide leaves the FPS counter's place free */
#define UNDER_Y 46   /* under them (they end at 42) */
#define UNDER_W 294  /* the gauges' outer edges: x 13 .. 307 */
#define LINE_H 13
#define LINES 4

/* how many bytes of s make a line no wider than `most`: up to the last place in it a line may end (a space, or
 * port/line_breaks.h's), or as many letters as fit */
static int line_length(const char *s, int most) {
    const int all = (int)strlen(s);
    unsigned int before = 0;
    int i, bytes, space = 0;

    for (i = 0; i < all; i += bytes) {
        const unsigned int c = port_utf8_character(s + i, (unsigned int)(all - i), &bytes);

        if (width_of(s, i + bytes) > most) {
            break;
        }
        space = c == ' ' || (before != 0 && port_line_may_break(before, c)) ? i : space;
        before = c;
    }
    return s[i] == 0 || s[i] == ' ' || space == 0 ? i : space;
}

void port_osd_draw_texts(unsigned char *rgba, int w, int h) {
    const char *text = message();
    int s = scale_of(w, h), line, length, y = TOP_Y, most = TOP_W;

    draw_texts(rgba, w, h);
    if (text == NULL) {
        return;
    }
    if (width_of(text, (int)strlen(text)) > most) {
        y = UNDER_Y;
        most = UNDER_W;
    }
    for (line = 0; line < LINES && *text != 0; line++) {
        length = line_length(text, most);
        if (length == 0) {
            break;
        }
        line_at(rgba, w, h, (w - width_of(text, length) * s) / 2, y * s, s, text, length);
        text += length;
        while (*text == ' ') {
            text++;
        }
        y += LINE_H;
    }
}
