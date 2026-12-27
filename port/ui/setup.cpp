// The first-start setup (port/ui/setup.h)
#include "setup.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "menu_rows.h"

extern "C" {
#include <port/control_schemes.h>
#include <port/controls.h>
#include <port/presets.h>
int render_get_option(const char *key, char *out, int size);
int render_set_option(const char *key, const char *value);
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace player_menu {

namespace {

using enum SetupDevice;

constexpr SetupRowRef own(SetupOwn row, SetupDevice device = any) {
    return SetupRowRef{nullptr, nullptr, device, row};
}
constexpr SetupRowRef heading(const char *words) {
    return SetupRowRef{nullptr, words, any, SetupOwn::heading};
}
constexpr SetupRowRef setting(const char *section_id, const char *label) {
    return SetupRowRef{section_id, label, any, SetupOwn::none};
}
// a setting that shows only while those toggles are on
constexpr SetupRowRef option_of(const char *toggle, const char *section_id, const char *label,
                                const char *second_toggle = nullptr) {
    return SetupRowRef{section_id, label, any, SetupOwn::none, {toggle, second_toggle}};
}

// ---- The pages ----------------------------------------------------------------------------------------------------
// (versus mode's rows are left to F1)
const SetupRowRef welcome_rows[] = {
    own(SetupOwn::intro),       own(SetupOwn::card_original), own(SetupOwn::card_balanced), own(SetupOwn::card_modern),
    own(SetupOwn::card_keep),   own(SetupOwn::skip),         own(SetupOwn::cancel),
};

const SetupRowRef lighting_rows[] = {
    own(SetupOwn::intro),
    {"graphics", "Ambient Occlusion", any, SetupOwn::none},
    {"graphics", "Deeper Shadows", any, SetupOwn::none},
    {"graphics", "Fog Shape", any, SetupOwn::none},
    {"graphics", "Smooth Shading", any, SetupOwn::none},
    {"graphics", "Vignette", any, SetupOwn::none},
    {"graphics", "Film Grain", any, SetupOwn::none},
    own(SetupOwn::compare),
    own(SetupOwn::next),
};

const SetupRowRef controls_rows[] = {
    own(SetupOwn::intro),
    own(SetupOwn::defaults),
    {"controls", "Mouse Sensitivity", keyboard, SetupOwn::none},
    {"controls", "Invert Mouse Y", keyboard, SetupOwn::none},
    {"controls", "Stick Controls", pad, SetupOwn::none},
    {"controls", "Button Prompts", pad, SetupOwn::none},
    own(SetupOwn::pad_note, pad),
    own(SetupOwn::keys_note, keys_only),
    own(SetupOwn::next),
};

constexpr SetupRowRef audio_rows[] = {
    own(SetupOwn::intro),
    setting("audio", "Master Volume"),
    setting("audio", "Music"),
    setting("audio", "Sound Effects"),
    setting("audio", "Movies and Voices"),
    setting("audio", "Mute Footsteps"),
    own(SetupOwn::next),
};

constexpr SetupRowRef gameplay_rows[] = {
    own(SetupOwn::intro),
    heading("Conveniences"),
    setting("gameplay", "Auto Unlock"),
    setting("gameplay", "Skip Blackout"),
    setting("gameplay", "Instant Menus"),
    setting("interface", "Potions First"),
    heading("Changes to the Original"),
    setting("gameplay", "Run Button"),
    option_of("run_button", "gameplay", "Walk Speed"),
    setting("gameplay", "Seamless Doors"),
    setting("gameplay", "Weapon Elements"),
    setting("gameplay", "Focus and Speed Gauges"),
    setting("gameplay", "Game Speed"),
    own(SetupOwn::next),
};

constexpr SetupRowRef interface_rows[] = {
    own(SetupOwn::intro),
    heading("Map"),
    setting("interface", "Automap"),
    option_of("automap", "interface", "Pause While Open"),
    option_of("automap", "interface", "Map Opacity"),
    option_of("automap", "interface", "Trail"),
    option_of("automap", "interface", "Minimap"),
    option_of("automap", "interface", "Position", "automap_minimap"),
    option_of("automap", "interface", "Size", "automap_minimap"),
    option_of("automap", "interface", "Range", "automap_minimap"),
    option_of("automap", "interface", "Opacity", "automap_minimap"),
    heading("HUD"),
    setting("interface", "Status Timers"),
    setting("interface", "HUD Fade"),
    heading("Items"),
    setting("interface", "Item Stats"),
    option_of("stats_overlay", "interface", "Special"),
    own(SetupOwn::next),
};

const SetupRowRef display_rows[] = {
    own(SetupOwn::intro),
    {"display", "Fullscreen", any, SetupOwn::none},
    {"display", "PS1 Look", any, SetupOwn::none},
    {"display", "Aspect Ratio", any, SetupOwn::none},
    {"display", "Frame Interpolation", any, SetupOwn::none},
    {"graphics", "MSAA", any, SetupOwn::none},
    {"graphics", "Geometry Fixes", any, SetupOwn::none},
    own(SetupOwn::next),
};

const SetupRowRef ready_rows[] = {own(SetupOwn::intro), own(SetupOwn::finish)};

struct Page {
    const char *id, *title, *intro;
    const SetupRowRef *rows;
    int count;
};

#define PAGE_ROWS(a) a, int(std::size(a))
const Page pages[] = {
    {"welcome", "Presets", "Choose a preset. You can change every setting later with F1.", PAGE_ROWS(welcome_rows)},
    {"lighting", "Lighting", "Changes apply immediately.", PAGE_ROWS(lighting_rows)},
    {"controls", "Controls",
     "Choose how you play to load its default bindings. Change single keys later in F1 > Key Bindings.",
     PAGE_ROWS(controls_rows)},
    {"display", "Display", "Changes apply immediately.", PAGE_ROWS(display_rows)},
    {"audio", "Audio", "Changes apply immediately.", PAGE_ROWS(audio_rows)},
    {"gameplay", "Gameplay", "Changes to the original are off, but for Seamless Doors in Modern.", PAGE_ROWS(gameplay_rows)},
    {"interface", "Map and HUD", "The map and item stats are off in every preset.", PAGE_ROWS(interface_rows)},
    {"ready", "Finish", "Open this menu at any time with F1 (L3 + R3 on a controller).", PAGE_ROWS(ready_rows)},
};
constexpr int page_count = int(std::size(pages));
constexpr int lighting_page = 1;

// ---- The setup's own rows ---------------------------------------------------------------------------------------
struct OwnText {
    SetupOwn own;
    const char *label, *detail, *help;
};
const OwnText own_texts[] = {
    {SetupOwn::card_original, "Original", "The PS1's look, frame rate and controls.",
     "4:3 at 240p with the original frame rate, controller layout and gameplay."},
    {SetupOwn::card_balanced, "Balanced", "Sharp and smooth in 4:3. Original gameplay.",
     "High resolution, high FPS, MSAA, twin-stick controls, Instant Menus and Skip Blackout. Gameplay is "
     "unchanged."},
    {SetupOwn::card_modern, "Modern", "Balanced with widescreen, seamless doors and conveniences.",
     "Adds widescreen, Seamless Doors, Geometry Fixes, Status Timers, Auto Unlock and Potions First. The map, item stats "
     "and other gameplay changes stay off until you turn them on."},
    {SetupOwn::card_keep, "Current Settings", "No changes.",
     "Continues without changing any settings."},
    {SetupOwn::skip, "Skip", "", "Starts the game with your current settings. You can change them later with F1."},
    {SetupOwn::cancel, "Cancel", "", "Restores your previous settings and closes the setup."},
    {SetupOwn::compare, "Compare", "", "Previews the view with every setting on this page off. Your settings are not changed."},
    {SetupOwn::defaults, "Default Bindings", "",
     "Replaces your keys or your controller buttons with these defaults. Every device keeps working."},
    {SetupOwn::pad_note,
     "Souls has the hands on the bumpers and magic on the triggers. Both Defaults have the PS1's buttons: Classic with "
     "its stick controls, Twin Stick with the right stick turning and looking.",
     "", ""},
    {SetupOwn::next, "Next", "", "Goes to the next page."},
    {SetupOwn::finish, "Finish", "", "Closes the setup and continues to the game."},
};

const OwnText *own_text(SetupOwn own) {
    for (const OwnText &text : own_texts) {
        if (text.own == own) {
            return &text;
        }
    }
    return nullptr;
}

// Default Bindings' choices: a control scheme, and for a controller the layout whose buttons and sticks it loads
struct DefaultSet {
    const char *title;
    SetupDevice device;
    int scheme; // PORT_SCHEME_*
    int layout; // PORT_LAYOUT_*, or no_layout for the keyboard's
};
constexpr int no_layout = -1;
const DefaultSet default_sets[] = {
    {"Keyboard and Mouse", keyboard, PORT_SCHEME_KEYBOARD_MOUSE, no_layout},
    {"Keyboard Only", keys_only, PORT_SCHEME_KEYBOARD, no_layout},
    {"Controller: Souls", pad, PORT_SCHEME_CONTROLLER, PORT_LAYOUT_SOULS},
    {"Controller: Default (Classic)", pad, PORT_SCHEME_CONTROLLER, PORT_LAYOUT_CLASSIC},
    {"Controller: Default (Twin Stick)", pad, PORT_SCHEME_CONTROLLER, PORT_LAYOUT_TWIN_STICK},
};
constexpr int default_set_count = int(std::size(default_sets));

// Keyboard Only's note, from the keys bound now
std::string keys_note() {
    auto key = [](int action) {
        const char *name = port_controls_first_key(action);
        return std::string(name[0] ? name : "-");
    };
    return key(PORT_ACT_TURN_LEFT) + " and " + key(PORT_ACT_TURN_RIGHT) + " turn, " + key(PORT_ACT_LOOK_UP) +
           " and " + key(PORT_ACT_LOOK_DOWN) + " look up and down, " + key(PORT_ACT_INTERACT) +
           " interacts, " + key(PORT_ACT_RIGHT_HAND) + " attacks. The other keys are listed in F1 > Key Bindings.";
}

bool is_card(SetupOwn own) {
    return own == SetupOwn::card_original || own == SetupOwn::card_balanced || own == SetupOwn::card_modern;
}

int card_preset(SetupOwn own) {
    return own == SetupOwn::card_original   ? PORT_PRESET_ORIGINAL
           : own == SetupOwn::card_balanced ? PORT_PRESET_BALANCED
                                           : PORT_PRESET_MODERN;
}

std::string option(const char *key) {
    char buf[128];
    return render_get_option(key, buf, sizeof buf) == 0 ? buf : "";
}

// the set in force for that device (a preset may have changed the controller's layout)
int default_set_of(SetupDevice device) {
    const int layout = port_layout_of(option("controller_layout").c_str());
    for (int i = 0; i < default_set_count; i++) {
        const DefaultSet &set = default_sets[i];
        if (set.device == device && (set.layout == no_layout || set.layout == layout)) {
            return i;
        }
    }
    return 0;
}

void load_defaults(const DefaultSet &set) {
    if (set.layout != no_layout) { // (first: the controller scheme's buttons are the layout's in force)
        menu::menu_apply("controller_layout", port_layout_id(set.layout));
    }
    port_controls_apply_scheme(set.scheme);
    port_controls_save();
}

// every action's keys and mouse buttons, in order
std::vector<std::string> key_slots() {
    std::vector<std::string> keys;
    for (int a = 0; a < port_controls_action_count(); a++) {
        for (int slot = 0; slot < PORT_CONTROLS_KEY_BINDS; slot++) {
            keys.emplace_back(port_controls_binding(a, slot));
        }
    }
    return keys;
}

void put_key_slots(const std::vector<std::string> &keys) {
    for (size_t i = 0; i < keys.size(); i++) {
        port_controls_set_binding(int(i) / PORT_CONTROLS_KEY_BINDS, int(i) % PORT_CONTROLS_KEY_BINDS, keys[i].c_str());
    }
}

// (the lighting settings are the native renderer's modern look's: none of them does anything in the PS1 look)
bool of_use(int page) {
    return page != lighting_page || (option("ps1_look") == "0" && option("renderer") == "native");
}

} // namespace

// ---- Which rows show ---------------------------------------------------------------------------------------------
bool SetupFlow::shown(const SetupRowRef &r) const {
    if (r.device != any && r.device != device_) {
        return false;
    }
    for (const char *toggle : r.while_on) {
        if (toggle != nullptr && option(toggle) != "1") {
            return false;
        }
    }
    switch (r.own) {
    case SetupOwn::card_keep:
        return had_settings_;
    case SetupOwn::skip:
        return start_ == SetupStart::first;
    case SetupOwn::cancel:
        return start_ == SetupStart::again;
    case SetupOwn::none: {
        int s = 0, row = 0;
        return found(&r, s, row);
    }
    default:
        return true;
    }
}

const SetupRowRef *SetupFlow::ref(int page, int row) const {
    if (page < 0 || page >= page_count) {
        return nullptr;
    }
    for (int i = 0; i < pages[page].count; i++) {
        if (shown(pages[page].rows[i]) && row-- == 0) {
            return &pages[page].rows[i];
        }
    }
    return nullptr;
}

bool SetupFlow::found(const SetupRowRef *r, int &section, int &row) const {
    return r != nullptr && r->own == SetupOwn::none && rows_.find(r->section_id, r->label, section, row);
}

int SetupFlow::section_count() const {
    return page_count;
}

int SetupFlow::row_count(int page) const {
    int count = 0;
    for (int i = 0; page >= 0 && page < page_count && i < pages[page].count; i++) {
        count += shown(pages[page].rows[i]);
    }
    return count;
}

// ---- The rows (the player menu's through rows_, the setup's own here) ----------------------------------------------
RowShape SetupFlow::shape(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.shape(s, at);
    }
    RowShape out;
    if (r == nullptr) {
        return out;
    }
    switch (r->own) {
    case SetupOwn::heading:
        out.kind = RowKind::heading;
        break;
    case SetupOwn::intro:
    case SetupOwn::pad_note:
    case SetupOwn::keys_note:
        out.kind = RowKind::note;
        break;
    case SetupOwn::compare:
        out = RowShape{RowKind::toggle, true, 2, compare_ ? 1 : 0};
        break;
    case SetupOwn::defaults:
        out = RowShape{RowKind::choice, true, default_set_count, default_set_of(device_)};
        break;
    default:
        out = RowShape{RowKind::action, true, 0, 0};
        break;
    }
    return out;
}

void SetupFlow::choose(int page, int row, int choice) {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        compare_ = false; // (a change is seen at once)
        rows_.choose(s, at, choice);
    } else if (r != nullptr && r->own == SetupOwn::compare) {
        compare_ = choice != 0;
    } else if (r != nullptr && r->own == SetupOwn::defaults && choice >= 0 && choice < default_set_count) {
        pick_set(choice);
    }
}

