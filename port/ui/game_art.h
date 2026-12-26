// The game's own menu art, read from the player's disc for the player menu (port/ui/player_menu.h): the pieces
// Shadow Tower's menus are drawn from, decoded at run time. Nothing of the game's is carried in the program.
//
// Where they are: ST.EXE streams FDAT.T member 481 into VRAM (image_stream_update, decomp
// src/game/cd/image_stream.c): 32 KiB buffers of blocks, each an 8-halfword header (a RECT twice) and its 15-bit
// pixels, a block running on into the next buffer, a header never split (fewer than 16 bytes left skips to the next
// buffer), a header of 0xffff ending the file. The menus draw from the 4-bit page at VRAM 576,256 with the CLUTs at
// 544,504 (the window, ui_draw_window), 544,511 (the plates, the slider) and 544,506 (the pad's buttons).
//
// The images, by name (each straight RGBA, rows top first, at the game's own pixel size):
//   window:WxH   a W x H window (in the game's pixels, 32..640 x 64..480) as ui_draw_window lays it: its 16x16
//                tiles at the corners, along the edges and in the middle, flipped as the game flips them, the last
//                row and column at the far edge (over the one before when the size is no multiple of 16); half
//                see-through, as the game blends them. Its darkening wash is the style sheet's.
//   plate-menu   the pause menu's gothic "Menu" (72x24)
//   title-load, title-save  the memory card screen's title, "LOAD DATA", "SAVE DATA" (87x16), light on nothing
//   title-new-game  "NEW GAME" from the same letters of the game's other titles (they have no W: an M turned over)
//   carved:TEXT  TEXT in the titles' letters (16 high), light on nothing; none when they lack one of its characters
//                (has_carved_letters)
//   frame:WxH    that window's frame alone, solid, nothing inside it
//   stone        the stone the game's equip info, arrange and creature book pages stand on (128x240, drawn there at half
//                its width; its left and right edges meet): STAT.T member 5, a TIM
//   arrow-left, arrow-right  the game's cursor arrows (5x9): drawn here
//   slider       the option page's sound bar (96x14), half see-through
//   knob         its knob (5x5)
//   pad-triangle, pad-circle, pad-cross, pad-square, pad-l1, pad-r1, pad-l2, pad-r2  the button pictures the
//                BUTTON configuration shows (16x16; the shoulders 32x16)
//   pad-up, pad-down, pad-left, pad-right  the d-pad's keys there (16x16)
//                (button_art.h draws every other button from these)
//   spot-mid, spot-cap  the preview's backing under the row being changed: drawn here
//   row-lit, row-dim  the pause menu's lens under an entry (126x10): ui_draw_gouraud_quad's trapezoid, black at
//                the top to orange (lit) or blue (dim) at the bottom, added light. Made from the game's recipe
//                (menu_main_draw's points and colours), not read from the disc.
// Main thread (the menu's).
#ifndef PORT_UI_GAME_ART_H
#define PORT_UI_GAME_ART_H

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace player_menu {

// An image: straight (not premultiplied) RGBA, rows top first
struct ArtImage {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

// The PS1's VRAM, 1024 x 512 halfwords, as an image stream leaves it
struct Vram {
    static constexpr int width = 1024, height = 512;
    std::vector<uint16_t> words = std::vector<uint16_t>(size_t(width) * height);

    uint16_t at(int x, int y) const {
        return x >= 0 && x < width && y >= 0 && y < height ? words[size_t(y) * width + size_t(x)] : 0;
    }
};

// The blocks of an image stream (FDAT.T member 481's form) written into a VRAM; nullopt when it is cut short or a
// header is not one (its RECT not twice, or a zero size)
std::optional<Vram> vram_from_image_stream(std::span<const uint8_t> stream);

// Whether "carved:" can write the text: spaces and the letters the game's titles have, either case (no J, K, W, X, Z)
inline constexpr std::string_view carved_prefix = "carved:";
bool has_carved_letters(std::string_view text);

// The picture of a 15-bit TIM (the stone's file) as an opaque image; nullopt when it is not one or is cut short
std::optional<ArtImage> stone_from_tim(std::span<const uint8_t> tim);

// The image of that name (above) cut from a VRAM the menu art is in; nullopt for a name that is none
std::optional<ArtImage> cut_game_art(const Vram &vram, std::string_view name);

// The menus' page itself, for pictures made from its pieces (button_art.h): the 4-bit palette index at texel (u, v),
// and a palette's colour (the pad's: the greys, and the four that end in a symbol's shades, indices 12 to 15)
enum class MenuClut { grey, blue, pink, orange, green };
struct MenuColour {
    uint8_t r, g, b;
};
int menu_texel(const Vram &vram, int u, int v);
MenuColour menu_colour(const Vram &vram, MenuClut clut, int index);

// The disc's menu art as a VRAM, read once, the first time it is asked for; nullptr when the disc has none. Logs why
// once
const Vram *disc_vram();

// The image of that name from the disc (read once, the first time any is asked for); nullopt when the disc has no
// FDAT.T member 481 (the stone: no STAT.T member 5) or the name is none. Logs why once.
std::optional<ArtImage> game_art(std::string_view name);

} // namespace player_menu

#endif
