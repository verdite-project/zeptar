// The player menu (docs/F1_MENU.md): the game's settings for players, in Shadow Tower's own look, drawn with RmlUi
// over the game. F1 (or a controller's L3 + R3) opens and closes it; Shift+F1 opens the developers' menu
// (port/ui/menu.cpp's Dear ImGui window: save states, teleport, frame times, debug views) in its place.
//
// The window is the game's menu window (ui_draw_window's tiles) and the rows are lit with the pause menu's lenses,
// read off the player's disc (port/ui/game_art.h). Its text is in one font, Cabin (port/ui/menu_fonts.h). A section
// list down the left, its rows in the middle, the focused row's help at the right, the keys along the bottom.
// Keyboard, controller and mouse all move through it (port/ui/menu_model.h).
//
// menu.cpp runs it: it gives it the events while it is open and draws it into its ImGui frame, on top of everything
// (rml_imgui.h). Main thread (the host's stack at the vblank, as menu.cpp).
#ifndef PORT_UI_PLAYER_MENU_H
#define PORT_UI_PLAYER_MENU_H

#include "pad_glyphs.h"

union SDL_Event;

namespace hud {
class Canvas;
}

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
// Key Bindings on its first action's first controller slot (the game's BUTTON entry, taken over: controls.h); what is
// held as it opens acts only once pressed again
bool open_controller_bindings();
void close();
// The first-start setup (port/ui/setup.h) in the menu's window: opened on its Welcome (or on that page: "display";
// nullptr the Welcome). again: from F1's Run Setup (Cancel offered). false: no such page, or no menu
bool open_setup(bool again, const char *page);
// the setup shows (F1 does not close it; the game holds still)
bool in_setup();
// The Load or Save screen (save_screen.h) in the menu's place, on the HUD's canvas (draw_saves), opened by the game (port/platform/saves.c,
// menu_saves_open): it closes when the game takes its choice (close). false: no menu
bool open_saves(int screen); // PORT_SAVES_SCREEN_ (port/platform/saves.h)
// a Load or Save screen shows (F1 and Start do not close it; the game holds still, waiting for its choice)
bool in_saves();
// that screen over all of `canvas` (hud_view.cpp, and menu.cpp over the oracle's picture)
void draw_saves(hud::Canvas &canvas);
// The first of the mods' pages that wait (mod_page.h) in the menu's window; it closes as the player chooses, and its answer is
// left for the mod. false: no menu
bool open_mod_page();
bool in_mod_page();
// "welcome", "lighting", "controls", "buttons", "display", "gameplay", "interface", "ready": a page of the setup (--ui-open setup-PAGE, --ui-shot setup-PAGE@V)
bool has_setup_page(const char *page);
const char *setup_page_ids();
// the open section's rows scrolled to their end at the next picture (--ui-shot TAB:end); on the Guide, the focused
// topic's page
void show_end();
// the focus on the open section's row of that number, or on the Guide the topic of that id ("weight"): --ui-shot
// TAB:ROW; false when there is no such row or it cannot have the focus
bool focus_row(const char *which);
// "display", ...: whether there is such a section (--ui-open, --ui-shot)
bool has_section(const char *section_id);
// where an older section id's rows are now ("map": "interface"), else the id itself
const char *section_now(const char *section_id);
// the list of the sections' ids, for usage and errors ("display, graphics, ...")
const char *section_ids();

// The hint of the keys that open the menu (F1, or L3 + R3 as pictures, and "Settings"), on a plate in the top right
// corner while the menu is closed, as the other ports' (verdite1, holyland): shown for that many seconds from now (fading in and out), until the player has found a menu
// this run. menu.cpp shows it at the start of play and when a controller is connected.
void show_hint(int seconds);
// the input used last, while the menu is closed (menu.cpp, from every key and controller press, and a controller
// connected): the hint shows its keys, and the menu opens with its prompts
void note_device(bool pad);
// true while the prompts show the controller's buttons: the input used last was a controller's, or Button Prompts
// (pad_glyphs) names a controller (pad_glyphs.h shows_pad)
bool prompts_on_pad();
// a controller's press or connection (menu.cpp, from every one, open or closed): Auto's pictures follow its type
void note_pad(unsigned int joystick_id);
// the look of the controller's pictures now (pad_glyphs.h), from the setting pad_glyphs and the controller used
// last; made the prompts' look (set_pad_look). Logged when it changes.
PadLook pad_look_now();
// the player opened a menu: no more hint this run
void hint_done();
// how much of the hint shows now, 0..1 (counted in the game's vblanks, so a picture of it repeats)
float hint_opacity();
// true while any of it shows
bool hint_shows();
// it, into ImGui's foreground draw list as draw() (nothing while it does not show)
void draw_hint(int w, int h);

// while it is open, every key, mouse and controller event: 1 when taken (all input but F11 / Alt+Enter)
bool event(const SDL_Event &event);
// into ImGui's foreground draw list (between ImGui::NewFrame and ImGui::Render) for a w x h picture: the menu when
// it is open, else the hint while it shows; text_size is the Menu Size setting (1 is 100%): the size of the rows' and
// the help's text (the window itself is fitted to the picture)
void draw(int w, int h, float text_size);

} // namespace player_menu

#endif
