/* A disc of another release: VS.EXE's side of its menus' letters (game/release_text.h) */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/cd/archives.h>
#include <versus/cd/cd.h>
#include <versus/core/data.h>
#include <versus/menu/menu.h>
#include <versus/ui/ui.h>

#include <port/disc_release.h>

#include "../../release_text.h"

/* the game's own (src/versus/ui/cell_grid.c, src/versus/menu/creature_book_entry.c), which the port stands in front of */
void st_ui_draw_cell_grid(DVECTOR *pos, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int arg4);
void st_menu_creature_book_draw_entry(int player);

int st_cd_read_member(int archive, int member, u_long *buf); /* (src/versus/cd/cd_read.c) */

static int shown_kind; /* the creature whose page is drawn */

ReleasePage release_page(void) {
    ReleasePage page;

    page.packet = vs_gfx_state.packet;
    page.ot = vs_gfx_state.ot_cur;
    page.font = VS_MENU_SCRATCH->font_mode == MENU_FONT_LOW_RES ? PORT_FONT_PAGE : PORT_FONT_WIDE;
    page.second_clut_y = 496;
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
        { PORT_FONT_WIDE, 0, 7, 59, 94, RELEASE_LEFT, 64, 0 },
        /* what the setup page says in a box (menu_vs_setup_draw_notice) */
        { PORT_FONT_WIDE, 21, 12, 128, 128, RELEASE_LEFT, 108, -1 },
        /* the creature's kind (menu_creature_book_draw_entry): up to the figures' right edge */
        { PORT_FONT_WIDE, 150, 17, 400, 606, RELEASE_RIGHT, 606, 0 },
        /* the question where an item moves to (menu_draw_button_prompt) */
        { PORT_FONT_WIDE, 216, 1, 188, 188, RELEASE_LEFT, 148, 5 },
    };

    *count = (int)(sizeof places / sizeof places[0]);
    return places;
}

const u16 *release_message(int index) {
    return VS_MESSAGE(index);
}

int release_creature_height(void) {
    return VS_MENU_SCRATCH->state.creature_select.entries[shown_kind].height;
}

void menu_creature_book_draw_entry(int player) {
    const VsMenuScratch *sp = VS_MENU_SCRATCH;

    /* as the page itself finds it: a slot of the team, or the grid under the cursor */
    shown_kind = sp->cursor < 0 ? lineups[player].slot[-sp->cursor - 1]
                                : sp->state.creature_select.kinds[sp->scroll * 4 + sp->cursor];
    st_menu_creature_book_draw_entry(player);
}

void ui_draw_cell_grid(DVECTOR *pos, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int arg4) {
    st_ui_draw_cell_grid(pos, tex, clut, color, arg4);
    release_lay_word_grid(pos->vx, pos->vy, arg4 & 0xffff);
}
