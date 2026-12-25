# The F1 menu

Two menus share the settings below:

- **The player menu** (F1): the other ports' layout (sections left, rows, help right, keys along the bottom) in the
  game's own look, its window frame, pause-menu lenses and sound bar read off the disc, its text in one readable font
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

### Pausing

By default the game **holds still while the menu is open** (`menu_pause = 1`, General > Menu > Pause While Open).
KF4's menu has the same switch, off by default there; here it is on, because the game is hard and the menu takes its
input away (a creature would hit a player who cannot move). The pause is outside the game: `platform_vblank` (on the
host's stack, at the end of a vblank) loops presenting pictures with the menu until it closes, then starts the
real-time pacing over. The game's vblank is simply not counted meanwhile, so its 20 Hz ticks, its timing and its state
never see the pause; the sound device is paused with it (`audio_device_pause`, the queue kept). A save state, quick save
or teleport asked for in the menu ends the pause until it is taken (the game must reach its safe point or its frame
hook). Headless runs never pause (the screenshots, the tests). With the pause off the game runs on under the menu
without input.

## 2. Tabs and settings

Every key `set_option` (`port/render/render.c`) handles is a row, except `display_hz` (headless tests only). All apply
live; none needs a restart.

| Tab | Heading | Row | Key | Values | Live |
| --- | --- | --- | --- | --- | --- |
| Display | Screen | Fullscreen | `fullscreen` | 0, 1 | yes (window) |
| | | Window Size | `window` | maximized, 960x720 .. 3840x2160 | yes: the window is maximized or resized (and shown as a window) |
| | | Aspect Ratio | `aspect` | auto, 4:3, 16:10, 16:9, 21:9, 32:9 | yes (native, modern) |
| | | Internal Resolution | `scale` | the window's, 1x..9x 240 lines | yes (native, modern) |
| | Frame Rate | V-Sync | `vsync` | 0, 1 | yes (window) |
| | | Frame Interpolation | `interpolate` | 0, 1 | yes (native; also in the PS1 look) |
| | | Frame Cap | `frame_cap` | none, 20 .. 360 | yes (native, interpolating) |
| | | Smooth Texture Animation | `smooth_texture_anim` (new) | 0, 1 | yes (native, interpolating; display only; [M2_HIGHFPS.md](M2_HIGHFPS.md) section 9) |
| | | Camera Prediction | `extrapolate_camera` | 0, 1 | yes (native, interpolating) |
| | | FPS Counter | `show_fps` (new) | 0, 1 | yes: over the MP gauge, also with the menu closed ([ON_SCREEN.md](ON_SCREEN.md)) |
| | Retro Effects | PS1 Look | `ps1_look` | 0, 1 | yes (native; the picture only: the rows under Frame Rate stay usable, [M2_HIGHFPS.md](M2_HIGHFPS.md) section 10) |
| | | CRT Filter | `crt` | off, subtle, strong, custom ([M2_FEATURES.md](M2_FEATURES.md) section 12) | yes (native, the PS1 look too) |
| | | Scanlines, Phosphor Mask, Curvature, Glow | `crt_scanlines`, `crt_mask`, `crt_curvature`, `crt_glow` | 0..100 | yes (native, CRT Filter Custom) |
| | | Mask Type | `crt_mask_kind` | aperture, slot, shadow | yes (native, CRT Filter Custom) |
| | Advanced | Graphics API | `gpu` | gl, vulkan | yes: the window opens again on the other API before the next picture ([VULKAN.md](VULKAN.md)). Greyed out in a build without Vulkan |
| | | Renderer | `renderer` | native, oracle | yes: the next picture; switching to the oracle shows one black picture (it had not drawn the frame on screen) |
| Graphics | Anti-Aliasing | MSAA | `msaa` | off, 2x, 4x, 8x | yes (native, modern) |
| | | Supersampling | `supersample` | off, 2x, 3x, 4x | yes (native, modern) |
| | Textures | Texture Filter | `filter` | nearest, bilinear, 3point, sharp, bicubic | yes (native, modern) |
| | | Sharpness | `sharpness` | 0..100 | yes: while dragging (Texture Filter Sharp; [M2_TEXTURES.md](M2_TEXTURES.md)) |
| | | Texture Debanding | `texture_deband` | 0, 1 | yes (Texture Filter Sharp or Nearest; [M2_LIGHTING.md](M2_LIGHTING.md)) |
| | | Anisotropic Filtering | `texture_aa` | 1 (off), 2, 4, 8, 16 | yes (native, modern) |
| | | 2D Filter | `filter_2d` | nearest, bilinear | yes (native, modern) |
| | | Movie Filter | `filter_picture` | nearest, bilinear, sharp | yes (native, modern) |
| | View | Field of View | `fov` (new) | 40 .. 110 degrees, measured at 4:3; 56 is the PS1's | yes: while dragging (native, modern) |
| | | Draw Distance | `draw_distance` | 1x .. 16x (the fog moves out with it) | yes (native, modern) |
| | | Reduce Pop-In | `draw_to_fog` (new) | 0, 1 | yes (native, modern; the world drawn until the fog hides it: [M2_2D.md](M2_2D.md) section 4) |
| | Lighting | Ambient Occlusion, Deeper Shadows | `ssao`, `darkness` | 0..100 | yes: while dragging (native, modern; [M2_LIGHTING.md](M2_LIGHTING.md)) |
| | | Fog Shape | `fog_shape` | planar, radial | yes (native, modern) |
| | | Smooth Shading, Dithering | `smooth_shading`, `dither` | 0, 1 | yes (native, modern) |
| | Post-Processing | Vignette, Film Grain | `vignette`, `film_grain` | 0..100 | yes: while dragging (native, modern) |
| | Fixes | Geometry Fixes | `geometry_fixes` (new) | 0, 1 | yes (native, modern; the picture, and a stair it evens out; [GEOMETRY_FIXES.md](GEOMETRY_FIXES.md)) |
| | | Inscription Dimming | `message_dim` | 0, 1 | yes (native, modern; [M2_2D.md](M2_2D.md) section 4a) |
| Audio | Volume | Master Volume | `volume` (new) | 0..100 % | yes: heard while dragging (on the device's samples; `--dump-audio` keeps the full level) |
| | | Music | `music_volume` (new) | 0..100 % | yes: heard while dragging (in the mix: [AUDIO.md](AUDIO.md) "Volume") |
| | | Sound Effects | `sfx_volume` (new) | 0..100 % | yes: heard while dragging (in the mix) |
| | | Movies and Voices | `video_volume` (new) | 0..100 % | yes: heard while dragging (in the mix) |
| | | Mute Footsteps | `mute_footsteps` (new) | 0, 1 | yes: the player's own steps from the next one on ([AUDIO.md](AUDIO.md) "Mute Footsteps") |
| Controls | Controller | Controller Layout | `controller_layout` | modern, classic | yes: the next vblank; the controller slots of Key Bindings and Stick Controls become the layout's ([CONTROLS.md](CONTROLS.md) sections 1 and 5) |
| | | Button Prompts (new) | `pad_glyphs` | auto, game, playstation, xbox, switch | yes: the next picture (see "Controller pictures") |
| | Sticks | Stick Controls, Turn Speed, Invert Right Stick X, Invert Right Stick Y | `stick_controls`, `stick_turn_speed`, `stick_invert_x`, `stick_invert_y` | tank, twin; 100..300 %; 0, 1 | yes: the next tick ([CONTROLS.md](CONTROLS.md) section 5) |
| Gameplay | Speed | Game Speed | `game_speed` | 60..150 %; 100 is the PS1's limit and the default | yes ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Run Button | `run_button` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | | Walk Speed | `walk_speed` (new) | 50..100 % | yes, with Run Button |
| | Quality of Life | Seamless Doors | `seamless_doors` (new) | 0, 1 | yes (native, modern; [SEAMLESS.md](SEAMLESS.md)) |
| | | Skip Blackout | `skip_area_blackout` (new) | 0, 1 | yes (native, modern; display only; [GAMEPLAY.md](GAMEPLAY.md)) |
| | | Auto Unlock | `auto_key` | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| | Shield | Shield Size | `shield_size` (new) | 60..100 % | yes: while dragging (native, modern; display only; [M2_FEATURES.md](M2_FEATURES.md)) |
| | | Transparent Shield | `shield_ghost` (new) | 0, 1 | yes (native, modern; display only) |
| | Gameplay Fixes | Weapon Elements, Focus and Speed Gauges, Magic Attack Display | `fix_weapon_element`, `fix_focus_speed`, `fix_magic_attack_display` | 0, 1 | yes ([STATS.md](STATS.md)) |
| | Versus Mode | Opponent | `versus_opponent` (new) | a second player, or the computer at three levels | yes: in a fight too, where the second controller or the computer takes over ([VERSUS.md](VERSUS.md)) |
| | | Round Time | `versus_time` (new) | 30 s (the PS1's), 45, 60, 75, 99, no limit | from the next round |
| | | Player 1 Damage, Player 2 Damage | `versus_damage_1p`, `versus_damage_2p` (new) | 10..400 % | yes |
| | | Balanced Creatures | `versus_balance` (new) | 0, 1 | from the next round |
| | | 2D Controls | `versus_2d` (new) | 0, 1 | yes |
| | | Button Prompts | `versus_prompts` (new) | 0, 1 | yes |
| Interface | Menus | Menu Size | `ui_scale` (new) | 50..200 % (the developers' menu: over the display's scaling; the player menu: its rows' and help's text) | yes |
| | | Instant Menus | `fast_menu_loads` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md) "No loading screens in the pause menu") |
| | | Potions First | `potions_first` | 0, 1 | yes, either renderer, not part of the PS1 look |
| | | Two-Handed Note | `two_handed_note` | 0, 1 | yes, either renderer, not part of the PS1 look ([STATS.md](STATS.md)) |
| | HUD | Status Timers | `status_display` (new) | 0, 1 | yes (native, modern; display only; [AUTOMAP.md](AUTOMAP.md) "The minimap and the status icons") |
| | | HUD Fade | `hud_fade` (new) | off, dim, hide | yes (native, modern; display only; [ON_SCREEN.md](ON_SCREEN.md)) |
| | Map and Minimap | Automap, Pause While Open, Map Opacity, Reveal Radius, Trail, Trail Length, Minimap, Position, Size, Range, Opacity, Area Name | `automap`, `automap_*` | see [AUTOMAP.md](AUTOMAP.md) | yes |
| | Extended Stats | Stats Panels | `stats_overlay` (new) | 0, 1 | yes, either renderer ([STATS.md](STATS.md)) |
| | | Compare | `stats_compare` (new) | 0, 1 | yes |
| | | Special | `stats_special` (new) | 0, 1 | yes |
| | | Spoilers | `stats_spoilers` (new) | 0, 1, 2 | yes |
| | | Panel Position | `stats_side` (new) | auto, left, right | yes |
| | | Panel Text Size | `stats_scale` (new) | 50..200 % | yes |
| General | Menu | Pause While Open | `menu_pause` (new) | 0, 1 | yes |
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
Tower's own look. One window over a dark shade, centred:

- **Left**: the port's name, the sections (the open one over the pause menu's lit lens; a gap before Guide and before
  Quit), and the build at the foot (`Zeptar <git describe>`, set when CMake configures: `ZEPTAR_BUILD`).
