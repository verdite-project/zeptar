// The game's own menu font and window frame in the menu's ImGui atlas (docs/STATS.md "The look"), for what is drawn over the
// finished picture at the window's resolution: the minimap, the full map. What belongs to the game's picture is drawn on
// the HUD canvas instead (hud_canvas.h). Main thread (the menu's).
#ifndef PORT_UI_GAME_LOOK_H
#define PORT_UI_GAME_LOOK_H

struct ImDrawList;
struct ImFont;
struct ImVec2;

// before each ImGui frame (its atlas is locked in one): the font once the disc's is readable, and the window's tiles as
// they are in VRAM
void game_look_ready();
// a game window at a, size, at `alpha`, for any size: a black wash of `wash` (0..255, 0 none), the window's body as
// one even rectangle (the middle tile's colour), and ui_draw_window's frame lines (stats_look_border) in tiles of
// about `tile` pixels; the full map's window (port/ui/map_style.cpp)
void stats_look_box(ImDrawList *dl, ImVec2 a, ImVec2 size, float tile, float alpha, int wash);
// only the frame's lines (the outer quarter of the outer tiles), nothing over what is inside: the minimap's border
void stats_look_border(ImDrawList *dl, ImVec2 a, ImVec2 size, float tile, float alpha);
// how wide stats_look_border's lines are (x: the left and right ones, y: the top and bottom ones), in pixels
ImVec2 stats_look_border_width(ImVec2 size, float tile);
// the game's menu font (STAT.T member 0, read off the disc: docs/NAMES.md) in its own colour, or (shadow) as a black
// silhouette of its texels, for an outline; nullptr until the disc's names are read. Drawn at a size of 14 * t, its
// 12-high cells are t pixels a texel, a texel of air above (the stats' panels' look; the minimap's area name)
ImFont *stats_look_font(bool shadow);
// the same in the panels' dimmer or title colour (versus mode's window; a font's colour is its own, not the text's)
enum StatsInk { STATS_INK_TEXT, STATS_INK_DIM, STATS_INK_TITLE };
ImFont *stats_look_ink(StatsInk ink);

#endif
