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


const Choice renderers[] = {{"Native (PC)", "native"}, {"Oracle (PS1)", "oracle"}};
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
const Choice texture_aas[] = {{"Off", "1"}, {"2x", "2"}, {"4x", "4"}, {"8x", "8"}, {"16x", "16"}};
const Choice fog_shapes[] = {{"Planar (PS1)", "planar"}, {"Radial", "radial"}};
const Choice filters_2d[] = {{"Nearest", "nearest"}, {"Bilinear", "bilinear"}};
const Choice filters_picture[] = {{"Nearest", "nearest"}, {"Bilinear", "bilinear"}, {"Sharp Bilinear", "sharp"}};
const Choice distances[] = {{"1x (PS1)", "1"}, {"1.5x", "1.5"}, {"2x", "2"}, {"3x", "3"},
                            {"4x", "4"},  {"6x", "6"},  {"8x", "8"}, {"12x", "12"}, {"16x", "16"}};
const Choice crts[] = {{"Off", "off"}, {"Subtle", "subtle"}, {"Strong", "strong"}, {"Custom", "custom"}};
const Choice crt_masks[] = {{"Aperture Grille", "aperture"}, {"Slot Mask", "slot"},
                            {"Shadow Mask", "shadow"}};
const Choice frame_caps[] = {{"Unlimited", "0"},  {"20", "20"},   {"30", "30"},   {"60", "60"},   {"120", "120"},
                             {"144", "144"}, {"165", "165"}, {"240", "240"}, {"360", "360"}};

