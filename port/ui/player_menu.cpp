// The player menu (port/ui/player_menu.h)
#include "player_menu.h"

#include <SDL3/SDL.h>

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "imgui.h"

#include "bound_key.h"
#include "flag_art.h"
#include "game_art.h"
#include "game_font.h"
#include "general_rows.h"
#include "guide.h"
#include "menu_fonts.h"
#include "key_caps.h"
#include "logo_art.h"
#include "menu_model.h"
#include "menu_rows.h"
#include "mod_page.h"
#include "player_rows.h"
#include "rml_imgui.h"
#include "save_screen.h"
#include "save_view.h"
#include "setup.h"
#include "setup_preview.h"
#include "guide_tab.h"
#include "text_fonts.h"
#include "ui_files.h"
#include "ui_text.h"

#include <port/mod_pages.h>
#include <port/controls.h>
#include <port/menu_sounds.h>
#include <port/presets.h>
#include <port/story.h>
#include <port/ui_text.h>
#include <port/update_notice.h>

// the build this is (CMakeLists.txt: git describe), for the sidebar's foot
#ifndef ZEPTAR_BUILD
#define ZEPTAR_BUILD unknown
#endif
#define ZEPTAR_STRING2(x) #x
#define ZEPTAR_STRING(x) ZEPTAR_STRING2(x)

#include <port/disc_release.h>

extern "C" {
int render_view_has_world(void); // (port/render/render.h: the setup's Lighting page)
void render_lighting_bypass(int on);
void render_window_to_screen(int win_w, int win_h, double x, double y, int screen_w, int screen_h, double *sx, double *sy);
void render_window_picture(int win_w, int win_h, double *left, double *top, double *width, double *height);
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
extern unsigned int port_vblank_count;
int render_settings_found(void);
int render_get_option(const char *key, char *out, int size);
int port_controls_lead_button(int button);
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

// The input last used: with Button Prompts on Auto, the prompts' keys or the pad's pictures (prompts_on_pad)
enum class Device { keyboard, pad };

// at most (less only on a window under 600 x 360 pixels). The dp is fitted to the picture as the other ports fit
// theirs: the window and a margin (600 x 360 dp) as large as fits, so 3 pixels at 1080 lines and 4 at 1440 on a wide
// picture, and the width's 600th on a 4:3 one (the window then higher, up to window_dp_h_most: more rows show)
constexpr int window_dp_w = 576, window_dp_h_most = 432;
constexpr int prompts_dp_h = 16; // the keys, under the window (inside it on the Lighting page's panel)
constexpr int panel_dp_w = 256; // the setup's Lighting page: a panel at the left, the game's view beside it
constexpr int box_dp_w = 336, box_dp_h = 160; // a page in a box (mod_page.h), at Menu Size 100%; it grows with it
constexpr float fit_dp_w = 600.0f, fit_dp_h = 360.0f;
// The reading text's size (the rows, their lists and the help) at Menu Size 100%: 30 pixels at 1440 lines (4 a dp),
// 15 at 720; on a smaller picture at least text_least_px pixels, up to text_most_grow times its size (longer texts then
// wrap). A row's line is text_line_dp at least, so a one-line row's text sits centred in its 15dp row. Menu Size
// scales this text; the sidebar's, the prompts' and the title's (side_dp...) with it, between around_least and around_most,
// as their room is fixed
constexpr float text_dp = 7.5f, text_line_dp = 13.0f, text_least_px = 13.0f, text_most_grow = 1.35f;
constexpr float text_floor_px = 10.0f;   // (at any Menu Size: smaller cannot be read)
constexpr float narrow_help_most = 1.3f; // (the Lighting panel's help has room for five lines)
constexpr float side_dp = 8.0f, prompt_dp = 7.0f, title_dp = 12.0f, around_least = 0.85f, around_most = 1.2f;
constexpr uint64_t pointer_freed_ms = 100;
constexpr uint64_t pad_delay_ms = 350, pad_repeat_ms = 85;
// The preview (PreviewWatch): the menu (its window and the shade behind it) fades to preview_opacity while a setting
// the picture shows is changed, over preview_out_ms, and back over preview_in_ms
constexpr float preview_opacity = 0.0f;
constexpr uint64_t preview_out_ms = 150, preview_in_ms = 120;
// the Guide's page: a key's scroll, in lines of its text
constexpr float guide_key_lines = 3.0f;
// The clicks on the Zeptar name that show the Cheats section, as holyland's on its logo (port/ui/player_ui.cpp,
// LOGO_CLICKS_FOR_CHEATS...): five in a row, each within 1.5 s of the last, show it (or hide it again); each click
// lights the name up for a moment, the fifth for longer
constexpr int logo_clicks_for_cheats = 5;
constexpr uint64_t logo_click_gap_ms = 1500, logo_flash_ms = 250, logo_flash_done_ms = 700;
constexpr float logo_dp_w = 84.0f; // (menu.rcss #logo)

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
    // the setup's Lighting page (update_lighting): what is behind it in the next picture, and the body's classes
    // "lighting" (1) and "lighting view" (2), as last set
    SetupView view = SetupView::none;
    bool was_lighting = false; // (update_lighting's last)
    int body_lighting = 0;
    // the Load and Save screens (save_screen.h), in this menu's place while the game waits in card_screen_run: drawn on the
    // HUD's canvas (draw_saves), the page below hidden
    std::unique_ptr<SaveScreen> saves;
    bool in_saves = false;
    SaveView saves_view;
    float wheel = 0.0f; // (the save screens) what the wheel turned and no row was moved for yet
    ModPage page; // a mod's page (mod_page.h), in this window while it shows
    bool in_page = false;
    bool body_page = false; // the body's classes for it, as last set
    // the clicks on the name (logo_clicks_for_cheats): how many in a row, the last's time, its light
    int logo_count = 0;
    uint64_t logo_last_ms = 0, logo_flash_from_ms = 0, logo_flash_for_ms = 0;
    std::string logo_source; // the picture it shows (show_logo)
    PointerEvents pointer;
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    // what each part was last given, so RmlUi lays out again only what changed
    std::string sections_rml, heading_rml, rows_rml, help_rml, status_rml, prompts_rml, version_rml;
    int window_w = 0, window_h = 0;
    bool narrow = false; // (size_window) the Lighting page's panel
    bool no_help = false;
    float text_size = 0.0f; // the reading text's size, over text_dp (size_text)
    bool text_narrow = false; // (size_text) as set for the Lighting page's panel
    int mouse_x = -1, mouse_y = -1; // where the mouse last was (mouse_moved)
    bool left_held = false; // RmlUi has the left button down (its release does not come here once the menu is closed)
    uint64_t opened_ms = 0;
    int hover_row = -1; // a dimmed row under the pointer: its help shows (why it is dimmed)
    // a number's bar held by the mouse (MenuModel::dragging): the pointer's x at the bar's 0 and 1, as at the press
    float bar_x0 = 0.0f, bar_x1 = 1.0f;
    bool scroll_wanted = false; // the focus moved by a key: the focused row into view
    // the Guide (guide.h): its body class as last set, and the topic its page shows (-1 none)
    bool body_guide = false;
    int guide_topic = -1;
    float guide_scroll_logged = -1.0f;
    bool end_wanted = false;    // (show_end) the rows scrolled to their end
    int scrolled_page = -1;     // the section the rows' scroll is of (scroll_to_focus)
    int top_row = -1;           // (an older section's id opened) the heading kept at the top until any input, or -1
    Device device = Device::keyboard;
    // (the save screens) keys and controller buttons held as a screen, its next page or a question showed: their
    // presses are ignored until they are let go, so the press that opened it does not also choose in it
    std::vector<SDL_Scancode> blocked_keys;
    uint32_t blocked_pad = 0;
    int pad_held = -1; // a held direction (MenuInput), pressed again while held
    uint64_t pad_next_ms = 0;
    int stick_direction = -1;
    // the hint (show_hint), in the game's vblanks: shown from `from` (fading in) until `until` (fading out)
    bool hint_done = false;
    Rml::ElementDocument *hint_document = nullptr; // (the context's; null: did not load)
    std::string hint_rml;                          // what it says now
    unsigned int hint_from = 0, hint_until = 0;
    // the preview (PreviewWatch): faded out; how much of the menu shows now (0..1), as last given to the page, and
    // when it last moved (0: from the next picture on); the presses so far (press), so a watch sees one
    bool previewing = false;
    float shown = 1.0f, shown_set = 1.0f;
    uint64_t shown_ms = 0;
    unsigned presses = 0;
    // an input aimed at the focused row's value (Left / Right, its arrows, its bar) since the watch began: one that
    // changed nothing (the value at its end) leaves the preview as it is
    bool value_aimed = false;
};
Menu menu;

constexpr unsigned int vblanks_a_second = 60, hint_fade_vblanks = 15;

// the rows shown and their moving about: the setup's while it shows, else the sections'
ViewRows &view() {
    return menu.in_page ? static_cast<ViewRows &>(menu.page) : menu.in_setup ? static_cast<ViewRows &>(*menu.setup) : *menu.rows;
}

MenuModel &model() {
    return menu.in_page ? menu.page.model() : menu.in_setup ? menu.setup->model() : *menu.model;
}

void end_setup();