// Left and Right load each set they come to, so the way from Keyboard and Mouse to a controller's goes through Keyboard
// Only. A controller's set has no keys of its own: it puts back those Keyboard Only replaced on the way
void SetupFlow::pick_set(int choice) {
    const DefaultSet &set = default_sets[choice];
    if (set.device == keys_only && device_ != keys_only) {
        passed_keys_ = key_slots();
    } else if (set.device == pad && device_ == keys_only) {
        put_key_slots(passed_keys_);
    }
    if (set.device != keys_only) {
        passed_keys_.clear();
    }
    device_ = set.device;
    load_defaults(set); // (the set in force picked again loads it again)
}

void SetupFlow::step(int page, int row, int delta) {
    int s = 0, at = 0;
    if (found(ref(page, row), s, at)) {
        compare_ = false;
        rows_.step(s, at, delta);
    }
}

void SetupFlow::activate(int page, int row) {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        rows_.activate(s, at);
    } else if (r != nullptr) {
        pending_ = r->own; // (taken by press / click_row once the model is done with the input)
    }
}

void SetupFlow::listen(int page, int row, int slot) {
    int s = 0, at = 0;
    if (found(ref(page, row), s, at)) {
        rows_.listen(s, at, slot);
    }
}

void SetupFlow::clear(int page, int row, int slot) {
    int s = 0, at = 0;
    if (found(ref(page, row), s, at)) {
        rows_.clear(s, at, slot);
    }
}

