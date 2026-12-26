/* port/platform/saves.c: the save slots' saves, and the load and save screens' host side. Host code (C; the screens,
 * port/ui/save_screen.cpp, call it). */
#ifndef PORT_SAVES_HOST_H
#define PORT_SAVES_HOST_H

#include <stdint.h>

#include "save_file.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A save in a slot, as the screens list it */
typedef struct {
    int slot;
    int kind;          /* SAVE_KIND_QUICK (the ring's), SAVE_KIND_MANUAL */
    int number;        /* the ring member (0..2), or the manual save's number (s0001: 1) */
    char path[1024];   /* the .stquick or .stsave */
    char thumb[1024];  /* its .stthumb, "" none */
    int64_t time;      /* when it was written */
    SaveFileFacts facts;
    int max_hp, max_mp;
    int exact;         /* (a quick save) this build's exact state is beside it: a load is exact */
} PortSaveEntry;

#define PORT_SAVES_SCREEN_LOAD 1
#define PORT_SAVES_SCREEN_SAVE 2
#define PORT_SAVES_SCREEN_NEW_GAME 3 /* the title's NEW GAME: the slot picker with "New slot" first */

/* the take-over runs in this run (not with --input, --timing, --state-out, --card or --card2; headless only with
 * --saves or --saves-pick) */
int port_saves_active(void);
/* (port/platform/main.c) --card or --card2 was given */
void port_saves_cards_given(int given);
/* the screen open now: 0, PORT_SAVES_SCREEN_LOAD or PORT_SAVES_SCREEN_SAVE */
int port_saves_screen(void);
/* --saves: the screens are drawn headless (the menu starts for them: their pictures, --kbm-events) */
int port_saves_wants_menu(void);
/* a screen is open and waits for its choice: only then does it hold the game still (menu_paused); once chosen
 * (backed out, a save picked) the game must run to take the choice, close the screen and go on */
int port_saves_waiting(void);

/* (Save) what the game said of the player as the screen opened (port_saves_here) */
const PortQuickInfo *port_saves_player(void);

/* a slot's saves: the quick saves (newest first), then (with manual) the manual saves (newest first); how many */
int port_saves_list(int slot, int quick, int manual, PortSaveEntry *out, int max);

/* The screens' choices */
/* (Load) load it: its slot becomes the current one; (Save) write over it (NULL: save as new) */
void port_saves_choose(const PortSaveEntry *entry);
/* (Save) save as new in this slot (another than the current one: it becomes the current one once written) */
void port_saves_choose_new_in(int slot);
/* (NEW GAME) start the new game in this slot; clear: its saves deleted first (the player was warned) */
void port_saves_choose_slot(int slot, int clear);
/* (Load, from the title) a New Game+ from this cleared save, in the first unused slot; 0 when the save cannot be read (the
 * screen stays open) */
int port_saves_choose_new_game_plus(const PortSaveEntry *entry);
/* the screen was opened by the title (CONTINUE, NEW GAME), not by the game in card_screen_run */
int port_saves_from_title(void);
/* some slot has a save (quick or manual) */
int port_saves_any(void);
/* back out (card_screen_run's 0) */
void port_saves_back(void);
/* the save's files gone for good; 0 when deleted */
int port_saves_delete(const PortSaveEntry *entry);
/* a line for the screen after a refused choice ("" none) */
const char *port_saves_message(void);

/* the exact state of a load from the screen could not be loaded after all: the image is loaded instead */
void port_saves_exact_failed(const char *why);
/* a save state was loaded: the screen's load is done (or a state replaced the game under it) */
void port_saves_state_loaded(void);

/* --saves, --saves-pick: 1 when taken */
int port_saves_parse_option(int argc, char **argv, int *i);
const char *port_saves_usage(void);

/* ---- The menu's side (port/ui/menu.cpp) ---- */
/* opens the Load, Save or new game screen (PORT_SAVES_SCREEN_): 1 when it shows */
int menu_saves_open(int screen);
void menu_saves_close(void);

#ifdef __cplusplus
}
#endif

#endif
