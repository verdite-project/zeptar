/*
 * --duel-test AREA:TYPE:STYLE:TICKS[:DISTANCE] (port/platform/duel_test.c, game/st_duel_test.c; tools/duel/duel.py,
 * docs/GAMEPLAY.md "Enemy Tracking"): a dev and test hook that measures a fight. In AREA (--teleport), one creature of its TYPE is put
 * in front of the player, every other is taken away, and a player made of a few rules fights its movement for TICKS ticks:
 * nobody strikes the creature, what counts is where each stands. With --invincible the hits land and cost nothing.
 *
 *   STYLE circle_pad, circle_mouse   walks round it at a weapon's reach, facing it as well as a pad's buttons (40 units a tick)
 *                                    or a mouse can
 *         dodge_pad, dodge_mouse     stands before it and steps aside as an attack begins
 *         retreat_pad, retreat_mouse the same, stepping back
 *
 * Then "[duel] ..." is logged with what was counted (game/st_duel_test.c) and the program ends.
 */
#ifndef PORT_DUEL_TEST_H
#define PORT_DUEL_TEST_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PORT_DUEL_CIRCLE, PORT_DUEL_DODGE, PORT_DUEL_RETREAT } PortDuelMove;

typedef struct {
    int area;
    int type;     /* the area's creature type, 0 .. */
    PortDuelMove move;
    int mouse;    /* turns as a mouse does, else as the pad's buttons */
    int ticks;
    int distance; /* from the creature's middle to begin with; 0: a weapon's reach */
} PortDuel;

int port_duel_parse_option(int argc, char **argv, int *i);
const char *port_duel_usage(void);
/* the duel asked for, or NULL */
const PortDuel *port_duel(void);

/* the game's side (game/st_duel_test.c); each does nothing without a duel */
void st_duel_look(void); /* turns the view: at the end of player_update_look */
void st_duel_walk(void); /* gives the walk: KF_PORT_HOOK(player_walk_velocity) */
void st_duel_hit(void);  /* a hit on the player */

#ifdef __cplusplus
}
#endif

#endif
