/* The memory card's pages as the Japanese program has them (game/release_text.h), in ST.EXE and in VS.EXE */
#include "release_text.h"

#include <kf/lib/null.h>
#include <game/menu/menu_ids.h>
#include <game/ui/text.h>
#include <port/controls.h>

/* the game's own (game/release_text.c) */
void st_ui_draw_text(u16 *s, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_number_fixed(u32 num, u16 x, u16 y, CVECTOR *color);

/* the list's rows: three, their first line at 80; the Japanese second line is lower than the program's */
#define ROWS_TOP 80
#define ROW_HEIGHT 48
#define SECOND_LINE 18
#define ROWS(thing, x, first, to_x, down)                                                                              \
    { PORT_MENU_CARD, thing, x, first, 0, to_x, down, 0, 0 },                                                          \
        { PORT_MENU_CARD, thing, x, (first) + ROW_HEIGHT, 0, to_x, down, 0, 0 },                                       \
        { PORT_MENU_CARD, thing, x, (first) + ROW_HEIGHT * 2, 0, to_x, down, 0, 0 }

/* a row, at its "SP": its other words, and how many items the save has */
static void draw_card_row(int y, CVECTOR *color) {
    enum { MSG_PLACE = 327, MSG_ITEMS = 329 };

    st_ui_draw_text((u16 *)release_message(MSG_PLACE), 64, (u16)y, color);
    st_ui_draw_text((u16 *)release_message(MSG_ITEMS), 164, (u16)(y + SECOND_LINE), color);
    st_ui_draw_number_fixed((u16)release_card_items((y - ROWS_TOP) / ROW_HEIGHT) | DIGITS(4), 232,
        (u16)(y + SECOND_LINE), color);
}

const ReleasePlace *release_card_places(int *count) {
    static const ReleasePlace places[] = {
        /* yes and no: format the card?, then load or save? */
        { PORT_FONT_PAGE, MSG_CARD_YES, 1, 121, 121, RELEASE_LEFT, 100, 0, NULL },
        { PORT_FONT_PAGE, MSG_CARD_NO, 1, 191, 191, RELEASE_LEFT, 180, 0, NULL },
        { PORT_FONT_PAGE, MSG_CARD_NO, 1, 190, 190, RELEASE_LEFT, 200, 0, NULL },
        { PORT_FONT_PAGE, MSG_CARD_SLOT_1, 2, 102, 102, RELEASE_LEFT, 122, 0, NULL },
        { PORT_FONT_PAGE, MSG_CARD_SP, 1, 218, 218, RELEASE_LEFT, 64, SECOND_LINE, draw_card_row },
        { PORT_FONT_PAGE, MSG_WORLD_NAMES, 7, 64, 64, RELEASE_LEFT, 108, 0, NULL },
        { PORT_FONT_PAGE, MSG_CARD_NEW_DATA, 1, 64, 64, RELEASE_LEFT, 64, 0, NULL }, /* (not an area, below) */
        { PORT_FONT_PAGE, MSG_CARD_CORRUPTED, 1, 64, 64, RELEASE_LEFT, 108, 0, NULL },
    };

    *count = (int)(sizeof places / sizeof places[0]);
    return places;
}

const ReleaseMove *release_card_moves(int *count) {
    static const ReleaseMove moves[] = {
        /* the slots' cursor, and versus mode's LOAD and SAVE */
        { PORT_MENU_CARD, RELEASE_OUTLINE, 94, 108, 132, 118, 0, 84, 16 },
        { PORT_MENU_CARD, RELEASE_OUTLINE, 112, 140, 164, 116, 0, 0, 0 },
        { PORT_MENU_CARD, RELEASE_PICTURE, 118, 141, 165, 118, -1, 0, 0 },
        /* a row's area, with a world's name before it or without, and its SP */
        ROWS(RELEASE_WORDS, 64, ROWS_TOP + 16, 150, -16),
        ROWS(RELEASE_WORDS, 64, ROWS_TOP, 150, 0),
        ROWS(RELEASE_NUMBER, 248, ROWS_TOP, 108, SECOND_LINE),
    };

    *count = (int)(sizeof moves / sizeof moves[0]);
    return moves;
}
