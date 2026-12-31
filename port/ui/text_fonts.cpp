// The TrueType text of the menus (text_fonts.h)
#include "text_fonts.h"

#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cctype>

#include "FontEngineDefault/FontEngineInterfaceDefault.h"

#include <port/line_breaks.h>
#include <port/utf8.h>

namespace {

constexpr const char *latin_family = "text", *japanese_family = "text-japanese";

constexpr unsigned zero_width_space = 0x200b;
constexpr const char *line_break_mark = "\xe2\x80\x8b ";

// Each face: its family here, its weight and its file (cmake/rmlui.cmake and launcher/CMakeLists.txt carry them)
const struct {
    const char *family;
    const char *file;
    Rml::Style::FontWeight weight;
} faces[] = {
    {latin_family, "Cabin-Regular.ttf", Rml::Style::FontWeight::Normal},
    {latin_family, "Cabin-Bold.ttf", Rml::Style::FontWeight::Bold},
    {japanese_family, "NotoSansJP-Regular.ttf", Rml::Style::FontWeight::Normal},
    {japanese_family, "NotoSansJP-Bold.ttf", Rml::Style::FontWeight::Bold},
};

// A character of a text and how many bytes it takes
struct Character {
    unsigned code;
    size_t bytes;
};

Character character_at(std::string_view text, size_t at) {
    int bytes = 1;
    const unsigned code = port_utf8_character(text.data() + at, unsigned(text.size() - at), &bytes);
    return {code, size_t(bytes)};
}

// `string`, after the character `before`, in parts all of Cabin's letters or all of the Japanese font's, in turn, the line
// break marks left out
template <typename Draw> void each_part(Rml::StringView string, unsigned before, Draw draw) {
    const std::string_view text(string.begin(), size_t(string.end() - string.begin()));
    size_t begin = 0;
    bool is_wide = false;
    const auto end_part = [&](size_t end) {
        if (end > begin) {
            draw(Rml::StringView(text.data() + begin, text.data() + end), is_wide);
        }
    };
    for (size_t at = 0; at < text.size();) {
        const Character c = character_at(text, at);
        if (c.code == zero_width_space || (c.code == ' ' && before == zero_width_space)) {
            end_part(at);
            begin = at + c.bytes;
        } else if (const bool wide = port_utf8_is_wide(c.code); wide != is_wide) {
            end_part(at);
            begin = at;
            is_wide = wide;
        }
        before = c.code;
        at += c.bytes;
    }
    end_part(text.size());
}

// `added` to the mesh of its texture (a paragraph's lines come one after the other into the same list)
void add_mesh(Rml::TexturedMeshList &meshes, const Rml::TexturedMesh &added) {
    const auto same = std::find_if(meshes.begin(), meshes.end(),
                                   [&](const Rml::TexturedMesh &mesh) { return mesh.texture == added.texture; });
    if (same == meshes.end()) {
        meshes.push_back(added);
        return;
    }
    const int first = int(same->mesh.vertices.size());
    same->mesh.vertices.insert(same->mesh.vertices.end(), added.mesh.vertices.begin(), added.mesh.vertices.end());
    for (const int index : added.mesh.indices) {
        same->mesh.indices.push_back(first + index);
    }
}

// How long the tag ("<kc>") at `at` is; 1 for any other character's place
size_t tag_length(std::string_view rml, size_t at) {
    const size_t end = rml.find('>', at);
    return end == std::string_view::npos ? 1 : end + 1 - at;
}

// How long the escape ("&amp;") at `at` is; 1 for a lone '&'
size_t escape_length(std::string_view rml, size_t at) {
    size_t end = at + 1;
    while (end < rml.size() && (std::isalnum(static_cast<unsigned char>(rml[end])) || rml[end] == '#')) {
        end++;
    }
    return end < rml.size() && rml[end] == ';' ? end + 1 - at : 1;
}

} // namespace

std::string rml_with_line_breaks(std::string_view rml) {
    std::string out;
    unsigned before = 0; // (0: nothing to break after)
    for (size_t at = 0; at < rml.size();) {
        Character c = character_at(rml, at);
        if (c.code == '<') {
            c.bytes = tag_length(rml, at);
        } else if (c.code == '&') {
            c.bytes = escape_length(rml, at);
        }
        if (before != 0 && c.code != '<' && c.code != ' ' && port_line_may_break(before, c.code)) {
            out += line_break_mark;
        }
        out += rml.substr(at, c.bytes);
        before = c.code == '<' || c.code == ' ' ? 0 : c.code;
        at += c.bytes;
    }
    return out;
}

