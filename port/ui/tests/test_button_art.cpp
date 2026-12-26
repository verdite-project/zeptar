// The button pictures in the game's own style (port/ui/button_art.h), on a made-up menu page: round buttons and plates
// whose bare look is known, with marks on them
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "button_art.h"
#include "button_letters.h"
#include "key_caps.h"

extern "C" void port_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
}

namespace {

using namespace player_menu;

int failures = 0;

void check(bool ok, const char *what, int line) {
    if (!ok) {
        std::fprintf(stderr, "test_button_art.cpp:%d: %s\n", line, what);
        failures++;
    }
}
#define CHECK(x) check((x), #x, __LINE__)

// ---- The made-up page (game_art.cpp's place for it: VRAM 576,256, its palettes at 544,506..510) --------------------
void set_texel(Vram &vram, int u, int v, int index) {
    uint16_t &word = vram.words[size_t(256 + v) * Vram::width + size_t(576 + u / 4)];
    int shift = u % 4 * 4;
    word = uint16_t((word & ~(15 << shift)) | index << shift);
}

// (each palette entry a colour of its own: red its index, green its palette)
constexpr uint16_t palette_colour(int palette, int index) {
    return uint16_t(index | (palette + 1) << 5 | 1 << 10);
}

// the round button's bare texels, and the plate's, which darken down the rows
int round_bare(int x, int y) {
    bool inside = x >= 1 && x <= 14 && y >= 1 && y <= 14;
    return inside ? 1 + (x + y) % 10 : 0;
}
int plate_bare(int x, int y) {
    bool inside = x >= 3 && x <= 27 && y >= 1 && y <= 14;
    return inside ? 2 + y / 4 : 0;
}

Vram made_up_page() {
    Vram vram;
    for (int palette = 0; palette < 5; palette++) {
        for (int i = 1; i < 16; i++) {
            vram.words[size_t(506 + palette) * Vram::width + size_t(544 + i)] = palette_colour(palette, i);
        }
    }
    for (int y = 0; y < 16; y++) {
        for (int button = 0; button < 8; button++) { // the four round ones, each marked elsewhere, and the d-pad's
            for (int x = 0; x < 16; x++) {
                bool marked = button < 4 && y == 5 + button && x > 4 && x < 11;
                set_texel(vram, button * 16 + x, 128 + y, marked ? 12 + button : round_bare(x, y));
            }
        }
        for (int plate = 0; plate < 4; plate++) { // a letter in the same place on all four
            for (int x = 0; x < 32; x++) {
                bool letter = x >= 8 && x <= 10 && y >= 4 && y <= 10;
                set_texel(vram, 128 + plate * 32 + x, 128 + y, letter ? 11 : plate_bare(x, y));
            }
        }
    }
    return vram;
}

const uint8_t *pixel(const ArtImage &image, int x, int y) {
    return &image.rgba[(size_t(y) * size_t(image.width) + size_t(x)) * 4];
}

int index_at(const ArtImage &image, int x, int y) { // (the colour's red: palette_colour)
    const uint8_t *p = pixel(image, x, y);
    return p[3] == 0 ? 0 : p[0] >> 3;
}

// ---- The tests ----------------------------------------------------------------------------------------------------
void test_blanks(const Vram &vram) {
    std::optional<ArtImage> round = draw_button_art(vram, "blank-round");
    CHECK(round && round->width == 16 && round->height == 16);
    std::optional<ArtImage> plate = draw_button_art(vram, "blank-plate:25");
    CHECK(plate && plate->width == 25 && plate->height == 16);
    if (!round || !plate) {
        return;
    }
    bool round_bare_all = true, plate_bare_all = true;
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            round_bare_all = round_bare_all && index_at(*round, x, y) == round_bare(x, y);
        }
        for (int x = 0; x < 25; x++) { // (under the letters: between the rows round them, to a shade)
            int off = index_at(*plate, x, y) - plate_bare(3 + x, y);
            plate_bare_all = plate_bare_all && off >= -1 && off <= 1;
        }
    }
    CHECK(round_bare_all);
    CHECK(plate_bare_all);
    for (int width : {12, 16, 48, 96}) {
        std::optional<ArtImage> made = draw_button_art(vram, "blank-plate:" + std::to_string(width));
        CHECK(made && made->width == width && index_at(*made, 0, 5) != 0 && index_at(*made, width - 1, 5) != 0);
    }
}

