// What the port shows over play and over the game's menus as part of its picture (docs/ON_SCREEN.md): the FPS counter, the
// hint of the F1 key, the extended stats, versus mode's prompts and window. The renderer asks for it before each picture
// (port/render/render.h, render_set_hud). Main thread (the menus').
#ifndef PORT_UI_HUD_VIEW_H
#define PORT_UI_HUD_VIEW_H

extern "C" {
#include "../render/render.h"
}

// for a picture `aspect` wide a row high; `fps`: the counter's number, 0 without a counter. nullptr: nothing to show
const RHudPicture *hud_view_draw(double aspect, float fps);

#endif
