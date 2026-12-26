// The extended stats on the game's screens (docs/STATS.md): pages of figures over an item screen, turned with the Stats key
// (port/include/port/stats.h), the words and figures of an item held up in play, and the marks on the equip and shop screens. Drawn on
// the HUD's canvas; the words and numbers are stats_sheet.h's. Main thread (the menus').
#ifndef PORT_UI_STATS_VIEW_H
#define PORT_UI_STATS_VIEW_H

namespace hud {
class Canvas;
}

// what is in focus now, on a canvas of the 320-wide screen
void stats_view_draw(hud::Canvas &canvas);

// --stats-shot VBLANK[,...]: 1 when taken; the vblanks the pictures are due at
int stats_view_parse_option(int argc, char **argv, int *i);
bool stats_view_has_shots();
// a picture due now: its file name stem ("stats_VBLANK"), else nullptr; then done
const char *stats_view_shot_due();
void stats_view_shot_done();

#endif
