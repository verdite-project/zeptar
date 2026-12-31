/* A disc of another release: ST.EXE's side (game/st_release.h, game/release_text.h) */
#include "st_release.h"

#include <kf/lib/types.h>
#include <kf/lib/memory_layout.h>
#include <kf/lib/port_book.h>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/menu/menu.h>
#include <game/sound/xa.h>
#include <port/disc_release.h>
#include <port/host.h>

#include "release_text.h"

extern int prg_end_staff_page_frames[][2]; /* END.EXE's (decomp src/frontend/ending/main.c) */

ReleasePage release_page(void) {
    ReleasePage page;

    page.packet = world_state.packet;
    page.ot = world_state.ot_cur;
    page.font = MENU_SCRATCH->font_mode == MENU_FONT_LOW_RES ? PORT_FONT_PAGE : PORT_FONT_WIDE;
    page.second_clut_y = 497;
    return page;
}

const ReleasePlace *release_places(int *count) {
    static const ReleasePlace places[] = {
        /* the pause menu's rows, the options' and the buttons': under one another, as the Japanese program has them */
        { PORT_FONT_PAGE, MSG_PAUSE_ROWS, 8, 172, 319, RELEASE_LEFT, 172, 0 },
        { PORT_FONT_PAGE, MSG_OPTION_LABELS, 6, 32, 100, RELEASE_LEFT, 32, 0 },
        { PORT_FONT_PAGE, MSG_BUTTON_FORWARD, 6, 32, 100, RELEASE_LEFT, 32, 0 },
        { PORT_FONT_PAGE, MSG_BUTTON_LOOK_UP, 6, 168, 240, RELEASE_LEFT, 168, 0 },
        /* the area's name on the page of figures: in the panel's middle */
        { PORT_FONT_PAGE, MSG_AREA_NAMES, 90, 100, 142, RELEASE_CENTRE, 160, 0 },
        /* the creature's kind: up to the figures' right edge */
        { PORT_FONT_WIDE, MSG_HI_CREATURE_TYPES, 17, 400, 606, RELEASE_RIGHT, 606, 0 },
        /* the question where an item moves to (menu_draw_button_prompt) */
        { PORT_FONT_WIDE, MSG_HI_MOVE_PROMPT, 1, 188, 188, RELEASE_LEFT, 148, 5 },
    };

    *count = (int)(sizeof places / sizeof places[0]);
    return places;
}

const u16 *release_message(int index) {
    return MESSAGE(index);
}

int release_creature_height(void) {
    const MenuScratch *sp = MENU_SCRATCH;
    const int kind = sp->state.book.kinds[sp->scroll * 5 + sp->cursor];

    return BOOK_FIGURES(sp->state.book.entries, kind)->height;
}

void st_release_start(void) {
    unsigned int lengths[PORT_VOICE_FILES][PORT_VOICE_CHANNELS];
    int file, channel;

    _Static_assert(sizeof lengths == sizeof xa_stream_lengths, "the voices' lengths");
    if (!port_disc_voice_lengths(lengths)) {
        return;
    }
    for (file = 0; file < PORT_VOICE_FILES; file++) {
        for (channel = 0; channel < PORT_VOICE_CHANNELS; channel++) {
            xa_stream_lengths[file][channel] = lengths[file][channel];
        }
    }
    port_log("[disc] the voices' lengths are the disc's own\n");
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
