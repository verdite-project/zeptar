/*
 * Versus mode's memory card screens taken over by the port's Load screen (docs/SAVE_STATES.md, "Save slots"), VS.EXE's
 * side: compiled into VS.EXE (its symbols are prefixed prg_vs_ with the rest of it), so it reaches VS.EXE's own data.
 * The host's side is port/platform/saves.c (port_saves_vs_*).
 *
 * Each player of a match fights with the creatures of one of their Shadow Tower saves. On the PS1 1P LOAD/SAVE and
 * 2P LOAD/SAVE read a save from the card in slot 1 or 2, and the match's results (the items bet and won) are written
 * back to both cards. Here a player picks a save of the save slots on the port's Load screen, and the results are
 * written back to that save (a quick save's go to a new manual save in its slot: a quick save's exact state would not
 * hold them).
 *
 * - KF_PORT_TAKE_OVER(vs_card_choose, port) at the top of card_choose_port: the card screen's own LOAD or SAVE choice
 *   runs, then LOAD opens the port's Load screen and does what the card screen does after card_load_game, and SAVE
 *   writes the team chosen into the save the player loaded, as the card screen does. Backing out of the Load screen
 *   goes back to the choice. A SAVE with nothing loaded goes on in the card screen, which shows its own message.
 * - KF_PORT_TAKE_OVER(vs_card_overwrite, save) in card_overwrite_player_save, the match's end: written back.
 * - KF_PORT_TAKE_OVER(vs_card_check) in card_check_saves_changed: whether both saves can still be written.
 *
 * One save is enough for a match: a player without a save of their own is lent the one the other player loads (lend), so
 * that both can choose from its creatures. Loading one of their own replaces it. A save lent is never written: SAVE says
 * that nothing is loaded, as for a player without a save, and a match for items needs two playthroughs' saves anyway.
 *
 * When the port does not take over (a run with --card or --card2, or headless without --saves) the game's own card
 * screens run, with the emulated cards.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/core/data.h>
#include <versus/menu/menu.h>
#include <versus/core/main.h>
#include <versus/save/card.h>
#include <versus/core/pad.h>
#include <game/item/item_ids.h>
#include <game/menu/menu_ids.h>
#include <psyq/libc.h>
#include <port/saves.h>

#include "vs_port.h"

/* the card files' names VS.EXE keeps for each player (save_file_names): the save is the port's */
#define PORT_SAVE_NAME "ZEPTAR SAVE"

static u8 lent[2]; /* the player's save is the other's */

/* A loaded save's header as card_load_game leaves it: only the count of the items found is read (the award's) */
static void header_from_save(CardHeader *header, const StSaveData *save) {
    u16 count = 0;
    int i;

    memset(header, 0, sizeof(*header));
    header->magic[0] = 'S';
    header->magic[1] = 'C';
    for (i = 0; i < ITEM_CUNES; i++) {
        if (save->collected_bits[i / 32] & (1 << (i % 32))) {
            count++;
        }
    }
    header->title.items_found = count;
}

static void set_loaded(int port, int loaded) {
    if (port == 0) {
        save_loaded_1p = loaded;
    } else {
        save_loaded_2p = loaded;
    }
}

/* the save player `from` just loaded, for the other player too unless they have their own; their team starts empty */
static void lend(int from) {
    int to = 1 - from;

    lent[from] = 0;
    if ((to == 0 ? save_loaded_1p : save_loaded_2p) && !lent[to]) {
        return;
    }
    saves[to] = saves[from];
    save_headers[to] = save_headers[from];
    lineups[to].slot[0] = -1;
    lineups[to].slot[1] = -1;
    lineups[to].slot[2] = -1;
    lent[to] = 1;
    set_loaded(to, 1);
}

/* the setup page again: a save lent that SAVE hid from the card screen (port_take_over_vs_card_choose) */
void vs_saves_setup_frame(void) {
    int port;

    for (port = 0; port < 2; port++) {
        if (lent[port]) {
            set_loaded(port, 1);
        }
    }
}

