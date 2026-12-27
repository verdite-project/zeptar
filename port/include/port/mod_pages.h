/* Pages the mods show in the menu's window (port/mods/mod_pages.cpp): a title, words, and choices the player takes one of,
 * while the game holds still. A mod asks from play (game/st_scripts.c); the menu (port/ui/menu.cpp) shows the first waiting,
 * and its answer is told at the next frame of play. The port asks with one too: the update's offer at the title
 * (port/include/port/update_offer.h). No game and no menu needed. The game's thread. Safe to include from
 * game-side code: no host headers, no `long`. */
#ifndef PORT_MOD_PAGES_H
#define PORT_MOD_PAGES_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_MOD_PAGES_WAITING 16 /* at most, for all mods together */
#define PORT_MOD_PAGE_CHOICES 64
#define PORT_MOD_PAGE_CLOSED (-1) /* the answer when the player chose none, or no menu can show it */

/* `choices`: one a line; "" for a page only to read. The page's number, over 0, or 0 when it cannot be shown: too many wait,
 * or it has too many choices. */
int port_mod_pages_add(const char *title, const char *words, const char *choices);
/* The same in a small box over the picture, for a few short lines */
int port_mod_pages_add_box(const char *title, const char *words, const char *choices);
/* A page answered since the last call: 1, its number and the place of the choice or PORT_MOD_PAGE_CLOSED */
int port_mod_pages_take_answer(int *page, int *choice);
/* The answer to that page alone, any other's left where it is: 1 and its choice, else 0 */
int port_mod_pages_take_answer_of(int page, int *choice);
/* Another game was begun or loaded: none waits, and none is answered */
void port_mod_pages_clear(void);

/* ---- The menu's side ---- */
/* The first that waits: its number, 0 none */
int port_mod_pages_first(void);
/* Of the first that waits; good until it is answered or cleared */
const char *port_mod_pages_title(void);
const char *port_mod_pages_words(void);
int port_mod_pages_is_box(void);
int port_mod_pages_choice_count(void);
const char *port_mod_pages_choice(int choice);
/* Nothing for a page that waits no more */
void port_mod_pages_answer(int page, int choice);

#ifdef __cplusplus
}
#endif

#endif
