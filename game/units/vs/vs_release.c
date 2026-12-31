/* A disc of another release: VS.EXE's side of its menus' letters (game/release_text.h) */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/cd/archives.h>
#include <versus/cd/cd.h>
#include <versus/core/data.h>
#include <versus/core/pad.h>
#include <versus/menu/menu.h>
#include <versus/ui/ui.h>

#include <port/controls.h>
#include <port/disc_release.h>

#include "../../release_text.h"

/* the game's own (src/versus/ui/cell_grid.c, src/versus/menu/creature_book_entry.c), which the port stands in front of */
void st_ui_draw_cell_grid(DVECTOR *pos, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int arg4);
void st_menu_creature_book_draw_entry(int player);
void st_ui_draw_panel(int x, int y, int w, int h); /* (game/release_text.c) */

int st_cd_read_member(int archive, int member, u_long *buf); /* (src/versus/cd/cd_read.c) */

ReleasePage release_page(void) {
    ReleasePage page;

    page.packet = vs_gfx_state.packet;
    page.ot = vs_gfx_state.ot_cur;
    page.font = VS_MENU_SCRATCH->font_mode == MENU_FONT_LOW_RES ? PORT_FONT_PAGE : PORT_FONT_WIDE;
    page.second_clut_y = 496;
    page.screen = page.font == PORT_FONT_PAGE ? PORT_MENU_CARD : 0; /* (the only pages with this font) */
    return page;
}

/* the setup page's messages: the Japanese disc's STAT.T has an unfinished table where the North American one has them */
int cd_read_member(int archive, int member, u_long *buf) {
    enum { SETUP_MESSAGES = 8, JAPANESE_SETUP_MESSAGES = 15 };

    if (port_disc_release()->language == PORT_LANGUAGE_JAPANESE && archive == VS_ARCHIVE_STAT && member == SETUP_MESSAGES) {
        return st_cd_read_member(VS_ARCHIVE_VS_ETC, JAPANESE_SETUP_MESSAGES, buf);
    }
    return st_cd_read_member(archive, member, buf);
}

const ReleasePlace *release_places(int *count) {
    static const ReleasePlace places[] = {
        /* the setup page's lines: under one another, as the Japanese program has them */
        { PORT_FONT_WIDE, 0, 7, 59, 94, RELEASE_LEFT, 64, 0, NULL },
        /* what the setup page says in a box (menu_vs_setup_draw_notice, _no_item_notice) */
        { PORT_FONT_WIDE, 21, 12, 128, 128, RELEASE_LEFT, 108, -1, NULL },
        { PORT_FONT_WIDE, 21, 12, 108, 108, RELEASE_LEFT, 108, -1, NULL },
        /* the title over the team (menu_creature_select_draw_grid) */
        { PORT_FONT_WIDE, 180, 1, 44, 44, RELEASE_LEFT, 51, -1, NULL },
        /* the question where an item moves to (menu_draw_button_prompt) */
        { PORT_FONT_WIDE, 216, 1, 188, 188, RELEASE_LEFT, 148, 5, NULL },
        /* "no item" in the list of a match's prizes */
        { PORT_FONT_WIDE, 500, 1, 89, 89, RELEASE_LEFT, 50, -2, NULL },
    };

    *count = (int)(sizeof places / sizeof places[0]);
    return places;
}

const u16 *release_message(int index) {
    return VS_MESSAGE(index);
}

int release_card_items(int row) {
    const VsMenuScratch *sp = VS_MENU_SCRATCH;
    const int file = sp->first_row + row;

    return file >= 0 && file < (int)(sizeof sp->card->files / sizeof sp->card->files[0]) ? sp->card->files[file].items_found
                                                                                          : 0;
}

/* (the window over it is card_screen_draw's own, in both releases) */
void release_draw_card_frame(int x, int y, int w, int h) {
    st_ui_draw_panel(x, y, w, h);
}

const ReleaseMove *release_moves(int *count) {
    static const ReleaseMove moves[] = {
        /* the teams' page: the creature's name and the rows' numbers (menu_creature_select_draw_grid) */
        { 0, RELEASE_WORDS, 428, 21, 0, 428, -1, 0, 0 },
        { 0, RELEASE_NUMBER, 110, 85, 197, 107, -2, 0, 0 },
        /* the prizes' list (menu_item_request_draw_list): the cursor and the names, and the weight of the one shown (.._draw_details) */
        { 0, RELEASE_OUTLINE, 48, 35, 211, 48, -1, 0, 0 },
        { 0, RELEASE_WORDS, 50, 37, 197, 50, -2, 0, 0 },
        { 0, RELEASE_SIGN, 451, 210, 0, 450, 1, 0, 0 },
        { 0, RELEASE_NUMBER, 457, 210, 0, 458, 0, 0, 0 },
    };

    *count = (int)(sizeof moves / sizeof moves[0]);
    return moves;
}

const ReleaseColumns *release_columns(int *count) {
    static const ReleaseColumns columns[] = { { 0, 342, 70, 42, 342 } }; /* menu_item_request_draw_details */

    *count = (int)(sizeof columns / sizeof columns[0]);
    return columns;
}

/* a creature's page, one where the program has two to turn, as ST.EXE's (game/st_release_pages.c) */
static void draw_japanese_book_entry(int player) {
    VsMenuScratch *sp = VS_MENU_SCRATCH;
    VsPad *other = &vs_pad_state.pads[player ? 0 : 1];
    DVECTOR tex = { 960, 446 }, clut = { 560, 497 };
    DVECTOR words = { RELEASE_BOOK_WORDS_X, RELEASE_BOOK_WORDS_Y };
    /* a slot of the team, or the grid under the cursor */
    const int kind = sp->cursor < 0 ? lineups[player].slot[-sp->cursor - 1]
                                    : sp->state.creature_select.kinds[sp->scroll * 4 + sp->cursor];

    other->pressed = 0;
    other->pressed_repeat = 0;
    other->held = 0;
    ui_add_draw_mode(1, 0, 0);
    sp->style[0].cd |= 0x80; /* (the names' own font) */
    ui_draw_text(VS_ITEM_NAME(kind), 32, 16, &sp->style[0]);
    sp->style[0].cd &= 0x7f;
    ui_draw_cell_grid(&words, &tex, &clut, &sp->style[0], 0xf0005);
    release_draw_book_figures(&sp->state.creature_select.entries[kind], &sp->style[0], &sp->style[3]);
    setRECT(&sp->image_rect, 55, 32, 230, 115);
    ui_draw_rect_outline(&sp->image_rect, &sp->style[0], 513, 1);
    ui_add_draw_mode(0, 0, 0);
    ui_draw_image(&sp->image_rect, &sp->state.creature_select.pos[15], NULL, NULL, 16);
    ui_draw_panel(24, 12, 292, 216);
    ui_draw_panel(324, 12, 292, 216);
}

void menu_creature_book_draw_entry(int player) {
    if (port_disc_release()->language == PORT_LANGUAGE_JAPANESE) {
        draw_japanese_book_entry(player);
        return;
    }
    st_menu_creature_book_draw_entry(player);
}

void ui_draw_cell_grid(DVECTOR *pos, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int arg4) {
    st_ui_draw_cell_grid(pos, tex, clut, color, arg4);
    release_lay_word_grid(pos->vx, pos->vy, arg4 & 0xffff);
}
