// The HUD's canvas: port/ui/hud_canvas.h
#include "hud_canvas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

extern "C" {
#include <port/names.h>
}

namespace hud {

namespace {

constexpr int space_width = 6;

struct Glyph {
    int width = 0, height = 0;
    std::array<unsigned short, 12 * 12> texels{};

    // (the letters of a 12-wide cell stand 11 apart)
    int advance() const { return width == 12 ? 11 : width; }
};

// versus mode's font has no percent sign: this one is drawn in its strokes and its shades, light at the top
constexpr std::array<std::string_view, 10> percent_rows = {
    "............", "..##....#...", ".#..#..#....", ".#..#..#....", "..##..#.....",
    ".....#......", "....#.##....", "...#.#..#...", "...#.#..#...", "..#...##....",
};

Glyph percent_sign() {
    Glyph glyph{12, 10, {}};
    for (size_t y = 0; y < percent_rows.size(); y++) {
        const unsigned shade = 22 - unsigned(y);
        for (size_t x = 0; x < percent_rows[y].size(); x++) {
            if (percent_rows[y][x] == '#') {
                glyph.texels[y * 12 + x] = static_cast<unsigned short>(shade | shade << 5 | shade << 10);
            }
        }
    }
    return glyph;
}

char capital(char c) {
    return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
}

// nullptr: the font has none (or the disc's names are not read yet: asked again the next time)
const Glyph *glyph_of(Font font, char c) {
    static std::array<std::array<std::optional<Glyph>, 128>, 2> kept;
    const int code = static_cast<unsigned char>(capital(c));
    if (code <= ' ' || code >= 127) {
        return nullptr;
    }
    std::optional<Glyph> &slot = kept[size_t(font)][size_t(code)];
    if (!slot) {
        Glyph glyph;
        if (font == Font::wide && code == '%') {
            slot = percent_sign();
        } else if (st_names_font_glyph(font == Font::wide ? 1 : 0, code, glyph.texels.data(), &glyph.width, &glyph.height) == 0 &&
                   glyph.width > 0 && glyph.width <= 12 && glyph.height > 0 && glyph.height <= 12) {
            slot = glyph;
        }
    }
    return slot ? &*slot : nullptr;
}

Colour tint_of(Ink ink) {
    switch (ink) {
    case Ink::text: return {255, 255, 255, 255};
    case Ink::dim: return {176, 176, 184, 255};
    case Ink::title: return {255, 136, 0, 255};
    case Ink::good: return {120, 235, 120, 255};
    case Ink::bad: return {255, 110, 100, 255};
    case Ink::hot: return {240, 160, 96, 255};
    }
    return {};
}

uint8_t shaded(unsigned texel, int shift, uint8_t tint) {
    return static_cast<uint8_t>((texel >> shift & 31) * 255 / 31 * tint / 255);
}

} // namespace

int text_width(Font font, std::string_view text) {
    int width = 0;
    for (char c : text) {
        const Glyph *glyph = glyph_of(font, c);
        width += glyph != nullptr ? glyph->advance() : space_width;
    }
    return width;
}

std::vector<std::string> wrap(Font font, std::string_view text, int width) {
    std::vector<std::string> lines;
    std::string line;
    size_t at = 0;
    while (at < text.size()) {
        const size_t end = std::min(text.find(' ', at), text.size());
        const std::string_view word = text.substr(at, end - at);
        at = end + 1;
        if (word.empty()) {
            continue;
        }
        std::string longer = line.empty() ? std::string(word) : line + " " + std::string(word);
        if (!line.empty() && text_width(font, longer) > width) {
            lines.push_back(line);
            longer = std::string(word);
        }
        line = std::move(longer);
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

// how many characters of `text` fit in `width`
static size_t fitting(Font font, std::string_view text, int width) {
    size_t count = 0;
    while (count < text.size() && text_width(font, text.substr(0, count + 1)) <= width) {
        count++;
    }
    return count;
}

std::string cut_short(Font font, std::string_view text, int width) {
    if (text_width(font, text) <= width) {
        return std::string(text);
    }
    return std::string(text.substr(0, fitting(font, text, width - text_width(font, "..")))) + "..";
}

std::string passing(Font font, std::string_view text, int width, uint64_t ms) {
    constexpr uint64_t rest_ms = 1000, letter_ms = 160;
    size_t last = 0; // the first letter in view once the end is
    while (last < text.size() && text_width(font, text.substr(last)) > width) {
        last++;
    }
    const uint64_t moving_ms = last * letter_ms, at = ms % (rest_ms + moving_ms + rest_ms);
    const size_t from = at < rest_ms ? 0 : std::min(last, size_t((at - rest_ms) / letter_ms) + (last > 0 ? 1 : 0));
    const std::string_view rest = text.substr(from);
    return std::string(rest.substr(0, fitting(font, rest, width)));
}

int row_width(Font font, const Row &row) {
    int width = row.empty() ? 0 : row_gap * (int(row.size()) - 1);
    for (const Words &words : row) {
        width += text_width(font, words.text);
    }
    return width;
}

std::vector<Row> flow(Font font, const Row &words, int width) {
    std::vector<Row> out;
    for (const Words &next : words) {
        if (out.empty() || row_width(font, out.back()) + row_gap + text_width(font, next.text) > width) {
            out.emplace_back();
        }
        out.back().push_back(next);
    }
    return out;
}

Row shortened(Font font, const Row &words, int width) {
    Row row = words;
    for (size_t kept = words.size(); kept > 0 && row_width(font, row) > width;) {
        kept--;
        row.assign(words.begin(), words.begin() + std::ptrdiff_t(kept));
        row.push_back({Ink::text, "+" + std::to_string(words.size() - kept) + " MORE"});
    }
    return row;
}

void Canvas::reset(int columns) {
    width_ = std::max(columns, 0);
    blank_ = true;
    pixels_.assign(size_t(width_) * size_t(rows) * 4, 0);
}

void Canvas::blend(int x, int y, Colour colour) {
    if (x < 0 || y < 0 || x >= width_ || y >= rows || colour.a == 0) {
        return;
    }
    uint8_t *p = &pixels_[(size_t(y) * size_t(width_) + size_t(x)) * 4];
    const int under = p[3] * (255 - colour.a) / 255, alpha = colour.a + under;
    p[0] = static_cast<uint8_t>((colour.r * colour.a + p[0] * under) / alpha);
    p[1] = static_cast<uint8_t>((colour.g * colour.a + p[1] * under) / alpha);
    p[2] = static_cast<uint8_t>((colour.b * colour.a + p[2] * under) / alpha);
    p[3] = static_cast<uint8_t>(alpha);
    blank_ = false;
}

void Canvas::fill(int x, int y, int w, int h, Colour colour) {
    const int right = std::min(x + w, width_), bottom = std::min(y + h, rows);
    for (int row = std::max(y, 0); row < bottom; row++) {
        for (int column = std::max(x, 0); column < right; column++) {
            blend(column, row, colour);
        }
    }
}

void Canvas::picture(const player_menu::ArtImage &art, int x, int y, int across) {
    stretched(art, x, y, art.width * across, art.height);
}

void Canvas::stretched(const player_menu::ArtImage &art, int x, int y, int w, int h) {
    if (art.width <= 0 || art.height <= 0 || art.rgba.size() < size_t(art.width) * size_t(art.height) * 4) {
        return;
    }
    for (int row = 0; row < h; row++) {
        const int from_row = row * art.height / h;
        for (int column = 0; column < w; column++) {
            const size_t from = (size_t(from_row) * size_t(art.width) + size_t(column * art.width / w)) * 4;
            blend(x + column, y + row, {art.rgba[from], art.rgba[from + 1], art.rgba[from + 2], art.rgba[from + 3]});
        }
    }
}

int Canvas::text(Font font, int x, int y, std::string_view text, Ink ink) {
    const Colour tint = tint_of(ink);
    int end = x;
    for (int shadow = 1; shadow >= 0; shadow--) { // (all the shadows first: none falls on a letter)
        int at = x;
        for (char c : text) {
            const Glyph *glyph = glyph_of(font, c);
            if (glyph == nullptr) {
                at += space_width;
                continue;
            }
            for (int i = 0; i < glyph->width * glyph->height; i++) {
                const unsigned texel = glyph->texels[size_t(i)];
                if (texel == 0) {
                    continue;
                }
                const Colour colour = shadow != 0 ? Colour{0, 0, 0, 255}
                                                  : Colour{shaded(texel, 0, tint.r), shaded(texel, 5, tint.g),
                                                           shaded(texel, 10, tint.b), 255};
                blend(at + i % glyph->width + shadow, y + i / glyph->width + shadow, colour);
            }
            at += glyph->advance();
        }
        end = at;
    }
    return end;
}

void Canvas::text_right(Font font, int right, int y, std::string_view words, Ink ink) {
    text(font, right - text_width(font, words), y, words, ink);
}

void Canvas::text_middle(Font font, int middle, int y, std::string_view words, Ink ink) {
    text(font, middle - text_width(font, words) / 2, y, words, ink);
}

void Canvas::row_middle(Font font, int middle, int y, const Row &row) {
    int x = middle - row_width(font, row) / 2;
    for (const Words &words : row) {
        x = text(font, x, y, words.text, words.ink) + row_gap;
    }
}

void Canvas::lay(const Canvas &over, float opacity) {
    const int part = int(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f));
    if (over.blank_ || over.width_ == 0 || part == 0) {
        return;
    }
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < width_; x++) {
            const uint8_t *p = &over.pixels_[(size_t(y) * size_t(over.width_) + size_t(x * over.width_ / width_)) * 4];
            blend(x, y, {p[0], p[1], p[2], static_cast<uint8_t>(p[3] * part / 255)});
        }
    }
}

} // namespace hud
