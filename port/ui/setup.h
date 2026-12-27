// The first-start setup (docs/PRESETS.md, docs/F1_MENU.md "The first-start setup"): the shape holyland's, citadel's
// and verdite1's share (holyland docs/port/PLAYER_UI.md "The first-start setup", citadel port/ui/setup_model.hpp):
// in the player menu's own window, a Welcome with the presets as cards (Original, Balanced, Modern), then a
// page per subject the player walks to the end (Controls, Display, Audio, Gameplay, Map and HUD, Ready). A card applies its preset at once (the
// game behind shows it) and goes on; the pages' rows are the player menu's own (found by section id and label), so
// each behaves and saves as in F1.
//
//   The Welcome     a card sets its preset and goes on; Current Settings (offered when there was a settings file)
//                   goes on with nothing changed; Skip (the first start) changes nothing and closes; Cancel (run
//                   again from F1) puts back what the setup changed and closes
//   Lighting        the lighting rows in a narrow panel beside the game's view (its own, or the preview:
//                   setup_preview.h), and Compare; passed over while the PS1 look (Original) has no use for them
//   Other pages     the rows move as the player menu's; Next, Q / E, L1 / R1, Start go on and back; Back (Esc,
//                   Circle) goes back a page
//   Ready           Finish
//
// No RmlUi here: player_menu.cpp writes it (as a ViewRows) and gives it the input. Main thread.
#ifndef PORT_UI_SETUP_H
#define PORT_UI_SETUP_H

#include <string>
#include <utility>
#include <vector>

#include "menu_model.h"
#include "player_rows.h"

namespace player_menu {

enum class SetupStart {
    first, // at the start of play: Skip, no Cancel
    again, // F1's Run Setup: Cancel puts back what was there
};

enum class SetupResult { stay, done };

// the setup's own rows (the others are the player menu's)
enum class SetupOwn {
    none,
    intro,        // the page's words under its title
    heading,      // a group's name: the ref's label
    card_original, // the Welcome's cards: the preset, then the next page
    card_balanced,
    card_modern,
    card_keep, // the settings as they are, then the next page (only offered when there were some)
    skip,      // the first start: nothing changed, done
    cancel,    // run again: everything put back, done
    compare,   // Lighting: the view with the page's settings off, for as long as it is on
    defaults,  // Controls: the default bindings to load (a scheme, a controller's layout); picks which rows show
    pad_note,  // Controls, with a controller: what the controller does
    keys_note, // Controls, keyboard only: the keys that turn, look and examine
    next,      // the end of each page
    finish,    // the last page's
};

// what the player plays with, by the Default Bindings picked: which of the Controls page's rows show
enum class SetupDevice { any, keyboard, keys_only, pad };

// what the Lighting page has behind it (player_menu.cpp tells it)
enum class SetupView { none, loading, shown };

struct SetupRowRef {
    const char *section_id; // a player menu row: its section and label
    const char *label;      // (or a heading's words)
    SetupDevice device;
    SetupOwn own;
    const char *while_on[2] = {}; // settings-file toggles: the row shows only while each named one is on
};

class SetupFlow final : public ViewRows {
public:
    explicit SetupFlow(PlayerRows &rows) : rows_(rows) {
    }

    // opens on the Welcome. had_settings: offer Current Settings; pad: the Controls page starts on the controller
    // (else on the scheme picked last)
    void open(SetupStart start, bool had_settings, bool pad);
    SetupResult press(MenuInput input);
    void point_at_row(int row) {
        model_.point_at_row(row);
    }
    SetupResult click_row(int row);
    // a page in the sidebar: only one already reached
    void click_page(int page);
    // the sound of the last input (the model's, or a page's move)
    MenuCue take_cue();
    // straight to that page, as if every page before it was seen (the pictures: --ui-shot setup-display@V)
    void show_page(int page);

    MenuModel &model() {
        return model_;
    }
    const MenuModel &model() const {
        return model_;
    }
    int page() const {
        return model_.section();
    }
    int pages_reached() const {
        return reached_;
    }
    // the sidebar may go there: reached already, and of use with the settings as they are
    bool page_open(int page) const;
    bool on_lighting() const;
    // the Lighting page's view, and Compare: the view is to be drawn with the page's settings off
    void set_view(SetupView view) {
        view_ = view;
    }
    bool comparing() const {
        return compare_ && on_lighting();
    }
    bool again() const {
        return start_ == SetupStart::again;
    }
    // the page of that id (page_ids), or -1
    static int page_of(const char *id);
    static const char *page_ids();

    // ---- MenuRows, ViewRows: page n is section n ----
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
    const char *section_id(int section) const override;
    const char *section_title(int section) const override;
    std::string label(int section, int row) const override;
    std::string value_text(int section, int row) const override;
    std::string choice_label(int section, int row, int choice) const override;
    std::string help(int section, int row) const override;
    std::string help_note(int section, int row) const override;
    bool has_help(int) const override {
        return true;
    }
    float number_fraction(int section, int row) const override;
    std::string slot_name(int section, int row, int slot) const override;
    bool slot_shared(int section, int row, int slot) const override;
    bool listening(int section, int row, int slot) const override;
    int listen_left_ms() const override;
    std::string row_class(int section, int row) const override;
    std::string row_detail(int section, int row) const override;

private:
    bool shown(const SetupRowRef &ref) const;
    const SetupRowRef *ref(int page, int row) const;
    // the player menu's row a ref names: false when it has none
    bool found(const SetupRowRef *ref, int &section, int &row) const;
    SetupResult take(SetupOwn own);
    void go_to(int page);
    // the next page that way that is of use, or the same page at the end
    int page_beside(int page, int direction) const;
    void apply(int preset);
    void pick_set(int choice);
    void remember();
    void put_back();
    // the preset whose values the settings hold now, or -1
    int preset_now() const;

    PlayerRows &rows_;
    MenuModel model_{*this};
    SetupStart start_ = SetupStart::first;
    bool had_settings_ = false;
    SetupDevice device_ = SetupDevice::keyboard;
    int reached_ = 0;
    SetupView view_ = SetupView::none;
    bool compare_ = false;
    SetupOwn pending_ = SetupOwn::none; // an own row activated, for press / click_row to take
    MenuCue cue_ = MenuCue::none;
    // what the setup can change, as it was when it opened (Cancel): settings keys, and the pages' rows
    std::vector<std::pair<std::string, std::string>> keys_was_;
    std::vector<std::pair<std::pair<int, int>, std::string>> rows_was_;
    std::vector<std::string> binds_was_; // every action's slots, then the scheme (Cancel)
    int scheme_was_ = 0;
    std::vector<std::string> passed_keys_; // the key slots Keyboard Only took over, until a set is stayed on (pick_set)
};

} // namespace player_menu

#endif