// Every button a prompt can name has a picture as wide as its cap says, and no two buttons of a look the same one
void test_every_button(const Vram &vram) {
    const char *const pad[] = {"a",            "b",             "x",           "y",            "back",
                               "start",        "leftstick",     "rightstick",  "leftshoulder", "rightshoulder",
                               "lefttrigger",  "righttrigger",  "dpupdown",    "dpleftright",  "guide",
                               "misc1",        "paddle1"};
    for (PadLook look : {PadLook::playstation, PadLook::xbox, PadLook::nintendo}) {
        std::vector<std::vector<uint8_t>> seen;
        for (const char *button : pad) {
            KeyCap cap = key_cap(std::string("Pad ") + button, look);
            std::optional<ArtImage> image = draw_button_art(vram, cap.picture);
            CHECK(image && image->width == cap.width && image->height == cap.height);
            // (the made-up page's own pieces are alike: only what is drawn here is told apart)
            std::optional<PadGlyph> glyph = pad_glyph(look, button);
            bool drawn = !glyph || glyph->body == PadBody::round || glyph->body == PadBody::plate;
            if (image && drawn) {
                CHECK(std::find(seen.begin(), seen.end(), image->rgba) == seen.end());
                seen.push_back(image->rgba);
            }
        }
        for (const char *direction : {"dpup", "dpdown", "dpleft", "dpright"}) {
            CHECK(draw_button_art(vram, key_cap(std::string("Pad ") + direction, look).picture).has_value());
        }
    }
    std::vector<std::vector<uint8_t>> mice;
    for (const char *name :
         {"Mouse Left", "Mouse Right", "Mouse Middle", "Mouse X1", "Mouse X2", "Wheel Up", "Wheel Down"}) {
        KeyCap cap = key_cap(name);
        std::optional<ArtImage> image = draw_button_art(vram, cap.picture);
        CHECK(image && image->width == cap.width && std::find(mice.begin(), mice.end(), image->rgba) == mice.end());
        if (image) {
            mice.push_back(image->rgba);
        }
    }
}

// Every kind of key: its label fits inside the plate's edges and is written in the middle
void test_keys(const Vram &vram) {
    for (const char *name : {"W", "Return", "Escape", "Space", "Left Shift", "Left Ctrl", "Up", "Left", "`", "\\", "'",
                             "Keypad *", "Keypad &&", "PageDown", "PrintScreen", "NonUSBackslash", "International 1",
                             "AC Bookmarks", "MediaPlayPause", "VolumeUp"}) {
        KeyCap cap = key_cap(name);
        std::string label = key_label(name);
        std::optional<ArtImage> image = draw_button_art(vram, cap.picture);
        CHECK(image && image->width == cap.width && button_letters_have(label));
        CHECK(button_letters_width(label) + 4 <= cap.width);
        if (!image) {
            continue;
        }
        int inked = 0;
        for (int y = 4; y <= 10; y++) {
            for (int x = 0; x < image->width; x++) {
                inked += index_at(*image, x, y) == 14 ? 1 : 0;
            }
        }
        CHECK(inked == int(button_letters_ink(label).size()));
    }
}

void test_letters() {
    CHECK(button_letters_width("") == 0 && button_letters_width("I") == 3 && button_letters_width("II") == 7);
    for (int c = ' '; c < 127; c++) { // (labels are capitals)
        CHECK(button_letters_have(std::string(1, char(c))) == !(c >= 'a' && c <= 'z'));
    }
    CHECK(!button_letters_have("\xc3"));
    for (Point p : button_letters_ink("SHIFT")) {
        CHECK(p.x >= 0 && p.x < button_letters_width("SHIFT") && p.y >= 0 && p.y < button_letter_rows);
    }
}

void test_no_such_names(const Vram &vram) {
    for (const char *none :
         {"", "nothing", "blank-plate:", "blank-plate:4", "blank-plate:97", "blank-plate:2x", "blank-plate:9999", "key:",
          "key:16", "key:16:", "key:16:5", "key:16:zz", "key:16:01", "key:4:57", "key:999:57", "mouse:", "mouse:x9",
          "pad:", "pad:xbox:", "pad:sega:a", "pad:xbox:paddle1"}) {
        CHECK(!draw_button_art(vram, none));
    }
}

} // namespace

int main() {
    const Vram vram = made_up_page();
    test_blanks(vram);
    test_every_button(vram);
    test_keys(vram);
    test_letters();
    test_no_such_names(vram);
    if (failures == 0) {
        std::printf("st_button_art_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
