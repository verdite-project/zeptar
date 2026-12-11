// How the player menu (port/ui/player_menu.h) draws a key, mouse button or controller button: as a picture, the way
// the other ports' menus draw them (a key as a dark key as wide as on a keyboard, its label on it; a mouse button as
// a mouse with that button lit; a controller button as the game's own BUTTON-config picture where it has one).
// Pure: no RmlUi, SDL or disc here (port/ui/tests/test_player_menu.cpp checks it). The pictures are game_art.h's
// generated ones (keycap:W, keycap-arrow:DIR, mouse:BUTTON, stick, dpad) and the disc's pad-* pieces.
#ifndef PORT_UI_KEY_CAPS_H
#define PORT_UI_KEY_CAPS_H

#include <string>
#include <string_view>

namespace player_menu {

struct KeyCap {
    std::string picture; // game-art name ("keycap:24", "pad-cross", "mouse:left")
    std::string label;   // the words written on it ("ENTER"), or empty
    int width = 16;      // in dp (game pixels), its picture's width
    int height = 16;
    bool small_label = false; // more than one letter: written smaller, as a keyboard's legends are
};

// A binding's name as port_controls_binding gives it ("W", "Return", "Left Ctrl", "Mouse Left", "Wheel Up",
// "Pad a", "Pad leftshoulder"); an empty name gives an empty picture
KeyCap key_cap(std::string_view name);

// A key's width on a keyboard, in dp (16 a key): Return 36, Space 48, Backspace 32, ...; at least wide enough for
// `letters` letters of the label
int key_width(std::string_view name, size_t letters);

} // namespace player_menu

#endif
