// What a key, mouse button or controller button is drawn as: a key as wide as on a keyboard and the label on it, a
// mouse with that button lit, or a controller button as the game's own BUTTON-config picture where it has one. The
// menus draw the keys and the mouse as key_pictures.h's pictures; the map draws the small pixel caps named here in the
// game's own look (map_style.h key).
// Pure: no RmlUi, SDL or disc here (port/ui/tests/test_player_menu.cpp checks it). The pictures are game_art.h's
// generated ones (keycap:W, keycap-arrow:DIR, mouse:BUTTON, stick, dpad) and the disc's pad-* pieces.
#ifndef PORT_UI_KEY_CAPS_H
#define PORT_UI_KEY_CAPS_H

#include <string>
#include <string_view>

#include "pad_glyphs.h"

namespace player_menu {

struct KeyCap {
    std::string picture; // game-art name ("keycap:24", "pad-cross", "mouse:left")
    std::string label;   // the words written on it ("ENTER"), or empty
    int width = 16;      // in dp (game pixels), its picture's width
    int height = 16;
    bool small_label = false; // more than one letter: written smaller, as a keyboard's legends are
    // a controller button in a Kenney look (pad_glyphs.h): its font's class and code point (0: none); its picture is
    // pad_glyph_picture's
    const char *pad_class = nullptr;
    unsigned pad_codepoint = 0;
};

// A binding's name as port_controls_binding gives it ("W", "Return", "Left Ctrl", "Mouse Left", "Wheel Up",
// "Pad a", "Pad leftshoulder"); an empty name gives an empty picture. A controller's button in the look the prompts
// use now (pad_glyphs.h current_pad_look), or in the look given
KeyCap key_cap(std::string_view name);
KeyCap key_cap(std::string_view name, PadLook look);

// A key's width on a keyboard, in dp (16 a key): Return 36, Space 48, Backspace 32, ...; at least wide enough for
// `letters` letters of the label
int key_width(std::string_view name, size_t letters);

} // namespace player_menu

#endif
