// The game's own font for RmlUi (menu_fonts.h hands it the family `st`, port/ui/player_menu.h): the 320-wide
// pages' font, STAT.T member 0's picture read from the disc (st_names_font_glyph, port/include/port/names.h), the
// font the pause menu and the option page write in. It has capitals, digits and some signs: small letters are drawn
// as capitals (as the game's menus write everything), a character it does not have as '?'. The Japanese disc's has kana and
// kanji too, which menu_fonts.h borrows for the names among its own words.
//
// The font is drawn only at whole multiples of its pixels, so it stays sharp: a font-size of N px draws at
// max(1, round(N / 12)) times the game's 12-pixel cells. A line is 14 of the game's pixels (the cell and one above
// and below). Each glyph is the font's own colours; the text's colour multiplies them (white: as the game draws
// them at its neutral 128).
//
// The glyphs come as an image the renderer loads by name (font_atlas_source, font_atlas): one per size, made the
// first time a size is used. Main thread (the menu's).
#ifndef PORT_UI_GAME_FONT_H
#define PORT_UI_GAME_FONT_H

#include <RmlUi/Core/FontEngineInterface.h>

#include <optional>
#include <string_view>

#include "game_art.h"

namespace player_menu {

class GameFont final : public Rml::FontEngineInterface {
public:
    // false when the disc's font cannot be read: there is no text, and the menu does not start
    static bool available();

    // Every family, style and weight is the one font; a handle is the size's scale (1, 2, ...)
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

// Whether a texture source names a font image ("game-font:2"), and that image: every glyph at that scale, in a
// grid 16 cells of 14 x 14 game pixels wide (ASCII 32 .. 127 in order, then the Japanese disc's kana and kanji, each
// glyph at its cell's top left)
bool is_font_atlas_source(std::string_view source);
std::optional<ArtImage> font_atlas(std::string_view source);

} // namespace player_menu

#endif
