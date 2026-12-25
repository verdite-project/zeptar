// The game's menu art from the disc (port/ui/game_art.h)
#include "game_art.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

extern "C" {
#include <port/disc.h>
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace player_menu {

namespace {

// ---- The image stream -------------------------------------------------------------------------------------------
constexpr size_t stream_buffer = 0x8000; // image_stream_update's 32 KiB, sixteen sectors
constexpr size_t header_bytes = 16;

uint16_t le16(std::span<const uint8_t> bytes, size_t at) {
    return uint16_t(bytes[at] | bytes[at + 1] << 8);
}

// A block still to be written: its rectangle, the rows already written
struct Block {
    int x = 0, y = 0, w = 0, h = 0;
    int rows_done = 0;
};

// Writes rows of `block` from `bytes` (whole rows only); how many bytes it took
size_t write_rows(Vram &vram, Block &block, std::span<const uint8_t> bytes) {
    size_t row_bytes = size_t(block.w) * 2;
    size_t rows = std::min(bytes.size() / row_bytes, size_t(block.h - block.rows_done));
    for (size_t r = 0; r < rows; r++) {
        int y = block.y + block.rows_done + int(r);
        for (int x = 0; x < block.w; x++) {
            int vx = block.x + x;
            if (vx < Vram::width && y < Vram::height) {
                vram.words[size_t(y) * Vram::width + size_t(vx)] = le16(bytes, r * row_bytes + size_t(x) * 2);
            }
        }
    }
    block.rows_done += int(rows);
    return rows * row_bytes;
}

// ---- Cutting the pieces -----------------------------------------------------------------------------------------
// The menus' page (ui_draw_image's tpage for VRAM x 576..639, y 256..511), 4 bits a texel
constexpr int page_x = 576, page_y = 256;
constexpr int clut_x = 544;
constexpr int clut_window = 504, clut_plates = 511, clut_grey = 506;
// the pad's colours: clut 510 - level (menu_button_config_draw), the PlayStation's own for each button
constexpr int clut_blue = 507, clut_pink = 508, clut_orange = 509, clut_green = 510;

// How the game blends a piece
enum class Blend {
    opaque, // ui_draw_image mode 0
    half,   // semi-transparent, abr 0: half the texel over half the screen
};

// texel (u, v) of the page through a CLUT: 0 is see-through (the PS1's transparent black)
uint16_t texel(const Vram &vram, int u, int v, int clut_y) {
    uint16_t word = vram.at(page_x + u / 4, page_y + v);
    int index = (word >> ((u % 4) * 4)) & 15;
    return vram.at(clut_x + index, clut_y);
}

// A colour as straight RGBA, as the game would blend it
void put(uint8_t *out, uint16_t colour, Blend blend) {
    if (colour == 0) {
        std::memset(out, 0, 4);
        return;
    }
    int rgb[3] = {(colour & 31) << 3, (colour >> 5 & 31) << 3, (colour >> 10 & 31) << 3};
    bool semi = (colour & 0x8000) != 0;
    for (int c = 0; c < 3; c++) {
        out[c] = uint8_t(rgb[c]);
    }
    out[3] = blend == Blend::half && semi ? 128 : 255;
}

enum Flip { no_flip = 0, flip_h = 1, flip_v = 2 };

// The w x h texels at (u, v) through a CLUT into image at (x, y), flipped as the game flips them
void blit(ArtImage &image, int x, int y, const Vram &vram, int u, int v, int w, int h, int clut_y, Blend blend,
          int flip = no_flip) {
    for (int ty = 0; ty < h; ty++) {
        for (int tx = 0; tx < w; tx++) {
            int su = u + ((flip & flip_h) ? w - 1 - tx : tx);
            int sv = v + ((flip & flip_v) ? h - 1 - ty : ty);
            uint8_t *out = &image.rgba[(size_t(y + ty) * size_t(image.width) + size_t(x + tx)) * 4];
            put(out, texel(vram, su, sv, clut_y), blend);
        }
    }
}

ArtImage blank(int w, int h) {
    ArtImage image;
    image.width = w;
    image.height = h;
    image.rgba.assign(size_t(w) * size_t(h) * 4, 0);
    return image;
}

ArtImage piece(const Vram &vram, int u, int v, int w, int h, int clut_y, Blend blend) {
    ArtImage image = blank(w, h);
    blit(image, 0, 0, vram, u, v, w, h, clut_y, blend);
    return image;
}

// ui_draw_window (decomp src/game/ui/ui_draw.c) for a w x h window: its tiles' VRAM x (u = (x - 576) * 4, v 144)
// where it puts them, in its order
ArtImage window(const Vram &vram, int w, int h) {
    const int tile = 16, v = 144;
    auto u = [](int vram_x) { return (vram_x - page_x) * 4; };
    ArtImage image = blank(w, h);
    auto put_tile = [&](int x, int y, int vram_x, int flip) {
        blit(image, x, y, vram, u(vram_x), v, tile, tile, clut_window, Blend::half, flip);
    };
    put_tile(0, 0, 612, no_flip); // the corners, and the bevel's ends under and over them
    put_tile(0, h - tile, 612, flip_v);
    put_tile(w - tile, 0, 620, no_flip);
    put_tile(w - tile, h - tile, 620, flip_v);
    put_tile(0, tile, 604, no_flip);
    put_tile(0, h - 2 * tile, 604, flip_v);
    put_tile(w - tile, tile, 596, no_flip);
    put_tile(w - tile, h - 2 * tile, 596, flip_v);
    // (the last row and column at the far edge, over the one before when the size is no multiple of 16)
    auto row_y = [&](int y) { return std::min(y, h - 3 * tile); };
    auto column_x = [&](int x) { return std::min(x, w - 2 * tile); };
    for (int y = 2 * tile; y < h - 2 * tile; y += tile) { // the sides
        put_tile(0, row_y(y), 624, flip_h);
        put_tile(w - tile, row_y(y), 624, no_flip);
    }
    for (int x = tile; x < w - tile; x += tile) { // the top and bottom, the bevel
        put_tile(column_x(x), 0, 616, no_flip);
        put_tile(column_x(x), h - tile, 616, flip_v);
        put_tile(column_x(x), tile, 608, no_flip);
        put_tile(column_x(x), h - 2 * tile, 608, flip_v);
    }
    for (int y = 2 * tile; y < h - 2 * tile; y += tile) { // the middle
        for (int x = tile; x < w - tile; x += tile) {
            put_tile(column_x(x), row_y(y), 600, no_flip);
        }
    }
    return image;
}

// "window:WxH": its size, when in range
std::optional<std::pair<int, int>> window_size(std::string_view name) {
    const std::string_view prefix = "window:";
    if (name.substr(0, prefix.size()) != prefix) {
        return std::nullopt;
    }
    int w = 0, h = 0;
    size_t i = prefix.size();
    for (; i < name.size() && name[i] >= '0' && name[i] <= '9' && w < 10000; i++) {
        w = w * 10 + (name[i] - '0');
    }
    if (i >= name.size() || name[i] != 'x') {
        return std::nullopt;
    }
    for (i++; i < name.size() && name[i] >= '0' && name[i] <= '9' && h < 10000; i++) {
        h = h * 10 + (name[i] - '0');
    }
    if (i != name.size() || w < 32 || w > 640 || h < 64 || h > 480) {
        return std::nullopt;
    }
    return std::pair{w, h};
}

// menu_main_draw's lens: a trapezoid 78 wide at the top and 126 at the bottom, 10 high, black at the top to `to` at
// the bottom, added light (straight alpha: the colour at its full strength, the alpha its brightness; an untextured
// polygon's 128 is half of full light)
ArtImage lens(const uint8_t to[3]) {
    const int w = 126, h = 10, top_inset = 24; // (196 - 172 = 24 on either side)
    ArtImage image = blank(w, h);
    int top = std::max({int(to[0]), int(to[1]), int(to[2]), 1});
    for (int y = 0; y < h; y++) {
        float t = float(y) / float(h - 1);
        float inset = float(top_inset) * (1.0f - t);
        for (int x = 0; x < w; x++) {
            // the edges' coverage, for a smooth slope
            float cover = std::clamp(std::min(float(x) + 0.5f - inset, float(w) - inset - (float(x) + 0.5f)) + 0.5f,
                                     0.0f, 1.0f);
            uint8_t *out = &image.rgba[(size_t(y) * w + size_t(x)) * 4];
            for (int c = 0; c < 3; c++) {
                out[c] = uint8_t(to[c] * 255 / top);
            }
            out[3] = uint8_t(std::lround(float(top) * t * cover));
        }
    }
    return image;
}

// ---- Pictures the menu draws itself (no disc): keys, the mouse, a stick, the d-pad, the row's glow -------------
void set_px(ArtImage &image, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height) {
        return;
    }
    uint8_t *out = &image.rgba[(size_t(y) * size_t(image.width) + size_t(x)) * 4];
    out[0] = r;
    out[1] = g;
    out[2] = b;
    out[3] = a;
}

// an 8 x 8 arrow pointing up, '#' drawn
const char *const arrow_up[8] = {"...##...", "..####..", ".######.", "########",
                                 "...##...", "...##...", "...##...", "........"};

// the arrow turned to `dir` (up, down, left, right), its pixel (x, y) drawn?
bool arrow_at(std::string_view dir, int x, int y) {
    if (dir == "down") {
        y = 7 - y;
    } else if (dir == "left") {
        std::swap(x, y);
    } else if (dir == "right") {
        std::swap(x, y);
        y = 7 - y; // (left's mirror: the point on the right)
    }
    return arrow_up[y][x] == '#';
}

// A key seen a little from above, w x 16: a dark rim, its top face lighter at the top, the front below it
ArtImage keycap(int w) {
    const int h = 16;
    ArtImage image = blank(w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            bool corner = (x == 0 || x == w - 1) && (y == 0 || y == h - 1);
            if (corner) {
                continue;
            }
            bool rim = x == 0 || x == w - 1 || y == 0 || y == h - 1;
            if (rim) {
                set_px(image, x, y, 10, 10, 12);
            } else if (y <= 12) {
                int shade = 66 - (y - 1) * 18 / 11; // the face: 66 at the top to 48
                if (y == 1) {
                    shade = 92; // (its lit top edge)
                }
                set_px(image, x, y, uint8_t(shade), uint8_t(shade), uint8_t(shade + 4));
            } else {
                set_px(image, x, y, 28, 28, 31); // the front
            }
        }
    }
    return image;
}

ArtImage keycap_arrow(std::string_view dir) {
    ArtImage image = keycap(16);
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            if (arrow_at(dir, x, y)) {
                set_px(image, 4 + x, 3 + y, 224, 224, 224);
            }
        }
    }
    return image;
}

