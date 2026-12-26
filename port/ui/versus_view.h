// Versus mode's controls window and its menus' button prompts (docs/VERSUS.md "The controls window"), on the HUD's canvas
// for its 640-wide menus. What to show comes from the game (game/units/vs/vs_moves.c). Main thread (the menus').
#ifndef PORT_UI_VERSUS_VIEW_H
#define PORT_UI_VERSUS_VIEW_H

namespace hud {
class Canvas;
}

// something would show now
bool versus_view_wanted();
// on a canvas of the 640-wide screen
void versus_view_draw(hud::Canvas &canvas);

#endif