bool SetupFlow::drag(int page, int row, float fraction) {
    int s = 0, at = 0;
    if (!found(ref(page, row), s, at)) {
        return false;
    }
    compare_ = false;
    return rows_.drag(s, at, fraction);
}

void SetupFlow::drag_end(int page, int row) {
    int s = 0, at = 0;
    if (found(ref(page, row), s, at)) {
        rows_.drag_end(s, at);
    }
}

const char *SetupFlow::section_id(int page) const {
    return page >= 0 && page < page_count ? pages[page].id : "";
}

const char *SetupFlow::section_title(int page) const {
    return page >= 0 && page < page_count ? pages[page].title : "";
}

std::string SetupFlow::label(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.label(s, at);
    }
    if (r != nullptr && r->own == SetupOwn::intro) {
        if (page == lighting_page && view_ != SetupView::shown) {
            return view_ == SetupView::loading ? "Loading preview..." : "Preview unavailable.";
        }
        return pages[page].intro;
    }
    if (r != nullptr && r->own == SetupOwn::heading) {
        return r->label;
    }
    if (r != nullptr && r->own == SetupOwn::keys_note) {
        return keys_note();
    }
    const OwnText *text = r != nullptr ? own_text(r->own) : nullptr;
    return text != nullptr ? text->label : "";
}