// A mouse, 12 x 16, the button named lit in the menu's orange (left, right, middle, x1, x2, wheelup, wheeldown)
ArtImage mouse(std::string_view button) {
    const int w = 12, h = 16;
    ArtImage image = blank(w, h);
    auto inside = [&](int x, int y) {
        // a rounded body: the corners cut by two pixels at the bottom, one at the top
        if ((y == 0 || y == h - 1) && (x == 0 || x == w - 1)) {
            return false;
        }
        if (y >= h - 2 && (x == 0 || x == w - 1)) {
            return false;
        }
        if (y == h - 1 && (x == 1 || x == w - 2)) {
            return false;
        }
        return true;
    };
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (!inside(x, y)) {
                continue;
            }
            bool edge = !inside(x - 1, y) || !inside(x + 1, y) || !inside(x, y - 1) || !inside(x, y + 1) ||
                        x == 0 || x == w - 1 || y == 0 || y == h - 1;
            if (edge || y == 6 || (x == 5 && y < 6) || (x == 6 && y < 6)) {
                set_px(image, x, y, 150, 150, 156);
            } else {
                set_px(image, x, y, 40, 40, 44);
            }
        }
    }
    auto lit = [&](int x0, int y0, int x1, int y1) {
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                set_px(image, x, y, 248, 128, 0);
            }
        }
    };
    if (button == "left") {
        lit(1, 1, 4, 5);
    } else if (button == "right") {
        lit(7, 1, 10, 5);
    } else if (button == "middle" || button == "wheelup" || button == "wheeldown") {
        lit(5, 1, 6, 4);
        if (button != "middle") {
            // a small arrow under the wheel, which way it turns
            bool up = button == "wheelup";
            for (int i = 0; i < 3; i++) {
                int y = up ? 9 + i : 11 - i;
                lit(5 - i, y, 6 + i, y);
            }
        }
    } else if (button == "x1") {
        lit(0, 10, 1, 12);
    } else if (button == "x2") {
        lit(0, 7, 1, 9);
    }
    return image;
}