bool on_lighting() {
    return menu.open && menu.in_setup && menu.setup->on_lighting();
}

// The setup's Lighting page: the view behind it. A game that shows its 3D world keeps its own picture (the setup run
// again in play); else (the first start, the title) the preview's scene. After each input, so that the first picture
// of the page has it, and each picture, for a preview that is ready since
void update_lighting() {
    bool lighting = on_lighting();
    SetupView view = SetupView::none;
    if (lighting && render_view_has_world()) {
        view = SetupView::shown;
    } else if (lighting) {
        preview_start();
        switch (menu.headless ? preview_wait() : preview_state()) {
        case PreviewState::ready:
            view = SetupView::shown;
            break;
        case PreviewState::loading:
            view = SetupView::loading;
            break;
        default:
            break;
        }
    }
    preview_show(lighting && view == SetupView::shown && !render_view_has_world());
    render_lighting_bypass(lighting && menu.setup->comparing());
    if (view != menu.view || lighting != menu.was_lighting) {
        menu.view = view;
        menu.was_lighting = lighting;
        if (lighting) {
            port_log("[menu] setup: lighting view %s\n", view == SetupView::loading  ? "loading"
                                                        : view == SetupView::none     ? "unavailable"
                                                        : render_view_has_world()     ? "the game's"
                                                                                      : "the preview");
        }
    }
    if (menu.setup != nullptr) {
        menu.setup->set_view(view);
    }
}

// The setup is over (or closed): the game's own picture, the preview let go of
void leave_lighting() {
    update_lighting();
    preview_stop();
}

// ---- Input -------------------------------------------------------------------------------------------------------
void log_focus();

// The game's own sound for the inputs since the last one played (the model's cue)
void play_cue() {
    switch (menu.in_saves ? menu.saves->take_cue() : menu.in_page ? menu.page.model().take_cue() : menu.in_setup ? menu.setup->take_cue() : menu.model->take_cue()) {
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

// The save screens (owner's report 12-13): a real controller's state is ahead of its event (SDL reads the device, then
// queues the event), so the title saw CROSS held and opened the slot picker, and then the same press's event reached
// the open picker as a new press and chose New slot. Every key and button that chooses, backs out or deletes and is
// held when a screen opens, or when a press changes its page or asks a question, is ignored until it is let go and
// pressed again; a key's auto-repeat never chooses. (Directions repeat as before.)
bool repeats(int input) {
    return input == int(MenuInput::up) || input == int(MenuInput::down) || input == int(MenuInput::left) ||
           input == int(MenuInput::right);
}

int key_input(SDL_Scancode key, SDL_Keymod modifiers);

bool acting_key(SDL_Scancode key) {
    int input = key_input(key, SDL_KMOD_NONE);
    return key == SDL_SCANCODE_R || (input >= 0 && !repeats(input));
}

const SDL_GamepadButton acting_buttons[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
                                            SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
                                            SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER};

void block_held() {
    menu.blocked_keys.clear();
    menu.blocked_pad = 0;
    const bool *keys = SDL_GetKeyboardState(nullptr);
    for (int k = 1; keys != nullptr && k < SDL_SCANCODE_COUNT; k++) {
        if (keys[k] && acting_key(SDL_Scancode(k))) {
            menu.blocked_keys.push_back(SDL_Scancode(k));
        }
    }
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (SDL_GamepadButton b : acting_buttons) {
        bool down = port_controls_lead_button(int(b)) != 0; // (--kbm-events' padlead)
        for (int i = 0; ids != nullptr && i < count && !down; i++) {
            SDL_Gamepad *pad = SDL_GetGamepadFromID(ids[i]);
            down = pad != nullptr && SDL_GetGamepadButton(pad, b);
        }
        if (down) {
            menu.blocked_pad |= 1u << unsigned(b);
        }
    }
    SDL_free(ids);
    if (!menu.blocked_keys.empty() || menu.blocked_pad != 0) {
        port_log("[menu] held as the screen changed: %d keys, buttons %#x (ignored until let go)\n",
                 int(menu.blocked_keys.size()), unsigned(menu.blocked_pad));
    }
}

// (the save screens) true when the event is a held key's or button's, to be ignored; a release lets it act again
bool blocked_event(const SDL_Event &e) {
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        bool acting = acting_key(e.key.scancode);
        bool held = std::find(menu.blocked_keys.begin(), menu.blocked_keys.end(), e.key.scancode) !=
                    menu.blocked_keys.end();
        // (the typing of a slot's name repeats as typing does)
        return held || (e.key.repeat && acting && !(menu.in_saves && menu.saves->renaming()));
    }
    case SDL_EVENT_KEY_UP:
        menu.blocked_keys.erase(std::remove(menu.blocked_keys.begin(), menu.blocked_keys.end(), e.key.scancode),
                                menu.blocked_keys.end());
        return false;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (e.gbutton.button < 32 && (menu.blocked_pad >> e.gbutton.button & 1u)) {
            port_log("[menu] a held button's press ignored (button %d)\n", int(e.gbutton.button));
            return true;
        }
        return false;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (e.gbutton.button < 32) {
            menu.blocked_pad &= ~(1u << e.gbutton.button);
        }
        return false;
    default:
        return false;
    }
}

bool guide_press(MenuInput input);

void aim_at_value(int row);

float guide_line_px();

// Up and Down on a mod's page: a choice, and past the first and the last its words scroll
void press_page(MenuInput input) {
    const int row = menu.page.model().row();
    const MenuResult result = menu.page.model().press(input);
    const bool scrolls = (input == MenuInput::up || input == MenuInput::down) && menu.page.model().row() == row;
    if (Rml::Element *rows = menu.document->GetElementById("rows"); scrolls && rows != nullptr) {
        rows->SetScrollTop(rows->GetScrollTop() + (input == MenuInput::up ? -1.0f : 1.0f) * guide_key_lines * guide_line_px());
    }
    menu.scroll_wanted = !scrolls;
    if (menu.page.done() || result == MenuResult::close) {
        close();
    }
}

void press(MenuInput input) {
    menu.presses++;
    if (input == MenuInput::left || input == MenuInput::right) {
        aim_at_value(-1);
    }
    menu.hover_row = -1;
    if (!menu.in_saves && !menu.in_setup && guide_press(input)) {
        log_focus();
        return;
    }
    if (menu.in_saves) {
        menu.saves->press(input);
        menu.scroll_wanted = true;
        log_focus();
        return;
    }
    if (menu.in_page) {
        press_page(input);
        log_focus();
        return;
    }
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
    if (menu.in_saves) {
        port_log("[menu] %s\n", menu.saves->describe().c_str());
        return;
    }
    const MenuModel &m = model();
    int row = m.row();
    port_log("[menu] %s: %s, row %d (%s)%s%s\n", menu.in_page ? "a mod's page" : menu.in_setup ? "setup" : "player menu",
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
    const std::string shown = menu.rows->section_id(menu.model->section());
    menu::menu_apply("cheats_shown", PlayerRows::cheats_shown() ? "0" : "1");
    port_menu_sound(PORT_MENU_SOUND_CONFIRM);
    menu.model->open_at(menu.rows->section_of(shown.c_str())); // (the same section; on Cheats as it hides: the first)
    log_cheat_rows();
}

// The setup gone through (Finish, Skip, or Cancel): not shown again until PORT_SETUP_VERSION is raised. At the first
// start the menu closes and play goes on; run again from F1, the menu stays, on General's Run Setup
void end_setup() {
    char version[16];
    std::snprintf(version, sizeof version, "%d", PORT_SETUP_VERSION);
    menu::menu_apply("setup_version", version);
    bool again = menu.setup->again();
    menu.in_setup = false;
    leave_lighting();
    menu.hover_row = -1;
    char preset[32] = "";
    render_get_option("preset", preset, sizeof preset);
    port_log("[menu] setup done: setup_version %d, preset %s\n", PORT_SETUP_VERSION, preset);
    if (again) {
        int section = 0, row = -1;
        if (menu.rows->find("general", "Run Setup", section, row)) {
            menu.model->open_at_slot(section, row, 0);
        }
        menu.scroll_wanted = true;
    } else {
        close();
    }
}

// The logo: with Rurufon once the game being played has her free. Made at the size it is drawn at, so the picture
// changes with the window too
void show_logo() {
    Rml::Element *logo = menu.document->GetElementById("logo");
    if (logo == nullptr) {
        return;
    }
    const float px_per_dp = menu.context->GetDensityIndependentPixelRatio() * ImGui::GetIO().DisplayFramebufferScale.x;
    const Logo which = st_story_rurufon_freed() ? Logo::with_rurufon : Logo::word;
    const int width_px = std::max(1, int(std::lround(logo_dp_w * px_per_dp)));
    std::string source = logo_source(which, width_px);
    if (source == menu.logo_source) {
        return;
    }
    port_log("[menu] player menu: logo %s, %d px\n", which == Logo::word ? "word" : "with Rurufon", width_px);
    logo->SetAttribute("src", source);
    menu.logo_source = std::move(source);
}

// The logo's colour: its own cream, lit toward white by a click and fading back (holyland's light_logo)
void light_logo() {
    Rml::Element *logo = menu.document->GetElementById("logo");
    if (menu.logo_flash_for_ms == 0 || logo == nullptr) {
        return;
    }
    uint64_t since = SDL_GetTicks() - menu.logo_flash_from_ms;
    if (since >= menu.logo_flash_for_ms) {
        menu.logo_flash_for_ms = 0;
        logo->RemoveProperty("image-color"); // (back to the style sheet's)
        return;
    }
    float light = 1.0f - float(since) / float(menu.logo_flash_for_ms);
    light *= light; // (quick to fade, slow to settle)
    auto channel = [light](int own) { return int(float(own) + float(255 - own) * light + 0.5f); };
    char colour[32];
    std::snprintf(colour, sizeof colour, "rgb(%d,%d,%d)", channel(0xf0), channel(0xf6), channel(0xf3));
    logo->SetProperty("image-color", colour);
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

// the element is the sidebar's name (the logo), or in it
bool on_name(Rml::Element *element) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (element->GetId() == "name") {
            return true;
        }
    }
    return false;
}

