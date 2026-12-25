// The F1 menu (port/include/port/menu.h, docs/F1_MENU.md): Dear ImGui (third_party/imgui) with its SDL3 backend and
// the renderer backend of the window's GPU (menu_gpu.h: OpenGL 3 or Vulkan), drawn into the window after the game's
// picture (either renderer), on the host's stack.
//
// The settings tabs are tables of Rows (menu_rows.h): each row is a settings-file key, changed live through
// render_set_option and written into settings.ini at once. The Tools tab has the save states, the quick saves,
// the teleport, the pictures-a-second readout and the renderer's debug view. The Controls tab is
// menu_controls.cpp's. The Interface tab has the automap's settings; the automap itself (port/ui/automap_view.cpp,
// docs/AUTOMAP.md) is drawn in this menu's ImGui frame, under its windows, and its full map holds the input and the
// game as the menu does.
//
// F1, or a controller's L3 + R3, opens and closes it; Escape, Start, or B with nothing open in the menu close it.
// While it is open the game sees no input, the mouse cursor is shown, and the keyboard and the controller move
// through it (Dear ImGui's navigation: arrows / d-pad, Enter / A, Escape / B; Ctrl+Tab or L1 / R1 change tabs).
// By default the game holds still while it is open (menu_pause): platform_vblank keeps presenting pictures, with
// the menu, until it closes, so the game's 20 Hz ticks and its state never see the menu. A save state, quick
// save or teleport asked for in the menu lets the game run until it is taken.
#include <SDL3/SDL.h>

#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/stat.h>

#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"
#include "imgui_internal.h" // (the context's windowing keys)

#include "automap_view.h"
#include "map_style.h"
#include "status_view.h"
#include "menu_gpu.h"
#include "menu_rows.h"
#include "pad_glyph_fonts.h"
#include "player_menu.h"
#include "setup_preview.h"
#include "stats_view.h"
#include "versus_view.h"

#include <port/mod_pages.h>
#include <port/automap.h>
#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/menu.h>
#include <port/platform.h>
#include <port/quicksave.h>

extern "C" {
// (port/include/port/host.h and savestate.h are C only: _Noreturn) the save states' side the menu uses
int port_save_slot(void); // (port/platform/save_slots.h)
int port_saves_wants_menu(void); // (port/platform/saves.h)
int port_saves_waiting(void);
const char *port_state_message(void);
int port_state_pending(void);
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
extern unsigned int port_vblank_count;
#include <port/areas.h>
#include <port/overlays.h>
#include <port/controls.h>
// port/render/render.h's settings side (render.h itself is C only)
int render_set_option(const char *key, const char *value);
int render_get_option(const char *key, char *out, int size);
int render_settings_save(void);
const char *render_settings_file(void);
int render_setup_due(void);
int render_setup_forced(void);
void render_window_picture(int win_w, int win_h, double *left, double *top, double *width, double *height);
unsigned long render_pictures_presented(void);
int render_write_png(const char *path, const unsigned char *rgba, int w, int h);
}

