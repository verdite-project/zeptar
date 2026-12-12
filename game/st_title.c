/*
 * The title's PRESS START takes CROSS too (the interact key's button in menus), a port convenience: TITLE.EXE's
 * title_menu (decomp src/frontend/title/main.c) opens its menu on START alone, then chooses with START or CROSS.
 * While it waits, a held CROSS is given to it as CROSS and START. CROSS stays held beside it, so the press that opens
 * the menu is no new CROSS once it is open and does not also choose NEW GAME. port/sdk/pad.c calls this at each
 * vblank, but not with --input, so replays see retail's behaviour.
 *
 * VS MODE does nothing but show a message: VS.EXE is not ported yet (game/st_programs.c). On it a START or CROSS is kept
 * from the title until it is released (so that moving off VS MODE with it held does not choose CONTINUE). The title
 * sees SELECT instead, which it only counts as activity: its timeout to the opening movie starts over, as for any button.
 */
#include <port/savestate.h>
#include <port/title.h>

#define PROGRAM_TITLE 1 /* PSX.EXE's index of TITLE.EXE (game/st_programs.c) */
#define PAD_SELECT 0x0001u
#define PAD_START 0x0008u
#define PAD_CROSS 0x4000u
#define PAD_CONFIRM (PAD_START | PAD_CROSS)
#define MENU_VERSUS 2

extern int port_program_current; /* game/st_overlay.c */
extern int prg_title_menu[];     /* TITLE.EXE's TitleState, all ints: [0] timer, [1] started, [2] cursor, [3] chosen */

static unsigned int last_held; /* at the last vblank, as the player holds them */
static unsigned int kept;      /* START and CROSS pressed on VS MODE and still held */

static unsigned int versus_buttons(unsigned int held) {
    unsigned int pressed = held & ~last_held & PAD_CONFIRM;

    kept &= held;
    if (prg_title_menu[2] == MENU_VERSUS) {
        if (prg_title_menu[3] != 0) {
            /* DOWN and CROSS read in one frame: the title chose, then moved to VS MODE. Take the choice back */
            prg_title_menu[3] = 0;
            prg_title_menu[0] = 1200;
            pressed = held & PAD_CONFIRM;
            port_state_notify("Coming in a later update");
        } else if (pressed != 0) {
            port_state_notify("Coming in a later update");
        }
        kept |= pressed;
    }
    return kept != 0 ? (held & ~kept) | PAD_SELECT : held;
}

unsigned int st_title_buttons(unsigned int held) {
    unsigned int given = held;

    if (port_program_current != PROGRAM_TITLE) {
        kept = 0;
    } else if (prg_title_menu[1] != 0) {
        given = versus_buttons(held);
    } else if ((held & PAD_CROSS) != 0) {
        given |= PAD_START;
    }
    last_held = held;
    return given;
}
