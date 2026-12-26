// The button pictures in the game's own style (port/ui/button_art.h)
#include "button_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "button_letters.h"
#include "pad_glyphs.h"

namespace player_menu {

namespace {

constexpr int cell = 16; // a button's cell on the game's page, and every picture's height

// ---- The blanks ---------------------------------------------------------------------------------------------------
// A blank as the page's palette indices, 0 see-through
struct Blank {
    int width = 0;
    std::vector<uint8_t> index = {};
    MenuClut clut = MenuClut::grey;

    uint8_t at(int x, int y) const {
        return index[size_t(y) * size_t(width) + size_t(x)];
    }
};

// Where the four round buttons and the four plates are on the page (their row is v 128)
constexpr int buttons_v = 128;
constexpr std::array<int, 4> round_u = {0, 16, 32, 48};
constexpr std::array<int, 4> plate_u = {128, 160, 192, 224};
constexpr int first_symbol_index = 12; // (the round buttons' marks are the palette's last four)

// The four buttons' indices at one place of their cells, in order; for the round ones, without the marks'
std::vector<uint8_t> bare_texels(const Vram &vram, const std::array<int, 4> &cells, int x, int y, int below) {
    std::vector<uint8_t> found;
    for (int u : cells) {
        int index = menu_texel(vram, u + x, buttons_v + y);
        if (index < below) {
            found.push_back(uint8_t(index));
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}

Blank round_blank(const Vram &vram) {
    Blank blank{cell, std::vector<uint8_t>(size_t(cell) * cell), MenuClut::green};
    for (int y = 0; y < cell; y++) {
        for (int x = 0; x < cell; x++) {
            std::vector<uint8_t> bare = bare_texels(vram, round_u, x, y, first_symbol_index);
            uint8_t left = x > 0 ? blank.at(x - 1, y) : uint8_t(0);
            // (every button marked here: as the pixel before it)
            blank.index[size_t(y) * cell + size_t(x)] = bare.empty() ? left : bare[bare.size() / 2];
        }
    }
    return blank;
}

// The plate in its 32-wide cell: columns 3 to 27; its letters stand between two rows that have none
constexpr int plate_left = 3, plate_width = 25;
constexpr int above_letters = 3, below_letters = 11;

Blank plate_blank(const Vram &vram) {
    Blank blank{plate_width, std::vector<uint8_t>(size_t(plate_width) * cell), MenuClut::grey};
    auto plain = [&](int x, int y) { return int(menu_texel(vram, plate_u[0] + plate_left + x, buttons_v + y)); };
    for (int y = 0; y < cell; y++) {
        for (int x = 0; x < plate_width; x++) {
            int index = plain(x, y);
            if (y > above_letters && y < below_letters) {
                float down = float(y - above_letters) / float(below_letters - above_letters);
                float between = float(plain(x, above_letters)) * (1.0f - down) + float(plain(x, below_letters)) * down;
                int shade = int(std::lround(between));
                // (the game's own pixel where one of the four has no letter: the lightest, when it is the shade)
                int lightest = bare_texels(vram, plate_u, plate_left + x, y, 16).front();
                index = std::abs(lightest - shade) <= 1 ? lightest : shade;
            }
            blank.index[size_t(y) * plate_width + size_t(x)] = uint8_t(index);
        }
    }
    return blank;
}

// The plate `width` wide: its bevelled ends as they are, the middle's columns spread or closed up between them
Blank plate_of_width(const Blank &plate, int width) {
    constexpr int end = 3;
    Blank out{width, std::vector<uint8_t>(size_t(width) * cell), plate.clut};
    for (int x = 0; x < width; x++) {
        int from = x;
        if (x >= width - end) {
            from = plate.width - (width - x);
        } else if (x >= end) {
            float along = (float(x - end) + 0.5f) / float(width - 2 * end);
            from = end + int(along * float(plate.width - 2 * end));
        }
        for (int y = 0; y < cell; y++) {
            out.index[size_t(y) * size_t(width) + size_t(x)] = plate.at(from, y);
        }
    }
    return out;
}

// ---- Drawing on them ----------------------------------------------------------------------------------------------
ArtImage empty_image(int width) {
    ArtImage image;
    image.width = width;
    image.height = cell;
    image.rgba.assign(size_t(width) * cell * 4, 0);
    return image;
}

void put(ArtImage &image, int x, int y, MenuColour colour) {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height) {
        return;
    }
    uint8_t *out = &image.rgba[(size_t(y) * size_t(image.width) + size_t(x)) * 4];
    out[0] = colour.r;
    out[1] = colour.g;
    out[2] = colour.b;
    out[3] = 255;
}

ArtImage painted(const Vram &vram, const Blank &blank) {
    ArtImage image = empty_image(blank.width);
    for (int y = 0; y < cell; y++) {
        for (int x = 0; x < blank.width; x++) {
            if (int index = blank.at(x, y)) {
                put(image, x, y, menu_colour(vram, blank.clut, index));
            }
        }
    }
    return image;
}

constexpr int engraved_index = 14; // (the grey palette's near black)

MenuColour engraved(const Vram &vram) {
    return menu_colour(vram, MenuClut::grey, engraved_index);
}

// The letters of the plates drawn here: pale, as the game's dark ones are hard to read on the plate's violet grey at
// this size
constexpr MenuColour plate_ink = {248, 248, 255};

// Letters in the middle, on the rows the game's plates have theirs on
void write_letters(ArtImage &image, std::string_view letters, MenuColour ink) {
    constexpr int top = 4;
    int left = (image.width - button_letters_width(letters)) / 2;
    for (Point p : button_letters_ink(letters)) {
        put(image, left + p.x, top + p.y, ink);
    }
}

// A mark's four shades, light to dark: the game's own for its blue, orange and green; a yellow and a pale grey made as
// they are
std::array<MenuColour, 4> shades(const Vram &vram, PadInk ink) {
    auto game_shades = [&](MenuClut clut) {
        std::array<MenuColour, 4> out;
        for (int i = 0; i < 4; i++) {
            out[size_t(i)] = menu_colour(vram, clut, first_symbol_index + i);
        }
        return out;
    };
    switch (ink) {
    case PadInk::blue:
        return game_shades(MenuClut::blue);
    case PadInk::red:
        return game_shades(MenuClut::orange);
    case PadInk::green:
        return game_shades(MenuClut::green);
    case PadInk::yellow:
        return {{{248, 216, 96}, {232, 192, 72}, {208, 168, 56}, {184, 144, 40}}};
    case PadInk::pale:
        return {{{176, 176, 200}, {160, 160, 184}, {144, 144, 168}, {128, 128, 152}}};
    case PadInk::engraved:
        break;
    }
    std::array<MenuColour, 4> dark;
    dark.fill(engraved(vram));
    return dark;
}

// The marks on a round button, eight rows as the game's symbols are
constexpr int sign_rows = 8;
struct Sign {
    std::string_view name;
    const char *rows[sign_rows];
};

// clang-format off
constexpr Sign signs[] = {
    {"A", {"..##..", "..##..", ".#..#.", ".#..#.", "#....#", "######", "#....#", "#....#"}},
    {"B", {"#####.", "#....#", "#....#", "#####.", "#....#", "#....#", "#....#", "#####."}},
    {"X", {"#....#", "#....#", ".#..#.", "..##..", "..##..", ".#..#.", "#....#", "#....#"}},
    {"Y", {"#....#", "#....#", ".#..#.", ".#..#.", "..##..", "..##..", "..##..", "..##.."}},
    {"plus", {"...##...", "...##...", "...##...", "########", "########", "...##...", "...##...", "...##..."}},
    {"minus", {"........", "........", "........", "########", "########", "........", "........", "........"}},
    {"menu", {"........", "########", "........", "........", "########", "........", "........", "########"}},
    {"view", {"######..", "#....#..", "#.######", "#.#....#", "###....#", "..#....#", "..#....#", "..######"}},
};
// clang-format on

const Sign *sign_named(std::string_view name) {
    for (const Sign &sign : signs) {
        if (sign.name == name) {
            return &sign;
        }
    }
    return nullptr;
}

// A sign in the middle of a round button: lightest at the middle, where the button shines, as the game's Cross is
void draw_sign(ArtImage &image, const Vram &vram, const Sign &sign, PadInk ink) {
    constexpr int top = 4;
    std::array<MenuColour, 4> shade = shades(vram, ink);
    int left = (cell - int(std::strlen(sign.rows[0]))) / 2;
    for (int y = 0; y < sign_rows; y++) {
        for (int x = 0; sign.rows[y][x] != 0; x++) {
            if (sign.rows[y][x] != '#') {
                continue;
            }
            float dx = float(left + x) - 7.5f, dy = float(top + y) - 7.5f;
            int step = std::min(3, int(std::sqrt(dx * dx + dy * dy) / 2.0f));
            put(image, left + x, top + y, shade[size_t(step)]);
        }
    }
}

// A piece of the game's in the picture's middle; `at` its left edge
void place(ArtImage &image, const ArtImage &piece, int at) {
    for (int y = 0; y < std::min(cell, piece.height); y++) {
        for (int x = 0; x < piece.width; x++) {
            const uint8_t *in = &piece.rgba[(size_t(y) * size_t(piece.width) + size_t(x)) * 4];
            if (in[3] != 0) {
                put(image, at + x, y, {in[0], in[1], in[2]});
            }
        }
    }
}

std::optional<ArtImage> pad_button(const Vram &vram, const PadGlyph &glyph) {
    switch (glyph.body) {
    case PadBody::game_piece: {
        std::optional<ArtImage> piece = cut_game_art(vram, glyph.mark);
        if (!piece) {
            return std::nullopt;
        }
        ArtImage image = empty_image(glyph.width);
        // (a shoulder's cell has more air on its right: the plate's own columns)
        place(image, *piece, piece->width > cell ? -plate_left : 0);
        return image;
    }
    case PadBody::two_pieces: { // (the d-pad's two ends of an axis, side by side)
        std::string_view both = glyph.mark;
        size_t gap = both.find(' ');
        std::optional<ArtImage> one = cut_game_art(vram, both.substr(0, gap));
        std::optional<ArtImage> other = cut_game_art(vram, both.substr(gap + 1));
        if (!one || !other) {
            return std::nullopt;
        }
        ArtImage image = empty_image(glyph.width);
        place(image, *one, 0);
        place(image, *other, glyph.width - cell);
        return image;
    }
    case PadBody::round: {
        ArtImage image = painted(vram, round_blank(vram));
        if (const Sign *sign = sign_named(glyph.mark)) {
            draw_sign(image, vram, *sign, glyph.ink);
        } else {
            write_letters(image, glyph.mark, shades(vram, glyph.ink)[0]);
        }
        return image;
    }
    case PadBody::plate: {
        ArtImage image = painted(vram, plate_of_width(plate_blank(vram), glyph.width));
        write_letters(image, glyph.mark, plate_ink);
        return image;
    }
    }
    return std::nullopt;
}

// ---- The mouse ----------------------------------------------------------------------------------------------------
// The game has none: a small body shaded as its buttons are. '.' nothing, 'o' the rim, '#' the body, '-' a groove;
// l r m the buttons and the wheel, 1 2 the side buttons (body when not lit)
constexpr int mouse_width = 12;
constexpr const char *mouse_rows[cell] = {
    "............", "...oooooo...", "..ollmmrro..", ".olll--rrro.", ".olllmmrrro.", ".olllmmrrro.",
    ".olll--rrro.", ".o--------o.", "22#########o", "22#########o", "o##########o", "11#########o",
    "11#########o", ".o########o.", "..oooooooo..", "............",
};

struct MouseButton {
    std::string_view name;
    char lit;         // its letter in the drawing
    int arrow_from;   // the wheel's: the row its arrow's point is on (0: none)
    int arrow_step;   // and which way the arrow widens
};
constexpr MouseButton mouse_buttons[] = {
    {"left", 'l', 0, 0},      {"right", 'r', 0, 0},      {"middle", 'm', 0, 0},      {"x1", '1', 0, 0},
    {"x2", '2', 0, 0},        {"wheelup", 'm', 9, 1},    {"wheeldown", 'm', 12, -1},
};

ArtImage mouse(const Vram &vram, const MouseButton &button) {
    ArtImage image = empty_image(mouse_width);
    std::array<MenuColour, 4> lit = shades(vram, PadInk::red);
    for (int y = 0; y < cell; y++) {
        for (int x = 0; x < mouse_width; x++) {
            char c = mouse_rows[y][x];
            if (c == '.') {
                continue;
            }
            if (c == button.lit) {
                put(image, x, y, lit[size_t(std::clamp(y / 2 - 1, 0, 2))]);
                continue;
            }
            // (the rim dark, the body lightest above its middle, as the round button)
            float dx = (float(x) - 5.5f) * 1.2f, dy = float(y) - 6.5f;
            int body = std::clamp(2 + int(std::sqrt(dx * dx + dy * dy)), 2, 9);
            bool rim = c == 'o' || x == 0;
            put(image, x, y, menu_colour(vram, MenuClut::grey, rim ? 11 : c == '-' ? 12 : body));
        }
    }
    for (int i = 0; i < 3 && button.arrow_step != 0; i++) {
        for (int x = 5 - i; x <= 6 + i; x++) {
            put(image, x, button.arrow_from + i * button.arrow_step, lit[0]);
        }
    }
    return image;
}

// ---- The names ----------------------------------------------------------------------------------------------------
constexpr int least_plate = 12, most_plate = 96;

// The text after a prefix; nullopt without it
std::optional<std::string_view> after(std::string_view name, std::string_view prefix) {
    return name.starts_with(prefix) ? std::optional(name.substr(prefix.size())) : std::nullopt;
}

// A whole number of up to three digits; nullopt for anything else
std::optional<int> number(std::string_view text) {
    if (text.empty() || text.size() > 3) {
        return std::nullopt;
    }
    int n = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        n = n * 10 + (c - '0');
    }
    return n;
}

std::optional<int> plate_width_of(std::string_view text) {
    std::optional<int> width = number(text);
    return width && *width >= least_plate && *width <= most_plate ? width : std::nullopt;
}

int hex_digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

std::optional<std::string> from_hex(std::string_view hex) {
    if (hex.empty() || hex.size() % 2 != 0) {
        return std::nullopt;
    }
    std::string text;
    for (size_t i = 0; i < hex.size(); i += 2) {
        int high = hex_digit(hex[i]), low = hex_digit(hex[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        text += char(high * 16 + low);
    }
    return text;
}

std::optional<ArtImage> key(const Vram &vram, std::string_view rest) {
    size_t colon = rest.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    std::optional<int> width = plate_width_of(rest.substr(0, colon));
    std::optional<std::string> label = from_hex(rest.substr(colon + 1));
    if (!width || !label || !button_letters_have(*label)) {
        return std::nullopt;
    }
    ArtImage image = painted(vram, plate_of_width(plate_blank(vram), *width));
    write_letters(image, *label, plate_ink);
    return image;
}

} // namespace

std::optional<ArtImage> draw_button_art(const Vram &vram, std::string_view name) {
    if (name == "blank-round") {
        return painted(vram, round_blank(vram));
    }
    if (std::optional<std::string_view> rest = after(name, "blank-plate:")) {
        std::optional<int> width = plate_width_of(*rest);
        return width ? std::optional(painted(vram, plate_of_width(plate_blank(vram), *width))) : std::nullopt;
    }
    if (std::optional<std::string_view> rest = after(name, "key:")) {
        return key(vram, *rest);
    }
    if (std::optional<std::string_view> rest = after(name, "mouse:")) {
        for (const MouseButton &button : mouse_buttons) {
            if (*rest == button.name) {
                return mouse(vram, button);
            }
        }
        return std::nullopt;
    }
    std::optional<PadGlyph> glyph = pad_glyph_of_picture(name);
    return glyph ? pad_button(vram, *glyph) : std::nullopt;
}

std::optional<ArtImage> button_art(std::string_view name) {
    const Vram *vram = disc_vram();
    return vram != nullptr ? draw_button_art(*vram, name) : std::nullopt;
}

} // namespace player_menu
