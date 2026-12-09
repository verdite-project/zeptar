// The automap's drawing (port/ui/automap_view.cpp, docs/AUTOMAP.md), for the F1 menu's ImGui frame (port/ui/menu.cpp):
// the full map and the corner minimap.
#ifndef PORT_UI_AUTOMAP_VIEW_H
#define PORT_UI_AUTOMAP_VIEW_H

union SDL_Event;

// the map wants a frame drawn: the full map is open, or the minimap is shown in play
bool automap_view_visible();
// an input event while the full map is open: true when the map took it (every press and motion; releases go on to
// the controls, so a key let go while the map was open is not left held)
bool automap_view_event(const SDL_Event *event);
// inside the ImGui frame, under the F1 menu's windows: the picture is w x h (ImGui's coordinates)
void automap_view_draw(float w, float h);
// --automap-level N: the level the full map's test pictures show (0 the player's, n above, -n below)
void automap_view_set_test_level(int level);
// --automap-hover X,Z | KIND[:N]: the full map's mouse on that world point, or on the N-th marker of KIND (door,
// locked, exit, save, healing, message, item, person, creature); its label is logged. false: not one of those
bool automap_view_set_test_hover(const char *what);

// (menu.cpp's --automap-shot) a test picture's full map has just opened: the Tower view when tower, then the next of
// --automap-browse's steps
void automap_view_shot_opened(bool tower);
// (menu.cpp's --automap-shot) a test picture of the minimap or the full map: the cells the view draws, of the level
// shown (lit) and of the others (greyed), logged (`[automap] view: ...`)
void automap_view_shot_log();
// --automap-browse STEPS[,...]: for each test picture of the full map in turn, its steps ('/' between them): an area's
// number (click the way into it, or its row in the Tower view), back, home, tower, self. false: none
bool automap_view_set_test_browse(const char *steps);

#endif
