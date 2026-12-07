// The status timers and the minimap's place among the game's HUD (port/ui/status_view.cpp,
// port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status icons"), for menu.cpp and
// automap_view.cpp.
#ifndef PORT_UI_STATUS_VIEW_H
#define PORT_UI_STATUS_VIEW_H

struct ImVec2;
typedef unsigned int ImU32; // (imgui.h's)

// the status timers show (or fade out) this picture
bool status_view_wanted();
// inside the ImGui frame, under the automap: the window is w x h
void status_view_draw(float w, float h);
// the minimap's square in a window of w x h (its corner, under the gauges, moved clear of the game's icons) and how
// much of it shows (0 .. 1: it fades while the quick item row would be under it)
void status_view_minimap_square(float w, float h, ImVec2 &lo, ImVec2 &hi, float &alpha);
// the band above the minimap kept for the area's name (port/automap/status_hud.c), in a window of w x h, and k the
// window pixels a logical pixel of the 240-line picture; false when there is none (the minimap or the name off)
bool status_view_minimap_name(float w, float h, ImVec2 &lo, ImVec2 &hi, float &k);
// inside the minimap's border: where its contents go (clipped to), whole pixels, in a window of w x h
void status_view_frame_inner(float w, float h, ImVec2 lo, ImVec2 hi, ImVec2 &in_lo, ImVec2 &in_hi);
// the minimap's border lo..hi in a window of w x h, over its contents: the status timers' frame's lines (the game's
// window tiles) on an opaque backing of `backing` (nothing of the map shows through them); all at `alpha`
void status_view_frame(float w, float h, ImVec2 lo, ImVec2 hi, float alpha, ImU32 backing);

#endif
