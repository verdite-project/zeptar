// The player menu's sections and rows (port/ui/player_menu.h), as data: the settings file's rows come from the
// shared tables the developers' menu draws too (port/ui/menu_rows.h, menu::settings_tabs), less the rows marked
// DEV_ONLY; the Controls section is the keyboard and mouse controls' (port/include/port/controls.h); the Guide is the
// extended stats' (port/ui/stats_view.h). A setting is added to both menus by adding its Row to the shared tables.
//
// A change applies and is saved as the developers' menu does it (menu::menu_apply, port_controls_save). Main
// thread (the menu's).
#ifndef PORT_UI_PLAYER_ROWS_H
#define PORT_UI_PLAYER_ROWS_H

#include <string>
#include <vector>

#include "menu_model.h"

namespace menu {
struct Row;
}

namespace player_menu {

struct OwnRow; // a row of the player menu's own (the mouse's, Reset Controls): player_rows.cpp

class PlayerRows final : public MenuRows {
public:
    // headless: the rows that need a window are dimmed
    explicit PlayerRows(bool headless);

    int section_count() const override;
    int row_count(int section) const override;
    RowShape shape(int section, int row) const override;
    void choose(int section, int row, int choice) override;
    void step(int section, int row, int delta) override;
    void activate(int section, int row) override;
    void listen(int section, int row, int slot) override;
    void clear(int section, int row, int slot) override;
    bool drag(int section, int row, float fraction) override;
    void drag_end(int section, int row) override;

    // ---- What the view writes ----
    // the section's id (--ui-open's, --ui-shot's: "display") and its title ("Display")
    const char *section_id(int section) const;
    const char *section_title(int section) const;
    // the section of that id, or -1
    int section_of(const char *id) const;
    std::string label(int section, int row) const;
    // the value as shown: "On", "4x", "75%", a choice's label; empty for headings, notes, actions and bindings
    std::string value_text(int section, int row) const;
    std::string choice_label(int section, int row, int choice) const;
    // the row's help: the shared tables' whole help (what the developers' menu shows), or its own
    std::string help(int section, int row) const;
    // what the help column adds under it: why the row is dimmed now, a binding's key that another action shares;
    // empty for none
    std::string help_note(int section, int row) const;
    // the section shows the help column (Key Bindings has its notes over the rows instead)
    bool has_help(int section) const;
    // a number's place in its range, 0 to 1 (its bar)
    float number_fraction(int section, int row) const;
    // a binding's slot: the key or button's name as the settings file has it ("W", "Mouse Left", "Pad a"), or empty
    std::string slot_name(int section, int row, int slot) const;
    // a binding's slots 0 and 1 take keys and mouse buttons, 2 and 3 controller buttons
    static bool slot_is_pad(int slot);
    // the wait for a slot's press: how long it has left (0: not waiting)
    int listen_left_ms() const;
    // a binding's key or button is also another action's (both act at each press)
    bool slot_shared(int section, int row, int slot) const;
    // a binding's slot waits for its key (listen): the next press fills it, Escape or F1 gives up, 5 s run out
    bool listening(int section, int row, int slot) const;
    // each picture: a binding that waited and got its key (or was given up) is saved
    void tick();

private:
    struct Line {
        RowKind kind;
        const char *label = "";
        std::string text;                  // a heading's or note's own words (the guide's lines)
        const menu::Row *setting = nullptr; // a settings-file key (the shared tables)
        const OwnRow *own = nullptr;        // a row of the player menu's own
        int action = -1;                   // a binding's PORT_ACT_*
    };
    struct Section {
        const char *id, *title;
        std::vector<Line> lines;
    };
    const Line &line(int section, int row) const;
    bool blocked(const Line &line) const;
    // a number's value: the one a held bar shows, else the setting's
    int number_now(int section, int row, const Line &line) const;

    bool headless_;
    std::vector<Section> sections_;
    int listen_action_ = -1, listen_slot_ = -1; // the binding slot waiting for its key
    // the number held by the mouse (drag): its row, the value it shows, the value it had at the press
    int drag_section_ = -1, drag_row_ = -1, drag_value_ = 0, drag_start_ = 0;
    bool drag_applied_ = false; // a live row was applied while held
};

// The sections' ids in order ("display, graphics, ..."), and whether one is a section; known before the menu starts
// (the command line's --ui-open and --ui-shot)
const char *player_section_ids();
bool player_section_exists(const char *id);

} // namespace player_menu

#endif
