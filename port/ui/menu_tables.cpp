// The settings' tables (port/ui/menu_rows.h): every key of the settings file a menu changes, as Rows, shared by the
// developers' menu (port/ui/menu.cpp) and the player menu (port/ui/player_rows.cpp). A row marked DEV_ONLY is the
// developers' menu's alone.
#include <cstdlib>
#include <cstring>

#include "menu_rows.h"
#include "stats_view.h"

extern "C" {
int render_get_option(const char *key, char *out, int size);
}

namespace menu {

namespace {

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))


const Choice renderers[] = {{"Native (the PC renderer)", "native"}, {"Oracle (the PS1 reference)", "oracle"}};
const Choice gpus[] = {{"OpenGL", "gl"}, {"Vulkan", "vulkan"}};
const Choice windows[] = {{"Maximized", "maximized"},
                          {"960 x 720", "960x720"},     {"1280 x 720", "1280x720"},   {"1280 x 960", "1280x960"},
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
     RowKind::choice, renderers, COUNT(renderers), 0, 0, 1, "%d", DEV_ONLY},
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
    {"window", "Window Size", "The window's size, or maximized (and the same at the next start).", RowKind::choice, windows,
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
    {"volume", "Master Volume", "The volume of all the sound.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0,
     true},
    {"music_volume", "Music", "The music of the title screen and the opening. The game plays no music in the tower.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"sfx_volume", "Sound Effects", "Footsteps, creatures, doors, the sounds of each place, and the menus' sounds.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"video_volume", "Video and Voices", "The movies' sound, and the lines the characters speak.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"mute_footsteps", "Mute Footsteps",
     "Your own footsteps make no sound, for long sessions. Creatures' steps and all other sounds stay.",
     RowKind::toggle},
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
     COUNT(stats_spoilers), 0, 0, 1, "%d", CHEAT},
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
    {"ui_scale", "Menu Size",
     "The menu's size, over the display's own scaling. In the F1 menu: the size of its rows' and help's text.",
     RowKind::slider, nullptr, 0, 50, 200, 10, "%d%%"},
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
    {nullptr, "Cheats", "", RowKind::heading, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {nullptr,
     "In place of an online guide: they show what the game keeps from you. All off by default; on, they spoil the "
     "exploring.",
     "", RowKind::note, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_reveal", "Reveal Map", "The whole map of every area, explored or not, with everything on it.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_items", "Items",
     "Items hidden until their gate opens (faint), what each such gate hides, and what each creature may drop.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_creatures", "Creatures",
     "The creatures there now, named even before your creature book has them, and where waiting ones may appear "
     "(faint).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_secrets", "Secrets",
     "What the areas' scripts change: doors they open, things they hide or take out (faint), map blocks they swap, "
     "and the doors a switch opens (linked).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_hints", "Hints",
     "The guide's hand-written hints for puzzles, locks and secrets: a small ? on the marker, the hint on hover.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_ids", "Object Ids",
     "Each marker's table entry on hover, \"(object #N in area A)\": what a hint is written for (docs/AUTOMAP.md).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", DEV_ONLY},
};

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

bool is(const char *key, const char *value) {
    char buf[64];
    return render_get_option(key, buf, sizeof buf) == 0 && std::strcmp(buf, value) == 0;
}

} // namespace

const Tab *settings_tabs(int *count) {
    *count = COUNT(tabs);
    return tabs;
}

const Row *menu_option_rows(int *count) {
    *count = COUNT(menu_rows);
    return menu_rows;
}

const char *row_blocked(const Row &row, bool headless) {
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

} // namespace menu