// (the Load and Save screens) what of them is at a point of the window
SaveSpot saves_spot(const SaveSheet &sheet, int x, int y) {
    const Rml::Vector2i window = menu.context->GetDimensions(); // (the pointer's units: size_context)
    double sx = -1.0, sy = -1.0;
    render_window_to_screen(window.x, window.y, x, y, 320, hud::rows, &sx, &sy);
    return save_spot_at(sheet, int(std::floor(sx)), int(std::floor(sy)));
}

void saves_pointed(int x, int y) {
    const SaveSpot spot = saves_spot(menu.saves->sheet(false), x, y);
    if (spot.kind == SaveSpot::Kind::row) {
        menu.saves->point_at_row(spot.index);
    } else if (spot.kind == SaveSpot::Kind::choice) {
        menu.saves->point_at_choice(spot.index);
    }
}

void saves_clicked(int x, int y) {
    // (the prompts as they are on the screen: the controller's buttons take another width)
    const SaveSheet sheet = menu.saves->sheet(prompts_on_pad());
    const SaveSpot spot = saves_spot(sheet, x, y);
    menu.device = Device::keyboard; // (the mouse's prompts are the keyboard's)
    switch (spot.kind) {
    case SaveSpot::Kind::nothing:
        return;
    case SaveSpot::Kind::row:
        menu.saves->click_row(spot.index);
        break;
    case SaveSpot::Kind::scroll_up:
        menu.saves->point_at_row(sheet.first - 1);
        break;
    case SaveSpot::Kind::scroll_down:
        menu.saves->point_at_row(sheet.first + SaveSheet::rows_shown);
        break;
    case SaveSpot::Kind::choice:
        menu.saves->click_choice(spot.index);
        break;
    case SaveSpot::Kind::prompt:
        menu.saves->click_action(sheet.prompts[size_t(spot.index)].action);
        break;
    }
    log_focus();
}

// The save screens' mouse: true when the event was one of its own. The wheel moves the focus a row a notch, as in the
// game's menus
bool saves_mouse(const SDL_Event &e) {
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: {
        const int x = int(e.motion.x), y = int(e.motion.y);
        const bool moved = x != menu.mouse_x || y != menu.mouse_y;
        menu.mouse_x = x;
        menu.mouse_y = y;
        // (just after the screen opens, the motion is SDL's as it frees the pointer, not the player's)
        if (moved && (menu.headless || SDL_GetTicks() - menu.opened_ms >= pointer_freed_ms)) {
            menu.device = Device::keyboard;
            saves_pointed(x, y);
        }
        return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e.button.button == SDL_BUTTON_LEFT) {
            saves_clicked(menu.mouse_x, menu.mouse_y);
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            press(MenuInput::back);
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        return !menu.left_held; // (one RmlUi has down since before the screen is let go of there)
    case SDL_EVENT_MOUSE_WHEEL:
        menu.wheel += e.wheel.y;
        for (; menu.wheel >= 1.0f; menu.wheel -= 1.0f) {
            menu.saves->press(MenuInput::up);
        }
        for (; menu.wheel <= -1.0f; menu.wheel += 1.0f) {
            menu.saves->press(MenuInput::down);
        }
        return true;
    default:
        return false;
    }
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
        aim_at_value(row);
        m.press_number(row, bar_fraction(event.GetParameter<float>("mouse_x", 0.0f)));
    } else if (on_name(target)) {
        if (!menu.in_setup && !menu.in_page) {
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
        aim_at_value(row);
        m.click_step(row, value);
    } else if (menu.in_setup) {
        // (a card, Next or Finish: the setup goes on, or is done)
        if (menu.setup->click_row(find_attribute(target, "data-row", value) ? value : -1) == SetupResult::done) {
            play_cue();
            end_setup();
        }
    } else if (find_attribute(target, "data-row", value)) {
        m.click_row(value);
        if (menu.in_page && menu.page.done()) {
            play_cue();
            close();
        }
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
    // (the row under the pointer before the move: the page laid out again since, as a list closed, under it)
    int rest_row = -1;
    bool on_rest_row = find_attribute(menu.context->GetHoverElement(), "data-row", rest_row);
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
    bool on_row = find_attribute(menu.context->GetHoverElement(), "data-row", row);
    if (menu.previewing && on_row && on_rest_row && row == rest_row) {
        // (faded out: a move within the row under the pointer keeps the focus on the row being changed, though the
        // pointer came onto it at rest, as a list closed by a click on its choice drew the rows up under it)
        return;
    }
    menu.hover_row = -1;
    if (on_row) {
        model().point_at_row(row);
        menu.hover_row = row;
    }
}

// the menu actions as this menu's own inputs (Key Bindings' Menus group)
const struct {
    int action;
    MenuInput input;
} bound_inputs[] = {
    {PORT_ACT_MENU_UP, MenuInput::up},       {PORT_ACT_MENU_DOWN, MenuInput::down},
    {PORT_ACT_MENU_LEFT, MenuInput::left},   {PORT_ACT_MENU_RIGHT, MenuInput::right},
    {PORT_ACT_CONFIRM, MenuInput::confirm},  {PORT_ACT_CANCEL, MenuInput::back},
    {PORT_ACT_PAGE_PREV, MenuInput::previous_section}, {PORT_ACT_PAGE_NEXT, MenuInput::next_section},
};

// a key: fixed for Enter, Escape, the arrows and Delete, then as bound for the menus, then what is left of the usual ones
int key_input(SDL_Scancode key, SDL_Keymod modifiers) {
    switch (key) {
    case SDL_SCANCODE_UP:
        return int(MenuInput::up);
    case SDL_SCANCODE_DOWN:
        return int(MenuInput::down);
    case SDL_SCANCODE_LEFT:
        return int(MenuInput::left);
    case SDL_SCANCODE_RIGHT:
        return int(MenuInput::right);
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        return int(MenuInput::confirm);
    case SDL_SCANCODE_ESCAPE:
        return int(MenuInput::back);
    case SDL_SCANCODE_DELETE:
        return int(MenuInput::clear);
    default:
        break;
    }
    for (const auto &b : bound_inputs) {
        if (port_controls_key_is(key, b.action)) {
            return int(b.input);
        }
    }
    switch (key) {
    case SDL_SCANCODE_SPACE:
        return int(MenuInput::confirm);
    case SDL_SCANCODE_BACKSPACE:
        return int(MenuInput::back);
    case SDL_SCANCODE_PAGEDOWN:
        return int(MenuInput::next_section);
    case SDL_SCANCODE_PAGEUP:
        return int(MenuInput::previous_section);
    case SDL_SCANCODE_TAB:
        return int(modifiers & SDL_KMOD_SHIFT ? MenuInput::previous_section : MenuInput::next_section);
    default:
        return -1;
    }
}

int pad_input(Uint8 button) {
    switch (port_controls_menu_button(button)) {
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
        break;
    }
    for (const auto &b : bound_inputs) {
        if (port_controls_button_is(button, b.action)) {
            return int(b.input);
        }
    }
    return -1;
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
    if (!menu.in_page && find_attribute(over, "data-slot", slot) && find_attribute(over, "data-row", row)) {
        model().click_slot(row, slot);
        model().press(MenuInput::clear);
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

// `english` in the menus' language (port/text/ui_text.h), as RML
void words(std::string &out, std::string_view english) {
    escaped(out, ui_text::shown(english));
}

// ... for an element that wraps its text
void wrapped_words(std::string &out, std::string_view english) {
    escaped(out, with_line_breaks(ui_text::shown(english)));
}

// the sections, or in the setup its pages (those not reached yet dim)
std::string sections_rml() {
    std::string out;
    const ViewRows &rows = view();
    for (int s = 0; s < rows.section_count(); s++) {
        bool lit = s == model().section();
        bool ahead = menu.in_setup && !menu.setup->page_open(s);
        // (Gameplay begins the settings of play, the Guide what is not a page of settings; Quit is apart from everything)
        const char *id = rows.section_id(s);
        const bool apart = !menu.in_setup && (std::strcmp(id, "gameplay") == 0 || std::strcmp(id, "guide") == 0 ||
                                              std::strcmp(id, "quit") == 0);
        out += "<section" + attr("data-section", s) + " class=\"" + (lit ? "lit " : ahead ? "ahead " : "") +
               (apart ? "apart" : "") + "\">";
        words(out, rows.section_title(s));
        out += "</section>";
    }
    return out;
}

// The flag before a choice's label, where it has one, at the height the style sheet draws it (menu.rcss, flag)
void flag_rml(std::string &out, const std::string &country) {
    constexpr float flag_em = 0.95f;
    if (country.empty()) {
        return;
    }
    const float px_per_dp = menu.context->GetDensityIndependentPixelRatio() * ImGui::GetIO().DisplayFramebufferScale.x;
    const float text_px = text_dp * std::max(menu.text_size, 0.5f) * px_per_dp;
    out += "<flag><img src=\"" + flag_source(country, std::max(1, int(std::lround(flag_em * text_px)))) + "\"/></flag>";
}

void value_rml(std::string &out, const ViewRows &rows, int s, int r, const RowShape &shape, bool focused) {
    // the focused row's arrows, `spent` where the value is at its end. The left one stands before the value's own
    // column (menu.rcss arrow.left), so the value does not move as the focus comes and goes
    auto arrows = [&](bool first, bool last) {
        if (!focused) {
            return std::string();
        }
        out += "<arrow" + attr("data-row", r) + attr("data-step", -1) + " class=\"left" + (first ? " spent" : "") +
               "\"><img src=\"game-art:arrow-left\"/></arrow>";
        return "<arrow" + attr("data-row", r) + attr("data-step", 1) + (last ? " class=\"spent\"" : "") +
               "><img src=\"game-art:arrow-right\"/></arrow>";
    };
    switch (shape.kind) {
    case RowKind::toggle: {
        std::string right = arrows(shape.current == 0, shape.current != 0);
        out += shape.current != 0 ? "" : "<off>";
        words(out, shape.current != 0 ? "On" : "Off");
        out += shape.current != 0 ? "" : "</off>";
        out += right;
        break;
    }
    case RowKind::choice: {
        std::string right = arrows(shape.current == 0, shape.current == shape.choice_count - 1);
        flag_rml(out, rows.choice_flag(s, r, shape.current));
        words(out, rows.value_text(s, r));
        out += right;
        break;
    }
    case RowKind::number: {
        const float at = rows.number_fraction(s, r);
        std::string right = arrows(at <= 0.0f, at >= 1.0f);
        char knob[96];
        std::snprintf(knob, sizeof knob, "<img class=\"knob\" src=\"game-art:knob\" style=\"left: %.1fdp;\"/>",
                      double(4.0f + at * 83.0f));
        out += "<slider" + attr("data-row", r) + attr("data-bar", 1) + "><img class=\"bar\" src=\"game-art:slider\"/>" +
               std::string(knob) + "</slider><number>";
        words(out, rows.value_text(s, r));
        out += "</number>";
        out += right;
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
                words(out, wait);
            } else if (name.empty()) {
                out += "-";
            } else {
                out += key_rml(name);
            }
            out += "</slot>";
        }
        break;
    case RowKind::action:
    case RowKind::topic:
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
            out += shape.kind == RowKind::note ? "<note"
                                               : r == 0 ? "<heading class=\"first\"" : "<heading";
            out += " id=\"row-" + std::to_string(r) + "\">";
            // (over a group of key bindings: the names of the slots' columns too)
            const bool columns = shape.kind == RowKind::heading && r + 1 < rows.row_count(s) &&
                                 rows.shape(s, r + 1).kind == RowKind::binding;
            out += columns ? "<group>" : "";
            wrapped_words(out, rows.label(s, r));
            if (columns) {
                out += "</group><cols><col>";
                words(out, "Keyboard and Mouse");
                out += "</col><col>";
                words(out, "Controller");
                out += "</col></cols>";
            }
            out += shape.kind == RowKind::heading ? "</heading>" : "</note>";
            continue;
        }
        bool focused = r == model.row();
        out += "<row id=\"row-" + std::to_string(r) + "\"" + attr("data-row", r) + " class=\"";
        out += focused ? "focused " : "";
        out += shape.enabled ? "" : "dim ";
        out += shape.kind == RowKind::action ? "action " : "";
        out += shape.kind == RowKind::binding ? "binding " : "";
        out += shape.kind == RowKind::topic ? "topic " : "";
        out += rows.row_class(s, r);
        out += "\">";
        if (focused) {
            out += "<glow/>";
        }
        out += "<label>";
        words(out, rows.label(s, r));
        if (std::string detail = rows.row_detail(s, r); !detail.empty()) {
            out += "<detail>";
            words(out, detail);
            out += "</detail>";
        }
        out += shape.kind == RowKind::number ? "</label><value class=\"number\">" : "</label><value>";
        value_rml(out, rows, s, r, shape, focused);
        out += "</value></row>";
        if (focused && model.list_open()) {
            out += "<list>";
            for (int c = 0; c < shape.choice_count; c++) {
                out += "<choice" + attr("data-choice", c) + " class=\"";
                out += c == model.list_choice() ? "lit " : "";
                out += c == shape.current ? "taken" : "";
                out += "\">";
                flag_rml(out, rows.choice_flag(s, r, c));
                words(out, rows.choice_label(s, r, c));
                out += "</choice>";
            }
            out += "</list>";
        }
    }
    return out;
}

// The page's head: its name in the game's carved title letters (in the menu's own font where they lack one: a mod's
// name)
std::string heading_rml() {
    const std::string_view title = view().section_title(model().section());
    const std::string_view name = title == "Key Bindings" ? "Bindings" : title; // (the game's titles have no K)
    // (another language's disc has its titles in its own letters)
    if (port_menu_language() == PORT_LANGUAGE_ENGLISH && port_disc_release()->language == PORT_LANGUAGE_ENGLISH && has_carved_letters(name)) {
        return "<img class=\"carved\" src=\"game-art:" + std::string(carved_prefix) + std::string(name) + "\"/>";
    }
    std::string out = "<plain>";
    words(out, port_menu_language() == PORT_LANGUAGE_ENGLISH ? name : title);
    return out + "</plain>";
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
    wrapped_words(out, rows.label(s, r));
    out += "</h><p>";
    wrapped_words(out, rows.help(s, r));
    out += "</p>";
    std::string note = rows.help_note(s, r);
    if (model().list_open() && r == model().row()) {
        if (std::string marked = rows.choice_note(s, r, model().list_choice()); !marked.empty()) {
            note = marked;
        }
    }
    if (!note.empty()) {
        out += "<n>";
        wrapped_words(out, note);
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
            words(out, status);
            out += "</status>";
        }
    }
    return out;
}

