// What a key, mouse button or controller button is drawn as: a key as wide as on a keyboard with its label on it, a
// mouse with that button lit, or a controller's button in the look the prompts use now, all in the game's own style
// (button_art.h draws the pictures named here).
// Pure: no RmlUi, SDL or disc here (port/ui/tests/test_player_menu.cpp checks it).
#ifndef PORT_UI_KEY_CAPS_H
#define PORT_UI_KEY_CAPS_H

#include <string>
#include <string_view>

#include "pad_glyphs.h"

namespace player_menu {

struct KeyCap {
    std::string picture; // its name (button_art.h): "key:16:57", "pad:xbox:a", "mouse:left"; empty: nothing
    int width = 0;       // in dp (game pixels), its picture's
    int height = 16;
};

// A binding's name as port_controls_binding gives it ("W", "Return", "Left Ctrl", "Mouse Left", "Wheel Up",
// "Pad a", "Pad leftshoulder"); an empty name gives an empty picture. A controller's button in the look the prompts
// use now (pad_glyphs.h current_pad_look), or in the look given
KeyCap key_cap(std::string_view name);
KeyCap key_cap(std::string_view name, PadLook look);

// The words on a keyboard's key ("ENTER", "W", an arrow's character: button_letters.h), six letters at most
std::string key_label(std::string_view name);

// A key, mouse button or controller button in the menu's pages (menu.rcss kc), by its binding's name; empty for an
// empty name
std::string key_rml(std::string_view name);

} // namespace player_menu

#endif