namespace menu {

namespace {

// ---- State ------------------------------------------------------------------------------------------------------
SDL_Window *window;
const MenuGpu *gpu; // (set while ready)
bool ready;
bool headless;
bool pause_headless; // --menu-pause-headless: the menus hold the game headless too (tests of the pause)
ImVec2 stats_pointer(-FLT_MAX, -FLT_MAX); // headless: where --kbm-events last moved the pointer over the stats panels
bool is_open;
int tab_now;            // the tab shown
int tab_request = -1;   // a tab to select at the next frame (--ui-open, L1 / R1, Ctrl+Tab)
bool focus_request;     // the window takes the keyboard and controller focus at the next frame
bool popup_was_open;    // a combo was open at the last frame (its Escape / B closes it, not the menu)
unsigned int held_at_close; // the pad's buttons held when the menu closed: the game sees them once let go
bool cursor_was_shown, relative_was_on; // the mouse as it was before the menu opened
float style_scale;      // the scale the style was made with
const char *help_text;  // the help line: the row hovered or focused this frame
const char *help_shown; // the line shown (last frame's)
PortAutomapGame at_open; // where the player stood when the menu opened (the paused game's frame hook stops, and
                         // st_automap_read then says not in play): Copy Position's
char status[256];       // the last change: "Saved to ..." or why not
double status_until;

// ---- Pictures a second (every picture shown) ----------------------------------------------------------------------
const int FRAME_RING = 240;
float frame_ms[FRAME_RING];
int frame_next, frame_count;
Uint64 last_draw_ns;

// ---- --ui-open, --ui-shot, --ui-set -------------------------------------------------------------------------------
const char *open_tab_at_start;
// --ui-shot's two (a menu's page, the hint), --automap-shot's three
// (and --ui-shot saves...@V: the Load or Save screen once the game has opened it)
// (and --ui-shot game@V: the window's picture with no menu opened, the CRT filter's screenshots)
enum ShotKind : unsigned char { SHOT_MENU, SHOT_HINT, SHOT_MAP_FULL, SHOT_MAP_MINI, SHOT_MAP_TOWER, SHOT_SAVES, SHOT_GAME, SHOT_PAGE };
struct Shot {
    char tab[32];
    unsigned int vblank;
    ShotKind kind;
    bool end; // --ui-shot TAB:end@VBLANK: the tab scrolled to its end (the Interface tab's cheats)
    char row[24]; // --ui-shot TAB:ROW@VBLANK: the focus on that row (a number; on the Guide a topic's id), or ""
};
const int MAX_SHOTS = 16;
Shot shots[MAX_SHOTS];
int shot_count, shot_next;
bool shot_opened;   // shots[shot_next]'s menu (or map) is open
int shot_draws;     // pictures drawn since it opened
const int SHOT_SETTLE = 4; // pictures before it is written (the windows' sizes settle in two)
const char *shot_dir = ".";
struct Set {
    unsigned int vblank;
    char key[48], value[80];
};
const int MAX_SETS = 32;
Set sets[MAX_SETS];
int set_count, set_next;

const ImVec4 colour_title(0.95f, 0.8f, 0.45f, 1.0f);
const ImVec4 colour_dim(0.62f, 0.62f, 0.62f, 1.0f);
const ImVec4 colour_good(0.55f, 0.85f, 0.55f, 1.0f);
const ImVec4 colour_bad(0.95f, 0.45f, 0.4f, 1.0f);

double now_s() {
    return (double)SDL_GetTicksNS() / 1e9;
}

// a settings key's value, or "" (render_get_option)
const char *value_of(const char *key, char *buf, int size) {
    if (render_get_option(key, buf, size) != 0) {
        buf[0] = 0;
    }
    return buf;
}

int int_of(const char *key) {
    char buf[64];
    return std::atoi(value_of(key, buf, sizeof buf));
}

void set_status(const char *text) {
    std::snprintf(status, sizeof status, "%.*s", (int)sizeof status - 1, text);
    status_until = now_s() + 4.0;
}

// ---- The settings' tables: shared with the player menu (menu_tables.cpp) -------------------------------------------
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

int tab_count() {
    int count = 0;
    settings_tabs(&count);
    return count;
}

const Tab &tab_at(int i) {
    int count = 0;
    return settings_tabs(&count)[i];
}

int tab_index(const char *id) {
    for (int i = 0; i < tab_count(); i++) {
        if (std::strcmp(tab_at(i).id, id) == 0) {
            return i;
        }
    }
    return -1;
}

// --ui-open's and --ui-shot's names: a player menu section ("display"), else a developers' menu tab ("tools", or
// "dev-display" for the developers' tab of a name the player menu also has)
int dev_tab_of(const char *id) {
    return tab_index(player_menu::section_now(std::strncmp(id, "dev-", 4) == 0 ? id + 4 : id));
}

bool is_player_section(const char *id) {
    return std::strncmp(id, "dev-", 4) != 0 && player_menu::has_section(id);
}

// "setup" (its Welcome) or "setup-PAGE": the first-start setup's page, else nullptr
const char *setup_page_named(const char *id) {
    if (std::strcmp(id, "setup") == 0) {
        return "welcome";
    }
    return std::strncmp(id, "setup-", 6) == 0 && player_menu::has_setup_page(id + 6) ? id + 6 : nullptr;
}

// "saves", "saves-anything": a picture of the Load or Save screen the game opens (--ui-shot saves-load@V)
bool is_saves_shot(const char *id) {
    return std::strcmp(id, "saves") == 0 || std::strncmp(id, "saves-", 6) == 0;
}

bool known_tab(const char *id) {
    return is_player_section(id) || dev_tab_of(id) >= 0 || setup_page_named(id) != nullptr;
}

void unknown_tab(const char *option, const char *id) {
    std::fprintf(stderr, "%s: no menu page %s (the player menu's %s; the developers' menu's dev-TAB or tools; "
                 "setup or setup-PAGE: %s)\n", option, id, player_menu::section_ids(), player_menu::setup_page_ids());
    std::exit(1);
}


// ---- Looks ------------------------------------------------------------------------------------------------------
void load_font() {
    ImGuiIO &io = ImGui::GetIO();
    static const char *const candidates[] = {
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    };
    for (const char *path : candidates) {
        if (FILE *file = std::fopen(path, "rb")) {
            std::fclose(file);
            if (io.Fonts->AddFontFromFileTTF(path, 18.0f)) {
                player_menu::load_pad_glyph_fonts(); // (the automap's controller pictures, after the menu's font)
                map_style::load_fonts();             // (and its sentences')
                return;
            }
        }
    }
    io.Fonts->AddFontDefault();
    player_menu::load_pad_glyph_fonts();
    map_style::load_fonts();
}

// the display's scaling (150% is 1.5) times the menu's size setting; headless, the picture's height over 720
float wanted_scale(int h) {
    float scale = 1.0f;
    if (headless) {
        scale = h > 720 ? (float)h / 720.0f : 1.0f;
    } else if (window != nullptr) {
        float display = SDL_GetWindowDisplayScale(window);
        scale = display > 0.5f ? display : 1.0f;
    }
    return scale * (float)int_of("ui_scale") / 100.0f;
}

void apply_style(float scale) {
    ImGuiStyle &style = ImGui::GetStyle();
    style = ImGuiStyle();
    ImGui::StyleColorsDark();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.DisabledAlpha = 0.4f; // (a setting that cannot apply now is clearly greyed)
    style.Colors[ImGuiCol_WindowBg].w = 0.94f;
    style.ScaleAllSizes(scale);
    style.FontScaleMain = scale;
    style_scale = scale;
}

// ---- Opening and closing ------------------------------------------------------------------------------------------
// Either menu has the input while it is open: the game sees no buttons, the mouse is let go and its cursor shown
bool input_held;

void hold_input(bool hold) {
    if (hold == input_held) {
        return;
    }
    input_held = hold;
    if (hold) {
        player_menu::hint_done(); // (the player found a menu: no more hint this run)
        port_automap_set_full_open(0); // (a menu over the full map: the map closes)
        st_automap_read(&at_open);
        if (window != nullptr && !headless) {
            cursor_was_shown = SDL_CursorVisible();
            relative_was_on = SDL_GetWindowRelativeMouseMode(window);
            SDL_SetWindowRelativeMouseMode(window, false);
            SDL_ShowCursor();
        }
        port_log("[menu] open (vblank %u)\n", port_vblank_count);
    } else {
        held_at_close = 0; // (so platform_pad_buttons, through menu_pad_filter, gives what is held now)
        held_at_close = platform_pad_buttons(0);
        if (window != nullptr && !headless) {
            SDL_SetCursor(SDL_GetDefaultCursor());
            if (!cursor_was_shown) {
                SDL_HideCursor();
            }
            SDL_SetWindowRelativeMouseMode(window, relative_was_on);
        }
        port_log("[menu] closed (vblank %u)\n", port_vblank_count);
    }
}

// the input follows the menus: held while either is open (the player menu closes itself on Back)
void sync_input() {
    hold_input(is_open || player_menu::is_open());
}

// ---- The player menu's hint (player_menu::show_hint) ----------------------------------------------------------------
const int HINT_S = 8;            // at the start of play
const int HINT_AGAIN_S = 5;      // when a controller is connected
const unsigned HINT_AFTER = 40;  // main-loop frames into play first (two seconds: the area's first pictures settle)
bool hint_started;               // the start of play's hint was shown

// a player plays: not headless, not a test's synthetic input (the test pictures stay as they were)
bool hint_wanted() {
    return ready && !headless && !port_controls_synthetic() && player_menu::started();
}

void set_open(bool want);

// The first-start setup, as soon as the menu can draw (its art and font are read off the disc, not from the game):
// at the first vblank, over STR.EXE's boot logo, the game held still while it shows (menu_paused). holyland and
// citadel show theirs at the start of play in the hint's place; here the owner wants it before the intro, so the
// picture settings are chosen before the first picture. Due when the settings file has not been through it
// (setup_version), for a player (as the hint: never headless, under a test's input or pictures); --first-start
// shows it in any run (the setup's own tests)
bool setup_wanted() {
    if (!ready || !player_menu::started()) {
        return false;
    }
    if (render_setup_forced()) {
        return true;
    }
    return render_setup_due() && hint_wanted() && shot_count == 0 && open_tab_at_start == nullptr;
}

bool setup_checked;       // the launch's check for the setup made
bool setup_shown;         // and the setup shown then (the start of play's hint is not shown after it)

// each vblank until the menu has started: the setup, when due
void setup_at_launch() {
    if (setup_checked || !ready || !player_menu::started()) {
        return;
    }
    setup_checked = true;
    if (!setup_wanted()) {
        return;
    }
    if (SDL_HasGamepad()) {
        player_menu::note_device(true); // (the setup's Controls page starts on the controller)
    }
    set_open(false);
    player_menu::open_setup(false, nullptr);
    sync_input();
    setup_shown = true;
}

// each vblank: the hint once play has started (the area's frame hook running for a second)
void hint_at_start_of_play() {
    if (hint_started || port_frame_hook_calls < HINT_AFTER || port_vblank_count - port_frame_hook_vblank > 2) {
        return;
    }
    hint_started = true;
    if (setup_shown) {
        port_log("[menu] play started (vblank %u): no hint (the setup named the keys)\n", port_vblank_count);
    } else if (hint_wanted()) {
        if (SDL_HasGamepad()) {
            player_menu::note_device(true); // (a controller connected: its keys, as the other ports' hints)
        }
        player_menu::show_hint(HINT_S);
    } else {
        port_log("[menu] play started (vblank %u): no hint (headless, or synthetic input)\n", port_vblank_count);
    }
}

// the developers' menu (Shift+F1)
void set_open(bool want) {
    if (want == is_open || !ready || (want && player_menu::in_saves())) {
        return; // (not over the Load or Save screen: the game is inside it)
    }
    if (want) {
        player_menu::close();
    }
    is_open = want;
    ImGuiIO &io = ImGui::GetIO();
    if (is_open) {
        io.ClearInputKeys();
        io.ClearInputMouse();
        focus_request = true;
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    } else {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    }
    sync_input();
}

// the player menu (F1), on the section of that id (nullptr: where it was); false when it has no such section or did
// not start
bool set_player_open(bool want, const char *section = nullptr) {
    if (!ready || !player_menu::started()) {
        return false;
    }
    bool done = true;
    if (want) {
        set_open(false);
        done = player_menu::open(section);
    } else {
        player_menu::close();
    }
    sync_input();
    return done;
}

// F1, or L3 + R3: the player menu opens or closes (the developers' menu, if it is open, closes; it opens in the
// player menu's place when the player menu did not start). The first-start setup closes only from its own pages
void toggle_menus() {
    if (player_menu::in_setup() || player_menu::in_saves()) {
        return; // (the Load and Save screens close from their own Back: the game waits inside them)
    }
    if (is_open) {
        set_open(false);
    } else if (player_menu::started()) {
        set_player_open(!player_menu::is_open());
    } else {
        set_open(true);
    }
}

void close_menus() {
    set_open(false);
    set_player_open(false);
}

// opens the menu a --ui-open or --ui-shot names on its page (the player menu's when it has it and started)
void open_named(const char *id) {
    if (const char *page = setup_page_named(id)) {
        if (ready && player_menu::started()) {
            set_open(false);
            player_menu::open_setup(false, page);
            sync_input();
        }
        return;
    }
    if (is_player_section(id) && set_player_open(true, id)) {
        return;
    }
    tab_request = dev_tab_of(id);
    set_open(true);
}

bool is_input_event(Uint32 type) {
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

// ---- Rows -------------------------------------------------------------------------------------------------------
void row_help(const Row &row, const char *blocked) {
    static char text[640];
    if (!(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || ImGui::IsItemFocused())) {
        return;
    }
    std::snprintf(text, sizeof text, "%s%s%s%s", row.help, blocked != nullptr ? "\n" : "",
                  blocked != nullptr ? blocked : "",
                  (row.needs & NEEDS_RESTART) ? "\nRequires restart." : "");
    help_text = text;
}

void draw_row(const Row &row) {
    char value[96], id[64];
    const float label_w = ImGui::GetFontSize() * 13.0f;

    if (row.kind == RowKind::heading) {
        ImGui::PushStyleColor(ImGuiCol_Text, colour_title);
        ImGui::SeparatorText(row.label);
        ImGui::PopStyleColor();
        return;
    }
    if (row.kind == RowKind::note) {
        ImGui::PushStyleColor(ImGuiCol_Text, colour_dim);
        ImGui::TextWrapped("%s", row.label);
        ImGui::PopStyleColor();
        return;
    }
    const char *blocked = row_blocked(row, headless);
    value_of(row.key, value, sizeof value);
    std::snprintf(id, sizeof id, "##%s", row.key);

    ImGui::AlignTextToFramePadding();
    if (blocked != nullptr) {
        ImGui::TextColored(colour_dim, "%s", row.label);
    } else {
        ImGui::TextUnformatted(row.label);
    }
    ImGui::SameLine(label_w);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::BeginDisabled(blocked != nullptr);
    switch (row.kind) {
    case RowKind::toggle: {
        bool on = std::atoi(value) != 0;
        if (ImGui::Checkbox(id, &on)) {
            menu_apply(row.key, on ? "1" : "0");
        }
        ImGui::SameLine();
        ImGui::TextColored(colour_dim, "%s", on ? "On" : "Off");
        break;
    }
    case RowKind::choice: {
        int current = -1;
        for (int i = 0; i < row.choice_count; i++) {
            if (std::strcmp(row.choices[i].value, value) == 0) {
                current = i;
            }
        }
        char custom[128];
        std::snprintf(custom, sizeof custom, "%s (from the settings file)", value);
        if (ImGui::BeginCombo(id, current >= 0 ? row.choices[current].label : custom)) {
            for (int i = 0; i < row.choice_count; i++) {
                bool selected = i == current;
                if (ImGui::Selectable(row.choices[i].label, selected) && !selected) {
                    menu_apply(row.key, row.choices[i].value);
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        break;
    }
    case RowKind::slider: {
        int v = std::atoi(value);
        // saved when let go, not at every step; a live row also applies at every step
        static int dragging_value;
        static const char *dragging_key;
        if (dragging_key == row.key) {
            v = dragging_value;
        }
        if (ImGui::SliderInt(id, &v, row.min, row.max, row.format, ImGuiSliderFlags_AlwaysClamp)) {
            v = row.min + (v - row.min + row.step / 2) / row.step * row.step;
            dragging_key = row.key;
            dragging_value = v;
            if (row.live) {
                char text[16];
                std::snprintf(text, sizeof text, "%d", v);
                render_set_option(row.key, text);
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit() || (dragging_key == row.key && !ImGui::IsItemActive())) {
            if (dragging_key == row.key) {
                char text[16];
                std::snprintf(text, sizeof text, "%d", dragging_value);
                dragging_key = nullptr;
                menu_apply(row.key, text);
            }
        }
        break;
    }
    case RowKind::heading:
    case RowKind::note:
        break;
    }
    ImGui::EndDisabled();
    row_help(row, blocked);
}

// ---- The Tools tab ------------------------------------------------------------------------------------------------
void file_time(const char *path, char *out, int size) {
    struct stat st;
    if (stat(path, &st) != 0) {
        std::snprintf(out, (size_t)size, "empty");
        return;
    }
    time_t t = st.st_mtime;
    struct tm *tm = std::localtime(&t);
    if (tm == nullptr || std::strftime(out, (size_t)size, "%Y-%m-%d %H:%M:%S", tm) == 0) {
        std::snprintf(out, (size_t)size, "saved");
    }
}

void tool_button(const char *label, const char *help, bool *pressed) {
    *pressed = ImGui::Button(label, ImVec2(ImGui::GetFontSize() * 9.5f, 0.0f));
    if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) {
        help_text = help;
    }
}

void heading(const char *text) {
    ImGui::PushStyleColor(ImGuiCol_Text, colour_title);
    ImGui::SeparatorText(text);
    ImGui::PopStyleColor();
}

void states_section() {
    char path[1024], when_quick[64];
    bool pressed;

    heading("Saves");
    // (the save slot is chosen with --save-slot until the slot screens exist: docs/SAVE_STATES.md, "Save slots")
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Slot %d", port_save_slot());
    ImGui::SameLine(ImGui::GetFontSize() * 13.0f);
    if (port_quick_newest(path, sizeof path)) {
        file_time(path, when_quick, sizeof when_quick);
    } else {
        std::snprintf(when_quick, sizeof when_quick, "empty");
    }
    ImGui::TextColored(colour_dim, "newest quick save: %s", when_quick);

    // (one save, as F2: into the slot's ring of three; one load, as F4: its newest. docs/SAVE_STATES.md)
    tool_button("Save (F2)", "Saves where you stand (the slot keeps the last three). Taken in play.", &pressed);
    if (pressed) {
        port_quick_request_save();
    }
    ImGui::SameLine();
    tool_button("Load (F4)", "Loads the slot's newest save and closes the menu.", &pressed);
    if (pressed) {
        port_quick_request_load();
        set_open(false);
    }
}

// ---- The teleport's exact places: copied to and pasted from the clipboard ----------------------------------------
// One line, its numbers first and the area's name last for whoever reads it:
//   area 13 pos 251904 266240 258048 heading 3072  # Human Graveyard (load: Shift+F1 > Tools > Paste Position)
// pos is viewer.position (4096 a cell, y grows downward: the eye), heading viewer.view_rot.vy (4096 a turn).
// Anything after '#' is ignored when pasted.
void format_position(const PortAutomapGame &g, char *out, size_t size) {
    std::snprintf(out, size, "area %d pos %d %d %d heading %d  # %s (load: Shift+F1 > Tools > Paste Position)", g.area,
                  g.position[0], g.position[1], g.position[2], g.heading & 0xfff, automap_area_name(g.area));
}

// The clipboard served from a buffer of our own that is never freed. SDL_SetClipboardText's own copy is freed when the
// clipboard is taken over or cancelled (on Wayland: a clipboard manager, a later copy), and SDL can still be asked for
// it after that: a paste then got freed heap bytes. Headless (no video) ImGui's own clipboard.
char clipboard_text[256];

const void *SDLCALL clipboard_data(void *, const char *, size_t *size) {
    *size = std::strlen(clipboard_text);
    return clipboard_text;
}

void copy_to_clipboard(const char *text) {
    static const char *mime_types[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "TEXT", "STRING"};
    std::snprintf(clipboard_text, sizeof clipboard_text, "%s", text);
    if (headless || !SDL_SetClipboardData(clipboard_data, nullptr, nullptr, mime_types, COUNT(mime_types))) {
        ImGui::SetClipboardText(text);
    }
}

bool parse_position(const char *text, int *area, int position[3], int *heading) {
    char line[256];
    std::snprintf(line, sizeof line, "%s", text);
    if (char *hash = std::strchr(line, '#')) {
        *hash = 0;
    }
    const char *a = std::strstr(line, "area");
    const char *p = std::strstr(line, "pos");
    const char *h = std::strstr(line, "heading");
    return a != nullptr && p != nullptr && h != nullptr && std::sscanf(a, "area %d", area) == 1 &&
           std::sscanf(p, "pos %d %d %d", &position[0], &position[1], &position[2]) == 3 &&
           std::sscanf(h, "heading %d", heading) == 1;
}

void position_rows() {
    PortAutomapGame g;
    char text[256];
    bool pressed;

    st_automap_read(&g);
    if (!g.ready) {
        g = at_open; // (the game paused while the menu is open: it stands where it was)
    }
    ImGui::BeginDisabled(!g.ready);
    tool_button("Copy Position", "Copies the area, the position and the heading where you stand to the clipboard.",
                &pressed);
    ImGui::EndDisabled();
    if (pressed && g.ready) {
        format_position(g, text, sizeof text);
        copy_to_clipboard(text);
        set_status("Copied the position to the clipboard.");
    }
    ImGui::SameLine();
    tool_button("Paste Position", "Teleports to a position copied with Copy Position (from the clipboard), and "
                "closes the menu. Waits for play.", &pressed);
    if (pressed) {
        const char *clip = ImGui::GetClipboardText();
        int area, position[3], heading;
        if (clip == nullptr || !parse_position(clip, &area, position, &heading)) {
            set_status("The clipboard holds no position (area N pos X Y Z heading H).");
        } else if (port_teleport_exact(area, position, heading)) {
            set_open(false);
        }
    }
    if (g.ready) {
        ImGui::TextColored(colour_dim, "Here: %s (area %d), %d %d %d, heading %d", automap_area_name(g.area), g.area,
                           g.position[0], g.position[1], g.position[2], g.heading & 0xfff);
    } else {
        ImGui::TextColored(colour_dim, "Here: not in play");
    }
}

/* "my-mod/sunken_hall  "; "" for one that only has a number */
std::string area_name(int area) {
    const std::string name = port_area_key(area);
    return name.empty() ? name : name + "  ";
}

void teleport_section() {
    static int area = -1, place;
    char text[256];
    bool pressed;

    heading("Teleport");
    if (!st_teleport_ready()) {
        ImGui::TextColored(colour_dim, "The places are known once the game has run.");
        tool_button("Start the Game (F10)", "Starts a new game from the front end.", &pressed);
        if (pressed) {
            port_teleport_go();
            set_open(false);
        }
        return;
    }
    if (area < 0) {
        area = port_areas_at(0);
    }
    const float label_w = ImGui::GetFontSize() * 13.0f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Area");
    ImGui::SameLine(label_w);
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::snprintf(text, sizeof text, "Area %d  %s", area, area_name(area).c_str());
    if (ImGui::BeginCombo("##area", text)) {
        int last = -1;
        for (int i = 0; i < port_areas_count(); i++) {
            int a = port_areas_at(i);
            if (a == last) {
                continue;
            }
            last = a;
            char label[160]; /* (a mod's folder and an area's name) */
            int n = st_teleport_place(a, 0, nullptr);
            std::snprintf(label, sizeof label, "Area %d  %s(%d place%s)", a, area_name(a).c_str(), n, n == 1 ? "" : "s");
            if (ImGui::Selectable(label, a == area)) {
                area = a;
                place = 0;
            }
            if (a == area) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) {
        help_text = "Any area with a way in (the arrival points of its doors and warps).";
    }
    int n = st_teleport_place(area, 0, nullptr);
    if (place >= n) {
        place = 0;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Place");
    ImGui::SameLine(label_w);
    ImGui::SetNextItemWidth(-FLT_MIN);
    port_teleport_describe(area, place, text, sizeof text);
    if (ImGui::BeginCombo("##place", n > 0 ? text : "(no arrival point)")) {
        for (int p = 0; p < n; p++) {
            char label[256];
            port_teleport_describe(area, p, label, sizeof label);
            if (ImGui::Selectable(label, p == place)) {
                place = p;
            }
            if (p == place) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::BeginDisabled(n == 0);
    tool_button("Teleport", "Warps there through the game's own warp, and closes the menu. Waits for play.",
                &pressed);
    ImGui::EndDisabled();
    if (pressed) {
        port_teleport_select(area, place);
        port_teleport_go();
        set_open(false);
    }
    position_rows();
}

void performance_section() {
    heading("Performance");
    float sum = 0.0f, worst = 0.0f;
    int n = frame_count < FRAME_RING ? frame_count : FRAME_RING;
    for (int i = 0; i < n; i++) {
        sum += frame_ms[i];
        worst = frame_ms[i] > worst ? frame_ms[i] : worst;
    }
    float mean = n > 0 ? sum / (float)n : 0.0f;
    ImGui::Text("%.1f pictures a second", mean > 0.0f ? 1000.0f / mean : 0.0f);
    ImGui::SameLine();
    ImGui::TextColored(colour_dim, "  frame time %.2f ms mean, %.2f ms worst (the last %d pictures)", mean, worst, n);
    float ordered[FRAME_RING];
    for (int i = 0; i < n; i++) {
        ordered[i] = frame_ms[(frame_next - n + i + FRAME_RING) % FRAME_RING];
    }
    char overlay[32];
    std::snprintf(overlay, sizeof overlay, "%.2f ms", mean);
    ImGui::PlotLines("##frames", ordered, n, 0, overlay, 0.0f, worst > 1.0f ? worst * 1.2f : 1.0f,
                     ImVec2(-FLT_MIN, ImGui::GetFontSize() * 3.0f));
    ImGui::TextColored(colour_dim, "Vblank %u, %lu pictures drawn by the native renderer.",
                       port_vblank_count, render_pictures_presented());
    if (is_open && menu_paused()) {
        ImGui::TextColored(colour_dim, "The game is paused while the menu is open (Pause While Open).");
    }
}

const Choice debugs[] = {{"None", "none"}, {"VRAM (the PS1's texture memory)", "vram"}};
const Row debug_rows[] = {
    {nullptr, "Renderer Debugging", "", RowKind::heading},
    {"debug", "Debug View", "VRAM: the VRAM store drawn over the picture (textures, CLUTs, the frame buffers).",
     RowKind::choice, debugs, COUNT(debugs), 0, 0, 1, "%d", NEEDS_NATIVE},
};

} // namespace

void tools_tab() {
    states_section();
    teleport_section();
    performance_section();
    menu_draw_rows(debug_rows, COUNT(debug_rows));
    int option_count = 0;
    const Row *option_rows = menu_option_rows(&option_count);
    menu_draw_rows(option_rows, option_count);
    const char *message = port_state_message();
    if (message != nullptr && message[0] != 0) {
        ImGui::Spacing();
        ImGui::TextColored(colour_dim, "Last: %s", message);
    }
}

namespace {

// ---- The window -------------------------------------------------------------------------------------------------
void draw_menu(int w, int h) {
    ImGuiIO &io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();

    // Escape or B with no combo open, Start: closed (F1 and L3 + R3 are menu_event's)
    if (!popup_was_open && !ImGui::IsAnyItemActive() &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
        set_open(false);
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false)) {
        set_open(false);
        return;
    }
    // L1 / R1, Ctrl+Tab / Ctrl+Shift+Tab: the next or previous tab
    int step = 0;
    if (!popup_was_open) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) {
            step = -1;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) {
            step = 1;
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
            step = io.KeyShift ? -1 : 1;
        }
    }
    if (step != 0) {
        tab_request = (tab_now + step + tab_count()) % tab_count();
    }

    ImVec2 size(em * 40.0f, em * 30.0f);
    size.x = size.x < (float)w - em ? size.x : (float)w - em;
    size.y = size.y < (float)h - em ? size.y : (float)h - em;
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    // centred the first time and whenever the display's size changes (so it cannot be left off screen), then
    // wherever the player dragged it by its title bar
    static ImVec2 last_display(0.0f, 0.0f);
    bool display_changed = last_display.x != io.DisplaySize.x || last_display.y != io.DisplaySize.y;
    last_display = io.DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            display_changed ? ImGuiCond_Always : ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (focus_request) {
        ImGui::SetNextWindowFocus();
    }
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
    bool keep = true;
    if (!ImGui::Begin("Shadow Tower  -  Developers (Shift+F1)", &keep, flags)) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginTabBar("tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (int i = 0; i < tab_count(); i++) {
            const Tab &tab = tab_at(i);
            ImGuiTabItemFlags tab_flags = tab_request == i ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(tab.name, nullptr, tab_flags)) {
                // a tab opened or changed to: the keyboard's and controller's focus on its first row
                static int tab_last = -1;
                bool tab_changed = tab_last != i || focus_request;
                tab_last = i;
                tab_now = i;
                const float footer = em * 3.6f;
                if (ImGui::BeginChild("rows", ImVec2(0.0f, -footer), ImGuiChildFlags_NavFlattened)) {
                    if (tab_changed) {
                        ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
                    }
                    if (tab.rows != nullptr) {
                        menu_draw_rows(tab.rows, tab.row_count);
                    }
                    if (tab.draw != nullptr) {
                        tab.draw();
                    }
                    if (shot_opened && shot_next < shot_count && shots[shot_next].end) {
                        ImGui::SetScrollY(ImGui::GetScrollMaxY());
                    }
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    tab_request = -1;
    focus_request = false;

    // the footer: the help of the row under the mouse or the focus, then the settings file's status
    ImGui::Separator();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(colour_dim, "%s", help_shown != nullptr ? help_shown : "");
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - em * 1.6f);
    if (status[0] != 0 && now_s() < status_until) {
        ImGui::TextColored(std::strncmp(status, "Saved", 5) == 0 ? colour_good : colour_bad, "%s", status);
    } else {
        ImGui::TextColored(colour_dim, "F1 / Esc / Start: close    LB / RB, Ctrl+Tab: tabs");
    }
    popup_was_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    ImGui::End();
    if (!keep) {
        set_open(false);
    }
}

// as the game would write it: its menu font at the HUD's size, in the free rows over the MP gauge, ending where it ends
// (x 307 of the 320 x 240 screen)
void draw_fps_counter(int w, int h) {
    int n = frame_count < 30 ? frame_count : 30;
    float sum = 0.0f;
    for (int i = 0; i < n; i++) {
        sum += frame_ms[(frame_next - 1 - i + FRAME_RING) % FRAME_RING];
    }
    float mean = n > 0 ? sum / (float)n : 0.0f;
    char text[32];
    std::snprintf(text, sizeof text, "%.0f FPS", mean > 0.0f ? 1000.0f / mean : 0.0f);
    double left, top, width, height;
    render_window_picture(w, h, &left, &top, &width, &height);
    float k = (float)height / 240.0f, scale = std::max(1.0f, std::floor(k));
    map_style::begin(ImGui::GetForegroundDrawList(), scale);
    map_style::text((float)(left + width) - 13.0f * k - map_style::text_width(text, scale), (float)top + 3.0f * k, scale,
                    map_style::INK, text);
    map_style::end();
}

// ---- --ui-shot ----------------------------------------------------------------------------------------------------
void shot_write_named(unsigned int fbo, int w, int h, const char *name);

void shot_write(unsigned int fbo, int w, int h) {
    char name[64];
    std::snprintf(name, sizeof name, "%s_%s%s%s%s_%06u", shots[shot_next].kind == SHOT_MENU || shots[shot_next].kind == SHOT_HINT ||
                  shots[shot_next].kind == SHOT_SAVES || shots[shot_next].kind == SHOT_GAME || shots[shot_next].kind == SHOT_PAGE ? "ui" : "amap",
                  shots[shot_next].tab, shots[shot_next].row[0] ? "_" : "", shots[shot_next].row,
                  shots[shot_next].end ? "_end" : "", shots[shot_next].vblank);
    shot_write_named(fbo, w, h, name);
}

// the window's picture as DIR/NAME.png
void shot_write_named(unsigned int fbo, int w, int h, const char *name) {
    unsigned char *rgba = (unsigned char *)std::malloc((size_t)w * (size_t)h * 4);
    if (rgba == nullptr || !gpu->read_rgba(fbo, w, h, rgba)) {
        port_log("[menu] vblank %u: the picture was not read back\n", port_vblank_count);
        std::free(rgba);
        return;
    }
    char path[1100];
    std::snprintf(path, sizeof path, "%s/%s.png", shot_dir, name);
    if (render_write_png(path, rgba, w, h) == 0) {
        port_log("[menu] vblank %u: %dx%d, %s\n", port_vblank_count, w, h, path);
    } else {
        port_log("[menu] cannot write %s\n", path);
    }
    std::free(rgba);
}

} // namespace

// ---- Shared with the tabs (menu_rows.h) ---------------------------------------------------------------------------
void menu_draw_rows(const Row *rows, int count) {
    for (int i = 0; i < count; i++) {
        ImGui::PushID(i);
        draw_row(rows[i]);
        ImGui::PopID();
    }
}

int menu_apply(const char *key, const char *value) {
    char text[1200];

    if (render_set_option(key, value) != 0) {
        std::snprintf(text, sizeof text, "%s = %s: not a choice", key, value);
        set_status(text);
        port_log("[menu] %s\n", text);
        return -1;
    }
    platform_apply_settings();
    port_log("[menu] %s = %s\n", key, value);
    if (render_settings_save() == 0) {
        std::snprintf(text, sizeof text, "Saved to %s", render_settings_file());
    } else if (render_settings_file() == nullptr) {
        std::snprintf(text, sizeof text, "Applied, not saved (no settings file in this run)");
    } else {
        std::snprintf(text, sizeof text, "Applied, but %s cannot be written", render_settings_file());
    }
    set_status(text);
    return 0;
}

void menu_set_help(const char *text) {
    help_text = text;
}

const char *menu_status_now() {
    return status[0] != 0 && now_s() < status_until ? status : nullptr;
}

} // namespace menu

// ---- The platform's side (port/include/port/menu.h) -----------------------------------------------------------------
using namespace menu;

extern "C" int menu_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];
    const char *next = *i + 1 < argc ? argv[*i + 1] : nullptr;

    if (std::strcmp(arg, "--menu-pause-headless") == 0) {
        pause_headless = true;
        return 1;
    }
    if (next == nullptr) {
        return 0;
    }
    if (std::strcmp(arg, "--setup-preview-test") == 0 && player_menu::preview_test(next)) {
        ++*i;
        return 1;
    }
    if (stats_view_parse_option(argc, argv, i)) {
        return 1; // (--stats-shot: port/ui/stats_view.cpp)
    }
    if (std::strcmp(arg, "--ui-open") == 0) {
        if (!known_tab(next)) {
            unknown_tab("--ui-open", next);
        }
        open_tab_at_start = next;
    } else if (std::strcmp(arg, "--ui-shot") == 0) {
        char text[1024];
        std::snprintf(text, sizeof text, "%s", next);
        for (char *item = std::strtok(text, ","); item != nullptr; item = std::strtok(nullptr, ",")) {
            char *at = std::strchr(item, '@');
            if (at == nullptr || shot_count == MAX_SHOTS) {
                std::fprintf(stderr, "--ui-shot wants TAB@VBLANK[,...] (at most %d), not %s\n", MAX_SHOTS, item);
                std::exit(1);
            }
            *at = 0;
            char *end = std::strstr(item, ":end");
            shots[shot_count].end = end != nullptr && end[4] == 0;
            if (shots[shot_count].end) {
                *end = 0;
            }
            shots[shot_count].row[0] = 0;
            if (char *row = std::strchr(item, ':')) {
                *row = 0;
                std::snprintf(shots[shot_count].row, sizeof shots[shot_count].row, "%s", row + 1);
            }
            bool hint = std::strcmp(item, "hint") == 0; // (the player menu's hint, over the game)
            bool game = std::strcmp(item, "game") == 0; // (the game's picture alone)
            bool saves = is_saves_shot(item);
            bool page = std::strcmp(item, "mod-page") == 0; // (a page a mod shows)
            if (!hint && !game && !saves && !page && !known_tab(item)) {
                unknown_tab("--ui-shot", item);
            }
            std::snprintf(shots[shot_count].tab, sizeof shots[shot_count].tab, "%s", item);
            shots[shot_count].vblank = (unsigned int)std::strtoul(at + 1, nullptr, 10);
            shots[shot_count].kind = hint ? SHOT_HINT : game ? SHOT_GAME : saves ? SHOT_SAVES : page ? SHOT_PAGE : SHOT_MENU;
            shot_count++;
        }
    } else if (std::strcmp(arg, "--automap-shot") == 0) {
        char text[1024];
        std::snprintf(text, sizeof text, "%s", next);
        for (char *item = std::strtok(text, ","); item != nullptr; item = std::strtok(nullptr, ",")) {
            char *at = std::strchr(item, '@');
            if (at != nullptr) {
                *at = 0;
            }
            if (at == nullptr || shot_count == MAX_SHOTS ||
                (std::strcmp(item, "full") != 0 && std::strcmp(item, "mini") != 0 && std::strcmp(item, "tower") != 0)) {
                std::fprintf(stderr, "--automap-shot wants full@VBLANK, mini@VBLANK or tower@VBLANK[,...] (at most %d)\n",
                             MAX_SHOTS);
                std::exit(1);
            }
            std::snprintf(shots[shot_count].tab, sizeof shots[shot_count].tab, "%s", item);
            shots[shot_count].vblank = (unsigned int)std::strtoul(at + 1, nullptr, 10);
            shots[shot_count].kind = item[0] == 'f' ? SHOT_MAP_FULL : item[0] == 't' ? SHOT_MAP_TOWER : SHOT_MAP_MINI;
            shot_count++;
        }
    } else if (std::strcmp(arg, "--automap-browse") == 0) {
        automap_view_set_test_browse(next);
    } else if (std::strcmp(arg, "--automap-level") == 0) {
        automap_view_set_test_level(std::atoi(next));
    } else if (std::strcmp(arg, "--automap-hover") == 0) {
        if (!automap_view_set_test_hover(next)) {
            std::fprintf(stderr, "--automap-hover wants X,Z or door|locked|exit|save|healing|message|item|person|"
                                 "creature|secret|hazard|keyslot|mechanism[:N], not %s\n", next);
            std::exit(1);
        }
    } else if (std::strcmp(arg, "--ui-shot-dir") == 0 || std::strcmp(arg, "--automap-shot-dir") == 0) {
        shot_dir = next;
    } else if (std::strcmp(arg, "--ui-set") == 0) {
        char text[1024];
        std::snprintf(text, sizeof text, "%s", next);
        for (char *item = std::strtok(text, ","); item != nullptr; item = std::strtok(nullptr, ",")) {
            char *end;
            unsigned long vblank = std::strtoul(item, &end, 10);
            char *eq = std::strchr(item, '=');
            if (end == item || *end != ':' || eq == nullptr || set_count == MAX_SETS) {
                std::fprintf(stderr, "--ui-set wants VBLANK:KEY=VALUE[,...] (at most %d), not %s\n", MAX_SETS, item);
                std::exit(1);
            }
            *eq = 0;
            sets[set_count].vblank = (unsigned int)vblank;
            std::snprintf(sets[set_count].key, sizeof sets[set_count].key, "%s", end + 1);
            std::snprintf(sets[set_count].value, sizeof sets[set_count].value, "%s", eq + 1);
            set_count++;
        }
    } else {
        return 0;
    }
    (*i)++;
    return 1;
}

extern "C" const char *menu_usage(void) {
    return "the menus (docs/F1_MENU.md): F1 the player menu, Shift+F1 the developers' menu\n"
           "  --ui-open TAB     open a menu at the start on TAB: a player menu section (display, graphics,\n"
           "                    audio, controls, bindings, gameplay, interface, general, guide, mods, report, cheats,\n"
           "                    quit; the older framerate, map, updates and menu open where their rows are now), or a developers' menu tab (tools, or dev-TAB for one the player menu also\n"
           "                    has: dev-display), or the first-start setup (setup, or setup-PAGE: welcome,\n"
           "                    lighting, controls, display, ready)\n"
           "  --ui-shot TAB@VBLANK[,...]  open a menu on TAB at that vblank and write the window's picture, the menu\n"
           "                    over the game, as DIR/ui_TAB_VBLANK.png a few pictures later (headless too;\n"
           "                    TAB:end@VBLANK: the page scrolled to its end, DIR/ui_TAB_end_VBLANK.png;\n"
           "                    TAB:ROW@VBLANK: the focus on that row (on the Guide, a topic: guide:weight),\n"
           "                    DIR/ui_TAB_ROW_VBLANK.png (TAB:ROW:end: that row's page at its end);\n"
           "                    hint@VBLANK: the player menu's hint of its keys, DIR/ui_hint_VBLANK.png;\n"
           "                    mod-page@VBLANK: the page a mod shows then, DIR/ui_mod-page_VBLANK.png;\n"
           "                    game@VBLANK: the game's picture alone, DIR/ui_game_VBLANK.png)\n"
           "  --ui-shot-dir DIR where --ui-shot writes (default .)\n"
           "  --menu-pause-headless  a menu that holds the game holds it headless too, as with a window (the save\n"
           "                    screens' test); --kbm-events' clock goes on through the pause\n"
           "  --setup-preview-test loading|fail  the setup's lighting preview never comes, or cannot be made (tests)\n"
           "  --ui-set VBLANK:KEY=VALUE[,...]  change a setting at that vblank as the menu does (tests);\n"
           "                    controls.KEY: a [controls] key as the F1 menu changes it\n"
           "  --automap-shot full@VBLANK|mini@VBLANK|tower@VBLANK[,...]  with --automap: open the full map (or wait\n"
           "                    for the minimap, or open the Tower view) once in play from that vblank and write\n"
           "                    DIR/amap_KIND_VBLANK.png\n"
           "  --automap-browse STEPS[,...]  for each full map or Tower picture in turn, its steps ('/' between them):\n"
           "                    an area's number (click the way into it, or its Tower row), back, home, tower, self\n"
           "  --automap-shot-dir DIR  the same as --ui-shot-dir\n"
           "  --automap-level N the level --automap-shot's full map shows (0 the player's, n above, -n below)\n"
           "  --automap-hover X,Z|KIND[:N]  the full map's mouse on a world point, or on the N-th marker of KIND\n"
           "                    (door, locked, exit, save, healing, message, item, person, creature): its label is\n"
           "                    shown and logged\n";
}

extern "C" int menu_init(void *sdl_window, int menu_gpu, int is_headless) {
    if (ready) {
        return 0;
    }
    headless = is_headless != 0;
    if (headless && open_tab_at_start == nullptr && shot_count == 0 && !stats_view_has_shots() &&
        !render_setup_forced() && !port_saves_wants_menu() && !pause_headless) {
        return -1; // (headless: only for --ui-open, --ui-shot and --menu-pause-headless; tests and comparisons never start it)
    }
    static const MenuGpu *const gpus[] = {
        &menu_gpu_gl,
        &menu_gpu_gles,
#ifdef ST_HAVE_VULKAN
        &menu_gpu_vulkan,
#else
        nullptr,
#endif
    };
    if (menu_gpu < 0 || menu_gpu >= (int)(sizeof gpus / sizeof gpus[0]) || gpus[menu_gpu] == nullptr) {
        port_log("[menu] no drawing for GPU %d: no F1 menu\n", menu_gpu);
        return -1;
    }
    window = static_cast<SDL_Window *>(sdl_window);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // (the window's place is fixed: nothing to keep)
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad |
                      ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = 0; // (Ctrl+Tab changes tabs: draw_menu)
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyPrev = 0;
    ImGui::GetCurrentContext()->ConfigNavWindowingWithGamepad = false;
    load_font();
    apply_style(1.0f);
    if (!gpus[menu_gpu]->init(window)) {
        port_log("[menu] Dear ImGui did not start on %s: no F1 menu\n", gpus[menu_gpu]->name);
        ImGui::DestroyContext();
        return -1;
    }
    gpu = gpus[menu_gpu];
    ready = true;
    if (player_menu::started()) {
        player_menu::context_ready(); // (the graphics API switched: RmlUi lives on, its textures move over)
    } else if (!player_menu::start(headless)) {
        port_log("[menu] the player menu did not start: F1 opens the developers' menu\n");
    }
    static bool started; // (menu_init comes again when the Graphics API switches: the menu stays as it was)
    if (is_open) {
        if (tab_request < 0) {
            tab_request = tab_now; // (a new ImGui context: its tab bar starts on the first tab)
        }
        focus_request = true;
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange; // (as set_open leaves it while open)
        shot_draws = 0; // (a --ui-shot due waits for the new context's pictures to settle)
    } else if (open_tab_at_start != nullptr && !started) {
        open_named(open_tab_at_start);
    }
    started = true;
    return 0;
}

extern "C" void menu_shutdown(void) {
    if (!ready) {
        return;
    }
    gpu->shutdown();
    player_menu::context_lost(); // (before the context goes: the player menu's textures are taken back from it)
    map_style::context_lost();   // (and the automap's)
    ImGui::DestroyContext();
    gpu = nullptr;
    ready = false;
}

extern "C" int menu_event(const void *sdl_event) {
    const SDL_Event *e = static_cast<const SDL_Event *>(sdl_event);

    if (!ready) {
        return 0;
    }
    // (the controller pressed or connected last: Auto's button pictures are its family's, pad_glyphs.h)
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e->type == SDL_EVENT_GAMEPAD_ADDED) {
        player_menu::note_pad(e->type == SDL_EVENT_GAMEPAD_ADDED ? e->gdevice.which : e->gbutton.which);
    }
    // (ImGui keeps its own list of controllers)
    if (e->type == SDL_EVENT_GAMEPAD_ADDED || e->type == SDL_EVENT_GAMEPAD_REMOVED) {
        ImGui_ImplSDL3_ProcessEvent(e);
        if (e->type == SDL_EVENT_GAMEPAD_ADDED && hint_wanted()) {
            player_menu::note_device(true);
            player_menu::show_hint(HINT_AGAIN_S); // (a controller: the hint shows its keys)
        }
        return 0;
    }
    if (!player_menu::is_open() && player_menu::started()) {
        if (e->type == SDL_EVENT_KEY_DOWN) {
            player_menu::note_device(false); // (the hint and the menu's prompts follow the input in use)
        } else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            player_menu::note_device(true);
        }
    }
    // F1, or L3 + R3 together: the player menu opens or closes; Shift+F1 the developers' menu
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F1) {
        if (!e->key.repeat) {
            if (e->key.mod & SDL_KMOD_SHIFT) {
                set_open(!is_open);
            } else {
                toggle_menus();
            }
        }
        return 1;
    }
    if (e->type == SDL_EVENT_KEY_UP && e->key.scancode == SDL_SCANCODE_F1) {
        return 1;
    }
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
        (e->gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK || e->gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK)) {
        SDL_Gamepad *pad = SDL_GetGamepadFromID(e->gbutton.which);
        SDL_GamepadButton other = e->gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK ? SDL_GAMEPAD_BUTTON_RIGHT_STICK
                                                                                     : SDL_GAMEPAD_BUTTON_LEFT_STICK;
        if (pad != nullptr && SDL_GetGamepadButton(pad, other)) {
            toggle_menus();
            return 1;
        }
    }
    // (the Full Screen key, where it types nothing a menu could want: the function keys; and Alt+Enter)
    bool fullscreen_key = (e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_KEY_UP) &&
                          ((((e->key.scancode >= SDL_SCANCODE_F1 && e->key.scancode <= SDL_SCANCODE_F12) ||
                             (e->key.scancode >= SDL_SCANCODE_F13 && e->key.scancode <= SDL_SCANCODE_F24)) &&
                            port_controls_key_is(e->key.scancode, PORT_ACT_FULLSCREEN)) ||
                           (e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT)));
    if (player_menu::is_open()) {
        if (fullscreen_key) {
            return 0; // (full screen still switches: port/platform/controls.c, platform_sdl.c)
        }
        bool taken = player_menu::event(*e);
        sync_input(); // (Back may have closed it)
        return taken ? 1 : 0;
    }
    if (!is_open) {
        if (!port_automap_full_open()) {
            if (e->type == SDL_EVENT_MOUSE_MOTION && stats_view_drawn()) {
                // only where the pointer is (the stats panels' hover); not taken. (Straight to ImGui: --kbm-events'
                // moves name no window, and headless there is none for the backend to match)
                ImGui::GetIO().AddMousePosEvent(e->motion.x, e->motion.y);
                stats_pointer = ImVec2(e->motion.x, e->motion.y);
            }
            return 0;
        }
        // the full map has the input (its own keys; the save states' close it and go on: automap_view_event)
        bool taken = automap_view_event(e);
        if (port_automap_full_open()) {
            ImGui_ImplSDL3_ProcessEvent(e); // (its mouse: drag and wheel)
        }
        return taken ? 1 : 0;
    }
    if (fullscreen_key) {
        return 0; // (full screen still switches: port/platform/controls.c, platform_sdl.c)
    }
    ImGui_ImplSDL3_ProcessEvent(e);
    return is_input_event(e->type) ? 1 : 0;
}

