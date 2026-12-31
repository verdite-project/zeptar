// The TrueType text of the player menu and of the launcher, drawn by RmlUi's FreeType engine: Cabin (third_party/cabin), and
// for kana and kanji Noto Sans JP (third_party/noto_sans_jp), both Regular and Bold, SIL Open Font License. A face of it is
// the style sheets' family "text". Each engine of a program's (MenuFonts, launcher::LauncherFonts) has one and gives it the
// handles it made.
//
// RmlUi breaks lines at spaces alone, and Japanese has none: with_line_breaks puts a zero width space and a space where a
// line may end (port/include/port/line_breaks.h), and here a space after a zero width space has no width. Main thread.
#ifndef PORT_UI_TEXT_FONTS_H
#define PORT_UI_TEXT_FONTS_H

#include <RmlUi/Core/FontEngineInterface.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

// `text` with a mark at each place a line of Japanese may end, for an element that wraps; English comes back as it is
std::string with_line_breaks(std::string_view text);
// RML's escapes, tags and all left alone: a mark goes only between two characters of text
std::string rml_with_line_breaks(std::string_view rml);

class TextFonts {
public:
    // a font file carried in the program, empty when it has none of that name
    using FindFile = Rml::Span<const Rml::byte> (*)(const char *name);

    TextFonts();
    ~TextFonts();
    TextFonts(const TextFonts &) = delete;
    TextFonts &operator=(const TextFonts &) = delete;

    // starts FreeType and loads the faces; false: one of them did not load (its text shows no letters)
    bool start(FindFile find_file);
    void stop();

    static bool is_family(const Rml::String &family);
    // 0: no such face
    Rml::FontFaceHandle face(Rml::Style::FontWeight weight, int size);
    bool made(Rml::FontFaceHandle handle) const;

    // as Rml::FontEngineInterface has them, for a handle face() made
    Rml::FontEffectsHandle effects(Rml::FontFaceHandle handle, const Rml::FontEffectList &font_effects);
    const Rml::FontMetrics &metrics(Rml::FontFaceHandle handle);
    int width(Rml::FontFaceHandle handle, Rml::StringView string, const Rml::TextShapingContext &shaping, Rml::Character prior);
    int draw(Rml::RenderManager &render_manager, Rml::FontFaceHandle handle, Rml::FontEffectsHandle effects,
             Rml::StringView string, Rml::Vector2f position, Rml::ColourbPremultiplied colour, float opacity,
             const Rml::TextShapingContext &shaping, Rml::TexturedMeshList &meshes);
    int version(Rml::FontFaceHandle handle);
    void release();

private:
    std::unique_ptr<Rml::FontEngineInterface> engine_;
    // Cabin's, each with the Japanese face of its size and weight (0: none)
    std::unordered_map<Rml::FontFaceHandle, Rml::FontFaceHandle> japanese_of_;
};

#endif
