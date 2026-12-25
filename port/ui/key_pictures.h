// The keyboard's keys and the mouse's buttons as pictures, as PC games of the late 2000s drew their prompts and as
// Holyland's and Verdite1's menus draw them: a black key seen a little from the front and above, lit as plastic, its
// label printed light on it in Barlow Semi Condensed (key_letters.h); a mouse button as a black mouse with that button
// lit. The F1 menu, the setup, the save screens, the hint and versus mode's prompts show them; the map keeps its small
// pixel caps in the game's font (map_style.h key), which key_caps.h describes.
//
// What a key says and how wide it is are key_caps.h's. A picture is drawn at the size it is shown at, so its letters
// stay sharp: its name carries its height in pixels, and the renderer draws it the first time it is asked for.
// Main thread (the bodies are kept). No RmlUi, ImGui, SDL or disc here (port/ui/tests/test_player_menu.cpp checks it).
#ifndef PORT_UI_KEY_PICTURES_H
#define PORT_UI_KEY_PICTURES_H

#include <optional>
#include <string>
#include <string_view>

#include "game_art.h"
#include "key_caps.h"

namespace player_menu {

// The name of a key's or mouse button's picture `rows` pixels tall ("key:32:36:454E544552", "mouse-key:32:left");
// empty when the cap is neither (a controller's own picture)
std::string key_picture_name(const KeyCap &cap, int rows);
// The picture of that name, a key's cap.width / 16 times as wide as it is tall, a mouse's square; nullopt for a name
// that is none
std::optional<ArtImage> key_picture(std::string_view name);

// The pixels a dp of the menu's page is now (player_menu.cpp size_context): the pictures key_rml names are drawn for it
void set_key_scale(float pixels_a_dp);
// A key, mouse button or controller button in the menu's pages (menu.rcss kc), by its binding's name as the settings
// file has it ("Return", "Mouse Left", "Pad a"); empty for an empty name
std::string key_rml(std::string_view name);

} // namespace player_menu

#endif
