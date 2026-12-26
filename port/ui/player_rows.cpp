// The player menu's sections and rows (port/ui/player_rows.h)
#include "player_rows.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

#include "general_rows.h"
#include "guide.h"
#include "menu_rows.h"
#include "own_row.h"

#include <SDL3/SDL.h>

extern "C" {
#include <port/automap.h>
#include <port/cheats.h>
#include <port/control_schemes.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/mods.h>
#include <port/mod_settings.h>
#include <port/presets.h>
#include <port/problem_report.h>
#include <port/overlays.h>
#include <port/quicksave.h>
#include <port/update_notice.h>
extern int port_overlay_area; // game/st_overlay.c: the area loaded (-1: none yet)
int render_get_option(const char *key, char *out, int size);
int render_set_option(const char *key, const char *value);
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace player_menu {

namespace {

// ---- The sections -------------------------------------------------------------------------------------------------
enum class Source {
    tab,      // the shared table's tab of the same id
    controls, // the mouse and the controller
    bindings, // the keys and buttons of each action
    guide,    // the Guide's topics (port/ui/guide.h), each page beside the list
    mods,     // the mods found, each on or off (port/include/port/mods.h)
    general,  // the save slot, the updates, this menu's own setting (port/ui/general_rows.h)
    report,   // Create Report (port/include/port/problem_report.h)
    cheats,   // every shared row marked CHEAT, shown once unlocked (five clicks on the menu's name)
    quit,     // Quit to Desktop
};

struct SectionSpec {
    const char *id, *title;
    Source source;
};

// (the order the other ports keep: the picture, the sound, the controls, then play, the interface and General; the
// Guide, a reference page; Report a Problem; the Cheats, hidden until unlocked; Quit last)
const SectionSpec section_specs[] = {
    {"display", "Display", Source::tab},            {"graphics", "Graphics", Source::tab},
    {"audio", "Audio", Source::tab},                {"controls", "Controls", Source::controls},
    {"bindings", "Key Bindings", Source::bindings}, {"gameplay", "Gameplay", Source::tab},
    {"interface", "Interface", Source::tab},        {"general", "General", Source::general},
    {"guide", "Guide", Source::guide},              {"mods", "Mods", Source::mods},
    {"report", "Report a Problem", Source::report}, {"cheats", "Cheats", Source::cheats},
    {"quit", "Quit", Source::quit},
};

// the Cheats section's headings, each over the shared tables' cheat rows whose keys start so
const struct {
    const char *keys, *heading;
} cheat_groups[] = {{"automap_", "Map"}, {"stats_", "Extended Stats"}};

// older ids (--ui-open, --ui-shot), the section their rows are in now and the heading over them there
const struct {
    const char *id, *now, *heading;
} section_aliases[] = {{"framerate", "display", "Frame Rate"}, {"map", "interface", "Map"},
                       {"updates", "general", "Updates"},      {"menu", "general", "Menu"},
                       {"keys", "bindings", ""}};

// the Key Bindings' groups: the first and the last action of each (port_controls_action_label has their names)
const struct {
    const char *heading;
    int first, last;
} binding_groups[] = {
    {"Movement", PORT_ACT_FORWARD, PORT_ACT_RUN},
    {"Combat", PORT_ACT_RIGHT_HAND, PORT_ACT_SWAP_LEFT},
    {"Items", PORT_ACT_INTERACT, PORT_ACT_QUICK_ITEMS},
    {"View", PORT_ACT_LOOK_UP, PORT_ACT_MAP},
    {"System", PORT_ACT_MENU, PORT_ACT_RELEASE_MOUSE},
    {"Menus", PORT_ACT_MENU_UP, PORT_ACT_STATS},
    {"Versus Mode: Player 1", PORT_ACT_VERSUS_1P, PORT_ACT_VERSUS_2P - 1},
    {"Versus Mode: Player 2", PORT_ACT_VERSUS_2P, PORT_ACT_COUNT - 1},
    {"Cinematic Camera", PORT_ACT_CINEMATIC, PORT_ACT_LAND}, // (last: only listed with the cheat on, row_count)
};

const menu::Tab *shared_tab(const char *id) {
    int count = 0;
    const menu::Tab *tabs = menu::settings_tabs(&count);
    for (int i = 0; i < count; i++) {
        if (std::strcmp(tabs[i].id, id) == 0) {
            return &tabs[i];
        }
    }
    return nullptr;
}

// ---- A settings-file row's value ------------------------------------------------------------------------------------
std::string value_of(const char *key) {
    char buf[128];
    return render_get_option(key, buf, sizeof buf) == 0 ? buf : "";
}

int int_of(const char *key) {
    return std::atoi(value_of(key).c_str());
}

int choice_index(const menu::Row &row) {
    std::string value = value_of(row.key);
    for (int i = 0; i < row.choice_count; i++) {
        if (value == row.choices[i].value) {
            return i;
        }
    }
    return -1;
}

void apply_int_quiet(const menu::Row &row, int value) {
    char text[16];
    std::snprintf(text, sizeof text, "%d", value);
    render_set_option(row.key, text);
}

void apply_int(const menu::Row &row, int value) {
    char text[16];
    std::snprintf(text, sizeof text, "%d", value);
    menu::menu_apply(row.key, text);
}

RowKind kind_of(PortModSettingKind kind) {
    return kind == PORT_MOD_TOGGLE ? RowKind::toggle : kind == PORT_MOD_CHOICE ? RowKind::choice : RowKind::number;
}

RowKind kind_of(menu::RowKind kind) {
    switch (kind) {
    case menu::RowKind::heading:
        return RowKind::heading;
    case menu::RowKind::note:
        return RowKind::note;
    case menu::RowKind::toggle:
        return RowKind::toggle;
    case menu::RowKind::choice:
        return RowKind::choice;
    case menu::RowKind::slider:
        return RowKind::number;
    }
    return RowKind::note;
}

} // namespace

// ---- The player menu's own rows (own_row.h): the mouse, Reset to Defaults -----------------------------------------
namespace {

void saved() {
    port_controls_save();
}

// (what the mouse's looking goes by does nothing with it off)
bool mouse_looks() {
    return port_controls_mouse_look() != 0;
}
std::string needs_mouse_look() {
    return mouse_looks() ? "" : "Requires Mouse Look.";
}
// the sensitivity in hundredths (1.00: 0.15 degrees a mouse count)
const OwnRow sensitivity = {
    "Mouse Sensitivity", "How fast the view turns with the mouse.",
    RowKind::number,
    [] { return int(std::lround(port_controls_mouse_sensitivity() * 100.0)); },
    [](int v) { port_controls_set_mouse_sensitivity(v / 100.0); saved(); },
    5, 500, 5,
    [](int v, char *out, size_t size) { std::snprintf(out, size, "%d.%02d", v / 100, v % 100); },
    nullptr, nullptr, mouse_looks, nullptr, nullptr, needs_mouse_look,
};
const OwnRow mouse_look = {
    "Mouse Look", "Turns and looks up and down with the mouse.", RowKind::toggle,
    [] { return port_controls_mouse_look(); }, [](int v) { port_controls_set_mouse_look(v); saved(); },
};
const OwnRow invert_y = {
    "Invert Mouse Y", "Moving the mouse forward looks down.", RowKind::toggle,
    [] { return port_controls_mouse_invert_y(); }, [](int v) { port_controls_set_mouse_invert_y(v); saved(); },
    0, 1, 1, nullptr, nullptr, nullptr, mouse_looks, nullptr, nullptr, needs_mouse_look,
};
const OwnRow mouse_lead = {
    "Low-Latency Mouse", "Turns the view with the mouse immediately instead of once per game update.",
    RowKind::toggle, [] { return port_controls_mouse_lead(); },
    [](int v) { port_controls_set_mouse_lead(v); saved(); },
    0, 1, 1, nullptr, nullptr, nullptr, mouse_looks, nullptr, nullptr, needs_mouse_look,
};
const OwnRow menu_mouse = {
    "Mouse in Menus",
    "Enables the mouse pointer in the game's menus.",
    RowKind::toggle, [] { return port_controls_menu_mouse(); },
    [](int v) { port_controls_set_menu_mouse(v); saved(); },
};
// the control schemes (port/include/port/control_schemes.h): each puts its default keys or buttons back
void pick_scheme(int scheme) {
    port_controls_apply_scheme(scheme);
    saved();
}
const OwnRow scheme_keyboard_mouse = {
    "Keyboard and Mouse Defaults",
    "Restores the default keys and mouse buttons and turns on Mouse Look. Controller buttons are not changed.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { pick_scheme(PORT_SCHEME_KEYBOARD_MOUSE); },
};
const OwnRow scheme_keyboard = {
    "Keyboard Only Defaults",
    "Restores keys for playing without a mouse (Q/E turn, R/V look, F interacts) and turns off Mouse Look. "
    "Controller buttons are not changed.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { pick_scheme(PORT_SCHEME_KEYBOARD); },
};
const OwnRow scheme_controller = {
    "Controller Defaults", "Restores the default buttons of the selected Controller Layout. Keys are not changed.", RowKind::action, nullptr,
    nullptr, 0, 1, 1, nullptr, [] { pick_scheme(PORT_SCHEME_CONTROLLER); },
};
const OwnRow scheme_now = {
    "", "", RowKind::note, nullptr, nullptr, 0, 1, 1, nullptr, nullptr, [] {
        return std::string("Last applied: ") + port_scheme_title(port_controls_scheme()) + ".";
    },
};
// the keys the game's menus take, as bound now
std::string key_or_dash(int action) {
    const char *name = port_controls_first_key(action);
    return name[0] ? name : "-";
}
// every key of the action ("Tab or Escape"), mouse buttons and the wheel left out
std::string keys_of(int action, const char *between) {
    std::string out;
    for (int slot = 0; slot < PORT_CONTROLS_KEY_BINDS; slot++) {
        std::string name = port_controls_binding(action, slot);
        if (name.empty() || name.rfind("Mouse ", 0) == 0 || name.rfind("Wheel ", 0) == 0) {
            continue;
        }
        out += (out.empty() ? "" : between) + name;
    }
    return out.empty() ? "-" : out;
}
const OwnRow fixed_keys = {
    "", "", RowKind::note, nullptr, nullptr, 0, 1, 1, nullptr, nullptr, [] {
        return "In menus, " + key_or_dash(PORT_ACT_MENU_UP) + ", " + key_or_dash(PORT_ACT_MENU_LEFT) + ", " +
               key_or_dash(PORT_ACT_MENU_DOWN) + ", " + key_or_dash(PORT_ACT_MENU_RIGHT) +
               " and the arrow keys move. Enter, " + keys_of(PORT_ACT_CONFIRM, ", ") + " or a click confirms. Escape, " +
               keys_of(PORT_ACT_CANCEL, ", ") + " or a right-click goes back.";
    },
};
const OwnRow release_mouse_note = {
    "", "", RowKind::note, nullptr, nullptr, 0, 1, 1, nullptr, nullptr, [] {
        return key_or_dash(PORT_ACT_RELEASE_MOUSE) + " releases the mouse; click the window to capture it again.";
    },
};
bool setup_requested = false;
const OwnRow run_setup = {
    "Run Setup",
    "Opens the first-start setup, where you can choose a preset. Cancel restores your current settings.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { setup_requested = true; },
};

// ---- Report a Problem (port/include/port/problem_report.h) ----
const OwnRow make_report = {
    "Create Report",
    "Saves a report (.zip), then opens its folder and the GitHub issue form. Attach the file to the form.\n"
    "The report contains the log, PC details and settings, without user and computer names. Nothing is sent "
    "automatically.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { port_report_start(); },
};
const OwnRow include_quick = {
    "Include Quick Save",
    "Adds the current slot's latest quick save to the report. It becomes public with the issue. Turns off at the next "
    "start.",
    RowKind::toggle, [] { return port_report_include_quick(); }, [](int v) { port_report_set_include_quick(v); },
};

// ---- Mods ---------------------------------------------------------------------------------------------------------
const OwnRow mods_now = {
    "", "", RowKind::note, nullptr, nullptr, 0, 1, 1, nullptr, nullptr, []() -> std::string {
        if (port_mods_count() == 0) {
            return port_mods_restart_needed() ? "Restart Zeptar to install the mod."
                                              : "No mods installed. Download mods from verdite.org, or drop a .stmod file on this window and restart Zeptar.";
        }
        return port_mods_restart_needed() ? "Restart Zeptar to apply your changes."
                                          : "Changes take effect after a restart. Drop a .stmod file on this window to install a mod.";
    },
};

const OwnRow get_mods = {
    "Get Mods",
    "Opens the Zeptar mods page on verdite.org in your browser. Mods installed from there go through the launcher.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { open_mods_site(); },
};

const OwnRow open_mods_folder = {
    "Open Mods Folder",
    "Opens the mods folder in your file manager.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr, [] { open_folder("mods", port_mods_folder()); }, nullptr,
    [] { return port_mods_folder()[0] != 0; },
};

// "Version 1.2 by Someone", then its own words
std::string mod_about(const PortMod &mod) {
    std::string out = mod.version[0] != 0 ? std::string("Version ") + mod.version : "";
    if (mod.author[0] != 0) {
        out += (out.empty() ? "By " : " by ") + std::string(mod.author);
    }
    return out + (out.empty() ? "" : ". ") + mod.description;
}

std::string mod_note(const PortMod &mod) {
    if (mod.problem[0] != 0) {
        return mod.problem;
    }
    if (mod.can_use && mod.on != mod.used) {
        return "Requires restart.";
    }
    return mod.replaced_by[0] != 0 ? std::string(mod.replaced_by) + " replaces some of its files." : "";
}

// ---- Cheats (port/include/port/cheats.h), and the teleport (port/include/port/quicksave.h) ----
bool game_has_run() {
    return st_teleport_ready() != 0; // (the disc's arrival points are known: a game was started or loaded)
}
const OwnRow invincible = {
    "Invincible", "Prevents all damage and death. Turns off when the game closes.", RowKind::toggle,
    [] { return port_cheat_invincible(); }, [](int v) { port_cheat_set_invincible(v); },
};
const OwnRow enemies_ignore = {
    "Enemies Ignore You", "Enemies never notice or chase you, even after you hit them. Turns off when the game closes.",
    RowKind::toggle, [] { return port_cheat_enemies_ignore(); }, [](int v) { port_cheat_set_enemies_ignore(v); },
};
void describe_percent(int value, char *out, size_t size) {
    std::snprintf(out, size, "%d%%", value);
}
const OwnRow infinite_mp = {
    "Infinite MP", "Magic costs nothing. Turns off when the game closes.", RowKind::toggle, port_cheat_infinite_mp,
    port_cheat_set_infinite_mp,
};
const OwnRow move_speed = {
    "Move Speed", "How fast you walk and run. 100% is the game's own; lower is good for a slow walk on film.", RowKind::number,
    port_cheat_move_speed, port_cheat_set_move_speed, PORT_MOVE_SPEED_MIN, PORT_MOVE_SPEED_MAX, 5, describe_percent,
};

// ---- Filming: the run's only, nothing saved ----
const OwnRow film_mode = {
    "Film Mode", "Everything for a take at once: Cinematic Camera, Hide HUD, Invincible, Infinite MP and Enemies Ignore "
    "You, all on or all off.",
    RowKind::toggle, port_cheat_film_mode, port_cheat_set_film_mode,
};
const OwnRow hide_hud = {
    "Hide HUD", "Hides the gauges, icons, damage numbers, minimap, notices and FPS counter. The game's texts and menus "
    "still show.",
    RowKind::toggle, port_cheat_hud_hidden, port_cheat_set_hud_hidden,
};
const OwnRow hide_hands = {
    "Hide Hands", "Hides your hands, weapons and shield.", RowKind::toggle, port_cheat_hands_hidden,
    port_cheat_set_hands_hidden,
};
const OwnRow freeze_world = {
    "Freeze World", "Creatures, objects and shots hold still while you or the camera move around them. Ends when you "
    "change area.",
    RowKind::toggle, port_cheat_world_frozen, port_cheat_set_world_frozen,
};
const OwnRow slow_motion = {
    "Slow Motion", "Slows the game but not the camera or the music. 100% is off.", RowKind::number,
    port_cheat_slow_motion, port_cheat_set_slow_motion, PORT_SLOW_MOTION_MIN, PORT_SLOW_MOTION_OFF, 5,
    describe_percent,
};

// the Teleport rows' choice: an entry of port_overlays (-1: not chosen yet, the area the player is in) and a place
int teleport_overlay = -1, teleport_place = 0;
int teleport_overlay_now() {
    for (int i = 0; teleport_overlay < 0 && i < port_overlay_count; i++) {
        if (port_overlays[i].area == port_overlay_area) {
            teleport_overlay = i;
        }
    }
    return teleport_overlay < 0 ? 0 : teleport_overlay;
}
int teleport_area() {
    return port_overlays[teleport_overlay_now()].area;
}
std::string teleport_area_name(int overlay) {
    const int area = port_overlays[overlay].area;
    const std::string name = automap_area_name(area);
    for (int i = 0; i < port_overlay_count; i++) {
        if (i != overlay && name == automap_area_name(port_overlays[i].area)) {
            return name + " (Area " + std::to_string(area) + ")"; // (three areas are named SHADOW TOWER)
        }
    }
    return name;
}
int teleport_places() {
    return game_has_run() ? st_teleport_place(teleport_area(), 0, nullptr) : 0;
}
std::string teleport_place_name(int place) {
    PortTeleportPlace p{};
    if (place < 0 || place >= st_teleport_place(teleport_area(), place, &p)) {
        return "None";
    }
    const std::string number = std::to_string(place + 1) + ". ";
    return p.from_area >= 0  ? number + "From " + automap_area_name(p.from_area)
           : p.from_area == -1 ? number + "Start"
                               : number + "Exit";
}
std::string teleport_note() {
    return !game_has_run() ? "Start or load a game first." : teleport_places() == 0 ? "No arrival points." : "";
}
const OwnRow teleport_to_area = {
    "Area", "Selects the destination area.", RowKind::choice, teleport_overlay_now,
    [](int i) {
        teleport_overlay = i;
        teleport_place = 0;
    },
    0, 1, 1, nullptr, nullptr, nullptr, game_has_run, [] { return port_overlay_count; }, teleport_area_name,
    teleport_note,
};
const OwnRow teleport_to_place = {
    "Place", "Selects an arrival point in the area.", RowKind::choice, [] { return teleport_place; },
    [](int i) { teleport_place = i; }, 0, 1, 1, nullptr, nullptr, nullptr, [] { return teleport_places() > 0; },
    teleport_places, teleport_place_name, teleport_note,
};
const OwnRow teleport_now = {
    "Teleport", "Closes the menu and moves you to the selected place. Stats, items and progress are kept.",
    RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr,
    [] {
        port_teleport_select(teleport_area(), teleport_place);
        port_teleport_go();
        request_close();
    },
    nullptr, [] { return teleport_places() > 0; }, nullptr, nullptr, teleport_note,
};

std::string give_note() {
    return game_has_run() ? port_cheat_message() : "Start or load a game first.";
}
const OwnRow give_equipment = {
    "All Equipment", "Adds one of each weapon, armor piece and accessory you do not own.", RowKind::action, nullptr,
    nullptr, 0, 1, 1, nullptr, [] { port_cheat_give(PORT_GIVE_EQUIPMENT); }, nullptr, game_has_run, nullptr, nullptr,
    give_note,
};
const OwnRow give_items = {
    "All Items", "Fills usable items and Cunes to 99. Keys and story items are not included.", RowKind::action,
    nullptr, nullptr, 0, 1, 1, nullptr, [] { port_cheat_give(PORT_GIVE_ITEMS); }, nullptr, game_has_run, nullptr,
    nullptr, give_note,
};
const OwnRow give_stats = {
    "Max Stats", "Raises every attribute to 999, which also raises maximum HP and MP.", RowKind::action, nullptr,
    nullptr, 0, 1, 1, nullptr, [] { port_cheat_give(PORT_GIVE_STATS); }, nullptr, game_has_run, nullptr, nullptr,
    give_note,
};
const OwnRow give_repair = {
    "Repair Equipment", "Restores full durability to all of your equipment.", RowKind::action, nullptr, nullptr, 0, 1,
    1, nullptr, [] { port_cheat_give(PORT_GIVE_REPAIR); }, nullptr, game_has_run, nullptr, nullptr, give_note,
};
const OwnRow give_restore = {
    "Restore HP and MP", "Fills HP and MP and cures all ailments.", RowKind::action, nullptr, nullptr, 0, 1, 1,
    nullptr, [] { port_cheat_give(PORT_GIVE_RESTORE); }, nullptr, game_has_run, nullptr, nullptr, give_note,
};
const OwnRow give_all = {
    "Give Everything", "Applies all of the options above in this group.", RowKind::action, nullptr, nullptr, 0, 1, 1,
    nullptr, [] { port_cheat_give(PORT_GIVE_ALL); }, nullptr, game_has_run, nullptr, nullptr, give_note,
};

constexpr int binding_slots = PORT_CONTROLS_MAX_BINDS; // (two keys or mouse buttons, then two controller buttons)
constexpr int key_slots = 2;

bool close_requested = false;

} // namespace

// ---- The Cinematic Camera cheat (port/include/port/cinematic.h): the run's only, nothing saved ----------------------
namespace {

bool cinematic_on() {
    return port_cinematic_enabled() != 0;
}

void describe_seconds(int hundredths, char *out, size_t size) {
    std::snprintf(out, size, "%d.%02d s", hundredths / 100, hundredths % 100);
}

const OwnRow cinematic_camera = {
    "Cinematic Camera", "Free camera that passes through walls, with the HUD hidden. Your character stays in place and "
    "takes no damage. Turns off when the game closes.",
    RowKind::toggle, port_cinematic_enabled, port_cinematic_set_enabled,
};
const OwnRow flight_speed = {
    "Flight Speed", "Camera speed. The Fly Fast key multiplies it by four.", RowKind::number, port_cinematic_speed,
    port_cinematic_set_speed, PORT_CINEMATIC_SPEED_MIN, PORT_CINEMATIC_SPEED_MAX, 100, nullptr, nullptr, nullptr,
    cinematic_on,
};
const OwnRow move_smoothing = {
    "Move Smoothing", "Time the camera takes to speed up and slow down.", RowKind::number,
    port_cinematic_move_smoothing, port_cinematic_set_move_smoothing, 5, 200, 5, describe_seconds, nullptr, nullptr,
    cinematic_on,
};
const OwnRow look_smoothing = {
    "Look Smoothing", "Time the camera takes to follow the mouse or right stick.", RowKind::number,
    port_cinematic_look_smoothing, port_cinematic_set_look_smoothing, 5, 200, 5, describe_seconds, nullptr, nullptr,
    cinematic_on,
};
const OwnRow camera_sway = {
    "Camera Sway", "Sways the view as if a hand held the camera. 0% is perfectly steady.", RowKind::number,
    port_cinematic_sway, port_cinematic_set_sway, 0, 100, 5, describe_percent, nullptr, nullptr, cinematic_on,
};
const OwnRow path_time = {
    "Path Time", "Time the camera takes from the first mark of its path to the last.", RowKind::number,
    port_cinematic_path_seconds, port_cinematic_set_path_seconds, PORT_CINEMATIC_PATH_MIN_S, PORT_CINEMATIC_PATH_MAX_S, 1,
    [](int v, char *out, size_t size) { std::snprintf(out, size, "%d s", v); }, nullptr, nullptr, cinematic_on,
};
bool path_has_marks() {
    return port_cinematic_mark_count() > 0;
}
std::string path_note() {
    const int marks = port_cinematic_mark_count();
    return marks == 0 ? "No marks in this area." : marks == 1 ? "1 mark in this area."
                                                              : std::to_string(marks) + " marks in this area.";
}
const OwnRow remove_mark = {
    "Remove Last Mark", "Removes the last mark of this area's camera path.", RowKind::action, nullptr, nullptr, 0, 1, 1,
    nullptr, port_cinematic_remove_mark, nullptr, path_has_marks, nullptr, nullptr, path_note,
};
const OwnRow clear_marks = {
    "Clear Marks", "Removes every mark of this area's camera path.", RowKind::action, nullptr, nullptr, 0, 1, 1, nullptr,
    port_cinematic_clear_marks, nullptr, path_has_marks, nullptr, nullptr, path_note,
};
const OwnRow *const cinematic_rows[] = {&cinematic_camera, &flight_speed, &move_smoothing, &look_smoothing,
                                        &camera_sway, &path_time, &remove_mark, &clear_marks};

// the rows of its own that are an option of the row above them, set in under it (the shared tables' own: menu::SUB)
const OwnRow *const sub_rows[] = {&sensitivity,    &invert_y,       &mouse_lead,       &flight_speed,
                                  &move_smoothing, &look_smoothing, &camera_sway,      &path_time,
                                  &remove_mark,    &clear_marks,    &load_earlier_save};

// the keys that fly the camera, as they are bound now
std::string cinematic_keys() {
    return keys_of(PORT_ACT_CINEMATIC, " or ") + " starts and stops the camera. " + keys_of(PORT_ACT_FLY_UP, " or ") + " and " +
           keys_of(PORT_ACT_FLY_DOWN, " or ") + " go up and down, " + keys_of(PORT_ACT_FLY_FAST, " or ") + " goes faster. " + keys_of(PORT_ACT_ZOOM_IN, " or ") +
           " and " + keys_of(PORT_ACT_ZOOM_OUT, " or ") + " zoom. " + keys_of(PORT_ACT_ADD_MARK, " or ") + " adds a mark to the path, " +
           keys_of(PORT_ACT_PLAY_PATH, " or ") + " flies it. " + keys_of(PORT_ACT_LAND, " or ") + " puts you down here.";
}

// a key on both actions does two things at one press (port_actions_clash; the camera's only count with its cheat on)
bool key_clash(int a, int b) {
    if (!cinematic_on() && (port_controls_action_cinematic(a) || port_controls_action_cinematic(b))) {
        return false;
    }
    return port_actions_clash(a, b) != 0;
}

} // namespace

PlayerRows::PlayerRows(bool headless) : headless_(headless) {
    general_rows_start(headless);
    for (const SectionSpec &spec : section_specs) {
        Section section{spec.id, spec.title, {}};
        // (a cheat row only in the Cheats section)
        auto add_setting_rows = [&](const menu::Row *rows, int count, bool cheats = false, const char *keys = "") {
            for (int i = 0; i < count; i++) {
                if ((rows[i].needs & menu::DEV_ONLY) || ((rows[i].needs & menu::CHEAT) != 0) != cheats ||
                    (cheats && (rows[i].key == nullptr || // (the section has its own headings and note)
                                std::strncmp(rows[i].key, keys, std::strlen(keys)) != 0))) {
                    continue;
                }
                section.lines.push_back(Line{kind_of(rows[i].kind), rows[i].label, "", &rows[i], nullptr, -1});
            }
        };
        auto own = [&](const OwnRow &row) {
            section.lines.push_back(Line{row.kind, row.label, "", nullptr, &row, -1});
        };
        auto words = [&](RowKind kind, std::string text) {
            section.lines.push_back(Line{kind, "", std::move(text), nullptr, nullptr, -1});
        };
        switch (spec.source) {
        case Source::tab:
            if (const menu::Tab *tab = shared_tab(spec.id)) {
                add_setting_rows(tab->rows, tab->row_count);
            }
            break;
        case Source::cheats:
            words(RowKind::note, "Cheats and spoilers. Click the Zeptar name five times to hide this section.");
            words(RowKind::heading, "Player");
            for (const OwnRow *row : {&invincible, &enemies_ignore, &infinite_mp, &move_speed}) {
                own(*row);
            }
            words(RowKind::heading, "Give");
            for (const OwnRow *row : {&give_restore, &give_repair, &give_equipment, &give_items, &give_stats,
                                      &give_all}) {
                own(*row);
            }
            words(RowKind::heading, "Teleport");
            for (const OwnRow *row : {&teleport_to_area, &teleport_to_place, &teleport_now}) {
                own(*row);
            }
            for (const auto &group : cheat_groups) {
                words(RowKind::heading, group.heading);
                if (const menu::Tab *tab = shared_tab("interface")) {
                    add_setting_rows(tab->rows, tab->row_count, true, group.keys);
                }
            }
            words(RowKind::heading, "Filming");
            for (const OwnRow *row : {&film_mode, &hide_hud, &hide_hands, &freeze_world, &slow_motion}) {
                own(*row);
            }
            words(RowKind::heading, "Cinematic Camera");
            for (const OwnRow *row : cinematic_rows) {
                own(*row);
            }
            break;
        case Source::general: {
            words(RowKind::heading, "Save Slot");
            for (const OwnRow *row : {&save_slot, &save_slot_newest, &quick_save, &quick_load, &earlier_save,
                                      &load_earlier_save, &open_saves_folder}) {
                own(*row);
            }
            int count = 0;
            const menu::Row *rows = menu::menu_option_rows(&count);
            add_setting_rows(rows, count); // (Menu: Pause While Open)
            words(RowKind::heading, "Updates");
            for (const OwnRow *row : {&update_status, &update_check, &update_now, &update_skip}) {
                own(*row);
            }
            words(RowKind::heading, "Setup");
            own(run_setup);
            words(RowKind::note, "Shift+F1 opens the developer menu.");
            break;
        }
        case Source::quit:
            own(quit_to_desktop);
            break;
        case Source::controls:
            words(RowKind::heading, "Mouse");
            for (const OwnRow *row : {&mouse_look, &sensitivity, &invert_y, &mouse_lead, &menu_mouse}) {
                own(*row);
            }
            own(release_mouse_note);
            if (const menu::Tab *tab = shared_tab(spec.id)) {
                add_setting_rows(tab->rows, tab->row_count); // (Controller, Sticks)
            }
            words(RowKind::note, "In menus the left stick acts as the D-pad. Change buttons in Key Bindings.");
            words(RowKind::heading, "Menu Keys");
            own(fixed_keys);
            break;
        case Source::bindings: {
            words(RowKind::note, "Press Enter on a slot, then press the new key within 5 seconds. Delete clears a slot. F1 "
                                 "or Escape cancels.");
            words(RowKind::note, "A key can have one action in play and another in menus. Red keys have two actions at the "
                                 "same time.");
            words(RowKind::heading, "Defaults");
            own(scheme_now);
            for (const OwnRow *row : {&scheme_keyboard_mouse, &scheme_keyboard, &scheme_controller}) {
                own(*row);
            }
            auto actions = [&](const char *heading, int first, int last) {
                if (first <= last) {
                    words(RowKind::heading, heading);
                }
                for (int a = first; a <= last; a++) {
                    section.lines.push_back(
                        Line{RowKind::binding, port_controls_action_label(a), "", nullptr, nullptr, a});
                }
            };
            for (const auto &group : binding_groups) {
                if (group.first == PORT_ACT_CINEMATIC) { // (the camera's stay last: row_count)
                    actions("Mods", PORT_ACT_COUNT, port_controls_action_count() - 1);
                }
                actions(group.heading, group.first, group.last);
                if (group.first == PORT_ACT_VERSUS_2P) {
                    words(RowKind::note, "These keys apply during fights. Versus mode's menus use the Menus keys above. "
                                         "Player 2's buttons are on the second controller.");
                }
            }
            break;
        }
        case Source::mods:
            own(mods_now);
            for (int i = 0; i < port_mods_count(); i++) {
                section.lines.push_back(Line{RowKind::toggle, "", port_mods_get(i).name, nullptr, nullptr, -1, i});
            }
            for (int i = 0; i < port_mods_count(); i++) {
                if (port_mods_setting_count(i) > 0) {
                    words(RowKind::heading, port_mods_get(i).name);
                }
                for (int s = 0; s < port_mods_setting_count(i); s++) {
                    const PortModSetting its = port_mods_setting_get(i, s);
                    section.lines.push_back(Line{kind_of(its.kind), "", its.label, nullptr, nullptr, -1, i, s});
                }
            }
            words(RowKind::heading, "Add Mods");
            own(get_mods);
            own(open_mods_folder);
            break;
        case Source::report:
            words(RowKind::note, "Creates a file to attach to a bug report on GitHub.");
            own(make_report);
            own(include_quick);
            words(RowKind::note, "Reports are saved in the reports folder of Zeptar's data folder.");
            break;
        case Source::guide:
            for (int topic = 0; topic < guide_topic_count(); topic++) {
                section.lines.push_back(Line{RowKind::topic, guide_topic_title(topic), "", nullptr, nullptr, topic});
            }
            break;
        }
        sections_.push_back(std::move(section));
    }
}

const PlayerRows::Section *PlayerRows::shown(int section) const {
    for (const Section &s : sections_) {
        if (std::strcmp(s.id, "cheats") == 0 && !cheats_shown()) {
            continue; // (hidden until unlocked)
        }
        if (section-- == 0) {
            return &s;
        }
    }
    return nullptr;
}

const PlayerRows::Line &PlayerRows::line(int section, int row) const {
    static const Line none{RowKind::note, "", "", nullptr, nullptr, -1};
    const Section *s = shown(section);
    return s != nullptr && row >= 0 && size_t(row) < s->lines.size() ? s->lines[size_t(row)] : none;
}

PlayerRows::Range PlayerRows::range_of(const Line &l) {
    if (l.mod_setting >= 0) {
        const PortModSetting its = port_mods_setting_get(l.mod, l.mod_setting);
        return {its.least, its.most, its.step};
    }
    return l.setting != nullptr ? Range{l.setting->min, l.setting->max, l.setting->step}
                                : Range{l.own->min, l.own->max, l.own->step};
}

int PlayerRows::number_of(const Line &l) {
    if (l.mod_setting >= 0) {
        return port_mods_setting_get(l.mod, l.mod_setting).value;
    }
    if (l.setting != nullptr) {
        return int_of(l.setting->key);
    }
    return l.own != nullptr && l.own->get != nullptr ? l.own->get() : 0;
}

void PlayerRows::set_number(const Line &l, int value) {
    if (l.mod_setting >= 0) {
        port_mods_set_setting(port_mods_get(l.mod).id, port_mods_setting_get(l.mod, l.mod_setting).key, value);
    } else if (l.setting != nullptr) {
        apply_int(*l.setting, value);
    } else {
        l.own->set(value);
    }
}

bool PlayerRows::toggle_on(const Line &l) {
    if (l.mod_setting >= 0) {
        return number_of(l) != 0;
    }
    if (l.mod >= 0) {
        return port_mods_get(l.mod).on != 0;
    }
    return (l.setting != nullptr ? int_of(l.setting->key) : l.own->get()) != 0;
}

void PlayerRows::set_toggle(const Line &l, bool on) {
    if (l.mod_setting >= 0) {
        set_number(l, on ? 1 : 0);
    } else if (l.mod >= 0) {
        const int written = port_mods_set_on(l.mod, on ? 1 : 0);
        port_log("[mods] %s: %s at the next start%s\n", port_mods_get(l.mod).id, on ? "on" : "off",
            written == 0 ? "" : " (mods.json could not be written)");
    } else if (l.setting != nullptr) {
        menu::menu_apply(l.setting->key, on ? "1" : "0");
    } else {
        l.own->set(on ? 1 : 0);
    }
}

bool PlayerRows::blocked(const Line &l) const {
    if (l.mod_setting >= 0) {
        return false;
    }
    if (l.mod >= 0) {
        return !port_mods_get(l.mod).can_use;
    }
    if (l.own != nullptr && l.own->enabled != nullptr) {
        return !l.own->enabled();
    }
    return l.setting != nullptr && menu::row_blocked(*l.setting, headless_) != nullptr;
}

bool PlayerRows::cheats_shown() {
    return int_of("cheats_shown") != 0;
}

int PlayerRows::section_count() const {
    return int(sections_.size()) - (cheats_shown() ? 0 : 1); // (Cheats, hidden until unlocked)
}

std::string PlayerRows::cheat_rows_shown() const {
    std::string out;
    for (int s = 0; s < section_count(); s++) {
        for (const Line &l : shown(s)->lines) {
            if ((l.setting != nullptr && l.setting->key != nullptr && (l.setting->needs & menu::CHEAT)) ||
                (l.own != nullptr && std::strcmp(section_id(s), "cheats") == 0)) {
                out += out.empty() ? "" : ", ";
                out += l.label;
            }
        }
    }
    return out.empty() ? "none" : out;
}

bool PlayerRows::find(const char *id, const char *label, int &section, int &row) const {
    for (int s = 0; s < section_count(); s++) {
        if (std::strcmp(section_id(s), id) != 0) {
            continue;
        }
        const std::vector<Line> &lines = shown(s)->lines;
        for (size_t r = 0; r < lines.size(); r++) {
            const Line &l = lines[r];
            if (l.kind != RowKind::heading && l.kind != RowKind::note && std::strcmp(l.label, label) == 0) {
                section = s;
                row = int(r);
                return true;
            }
        }
    }
    return false;
}

std::string PlayerRows::value_of_row(int section, int row) const {
    const Line &l = line(section, row);
    if (l.setting != nullptr && l.setting->key != nullptr) {
        return value_of(l.setting->key);
    }
    if (l.own != nullptr && l.own->get != nullptr) {
        return std::to_string(l.own->get());
    }
    return "";
}

void PlayerRows::set_row_value(int section, int row, const std::string &value) {
    const Line &l = line(section, row);
    if (value.empty() || value == value_of_row(section, row)) {
        return;
    }
    if (l.setting != nullptr && l.setting->key != nullptr) {
        menu::menu_apply(l.setting->key, value.c_str());
    } else if (l.own != nullptr && l.own->set != nullptr) {
        l.own->set(std::atoi(value.c_str()));
    }
}

int PlayerRows::row_count(int section) const {
    const Section *s = shown(section);
    if (s == nullptr) {
        return 0;
    }
    const std::vector<Line> &lines = s->lines;
    int count = int(lines.size());
    if (!lines.empty() && lines.back().action == PORT_ACT_LAND && !cinematic_on()) {
        count -= PORT_ACT_LAND - PORT_ACT_CINEMATIC + 2; // (Key Bindings' last group and its heading: cheat only)
    }
    return count;
}

RowShape PlayerRows::shape(int section, int row) const {
    const Line &l = line(section, row);
    RowShape s;
    s.kind = l.kind;
    s.enabled = !blocked(l);
    if (l.kind == RowKind::choice && l.setting != nullptr) {
        s.choice_count = l.setting->choice_count;
        s.current = choice_index(*l.setting);
    } else if (l.kind == RowKind::choice && l.mod_setting >= 0) {
        s.choice_count = range_of(l).most + 1;
        s.current = number_of(l);
    } else if (l.kind == RowKind::choice) {
        s.choice_count = l.own->choice_count();
        s.current = l.own->get();
    } else if (l.kind == RowKind::toggle) {
        s.current = toggle_on(l) ? 1 : 0;
    } else if (l.kind == RowKind::binding) {
        s.choice_count = binding_slots;
    }
    return s;
}

void PlayerRows::choose(int section, int row, int choice) {
    const Line &l = line(section, row);
    if (blocked(l)) {
        return;
    }
    if (l.kind == RowKind::choice && l.setting != nullptr && choice >= 0 && choice < l.setting->choice_count) {
        menu::menu_apply(l.setting->key, l.setting->choices[choice].value);
    } else if (l.kind == RowKind::choice && l.mod_setting >= 0) {
        set_number(l, choice);
    } else if (l.kind == RowKind::choice && l.own != nullptr && choice >= 0 && choice < l.own->choice_count()) {
        l.own->set(choice);
    } else if (l.kind == RowKind::toggle) {
        set_toggle(l, choice != 0);
    }
}

void PlayerRows::step(int section, int row, int delta) {
    const Line &l = line(section, row);
    if (l.kind != RowKind::number || blocked(l)) {
        return;
    }
    const auto [lo, hi, by] = range_of(l);
    const int now = number_of(l);
    const int next = l.setting != nullptr
                         ? number_step(lo, hi, by, l.setting->stops, l.setting->stop_count, now, delta)
                         : number_step(lo, hi, by, nullptr, 0, now, delta);
    if (next != now) {
        set_number(l, next);
    }
}

int PlayerRows::number_now(int section, int row, const Line &l) const {
    if (section == drag_section_ && row == drag_row_) {
        return drag_value_;
    }
    return number_of(l);
}

bool PlayerRows::drag(int section, int row, float fraction) {
    const Line &l = line(section, row);
    if (l.kind != RowKind::number || blocked(l)) {
        return false;
    }
    const auto [lo, hi, step] = range_of(l);
    int now = number_now(section, row, l);
    if (section != drag_section_ || row != drag_row_) {
        drag_section_ = section;
        drag_row_ = row;
        drag_start_ = now;
        drag_applied_ = false;
    }
    int next = number_at(lo, hi, fraction);
    if (l.mod_setting >= 0) { // (on the steps its mod names)
        next = std::min(hi, lo + (next - lo + step / 2) / step * step);
    }
    drag_value_ = next;
    if (next == now) {
        return false;
    }
    // a live row applies while it moves (render_set_option: not saved); the others, and the player menu's own rows
    // (whose setters save), when let go
    if (l.setting != nullptr && l.setting->live) {
        char text[16];
        std::snprintf(text, sizeof text, "%d", next);
        render_set_option(l.setting->key, text);
        drag_applied_ = true;
    }
    return true;
}

void PlayerRows::drag_end(int section, int row) {
    if (section != drag_section_ || row != drag_row_) {
        return;
    }
    int value = drag_value_, start = drag_start_;
    drag_section_ = drag_row_ = -1;
    const Line &l = line(section, row);
    if (l.kind != RowKind::number || value == start) {
        if (l.setting != nullptr && drag_applied_ && value == start) {
            apply_int_quiet(*l.setting, start); // (a live row moved and brought back: as it was, nothing saved)
        }
        return;
    }
    set_number(l, value); // applied and saved once
}

void PlayerRows::activate(int section, int row) {
    const Line &l = line(section, row);
    if (l.kind == RowKind::action && l.own != nullptr && l.own->act != nullptr && !blocked(l)) {
        l.own->act();
    }
}

void PlayerRows::listen(int section, int row, int slot) {
    const Line &l = line(section, row);
    if (l.kind != RowKind::binding || slot < 0 || slot >= binding_slots) {
        return;
    }
    listen_action_ = l.action;
    listen_slot_ = slot;
    port_controls_listen_kind(l.action, slot, slot_is_pad(slot) ? PORT_LISTEN_PAD : PORT_LISTEN_KEYS);
}

void PlayerRows::clear(int section, int row, int slot) {
    const Line &l = line(section, row);
    if (l.kind == RowKind::binding && slot >= 0 && slot < binding_slots && port_controls_binding(l.action, slot)[0]) {
        port_controls_set_binding(l.action, slot, nullptr);
        port_log("[controls] %s slot %d emptied\n", port_controls_action_id(l.action), slot);
        saved();
    }
}

void PlayerRows::tick() {
    if (listen_action_ >= 0 && !port_controls_listening()) {
        listen_action_ = listen_slot_ = -1;
        saved(); // (the press came, or it was given up)
    }
}

const char *PlayerRows::section_id(int section) const {
    const Section *s = shown(section);
    return s != nullptr ? s->id : "";
}

const char *PlayerRows::section_title(int section) const {
    const Section *s = shown(section);
    return s != nullptr ? s->title : "";
}

int PlayerRows::section_of(const char *id) const {
    id = player_section_now(id);
    for (int i = 0; i < section_count(); i++) {
        if (std::strcmp(section_id(i), id) == 0) {
            return i;
        }
    }
    return -1;
}

int PlayerRows::heading_of(int section, const char *id) const {
    for (const auto &alias : section_aliases) {
        for (int r = 0; std::strcmp(alias.id, id) == 0 && r < row_count(section); r++) {
            if (line(section, r).kind == RowKind::heading && label(section, r) == alias.heading) {
                return r;
            }
        }
    }
    return -1;
}

std::string PlayerRows::label(int section, int row) const {
    const Line &l = line(section, row);
    if (l.own != nullptr && l.own->text_now != nullptr) {
        return l.own->text_now();
    }
    return l.text.empty() ? l.label : l.text;
}

std::string PlayerRows::row_class(int section, int row) const {
    const Line &l = line(section, row);
    const bool sub = l.setting != nullptr ? (l.setting->needs & menu::SUB) != 0
                                          : std::find(std::begin(sub_rows), std::end(sub_rows), l.own) != std::end(sub_rows);
    return sub ? "sub" : "";
}

bool PlayerRows::previews(int section, int row) const {
    const Line &l = line(section, row);
    return l.setting != nullptr && l.setting->key != nullptr && (l.setting->needs & menu::PREVIEW);
}

std::string PlayerRows::value_text(int section, int row) const {
    const Line &l = line(section, row);
    char text[64];
    switch (l.kind) {
    case RowKind::toggle:
        return shape(section, row).current ? "On" : "Off";
    case RowKind::choice: {
        if (l.mod_setting >= 0) {
            return port_mods_setting_choice(l.mod, l.mod_setting, number_of(l));
        }
        if (l.own != nullptr) {
            return l.own->choice_text(l.own->get());
        }
        int i = choice_index(*l.setting);
        return i >= 0 ? l.setting->choices[i].label : value_of(l.setting->key) + " (Custom)";
    }
    case RowKind::number:
        if (l.setting != nullptr) {
            std::snprintf(text, sizeof text, l.setting->format, number_now(section, row, l));
        } else if (l.own != nullptr && l.own->describe != nullptr) {
            l.own->describe(number_now(section, row, l), text, sizeof text);
        } else {
            std::snprintf(text, sizeof text, "%d", number_now(section, row, l));
        }
        return text;
    case RowKind::heading:
    case RowKind::note:
    case RowKind::action:
    case RowKind::binding:
    case RowKind::topic:
        break;
    }
    return "";
}

int PlayerRows::guide_topic(int section, int row) const {
    const Line &l = line(section, row);
    return l.kind == RowKind::topic ? l.action : -1;
}

std::string PlayerRows::choice_label(int section, int row, int choice) const {
    const Line &l = line(section, row);
    if (l.kind == RowKind::choice && l.mod_setting >= 0) {
        return choice >= 0 && choice <= range_of(l).most ? port_mods_setting_choice(l.mod, l.mod_setting, choice) : "";
    }
    if (l.kind == RowKind::choice && l.own != nullptr) {
        return l.own->choice_text(choice);
    }
    if (l.kind != RowKind::choice || l.setting == nullptr || choice < 0 || choice >= l.setting->choice_count) {
        return "";
    }
    return l.setting->choices[choice].label;
}

std::string PlayerRows::help(int section, int row) const {
    const Line &l = line(section, row);
    if (l.setting != nullptr) {
        return l.setting->help != nullptr ? l.setting->help : "";
    }
    if (l.mod_setting >= 0) {
        return port_mods_setting_get(l.mod, l.mod_setting).help;
    }
    if (l.mod >= 0) {
        return mod_about(port_mods_get(l.mod));
    }
    if (l.own == &update_now && !port_update_by_launcher()) {
        return "Opens the release page in your browser. To update automatically, start Zeptar from the launcher.";
    }
    if (l.own != nullptr) {
        return l.own->help;
    }
    if (l.kind == RowKind::binding) {
        return "Two keys or mouse buttons, then two controller buttons.";
    }
    return "";
}

std::string PlayerRows::help_note(int section, int row) const {
    const Line &l = line(section, row);
    if (l.setting != nullptr) {
        if (const char *why = menu::row_blocked(*l.setting, headless_)) {
            return why;
        }
        if (l.setting->needs & menu::NEEDS_RESTART) {
            return "Requires restart.";
        }
    }
    if (l.mod >= 0 && l.mod_setting < 0) {
        return mod_note(port_mods_get(l.mod));
    }
    if (l.own != nullptr && l.own->note != nullptr) {
        return l.own->note();
    }
    if (l.own == &cinematic_camera && cinematic_on()) {
        return cinematic_keys();
    }
    if (l.own == &make_report) {
        return port_report_message();
    }
    if (l.own == &run_setup) {
        std::string preset = value_of("preset");
        int p = port_preset_of(preset.c_str());
        return p >= 0 ? std::string("Last preset: ") + port_preset_title(p) + "." : "";
    }
    if (l.kind == RowKind::binding) {
        std::string also;
        for (int slot = 0; slot < binding_slots; slot++) {
            if (slot_shared(section, row, slot)) {
                also += also.empty() ? "" : ", ";
                also += port_controls_binding(l.action, slot);
            }
        }
        if (!also.empty()) {
            return also + " is also bound to another action active at the same time.";
        }
    }
    return "";
}

std::string PlayerRows::choice_note(int section, int row, int choice) const {
    const Line &l = line(section, row);
    return l.own != nullptr && l.own->choice_note != nullptr ? l.own->choice_note(choice) : "";
}

bool PlayerRows::has_help(int section) const {
    const char *id = section_id(section);
    return std::strcmp(id, "bindings") != 0 && std::strcmp(id, "guide") != 0;
}

bool PlayerRows::is_guide(int section) const {
    return std::strcmp(section_id(section), "guide") == 0;
}

float PlayerRows::number_fraction(int section, int row) const {
    const Line &l = line(section, row);
    if (l.kind != RowKind::number) {
        return 0.0f;
    }
    const auto [lo, hi, step] = range_of(l);
    int now = number_now(section, row, l);
    float f = hi > lo ? float(now - lo) / float(hi - lo) : 0.0f;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

std::string PlayerRows::slot_name(int section, int row, int slot) const {
    const Line &l = line(section, row);
    if (l.kind != RowKind::binding || slot < 0 || slot >= binding_slots) {
        return "";
    }
    return port_controls_binding(l.action, slot);
}

bool PlayerRows::slot_is_pad(int slot) {
    return slot >= key_slots;
}

int PlayerRows::listen_left_ms() const {
    return listen_action_ >= 0 ? port_controls_listen_left_ms() : 0;
}

bool PlayerRows::slot_shared(int section, int row, int slot) const {
    const Line &l = line(section, row);
    if (l.kind != RowKind::binding) {
        return false;
    }
    const char *name = port_controls_binding(l.action, slot);
    if (name[0] == 0) {
        return false;
    }
    for (int a = 0; a < port_controls_action_count(); a++) {
        for (int s = 0; s < PORT_CONTROLS_MAX_BINDS && a != l.action; s++) {
            if (std::strcmp(port_controls_binding(a, s), name) == 0 && key_clash(a, l.action) &&
                !(port_controls_name_is_pad(name) && port_actions_two_controllers(a, l.action))) {
                return true;
            }
        }
    }
    return false;
}

bool PlayerRows::listening(int section, int row, int slot) const {
    const Line &l = line(section, row);
    return l.kind == RowKind::binding && port_controls_listening() && l.action == listen_action_ &&
           slot == listen_slot_;
}

const char *player_section_ids() {
    return "display, graphics, audio, controls, bindings, gameplay, interface, general, guide, report, cheats (once "
           "shown), quit";
}

const char *player_section_now(const char *id) {
    for (const auto &alias : section_aliases) {
        if (std::strcmp(alias.id, id) == 0) {
            return alias.now;
        }
    }
    return id;
}

void request_close() {
    close_requested = true;
}

bool take_close_request() {
    return std::exchange(close_requested, false);
}

bool take_setup_request() {
    bool asked = setup_requested;
    setup_requested = false;
    return asked;
}

bool player_section_exists(const char *id) {
    id = player_section_now(id);
    for (const SectionSpec &spec : section_specs) {
        if (std::strcmp(spec.id, id) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace player_menu
