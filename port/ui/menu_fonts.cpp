// The player menu's fonts (menu_fonts.h)
#include "menu_fonts.h"

#include <RmlUi/Core/StringUtilities.h>

#include <cstring>

#include "ui_files.h"

extern "C" void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

namespace player_menu {

namespace {

Rml::Span<const Rml::byte> carried_file(const char *name) {
    for (int i = 0; i < ui_file_count; i++) {
        if (std::strcmp(ui_files[i].name, name) == 0) {
            return {ui_files[i].data, ui_files[i].size};
        }
    }
    return {};
}

} // namespace

MenuFonts::MenuFonts() = default;

MenuFonts::~MenuFonts() = default;

void MenuFonts::Initialize() {
    game_.Initialize();
    if (!text_.start(carried_file)) {
        port_log("[menu] a font did not load: its text is in the game's font, or has no letters\n");
    }
}

void MenuFonts::Shutdown() {
    text_.stop();
    game_.Shutdown();
}

Rml::FontFaceHandle MenuFonts::GetFontFaceHandle(const Rml::String &family, Rml::Style::FontStyle style,
                                                 Rml::Style::FontWeight weight, int size) {
    if (TextFonts::is_family(family)) {
        if (const Rml::FontFaceHandle handle = text_.face(weight, size)) {
            return handle;
        }
    }
    return game_.GetFontFaceHandle(family, style, weight, size);
}

Rml::FontEffectsHandle MenuFonts::PrepareFontEffects(Rml::FontFaceHandle handle,
                                                     const Rml::FontEffectList &font_effects) {
    return text_.made(handle) ? text_.effects(handle, font_effects) : game_.PrepareFontEffects(handle, font_effects);
}

const Rml::FontMetrics &MenuFonts::GetFontMetrics(Rml::FontFaceHandle handle) {
    return text_.made(handle) ? text_.metrics(handle) : game_.GetFontMetrics(handle);
}

int MenuFonts::GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string,
                              const Rml::TextShapingContext &text_shaping_context, Rml::Character prior_character) {
    return text_.made(handle) ? text_.width(handle, string, text_shaping_context, prior_character)
                              : game_.GetStringWidth(handle, string, text_shaping_context, prior_character);
}

int MenuFonts::GenerateString(Rml::RenderManager &render_manager, Rml::FontFaceHandle face_handle,
                              Rml::FontEffectsHandle font_effects_handle, Rml::StringView string,
                              Rml::Vector2f position, Rml::ColourbPremultiplied colour, float opacity,
                              const Rml::TextShapingContext &text_shaping_context, Rml::TexturedMeshList &mesh_list) {
    if (text_.made(face_handle)) {
        return text_.draw(render_manager, face_handle, font_effects_handle, string, position, colour, opacity,
                          text_shaping_context, mesh_list);
    }
    return game_.GenerateString(render_manager, face_handle, font_effects_handle, string, position, colour, opacity,
                                text_shaping_context, mesh_list);
}

int MenuFonts::GetVersion(Rml::FontFaceHandle handle) {
    return text_.made(handle) ? text_.version(handle) : game_.GetVersion(handle);
}

void MenuFonts::ReleaseFontResources() {
    text_.release();
    game_.ReleaseFontResources();
}

} // namespace player_menu
