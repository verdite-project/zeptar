// The F1 menu's logo: "Zeptar", and the same with Rurufon behind it (port/ui/art/, carried as port/ui/res/*.rgba by
// tools/ui_logo.py). ImGui's backends sample without mipmaps, so a picture much larger than it is drawn would
// shimmer: the logo is made at the width it is drawn at. Main thread (the menu's).
#ifndef PORT_UI_LOGO_ART_H
#define PORT_UI_LOGO_ART_H

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "game_art.h"

namespace player_menu {

enum class Logo { word, with_rurufon };

// The image source of a logo `width_px` wide, for an <img>: "logo:rurufon:168"
std::string logo_source(Logo logo, int width_px);

// The picture such a source names; nullopt when it is not one
std::optional<ArtImage> logo_art(std::string_view source);

// A carried picture ("ZRGB", width, height, straight RGBA); nullopt when it is not one or its size is not its pixels'
std::optional<ArtImage> read_carried_picture(std::span<const uint8_t> file);

// The picture in the program's file of that name ("logo.rgba"); nullopt when it has none
std::optional<ArtImage> carried_picture(std::string_view name);

// The picture at `width_px`, its shape kept, each pixel the average of what it covers; as it is when no larger
ArtImage shrunk_to_width(ArtImage image, int width_px);

} // namespace player_menu

#endif