extern "C" int menu_open_controller_bindings(void) {
    if (!ready || !player_menu::started() || player_menu::in_setup() || player_menu::in_saves()) {
        return 0;
    }
    set_open(false);
    bool done = player_menu::open_controller_bindings();
    sync_input();
    return done ? 1 : 0;
}

extern "C" unsigned int menu_pad_filter(unsigned int held) {
    static bool map_was_open;
    if (is_open || player_menu::is_open()) {
        return 0;
    }
    if (port_automap_full_open()) {
        map_was_open = true;
        return 0;
    }
    if (map_was_open) { // (the buttons held as the map closed are the game's once let go, as the menu's)
        map_was_open = false;
        held_at_close = held;
    }
    held_at_close &= held; // (a button let go is the game's again)
    return held & ~held_at_close;
}

extern "C" int menu_saves_open(int screen) {
    if (!ready || !player_menu::started()) {
        return 0;
    }
    set_open(false);
    if (!player_menu::open_saves(screen)) {
        return 0;
    }
    sync_input();
    return 1;
}

extern "C" void menu_saves_close(void) {
    if (ready && player_menu::in_saves()) {
        player_menu::close();
        sync_input();
    }
}

extern "C" int menu_holds_input(void) {
    return is_open || player_menu::is_open() || port_automap_full_open() ? 1 : 0;
}