// A stick seen from above (L3, R3: its name is written over it), 16 x 16
ArtImage stick() {
    const int n = 16;
    ArtImage image = blank(n, n);
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            float dx = float(x) - 7.5f, dy = float(y) - 7.5f;
            float d = std::sqrt(dx * dx + dy * dy);
            if (d <= 6.6f) {
                set_px(image, x, y, 44, 44, 48);
            } else if (d <= 7.7f) {
                set_px(image, x, y, 150, 150, 156);
            }
        }
    }
    return image;
}

// The d-pad, 16 x 16, one direction lit (up, down, left, right; anything else: none)
ArtImage dpad(std::string_view dir) {
    const int n = 16;
    ArtImage image = blank(n, n);
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            bool arm_v = x >= 5 && x <= 10, arm_h = y >= 5 && y <= 10;
            if (!arm_v && !arm_h) {
                continue;
            }
            bool edge = (arm_v && !arm_h && (x == 5 || x == 10)) || (arm_h && !arm_v && (y == 5 || y == 10)) ||
                        y == 0 || y == n - 1 || x == 0 || x == n - 1;
            bool on = (dir == "up" && y < 5) || (dir == "down" && y > 10) || (dir == "left" && x < 5) ||
                      (dir == "right" && x > 10);
            if (edge) {
                set_px(image, x, y, 16, 16, 18);
            } else if (on) {
                set_px(image, x, y, 248, 128, 0);
            } else {
                set_px(image, x, y, 96, 96, 102);
            }
        }
    }
    return image;
}

