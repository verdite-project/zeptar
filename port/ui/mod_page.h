// A mod's page in the menu's window (port/include/port/mod_pages.h): its words as notes, then its choices, or Close when it has
// none. A copy of the page as it opened. No RmlUi here: player_menu.cpp writes it (as a ViewRows) and gives it the input.
#ifndef PORT_UI_MOD_PAGE_H
#define PORT_UI_MOD_PAGE_H

#include <string>
#include <vector>

#include "menu_model.h"
#include "player_rows.h"

namespace player_menu {

class ModPage final : public ViewRows {
public:
    // the first page that waits
    void open();
    int number() const {
        return number_;
    }
    // in a small box over the picture, not the menu's whole window
    bool is_box() const {
        return box_;
    }
    // a choice was taken (or Close): the page is done
    bool done() const {
        return done_;
    }
    // its choice, or PORT_MOD_PAGE_CLOSED
    int answer() const {
        return answer_;
    }
    MenuModel &model() {
        return model_;
    }

    int section_count() const override {
        return 1;
    }
    int row_count(int section) const override;
    RowShape shape(int section, int row) const override;
    void activate(int section, int row) override;
    void choose(int, int, int) override {
    }
    void step(int, int, int) override {
    }
    void listen(int, int, int) override {
    }
    void clear(int, int, int) override {
    }
    const char *section_id(int) const override {
        return "mod-page";
    }
    const char *section_title(int) const override {
        return title_.c_str();
    }
    std::string label(int section, int row) const override;
    std::string value_text(int, int) const override {
        return "";
    }
    std::string choice_label(int, int, int) const override {
        return "";
    }
    std::string help(int, int) const override {
        return "";
    }
    std::string help_note(int, int) const override {
        return "";
    }
    bool has_help(int) const override {
        return false;
    }
    float number_fraction(int, int) const override {
        return 0.0f;
    }

private:
    int number_ = 0;
    bool box_ = false;
    std::string title_;
    std::vector<std::string> words_;   // a paragraph a row
    std::vector<std::string> choices_; // or Close
    bool only_close_ = false;
    bool done_ = false;
    int answer_ = -1;
    MenuModel model_{*this};
};

} // namespace player_menu

#endif
