/*
 * The port's load and save screens in place of the memory card's (docs/SAVE_STATES.md, "Save slots"): the decomp's
 * KF_PORT_TAKE_OVER(card_screen, arg) at the top of card_screen_run (src/game/save/card_screen.c) calls
 * port_take_over_card_screen (game/st_saves.c), which shows the port's Load or Save screen (port/ui/save_screen.cpp)
 * and saves to or loads from the save slots' files (port/platform/saves.c) in normal play. With an input replay, a
 * timing replay, the state output, --card or --card2, or headless without --saves, it does not take over: the game's
 * own card screen runs, so the comparisons and the card tests see retail's.
 *
 * Safe to include from game code: no host headers, no `long`.
 */
#ifndef PORT_SAVES_H
#define PORT_SAVES_H

#include <port/quicksave.h>

#ifdef __cplusplus
extern "C" {
#endif

/* KF_PORT_TAKE_OVER(card_screen, arg) (port/override/kf/lib/port_hook.h): 1 when the port's screen ran in place of
 * the card screen, with what card_screen_run returns in *result (1 loaded or saved, 0 backed out) */
int port_take_over_card_screen(int *result, int arg);

/* ---- The host's side, which the game's calls (on the host's stack) ------------------------------------------- */
#define PORT_SAVES_WAIT 0       /* the screen is open: a vblank passes */
#define PORT_SAVES_BACK 1       /* backed out: card_screen_run's 0 */
#define PORT_SAVES_SAVE 2       /* save here: save_pack_data, then port_saves_write */
#define PORT_SAVES_LOAD 3       /* load this image: port_saves_read, then save_unpack_data */
#define PORT_SAVES_LOAD_STATE 4 /* a quick save's exact state is being loaded (it replaces the machine): wait */
#define PORT_SAVES_GO 5         /* (the title) the picker chose: the title's own choice goes ahead */

/* before port_saves_open to save: where the player stands and how they are, which the Save screen shows */
void port_saves_here(const PortQuickInfo *info);
/* the card screen is about to run, to save (save 1) or load: 1 when the port's screen opens in its place */
int port_saves_open(int save);
/* each vblank while it is open: PORT_SAVES_ */
int port_saves_poll(void);
/* the saves are files (the port's screens), not a memory card's */
int port_saves_active(void);
/* (PORT_SAVES_SAVE) the image save_pack_data filled, written as the save chosen; 1 when written (else the screen
 * stays open with a message) */
int port_saves_write(const void *image, int size, const PortQuickInfo *info);
/* (PORT_SAVES_LOAD) the chosen save's image (`size` bytes, the host's buffer), or NULL (the screen stays open) */
const void *port_saves_read(int size, PortQuickInfo *info);
/* the take-over is done: result is what card_screen_run returns */
void port_saves_close(int result);

/* ---- Versus mode (VS.EXE's card screens, game/units/vs/vs_saves.c) ----------------------------------------------- */
/* KF_PORT_TAKE_OVER in VS.EXE's card_choose_port, card_overwrite_player_save (save: its StSaveData) and
 * card_check_saves_changed (port_hook.h): 1 when the port took over, with the function's value in *result */
int port_take_over_vs_card_choose(int *result, int port);
int port_take_over_vs_card_overwrite(int *result, void *save);
int port_take_over_vs_card_check(int *result);
/* player 0 or 1 is to load a save: 1 when the port's Load screen opens (then port_saves_poll each vblank, and
 * port_saves_close); 0 when the game's own card screen runs */
int port_saves_vs_open(int player);
/* (PORT_SAVES_LOAD) the chosen save's image for that player, or NULL; the save is remembered as theirs */
const void *port_saves_vs_read(int player, int size);
/* the player loaded a save through the port's screen (their results are written back to it) */
int port_saves_vs_loaded(int player);
/* that save can still be written back to (its file is there and reads) */
int port_saves_vs_ready(int player);
/* the team saved, or the match's results: the player's image written back to the save they loaded; 1 when written */
int port_saves_vs_write(int player, const void *image, int size);

/* ---- The title (game/st_title.c) ------------------------------------------------------------------------------- */
#define PORT_TITLE_NEW_GAME 0
#define PORT_TITLE_CONTINUE 1
/* the title's NEW GAME or CONTINUE is chosen: 1 when the port's slot picker opens first (the title's choice held back
 * until it closes); 0 when the title goes on as retail (not taken over, or NEW GAME with nothing saved anywhere: the
 * game starts in slot 1) */
int port_saves_title_open(int which);
/* each vblank while it is open: PORT_SAVES_WAIT, PORT_SAVES_BACK (the title's menu again) or PORT_SAVES_GO (NEW GAME:
 * the slot is set; CONTINUE: the save chosen, which ST.EXE's card screen take-over loads at once) */
int port_saves_title_poll(void);

/* ---- New Game+ (docs/SAVE_STATES.md) ----------------------------------------------------------------------------- */
/* in a save's event_flags2: bit 7, which the game sets at its end, and above its own flags which New Game+ it is */
#define PORT_CLEARED_BIT 7
#define PORT_NEW_GAME_PLUS_SHIFT 26
#define PORT_NEW_GAME_PLUS_MOST 63
/* PORT_SAVES_GO on CONTINUE was a New Game+: the title is to start a new game */
int port_saves_title_is_new_game(void);
/* the new game that starts is a New Game+: the cleared save's image, once (it stays valid); NULL when it is not */
const void *port_saves_new_game_plus(int size);

#ifdef __cplusplus
}
#endif

#endif
