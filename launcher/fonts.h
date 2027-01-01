// The launcher's fonts (launcher.rcss): two families, as the F1 menu's (port/ui/menu_fonts.h), but nothing from the
// disc, since the launcher runs before there is one:
//
//   st    the heading font: ZEPTAR, SHADOW TOWER, the headings. Glyphs drawn for the launcher (pixel_font_glyphs.h)
//         in the look of the game's menu font, drawn only at whole multiples of their pixels so they stay sharp: a
//         font-size of N px draws at max(1, round(N / 12)) times a 12-pixel cell. Small letters are drawn as
//         capitals; a character it does not have as '?'. Each glyph has a lighter top, a darker foot and a drop
//         shadow baked in; the text's colour multiplies them.
//         Text with kana or kanji in it is in the text font's Bold, at the size of the cell.
//   text  what is read: Cabin, and Noto Sans JP for kana and kanji (port/ui/text_fonts.h).
//
// The heading font's glyphs come as an image the renderer loads by name (pixel_font_atlas: "pixel-font:2"). Main thread.
#pragma once

#include <RmlUi/Core/FontEngineInterface.h>

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "text_fonts.h"

namespace launcher {

class PixelFont final : public Rml::FontEngineInterface {
public:
    Rml::FontFaceHandle GetFontFaceHandle(const Rml::String &family, Rml::Style::FontStyle style,
                                          Rml::Style::FontWeight weight, int size) override;
    Rml::FontEffectsHandle PrepareFontEffects(Rml::FontFaceHandle handle,
                                              const Rml::FontEffectList &font_effects) override;
    const Rml::FontMetrics &GetFontMetrics(Rml::FontFaceHandle handle) override;
    int GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string,
                       const Rml::TextShapingContext &text_shaping_context, Rml::Character prior_character) override;
    int GenerateString(Rml::RenderManager &render_manager, Rml::FontFaceHandle face_handle,
                       Rml::FontEffectsHandle font_effects_handle, Rml::StringView string, Rml::Vector2f position,
                       Rml::ColourbPremultiplied colour, float opacity,
                       const Rml::TextShapingContext &text_shaping_context, Rml::TexturedMeshList &mesh_list) override;
    int GetVersion(Rml::FontFaceHandle handle) override;
    void ReleaseFontResources() override;

private:
    Rml::FontMetrics metrics_[16] = {}; // by scale (1 .. 15)
};

// A font image by name ("pixel-font:2"): every glyph at that scale, straight RGBA, rows top first
struct FontImage {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
};
std::optional<FontImage> pixel_font_atlas(std::string_view source);

// The engine RmlUi is given: `text` to the text fonts, every other family to the heading font
class LauncherFonts final : public Rml::FontEngineInterface {
public:
    LauncherFonts();
    ~LauncherFonts() override;

    // starts FreeType and loads the text fonts from the launcher's carried files (launcher_files.h)
    void Initialize() override;
    void Shutdown() override;

    Rml::FontFaceHandle GetFontFaceHandle(const Rml::String &family, Rml::Style::FontStyle style,
                                          Rml::Style::FontWeight weight, int size) override;
    Rml::FontEffectsHandle PrepareFontEffects(Rml::FontFaceHandle handle,
                                              const Rml::FontEffectList &font_effects) override;
    const Rml::FontMetrics &GetFontMetrics(Rml::FontFaceHandle handle) override;
    int GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string,
                       const Rml::TextShapingContext &text_shaping_context, Rml::Character prior_character) override;
    int GenerateString(Rml::RenderManager &render_manager, Rml::FontFaceHandle face_handle,
                       Rml::FontEffectsHandle font_effects_handle, Rml::StringView string, Rml::Vector2f position,
                       Rml::ColourbPremultiplied colour, float opacity,
                       const Rml::TextShapingContext &text_shaping_context, Rml::TexturedMeshList &mesh_list) override;
    int GetVersion(Rml::FontFaceHandle handle) override;
    void ReleaseFontResources() override;

private:
    // the face `string` is written in: `handle`, or the text font's for Japanese in the heading font
    Rml::FontFaceHandle face_of(Rml::FontFaceHandle handle, Rml::StringView string);

    PixelFont pixel_;
    TextFonts text_;
};

} // namespace launcher
