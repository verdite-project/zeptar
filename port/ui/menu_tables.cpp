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
#ifdef ST_HAVE_VULKAN
const Choice gpus[] = {{"OpenGL", "gl"}, {"Vulkan", "vulkan"}};
#else // (greyed out; OpenGL draws whatever the settings file says)
const Choice gpus[] = {{"OpenGL", "gl"}, {"OpenGL", "vulkan"}};
#endif
const Choice windows[] = {{"Maximized", "maximized"},
                          {"960 x 720", "960x720"},     {"1280 x 720", "1280x720"},   {"1280 x 960", "1280x960"},
                          {"1600 x 900", "1600x900"},   {"1920 x 1080", "1920x1080"}, {"2560 x 1080", "2560x1080"},
                          {"2560 x 1440", "2560x1440"}, {"3440 x 1440", "3440x1440"}, {"3840 x 2160", "3840x2160"}};
const Choice aspects[] = {{"Auto", "auto"}, {"4:3 (PS1)", "4:3"}, {"16:10", "16:10"},
                          {"16:9", "16:9"},                {"21:9", "21:9"},          {"32:9", "32:9"}};
const Choice scales[] = {{"Match Window", "0"},  {"1x (240p)", "1"},  {"2x (480p)", "2"},
                         {"3x (720p)", "3"},      {"4x (960p)", "4"},  {"5x (1200p)", "5"},
                         {"6x (1440p)", "6"},     {"8x (1920p)", "8"}, {"9x (2160p)", "9"}};
const Choice msaas[] = {{"Off", "0"}, {"2x", "2"}, {"4x", "4"}, {"8x", "8"}};
const Choice supersamples[] = {{"Off", "1"}, {"2x", "2"}, {"3x", "3"}, {"4x", "4"}};
const Choice filters_3d[] = {{"Bicubic", "bicubic"}, {"Sharp", "sharp"}, {"Bilinear", "bilinear"},
                             {"3-Point (N64)", "3point"}, {"Nearest", "nearest"}};
const Choice texture_aas[] = {{"Off", "1"}, {"2", "2"}, {"4", "4"}, {"8", "8"}, {"16", "16"}};
const Choice fog_shapes[] = {{"Planar (PS1)", "planar"}, {"Radial", "radial"}};
const Choice filters_2d[] = {{"Nearest", "nearest"}, {"Bilinear", "bilinear"}};
const Choice filters_picture[] = {{"Nearest", "nearest"}, {"Bilinear", "bilinear"}, {"Sharp bilinear", "sharp"}};
const Choice distances[] = {{"1x (PS1)", "1"}, {"1.5x", "1.5"}, {"2x", "2"}, {"3x", "3"},
                            {"4x", "4"},  {"6x", "6"},  {"8x", "8"}, {"12x", "12"}, {"16x", "16"}};
const Choice crts[] = {{"Off", "off"}, {"Subtle", "subtle"}, {"Strong", "strong"}, {"Custom", "custom"}};
const Choice crt_masks[] = {{"Aperture grille (stripes)", "aperture"}, {"Slot mask", "slot"},
                            {"Shadow mask (dots)", "shadow"}};
const Choice frame_caps[] = {{"Unlimited", "0"},  {"20", "20"},   {"30", "30"},   {"60", "60"},   {"120", "120"},
                             {"144", "144"}, {"165", "165"}, {"240", "240"}, {"360", "360"}};

