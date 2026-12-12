// The player menu's sections and rows (port/ui/player_rows.h)
#include "player_rows.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "menu_rows.h"
#include "stats_view.h"

extern "C" {
#include <port/controls.h>
int render_get_option(const char *key, char *out, int size);
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace player_menu {

namespace {

// ---- The sections -------------------------------------------------------------------------------------------------
enum class Source {
    tab,      // the shared table's tab of the same id
    gameplay, // the shared Gameplay tab, then This Menu's rows under their heading
    controls, // the mouse and the controller
    bindings, // the keys and buttons of each action
    guide,    // the extended stats' guide
};

struct SectionSpec {
    const char *id, *title;
    Source source;
};

// (the order the other ports keep: the picture, the sound, the controls, then play; the Guide, a reference page,
// last)
const SectionSpec section_specs[] = {
    {"display", "Display", Source::tab},         {"graphics", "Graphics", Source::tab},
    {"framerate", "Frame Rate", Source::tab},    {"audio", "Sound", Source::tab},
    {"controls", "Controls", Source::controls},  {"bindings", "Key Bindings", Source::bindings},
    {"gameplay", "Gameplay", Source::gameplay},  {"map", "Map", Source::tab},
    {"guide", "Guide", Source::guide},
};

// older ids (--ui-open, --ui-shot) and where their rows are now
const struct {
    const char *id, *now;
} section_aliases[] = {{"menu", "gameplay"}, {"keys", "bindings"}};

const char *section_id_now(const char *id) {
    for (const auto &alias : section_aliases) {
        if (std::strcmp(alias.id, id) == 0) {
            return alias.now;
        }
    }
    return id;
}

// The help's short form: one sentence per setting, for the narrow window's two-line help band (the wide window's help
// column shows the shared help whole). A row not named here shows its shared help's first sentence.
const struct {
    const char *key, *help;
} briefs[] = {
    {"gpu", "OpenGL or Vulkan; the picture is the same on both."},
    {"ps1_look", "The PS1's own picture: low resolution, wobble and 20 frames a second."},
    {"fullscreen", "Fills the screen; F11 also switches it."},
    {"window", "The window's size, kept for the next start."},
    {"aspect", "Auto fills a wide window and shows more at the sides."},
    {"scale", "How sharp the 3D is drawn: the window's size, or a multiple of the PS1's."},
    {"msaa", "Smooths the jagged edges of the 3D."},
    {"supersample", "Draws larger and scales down: smoother, but much slower."},
    {"filter", "How textures are smoothed; Nearest keeps the PS1's blocky look."},
    {"sharpness", "How crisp the Sharp filter is; 0 is the same as Bilinear."},
    {"texture_aa", "Smooths far floors and walls that shimmer; 4 is plenty."},
    {"filter_2d", "Smoothing for text, the HUD and menus; Nearest keeps them sharp."},
    {"filter_picture", "Smoothing for movies and full-screen pictures."},
    {"draw_distance", "How far the world is drawn before the fog; 1x is the PS1's."},
    {"fov", "How wide you see, in degrees; 56 is the PS1's."},
    {"smooth_shading", "Lights round walls and pillars smoothly, not in flat facets."},
    {"texture_deband", "Smooths the shadows painted into textures, with Sharp or Nearest."},
    {"dither", "Removes the banding in dark gradients and fog."},
    {"ssao", "Soft shadows in corners and at the foot of walls; 0 is off."},
    {"darkness", "Makes the shadows deeper; 0 is the PS1's."},
    {"fog_shape", "Planar darkens by depth as the PS1 does; Radial by distance from you."},
    {"vignette", "Darkens the corners of the picture; 0 is off."},
    {"film_grain", "Moving grain over the 3D; 0 is off."},
    {"status_display", "Lists poison and timed effects by the minimap, with the seconds left."},
    {"message_dim", "Keeps the screen dim while you read an inscription."},
    {"interpolate", "Smooth motion above the game's 20 frames a second."},
    {"vsync", "One picture per screen refresh, with no tearing."},
    {"frame_cap", "The most pictures drawn each second."},
    {"extrapolate_camera", "Turns feel quicker, but the view can overshoot a little."},
    {"smooth_texture_anim", "Flowing lava moves smoothly too, not in the game's steps."},
    {"show_fps", "Shows the frame rate in the top right corner."},
    {"volume", "The volume of music, effects, voices and movies."},
    {"tick_rate", "How fast the whole game runs; 15 is a typical PS1's speed."},
    {"skip_area_blackout", "Keeps the world in view when you enter an area, with no black screen."},
    {"auto_key", "A locked door opens when you carry its key."},
    {"potions_first", "Puts your potions first in the item list."},
    {"two_handed_note", "The equip screen tells you when a weapon needs both hands."},
    {"fast_menu_loads", "ARRANGE ITEMS, CREATURE BOOK and EQUIP INFO open with no loading wait."},
    {"shield_size", "How big your raised shield looks."},
    {"shield_ghost", "Lets you see through your raised shield."},
    {"stats_overlay", "Panels beside the item screens with figures the game keeps hidden."},
    {"stats_compare", "Compares an item with what you wear in its slot."},
    {"stats_special", "Shows an item's hidden effects, durability and repair price."},
    {"stats_spoilers", "How much the panels tell, up to creatures you have not met."},
    {"stats_side", "Which side of a wide picture the panels use."},
    {"stats_scale", "The size of the panels' text."},
    {"fix_weapon_element", "Changes play: weapons hit with their own element, not always the first one."},
    {"fix_focus_speed", "Changes play: FOCUS speeds up the magic gauge and SPEED the weapon gauge."},
    {"fix_magic_attack_display", "EQUIP INFO shows the magic attack a spell really hits with."},
    {"menu_pause", "The game holds still while this menu is open."},
    {"ui_scale", "The size of this menu."},
    {"automap", "A map that fills in as you explore, with a minimap in a corner."},
    {"automap_pause", "The game holds still while the full map is open."},
    {"automap_full_opacity", "How solid the full map is; 100 hides the game behind it."},
    {"automap_fog_reach", "How far around you the map uncovers as you walk."},
    {"automap_trail", "Marks where you have walked: all of it, or only your last steps."},
    {"automap_trail_steps", "How many steps the Recent trail keeps; 60 is about 30 seconds."},
    {"automap_minimap", "A small map around you in a corner while you play."},
    {"automap_minimap_corner", "Which corner the minimap sits in."},
    {"automap_minimap_size", "The minimap's size."},
    {"automap_minimap_zoom", "How far the minimap reaches around you."},
    {"automap_minimap_opacity", "How solid the minimap is."},
    {"automap_minimap_area_name", "Shows the area's name around the minimap."},
    {"automap_cheat_reveal", "Shows every area's whole map, explored or not."},
    {"automap_cheat_items", "Shows hidden items and what creatures may drop."},
    {"automap_cheat_creatures", "Shows the creatures in the area, even ones you have not met."},
    {"automap_cheat_secrets", "Shows what the areas' scripts change, such as doors and switches."},
    {"automap_cheat_hints", "Shows hand-written hints for puzzles and locks on the map."},
};

// the first sentence of a longer help
std::string first_sentence(const char *help) {
    std::string text = help != nullptr ? help : "";
    for (size_t i = 0; i + 1 < text.size(); i++) {
        if (text[i] == '.' && text[i + 1] == ' ') {
            return text.substr(0, i + 1);
        }
    }
    return text;
}

std::string brief_of(const menu::Row &row) {
    if (row.key != nullptr) {
        for (const auto &b : briefs) {
            if (std::strcmp(b.key, row.key) == 0) {
                return b.help;
            }
        }
    }
    return first_sentence(row.help);
}

// the actions' names in Key Bindings, shorter than the developers' menu's (port_controls_action_label)
const struct {
    int action;
    const char *label;
} action_labels[] = {
    {PORT_ACT_FORWARD, "Walk Forward"},
    {PORT_ACT_BACK, "Walk Back"},
    {PORT_ACT_STRAFE_LEFT, "Step Left"},
    {PORT_ACT_STRAFE_RIGHT, "Step Right"},
    {PORT_ACT_TURN_LEFT, "Turn Left"},
    {PORT_ACT_TURN_RIGHT, "Turn Right"},
    {PORT_ACT_LOOK_UP, "Look Up"},
    {PORT_ACT_LOOK_DOWN, "Look Down"},
    {PORT_ACT_LOOK_CENTER, "Level the View"},
    {PORT_ACT_RIGHT_HAND, "Right Hand (Attack)"},
    {PORT_ACT_LEFT_HAND, "Left Hand"},
    {PORT_ACT_CAST_RIGHT, "Right Hand's Magic"},
    {PORT_ACT_CAST_LEFT, "Left Hand's Magic"},
    {PORT_ACT_SWAP_RIGHT, "Swap Right Hand"},
    {PORT_ACT_SWAP_LEFT, "Swap Left Hand"},
    {PORT_ACT_INTERACT, "Examine / Confirm"},
    {PORT_ACT_QUICK_ITEMS, "Quick Items / Cancel"},
    {PORT_ACT_MENU, "Menu / Back"},
    {PORT_ACT_PAUSE, "Pause"},
    {PORT_ACT_PAD_L1, "Previous Page (L1)"},
    {PORT_ACT_PAD_R1, "Next Page (R1)"},
    {PORT_ACT_CANCEL, "Cancel (Circle)"},
    {PORT_ACT_RELEASE_MOUSE, "Free the Mouse"},
    {PORT_ACT_STATS, "Stats Panels"},
    {PORT_ACT_MAP, "Map"},
};

const char *action_label(int action) {
    for (const auto &a : action_labels) {
        if (a.action == action) {
            return a.label;
        }
    }
    return port_controls_action_label(action);
}

// the Key Bindings' groups: the first action of each and its heading
const struct {
    int first;
    const char *heading;
} binding_groups[] = {
    {PORT_ACT_FORWARD, "Moving and Looking"},
    {PORT_ACT_RIGHT_HAND, "Hands and Magic"},
    {PORT_ACT_INTERACT, "Using and Menus"},
    {PORT_ACT_RELEASE_MOUSE, "The Port's Own"},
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

void apply_int(const menu::Row &row, int value) {
    char text[16];
    std::snprintf(text, sizeof text, "%d", value);
    menu::menu_apply(row.key, text);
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

// ---- The player menu's own rows: the mouse, Reset to Defaults ------------------------------------------------------
struct OwnRow {
    const char *label;
    const char *help;
    RowKind kind;
    int (*get)() = nullptr; // toggle: 0 / 1; number: the value
    void (*set)(int value) = nullptr;
    int min = 0, max = 1, step = 1;              // number
    void (*describe)(int value, char *out, size_t size) = nullptr; // number: its text (nullptr: the number)
    void (*act)() = nullptr;                                       // action
};

namespace {

void saved() {
    port_controls_save();
}

// the sensitivity in hundredths (1.00: 0.15 degrees a mouse count)
const OwnRow sensitivity = {
    "Mouse Sensitivity", "How far the view turns when you move the mouse.",
    RowKind::number,
    [] { return int(std::lround(port_controls_mouse_sensitivity() * 100.0)); },
    [](int v) { port_controls_set_mouse_sensitivity(v / 100.0); saved(); },
    5, 500, 5,
    [](int v, char *out, size_t size) { std::snprintf(out, size, "%d.%02d", v / 100, v % 100); },
};
const OwnRow mouse_look = {
    "Mouse Look", "The mouse turns you and looks up and down.", RowKind::toggle,
    [] { return port_controls_mouse_look(); }, [](int v) { port_controls_set_mouse_look(v); saved(); },
};
const OwnRow invert_y = {
    "Invert Look Up and Down", "Moving the mouse forward looks down.", RowKind::toggle,
    [] { return port_controls_mouse_invert_y(); }, [](int v) { port_controls_set_mouse_invert_y(v); saved(); },
};
const OwnRow mouse_lead = {
    "Mouse Lead", "The view follows the mouse at once, without waiting for the game.",
    RowKind::toggle, [] { return port_controls_mouse_lead(); },
    [](int v) { port_controls_set_mouse_lead(v); saved(); },
};
const OwnRow menu_mouse = {
    "Mouse in Menus",
    "Point and click in the game's own menus.",
    RowKind::toggle, [] { return port_controls_menu_mouse(); },
    [](int v) { port_controls_set_menu_mouse(v); saved(); },
};
const OwnRow reset_controls = {
    "Reset to Defaults", "Puts every key, button and mouse setting back to the default.", RowKind::action,
    nullptr, nullptr, 0, 1, 1, nullptr, [] { port_controls_reset_defaults(); saved(); },
};

constexpr int binding_slots = PORT_CONTROLS_MAX_BINDS; // (two keys or mouse buttons, then two controller buttons)
constexpr int key_slots = 2;

} // namespace

PlayerRows::PlayerRows(bool headless) : headless_(headless) {
    for (const SectionSpec &spec : section_specs) {
        Section section{spec.id, spec.title, {}};
        auto add_setting_rows = [&](const menu::Row *rows, int count) {
            for (int i = 0; i < count; i++) {
                if (rows[i].needs & menu::DEV_ONLY) {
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
        case Source::gameplay: {
            if (const menu::Tab *tab = shared_tab(spec.id)) {
                add_setting_rows(tab->rows, tab->row_count);
            }
            int count = 0;
            const menu::Row *rows = menu::menu_option_rows(&count);
            add_setting_rows(rows, count);
            words(RowKind::note, "Shift+F1 opens the developers' menu: save states, the teleport, frame times.");
            break;
        }
        case Source::controls:
            words(RowKind::heading, "Mouse");
            for (const OwnRow *row : {&sensitivity, &mouse_look, &invert_y, &mouse_lead, &menu_mouse}) {
                own(*row);
            }
            words(RowKind::note, "F8 lets the mouse go; a click in the window takes it back.");
            words(RowKind::heading, "Controller");
            words(RowKind::note, "A controller works as the PS1's pad; the left stick is the d-pad.");
            words(RowKind::note, "The game's own option page sets what its buttons do.");
            words(RowKind::heading, "Fixed Keys");
            words(RowKind::note, "Hold Tab to fast forward.");
            words(RowKind::note, "In the game's menus, W, S, A, D and the arrows move, F or a click confirms, Escape "
                                 "goes back and Space is TRIANGLE.");
            break;
        case Source::bindings: {
            words(RowKind::note, "Each action has two keys, then two controller buttons.");
            words(RowKind::note, "Enter waits 5 seconds for the press. Delete clears a slot. F1 or Escape stops "
                                 "the wait.");
            words(RowKind::note, "A red key also does another action. A controller button keeps its own job too.");
            own(reset_controls);
            size_t group = 0;
            for (int a = 0; a < port_controls_action_count(); a++) {
                if (group < std::size(binding_groups) && binding_groups[group].first == a) {
                    words(RowKind::heading, binding_groups[group++].heading);
                }
                section.lines.push_back(Line{RowKind::binding, action_label(a), "", nullptr, nullptr, a});
            }
            break;
        }
        case Source::guide:
            for (const StatsGuideTopic &topic : stats_guide()) {
                words(RowKind::heading, topic.title);
                for (const std::string &text : topic.lines) {
                    words(RowKind::note, text);
                }
            }
            break;
        }
        sections_.push_back(std::move(section));
    }
}

const PlayerRows::Line &PlayerRows::line(int section, int row) const {
    static const Line none{RowKind::note, "", "", nullptr, nullptr, -1};
    if (section < 0 || section >= section_count() || row < 0 || row >= row_count(section)) {
        return none;
    }
    return sections_[size_t(section)].lines[size_t(row)];
}

bool PlayerRows::blocked(const Line &l) const {
    return l.setting != nullptr && menu::row_blocked(*l.setting, headless_) != nullptr;
}

int PlayerRows::section_count() const {
    return int(sections_.size());
}

int PlayerRows::row_count(int section) const {
    return section >= 0 && section < section_count() ? int(sections_[size_t(section)].lines.size()) : 0;
}

RowShape PlayerRows::shape(int section, int row) const {
    const Line &l = line(section, row);
    RowShape s;
    s.kind = l.kind;
    s.enabled = !blocked(l);
    if (l.kind == RowKind::choice && l.setting != nullptr) {
        s.choice_count = l.setting->choice_count;
        s.current = choice_index(*l.setting);
    } else if (l.kind == RowKind::toggle) {
        s.current = l.setting != nullptr ? (int_of(l.setting->key) != 0 ? 1 : 0) : (l.own->get() != 0 ? 1 : 0);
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
    } else if (l.kind == RowKind::toggle && l.setting != nullptr) {
        menu::menu_apply(l.setting->key, choice ? "1" : "0");
    } else if (l.kind == RowKind::toggle && l.own != nullptr) {
        l.own->set(choice ? 1 : 0);
    }
}

void PlayerRows::step(int section, int row, int delta) {
    const Line &l = line(section, row);
    if (l.kind != RowKind::number || blocked(l)) {
        return;
    }
    int lo = l.setting != nullptr ? l.setting->min : l.own->min;
    int hi = l.setting != nullptr ? l.setting->max : l.own->max;
    int by = l.setting != nullptr ? l.setting->step : l.own->step;
    int now = l.setting != nullptr ? int_of(l.setting->key) : l.own->get();
    by = by > 0 ? by : 1;
    // to the next whole step that way (a value off the grid, from the settings file, lands on it)
    int steps = (now - lo) / by + (delta > 0 ? 1 : ((now - lo) % by != 0 ? 0 : -1));
    int next = lo + steps * by;
    next = next < lo ? lo : next > hi ? hi : next;
    if (next == now) {
        return;
    }
    if (l.setting != nullptr) {
        apply_int(*l.setting, next);
    } else {
        l.own->set(next);
    }
}

void PlayerRows::activate(int section, int row) {
    const Line &l = line(section, row);
    if (l.kind == RowKind::action && l.own != nullptr && l.own->act != nullptr) {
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
    return section >= 0 && section < section_count() ? sections_[size_t(section)].id : "";
}

const char *PlayerRows::section_title(int section) const {
    return section >= 0 && section < section_count() ? sections_[size_t(section)].title : "";
}

int PlayerRows::section_of(const char *id) const {
    id = section_id_now(id);
    for (int i = 0; i < section_count(); i++) {
        if (std::strcmp(sections_[size_t(i)].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

std::string PlayerRows::label(int section, int row) const {
    const Line &l = line(section, row);
    return l.text.empty() ? l.label : l.text;
}

std::string PlayerRows::value_text(int section, int row) const {
    const Line &l = line(section, row);
    char text[64];
    switch (l.kind) {
    case RowKind::toggle:
        return shape(section, row).current ? "On" : "Off";
    case RowKind::choice: {
        int i = choice_index(*l.setting);
        return i >= 0 ? l.setting->choices[i].label : value_of(l.setting->key) + " (from the settings file)";
    }
    case RowKind::number:
        if (l.setting != nullptr) {
            std::snprintf(text, sizeof text, l.setting->format, int_of(l.setting->key));
        } else if (l.own->describe != nullptr) {
            l.own->describe(l.own->get(), text, sizeof text);
        } else {
            std::snprintf(text, sizeof text, "%d", l.own->get());
        }
        return text;
    case RowKind::heading:
    case RowKind::note:
    case RowKind::action:
    case RowKind::binding:
        break;
    }
    return "";
}

std::string PlayerRows::choice_label(int section, int row, int choice) const {
    const Line &l = line(section, row);
    if (l.kind != RowKind::choice || l.setting == nullptr || choice < 0 || choice >= l.setting->choice_count) {
        return "";
    }
    return l.setting->choices[choice].label;
}

std::string PlayerRows::help(int section, int row) const {
    const Line &l = line(section, row);
    if (l.setting != nullptr) {
        return l.setting->help != nullptr && l.setting->help[0] != '\0' ? l.setting->help : brief_of(*l.setting);
    }
    return brief(section, row);
}

std::string PlayerRows::brief(int section, int row) const {
    const Line &l = line(section, row);
    if (l.setting != nullptr) {
        return brief_of(*l.setting);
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
            return std::string("Off now: ") + why;
        }
        if (l.setting->needs & menu::NEEDS_RESTART) {
            return "Takes effect at the next start.";
        }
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
            return also + " also does another action.";
        }
    }
    return "";
}

bool PlayerRows::has_help(int section) const {
    const char *id = section_id(section);
    return std::strcmp(id, "bindings") != 0 && std::strcmp(id, "guide") != 0;
}

float PlayerRows::number_fraction(int section, int row) const {
    const Line &l = line(section, row);
    if (l.kind != RowKind::number) {
        return 0.0f;
    }
    int lo = l.setting != nullptr ? l.setting->min : l.own->min;
    int hi = l.setting != nullptr ? l.setting->max : l.own->max;
    int now = l.setting != nullptr ? int_of(l.setting->key) : l.own->get();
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
            if (std::strcmp(port_controls_binding(a, s), name) == 0) {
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
    return "display, graphics, framerate, audio, controls, bindings, gameplay, map, guide";
}

bool player_section_exists(const char *id) {
    id = section_id_now(id);
    for (const SectionSpec &spec : section_specs) {
        if (std::strcmp(spec.id, id) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace player_menu
