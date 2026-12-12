// The player menu (docs/F1_MENU.md): the game's settings for players, in Shadow Tower's own look, drawn with RmlUi
// over the game. F1 (or a controller's L3 + R3) opens and closes it; Shift+F1 opens the developers' menu
// (port/ui/menu.cpp's Dear ImGui window: save states, teleport, frame times, debug views) in its place.
//
// The window is the game's menu window (ui_draw_window's tiles), the titles and keys the game's font, the rows lit
// with the pause menu's lenses, the title the option page's OPTIONS plate: all read off the player's disc
// (port/ui/game_art.h, port/ui/game_font.h). The rows and help are in Cabin (port/ui/menu_fonts.h). A section list down the left, its rows in the middle, the focused row's
// help under them, the keys along the bottom. Keyboard, controller and mouse all move through it
// (port/ui/menu_model.h).
//
// menu.cpp runs it: it gives it the events while it is open and draws it into its ImGui frame, on top of everything
// (rml_imgui.h). Main thread (the host's stack at the vblank, as menu.cpp).
#ifndef PORT_UI_PLAYER_MENU_H
#define PORT_UI_PLAYER_MENU_H

union SDL_Event;

namespace player_menu {

// RmlUi set up, once, after the first ImGui context (headless: the rows that need a window are dimmed). false when
// it cannot start (the disc's font is not there): F1 then opens the developers' menu.
bool start(bool headless);
// before the process ends: RmlUi let go of (after the last ImGui context is gone)
void stop();
// the ImGui context is about to go, or a new one is up (the graphics API switches): the menu's textures follow
void context_lost();
void context_ready();

bool started();
bool is_open();
// opens on the section of that id ("display"; nullptr: where it was), or closes; false: no such section
bool open(const char *section_id);
void close();
// The first-start setup (port/ui/setup.h) in the menu's window: opened on its Welcome (or on that page: "display";
// nullptr the Welcome). again: from F1's Run Setup Again (Cancel offered). false: no such page, or no menu
bool open_setup(bool again, const char *page);
// the setup shows (F1 does not close it; the game holds still)
bool in_setup();
// "welcome", "controls", "display", "ready": a page of the setup (--ui-open setup-PAGE, --ui-shot setup-PAGE@V)
bool has_setup_page(const char *page);
const char *setup_page_ids();
// the open section's rows scrolled to their end at the next picture (--ui-shot TAB:end)
void show_end();
// "display", ...: whether there is such a section (--ui-open, --ui-shot)
bool has_section(const char *section_id);
// the list of the sections' ids, for usage and errors ("display, graphics, ...")
const char *section_ids();

// The hint of the keys that open the menu (F1, or L3 + R3 as pictures, and "OPTIONS"), in the top right corner while
// the menu is closed: shown for that many seconds from now (fading in and out), until the player has found a menu
// this run. menu.cpp shows it at the start of play and when a controller is connected.
void show_hint(int seconds);
// the input used last, while the menu is closed (menu.cpp, from every key and controller press, and a controller
// connected): the hint shows its keys, and the menu opens with its prompts
void note_device(bool pad);
// the player opened a menu: no more hint this run
void hint_done();
// how much of the hint shows now, 0..1 (counted in the game's vblanks, so a picture of it repeats)
float hint_opacity();

// while it is open, every key, mouse and controller event: 1 when taken (all input but F11 / Alt+Enter)
bool event(const SDL_Event &event);
// into ImGui's foreground draw list (between ImGui::NewFrame and ImGui::Render) for a w x h picture: the menu when
// it is open, else the hint while it shows; text_size is the Menu Size setting (1 is 100%): the size of the rows' and
// the help's text (the window itself is fitted to the picture)
void draw(int w, int h, float text_size);

} // namespace player_menu

#endif