std::string SetupFlow::value_text(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.value_text(s, at);
    }
    if (r != nullptr && r->own == SetupOwn::compare) {
        return compare_ ? "On" : "Off";
    }
    return r != nullptr && r->own == SetupOwn::defaults ? default_sets[default_set_of(device_)].title : "";
}

std::string SetupFlow::choice_label(int page, int row, int choice) const {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.choice_label(s, at, choice);
    }
    return r != nullptr && r->own == SetupOwn::defaults && choice >= 0 && choice < default_set_count
               ? default_sets[choice].title
               : "";
}

std::string SetupFlow::help(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.help(s, at);
    }
    const OwnText *text = r != nullptr ? own_text(r->own) : nullptr;
    return text != nullptr ? text->help : "";
}

std::string SetupFlow::help_note(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.help_note(s, at);
    }
    if (r != nullptr && r->own == SetupOwn::finish) {
        int p = preset_now();
        return p >= 0 ? std::string("Current preset: ") + port_preset_title(p) + "."
                      : "Current preset: Custom.";
    }
    return "";
}

float SetupFlow::number_fraction(int page, int row) const {
    int s = 0, at = 0;
    return found(ref(page, row), s, at) ? rows_.number_fraction(s, at) : 0.0f;
}

std::string SetupFlow::slot_name(int page, int row, int slot) const {
    int s = 0, at = 0;
    return found(ref(page, row), s, at) ? rows_.slot_name(s, at, slot) : "";
}

