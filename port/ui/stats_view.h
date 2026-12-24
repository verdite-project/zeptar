// The extended stats' panels (docs/STATS.md): drawn by port/ui/menu.cpp in its ImGui frame, under the F1 menu.
#ifndef PORT_UI_STATS_VIEW_H
#define PORT_UI_STATS_VIEW_H

#include <string>
#include <vector>

struct ImDrawList;
struct ImFont;
struct ImVec2;

// whether a panel would show now (the menu's frame then runs even with the F1 menu closed); also readies the game's
// look (its font and window tiles out of VRAM) before the frame, for stats_look_box
bool stats_view_wanted();
// a game window at a, size, at `alpha`, for any size: a black wash of `wash` (0..255, 0 none), the window's body as
// one even rectangle (the middle tile's colour), and ui_draw_window's frame lines (stats_look_border) in tiles of
// about `tile` pixels; the status timers' box (port/ui/status_view.cpp)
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
// the panels for a w x h picture; `ui_scale` the F1 menu's scale (the display's and its setting)
void stats_view_draw(int w, int h, float ui_scale);
// a panel was drawn in the last frame (the pointer's moves then reach ImGui for the hover, nothing else)
bool stats_view_drawn();
// --stats-shot VBLANK[,...]: 1 when taken; the vblanks the pictures are due at
int stats_view_parse_option(int argc, char **argv, int *i);
bool stats_view_has_shots();
// a picture due now: its file name stem ("stats_VBLANK"), else nullptr; then done
const char *stats_view_shot_due();
void stats_view_shot_done();
// the developers' menu's Guide tab: how the game works, with the true numbers (port/ui/guide.h's topics)
void stats_guide_tab();
// the Guide's names ({A}, {E}, {D}: guide.h) the disc's, once it is read (the player menu's Guide calls it too)
void stats_guide_use_disc_names();

#endif
