// The game's look for the automap (port/ui/automap_view.cpp, docs/AUTOMAP.md "The look"): the menu font, the window, the
// pause menu's lens, key caps and small pixel icons, drawn with Dear ImGui.
//
// The font, the window and the controller's buttons are read from the player's disc at run time (st_names_font_glyph,
// game_art.h); the icons are drawn here, in code. Nothing of the game's is carried in the program. Each picture is one
// texture, made the first time it is drawn and kept; a picture is never made again while a map is open.
//
// Sizes are in screen pixels a pixel of the art. At a whole size the art is drawn texel for texel (nearest sampling);
// at a half one from a copy four times as large, smoothed, so its pixels stay even. Main thread (the menu's).
#ifndef PORT_UI_MAP_STYLE_H
#define PORT_UI_MAP_STYLE_H

#include <initializer_list>
#include <string>
#include <vector>

#include "imgui.h"

namespace map_style {

// ---- Set up (menu.cpp) ---------------------------------------------------------------------------------------------
// the sentences' font (Cabin, the player menu's) into the current ImGui context's atlas
void load_fonts();
// before the ImGui context goes (the graphics API switched, or the end): the textures are let go, and made again
void context_lost();

// ---- A drawing ---------------------------------------------------------------------------------------------------
// everything below draws between these two, into dl: `scale` the text's size, for whether it is whole
void begin(ImDrawList *dl, float scale);
void end();

// ---- Colours ------------------------------------------------------------------------------------------------------
// (text colours multiply the font's own pale grey-green, as the game's do)
const ImU32 INK = IM_COL32(255, 255, 255, 255), INK_DIM = IM_COL32(176, 176, 184, 255);
const ImU32 INK_TITLE = IM_COL32(255, 136, 0, 255), INK_LIT = IM_COL32(255, 240, 200, 255);
const ImU32 RULE = IM_COL32(124, 64, 0, 255), STEEL = IM_COL32(80, 88, 96, 255);
const ImU32 LENS_BLUE = IM_COL32(0, 64, 128, 255), LENS_ORANGE = IM_COL32(150, 76, 0, 255);

ImU32 faded(ImU32 c, float alpha);

// ---- Text in the game's font ---------------------------------------------------------------------------------------
const float LINE = 14.0f; // a line's height, in the font's pixels (its cells are 12, their capitals 9: rows 2 .. 10)

enum Edge { EDGE_NONE, EDGE_SHADOW, EDGE_OUTLINE };
float text_width(const char *s, float scale);
// s with its cells' top left at x, y; small letters as capitals, as the game writes everything
void text(float x, float y, float scale, ImU32 colour, const char *s, Edge edge = EDGE_SHADOW);
// s broken at its spaces (and '\n') into lines no wider than `width` screen pixels
std::vector<std::string> wrapped(const char *s, float scale, float width);

// ---- Sentences (Cabin) ---------------------------------------------------------------------------------------------
ImVec2 note_size(const char *s, float size, float wrap = 0.0f);
void note(float x, float y, float size, ImU32 colour, const char *s, float wrap = 0.0f);

// ---- Pieces -------------------------------------------------------------------------------------------------------
// the game's window from lo to hi, `scale` screen pixels a pixel of its art, at any size
void window(ImVec2 lo, ImVec2 hi, float scale);
// a small box for a label over the map: nearly opaque, with the window's double border
void panel(ImVec2 lo, ImVec2 hi, float scale);
// a heading: s in orange, a thin rule under it as wide as `width`; the height taken
float heading(float x, float y, float scale, float width, const char *s);
// the pause menu's lens from lo to hi: clear at its top to the colour at its bottom, its sides `inset` in at the top
void lens(ImVec2 lo, ImVec2 hi, ImU32 colour, float inset, float pixel);
// a key, mouse button or controller button by its binding's name (key_caps.h), a key 16 * scale high; its width.
// draw false: only the width
float key(float x, float y, float scale, const char *name, bool draw = true);
// a key or mouse button as the menus' picture (key_pictures.h), `height` pixels tall, for a page of its own (versus
// mode's: outside begin and end); its width, 0 when the binding is neither
float key_picture(ImDrawList *list, float x, float y, float height, const char *name);

// ---- Icons --------------------------------------------------------------------------------------------------------
enum Icon {
    ICON_EXIT, ICON_SAVE, ICON_HEALING, ICON_MESSAGE, ICON_ITEM, ICON_PERSON, ICON_CREATURE, ICON_SECRET, ICON_HAZARD,
    ICON_KEY_SLOT, ICON_MECHANISM, ICON_CHEST, ICON_CHEST_LOCKED, ICON_HINT, ICON_COUNT
};
// about `width` screen pixels wide, its middle at c, in whole pixels of its own: one of its two drawings (13 or 9
// pixels with its dark outline), whichever comes nearer; small: the 9 one always (the minimap)
// hollow: only its outline in its colour, dark inside (done, or not there now)
void icon(Icon which, ImVec2 c, float width, bool hollow = false, float alpha = 1.0f, bool small = false);

} // namespace map_style

#endif
