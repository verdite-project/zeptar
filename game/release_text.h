/*
 * The menus' letters with a disc of another release than the program's (docs/DISCS.md): the port stands in front of
 * the game's ui_draw_glyph, ui_draw_text, ui_draw_number(_fixed), ui_draw_image (the pages' titles) and
 * ui_draw_panel (a question's box) (CMakeLists.txt, "Functions the port stands in front of"), in ST.EXE and in VS.EXE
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
#include <port/release_text.h>

/* Where a menu draws now */
typedef struct {
    StPacketBuffer *packet;
    u_long *ot;
    PortFont font;
    s16 second_clut_y; /* the second font picture's colours (CVECTOR cd 0x80) */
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
} ReleasePlace;

/* the program's own */
ReleasePage release_page(void);
const ReleasePlace *release_places(int *count);
const u16 *release_message(int index);
/* the height of the creature whose page is drawn, in millimetres */
int release_creature_height(void);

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
