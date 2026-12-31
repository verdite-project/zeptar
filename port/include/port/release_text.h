/*
 * How the letters of a release's fonts stand in their pictures and on the screen (port/menu/release_text.c;
 * docs/DISCS.md). STAT.T's five members have a font picture each, 256 texels wide: narrow cells first, then wide ones.
 * The 320-wide pages' font is the same grid in every release; the 640x240 screens' is not: the Japanese cells are
 * larger. Pure: no state, no disc. Safe to include from game code.
 */
#ifndef PORT_RELEASE_TEXT_H
#define PORT_RELEASE_TEXT_H

#include <port/disc_release.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PORT_FONT_PAGE, PORT_FONT_WIDE } PortFont; /* the 320-wide pages', the 640x240 screens' */

/* a letter's cell in the picture, and how large it is drawn */
typedef struct {
    unsigned char u, v, w, h;
    unsigned char drawn_w, drawn_h;
} PortFontCell;

/* The cell of glyph `code`; one outside the picture is empty (all 0) */
PortFontCell port_font_cell(PortLanguage language, PortFont font, unsigned int code);
/* The first code of a wide cell */
unsigned int port_font_first_wide(PortFont font);
/* From one line to the next */
int port_font_line(PortLanguage language, PortFont font);

/* A number's letters as ui_draw_number places them (decomp game/ui/text.c) */
#define PORT_NUMBER_LETTERS 17
typedef struct {
    unsigned short code;
    short x; /* from the number's own, a sign is left of it */
} PortNumberLetter;
/* `number`: the game's word (game/ui/ui_number.h: the value, the digits it has room for, whether a plus is shown);
 * `zero`: the font's glyph of 0; `step`: from one digit to the next. Returns how many letters */
int port_number_letters(unsigned int number, unsigned int zero, int step, PortNumberLetter out[PORT_NUMBER_LETTERS]);

/* The North American program shows weights in pounds, in whole tenths (tenths of a kilogram * 1000 / 454); the other
 * releases' words are for kilograms: the tenths of a kilogram that gave `pound_tenths` */
int port_kilogram_tenths(int pound_tenths);
/* The tenths a weight of the game's (tenths of a kilogram) is shown with on the disc's menus */
int port_shown_weight_tenths(PortLanguage language, int kilogram_tenths);

/* An item's fourteen attributes on the arrange pages stand in columns of four, 15 lines apart; the Japanese program
 * leaves the second and the last column's first line empty. `x`: from the first column on (the names', or the
 * numbers'), `y`: on the screen, `across`: from the program's column to its next. Where the Japanese has the name:
 * `*out_x` from its first column, `*out_y` on the screen. 0: not one of them */
int port_attribute_place(int x, int y, int across, int *out_x, int *out_y);

/* The words of an item or a creature are a picture, cut into a grid of cells of their own size (ui_draw_cell_grid):
 * a release's, where it is not the program's 25 by 5. `w` by `h` in the picture, `drawn_w` by `h` on the screen */
typedef struct {
    unsigned char columns, w, h, drawn_w, across, down; /* across, down: from one cell to the next on the screen */
} PortWordGrid;
/* NULL: the program's own */
const PortWordGrid *port_word_grid(PortLanguage language);

/* The pages' titles are words cut from the menus' picture ("USE", "ITEM"), which has other words at other places in
 * each release. `x`, `y`: the word's place in video memory (x in halfwords), `w` wide */
#define PORT_TITLE_PARTS 2
typedef struct {
    short x, y, w;
    short across; /* on the screen, from where the program draws the word */
} PortTitlePart;
/* The two buttons the question where an item moves to shows, in the menus' pictures: where each is, and its colours' line */
typedef struct {
    short x, y, clut_y;
} PortButtonPicture;
/* The one to draw for the program's at (x, y): the other one when the button that confirms is not the one the release's
 * program has there (Circle on the Japanese disc, Cross on the North American). 0: not one of the two */
int port_button_picture(PortLanguage language, int circle_confirms, int x, int y, PortButtonPicture *out);
/* What to draw for the program's word at (x, y): how many of `parts` (0: nothing, the word before it has said it), or
 * -1: the program's own */
int port_title_parts(PortLanguage language, int x, int y, PortTitlePart parts[PORT_TITLE_PARTS]);

#ifdef __cplusplus
}
#endif

#endif
