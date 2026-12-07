// The status timers and the minimap's place among the game's HUD (port/ui/status_view.cpp,
// port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status icons"), for menu.cpp and
// automap_view.cpp.
#ifndef PORT_UI_STATUS_VIEW_H
#define PORT_UI_STATUS_VIEW_H

struct ImVec2;

// the status timers show (or fade out) this picture
bool status_view_wanted();
// inside the ImGui frame, under the automap: the window is w x h
void status_view_draw(float w, float h);
// the minimap's square in a window of w x h (its corner, under the gauges, moved clear of the game's icons) and how
// much of it shows (0 .. 1: it fades while the quick item row would be under it)
void status_view_minimap_square(float w, float h, ImVec2 &lo, ImVec2 &hi, float &alpha);
// the minimap's border lo..hi in a window of w x h: the status timers' frame (the game's window tiles)
void status_view_frame(float w, float h, ImVec2 lo, ImVec2 hi, float alpha);

#endif