- **Middle**: the section's name, then its rows in groups, each under a heading on a thin rule. Labels start at one x
  and values at another, whatever the row. An option of the row above it (`SUB`) is set in, and dimmed while that row
  is off. The focused row is lit by a glow that fades out to the right (the pause menu's lit lens, `row-glow`); a
  choice, number or On / Off shows `<` value `>` arrows, one at its end of the list faint.
- **Right**: the help column, at every window shape: the row's label, its whole help, and a note (why the row is dimmed now, a key
  another action shares). A dimmed row is skipped by the cursor; the pointer over it shows its help and why.
  Key Bindings has no help column (its notes are over the rows); the Guide puts its topic's page there, wider
  ("The Guide" below).
- **Bottom**: the keys for what can be done now, as pictures (below).

The window is 576 x 336 dp, in whole 16-dp tiles. The dp is fitted to the picture as holyland's and verdite1's menus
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
| Display | Screen; Frame Rate; Retro Effects (PS1 Look, CRT Filter); Advanced (Graphics API) |
| Graphics | Anti-Aliasing; Textures; View; Lighting; Post-Processing; Fixes |
| Audio | Volume |
| Controls | Mouse; Controller; Sticks; Menu Keys (the keys in the game's menus, named from the bindings as they are now) |
| Key Bindings | Defaults; the actions in groups, under the columns Keyboard and Mouse, and Controller ("Key Bindings" below) |
| Gameplay | Speed (Game Speed, Run Button); Quality of Life; Shield; Gameplay Fixes; Versus Mode |
| Interface | Menus (Menu Size, Instant Menus, Potions First, Two-Handed Note); HUD (Status Timers); Map; Minimap; Extended Stats |
| General | Save Slot; Menu (Pause While Open); Updates; Setup (Run Setup, [PRESETS.md](PRESETS.md)): "General", below |
| Guide | how the game works, with the true numbers (`port/ui/guide.h`, "The Guide" below) |
| Mods | the mods found, each on or off, their settings, and the mods folder ([MODS.md](MODS.md)) |
| Report a Problem | Create Report and Include Quick Save ([PROBLEM_REPORTS.md](PROBLEM_REPORTS.md)) |
| Quit | Quit to Desktop, below |

While a newer release is known the sidebar's foot says "Update: v0.2.0" under the build.

Within a page the most used group comes first and the advanced one last, an option of another directly under it.

The section ids for `--ui-open` / `--ui-shot` are `display, graphics, audio, controls, bindings, gameplay, interface,
general, guide, mods, report, quit`, and `cheats` while it is shown. The sections that were folded into others on 2026-12-19
keep their ids: `framerate` opens Display at Frame Rate, `map` Interface at Map, `updates` General at Updates and
`menu` General at Menu (`section_aliases`, `port/ui/player_rows.cpp`). `setup` and `setup-PAGE` (welcome, lighting,
controls, display, ready) open the first-start setup's pages.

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

A reference page, not settings: what the stats panels show and how the game works out its figures, from the decomp
(docs/STATS.md, "The game's formulas"). None of the other ports has one; it follows their help column. One source,
`port/ui/guide.cpp`, feeds both this section and the developers' menu's Guide tab (`stats_guide_tab`).

- **Topics down the rows** (a narrow 96 dp column), short Title Case names: Stats Panels, Attributes, Combat Stats,
  Damage, Elements, Gear Effects, Ailments, Gauges, Durability, Weight, Soul Pods. The focused topic's **page** takes
  the help column's place, wider (from 216 dp to the window's right edge).
