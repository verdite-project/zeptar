// The player menu (port/ui/player_menu.h)
#include "player_menu.h"

#include <SDL3/SDL.h>

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "imgui.h"

#include "game_art.h"
#include "game_font.h"
#include "menu_fonts.h"
#include "key_caps.h"
#include "menu_model.h"
#include "menu_rows.h"
#include "player_rows.h"
#include "rml_imgui.h"
#include "setup.h"
#include "ui_files.h"

#include <port/menu_sounds.h>
#include <port/presets.h>

// the build this is (CMakeLists.txt: git describe), for the sidebar's foot
#ifndef ZEPTAR_BUILD
#define ZEPTAR_BUILD unknown
#endif
#define ZEPTAR_STRING2(x) #x
#define ZEPTAR_STRING(x) ZEPTAR_STRING2(x)

extern "C" {
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
extern unsigned int port_vblank_count;
int render_settings_found(void);
int render_get_option(const char *key, char *out, int size);
}

namespace player_menu {

namespace {

// ---- RmlUi's ties to the program --------------------------------------------------------------------------------
class SystemTies final : public Rml::SystemInterface {
public:
    double GetElapsedTime() override {
        return double(SDL_GetTicksNS()) / 1e9;
    }
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override {
        if (type <= Rml::Log::LT_WARNING) {
            port_log("[menu] RmlUi: %s\n", message.c_str());
        }
        return true;
    }
};

// The menu's files, from the arrays carried in the program (ui_files.h)
class CarriedFiles final : public Rml::FileInterface {
public:
    Rml::FileHandle Open(const Rml::String &path) override {
        std::string_view name = path;
        while (!name.empty() && (name.front() == '/' || name.front() == '.')) {
            name.remove_prefix(1);
        }
        for (int i = 0; i < ui_file_count; i++) {
            if (name == ui_files[i].name) {
                reading_.push_back(Reading{&ui_files[i], 0});
                return Rml::FileHandle(reading_.size());
            }
        }
        return 0;
    }
    void Close(Rml::FileHandle file) override {
        if (Reading *r = at(file)) {
            r->file = nullptr;
        }
    }
    size_t Read(void *buffer, size_t size, Rml::FileHandle file) override {
        Reading *r = at(file);
        if (r == nullptr) {
            return 0;
        }
        size_t n = std::min(size, r->file->size - r->at);
        std::memcpy(buffer, r->file->data + r->at, n);
        r->at += n;
        return n;
    }
    bool Seek(Rml::FileHandle file, long offset, int origin) override {
        Reading *r = at(file);
        if (r == nullptr) {
            return false;
        }
        long base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? long(r->at) : long(r->file->size);
        long to = base + offset;
        if (to < 0 || to > long(r->file->size)) {
            return false;
        }
        r->at = size_t(to);
        return true;
    }
    size_t Tell(Rml::FileHandle file) override {
        Reading *r = at(file);
        return r != nullptr ? r->at : 0;
    }

private:
    struct Reading {
        const UiFile *file;
        size_t at;
    };
    Reading *at(Rml::FileHandle handle) {
        size_t i = size_t(handle);
        return i >= 1 && i <= reading_.size() && reading_[i - 1].file != nullptr ? &reading_[i - 1] : nullptr;
    }
    std::vector<Reading> reading_; // (a handle is its place plus one; the menu opens a couple of files, once)
};

class PointerEvents final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event &event) override;
};

// The input last used, for the prompts' keys or the pad's pictures
enum class Device { keyboard, pad };

// at most (less only on a window under 600 x 360 pixels). The dp is fitted to the picture as the other ports fit
// theirs: the window and a margin (600 x 360 dp) as large as fits, so 3 pixels at 1080 lines and 4 at 1440 on a wide
// picture, and the width's 600th on a 4:3 one (the window then centred with room above and below)
constexpr int window_dp_w = 576, window_dp_h = 336;
constexpr float fit_dp_w = 600.0f, fit_dp_h = 360.0f;
// The reading text's size (the rows, their lists and the help, menu_fonts.h's `text`) at Menu Size 100%: 25 pixels
// at 1440 lines (4 a dp), the size the owner chose in play; and a row's line at least, 12dp, so a one-line row's text
// sits centred in its 14dp row. Menu Size scales the text alone
constexpr float text_dp = 6.25f, text_line_dp = 12.0f;
constexpr uint64_t pointer_freed_ms = 100;
constexpr uint64_t pad_delay_ms = 350, pad_repeat_ms = 85;
// The clicks on the ZEPTAR name that show the Cheats section, as holyland's on its logo (port/ui/player_ui.cpp,
// LOGO_CLICKS_FOR_CHEATS...): five in a row, each within 1.5 s of the last, show it (or hide it again); each click
// lights the name up for a moment, the fifth for longer
constexpr int logo_clicks_for_cheats = 5;
constexpr uint64_t logo_click_gap_ms = 1500, logo_flash_ms = 250, logo_flash_done_ms = 700;