extern "C" int menu_paused(void) {
    // (the Load and Save screens hold the game only while they wait for a choice: the game takes it, in
    // card_screen_run's take-over, and closes them; held on, nothing would ever take it, the owner's freeze 12-12)
    bool held = player_menu::in_saves()
                    ? port_saves_waiting() != 0
                    : ((is_open || player_menu::is_open()) && (int_of("menu_pause") != 0 || player_menu::in_setup() || player_menu::in_mod_page())) ||
                          (port_automap_full_open() && port_automap.pause);
    return held && (!headless || pause_headless) && shot_count == 0 && !port_state_pending() &&
           port_quick_wanted() == PORT_QUICK_NONE;
}

// The mods' pages, one after another, when nothing else has the input
static void show_mod_pages() {
    if (player_menu::in_mod_page() && port_mod_pages_first() == 0) {
        set_player_open(false); // (another game was loaded: nobody waits for it)
    }
    if (port_mod_pages_first() == 0 || menu_holds_input()) {
        return;
    }
    if (!ready || !player_menu::open_mod_page()) {
        port_mod_pages_answer(port_mod_pages_first(), PORT_MOD_PAGE_CLOSED);
    }
    sync_input();
}

extern "C" void menu_vblank(void) {
    setup_at_launch();
    show_mod_pages();
    hint_at_start_of_play();
    while (set_next < set_count && sets[set_next].vblank <= port_vblank_count) {
        const char *key = sets[set_next].key;
        if (std::strncmp(key, "controls.", 9) == 0) {
            int r = menu::controls_apply(key + 9, sets[set_next].value);
            port_log("[menu] %s = %s%s\n", key, sets[set_next].value, r == 0 ? "" : ": not a choice");
        } else {
            menu::menu_apply(key, sets[set_next].value);
        }
        set_next++;
    }
    if (!ready || shot_next >= shot_count || shot_opened || port_vblank_count < shots[shot_next].vblank) {
        return;
    }
    if (shots[shot_next].kind == SHOT_MAP_FULL || shots[shot_next].kind == SHOT_MAP_TOWER) {
        port_automap_set_full_open(1); // (once in play: until then it does not open)
        if (!port_automap_full_open()) {
            return;
        }
        automap_view_shot_opened(shots[shot_next].kind == SHOT_MAP_TOWER);
    } else if (shots[shot_next].kind == SHOT_MAP_MINI) {
        if (!automap_view_visible()) {
            return;
        }
    } else if (shots[shot_next].kind == SHOT_SAVES) {
        if (!player_menu::in_saves()) {
            return; // (until the game opens the screen)
        }
    } else if (shots[shot_next].kind == SHOT_PAGE) {
        if (!player_menu::in_mod_page()) {
            return; // (until a mod asks for one)
        }
    } else if (shots[shot_next].kind == SHOT_HINT) {
        player_menu::show_hint(HINT_S); // (the picture once it has faded in: menu_draw)
    } else if (shots[shot_next].kind == SHOT_GAME) {
        // (nothing opened: the picture as the game shows it)
    } else {
        help_shown = help_text = nullptr;
        open_named(shots[shot_next].tab);
        if (shots[shot_next].row[0] && player_menu::is_open() && !player_menu::focus_row(shots[shot_next].row)) {
            port_log("[menu] --ui-shot %s: no row %s\n", shots[shot_next].tab, shots[shot_next].row);
        }
        if (shots[shot_next].end && player_menu::is_open()) {
            player_menu::show_end();
        }
    }
    if (shots[shot_next].kind == SHOT_MAP_FULL || shots[shot_next].kind == SHOT_MAP_MINI) {
        port_automap_trail_log(); // (what the picture's trail shows: docs/AUTOMAP.md "The trail")
    }
    if (shots[shot_next].kind == SHOT_MAP_MINI) {
        automap_view_shot_log(); // (its cells lit and greyed: docs/AUTOMAP.md "Doors keep the map's shape")
    }
    shot_opened = true;
    shot_draws = 0;
}

