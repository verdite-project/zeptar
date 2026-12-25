// The Load and Save screens (docs/SAVE_STATES.md, "Save slots"; port/include/port/saves.h): the port's screens in place
// of the memory card's, drawn in the player menu's window (port/ui/player_menu.h) with its look, while the game waits
// inside card_screen_run (game/st_saves.c).
//
//   Load (the title's CONTINUE, the pause menu's LOAD DATA, the game over's load): first the slot picker, the save
//   slots as rows (every slot with a folder, and the current one; scrolling, no limit), each with its newest quick
//   save's picture, its name, the place of its newest save, SP, play time and when it was last played, the focus on
//   the current slot; Enter shows that slot's saves (its three quick saves newest first, then its manual saves
//   newest first), the focused save's picture and figures on the right; back returns to the slots, and back on the
//   slots backs out of the screen. Loading a quick save uses its exact state when this build took it, else its image
//   (F4's rule). The title's CONTINUE opens it before ST.EXE starts (game/st_title.c): back there is the title's menu.
//   New game (the title's NEW GAME, when anything is saved): the same picker with "New slot" first and focused (the
//   first unused slot number), then the slots; an existing slot with saves asks first, warning that its saves are
//   deleted for good. Back: the title's menu.
//   Save (a save point, the save prompt): the current slot's manual saves, "Save as new" first; writing over one asks
//   first. Q / E (L1 / R1) choose another slot to save in, through every slot to a new one (the first unused number);
//   a save there makes it the current slot.
//
// Keys: Up / Down move, Enter / Cross chooses, Escape / Circle backs out (the game's own cancel), Q / E or L1 / R1 the
// slot before / after (a slot's saves), Delete / Square deletes the save (or, in the picker, the slot) after a warning
// that it is for good, N / Triangle starts a New Game+ from a cleared save (the title's CONTINUE; asks first), R / Triangle renames the slot (the picker; typed on the keyboard: Enter keeps, Escape cancels;
// an empty name is the automatic "Slot N"). The mouse: over a row focuses it, a click chooses it (a slot: its saves),
// a right click backs out, the wheel scrolls; the prompts along the bottom can be clicked. The game's menu sounds
// follow (the model's cues).
#ifndef PORT_UI_SAVE_SCREEN_H
#define PORT_UI_SAVE_SCREEN_H

#include <string>
#include <vector>

#include "menu_model.h"

extern "C" {
#include "../platform/saves.h"
}

union SDL_Event;

namespace player_menu {

class SaveScreen {
public:
    // the screen as the game (or the title) opens it: PORT_SAVES_SCREEN_LOAD, _SAVE or _NEW_GAME; the lists read from
    // the files
    void open(int screen);
    bool save() const {
        return save_;
    }
    // (once a choice is handed to the host the screen waits for the game to take it: no more input)
    bool chosen() const {
        return chosen_;
    }

    // ---- Input ----
    void press(MenuInput input);
    // the keys the screen has of its own (R: rename) and, while renaming, the typing; true when taken
    bool key(const SDL_Event &event);
    void rename_start();
    // Triangle: the slot's name on the slots, New Game+ on a slot's saves
    void third_button();
    // the pointer: over a slot or a row (focus), a click on one (data-slot-index / data-row), on a dialog's choice
    // (data-choice), on a prompt (data-action: delete, rename, back, choose)
    void point_at_row(int row);
    void click_slot(int index);
    void click_row(int row);
    void click_choice(int choice);
    void click_action(const std::string &action);
    MenuCue take_cue();

    // ---- The page, as RML ----
    std::string heading_rml() const;
    std::string side_rml() const;
    std::string rows_rml() const;
    std::string help_rml() const;
    std::string dialog_rml() const;
    std::string status_rml() const;
    // the keys along the bottom: pad for the controller's pictures, else the keyboard's
    std::string prompts_rml(bool pad) const;
    bool dialog_open() const {
        return dialog_ != Dialog::none;
    }
    bool renaming() const {
        return dialog_ == Dialog::rename;
    }
    int focused_row() const {
        return picker_ ? slot_ + (new_game_ ? 1 : 0) : row_;
    }
    // the title's NEW GAME slot picker
    bool new_game() const {
        return new_game_;
    }
    int focused_slot() const {
        return -1; // (no slot list beside the rows any more: the picker's rows are the slots)
    }
    // the slot picker is shown (Load, before a slot's saves)
    bool picker() const {
        return picker_;
    }
    // which page and question shows: it changes when a press opens the slot's saves, a question, the picker again...
    // (the player menu then ignores the buttons still held: player_menu.cpp, block_held)
    int stage() const {
        return (picker_ ? 1 : 0) | (chosen_ ? 2 : 0) | (int(dialog_) << 2);
    }
    // a line for the log after each input (tests: --kbm-events)
    std::string describe() const;

private:
    enum class Dialog { none, overwrite, delete_save, delete_slot, rename, new_game_over, new_game_plus };
    struct Slot {
        int slot = 0;
        std::string name;
        bool exists = false;
        int saves = 0;
        PortSaveEntry newest{}; // (saves > 0)
        bool has_quick = false;
        PortSaveEntry quick{}; // its newest quick save (has_quick): the picker's picture
        std::string last_played; // slot.ini's
        bool fresh = false;      // (Save) the first unused slot number, offered as a new slot
    };

    const Slot *cur() const; // the focused slot (nullptr: none, or New slot)
    void read_slots(int keep_slot);
    void read_saves();
    int row_count() const; // the rows that can be focused (Save: "Save as new" first)
    const PortSaveEntry *entry_at(int row) const;
    void choose_row();
    bool can_start_plus() const; // the focused save was cleared, and the title waits (only it can start a new game)
    void ask_plus();
    void confirm_dialog(bool yes);
    void select_slot(int index);
    void open_slot();     // (the picker) the focused slot's saves; (new game) start in it
    void start_in(int slot, bool clear); // (new game) the choice
    void back_to_slots(); // (a slot's saves) the picker again

    bool save_ = false;
    bool chosen_ = false;
    std::vector<Slot> slots_;
    std::vector<PortSaveEntry> saves_;
    int slot_ = 0;   // the slot shown (an index into slots_)
    bool picker_ = false; // (Load) the slots are shown, not a slot's saves
    bool new_game_ = false; // (picker_) the title's NEW GAME: slot_ -1 is "New slot"
    int new_slot_ = 1;      // (new_game_) the first unused slot number
    int row_ = 0;    // the focused row (-1 none)
    Dialog dialog_ = Dialog::none;
    int dialog_choice_ = 1; // 0 yes, 1 no (no first: nothing is lost by a quick Enter)
    std::string typed_;     // (rename) the name being typed
    std::string status_;    // a line after something that could not be done
    MenuCue cue_ = MenuCue::none;
};

} // namespace player_menu

#endif
