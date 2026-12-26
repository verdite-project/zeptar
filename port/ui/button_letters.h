// The small pixel letters engraved on the button pictures (button_art.h): drawn by hand for Zeptar at the size of the
// ones on the game's own L1 / R1 plates (seven rows, one-pixel strokes), ASCII's capitals, digits and signs, and the
// arrow keys' arrows. A space is a letter's width.
// Pure: no disc, RmlUi or SDL here (port/ui/tests/test_button_art.cpp checks it).
#ifndef PORT_UI_BUTTON_LETTERS_H
#define PORT_UI_BUTTON_LETTERS_H

#include <string_view>
#include <vector>

namespace player_menu {

constexpr int button_letter_rows = 7;
// The arrows' characters (code page 437's)
constexpr char arrow_up = '\x18', arrow_down = '\x19', arrow_right = '\x1a', arrow_left = '\x1b';

struct Point {
    int x, y;
};

// Whether every character of the text has a drawing
bool button_letters_have(std::string_view text);
// How wide the text is, in pixels, a pixel between letters
int button_letters_width(std::string_view text);
// The pixels of the text's ink, from its top left corner; a character without a drawing is a "?"
std::vector<Point> button_letters_ink(std::string_view text);

} // namespace player_menu

#endif
