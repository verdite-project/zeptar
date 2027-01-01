// The player menu's sections and rows (port/ui/player_menu.h), as data: the settings file's rows come from the
// shared tables the developers' menu draws too (port/ui/menu_rows.h, menu::settings_tabs), less the rows marked
// DEV_ONLY; the Controls section is the keyboard and mouse controls' (port/include/port/controls.h); the Guide's rows
// are its topics (port/ui/guide.h), each topic's page drawn beside them. A setting is added to both menus by adding its Row to the shared tables.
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

struct OwnRow; // a row of the player menu's own (the mouse's, the save slot's): own_row.h

// What the page (player_menu.cpp) writes of a set of rows: the player menu's sections (PlayerRows) or the first-start
// setup's pages (port/ui/setup.h)
class ViewRows : public MenuRows {
public:
    // the section's id (--ui-open's, --ui-shot's: "display") and its title ("Display")
    virtual const char *section_id(int section) const = 0;
    virtual const char *section_title(int section) const = 0;
    virtual std::string label(int section, int row) const = 0;
    // the value as shown: "On", "4x", "75%", a choice's label; empty for headings, notes, actions and bindings
    virtual std::string value_text(int section, int row) const = 0;
    virtual std::string choice_label(int section, int row, int choice) const = 0;
    // the flag before that label (flag_art.h's country); empty: it has none
    virtual std::string choice_flag(int /*section*/, int /*row*/, int /*choice*/) const {
        return "";
    }
    virtual std::string help(int section, int row) const = 0;
    // what the help column adds under the help: why the row is dimmed now, ...; empty for none
    virtual std::string help_note(int section, int row) const = 0;
    // the same for the choice marked in the row's open list; empty: the row's own note stays
    virtual std::string choice_note(int /*section*/, int /*row*/, int /*choice*/) const {
        return "";
    }
    // the section shows the help column
    virtual bool has_help(int section) const = 0;
    // a number's place in its range, 0 to 1 (its bar)
    virtual float number_fraction(int section, int row) const = 0;
    // a binding's slot as the settings file names its key, and its state (only the player menu has bindings)
    virtual std::string slot_name(int /*section*/, int /*row*/, int /*slot*/) const {
        return "";
    }
    virtual bool slot_shared(int /*section*/, int /*row*/, int /*slot*/) const {
        return false;
    }
    virtual bool listening(int /*section*/, int /*row*/, int /*slot*/) const {
        return false;
    }
    virtual int listen_left_ms() const {
        return 0;
    }
    // the row's own classes on the page ("card lit": the setup's cards), and a line under its label (a card's
    // words); empty for none
    virtual std::string row_class(int /*section*/, int /*row*/) const {
        return "";
    }
    virtual std::string row_detail(int /*section*/, int /*row*/) const {
        return "";
    }
    // the Guide: the section is the Guide (its topics down the rows, the focused one's page beside them), and a row's
    // topic (port/ui/guide.h), or -1
    virtual bool is_guide(int /*section*/) const {
        return false;
    }
    virtual int guide_topic(int /*section*/, int /*row*/) const {
        return -1;
    }
};

class PlayerRows final : public ViewRows {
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

