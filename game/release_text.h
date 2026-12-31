/*
 * The menus' letters with a disc of another release than the program's (docs/DISCS.md): the port stands in front of
 * the game's ui_draw_glyph, ui_draw_text, ui_draw_number(_fixed), ui_draw_image (the pages' titles),
 * ui_draw_rect_outline (the cursors) and ui_draw_panel (a question's box) (CMakeLists.txt), in ST.EXE and in VS.EXE
 * alike: game/release_text.c is compiled into both, and what differs between the two is the program's own functions
 * below, which each has (st_release.c, units/vs/vs_release.c).
 * With the North American disc every call goes to the game's own function as it is. Main thread.
 */
#ifndef ST_RELEASE_TEXT_FRONT_H
#define ST_RELEASE_TEXT_FRONT_H

#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <game/gfx/gfx.h>
#include <game/menu/menu.h>
#include <port/release_text.h>

/* Where a menu draws now */
typedef struct {
    StPacketBuffer *packet;
    u_long *ot;
    PortFont font;
    s16 second_clut_y; /* the second font picture's colours (CVECTOR cd 0x80) */
    int screen; /* the program's number of the page it draws (ReleaseMove; PORT_MENU_CARD: the memory card's), or 0 */
} ReleasePage;

/* A message the program places by the width of its own words, and where the release's go instead */
typedef enum { RELEASE_LEFT, RELEASE_CENTRE, RELEASE_RIGHT } ReleaseEdge;
typedef struct {
    PortFont font;
    u16 first, count; /* messages of the program's table */
    s16 from_x, to_x; /* only where the program draws them at these x */
    ReleaseEdge edge;
    s16 at; /* the edge's x on the screen */
    s16 down; /* how much lower they go */
    /* what the release's page has beside them and the program's does not; `y`: the program's, NULL: nothing */
    void (*also)(int y, CVECTOR *color);
} ReleasePlace;

/* What the program draws at a place of a page that the release's own program has elsewhere: words without a message
 * of their own (an item's name), a number, a sign between two, a picture, a cursor's outline */
typedef enum { RELEASE_WORDS, RELEASE_NUMBER, RELEASE_SIGN, RELEASE_PICTURE, RELEASE_OUTLINE } ReleaseThing;
#define RELEASE_NOWHERE (-0x8000) /* `to_x`: not drawn */
typedef struct {
    int screen; /* 0: every page */
    ReleaseThing thing;
    s16 x, first_y, last_y; /* where the program draws it: one of a column, or first_y alone */
    s16 to_x, down;
    s16 w, h; /* an outline's size, 0: the program's */
} ReleaseMove;

/* An item's fourteen attributes in columns of four, where the program draws them (port_attribute_place) */
typedef struct {
    int screen;
    s16 x, across, number_x; /* the first column's names, from one column to the next, the numbers from the names */
    s16 to_x;
} ReleaseColumns;

/* the program's own */
ReleasePage release_page(void);
const ReleasePlace *release_places(int *count);
const ReleaseMove *release_moves(int *count);
const ReleaseColumns *release_columns(int *count);
const u16 *release_message(int index);
/* the items found of the save in a row of the memory card's list, 0 on */
int release_card_items(int row);
/* the frame of the memory card's pages, as the Japanese program has it */
void release_draw_card_frame(int x, int y, int w, int h);

/* the memory card's pages, alike in both programs (game/release_card.c) */
const ReleasePlace *release_card_places(int *count);
const ReleaseMove *release_card_moves(int *count);

/* A figure in tenths as it is: the whole of it with room for `digits`, the point and the tenth, a letter apart. (A
 * number drawn after a point's sign is taken for the program's pounds.) */
void release_draw_tenths(int tenths, int digits, int x, int y, CVECTOR *color);

/* A creature's figures on the Japanese page of the book, one page where the program has two (game/release_book.c):
 * labels, figures, abilities and attributes, in `words` and `numbers` colours */
void release_draw_book_figures(const CreatureBookEntry *entry, CVECTOR *words, CVECTOR *numbers);

/* The grid of words the game has just drawn (ui_draw_cell_grid) laid out as this release's picture is: `rows` of it
 * from (x, y). Nothing where the picture is the program's */
void release_lay_word_grid(int x, int y, int rows);
/* where the Japanese program has an item's words, and a creature's */
#define RELEASE_ITEM_WORDS_X 14
#define RELEASE_ITEM_WORDS_Y 155
#define RELEASE_ITEM_WORDS_ROWS 4
#define RELEASE_BOOK_WORDS_X 32
#define RELEASE_BOOK_WORDS_Y 150
#define RELEASE_BOOK_WORDS_ROWS 5

#endif
