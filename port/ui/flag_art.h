// The flags beside the Language row's choices (port/ui/art/flag_*.svg, carried as port/ui/res/flag_*.rgba by
// tools/ui_flags.py), so a player who cannot read the menus' language still finds their own. Each is made at the height it
// is drawn at, as the logo is (logo_art.h). Main thread (the menu's).
#ifndef PORT_UI_FLAG_ART_H
#define PORT_UI_FLAG_ART_H

#include <optional>
#include <string>
#include <string_view>

#include "game_art.h"

namespace player_menu {

// The image source of the flag `country` ("us", "jp"), `height_px` high, for an <img>: "flag:us:14"
std::string flag_source(std::string_view country, int height_px);

// The picture such a source names; nullopt when it is not one, or there is no such flag
std::optional<ArtImage> flag_art(std::string_view source);

} // namespace player_menu

#endif
