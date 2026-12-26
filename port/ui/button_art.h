// Every button picture the port's prompts show (the F1 menu, the setup, the save screens, the hint, the Guide, the
// automap, versus mode), in the game's own style: Shadow Tower's BUTTON configuration draws a controller as small grey
// pixel buttons (game_art.h pad-*), and an Xbox's, a Nintendo's, the keyboard's and the mouse's are drawn as those are.
//
// The blanks. The game has no button without a mark on it, so the template is made from the ones it has, at run time
// from the player's disc (nothing of the game's is carried): the round one from Triangle, Circle, Square and Cross
// (at each pixel, what the buttons without a mark there show), the plate from L1, L2, R1 and R2 (under the letters,
// the shading between the rows above and below them). A plate is made any width: its ends kept, its middle resampled.
// A mark is then drawn on: a coloured letter or sign in the four shades the game's symbols have, or pale
// letters (button_letters.h; the dark ones of the game's plates are hard to read at this size).
//
// The pictures, by name (each at the game's own pixel size, 16 high; drawn larger in whole pixels):
//   blank-round          the round button without a mark, 16 x 16
//   blank-plate:W        the plate without letters, W (12..96) x 16
//   pad:LOOK:BUTTON      a controller's button (pad_glyphs.h: "pad:xbox:leftshoulder")
//   key:W:HEX            a keyboard key, W wide, its label as hex ("key:36:454E544552")
//   mouse:BUTTON         a mouse, 12 x 16, with left, right, middle, x1, x2, wheelup or wheeldown lit
// Main thread (the menus'). No RmlUi, ImGui or SDL here (port/ui/tests/test_button_art.cpp checks it).
#ifndef PORT_UI_BUTTON_ART_H
#define PORT_UI_BUTTON_ART_H

#include <optional>
#include <string_view>

#include "game_art.h"

namespace player_menu {

// The picture of that name made from a VRAM the menu art is in; nullopt for a name that is none
std::optional<ArtImage> draw_button_art(const Vram &vram, std::string_view name);

// The same from the disc's art (game_art.h disc_vram); nullopt also when the disc has none
std::optional<ArtImage> button_art(std::string_view name);

} // namespace player_menu

#endif