const Row display_rows[] = {
    {nullptr, "Screen", "", RowKind::heading},
    {"fullscreen", "Fullscreen", "Borderless fullscreen at desktop resolution. Toggle with Alt+Enter or the Full Screen key.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_WINDOW | PREVIEW},
    {"window", "Window Size", "Window size in windowed mode.", RowKind::choice, windows,
     COUNT(windows), 0, 0, 1, "%d", NEEDS_WINDOW | PREVIEW},
    {"aspect", "Aspect Ratio",
     "Auto matches the window (Hor+ widescreen). Menus and movies stay 4:3.",
     RowKind::choice, aspects, COUNT(aspects), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"scale", "Internal Resolution",
     "3D rendering resolution. Match Window uses the window's resolution; the others are multiples of the PS1's 240p.",
     RowKind::choice, scales, COUNT(scales), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Frame Rate", "", RowKind::heading},
    {"vsync", "V-Sync", "Syncs frames to the display's refresh rate to prevent tearing.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_WINDOW},
    {"interpolate", "Frame Interpolation",
     "Renders frames between game updates for high FPS. Adds one update of latency. When off, the FPS matches Game "
     "Speed (20 FPS at 100%).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE},
    {"frame_cap", "Frame Cap", "Maximum FPS. With V-Sync on, only caps below the refresh rate apply.",
     RowKind::choice, frame_caps, COUNT(frame_caps), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE | SUB},
    {"smooth_texture_anim", "Smooth Texture Animation",
     "Interpolates animated textures such as flowing lava. Visual only.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE | SUB},
    {"extrapolate_camera", "Camera Prediction",
     "Predicts the camera one update ahead to remove turning latency. May overshoot slightly when a turn stops.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_HIGH_RATE | SUB},
    {"show_fps", "FPS Counter", "Shows FPS and frame time in the top-right corner.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", PREVIEW},
    // the CRT filter (docs/M2_FEATURES.md, "CRT filter"): the game's picture and its HUD, not this menu
    {nullptr, "Retro Effects", "", RowKind::heading},
    {"ps1_look", "PS1 Look",
     "Renders like the PS1 at 320x240 and 4:3, with vertex wobble and dithering. Turns off graphics enhancements; "
     "frame rate is set separately.", RowKind::toggle,
     nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | PREVIEW},
    {"crt", "CRT Filter",
     "Simulates a CRT TV with scanlines, a phosphor mask and glow. Strong adds screen curvature; menus stay sharp.",
     RowKind::choice, crts, COUNT(crts), 0, 0, 1, "%d", NEEDS_NATIVE | PREVIEW},
    {"crt_scanlines", "Scanlines", "Darkness of the gaps between scanlines. 0 is off.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW | SUB, true},
    {"crt_mask", "Phosphor Mask", "Strength of the RGB phosphor pattern. 0 is off.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW | SUB, true},
    {"crt_mask_kind", "Mask Type", "Aperture grille is used by Trinitron TVs, slot mask by most TVs and shadow mask by "
     "PC monitors.",
     RowKind::choice, crt_masks, COUNT(crt_masks), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW | SUB},
    {"crt_curvature", "Curvature", "Screen curvature, with darker corners. 0 is flat.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW | SUB, true},
    {"crt_glow", "Glow", "Light bleed around bright areas. 0 is off.", RowKind::slider, nullptr, 0, 0,
     100, 5, "%d", NEEDS_NATIVE | NEEDS_CRT_CUSTOM | PREVIEW | SUB, true},
    {nullptr, "Advanced", "", RowKind::heading},
    {"gpu", "Graphics API",
     "OpenGL 3.3 or Vulkan 1.1. Vulkan may run better on some drivers and falls back to OpenGL if it fails.",
     RowKind::choice, gpus, COUNT(gpus), 0, 0, 1, "%d", PREVIEW | NEEDS_VULKAN},
    {"renderer", "Renderer",
     "Native is the PC renderer. Oracle emulates the PS1's GPU in software, for comparison. The current screen may "
     "draw incorrectly until the next one.",
     RowKind::choice, renderers, COUNT(renderers), 0, 0, 1, "%d", DEV_ONLY},
};

const Row graphics_rows[] = {
    {nullptr, "Anti-Aliasing", "", RowKind::heading},
    {"msaa", "MSAA", "Smooths 3D edges. Text, HUD and menus stay sharp.", RowKind::choice,
     msaas, COUNT(msaas), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"supersample", "Supersampling",
     "Renders at a multiple of the window resolution and scales down. Smooths the whole image at a high GPU cost.",
     RowKind::choice,
     supersamples, COUNT(supersamples), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Textures", "", RowKind::heading},
    {"filter", "Texture Filter",
     "Filtering for 3D textures. Bicubic is smooth and detailed, Sharp keeps square texels with soft edges, Bilinear "
     "is the softest.",
     RowKind::choice, filters_3d, COUNT(filters_3d), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"sharpness", "Sharpness", "Strength of the Sharp filter. 0 matches Bilinear.", RowKind::slider, nullptr, 0, 0, 100,
     1, "%d", NEEDS_NATIVE | NEEDS_MODERN | NEEDS_SHARP | PREVIEW | SUB, true},
    {"texture_deband", "Texture Debanding",
     "Smooths banding in shading painted into textures. Texels stay crisp.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | NEEDS_TEXELS | PREVIEW | SUB},
    {"texture_aa", "Anisotropic Filtering",
     "Keeps distant and angled textures sharp without shimmer. Higher values cost more GPU time.",
     RowKind::choice, texture_aas, COUNT(texture_aas), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"filter_2d", "2D Filter", "Filtering for text, HUD and menus. Nearest keeps pixel art sharp.",
     RowKind::choice, filters_2d, COUNT(filters_2d), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"filter_picture", "Movie Filter",
     "Filtering for movies, the title screen and loading screens. Sharp Bilinear keeps pixels even without blur.",
     RowKind::choice, filters_picture, COUNT(filters_picture), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "View", "", RowKind::heading},
    {"fov", "Field of View",
     "FOV in degrees, measured at 4:3. The PS1 default is 56. Does not affect versus mode.",
     // (render.h: FOV_MIN, FOV_MAX)
     RowKind::slider, nullptr, 0, 40, 110, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"draw_distance", "Draw Distance",
     "Distance at which the world is drawn. Fog moves out with it; creatures and objects keep their original range.",
     RowKind::choice, distances, COUNT(distances), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"draw_to_fog", "Reduce Pop-In",
     "Draws walls and terrain until fog hides them. Fog distance does not change.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    // lighting (docs/M2_LIGHTING.md)
    {nullptr, "Lighting", "", RowKind::heading},
    {"ssao", "Ambient Occlusion",
     "Soft shadows in corners and where walls, pillars and creatures meet the floor. 0 is off.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"darkness", "Deeper Shadows", "Darkens shadows while keeping blacks and highlights. 0 is off.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"fog_shape", "Fog Shape",
     "How darkness builds with distance. Planar uses depth, as on PS1. Radial uses true distance and is darker at the "
     "screen edges.",
     RowKind::choice, fog_shapes, COUNT(fog_shapes), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"smooth_shading", "Smooth Shading",
     "Smooth lighting on round pillars and cave walls instead of flat facets. Hard edges are kept.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"dither", "Dithering", "Renders the 3D scene at 10 bits and dithers it to remove banding in dark gradients and fog.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Post-Processing", "", RowKind::heading},
    {"vignette", "Vignette", "Darkens the screen corners. 0 is off.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d",
     NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"film_grain", "Film Grain", "Animated grain over the 3D scene. 0 is off.", RowKind::slider, nullptr, 0, 0, 100,
     5, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {nullptr, "Fixes", "", RowKind::heading},
    {"geometry_fixes", "Geometry Fixes",
     "Fills missing surfaces, straightens stretched textures and evens out one stairway, including its collision.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"message_dim", "Inscription Dimming",
     "Keeps the screen dimmed while reading wall inscriptions, as with dialogue. Fixes the dark flash when one closes.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
};

const Row audio_rows[] = {
    {nullptr, "Volume", "", RowKind::heading},
    {"volume", "Master Volume", "Overall volume.", RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0,
     true},
    {"music_volume", "Music", "Volume of the title screen and opening music. The tower itself has no music.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"sfx_volume", "Sound Effects", "Volume of footsteps, creatures, doors, ambience and menu sounds.",
     RowKind::slider, nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"video_volume", "Movies and Voices", "Volume of movies and character dialogue.", RowKind::slider,
     nullptr, 0, 0, 100, 5, "%d%%", 0, true},
    {"mute_footsteps", "Mute Footsteps",
     "Silences your own footsteps. Creature footsteps are not affected.",
     RowKind::toggle},
};

// the extended stats (port/stats/stats_options.c's keys, docs/STATS.md)
const Choice stats_spoilers[] = {{"Figures Only", "0"}, {"Hidden Effects", "1"}, {"Everything", "2"}};
const Choice stats_sides[] = {{"Both Sides", "auto"}, {"Left", "left"}, {"Right", "right"}};
const int game_speeds[] = {60, 75, 100, 125, 150}; // (port/host.h: PORT_GAME_SPEED_MIN, MAX)

const int walk_speeds[] = {50, 60, 70, 75, 80, 85, 90, 95, 100};
const Choice versus_opponents[] = {{"Player 2", "0"}, {"Computer (Easy)", "1"}, {"Computer (Normal)", "2"},
    {"Computer (Hard)", "3"}};
const Choice versus_times[] = {{"30 s (PS1)", "30"}, {"45 s", "45"}, {"60 s", "60"}, {"75 s", "75"},
    {"99 s", "99"}, {"No Limit", "0"}};
const int versus_damages[] = {10, 25, 50, 75, 100, 125, 150, 200, 250, 300, 400};

const Row gameplay_rows[] = {
    {nullptr, "Speed", "", RowKind::heading},
    {"game_speed", "Game Speed",
     "Speed of movement, enemies and timers. Audio is not affected. 100% is the default; 75% is a typical PS1 speed.",
     RowKind::slider, nullptr, 0, 60, 150, 1, "%d%%", 0, true, game_speeds, COUNT(game_speeds)},
    {"run_button", "Run Button",
     "Hold the Run key to move faster. Running drains the weapon and magic gauges, lowers defense and prevents weapon "
     "attacks.",
     RowKind::toggle},
    {"walk_speed", "Walk Speed",
     "Walking speed while Run Button is on. Running speed scales with it. 100% is the original speed.",
     RowKind::slider, nullptr, 0, 50, 100, 1, "%d%%", NEEDS_RUN | SUB, true, walk_speeds, COUNT(walk_speeds)},
    {nullptr, "Quality of Life", "", RowKind::heading},
    {"seamless_doors", "Seamless Doors",
     "Shows the next area through open doors and removes the loading screen between areas.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"skip_area_blackout", "Skip Blackout",
     "Keeps the world visible during the 2-second black screen on entering an area. Visual only.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN},
    {"auto_key", "Auto Unlock",
     "Examining a locked door or gate opens it if you carry its key.",
     RowKind::toggle},
    {nullptr, "Shield", "", RowKind::heading},
    {"shield_size", "Shield Size",
     "Size of the raised shield on screen, relative to the original.",
     RowKind::slider, nullptr, 0, 60, 100, 5, "%d%%", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW, true},
    {"shield_ghost", "Transparent Shield",
     "Draws the raised shield at 65% opacity.", RowKind::toggle, nullptr, 0, 0, 0,
     1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Gameplay Fixes", "", RowKind::heading},
    {"fix_weapon_element", "Weapon Elements", "Makes every weapon's element count. In the original, only Dark weapons add "
     "elemental damage, and it counts as Fire.", RowKind::toggle},
    {"fix_focus_speed", "Focus and Speed Gauges", "FOCUS refills the magic gauge faster and SPEED refills the weapon gauge "
     "faster. In the original, neither affects refill speed.", RowKind::toggle},
    {"fix_magic_attack_display", "Magic Attack Display", "EQUIP INFO shows the magic attack that spells hit with. Display "
     "only.", RowKind::toggle},
    {nullptr, "Versus Mode", "", RowKind::heading},
    {"versus_opponent", "Opponent", "Player 1's opponent. Also in the versus mode menu.", RowKind::choice, versus_opponents,
     COUNT(versus_opponents)},
    {"versus_time", "Round Time", "Length of a round. Applies from the next round.", RowKind::choice, versus_times,
     COUNT(versus_times)},
    {"versus_damage_1p", "Player 1 Damage", "Damage dealt by player 1's creature.", RowKind::slider, nullptr, 0, 10,
     400, 5, "%d%%", 0, true, versus_damages, COUNT(versus_damages)},
    {"versus_damage_2p", "Player 2 Damage", "Damage dealt by the creature of player 2 or the computer.", RowKind::slider,
     nullptr, 0, 10, 400, 5, "%d%%", 0, true, versus_damages, COUNT(versus_damages)},
    {"versus_balance", "Balanced Creatures", "Adjusts each creature's health and damage for closer fights. No attack "
     "defeats a creature in one hit. Applies from the next round.", RowKind::toggle},
    {"versus_2d", "2D Controls", "Left and right move toward or away from the opponent; up and down circle around it. "
     "Creatures always face each other.", RowKind::toggle},
    {"versus_prompts", "Button Prompts", "Shows button prompts at the bottom of versus mode's menus.",
     RowKind::toggle},
};

const Row menu_rows[] = {
    {nullptr, "Menu", "", RowKind::heading},
    {"menu_pause", "Pause While Open", "Pauses the game while this menu is open.", RowKind::toggle},
};

// the automap (port/automap/automap.c's keys, docs/AUTOMAP.md)
const Choice map_corners[] = {{"Top Right", "0"}, {"Bottom Right", "1"}, {"Top Left", "2"}, {"Bottom Left", "3"}};
const Choice map_trails[] = {{"Off", "off"}, {"Recent", "recent"}, {"Full", "full"}};

const Choice hud_fades[] = {{"Off", "off"}, {"Dim", "dim"}, {"Hide", "hide"}};

const Row interface_rows[] = {
    {nullptr, "Menus", "", RowKind::heading},
    {"ui_scale", "Menu Size",
     "Text size in this menu.",
     RowKind::slider, nullptr, 0, 50, 200, 10, "%d%%"},
    {"fast_menu_loads", "Instant Menus",
     "Removes loading screens from ARRANGE ITEMS, CREATURE BOOK, EQUIP INFO and versus mode's menus.",
     RowKind::toggle},
    {"potions_first", "Potions First",
     "Lists potions first in the item use menu.",
     RowKind::toggle},
    {"two_handed_note", "Two-Handed Note",
     "Marks two-handed weapons on the equip screen. They cannot be used with a shield.",
     RowKind::toggle},
    {nullptr, "HUD", "", RowKind::heading},
    {"status_display", "Status Timers",
     "Shows ailments and timed item effects in a row under the health bar. Each icon darkens clockwise as its "
     "time runs out. Off uses the original places at the screen edges.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {"hud_fade", "HUD Fade",
     "Fades the HUD and minimap after a few quiet seconds. They return when you fight, use an item or lose health.",
     RowKind::choice, hud_fades, COUNT(hud_fades), 0, 0, 1, "%d", NEEDS_NATIVE | NEEDS_MODERN | PREVIEW},
    {nullptr, "Map", "", RowKind::heading},
    {"automap", "Automap",
     "Maps areas as you explore. Open the full map with the Map key (M by default).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", PREVIEW},
    {"automap_pause", "Pause While Open", "Pauses the game while the full map is open.", RowKind::toggle,
     nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | SUB},
    {"automap_full_opacity", "Map Opacity", "Opacity of the full map. 100% is solid.",
     RowKind::slider, nullptr, 0, 40, 100, 5, "%d%%", NEEDS_MAP | SUB},
    {"automap_fog_reach", "Reveal Radius",
     "How far the map is revealed around you, in blocks of 16 m. Walls block it.",
     RowKind::slider, nullptr, 0, 1, 6, 1, "%d", NEEDS_MAP | SUB},
    {"automap_trail", "Trail",
     "Shows where you have walked as a lighter floor. Recent shows only your latest steps.",
     RowKind::choice, map_trails, COUNT(map_trails), 0, 0, 1, "%d", NEEDS_MAP | PREVIEW | SUB},
    {"automap_trail_steps", "Trail Length",
     "Steps shown by the Recent trail, at about two per second of walking.",
     RowKind::slider, nullptr, 0, 10, 400, 10, "%d", NEEDS_MAP | NEEDS_TRAIL | PREVIEW | SUB, true},
    {nullptr, "Minimap", "", RowKind::heading},
    {"automap_minimap", "Minimap", "Shows the map around you in a corner of the screen.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | PREVIEW},
    {"automap_minimap_corner", "Position", "Screen corner for the minimap. The top corners place it below the gauges.",
     RowKind::choice, map_corners, COUNT(map_corners), 0, 0, 1, "%d", NEEDS_MAP | NEEDS_MINIMAP | PREVIEW | SUB},
    {"automap_minimap_size", "Size", "Minimap size as a percentage of screen height.", RowKind::slider,
     nullptr, 0, 10, 45, 1, "%d%%", NEEDS_MAP | NEEDS_MINIMAP | PREVIEW | SUB, true},
    {"automap_minimap_zoom", "Range", "How far the minimap reaches, in blocks of 16 m.",
     RowKind::slider, nullptr, 0, 1, 8, 1, "%d", NEEDS_MAP | NEEDS_MINIMAP | PREVIEW | SUB, true},
    {"automap_minimap_opacity", "Opacity", "Opacity of the minimap. 100% is solid.",
     RowKind::slider, nullptr, 0, 20, 100, 5, "%d%%", NEEDS_MAP | NEEDS_MINIMAP | PREVIEW | SUB, true},
    {"automap_minimap_area_name", "Area Name",
     "Shows the world and area name on the minimap's edges. Hidden while the area title shows.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | NEEDS_MINIMAP | PREVIEW | SUB},
    {nullptr, "Extended Stats", "", RowKind::heading},
    {"stats_overlay", "Stats Panels",
     "Shows hidden stats in panels beside item screens. At 4:3, show the panels with the Stats Panels key.",
     RowKind::toggle},
    {"stats_compare", "Compare", "Compares the item with your equipped gear: max HP/MP, attack, defense, "
     "weight and attributes.", RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_STATS | SUB},
    {"stats_special", "Special", "Shows hidden effects such as regeneration, drain or element, plus durability "
     "and repair price.", RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_STATS | SUB},
    {"stats_spoilers", "Spoilers", "How much the panels reveal. Everything includes the weaknesses of creatures you "
     "have not met.", RowKind::choice, stats_spoilers,
     COUNT(stats_spoilers), 0, 0, 1, "%d", NEEDS_STATS | CHEAT},
    {"stats_side", "Panel Position", "Panel placement in widescreen. Both Sides puts Compare on the right and the "
     "rest on the left.", RowKind::choice, stats_sides, COUNT(stats_sides), 0, 0, 1, "%d", NEEDS_STATS | SUB},
    {"stats_scale", "Panel Text Size", "Text size of the stats panels.", RowKind::slider, nullptr, 0, 50, 200, 10,
     "%d%%", NEEDS_STATS | SUB},
    {nullptr, "Map Cheats", "", RowKind::heading, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {nullptr, "Map spoilers, all off by default.", "", RowKind::note, nullptr, 0, 0, 0, 1, "%d", CHEAT},
    {"automap_cheat_reveal", "Reveal Map", "Shows the full map of every area, explored or not.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | CHEAT},
    {"automap_cheat_items", "Items",
     "Shows items on the ground, hidden items (faint), chest contents and possible creature drops.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | CHEAT},
    {"automap_cheat_mechanisms", "Mechanisms", "Shows mechanisms, switches and key slots.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | CHEAT},
    {"automap_cheat_creatures", "Creatures",
     "Shows creatures by name, even those missing from your creature book, and possible spawn points (faint).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | CHEAT},
    {"automap_cheat_secrets", "Secrets",
     "Shows what area scripts change: doors, hidden or removed objects (faint), swapped map blocks and switch "
     "links.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | CHEAT},
    {"automap_cheat_hints", "Hints",
     "Marks hints for puzzles, locks and secrets with a ?. Hover over a marker to read it.",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | CHEAT},
    {"automap_cheat_ids", "Object Ids",
     "Shows each marker's table entry on hover, as \"(object #N in area A)\". Hints refer to these (docs/AUTOMAP.md).",
     RowKind::toggle, nullptr, 0, 0, 0, 1, "%d", NEEDS_MAP | DEV_ONLY},
};

// the controller's button pictures in the prompts (port/ui/pad_glyphs.h)
const Choice pad_glyph_looks[] = {{"Auto", "auto"},
                                  {"PlayStation (Original)", "game"},
                                  {"PlayStation", "playstation"},
                                  {"Xbox", "xbox"},
                                  {"Switch", "switch"}};

// a controller's buttons (port/include/port/control_schemes.h) and sticks (port/include/port/sticks.h)
const Choice controller_layouts[] = {{"Modern", "modern"}, {"Classic (PS1)", "classic"}};
const Choice stick_layouts[] = {{"Tank (PS1)", "tank"}, {"Twin-Stick", "twin"}};
const Choice stick_turn_speeds[] = {
    {"1x (PS1)", "100"}, {"1.5x", "150"}, {"2x", "200"}, {"2.5x", "250"}, {"3x", "300"}};

const Row controls_rows[] = {
    {nullptr, "Controller", "", RowKind::heading},
    {"controller_layout", "Controller Layout",
     "Modern puts the hands on the triggers, magic on the shoulder buttons and quick items on the D-pad. Classic is the "
     "PS1 layout. Changing the layout resets controller buttons.",
     RowKind::choice, controller_layouts, COUNT(controller_layouts)},
    {"pad_glyphs", "Button Prompts",
     "Button icons shown in prompts. Auto matches the connected controller.",
     RowKind::choice, pad_glyph_looks, COUNT(pad_glyph_looks)},
    {nullptr, "Sticks", "", RowKind::heading},
    {"stick_controls", "Stick Controls",
     "Tank uses the left stick to walk and turn and the right stick to look up and down. Twin-Stick uses the left stick "
     "to walk and strafe and the right stick to turn and look.",
     RowKind::choice, stick_layouts, COUNT(stick_layouts)},
    {"stick_turn_speed", "Turn Speed", "How fast the right stick turns and looks.", RowKind::choice,
     stick_turn_speeds, COUNT(stick_turn_speeds), 0, 0, 1, "%d", NEEDS_TWIN_STICK | SUB},
    {"stick_invert_x", "Invert Right Stick X", "Pushing the right stick left turns right.", RowKind::toggle, nullptr,
     0, 0, 0, 1, "%d", NEEDS_TWIN_STICK | SUB},
    {"stick_invert_y", "Invert Right Stick Y", "Pushing the right stick up looks down.", RowKind::toggle},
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
        return "Requires Frame Interpolation.";
    }
    if ((row.needs & NEEDS_CRT_CUSTOM) && !is("crt", "custom")) {
        return "Requires CRT Filter set to Custom.";
    }
    if ((row.needs & NEEDS_TWIN_STICK) && !is("stick_controls", "twin")) {
        return "Requires Stick Controls set to Twin-Stick.";
    }
    if ((row.needs & NEEDS_SHARP) && !is("filter", "sharp")) {
        return "Requires Texture Filter set to Sharp.";
    }
    if ((row.needs & NEEDS_TEXELS) && !is("filter", "sharp") && !is("filter", "nearest")) {
        return "Requires Texture Filter set to Sharp or Nearest.";
    }
    if ((row.needs & NEEDS_RUN) && is("run_button", "0")) {
        return "Requires Run Button.";
    }
    if ((row.needs & NEEDS_MAP) && is("automap", "0")) {
        return "Requires Automap.";
    }
    if ((row.needs & NEEDS_MINIMAP) && is("automap_minimap", "0")) {
        return "Requires Minimap.";
    }
    if ((row.needs & NEEDS_TRAIL) && !is("automap_trail", "recent")) {
        return "Requires Trail set to Recent.";
    }
    if ((row.needs & NEEDS_STATS) && is("stats_overlay", "0")) {
        return "Requires Stats Panels.";
    }
    return nullptr;
}

} // namespace menu