struct Menu {
    bool started = false;
    bool headless = false;
    bool open = false;
    SystemTies system;
    CarriedFiles files;
    ImGuiRenderer renderer;
    MenuFonts font; // (menu_fonts.h: the game's font and Cabin)
    std::unique_ptr<PlayerRows> rows;
    std::unique_ptr<MenuModel> model;
    // the first-start setup (setup.h), in this window in place of the sections while it shows
    std::unique_ptr<SetupFlow> setup;
    bool in_setup = false;
    bool body_setup = false; // the body's class "setup", as last set
    // the clicks on the name (logo_clicks_for_cheats): how many in a row, the last's time, its light
    int logo_count = 0;
    uint64_t logo_last_ms = 0, logo_flash_from_ms = 0, logo_flash_for_ms = 0;
    PointerEvents pointer;
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    // what each part was last given, so RmlUi lays out again only what changed
    std::string sections_rml, heading_rml, rows_rml, help_rml, status_rml, prompts_rml, version_rml, window_art;
    int window_w = 0, window_h = 0;
    bool no_help = false;
    float text_size = 0.0f; // the reading text's Menu Size (size_context)
    int mouse_x = -1, mouse_y = -1; // where the mouse last was (mouse_moved)
    uint64_t opened_ms = 0;
    int hover_row = -1; // a dimmed row under the pointer: its help shows (why it is dimmed)
    // a number's bar held by the mouse (MenuModel::dragging): the pointer's x at the bar's 0 and 1, as at the press
    float bar_x0 = 0.0f, bar_x1 = 1.0f;
    bool scroll_wanted = false; // the focus moved by a key: the focused row into view
    bool end_wanted = false;    // (show_end) the rows scrolled to their end
    Device device = Device::keyboard;
    int pad_held = -1; // a held direction (MenuInput), pressed again while held
    uint64_t pad_next_ms = 0;
    int stick_direction = -1;
    // the hint (show_hint), in the game's vblanks: shown from `from` (fading in) until `until` (fading out)
    bool hint_done = false;
    unsigned int hint_from = 0, hint_until = 0;
    std::string hint_rml;
};
Menu menu;

constexpr unsigned int vblanks_a_second = 60, hint_fade_vblanks = 15;

// the rows shown and their moving about: the setup's while it shows, else the sections'
ViewRows &view() {
    return menu.in_setup ? static_cast<ViewRows &>(*menu.setup) : *menu.rows;
}

MenuModel &model() {
    return menu.in_setup ? menu.setup->model() : *menu.model;
}

void end_setup();

// ---- Input -------------------------------------------------------------------------------------------------------
void log_focus();

// The game's own sound for the inputs since the last one played (the model's cue)
void play_cue() {
    switch (menu.in_setup ? menu.setup->take_cue() : menu.model->take_cue()) {
    case MenuCue::move:
        port_menu_sound(PORT_MENU_SOUND_MOVE);
        break;
    case MenuCue::confirm:
        port_menu_sound(PORT_MENU_SOUND_CONFIRM);
        break;
    case MenuCue::back:
        port_menu_sound(PORT_MENU_SOUND_BACK);
        break;
    case MenuCue::refused:
        port_menu_sound(PORT_MENU_SOUND_REFUSED);
        break;
    case MenuCue::none:
        break;
    }
}

void press(MenuInput input) {
    menu.hover_row = -1;
    if (menu.in_setup) {
        if (menu.setup->press(input) == SetupResult::done) {
            end_setup();
        }
    } else if (menu.model->press(input) == MenuResult::close) {
        close();
    }
    menu.scroll_wanted = true;
    menu.end_wanted = false;
    log_focus();
}

// where the focus is, after a press or a click (tests: --kbm-events)
void log_focus() {
    const MenuModel &m = model();
    int row = m.row();
    port_log("[menu] %s: %s, row %d (%s)%s%s\n", menu.in_setup ? "setup" : "player menu",
             view().section_id(m.section()), row, row >= 0 ? view().label(m.section(), row).c_str() : "none",
             m.list_open() ? ", its list open" : "", menu.open ? "" : ", closed");
}

// the cheat rows the sections show now (the tests: none until the name's five clicks)
void log_cheat_rows() {
    port_log("[menu] cheat rows shown: %s\n", menu.rows->cheat_rows_shown().c_str());
}

// A click on the name: the fifth in a row shows the Cheats section, or hides it (kept in settings.ini), as holyland's
// click_logo. Nothing is turned on: the section's rows are as they were.
void click_logo() {
    uint64_t now = SDL_GetTicks();
    menu.logo_count = menu.logo_count > 0 && now - menu.logo_last_ms <= logo_click_gap_ms ? menu.logo_count + 1 : 1;
    menu.logo_last_ms = now;
    menu.logo_flash_from_ms = now;
    port_log("[menu] name clicked (%d of %d)\n", menu.logo_count, logo_clicks_for_cheats);
    if (menu.logo_count < logo_clicks_for_cheats) {
        menu.logo_flash_for_ms = logo_flash_ms;
        port_menu_sound(PORT_MENU_SOUND_MOVE);
        return;
    }
    menu.logo_count = 0;
    menu.logo_flash_for_ms = logo_flash_done_ms;
    menu::menu_apply("cheats_shown", PlayerRows::cheats_shown() ? "0" : "1");
    port_menu_sound(PORT_MENU_SOUND_CONFIRM);
    int section = menu.model->section();
    menu.model->open_at(section < menu.rows->section_count() ? section : 0); // (on Cheats as it hides: the first)
    log_cheat_rows();
}

// The setup gone through (Finish, Skip, or Cancel): not shown again until PORT_SETUP_VERSION is raised. At the first
// start the menu closes and play goes on; run again from F1, the menu stays, on Display
void end_setup() {
    char version[16];
    std::snprintf(version, sizeof version, "%d", PORT_SETUP_VERSION);
    menu::menu_apply("setup_version", version);
    bool again = menu.setup->again();
    menu.in_setup = false;
    menu.hover_row = -1;
    char preset[32] = "";
    render_get_option("preset", preset, sizeof preset);
    port_log("[menu] setup done: setup_version %d, preset %s\n", PORT_SETUP_VERSION, preset);
    if (again) {
        menu.model->open_at(0);
        menu.scroll_wanted = true;
    } else {
        close();
    }
}

