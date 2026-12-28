/*
 * Enemy Tracking, the game's side (game/st_tracking.c; port/include/port/enemy_tracking.h). The game's thread.
 */
#ifndef ST_TRACKING_H
#define ST_TRACKING_H

#include <port/enemy_tracking.h>

/* (game/st_overlay.c) the area's creature_step_script for vis_table_a.current, with Enemy Tracking round it */
void st_tracking_step(void (*step_script)(void));

/* (game/st_controls.c) what turned the player's view last */
PortViewTurner st_view_turner(void);
void st_view_turned(PortViewTurner turner); /* (--duel-test's player) */

#endif
