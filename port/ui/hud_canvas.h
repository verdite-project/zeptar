// A picture of the game's HUD pixels to draw on (docs/ON_SCREEN.md): what the port shows over play and over the game's
// menus, in the game's font and art, one art pixel to one of its 240 rows. The renderer lays it over the game's picture
// before the CRT filter (port/render/render.h, RHudPicture).
//
// Pure: pixels in memory. The letters are the disc's (st_names_font_glyph), pictures are the caller's. Everything is
// clipped to the canvas. Main thread (the menus').
#ifndef PORT_UI_HUD_CANVAS_H
#define PORT_UI_HUD_CANVAS_H

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game_art.h"

namespace hud {

inline constexpr int rows = 240;

// The words' colours: the letters' own shades times these
enum class Ink { text, dim, title, good, bad, hot };

// The disc's two fonts: the 320-wide pages' (12 high, most letters 6 wide), and versus mode's on its 640-wide menus
// (10 high, 12 wide; its columns are half as wide on the screen)
enum class Font { page, wide };

struct Colour {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

// How far `text` reaches; small letters are drawn as capitals, a character the font has not as a space
int text_width(Font font, std::string_view text);
// `text` broken at its spaces into lines of at most `width` (Japanese between any letters); a word longer than that has
// a line of its own
std::vector<std::string> wrap(Font font, std::string_view text, int width);

// `text` whole, or as much of its start as fits in `width` with two dots after it
std::string cut_short(Font font, std::string_view text, int width);
// `text` whole, or the part of it in view `ms` after it began to pass by: its start for a second, then on by a letter at a
// time to its end, a second there, and from the start again
std::string passing(Font font, std::string_view text, int width, uint64_t ms);

// Words of one colour, some of them to a row
struct Words {
    Ink ink = Ink::text;
    std::string text;
};
using Row = std::vector<Words>;
inline constexpr int row_gap = 12; // between two of a row
int row_width(Font font, const Row &row);
// `words` in rows of at most `width`, in their order; none is broken
std::vector<Row> flow(Font font, const Row &words, int width);
// one row of at most `width`: the first of `words`, then how many are left out ("+2 MORE")
Row shortened(Font font, const Row &words, int width);

class Canvas {
public:
    // cleared, `columns` wide
    void reset(int columns);
    int width() const { return width_; }
    // nothing was drawn since reset
    bool blank() const { return blank_; }
    // straight alpha, top row first
    std::span<const uint8_t> rgba() const { return pixels_; }

    void fill(int x, int y, int w, int h, Colour colour);
    // each of its columns `across` wide (2: a picture for 320 columns on a canvas of 640)
    void picture(const player_menu::ArtImage &art, int x, int y, int across = 1);
    // its columns resampled to `w`, its rows to `h` (nearest)
    void stretched(const player_menu::ArtImage &art, int x, int y, int w, int h);
    // with a shadow a pixel right and down; where the next letter would go
    int text(Font font, int x, int y, std::string_view text, Ink ink);
    // the same ending at `right`
    void text_right(Font font, int right, int y, std::string_view text, Ink ink);
    // the same around `middle`
    void text_middle(Font font, int middle, int y, std::string_view text, Ink ink);
    // a row of words around `middle`
    void row_middle(Font font, int middle, int y, const Row &row);
    // another canvas over all of this one, its columns stretched to these, at `opacity` 0..1
    void lay(const Canvas &over, float opacity);

private:
    void blend(int x, int y, Colour colour);

    int width_ = 0;
    bool blank_ = true;
    std::vector<uint8_t> pixels_;
};

} // namespace hud

#endif
