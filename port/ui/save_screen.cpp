// The Load and Save screens (port/ui/save_screen.h)
#include "save_screen.h"

#include "bound_key.h"
#include "save_text.h"
#include "ui_text.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <utility>

extern "C" {
#include "../platform/save_slots.h"
#include <port/saves.h>
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace player_menu {

namespace {

constexpr int list_max = 512; // saves read for one slot (quick and manual)
constexpr int slots_max = 1000;

// 3:12:40
std::string play_time(int seconds) {
    char text[32];
    seconds = std::max(seconds, 0);
    std::snprintf(text, sizeof text, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    return text;
}

int64_t now() {
    return int64_t(std::time(nullptr));
}

// slot.ini's last_played ("2026-12-12 21:23:51") as the rows' dates show them ("Today 21:23"); "" without one
std::string played_when(const std::string &stamp) {
    struct tm t {};
    if (std::sscanf(stamp.c_str(), "%d-%d-%d %d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min,
                    &t.tm_sec) != 6) {
        return "";
    }
    t.tm_year -= 1900;
    t.tm_mon -= 1;
    t.tm_isdst = -1;
    time_t at = std::mktime(&t);
    return at == time_t(-1) ? std::string() : save_when_short(int64_t(at), now());
}

std::string kind_name(const PortSaveEntry &e) {
    return e.kind == SAVE_KIND_QUICK ? "Quick" : "Save " + std::to_string(e.number);
}

// "NG+", "NG+2"...
std::string plus_name(int plus) {
    return "NG+" + (plus > 1 ? std::to_string(plus) : std::string());
}

// which New Game+ a save is, and that it was cleared: "NG+2 Cleared"
std::string marks(const PortSaveEntry &e) {
    std::string out = e.facts.plus > 0 ? plus_name(e.facts.plus) : "";
    if (e.facts.cleared) {
        out += out.empty() ? "Cleared" : " Cleared";
    }
    return out;
}

int next_plus(const PortSaveEntry &e) {
    return std::min(e.facts.plus + 1, PORT_NEW_GAME_PLUS_MOST);
}

std::string saves_count(int count) {
    return std::to_string(count) + (count == 1 ? " save" : " saves");
}

SaveLine fact(const char *name, std::string value) {
    return {name, std::move(value), hud::Ink::dim, hud::Ink::text};
}

std::string of_most(int value, int most) {
    return std::to_string(value) + "/" + std::to_string(most);
}

SavePicture picture_of(const PortSaveEntry &e) {
    if (e.thumb[0] == 0) {
        return {SavePicture::From::missing, "", 0};
    }
    return {SavePicture::From::file, e.thumb, e.time};
}

// a row for a save's place under its first line
SaveRow place_row(SaveLine first, int area, std::string at_right, bool focused) {
    const hud::Ink ink = focused ? hud::Ink::text : hud::Ink::dim;
    const SavePlace place = save_place_lines(area);
    return {{std::move(first), {place.first, std::move(at_right), ink, hud::Ink::good}, {place.second, "", ink}}};
}

// `sheet` in the menus' language (docs/F1_MENU.md, "Languages"); what is typed stays as it is typed
SaveSheet in_menu_language(SaveSheet sheet) {
    const auto translate = [](std::string &text) { text = ui_text::shown(text); };
    const auto translate_line = [&](SaveLine &line) {
        translate(line.left);
        translate(line.right);
    };
    translate(sheet.where);
    translate(sheet.help.text);
    for (SaveRow &row : sheet.rows) {
        std::for_each(row.lines.begin(), row.lines.end(), translate_line);
    }
    std::for_each(sheet.facts.begin(), sheet.facts.end(), translate_line);
    if (sheet.question) {
        translate(sheet.question->ask);
        for (hud::Words &line : sheet.question->lines) {
            translate(line.text);
        }
    }
    for (SavePrompt &prompt : sheet.prompts) {
        translate(prompt.words);
    }
    return sheet;
}

SaveRow words_row(SaveLine first, std::string words, bool focused) {
    return {{std::move(first), {std::move(words), "", focused ? hud::Ink::text : hud::Ink::dim}, {}}};
}

} // namespace

// ---- The lists ----------------------------------------------------------------------------------------------------
void SaveScreen::read_slots(int keep_slot) {
    std::vector<int> numbers(slots_max);
    int n = port_save_slot_list(numbers.data(), slots_max);
    numbers.resize(size_t(n));
    int current = port_save_slot();
    if (!new_game_ && std::find(numbers.begin(), numbers.end(), current) == numbers.end()) {
        numbers.push_back(current); // (the current slot, even before anything is saved in it)
        std::sort(numbers.begin(), numbers.end());
    }
    slots_.clear();
    std::vector<PortSaveEntry> list(list_max);
    for (int number : numbers) {
        Slot s;
        s.slot = number;
        char name[128];
        port_save_slot_name(number, name, sizeof name);
        s.name = name;
        s.exists = port_save_slot_used(number) != 0;
        s.saves = port_saves_list(number, 1, !save_, list.data(), list_max);
        for (int i = 0; i < s.saves; i++) {
            if (i == 0 || list[size_t(i)].time > s.newest.time) {
                s.newest = list[size_t(i)];
            }
            if (list[size_t(i)].kind == SAVE_KIND_QUICK && (!s.has_quick || list[size_t(i)].time > s.quick.time)) {
                s.quick = list[size_t(i)];
                s.has_quick = true;
            }
        }
        char played[64];
        port_save_slot_last_played(number, played, sizeof played);
        s.last_played = played;
        slots_.push_back(s);
    }
    if (save_) {
        // (Save: a new slot after the others, the first unused number, unless the current slot is that one already)
        int fresh = port_save_slot_first_empty();
        if (std::find(numbers.begin(), numbers.end(), fresh) == numbers.end()) {
            Slot s;
            s.slot = fresh;
            char name[128];
            port_save_slot_name(fresh, name, sizeof name);
            s.name = name;
            s.fresh = true;
            slots_.push_back(s);
        }
    }
    slot_ = new_game_ ? -1 : 0;
    for (size_t i = 0; i < slots_.size(); i++) {
        if (slots_[i].slot == keep_slot) {
            slot_ = int(i);
        }
    }
    new_slot_ = port_save_slot_first_empty();
}

const SaveScreen::Slot *SaveScreen::cur() const {
    return slot_ >= 0 && slot_ < int(slots_.size()) ? &slots_[size_t(slot_)] : nullptr;
}

void SaveScreen::read_saves() {
    saves_.assign(list_max, PortSaveEntry{});
    const Slot *s = cur();
    int n = s == nullptr ? 0 : port_saves_list(s->slot, !save_, 1, saves_.data(), list_max);
    saves_.resize(size_t(n));
    row_ = std::min(row_, row_count() - 1);
    if (row_ < 0 && row_count() > 0) {
        row_ = 0;
    }
}

int SaveScreen::row_count() const {
    return int(saves_.size()) + (save_ ? 1 : 0);
}

const PortSaveEntry *SaveScreen::entry_at(int row) const {
    int i = save_ ? row - 1 : row;
    return i >= 0 && i < int(saves_.size()) ? &saves_[size_t(i)] : nullptr;
}

void SaveScreen::open(int screen) {
    save_ = screen == PORT_SAVES_SCREEN_SAVE;
    new_game_ = screen == PORT_SAVES_SCREEN_NEW_GAME;
    chosen_ = false;
    dialog_ = Dialog::none;
    typed_.clear();
    status_.clear();
    cue_ = MenuCue::none;
    first_ = 0;
    opened_++;
    // (Load) the slot picker first, on the current slot; (Save) the current slot's saves, on Save as new; (new game)
    // the picker on New slot
    read_slots(new_game_ ? -1 : port_save_slot());
    row_ = 0;
    read_saves();
    picker_ = !save_;
    port_log("[saves] screen: %s, slot %d, %d slots, %d saves\n",
             save_ ? "Save" : new_game_ ? "New game (the slots)" : "Load (the slots)", cur() ? cur()->slot : 0,
             int(slots_.size()), int(saves_.size()));
}

void SaveScreen::start_in(int slot, bool clear) {
    chosen_ = true;
    cue_ = MenuCue::confirm;
    port_saves_choose_slot(slot, clear ? 1 : 0);
}

void SaveScreen::open_slot() {
    if (new_game_) {
        const Slot *s = cur();
        if (s == nullptr) {
            start_in(new_slot_, false); // (New slot)
        } else if (s->saves > 0) {
            dialog_ = Dialog::new_game_over; // (its saves would go: ask first)
            dialog_choice_ = 1;
            cue_ = MenuCue::confirm;
        } else {
            start_in(s->slot, s->exists); // (nothing saved in it: nothing to warn of)
        }
        return;
    }
    if (slots_.empty() || slots_[size_t(slot_)].saves == 0) {
        cue_ = MenuCue::refused;
        status_ = "No saves in this slot yet";
        return;
    }
    picker_ = false;
    row_ = 0;
    read_saves();
    cue_ = MenuCue::confirm;
    port_log("[saves] Load screen: slot %d, %d saves\n", slots_[size_t(slot_)].slot, int(saves_.size()));
}

void SaveScreen::back_to_slots() {
    picker_ = true;
    cue_ = MenuCue::back;
    port_log("[saves] back to the slots\n");
}

void SaveScreen::select_slot(int index) {
    if (index < 0 || index >= int(slots_.size()) || index == slot_) {
        return;
    }
    slot_ = index;
    row_ = 0;
    read_saves();
    cue_ = MenuCue::move;
}

// ---- Input --------------------------------------------------------------------------------------------------------
void SaveScreen::choose_row() {
    if (chosen_) {
        return;
    }
    if (save_ && row_ == 0) {
        chosen_ = true;
        cue_ = MenuCue::confirm;
        port_saves_choose_new_in(cur() != nullptr ? cur()->slot : port_save_slot()); // (save as new, in that slot)
        return;
    }
    const PortSaveEntry *e = entry_at(row_);
    if (e == nullptr) {
        cue_ = MenuCue::refused;
        return;
    }
    if (save_) {
        dialog_ = Dialog::overwrite;
        dialog_choice_ = 1;
        cue_ = MenuCue::confirm;
        return;
    }
    chosen_ = true;
    cue_ = MenuCue::confirm;
    port_saves_choose(e);
}

bool SaveScreen::can_start_plus() const {
    if (save_ || new_game_ || picker_ || port_saves_from_title() == 0) {
        return false;
    }
    const PortSaveEntry *e = entry_at(row_);
    return e != nullptr && e->facts.cleared != 0;
}

void SaveScreen::ask_plus() {
    if (chosen_ || dialog_ != Dialog::none) {
        return;
    }
    if (!can_start_plus()) {
        cue_ = MenuCue::refused;
        return;
    }
    dialog_ = Dialog::new_game_plus;
    dialog_choice_ = 1;
    cue_ = MenuCue::confirm;
}

void SaveScreen::third_button() {
    if (picker_) {
        rename_start();
    } else {
        ask_plus();
    }
}

void SaveScreen::confirm_dialog(bool yes) {
    Dialog was = dialog_;
    dialog_ = Dialog::none;
    if (!yes) {
        cue_ = MenuCue::back;
        return;
    }
    cue_ = MenuCue::confirm;
    if (was == Dialog::new_game_over) {
        if (const Slot *s = cur()) {
            start_in(s->slot, true);
        }
    } else if (was == Dialog::new_game_plus) {
        if (const PortSaveEntry *e = entry_at(row_)) {
            chosen_ = port_saves_choose_new_game_plus(e) != 0;
        }
    } else if (was == Dialog::overwrite) {
        if (const PortSaveEntry *e = entry_at(row_)) {
            chosen_ = true;
            port_saves_choose(e);
        }
    } else if (was == Dialog::delete_save) {
        if (const PortSaveEntry *e = entry_at(row_)) {
            PortSaveEntry gone = *e;
            if (port_saves_delete(&gone) != 0) {
                status_ = "Could not delete the save";
            }
            int keep = slots_[size_t(slot_)].slot;
            read_slots(keep);
            read_saves();
            if (saves_.empty()) {
                picker_ = true; // (its last save gone: back to the slots)
            }
        }
    } else if (was == Dialog::delete_slot && cur() != nullptr) {
        int gone = cur()->slot;
        if (port_save_slot_delete(gone) != 0) {
            status_ = "Some saves in the slot could not be deleted";
        }
        int keep = slot_ > 0 ? slots_[size_t(slot_ - 1)].slot : new_game_ ? -1 : port_save_slot();
        read_slots(keep);
        row_ = 0;
        read_saves();
    }
}

void SaveScreen::rename_start() {
    if (cur() == nullptr || chosen_ || !picker_) {
        return;
    }
    dialog_ = Dialog::rename;
    // (an automatic name starts the typing empty: a name typed over it, not after it)
    const Slot &s = *cur();
    typed_ = s.name == "Slot " + std::to_string(s.slot) ? std::string() : s.name;
    cue_ = MenuCue::confirm;
}

void SaveScreen::press(MenuInput input) {
    if (chosen_) {
        return;
    }
    if (dialog_ == Dialog::rename) {
        if (input == MenuInput::back) {
            dialog_ = Dialog::none;
            cue_ = MenuCue::back;
        } else if (input == MenuInput::confirm) {
            int slot = slots_[size_t(slot_)].slot;
            if (port_save_slot_rename(slot, typed_.c_str()) != 0) {
                status_ = "Could not save the name";
            }
            dialog_ = Dialog::none;
            cue_ = MenuCue::confirm;
            read_slots(slot);
        }
        return;
    }
    if (dialog_ != Dialog::none) {
        switch (input) {
        case MenuInput::left:
        case MenuInput::right:
        case MenuInput::up:
        case MenuInput::down:
            dialog_choice_ = 1 - dialog_choice_;
            cue_ = MenuCue::move;
            break;
        case MenuInput::confirm:
            confirm_dialog(dialog_choice_ == 0);
            break;
        case MenuInput::back:
            confirm_dialog(false);
            break;
        default:
            break;
        }
        return;
    }
    status_.clear();
    switch (input) {
    case MenuInput::up:
    case MenuInput::down: {
        int step = input == MenuInput::up ? -1 : 1;
        if (picker_) {
            int to = slot_ + step;
            if (to >= (new_game_ ? -1 : 0) && to < int(slots_.size())) {
                slot_ = to;
                cue_ = MenuCue::move;
            }
        } else {
            int to = row_ + step;
            if (to >= 0 && to < row_count()) {
                row_ = to;
                cue_ = MenuCue::move;
            }
        }
        break;
    }
    case MenuInput::previous_section:
    case MenuInput::next_section:
        if (!picker_) {
            select_slot(slot_ + (input == MenuInput::next_section ? 1 : -1)); // (the next slot's saves; Save: where to)
        }
        break;
    case MenuInput::confirm:
        if (picker_) {
            open_slot();
        } else {
            choose_row();
        }
        break;
    case MenuInput::back:
        if (!save_ && !picker_) {
            back_to_slots(); // (the Load screen: back to the slots; the slots: out, as the card screen's cancel, or
                             // from the title, its menu again)
            break;
        }
        chosen_ = true;
        cue_ = MenuCue::back;
        port_saves_back();
        break;
    case MenuInput::clear:
        if (picker_) {
            if (cur() != nullptr && cur()->exists) {
                dialog_ = Dialog::delete_slot;
                dialog_choice_ = 1;
                cue_ = MenuCue::confirm;
            } else {
                cue_ = MenuCue::refused;
            }
        } else if (entry_at(row_) != nullptr) {
            dialog_ = Dialog::delete_save;
            dialog_choice_ = 1;
            cue_ = MenuCue::confirm;
        } else {
            cue_ = MenuCue::refused;
        }
        break;
    default:
        break;
    }
}

bool SaveScreen::key(const SDL_Event &e) {
    if (e.type != SDL_EVENT_KEY_DOWN || chosen_) {
        return false;
    }
    if (dialog_ != Dialog::rename) {
        if (e.key.scancode == SDL_SCANCODE_R && dialog_ == Dialog::none && picker_) {
            rename_start();
            return true;
        }
        if (e.key.scancode == SDL_SCANCODE_N && !e.key.repeat && can_start_plus() && dialog_ == Dialog::none) {
            ask_plus();
            return true;
        }
        return false;
    }
    // typing the slot's name: Enter keeps it, Escape cancels (press), Backspace takes the last character back
    SDL_Keycode k = e.key.key;
    if (e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_KP_ENTER) {
        press(MenuInput::confirm);
    } else if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
        press(MenuInput::back);
    } else if (e.key.scancode == SDL_SCANCODE_BACKSPACE) {
        if (!typed_.empty()) {
            typed_.pop_back();
            cue_ = MenuCue::move;
        }
    } else if (typed_.size() < 40 && k >= 32 && k < 127) {
        // (the key's character on the player's layout; Shift for capitals and the shifted signs of a US keyboard)
        char c = char(k);
        bool shift = (e.key.mod & SDL_KMOD_SHIFT) != 0, caps = (e.key.mod & SDL_KMOD_CAPS) != 0;
        if (c >= 'a' && c <= 'z' && shift != caps) {
            c = char(c - 'a' + 'A');
        } else if (shift) {
            static const char plain[] = "1234567890-=[];',./", shifted[] = "!@#$%^&*()_+{}:\"<>?";
            if (const char *at = std::strchr(plain, c)) {
                c = shifted[at - plain];
            }
        }
        typed_ += c;
        cue_ = MenuCue::move;
    }
    return true; // (every key while typing)
}

void SaveScreen::point_at_row(int row) {
    if (chosen_ || dialog_ != Dialog::none) {
        return;
    }
    if (picker_) {
        row -= new_game_ ? 1 : 0; // (new game: New slot is row 0)
        if (row >= (new_game_ ? -1 : 0) && row < int(slots_.size())) {
            slot_ = row; // (the picker's rows are the slots)
        }
    } else if (row >= 0 && row < row_count()) {
        row_ = row;
    }
}

void SaveScreen::point_at_choice(int choice) {
    if (dialog_ != Dialog::none && dialog_ != Dialog::rename && !chosen_) {
        dialog_choice_ = choice;
    }
}

void SaveScreen::click_row(int row) {
    if (chosen_ || dialog_ != Dialog::none) {
        return;
    }
    if (picker_) {
        row -= new_game_ ? 1 : 0;
        if (row >= (new_game_ ? -1 : 0) && row < int(slots_.size())) {
            slot_ = row;
            open_slot();
        }
        return;
    }
    if (row < 0 || row >= row_count()) {
        return;
    }
    row_ = row;
    choose_row();
}

void SaveScreen::click_choice(int choice) {
    if (dialog_ == Dialog::none || dialog_ == Dialog::rename) {
        return;
    }
    dialog_choice_ = choice;
    confirm_dialog(choice == 0);
}

void SaveScreen::click_action(SaveAction action) {
    switch (action) {
    case SaveAction::none:
        break;
    case SaveAction::choose:
        press(MenuInput::confirm);
        break;
    case SaveAction::back:
        press(MenuInput::back);
        break;
    case SaveAction::remove:
        press(MenuInput::clear);
        break;
    case SaveAction::rename:
        rename_start();
        break;
    case SaveAction::new_game_plus:
        ask_plus();
        break;
    case SaveAction::next_slot: {
        const int was = slot_;
        press(MenuInput::next_section);
        if (slot_ == was && !picker_ && slot_ > 0 && dialog_ == Dialog::none && !chosen_) {
            select_slot(0); // (a click on the prompt goes round: the last slot, then the first)
        }
        break;
    }
    }
}

MenuCue SaveScreen::take_cue() {
    MenuCue c = cue_;
    cue_ = MenuCue::none;
    return c;
}

std::string SaveScreen::describe() const {
    char text[1400];
    const PortSaveEntry *e = picker_ ? nullptr : entry_at(row_);
    const char *dialogs[] = {"", ", asking to write over", ", asking to delete the save", ", asking to delete the slot",
                             ", renaming", ", asking to clear the slot for the new game", ", asking to start a New Game+"};
    std::snprintf(text, sizeof text, "%s screen: slot %d, %s, row %d (%s)%s%s",
                  save_ ? "Save" : new_game_ ? "New game" : "Load", cur() ? cur()->slot : new_game_ ? new_slot_ : 0,
                  new_game_ && slot_ < 0 ? "on New slot" : picker_ ? "on the slots" : "on the saves",
                  row_, e != nullptr ? e->path : save_ && row_ == 0 ? "save as new" : "none", dialogs[int(dialog_)],
                  dialog_ == Dialog::rename ? (" \"" + typed_ + "\"").c_str() : "");
    return text;
}

// ---- What it shows --------------------------------------------------------------------------------------------------
int SaveScreen::shown_rows() const {
    return picker_ ? int(slots_.size()) + (new_game_ ? 1 : 0) : row_count();
}

int SaveScreen::focused_row() const {
    return picker_ ? slot_ + (new_game_ ? 1 : 0) : row_;
}

// the list scrolled as little as shows the focused row
void SaveScreen::keep_in_view() {
    const int focus = std::max(focused_row(), 0), most = std::max(shown_rows() - SaveSheet::rows_shown, 0);
    first_ = std::clamp(first_, focus - SaveSheet::rows_shown + 1, focus);
    first_ = std::clamp(first_, 0, most);
}

SaveRow SaveScreen::slot_row(int row) const {
    const bool focused = row == focused_row();
    if (new_game_ && row == 0) {
        return words_row({"New Slot", "Slot " + std::to_string(new_slot_), hud::Ink::hot}, "Other slots are kept", focused);
    }
    const Slot &s = slots_[size_t(row - (new_game_ ? 1 : 0))];
    SaveLine name{s.name, s.slot == port_save_slot() ? "Active" : "", hud::Ink::hot, hud::Ink::good};
    return s.saves > 0 ? place_row(std::move(name), s.newest.facts.area, marks(s.newest), focused)
                       : words_row(std::move(name), "Nothing saved yet", focused);
}

SaveRow SaveScreen::save_row(int row) const {
    const bool focused = row == row_;
    const PortSaveEntry *e = entry_at(row);
    if (e == nullptr) {
        const bool fresh = cur() != nullptr && cur()->fresh;
        return words_row({"New Save", "", hud::Ink::hot}, fresh ? "In a new slot" : "Other saves are kept", focused);
    }
    return place_row({kind_name(*e), save_when_short(e->time, now()), hud::Ink::hot}, e->facts.area, marks(*e), focused);
}

// the picture and the figures of what has the focus
void SaveScreen::add_details(SaveSheet &sheet) const {
    const Slot *s = cur();
    if (picker_ && s != nullptr && s->saves > 0) {
        const std::string played = played_when(s->last_played);
        sheet.picture = picture_of(s->has_quick ? s->quick : s->newest);
        sheet.facts = {fact("Saves", std::to_string(s->saves)), fact("SP", std::to_string(s->newest.facts.sp_total)),
                       fact("Time", play_time(s->newest.facts.play_seconds))};
        if (!played.empty()) {
            sheet.facts.push_back(fact("Played", played));
        }
    } else if (const PortSaveEntry *e = picker_ ? nullptr : entry_at(row_)) {
        sheet.picture = picture_of(*e);
        sheet.facts = {fact("HP", of_most(e->facts.hp, e->max_hp)), fact("MP", of_most(e->facts.mp, e->max_mp)),
                       fact("SP", std::to_string(e->facts.sp_total)), fact("Time", play_time(e->facts.play_seconds)),
                       fact("Kills", std::to_string(e->facts.kills)), fact("Items", std::to_string(e->facts.items))};
    } else if (save_) {
        const PortQuickInfo &here = *port_saves_player();
        const SavePlace place = save_place_lines(here.area);
        sheet.picture = {SavePicture::From::play, "", opened_};
        sheet.facts = {{place.first, "", hud::Ink::text}, {place.second, "", hud::Ink::text},
                       fact("HP", of_most(here.hp, here.max_hp)), fact("MP", of_most(here.mp, here.max_mp)),
                       fact("Time", play_time(here.play_seconds))};
    }
}

std::string SaveScreen::help() const {
    const Slot *s = cur();
    if (new_game_) {
        const bool deletes = s != nullptr && s->saves > 0;
        return deletes ? "Starting here deletes this slot's saves."
                       : "The new game starts in Slot " + std::to_string(s != nullptr ? s->slot : new_slot_) + ".";
    }
    if (s == nullptr) {
        return "";
    }
    if (picker_) {
        return s->slot == port_save_slot() ? "This is the active slot." : "Loading a save makes this the active slot.";
    }
    const PortSaveEntry *e = entry_at(row_);
    if (e == nullptr) {
        return s->slot == port_save_slot() ? "Adds a save to " + s->name + ", the active slot."
                                           : "Makes " + s->name + " active, for quick saves too.";
    }
    if (e->kind == SAVE_KIND_QUICK && !e->exact) {
        return "From another build: loads like a normal save.";
    }
    if (!save_ && e->facts.cleared) {
        return can_start_plus() ? "Game cleared. New Game+ can start from it." : "Cleared. New Game+ starts from the title.";
    }
    return e->kind == SAVE_KIND_QUICK ? "The exact moment, creatures included." : "Saved at a save point.";
}

SaveQuestion SaveScreen::question() const {
    const Slot *s = cur();
    const PortSaveEntry *e = entry_at(row_);
    SaveQuestion q;
    q.choice = dialog_choice_;
    auto add = [&q](hud::Ink ink, std::string text) { q.lines.push_back({ink, std::move(text)}); };
    auto add_save = [&] {
        if (e != nullptr) {
            add(hud::Ink::dim, kind_name(*e) + ", " + save_when(e->time));
            add(hud::Ink::dim, save_place(e->facts.area));
        }
    };
    auto add_slot = [&] {
        if (s != nullptr) {
            add(hud::Ink::dim, s->name + ": " + saves_count(s->saves));
        }
        add(hud::Ink::bad, "All its saves are deleted. This cannot be undone.");
    };
    switch (dialog_) {
    case Dialog::none:
        break;
    case Dialog::overwrite:
        q.ask = "Overwrite this save?";
        add_save();
        break;
    case Dialog::delete_save:
        q.ask = "Delete this save?";
        add_save();
        add(hud::Ink::bad, "This cannot be undone.");
        break;
    case Dialog::delete_slot:
        q.ask = "Delete this slot?";
        add_slot();
        break;
    case Dialog::new_game_over:
        q.ask = "Delete these saves and start?";
        add_slot();
        break;
    case Dialog::rename:
        q.ask = "Rename slot";
        q.typed = typed_;
        add(hud::Ink::dim, "Type a name. Left empty: \"Slot " + std::to_string(s != nullptr ? s->slot : 0) + "\".");
        break;
    case Dialog::new_game_plus:
        q.ask = "Start New Game+" + (e != nullptr && next_plus(*e) > 1 ? std::to_string(next_plus(*e)) : std::string()) + "?";
        add(hud::Ink::good, "Kept: gear, consumables, Cunes, creature book, versus creatures.");
        add(hud::Ink::dim, "Reset: stats, keys, story items, Soul Pods, the tower.");
        add(hud::Ink::dim, "Starts in Slot " + std::to_string(new_slot_) + " (new). This save stays as it is.");
        break;
    }
    return q;
}

std::vector<SavePrompt> SaveScreen::prompts(bool pad) const {
    std::vector<SavePrompt> out;
    auto add = [&](const char *key, const char *button, std::string words, SaveAction action) {
        out.push_back({{pad ? button : key}, std::move(words), action});
    };
    if (dialog_ == Dialog::rename) { // (typed on the keyboard)
        return {{{"Return"}, "Keep", SaveAction::choose}, {{"Escape"}, "Cancel", SaveAction::back}};
    }
    if (dialog_ != Dialog::none) {
        add("Return", port_controls_confirm_button(), "Choose", SaveAction::choose);
        add("Escape", port_controls_back_button(), "Cancel", SaveAction::back);
        return out;
    }
    add("Return", port_controls_confirm_button(), new_game_ ? "Start" : picker_ ? "Open" : save_ ? "Save" : "Load", SaveAction::choose);
    if (picker_) {
        if (cur() != nullptr) {
            add("R", "Pad y", "Rename", SaveAction::rename);
        }
        if (cur() != nullptr && cur()->exists) {
            add("Delete", "Pad x", "Delete", SaveAction::remove);
        }
    } else {
        if (can_start_plus()) {
            add("N", "Pad y", plus_name(next_plus(*entry_at(row_))), SaveAction::new_game_plus);
        }
        if (pad) {
            out.push_back({{"Pad leftshoulder", "Pad rightshoulder"}, "Slot", SaveAction::next_slot});
        } else {
            out.push_back({{menu_key(PORT_ACT_PAGE_PREV, "PageUp"), menu_key(PORT_ACT_PAGE_NEXT, "PageDown")}, "Slot",
                           SaveAction::next_slot});
        }
        if (entry_at(row_) != nullptr) {
            add("Delete", "Pad x", "Delete", SaveAction::remove);
        }
    }
    add("Escape", port_controls_back_button(), "Back", SaveAction::back);
    return out;
}

SaveSheet SaveScreen::sheet(bool pad) {
    SaveSheet sheet;
    const int rows = shown_rows();
    keep_in_view();
    sheet.title = new_game_ ? SaveTitle::new_game : save_ ? SaveTitle::save : SaveTitle::load;
    if (new_game_) {
        sheet.where = "Choose a slot";
    } else if (picker_) {
        sheet.where = std::to_string(slots_.size()) + (slots_.size() == 1 ? " slot" : " slots");
    } else if (const Slot *s = cur()) {
        sheet.where = s->name + (s->fresh ? " (new)" : "");
        sheet.count = rows > 1 ? of_most(row_ + 1, rows) : "";
    }
    sheet.first = first_;
    sheet.focus = focused_row();
    for (int row = first_; row < rows && row < first_ + SaveSheet::rows_shown; row++) {
        sheet.rows.push_back(picker_ ? slot_row(row) : save_row(row));
    }
    sheet.more_below = first_ + SaveSheet::rows_shown < rows;
    add_details(sheet);
    const std::string trouble = status_.empty() ? std::string(port_saves_message()) : status_;
    sheet.help = trouble.empty() ? hud::Words{hud::Ink::dim, help()} : hud::Words{hud::Ink::bad, trouble};
    if (dialog_ != Dialog::none) {
        sheet.question = question();
    }
    sheet.prompts = prompts(pad);
    return in_menu_language(std::move(sheet));
}

} // namespace player_menu
