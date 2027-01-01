// The player menu's fonts, chosen here and nowhere else: RmlUi's one font engine, which
// hands each family of the style sheet (port/ui/res/menu.rcss) to the engine that draws it.
//
//   text  Cabin, and Noto Sans JP for kana and kanji (text_fonts.h), as verdite1's menus are: everything the menu, the
//         setup and the save screens write
//
// Every other family, and `text` with its files missing, is the game's own font (game_font.h). Main thread (the menu's).
#ifndef PORT_UI_MENU_FONTS_H
#define PORT_UI_MENU_FONTS_H

#include <RmlUi/Core/FontEngineInterface.h>

#include "game_font.h"
#include "text_fonts.h"

namespace player_menu {

class MenuFonts final : public Rml::FontEngineInterface {
public:
    MenuFonts();
    ~MenuFonts() override;

    // starts FreeType and loads the faces from the files carried in the program (ui_files.h)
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
    GameFont game_;
    TextFonts text_;
};

} // namespace player_menu

#endif