// The name's colour: its own orange, lit toward white by a click and fading back (holyland's light_logo)
void light_logo() {
    Rml::Element *name = menu.document->GetElementById("name");
    if (menu.logo_flash_for_ms == 0 || name == nullptr) {
        return;
    }
    uint64_t since = SDL_GetTicks() - menu.logo_flash_from_ms;
    if (since >= menu.logo_flash_for_ms) {
        menu.logo_flash_for_ms = 0;
        name->RemoveProperty("color"); // (back to the style sheet's)
        return;
    }
    float light = 1.0f - float(since) / float(menu.logo_flash_for_ms);
    light *= light; // (quick to fade, slow to settle)
    auto channel = [light](int own) { return int(float(own) + float(255 - own) * light + 0.5f); };
    char colour[32];
    std::snprintf(colour, sizeof colour, "rgb(%d,%d,%d)", channel(0xf8), channel(0x80), channel(0x00));
    name->SetProperty("color", colour);
}

// the number's bar (a <slider> with data-bar) the element is or is in, or nullptr
Rml::Element *bar_of(Rml::Element *element) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (element->HasAttribute("data-bar")) {
            return element;
        }
    }
    return nullptr;
}

// the pointer's x as a place on the held bar, 0 to 1 (beyond its ends: its ends)
float bar_fraction(float x) {
    float f = (x - menu.bar_x0) / (menu.bar_x1 - menu.bar_x0);
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

bool find_attribute(Rml::Element *element, const char *name, int &out) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (Rml::Variant *value = element->GetAttribute(name)) {
            out = value->Get<int>();
            return true;
        }
    }
    return false;
}

// the element is the sidebar's name, or in it
bool on_name(Rml::Element *element) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (element->GetId() == "name") {
            return true;
        }
    }
    return false;
}

void PointerEvents::ProcessEvent(Rml::Event &event) {
    Rml::Element *target = event.GetTargetElement();
    int value = 0, row = 0;
    menu.device = Device::keyboard; // (the mouse's prompts are the keyboard's)
    MenuModel &m = model();
    if (m.dragging()) {
        return; // (a held bar keeps the focus and takes the pointer until the release)
    }
    // (on the press, not the click: a page written again between press and release would lose the click)
    if (event.GetId() != Rml::EventId::Mousedown || event.GetParameter<int>("button", 0) != 0) {
        return;
    }
    if (Rml::Element *bar = bar_of(target); bar != nullptr && find_attribute(bar, "data-row", row)) {
        // the knob's centre runs from 6.5dp to 89.5dp of the bar (menu.rcss: knob x = bar + 4 + f * 83, 5dp wide)
        float dp = menu.context->GetDensityIndependentPixelRatio();
        menu.bar_x0 = bar->GetAbsoluteOffset(Rml::BoxArea::Border).x + 6.5f * dp;
        menu.bar_x1 = menu.bar_x0 + 83.0f * dp;
        m.press_number(row, bar_fraction(event.GetParameter<float>("mouse_x", 0.0f)));
    } else if (on_name(target)) {
        if (!menu.in_setup) {
            click_logo();
        }
        return;
    } else if (find_attribute(target, "data-section", value)) {
        menu.hover_row = -1;
        if (menu.in_setup) {
            menu.setup->click_page(value);
        } else {
            m.click_section(value);
        }
    } else if (find_attribute(target, "data-slot", value) && find_attribute(target, "data-row", row)) {
        m.click_slot(row, value);
    } else if (find_attribute(target, "data-choice", value)) {
        m.click_choice(value);
    } else if (find_attribute(target, "data-step", value) && find_attribute(target, "data-row", row)) {
        m.click_step(row, value);
    } else if (menu.in_setup) {
        // (a card, Next or Finish: the setup goes on, or is done)
        if (menu.setup->click_row(find_attribute(target, "data-row", value) ? value : -1) == SetupResult::done) {
            play_cue();
            end_setup();
        }
    } else if (find_attribute(target, "data-row", value)) {
        m.click_row(value);
    } else {
        m.click_row(-1); // outside the rows: closes an open list
    }
    log_focus();
}

// The mouse moved to x, y: the row under it has the focus. Not RmlUi's mouseover event, which also comes when the rows
// scroll or are written again under a pointer at rest: that would take the focus back from the keyboard or the pad
void mouse_moved(int x, int y) {
    bool moved = x != menu.mouse_x || y != menu.mouse_y;
    menu.mouse_x = x;
    menu.mouse_y = y;
    menu.context->ProcessMouseMove(x, y, 0);
    // (just after the menu opens, the motion is SDL's as it frees the pointer, not the player's)
    if (!moved || (!menu.headless && SDL_GetTicks() - menu.opened_ms < pointer_freed_ms)) {
        return;
    }
    menu.device = Device::keyboard; // (the mouse's prompts are the keyboard's)
    if (model().dragging()) {
        return; // (a held bar keeps the focus)
    }
    int row = 0;
    menu.hover_row = -1;
    if (find_attribute(menu.context->GetHoverElement(), "data-row", row)) {
        model().point_at_row(row);
        menu.hover_row = row;
    }
}

int key_input(SDL_Scancode key, SDL_Keymod modifiers) {
    switch (key) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_W:
        return int(MenuInput::up);
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_S:
        return int(MenuInput::down);
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_A:
        return int(MenuInput::left);
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_D:
        return int(MenuInput::right);
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_F:
        return int(MenuInput::confirm);
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE:
        return int(MenuInput::back);
    case SDL_SCANCODE_DELETE:
        return int(MenuInput::clear);
    case SDL_SCANCODE_E:
    case SDL_SCANCODE_PAGEDOWN:
        return int(MenuInput::next_section);
    case SDL_SCANCODE_Q:
    case SDL_SCANCODE_PAGEUP:
        return int(MenuInput::previous_section);
    case SDL_SCANCODE_TAB:
        return int(modifiers & SDL_KMOD_SHIFT ? MenuInput::previous_section : MenuInput::next_section);
    default:
        return -1;
    }
}