/* the port's Load screen for a player: 1 loaded, 0 backed out, -1 it does not take over */
static int load(int port) {
    const void *image;

    if (!port_saves_vs_open(port)) {
        return -1;
    }
    for (;;) {
        switch (port_saves_poll()) {
        case PORT_SAVES_BACK:
            port_saves_close(0);
            pad_clear_input();
            return 0;
        case PORT_SAVES_LOAD:
            image = port_saves_vs_read(port, (int)sizeof(StSaveData));
            if (image == NULL) {
                break; /* (the screen is open again, with a message) */
            }
            memcpy(&saves[port], image, sizeof(StSaveData));
            header_from_save(&save_headers[port], &saves[port]);
            /* card_screen_run's after a load */
            lineups[port].slot[0] = saves[port].versus.lineup[0];
            lineups[port].slot[1] = saves[port].versus.lineup[1];
            lineups[port].slot[2] = saves[port].versus.lineup[2];
            requested_item_2p = -1;
            requested_items[0] = -1;
            strcpy(save_file_names[port], PORT_SAVE_NAME);
            save_source_rows[port] = 0;
            set_loaded(port, 1);
            lend(port);
            port_saves_close(1);
            pad_clear_input();
            return 1;
        default:
            KF_BUSY_WAIT();
            break;
        }
    }
}

/* the card screen asks for a memory card; here the saves are files (the message table is read again each time) */
static void ask_for_save(int port) {
    static const char words[] = "      SELECT 1P SAVE FILE";
    u16 *to = VS_MESSAGE(MSG_CARD_INSERT_1P + port);
    int i;

    for (i = 0; words[i] != 0; i++) {
        /* (the font's codes: the space 32, the letters from 33, the digits from 2) */
        to[i] = words[i] == ' ' ? 32 : words[i] == '1' ? 3 + port : words[i] - 'A' + 33;
    }
    to[i] = 0xffff;
}

int port_take_over_vs_card_choose(int *result, int port) {
    static int choosing; /* the game's own choice runs, called from here */
    VsMenuScratch *sp = VS_MENU_SCRATCH;

    if (choosing) {
        return 0;
    }
    if (port_saves_active()) {
        ask_for_save(port);
    }
    for (;;) {
        choosing = 1;
        *result = card_choose_port(port);
        choosing = 0;
        if (*result == 0) {
            return 1;
        }
        if (sp->mode & 0xff00) {
            /* SAVE: the team chosen, into the save loaded */
            if (lent[port]) {
                set_loaded(port, 0); /* (nothing of their own; vs_saves_setup_frame puts it back) */
            }
            if (!(port == 0 ? save_loaded_1p : save_loaded_2p) || !port_saves_vs_loaded(port)) {
                return 1; /* (the card screen says that nothing is loaded, or saves to the card) */
            }
            saves[port].versus.lineup[0] = lineups[port].slot[0];
            saves[port].versus.lineup[1] = lineups[port].slot[1];
            saves[port].versus.lineup[2] = lineups[port].slot[2];
            port_saves_vs_write(port, &saves[port], (int)sizeof(StSaveData));
            *result = 0;
            return 1;
        }
        switch (load(port)) {
        case -1:
            return 1; /* the game's own card screen goes on */
        case 1:
            *result = 0;
            return 1;
        default:
            sp->mode = 2; /* the choice again, on LOAD (CARD_PAGE's) */
            break;
        }
    }
}

int port_take_over_vs_card_overwrite(int *result, void *save) {
    int port = save == (void *)&saves[0] ? 0 : 1;

    if (!port_saves_vs_loaded(port)) {
        return 0;
    }
    *result = port_saves_vs_write(port, save, (int)sizeof(StSaveData));
    return 1;
}

int port_take_over_vs_card_check(int *result) {
    if (!port_saves_vs_loaded(0) || !port_saves_vs_loaded(1)) {
        return 0;
    }
    *result = !port_saves_vs_ready(0) || !port_saves_vs_ready(1);
    return 1;
}