std::string prompt_of(const std::string &pictures, const char *what) {
    std::string out = "<prompt>" + pictures;
    words(out, what);
    return out + "</prompt>";
}

// A prompt: the keyboard's keys (binding names, key_caps.h) or the controller's pictures (binding names too:
// "Pad a"), whichever the prompts show now (prompts_on_pad), then what they do
std::string prompt_rml(std::initializer_list<const char *> keys, std::initializer_list<const char *> pad,
                       const char *what) {
    std::string pictures;
    for (const char *name : prompts_on_pad() ? pad : keys) {
        pictures += key_rml(name);
    }
    return prompt_of(pictures, what);
}

// while a binding's slot waits for its press: what ends the wait
std::string listen_prompts_rml() {
    const bool pad_slot = PlayerRows::slot_is_pad(model().slot());
    std::string out = "<prompt class=\"wait\">";
    words(out, pad_slot ? "Press a Button" : "Press a Key");
    out += "</prompt>" + prompt_of(key_rml("Delete"), "Clear") + prompt_of(key_rml("F1") + key_rml("Escape"), "Cancel");
    if (!pad_slot && prompts_on_pad()) {
        out += prompt_of(key_rml(port_controls_back_button()), "Cancel");
    }
    return out;
}

// The setup's keys: moving, changing, going on and back a page (citadel's setup_prompts_rml)
std::string setup_prompts_rml() {
    std::string out;
    const SetupFlow &setup = *menu.setup;
    if (setup.listen_left_ms() > 0) {
        return listen_prompts_rml();
    }
    if (setup.model().list_open()) {
        out += prompt_rml({"Up", "Down"}, {"Pad dpupdown"}, "Move");
        out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
        out += prompt_rml({"Escape"}, {port_controls_back_button()}, "Cancel");
        return out;
    }
    int s = setup.page(), r = setup.model().row();
    RowShape shape = r >= 0 ? setup.shape(s, r) : RowShape{};
    out += prompt_rml({"Up", "Down"}, {"Pad dpupdown"}, "Move");
    if (shape.kind == RowKind::choice || shape.kind == RowKind::number || shape.kind == RowKind::toggle) {
        out += prompt_rml({"Left", "Right"}, {"Pad dpleftright"}, "Change");
    } else {
        out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
    }
    if (shape.kind == RowKind::binding) {
        out += prompt_rml({"Delete"}, {"Pad x"}, "Clear");
    }
    if (setup.on_lighting()) {
        out += prompt_rml({menu_key(PORT_ACT_DETAILS, "Delete")}, {"Pad x"}, "Compare");
    }
    if (s == 0) {
        if (setup.pages_reached() > 0) { // (a card was picked before: on again without one)
            out += prompt_rml({menu_key(PORT_ACT_PAGE_NEXT, "PageDown")}, {"Pad rightshoulder"}, "Next");
        }
        if (setup.again()) {
            out += prompt_rml({"Escape"}, {port_controls_back_button()}, "Cancel");
        }
        return out;
    }
    if (!setup.on_lighting()) { // (no room in the panel; its keys work, and Next is there)
        out += prompt_rml({menu_key(PORT_ACT_PAGE_PREV, "PageUp"), menu_key(PORT_ACT_PAGE_NEXT, "PageDown")}, {"Pad leftshoulder", "Pad rightshoulder"}, "Pages");
    }
    out += prompt_rml({"Escape"}, {port_controls_back_button()}, "Back");
    return out;
}

