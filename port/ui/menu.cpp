// The F1 menu (port/include/port/menu.h, docs/F1_MENU.md): Dear ImGui (third_party/imgui) with its SDL3 backend and
// the renderer backend of the window's GPU (menu_gpu.h: OpenGL 3 or Vulkan), drawn into the window after the game's
// picture (either renderer), on the host's stack.
//
// The settings tabs are tables of Rows (menu_rows.h): each row is a settings-file key, changed live through
// render_set_option and written into settings.ini at once. The Tools tab has the save states, the quick saves,
// the teleport, the pictures-a-second readout and the renderer's debug view. The Controls tab is
// menu_controls.cpp's. The Map tab has the automap's settings; the automap itself (port/ui/automap_view.cpp,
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
#include <sys/stat.h>

#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"
#include "imgui_internal.h" // (the context's windowing keys)

#include "automap_view.h"
#include "status_view.h"
#include "menu_gpu.h"
#include "menu_rows.h"
#include "stats_view.h"

#include <port/automap.h>
#include <port/menu.h>
#include <port/platform.h>
#include <port/quicksave.h>

extern "C" {
// (port/include/port/host.h and savestate.h are C only: _Noreturn) the save states' side the menu uses
#define PORT_STATE_SLOTS 10
void port_state_request_save(int slot);
void port_state_request_load(int slot);
int port_state_slot(void);
void port_state_choose_slot(int slot);
const char *port_state_message(void);
int port_state_pending(void);
void port_state_slot_file(int slot, char *out, int size);
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
extern unsigned int port_vblank_count;
#include <port/overlays.h>
// port/render/render.h's settings side (render.h itself is C only)
int render_set_option(const char *key, const char *value);
int render_get_option(const char *key, char *out, int size);
int render_settings_save(void);
const char *render_settings_file(void);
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
enum ShotKind { SHOT_MENU, SHOT_MAP_FULL, SHOT_MAP_MINI, SHOT_MAP_TOWER }; // --ui-shot's, --automap-shot's three
struct Shot {
    char tab[32];
    unsigned int vblank;
    ShotKind kind;
    bool end; // --ui-shot TAB:end@VBLANK: the tab scrolled to its end (the Map tab's cheats)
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

bool is(const char *key, const char *value) {
    char buf[64];
    return std::strcmp(value_of(key, buf, sizeof buf), value) == 0;
}

int int_of(const char *key) {
    char buf[64];
    return std::atoi(value_of(key, buf, sizeof buf));
}

void set_status(const char *text) {
    std::snprintf(status, sizeof status, "%.*s", (int)sizeof status - 1, text);
    status_until = now_s() + 4.0;
}

// ---- The settings' tables -----------------------------------------------------------------------------------------
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

const Choice renderers[] = {{"Native (the PC renderer)", "native"}, {"Oracle (the PS1 reference)", "oracle"}};
const Choice gpus[] = {{"OpenGL", "gl"}, {"Vulkan", "vulkan"}};
const Choice windows[] = {{"960 x 720", "960x720"},     {"1280 x 720", "1280x720"},   {"1280 x 960", "1280x960"},
                          {"1600 x 900", "1600x900"},   {"1920 x 1080", "1920x1080"}, {"2560 x 1080", "2560x1080"},
                          {"2560 x 1440", "2560x1440"}, {"3440 x 1440", "3440x1440"}, {"3840 x 2160", "3840x2160"}};
const Choice aspects[] = {{"Auto (the window's)", "auto"}, {"4:3 (the PS1's)", "4:3"}, {"16:10", "16:10"},
                          {"16:9", "16:9"},                {"21:9", "21:9"},          {"32:9", "32:9"}};
const Choice scales[] = {{"The window's", "0"},  {"1x (240 lines)", "1"},  {"2x (480)", "2"},
                         {"3x (720)", "3"},      {"4x (960)", "4"},        {"5x (1200)", "5"},
                         {"6x (1440)", "6"},     {"8x (1920)", "8"},       {"9x (2160)", "9"}};
const Choice msaas[] = {{"Off", "0"}, {"2x", "2"}, {"4x", "4"}, {"8x", "8"}};
const Choice supersamples[] = {{"Off", "1"}, {"2x", "2"}, {"3x", "3"}, {"4x", "4"}};
const Choice filters_3d[] = {{"Bicubic (crisp, smooth)", "bicubic"}, {"Sharp (crisp texels, soft edges)", "sharp"},
                             {"Bilinear (soft)", "bilinear"}, {"3-point (the N64's)", "3point"},
                             {"Nearest (blocky texels)", "nearest"}};
const Choice texture_aas[] = {{"Off", "1"}, {"2", "2"}, {"4", "4"}, {"8", "8"}, {"16", "16"}};
const Choice fog_shapes[] = {{"Planar (the PS1's)", "planar"}, {"Radial (a sphere around you)", "radial"}};
const Choice filters_2d[] = {{"Nearest", "nearest"}, {"Bilinear", "bilinear"}};
const Choice filters_picture[] = {{"Nearest", "nearest"}, {"Bilinear", "bilinear"}, {"Sharp bilinear", "sharp"}};
const Choice distances[] = {{"1x (the PS1's fog and range)", "1"}, {"1.5x", "1.5"}, {"2x", "2"}, {"3x", "3"},
                            {"4x", "4"},  {"6x", "6"},  {"8x", "8"}, {"12x", "12"}, {"16x", "16"}};
const Choice frame_caps[] = {{"None", "0"},  {"30", "30"},   {"60", "60"},   {"120", "120"},
                             {"144", "144"}, {"165", "165"}, {"240", "240"}, {"360", "360"}};

const Row display_rows[] = {
    {nullptr, "Renderer", "", RowKind::heading},
    {"renderer", "Renderer",
     "Native: the PC renderer (widescreen, MSAA, high frame rate). Oracle: the PS1's GPU in software, the "
     "comparison's reference. Switches at once; the screen shown may be off until the next one.",
     RowKind::choice, renderers, COUNT(renderers)},
    {"gpu", "Graphics API",
     "OpenGL 3.3 or Vulkan 1.1. The picture is the same; Vulkan may run better on some drivers. Switches at once "
     "(the window opens again); OpenGL is used when Vulkan does not start.",
     RowKind::choice, gpus, COUNT(gpus)},
    {"ps1_look", "PS1 Look",
     "The PS1's own picture: 320x240, wobble, dither, 20 fps, 4:3. Turns every picture feature off.", RowKind::toggle,
     nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE},
    {nullptr, "Window", "", RowKind::heading},
    {"fullscreen", "Fullscreen", "Borderless at the screen's resolution. F11 or Alt+Enter also switch it.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_WINDOW},
    {"window", "Window Size", "The window's size (and its size at the next start).", RowKind::choice, windows,
     COUNT(windows), 0, 0, 1, "%d", NEEDS_WINDOW},
    {"aspect", "Aspect Ratio",
     "Auto: the window's shape when wider than 4:3 (widescreen, Hor+: more to the sides). Menus and movies stay "
     "4:3.",
     RowKind::choice, aspects, COUNT(aspects), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"scale", "Internal Resolution",
     "The 3D's resolution: the window's, or N times the PS1's 240 lines (sharp, large pixels at low N).",
     RowKind::choice, scales, COUNT(scales), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
};

const Row graphics_rows[] = {
    {nullptr, "Anti-Aliasing", "", RowKind::heading},
    {"msaa", "MSAA", "Multisampling of the 3D's edges. The 2D (text, HUD, menus) stays sharp.", RowKind::choice,
     msaas, COUNT(msaas), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"supersample", "Supersampling",
     "Draws at N times the window and filters down: smooths everything, costs N x N the pixels.", RowKind::choice,
     supersamples, COUNT(supersamples), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {nullptr, "Filtering", "", RowKind::heading},
    {"filter", "3D Textures", "Bicubic: crisper than bilinear, still smooth. Sharp: each texel a crisp square, blended only at its edges. Bilinear: the softest.",
     RowKind::choice, filters_3d, COUNT(filters_3d), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"sharpness", "Sharpness", "With Sharp: 100 is crispest, 0 is bilinear.", RowKind::slider, nullptr, 0, 0, 100,
     1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"texture_aa", "Texture Anti-Aliasing",
     "Smooths distant and angled floors and walls (no grain or shimmer). 4 is plenty; Off is the old look.",
     RowKind::choice, texture_aas, COUNT(texture_aas), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"filter_2d", "2D (Text, HUD, Menus)", "Nearest keeps the pixel art sharp.", RowKind::choice, filters_2d,
     COUNT(filters_2d), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"filter_picture", "Pictures and Movies",
     "The movies, the title and the loading picture scaled to the window. Sharp bilinear: whole pixels, no blur.",
     RowKind::choice, filters_picture, COUNT(filters_picture), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {nullptr, "World", "", RowKind::heading},
    {"draw_distance", "Draw Distance and Fog",
     "How far the world is drawn; the fog moves out with it. 1x is the PS1's (the fog is part of the "
     "atmosphere). Creatures and objects keep the game's own range.",
     RowKind::choice, distances, COUNT(distances), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"fov", "Field of View",
     "How wide the view is, in degrees, measured at 4:3. Wider screens also see more at the sides. 56 is the "
     "PS1's.",
     RowKind::slider, nullptr, 0, 40, 110, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN, true}, // (render.h: FOV_MIN, FOV_MAX)
    // lighting (docs/M2_LIGHTING.md)
    {nullptr, "Lighting and Shadows", "", RowKind::heading},
    {"smooth_shading", "Smooth Shading",
     "Round pillars and cave walls lit smoothly instead of in flat facets. Sharp corners stay sharp.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"texture_deband", "Smooth Painted Shadows",
     "With Sharp or Nearest textures: the shadows painted into the textures ramp smoothly instead of in "
     "steps; every texel stays crisp.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"dither", "Dither", "The 3D at 10 bits, dithered to the screen: no bands in dark gradients and fog.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"ssao", "Ambient Occlusion",
     "Soft shadows in corners and at the foot of walls, pillars and creatures. 0 is off (the PS1's look).",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"darkness", "Deeper Shadows", "Darkens the shadows; black stays black, bright parts barely change. 0 is the PS1's.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"fog_shape", "Darkness Shape",
     "Planar: the PS1's darkness by depth. Radial: by distance from you, a sphere of light (darker at the "
     "screen's edges).",
     RowKind::choice, fog_shapes, COUNT(fog_shapes), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"vignette", "Vignette", "Darker corners of the picture. 0 is off.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d",
     NEEDS_NATIVE | NEEDS_MODERN},
    {"film_grain", "Film Grain", "Moving grain over the 3D. 0 is off.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d",
     NEEDS_NATIVE | NEEDS_MODERN, true},
    {nullptr, "HUD", "", RowKind::heading},
    {"status_display", "Status Timers",
     "Poison, the other ailments and the items' timed effects as a list by the minimap: each one's icon, the seconds "
     "left and a bar of the time left. Off: the PS1's icons at the screen's edges.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {nullptr, "PS1 Quirks", "", RowKind::heading},
    {"message_dim", "Dim Behind Inscriptions",
     "The screen stays dimmed while a wall's inscription is read, as it does behind spoken lines. Off: the PS1's, "
     "where the screen brightens behind the text and flashes dark as it closes.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
};

const Row frame_rows[] = {
    {nullptr, "High Frame Rate", "", RowKind::heading},
    {"interpolate", "Interpolate",
     "Pictures between the game's 20 ticks a second, moved smoothly (one tick behind). Off: 20 fps as the PS1.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"vsync", "Vertical Sync", "One picture per display refresh. Off: as many as the frame cap allows.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_WINDOW},
    {"frame_cap", "Frame Cap", "At most this many pictures a second (with vertical sync off, or under it).",
     RowKind::choice, frame_caps, COUNT(frame_caps), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE},
    {"extrapolate_camera", "Extrapolate Camera",
     "The camera a tick ahead: no latency on turns, but it may overshoot a little when a turn stops.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE},
    {"smooth_texture_anim", "Smooth Texture Animation",
     "The flowing lava moves smoothly between the game's ticks too. Only the picture "
     "changes. Off: it moves in the game's steps, as on the PS1.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE},
    {nullptr, "Counter", "", RowKind::heading},
    {"show_fps", "FPS Counter", "Pictures a second and the frame time, in the window's top right corner.",
     RowKind::toggle},
};

const Row audio_rows[] = {
    {nullptr, "Sound", "", RowKind::heading},
    {"volume", "Volume", "The sound's volume (music, effects, voices, movies).", RowKind::slider, nullptr, 0, 0, 100,
     5, "%d%%", 0, true},
};

// the extended stats (port/stats/stats_options.c's keys, docs/STATS.md)
const Choice stats_spoilers[] = {{"Figures only", "0"}, {"Hidden effects", "1"}, {"Everything", "2"}};
const Choice stats_sides[] = {{"Both margins", "auto"}, {"Left", "left"}, {"Right", "right"}};
const Choice tick_rates[] = {{"30 a second (fast)", "30"}, {"20 a second (the PS1's limit)", "20"},
                             {"15 a second (default, a typical PS1)", "15"}, {"12 a second (slower)", "12"}};

const Row gameplay_rows[] = {
    {nullptr, "World", "", RowKind::heading},
    {"tick_rate", "Tick Rate",
     "How fast the game runs. Walking, turning, enemies and timers all speed up or slow down with it; the music "
     "does not. The PS1 caps it at 20 and fell below that wherever a scene was heavy: 15 is a typical rate there.",
     RowKind::choice, tick_rates, COUNT(tick_rates)},
    {nullptr, "Conveniences", "", RowKind::heading},
    {"skip_area_blackout", "No Blackout Between Areas",
     "The world stays in view on entering an area, instead of 2 seconds of black screen before its name shows "
     "(the game runs and you can walk under the black either way). Only the picture changes. Off: the black "
     "screen, as on the PS1.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"auto_key", "Unlock With Keys You Carry",
     "Examining a locked door or gate whose key is in your bag unlocks and opens it, as using the key from the "
     "item menu would (a key the menu uses up is used up). Off: use the key from the menu, as on the PS1.",
     RowKind::toggle},
    {"potions_first", "Potion Items First",
     "The item use list begins with your potions. Off: the PS1's order.",
     RowKind::toggle},
    {"two_handed_note", "Two-Handed Weapon Note",
     "The equip screen says when a weapon takes both hands, leaving none for a shield. Off: the PS1's screen.",
     RowKind::toggle},
    {"fast_menu_loads", "No Loading Screens In Menus",
     "ARRANGE ITEMS, CREATURE BOOK and EQUIP INFO open and close at once, with no loading picture and no wait "
     "(the game still runs every frame of the load). Off: the loading picture and the wait, as on the PS1.",
     RowKind::toggle},
    {nullptr, "Shield", "", RowKind::heading},
    {"shield_size", "Shield Size",
     "How big your shield looks when raised, in percent of the PS1's. Smaller covers less of the screen.",
     RowKind::slider, nullptr, 0, 60, 100, 5, "%d%%", NEEDS_NATIVE | NEEDS_MODERN, true},
    {"shield_ghost", "Transparent Shield",
     "Draws your shield see-through (65% opaque) when raised.", RowKind::toggle, nullptr, 0, 0, 0,
     1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {nullptr, "Extended Stats", "", RowKind::heading},
    {"stats_overlay", "Stats Panels",
     "Panels beside the item screens with what the game works out but never shows: what an item would change if "
     "you wore it, its hidden effects, its repair price. In 4:3 the Stats key (I) shows them. Off: the PS1's "
     "screens alone.",
     RowKind::toggle},
    {"stats_compare", "Compare", "The item against what you wear in its slot: max HP and MP, attacks, defences, "
     "weight, the attributes that change.", RowKind::toggle},
    {"stats_special", "Special", "The item's hidden effects (regeneration, double damage, drain, light, seal, its "
     "element), its durability and repair price.", RowKind::toggle},
    {"stats_spoilers", "Spoilers", "How much the panels tell: the item's own figures and the compare; then also its "
     "hidden effects; then also the weaknesses of creatures you have not met.", RowKind::choice, stats_spoilers,
     COUNT(stats_spoilers)},
    {"stats_side", "Panel Side", "Where the panels sit in a wide picture: the compare right and the rest left, or "
     "both on one side.", RowKind::choice, stats_sides, COUNT(stats_sides)},
    {"stats_scale", "Panel Text Size", "The panels' text size.", RowKind::slider, nullptr, 0, 50, 200, 10, "%d%%"},
    {nullptr, "Gameplay Fixes", "", RowKind::heading},
    {"fix_weapon_element", "Weapon Elements", "Changes play. A weapon's element hits as that element; the game as it "
     "is counts every weapon element as the first one.", RowKind::toggle},
    {"fix_focus_speed", "Focus and Speed Gauges", "Changes play. FOCUS refills the magic gauge faster and SPEED the "
     "weapon gauge; the game as it is drops both parts.", RowKind::toggle},
    {"fix_magic_attack_display", "Magic Attack Figure", "The equip info's magic attack shows the level a spell hits "
     "with (its own attribute, x3 against creatures). Changes nothing in play.", RowKind::toggle},
};

const Row menu_rows[] = {
    {nullptr, "This Menu", "", RowKind::heading},
    {"menu_pause", "Pause While Open", "The game holds still while this menu is open.", RowKind::toggle},
    {"ui_scale", "Menu Size", "The menu's size, over the display's own scaling.", RowKind::slider, nullptr, 0, 50,
     200, 10, "%d%%"},
};

// the automap (port/automap/automap.c's keys, docs/AUTOMAP.md)
const Choice map_corners[] = {{"Top right", "0"}, {"Bottom right", "1"}, {"Top left", "2"}, {"Bottom left", "3"}};
const Choice map_trails[] = {{"Off", "off"}, {"Recent", "recent"}, {"Full", "full"}};

const Row map_rows[] = {
    {nullptr, "Automap", "", RowKind::heading},
    {"automap", "Automap",
     "A map of the areas as you walk them: the full map on the Map key (M, Controls tab), and a minimap in a "
     "corner. Off: the PS1's game, no map.",
     RowKind::toggle},
    {"automap_pause", "Pause While Open", "The game holds still while the full map is open.", RowKind::toggle},
    {"automap_full_opacity", "Full Map Opacity", "How much of the game shows through the full map (100: none).",
     RowKind::slider, nullptr, 0, 40, 100, 5, "%d%%"},
    {"automap_fog_reach", "Fog Reach",
     "How far around you the fog of war clears as you go, in the game's blocks (16 m each). Walls stop it.",
     RowKind::slider, nullptr, 0, 1, 6, 1, "%d"},
    {"automap_trail", "Trail",
     "The trail your walking leaves on the map, a lighter, warmer floor. Full: everywhere you have walked. Recent: "
     "only your last steps, fading behind you. Off: none. The map keeps the whole trail either way.",
     RowKind::choice, map_trails, COUNT(map_trails)},
    {"automap_trail_steps", "Recent Trail Length",
     "How many steps the Recent trail keeps, each half a block (about two a second of walking: 60 is about 30 "
     "seconds). Standing still erases nothing.",
     RowKind::slider, nullptr, 0, 10, 400, 10, "%d"},
    {nullptr, "Minimap", "", RowKind::heading},
    {"automap_minimap", "Minimap", "The map around you in a corner while you play (with the automap on).",
     RowKind::toggle},
    {"automap_minimap_corner", "Corner", "Where the minimap sits; the top corners keep clear of the game's gauges.",
     RowKind::choice, map_corners, COUNT(map_corners)},
    {"automap_minimap_size", "Size", "The minimap's side, in hundredths of the picture's height.", RowKind::slider,
     nullptr, 0, 10, 45, 1, "%d%%"},
    {"automap_minimap_zoom", "Range", "How far the minimap reaches from you, in the game's blocks (16 m each).",
     RowKind::slider, nullptr, 0, 1, 8, 1, "%d"},
    {"automap_minimap_opacity", "Opacity", "How much of the game shows through the minimap (100: none).",
     RowKind::slider, nullptr, 0, 20, 100, 5, "%d%%"},
    {"automap_minimap_area_name", "Area Name",
     "The area's world and name over the minimap's top and bottom edges, in the game's own font; a long name is "
     "shortened to the minimap's width. "
     "Hidden with the minimap and while the area's own title shows.",
     RowKind::toggle},
    {nullptr, "Cheats", "", RowKind::heading},
    {nullptr,
     "In place of an online guide: they show what the game keeps from you. All off by default; on, they spoil the "
     "exploring.",
     "", RowKind::note},
    {"automap_cheat_reveal", "Reveal Map", "The whole map of every area, explored or not, with everything on it.",
     RowKind::toggle},
    {"automap_cheat_items", "Items",
     "Items hidden until their gate opens (faint), what each such gate hides, and what each creature may drop.",
     RowKind::toggle},
    {"automap_cheat_creatures", "Creatures",
     "The creatures there now, named even before your creature book has them, and where waiting ones may appear "
     "(faint).",
     RowKind::toggle},
    {"automap_cheat_secrets", "Secrets",
     "What the areas' scripts change: doors they open, things they hide or take out (faint), map blocks they swap, "
     "and the doors a switch opens (linked).",
     RowKind::toggle},
    {"automap_cheat_hints", "Hints",
     "The guide's hand-written hints for puzzles, locks and secrets: a small ? on the marker, the hint on hover.",
     RowKind::toggle},
    {"automap_cheat_ids", "Object Ids",
     "Each marker's table entry on hover, \"(object #N in area A)\": what a hint is written for (docs/AUTOMAP.md).",
     RowKind::toggle},
};

void tools_tab();

const Tab tabs[] = {
    {"display", "Display", display_rows, COUNT(display_rows), nullptr},
    {"graphics", "Graphics", graphics_rows, COUNT(graphics_rows), nullptr},
    {"framerate", "Frame Rate", frame_rows, COUNT(frame_rows), nullptr},
    {"audio", "Audio", audio_rows, COUNT(audio_rows), nullptr},
    {"gameplay", "Gameplay", gameplay_rows, COUNT(gameplay_rows), nullptr},
    {"controls", "Controls", nullptr, 0, controls_tab},
    {"map", "Map", map_rows, COUNT(map_rows), nullptr},
    {"guide", "Guide", nullptr, 0, stats_guide_tab},
    {"tools", "Tools", nullptr, 0, tools_tab},
};
const int TAB_COUNT = COUNT(tabs);

int tab_index(const char *id) {
    for (int i = 0; i < TAB_COUNT; i++) {
        if (std::strcmp(tabs[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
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
                return;
            }
        }
    }
    io.Fonts->AddFontDefault();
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
void set_open(bool want) {
    if (want == is_open || !ready) {
        return;
    }
    is_open = want;
    ImGuiIO &io = ImGui::GetIO();
    if (is_open) {
        port_automap_set_full_open(0); // (the menu over the full map: the map closes)
        st_automap_read(&at_open);
        io.ClearInputKeys();
        io.ClearInputMouse();
        focus_request = true;
        if (window != nullptr && !headless) {
            cursor_was_shown = SDL_CursorVisible();
            relative_was_on = SDL_GetWindowRelativeMouseMode(window);
            SDL_SetWindowRelativeMouseMode(window, false);
            SDL_ShowCursor();
        }
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        port_log("[menu] open (vblank %u)\n", port_vblank_count);
    } else {
        held_at_close = 0; // (so platform_pad_buttons, through menu_pad_filter, gives what is held now)
        held_at_close = platform_pad_buttons(0);
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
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
// why a row cannot apply now (NULL: it can)
const char *row_blocked(const Row &row) {
    if ((row.needs & NEEDS_WINDOW) && headless) {
        return "Only with a window.";
    }
    if ((row.needs & NEEDS_NATIVE) && !is("renderer", "native")) {
        return "The native renderer only (Display > Renderer).";
    }
    if ((row.needs & NEEDS_MODERN) && is("ps1_look", "1")) {
        return "Off in the PS1 look (Display > PS1 Look).";
    }
    if ((row.needs & NEEDS_HIGH_RATE) && (is("interpolate", "0") || is("ps1_look", "1"))) {
        return "Needs Interpolate on.";
    }
    return nullptr;
}

void row_help(const Row &row, const char *blocked) {
    static char text[640];
    if (!(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || ImGui::IsItemFocused())) {
        return;
    }
    std::snprintf(text, sizeof text, "%s%s%s%s", row.help, blocked != nullptr ? "\n" : "",
                  blocked != nullptr ? blocked : "",
                  (row.needs & NEEDS_RESTART) ? "\nTakes effect at the next start." : "");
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
    const char *blocked = row_blocked(row);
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
    char path[1024], when_state[64], when_quick[64];
    int slot = port_state_slot();
    bool pressed;

    heading("Save States and Quick Saves");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Slot");
    ImGui::SameLine(ImGui::GetFontSize() * 13.0f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.5f);
    if (ImGui::SliderInt("##slot", &slot, 0, PORT_STATE_SLOTS - 1, "%d", ImGuiSliderFlags_AlwaysClamp)) {
        port_state_choose_slot(slot); // (kept in the settings file: save_slot)
    }
    if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) {
        help_text = "The slot F5 / F7 and F2 / F4 use (F6 and Shift+F6 change it).";
    }
    port_state_slot_file(slot, path, sizeof path);
    file_time(path, when_state, sizeof when_state);
    port_quick_slot_file(slot, path, sizeof path);
    file_time(path, when_quick, sizeof when_quick);

    tool_button("Save State (F5)", "Everything, exact. Loads only in this build.", &pressed);
    if (pressed) {
        port_state_request_save(slot);
    }
    ImGui::SameLine();
    tool_button("Load State (F7)", "Loads the slot's state and closes the menu.", &pressed);
    if (pressed) {
        port_state_request_load(slot);
        set_open(false);
    }
    ImGui::SameLine();
    ImGui::TextColored(colour_dim, "%s", when_state);

    tool_button("Quick Save (F2)", "The game's own save data and where you stand: survives updates. Taken in play.",
                &pressed);
    if (pressed) {
        port_quick_request_save(slot);
    }
    ImGui::SameLine();
    tool_button("Quick Load (F4)", "Loads the slot's quick save and closes the menu.", &pressed);
    if (pressed) {
        port_quick_request_load(slot);
        set_open(false);
    }
    ImGui::SameLine();
    ImGui::TextColored(colour_dim, "%s", when_quick);
}

// ---- The teleport's exact places: copied to and pasted from the clipboard ----------------------------------------
// One line, its numbers first and the area's name last for whoever reads it:
//   area 13 pos 251904 266240 258048 heading 3072  # Human Graveyard (load: F1 > Tools > Paste Position)
// pos is viewer.position (4096 a cell, y grows downward: the eye), heading viewer.view_rot.vy (4096 a turn).
// Anything after '#' is ignored when pasted.
void format_position(const PortAutomapGame &g, char *out, size_t size) {
    std::snprintf(out, size, "area %d pos %d %d %d heading %d  # %s (load: F1 > Tools > Paste Position)", g.area,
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
        area = port_overlays[0].area;
    }
    const float label_w = ImGui::GetFontSize() * 13.0f;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Area");
    ImGui::SameLine(label_w);
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::snprintf(text, sizeof text, "Area %d", area);
    if (ImGui::BeginCombo("##area", text)) {
        int last = -1;
        for (int i = 0; i < port_overlay_count; i++) {
            int a = port_overlays[i].area;
            if (a == last) {
                continue;
            }
            last = a;
            char label[48];
            int n = st_teleport_place(a, 0, nullptr);
            std::snprintf(label, sizeof label, "Area %d  (%d place%s)", a, n, n == 1 ? "" : "s");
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

void tools_tab() {
    states_section();
    teleport_section();
    performance_section();
    menu_draw_rows(debug_rows, COUNT(debug_rows));
    menu_draw_rows(menu_rows, COUNT(menu_rows));
    const char *message = port_state_message();
    if (message != nullptr && message[0] != 0) {
        ImGui::Spacing();
        ImGui::TextColored(colour_dim, "Last: %s", message);
    }
}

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
        tab_request = (tab_now + step + TAB_COUNT) % TAB_COUNT;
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
    if (!ImGui::Begin("Shadow Tower  -  Settings (F1)", &keep, flags)) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginTabBar("tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (int i = 0; i < TAB_COUNT; i++) {
            ImGuiTabItemFlags tab_flags = tab_request == i ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(tabs[i].name, nullptr, tab_flags)) {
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
                    if (tabs[i].rows != nullptr) {
                        menu_draw_rows(tabs[i].rows, tabs[i].row_count);
                    }
                    if (tabs[i].draw != nullptr) {
                        tabs[i].draw();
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
        ImGui::TextColored(colour_dim, "F1 / Esc / Start: close    L1 / R1, Ctrl+Tab: tabs");
    }
    popup_was_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    ImGui::End();
    if (!keep) {
        set_open(false);
    }
}

void draw_fps_counter() {
    int n = frame_count < 30 ? frame_count : 30;
    float sum = 0.0f;
    for (int i = 0; i < n; i++) {
        sum += frame_ms[(frame_next - 1 - i + FRAME_RING) % FRAME_RING];
    }
    float mean = n > 0 ? sum / (float)n : 0.0f;
    char text[64];
    std::snprintf(text, sizeof text, "%.0f fps  %.2f ms", mean > 0.0f ? 1000.0f / mean : 0.0f, mean);
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    float size = ImGui::GetFontSize();
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    ImVec2 at(ImGui::GetIO().DisplaySize.x - extent.x - size * 0.6f, size * 0.4f);
    draw->AddRectFilled(ImVec2(at.x - size * 0.3f, at.y - size * 0.1f),
                        ImVec2(at.x + extent.x + size * 0.3f, at.y + extent.y + size * 0.1f), IM_COL32(0, 0, 0, 150),
                        size * 0.2f);
    draw->AddText(font, size, at, IM_COL32(255, 235, 170, 255), text);
}

// ---- --ui-shot ----------------------------------------------------------------------------------------------------
void shot_write_named(unsigned int fbo, int w, int h, const char *name);

void shot_write(unsigned int fbo, int w, int h) {
    char name[64];
    std::snprintf(name, sizeof name, "%s_%s%s_%06u", shots[shot_next].kind == SHOT_MENU ? "ui" : "amap",
                  shots[shot_next].tab, shots[shot_next].end ? "_end" : "", shots[shot_next].vblank);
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
        std::snprintf(text, sizeof text, "Applied (no settings file in this run: not saved)");
    } else {
        std::snprintf(text, sizeof text, "Applied, but %s cannot be written", render_settings_file());
    }
    set_status(text);
    return 0;
}

void menu_set_help(const char *text) {
    help_text = text;
}

} // namespace menu

// ---- The platform's side (port/include/port/menu.h) -----------------------------------------------------------------
using namespace menu;

extern "C" int menu_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];
    const char *next = *i + 1 < argc ? argv[*i + 1] : nullptr;

    if (next == nullptr) {
        return 0;
    }
    if (stats_view_parse_option(argc, argv, i)) {
        return 1; // (--stats-shot: port/ui/stats_view.cpp)
    }
    if (std::strcmp(arg, "--ui-open") == 0) {
        if (tab_index(next) < 0) {
            std::fprintf(stderr, "--ui-open: no tab %s (display, graphics, framerate, audio, controls, map, guide, tools)\n", next);
            std::exit(1);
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
            if (tab_index(item) < 0) {
                std::fprintf(stderr, "--ui-shot: no tab %s (display, graphics, framerate, audio, controls, map, guide, tools)\n",
                             item);
                std::exit(1);
            }
            std::snprintf(shots[shot_count].tab, sizeof shots[shot_count].tab, "%s", item);
            shots[shot_count].vblank = (unsigned int)std::strtoul(at + 1, nullptr, 10);
            shots[shot_count].kind = SHOT_MENU;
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
    return "the F1 menu (docs/F1_MENU.md):\n"
           "  --ui-open TAB     open the menu at the start on TAB (display, graphics, framerate, audio, controls,\n"
           "                    map, tools)\n"
           "  --ui-shot TAB@VBLANK[,...]  open the menu on TAB at that vblank and write the window's picture, the menu\n"
           "                    over the game, as DIR/ui_TAB_VBLANK.png a few pictures later (headless too;\n"
           "                    TAB:end@VBLANK: the tab scrolled to its end, DIR/ui_TAB_end_VBLANK.png)\n"
           "  --ui-shot-dir DIR where --ui-shot writes (default .)\n"
           "  --ui-set VBLANK:KEY=VALUE[,...]  change a setting at that vblank as the menu does (tests);\n"
           "                    controls.KEY: a [controls] key as the Controls tab changes it\n"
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
    if (headless && open_tab_at_start == nullptr && shot_count == 0 && !stats_view_has_shots()) {
        return -1; // (headless: only for --ui-open and --ui-shot; tests and comparisons never start it)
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
    static bool started; // (menu_init comes again when the Graphics API switches: the menu stays as it was)
    if (is_open) {
        if (tab_request < 0) {
            tab_request = tab_now; // (a new ImGui context: its tab bar starts on the first tab)
        }
        focus_request = true;
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange; // (as set_open leaves it while open)
        shot_draws = 0; // (a --ui-shot due waits for the new context's pictures to settle)
    } else if (open_tab_at_start != nullptr && !started) {
        tab_request = tab_index(open_tab_at_start);
        set_open(true);
    }
    started = true;
    return 0;
}

extern "C" void menu_shutdown(void) {
    if (!ready) {
        return;
    }
    gpu->shutdown();
    ImGui::DestroyContext();
    gpu = nullptr;
    ready = false;
}

extern "C" int menu_event(const void *sdl_event) {
    const SDL_Event *e = static_cast<const SDL_Event *>(sdl_event);

    if (!ready) {
        return 0;
    }
    // (ImGui keeps its own list of controllers)
    if (e->type == SDL_EVENT_GAMEPAD_ADDED || e->type == SDL_EVENT_GAMEPAD_REMOVED) {
        ImGui_ImplSDL3_ProcessEvent(e);
        return 0;
    }
    // F1, or L3 + R3 together: open or close
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F1) {
        if (!e->key.repeat) {
            set_open(!is_open);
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
            set_open(!is_open);
            return 1;
        }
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
    // F11 / Alt+Enter still switch fullscreen (platform_sdl.c's)
    if ((e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_KEY_UP) &&
        (e->key.scancode == SDL_SCANCODE_F11 ||
         (e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT)))) {
        return 0;
    }
    ImGui_ImplSDL3_ProcessEvent(e);
    return is_input_event(e->type) ? 1 : 0;
}

extern "C" unsigned int menu_pad_filter(unsigned int held) {
    static bool map_was_open;
    if (is_open) {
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

extern "C" int menu_holds_input(void) {
    return is_open || port_automap_full_open() ? 1 : 0;
}

extern "C" int menu_paused(void) {
    bool held = (is_open && int_of("menu_pause") != 0) || (port_automap_full_open() && port_automap.pause);
    return held && !headless && shot_count == 0 && !port_state_pending() && port_quick_wanted() == PORT_QUICK_NONE;
}

extern "C" void menu_vblank(void) {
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
    } else {
        tab_request = tab_index(shots[shot_next].tab);
        help_shown = help_text = nullptr;
        set_open(true);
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
    bool fps = int_of("show_fps") != 0;
    bool stats = stats_view_wanted(); // (the extended stats' panels: port/ui/stats_view.cpp)
    bool map = automap_view_visible();
    bool status = status_view_wanted() && !port_automap_full_open(); // (the status timers: port/ui/status_view.cpp)
    if (!is_open && !fps && !map && !stats && !status && !shot_opened) {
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
        status_view_draw((float)w, (float)h);
    }
    if (stats) {
        stats_view_draw(w, h, scale); // (under the menu's windows)
    }
    if (is_open) {
        draw_menu(w, h);
    }
    if (help_text != nullptr || !is_open) {
        help_shown = help_text;
    }
    if (fps) {
        draw_fps_counter();
    }
    ImGui::Render();
    gpu->render(fbo);
    if (const char *name = stats_view_shot_due()) {
        shot_write_named(fbo, w, h, name); // (--stats-shot: the picture with the panels as they are)
        stats_view_shot_done();
    }
    if (shot_opened && ++shot_draws >= SHOT_SETTLE) {
        shot_write(fbo, w, h);
        shot_opened = false;
        if (shots[shot_next].kind == SHOT_MAP_FULL || shots[shot_next].kind == SHOT_MAP_TOWER) {
            port_automap_set_full_open(0);
        }
        shot_next++;
        if (shot_next >= shot_count || shots[shot_next].vblank > port_vblank_count + 1) {
            set_open(false);
        }
    }
}
