// The player menu's sections and rows (port/ui/player_rows.h)
#include "player_rows.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "menu_rows.h"
#include "stats_view.h"

extern "C" {
#include <port/controls.h>
int render_get_option(const char *key, char *out, int size);
}

namespace player_menu {

namespace {

// ---- The sections -------------------------------------------------------------------------------------------------
enum class Source {
    tab,      // the shared table's tab of the same id
    controls, // the keyboard and mouse controls
    guide,    // the extended stats' guide
    options,  // This Menu's rows
};

struct SectionSpec {
    const char *id, *title;
    Source source;
};

const SectionSpec section_specs[] = {
    {"display", "Display", Source::tab},       {"graphics", "Graphics", Source::tab},
    {"framerate", "Frame Rate", Source::tab},  {"audio", "Sound", Source::tab},
    {"gameplay", "Gameplay", Source::tab},     {"controls", "Controls", Source::controls},
    {"map", "Map", Source::tab},               {"guide", "Guide", Source::guide},
    {"menu", "This Menu", Source::options},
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
    "Mouse Sensitivity", "How far the view turns for a move of the mouse. 1.00 is 0.15 degrees a count.",
    RowKind::number,
    [] { return int(std::lround(port_controls_mouse_sensitivity() * 100.0)); },
    [](int v) { port_controls_set_mouse_sensitivity(v / 100.0); saved(); },
    5, 500, 5,
    [](int v, char *out, size_t size) { std::snprintf(out, size, "%d.%02d", v / 100, v % 100); },
};
const OwnRow mouse_look = {
    "Mouse Look", "The mouse turns you and looks up and down while you play.", RowKind::toggle,
    [] { return port_controls_mouse_look(); }, [](int v) { port_controls_set_mouse_look(v); saved(); },
};
const OwnRow invert_y = {
    "Invert Look Up and Down", "Moving the mouse forward looks down.", RowKind::toggle,
    [] { return port_controls_mouse_invert_y(); }, [](int v) { port_controls_set_mouse_invert_y(v); saved(); },
};
const OwnRow mouse_lead = {
    "Mouse Lead", "The picture turns with the mouse at once, before the game's next tick takes the turn.",
    RowKind::toggle, [] { return port_controls_mouse_lead(); },
    [](int v) { port_controls_set_mouse_lead(v); saved(); },
};
const OwnRow menu_mouse = {
    "Mouse in Menus",
    "In the game's menus the pointer is free: hovering moves the cursor, a click confirms what is under it, the "
    "wheel scrolls, a right click goes back.",
    RowKind::toggle, [] { return port_controls_menu_mouse(); },
    [](int v) { port_controls_set_menu_mouse(v); saved(); },
};
const OwnRow reset_controls = {
    "Reset to Defaults", "Every key, button and mouse setting back to how the game came.", RowKind::action,
    nullptr, nullptr, 0, 1, 1, nullptr, [] { port_controls_reset_defaults(); saved(); },
};

constexpr int binding_slots = 2; // (the settings file holds up to PORT_CONTROLS_MAX_BINDS; the menus show two)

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
        case Source::options: {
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
            words(RowKind::heading, "Keys and Buttons");
            words(RowKind::note, "Choose a slot, then press the key, mouse button or controller button for it "
                                 "(Escape gives up). Delete or a right click empties it.");
            for (int a = 0; a < port_controls_action_count(); a++) {
                section.lines.push_back(Line{RowKind::binding, port_controls_action_label(a), "", nullptr, nullptr, a});
            }
            own(reset_controls);
            words(RowKind::heading, "Not Rebindable");
            words(RowKind::note, "A controller works as the PS1's pad (the left stick is the d-pad).");
            words(RowKind::note, "Tab (held): fast forward, the game as fast as it runs.");
            words(RowKind::note, "In the game's menus: W, S, A, D and the arrows are the d-pad, F or a click confirms, "
                                 "Escape goes back, Space is TRIANGLE.");
            break;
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
    port_controls_listen(l.action, slot);
}

void PlayerRows::clear(int section, int row, int slot) {
    const Line &l = line(section, row);
    if (l.kind == RowKind::binding && slot >= 0 && slot < binding_slots && port_controls_binding(l.action, slot)[0]) {
        port_controls_set_binding(l.action, slot, nullptr);
        saved();
    }
}

void PlayerRows::tick() {
    if (listen_action_ >= 0 && !port_controls_listening()) {
        listen_action_ = listen_slot_ = -1;
        saved(); // (the press came, or Escape gave up)
    }
}

const char *PlayerRows::section_id(int section) const {
    return section >= 0 && section < section_count() ? sections_[size_t(section)].id : "";
}

const char *PlayerRows::section_title(int section) const {
    return section >= 0 && section < section_count() ? sections_[size_t(section)].title : "";
}

int PlayerRows::section_of(const char *id) const {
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
    std::string text;
    if (l.setting != nullptr) {
        text = l.setting->help;
        if (const char *why = menu::row_blocked(*l.setting, headless_)) {
            text += text.empty() ? "" : " ";
            text += why;
        }
    } else if (l.own != nullptr) {
        text = l.own->help;
    } else if (l.kind == RowKind::binding) {
        std::string also;
        for (int slot = 0; slot < binding_slots; slot++) {
            if (slot_shared(section, row, slot)) {
                also += also.empty() ? "" : ", ";
                also += port_controls_binding(l.action, slot);
            }
        }
        text = "Enter or a click: press the new key or button for the slot. Delete empties it.";
        if (!also.empty()) {
            text += " " + also + " also does another action: both act at each press.";
        }
    }
    return text;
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

std::string PlayerRows::slot_text(int section, int row, int slot) const {
    const Line &l = line(section, row);
    if (l.kind != RowKind::binding) {
        return "";
    }
    if (listening(section, row, slot)) {
        return "Press a key";
    }
    const char *name = port_controls_binding(l.action, slot);
    return name[0] ? name : "-";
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
    return "display, graphics, framerate, audio, gameplay, controls, map, guide, menu";
}

bool player_section_exists(const char *id) {
    for (const SectionSpec &spec : section_specs) {
        if (std::strcmp(spec.id, id) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace player_menu