void set_part(const char *id, std::string &last, std::string now);

// ---- The Guide (guide.h): its topics down the rows, the focused one's page in the help's place -------------------
// An action's keys or buttons as pictures, for the page's key tables: the binds the prompts show (the keys and mouse
// buttons, or the controller's), else the other's
std::string guide_key(int action) {
    std::string out;
    for (int pass = 0; pass < 2 && out.empty(); pass++) {
        bool pad = prompts_on_pad() != (pass == 1);
        int from = pad ? PORT_CONTROLS_KEY_BINDS : 0, to = pad ? PORT_CONTROLS_MAX_BINDS : PORT_CONTROLS_KEY_BINDS;
        for (int slot = from; slot < to; slot++) {
            const char *name = port_controls_binding(action, slot);
            if (name != nullptr && name[0] != 0) {
                out += key_rml(name);
            }
        }
    }
    return out;
}

Rml::Element *guide_page() {
    return menu.document != nullptr ? menu.document->GetElementById("help") : nullptr;
}

bool guide_shown() {
    return !menu.in_setup && !menu.in_saves && !menu.in_page && menu.rows != nullptr && menu.rows->is_guide(menu.model->section());
}

// the page's scroll, in pixels, kept within it; logged when a key moved it (the tests)
void guide_scroll_to(float top) {
    Rml::Element *page = guide_page();
    if (page == nullptr) {
        return;
    }
    float most = std::max(0.0f, page->GetScrollHeight() - page->GetClientHeight());
    top = std::clamp(top, 0.0f, most);
    page->SetScrollTop(top);
    if (std::fabs(top - menu.guide_scroll_logged) >= 1.0f) {
        menu.guide_scroll_logged = top;
        port_log("[menu] guide page %s scrolled to %.0f of %.0f\n", guide_topic_id(menu.guide_topic), double(top),
                 double(most));
    }
}

// one of the page's lines, in pixels (its text's line: size_text)
float guide_line_px() {
    float dp = menu.context != nullptr ? menu.context->GetDensityIndependentPixelRatio() : 1.0f;
    return text_dp * std::max(menu.text_size, 0.5f) * 1.45f * dp;
}

// Up and Down on the Guide: down the topic's page, and at its end on to the next topic; up it, and at its top to the one
// before. true: the page moved, the focus stays
bool guide_press(MenuInput input) {
    Rml::Element *page = guide_page();
    if ((input != MenuInput::up && input != MenuInput::down) || !guide_shown() || page == nullptr) {
        return false;
    }
    const float before = page->GetScrollTop();
    guide_scroll_to(before + (input == MenuInput::up ? -1.0f : 1.0f) * guide_key_lines * guide_line_px());
    return std::fabs(page->GetScrollTop() - before) >= 1.0f;
}

// the page of the focused topic into the help's place (body.guide: menu.rcss "The Guide"); a new topic's from its top
void write_guide_page() {
    int topic = view().guide_topic(model().section(), model().row());
    stats_guide_use_disc_names();
    set_part("help", menu.help_rml, rml_with_line_breaks(guide_topic_rml(topic, guide_key)));
    if (topic != menu.guide_topic) {
        menu.guide_topic = topic;
        menu.guide_scroll_logged = -1.0f;
        if (Rml::Element *page = guide_page()) {
            page->SetScrollTop(0.0f);
        }
    }
}

std::string prompts_rml() {
    if (menu.in_setup) {
        return setup_prompts_rml();
    }
    std::string out;
    if (menu.in_page) {
        out += prompt_rml({"Up", "Down"}, {"Pad dpupdown"}, "Move");
        out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
        out += prompt_rml({"Escape"}, {port_controls_back_button()}, "Close");
        return out;
    }
    const PlayerRows &rows = *menu.rows;
    int s = menu.model->section(), r = menu.model->row();
    if (rows.listen_left_ms() > 0) {
        return listen_prompts_rml();
    }
    if (menu.model->list_open()) {
        out += prompt_rml({"Up", "Down"}, {"Pad dpupdown"}, "Move");
        out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
        out += prompt_rml({"Escape"}, {port_controls_back_button()}, "Cancel");
        return out;
    }
    RowShape shape = r >= 0 ? rows.shape(s, r) : RowShape{};
    out += prompt_rml({"Up", "Down"}, {"Pad dpupdown"}, "Move");
    if (shape.kind == RowKind::binding) {
        out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
        out += prompt_rml({"Delete"}, {"Pad x"}, "Clear");
    } else if (shape.kind == RowKind::choice || shape.kind == RowKind::number || shape.kind == RowKind::toggle) {
        out += prompt_rml({"Left", "Right"}, {"Pad dpleftright"}, "Change");
        if (shape.kind == RowKind::choice) {
            out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
        }
    } else if (shape.kind == RowKind::action) {
        out += prompt_rml({"Return"}, {port_controls_confirm_button()}, "Confirm");
    }
    out += prompt_rml({menu_key(PORT_ACT_PAGE_PREV, "PageUp"), menu_key(PORT_ACT_PAGE_NEXT, "PageDown")}, {"Pad leftshoulder", "Pad rightshoulder"}, "Sections");
    out += prompt_rml({"Escape"}, {port_controls_back_button()}, "Close");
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

// The sidebar's foot: the build, and under it the newer release when one is known (port/include/port/update_notice.h)
std::string version_rml() {
    std::string out = "Zeptar " ZEPTAR_STRING(ZEPTAR_BUILD);
    const char *newer = port_update_newer();
    if (newer[0] != 0) {
        out += "<br/><span class=\"update-out\">";
        words(out, "Update: " + std::string(newer));
        out += "</span>";
    }
    return out;
}

// the prompts' pictures, logged when they change (the tests: each screen's prompts in the look in use): the
// controller's look (pad_glyphs.h pad_look_name), or "keys"
void log_prompts(const char *where, const std::string &kind) {
    static std::string last;
    std::string now = std::string(where) + " prompts: " + kind;
    if (now != last) {
        last = now;
        port_log("[menu] %s\n", now.c_str());
    }
}

std::string prompts_kind(const std::string &rml) {
    constexpr std::string_view pad = "game-art:pad:";
    const size_t at = rml.find(pad), from = at + pad.size();
    return at == std::string::npos ? "keys" : rml.substr(from, rml.find(':', from) - from);
}

void write_page() {
    pad_look_now(); // (the controller's pictures in the setting's look, before any prompt is written)
    menu.rows->tick();
    model().rows_changed();
    if (menu.body_page != menu.in_page) {
        menu.body_page = menu.in_page;
        menu.document->SetClass("no-side", menu.in_page);
        menu.document->SetClass("mod-page", menu.in_page);
        menu.document->SetClass("box", menu.in_page && menu.page.is_box());
    }
    if (menu.in_setup || std::strcmp(menu.rows->section_id(menu.model->section()), "quit") != 0) {
        quit_let_go();
    }
    if (menu.body_setup != menu.in_setup) {
        menu.document->SetClass("setup", menu.in_setup);
        menu.body_setup = menu.in_setup;
    }
    if (int body = !on_lighting() ? 0 : menu.view == SetupView::shown ? 2 : 1; body != menu.body_lighting) {
        menu.document->SetClass("lighting", body != 0);
        menu.document->SetClass("view", body == 2);
        menu.body_lighting = body;
    }
    show_logo();
    light_logo();
    set_part("sections", menu.sections_rml, sections_rml());
    set_part("heading", menu.heading_rml, heading_rml());
    set_part("rows", menu.rows_rml, rows_rml());
    bool guide = view().is_guide(model().section()) && !menu.in_setup;
    if (guide != menu.body_guide) {
        menu.body_guide = guide;
        menu.document->SetClass("guide", guide);
        menu.guide_topic = -1;
    }
    bool no_help = !guide && !view().has_help(model().section());
    if (no_help != menu.no_help) {
        menu.no_help = no_help;
        menu.document->SetClass("no-help", no_help);
    }
    if (guide) {
        write_guide_page();
    } else {
        set_part("help", menu.help_rml, no_help ? std::string() : help_rml());
    }
    set_part("version", menu.version_rml, version_rml());
    set_part("status", menu.status_rml, status_rml());
    set_part("prompts", menu.prompts_rml, prompts_rml());
    log_prompts(menu.in_setup ? "setup" : "menu", prompts_kind(menu.prompts_rml));
}

// The focused row (and its open list) into view after a key moved it; not after the pointer did. The first and the last
// row that can have the focus bring the page's top and end with them: the headings, notes and dimmed rows there, which
// no key reaches
void scroll_to_focus() {
    Rml::Element *rows = menu.document->GetElementById("rows");
    int page = menu.in_setup ? -3 - model().section() : model().section();
    if (rows != nullptr && page != menu.scrolled_page) {
        menu.scrolled_page = page;
        rows->SetScrollTop(0.0f); // (another section starts at its top, not where the last one was scrolled to)
    }
    if (menu.end_wanted && guide_shown()) {
        // (--ui-shot guide:end: the page at its end, the topics as they are)
        if (Rml::Element *page = guide_page()) {
            page->SetScrollTop(page->GetScrollHeight());
        }
        rows = nullptr;
    }
    if (rows != nullptr && menu.end_wanted) {
        // (each picture until a key moves the focus: the page's height settles over a picture or two)
        menu.scroll_wanted = false;
        rows->SetScrollTop(rows->GetScrollHeight());
        return;
    }
    if (menu.top_row >= 0 && !menu.in_setup) {
        // (an older section's id: the heading over its rows at the top, where the focus has not moved since)
        if (Rml::Element *heading = menu.document->GetElementById("row-" + std::to_string(menu.top_row))) {
            heading->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Start, Rml::ScrollAlignment::Nearest));
        }
        menu.scroll_wanted = false;
        return;
    }
    int row = model().row();
    if (!menu.scroll_wanted || row < 0) {
        return;
    }
    menu.scroll_wanted = false;
    if (rows != nullptr && !model().list_open()) {
        if (model().on_last_row()) {
            rows->SetScrollTop(rows->GetScrollHeight());
        }
        if (model().on_first_row()) {
            rows->SetScrollTop(0.0f);
        }
    }
    if (Rml::Element *element = menu.document->GetElementById("row-" + std::to_string(row))) {
        Rml::ScrollIntoViewOptions nearest(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest);
        Rml::Element *list = model().list_open() ? element->GetNextSibling() : nullptr;
        if (list != nullptr) {
            list->ScrollIntoView(nearest);
        }
        element->ScrollIntoView(nearest);
        if (Rml::Element *choice = list != nullptr ? list->GetChild(model().list_choice()) : nullptr) {
            choice->ScrollIntoView(nearest); // (a list longer than the rows' box: the choice before its row)
        }
    }
}