// The focused row's glow: the pause menu's lit lens (black at the top to orange at the bottom, added light), and
// fading out from the left to the right, as the other ports' rows are lit
ArtImage row_glow() {
    const int w = 192, h = 16;
    const uint8_t orange[3] = {128, 64, 0};
    ArtImage image = blank(w, h);
    for (int y = 0; y < h; y++) {
        float t = 0.3f + 0.7f * float(y) / float(h - 1);
        for (int x = 0; x < w; x++) {
            float fade = 1.0f - float(x) / float(w - 1);
            fade = fade * fade;
            uint8_t *out = &image.rgba[(size_t(y) * w + size_t(x)) * 4];
            for (int c = 0; c < 3; c++) {
                out[c] = uint8_t(orange[c] * 255 / 128);
            }
            out[3] = uint8_t(std::lround(128.0f * t * fade));
        }
    }
    return image;
}

// The preview's spot (player_menu.cpp show_menu): what stays under the row being changed while the rest of the menu
// is faded out, drawn outside the rows' box so nothing clips it. Its backing is black, as dark as the window's wash
// in its middle and feathered to nothing at every edge, in three parts so the feathers keep their size whatever the
// row's: spot-cap at each end (its ramp across its width; the right one flipped), spot-mid stretched between.
// (the ramp: 0 at the edge to 1 a feather in, smoothstep; d and feather in shares of the side)
float feathered(float d, float feather) {
    float t = std::min(1.0f, std::max(0.0f, d / feather));
    return t * t * (3.0f - 2.0f * t);
}

constexpr int spot_h = 32;
constexpr float spot_feather_y = 0.3f; // (of the spot's height, at the top and the bottom)
constexpr uint8_t spot_alpha = 216;    // (the window's wash, menu.rcss #window)

float spot_y(int y) {
    float v = (float(y) + 0.5f) / float(spot_h);
    return feathered(std::min(v, 1.0f - v), spot_feather_y);
}

ArtImage spot_mid() {
    ArtImage image = blank(4, spot_h);
    for (int y = 0; y < spot_h; y++) {
        for (int x = 0; x < 4; x++) {
            image.rgba[(size_t(y) * 4 + size_t(x)) * 4 + 3] = uint8_t(std::lround(spot_alpha * spot_y(y)));
        }
    }
    return image;
}

ArtImage spot_cap() {
    const int w = 32;
    ArtImage image = blank(w, spot_h);
    for (int y = 0; y < spot_h; y++) {
        for (int x = 0; x < w; x++) {
            float fx = feathered((float(x) + 0.5f) / float(w), 1.0f);
            image.rgba[(size_t(y) * w + size_t(x)) * 4 + 3] = uint8_t(std::lround(spot_alpha * fx * spot_y(y)));
        }
    }
    return image;
}