std::string with_line_breaks(std::string_view text) {
    std::string out;
    unsigned before = 0;
    for (size_t at = 0; at < text.size();) {
        const Character c = character_at(text, at);
        if (before != 0 && before != ' ' && c.code != ' ' && port_line_may_break(before, c.code)) {
            out += line_break_mark;
        }
        out += text.substr(at, c.bytes);
        before = c.code;
        at += c.bytes;
    }
    return out;
}

TextFonts::TextFonts() : engine_(std::make_unique<Rml::FontEngineInterfaceDefault>()) {}

TextFonts::~TextFonts() = default;

bool TextFonts::start(FindFile find_file) {
    bool all = true;
    engine_->Initialize();
    for (const auto &face : faces) {
        const Rml::Span<const Rml::byte> file = find_file(face.file);
        all = !file.empty() &&
              engine_->LoadFontFace(file, 0, face.family, Rml::Style::FontStyle::Normal, face.weight, false) && all;
    }
    return all;
}

void TextFonts::stop() {
    japanese_of_.clear();
    engine_->Shutdown();
}

bool TextFonts::is_family(const Rml::String &family) {
    return Rml::StringUtilities::ToLower(family) == latin_family;
}

Rml::FontFaceHandle TextFonts::face(Rml::Style::FontWeight weight, int size) {
    const Rml::FontFaceHandle latin = engine_->GetFontFaceHandle(latin_family, Rml::Style::FontStyle::Normal, weight, size);
    if (latin != 0) {
        japanese_of_[latin] = engine_->GetFontFaceHandle(japanese_family, Rml::Style::FontStyle::Normal, weight, size);
    }
    return latin;
}

bool TextFonts::made(Rml::FontFaceHandle handle) const {
    return japanese_of_.count(handle) != 0;
}

Rml::FontEffectsHandle TextFonts::effects(Rml::FontFaceHandle handle, const Rml::FontEffectList &font_effects) {
    return engine_->PrepareFontEffects(handle, font_effects);
}

const Rml::FontMetrics &TextFonts::metrics(Rml::FontFaceHandle handle) {
    return engine_->GetFontMetrics(handle);
}

int TextFonts::width(Rml::FontFaceHandle handle, Rml::StringView string, const Rml::TextShapingContext &shaping,
                     Rml::Character prior) {
    const Rml::FontFaceHandle japanese = japanese_of_.at(handle);
    int width = 0;
    each_part(string, unsigned(prior), [&](Rml::StringView part, bool is_wide) {
        const Rml::FontFaceHandle face = is_wide && japanese != 0 ? japanese : handle;
        width += engine_->GetStringWidth(face, part, shaping, is_wide ? Rml::Character::Null : prior);
        prior = Rml::Character::Null;
    });
    return width;
}

int TextFonts::draw(Rml::RenderManager &render_manager, Rml::FontFaceHandle handle, Rml::FontEffectsHandle effects,
                    Rml::StringView string, Rml::Vector2f position, Rml::ColourbPremultiplied colour, float opacity,
                    const Rml::TextShapingContext &shaping, Rml::TexturedMeshList &meshes) {
    const Rml::FontFaceHandle japanese = japanese_of_.at(handle);
    int width = 0;
    each_part(string, 0, [&](Rml::StringView part, bool is_wide) {
        const bool other = is_wide && japanese != 0;
        const Rml::Vector2f at(position.x + float(width), position.y);
        Rml::TexturedMeshList drawn; // (FreeType's engine makes the list it is given as long as it needs)
        // (the effects are one face's: the Japanese has none)
        width += engine_->GenerateString(render_manager, other ? japanese : handle, other ? Rml::FontEffectsHandle(0) : effects,
                                         part, at, colour, opacity, shaping, drawn);
        for (const Rml::TexturedMesh &mesh : drawn) {
            add_mesh(meshes, mesh);
        }
    });
    return width;
}

int TextFonts::version(Rml::FontFaceHandle handle) {
    // (each face makes its letters' picture again as new ones are asked for: either's is this text's)
    const Rml::FontFaceHandle japanese = japanese_of_.at(handle);
    return engine_->GetVersion(handle) + (japanese != 0 ? engine_->GetVersion(japanese) : 0);
}

// (the handles are kept: a released one may still be asked for its version)
void TextFonts::release() {
    engine_->ReleaseFontResources();
}
