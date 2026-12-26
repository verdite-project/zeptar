// What the port shows over play and over the game's menus as part of its picture (docs/ON_SCREEN.md): the FPS counter, the
// hint of the F1 key, the extended stats, versus mode's prompts and window; and the Load and Save
// screens, alone. The renderer asks for it before each picture
// (port/render/render.h, render_set_hud). Main thread (the menus').
#ifndef PORT_UI_HUD_VIEW_H
#define PORT_UI_HUD_VIEW_H

extern "C" {
#include "../render/render.h"
}

// for a picture `aspect` wide a row high; `fps`: the counter's number, 0 without a counter. nullptr: nothing to show
const RHudPicture *hud_view_draw(double aspect, float fps);
// the Load and Save screens over the oracle's picture, which has nothing else of these (port/platform/osd.h port_osd_set_menu):
// `rgba` is the 4:3 screen in w x h
void hud_view_draw_on_oracle(unsigned char *rgba, int w, int h);

#endif
