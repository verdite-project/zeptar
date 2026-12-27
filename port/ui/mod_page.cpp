#include "mod_page.h"

#include <port/mod_pages.h>

#include <algorithm>
#include <string_view>

namespace player_menu {

namespace {

// (a line with nothing in it is a gap: a note needs something to be as high as a line)
std::vector<std::string> paragraphs(std::string_view text) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        out.emplace_back(end > 0 ? text.substr(0, end) : std::string_view("\xC2\xA0"));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

} // namespace

void ModPage::open() {
    number_ = port_mod_pages_first();
    box_ = port_mod_pages_is_box() != 0;
    title_ = port_mod_pages_title();
    words_ = paragraphs(port_mod_pages_words());
    choices_.clear();
    for (int i = 0; i < port_mod_pages_choice_count(); i++) {
        choices_.emplace_back(port_mod_pages_choice(i));
    }
    only_close_ = choices_.empty();
    if (only_close_) {
        choices_.emplace_back("Close");
    }
    done_ = false;
    answer_ = PORT_MOD_PAGE_CLOSED;
    model_.open_at(0);
}

int ModPage::row_count(int) const {
    return int(words_.size() + choices_.size());
}

RowShape ModPage::shape(int, int row) const {
    RowShape shape;
    shape.kind = size_t(row) < words_.size() ? RowKind::note : RowKind::action;
    shape.enabled = true;
    return shape;
}

void ModPage::activate(int, int row) {
    done_ = true;
    answer_ = only_close_ ? PORT_MOD_PAGE_CLOSED : row - int(words_.size());
}

std::string ModPage::label(int, int row) const {
    const size_t at = size_t(row);
    if (row < 0 || at >= words_.size() + choices_.size()) {
        return "";
    }
    return at < words_.size() ? words_[at] : choices_[at - words_.size()];
}

} // namespace player_menu
