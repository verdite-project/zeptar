/*
 * Merged Equipment, the game's side (game/st_merged_equip.c; port/include/port/merged_equip.h). The game's thread.
 */
#ifndef ST_MERGED_EQUIP_H
#define ST_MERGED_EQUIP_H

#include <port/controls.h>

/* (game/st_menu_mouse.c) what the merged screen has under (x, y) that the game's equip info has not; 0: nothing, or the
 * setting is off, and the game's own entries hold */
int st_merged_equip_mouse(int x, int y, StMenuMouse *q);

/* and x as the game's entries on the figure's half have it: in a widescreen picture that half is moved to the left */
int st_merged_equip_figure_x(int x);

#endif
