// A controller's buttons in each family's look, for every prompt the port draws (the F1 menu's prompt bar and Key
// Bindings, the save screens, the setup, the hint, the automap, versus mode): a PlayStation's as the game's own BUTTON
// configuration draws them, an Xbox's (A, B, LB; also Steam Deck and other controllers) and a Nintendo's (B, A, L where
// SDL's south, east and left shoulder sit) drawn on the same buttons in the same style. What each button is drawn as
// is here; button_art.h draws it.
//
// Which look: the setting pad_glyphs (auto, playstation, xbox, switch); auto follows SDL's type of the controller used
// last (SDL_GetGamepadTypeForID): a PlayStation's, a Switch's, and for every other the Xbox look. Buttons are named as
// the settings file names them, by SDL's place names (a is the bottom face button: Cross, A, or a Switch's B), so the
// meaning stays where the game puts it (the game's CROSS is the bottom button on every controller) and only the picture
// changes.
// Pure: no SDL calls, RmlUi, ImGui or disc here (port/ui/tests/test_player_menu.cpp checks it).
#ifndef PORT_UI_PAD_GLYPHS_H
#define PORT_UI_PAD_GLYPHS_H

#include <optional>
#include <string>
#include <string_view>

namespace player_menu {

// What the controller's prompts are drawn as
enum class PadLook { playstation, xbox, nintendo };

// The setting (pad_glyphs in the settings file)
enum class PadSetting { automatic, playstation, xbox, nintendo };

// "auto", "playstation", "xbox", "switch", and "game", an older version's word for playstation; nullopt for anything
// else
std::optional<PadSetting> pad_setting_of(std::string_view value);
const char *pad_setting_value(PadSetting setting);
const char *pad_look_name(PadLook look); // "playstation", "xbox", "switch" (in the pictures' names and the log)

// The look for that setting with a controller of that SDL_GamepadType (SDL_GAMEPAD_TYPE_PS5, ...; 0 when none is
// known)
PadLook pad_look(PadSetting setting, int sdl_gamepad_type);

// Whether the prompts show the controller's buttons, not the keys: Auto follows the input used last; a look chosen by
// name stays, also while the keyboard or mouse is in use
bool shows_pad(PadSetting setting, bool pad_used_last);

// The look every prompt uses now (the player menu sets it each picture; the PlayStation's at the start)
void set_pad_look(PadLook look);
PadLook current_pad_look();

// What a button is drawn on
enum class PadBody {
    game_piece, // the game's own button whole: mark is its name (game_art.h "pad-cross")
    two_pieces, // two of them side by side: mark is both names, a space between
    round,      // the blank round button: mark is a sign's name (button_art.cpp signs) or two letters
    plate,      // the blank plate: mark is the letters on it, pale
};
enum class PadInk { engraved, pale, blue, red, green, yellow }; // engraved: dark, as the letters on the game's plates

struct PadGlyph {
    PadBody body;
    const char *mark;
    PadInk ink;
    int width; // of its picture, in the game's pixels (16 high)
};

// What a controller button is drawn as, by its name after "Pad " ("a", "leftshoulder", "dpup"; also "dpupdown" and
// "dpleftright", the d-pad's two axes as one picture); nullopt for a button without one (paddles)
std::optional<PadGlyph> pad_glyph(PadLook look, std::string_view button);

// Its picture's name (button_art.h): "pad:xbox:leftshoulder"
std::string pad_glyph_picture(PadLook look, std::string_view button);
// That name's glyph back; nullopt for a name that is none
std::optional<PadGlyph> pad_glyph_of_picture(std::string_view picture);

} // namespace player_menu

#endif
