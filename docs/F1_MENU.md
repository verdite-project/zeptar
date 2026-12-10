# The F1 menu

An overlay over the game with every setting of the settings file, changed live and saved at once, and a Tools tab
for playtesting (save states, quick saves, the teleport, the frame time). Dear ImGui with its SDL3 and OpenGL 3
(or, with `gpu = vulkan`, Vulkan: port/ui/menu_gpu.h) backends (`third_party/imgui`, release 1.92.9b, as KF4 holyland vendors it), drawn into the window after the game's
picture in both renderers.

## 1. Use

| Input | Does |
| --- | --- |
| F1, or a controller's L3 + R3 together | open / close |
| Escape, Start, or B (with no list open) | close |
| mouse | click, scroll; the cursor is shown while the menu is open |
| arrows / d-pad, Enter / A, Escape / B | move, change, back (Dear ImGui's navigation) |
| Ctrl+Tab / Ctrl+Shift+Tab, L1 / R1 | next / previous tab |
| F11, Alt+Enter | fullscreen, as always |

While the menu is open the game sees no input (`menu_pad_filter`: no buttons; a button still held when it closes is
the game's again only once let go), Tab does not fast forward, and the F2..F10 keys are the menu's (its Tools tab has
them). The help of the row under the mouse or the keyboard / controller focus is shown under the tabs; a row that
cannot apply now is greyed with the reason in its help.

### Pausing

By default the game **holds still while the menu is open** (`menu_pause = 1`, Tools > This Menu > Pause While Open).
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

| Tab | Row | Key | Values | Live |
| --- | --- | --- | --- | --- |
| Display | Renderer | `renderer` | native, oracle | yes: the next picture; switching to the oracle shows one black picture (it had not drawn the frame on screen) |
| | Graphics API | `gpu` | gl, vulkan | yes: the window opens again on the other API before the next picture ([VULKAN.md](VULKAN.md)) |
| | PS1 Look | `ps1_look` | 0, 1 | yes (native) |
| | Fullscreen | `fullscreen` | 0, 1 | yes (window) |
| | Window Size | `window` | 960x720 .. 3840x2160 | yes: the window is resized (and shown as a window) |
| | Aspect Ratio | `aspect` | auto, 4:3, 16:10, 16:9, 21:9, 32:9 | yes (native, modern) |
| | Internal Resolution | `scale` | the window's, 1x..9x 240 lines | yes (native, modern) |
| Graphics | MSAA | `msaa` | off, 2x, 4x, 8x | yes (native, modern) |
| | Supersampling | `supersample` | off, 2x, 3x, 4x | yes (native, modern) |
| | 3D Textures | `filter` | nearest, bilinear, 3point | yes (native, modern) |
| | 2D (Text, HUD, Menus) | `filter_2d` | nearest, bilinear | yes (native, modern) |
| | Pictures and Movies | `filter_picture` | nearest, bilinear, sharp | yes (native, modern) |
| | Draw Distance and Fog | `draw_distance` | 1x .. 16x (the fog moves out with it) | yes (native, modern) |
| | Field of View | `fov` (new) | 40 .. 110 degrees, measured at 4:3; 56 is the PS1's | yes: while dragging (native, modern) |
| | Status Timers (HUD) | `status_display` (new) | 0, 1 | yes (native, modern; display only; [AUTOMAP.md](AUTOMAP.md) "The minimap and the status icons") |
| | Dim Behind Inscriptions (PS1 Quirks) | `message_dim` | 0, 1 | yes (native, modern; [M2_2D.md](M2_2D.md) section 4a) |
| Frame Rate | Interpolate | `interpolate` | 0, 1 | yes (native, modern) |
| | Vertical Sync | `vsync` | 0, 1 | yes (window) |
| | Frame Cap | `frame_cap` | none, 30 .. 360 | yes (native, interpolating) |
| | Extrapolate Camera | `extrapolate_camera` | 0, 1 | yes (native, interpolating) |
| | Smooth Texture Animation | `smooth_texture_anim` (new) | 0, 1 | yes (native, interpolating; display only; [M2_HIGHFPS.md](M2_HIGHFPS.md) section 9) |
| | FPS Counter | `show_fps` (new) | 0, 1 | yes: top right, also with the menu closed |
| Audio | Volume | `volume` (new) | 0..100 % | yes: heard while dragging (`SDL_SetAudioStreamGain`; `--dump-audio` keeps the full level) |
| Gameplay | No Blackout Between Areas | `skip_area_blackout` (new) | 0, 1 | yes (native, modern; display only; [GAMEPLAY.md](GAMEPLAY.md)) |
| Gameplay | Unlock With Keys You Carry | `auto_key` | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md)) |
| Gameplay | Potion Items First | `potions_first` | 0, 1 | yes, either renderer, not part of the PS1 look |
| Gameplay | Two-Handed Weapon Note | `two_handed_note` | 0, 1 | yes, either renderer, not part of the PS1 look ([STATS.md](STATS.md)) |
| Gameplay | No Loading Screens In Menus | `fast_menu_loads` (new) | 0, 1 | yes, either renderer, not part of the PS1 look ([GAMEPLAY.md](GAMEPLAY.md) "No loading screens in the pause menu") |
| Gameplay | Shield Size | `shield_size` (new) | 60..100 % | yes: while dragging (native, modern; display only; [M2_FEATURES.md](M2_FEATURES.md)) |
| Gameplay | Transparent Shield | `shield_ghost` (new) | 0, 1 | yes (native, modern; display only) |
| | Extended Stats: Stats Panels | `stats_overlay` (new) | 0, 1 | yes, either renderer ([STATS.md](STATS.md)) |
| | Compare | `stats_compare` (new) | 0, 1 | yes |
| | Special | `stats_special` (new) | 0, 1 | yes |
| | Spoilers | `stats_spoilers` (new) | 0, 1, 2 | yes |
| | Panel Side | `stats_side` (new) | auto, left, right | yes |
| | Panel Text Size | `stats_scale` (new) | 50..200 % | yes |
| Controls | (held for the keyboard and mouse controls) | | | |
| Map | Automap, Pause While Open, Full Map Opacity, Fog Reach, Trail, Recent Trail Length, Minimap, Corner, Size, Range, Opacity, Area Name (new: the area's name above the minimap) | `automap`, `automap_*` | see [AUTOMAP.md](AUTOMAP.md) | yes |
| Tools | Slot, Save / Load State (F5 / F7), Quick Save / Load (F2 / F4) | | the slot's file times | the save states' and quick saves' own functions |
| | Teleport: Area, Place, Teleport (F9 / F10) | | every area's arrival points | `port_teleport_select` + `port_teleport_go` |
| | Copy Position, Paste Position | | where you stand, to and from the clipboard (one line: `area 0 pos 250160 263616 258048 heading 3072  # SHADOW TOWER (load: F1 > Tools > Paste Position)`) | `port_teleport_exact` |
| | Performance | | pictures a second, mean and worst frame time, a graph of the last 240 pictures | |
| | Debug View | `debug` | none, vram | yes (native) |
| | Pause While Open | `menu_pause` (new) | 0, 1 | yes |
| | Menu Size | `ui_scale` (new) | 50..200 % (over the display's scaling) | yes |

Load State, Quick Load, Teleport and Paste Position close the menu (the player then sees where they went); the saves leave it open.
A change is written into the settings file at once (`render_settings_save`): only the keys the menu changed, each on
its own line where the file has it (its comment after the value kept), the others added at the end of the general part
(before `[controls]`, under the default file's comment for the key); every other line stays as it was. The file's
layout is [M2_FEATURES.md](M2_FEATURES.md)'s "The settings file's layout". The footer says "Saved to ...". Headless runs have no settings file unless `--render-settings FILE` names one,
so a change there is applied and not saved.

## 3. Files

| File | What |
| --- | --- |
| `port/ui/menu.cpp` | The menu: opening and closing, input, the pause decision, the tables of rows and tabs, the Tools tab, `--ui-*` |
| `port/ui/menu_rows.h` | `Row`, `Choice`, `Tab`, `menu_draw_rows`, `menu_apply`: how a tab is described |
| `port/ui/menu_controls.cpp` | The Controls tab (a place for the keyboard and mouse controls' bindings and mouse settings) |
| `port/include/port/menu.h` | The platform's side: `menu_init`, `menu_event`, `menu_pad_filter`, `menu_paused`, `menu_draw`, ... |
| `port/render/render.c` | `render_set_option`, `render_get_option`, `render_settings_save`; the new keys `volume`, `menu_pause`, `show_fps`, `ui_scale` |
| `port/platform/platform_sdl.c` | `menu_event` first in the event loop, `menu_pad_filter` on the pad, `menu_draw` before each swap, `menu_pause_loop`, `platform_apply_settings` (window, fullscreen, vsync, title) |
| `port/audio/audio.c` | `audio_set_volume`, `audio_device_pause` |
| `port/platform/quicksave.c`, `savestate.c` | `port_teleport_select`, `port_teleport_describe`, `port_quick_slot_file`, `port_state_pending`, `port_state_slot_file` |
| `third_party/imgui` | Dear ImGui 1.92.9b (`UPSTREAM.md`) |

The menu runs on the host's stack (`host_vblank` -> `platform_vblank` and the pictures it presents), one thread, as
the save states' keys do. It uses SDL's GL functions (`imgl3wInit2(SDL_GL_GetProcAddress)`), so it works on a GLES 3.0
context too (`#version 300 es`). It is built only with SDL3 (`platform_none.c` has the option stubs).

## 4. Adding a setting

1. In `render.c`: the key in `set_option`, `render_get_option` and `option_names` (and the settings template).
2. In `menu.cpp`: one `Row` line in the tab's table: key, label, help, kind (toggle, choice with a `Choice` list,
   slider with min / max / step / format) and what it needs (`NEEDS_NATIVE`, `NEEDS_MODERN`, `NEEDS_WINDOW`,
   `NEEDS_HIGH_RATE`, `NEEDS_RESTART` for one that applies at the next start). Nothing else: drawing, applying,
   greying and saving follow from the row.
3. A tab of its own: a `Tab` line with a draw function (see `controls_tab`).

The **Controls tab** is `port/ui/menu_controls.cpp`: its `controls_rows` table and `controls_tab()` are the place for
key bindings and mouse sensitivity. A binding's "press a key" capture can read the events in `menu_event` before
ImGui does (the menu has every input while it is open). `menu_holds_input()` tells the controls' code that the menu
has the input; the menu turns relative mouse mode off when it opens and puts it back as it was when it closes, and
shows the cursor while open (hiding it again on close if it was hidden).

## 5. Headless and tests

| Option | Does |
| --- | --- |
| `--ui-open TAB` | the menu open at the start on TAB (display, graphics, framerate, audio, controls, tools) |
| `--ui-shot TAB@VBLANK[,...]` | the menu opened on TAB at that vblank; the window's picture (the menu over the game, at the window's resolution) written 4 pictures later as `DIR/ui_TAB_VBLANK.png`; closed after the last. `TAB:end@VBLANK`: the tab scrolled to its end (`DIR/ui_TAB_end_VBLANK.png`) |
| `--ui-shot-dir DIR` | where (default `.`) |
| `--automap-shot full@VBLANK\|mini@VBLANK[,...]` | the automap's full map or minimap, written as `DIR/amap_KIND_VBLANK.png` ([AUTOMAP.md](AUTOMAP.md)) |
| `--ui-set VBLANK:KEY=VALUE[,...]` | a setting changed at that vblank exactly as the menu changes it (applied, the window, saved) |

Headless, the menu starts only for `--ui-open` / `--ui-shot` / `--automap-shot`: tests and comparisons never create it. The menu is drawn
into the presented framebuffer only, after `render_present` / `present_gl_draw`: `--dump-frames`, `--dump-pictures` and
`--render-compare` read the renderer's own targets or VRAM and never contain it.

ctest: `menu_shot_native` (two tabs over play at 1280x720, native), `menu_shot_oracle` (800x600, the oracle),
`menu_settings` (`cmake/menu_settings.cmake`: a copy of `tools/state_tests/menu_settings.ini`, which has general keys
after its `[controls]` section as earlier builds wrote them, read as it is (`--print-settings 1`), then `--ui-set` over it
(each family of general keys, then `controls.forward` and `controls.mouse_sensitivity` as the Controls tab sets them):
values on their lines, comments and unknown keys kept, new keys added, every general key once and before the one
`[controls]`; a new run reads every value back), `state_menu_native` and
`state_menu_oracle` (the menu open twice between two save states; a run that loads the first state without the menu
reaches the same second state: the menu changes nothing in the game).

```sh
shadowtower --disc ... --headless --no-audio --start st --teleport 0:1 --renderer native --window 1920x1080 \
  --ui-shot display@700,graphics@760,framerate@820,audio@880,controls@940,tools@1000 --ui-shot-dir shots
```

## 6. Not done

- Key bindings and mouse settings (the keyboard and mouse controls' work fills the Controls tab).
- A first-start hint naming F1 (KF4 shows one until the menu is first opened).
- Menu sounds (KF4 plays the game's own).