// The spot's glow: row_glow (the lens's light, fading out to the right) coming in softly from the left over its first
// share, its top and bottom soft
ArtImage spot_glow() {
    ArtImage image = row_glow();
    const int w = image.width, h = image.height;
    for (int y = 0; y < h; y++) {
        float v = (float(y) + 0.5f) / float(h);
        float fy = feathered(std::min(v, 1.0f - v), 0.25f);
        for (int x = 0; x < w; x++) {
            float fx = feathered((float(x) + 0.5f) / float(w), 0.06f);
            uint8_t &a = image.rgba[(size_t(y) * w + size_t(x)) * 4 + 3];
            a = uint8_t(std::lround(float(a) * fx * fy));
        }
    }
    return image;
}

// "keycap:W" (W 12..96) and the other drawn pictures; nullopt for a name that is none of them
std::optional<ArtImage> drawn_art(std::string_view name) {
    auto after = [&](std::string_view prefix) -> std::optional<std::string_view> {
        if (name.substr(0, prefix.size()) == prefix) {
            return name.substr(prefix.size());
        }
        return std::nullopt;
    };
    if (std::optional<std::string_view> width = after("keycap:")) {
        int w = 0;
        for (char c : *width) {
            if (c < '0' || c > '9' || w > 1000) {
                return std::nullopt;
            }
            w = w * 10 + (c - '0');
        }
        return w >= 12 && w <= 96 ? std::optional<ArtImage>(keycap(w)) : std::nullopt;
    }
    if (std::optional<std::string_view> dir = after("keycap-arrow:")) {
        if (*dir == "up" || *dir == "down" || *dir == "left" || *dir == "right") {
            return keycap_arrow(*dir);
        }
        return std::nullopt;
    }
    if (std::optional<std::string_view> button = after("mouse:")) {
        for (std::string_view b : {"left", "right", "middle", "x1", "x2", "wheelup", "wheeldown"}) {
            if (*button == b) {
                return mouse(b);
            }
        }
        return std::nullopt;
    }
    if (std::optional<std::string_view> dir = after("dpad:")) {
        for (std::string_view d : {"up", "down", "left", "right", "none"}) {
            if (*dir == d) {
                return dpad(d);
            }
        }
        return std::nullopt;
    }
    if (name == "stick") {
        return stick();
    }
    if (name == "row-glow") {
        return row_glow();
    }
    if (name == "spot-mid") {
        return spot_mid();
    }
    if (name == "spot-cap") {
        return spot_cap();
    }
    if (name == "spot-glow") {
        return spot_glow();
    }
    return std::nullopt;
}

struct Named {
    const char *name;
    ArtImage (*cut)(const Vram &);
};

const Named pieces[] = {
    {"plate-menu", [](const Vram &v) { return piece(v, 184, 160, 72, 24, clut_plates, Blend::half); }},
    {"slider", [](const Vram &v) { return piece(v, 0, 160, 96, 14, clut_plates, Blend::half); }},
    {"knob", [](const Vram &v) { return piece(v, 96, 160, 5, 5, clut_plates, Blend::opaque); }},
    {"pad-triangle", [](const Vram &v) { return piece(v, 0, 128, 16, 16, clut_green, Blend::opaque); }},
    {"pad-circle", [](const Vram &v) { return piece(v, 16, 128, 16, 16, clut_orange, Blend::opaque); }},
    {"pad-square", [](const Vram &v) { return piece(v, 32, 128, 16, 16, clut_pink, Blend::opaque); }},
    {"pad-cross", [](const Vram &v) { return piece(v, 48, 128, 16, 16, clut_blue, Blend::opaque); }},
    {"pad-l1", [](const Vram &v) { return piece(v, 128, 128, 32, 16, clut_grey, Blend::opaque); }},
    {"pad-l2", [](const Vram &v) { return piece(v, 160, 128, 32, 16, clut_grey, Blend::opaque); }},
    {"pad-r1", [](const Vram &v) { return piece(v, 192, 128, 32, 16, clut_grey, Blend::opaque); }},
    {"pad-r2", [](const Vram &v) { return piece(v, 224, 128, 32, 16, clut_grey, Blend::opaque); }},
    {"row-lit",
     [](const Vram &) {
         const uint8_t orange[3] = {128, 64, 0};
         return lens(orange);
     }},
    {"row-dim",
     [](const Vram &) {
         const uint8_t blue[3] = {0, 64, 128};
         return lens(blue);
     }},
};

// ---- The disc ---------------------------------------------------------------------------------------------------
constexpr int art_member = 481; // area_reload_images' image_stream_queue(ARCHIVE_FDAT, 481)
constexpr unsigned sector_bytes = 2048;
constexpr unsigned raw_data_at = 12; // port_disc_read_raw's header and subheader before the data

