/* A disc of another release: ST.EXE's side (game/st_release.h, game/release_text.h) */
#include "st_release.h"

#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <kf/lib/memory_layout.h>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/menu/menu.h>
#include <game/player/player_ids.h>
#include <game/sound/xa.h>
#include <game/ui/text.h>
#include <port/controls.h>
#include <port/disc_release.h>
#include <port/host.h>
#include <port/voice_disc.h>

#include "release_text.h"

void st_ui_draw_text(u16 *s, u16 x, u16 y, CVECTOR *color); /* the game's own (game/release_text.c) */

extern int prg_end_staff_page_frames[][2]; /* END.EXE's (decomp src/frontend/ending/main.c) */

/* pages the Japanese program has beside one another, which the program draws at the same place (st_release_pages.c) */
static int part;

void st_release_draw_part(int which) {
    part = which;
}

ReleasePage release_page(void) {
    ReleasePage page;

    page.packet = world_state.packet;
    page.ot = world_state.ot_cur;
    page.font = MENU_SCRATCH->font_mode == MENU_FONT_LOW_RES ? PORT_FONT_PAGE : PORT_FONT_WIDE;
    page.second_clut_y = 497;
    page.screen = part != ST_RELEASE_WHOLE ? part : port_controls_menu_screen();
    return page;
}

/* ---- Words with a message of their own ---- */

/* the pause menu: the Japanese program names every condition there is, each at its own place */
static void draw_other_conditions(int y, CVECTOR *color) {
    static const struct {
        int flags, message;
        s16 x;
    } conditions[] = {
        { STATUS_POISON, MSG_STATUS_POISON, 78 }, { STATUS_PARALYZE, MSG_STATUS_PARALYZE, 92 },
        { STATUS_DARK, MSG_STATUS_DARK, 106 },    { STATUS_SLOW, MSG_STATUS_SLOW, 120 },
        { STATUS_CURSED, MSG_STATUS_CURSED, 134 },
    };
    unsigned int i;
    int found = 0;

    for (i = 0; i < sizeof conditions / sizeof conditions[0]; i++) {
        if (!(viewer.status_flags & conditions[i].flags)) {
            continue;
        }
        if (found) { /* (the first is the program's) */
            st_ui_draw_text(MESSAGE(conditions[i].message), conditions[i].x, y, color);
        }
        found = 1;
    }
}

const ReleasePlace *release_places(int *count) {
    static const ReleasePlace places[] = {
        /* the pause menu's rows, the options' and the buttons': under one another, as the Japanese program has them */
        { PORT_FONT_PAGE, MSG_PAUSE_ROWS, 8, 172, 319, RELEASE_LEFT, 172, 0, NULL },
        { PORT_FONT_PAGE, MSG_OPTION_LABELS, 6, 32, 100, RELEASE_LEFT, 32, 0, NULL },
        { PORT_FONT_PAGE, MSG_BUTTON_FORWARD, 6, 32, 100, RELEASE_LEFT, 32, 0, NULL },
        { PORT_FONT_PAGE, MSG_BUTTON_LOOK_UP, 6, 168, 240, RELEASE_LEFT, 168, 0, NULL },
        { PORT_FONT_PAGE, MSG_BUTTON_LOOK_UP + 6, 1, 58, 58, RELEASE_LEFT, 48, 0, NULL },
        { PORT_FONT_PAGE, MSG_BUTTON_LOOK_UP + 7, 1, 189, 189, RELEASE_LEFT, 152, 0, NULL },
        { PORT_FONT_PAGE, MSG_ON, 1, 193, 193, RELEASE_LEFT, 176, 0, NULL },
        { PORT_FONT_PAGE, MSG_OFF, 1, 241, 241, RELEASE_LEFT, 224, 0, NULL },
        /* the pause menu's condition and the shield's element */
        { PORT_FONT_PAGE, MSG_STATUS_NORMAL, 1, 106, 106, RELEASE_LEFT, 120, 0, NULL },
        { PORT_FONT_PAGE, MSG_STATUS_POISON, 1, 106, 106, RELEASE_LEFT, 78, 0, draw_other_conditions },
        { PORT_FONT_PAGE, MSG_STATUS_PARALYZE, 1, 93, 93, RELEASE_LEFT, 92, 0, draw_other_conditions },
        { PORT_FONT_PAGE, MSG_STATUS_DARK, 1, 119, 119, RELEASE_LEFT, 106, 0, draw_other_conditions },
        { PORT_FONT_PAGE, MSG_STATUS_SLOW, 1, 119, 119, RELEASE_LEFT, 120, 0, draw_other_conditions },
        { PORT_FONT_PAGE, MSG_STATUS_CURSED, 1, 106, 106, RELEASE_LEFT, 134, 0, NULL },
        { PORT_FONT_PAGE, MSG_ELEMENT_NONE, 12, 105, 119, RELEASE_LEFT, 134, 0, NULL },
        /* yes and no (the memory card's: game/release_card.c) */
        { PORT_FONT_PAGE, MSG_END_GAME_YES, 1, 121, 121, RELEASE_LEFT, 112, 0, NULL },
        { PORT_FONT_PAGE, MSG_END_GAME_NO, 1, 189, 189, RELEASE_LEFT, 190, 0, NULL },
        { PORT_FONT_PAGE, MSG_SAVE_PROMPT, 1, 92, 92, RELEASE_LEFT, 90, 0, NULL },
        { PORT_FONT_PAGE, MSG_SAVE_YES, 1, 127, 127, RELEASE_LEFT, 120, 0, NULL },
        { PORT_FONT_PAGE, MSG_SAVE_NO, 1, 183, 183, RELEASE_LEFT, 186, 0, NULL },
        /* the equipment's weight, durability and a magic's MP */
        { PORT_FONT_PAGE, MSG_EQUIP_WEIGHT, 1, 113, 113, RELEASE_LEFT, 128, -2, NULL },
        { PORT_FONT_PAGE, MSG_DURABILITY, 1, 92, 92, RELEASE_LEFT, 92, 2, NULL },
        { PORT_FONT_PAGE, MSG_WEIGHT, 1, 221, 221, RELEASE_LEFT, 226, 0, NULL },
        { PORT_FONT_PAGE, MSG_MP_USED, 1, 140, 140, RELEASE_LEFT, 28, 2, NULL },
        /* an item's weight on the equip info's page */
        { PORT_FONT_WIDE, MSG_HI_WEIGHT, 1, 188, 188, RELEASE_LEFT, 200, -1, NULL },
        /* the question where an item moves to (menu_draw_button_prompt) */
        { PORT_FONT_WIDE, MSG_HI_MOVE_PROMPT, 1, 188, 188, RELEASE_LEFT, 148, 5, NULL },
    };

    *count = (int)(sizeof places / sizeof places[0]);
    return places;
}

