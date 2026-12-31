/* A creature's figures on the Japanese page of the creature book (game/release_text.h), in ST.EXE and in VS.EXE */
#include "release_text.h"

#include <game/menu/menu_ids.h>
#include <game/ui/text.h>

#define TOP 16
#define LINE 15
#define LABELS 10
#define ABILITIES_TOP 181
#define NO_KIND 17 /* CreatureBookEntry.category: from here on there is no name */
#define SIGN_RANGE 15

typedef struct {
    CVECTOR *words, *numbers;
} Inks;

static int line_y(int line) {
    return TOP + line * LINE;
}

static void draw_message(int message, int x, int y, const Inks *inks) {
    ui_draw_text((u16 *)release_message(message), (u16)x, (u16)y, inks->words);
}

/* "150 ~ 250", or the one figure there is */
static void draw_range(const s16 pair[2], int y, const Inks *inks) {
    if (pair[1]) {
        ui_draw_number((u16)pair[1] | DIGITS(3), 436, (u16)y, inks->numbers);
        ui_draw_glyph(SIGN_RANGE, 472, (u16)y, inks->numbers);
    }
    ui_draw_number((u16)pair[0] | DIGITS(3), 484, (u16)y, inks->numbers);
}

static void draw_figures(const CreatureBookEntry *entry, const Inks *inks) {
    int i;

    for (i = 0; i < LABELS; i++) {
        draw_message(MSG_HI_BOOK_LABELS + i, 336, line_y(i), inks);
    }
    if (entry->category < NO_KIND) {
        draw_message(MSG_HI_CREATURE_TYPES + entry->category, 472, line_y(0), inks);
    }
    ui_draw_number((u16)entry->hp | DIGITS(4), 472, (u16)line_y(1), inks->numbers);
    ui_draw_number(entry->sp_gain | DIGITS(2), 496, (u16)line_y(2), inks->numbers);
    release_draw_tenths(entry->height, 3, 460, line_y(3), inks->numbers);
    release_draw_tenths(entry->weight, 3, 460, line_y(4), inks->numbers);
    for (i = 0; i < 4; i++) {
        draw_range(entry->pairs[i], line_y(5 + i), inks);
    }
}

static void draw_abilities(u32 abilities, const Inks *inks) {
    int i;

    for (i = 0; i < 3; i++) {
        const int ability = (int)(abilities >> (i * 8) & 15);

        if (ability) {
            draw_message(MSG_HI_ABILITIES + ability, 336, ABILITIES_TOP + i * LINE, inks);
        }
    }
}

static void draw_attributes(const CreatureBookEntry *entry, const Inks *inks) {
    int i;

    for (i = 0; i < (int)(sizeof entry->attributes / sizeof entry->attributes[0]); i++) {
        draw_message(MSG_HI_BOOK_ATTRIBUTES + i, 552, line_y(i), inks);
        ui_draw_number((u16)entry->attributes[i] | DIGITS(2), 576, (u16)line_y(i), inks->numbers);
    }
}

void release_draw_book_figures(const CreatureBookEntry *entry, CVECTOR *words, CVECTOR *numbers) {
    const Inks inks = { words, numbers };

    draw_figures(entry, &inks);
    draw_abilities((u32)entry->abilities, &inks);
    draw_attributes(entry, &inks);
}