int pad_input(Uint8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return int(MenuInput::up);
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return int(MenuInput::down);
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return int(MenuInput::left);
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return int(MenuInput::right);
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return int(MenuInput::confirm);
    case SDL_GAMEPAD_BUTTON_EAST:
        return int(MenuInput::back);
    case SDL_GAMEPAD_BUTTON_WEST:
        return int(MenuInput::clear);
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return int(MenuInput::previous_section);
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return int(MenuInput::next_section);
    default:
        return -1;
    }
}

bool repeats(int input) {
    return input == int(MenuInput::up) || input == int(MenuInput::down) || input == int(MenuInput::left) ||
           input == int(MenuInput::right);
}

void pad_hold(int input) {
    menu.pad_held = repeats(input) ? input : -1;
    menu.pad_next_ms = SDL_GetTicks() + pad_delay_ms;
}

// the first controller's left stick past half way, as a direction (or -1)
int stick_direction() {
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    SDL_Gamepad *pad = ids != nullptr && count > 0 ? SDL_GetGamepadFromID(ids[0]) : nullptr;
    SDL_free(ids);
    if (pad == nullptr) {
        return -1;
    }
    const int half = 16384;
    int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    return y < -half ? int(MenuInput::up)
           : y > half ? int(MenuInput::down)
           : x < -half ? int(MenuInput::left)
           : x > half ? int(MenuInput::right)
                      : -1;
}

// each picture: a held direction (the d-pad's or the stick's) pressed again
void pad_repeat() {
    int stick = stick_direction();
    if (stick != menu.stick_direction) {
        menu.stick_direction = stick;
        if (stick >= 0) {
            menu.device = Device::pad;
            press(MenuInput(stick));
        }
        pad_hold(stick);
    }
    uint64_t now = SDL_GetTicks();
    if (menu.pad_held >= 0 && now >= menu.pad_next_ms && menu.open) {
        menu.pad_next_ms = now + pad_repeat_ms;
        press(MenuInput(menu.pad_held));
    }
    play_cue();
}

bool is_input(Uint32 type) {
    switch (type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return true;
    default:
        return false;
    }
}

// a right click on a binding's slot empties it; anywhere else it is Back
void right_click() {
    Rml::Element *over = menu.context->GetHoverElement();
    int slot = 0, row = 0;
    if (!menu.in_setup && find_attribute(over, "data-slot", slot) && find_attribute(over, "data-row", row)) {
        menu.model->click_slot(row, slot);
        menu.model->press(MenuInput::clear);
        return;
    }
    press(MenuInput::back);
}

// ---- The page, as RML --------------------------------------------------------------------------------------------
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

std::string attr(const char *name, int value) {
    return std::string(" ") + name + "=\"" + std::to_string(value) + "\"";
}

// A key, mouse button or controller button as its picture (key_caps.h); the binding's name as the settings file
// has it ("Return", "Mouse Left", "Pad a")
std::string key_rml(std::string_view name) {
    KeyCap cap = key_cap(name);
    if (cap.width <= 0) {
        return "";
    }
    char style[160];
    std::snprintf(style, sizeof style, "width: %ddp; height: %ddp; decorator: image(game-art:%s);", cap.width,
                  cap.height, cap.picture.c_str());
    std::string out = std::string("<kc style=\"") + style + "\">" + (cap.small_label ? "<t>" : "");
    escaped(out, cap.label);
    return out + (cap.small_label ? "</t>" : "") + "</kc>";
}

// the sections, or in the setup its pages (those not reached yet dim)
std::string sections_rml() {
    std::string out;
    const ViewRows &rows = view();
    for (int s = 0; s < rows.section_count(); s++) {
        bool lit = s == model().section();
        bool ahead = menu.in_setup && s > menu.setup->pages_reached();
        out += "<section" + attr("data-section", s) + (lit ? " class=\"lit\"" : ahead ? " class=\"ahead\"" : "") +
               "><lens/>";
        escaped(out, rows.section_title(s));
        out += "</section>";
    }
    return out;
}

void value_rml(std::string &out, const ViewRows &rows, int s, int r, const RowShape &shape, bool focused) {
    std::string arrow_left = "<arrow" + attr("data-row", r) + attr("data-step", -1) + ">&lt;</arrow>";
    std::string arrow_right = "<arrow" + attr("data-row", r) + attr("data-step", 1) + ">&gt;</arrow>";
    switch (shape.kind) {
    case RowKind::toggle:
        out += std::string("<opt") + (shape.current ? " class=\"taken\"" : "") + ">On</opt>";
        out += std::string("<opt") + (!shape.current ? " class=\"taken\"" : "") + ">Off</opt>";
        break;
    case RowKind::choice:
        if (focused) {
            out += arrow_left;
        }
        escaped(out, rows.value_text(s, r));
        if (focused) {
            out += arrow_right;
        }
        break;
    case RowKind::number: {
        char knob[96];
        std::snprintf(knob, sizeof knob, "<img class=\"knob\" src=\"game-art:knob\" style=\"left: %.1fdp;\"/>",
                      4.0f + rows.number_fraction(s, r) * 83.0f);
        out += focused ? arrow_left : "<arrow class=\"unlit\">&lt;</arrow>";
        out += "<slider" + attr("data-row", r) + attr("data-bar", 1) + "><img class=\"bar\" src=\"game-art:slider\"/>" +
               std::string(knob) + "</slider><number>";
        escaped(out, rows.value_text(s, r));
        out += "</number>";
        out += focused ? arrow_right : "<arrow class=\"unlit\">&gt;</arrow>";
        break;
    }
    case RowKind::binding:
        for (int slot = 0; slot < shape.choice_count; slot++) {
            std::string name = rows.slot_name(s, r, slot);
            bool listening = rows.listening(s, r, slot);
            out += "<slot" + attr("data-row", r) + attr("data-slot", slot) + " class=\"";
            out += slot == model().slot() ? "chosen " : "";
            out += listening ? "listening " : "";
            out += PlayerRows::slot_is_pad(slot) ? "pad " : "";
            out += rows.slot_shared(s, r, slot) ? "shared" : "";
            out += "\">";
            if (listening) {
                char wait[32];
                std::snprintf(wait, sizeof wait, "%s %d", PlayerRows::slot_is_pad(slot) ? "Button" : "Key",
                              (rows.listen_left_ms() + 999) / 1000);
                out += wait;
            } else if (name.empty()) {
                out += "-";
            } else {
                out += key_rml(name);
            }
            out += "</slot>";
        }
        break;
    case RowKind::action:
    case RowKind::heading:
    case RowKind::note:
        break;
    }
}