bool SetupFlow::slot_shared(int page, int row, int slot) const {
    int s = 0, at = 0;
    return found(ref(page, row), s, at) && rows_.slot_shared(s, at, slot);
}

bool SetupFlow::listening(int page, int row, int slot) const {
    int s = 0, at = 0;
    return found(ref(page, row), s, at) && rows_.listening(s, at, slot);
}

int SetupFlow::listen_left_ms() const {
    return rows_.listen_left_ms();
}

std::string SetupFlow::row_class(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    if (r == nullptr) {
        return "";
    }
    int s = 0, at = 0;
    if (found(r, s, at)) {
        return rows_.row_class(s, at);
    }
    if (is_card(r->own)) {
        return card_preset(r->own) == preset_now() ? "card lit" : "card";
    }
    if (r->own == SetupOwn::card_keep) {
        return "card";
    }
    if (r->own == SetupOwn::next || r->own == SetupOwn::finish) {
        return "next";
    }
    return "";
}

std::string SetupFlow::row_detail(int page, int row) const {
    const SetupRowRef *r = ref(page, row);
    const OwnText *text = r != nullptr ? own_text(r->own) : nullptr;
    return text != nullptr && (is_card(r->own) || r->own == SetupOwn::card_keep) ? text->detail : "";
}

// ---- The flow ----------------------------------------------------------------------------------------------------
int SetupFlow::page_of(const char *id) {
    for (int p = 0; p < page_count; p++) {
        if (std::strcmp(pages[p].id, id) == 0) {
            return p;
        }
    }
    return -1;
}