/* ---- What has only its place ---- */

const ReleaseMove *release_moves(int *count) {
    static const ReleaseMove moves[] = {
        /* a Soul Pod's attributes, and its title, which the Japanese page has not */
        { PORT_MENU_SOUL_POD, RELEASE_WORDS, 46, 68, 188, 60, -8, 0, 0 },
        { PORT_MENU_SOUL_POD, RELEASE_WORDS, 170, 68, 188, 190, -8, 0, 0 },
        { PORT_MENU_SOUL_POD, RELEASE_NUMBER, 108, 68, 188, 80, -8, 0, 0 },
        { PORT_MENU_SOUL_POD, RELEASE_NUMBER, 232, 68, 188, 210, -8, 0, 0 },
        { PORT_MENU_SOUL_POD, RELEASE_PICTURE, 141, 70, 190, 120, -8, 0, 0 },
        { PORT_MENU_SOUL_POD, RELEASE_PICTURE, 265, 70, 190, 250, -8, 0, 0 },
        { PORT_MENU_SOUL_POD, RELEASE_PICTURE, 32, 44, 0, RELEASE_NOWHERE, 0, 0, 0 },
        /* the weight worn and the most there may be: whole kilograms */
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 181, 26, 0, 208, -2, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_SIGN, 212, 26, 0, RELEASE_NOWHERE, 0, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 217, 26, 0, RELEASE_NOWHERE, 0, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_SIGN, 230, 26, 0, 240, -2, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 243, 26, 0, 256, -2, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_SIGN, 274, 26, 0, RELEASE_NOWHERE, 0, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 279, 26, 0, RELEASE_NOWHERE, 0, 0, 0 },
        /* a slot's durability, a magic's MP */
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 172, 64, 208, 172, 2, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_SIGN, 204, 64, 208, 204, 2, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 220, 64, 208, 220, 2, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 204, 64, 208, 92, 2, 0, 0 },
        /* an item's weight while one is picked */
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 249, 156, 0, 253, 0, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_SIGN, 269, 156, 0, 274, 0, 0, 0 },
        { PORT_MENU_EQUIP, RELEASE_NUMBER, 275, 156, 0, 280, 0, 0, 0 },
        /* the equip info: an item's weight */
        { PORT_MENU_EQUIP_INFO, RELEASE_NUMBER, 224, 217, 0, 228, 0, 0, 0 },
        { PORT_MENU_EQUIP_INFO, RELEASE_SIGN, 264, 217, 0, 266, 0, 0, 0 },
        { PORT_MENU_EQUIP_INFO, RELEASE_NUMBER, 272, 217, 0, 274, 0, 0, 0 },
        /* ... its figures, left of the attributes: HP and MP, the weapon's, the others, the weights in whole kilograms */
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 494, 16, 31, 364, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_SIGN, 554, 16, 31, 424, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 566, 16, 31, 436, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 542, 46, 0, 412, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_SIGN, 578, 46, 0, 448, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 590, 46, 196, 460, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 494, 211, 0, 412, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_SIGN, 534, 211, 0, RELEASE_NOWHERE, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 542, 211, 0, RELEASE_NOWHERE, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_SIGN, 554, 211, 0, 448, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 566, 211, 0, 460, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_SIGN, 606, 211, 0, RELEASE_NOWHERE, 0, 0, 0 },
        { ST_RELEASE_FIGURES, RELEASE_NUMBER, 614, 211, 0, RELEASE_NOWHERE, 0, 0, 0 },
        /* ... and the attributes' names */
        { ST_RELEASE_ATTRIBUTES, RELEASE_WORDS, 316, 16, 211, 560, 0, 0, 0 },
        /* the arrange pages: the icons' caption and an item's weight, on either side of the list */
        { PORT_MENU_ARRANGE_ICONS, RELEASE_WORDS, 18, 202, 0, 14, -2, 0, 0 },
        { PORT_MENU_ARRANGE_ICONS, RELEASE_NUMBER, 300, 215, 0, 288, 0, 0, 0 },
        { PORT_MENU_ARRANGE_ICONS, RELEASE_SIGN, 339, 215, 0, 322, 0, 0, 0 },
        { PORT_MENU_ARRANGE_ICONS, RELEASE_NUMBER, 346, 215, 0, 330, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_NUMBER, 412, 210, 0, 400, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_SIGN, 451, 210, 0, 434, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_NUMBER, 458, 210, 0, 442, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_NUMBER, 88, 210, 0, 76, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_SIGN, 127, 210, 0, 110, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_NUMBER, 134, 210, 0, 118, 0, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_OUTLINE, 26, 33, 193, 26, 1, 0, 0 },
        { PORT_MENU_ARRANGE_LIST, RELEASE_OUTLINE, 340, 33, 193, 340, 1, 0, 0 },
        /* the creature book's grid: the name */
        { PORT_MENU_CREATURE_BOOK, RELEASE_WORDS, 40, 214, 0, 36, 0, 0, 0 },
    };

    *count = (int)(sizeof moves / sizeof moves[0]);
    return moves;
}