extern "C" void menu_draw(unsigned int fbo, int w, int h) {
    if (!ready || w <= 0 || h <= 0) {
        return;
    }
    Uint64 now = SDL_GetTicksNS();
    if (last_draw_ns != 0) {
        frame_ms[frame_next] = (float)((double)(now - last_draw_ns) / 1e6);
        frame_next = (frame_next + 1) % FRAME_RING;
        frame_count++;
    }
    last_draw_ns = now;
    bool fps = int_of("show_fps") != 0 && !port_cheat_hud_hidden() && !port_cinematic_flying();
    bool stats = stats_view_wanted(); // (the extended stats' panels: port/ui/stats_view.cpp)
    bool map = automap_view_visible();
    bool status = status_view_wanted() && !port_automap_full_open(); // (the status timers: port/ui/status_view.cpp)
    bool versus = versus_view_wanted(); // (versus mode's controls window and prompts: port/ui/versus_view.cpp)
    bool player = player_menu::is_open() || player_menu::hint_opacity() > 0.0f; // (the menu, or its hint)
    if (!is_open && !player && !fps && !map && !stats && !status && !versus && !shot_opened) {
        return;
    }
    float scale = wanted_scale(h);
    if (scale != style_scale) {
        apply_style(scale);
    }
    gpu->new_frame();
    ImGuiIO &io = ImGui::GetIO();
    if (headless) { // (the hidden window's size is not the offscreen picture's)
        io.DisplaySize = ImVec2((float)w, (float)h);
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
        io.AddMousePosEvent(stats_pointer.x, stats_pointer.y); // (none, unless --kbm-events moved it over the panels)
    }
    ImGui::NewFrame();
    help_text = nullptr;
    if (map) {
        automap_view_draw((float)w, (float)h); // (under the menu's windows)
    }
    if (status) {
        if (!port_cinematic_flying()) {
            status_view_draw((float)w, (float)h);
        }
    }
    if (stats) {
        if (!port_cinematic_flying())
            stats_view_draw(w, h, scale); // (under the menu's windows)
    }
    if (versus) {
        versus_view_draw(w, h); // (under the menu's windows)
    }
    if (is_open) {
        draw_menu(w, h);
    }
    if (player) {
        player_menu::draw(w, h, (float)int_of("ui_scale") / 100.0f); // (over everything but the FPS counter)
        sync_input(); // (an action may have closed it)
    }
    if (help_text != nullptr || !is_open) {
        help_shown = help_text;
    }
    if (fps) {
        draw_fps_counter(w, h);
    }
    ImGui::Render();
    gpu->render(fbo);
    if (const char *name = stats_view_shot_due()) {
        shot_write_named(fbo, w, h, name); // (--stats-shot: the picture with the panels as they are)
        stats_view_shot_done();
    }
    bool hint_settling = shot_opened && shots[shot_next].kind == SHOT_HINT && player_menu::hint_opacity() < 1.0f;
    if (shot_opened && !hint_settling && ++shot_draws >= SHOT_SETTLE) {
        shot_write(fbo, w, h);
        shot_opened = false;
        bool saves_shot = shots[shot_next].kind == SHOT_SAVES;
        if (shots[shot_next].kind == SHOT_MAP_FULL || shots[shot_next].kind == SHOT_MAP_TOWER) {
            port_automap_set_full_open(0);
        }
        shot_next++;
        if (!saves_shot && (shot_next >= shot_count || shots[shot_next].vblank > port_vblank_count + 1)) {
            close_menus(); // (the Load and Save screens stay: the game waits for their choice)
        }
    }
}
