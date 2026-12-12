/*
 * The title's PRESS START takes CROSS too (the interact key's button in menus), a port convenience: TITLE.EXE's
 * title_menu (decomp src/frontend/title/main.c) opens its menu on START alone, then chooses with START or CROSS.
 * While it waits, a held CROSS is given to it as CROSS and START. CROSS stays held beside it, so the press that opens
 * the menu is no new CROSS once it is open and does not also choose NEW GAME. port/sdk/pad.c calls this at each
 * vblank, but not with --input, so replays see retail's behaviour.
 */
#include <port/title.h>

#define PROGRAM_TITLE 1 /* PSX.EXE's index of TITLE.EXE (game/st_programs.c) */
#define PAD_START 0x0008u
#define PAD_CROSS 0x4000u

extern int port_program_current; /* game/st_overlay.c */
extern int prg_title_menu[];     /* TITLE.EXE's TitleState, all ints: [0] timer, [1] started */

unsigned int st_title_buttons(unsigned int held) {
    if (port_program_current == PROGRAM_TITLE && prg_title_menu[1] == 0 && (held & PAD_CROSS) != 0) {
        held |= PAD_START;
    }
    return held;
}
