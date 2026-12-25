// The Load and Save screens (port/ui/save_screen.h)
#include "save_screen.h"

#include "bound_key.h"
#include "key_caps.h"
#include "save_text.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string_view>

extern "C" {
#include "../platform/save_slots.h"
#include <port/saves.h>
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace player_menu {

namespace {

constexpr int list_max = 512; // saves read for one slot (quick and manual)
constexpr int slots_max = 1000;

void escaped(std::string &out, std::string_view text) {
    for (char c : text) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += c;
        }
    }
}

std::string esc(std::string_view text) {
    std::string out;
    escaped(out, text);
    return out;
}

std::string attr(const char *name, int value) {
    return std::string(" ") + name + "=\"" + std::to_string(value) + "\"";
}

// 3:12:40
std::string play_time(int seconds) {
    char text[32];
    seconds = std::max(seconds, 0);
    std::snprintf(text, sizeof text, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    return text;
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
    return at == time_t(-1) ? std::string() : save_when(int64_t(at));
}

std::string kind_name(const PortSaveEntry &e) {
    if (e.kind == SAVE_KIND_QUICK) {
        return "Quick Save";
    }
    return "Save " + std::to_string(e.number);
}

// "New Game+", "New Game+2"...
std::string plus_name(int plus) {
    return "New Game+" + (plus > 1 ? std::to_string(plus) : std::string());
}

// which New Game+ a save is, and that it was cleared, after its name in the row
std::string marks_rml(const PortSaveEntry &e) {
    std::string out;
    if (e.facts.plus > 0) {
        out += "<tag class=\"plus\">" + plus_name(e.facts.plus) + "</tag>";
    }
    if (e.facts.cleared) {
        out += "<tag class=\"cleared\">Cleared</tag>";
    }
    return out;
}

int next_plus(const PortSaveEntry &e) {
    return std::min(e.facts.plus + 1, PORT_NEW_GAME_PLUS_MOST);
}

// a thumbnail file's size (its header): false when it does not read
bool thumb_size(const char *path, int &w, int &h) {
    unsigned char head[16];
    FILE *f = std::fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    bool ok = std::fread(head, sizeof head, 1, f) == 1 && std::memcmp(head, "STTHUMB", 7) == 0;
    std::fclose(f);
    if (ok) {
        w = head[8] | head[9] << 8;
        h = head[10] | head[11] << 8;
    }
    return ok && w > 0 && h > 0;
}

// the save's picture fitted into a box of box_w x box_h dp (its own shape, centred), or a dark box when it has none
std::string thumb_rml(const PortSaveEntry &e, float box_w, float box_h, const char *cls) {
    int w = 0, h = 0;
    char style[200];
    if (e.thumb[0] != 0 && thumb_size(e.thumb, w, h)) {
        float scale = std::min(box_w / float(w), box_h / float(h));
        float dw = float(w) * scale, dh = float(h) * scale;
        std::snprintf(style, sizeof style, "width: %.1fdp; height: %.1fdp; margin-left: %.1fdp; margin-top: %.1fdp;",
                      double(dw), double(dh), double((box_w - dw) / 2), double((box_h - dh) / 2));
        // (the time in the name: a save written over in this place shows its new picture, not RmlUi's kept one)
        return std::string("<thumbbox class=\"") + cls + "\"><img src=\"save-thumb:" + std::to_string(e.time) + "|" +
               esc(e.thumb) + "\" style=\"" + style + "\"/></thumbbox>";
    }
    return std::string("<thumbbox class=\"") + cls + " none\"><nothumb>No picture</nothumb></thumbbox>";
}

std::string prompt(std::initializer_list<const char *> keys, std::initializer_list<const char *> pad, bool use_pad,
                   const char *what, const char *action);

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

void SaveScreen::click_slot(int index) {
    if (picker_) {
        click_row(index);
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

void SaveScreen::click_action(const std::string &action) {
    if (action == "back") {
        press(MenuInput::back);
    } else if (action == "delete") {
        press(MenuInput::clear);
    } else if (action == "rename") {
        rename_start();
    } else if (action == "new-game-plus") {
        ask_plus();
    } else if (action == "choose") {
        press(MenuInput::confirm);
    } else if (action == "slot-prev") {
        press(MenuInput::previous_section);
    } else if (action == "slot-next") {
        int was = slot_;
        press(MenuInput::next_section);
        if (slot_ == was && !picker_ && slot_ > 0 && dialog_ == Dialog::none && !chosen_) {
            select_slot(0); // (a click on the prompt goes round: the last slot, then the first)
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

// ---- The page ----------------------------------------------------------------------------------------------------
std::string SaveScreen::heading_rml() const {
    if (new_game_) {
        return "<crumb>New Game</crumb>Choose a Slot";
    }
    if (picker_) {
        return "<crumb>Load</crumb>Save Slots";
    }
    if (slots_.empty()) {
        return "";
    }
    const Slot &s = slots_[size_t(slot_)];
    return std::string(save_ ? "<crumb>Save</crumb>" : "<crumb>Load</crumb>") + esc(s.name) + (s.fresh ? " (New)" : "");
}

std::string SaveScreen::side_rml() const {
    return ""; // (no sidebar: the slots are the picker's rows; Save shows its slot in the title, Q / E change it)
}

std::string SaveScreen::rows_rml() const {
    std::string out;
    if (picker_) {
        // the slot picker: each slot with its newest quick save's picture, its name and last played, the place of
        // its newest save and its figures; (new game) New slot first
        int base = new_game_ ? 1 : 0;
        if (new_game_) {
            bool focused = slot_ < 0;
            out += "<row id=\"row-0\"" + attr("data-row", 0) + " class=\"save new" + (focused ? " focused" : "") + "\">";
            out += focused ? "<glow/>" : "";
            out += "<thumbbox class=\"small none\"><plus>+</plus></thumbbox><st1><tag>New Slot</tag>Slot " +
                   std::to_string(new_slot_) + "</st1><st2>Other slots are kept</st2></row>";
            if (!slots_.empty()) {
                out += "<heading>Overwrite a Slot</heading>";
            }
        }
        for (size_t i = 0; i < slots_.size(); i++) {
            const Slot &sl = slots_[i];
            bool focused = int(i) == slot_;
            int r = int(i) + base;
            out += "<row id=\"row-" + std::to_string(r) + "\"" + attr("data-row", r) + " class=\"save slot" +
                   (focused ? " focused" : "") + (sl.slot == port_save_slot() ? " current" : "") + "\">";
            out += focused ? "<glow/>" : "";
            if (sl.has_quick) {
                out += thumb_rml(sl.quick, 48.0f, 27.0f, "small");
            } else {
                out += "<thumbbox class=\"small none\"><nothumb>No picture</nothumb></thumbbox>";
            }
            std::string played = played_when(sl.last_played);
            out += "<st1>" + (played.empty() ? std::string() : "<when>Played " + esc(played) + "</when>") +
                   "<tag class=\"slot\">" + esc(sl.name) + "</tag>" + (sl.saves > 0 ? marks_rml(sl.newest) : std::string()) +
                   (sl.saves > 0 ? esc(save_place(sl.newest.facts.area)) : std::string("Nothing saved yet")) + "</st1>";
            if (sl.saves > 0) {
                out += "<st2><f>SP " + std::to_string(sl.newest.facts.sp_total) + "</f><f>" +
                       play_time(sl.newest.facts.play_seconds) + "</f><f>" + std::to_string(sl.saves) +
                       (sl.saves == 1 ? " save" : " saves") + "</f></st2>";
            }
            out += "</row>";
        }
        return out;
    }
    if (save_) {
        bool focused = row_ == 0;
        out += "<row id=\"row-0\"" + attr("data-row", 0) + " class=\"save new" + (focused ? " focused" : "") + "\">";
        out += focused ? "<glow/>" : "";
        const Slot *s = cur();
        out += "<thumbbox class=\"small none\"><plus>+</plus></thumbbox><st1><tag>New Save</tag>";
        out += s != nullptr ? "in " + esc(s->name) + (s->fresh ? " (new slot)" : "") : std::string();
        out += "</st1><st2>" + std::string(s != nullptr && s->slot != port_save_slot()
                                               ? "Saving here makes this the active slot"
                                               : "Other saves are kept") +
               "</st2></row>";
        if (!saves_.empty()) {
            out += "<heading>Saves</heading>";
        }
    } else if (slots_.empty() || saves_.empty()) {
        out += "<note>No saves in this slot yet.</note>";
        return out;
    }
    bool quick_heading = false, manual_heading = false;
    for (int r = save_ ? 1 : 0; r < row_count(); r++) {
        const PortSaveEntry &e = *entry_at(r);
        if (!save_ && e.kind == SAVE_KIND_QUICK && !quick_heading) {
            out += "<heading class=\"first\">Quick Saves</heading>";
            quick_heading = true;
        }
        if (!save_ && e.kind == SAVE_KIND_MANUAL && !manual_heading) {
            out += std::string("<heading") + (quick_heading ? "" : " class=\"first\"") + ">Saves</heading>";
            manual_heading = true;
        }
        bool focused = r == row_;
        out += "<row id=\"row-" + std::to_string(r) + "\"" + attr("data-row", r) + " class=\"save" +
               (focused ? " focused" : "") + "\">";
        out += focused ? "<glow/>" : "";
        out += thumb_rml(e, 48.0f, 27.0f, "small");
        // (the date floats right of the place, which wraps under it rather than run beneath it when both do not
        // fit, at a large Menu Size; the figures wrap a whole figure at a time: nothing is cut off or overlaps)
        out += "<st1><when>" + esc(save_when(e.time)) + "</when><tag class=\"" +
               std::string(e.kind == SAVE_KIND_QUICK ? "quick" : "manual") + "\">" + kind_name(e) + "</tag>" + marks_rml(e) +
               esc(save_place(e.facts.area)) + "</st1>";
        char hp[48], mp[48];
        std::snprintf(hp, sizeof hp, "HP %d/%d", e.facts.hp, e.max_hp);
        std::snprintf(mp, sizeof mp, "MP %d/%d", e.facts.mp, e.max_mp);
        out += "<st2><f>SP " + std::to_string(e.facts.sp_total) + "</f><f>" + play_time(e.facts.play_seconds) +
               "</f><f>" + hp + "</f><f>" + mp + "</f><f>Kills " + std::to_string(e.facts.kills) + "</f><f>Items " +
               std::to_string(e.facts.items) + "</f></st2></row>";
    }
    return out;
}

std::string SaveScreen::help_rml() const {
    std::string out;
    if (new_game_ && cur() == nullptr) {
        out += "<h>New Slot</h><p>Starts the new game in Slot " + std::to_string(new_slot_) +
               ". Other slots and their saves are kept.</p>";
        return out;
    }
    if (cur() == nullptr) {
        return out;
    }
    const Slot &s = *cur();
    const PortSaveEntry *e = entry_at(row_);
    if (new_game_) {
        out += "<h>" + esc(s.name) + "</h>";
        if (s.saves > 0) {
            out += thumb_rml(s.has_quick ? s.quick : s.newest, 140.0f, 79.0f, "big");
            out += "<p>" + std::to_string(s.saves) + (s.saves == 1 ? " save" : " saves") + ". Latest: " +
                   esc(save_place(s.newest.facts.area)) + ", " + esc(save_when(s.newest.time)) + ".</p>";
            out += "<p class=\"keys\">Starting a new game here permanently deletes these saves, after a confirmation.</p>";
        } else {
            out += "<p>Empty slot. The new game starts here.</p>";
        }
        return out;
    }
    if (picker_) {
        out += "<h>" + esc(s.name) + "</h>";
        if (s.saves > 0) {
            out += thumb_rml(s.has_quick ? s.quick : s.newest, 140.0f, 79.0f, "big");
            out += "<p>" + std::to_string(s.saves) + (s.saves == 1 ? " save" : " saves") + ". Latest: " +
                   esc(save_place(s.newest.facts.area)) + ", " + esc(save_when(s.newest.time)) + ".</p>";
        } else {
            out += "<p>No saves in this slot yet.</p>";
        }
        out += std::string("<p class=\"keys\">") + (s.slot == port_save_slot() ? "This is the active slot. " : "") +
               "Open the slot to see its saves. Loading one makes this the active slot.</p>";
        return out;
    }
    if (save_ && row_ == 0) {
        out += "<h>New Save</h><p>Adds a new save to " + esc(s.name) +
               (s.fresh ? " (new slot)" : "") + ". Other saves are kept.</p>";
        if (s.slot != port_save_slot()) {
            char now[128];
            port_save_slot_name(port_save_slot(), now, sizeof now);
            out += "<p class=\"keys\">Active slot: " + esc(now) + ". Saving here makes " + esc(s.name) +
                   " the active slot, which quick saves also use.</p>";
        } else {
            out += "<p class=\"keys\">Change Slot selects another slot or a new one.</p>";
        }
        return out;
    }
    if (e == nullptr) {
        return out;
    }
    out += "<h>" + esc(save_place(e->facts.area)) + "</h>";
    out += thumb_rml(*e, 140.0f, 79.0f, "big");
    out += "<facts>";
    auto fact = [&out](const char *name, const std::string &value) {
        out += "<fact><fn>" + std::string(name) + "</fn><fv>" + esc(value) + "</fv></fact>";
    };
    fact("Saved", save_when(e->time));
    fact("Play time", play_time(e->facts.play_seconds));
    fact("SP", std::to_string(e->facts.sp_total));
    fact("HP", std::to_string(e->facts.hp) + " / " + std::to_string(e->max_hp));
    fact("MP", std::to_string(e->facts.mp) + " / " + std::to_string(e->max_mp));
    fact("Kills", std::to_string(e->facts.kills));
    fact("Items", std::to_string(e->facts.items));
    out += "</facts>";
    if (e->kind == SAVE_KIND_QUICK) {
        out += e->exact ? "<n class=\"good\">Quick save. Restores the exact moment, creatures included.</n>"
                        : "<n>Quick save from another build. Loads like a save point save.</n>";
    } else {
        out += "<n class=\"good\">Saved at a save point.</n>";
    }
    if (!save_ && e->facts.cleared) {
        out += "<p>Game cleared. " + std::string(can_start_plus() ? "New Game+ can be started from this save."
                                                                 : "For New Game+, load from the title screen.") + "</p>";
    }
    return out;
}

std::string SaveScreen::dialog_rml() const {
    if (dialog_ == Dialog::none) {
        return "";
    }
    std::string out = "<dh>";
    if (dialog_ == Dialog::rename) {
        out += "Rename Slot</dh><typed>" + esc(typed_) + "<caret>|</caret></typed>";
        out += "<dp>Type a name. Enter to keep, Escape to cancel. Empty: \"Slot " +
               std::to_string(slots_[size_t(slot_)].slot) + "\".</dp>";
        return out;
    }
    const PortSaveEntry *e = entry_at(row_);
    if (dialog_ == Dialog::overwrite) {
        out += "Overwrite This Save?</dh>";
        if (e != nullptr) {
            out += "<dp>" + esc(kind_name(*e)) + ", " + esc(save_place(e->facts.area)) + ", " +
                   esc(save_when(e->time)) + "</dp>";
        }
    } else if (dialog_ == Dialog::delete_save) {
        out += "Delete This Save?</dh>";
        if (e != nullptr) {
            out += "<dp>" + esc(kind_name(*e)) + ", " + esc(save_place(e->facts.area)) + ", " +
                   esc(save_when(e->time)) + "</dp>";
        }
        out += "<dp class=\"warn\">This cannot be undone.</dp>";
    } else if (dialog_ == Dialog::new_game_over && cur() != nullptr) {
        const Slot &s = *cur();
        out += "Overwrite This Slot?</dh><dp>" + esc(s.name) + ": " + std::to_string(s.saves) +
               (s.saves == 1 ? " save" : " saves") + "</dp>";
        out += "<dp class=\"warn\">All saves in this slot are deleted. This cannot be undone.</dp>";
    } else if (dialog_ == Dialog::new_game_plus && e != nullptr) {
        out += "Start " + plus_name(next_plus(*e)) + "?</dh>";
        out += "<dp>Your gear, consumables, Cunes, creature book and versus creatures are kept.</dp>";
        out += "<dp>Stats, keys, story items, Soul Pods and the tower are reset.</dp>";
        out += "<dp>The new game starts in Slot " + std::to_string(new_slot_) + " (new). This save is not changed.</dp>";
    } else if (cur() != nullptr) {
        const Slot &s = *cur();
        out += "Delete This Slot?</dh><dp>" + esc(s.name) + ": " + std::to_string(s.saves) +
               (s.saves == 1 ? " save" : " saves") + "</dp>";
        out += "<dp class=\"warn\">All saves in this slot are deleted. This cannot be undone.</dp>";
    }
    out += "<choices>";
    for (int c = 0; c < 2; c++) {
        const char *yes = dialog_ == Dialog::overwrite ? "Overwrite" : dialog_ == Dialog::new_game_over ? "Delete and Start" : dialog_ == Dialog::new_game_plus ? "Start" : "Delete";
        out += "<choice" + attr("data-choice", c) + (c == dialog_choice_ ? " class=\"lit\"><lens/>" : ">") +
               (c == 0 ? yes : "Cancel") + "</choice>";
    }
    out += "</choices>";
    return out;
}

std::string SaveScreen::status_rml() const {
    std::string line = status_.empty() ? std::string(port_saves_message()) : status_;
    return line.empty() ? "" : "<status>" + esc(line) + "</status>";
}

namespace {

// a key or button as its picture (key_caps.h), as the player menu's prompts show them
std::string key_rml_of(std::string_view name) {
    KeyCap cap = key_cap(name);
    if (cap.width <= 0) {
        return "";
    }
    char style[160];
    std::snprintf(style, sizeof style, "width: %ddp; height: %ddp; decorator: image(game-art:%s);", cap.width,
                  cap.height, cap.picture.c_str());
    bool key = cap.picture.rfind("keycap", 0) == 0; // (menu.rcss kc.key)
    return std::string(key ? "<kc class=\"key\" style=\"" : "<kc style=\"") + style + "\">" +
           (cap.small_label ? "<t>" : "") + esc(cap.label) +
           (cap.small_label ? "</t>" : "") + "</kc>";
}

std::string prompt(std::initializer_list<const char *> keys, std::initializer_list<const char *> pad, bool use_pad,
                   const char *what, const char *action) {
    std::string out = std::string("<prompt") + (action != nullptr ? std::string(" data-action=\"") + action + "\"" : "") +
                      ">";
    for (const char *name : use_pad ? pad : keys) {
        out += key_rml_of(name);
    }
    return out + what + "</prompt>";
}

} // namespace

std::string SaveScreen::prompts_rml(bool pad) const {
    std::string out;
    if (dialog_ == Dialog::rename) {
        out += "<prompt class=\"wait\">Type a Name</prompt>";
        out += prompt({"Return"}, {"Return"}, false, "Confirm", "choose");
        out += prompt({"Escape"}, {"Escape"}, false, "Cancel", "back");
        return out;
    }
    if (dialog_ != Dialog::none) {
        out += prompt({"Left", "Right"}, {"Pad dpleftright"}, pad, "Move", nullptr);
        out += prompt({"Return"}, {"Pad a"}, pad, "Confirm", "choose");
        out += prompt({"Escape"}, {"Pad b"}, pad, "Cancel", "back");
        return out;
    }
    out += prompt({"Up", "Down"}, {"Pad dpupdown"}, pad, "Move", nullptr);
    if (save_) {
        out += prompt({"Return"}, {"Pad a"}, pad, "Save", "choose");
        out += prompt({menu_key(PORT_ACT_PAGE_PREV, "PageUp"), menu_key(PORT_ACT_PAGE_NEXT, "PageDown")}, {"Pad leftshoulder", "Pad rightshoulder"}, pad, "Change Slot", "slot-next");
        out += prompt({"Delete"}, {"Pad x"}, pad, "Delete", "delete");
    } else if (new_game_) {
        out += prompt({"Return"}, {"Pad a"}, pad, "Start", "choose");
        out += prompt({"Delete"}, {"Pad x"}, pad, "Delete Slot", "delete");
        out += prompt({"R"}, {"Pad y"}, pad, "Rename", "rename");
    } else if (picker_) {
        out += prompt({"Return"}, {"Pad a"}, pad, "Open", "choose");
        out += prompt({"Delete"}, {"Pad x"}, pad, "Delete Slot", "delete");
        out += prompt({"R"}, {"Pad y"}, pad, "Rename", "rename");
    } else {
        out += prompt({"Return"}, {"Pad a"}, pad, "Load", "choose");
        if (can_start_plus()) {
            out += prompt({"N"}, {"Pad y"}, pad, plus_name(next_plus(*entry_at(row_))).c_str(), "new-game-plus");
        }
        out += prompt({menu_key(PORT_ACT_PAGE_PREV, "PageUp"), menu_key(PORT_ACT_PAGE_NEXT, "PageDown")}, {"Pad leftshoulder", "Pad rightshoulder"}, pad, "Change Slot", "slot-next");
        out += prompt({"Delete"}, {"Pad x"}, pad, "Delete", "delete");
    }
    out += prompt({"Escape"}, {"Pad b"}, pad, "Back", "back");
    return out;
}

} // namespace player_menu
