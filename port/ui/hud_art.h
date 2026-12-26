// The game's own art on the HUD's canvas (hud_canvas.h): its window, its buttons, its lit lens, off the player's disc
// (game_art.h, button_art.h; each cut once). Without the art nothing is drawn. Main thread (the menus').
#ifndef PORT_UI_HUD_ART_H
#define PORT_UI_HUD_ART_H

#include <string_view>

#include "hud_canvas.h"

namespace hud {

// ui_draw_window's window (w 32..640, h 64..480) over a black wash of `wash` (0..255)
void window(Canvas &canvas, int x, int y, int w, int h, int wash);
// the button a binding's name is ("X", "Pad x", as port_controls_binding gives it), 16 high, its columns `across` wide;
// a dash for an empty name. Its width
int button(Canvas &canvas, int x, int y, std::string_view binding, int across = 1);
int button_width(std::string_view binding, int across = 1);
// a button and what it does, in the pages' font; where it ends
int prompt(Canvas &canvas, int x, int y, std::string_view binding, std::string_view words);
// the disc's or the port's picture of that name (game_art.h, button_art.h)
void art_at(Canvas &canvas, int x, int y, std::string_view name);
// the pause menu's light under an entry, w x 10
void lens(Canvas &canvas, int x, int y, int w);

} // namespace hud

#endif