bool read_sectors(unsigned lba, unsigned count, std::vector<uint8_t> &out) {
    unsigned char raw[2340];
    out.resize(size_t(count) * sector_bytes);
    for (unsigned i = 0; i < count; i++) {
        if (port_disc_read_raw(lba + i, raw) != 0) {
            return false;
        }
        std::memcpy(out.data() + size_t(i) * sector_bytes, raw + raw_data_at, sector_bytes);
    }
    return true;
}

// FDAT.T's member: the archive's first sector is a u16 count and count + 1 u16 start sectors (cd_archive_open)
std::optional<std::vector<uint8_t>> read_member(int member) {
    unsigned lba = 0, size = 0;
    if (port_disc_find("\\ST\\COM\\FDAT.T", &lba, &size) != 0 || size == 0) {
        port_log("[menu] no ST\\COM\\FDAT.T on the disc: the player menu has no game art\n");
        return std::nullopt;
    }
    std::vector<uint8_t> head;
    if (!read_sectors(lba, 1, head)) {
        return std::nullopt;
    }
    unsigned count = le16(head, 0);
    if (member >= int(count) || size_t(member + 2) * 2 + 2 > head.size()) {
        port_log("[menu] FDAT.T has %u members, not %d\n", count, member + 1);
        return std::nullopt;
    }
    unsigned first = le16(head, size_t(member) * 2 + 2), end = le16(head, size_t(member) * 2 + 4);
    const unsigned most_sectors = 64; // (member 481 is 38; anything much larger is not the stream)
    if (end <= first || end - first > most_sectors || (size_t(end) * sector_bytes) > size_t(size) + sector_bytes) {
        port_log("[menu] FDAT.T member %d is sectors %u..%u: not the menu's images\n", member, first, end);
        return std::nullopt;
    }
    std::vector<uint8_t> data;
    if (!read_sectors(lba + first, end - first, data)) {
        return std::nullopt;
    }
    return data;
}

const Vram *disc_vram() {
    static bool tried;
    static std::optional<Vram> vram;
    if (!tried) {
        tried = true;
        if (std::optional<std::vector<uint8_t>> member = read_member(art_member)) {
            vram = vram_from_image_stream(*member);
            if (!vram) {
                port_log("[menu] FDAT.T member %d is not an image stream: the player menu has no game art\n",
                         art_member);
            }
        }
    }
    return vram ? &*vram : nullptr;
}

} // namespace

std::optional<Vram> vram_from_image_stream(std::span<const uint8_t> stream) {
    Vram vram;
    Block block;
    bool in_block = false;
    for (size_t buffer = 0; buffer < stream.size(); buffer += stream_buffer) {
        std::span<const uint8_t> left = stream.subspan(buffer, std::min(stream_buffer, stream.size() - buffer));
        for (;;) {
            if (in_block) {
                left = left.subspan(write_rows(vram, block, left));
                if (block.rows_done < block.h) {
                    break; // (the rest of its rows start the next buffer)
                }
                in_block = false;
                continue;
            }
            if (left.size() < header_bytes) {
                break;
            }
            uint16_t h[8];
            for (int i = 0; i < 8; i++) {
                h[i] = le16(left, size_t(i) * 2);
            }
            if (h[0] == 0xffff) {
                return vram;
            }
            if (h[0] != h[4] || h[1] != h[5] || h[2] != h[6] || h[3] != h[7] || h[2] == 0 || h[3] == 0) {
                return std::nullopt;
            }
            block = Block{h[0], h[1], h[2], h[3], 0};
            in_block = true;
            left = left.subspan(header_bytes);
        }
    }
    return std::nullopt; // (no end header)
}

std::optional<ArtImage> cut_game_art(const Vram &vram, std::string_view name) {
    if (std::optional<ArtImage> drawn = drawn_art(name)) {
        return drawn;
    }
    if (std::optional<std::pair<int, int>> size = window_size(name)) {
        return window(vram, size->first, size->second);
    }
    for (const Named &named : pieces) {
        if (name == named.name) {
            return named.cut(vram);
        }
    }
    return std::nullopt;
}

std::optional<ArtImage> game_art(std::string_view name) {
    const Vram *vram = disc_vram();
    if (vram == nullptr) {
        return std::nullopt;
    }
    return cut_game_art(*vram, name);
}

} // namespace player_menu
