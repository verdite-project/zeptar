// The player menu's General and Quit sections (docs/F1_MENU.md): the save slot with Quick Save and Quick Load, the
// updates, Quit to Desktop. player_rows.cpp lists these rows among the sections. Main thread (the menu's).
//
// The save slot's choice only says where Quick Save and Quick Load work: the current slot (what F2, F4 and the save
// points use) changes once a save was written or loaded there, as on the Save and Load screens. Quick Save writes into
// the current slot or one with no saves, never into another playthrough's.
#ifndef PORT_UI_GENERAL_ROWS_H
#define PORT_UI_GENERAL_ROWS_H

#include "own_row.h"

#include <string>

namespace player_menu {

// headless: no folder is opened, and Quit's two presses are timed by the game's vblanks
void general_rows_start(bool headless);
// the menu opened: the current slot chosen again, the slots read again, Quit not pressed yet
void general_rows_opened();
// another section than Quit shows, or the menu closed: Quit to Desktop wants its two presses again
void quit_let_go();
// a folder in the file manager; `what` names it in the log ("saves"). Headless: only named there
void open_folder(const char *what, const std::string &folder);
// Zeptar's mods on verdite.org in the browser; nothing in a headless run
void open_mods_site();

extern const OwnRow save_slot, save_slot_newest, quick_save, quick_load, earlier_save, load_earlier_save,
    open_saves_folder;
extern const OwnRow update_status, update_check, update_now, update_skip;
extern const OwnRow quit_to_desktop;

} // namespace player_menu

#endif
