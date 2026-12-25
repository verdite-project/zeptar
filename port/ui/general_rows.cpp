// The player menu's General and Quit sections (port/ui/general_rows.h)
#include "general_rows.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "player_rows.h"
#include "save_text.h"

#include <SDL3/SDL.h>

extern "C" {
#include "../platform/save_slots.h"
#include "../platform/saves.h"
#include <port/host.h>
#include <port/quicksave.h>
#include <port/update_notice.h>
}

namespace player_menu {

namespace {

bool headless = false;

// ---- The save slot ------------------------------------------------------------------------------------------------
constexpr int slots_max = 1000;
constexpr int saves_max = 512; // saves read for one slot

struct Slot {
    int number = 0;
    std::string name;
    int saves = 0;               // quick and manual
    PortSaveEntry newest{};      // of all of them (saves > 0)
    std::vector<PortSaveEntry> quick; // the ring's, newest first
};

// the slots as last read: files, so read as the menu opens, not at each picture
std::vector<Slot> slots;
int chosen = 0;  // in slots
int earlier = 0; // in the chosen slot's quick, from 1 (0: its newest is not "earlier")

Slot read_slot(int number) {
    Slot s;
    s.number = number;
    char name[128];
    port_save_slot_name(number, name, sizeof name);
    s.name = name;
    static std::vector<PortSaveEntry> list(saves_max);
    s.saves = port_saves_list(number, 1, 1, list.data(), saves_max);
    for (int i = 0; i < s.saves; i++) {
        const PortSaveEntry &e = list[size_t(i)];
        if (i == 0 || e.time > s.newest.time) {
            s.newest = e;
        }
        if (e.kind == SAVE_KIND_QUICK) {
            s.quick.push_back(e);
        }
    }
    return s;
}

void read_slots() {
    std::vector<int> numbers(slots_max);
    numbers.resize(size_t(port_save_slot_list(numbers.data(), slots_max)));
    const int current = port_save_slot();
    if (std::find(numbers.begin(), numbers.end(), current) == numbers.end()) {
        numbers.push_back(current); // (the current slot, even before anything is saved in it)
        std::sort(numbers.begin(), numbers.end());
    }
    slots.clear();
    for (int number : numbers) {
        slots.push_back(read_slot(number));
    }
    // a new one after them, unless the current slot is still empty itself
    const int fresh = port_save_slot_first_empty();
    if (std::find(numbers.begin(), numbers.end(), fresh) == numbers.end()) {
        Slot s;
        s.number = fresh;
        s.name = "New Slot";
        slots.push_back(s);
    }
    chosen = 0;
    for (size_t i = 0; i < slots.size(); i++) {
        if (slots[i].number == current) {
            chosen = int(i);
        }
    }
    earlier = slots[size_t(chosen)].quick.size() > 1 ? 1 : 0;
}

const Slot &slot_now() {
    if (slots.empty()) {
        read_slots();
    }
    return slots[size_t(chosen)];
}

bool is_current(const Slot &s) {
    return s.number == port_save_slot();
}

std::string current_name() {
    char name[128];
    port_save_slot_name(port_save_slot(), name, sizeof name);
    return name;
}

std::string newest_text(const Slot &s) {
    return s.saves == 0 ? "No saves" : save_place(s.newest.facts.area) + ", " + save_when(s.newest.time);
}

std::string entry_text(const PortSaveEntry &e) {
    return save_place(e.facts.area) + ", " + save_when(e.time) + ".";
}

// (the current slot, or one nobody plays in: a quick save in another playthrough's ring would push its oldest out)
bool can_save() {
    return st_teleport_ready() != 0 && (is_current(slot_now()) || slot_now().saves == 0);
}

// where a load from another slot leaves the player
std::string slot_changes() {
    return is_current(slot_now()) ? "" : " Switches the current slot to " + slot_now().name + ".";
}

// ---- Quit ---------------------------------------------------------------------------------------------------------
PressTwice quit;

uint64_t quit_clock() {
    return headless ? uint64_t(port_vblank_count) * 1000 / 60 : SDL_GetTicks();
}

// ---- Updates ------------------------------------------------------------------------------------------------------
bool update_known() {
    return port_update_newer()[0] != 0 && !port_update_checking();
}

std::string update_note() {
    if (port_update_checking()) {
        return "Checking for updates...";
    }
    if (!update_known()) {
        return "No new version found.";
    }
    return port_update_message();
}

} // namespace

void open_folder(const char *what, const std::string &folder) {
    port_log("[menu] the %s folder: %s%s\n", what, folder.c_str(), headless ? " (headless: not opened)" : "");
    if (headless) {
        return;
    }
    std::string url = "file:///" + folder;
    for (char &c : url) {
        c = c == '\\' ? '/' : c;
    }
    SDL_OpenURL(url.c_str());
}

void open_mods_site() {
    constexpr const char *site = "https://verdite.org/mods/zeptar/";
    port_log("[menu] mods: %s%s\n", site, headless ? " (headless: not opened)" : "");
    if (!headless && !SDL_OpenURL(site)) {
        port_log("[menu] it cannot be opened: %s\n", SDL_GetError());
    }
}

void general_rows_start(bool is_headless) {
    headless = is_headless;
}

void general_rows_opened() {
    read_slots();
    quit.let_go();
}

void quit_let_go() {
    quit.let_go();
}

const OwnRow save_slot = {
    "Save Slot", "Slot used by the quick save options below. Quick saves and save points keep using the current slot.",
    RowKind::choice, [] {
        slot_now();
        return chosen;
    },
    [](int i) {
        chosen = i;
        earlier = slot_now().quick.size() > 1 ? 1 : 0;
        port_log("[menu] save slot %d chosen (current %d)\n", slot_now().number, port_save_slot());
    },
    0, 1, 1, nullptr, nullptr, nullptr, nullptr,
    [] {
        slot_now();
        return int(slots.size());
    },
    [](int i) { return slots[size_t(i)].name + (is_current(slots[size_t(i)]) ? " (Current)" : ""); },
    [] { return "Current slot: " + current_name() + "."; },
    [](int i) { return newest_text(slots[size_t(i)]) + "."; },
};
const OwnRow save_slot_newest = {
    "", "", RowKind::note, nullptr, nullptr, 0, 1, 1, nullptr, nullptr,
    [] { return "Newest save: " + newest_text(slot_now()); },
};
const OwnRow quick_save = {
    "Quick Save", "Closes the menu and saves in the selected slot, which keeps its last three quick saves.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr,
    [] {
        port_log("[menu] quick save in slot %d\n", slot_now().number);
        port_quick_request_save_in(slot_now().number);
        request_close();
    },
    nullptr, can_save, nullptr, nullptr,
    [] {
        const Slot &s = slot_now();
        if (!is_current(s) && s.saves > 0) {
            return s.name + " holds another playthrough. Load it first, or select New Slot.";
        }
        if (!can_save()) {
            return std::string("Start or load a game first.");
        }
        return is_current(s) ? std::string() : "Starts a new slot and switches to it.";
    },
};
const OwnRow quick_load = {
    "Quick Load", "Closes the menu and loads the selected slot's newest quick save. Progress since the last save is "
    "lost.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr,
    [] {
        port_log("[menu] quick load from slot %d\n", slot_now().number);
        port_quick_request_load_from(slot_now().number, nullptr);
        request_close();
    },
    nullptr, [] { return !slot_now().quick.empty(); }, nullptr, nullptr,
    [] {
        const Slot &s = slot_now();
        return s.quick.empty() ? "No quick save in this slot." : entry_text(s.quick[0]) + slot_changes();
    },
};
const OwnRow earlier_save = {
    "Earlier Save", "Selects an older quick save of the slot.", RowKind::choice, [] { return earlier - 1; },
    [](int i) { earlier = i + 1; }, 0, 1, 1, nullptr, nullptr, nullptr, [] { return slot_now().quick.size() > 1; },
    [] { return std::max(int(slot_now().quick.size()) - 1, 0); },
    [](int i) {
        const std::vector<PortSaveEntry> &quick = slot_now().quick;
        return i >= 0 && size_t(i) + 1 < quick.size() ? save_when(quick[size_t(i) + 1].time) : std::string("None");
    },
    [] {
        const Slot &s = slot_now();
        return s.quick.size() > 1 ? entry_text(s.quick[size_t(earlier)]) : "No older quick save in this slot.";
    },
    [](int i) {
        const std::vector<PortSaveEntry> &quick = slot_now().quick;
        return size_t(i) + 1 < quick.size() ? entry_text(quick[size_t(i) + 1]) : std::string();
    },
};
const OwnRow load_earlier_save = {
    "Load Earlier Save", "Closes the menu and loads the save selected above. Progress since the last save is lost.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr,
    [] {
        const PortSaveEntry &e = slot_now().quick[size_t(earlier)];
        port_log("[menu] quick load from slot %d, q%d\n", e.slot, e.number);
        port_quick_request_load_from(e.slot, e.path);
        request_close();
    },
    nullptr, [] { return slot_now().quick.size() > 1; }, nullptr, nullptr,
    [] {
        const Slot &s = slot_now();
        return s.quick.size() > 1 ? entry_text(s.quick[size_t(earlier)]) + slot_changes()
                                  : "No older quick save in this slot.";
    },
};
// the save slots' folder (<data>/saves)
const OwnRow open_saves_folder = {
    "Open Saves Folder", "Opens the save slot folders in your file manager.", RowKind::action, nullptr, nullptr, 0, 1, 1,
    nullptr,
    [] {
        char folder[1000];
        port_save_slot_folder(folder, sizeof folder, nullptr, 1);
        std::string root = folder;
        size_t cut = root.find_last_of("/\\");
        root = cut == std::string::npos ? root : root.substr(0, cut); // (slotNN's parent)
        open_folder("saves", root);
    },
    nullptr, nullptr, nullptr, nullptr,
    [] {
        char folder[1000];
        port_save_slot_folder(folder, sizeof folder, nullptr, 0);
        return "Current slot: " + current_name() + " (" + folder + ").";
    },
};

// ---- Updates (port/include/port/update_notice.h) ------------------------------------------------------------------
const OwnRow update_status = {
    "", "", RowKind::note, nullptr, nullptr, 0, 1, 1, nullptr, nullptr, [] { return std::string(port_update_status()); },
};
const OwnRow update_check = {
    "Check for Updates", "Looks for a new release now. The launcher also checks while you play, at most once an hour.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { port_update_check_start(); }, nullptr,
    [] { return port_update_check_blocked()[0] == 0; }, nullptr, nullptr,
    [] { return std::string(port_update_check_blocked()); },
};
const OwnRow update_now = {
    "Update",
    "Closes the game, then the launcher downloads and installs the new release. Settings and saves are kept.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { port_update_start(); },
    [] {
        const std::string newer = port_update_newer();
        if (newer.empty()) {
            return std::string("Update");
        }
        return port_update_by_launcher() ? "Update to " + newer : "Download " + newer;
    },
    update_known, nullptr, nullptr, update_note,
};
const OwnRow update_skip = {
    "Skip This Version", "Stops notices for this release. Newer releases still show.", RowKind::action, nullptr, nullptr,
    0, 1, 1, nullptr, [] { port_update_skip(); }, nullptr, update_known, nullptr, nullptr, update_note,
};

// ---- Quit ---------------------------------------------------------------------------------------------------------
const OwnRow quit_to_desktop = {
    "Quit to Desktop", "Closes Zeptar. Progress since the last save is lost.", RowKind::action, nullptr, nullptr, 0, 1, 1,
    nullptr,
    [] {
        if (!quit.press(quit_clock())) {
            port_log("[menu] quit: press again to confirm\n");
            return;
        }
        port_log("[menu] quit to desktop\n");
        SDL_Event event{};
        event.type = SDL_EVENT_QUIT; // (as closing the window: platform_sdl.c)
        SDL_PushEvent(&event);
    },
    [] { return std::string(quit.waiting(quit_clock()) ? "Press Again to Quit" : "Quit to Desktop"); }, nullptr, nullptr,
    nullptr, [] { return std::string(quit.waiting(quit_clock()) ? "Press again to confirm." : ""); },
};

} // namespace player_menu