- **A page**: the topic's title (bold, orange, underlined), a one-line summary, then short parts under bold
  subheadings, each bullets or a small table (a label column, its values, a thin rule between rows). Important numbers stand out in a light tan, sparingly. The headings' sizes follow Menu
  Size with the reading text (em units), so 100% to 200% keep their proportions. The attribute, element and damage
  kind names come off the disc (the elements and kinds in Title Case); keys are the key and button pictures of the
  binds in use (the controller's after a controller press), so they follow Key Bindings.
- **Moving**: Up and Down move through the topics, the page following at once (the pointer too). On a page longer
  than its column, Confirm (or Right) gives the page the keys: its rule turns orange, the prompts say Scroll / Back,
  Up and Down scroll it three lines at a time; Back, Left or Confirm gives the keys back. The mouse wheel over the
  page and the controller's right stick scroll it at any time. Z / C and LB / RB change section as anywhere.
- **The words** follow the UI copy rules (short sentences, standard terms, no colon-then-list). The markup each topic
  is written in (summary, subheading, bullet, table row, `{A0}` names, `{K:stats}` keys, `*marks*`) is described in
  `port/ui/guide.h`; `st_guide_test` checks every topic against it.

### Cheats

The cheats and spoilers are hidden from players until they ask for them, as holyland hides its Cheats tab
(holyland `port/ui/player_ui.cpp` `click_logo`, `LOGO_CLICKS_FOR_CHEATS`; `docs/port/PLAYER_UI.md` "Cheats is
hidden until the player clicks the Holyland logo five times"). The same rules here, on the Zeptar name at the top of
the sidebar:

- **Five clicks in a row**, each within 1.5 s of the last (a later click starts the count again), show the
  **Cheats** section, before Quit. Five more hide it again.
- **Feedback**: each click lights the name toward white for 250 ms and makes the menu's cursor sound; the fifth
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
  - **Map** and **Extended Stats** (the shared rows marked `CHEAT`; dimmed while the automap or the stats panels are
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
| Hide HUD (H) | Off, On | no gauges, icons, damage numbers, minimap, status timers, notices or FPS counter |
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
(RB and LB; Y and X in the Classic layout) rise and sink, Left Shift (A) is four times as fast.
The controller's sticks are the camera's in flight, in both stick layouts, with the player's inverted axes; a stick still
pushed as the flight ends walks the player only once it is let go and pushed again (test `cinematic_sticks`).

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

Every key picture (the key bar, the hint, the binding slots) sits on its line's top (`vertical-align: top` on `kc`),
and the words beside it are on a 16dp line, so they are centred on the key's face above its base. (With the default
baseline alignment a key with a letter on it sat on its letter's baseline and an arrow key, which has no text, on its
bottom edge, so Z, C, Enter and Esc sat a few pixels below the arrows.)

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

### Keyboard and mouse pictures

While the keys or the mouse were used last, a prompt shows them as Holyland's and Verdite1's menus do
(`port/ui/key_pictures.h`): a black key as wide as on a keyboard with its label printed on it in Barlow Semi Condensed,
and a mouse with the button lit (the wheel's two directions have an arrow). The F1 menu, Key Bindings, the setup, the
Load and Save screens, the Guide's key tables, the hint and versus mode's prompts and controls window use them, each from
the key that is bound. The map keeps its small pixel caps in the game's font, as does versus mode in a window too small
for the letters (under about 480 lines).

`key_caps.cpp` says what a key reads and how wide it is: an entry for the keys whose label is not their name, else the
name in capitals, six letters at most (a number at its end kept: International 1 is INTE1), on a key wide enough for it.
The letters cover ASCII, which is all SDL's key names use. The pictures are drawn in code at the size they are shown at
(a key at 2560x1440 takes about 2 ms, once) and tinted red in Key Bindings where a key has two actions.
`tools/make_key_letters.py` writes the letters from `third_party/barlow` (OFL). Tests: `st_player_menu_test`
(`test_key_pictures`).

### Controller pictures

Once a controller was used last (any button pressed, or one connected at the start or later), every prompt shows
its buttons as pictures: the F1 menu's key bar and Key Bindings' controller slots, the setup's key bar, the Load and
Save screens' key bar, the hint, and the automap's key lines. A key press or the mouse turns them back to keys
(`player_menu::note_device`). The look (`port/ui/pad_glyphs.h`; Controls > Button Prompts, `pad_glyphs`):

| Setting | Draws |
| --- | --- |
| `auto` (default) | the look of the controller pressed last (SDL's `SDL_GetGamepadTypeForID`; none pressed yet: the first one connected): a PlayStation's (PS3/4/5) the game's own art, a Switch's (Pro, Joy-Cons) the Switch look, any other (Xbox, Steam Deck, generic, none known) the Xbox look |
| `game` | the game's own BUTTON-config pictures from the disc (Cross, Circle, Square, Triangle, L1/R1/L2/R2; START and SELECT as keys; the sticks and d-pad drawn) |
| `playstation`, `xbox`, `switch` | Kenney's Input Prompts (CC0, `third_party/kenney_input_prompts`), outlined, as Holyland's and Citadel's menus draw them; a PlayStation's SELECT and START as the PS1's words |

The buttons keep their jobs whatever the look: SDL names them by place, so the game's CROSS is the bottom face button
on every controller and shows as Cross, A, or a Switch's B (CIRCLE: Circle, B, or a Switch's A; SQUARE: Square, X, Y;
TRIANGLE: Triangle, Y, X; L1: L1, LB, L). The Kenney glyphs become pictures like the game's (`<kc>` with the source
`game-art:pad-glyph:xbox:E005`): `pad_glyph_art.cpp` renders the glyph through FreeType with its ink box centred both
ways in a key's 16 dp box and its larger side 14 dp, so a shoulder pill (which the font sets on the baseline) and a
face button share the centre and the face's size; the game's pad pictures are centred the same way after upscaling
(`centre_rows` in `rml_imgui.cpp`). `prompt` has a 16 dp line, which puts the words' capitals on the box's middle; a
keycap's face (not its base) sits there too (`kc.key`, 1 dp down), and the F1 hint is a row of the same boxes. The
automap draws the glyphs through Dear ImGui (`pad_glyph_fonts.cpp`), each glyph's ink centred on the words' cap
height, the game's look there as Kenney's PlayStation pictures. Measured at 2560x1440 (Menu Size 100, 130, 200; every
look; F1 bar, Key Bindings, SETUP, a save screen): every picture's ink centre and the words' cap centre on the same row
(spread 0 px); the hint and the automap within half a pixel. `st_player_menu_test` checks every Kenney picture's ink is
centred within a texel and 14 dp across. Each screen's prompts' look is logged when it changes (`[menu] menu prompts:
nintendo`, `[automap] prompts: xbox`).

| Input | Does |
| --- | --- |
| Up / Down, W / S, d-pad, left stick | the row before / after (headings and notes are skipped, as are dimmed rows); held: again after 350 ms, then every 85 ms |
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
`port/ui/res/menu.rcss`): a section's text (the open one keeps its lit lens), a row's arrows, a slider's bar and knob, a key
binding's slots, a list's choices, a scrollbar's thumb, and the save screens' slots, prompts and dialog buttons. The rows, the Guide's topics and the setup's cards take the focus
when pointed at, which lights them. The key bar of the F1 menu only names keys and cannot be clicked, so it has none. Test: `player_menu_hover` (the picture with the pointer on a section differs, and only there).

### The mouse on a slider

Every number row's bar takes the mouse (`MenuModel::press_number`, `drag_number`, `release_number`;
`PlayerRows::drag`, `drag_end`): a press on the bar gives the row the focus and sets the value under the pointer (one
cursor sound when it changed); while the button is held the value follows the pointer's x wherever it goes, off the
bar and over other rows (the focus stays, the bar's ends hold beyond them); the release, anywhere, keeps it. A live
row (the volumes, Game Speed, and every slider the picture shows, `PREVIEW`: the CRT filter's, Sharpness, Field of View, Ambient
Occlusion, Deeper Shadows, Vignette, Film Grain, Shield Size, Trail Length and the minimap's Size, Range and
Opacity; st_menu_rows_test holds every `PREVIEW` slider to it) applies at each move without saving (`render_set_option`);
every row is applied and saved once, on the release (`menu_apply`), and a drag that ends where it started saves
nothing. The player menu's own Mouse Sensitivity is shown while held and set on the release. A click on a row's name
picks the row as before (a number refuses Confirm); the wheel scrolls the page, as in the other ports' menus
(holyland, citadel: RmlUi's scrolling), and never changes a value. The keys and the pad keep each row's step.

The mouse's steps (`number_at`): whole units on a range of 100 or less, else hundredths of the range:

| Rows | Range | Mouse step | Keys' step |
| --- | --- | --- | --- |
| the four volumes, Ambient Occlusion, Deeper Shadows, Vignette, Film Grain | 0..100 | 1 (1%) | 5 |
| Sharpness | 0..100 | 1 | 1 |
| Field of View | 40..110 degrees | 1 degree (coarser than 1% of 70 by nature) | 1 |
| Shield Size | 60..100% | 1 | 5 |
| Game Speed | 60..150% | 1 | between its presets 60, 75, 100, 125, 150 (a row's `stops`) |
| Map: Map Opacity, Opacity (minimap) | 40..100, 20..100% | 1 | 5 |
| Map: Size (minimap) | 10..45% | 1 | 1 |
| Map: Reveal Radius, Range (minimap) | 1..6, 1..8 blocks | 1 block | 1 |
| Panel Text Size, Menu Size | 50..200% | 1.5, rounded (hundredths of 150) | 10 |
| Map: Trail Length | 10..400 steps | 3.9, rounded | 10 |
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
Display row, the Graphics rows but Inscription Dimming, the FPS Counter, Shield Size and Transparent Shield, and the
Interface section's Automap, Trail, Trail Length and Minimap rows. When an input changes one of them (a key, a button, a
click on its arrow or list, a press or drag on its bar), the menu and the shade behind it fade out (150 ms, to
`preview_opacity`, 0), so the change can be seen, all but the row being changed: its whole row, label and value,
stays, its glow giving way to the spot (`#spot`, `place_spot`): a backing as dark as the window was and the glow's
light, both with soft edges (`game-art:spot-cap`, `spot-mid`, `spot-glow`, game_art.cpp), placed under the row each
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
actions, under Defaults, the three control schemes ([CONTROLS.md](CONTROLS.md) section 1): Keyboard and Mouse Defaults
and Keyboard Only Defaults put that scheme's keys back (the key slots; mouse look on, or off for Keyboard Only),
Controller Defaults the selected Controller Layout's buttons (the controller slots); the other slots are kept, and a note names the
scheme picked last. The actions are the game's features by name, in groups: Movement, Combat,
Items, View, System, Menus, Versus Mode: Player 1 and Player 2 (its fights' keys, CONTROLS.md "Versus mode") and, with
its cheat on, Cinematic Camera. A key may have one action in play and another in
menus; one whose two actions work at the same time is drawn red, and its row's note says which (`port_actions_clash`). The
port's fixed ways out (Enter, Escape, the mouse's two buttons in menus) are named above the groups. The game's own
BUTTON option is taken over: it opens Key Bindings here, on the first action's first controller slot ([CONTROLS.md](CONTROLS.md),
"The game's BUTTON page").

### Its look

| Part | From |
| --- | --- |
| The window | `ui_draw_window`'s 16x16 tiles (CLUT 544,504), corners, edges and middle, flipped as the game flips them, half see-through over a near-opaque wash |
| The open section | the pause menu's lit lens (`menu_main_draw`'s gouraud trapezoid) |
| The focused row | `row-glow`: the lit lens's colours, fading out to the right |
| Numbers | the option page's sound bar and knob |
| Controller buttons | the BUTTON configuration's pad buttons (each with its CLUT); L3 / R3, the d-pad, Start and Select drawn |
| Keys, mouse buttons | drawn (`port/ui/key_pictures.h`): see "Keyboard and mouse pictures". The map's small caps are `game_art.h`'s `keycap:W`, `keycap-arrow:DIR`, `mouse:BUTTON` |
| All text, but the hint's (the game's font, below) | Cabin Regular and Bold (`third_party/cabin`, SIL Open Font License, the face verdite1's menus use), in mixed case (`font-family: text`; `faces` in `port/ui/menu_fonts.cpp`) |
| Sizes | the name 17dp bold, the page's title 12dp bold, the help's title 8.5dp bold, rows and help 7.5dp, group headings 7dp bold |
| Colours | orange `#f88000` (the title, the focus), softer `#e0924c` (group headings), labels `#d2c8bc`, values `#ece2d4`, help `#c0b8ae`, notes `#9a9088`, off or dimmed `#7a746c` |

The disc's pieces are FDAT.T member 481, the 4-bit page at VRAM 576,256 (`port/ui/game_art.h`). A dp is one game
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

Until the player opens a menu, a small plate under the game's MP gauge, at the HUD's own pixel size, names the keys:
F1 and "OPTIONS", or L3 + R3 as pictures once a controller is in use (connected at the start, or its button pressed
last: `player_menu::note_device`). It fades in two seconds into play (the area's frame hook running) for 8 seconds,
and again for 5 when a controller is connected; once any menu has been opened it is not shown again that run. Counted
in the game's vblanks. Never shown headless or with `--kbm-events` (the tests' pictures stay as they were), except as
`--ui-shot hint@VBLANK`.

### The Load and Save screens

The game's memory card screen is replaced by the port's Load and Save screens ([SAVE_STATES.md](SAVE_STATES.md),
"Save screens"), drawn by the player menu in its look (`port/ui/save_screen.cpp`, `body.saves` in `menu.rcss`): the
slots where the sections are, the saves as rows with their pictures (`save-thumb:` images, `rml_imgui.cpp`), the
focused save's picture and facts in the help column, the title Load or Save, and a dialog over the window for writing over, deleting and renaming.
The game asks for the screen (`menu_saves_open`) and waits on it; the F1 menu does not open while it is shown.
`--ui-shot saves-load@V` (or `saves-save`, any name starting `saves`) writes its picture once the game has opened it.
`--menu-pause-headless` lets a menu hold the game headless as it does with a window (the pause loop), with
`--kbm-events`' clock going on through the pause and a pause of 20000 pictures ending the run (exit 3): the test of
backing out of the save screens. A release (key, mouse or controller button up) the menu takes also reaches the
controls, so a key let go in a menu is not left held for the game.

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
| `port/ui/key_caps.h`, `.cpp` | How a key, mouse button or controller button is drawn: which picture, its label, its width |
| `port/ui/key_pictures.h`, `.cpp`, `key_letters*` | The keys and the mouse as the menus' pictures, and the letters on them |
| `port/ui/pad_glyphs.h`, `.cpp` | The controller's looks: the setting, Auto's choice by controller type, each Kenney family's code points |
| `port/ui/pad_glyph_fonts.h`, `.cpp` | Kenney's fonts in Dear ImGui's atlas, for the automap's key lines |
| `port/ui/pad_glyph_art.h`, `.cpp` | a Kenney glyph as a picture for the menus: FreeType, ink centred in a key's 16 dp box |
| `port/ui/menu_model.h`, `.cpp` | Moving about the rows (focus, lists, slots), without RmlUi or settings (from KF4 holyland) |
| `port/ui/game_art.h`, `.cpp` | The disc's menu art: the image stream into a VRAM, the pieces cut from it; the drawn keys, mouse, stick, d-pad and glow |
| `port/ui/menu_fonts.h`, `.cpp` | RmlUi's font engine: Cabin through RmlUi's FreeType engine, any other family the game's font |
| `port/ui/game_font.h`, `.cpp` | The game's font for RmlUi |
| `port/ui/rml_imgui.h`, `.cpp` | RmlUi's drawing through a Dear ImGui draw list |
| `port/ui/res/menu.rml`, `menu.rcss` | The player menu's page and look (the sidebar, the rows, the help column, the keys), and the hint's |
| `port/include/port/menu_sounds.h` | The player menu's sounds: `port/platform/menu_sound.c` (made on a copy of the sound state), `game/st_menu_sounds.c` (the game's tone for each), `port/sdk/snd.c` (`port_snd_key_on_flushed`), `port/audio/audio.c` (the menu's stream) |
| `third_party/rmlui` | RmlUi 6.3 (`UPSTREAM.md`) |
| `third_party/freetype`, `third_party/cabin` | FreeType 2.14.3 for RmlUi's font engine; the Cabin TTF and its licence (`OFL.txt`) |
| `port/ui/menu_controls.cpp` | The Controls tab (a place for the keyboard and mouse controls' bindings and mouse settings) |
| `port/include/port/menu.h` | The platform's side: `menu_init`, `menu_event`, `menu_pad_filter`, `menu_paused`, `menu_draw`, ... |
| `port/render/render.c` | `render_set_option`, `render_get_option`, `render_settings_save`; the new keys `volume`, `music_volume`, `sfx_volume`, `video_volume`, `mute_footsteps`, `menu_pause`, `show_fps`, `ui_scale` |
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
VRAM, each binding's picture and the drawn keys, arrows and glow; each look's buttons for each setting and controller
type), `pad_glyphs_menu` / `_game` / `_saves` / `_automap` (`tools/kbm/pad_glyphs_*.txt`: each screen's prompts in
the forced look after a controller press, keys after a key press), `player_menu_shot` (the hint, Display, Controls,
Key Bindings at its start and end, the Guide, Audio, `dev-display` and the setup's Presets page over play at 16:9; fails on any RmlUi warning or missing
art), `player_menu_shot_4x3` (Graphics, Key Bindings and the old id `menu` at 960x720: the help still a column),
`player_menu_mouse_rest` (the mouse at rest leaves the focus to the keys as the rows scroll under it),
`player_menu_bindings` (`tools/kbm/player_menu_bindings.txt`: a key slot takes a key, a controller slot ignores a key
and takes a button, Delete while waiting empties, F1 gives up and leaves the menu open, Delete empties a slot, a wait
with no press gives up after its 300 vblanks; nothing saved), `state_player_menu_sounds` (the menu's four sounds between two
save states change nothing in the game), `player_menu_guide` (`tools/kbm/player_menu_guide.txt`: Down through the topics, Return gives the Damage page the
keys, Down scrolls it, logged as `[menu] guide page damage scrolled to N of M`, Escape gives them back), `st_guide_test`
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
