// The extended stats' panels (docs/STATS.md): drawn by port/ui/menu.cpp in its ImGui frame, under the F1 menu.
#ifndef PORT_UI_STATS_VIEW_H
#define PORT_UI_STATS_VIEW_H

// whether a panel would show now (the menu's frame then runs even with the F1 menu closed)
bool stats_view_wanted();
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
// the F1 menu's Guide tab: how the game works, with the true numbers
void stats_guide_tab();

#endif
