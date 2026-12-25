/*
 * The player's cheats (F1 > Cheats, docs/F1_MENU.md "Cheats", docs/GAMEPLAY.md "Cheats"): switches and requests.
 * port/platform/cheats.c keeps them, with the command line's; game/st_cheats.c does the work. The cheats' parity
 * with KF4 holyland's Cheats page (its port/platform/cheats.c, game/cheats.c).
 *
 * The switches are off at every start and never saved to settings.ini; a save state does not carry them either. With
 * all of them off the game runs as without them.
 *
 * A request (Give) is taken at the area's frame hook, in play, so never in a menu, a shop, a scene or a load.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_CHEATS_H
#define PORT_CHEATS_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- The switches ---- */
/* no HP lost and no death: hits, ailments, floors, acid, falls and deadly drops (--invincible) */
int port_cheat_invincible(void);
void port_cheat_set_invincible(int on);
/* creatures never notice the player (--enemies-ignore) */
int port_cheat_enemies_ignore(void);
void port_cheat_set_enemies_ignore(int on);

/* ---- Give: requests, any of the bits together ---- */
#define PORT_GIVE_EQUIPMENT 1u /* one of every piece of equipment not held */
#define PORT_GIVE_ITEMS 2u     /* the usable items and shop money up to the game's own 99 */
#define PORT_GIVE_STATS 4u     /* every attribute to the game's 999 */
#define PORT_GIVE_REPAIR 8u    /* full durability for all equipment held */
#define PORT_GIVE_RESTORE 16u  /* HP and MP filled, ailments cured */
#define PORT_GIVE_ALL 31u
void port_cheat_give(unsigned int what);
/* the requests waiting, and (the game's side) taking them */
unsigned int port_cheat_give_pending(void);
unsigned int port_cheat_give_take(void);
/* the menu's line about Give: that a request waits for play, or what the last one did; "" for none */
const char *port_cheat_message(void);
/* the game's side tells what a request did (also on screen and in the log) */
void port_cheat_done(const char *what);

/* ---- The command line ----
 * --invincible, --enemies-ignore, --give LIST (equipment,items,stats,repair,restore,all: once in play), and the
 * tests' --cheat-test STEP[,STEP...], steps taken in play at the area's frame hook, each once its vblank has come and
 * the step before it was taken:
 *   V:invincible:0|1, V:ignore:0|1  the switch off or on
 *   V:give:NAME                     a Give request (one name of --give's)
 *   V:hp:N                          the player's HP set to N
 *   V:hit:DAMAGE:EFFECT             player_hit: each damage kind DAMAGE, the status bits EFFECT (0: none)
 *   V:hurt:N                        player_add_hp(-N), as poison, curses and burdens take HP
 *   V:lift:N                        the player raised N units into the air (a long fall)
 *   V:object:N                      the player put on table B entry N (area 6: its spikes stand in the deadly drop)
 *   V:drain:KIND                    the drain effect KIND (243..245) run on the player for 8 frames
 *   V:wound:ENTRY                   creature_take_damage on table A entry ENTRY
 *   V:wear                          every piece of equipment held worn to 1 durability
 *   V:log:N                         a [cheat] line each N frames from now on (0: stop)
 *   V:report                        the player, the creatures in play and the inventory against the menus' lists
 */
enum { PORT_CHEAT_STEP_INVINCIBLE, PORT_CHEAT_STEP_IGNORE, PORT_CHEAT_STEP_GIVE, PORT_CHEAT_STEP_HP,
    PORT_CHEAT_STEP_HIT, PORT_CHEAT_STEP_HURT, PORT_CHEAT_STEP_LIFT, PORT_CHEAT_STEP_DRAIN,
    PORT_CHEAT_STEP_OBJECT, PORT_CHEAT_STEP_WOUND, PORT_CHEAT_STEP_WEAR, PORT_CHEAT_STEP_LOG, PORT_CHEAT_STEP_REPORT };
typedef struct {
    unsigned int vblank;
    int op;
    int arg[2];
} PortCheatStep;
int port_cheat_parse_option(int argc, char **argv, int *i);
const char *port_cheat_usage(void);
/* the next step if it is due at `vblank` (it is then taken: 1), else 0 */
int port_cheat_test_take(unsigned int vblank, PortCheatStep *out);
/* a step, written without its vblank ("object:12"), taken at the next frame in play, before the command line's; one asked
 * before and not taken yet is dropped. 0, or -1 when it cannot be read (port/platform/fuzz.c) */
int port_cheat_ask(const char *step);

/* ---- The game's side (game/st_cheats.c), called from game/st_overlay.c ---- */
/* from the area's frame hook; 1 when the player was moved (the hook of the area left is then not called) */
int st_cheats_frame(void);
/* around the overlay's creature_pick_move and creature_step_script (void (*)(void)) */
void st_cheats_creature(void (*hook)(void));

#ifdef __cplusplus
}
#endif

#endif
