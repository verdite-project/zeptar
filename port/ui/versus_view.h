// Versus mode's controls window and its menus' button prompts (docs/VERSUS.md "The controls window"), for the F1 menu's
// ImGui frame (port/ui/menu.cpp). What to show comes from the game (game/units/vs/vs_moves.c).
#ifndef PORT_UI_VERSUS_VIEW_H
#define PORT_UI_VERSUS_VIEW_H

// something would show now
bool versus_view_wanted();
// inside the ImGui frame, under the F1 menu's windows: the picture is w x h
void versus_view_draw(int w, int h);

#endif
