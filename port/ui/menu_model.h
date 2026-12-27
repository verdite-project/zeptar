// The player menu's moving about (port/ui/player_menu.h): which section and row have the focus, the list of a row's
// choices when it is open, and what each key, button or click does to them. No RmlUi and no settings here: the rows
// are asked through MenuRows (the player's sections, port/ui/player_rows.h; the test's stand-ins,
// port/ui/tests/test_player_menu.cpp). Taken from KF4 holyland's port/ui/menu_model.hpp, without its sounds.
//
//   Up / Down       the row before / after that can be used (not past the ends); in an open list, its choice
//   Left / Right    a choice: the one before / after (not past the ends); on / off: off / on; a number: a step;
//                   a binding: the slot before / after
//   Confirm         a choice: opens its list; on / off: turns it over; an action: does it; in a list: chooses;
//                   a binding: listens for a new key in its chosen slot
//   Clear           (a binding) empties its chosen slot
//   Back            closes the open list, else asks to close the menu
//   Next / previous section   the one after / before (round), on its first row that can be used
// The pointer: over a row gives it the focus, a click on it is Confirm, a click on a row's arrow is Left or Right,
// a click on a list's choice chooses it, a click on a section shows it, a click on a binding's slot listens there,
// a press on a number's bar sets it there and a drag moves it (number_at's steps), saved once on release.
//
// Each input leaves a cue, the sound the game's own menus would make for it (take_cue): a move for the focus, a
// value or a section that changed; a confirm for a choice made, a list opened, an action; a back for a list or the
// menu closed, a slot emptied; refused for Confirm on what cannot be done (a number, a dim row).
#ifndef PORT_UI_MENU_MODEL_H
#define PORT_UI_MENU_MODEL_H

#include <cstdint>

namespace player_menu {

enum class RowKind {
    heading, // a part's title: never has the focus
    note,    // words under a heading: never has the focus
    toggle,  // on or off
    choice,  // one of a list of choices
    number,  // a value in steps
    action,  // a button: does something
    binding, // an action's keys and buttons, in slots: one chosen at a time, listened for or cleared
    topic,   // a Guide topic: its page shows beside the list while it has the focus (Confirm is the page's own:
             // player_menu.cpp)
};

// What the model knows of a row, asked again before each move (a change can disable rows)
struct RowShape {
    RowKind kind = RowKind::heading;
    bool enabled = false; // false: shown dimmed, never has the focus
    int choice_count = 0; // choice: how many; binding: its slots
    int current = -1;     // choice: the chosen one (-1: none of them, a value set in the settings file); toggle: 0 / 1
};

class MenuRows {
public:
    virtual ~MenuRows() = default;
    virtual int section_count() const = 0;
    virtual int row_count(int section) const = 0;
    virtual RowShape shape(int section, int row) const = 0;
    // a choice's choice, or a toggle's 0 / 1
    virtual void choose(int section, int row, int choice) = 0;
    // a number: delta steps up (or down)
    virtual void step(int section, int row, int delta) = 0;
    virtual void activate(int section, int row) = 0;
    // a binding: the next key or button pressed goes into the slot
    virtual void listen(int section, int row, int slot) = 0;
    virtual void clear(int section, int row, int slot) = 0;
    // a number held by the mouse on its bar: its value at `fraction` of the bar (0 to 1), shown, and applied at once
    // where the row applies while dragged; true when the value changed. drag_end: let go, the value is kept (saved
    // once)
    virtual bool drag(int /*section*/, int /*row*/, float /*fraction*/) {
        return false;
    }
    virtual void drag_end(int /*section*/, int /*row*/) {
    }
};

// A number's value at `fraction` (0 to 1) of its bar, from lo to hi: in whole units when the range is 100 or less,
// else in hundredths of the range (rounded to whole units)
int number_at(int lo, int hi, float fraction);
// A number's next value for Left or Right (delta under or over 0), within lo .. hi: the next of stops[] that way where
// it has some (in rising order), else the next whole step from lo
int number_step(int lo, int hi, int step, const int *stops, int stop_count, int now, int delta);

enum class MenuInput { up, down, left, right, confirm, back, next_section, previous_section, clear };

// What the menu is to do after an input
enum class MenuResult { stay, close };

// The sound an input makes (port/include/port/menu_sounds.h plays the game's own)
enum class MenuCue { none, move, confirm, back, refused };

class MenuModel {
public:
    explicit MenuModel(MenuRows &rows) : rows_(rows) {
    }

    // The menu opens on that section, on its first row that can be used, with no list open
    void open_at(int section);
    // the same, then the focus on that row (when it can be used) and that slot chosen (a binding's column)
    void open_at_slot(int section, int row, int slot);
    MenuResult press(MenuInput input);
    // The rows changed without an input (a row went dim): the focus kept to a usable row
    void rows_changed() {
        settle();
    }

    void point_at_row(int row);
    void click_row(int row);
    void click_step(int row, int delta);
    void click_choice(int choice);
    void click_section(int section);
    void click_slot(int row, int slot);
    // The mouse on a number's bar: the press gives the row the focus and the value where it is (a move cue when it
    // changed), the moves while held follow the pointer wherever it goes, the release ends it
    void press_number(int row, float fraction);
    void drag_number(float fraction);
    void release_number();
    // a number's bar is held (its row)
    bool dragging() const {
        return drag_row_ >= 0;
    }

    int section() const {
        return section_;
    }
    // the row with the focus, or -1 (the section has no row that can be used)
    int row() const {
        return row_;
    }
    // the focus is on the first, the last of the rows that can have it: only headings, notes and dimmed rows beyond
    bool on_first_row() const {
        return row_ >= 0 && usable_from(row_, -1) < 0;
    }
    bool on_last_row() const {
        return row_ >= 0 && usable_from(row_, 1) < 0;
    }
    bool list_open() const {
        return list_open_;
    }
    // the open list's highlighted choice
    int list_choice() const {
        return list_choice_;
    }
    // a binding row's chosen slot (kept from row to row, as a column)
    int slot() const {
        return slot_;
    }
    // the cue of the last input that made one since the last take, and none from then on
    MenuCue take_cue();

private:
    bool usable(int row) const;
    int first_usable() const;
    int usable_from(int row, int direction) const;
    void settle(); // the focus and the list kept to what the rows are now
    bool step_row(int delta);    // false: nothing changed
    bool confirm_row();          // false: nothing to do (refused)
    void cue(MenuCue cue);

    MenuRows &rows_;
    int section_ = 0;
    int row_ = -1;
    bool list_open_ = false;
    int list_choice_ = 0;
    int slot_ = 0;
    int drag_row_ = -1;
    MenuCue cue_ = MenuCue::none;
};

// An action that takes two presses (Quit to Desktop): the first only asks, the second, a moment later and while it still
// asks, does it. A double click or a bouncing button is one press.
class PressTwice {
public:
    static constexpr uint64_t apart_ms = 400, asks_ms = 5000;

    // a press at that time; true: the second one, do it
    bool press(uint64_t now_ms) {
        if (!waiting(now_ms)) {
            asked_ = true;
            asked_ms_ = now_ms;
            return false;
        }
        if (now_ms - asked_ms_ < apart_ms) {
            return false;
        }
        asked_ = false;
        return true;
    }
    // it asks for the second press
    bool waiting(uint64_t now_ms) const {
        return asked_ && now_ms - asked_ms_ < asks_ms;
    }
    void let_go() {
        asked_ = false;
    }

private:
    bool asked_ = false;
    uint64_t asked_ms_ = 0;
};

} // namespace player_menu

#endif