const Row display_rows[] = {
    {nullptr, "Window", "", RowKind::heading},
    {"fullscreen", "Fullscreen", "Borderless fullscreen at desktop resolution. Toggle with Alt+Enter or the Full Screen key.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_WINDOW | PREVIEW},
    {"window", "Window Size", "Window size in windowed mode.", RowKind::choice, windows,
     COUNT(windows), 0, 0, 1, "%d", NEEDS_WINDOW | PREVIEW},
    {nullptr, "Picture", "", RowKind::heading},
    {"renderer", "Renderer",
     "Native: the PC renderer (widescreen, MSAA, high frame rate). Oracle: the PS1's GPU in software, the "
     "comparison's reference. Switches at once; the screen shown may be off until the next one.",
     RowKind::choice, renderers, COUNT(renderers), 0, 0, 1, "%d", DEV_ONLY},
    {"gpu", "Graphics API",
     "OpenGL 3.3 or Vulkan 1.1. Vulkan may run better on some drivers and falls back to OpenGL if it fails.",
     RowKind::choice, gpus, COUNT(gpus), 0, 0, 1, "%d", PREVIEW | NEEDS_VULKAN},
    {"ps1_look", "PS1 Look",
     "Renders like the PS1 at 320x240 and 4:3, with vertex wobble and dithering. Turns off graphics enhancements; "
     "frame rate is set separately.", RowKind::toggle,
     nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | PREVIEW},
    {"aspect", "Aspect Ratio",
     "Auto matches the window (Hor+ widescreen). Menus and movies stay 4:3.",
     RowKind::choice, aspects, COUNT(aspects), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"scale", "Internal Resolution",
     "Resolution of the 3D scene: the window's, or a multiple of the PS1's 240p. Low values give large, sharp pixels.",
     RowKind::choice, scales, COUNT(scales), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Frame Rate", "", RowKind::heading},
    {"interpolate", "Interpolate",
     "Renders frames between game updates for high FPS (one update of latency). When off, matches Game Speed (20 FPS at 100%).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE},
    {"vsync", "V-Sync", "Syncs frames to the display's refresh rate. Off: up to the frame cap.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_WINDOW},
    {"frame_cap", "Frame Cap", "Maximum FPS, with V-Sync off or below the refresh rate.",
     RowKind::choice, frame_caps, COUNT(frame_caps), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE},
    {"extrapolate_camera", "Extrapolate Camera",
     "Predicts the camera one tick ahead to remove turning latency. May overshoot slightly when a turn stops.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE},
    {"smooth_texture_anim", "Smooth Texture Animation",
     "Interpolates animated textures such as flowing lava. Visual only.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE},
    {"show_fps", "FPS Counter", "Shows FPS and frame time in the top-right corner.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", PREVIEW},
    // the CRT filter (docs/M2_FEATURES.md, "CRT filter"): the game's picture and its HUD, not this menu
    {nullptr, "CRT Filter", "", RowKind::heading},
    {"crt", "CRT Filter",
     "Simulates a CRT TV with scanlines, a phosphor mask and glow. Strong adds screen curvature; menus stay sharp.",
     RowKind::choice, crts, COUNT(crts), 0, 0, 1, "%d", NEEDS_NATIVE | PREVIEW},
    {"crt_scanlines", "Scanlines", "Darkness of the gaps between scanlines. 0 is off.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW, true},
    {"crt_mask", "Phosphor Mask", "Strength of the RGB phosphor pattern. 0 is off.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW, true},
    {"crt_mask_kind", "Mask Type", "Stripes (Trinitron), staggered slots (most TVs) or dots (PC monitors).",
     RowKind::choice, crt_masks, COUNT(crt_masks), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW},
    {"crt_curvature", "Curvature", "Screen curvature, with darker corners. 0 is flat.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW, true},
    {"crt_glow", "Glow", "Light bleed around bright areas. 0 is off.", RowKind::slider, nullptr, 0, 0,
     100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW, true},
};

const Row graphics_rows[] = {
    {nullptr, "Anti-Aliasing", "", RowKind::heading},
    {"msaa", "MSAA", "Smooths 3D edges. Text, HUD and menus stay sharp.", RowKind::choice,
     msaas, COUNT(msaas), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"supersample", "Supersampling",
     "Renders at a multiple of the window resolution and scales down. Smooths everything; very demanding.",
     RowKind::choice,
     supersamples, COUNT(supersamples), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Filtering", "", RowKind::heading},
    {"filter", "3D Textures",
     "3D texture filtering. Bicubic is crisp and smooth, Sharp keeps texels square with soft edges, Bilinear is "
     "softest.",
     RowKind::choice, filters_3d, COUNT(filters_3d), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"sharpness", "Sharpness", "Strength of the Sharp filter. 0 matches Bilinear.", RowKind::slider, nullptr, 0, 0, 100,
     1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"texture_aa", "Anisotropic Filtering",
     "Keeps distant and angled floors and walls sharp without shimmer. 4 is plenty.",
     RowKind::choice, texture_aas, COUNT(texture_aas), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"filter_2d", "2D Graphics", "Filtering for text, HUD and menus. Nearest keeps pixel art sharp.",
     RowKind::choice, filters_2d, COUNT(filters_2d), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"filter_picture", "Movies",
     "Filtering for movies, the title screen and loading screens. Sharp bilinear keeps pixels even without blur.",
     RowKind::choice, filters_picture, COUNT(filters_picture), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "World", "", RowKind::heading},
    {"draw_distance", "Draw Distance",
     "How far the world is drawn; fog moves out with it. Creatures and objects keep their original range.",
     RowKind::choice, distances, COUNT(distances), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"draw_to_fog", "Reduce Pop-In",
     "Draws the world until the fog hides it, so walls and rocks no longer pop in through the fog. The fog itself "
     "stays where it is.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"fov", "Field of View",
     "FOV in degrees, measured at 4:3. Wider screens see more at the sides; 56 is the PS1 default. Versus mode keeps its own view.",
     // (render.h: FOV_MIN, FOV_MAX)
     RowKind::slider, nullptr, 0, 40, 110, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    // lighting (docs/M2_LIGHTING.md)
    {nullptr, "Lighting", "", RowKind::heading},
    {"smooth_shading", "Smooth Shading",
     "Smooth lighting on round pillars and cave walls instead of flat facets. Sharp corners stay sharp.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"geometry_fixes", "Geometry Fixes",
     "Fills in surfaces missing from the original models, such as undersides you could see through, straightens "
     "stretched textures, and evens out a badly built stairway (where you walk too).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"texture_deband", "Texture Debanding",
     "Smooths banding in shading painted into textures. Applies to Sharp and Nearest filtering; texels stay crisp.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"dither", "Dither", "Renders the 3D scene at 10 bits and dithers it, removing banding in dark gradients and fog.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"ssao", "Ambient Occlusion",
     "Soft shadows in corners and where walls, pillars and creatures meet the floor. 0 is off.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"darkness", "Deeper Shadows", "Darkens shadows while keeping blacks and highlights. 0 is off.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"fog_shape", "Darkness Shape",
     "How darkness builds with distance. Planar uses depth, as on PS1; Radial uses true distance, darker at the "
     "screen edges.",
     RowKind::choice, fog_shapes, COUNT(fog_shapes), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"vignette", "Vignette", "Darkens the screen corners. 0 is off.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d",
     NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"film_grain", "Film Grain", "Animated grain over the 3D scene. 0 is off.", RowKind::slider, nullptr, 0, 0, 100,
     5, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {nullptr, "PS1 Quirks", "", RowKind::heading},
    {"message_dim", "Inscription Dimming",
     "Keeps the screen dimmed while reading wall inscriptions, as with dialogue. Off: the screen brightens, then "
     "flashes dark on close.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
};

const Row audio_rows[] = {
    {nullptr, "Volume", "", RowKind::heading},
    {"volume", "Master Volume", "Overall volume.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0,
     true},
    {"music_volume", "Music", "Title screen and opening music. The tower itself has no music.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"sfx_volume", "Sound Effects", "Footsteps, creatures, doors, ambience and menu sounds.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"video_volume", "Video and Voices", "Movie audio and character dialogue.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"mute_footsteps", "Mute Footsteps",
     "Silences your own footsteps. Creature footsteps and other sounds stay.",
     RowKind::toggle},
};

// the extended stats (port/stats/stats_options.c's keys, docs/STATS.md)
const Choice stats_spoilers[] = {{"Figures only", "0"}, {"Hidden effects", "1"}, {"Everything", "2"}};
const Choice stats_sides[] = {{"Both sides", "auto"}, {"Left", "left"}, {"Right", "right"}};
const int game_speeds[] = {60, 75, 100, 125, 150}; // (port/host.h: PORT_GAME_SPEED_MIN, MAX)

const int walk_speeds[] = {50, 60, 70, 75, 80, 85, 90, 95, 100};
const Choice versus_opponents[] = {{"Second player", "0"}, {"Computer: easy", "1"}, {"Computer: normal", "2"},
    {"Computer: hard", "3"}};
const Choice versus_times[] = {{"30 seconds (PS1)", "30"}, {"45 seconds", "45"}, {"60 seconds", "60"}, {"75 seconds", "75"},
    {"99 seconds", "99"}, {"No limit", "0"}};
const int versus_damages[] = {10, 25, 50, 75, 100, 125, 150, 200, 250, 300, 400};

const Row gameplay_rows[] = {
    {nullptr, "World", "", RowKind::heading},
    {"game_speed", "Game Speed",
     "Speed of movement, enemies and timers. Audio is not affected. 100% is the default; 75% is a typical PS1 speed.",
     RowKind::slider, nullptr, 0, 60, 150, 1, "%d%%", 0, true, game_speeds, COUNT(game_speeds)},
    {nullptr, "Running", "", RowKind::heading},
    {"run_button", "Run Button",
     "Hold Run (Key Bindings, under Movement) to run, as in King's Field II and III. Running drains the weapon and magic "
     "gauges and lowers your defense, and you cannot attack. Run the weapon gauge empty and it stays empty for 2 "
     "seconds after you stop.",
     RowKind::toggle},
    {"walk_speed", "Walk Speed",
     "How fast you walk while Run Button is on, and running with it. 100% is the original speed; 80% is about the speed of "
     "King's Field II and III.",
     RowKind::slider, nullptr, 0, 50, 100, 1, "%d%%", 0, true, walk_speeds, COUNT(walk_speeds)},
    {nullptr, "Quality of Life", "", RowKind::heading},
    {"seamless_doors", "Seamless Doors",
     "Doors to other areas open onto the next area, seen through the doorway and walked into, with no loading "
     "screen.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"skip_area_blackout", "Skip Blackout",
     "Keeps the world visible during the 2-second black screen on entering an area. Visual only.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"auto_key", "Auto Unlock",
     "Examining a locked door or gate opens it when you carry its key, as using the key from the item menu "
     "would.",
     RowKind::toggle},
    {nullptr, "Shield", "", RowKind::heading},
    {"shield_size", "Shield Size",
     "Size of the raised shield on screen, as a percent of the original.",
     RowKind::slider, nullptr, 0, 60, 100, 5, "%d%%", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"shield_ghost", "Transparent Shield",
     "Makes the raised shield see-through (65% opacity).", RowKind::toggle, nullptr, 0, 0, 0,
     1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Gameplay Fixes", "", RowKind::heading},
    {"fix_weapon_element", "Weapon Elements", "Changes gameplay. Fixes a bug where every weapon element counts as the "
     "first one.", RowKind::toggle},
    {"fix_focus_speed", "Focus and Speed Gauges", "Changes gameplay. Fixes FOCUS and SPEED so they refill the "
     "magic and weapon gauges faster.", RowKind::toggle},
    {"fix_magic_attack_display", "Magic Attack Display", "EQUIP INFO shows the magic attack a spell actually hits "
     "with. Display only.", RowKind::toggle},
    {nullptr, "Versus Mode", "", RowKind::heading},
    {"versus_opponent", "Opponent", "Who player 1 fights. Also on versus mode's own menu.", RowKind::choice, versus_opponents,
     COUNT(versus_opponents)},
    {"versus_time", "Round Time", "How long a round lasts. The music loops in rounds longer than the PS1's 30 seconds. Applies "
     "from the next round on.", RowKind::choice, versus_times, COUNT(versus_times)},
    {"versus_damage_1p", "Player 1 Damage", "How much damage player 1's creature does.", RowKind::slider, nullptr, 0, 10,
     400, 5, "%d%%", 0, true, versus_damages, COUNT(versus_damages)},
    {"versus_damage_2p", "Player 2 Damage", "How much damage player 2's or the computer's creature does.", RowKind::slider,
     nullptr, 0, 10, 400, 5, "%d%%", 0, true, versus_damages, COUNT(versus_damages)},
    {"versus_2d", "2D Controls", "Like a 2D fighting game: the creatures always face each other. Left and right walk toward "
     "or away from the opponent, up and down walk around it, as seen on the screen.", RowKind::toggle},
    {"versus_balance", "Balanced Creatures", "Health and damage changed for each creature so that fights are less one-sided. "
     "No creature can win with a single attack. Applies from the next round on.", RowKind::toggle},
    {"versus_prompts", "Versus Button Prompts", "Shows what each button does along the bottom of versus mode's menus.",
     RowKind::toggle},
};

const Row menu_rows[] = {
    {nullptr, "Menu", "", RowKind::heading},
    {"menu_pause", "Pause While Open", "Pauses the game while this menu is open.", RowKind::toggle},
};

// the automap (port/automap/automap.c's keys, docs/AUTOMAP.md)
const Choice map_corners[] = {{"Top right", "0"}, {"Bottom right", "1"}, {"Top left", "2"}, {"Bottom left", "3"}};
const Choice map_trails[] = {{"Off", "off"}, {"Recent", "recent"}, {"Full", "full"}};

const Choice hud_fades[] = {{"Off", "off"}, {"Dim", "dim"}, {"Hide", "hide"}};

const Row interface_rows[] = {
    {nullptr, "Menus", "", RowKind::heading},
    {"ui_scale", "Menu Size",
     "Scales the menus on top of the display's scaling. In F1, scales the text.",
     RowKind::slider, nullptr, 0, 50, 200, 10, "%d%%"},
    {"two_handed_note", "Two-Handed Note",
     "The equip screen marks weapons that need both hands and leave no room for a shield.",
     RowKind::toggle},
    {"potions_first", "Potions First",
     "Lists potions first in the item use menu.",
     RowKind::toggle},
    {"fast_menu_loads", "Instant Menus",
     "ARRANGE ITEMS, CREATURE BOOK and EQUIP INFO open and close without a loading screen. Versus mode's "
     "menus and creature list load at once.",
     RowKind::toggle},
    {nullptr, "HUD", "", RowKind::heading},
    {"status_display", "Status Timers",
     "Lists ailments and timed item effects beside the minimap, with icons, seconds left and bars. Off: original "
     "icons at the screen edges.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"hud_fade", "HUD Fade",
     "Fades the HUD and minimap after a few quiet seconds. They return when you fight, use an item or lose health.",
     RowKind::choice, hud_fades, COUNT(hud_fades), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Map", "", RowKind::heading},
    {"automap", "Automap",
     "Maps areas as you explore, with a minimap in a corner. Open the full map with the Map key (M by "
     "default).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", PREVIEW},
    {"automap_pause", "Pause While Open", "Pauses the game while the full map is open.", RowKind::toggle},
    {"automap_full_opacity", "Full Map Opacity", "Opacity of the full map. 100 is solid.",
     RowKind::slider, nullptr, 0, 40, 100, 5, "%d%%"},
    {"automap_fog_reach", "Fog Reach",
     "How far the fog of war clears around you, in blocks (16 m each). Walls block it.",
     RowKind::slider, nullptr, 0, 1, 6, 1, "%d"},
    {"automap_trail", "Trail",
     "Marks where you have walked with a lighter floor. Recent shows only your last steps; the full trail is "
     "always kept.",
     RowKind::choice, map_trails, COUNT(map_trails), 0, 0, 1, "%d", PREVIEW},
    {"automap_trail_steps", "Recent Trail Length",
     "Steps kept by the Recent trail, about two per second of walking. Standing still erases nothing.",
     RowKind::slider, nullptr, 0, 10, 400, 10, "%d", PREVIEW, true},
    {nullptr, "Minimap", "", RowKind::heading},
    {"automap_minimap", "Minimap", "Shows the map around you in a corner. Requires Automap.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", PREVIEW},
    {"automap_minimap_corner", "Position", "Screen corner for the minimap. Top corners avoid the gauges.",
     RowKind::choice, map_corners, COUNT(map_corners), 0, 0, 1, "%d", PREVIEW},
    {"automap_minimap_size", "Size", "Minimap size as a percent of screen height.", RowKind::slider,
     nullptr, 0, 10, 45, 1, "%d%%", PREVIEW, true},
    {"automap_minimap_zoom", "Range", "How far the minimap reaches, in blocks (16 m each).",
     RowKind::slider, nullptr, 0, 1, 8, 1, "%d", PREVIEW, true},
    {"automap_minimap_opacity", "Opacity", "Opacity of the minimap. 100 is solid.",
     RowKind::slider, nullptr, 0, 20, 100, 5, "%d%%", PREVIEW, true},
    {"automap_minimap_area_name", "Area Name",
     "Shows the area's world and name on the minimap's edges, in the game's font. Hidden while the area title "
     "shows.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", PREVIEW},
    {nullptr, "Extended Stats", "", RowKind::heading},
    {"stats_overlay", "Stats Panels",
     "Panels beside item screens with hidden stats: equip changes, hidden effects, repair price. At 4:3, show "
     "them with the Stats Panels key.",
     RowKind::toggle},
    {"stats_compare", "Compare", "Compares the item with what you have equipped: max HP/MP, attack, defense, "
     "weight and attributes.", RowKind::toggle},
    {"stats_special", "Special", "Shows hidden effects such as regeneration, drain or element, plus durability "
     "and repair price.", RowKind::toggle},
    {"stats_spoilers", "Spoilers", "How much the panels reveal: stats only, plus hidden effects, or also the "
     "weaknesses of creatures you have not met.", RowKind::choice, stats_spoilers,
     COUNT(stats_spoilers), 0, 0, 1, "%d", CHEAT},
    {"stats_side", "Panel Position", "Panel placement in widescreen. Both sides puts Compare on the right and the "
     "rest on the left.", RowKind::choice, stats_sides, COUNT(stats_sides)},
    {"stats_scale", "Panel Text Size", "Text size of the stats panels.", RowKind::slider, nullptr, 0, 50, 200, 10,
     "%d%%"},
    {nullptr, "Map Cheats", "", RowKind::heading, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {nullptr,
     "In place of an online guide: they show what the game keeps from you. All off by default; on, they spoil the "
     "exploring.",
     "", RowKind::note, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_reveal", "Reveal Map", "Shows the full map of every area, explored or not.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_items", "Items",
     "Shows items on the ground, hidden items (faint), chest contents and what creatures may drop.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_mechanisms", "Mechanisms", "Shows mechanisms, switches and key slots.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_creatures", "Creatures",
     "Shows creatures, named even before your creature book has them, and where more may appear (faint).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_secrets", "Secrets",
     "Shows what area scripts change: doors, hidden or removed objects (faint), swapped map blocks and switch "
     "links.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_hints", "Hints",
     "Hand-written hints for puzzles, locks and secrets. Hover a marker with a ? to read one.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_ids", "Object Ids",
     "Each marker's table entry on hover, \"(object #N in area A)\": what a hint is written for (docs/AUTOMAP.md).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", DEV_ONLY},
};

// the controller's button pictures in the prompts (port/ui/pad_glyphs.h)
const Choice pad_glyph_looks[] = {{"Auto", "auto"},
                                  {"PlayStation (Original)", "game"},
                                  {"PlayStation", "playstation"},
                                  {"Xbox", "xbox"},
                                  {"Switch", "switch"}};

// a controller's buttons (port/include/port/control_schemes.h) and sticks (port/include/port/sticks.h)
const Choice controller_layouts[] = {{"Modern", "modern"}, {"Classic (PS1)", "classic"}};
const Choice stick_layouts[] = {{"Tank (Original)", "tank"}, {"Twin-Stick", "twin"}};
const Choice stick_turn_speeds[] = {
    {"1x (Original)", "100"}, {"1.5x", "150"}, {"2x", "200"}, {"2.5x", "250"}, {"3x", "300"}};

const Row controls_rows[] = {
    {"controller_layout", "Controller Layout",
     "Modern: triggers for the hands, shoulder buttons for magic, D-pad for quick items. Classic: the original PS1 "
     "buttons and tank sticks. A change resets the controller buttons.",
     RowKind::choice, controller_layouts, COUNT(controller_layouts)},
    {"stick_controls", "Stick Controls",
     "Tank: the left stick walks and turns, the right stick looks up and down. Twin-Stick: the left stick walks and "
     "strafes, the right stick turns and looks.",
     RowKind::choice, stick_layouts, COUNT(stick_layouts)},
    {"stick_turn_speed", "Stick Turn Speed", "How fast the right stick turns and looks.", RowKind::choice,
     stick_turn_speeds, COUNT(stick_turn_speeds), 0, 0, 1, "%d", NEEDS_TWIN_STICK},
    {"stick_invert_x", "Invert Right Stick X", "Pushing the right stick left turns right.", RowKind::toggle, nullptr,
     0, 0, 0, 1, "%d", NEEDS_TWIN_STICK},
    {"stick_invert_y", "Invert Right Stick Y", "Pushing the right stick up looks down.", RowKind::toggle},
    {"pad_glyphs", "Button Prompts",
     "Button icons shown in prompts. Auto matches the controller in use; button functions don't change.",
     RowKind::choice, pad_glyph_looks, COUNT(pad_glyph_looks)},
};

const Tab tabs[] = {
    {"display", "Display", display_rows, COUNT(display_rows), nullptr},
    {"graphics", "Graphics", graphics_rows, COUNT(graphics_rows), nullptr},
    {"audio", "Audio", audio_rows, COUNT(audio_rows), nullptr},
    {"gameplay", "Gameplay", gameplay_rows, COUNT(gameplay_rows), nullptr},
    {"interface", "Interface", interface_rows, COUNT(interface_rows), nullptr},
    {"controls", "Controls", controls_rows, COUNT(controls_rows), controls_tab},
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
#ifndef ST_HAVE_VULKAN
    if (row.needs & NEEDS_VULKAN) {
        return "This build does not include Vulkan. OpenGL is used.";
    }
#endif
    if ((row.needs & NEEDS_WINDOW) && headless) {
        return "Requires a window.";
    }
    if ((row.needs & NEEDS_NATIVE) && !is("renderer", "native")) {
        return "Requires the native renderer.";
    }
    if ((row.needs & NEEDS_MODERN) && is("ps1_look", "1")) {
        return "Disabled by Display > PS1 Look.";
    }
    if ((row.needs & NEEDS_HIGH_RATE) && is("interpolate", "0")) {
        return "Requires Interpolate.";
    }
    if ((row.needs & NEEDS_CRT_CUSTOM) && !is("crt", "custom")) {
        return "Requires CRT Filter set to Custom.";
    }
    if ((row.needs & NEEDS_TWIN_STICK) && !is("stick_controls", "twin")) {
        return "Requires Stick Controls set to Twin-Stick.";
    }
    return nullptr;
}

} // namespace menu
