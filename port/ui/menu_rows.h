// The F1 menu's rows and tabs (port/ui/menu.cpp; docs/F1_MENU.md). A settings key is one Row: its key (as the
// settings file and render_set_option spell it), a label, a help line, and how it is changed. menu.cpp draws a
// tab's rows, applies a change at once (render_set_option, then platform_apply_settings for the window, vsync and
// the title) and writes the changed keys into settings.ini.
//
// To add a setting: add its key to render.c's set_option and render_get_option (and option_names), then one Row
// line to the tab's table in menu.cpp. To add a tab with its own drawing (the Controls tab), give the Tab a draw
// function; it can draw Rows of its own with menu_draw_rows.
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
};

struct Tab {
    const char *id;   // --ui-open's and --ui-shot's name
    const char *name; // shown
    const Row *rows;
    int row_count;
    void (*draw)(); // drawn after the rows (or instead of them)
};

// draws rows (a tab's, or a custom tab's own) and applies what is changed
void menu_draw_rows(const Row *rows, int count);
// applies key = value as the menu does (the setting, the window, the settings file); 0: taken
int menu_apply(const char *key, const char *value);
// the help line under the tabs: the row hovered or focused sets it each frame
void menu_set_help(const char *text);

// The Controls tab (port/ui/menu_controls.cpp): key bindings and mouse settings, filled in by the keyboard and
// mouse controls' work
void controls_tab();
// --ui-set's controls.KEY=VALUE (tests): a [controls] key changed as the Controls tab changes it (an action's first
// binding, mouse_*), then saved as the tab saves; 0, or -1 for no such key or value
int controls_apply(const char *key, const char *value);

} // namespace menu

#endif