// The window's size for a view of w x h dp, centred (the Lighting page's panel at the left), and its frame at that size;
// text_size is Menu Size's
void size_window(float w, float h, float text_size) {
    const bool narrow = on_lighting(), box = menu.in_page && menu.page.is_box();
    const float grown = std::max(text_size, 1.0f);
    const int most_w = narrow ? panel_dp_w : box ? std::min(int(box_dp_w * grown), window_dp_w) : window_dp_w;
    const int most_h = box ? std::min(int(box_dp_h * grown), window_dp_h_most) : window_dp_h_most;
    int ww = std::clamp(int(w) - 16, 208, most_w) / 16 * 16;
    // (the keys stand under the window, the two together centred; the panel has them inside)
    const int below = narrow ? 0 : prompts_dp_h;
    int wh = std::clamp(int(h) - 16 - below, std::min(160, most_h), most_h) / 16 * 16;
    if (ww == menu.window_w && wh == menu.window_h && narrow == menu.narrow) {
        return;
    }
    menu.narrow = narrow;
    menu.window_w = ww;
    menu.window_h = wh;
    if (Rml::Element *window = menu.document->GetElementById("window")) {
        char style[160];
        std::snprintf(style, sizeof style, "width: %ddp; height: %ddp; left: %s; top: 50%%; margin-left: %ddp; "
                      "margin-top: %ddp;", ww, wh, narrow ? "0" : "50%", narrow ? 12 : -ww / 2, -(wh + below) / 2);
        window->SetAttribute("style", style);
    }
    if (Rml::Element *art = menu.document->GetElementById("frame")) {
        art->SetAttribute("src", "game-art:frame:" + std::to_string(ww) + "x" + std::to_string(wh));
    }
}

// ---- The preview -------------------------------------------------------------------------------------------------
// A setting the picture behind the menu shows (menu::PREVIEW: the display's, the graphics', the minimap's) changed by
// an input fades the menu out, so the change can be seen as it is made; the next press of a key, a button or the
// mouse that changes none of them brings the menu back, and so does a mouse move, but only one that moves the focus
// (another row, another choice in an open list), not one within the row. The setup and the save screens do not fade.
struct PreviewFocus {
    int section = -1, row = -1, list_choice = -1, hover_row = -1;
    bool operator==(const PreviewFocus &o) const {
        return section == o.section && row == o.row && list_choice == o.list_choice && hover_row == o.hover_row;
    }
};

bool can_preview() {
    return menu.open && !menu.in_setup && !menu.in_saves && !menu.in_page;
}

// an input aimed at a row's value (-1: the focused row's): noted when the row previews (PreviewWatch)
void aim_at_value(int row) {
    if (!can_preview()) {
        return;
    }
    int section = menu.model->section();
    if (row < 0) {
        row = menu.model->list_open() ? -1 : menu.model->row();
    }
    if (row >= 0 && menu.rows->previews(section, row)) {
        menu.value_aimed = true;
    }
}

PreviewFocus preview_focus() {
    if (!can_preview()) {
        return {};
    }
    const MenuModel &m = *menu.model;
    // (the pointer's row counts only when it is not the focus's: a dimmed row, whose help it shows)
    return {m.section(), m.row(), m.list_open() ? m.list_choice() : -1,
            menu.hover_row != m.row() ? menu.hover_row : -1};
}

// the values shown by the open section's rows that preview, one a line (a held bar's as it is held)
std::string preview_values() {
    std::string out;
    if (!can_preview()) {
        return out;
    }
    int section = menu.model->section();
    for (int row = 0; row < menu.rows->row_count(section); row++) {
        if (menu.rows->previews(section, row)) {
            out += menu.rows->value_text(section, row);
            out += '\n';
        }
    }
    return out;
}

void set_previewing(bool on) {
    if (on != menu.previewing) {
        menu.previewing = on;
        port_log("[menu] preview: %s\n", on ? "faded out" : "back");
    }
}

// Around an input: what it changed, once it is done
class PreviewWatch {
public:
    PreviewWatch() : focus_(preview_focus()), values_(preview_values()), presses_(menu.presses) {
        menu.value_aimed = false;
    }
    // pressed: the input was a press (a key, a button, a click or the wheel), not a move or a release
    void done(bool pressed) const {
        if (!can_preview()) {
            set_previewing(false);
            return;
        }
        PreviewFocus focus = preview_focus();
        if (focus.section == focus_.section && preview_values() != values_) {
            set_previewing(true);
        } else if (menu.value_aimed && focus == focus_) {
            // (Left at a value's start, Right at its end: nothing changed, the preview kept)
        } else if (focus.section == focus_.section && focus.row == focus_.row &&
                   (focus.list_choice >= 0 || focus_.list_choice >= 0)) {
            // (the row's list opened again, moved through, chosen from or closed: the same control, the preview kept,
            // the list shown with the row: show_menu)
        } else if (pressed || menu.presses != presses_ || !(focus == focus_)) {
            set_previewing(false);
        }
    }

private:
    PreviewFocus focus_;
    std::string values_;
    unsigned presses_;
};

bool is_press(Uint32 type) {
    return type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_MOUSE_BUTTON_DOWN || type == SDL_EVENT_MOUSE_WHEEL ||
           type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
}

// The spot (menu.rml #spot) over the focused row's place on the screen, and as much beyond it as its soft edges
// take: under the window, outside the rows' box, which would clip them (not under its open list, which has its own
// background). false: no row has the focus
constexpr float spot_left_dp = 16.0f, spot_right_dp = 40.0f, spot_y_dp = 8.0f;

bool place_spot(Rml::Element *spot) {
    int row = menu.model->row();
    Rml::Element *element = row >= 0 ? menu.document->GetElementById("row-" + std::to_string(row)) : nullptr;
    if (element == nullptr) {
        return false;
    }
    float dp = menu.context->GetDensityIndependentPixelRatio();
    Rml::Vector2f at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    Rml::Vector2f size = element->GetBox().GetSize(Rml::BoxArea::Border);
    char style[160];
    std::snprintf(style, sizeof style, "left: %.1fpx; top: %.1fpx; width: %.1fpx; height: %.1fpx;",
                  double(at.x - spot_left_dp * dp), double(at.y - spot_y_dp * dp),
                  double(size.x + (spot_left_dp + spot_right_dp) * dp), double(size.y + 2.0f * spot_y_dp * dp));
    spot->SetAttribute("style", style);
    return true;
}

