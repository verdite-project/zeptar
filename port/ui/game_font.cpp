// The game's font as RmlUi's font (port/ui/game_font.h)
#include "game_font.h"

#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StringUtilities.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>

extern "C" {
#include <port/names.h>
}

namespace player_menu {

namespace {

constexpr int font_member = 0;      // STAT.T member 0: the 320-wide pages' font
constexpr int cell_px = 12;         // a cell's height (and a full-width cell's width)
constexpr int space_px = 6;         // a half-width cell
constexpr int line_px = 14;         // the cell and a pixel above and below
constexpr int atlas_cell = 14;      // a glyph's place in the atlas (12 and air, so no glyph bleeds into the next)
constexpr int atlas_columns = 32;
constexpr int first_char = 32, ascii_count = 96; // ASCII 32 .. 127, then the disc's own past ASCII
constexpr int most_past_ascii = ST_NAMES_MOST_PAST_ASCII;
constexpr int max_scale = 15;
constexpr const char *atlas_prefix = "game-font:";

struct Glyph {
    bool ink = false; // the font has it (else it is drawn as '?')
    int w = space_px, h = cell_px;
    std::array<uint16_t, cell_px * cell_px> colours{};
};

struct Letters {
    std::vector<Glyph> glyphs;                 // in the atlas's order: ASCII, then the others
    std::unordered_map<unsigned, int> indices; // of the others, by character
};

Glyph read_glyph(unsigned character) {
    Glyph g;
    int w = 0, h = 0;
    g.ink = st_names_font_glyph(font_member, character, g.colours.data(), &w, &h) == 0 && w > 0 && h > 0 &&
            w <= cell_px && h <= cell_px;
    if (g.ink) {
        g.w = w;
        g.h = h;
    }
    return g;
}

// The characters as the font has them, read once
const Letters &letters() {
    static const Letters all = [] {
        Letters read;
        std::vector<unsigned> others(most_past_ascii);
        others.resize(size_t(st_names_font_characters(font_member, others.data(), most_past_ascii)));
        for (int i = 0; i < ascii_count; i++) {
            read.glyphs.push_back(read_glyph(unsigned(first_char + i)));
        }
        for (unsigned character : others) {
            read.indices.emplace(character, int(read.glyphs.size()));
            read.glyphs.push_back(read_glyph(character));
        }
        return read;
    }();
    return all;
}

const Glyph &glyph(int index) {
    return letters().glyphs[size_t(index)];
}

int atlas_rows() {
    return (int(letters().glyphs.size()) + atlas_columns - 1) / atlas_columns;
}

constexpr int space = 0; // a space's index

// The glyph drawn for a character: capitals for small letters, '?' for one the font does not have
int glyph_index(Rml::Character character) {
    int c = int(character);
    if (const auto found = letters().indices.find(unsigned(c)); found != letters().indices.end()) {
        return found->second;
    }
    if (c >= 'a' && c <= 'z') {
        c -= 'a' - 'A';
    }
    if (c == ' ' || c == 0xa0) {
        return space;
    }
    if (c < first_char || c >= first_char + ascii_count || !glyph(c - first_char).ink) {
        return '?' - first_char;
    }
    return c - first_char;
}

int advance_px(int index) {
    return index == space ? space_px : glyph(index).w;
}

int scale_of(Rml::FontFaceHandle handle) {
    return handle >= 1 && handle <= max_scale ? int(handle) : 1;
}

} // namespace

bool GameFont::available() {
    return glyph('A' - first_char).ink;
}

Rml::FontFaceHandle GameFont::GetFontFaceHandle(const Rml::String &, Rml::Style::FontStyle, Rml::Style::FontWeight,
                                                int size) {
    long scale = std::lround(double(size) / cell_px);
    return Rml::FontFaceHandle(scale < 1 ? 1 : scale > max_scale ? max_scale : scale);
}

Rml::FontEffectsHandle GameFont::PrepareFontEffects(Rml::FontFaceHandle, const Rml::FontEffectList &) {
    return 0; // (no effects: the game's text has none)
}

const Rml::FontMetrics &GameFont::GetFontMetrics(Rml::FontFaceHandle handle) {
    int k = scale_of(handle);
    Rml::FontMetrics &m = metrics_[k];
    m.size = cell_px * k;
    m.ascent = float((cell_px + 1) * k);
    m.descent = float(k);
    m.line_spacing = float(line_px * k);
    m.x_height = float(8 * k);
    m.underline_position = float(k);
    m.underline_thickness = float(k);
    m.has_ellipsis = false;
    return m;
}

int GameFont::GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string,
                             const Rml::TextShapingContext &text_shaping_context, Rml::Character) {
    int k = scale_of(handle);
    float width = 0.0f;
    for (Rml::StringIteratorU8 it(string); it; ++it) {
        width += float(advance_px(glyph_index(*it)) * k) + text_shaping_context.letter_spacing;
    }
    return int(std::lround(width));
}