const char *SetupFlow::page_ids() {
    return "welcome, lighting, controls, buttons, display, gameplay, interface, ready";
}

int SetupFlow::preset_now() const {
    for (int p = 0; p < PORT_PRESET_COUNT; p++) {
        if (port_preset_matches(p)) {
            return p;
        }
    }
    return -1;
}

void SetupFlow::remember() {
    keys_was_.clear();
    rows_was_.clear();
    for (int i = 0; i < port_preset_key_count(); i++) {
        keys_was_.emplace_back(port_preset_key(i), option(port_preset_key(i)));
    }
    keys_was_.emplace_back("preset", option("preset"));
    binds_was_.clear();
    for (int a = 0; a < port_controls_action_count(); a++) {
        for (int slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
            binds_was_.emplace_back(port_controls_binding(a, slot));
        }
    }
    scheme_was_ = port_controls_scheme();
    passed_keys_.clear();
    for (const Page &page : pages) {
        for (int i = 0; i < page.count; i++) {
            int s = 0, at = 0;
            if (found(&page.rows[i], s, at)) {
                rows_was_.push_back({{s, at}, rows_.value_of_row(s, at)});
            }
        }
    }
}

void SetupFlow::put_back() {
    for (const auto &[key, value] : keys_was_) {
        if (option(key.c_str()) != value) {
            render_set_option(key.c_str(), value.c_str());
        }
    }
    for (const auto &[at, value] : rows_was_) {
        rows_.set_row_value(at.first, at.second, value); // (applied and saved, as in the menu)
    }
    menu::menu_apply("preset", option("preset").c_str()); // (the keys put back applied and saved)
    if (port_controls_scheme() != scheme_was_) { // (a scheme was picked: its keys put back too)
        port_controls_apply_scheme(scheme_was_);
    }
    for (size_t i = 0; i < binds_was_.size(); i++) {
        int a = int(i) / PORT_CONTROLS_MAX_BINDS, slot = int(i) % PORT_CONTROLS_MAX_BINDS;
        port_controls_set_binding(a, slot, binds_was_[i].c_str());
    }
    port_controls_save();
    port_log("[menu] setup: cancelled, the settings put back\n");
}

void SetupFlow::apply(int preset) {
    for (int i = 0; i < port_preset_key_count(); i++) {
        render_set_option(port_preset_key(i), port_preset_value(preset, i));
    }
    port_log("[menu] setup: preset %s (%d settings)\n", port_preset_id(preset), port_preset_key_count());
    menu::menu_apply("preset", port_preset_id(preset)); // (with it, every key set above: applied and saved once)
}

void SetupFlow::open(SetupStart start, bool had_settings, bool pad_used) {
    start_ = start;
    had_settings_ = had_settings;
    device_ = pad_used                                           ? pad
              : port_controls_scheme() == PORT_SCHEME_KEYBOARD   ? keys_only
              : port_controls_scheme() == PORT_SCHEME_CONTROLLER ? pad
                                                                 : keyboard;
    reached_ = 0;
    view_ = SetupView::none;
    compare_ = false;
    pending_ = SetupOwn::none;
    cue_ = MenuCue::none;
    remember();
    model_.open_at(0);
}

