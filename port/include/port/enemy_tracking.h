/*
 * Enemy Tracking and Shot Leading (docs/GAMEPLAY.md): what makes up for a player who turns faster than the PS1's pad.
 *
 * On the PS1 an enemy that turns at the player picks the direction once, as its move begins, and finishes the move
 * (1.7 seconds, mostly) before it looks again. That is fair against a player who turns at 40 units a tick (4096 a turn),
 * too slow to keep facing an enemy he walks round at arm's length; with a mouse he does so for nothing. Enemy Tracking on Auto
 * lets a turning enemy follow the player for as long as he turns faster than the pad, and turns it faster as well.
 *
 * What an enemy does once an attack has begun is the game's: it does not turn, so a blow can be stepped out of as ever.
 *
 * Arithmetic and settings alone, nothing of the game's: the game's side is game/st_tracking.c. The game's thread.
 */
#ifndef PORT_ENEMY_TRACKING_H
#define PORT_ENEMY_TRACKING_H

#ifdef __cplusplus
extern "C" {
#endif

/* (port/render/render.c) the settings enemy_tracking (1: auto) and shot_leading */
int port_enemy_tracking(void);
int port_shot_leading(void);

/* what turned the player's view last */
typedef enum { PORT_VIEW_BY_BUTTONS, PORT_VIEW_BY_STICK, PORT_VIEW_BY_MOUSE } PortViewTurner;

#define PORT_TRACKING_PACE_NONE 100 /* the game's own turning, nothing changed */

/* how fast enemies turn against such a player, in percent of the game's: PORT_TRACKING_PACE_NONE for the buttons and
 * for a stick at the game's own speed. stick_percent: Turn Speed's setting */
int port_tracking_pace(PortViewTurner turner, int stick_percent);

/* the turn to add (+ or -) once the game has turned an enemy by `turned` units this tick, to `facing`: never past `target`,
 * none against the way the game turned it. Angles in 4096ths of a turn */
int port_tracking_extra_turn(int facing, int target, int turned, int pace);

/* how far ahead of the player, along one axis, a shot is aimed: his speed along it (units a tick), the shot's way to him
 * and its speed. 0 for what hardly flies (breath, clouds) */
int port_shot_lead(int player_speed, int distance, int shot_speed);

#ifdef __cplusplus
}
#endif

#endif
