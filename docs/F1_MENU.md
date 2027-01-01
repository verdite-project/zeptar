# The F1 menu

Two menus share the settings below:

- **The player menu** (F1): the other ports' layout (sections left, rows, help right, keys under the window) in the
  game's own look, its stone, window frame, title letters and sound bar read off the disc, its text in one readable font
  (Cabin), laid out with RmlUi. Every setting a player needs, the key bindings and the Guide; no developers' tools. Section 2a.
- **The developers' menu** (Shift+F1): the Dear ImGui overlay this page describes from section 1 on, with every row
  and the Tools tab.

The developers' menu is an overlay over the game with every setting of the settings file, changed live and saved at once, and a Tools tab
for playtesting (save states, quick saves, the teleport, the frame time). Dear ImGui with its SDL3 and OpenGL 3
(or, with `gpu = vulkan`, Vulkan: port/ui/menu_gpu.h) backends (`third_party/imgui`, release 1.92.9b, as KF4 holyland vendors it), drawn into the window after the game's
picture in both renderers.

## 1. Use

| Input | Does |
| --- | --- |
| F1, or a controller's L3 + R3 together | the player menu: open / close (section 2a) |
| Shift+F1 | the developers' menu: open / close (F1 closes it too) |
| Escape, Start, or B (with no list open) | close |
| mouse | click, scroll; the cursor is shown while the menu is open |
| arrows / d-pad, Enter / A, Escape / B | move, change, back (Dear ImGui's navigation) |
| Ctrl+Tab / Ctrl+Shift+Tab, L1 / R1 | next / previous tab |
| F11 (the Full Screen key), Alt+Enter | fullscreen, as always |

While the menu is open the game sees no input (`menu_pad_filter`: no buttons; a button still held when it closes is
the game's again only once let go), fast forward does nothing, and the F2..F10 keys are the menu's (its Tools tab has
them). The help of the row under the mouse or the keyboard / controller focus is shown under the tabs; a row that
cannot apply now is greyed with the reason in its help.

### Settings that went

A row is a choice reasonable players make differently. A setting nobody gains from turning off is no row, and no
preset sets a value the menu does not show. On 2026-12-26 these went; an older file's lines for them are read without a
word and left out when it is next written (`render.c`, `retired_keys`):

| Setting | What happens instead |
| --- | --- |
| Mouse in Menus, Low-Latency Mouse | always on ([CONTROLS.md](CONTROLS.md) sections 3 and 4) |
| Camera Prediction | gone: it could overshoot |
| Smooth Texture Animation | on with Frame Interpolation |
| Reduce Pop-In, Dithering, Inscription Dimming | on, but in the PS1 look |
| Movie Filter | sharp bilinear; nearest in the PS1 look |
| Sharpness, 2D Filter | the crispest; nearest |
| Magic Attack Display, Two-Handed Note, versus mode's Button Prompts | always on |
| Reveal Radius, Trail Length, Area Name | 3 blocks; 60 steps; shown |
| Item Stats: Compare | on with Item Stats |
| Pause While Open (this menu's) | always, but for the developers' Run While Open |

Versus mode's Opponent is chosen on its setup page only (`versus_opponent` stays in the file).

### Pausing

The game **holds still while the menu is open**, because it is hard and the menu takes its input away (a creature
would hit a player who cannot move). The developers' menu alone can let it run on (Tools > Run While Open, for the
session, never saved). The pause is outside the game: `platform_vblank` (on the
host's stack, at the end of a vblank) loops presenting pictures with the menu until it closes, then starts the
real-time pacing over. The game's vblank is simply not counted meanwhile, so its 20 Hz ticks, its timing and its state
never see the pause; the sound device is paused with it (`audio_device_pause`, the queue kept). A save state, quick save
or teleport asked for in the menu ends the pause until it is taken (the game must reach its safe point or its frame
hook). Headless runs never pause (the screenshots, the tests). With Run While Open the game runs
on under the menu without input.

## 2. Tabs and settings

Every key `set_option` (`port/render/render.c`) handles is a row, except `display_hz` (headless tests only). All apply
live; none needs a restart.

| Tab | Heading | Row | Key | Values | Live |
| --- | --- | --- | --- | --- | --- |
| Display | Window | Fullscreen | `fullscreen` | 0, 1 | yes (window) |
| | | Window Size | `window` | maximized, 960x720 .. 3840x2160 | yes: the window is maximized or resized (and shown as a window) |
| | | Aspect Ratio | `aspect` | auto, 4:3, 16:10, 16:9, 21:9, 32:9 | yes (native, modern) |
| | Frame Rate | Frame Interpolation | `interpolate` | 0, 1 | yes (native; also in the PS1 look) |
| | | Frame Cap | `frame_cap` | none, 20 .. 360 | yes (native, interpolating) |
| | | V-Sync | `vsync` | 0, 1 | yes (window) |
| | | FPS Counter | `show_fps` (new) | 0, 1 | yes: over the MP gauge, also with the menu closed ([ON_SCREEN.md](ON_SCREEN.md)) |
| | Retro Effects | PS1 Look | `ps1_look` | 0, 1 | yes (native; the picture only: the rows under Frame Rate stay usable, [M2_HIGHFPS.md](M2_HIGHFPS.md) section 10) |
| | | CRT Filter | `crt` | off, subtle, strong, custom ([M2_FEATURES.md](M2_FEATURES.md) section 12) | yes (native, the PS1 look too) |
| | | Scanlines, Phosphor Mask, Curvature, Glow | `crt_scanlines`, `crt_mask`, `crt_curvature`, `crt_glow` | 0..100 | yes (native, CRT Filter Custom) |
| | | Mask Type | `crt_mask_kind` | aperture, slot, shadow | yes (native, CRT Filter Custom) |
| | Advanced | Graphics API | `gpu` | gl, vulkan | yes: the window opens again on the other API before the next picture ([VULKAN.md](VULKAN.md)). Greyed out in a build without Vulkan |
| | | Renderer | `renderer` | native, oracle | yes: the next picture; switching to the oracle shows one black picture (it had not drawn the frame on screen) |
| Graphics | Rendering | Internal Resolution | `scale` | the window's, 1x..9x 240 lines | yes (native, modern) |
| | | MSAA | `msaa` | off, 2x, 4x, 8x | yes (native, modern) |
| | | Supersampling | `supersample` | off, 2x, 3x, 4x | yes (native, modern) |
| | Filtering | Texture Filter | `filter` | nearest, bilinear, 3point, sharp, bicubic | yes (native, modern) |
| | | Texture Debanding | `texture_deband` | 0, 1 | yes (Texture Filter Sharp or Nearest; [M2_LIGHTING.md](M2_LIGHTING.md)) |
| | | Anisotropic Filtering | `texture_aa` | 1 (off), 2, 4, 8, 16 | yes (native, modern) |
| | View | Field of View | `fov` (new) | 40 .. 110 degrees, measured at 4:3; 56 is the PS1's | yes: while dragging (native, modern) |
| | | Draw Distance | `draw_distance` | 1x .. 16x (the fog moves out with it) | yes (native, modern) |
| | | Shield Size | `shield_size` (new) | 60..100 % | yes: while dragging (native, modern; display only; [M2_FEATURES.md](M2_FEATURES.md)) |
| | | Transparent Shield | `shield_ghost` (new) | 0, 1 | yes (native, modern; display only) |
| | Lighting | Ambient Occlusion, Deeper Shadows | `ssao`, `darkness` | 0..100 | yes: while dragging (native, modern; [M2_LIGHTING.md](M2_LIGHTING.md)) |
| | | Smooth Shading | `smooth_shading` | 0, 1 | yes (native, modern) |
| | | Fog Shape | `fog_shape` | planar, radial | yes (native, modern) |
| | Post-Processing | Vignette, Film Grain | `vignette`, `film_grain` | 0..100 | yes: while dragging (native, modern) |
| | Visual Fixes | Geometry Fixes | `geometry_fixes` (new) | 0, 1 | yes (native, modern; the picture, and a stair it evens out; [GEOMETRY_FIXES.md](GEOMETRY_FIXES.md)) |
| Audio | Volume | Master Volume | `volume` (new) | 0..100 % | yes: heard while dragging (on the device's samples; `--dump-audio` keeps the full level) |
| | | Music | `music_volume` (new) | 0..100 % | yes: heard while dragging (in the mix: [AUDIO.md](AUDIO.md) "Volume") |
| | | Sound Effects | `sfx_volume` (new) | 0..100 % | yes: heard while dragging (in the mix) |
| | | Movies and Voices | `video_volume` (new) | 0..100 % | yes: heard while dragging (in the mix) |
| | | Mute Footsteps | `mute_footsteps` (new) | 0, 1 | yes: the player's own steps from the next one on ([AUDIO.md](AUDIO.md) "Mute Footsteps") |
| Controls | Keyboard | Instant WASD (new) | `instant_wasd` | 0, 1 | yes: the next tick ([CONTROLS.md](CONTROLS.md) "Instant WASD") |
| | Controller | Controller Layout | `controller_layout` | classic (Original), souls (Modern), souls_triggers (Modern (Triggers)) | yes: the next vblank; the controller slots of Key Bindings become the layout's, and a modern layout turns Twin-Stick Controls on ([CONTROLS.md](CONTROLS.md) sections 1 and 5) |
| | | Japanese Controls (new) | `japanese_controls` | 0, 1 | yes: the next vblank; A and B change places in Key Bindings ([CONTROLS.md](CONTROLS.md) section 1) |
| | | Twin-Stick Controls, Turn Speed, Invert Right Stick X, Invert Right Stick Y | `stick_controls`, `stick_turn_speed`, `stick_invert_x`, `stick_invert_y` | tank, twin; 100..300 %; 0, 1 | yes: the next tick ([CONTROLS.md](CONTROLS.md) section 5) |
| | | Button Prompts (new) | `pad_glyphs` | auto, playstation, xbox, switch | yes: the next picture (see "Controller looks") |
| Gameplay | Speed | Game Speed | `game_speed` | 80..200 %; 100, the default, is a typical PS1 speed, 133 the PS1's limit | yes ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Run Button (the developers' menu alone) | `run_button` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Walk Speed (the developers' menu alone) | `walk_speed` (new) | 50..100 % | yes, with Run Button |
| | Doors and Loading | Seamless Doors | `seamless_doors` (new) | 0, 1 | yes (native, modern; [SEAMLESS.md](SEAMLESS.md)) |
| | | Auto Unlock | `auto_key` | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Skip Blackout | `skip_area_blackout` (new) | 0, 1 | yes (native, modern; display only; [GAMEPLAY.md](GAMEPLAY.md)) |
| | | Instant Menus | `fast_menu_loads` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md) "No loading screens in the pause menu") |
| | | Quick Interactions | `quick_interactions` (new) | 0, 1 | yes: the next tick, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | Enemies | Enemy Tracking (new) | `enemy_tracking` | off, auto | yes: the next tick, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Shot Leading (new) | `shot_leading` | 0, 1 | yes: the next shot ([GAMEPLAY.md](GAMEPLAY.md)) |
| | Bug Fixes | Weapon Elements, Focus and Speed Gauges | `fix_weapon_element`, `fix_focus_speed` | 0, 1 | yes ([STATS.md](STATS.md)) |
| | Versus Mode | Round Time | `versus_time` (new) | 30 s (the PS1's), 45, 60, 75, 99, no limit | from the next round |
| | | Player 1 Damage, Player 2 Damage | `versus_damage_1p`, `versus_damage_2p` (new) | 10..400 % | yes |
| | | Balanced Creatures | `versus_balance` (new) | 0, 1 | from the next round |
| | | 2D Controls | `versus_2d` (new) | 0, 1 | yes |
| Interface | HUD | Status Timers | `status_display` (new) | 0, 1 | yes (native, modern; display only; [AUTOMAP.md](AUTOMAP.md) "The minimap and the status icons") |
| | | HUD Fade | `hud_fade` (new) | off, dim, hide | yes (native, modern; display only; [ON_SCREEN.md](ON_SCREEN.md)) |
| | Map and Minimap | Automap, Pause While Open, Map Opacity, Trail, Minimap, Position, Size, Range, Opacity | `automap`, `automap_*` | see [AUTOMAP.md](AUTOMAP.md) | yes |
| | Item Screens | Potions First | `potions_first` | 0, 1 | yes, either renderer, not part of the PS1 look |
| | | Item Categories | `item_categories` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Merged Equipment | `merged_equipment` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Item Stats | `stats_overlay` (new) | 0, 1 | yes, native renderer ([STATS.md](STATS.md)) |
| | | Special | `stats_special` (new) | 0, 1 | yes |
| | | Spoilers | `stats_spoilers` (new) | 0, 1, 2 | yes |
| General | Menu | Menu Size | `ui_scale` (new) | 50..200 % (the developers' menu: over the display's scaling; the player menu: its rows' and help's text) | yes |
| | | Language | `menu_language` (new) | auto, en, ja | yes ("Languages" below) |
| Tools | | Save / Load (F2 / F4) | | the save slot's number and its newest quick save's time | the keys' own functions (`port_quick_request_save` / `_load`) |
| | | Teleport: Area, Place, Teleport (F9 / F10) | | every area's arrival points | `port_teleport_select` + `port_teleport_go` |
| | | Copy Position, Paste Position | | where you stand, to and from the clipboard (one line: `area 0 pos 250160 263616 258048 heading 3072  # SHADOW TOWER (load: Shift+F1 > Tools > Paste Position)`) | `port_teleport_exact` |
| | | Performance | | pictures a second, mean and worst frame time, a graph of the last 240 pictures | |
| | | Debug View | `debug` | none, vram | yes (native) |

Load State, Quick Load, Teleport and Paste Position close the menu (the player then sees where they went); the saves leave it open.
A change is written into the settings file at once (`render_settings_save`): only the keys the menu changed, each on
its own line where the file has it (its comment after the value kept), the others added at the end of the general part
(before `[controls]`, under the default file's comment for the key); every other line stays as it was. The file's
layout is [M2_FEATURES.md](M2_FEATURES.md)'s "The settings file's layout". The footer says "Saved to ...". Headless runs have no settings file unless `--render-settings FILE` names one,
so a change there is applied and not saved.

## 2a. The player menu

Laid out as the other ports' player menus are (KF4 holyland, citadel, verdite1: the shared standard), in Shadow
Tower's own look, that of its equip info and creature book pages: dark panels set into stone, in the game's window
frame. One window over a dark shade, centred:

- **Left**: the port's name, the sections (the open one in orange; a gap before Gameplay, Guide and
  Quit), and the build at the foot (`Zeptar <git describe>`, set when CMake configures: `ZEPTAR_BUILD`).
- **Middle**: the section's name, then its rows in groups, each under an orange heading. Labels start at one x
  and values end at another, whatever the row. An option of the row above it (`SUB`) is set in, and dimmed while that row
  is off. The focused row has a thin orange outline (the shops' and the equip info's cursor); a choice, number or
  On / Off shows the game's cursor arrows either side of its value, none on a side with nothing further.
- **Right**: the help column, at every window shape: the row's label, its whole help, and a note (why the row is dimmed now, a key
  another action shares). A dimmed row is skipped by the cursor; the pointer over it shows its help and why.
  Key Bindings has no help column (its notes are over the rows); the Guide puts its topic's page there, wider
  ("The Guide" below).
- **Under the window**, at its right end as in the game's shops: the keys for what can be done now, as pictures
  (below). The setup's Lighting page has them inside its panel.

The window is 576 x 320 dp, in whole 16-dp tiles, the keys' 16 dp under it. The dp is fitted to the picture as holyland's and verdite1's menus
fit theirs: the window and a margin (600 x 360 dp) as large as fits, so 2 screen pixels at 720 lines, 3 at 1080 and 4
at 1440 on a wide picture; a 4:3 picture fits by its width (1440x1080: 2.4), and the window is higher there, up to
432 dp, with the same layout and help column as on a wide one. Only a window under 600 x 360 pixels gets a smaller window. Changes apply and save at once (`menu_apply`, `port_controls_save`); nothing is
said when a change is saved, only when it could not be (right of the section's name, in the warning colour).

The sections, in the order the other ports have them where they share one: **Display, Graphics, Audio, Controls, Key
Bindings, Gameplay, Interface, General, Guide, Mods, Report a Problem**, **Cheats** once unlocked (below), and **Quit**. The
settings are the same tables as the developers' menu's (`port/ui/menu_tables.cpp`), less the rows marked `DEV_ONLY`
(the renderer, the automap cheats' ids), the rows marked `CHEAT` (in Cheats only) and the Tools tab.

| Section | Headings and rows |
| --- | --- |
| Display | Window; Frame Rate; Retro Effects (PS1 Look, CRT Filter); Advanced (Graphics API) |
| Graphics | Rendering (Internal Resolution, anti-aliasing); Filtering; View (with the shield's look); Lighting; Post-Processing; Visual Fixes |
| Audio | Volume |
| Controls | Mouse; Controller (its layout, prompts and sticks); Menu Keys (the keys in the game's menus, named from the bindings as they are now) |
| Key Bindings | Defaults; the actions in groups, under the columns Keyboard and Mouse, and Controller ("Key Bindings" below) |
| Gameplay | Speed (Game Speed); Doors and Loading; Bug Fixes; Versus Mode |
| Interface | HUD (Status Timers, HUD Fade); Map; Minimap; Item Screens (Potions First, Item Categories, Item Stats) |
| General | Save Slot; Menu (Menu Size); Updates; Setup (Run Setup, [PRESETS.md](PRESETS.md)): "General", below |
| Guide | how the game works, with the true numbers (`port/ui/guide.h`, "The Guide" below) |
| Mods | the mods found, each on or off, their settings, and the mods folder ([MODS.md](MODS.md)) |
| Report a Problem | Create Report ([PROBLEM_REPORTS.md](PROBLEM_REPORTS.md)) |
| Quit | Quit to Desktop, below |

While a newer release is known the sidebar's foot says "Update: v0.2.0" under the build.

Within a page the most used group comes first and the advanced one last, an option of another directly under it.

The section ids for `--ui-open` / `--ui-shot` are `display, graphics, audio, controls, bindings, gameplay, interface,
general, guide, mods, report, quit`, and `cheats` while it is shown. The sections that were folded into others on 2026-12-19
keep their ids: `framerate` opens Display at Frame Rate, `map` Interface at Map, `updates` General at Updates and
`menu` General at Menu (`section_aliases`, `port/ui/player_rows.cpp`). `setup` and `setup-PAGE` (welcome, lighting,
controls, display, audio, gameplay, interface, ready) open the first-start setup's pages.

### General

The rows are the player menu's own (`port/ui/general_rows.cpp`); the developers' menu has the slot's keys and Pause
While Open in its Tools tab.

**Save Slot** (the slots of [SAVE_STATES.md](SAVE_STATES.md)):

- **Save Slot** lists every slot by name, the current one marked, and New Slot after them; the help and the note
  under it give the slot's newest save, its place and time. It is a choice for the rows below it, not a switch: the
  game, the map, F2, F4 and the save points go on with the current slot, and the menu opens on the current slot again.
- **Quick Save** saves as F2 does, in the chosen slot. It is greyed for another slot that holds saves (that
  playthrough's ring would lose its oldest), and before a game is started. In New Slot it makes the slot, which becomes
  the current one.
- **Quick Load** loads the chosen slot's newest quick save as F4 does, and makes that slot the current one, as the Load
  screen does. Greyed without a quick save.
- **Earlier Save** and **Load Earlier Save** do the same for the ring's two older quick saves.
- **Open Saves Folder** opens `<data>/saves` in the file manager.

A quick save or load closes the menu: the game must run on to its frame hook.

**Updates** ([LAUNCHER.md](LAUNCHER.md), "Updates"): what is known, **Check for Updates**, **Update** and **Skip This
Version**. The last two are greyed, with the reason in the help, unless a newer release is known. Check for Updates is
greyed in a developer's build, without the launcher, while it checks and for a minute after.

### Quit

Quit to Desktop ends the game as closing the window does. It takes two presses: the first turns the row into "Press
Again to Quit" for 5 seconds, and the second counts from 0.4 seconds after it, so neither a double click nor a held key quits.
Moving to another section or closing the menu takes the question back. Holyland's quits at once.

### The Guide

A reference page, not settings: what the item stats show and how the game works out its figures, from the decomp
(docs/STATS.md, "The game's formulas"). None of the other ports has one; it follows their help column. One source,
`port/ui/guide.cpp`, feeds both this section and the developers' menu's Guide tab (`stats_guide_tab`).

- **Topics down the rows** (a narrow 106 dp panel), short Title Case names: Item Stats, Attributes, Combat Stats,
  Damage, Elements, Gear Effects, Ailments, Gauges, Durability, Weight, Soul Pods. The focused topic's **page** takes
  the help column's place, wider (from 228 dp to the window's right edge).
- **A page**: the topic's title (bold), a one-line summary, then short parts under bold
  subheadings, each bullets or a small table (a label column, its values, a thin rule between rows). Important numbers stand out in a light tan, sparingly. The headings' sizes follow Menu
  Size with the reading text (em units), so 100% to 200% keep their proportions. The attribute, element and damage
  kind names come off the disc (the elements and kinds in Title Case); keys are the key and button pictures of the
  binds in use (the controller's after a controller press), so they follow Key Bindings.
- **Moving**: Up and Down (the d-pad, the left stick) go down the focused topic's page, three lines at a time, and past
  its end on to the next topic; up it, and past its top to the topic before. A page that fits its column has nothing to
  scroll, so they go straight on. The page follows the topic at once (the pointer too). The mouse wheel over the page
  scrolls it at any time. Z / C and LB / RB change section as anywhere.
- **The words** follow the UI copy rules (short sentences, standard terms, no colon-then-list). The markup each topic
  is written in (summary, subheading, bullet, table row, `{A0}` names, `{K:stats}` keys, `*marks*`) is described in
  `port/ui/guide.h`; `st_guide_test` checks every topic against it.

### Cheats

The cheats and spoilers are hidden from players until they ask for them, as holyland hides its Cheats tab
(holyland `port/ui/player_ui.cpp` `click_logo`, `LOGO_CLICKS_FOR_CHEATS`; `docs/port/PLAYER_UI.md` "Cheats is
hidden until the player clicks the Holyland logo five times"). The same rules here, on the Zeptar logo at the top of
the sidebar:

- **Five clicks in a row**, each within 1.5 s of the last (a later click starts the count again), show the
  **Cheats** section, before Quit. Five more hide it again.
- **Feedback**: each click lights the logo toward white for 250 ms and makes the menu's cursor sound; the fifth
  lights it for 700 ms with the confirm sound.
- **Kept** in settings.ini (`cheats_shown = 1`), so it stays shown at the next start.
- **The mouse only**: holyland has no key or button for it, nor does this.
- **Unlocking turns nothing on**: Cheats holds the rows as they were (all off by default). Hiding it again leaves
  them as they are.
- **What it holds**, in order ([GAMEPLAY.md](GAMEPLAY.md), "Cheats", says what each does in the game):
  - **Player**: Invincible, Enemies Ignore You, Infinite MP and Move Speed, off at every start, never saved.
  - **Give**: Restore HP and MP, Repair Equipment, All Equipment, All Items, Max Stats, Give Everything. They are
    applied when play resumes; the help column says so, then what was done.
  - **Teleport**: Area (every area with an overlay, by its name on the disc, with its number where several share one),
    Place (its arrival points: from which area, the start, or by an exit) and Teleport, which closes the menu and goes
    there: the Tools tab's and F10's teleport (`port/include/port/quicksave.h`), with a list of its own. Dimmed until a
    game has been started or loaded.
  - **Map** and **Item Stats** (the shared rows marked `CHEAT`; dimmed while the automap or the item stats are
    off): the automap's Reveal Map, Items, Mechanisms, Creatures,
    Secrets and Hints (the guide's hand-written hints), and the extended stats' Spoilers (its last level names
    creatures' weaknesses before you meet them). No other section shows them. The developers' menu (Shift+F1) shows
    them in its Interface tab.

  Then Filming and the Cinematic Camera, below.

#### Filming

For recording: a take without the game's figures in it. All of them off at each start and never saved
([GAMEPLAY.md](GAMEPLAY.md), "Filming", says how each works):

| Row | Range | Does |
| --- | --- | --- |
| Film Mode | Off, On | the Cinematic Camera, Hide HUD, Invincible, Infinite MP and Enemies Ignore You together |
| Hide HUD (H) | Off, On | no gauges, icons, damage numbers, minimap, notices or FPS counter |
| Hide Hands | Off, On | no hands, weapons or shield |
| Freeze World (N) | Off, On | creatures, objects, items and shots hold still; you and the camera move |
| Slow Motion | 25% to 100% | the game slower, the camera and the music not |

H and N work while the Cinematic Camera cheat is on.

#### Cinematic Camera

KF4 Holyland's cheat (its `port/platform/cinematic.c`, `game/cinematic.c`): a free camera that flies through walls,
with the HUD and the hands hidden. Rows of the player menu's own (`port/ui/player_rows.cpp`), off at each start
and never saved, the settings neither:

| Row | Range | Default |
| --- | --- | --- |
| Cinematic Camera | Off, On | Off |
| Flight Speed | 100 to 6000 units a second (a map cell is 4096) | 2000 |
| Move Smoothing | 0.05 s to 2.00 s | 0.35 s |
| Look Smoothing | 0.05 s to 2.00 s | 0.25 s |
| Camera Sway | 0% to 100% | 0% |
| Path Time | 1 s to 120 s | 10 s |
| Remove Last Mark, Clear Marks | | |

The rows under the first are dimmed while the cheat is off (the marks' while the area has none). The keys are bindings ([CONTROLS.md](CONTROLS.md)), in a group at
the end of Key Bindings that is listed only while the cheat is on: V starts and ends the flight (a controller's mute
or share button), the walking keys move where the camera looks, the mouse or the right stick looks, X and Left Ctrl
(RB and LB; Y and X in the Original layout) rise and sink, Left Shift (A) is four times as fast.
The controller's sticks are the camera's in flight, in both stick layouts, with the player's inverted axes; a stick still
pushed as the flight ends walks the player only once it is let go and pushed again. Let go means inside the dead zone, not
exactly 0, where a real stick hardly ever rests; the camera has a dead zone for the same reason (test `cinematic_sticks`).

**The player stays.** Holyland moves its player along and lets them land where the flight ends. Shadow Tower ties
floors, falls, warps, scripts and the creatures' spawn zones to where the player stands, so here the player never
moves: the game's viewer holds the camera only while the picture is drawn (`game/st_cinematic.c`), and everything the
drawing changed goes back at the next vertical blank. The flight's end is a cut back to the player's own eyes.
A save, quick save or save state made in flight holds the player where they stand. The creatures still act towards
the player, who takes no damage meanwhile (`harm_off_begin`, `harm_off_end`). The guard ends with the flight: a
creature beside the player can hit them the moment it is over.

**What ends a flight**: the key, the cheat turned off, an area change or teleport, a loaded save or state, a lift or
door scene, a shop or dialogue, a fall, a death. The menus and the pause do not; the camera waits where it is. With
the player out of NORMAL play a flight does not start.

**What is drawn**: every room of the area the player is in, at any distance from them, by the fog around the camera.
A wall has only its room side, so from outside a room the near walls are open; outside the map it is black. Not drawn:

- other areas (not in memory);
- creatures of other spawn zones than the player's (the game keeps them asleep and unloaded), so far rooms may be empty;
- past the retail limits, 12 creatures and 96 objects at once.

The light is the player's place's (the game keeps one for the whole picture). Sounds are heard from the camera.
Models the flight makes the game load stay loaded, so a creature seen from the air may have faded in already.
Motion is smooth at any frame rate: the camera is stepped once a tick and drawn along a curve through the ticks'
places and speeds ([M2_HIGHFPS.md](M2_HIGHFPS.md)), at most one tick behind the keys. The oracle renderer still
shows the HUD and the hands.

Tests: `st_cinematic_test` (the easing and the in-between pictures), `cinematic_keys`, `cinematic_wall`,
`cinematic_quick_save`, and in the comparison build `cinematic_state` (`cmake/cinematic_check.cmake`: each says what
it checks).

The help column shows the focused row's label, its whole help from the shared tables (what the developers' menu
shows; a row of the player menu's own has its own), and a note: why the row is dimmed now, that it takes effect at the
next start, or which of its keys another action also has.

The rows' and the help's text is 7.5dp at Menu Size 100%, in 15dp rows: at 2560x1440 that is 30 pixels of text in
60-pixel rows, as verdite1 and holyland draw theirs (31 in about 62). Menu Size scales this text (`size_text` in
`player_menu.cpp`), not the window, which already fills the picture; the title, sections and prompts around it follow
within what fits their places, and past 140% the values' column is wider (`body.large`). At 50% to 200% no text is
under 10 pixels high or over twice its size at 100%; under 720 lines it is a little larger than its share, so it stays
readable.

Every button picture (the key bar, the hint, the binding slots) sits on its line's top (`vertical-align: top` on `kc`),
and the words beside it are on a 16dp line, as high as the picture, so they share its middle.

In flight, besides (`port/platform/cinematic.c`):

- **Zoom**: the wheel, or `]` and `[`: from half to eight times the setting's view, eased over Look Smoothing. Each
  flight starts at the setting's own.
- **Camera Sway**: the slow drift and small shake of a hand holding the camera, under 1.5 degrees at 100%.
- **The camera path**: C adds a mark where the camera is (its place, view and zoom), Space flies it: from the first mark
  through each of the others in a smooth curve at an even pace, starting and stopping softly, in Path Time. Space again
  stops it where it is. Each area has one path, of up to 64 marks, kept in `camera_paths/area_NN.txt` in the data folder
  (`mark X Y Z YAW PITCH ZOOM`, a line each), so a take can be flown again. No notice shows while it is flown.
- **Land Here**: G ends the flight and puts the player down where the camera is, looking the same way but level, after
  the game's own short fade. They fall to the floor unhurt; where there is none they come back to where they stood.

### Button pictures

Every key, mouse button and controller button a prompt shows is drawn in the game's own style, as its BUTTON
configuration draws a controller: small grey pixel buttons (`port/ui/button_art.h`). The F1 menu, Key Bindings, the
setup, the Load and Save screens, the Guide, the hint, the automap and versus mode all show the same pictures.

**The template.** The game has no button without a mark, so the blanks are made from the ones it has, at run time from
the player's disc (the program and the repository carry none of it): the round one from Triangle, Circle, Square and
Cross (at each pixel, what the buttons without a mark there show), the plate from L1, L2, R1 and R2 (under the letters,
the shading between the rows above and below). A plate is made any width. Everything else is drawn on these:

- **Controllers**: `pad_glyphs.cpp`'s `buttons` table, a line for each button with its picture in each look. A round
  button takes a sign (`button_art.cpp` `signs`, eight rows, in the four shades of the game's own symbols), a plate pale
  letters (dark ones, as on the game's own plates, are hard to read there). The D-pad is the game's four direction keys in every look.
- **Keys**: a plate as wide as on a keyboard. `key_caps.cpp` says what a key reads: an entry for the keys whose label is
  not their name, else the name in capitals, six letters at most (a number at its end kept: International 1 is INTE1).
- **The mouse**: a small body in the same greys, the button lit in the game's orange (the wheel's directions as arrows).

The letters are our own (`button_letters.cpp`), seven rows as on the game's plates, and cover ASCII, which is all SDL's
key names use. A picture is 16 game pixels high with its button in the middle, so pictures and words share a line. A key
with two actions is tinted red in Key Bindings. The names `blank-round` and `blank-plate:W` give the template itself.

To add a controller family: a `PadLook`, a column in `buttons` and any new `signs`. Tests: `st_button_art_test` (the
blanks recovered from a made-up page, every button's picture), `st_player_menu_test` (which picture each binding has).

### Controller looks

On `auto`, once a controller was used last (any button pressed, or one connected at the start or later), every prompt
shows its buttons, and a key press or the mouse turns them back to keys (`player_menu::note_device`). With a look chosen
by name the prompts always show that controller's buttons, whatever is in use (`shows_pad`). The look (`port/ui/pad_glyphs.h`;
Controls > Button Prompts, `pad_glyphs`):

| Setting | Draws |
| --- | --- |
| `auto` (default) | the look of the controller pressed last (SDL's `SDL_GetGamepadTypeForID`; none pressed yet: the first one connected): a PlayStation's (PS3/4/5), a Switch's (Pro, Joy-Cons), any other (Xbox, Steam Deck, generic, none known) the Xbox look |
| `playstation` | the game's own buttons from the disc; SELECT, START, L3 and R3 drawn. `game`, an older version's word, is read as this |
| `xbox` | A green, B red, X blue, Y yellow; LB, RB, LT, RT; View and Menu |
| `switch` | B, A, Y, X in the Super Famicom's colours (yellow, red, green, blue); L, R, ZL, ZR; minus and plus |

The buttons keep their jobs whatever the look: SDL names them by place, so the game's CROSS is the bottom face button
on every controller and shows as Cross, A, or a Switch's B (CIRCLE: Circle, B, or a Switch's A; SQUARE: Square, X, Y;
TRIANGLE: Triangle, Y, X; L1: L1, LB, L). Each screen's prompts' look is logged when it changes (`[menu] menu prompts:
switch`, `[automap] prompts: xbox`).

| Input | Does |
| --- | --- |
| Up / Down, W / S, d-pad, left stick | the row before / after (headings and notes are skipped, as are dimmed rows); held: again after 350 ms, then every 85 ms. The page scrolls with the focus; the first and the last row bring the page's top and end into view with them. On the Guide they scroll the topic's page first |
| Left / Right, A / D | a choice's previous / next, On / Off, a number's step, a binding's slot |
| Enter, keypad Enter, Space, E / A | a choice: opens its list; On / Off: turns it over; an action: does it; a binding: waits for its key |
| Delete / X, a right click on a slot | empties a binding's slot |
| Z / C, Page Up / Down / LB / RB | the previous / next section |
| Escape, Backspace, Tab / B, a right click | closes the open list, else the menu; Start closes it |
| the mouse | moving it onto a row moves the focus there (a pointer at rest does not, whatever scrolls under it), a click confirms (on a row's arrow: steps), the wheel scrolls; on a number's bar, see below |

W A S D, E, Z / C and Back's keys are the Menus group of Key Bindings, so they follow what the player binds there
(`key_input`); Enter, Escape, the arrows, Delete, Page Up / Down and the controller's D-pad, A, B and Start are fixed.

### What the mouse is over

Everything that can be clicked lights a little while the pointer is on it, as holyland's menu does (`:hover` in
`port/ui/res/menu.rcss`): a section's text (the open one stays orange), a row's arrows, a slider's bar and knob, a key
binding's slots, a list's choices, and a scrollbar's thumb. The rows, the Guide's topics and the setup's cards take the focus
when pointed at, which lights them. The key bar of the F1 menu only names keys and cannot be clicked, so it has none. Test: `player_menu_hover` (the picture with the pointer on a section differs, and only there).

### The mouse on a slider

Every number row's bar takes the mouse (`MenuModel::press_number`, `drag_number`, `release_number`;
`PlayerRows::drag`, `drag_end`): a press on the bar gives the row the focus and sets the value under the pointer (one
cursor sound when it changed); while the button is held the value follows the pointer's x wherever it goes, off the
bar and over other rows (the focus stays, the bar's ends hold beyond them); the release, anywhere, keeps it. A live
row (the volumes, Game Speed, and every slider the picture shows, `PREVIEW`: the CRT filter's, Field of View, Ambient
Occlusion, Deeper Shadows, Vignette, Film Grain, Shield Size and the minimap's Size, Range and
Opacity; st_menu_rows_test holds every `PREVIEW` slider to it) applies at each move without saving (`render_set_option`);
every row is applied and saved once, on the release (`menu_apply`), and a drag that ends where it started saves
nothing. The player menu's own Mouse Sensitivity is shown while held and set on the release. A click on a row's name
picks the row as before (a number refuses Confirm); the wheel scrolls the page, as in the other ports' menus
(holyland, citadel: RmlUi's scrolling), and never changes a value. The keys and the pad keep each row's step.

The mouse's steps (`number_at`): whole units on a range of 100 or less, else hundredths of the range:

| Rows | Range | Mouse step | Keys' step |
| --- | --- | --- | --- |
| the four volumes, Ambient Occlusion, Deeper Shadows, Vignette, Film Grain | 0..100 | 1 (1%) | 5 |
| Field of View | 40..110 degrees | 1 degree (coarser than 1% of 70 by nature) | 1 |
| Shield Size | 60..100% | 1 | 5 |
| Game Speed | 80..200% | 1 | between its presets 80, 100, 133, 167, 200 (a row's `stops`) |
| Map: Map Opacity, Opacity (minimap) | 40..100, 20..100% | 1 | 5 |
| Map: Size (minimap) | 10..45% | 1 | 1 |
| Map: Range (minimap) | 1..8 blocks | 1 block | 1 |
| Panel Text Size, Menu Size | 50..200% | 1.5, rounded (hundredths of 150) | 10 |
| Mouse Sensitivity (Controls) | 0.05..5.00 | 0.05 (hundredths of 4.95, rounded) | 0.05 |

The number rows' arrows keep their place without the focus (drawn hidden), so the bar does not move when its row
takes the focus under the pointer. A volume that jumps (a click far along the bar) is followed over 5 ms
(`SPU_GAIN_RAMP`, docs/AUDIO.md "Volume"): no click. A 1% step alone is about 80 on the title music's 8,000 peak,
well under a click, and is ramped all the same.

The keys along the bottom say what can be done now (Move, Change, Confirm, Clear, Sections, Close; in an open list
Move, Confirm, Cancel; while a binding waits Press a Key / Press a Button, Clear, Cancel), as the keyboard's keys or,
once a controller was used, its buttons.

### Previewing a change

A row marked `PREVIEW` in the shared tables (`menu_rows.h`) is a setting the picture behind the menu shows: every
Display row, the Graphics rows, the FPS Counter, Shield Size and Transparent Shield, and the
Interface section's Automap, Trail and Minimap rows. When an input changes one of them (a key, a button, a
click on its arrow or list, a press or drag on its bar), the menu and the shade behind it fade out (150 ms, to
`preview_opacity`, 0), so the change can be seen, all but the row being changed: its whole row, label and value,
stays, its outline giving way to the spot (`#spot`, `place_spot`): a backing as dark as the panel was,
with soft edges (`game-art:spot-cap`, `spot-mid`, game_art.cpp), and the outline, placed under the row each
picture outside the rows' box (which would clip them) and feathered into the game 16dp to the left, 40dp to the
right and 8dp above and below; the backing in three parts, so its feathers keep their size (`show_menu`). Headless, the fade is at once, so a picture of it
repeats. The menu stays out while the change goes on: the key's release, its
auto-repeat, the bar's drag, a Left / Right (or a click on its arrow or bar) that changes nothing because the value
is at its end, and the mouse moving within the row, also a row the pointer is on only because a list closed under it
(a click on its choice), and the row's own list: opened again, moved through, chosen from or closed (the list shown
as it is over the faded menu). Any other press of a key, a button or the mouse, or
the wheel, fades it back in (120 ms), and so does a mouse move that moves the focus (another row, another choice in an
open list, a dimmed row's help). Closing the menu resets it. `PreviewWatch` (player_menu.cpp) compares the open
section's `PREVIEW` values and the focus before and after each input; the log says `[menu] preview: faded out` and
`[menu] preview: back`. The setup and the save screens do not fade. Test: `player_menu_preview`
(tools/kbm/player_menu_preview.txt).

### Key Bindings

Each action has four slots: two keys or mouse buttons, then two controller buttons (the settings file's
`PORT_CONTROLS_MAX_BINDS` slots, in that order). Left / Right choose the slot; Enter (or a click) waits 5 seconds
for the press, the slot counting down (`port_controls_listen_kind`): a key slot takes a key, a mouse button or the
wheel, a controller slot a controller button or trigger, and a press of the other kind does nothing (a controller's B
gives up a key slot's wait). F1 or Escape gives up, Delete empties the slot, and the wait ends by itself after
5 s (`PORT_CONTROLS_LISTEN_MS`; in `--kbm-events` runs 300 vblanks). Delete (Square) on a slot empties it. Above the
actions, Reset to Defaults puts every key, the selected Controller Layout's buttons and the mouse settings back. The actions are the game's features by name, in groups: Movement, Combat,
Items, View, System, Menus, Versus Mode: Player 1 and Player 2 (its fights' keys, CONTROLS.md "Versus mode") and, with
its cheat on, Cinematic Camera. A key may have one action in play and another in
menus; one whose two actions work at the same time is drawn red, and its row's note says which (`port_actions_clash`). The
port's fixed ways out (Enter, Escape, the mouse's two buttons in menus) are named above the groups. The game's own
BUTTON option is taken over: it opens Key Bindings here, on the first action's first controller slot ([CONTROLS.md](CONTROLS.md),
"The game's BUTTON page").

### Its look

| Part | From |
| --- | --- |
| The stone | the background of the equip info, arrange and creature book pages (STAT.T member 5, a TIM), six of its tiles across |
| The frame | the edge of `ui_draw_window`'s 16x16 tiles (CLUT 544,504), flipped as the game flips them, solid (`frame:WxH`) |
| The panels | as `ui_draw_panel`'s: the stone darkened, a thin grey-violet line around; darker than the game's, so small text reads well |
| A page's title | letters cut from the game's own titles (`carved:TEXT`). They have no J, K, W, X or Z: Key Bindings is titled Bindings, and a name with another of them is in Cabin |
| The focused row | the thin orange outline of the shops' and the equip info's cursor |
| A value's arrows | `ui_draw_arrow`'s triangles, drawn here |
| Numbers | the option page's sound bar and knob |
| Controller buttons | the BUTTON configuration's pad buttons (each with its CLUT); L3 / R3, the d-pad, Start and Select drawn |
| Keys, mouse and controller buttons | drawn on blanks made from the disc's buttons (`port/ui/button_art.h`): see "Button pictures" |
| All text | Cabin Regular and Bold (`third_party/cabin`, SIL Open Font License, the face verdite1's menus use), in mixed case (`font-family: text`; `faces` in `port/ui/menu_fonts.cpp`) |
| Sizes | the logo 84dp wide, rows and help 7.5dp, the help's title a tenth larger and bold, group headings a little smaller and bold |
| Colours | the open section `#ffa648`, the focus `#e88a28`, group headings `#eeaa62`, labels and help `#d8e4de`, values `#f0f6f3`, notes and Off `#b2c2bc`, dimmed `#8b9892`: each at least 5.5:1 against the lightest of the stone under a panel |

The disc's other pieces are FDAT.T member 481, the 4-bit page at VRAM 576,256 (`port/ui/game_art.h`). A dp is one game
pixel at the menu's size: 2 screen pixels at 720 lines, 3 at 1080 (above).

How it is drawn: RmlUi (`third_party/rmlui`, 6.3) lays out `port/ui/res/menu.rml` and `menu.rcss` (carried in the
program with Cabin's TTF: `cmake/rmlui.cmake` writes them into `ui_files.cpp`). Its font engine is
`port/ui/menu_fonts.h`, which hands the family `text` to RmlUi's own FreeType engine (FreeType 2.14.3 in `third_party/freetype`, built as verdite1 builds it), which loads Cabin from
memory as verdite1 does (`LoadFontFace` with the TTF's bytes), and any other family to the game's font
(`port/ui/game_font.h`), which the menu falls back on when Cabin does not load. The menu draws through
`port/ui/rml_imgui.h` into Dear ImGui's foreground draw list, so the menu needs no renderer of its own and works on
GL, GLES and Vulkan alike. Its textures are ImGui user textures; when the graphics API switches, ImGui's context is
made again and `player_menu::context_lost` / `context_ready` move them over (the menu stays open on its row).

When the disc's font cannot be read, the player menu does not start and F1 opens the developers' menu.

### The logo

The sidebar's name is Zeptar's logo (Mason Bold). It is the word alone until Rurufon (the creature book's Auriel) is let
out of the crystal coffin in the Poisonous Cavern, then the same word with her behind it. That is **story flag 14**
(`game/st_story.c`, `port/include/port/story.h`): the coffin's scene sets it as she leaves, and it is in the save. So
the logo goes by the game being played: a load changes it with the save, and the title screen has the word alone. Her
death later (flag 29) does not take her off it.

The pictures are `port/ui/art/logo.png` and `logo_rurufon.png`, on one canvas so the word does not move when she joins
it. `tools/ui_logo.py` makes them from the full-size logos and writes the raw copies the program carries
(`port/ui/res/*.rgba`). `port/ui/logo_art.h` makes them at the width they are drawn at (ImGui's textures have no
mipmaps). Checked by `st_logo_art_test` and `player_menu_logo`. The launcher keeps its own lettering.

### Its sounds

Each input makes the sound the game's own menus make for it (`MenuModel::take_cue`): the cursor sound for a move, a
value stepped or a section changed; the confirm sound for a list opened, a choice made, an action, a key slot chosen;
the cancel sound for a list or the menu closed and a slot emptied; the refuse sound for Confirm on what cannot be
done (a number, a greyed row). They are the game's sounds 11..14 (`play_cursor_sound`, `play_confirm_sound`,
`play_cancel_sound`, `play_refuse_sound`), at its sound effects volume, and sound as the game's: the menu's cursor
sound measured against the game's own in its pause menu correlates 0.98, at the same level.

The game's sound only plays while the game runs, and the menu holds it still. So each sound is made on a copy:
`port/platform/menu_sound.c` saves the sound library's and the SPU's state (the save states' `port_snd_state` and
`port_spu_state`) into memory, silences every voice, the reverb and the CD input, keys the tone on
(`port_snd_key_on_flushed`), renders until its voice ends, and loads the state back. The samples play on a sound
stream of the menu's own (`audio_play_menu_sound`), never paused, at the Master and Sound Effects volumes (they are
SPU voices: `spu_render` applies Sound Effects, the stream's gain Master). Nothing plays at an in-game sound effects
volume of 0, or with no audio device; each sound logs `[menu] sound NAME: N samples, peak P`.
`state_player_menu_sounds` makes all four between two save states and checks the game comes out the same.

**In the front end** (STR.EXE's logos and movies, TITLE.EXE, OPTXT.EXE, END.EXE) the menu was silent until
2026-12-12: the tones come from ST.EXE's sound table and common bank, which only its area load reads
(`area_load.c`: `cd_read_member(ARCHIVE_FDAT, 480)` copies the table into `sound_state.sounds`, and
`sound_bank_load(ARCHIVE_FDAT, 482, 0)` opens the bank in slot 0), so before the first area `sound_state.slots[0].buf`
is NULL and `st_menu_sound_tone` gave up; after a quit to the title the front end's own sound state is the one in
the SPU. Now, outside ST.EXE or before its sounds are loaded (`st_menu_sound_tone` returns -2), the copy is started
afresh (`SsInit`), the disc's common bank (FDAT.T members 482 and 483) is opened on it at SPU 0x1000 as
`sound_bank_load` would (`port_snd_open_bank_alone`), and the tone is the disc's table's (member 480, its sixth
block: sounds 11..14 are slot 0, program 0, tones 11..14, note 60) at the game's first sound effects volume (63,
`player_init`). The same load puts everything back. Its log line says `(the disc's bank)`; the samples match the
in-game ones exactly. `player_menu_sounds_title` and `player_menu_sounds_movie` check the sounds are not silent on
the title, the boot logo and in the opening movie; `state_player_menu_sounds_title` and `_movie` that the game's
state comes out the same.

### The hint

Until the player opens a menu, a small plate in the top right corner, as verdite1's and holyland's, names the keys. It is
a document of its own (`port/ui/res/hint.rml`, `#hint` in `menu.rcss`, `player_menu::draw_hint`) in the menu's font, low
enough to stay over the game's MP gauge, and Menu Size leaves it alone. It says F1 and "Settings", or L3 + R3 as pictures once a controller is in use (connected at the start, or its button pressed
last: `player_menu::note_device`). It fades in two seconds into play (the area's frame hook running) for 8 seconds,
and again for 5 when a controller is connected; once any menu has been opened it is not shown again that run. Counted
in the game's vblanks. Never shown headless or with `--kbm-events` (the tests' pictures stay as they were), except as
`--ui-shot hint@VBLANK`.

### The Load and Save screens

The game's memory card screen is replaced by the port's Load and Save screens ([SAVE_STATES.md](SAVE_STATES.md),
"Save screens"). They are not this menu's page: they look like the memory card screen and are drawn on the HUD's canvas
(`port/ui/save_view.cpp`). The player menu only gives them its input, sounds and button pictures (`player_menu::draw_saves`).
The game asks for the screen (`menu_saves_open`) and waits on it; the F1 menu does not open while it is shown.
`--ui-shot saves-load@V` (or `saves-save`, any name starting `saves`) writes its picture once the game has opened it.
`--menu-pause-headless` lets a menu hold the game headless as it does with a window (the pause loop), with
`--kbm-events`' clock going on through the pause and a pause of 20000 pictures ending the run (exit 3): the test of
backing out of the save screens. A release (key, mouse or controller button up) the menu takes also reaches the
controls, so a key let go in a menu is not left held for the game.

### Languages

General > Language (`menu_language`) sets the language of zeptar's own screens: the player menu, the setup, the Guide,
the Load and Save screens, the map, Item Stats, Merged Equipment, Item Categories, the prompts in versus mode, the messages
and the launcher. Auto is the disc's language. What the game itself writes (names, its pages, its talk) is the disc's
always. The developers' menu and the log are in English.

- **Flags:** each language shows its flag before its name, in the row and in its list, so a player who picked a language they
  cannot read still finds their own; Auto shows the disc's language's. `port/ui/flag_art.h`; the pictures are
  `port/ui/art/flag_*.svg` (Wikimedia Commons, public domain), made into `port/ui/res/flag_*.rgba` by `tools/ui_flags.py`.
- **The code stays English.** What draws a text asks `ui_text::shown` (`port/text/ui_text.h`; `port_ui_text` in C) for it, and the
  tables `port/text/japanese_*.cpp` have the Japanese, a table for each screen. A text put together while running is one entry
  with places in it: `{0}` any text, `{#0}` a number. A text no table has is shown as it is.
- **Adding a text:** its line in the screen's table, then `tools/fonts/japanese.py`, which makes the fonts below again with the
  characters the tables use. `st_ui_text_test` fails for a setting, a choice or a line of the Guide without Japanese, and for a
  character without a glyph. `--ui-text-log` logs each text shown without a translation.
- **Fonts:** Noto Sans JP beside Cabin (`third_party/noto_sans_jp`, cut to the common kanji; `port/ui/text_fonts.h`), and for the
  screens in the disc's pixel fonts Fusion Pixel (`third_party/fusion_pixel`, `port/text/pixel_glyphs.c`) where the disc has not
  the character itself.
- **Lines** end between characters by `port/include/port/line_breaks.h`: none begins with a full stop or a small kana, and a word in
  katakana stays whole.
- **The words** are the Japanese game's own where it has one (耐久度, クーン, ソウルポット). Labels are nouns; help lines are short
  sentences ending in ます.
- **The launcher** asks the game (`@menu-language`, docs/LAUNCHER.md); before the first disc it takes the system's language.

## 3. Files

| File | What |
| --- | --- |
| `port/ui/menu.cpp` | Both menus' opening and closing, which has the input, the pause decision, the developers' menu's drawing, the Tools tab, `--ui-*` |
| `port/ui/menu_tables.cpp` | The tables of rows and tabs both menus show; `row_blocked` (why a row cannot apply now) |
| `port/ui/menu_rows.h` | `Row`, `Choice`, `Tab`, `menu_draw_rows`, `menu_apply`, `settings_tabs`: how a tab is described |
| `port/ui/player_menu.h`, `.cpp` | The player menu: RmlUi's set-up, the page written as RML from the rows, keys, pad and mouse |
| `port/ui/player_rows.h`, `.cpp` | Its sections and rows over the shared tables, the controls, the key bindings and the Guide's topics; its one-sentence help |
| `port/ui/general_rows.h`, `.cpp`, `own_row.h` | The General and Quit sections' rows: the save slot, the updates, Quit to Desktop |
| `port/ui/save_text.h`, `.cpp` | A save's place and time in words, for General and the save screens |
| `port/ui/guide.h`, `.cpp` | The Guide's topics in their markup, and their page as RML (the player menu) or blocks (the developers' tab) |
| `port/ui/key_caps.h`, `.cpp` | How a key, mouse button or controller button is drawn: which picture, a key's label, its width |
| `port/ui/button_art.h`, `.cpp` | The button pictures in the game's style: the blanks made from the disc's, and all that is drawn on them |
| `port/ui/pad_glyphs.h`, `.cpp` | The controller's looks: the setting, Auto's choice by controller type, each button's picture in each |
| `port/ui/button_letters.h`, `.cpp` | The pixel letters on the plates |
| `port/ui/menu_model.h`, `.cpp` | Moving about the rows (focus, lists, slots), without RmlUi or settings (from KF4 holyland) |
| `port/ui/game_art.h`, `.cpp` | The disc's menu art: the image stream into a VRAM, the pieces cut from it; the stone; the drawn arrows |
| `port/ui/logo_art.h`, `.cpp` | The sidebar's logo, with or without Rurufon, at the size it is drawn at |
| `port/text/`, `port/include/port/ui_text.h` | The menus' words in Japanese, and the language setting ("Languages") |
| `port/ui/flag_art.h`, `.cpp` | The Language row's flags |
| `port/ui/text_fonts.h`, `.cpp` | Cabin and Noto Sans JP through RmlUi's FreeType engine, for this menu and the launcher |
| `port/ui/menu_fonts.h`, `.cpp` | RmlUi's font engine: Cabin through `text_fonts.h`, any other family the game's font |
| `port/ui/game_font.h`, `.cpp` | The game's font for RmlUi |
| `port/ui/rml_imgui.h`, `.cpp` | RmlUi's drawing through a Dear ImGui draw list |
| `port/ui/res/menu.rml`, `menu.rcss` | The player menu's page and look (the sidebar, the rows, the help column, the keys) |
| `port/include/port/menu_sounds.h` | The player menu's sounds: `port/platform/menu_sound.c` (made on a copy of the sound state), `game/st_menu_sounds.c` (the game's tone for each), `port/sdk/snd.c` (`port_snd_key_on_flushed`), `port/audio/audio.c` (the menu's stream) |
| `third_party/rmlui` | RmlUi 6.3 (`UPSTREAM.md`) |
| `third_party/freetype`, `third_party/cabin` | FreeType 2.14.3 for RmlUi's font engine; the Cabin TTF and its licence (`OFL.txt`) |
| `port/ui/menu_controls.cpp` | The Controls tab (a place for the keyboard and mouse controls' bindings and mouse settings) |
| `port/include/port/menu.h` | The platform's side: `menu_init`, `menu_event`, `menu_pad_filter`, `menu_paused`, `menu_draw`, ... |
| `port/render/render.c` | `render_set_option`, `render_get_option`, `render_settings_save`; the new keys `volume`, `music_volume`, `sfx_volume`, `video_volume`, `mute_footsteps`, `show_fps`, `ui_scale` |
| `port/platform/platform_sdl.c` | `menu_event` first in the event loop, `menu_pad_filter` on the pad, `menu_draw` before each swap, `menu_pause_loop`, `platform_apply_settings` (window, fullscreen, vsync, title) |
| `port/audio/audio.c` | `audio_set_volume`, `audio_set_channel_volume`, `audio_device_pause` |
| `port/platform/quicksave.c`, `savestate.c` | `port_teleport_select`, `port_teleport_describe`, `port_quick_newest`, `port_state_pending`, `port_state_slot_file` |
| `third_party/imgui` | Dear ImGui 1.92.9b (`UPSTREAM.md`) |

The menu runs on the host's stack (`host_vblank` -> `platform_vblank` and the pictures it presents), one thread, as
the save states' keys do. It uses SDL's GL functions (`imgl3wInit2(SDL_GL_GetProcAddress)`), so it works on a GLES 3.0
context too (`#version 300 es`). It is built only with SDL3 (`platform_none.c` has the option stubs).

## 4. Adding a setting

1. In `render.c`: the key in `set_option`, `render_get_option` and `option_names` (and the settings template).
2. In `menu_tables.cpp`: one `Row` line in the tab's table: key, label, help, kind (toggle, choice with a `Choice` list,
   slider with min / max / step / format) and what it needs (`NEEDS_NATIVE`, `NEEDS_MODERN`, `NEEDS_WINDOW`,
   `NEEDS_HIGH_RATE`, a `NEEDS_` flag of the setting it depends on, `NEEDS_RESTART` for one that applies at the next start, `DEV_ONLY` for one the player menu
   leaves out), `SUB` for an option of the row above it (set in under it), and `PREVIEW` for one the
   picture shows (the player menu fades out while it changes). Nothing else: both menus' drawing, applying, greying and saving follow from the row.
3. A tab of its own: a `Tab` line with a draw function (see `controls_tab`).

The **Controls tab** is `port/ui/menu_controls.cpp`: its `controls_rows` table and `controls_tab()` are the place for
key bindings and mouse sensitivity. A binding's "press a key" capture can read the events in `menu_event` before
ImGui does (the menu has every input while it is open). `menu_holds_input()` tells the controls' code that the menu
has the input; the menu turns relative mouse mode off when it opens and puts it back as it was when it closes, and
shows the cursor while open (hiding it again on close if it was hidden).

## 5. Headless and tests

| Option | Does |
| --- | --- |
| `--ui-open TAB` | a menu open at the start on TAB: a player menu section, or an older id ("The sections" in section 2a), else a developers' menu tab (`tools`, or `dev-TAB` for one both have: `dev-display`) |
| `--ui-shot TAB@VBLANK[,...]` | (`hint@VBLANK`: the player menu's hint shown, its picture once it has faded in) the menu opened on TAB at that vblank; the window's picture (the menu over the game, at the window's resolution) written 4 pictures later as `DIR/ui_TAB_VBLANK.png`; closed after the last. `TAB:end@VBLANK`: the tab scrolled to its end (`DIR/ui_TAB_end_VBLANK.png`); `TAB:ROW@VBLANK`: the focus on that row, a number or on the Guide a topic's id (`guide:weight`, `DIR/ui_guide_weight_VBLANK.png`; `guide:weight:end`: that topic's page at its end) |
| `--ui-shot-dir DIR` | where (default `.`) |
| `--automap-shot full@VBLANK\|mini@VBLANK[,...]` | the automap's full map or minimap, written as `DIR/amap_KIND_VBLANK.png` ([AUTOMAP.md](AUTOMAP.md)) |
| `--ui-set VBLANK:KEY=VALUE[,...]` | a setting changed at that vblank exactly as the menu changes it (applied, the window, saved) |

Headless, the menu starts only for `--ui-open` / `--ui-shot` / `--automap-shot`: tests and comparisons never create it. The menu is drawn
into the presented framebuffer only, after `render_present` / `present_gl_draw`: `--dump-frames`, `--dump-pictures` and
`--render-compare` read the renderer's own targets or VRAM and never contain it.

ctest: `st_player_menu_test` (`port/ui/tests/test_player_menu.cpp`: the rows' navigation on made-up rows, a binding's
four slots, each input's sound, the made sound trimmed and faded, an image stream and the cut pieces on a made-up
VRAM, each binding's picture, the stone's TIM and the drawn arrows; each look's buttons for each setting and controller
type), `st_button_art_test` (the button pictures), `pad_glyphs_menu` / `_game` / `_saves` / `_automap` (`tools/kbm/pad_glyphs_*.txt`: each screen's prompts in
the forced look after a controller press, keys after a key press), `player_menu_shot` (the hint, Display, Controls,
Key Bindings at its start and end, the Guide, Audio, `dev-display` and the setup's Presets page over play at 16:9; fails on any RmlUi warning or missing
art), `player_menu_shot_4x3` (Graphics, Key Bindings and the old id `menu` at 960x720: the help still a column),
`player_menu_mouse_rest` (the mouse at rest leaves the focus to the keys as the rows scroll under it),
`player_menu_bindings` (`tools/kbm/player_menu_bindings.txt`: a key slot takes a key, a controller slot ignores a key
and takes a button, Delete while waiting empties, F1 gives up and leaves the menu open, Delete empties a slot, a wait
with no press gives up after its 300 vblanks; nothing saved), `state_player_menu_sounds` (the menu's four sounds between two
save states change nothing in the game), `player_menu_guide` (`tools/kbm/player_menu_guide.txt`: the d-pad held goes
down each long page, logged as `[menu] guide page damage scrolled to N of M`, and on to the next topic, and back up), `st_guide_test`
(`port/ui/tests/test_guide.cpp`: every topic well formed, short Title Case titles, nothing of the markup left on the
page), `player_menu_input` (`tools/kbm/player_menu_events.txt`: keys and
the mouse move the focus, change section, open and close a list and close the menu, changing nothing; each press logs
`[menu] player menu: SECTION, row N (LABEL)`), `player_menu_slider` (`tools/kbm/player_menu_slider.txt`,
`cmake/player_menu_slider_check.cmake`, with a settings file of its own: Sound Effects' bar pressed at 50%, dragged off
the bar and over other rows, let go away from it at 31%; Music's bar clicked at 7%; Movies and Voices' name clicked:
exactly one save for each slider, the file holding both values, the focus on Sound Effects through the drag),
`vulkan_gpu_switch` (the player menu open across API switches),
`menu_shot_native` (two tabs over play at 1280x720, native), `menu_shot_oracle` (800x600, the oracle),
`player_menu_hover` (`cmake/player_menu_hover.cmake`), `player_menu_quit` (`tools/kbm/player_menu_quit.txt`: one press
asks, a quick second one and a key's auto-repeat do nothing, a later one quits), `menu_save_slots`
(`cmake/menu_save_slots.cmake`: General's quick save and load in the current slot, another slot and a new one; the
other slots' files unchanged, another playthrough's slot refused),
`player_menu_cheats` (`tools/kbm/player_menu_cheats.txt`: no cheat row in any section, five clicks on the name, then
every cheat row in Cheats), `player_menu_cheats_use` (`tools/kbm/player_menu_cheats_use.txt`: Invincible turned on, a
teleport to another area, All Equipment given once the menu closes), `setup_presets` (the first-start setup, [PRESETS.md](PRESETS.md) "Tests"),
`menu_settings` (`cmake/menu_settings.cmake`: a copy of `tools/state_tests/menu_settings.ini`, which has general keys
after its `[controls]` section as earlier builds wrote them, read as it is (`--print-settings 1`), then `--ui-set` over it
(each family of general keys, then `controls.forward` and `controls.mouse_sensitivity` as the Controls tab sets them):
values on their lines, comments and unknown keys kept, new keys added, every general key once and before the one
`[controls]`; a new run reads every value back), `state_menu_native` and
`state_menu_oracle` (the menu open twice between two save states; a run that loads the first state without the menu
reaches the same second state: the menu changes nothing in the game).

```sh
zeptar --disc ... --headless --no-audio --start st --teleport 0:1 --renderer native --window 1920x1080 \
  --ui-shot display@700,graphics@760,framerate@820,audio@880,controls@940,tools@1000 --ui-shot-dir shots
```

## 6. Not done

- No "changed from the default" note: the shared rows do not carry their defaults.