// How much of the menu shows (1: all of it). Below 1, every part of it fades but the focused row, the control the
// player is changing: its outline gives way to the spot (place_spot: a soft backing and the outline again, game_art.cpp's
// spot-*), which comes up as the window goes. Given each picture while below 1 (the rows are written again as their
// values change, and may scroll); at 1 the style sheet's own again.
void show_menu(float shown) {
    menu.shown = shown;
    if (shown >= 1.0f && menu.shown_set >= 1.0f) {
        return;
    }
    menu.shown_set = shown;
    bool full = shown >= 1.0f;
    char opacity[16], spot_opacity[16];
    std::snprintf(opacity, sizeof opacity, "%.3f", double(shown));
    std::snprintf(spot_opacity, sizeof spot_opacity, "%.3f", double(1.0f - shown));
    auto fade = [&](Rml::Element *element, const char *property, const char *value) {
        if (element == nullptr) {
            return;
        }
        if (full) {
            element->RemoveProperty(property);
        } else {
            element->SetProperty(property, value);
        }
    };
    for (const char *id : {"shade", "stone", "main", "frame", "side", "top", "help", "prompts"}) {
        fade(menu.document->GetElementById(id), "opacity", opacity);
    }
    if (Rml::Element *rows = menu.document->GetElementById("rows")) {
        for (int i = 0; i < rows->GetNumChildren(); i++) {
            Rml::Element *child = rows->GetChild(i);
            if (child->GetTagName() == "list") {
                fade(child, "opacity", "1"); // (the focused row's open list: the control's too)
            } else if (!child->IsClassSet("focused")) {
                fade(child, "opacity", opacity);
            } else {
                Rml::ElementList glow;
                child->GetElementsByTagName(glow, "glow");
                for (Rml::Element *part : glow) {
                    fade(part, "opacity", opacity);
                }
            }
        }
    }
    if (Rml::Element *spot = menu.document->GetElementById("spot")) {
        fade(spot, "opacity", !full && place_spot(spot) ? spot_opacity : "0");
    }
    menu.document->SetClass("previewing", !full); // (the rows' scroll bar hidden)
}

// each picture: the menu's opacity a step nearer the preview's (faded out), or full
void fade_preview() {
    uint64_t now = SDL_GetTicks();
    float ms = menu.shown_ms != 0 ? float(now - menu.shown_ms) : 0.0f;
    menu.shown_ms = now;
    if (menu.headless) { // (the pictures come faster than real time: at once, so a picture of it repeats)
        show_menu(menu.previewing ? preview_opacity : 1.0f);
        return;
    }
    show_menu(menu.previewing ? std::max(preview_opacity, menu.shown - ms / float(preview_out_ms))
                              : std::min(1.0f, menu.shown + ms / float(preview_in_ms)));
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
    menu.hint_document = menu.context->LoadDocument("hint.rml");
    if (menu.hint_document == nullptr) {
        port_log("[menu] the hint's document did not load: no hint\n");
    }
    menu.document->AddEventListener(Rml::EventId::Mousedown, &menu.pointer);
    menu.rows = std::make_unique<PlayerRows>(headless);
    menu.model = std::make_unique<MenuModel>(*menu.rows);
    menu.model->open_at(0);
    menu.setup = std::make_unique<SetupFlow>(*menu.rows);
    menu.saves = std::make_unique<SaveScreen>();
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
    leave_lighting(); // (a hidden run still going ended)
    Rml::Shutdown();
    menu.context = nullptr;
    menu.document = nullptr;
    menu.hint_document = nullptr;
    menu.setup.reset();
    menu.saves.reset();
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
        int heading = menu.rows->heading_of(section, section_id);
        if (section != menu.model->section() || !menu.open || heading >= 0) {
            menu.model->open_at(section);
        }
        // (an older section's id: its first row that can be used, under its heading)
        for (int row = heading + 1; heading >= 0 && row < menu.rows->row_count(section); row++) {
            RowShape shape = menu.rows->shape(section, row);
            if (shape.enabled && shape.kind != RowKind::heading && shape.kind != RowKind::note) {
                menu.model->open_at_slot(section, row, 0);
                break;
            }
        }
        menu.top_row = heading;
    }
    if (!menu.open) {
        menu.open = true;
        if (!menu.in_saves) { // (they are drawn on the HUD's canvas)
            menu.document->SetClass("closed", false);
            menu.document->Show();
        }
        menu.scroll_wanted = true;
        menu.pad_held = -1;
        menu.hover_row = -1;
        menu.opened_ms = SDL_GetTicks();
        hint_done();
        general_rows_opened();
        if (!menu.in_setup && !menu.in_page) {
            log_cheat_rows();
        }
    }
    return true;
}

bool open_controller_bindings() {
    if (!open("bindings")) {
        return false;
    }
    int section = menu.model->section();
    for (int row = 0; row < menu.rows->row_count(section); row++) {
        if (menu.rows->shape(section, row).kind == RowKind::binding) {
            menu.model->open_at_slot(section, row, PORT_CONTROLS_KEY_BINDS); // (the first controller slot)
            break;
        }
    }
    menu.scroll_wanted = true;
    block_held(); // (the press that chose BUTTON does not also act here)
    port_log("[menu] the game's BUTTON entry: Key Bindings, row %d, controller slot (vblank %u)\n",
             menu.model->row(), port_vblank_count);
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
    if (!render_view_has_world()) {
        preview_start(); // (behind the first page, so that it is there by the Lighting page)
    }
    port_log("[menu] setup opens (%s, page %s, vblank %u)\n", again ? "run again from F1" : "the first start",
             menu.setup->section_id(at), port_vblank_count);
    return open(nullptr);
}

bool in_setup() {
    return menu.in_setup;
}

bool open_saves(int screen) {
    if (!menu.started) {
        return false;
    }
    if (menu.open && !menu.in_saves) {
        close(); // (the menu open over the game: the screen takes its place)
    }
    menu.in_setup = false;
    leave_lighting();
    menu.saves->open(screen);
    menu.in_saves = true;
    block_held(); // (the press that opened the screen does not also choose in it)
    menu.hover_row = -1;
    menu.wheel = 0.0f;
    port_log("[menu] the %s screen opens (vblank %u)\n",
             screen == PORT_SAVES_SCREEN_SAVE ? "Save" : screen == PORT_SAVES_SCREEN_NEW_GAME ? "New game" : "Load",
             port_vblank_count);
    return open(nullptr);
}

bool in_saves() {
    return menu.in_saves;
}

void draw_saves(hud::Canvas &canvas) {
    if (!menu.in_saves) {
        return;
    }
    const bool pad = prompts_on_pad();
    const PadLook look = pad_look_now(); // (the controller's pictures in the setting's look)
    log_prompts("saves", pad ? pad_look_name(look) : "keys");
    menu.saves_view.draw(canvas, menu.saves->sheet(pad), SDL_GetTicks());
}

bool open_mod_page() {
    if (!menu.started || port_mod_pages_first() == 0) {
        return false;
    }
    menu.page.open();
    menu.in_page = true;
    block_held(); // (the press that asked for the page does not also choose in it)
    if (Rml::Element *rows = menu.document->GetElementById("rows")) {
        rows->SetScrollTop(0.0f);
    }
    port_log("[menu] a mod's page opens: %s (vblank %u)\n", menu.page.section_title(0), port_vblank_count);
    const bool done = open(nullptr);
    menu.scroll_wanted = false; // (from its first words)
    return done;
}

bool in_mod_page() {
    return menu.in_page;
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
        leave_lighting();
        port_log("[menu] setup closed unfinished\n");
    }
    if (menu.in_saves) {
        menu.in_saves = false; // (the game took the screen's choice: port/platform/saves.c)
        port_log("[menu] the save screen closes (vblank %u)\n", port_vblank_count);
    }
    if (menu.in_page) {
        menu.in_page = false;
        port_mod_pages_answer(menu.page.number(), menu.page.answer());
        port_log("[menu] the mod's page closes: %d\n", menu.page.answer());
    }
    menu.open = false;
    menu.previewing = false; // (opened again in full)
    menu.shown_ms = 0;
    show_menu(1.0f);
    menu.end_wanted = false;
    menu.top_row = -1;
    quit_let_go();
    menu.model->release_number(); // (a held bar: its value kept)
    if (menu.model->list_open()) {
        menu.model->press(MenuInput::back);
        menu.model->take_cue(); // (closed by F1 or a shot: no sound for the list)
    }
    menu.document->Hide();
}

