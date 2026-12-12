// The player menu's fonts, chosen here and nowhere else (menu_fonts.cpp's `faces`): RmlUi's one font engine, which
// hands each family of the style sheet (port/ui/res/menu.rcss) to the engine that draws it.
//
//   st    the game's own font (game_font.h): the port's name, the sections, OPTIONS, the headings, the keys
//   text  Cabin (third_party/cabin, SIL Open Font License), drawn by RmlUi's FreeType engine as verdite1's menus
//         are: the rows, their lists and the help, in mixed case, which read better than the game font's capitals
//
// A family with no face in `faces` (or one whose file is missing) is the game's font, so `text` goes back to the
// game font by taking its line out. Main thread (the menu's).
#ifndef PORT_UI_MENU_FONTS_H
#define PORT_UI_MENU_FONTS_H

#include <RmlUi/Core/FontEngineInterface.h>

#include <memory>
#include <unordered_set>

#include "game_font.h"

namespace player_menu {

class MenuFonts final : public Rml::FontEngineInterface {
public:
    MenuFonts();
    ~MenuFonts() override;

    // starts FreeType and loads `faces` from the files carried in the program (ui_files.h)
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
    // the engine that made a handle
    Rml::FontEngineInterface &engine(Rml::FontFaceHandle handle);

    GameFont game_;
    std::unique_ptr<Rml::FontEngineInterface> truetype_; // RmlUi's FreeType engine
    std::unordered_set<Rml::FontFaceHandle> truetype_handles_;
};

} // namespace player_menu

#endif
