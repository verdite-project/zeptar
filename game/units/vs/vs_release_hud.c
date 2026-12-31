/*
 * A fight's words with a disc of another release (docs/DISCS.md): the banners made of one picture's words
 * (hud_draw_banner) and the fighters' names over the gauges. The game draws its own, then the quads it made are given
 * the places the Japanese program has for them. Compiled into VS.EXE. Main thread.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/core/data.h>
#include <versus/menu/menu.h>
#include <versus/ui/ui.h>

#include <port/disc_release.h>

/* the game's own (src/versus/ui/round_hud.c), which the port stands in front of */
void st_hud_draw_banner(int kind, int level);
void st_hud_draw_fighter_names(int bright);
int st_round_draw_opening(int frame);

/* a name's letters on the Japanese disc: 14 x 13 cells, 18 to a row, drawn 8 wide */
#define CELL_WIDTH 14
#define CELL_HEIGHT 13
#define CELLS_ACROSS 18
#define LETTER_WIDTH 8
#define NAMES_TOP 30
#define FIRST_LEFT 20
#define SECOND_RIGHT 300 /* the second fighter's name ends here */

#define NAMES_PAGE GetTPage(0, 1, 640, 0)
#define NAMES_CLUT GetClut(640, 480)

#define FIRST_WORD_BANNER 9

static int japanese(void) {
    return port_disc_release()->language == PORT_LANGUAGE_JAPANESE;
}

void hud_draw_banner(int kind, int level) {
    /* the words' banners, from kind 9 on: left and right on the screen and in the picture; 16 lines high but the last */
    static const struct {
        s16 x0, y0, x1, y1;
        u8 u0, v0, u1, v1;
    } banners[] = {
        { 160, 100, 287, 115, 128, 32, 255, 47 }, /* checking */
        { 24, 100, 71, 115, 0, 0, 47, 15 },       /* the correct */
        { 32, 100, 159, 115, 48, 0, 175, 15 },    /* memory card */
        { 120, 90, 199, 105, 176, 0, 255, 15 },   /* PAUSE */
        { 200, 100, 295, 115, 0, 16, 95, 31 },    /* insert it */
        { 96, 130, 223, 145, 96, 16, 223, 31 },   /* saving data */
        { 160, 100, 287, 115, 0, 32, 127, 47 },   /* do not remove it */
        { 72, 100, 199, 115, 48, 0, 175, 15 },    /* memory card, after "the correct" */
        { 110, 130, 209, 146, 0, 200, 99, 216 },  /* CONTINUE */
        { 110, 155, 209, 171, 0, 218, 99, 234 },  /* EXIT */
        { 32, 100, 159, 115, 48, 0, 175, 15 },    /* memory card, before "checking": kind 11 in the Japanese program */
    };
    POLY_FT4 *p = (POLY_FT4 *)vs_gfx_state.packet->cur;
    int word = kind - FIRST_WORD_BANNER;

    st_hud_draw_banner(kind, level);
    if (!japanese() || word < 0 || word >= (int)(sizeof banners / sizeof banners[0])) {
        return;
    }
    setXY4(p, banners[word].x0, banners[word].y0, banners[word].x1, banners[word].y0, banners[word].x0, banners[word].y1,
        banners[word].x1, banners[word].y1);
    setUV4(p, banners[word].u0, banners[word].v0, banners[word].u1, banners[word].v0, banners[word].u0, banners[word].v1,
        banners[word].u1, banners[word].v1);
}

static int name_length(const u16 *name) {
    int n = 0;

    while (name[n] != 0xffff && name[n] > 1) {
        n++;
    }
    return n;
}

/* the next of the names' quads in [at, end), or 0 */
static POLY_FT4 *next_letter(u_long **at, const u_long *end) {
    while (*at < end) {
        POLY_FT4 *p = (POLY_FT4 *)*at;

        *at += getlen(p) + 1;
        if (getcode(p) == 46 && p->tpage == NAMES_PAGE && p->clut == NAMES_CLUT) {
            return p;
        }
    }
    return 0;
}

/* gives the names' quads made from `at` on, one for each letter in the names' order, the Japanese font's cells */
static void lay_names(u_long *at) {
    const u_long *end = vs_gfx_state.packet->cur;
    int n, i;

    for (n = 0; n < 2; n++) {
        const u16 *name = VS_ITEM_NAME(lineups[n].slot[round_index]);
        int length = name_length(name), left = n == 0 ? FIRST_LEFT : SECOND_RIGHT - length * LETTER_WIDTH;

        for (i = 0; i < length; i++) {
            POLY_FT4 *p = next_letter(&at, end);
            int cell = name[i] - 2, x = left + i * LETTER_WIDTH;
            int u = cell % CELLS_ACROSS * CELL_WIDTH, v = cell / CELLS_ACROSS * CELL_HEIGHT;

            if (p == 0) {
                return;
            }
            setXY4(p, x, NAMES_TOP, x + LETTER_WIDTH, NAMES_TOP, x, NAMES_TOP + CELL_HEIGHT, x + LETTER_WIDTH,
                NAMES_TOP + CELL_HEIGHT);
            setUV4(p, u, v, u + CELL_WIDTH, v, u, v + CELL_HEIGHT, u + CELL_WIDTH, v + CELL_HEIGHT);
        }
    }
}

void hud_draw_fighter_names(int bright) {
    u_long *first = vs_gfx_state.packet->cur;

    st_hud_draw_fighter_names(bright);
    if (japanese()) {
        lay_names(first);
    }
}

/* the round's opening draws the names itself, by the game's own function in its own source */
int round_draw_opening(int frame) {
    u_long *first = vs_gfx_state.packet->cur;
    int over = st_round_draw_opening(frame);

    if (japanese()) {
        lay_names(first);
    }
    return over;
}