void show_hint(int seconds) {
    if (!menu.started || menu.hint_document == nullptr || menu.hint_done || menu.open || seconds <= 0) {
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

namespace {
PadSetting pad_setting_now() {
    char value[32] = "auto";
    render_get_option("pad_glyphs", value, sizeof value);
    return pad_setting_of(value).value_or(PadSetting::automatic);
}
} // namespace

bool prompts_on_pad() {
    return shows_pad(pad_setting_now(), menu.device == Device::pad);
}

// ---- The controller's pictures (pad_glyphs.h) -----------------------------------------------------------------------
namespace {
int last_pad_type = SDL_GAMEPAD_TYPE_UNKNOWN; // SDL's type of the controller pressed last (none known: unknown)
PadLook look_logged = PadLook::playstation;
bool look_was_logged = false;
} // namespace

void note_pad(unsigned int joystick_id) {
    SDL_GamepadType type = SDL_GetGamepadTypeForID(SDL_JoystickID(joystick_id));
    if (type != SDL_GAMEPAD_TYPE_UNKNOWN) {
        last_pad_type = type; // (a made-up press, --kbm-events', is from no controller: the last one's stays)
    }
}

PadLook pad_look_now() {
    PadSetting setting = pad_setting_now();
    int type = last_pad_type;
    if (type == SDL_GAMEPAD_TYPE_UNKNOWN) { // (none pressed yet: the first one connected)
        int count = 0;
        SDL_JoystickID *ids = SDL_GetGamepads(&count);
        if (ids != nullptr && count > 0) {
            type = SDL_GetGamepadTypeForID(ids[0]);
        }
        SDL_free(ids);
    }
    PadLook look = pad_look(setting, type);
    set_pad_look(look);
    if (!look_was_logged || look != look_logged) {
        look_was_logged = true;
        look_logged = look;
        port_log("[menu] button pictures: %s (pad_glyphs %s, controller type %d)\n", pad_look_name(look),
                 pad_setting_value(setting), type);
    }
    return look;
}

void hint_done() {
    menu.hint_done = true;
    menu.hint_until = 0;
    if (menu.hint_document != nullptr) {
        menu.hint_document->Hide(); // (the context is the menu's too)
    }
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

bool focus_row(const char *which) {
    if (!menu.open || menu.in_setup || menu.in_saves || which == nullptr || which[0] == 0) {
        return false;
    }
    int section = menu.model->section(), row = -1;
    if (menu.rows->is_guide(section)) {
        for (int r = 0; r < menu.rows->row_count(section); r++) {
            int topic = menu.rows->guide_topic(section, r);
            if (topic >= 0 && std::strcmp(guide_topic_id(topic), which) == 0) {
                row = r;
            }
        }
    }
    if (row < 0) {
        char *end = nullptr;
        long n = std::strtol(which, &end, 10);
        row = end != which && *end == 0 ? int(n) : -1;
    }
    if (row < 0 || row >= menu.rows->row_count(section)) {
        return false;
    }
    menu.model->open_at_slot(section, row, 0);
    menu.scroll_wanted = true;
    log_focus();
    return menu.model->row() == row;
}

bool has_section(const char *section_id) {
    return player_section_exists(section_id);
}

const char *section_now(const char *section_id) {
    return player_section_now(section_id);
}

const char *section_ids() {
    return player_section_ids();
}

bool event_now(const SDL_Event &e);

bool event_open(const SDL_Event &e);

bool event(const SDL_Event &e) {
    if (!menu.open) {
        return false;
    }
    if (is_input(e.type)) {
        menu.top_row = -1;
    }
    PreviewWatch watch;
    bool taken = event_open(e);
    if (menu.in_setup) {
        update_lighting();
    }
    watch.done(is_press(e.type));
    return taken;
}

bool event_open(const SDL_Event &e) {
    if (menu.in_page) {
        return blocked_event(e) || event_now(e);
    }
    if (!menu.in_saves) {
        return event_now(e);
    }
    if (blocked_event(e)) {
        return true;
    }
    int before = menu.saves->stage();
    bool taken = event_now(e);
    if (menu.in_saves && menu.saves->stage() != before) {
        block_held(); // (a new page or question: what is held now acts there only once pressed again)
    }
    return taken;
}

bool event_now(const SDL_Event &e) {
    if (menu.in_saves && menu.saves->key(e)) {
        menu.device = Device::keyboard;
        log_focus();
        play_cue();
        return true; // (R, and the typing of a slot's name)
    }
    if (menu.in_saves && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH) {
        menu.device = Device::pad;
        menu.saves->third_button();
        log_focus();
        play_cue();
        return true;
    }
    if (menu.in_saves && saves_mouse(e)) {
        play_cue();
        return true;
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        int input = key_input(e.key.scancode, e.key.mod);
        if (port_controls_key_is(e.key.scancode, PORT_ACT_DETAILS) && on_lighting() && !e.key.repeat) {
            input = int(MenuInput::clear); // (Compare)
        }
        if (e.key.repeat && input == int(MenuInput::confirm)) {
            break; // (a key held down confirms once)
        }
        if (input >= 0) {
            menu.device = Device::keyboard;
            press(MenuInput(input));
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        menu.device = Device::pad;
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_START && menu.in_saves) {
            // Start closes the game's menu, its Load screen too: out of a question, the saves, the slots. From a save point
            // or the title the screen closes only by a choice or Back
            if (port_controls_leave_menu(e.gbutton.button)) {
                for (int i = 0; i < 3; i++) {
                    press(MenuInput::back); // (nothing once the screen has its answer)
                }
            }
            break;
        }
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
            if (menu.left_held) {
                // (the menu closed under the last press, so its release never came here. A second press would put the
                // same elements in RmlUi's pressed list twice, and one of them that the page then drops would stay in
                // it, freed. Let go of off the page, which clicks nothing)
                menu.context->ProcessMouseLeave();
                menu.context->ProcessMouseButtonUp(0, 0);
                menu.context->ProcessMouseMove(menu.mouse_x, menu.mouse_y, 0);
            }
            menu.left_held = true;
            menu.context->ProcessMouseButtonDown(0, 0);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (model().dragging()) {
                model().release_number(); // (anywhere: the value kept and saved once)
                log_focus();
            }
            menu.left_held = false;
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

// The text at Menu Size `size` (1 is 100%), `ratio` pixels a dp: the font-size and line of the rows and the help, and
// of the sidebar and the prompts around them, which the style sheet's own sizes (em) go by
void size_text(float size, float ratio) {
    size = std::max(size, std::min(size * std::clamp(text_least_px / (text_dp * ratio), 1.0f, text_most_grow), 2.0f));
    size = std::max(size, text_floor_px / (text_dp * ratio));
    if (size == menu.text_size && menu.narrow == menu.text_narrow) {
        return;
    }
    menu.text_size = size;
    menu.text_narrow = menu.narrow;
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
        px = text_dp * (menu.narrow ? std::min(size, narrow_help_most) : size);
        std::snprintf(style, sizeof style, "font-size: %.2fdp; line-height: %.2fdp;", double(px), double(px * 1.45f));
        help->SetAttribute("style", style);
    }
    menu.document->SetClass("large", size > 1.4f); // (the values' column wider: menu.rcss)
    const struct {
        const char *id;
        float dp, most;
    } parts[] = {{"sections", side_dp, around_most}, {"prompts", prompt_dp, around_most}, {"heading", title_dp, 1.4f}};
    for (const auto &part : parts) {
        if (Rml::Element *element = menu.document->GetElementById(part.id)) {
            std::snprintf(style, sizeof style, "font-size: %.2fdp;",
                          double(part.dp * std::clamp(size, around_least, part.most)));
            element->SetAttribute("style", style);
        }
    }
}

// The context sized for the picture: ImGui's own units (the window's points: HiDPI's framebuffer is larger), as the
// pointer's events give them; a dp of one game pixel at the menu's size. Pixels a dp
float fit_context(int w, int h) {
    ImVec2 view = ImGui::GetIO().DisplaySize;
    if (view.x <= 0.0f || view.y <= 0.0f) {
        view = ImVec2(float(w), float(h));
    }
    float ratio = std::max(1.0f, std::min(view.x / fit_dp_w, view.y / fit_dp_h));
    menu.context->SetDimensions(Rml::Vector2i(int(view.x), int(view.y)));
    menu.context->SetDensityIndependentPixelRatio(ratio);
    return ratio;
}

// ... and the menu's window and text in it
void size_context(int w, int h, float size) {
    const float ratio = fit_context(w, h);
    const Rml::Vector2i view = menu.context->GetDimensions();
    const float text_size = size > 0.1f ? size : 1.0f;
    size_window(float(view.x) / ratio, float(view.y) / ratio, text_size);
    size_text(text_size, ratio);
}

void render() {
    menu.renderer.begin_frame(ImGui::GetForegroundDrawList());
    menu.context->Render();
    menu.renderer.end_frame();
}

} // namespace

void draw(int w, int h, float size) {
    if (!menu.started || !menu.open || w <= 0 || h <= 0) {
        return;
    }
    if (!menu.in_setup && !menu.in_saves && !menu.in_page && take_setup_request()) {
        open_setup(true, nullptr); // (General's Run Setup)
    }
    if (take_close_request()) {
        close(); // (Quick Save, Quick Load, Teleport)
        return;
    }
    {
        PreviewWatch watch;
        pad_repeat();
        watch.done(false);
    }
    if (!menu.open) {
        return; // (a held Back closed it)
    }
    size_context(w, h, size);
    if (menu.in_saves) {
        return; // (on the HUD's canvas: draw_saves)
    }
    write_page(); // (the view as the picture under it was drawn)
    if (menu.in_setup) {
        update_lighting();
    }
    menu.context->Update();
    fade_preview(); // (after the layout: the spot goes where the focused row is now)
    menu.context->Update();
    scroll_to_focus();
    render();
}

bool hint_shows() {
    return menu.started && !menu.open && hint_opacity() > 0.0f;
}

void draw_hint(int w, int h) {
    if (!hint_shows() || w <= 0 || h <= 0) {
        return;
    }
    Rml::Element *plate = menu.hint_document->GetElementById("hint");
    if (plate == nullptr) {
        return;
    }
    pad_look_now(); // (the controller's pictures in the setting's look, before they are written)
    const std::string keys =
        prompts_on_pad() ? key_rml("Pad leftstick") + "<plus>+</plus>" + key_rml("Pad rightstick") : key_rml("F1");
    log_prompts("hint", prompts_kind(keys));
    std::string what;
    words(what, "Settings");
    if (std::string rml = keys + "<what>" + what + "</what>"; rml != menu.hint_rml) {
        plate->SetInnerRML(rml);
        menu.hint_rml = std::move(rml);
    }
    char opacity[16];
    std::snprintf(opacity, sizeof opacity, "%.3f", double(hint_opacity()));
    plate->SetProperty("opacity", opacity);
    menu.hint_document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    fit_context(w, h);
    menu.context->Update();
    render();
}

} // namespace player_menu