bool SetupFlow::on_lighting() const {
    return model_.section() == lighting_page;
}

bool SetupFlow::page_open(int page) const {
    return page >= 0 && page <= reached_ && of_use(page);
}

int SetupFlow::page_beside(int page, int direction) const {
    int to = page + direction;
    if (!of_use(to)) {
        to += direction;
    }
    return std::clamp(to, 0, page_count - 1);
}

void SetupFlow::go_to(int page) {
    page = std::clamp(page, 0, page_count - 1);
    if (page == model_.section()) {
        return;
    }
    compare_ = false;
    passed_keys_.clear(); // (the set shown is the one stayed on)
    cue_ = page < model_.section() ? MenuCue::back : MenuCue::move;
    model_.open_at(page);
    reached_ = std::max(reached_, page);
}

void SetupFlow::show_page(int page) {
    reached_ = std::max(reached_, page);
    go_to(page);
    cue_ = MenuCue::none;
}

void SetupFlow::click_page(int page) {
    if (page_open(page) && page != model_.section()) {
        go_to(page);
    }
}

SetupResult SetupFlow::take(SetupOwn own) {
    if (is_card(own)) {
        apply(card_preset(own));
        go_to(page_beside(0, 1));
        cue_ = MenuCue::confirm;
        return SetupResult::stay;
    }
    switch (own) {
    case SetupOwn::card_keep:
        port_log("[menu] setup: current settings kept\n");
        go_to(page_beside(0, 1));
        cue_ = MenuCue::confirm;
        break;
    case SetupOwn::skip:
        port_log("[menu] setup: skipped\n");
        return SetupResult::done;
    case SetupOwn::cancel:
        put_back();
        return SetupResult::done;
    case SetupOwn::next:
        go_to(page_beside(model_.section(), 1));
        cue_ = MenuCue::confirm;
        break;
    case SetupOwn::finish:
        cue_ = MenuCue::confirm;
        return SetupResult::done;
    default:
        break;
    }
    return SetupResult::stay;
}

SetupResult SetupFlow::press(MenuInput input) {
    if (model_.list_open()) {
        model_.press(input); // (Back or a section key closes the list first)
        return SetupResult::stay;
    }
    int page = model_.section();
    switch (input) {
    case MenuInput::next_section:
        if ((page > 0 || reached_ > 0) && page < page_count - 1) { // (the Welcome is first left by a card)
            go_to(page_beside(page, 1));
        } else {
            cue_ = MenuCue::refused;
        }
        return SetupResult::stay;
    case MenuInput::previous_section:
    case MenuInput::back:
        if (page > 0) {
            go_to(page_beside(page, -1));
            return SetupResult::stay;
        }
        if (input == MenuInput::back && start_ == SetupStart::again) {
            cue_ = MenuCue::back;
            return take(SetupOwn::cancel);
        }
        cue_ = MenuCue::refused;
        return SetupResult::stay;
    case MenuInput::clear:
        if (on_lighting()) { // (Compare, whatever row has the focus)
            compare_ = !compare_;
            cue_ = MenuCue::confirm;
            return SetupResult::stay;
        }
        break;
    default:
        break;
    }
    model_.press(input);
    SetupOwn own = pending_;
    pending_ = SetupOwn::none;
    return own == SetupOwn::none ? SetupResult::stay : take(own);
}

SetupResult SetupFlow::click_row(int row) {
    model_.click_row(row);
    SetupOwn own = pending_;
    pending_ = SetupOwn::none;
    return own == SetupOwn::none ? SetupResult::stay : take(own);
}

MenuCue SetupFlow::take_cue() {
    MenuCue model = model_.take_cue();
    MenuCue own = cue_;
    cue_ = MenuCue::none;
    return own != MenuCue::none ? own : model;
}

} // namespace player_menu