std::string rows_rml() {
    std::string out;
    const ViewRows &rows = view();
    const MenuModel &model = player_menu::model();
    int s = model.section();
    for (int r = 0; r < rows.row_count(s); r++) {
        RowShape shape = rows.shape(s, r);
        if (shape.kind == RowKind::heading || shape.kind == RowKind::note) {
            out += shape.kind == RowKind::heading ? (r == 0 ? "<heading class=\"first\">" : "<heading>") : "<note>";
            escaped(out, rows.label(s, r));
            out += shape.kind == RowKind::heading ? "</heading>" : "</note>";
            continue;
        }
        bool focused = r == model.row();
        out += "<row id=\"row-" + std::to_string(r) + "\"" + attr("data-row", r) + " class=\"";
        out += focused ? "focused " : "";
        out += shape.enabled ? "" : "dim ";
        out += shape.kind == RowKind::action ? "action " : "";
        out += shape.kind == RowKind::binding ? "binding " : "";
        out += rows.row_class(s, r);
        out += "\">";
        if (focused) {
            out += "<glow/>";
        }
        out += "<label>";
        escaped(out, rows.label(s, r));
        if (std::string detail = rows.row_detail(s, r); !detail.empty()) {
            out += "<detail>";
            escaped(out, detail);
            out += "</detail>";
        }
        out += "</label><value>";
        value_rml(out, rows, s, r, shape, focused);
        out += "</value></row>";
        if (focused && model.list_open()) {
            out += "<list>";
            for (int c = 0; c < shape.choice_count; c++) {
                out += "<choice" + attr("data-choice", c) + " class=\"";
                out += c == model.list_choice() ? "lit " : "";
                out += c == shape.current ? "taken" : "";
                out += "\">";
                if (c == model.list_choice()) {
                    out += "<lens/>";
                }
                escaped(out, rows.choice_label(s, r, c));
                out += "</choice>";
            }
            out += "</list>";
        }
    }
    return out;
}

// The help column: the row's label, its sentence, a note (why it is dimmed). The row under the pointer when it is
// a dimmed one (the cursor never stops there), else the focused row
std::string help_rml() {
    std::string out;
    const ViewRows &rows = view();
    int s = model().section(), r = model().row();
    if (menu.hover_row >= 0 && menu.hover_row < rows.row_count(s)) {
        RowShape hovered = rows.shape(s, menu.hover_row);
        if (!hovered.enabled && hovered.kind != RowKind::heading && hovered.kind != RowKind::note) {
            r = menu.hover_row;
        }
    }
    if (r < 0) {
        return out;
    }
    out += "<h>";
    escaped(out, rows.label(s, r));
    out += "</h><p>";
    escaped(out, rows.help(s, r));
    out += "</p>";
    std::string note = rows.help_note(s, r);
    if (!note.empty()) {
        out += "<n>";
        escaped(out, note);
        out += "</n>";
    }
    return out;
}

// a change that could not be saved, beside the page's title (a saved one says nothing, as in the other ports)
std::string status_rml() {
    std::string out;
    if (const char *status = menu::menu_status_now()) {
        bool good = std::strncmp(status, "Saved", 5) == 0 || std::strncmp(status, "Applied (", 9) == 0;
        if (!good) {
            out += "<status>";
            escaped(out, status);
            out += "</status>";
        }
    }
    return out;
}

// A prompt: the keyboard's keys (binding names, key_caps.h) or the controller's pictures (binding names too:
// "Pad a"), whichever was used last, then what they do
std::string prompt_rml(std::initializer_list<const char *> keys, std::initializer_list<const char *> pad,
                       const char *what) {
    std::string out = "<prompt>";
    for (const char *name : menu.device == Device::pad ? pad : keys) {
        out += key_rml(name);
    }
    return out + what + "</prompt>";
}