int GameFont::GenerateString(Rml::RenderManager &render_manager, Rml::FontFaceHandle face_handle,
                             Rml::FontEffectsHandle, Rml::StringView string, Rml::Vector2f position,
                             Rml::ColourbPremultiplied colour, float opacity,
                             const Rml::TextShapingContext &text_shaping_context,
                             Rml::TexturedMeshList &mesh_list) {
    int k = scale_of(face_handle);
    char source[32];
    std::snprintf(source, sizeof source, "%s%d", atlas_prefix, k);
    Rml::TexturedMesh text;
    text.texture = render_manager.LoadTexture(source);
    Rml::ColourbPremultiplied tint = colour;
    if (opacity < 1.0f) {
        auto faded = [&](Rml::byte channel) { return Rml::byte(float(channel) * opacity); };
        tint.red = faded(colour.red);
        tint.green = faded(colour.green);
        tint.blue = faded(colour.blue);
        tint.alpha = faded(colour.alpha);
    }
    const float atlas_w = float(atlas_columns * atlas_cell), atlas_h = float(atlas_rows() * atlas_cell);
    // whole pixels: the glyphs drawn texel for texel stay sharp
    float x = std::round(position.x);
    const float top = std::round(position.y) - float(cell_px * k);
    for (Rml::StringIteratorU8 it(string); it; ++it) {
        const int cell = glyph_index(*it);
        if (cell != space) {
            const Glyph &g = glyph(cell);
            float u0 = float(cell % atlas_columns * atlas_cell) / atlas_w;
            float v0 = float(cell / atlas_columns * atlas_cell) / atlas_h;
            float u1 = u0 + float(g.w) / atlas_w, v1 = v0 + float(g.h) / atlas_h;
            float x1 = x + float(g.w * k), y1 = top + float(g.h * k);
            int base = int(text.mesh.vertices.size());
            text.mesh.vertices.push_back({{x, top}, tint, {u0, v0}});
            text.mesh.vertices.push_back({{x1, top}, tint, {u1, v0}});
            text.mesh.vertices.push_back({{x1, y1}, tint, {u1, v1}});
            text.mesh.vertices.push_back({{x, y1}, tint, {u0, v1}});
            for (int i : {0, 1, 2, 0, 2, 3}) {
                text.mesh.indices.push_back(base + i);
            }
        }
        x += float(advance_px(cell) * k) + text_shaping_context.letter_spacing;
    }
    int width = int(std::lround(x - std::round(position.x)));
    if (!text.mesh.indices.empty()) {
        mesh_list.push_back(std::move(text));
    }
    return width;
}

int GameFont::GetVersion(Rml::FontFaceHandle) {
    return 0; // (the glyphs never change)
}

void GameFont::ReleaseFontResources() {
}

bool is_font_atlas_source(std::string_view source) {
    return source.substr(0, std::string_view(atlas_prefix).size()) == atlas_prefix;
}

std::optional<ArtImage> font_atlas(std::string_view source) {
    if (!is_font_atlas_source(source)) {
        return std::nullopt;
    }
    int k = std::atoi(std::string(source.substr(std::string_view(atlas_prefix).size())).c_str());
    if (k < 1 || k > max_scale) {
        return std::nullopt;
    }
    ArtImage atlas;
    atlas.width = atlas_columns * atlas_cell * k;
    atlas.height = atlas_rows() * atlas_cell * k;
    atlas.rgba.assign(size_t(atlas.width) * size_t(atlas.height) * 4, 0);
    for (int cell = 0; cell < int(letters().glyphs.size()); cell++) {
        const Glyph &g = glyph(cell);
        if (!g.ink) {
            continue;
        }
        int at_x = cell % atlas_columns * atlas_cell * k, at_y = cell / atlas_columns * atlas_cell * k;
        for (int y = 0; y < g.h * k; y++) {
            for (int x = 0; x < g.w * k; x++) {
                uint16_t c = g.colours[size_t(y / k * g.w + x / k)];
                uint8_t *out = &atlas.rgba[(size_t(at_y + y) * size_t(atlas.width) + size_t(at_x + x)) * 4];
                if (c != 0) {
                    out[0] = uint8_t((c & 31) << 3);
                    out[1] = uint8_t((c >> 5 & 31) << 3);
                    out[2] = uint8_t((c >> 10 & 31) << 3);
                    out[3] = 255;
                }
            }
        }
    }
    return atlas;
}

} // namespace player_menu
