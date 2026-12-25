// The settings menus' rows and tabs (docs/F1_MENU.md): the developers' menu (port/ui/menu.cpp, Shift+F1) and the
// player menu (port/ui/player_menu.h, F1) both show them. A settings key is one Row: its key (as the settings file
// and render_set_option spell it), a label, a help line, and how it is changed. A change applies at once
// (render_set_option, then platform_apply_settings for the window, vsync and the title) and the changed keys are
// written into settings.ini (menu_apply).
//
// To add a setting: add its key to render.c's set_option and render_get_option (and option_names), then one Row
// line to the tab's table in menu_tables.cpp (both menus then have it; DEV_ONLY keeps it from the player menu). To
// add a tab with its own drawing in the developers' menu (the Controls tab), give the Tab a draw function; it can
// draw Rows of its own with menu_draw_rows.
#ifndef PORT_UI_MENU_ROWS_H
#define PORT_UI_MENU_ROWS_H

namespace menu {

enum class RowKind {
    heading, // a section's title (key unused)
    toggle,  // "0" / "1"
    choice,  // one of choices[] (values as the settings file writes them)
    slider,  // an integer, min..max by step
    note,    // a line of text under a heading, dimmed and wrapped (key unused)
};

// what a row needs; a row that cannot apply now is greyed out with the reason in its help
enum : unsigned {
    NEEDS_NATIVE = 1u << 0,  // only the native renderer draws it
    NEEDS_MODERN = 1u << 1,  // the PS1 look turns it off
    NEEDS_WINDOW = 1u << 2,  // only with a window (not headless)
    NEEDS_RESTART = 1u << 3, // saved now, takes effect at the next start
    NEEDS_HIGH_RATE = 1u << 4, // only with interpolation on (the high frame rate's display loop)
    DEV_ONLY = 1u << 5,        // the developers' menu's alone (Shift+F1): the player menu leaves it out
    CHEAT = 1u << 6,           // a cheat or a spoiler: the player menu shows it only in its Cheats section, which
                               // five clicks on its Zeptar name show (the developers' menu shows it where it is)
    NEEDS_CRT_CUSTOM = 1u << 7, // the CRT filter's own values: only with CRT Filter set to Custom
    NEEDS_TWIN_STICK = 1u << 9, // only with Stick Controls set to Twin-Stick
    NEEDS_VULKAN = 1u << 10,    // only in a build with the Vulkan backend (cmake/vulkan.cmake)
    PREVIEW = 1u << 8,          // the picture behind the menu shows it: the player menu fades out while it is
                                // changed, so the change can be seen (player_menu.cpp, "The preview")
    SUB = 1u << 11,           // an option of the row above it: the player menu sets it in
    NEEDS_SHARP = 1u << 12,   // only with Texture Filter set to Sharp
    NEEDS_TEXELS = 1u << 13,  // only with Texture Filter set to Sharp or Nearest
    NEEDS_RUN = 1u << 14,     // only with Run Button on
    NEEDS_MAP = 1u << 15,     // only with the automap on
    NEEDS_MINIMAP = 1u << 16, // only with the minimap on
    NEEDS_TRAIL = 1u << 17,   // only with the automap's Trail set to Recent
    NEEDS_STATS = 1u << 18,   // only with the stats panels on
};

struct Choice {
    const char *label;
    const char *value;
};

struct Row {
    const char *key;
    const char *label;
    const char *help;
    RowKind kind;
    const Choice *choices = nullptr;
    int choice_count = 0;
    int min = 0, max = 0, step = 1;
    const char *format = "%d"; // a slider's
    unsigned needs = 0;
    bool live = false; // a slider's: applies while dragging, not only when let go
    const int *stops = nullptr; // a slider's: the values Left and Right go between (the mouse: every one, by step)
    int stop_count = 0;
};

struct Tab {
    const char *id;   // --ui-open's and --ui-shot's name
    const char *name; // shown
    const Row *rows;
    int row_count;
    void (*draw)(); // drawn after the rows (or instead of them)
};

// The settings' tabs (port/ui/menu_tables.cpp), shared by the developers' menu (this file's ImGui drawing) and the
// player menu (port/ui/player_rows.cpp); their count into *count
const Tab *settings_tabs(int *count);
// This Menu's rows (Pause While Open, Menu Size): the developers' menu draws them in its Tools tab
const Row *menu_option_rows(int *count);
// why a row cannot apply now ("Requires Frame Interpolation."), or nullptr: it can
const char *row_blocked(const Row &row, bool headless);
// the last change's line ("Saved to ...", or why not) while it shows (a few seconds), else nullptr
const char *menu_status_now();

// draws rows (a tab's, or a custom tab's own) and applies what is changed
void menu_draw_rows(const Row *rows, int count);
// applies key = value as the menu does (the setting, the window, the settings file); 0: taken
int menu_apply(const char *key, const char *value);
// the help line under the tabs: the row hovered or focused sets it each frame
void menu_set_help(const char *text);

// The Tools tab (port/ui/menu.cpp): the save states, the teleport, the frame times, the debug view
void tools_tab();

// The Controls tab (port/ui/menu_controls.cpp): key bindings and mouse settings, filled in by the keyboard and
// mouse controls' work
void controls_tab();
// --ui-set's controls.KEY=VALUE (tests): a [controls] key changed as the Controls tab changes it (an action's first
// binding, mouse_*), then saved as the tab saves; 0, or -1 for no such key or value
int controls_apply(const char *key, const char *value);

} // namespace menu

#endif