// The setup's keys: moving, changing, going on and back a page (citadel's setup_prompts_rml)
std::string setup_prompts_rml() {
    std::string out;
    const SetupFlow &setup = *menu.setup;
    if (setup.model().list_open()) {
        out += prompt_rml({"Up", "Down"}, {"Pad dpup"}, "CHOOSE");
        out += prompt_rml({"Return"}, {"Pad a"}, "PICK");
        out += prompt_rml({"Escape"}, {"Pad b"}, "CANCEL");
        return out;
    }
    int s = setup.page(), r = setup.model().row();
    RowShape shape = r >= 0 ? setup.shape(s, r) : RowShape{};
    out += prompt_rml({"Up", "Down"}, {"Pad dpup"}, "MOVE");
    if (shape.kind == RowKind::choice || shape.kind == RowKind::number || shape.kind == RowKind::toggle) {
        out += prompt_rml({"Left", "Right"}, {"Pad dpright"}, "CHANGE");
    } else {
        out += prompt_rml({"Return"}, {"Pad a"}, "CONFIRM");
    }
    if (s == 0) {
        if (setup.again()) {
            out += prompt_rml({"Escape"}, {"Pad b"}, "CANCEL");
        }
        return out;
    }
    out += prompt_rml({"Q", "E"}, {"Pad leftshoulder", "Pad rightshoulder"}, "PAGES");
    out += prompt_rml({"Escape"}, {"Pad b"}, "BACK");
    return out;
}

std::string prompts_rml() {
    if (menu.in_setup) {
        return setup_prompts_rml();
    }
    std::string out;
    const PlayerRows &rows = *menu.rows;
    int s = menu.model->section(), r = menu.model->row();
    if (int left = rows.listen_left_ms(); left > 0) {
        // waiting for a binding's press: what ends the wait
        bool pad_slot = PlayerRows::slot_is_pad(menu.model->slot());
        out += std::string("<prompt class=\"wait\">") + (pad_slot ? "PRESS A BUTTON" : "PRESS A KEY") + "</prompt>";
        out += "<prompt>" + key_rml("Delete") + "CLEAR</prompt>";
        out += "<prompt>" + key_rml("F1") + key_rml("Escape") + "CANCEL</prompt>";
        if (!pad_slot && menu.device == Device::pad) {
            out += "<prompt>" + key_rml("Pad b") + "CANCEL</prompt>";
        }
        return out;
    }
    if (menu.model->list_open()) {
        out += prompt_rml({"Up", "Down"}, {"Pad dpup"}, "CHOOSE");
        out += prompt_rml({"Return"}, {"Pad a"}, "PICK");
        out += prompt_rml({"Escape"}, {"Pad b"}, "CANCEL");
        return out;
    }
    RowShape shape = r >= 0 ? rows.shape(s, r) : RowShape{};
    out += prompt_rml({"Up", "Down"}, {"Pad dpup"}, "MOVE");
    if (shape.kind == RowKind::binding) {
        out += prompt_rml({"Return"}, {"Pad a"}, "CONFIRM");
        out += prompt_rml({"Delete"}, {"Pad x"}, "CLEAR");
    } else if (shape.kind == RowKind::choice || shape.kind == RowKind::number || shape.kind == RowKind::toggle) {
        out += prompt_rml({"Left", "Right"}, {"Pad dpright"}, "CHANGE");
        if (shape.kind == RowKind::choice) {
            out += prompt_rml({"Return"}, {"Pad a"}, "CONFIRM");
        }
    } else if (shape.kind == RowKind::action) {
        out += prompt_rml({"Return"}, {"Pad a"}, "CONFIRM");
    }
    out += prompt_rml({"Q", "E"}, {"Pad leftshoulder", "Pad rightshoulder"}, "SECTIONS");
    out += prompt_rml({"Escape"}, {"Pad b"}, "CLOSE");
    return out;
}

void set_part(const char *id, std::string &last, std::string now) {
    if (now == last) {
        return;
    }
    if (Rml::Element *part = menu.document->GetElementById(id)) {
        part->SetInnerRML(now);
    }
    last = std::move(now);
}

void write_page() {
    menu.rows->tick();
    model().rows_changed();
    if (menu.body_setup != menu.in_setup) {
        menu.document->SetClass("setup", menu.in_setup);
        menu.body_setup = menu.in_setup;
        if (Rml::Element *plate = menu.document->GetElementById("plate")) { // (SETUP for the setup, else OPTIONS)
            plate->SetAttribute("src", menu.in_setup ? "game-art:plate-setup" : "game-art:plate-options");
        }
    }
    light_logo();
    set_part("sections", menu.sections_rml, sections_rml());
    set_part("heading", menu.heading_rml, [] {
        std::string out;
        escaped(out, view().section_title(model().section()));
        return out;
    }());
    set_part("rows", menu.rows_rml, rows_rml());
    bool no_help = !view().has_help(model().section());
    if (no_help != menu.no_help) {
        menu.no_help = no_help;
        menu.document->SetClass("no-help", no_help);
    }
    set_part("help", menu.help_rml, no_help ? std::string() : help_rml());
    set_part("version", menu.version_rml, "ZEPTAR " ZEPTAR_STRING(ZEPTAR_BUILD));
    set_part("status", menu.status_rml, status_rml());
    set_part("prompts", menu.prompts_rml, prompts_rml());
}

// The focused row (and its open list) into view after a key moved it; not after the pointer did
void scroll_to_focus() {
    Rml::Element *rows = menu.document->GetElementById("rows");
    if (rows != nullptr && menu.end_wanted) {
        // (each picture until a key moves the focus: the page's height settles over a picture or two)
        menu.scroll_wanted = false;
        rows->SetScrollTop(rows->GetScrollHeight());
        return;
    }
    int row = model().row();
    if (!menu.scroll_wanted || row < 0) {
        return;
    }
    menu.scroll_wanted = false;
    if (Rml::Element *element = menu.document->GetElementById("row-" + std::to_string(row))) {
        Rml::ScrollIntoViewOptions nearest(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest);
        if (model().list_open()) {
            if (Rml::Element *list = element->GetNextSibling()) {
                list->ScrollIntoView(nearest);
            }
        }
        element->ScrollIntoView(nearest);
    }
}

