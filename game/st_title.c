/*
 * The title's PRESS START takes CROSS too (the interact key's button in menus), a port convenience: TITLE.EXE's
 * title_menu (decomp src/frontend/title/main.c) opens its menu on START alone, then chooses with START or CROSS.
 * While it waits, a held CROSS is given to it as CROSS and START. CROSS stays held beside it, so the press that opens
 * the menu is no new CROSS once it is open and does not also choose NEW GAME. port/sdk/pad.c calls this at each
 * vblank, but not with --input, so replays see retail's behaviour.
 *
 * NEW GAME and CONTINUE first open the port's slot picker (port/platform/saves.c, docs/SAVE_STATES.md "Save slots")
 * when the save screens take over (normal play: not with --card, a replay or headless without --saves). The press is
 * kept from the title while the picker is open, and its timeout held. Back: the title's menu again, as if nothing was
 * pressed. A choice (NEW GAME: the slot, CONTINUE: the save) gives the title one START, and it goes on as it would
 * have (its own sound, its fade, OPTXT.EXE or ST.EXE, whose card screen take-over then loads the save chosen). NEW
 * GAME with nothing saved anywhere starts in slot 1 with no picker. A New Game+ chosen under CONTINUE goes on as NEW GAME.
 *
 * A newer release is offered over the title, once a run (port/include/port/update_offer.h), not over the picker.
 */
#include <port/saves.h>
#include <port/title.h>
#include <port/update_offer.h>

#define PROGRAM_TITLE 1 /* PSX.EXE's index of TITLE.EXE (game/st_programs.c) */
#define PAD_SELECT 0x0001u
#define PAD_START 0x0008u
#define PAD_CROSS 0x4000u
#define PAD_CONFIRM (PAD_START | PAD_CROSS)
#define PAD_UP 0x0010u
#define PAD_DOWN 0x0040u
#define MENU_NEW_GAME 0
#define MENU_CONTINUE 1
#define TIMER_START 1320 /* title_menu's timer, in frames, as the title opens... */
#define TIMER_FADE 64    /* ... and once it is leaving */

extern int port_program_current; /* game/st_overlay.c */
extern int prg_title_menu[];     /* TITLE.EXE's TitleState, all ints: [0] timer, [1] started, [2] cursor, [3] chosen */

static unsigned int last_held; /* at the last vblank, as the player holds them */
static unsigned int kept;      /* START and CROSS kept from the title while the picker had them, until released */

/* NEW GAME and CONTINUE: the slot picker first. -1: not now (the buttons go on to the title), else what the title
 * is given */
static int picker_open;  /* the picker is open: the title waits */
static int give_start;   /* the picker chose: one START for the title, its own choice */

static int picker_buttons(unsigned int held) {
    unsigned int pressed = held & ~last_held & PAD_CONFIRM;
    int cursor = prg_title_menu[2];

    kept &= held;
    if (picker_open) {
        int r = port_saves_title_poll();

        if (r == PORT_SAVES_WAIT) {
            if (prg_title_menu[0] > TIMER_FADE) {
                prg_title_menu[0] = 1200; /* (no timeout to the opening movie while the player chooses) */
            }
            kept |= held & PAD_CONFIRM;
            return 0;
        }
        picker_open = 0;
        kept |= held & PAD_CONFIRM; /* (a button still held from the picker: not a press for the title) */
        prg_title_menu[0] = 1200;
        if (r == PORT_SAVES_GO) {
            give_start = 1;
            if (port_saves_title_is_new_game()) {
                prg_title_menu[2] = MENU_NEW_GAME; /* (New Game+, chosen on CONTINUE's screen) */
            }
        }
        return (int)(held & ~kept & ~(PAD_UP | PAD_DOWN));
    }
    if (give_start) {
        give_start = 0;
        return (int)((held & ~kept & ~(PAD_UP | PAD_DOWN)) | PAD_START);
    }
    if (pressed == 0 || prg_title_menu[3] != 0 || prg_title_menu[0] <= TIMER_FADE ||
        (cursor != MENU_NEW_GAME && cursor != MENU_CONTINUE)) {
        return -1;
    }
    if (!port_saves_title_open(cursor == MENU_NEW_GAME ? PORT_TITLE_NEW_GAME : PORT_TITLE_CONTINUE)) {
        return -1; /* (the title's own choice: retail's, or NEW GAME in slot 1) */
    }
    picker_open = 1;
    kept |= pressed;
    return 0;
}

/* The title's picture is up and nothing is chosen: not its first half second, not its fade out, not under the picker */
static int title_waits(void) {
    return port_program_current == PROGRAM_TITLE && !picker_open && !give_start && prg_title_menu[3] == 0 &&
           prg_title_menu[0] > TIMER_FADE && prg_title_menu[0] < TIMER_START - 30;
}

unsigned int st_title_buttons(unsigned int held) {
    unsigned int given = held;
    int picked;

    if (port_program_current != PROGRAM_TITLE) {
        kept = 0;
        picker_open = give_start = 0;
    } else if (prg_title_menu[1] != 0 && (picked = picker_buttons(held)) >= 0) {
        given = (unsigned int)picked;
    } else if (prg_title_menu[1] != 0) {
        kept &= held;
        given = held & ~kept;
    } else if ((held & PAD_CROSS) != 0) {
        given |= PAD_START;
    }
    if (title_waits()) {
        port_update_offer_title();
    }
    last_held = held;
    return given;
}
