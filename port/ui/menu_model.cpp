// The player menu's moving about (port/ui/menu_model.h)
#include "menu_model.h"

#include <algorithm>

namespace player_menu {

bool MenuModel::usable(int row) const {
    if (row < 0 || row >= rows_.row_count(section_)) {
        return false;
    }
    RowShape shape = rows_.shape(section_, row);
    return shape.enabled && shape.kind != RowKind::heading && shape.kind != RowKind::note;
}

int MenuModel::first_usable() const {
    return usable_from(-1, 1);
}

// The first usable row after (or before) row, going that way; -1 when there is none
int MenuModel::usable_from(int row, int direction) const {
    for (int at = row + direction; at >= 0 && at < rows_.row_count(section_); at += direction) {
        if (usable(at)) {
            return at;
        }
    }
    return -1;
}

void MenuModel::settle() {
    if (section_ >= rows_.section_count()) {
        section_ = 0;
    }
    if (!usable(row_)) {
        // the row went dim: the next one down, else the one before
        int next = usable_from(row_, 1);
        int count = rows_.row_count(section_);
        row_ = next >= 0 ? next : usable_from(row_ < count ? row_ : count, -1);
    }
    if (row_ >= 0) {
        RowShape shape = rows_.shape(section_, row_);
        if (shape.kind == RowKind::binding && slot_ >= shape.choice_count) {
            slot_ = shape.choice_count > 0 ? shape.choice_count - 1 : 0;
        }
    }
    if (list_open_) {
        RowShape shape = row_ >= 0 ? rows_.shape(section_, row_) : RowShape{};
        if (row_ < 0 || shape.kind != RowKind::choice || shape.choice_count <= 0) {
            list_open_ = false;
        } else if (list_choice_ >= shape.choice_count) {
            list_choice_ = shape.choice_count - 1;
        }
    }
}

void MenuModel::open_at(int section) {
    release_number(); // (a held bar is let go: its value kept)
    section_ = section >= 0 && section < rows_.section_count() ? section : 0;
    list_open_ = false;
    row_ = first_usable();
}

// (the last cue made wins: Right then Clear on a slot is the clear's)
void MenuModel::cue(MenuCue cue) {
    if (cue != MenuCue::none) {
        cue_ = cue;
    }
}

MenuCue MenuModel::take_cue() {
    MenuCue taken = cue_;
    cue_ = MenuCue::none;
    return taken;
}

bool MenuModel::step_row(int delta) {
    if (row_ < 0) {
        return false;
    }
    RowShape shape = rows_.shape(section_, row_);
    switch (shape.kind) {
    case RowKind::choice: {
        int next = (shape.current < 0 ? (delta > 0 ? -1 : shape.choice_count) : shape.current) + delta;
        if (next < 0 || next >= shape.choice_count) {
            return false;
        }
        rows_.choose(section_, row_, next);
        return true;
    }
    case RowKind::toggle: {
        int wanted = delta > 0 ? 1 : 0;
        if (shape.current == wanted) {
            return false;
        }
        rows_.choose(section_, row_, wanted);
        return true;
    }
    case RowKind::number:
        rows_.step(section_, row_, delta);
        return true;
    case RowKind::binding: {
        int next = std::clamp(slot_ + delta, 0, shape.choice_count > 0 ? shape.choice_count - 1 : 0);
        bool moved = next != slot_;
        slot_ = next;
        return moved;
    }
    case RowKind::action:
    case RowKind::heading:
    case RowKind::note:
        break;
    }
    return false;
}

bool MenuModel::confirm_row() {
    if (row_ < 0) {
        return false;
    }
    RowShape shape = rows_.shape(section_, row_);
    switch (shape.kind) {
    case RowKind::choice:
        if (shape.choice_count <= 0) {
            return false;
        }
        list_open_ = true;
        list_choice_ = shape.current >= 0 ? shape.current : 0;
        return true;
    case RowKind::toggle:
        rows_.choose(section_, row_, shape.current ? 0 : 1);
        return true;
    case RowKind::action:
        rows_.activate(section_, row_);
        return true;
    case RowKind::binding:
        rows_.listen(section_, row_, slot_);
        return true;
    case RowKind::number:
    case RowKind::heading:
    case RowKind::note:
        break;
    }
    return false;
}

MenuResult MenuModel::press(MenuInput input) {
    settle();
    if (list_open_) {
        int count = rows_.shape(section_, row_).choice_count;
        int was = list_choice_;
        switch (input) {
        case MenuInput::up:
            list_choice_ = list_choice_ > 0 ? list_choice_ - 1 : 0;
            cue(list_choice_ != was ? MenuCue::move : MenuCue::none);
            break;
        case MenuInput::down:
            list_choice_ = list_choice_ + 1 < count ? list_choice_ + 1 : count - 1;
            cue(list_choice_ != was ? MenuCue::move : MenuCue::none);
            break;
        case MenuInput::confirm:
            list_open_ = false;
            rows_.choose(section_, row_, list_choice_);
            cue(MenuCue::confirm);
            break;
        case MenuInput::back:
            list_open_ = false;
            cue(MenuCue::back);
            break;
        case MenuInput::next_section:
        case MenuInput::previous_section:
            list_open_ = false;
            return press(input);
        case MenuInput::left:
        case MenuInput::right:
        case MenuInput::clear:
            break;
        }
        settle();
        return MenuResult::stay;
    }
    switch (input) {
    case MenuInput::up:
    case MenuInput::down: {
        int next = row_ < 0 ? first_usable() : usable_from(row_, input == MenuInput::up ? -1 : 1);
        cue(next >= 0 && next != row_ ? MenuCue::move : MenuCue::none);
        row_ = next >= 0 ? next : row_;
        break;
    }
    case MenuInput::left:
    case MenuInput::right:
        cue(step_row(input == MenuInput::left ? -1 : 1) ? MenuCue::move : MenuCue::none);
        break;
    case MenuInput::confirm:
        cue(confirm_row() ? MenuCue::confirm : MenuCue::refused);
        break;
    case MenuInput::clear:
        if (row_ >= 0 && rows_.shape(section_, row_).kind == RowKind::binding) {
            rows_.clear(section_, row_, slot_);
            cue(MenuCue::back);
        }
        break;
    case MenuInput::back:
        cue(MenuCue::back);
        return MenuResult::close;
    case MenuInput::next_section:
    case MenuInput::previous_section: {
        int count = rows_.section_count();
        open_at((section_ + (input == MenuInput::next_section ? 1 : count - 1)) % count);
        cue(count > 1 ? MenuCue::move : MenuCue::none);
        break;
    }
    }
    settle();
    return MenuResult::stay;
}

void MenuModel::point_at_row(int row) {
    settle();
    if (!list_open_ && usable(row) && row != row_) {
        row_ = row;
        cue(MenuCue::move);
    }
}

void MenuModel::click_row(int row) {
    settle();
    if (list_open_) {
        list_open_ = false; // a click outside the list closes it
        cue(MenuCue::back);
        return;
    }
    if (usable(row)) {
        row_ = row;
        cue(confirm_row() ? MenuCue::confirm : MenuCue::refused);
    } else if (row >= 0 && row < rows_.row_count(section_)) {
        RowKind kind = rows_.shape(section_, row).kind;
        cue(kind != RowKind::heading && kind != RowKind::note ? MenuCue::refused : MenuCue::none); // (a dim row)
    }
    settle();
}

void MenuModel::click_step(int row, int delta) {
    settle();
    list_open_ = false;
    if (usable(row)) {
        row_ = row;
        cue(step_row(delta) ? MenuCue::move : MenuCue::none);
    }
    settle();
}

void MenuModel::click_choice(int choice) {
    settle();
    if (list_open_ && choice >= 0 && choice < rows_.shape(section_, row_).choice_count) {
        list_open_ = false;
        rows_.choose(section_, row_, choice);
        cue(MenuCue::confirm);
    }
    settle();
}

void MenuModel::click_slot(int row, int slot) {
    settle();
    list_open_ = false;
    if (usable(row) && rows_.shape(section_, row).kind == RowKind::binding && slot >= 0 &&
        slot < rows_.shape(section_, row).choice_count) {
        row_ = row;
        slot_ = slot;
        rows_.listen(section_, row_, slot_);
        cue(MenuCue::confirm);
    }
    settle();
}

int number_at(int lo, int hi, float fraction) {
    float f = fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
    int range = hi - lo;
    if (range <= 0) {
        return lo;
    }
    if (range <= 100) {
        return lo + int(f * float(range) + 0.5f);
    }
    int hundredths = int(f * 100.0f + 0.5f);
    return lo + (hundredths * range + 50) / 100;
}

void MenuModel::press_number(int row, float fraction) {
    settle();
    list_open_ = false;
    if (!usable(row) || rows_.shape(section_, row).kind != RowKind::number) {
        return;
    }
    row_ = row;
    drag_row_ = row;
    cue(rows_.drag(section_, row, fraction) ? MenuCue::move : MenuCue::none);
}

void MenuModel::drag_number(float fraction) {
    if (drag_row_ >= 0) {
        rows_.drag(section_, drag_row_, fraction); // (silent: the press made the sound)
    }
}

void MenuModel::release_number() {
    if (drag_row_ >= 0) {
        int row = drag_row_;
        drag_row_ = -1;
        rows_.drag_end(section_, row);
        settle();
    }
}

void MenuModel::click_section(int section) {
    if (section >= 0 && section < rows_.section_count() && section != section_) {
        open_at(section);
        cue(MenuCue::move);
    }
}

} // namespace player_menu