const ReleaseColumns *release_columns(int *count) {
    static const ReleaseColumns columns[] = {
        { PORT_MENU_ARRANGE_ICONS, 342, 70, 42, 342 },
        { PORT_MENU_ARRANGE_ICONS, 18, 70, 42, 18 },
        { PORT_MENU_ARRANGE_LIST, 338, 72, 44, 342 },
        { PORT_MENU_ARRANGE_LIST, 14, 72, 44, 18 },
    };

    *count = (int)(sizeof columns / sizeof columns[0]);
    return columns;
}

const u16 *release_message(int index) {
    return MESSAGE(index);
}

int release_card_items(int row) {
    const MenuScratch *sp = MENU_SCRATCH;
    const int file = sp->first_row + row;

    return file >= 0 && file < (int)(sizeof sp->card->files / sizeof sp->card->files[0]) ? sp->card->files[file].items_found
                                                                                          : 0;
}

/* a window, as every page of the pause menu */
void release_draw_card_frame(int x, int y, int w, int h) {
    ui_draw_window((short)x, (short)y, (short)w, (short)h);
}

void st_release_start(void) {
    unsigned int lengths[PORT_VOICE_FILES][PORT_VOICE_CHANNELS];
    int file, channel;

    _Static_assert(sizeof lengths == sizeof xa_stream_lengths, "the voices' lengths");
    if (!port_voice_lengths(lengths)) {
        return;
    }
    for (file = 0; file < PORT_VOICE_FILES; file++) {
        for (channel = 0; channel < PORT_VOICE_CHANNELS; channel++) {
            xa_stream_lengths[file][channel] = lengths[file][channel];
        }
    }
    port_log("[disc] the voices' lengths are their disc's own\n");
}

void st_release_boot_movies(void) {
    if (!port_disc_release()->has_publisher_movies) {
        *MAILBOX_BYTE_2 = 0; /* STR.EXE's demo_flag: every run is as the first, the logo and the opening */
    }
}

void st_release_ending(void) {
    enum { NEVER = 0x7fffffff };

    if (!port_disc_release()->has_publisher_movies) {
        prg_end_staff_page_frames[0][0] = -1; /* the picture fades in at once ... */
        prg_end_staff_page_frames[0][1] = NEVER; /* ... and there is no page to turn */
    }
}