    // ---- What the view writes (ViewRows) ----
    const char *section_id(int section) const override;
    const char *section_title(int section) const override;
    // the section of that id, or an older one's now (player_section_now), or -1 (Cheats while it is hidden: -1)
    int section_of(const char *id) const;
    // the heading an older section id's rows are under there ("map": Interface's Map), or -1
    int heading_of(int section, const char *id) const;
    std::string label(int section, int row) const override;
    std::string value_text(int section, int row) const override;
    std::string choice_label(int section, int row, int choice) const override;
    std::string choice_flag(int section, int row, int choice) const override;
    // the row's help: the shared tables' whole help (what the developers' menu shows), or its own
    std::string help(int section, int row) const override;
    // why the row is dimmed now, a binding's key that another action shares, the preset last picked (Run Setup
    // Again)
    std::string help_note(int section, int row) const override;
    std::string choice_note(int section, int row, int choice) const override;
    // the section shows the help column (Key Bindings has its notes over the rows instead)
    bool has_help(int section) const override;
    bool is_guide(int section) const override;
    int guide_topic(int section, int row) const override;
    float number_fraction(int section, int row) const override;
    // "sub": an option of the row above it, set in under it
    std::string row_class(int section, int row) const override;
    // a setting the picture behind the menu shows (menu::PREVIEW): the menu fades out while it changes
    bool previews(int section, int row) const;
    // a binding's slot: the key or button's name as the settings file has it ("W", "Mouse Left", "Pad a"), or empty
    std::string slot_name(int section, int row, int slot) const override;
    // a binding's slots 0 and 1 take keys and mouse buttons, 2 and 3 controller buttons
    static bool slot_is_pad(int slot);
    // the wait for a slot's press: how long it has left (0: not waiting)
    int listen_left_ms() const override;
    // a binding's key or button is also another action's (both act at each press)
    bool slot_shared(int section, int row, int slot) const override;
    // a binding's slot waits for its key (listen): the next press fills it, Escape or F1 gives up, 5 s run out
    bool listening(int section, int row, int slot) const override;
    // each picture: a binding that waited and got its key (or was given up) is saved
    void tick();

    // ---- For the first-start setup (port/ui/setup.h) ----
    // the row of that label in the section of that id: its section and row; false: none
    bool find(const char *section_id, const char *label, int &section, int &row) const;
    // a toggle's, choice's or number's value as text ("1", "4:3", "75"), and set from it (applied and saved, as a
    // change in the menu); other rows: empty, nothing
    std::string value_of_row(int section, int row) const;
    void set_row_value(int section, int row, const std::string &value);

    // ---- The Cheats section ----
    // shown: settings.ini's cheats_shown (five clicks on the menu's name); hidden, it is not counted
    static bool cheats_shown();
    // the labels of the cheat rows the sections now show, comma separated, or "none" (the tests)
    std::string cheat_rows_shown() const;

private:
    struct Line {
        RowKind kind;
        const char *label = "";
        std::string text;                  // a heading's or note's own words
        const menu::Row *setting = nullptr; // a settings-file key (the shared tables)
        const OwnRow *own = nullptr;        // a row of the player menu's own
        int action = -1;                   // a binding's PORT_ACT_*; a topic's number (guide.h)
        int mod = -1;                      // a mod's toggle: its number (port/include/port/mods.h)
        int mod_setting = -1;              // one of that mod's settings (port/include/port/mod_settings.h)
    };
    struct Section {
        const char *id, *title;
        std::vector<Line> lines;
    };
    // sections are counted as the sidebar shows them: without Cheats while it is hidden
    const Section *shown(int section) const;
    const Line &line(int section, int row) const;
    bool blocked(const Line &line) const;
    static bool toggle_on(const Line &line);
    static void set_toggle(const Line &line, bool on);
    struct Range {
        int least, most, step;
    };
    static Range range_of(const Line &line);
    static int number_of(const Line &line);
    static void set_number(const Line &line, int value); // applied and saved
    // a number's value: the one a held bar shows, else the setting's
    int number_now(int section, int row, const Line &line) const;

    bool headless_;
    std::vector<Section> sections_;
    int listen_action_ = -1, listen_slot_ = -1; // the binding slot waiting for its key
    // the number held by the mouse (drag): its row, the value it shows, the value it had at the press
    int drag_section_ = -1, drag_row_ = -1, drag_value_ = 0, drag_start_ = 0;
    bool drag_applied_ = false; // a live row was applied while held
};

// General's Run Setup was pressed (since the last call): the menu opens the setup
bool take_setup_request();
// a row asks for the menu to close, for play to go on (Quick Save, Quick Load, Teleport): at the next picture
void request_close();
bool take_close_request();

// The sections' ids in order ("display, graphics, ..."), and whether one is a section; known before the menu starts
// (the command line's --ui-open and --ui-shot)
const char *player_section_ids();
bool player_section_exists(const char *id);
// where an older id's rows are now ("map": "interface"), else the id itself
const char *player_section_now(const char *id);

} // namespace player_menu

#endif