// The window's size for a view of w x h dp, centred, and its frame at that size
void size_window(float w, float h) {
    // (in whole tiles, as the game's windows are)
    int ww = std::clamp(int(w) - 16, 208, window_dp_w) / 16 * 16;
    int wh = std::clamp(int(h) - 16, 160, window_dp_h) / 16 * 16;
    if (ww == menu.window_w && wh == menu.window_h) {
        return;
    }
    menu.window_w = ww;
    menu.window_h = wh;
    if (Rml::Element *window = menu.document->GetElementById("window")) {
        char style[160];
        std::snprintf(style, sizeof style, "width: %ddp; height: %ddp; left: 50%%; top: 50%%; margin-left: %ddp; "
                      "margin-top: %ddp;", ww, wh, -ww / 2, -wh / 2);
        window->SetAttribute("style", style);
    }
    if (Rml::Element *art = menu.document->GetElementById("window-art")) {
        art->SetAttribute("src", "game-art:window:" + std::to_string(ww) + "x" + std::to_string(wh));
    }
}

} // namespace

// ---- The menu's side (player_menu.h) ---------------------------------------------------------------------------
bool start(bool headless) {
    if (menu.started) {
        return true;
    }
    if (!GameFont::available()) {
        port_log("[menu] the disc's font cannot be read: no player menu\n");
        return false;
    }
    menu.headless = headless;
    Rml::SetSystemInterface(&menu.system);
    Rml::SetFileInterface(&menu.files);
    Rml::SetRenderInterface(&menu.renderer);
    Rml::SetFontEngineInterface(&menu.font);
    if (!Rml::Initialise()) {
        port_log("[menu] RmlUi did not start: no player menu\n");
        return false;
    }
    menu.context = Rml::CreateContext("menu", Rml::Vector2i(1280, 720));
    menu.document = menu.context != nullptr ? menu.context->LoadDocument("menu.rml") : nullptr;
    if (menu.document == nullptr) {
        port_log("[menu] the player menu's document did not load: no player menu\n");
        Rml::Shutdown();
        menu.context = nullptr;
        return false;
    }
    menu.document->AddEventListener(Rml::EventId::Mousedown, &menu.pointer);
    menu.rows = std::make_unique<PlayerRows>(headless);
    menu.model = std::make_unique<MenuModel>(*menu.rows);
    menu.model->open_at(0);
    menu.setup = std::make_unique<SetupFlow>(*menu.rows);
    menu.started = true;
    std::atexit(stop);
    return true;
}

void stop() {
    if (!menu.started) {
        return;
    }
    menu.started = false;
    menu.open = false;
    Rml::Shutdown();
    menu.context = nullptr;
    menu.document = nullptr;
    menu.setup.reset();
    menu.model.reset();
    menu.rows.reset();
}

void context_lost() {
    menu.renderer.context_lost();
}

void context_ready() {
    menu.renderer.context_ready();
}

bool started() {
    return menu.started;
}

bool is_open() {
    return menu.open;
}

bool open(const char *section_id) {
    if (!menu.started) {
        return false;
    }
    if (section_id != nullptr) {
        int section = menu.rows->section_of(section_id);
        if (section < 0) {
            return false;
        }
        if (section != menu.model->section() || !menu.open) {
            menu.model->open_at(section);
        }
    }
    if (!menu.open) {
        menu.open = true;
        menu.document->SetClass("closed", false);
        menu.document->Show();
        menu.scroll_wanted = true;
        menu.pad_held = -1;
        menu.hover_row = -1;
        menu.opened_ms = SDL_GetTicks();
        hint_done();
        if (!menu.in_setup) {
            log_cheat_rows();
        }
    }
    return true;
}

bool open_setup(bool again, const char *page) {
    if (!menu.started) {
        return false;
    }
    int at = page != nullptr ? SetupFlow::page_of(page) : 0;
    if (at < 0) {
        return false;
    }
    menu.setup->open(again ? SetupStart::again : SetupStart::first, render_settings_found() != 0,
                     menu.device == Device::pad);
    if (at > 0) {
        menu.setup->show_page(at);
    }
    menu.in_setup = true;
    menu.hover_row = -1;
    port_log("[menu] setup opens (%s, page %s, vblank %u)\n", again ? "run again from F1" : "the first start",
             menu.setup->section_id(at), port_vblank_count);
    return open(nullptr);
}

bool in_setup() {
    return menu.in_setup;
}

bool has_setup_page(const char *page) {
    return SetupFlow::page_of(page) >= 0;
}

const char *setup_page_ids() {
    return SetupFlow::page_ids();
}

void close() {
    if (!menu.open) {
        return;
    }
    if (menu.in_setup) {
        menu.in_setup = false; // (closed from outside, by a test's picture: not gone through, shown again next time)
        port_log("[menu] setup closed unfinished\n");
    }
    menu.open = false;
    menu.end_wanted = false;
    menu.model->release_number(); // (a held bar: its value kept)
    if (menu.model->list_open()) {
        menu.model->press(MenuInput::back);
        menu.model->take_cue(); // (closed by F1 or a shot: no sound for the list)
    }
    menu.document->Hide();
}

void show_hint(int seconds) {
    if (!menu.started || menu.hint_done || menu.open || seconds <= 0) {
        return;
    }
    if (hint_opacity() <= 0.0f) {
        menu.hint_from = port_vblank_count; // (fading in; one already showing stays)
    }
    menu.hint_until = port_vblank_count + unsigned(seconds) * vblanks_a_second;
    port_log("[menu] hint shown for %d s\n", seconds);
}

void note_device(bool pad) {
    menu.device = pad ? Device::pad : Device::keyboard;
}

void hint_done() {
    menu.hint_done = true;
    menu.hint_until = 0;
}

