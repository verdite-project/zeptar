// The player menu's fonts (menu_fonts.h)
#include "menu_fonts.h"

#include <RmlUi/Core/StringUtilities.h>

#include <cstring>

#include <algorithm>

#include "FontEngineDefault/FontEngineInterfaceDefault.h"
#include "ui_files.h"

#include <port/utf8.h>

extern "C" void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

namespace player_menu {

namespace {

// The TrueType faces: the style sheet's family and weight, and the file in ui_files (cmake/rmlui.cmake carries
// third_party/cabin/*.ttf). Every other family is the game's font.
const struct {
    const char *family;
    const char *file;
    Rml::Style::FontWeight weight;
} faces[] = {
    {"text", "Cabin-Regular.ttf", Rml::Style::FontWeight::Normal},
    {"text", "Cabin-Bold.ttf", Rml::Style::FontWeight::Bold},
};

const UiFile *ui_file(const char *name) {
    for (int i = 0; i < ui_file_count; i++) {
        if (std::strcmp(ui_files[i].name, name) == 0) {
            return &ui_files[i];
        }
    }
    return nullptr;
}

bool is_truetype_family(const Rml::String &family) {
    Rml::String lower = Rml::StringUtilities::ToLower(family);
    for (const auto &face : faces) {
        if (lower == face.family) {
            return true;
        }
    }
    return false;
}

// `string` in parts all of Cabin's letters or all of the game's font's (kana and kanji), in turn
template <typename Draw> void each_part(Rml::StringView string, Draw draw) {
    const char *begin = string.begin();
    while (begin != string.end()) {
        const char *at = begin;
        bool is_wide = false;
        while (at != string.end()) {
            int bytes = 1;
            const bool wide = port_utf8_is_wide(port_utf8_character(at, unsigned(string.end() - at), &bytes));
            if (at != begin && wide != is_wide) {
                break;
            }
            is_wide = wide;
            at += bytes;
        }
        draw(Rml::StringView(begin, at), is_wide);
        begin = at;
    }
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

} // namespace

MenuFonts::MenuFonts() : truetype_(std::make_unique<Rml::FontEngineInterfaceDefault>()) {}

MenuFonts::~MenuFonts() = default;

void MenuFonts::Initialize() {
    game_.Initialize();
    truetype_->Initialize();
    for (const auto &face : faces) {
        const UiFile *file = ui_file(face.file);
        if (file == nullptr ||
            !truetype_->LoadFontFace(Rml::Span<const Rml::byte>(file->data, file->size), 0, face.family,
                                     Rml::Style::FontStyle::Normal, face.weight, false)) {
            port_log("[menu] the font %s did not load: its text is in the game's font\n", face.file);
        }
    }
}

void MenuFonts::Shutdown() {
    truetype_handles_.clear();
    truetype_->Shutdown();
    game_.Shutdown();
}

Rml::FontEngineInterface &MenuFonts::engine(Rml::FontFaceHandle handle) {
    if (truetype_handles_.count(handle) != 0) {
        return *truetype_;
    }
    return game_;
}

Rml::FontFaceHandle MenuFonts::GetFontFaceHandle(const Rml::String &family, Rml::Style::FontStyle style,
                                                 Rml::Style::FontWeight weight, int size) {
    if (is_truetype_family(family)) {
        if (Rml::FontFaceHandle handle = truetype_->GetFontFaceHandle(family, style, weight, size)) {
            truetype_handles_[handle] = game_.GetFontFaceHandle(family, style, weight, size);
            return handle;
        }
    }
    return game_.GetFontFaceHandle(family, style, weight, size);
}

Rml::FontEffectsHandle MenuFonts::PrepareFontEffects(Rml::FontFaceHandle handle,
                                                     const Rml::FontEffectList &font_effects) {
    return engine(handle).PrepareFontEffects(handle, font_effects);
}

const Rml::FontMetrics &MenuFonts::GetFontMetrics(Rml::FontFaceHandle handle) {
    return engine(handle).GetFontMetrics(handle);
}

int MenuFonts::GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string,
                              const Rml::TextShapingContext &text_shaping_context, Rml::Character prior_character) {
    const auto truetype = truetype_handles_.find(handle);
    if (truetype == truetype_handles_.end()) {
        return game_.GetStringWidth(handle, string, text_shaping_context, prior_character);
    }
    int width = 0;
    each_part(string, [&](Rml::StringView part, bool is_wide) {
        width += is_wide ? game_.GetStringWidth(truetype->second, part, text_shaping_context, Rml::Character::Null)
                         : truetype_->GetStringWidth(handle, part, text_shaping_context, prior_character);
        prior_character = Rml::Character::Null;
    });
    return width;
}

int MenuFonts::GenerateString(Rml::RenderManager &render_manager, Rml::FontFaceHandle face_handle,
                              Rml::FontEffectsHandle font_effects_handle, Rml::StringView string,
                              Rml::Vector2f position, Rml::ColourbPremultiplied colour, float opacity,
                              const Rml::TextShapingContext &text_shaping_context, Rml::TexturedMeshList &mesh_list) {
    const auto truetype = truetype_handles_.find(face_handle);
    if (truetype == truetype_handles_.end()) {
        return game_.GenerateString(render_manager, face_handle, font_effects_handle, string, position, colour, opacity,
                                    text_shaping_context, mesh_list);
    }
    int width = 0;
    each_part(string, [&](Rml::StringView part, bool is_wide) {
        const Rml::Vector2f at(position.x + float(width), position.y);
        Rml::TexturedMeshList meshes; // (FreeType's engine makes the list it is given as long as it needs)
        width += is_wide ? game_.GenerateString(render_manager, truetype->second, {}, part, at, colour, opacity,
                                                text_shaping_context, meshes)
                         : truetype_->GenerateString(render_manager, face_handle, font_effects_handle, part, at, colour,
                                                     opacity, text_shaping_context, meshes);
        for (const Rml::TexturedMesh &mesh : meshes) {
            add_mesh(mesh_list, mesh);
        }
    });
    return width;
}

int MenuFonts::GetVersion(Rml::FontFaceHandle handle) {
    return engine(handle).GetVersion(handle);
}

// (the handles are kept: a released one may still be asked for its version, and must not reach the game's font)
void MenuFonts::ReleaseFontResources() {
    truetype_->ReleaseFontResources();
    game_.ReleaseFontResources();
}

} // namespace player_menu