float hint_opacity() {
    unsigned int now = port_vblank_count;
    if (menu.hint_until == 0 || now >= menu.hint_until || now < menu.hint_from) {
        return 0.0f;
    }
    unsigned int shown = now - menu.hint_from, left = menu.hint_until - now;
    float in = shown >= hint_fade_vblanks ? 1.0f : float(shown) / float(hint_fade_vblanks);
    float out = left >= hint_fade_vblanks ? 1.0f : float(left) / float(hint_fade_vblanks);
    return std::min(in, out);
}

void show_end() {
    menu.end_wanted = true;
}

bool has_section(const char *section_id) {
    return player_section_exists(section_id);
}

const char *section_ids() {
    return player_section_ids();
}

bool event(const SDL_Event &e) {
    if (!menu.open) {
        return false;
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        int input = key_input(e.key.scancode, e.key.mod);
        if (input >= 0) {
            menu.device = Device::keyboard;
            press(MenuInput(input));
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        menu.device = Device::pad;
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
            if (menu.in_setup) {
                press(MenuInput::next_section); // (the setup's next page: it closes from its own pages only)
            } else {
                close();
            }
            break;
        }
        int input = pad_input(e.gbutton.button);
        if (input >= 0) {
            press(MenuInput(input));
            pad_hold(input);
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (pad_input(e.gbutton.button) == menu.pad_held) {
            menu.pad_held = -1;
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (model().dragging()) {
            model().drag_number(bar_fraction(e.motion.x)); // (wherever the pointer goes, until the release)
        }
        mouse_moved(int(e.motion.x), int(e.motion.y));
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: // (where the pointer is: the last move's, as RmlUi keeps it)
        if (e.button.button == SDL_BUTTON_RIGHT) {
            right_click();
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            menu.context->ProcessMouseButtonDown(0, 0);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (model().dragging()) {
                model().release_number(); // (anywhere: the value kept and saved once)
                log_focus();
            }
            menu.context->ProcessMouseButtonUp(0, 0);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        menu.hover_row = -1; // (another row is under the pointer now)
        menu.context->ProcessMouseWheel(Rml::Vector2f(0.0f, -e.wheel.y), 0);
        break;
    default:
        break;
    }
    play_cue();
    return is_input(e.type);
}

namespace {

// The reading text at Menu Size `size` (1 is 100%): the rows' and the help's font-size and line, which their
// TrueType text inherits (the game font's parts have their own sizes in menu.rcss)
void size_text(float size) {
    if (size == menu.text_size) {
        return;
    }
    menu.text_size = size;
    // (a row's line at least text_line_dp, so rows keep their height; the help's paragraphs closer, as holyland's
    // are)
    float px = text_dp * size;
    char style[96];
    if (Rml::Element *rows = menu.document->GetElementById("rows")) {
        std::snprintf(style, sizeof style, "font-size: %.2fdp; line-height: %.2fdp;", double(px),
                      double(std::max(text_line_dp, px * 1.6f)));
        rows->SetAttribute("style", style);
    }
    if (Rml::Element *help = menu.document->GetElementById("help")) {
        std::snprintf(style, sizeof style, "font-size: %.2fdp; line-height: %.2fdp;", double(px), double(px * 1.45f));
        help->SetAttribute("style", style);
    }
}

// The context sized for the picture: ImGui's own units (the window's points: HiDPI's framebuffer is larger), as the
// pointer's events give them; a dp of one game pixel at the menu's size
void size_context(int w, int h, float size) {
    ImVec2 view = ImGui::GetIO().DisplaySize;
    if (view.x <= 0.0f || view.y <= 0.0f) {
        view = ImVec2(float(w), float(h));
    }
    float ratio = std::max(1.0f, std::min(view.x / fit_dp_w, view.y / fit_dp_h));
    menu.context->SetDimensions(Rml::Vector2i(int(view.x), int(view.y)));
    menu.context->SetDensityIndependentPixelRatio(ratio);
    size_window(view.x / ratio, view.y / ratio);
    size_text(size > 0.1f ? size : 1.0f);
}

void render() {
    menu.renderer.begin_frame(ImGui::GetForegroundDrawList());
    menu.context->Render();
    menu.renderer.end_frame();
}

// Closed: only the hint, at its opacity
void draw_hint(float opacity) {
    Rml::Element *hint = menu.document->GetElementById("hint");
    if (hint == nullptr) {
        return;
    }
    set_part("hint", menu.hint_rml,
             menu.device == Device::pad
                 ? "<lens/>" + key_rml("Pad leftstick") + "<plus>+</plus>" + key_rml("Pad rightstick") +
                       "<what>OPTIONS</what>"
                 : "<lens/>" + key_rml("F1") + "<what>OPTIONS</what>");
    hint->SetClass("pad", menu.device == Device::pad);
    char value[16];
    std::snprintf(value, sizeof value, "%.3f", double(opacity));
    hint->SetProperty("opacity", value);
    menu.document->SetClass("closed", true);
    menu.document->Show();
    menu.context->Update();
    render();
    menu.document->Hide();
}

} // namespace

void draw(int w, int h, float size) {
    if (!menu.started || w <= 0 || h <= 0) {
        return;
    }
    if (!menu.open) {
        float hint = hint_opacity();
        if (hint > 0.0f) {
            size_context(w, h, size);
            draw_hint(hint);
        }
        return;
    }
    if (!menu.in_setup && take_setup_request()) {
        open_setup(true, nullptr); // (Display's Run Setup Again)
    }
    pad_repeat();
    if (!menu.open) {
        return; // (a held Back closed it)
    }
    size_context(w, h, size);
    write_page();
    menu.context->Update();
    scroll_to_focus();
    render();
}

} // namespace player_menu
