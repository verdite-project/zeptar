# The first-start setup and its presets

On the first start Zeptar shows a short setup in the F1 menu's window: pick a preset, tune the lighting over a still
view of the game, check the controls, the display, the sound and the optional features, and play. The other ports do the same (holyland, citadel and verdite1 all have one; this one copies their
shape). Code: `port/ui/setup.h` (the pages and their flow), `port/render/presets.c` (the values below).

## The presets

They follow holyland's (Original, Balanced, Modern; `port/ui/setup_pages.cpp` there) and its rule: what changes how the
game plays, or tells more than it did, is off in every preset, for the player to turn on. The exceptions are Seamless Doors
(the owner's choice, 2026-12-26) and Enemy Tracking, on in Modern.

- **Original**: Shadow Tower as it was on the PS1. The PS1 look, 4:3, the game's own frame rate, its controller layout.
- **Balanced**: the same game, sharp and smooth: the native renderer at the window's resolution, still 4:3, the high
  frame rate, no wobble, MSAA, filtered textures, smoother lighting, no loading screens in the menus (Instant Menus),
  short transitions (Quick Interactions) and
  no black on entering an area (Skip Blackout). Nothing that changes play but a controller's
  sticks, which are twin-stick ([CONTROLS.md](CONTROLS.md) section 5).
- **Modern**: Balanced with widescreen, Seamless Doors, Enemy Tracking and small conveniences: Geometry Fixes, Status Timers, Auto
  Unlock, Potions First.
- **In none**: the map and minimap, Item Stats, Item Categories, Run Button (which no page offers), the two bug fixes, versus mode's changes.
  The setup's Gameplay and Map and HUD pages offer them (versus mode's: F1). `st_presets_test` holds the rule.

Until 2026-12-26 they were Classic, Classic + Visuals and Remake (which turned everything on). A settings file that names
one of those keeps its values; its `preset` reads as none.

A preset is a list of values set once, each a row in F1 (the setup never sets what the menu does not show). The player
can change any of them afterwards in F1. The file keeps which preset was picked (`preset = modern`) for F1 to show; it
sets nothing by itself.

## The setup

| Page | What it asks |
| --- | --- |
| Presets | the three presets as cards; **Current Settings** (when there was a settings file); **Skip** (first start) or **Cancel** (run again) |
| Lighting | Ambient Occlusion, Deeper Shadows, Fog Shape, Smooth Shading, Vignette, Film Grain (the F1 rows themselves), and Compare: a panel at the left, a view of the game beside it (below). Not in the PS1 look, which turns them all off: Original goes on to Controls, and the page stays dim in the sidebar |
| Controls | Input Device (Keyboard and Mouse, or Controller; it starts on what was used) only chooses which rows show, as Holyland's: Mouse Sensitivity and Invert Mouse Y, or Controller Layout, Twin-Stick Controls and Button Prompts (the F1 rows themselves; [CONTROLS.md](CONTROLS.md) section 1). Cancel puts the bindings back too |
| Display | Fullscreen, PS1 Look, Aspect Ratio, Frame Interpolation, MSAA, Geometry Fixes (the F1 rows themselves) |
| Audio | Master Volume, Music, Sound Effects, Movies and Voices, Mute Footsteps (the F1 rows themselves). It took the place of a Buttons page on 2026-12-26: single keys are changed in F1 > Key Bindings |
| Gameplay | Conveniences (Auto Unlock, Skip Blackout, Instant Menus, Quick Interactions, Potions First, Item Categories), Bug Fixes (Weapon Elements, Focus and Speed Gauges), then Changes to the Original: Seamless Doors, Game Speed |
| Map and HUD | Automap (with Pause While Open, Map Opacity, Trail, Minimap and its position, size, range and opacity), Status Timers, HUD Fade, Item Stats (with Special). An option of a feature shows only while the feature is on, on both pages. Those the PS1 look cannot show are dim there |
| Finish | Finish |

Its title is the page's name alone, first start and Run Setup alike.

- **When**: at launch, the first vblank the menu has started (`setup_at_launch`, port/ui/menu.cpp), over STR.EXE's
  boot logo, while settings.ini's `setup_version` is below `PORT_SETUP_VERSION` (1). The menu's art and font are
  read off the disc, not from the game, so it can draw before any picture of the game's. The picture settings are
  chosen before the intro, and they apply at once (the renderer reads them at each picture). holyland and citadel
  show theirs at the start of play in the hint's place; the owner wanted it at launch. The F1 hint is then not shown
  at the start of play (the Finish page names the keys).
- **Held**: the game holds still under it (`menu_paused`, `menu_pause_loop` in
  platform_sdl.c): the game's vblank is not counted, so the logos and movies stop where they are, their XA and the
  game's sound device pause, and no title timeout or demo runs. Its input is the menu's (a key held at Finish is not
  passed on to the game until let go, so Enter does not skip the intro). After Finish or Skip the boot goes on where
  it was. A save state loaded meanwhile goes through as with the F1 menu (`port_state_pending`). F1 does not close
  it.
- **New players** (no settings.ini): the Presets page has the three cards and Skip.
- **Existing players** (a settings.ini from before the setup, which has no `setup_version`): they see it once too,
  with a fourth card, **Current Settings**, which goes on with every value as it is. Nothing changes unless they pick
  a preset. Skip also leaves everything as it is.
- **Again**: F1 > General > Run Setup. Its Presets page has Cancel (and Escape there does the same), which puts
  back everything the setup changed. The help of Run Setup names the preset last picked ("Last preset").
- **Done**: Finish, Skip or Cancel write `setup_version = 1`. Closing the game in the middle does not: the setup
  shows again next time. Raise `PORT_SETUP_VERSION` (`port/include/port/presets.h`) to show it to everyone again.
- **Never in tests**: not headless, not under a test's input (`--kbm-events`, `--input`), not with `--ui-shot` or
  `--ui-open`, as the hint. `--first-start` shows it in any run; `--ui-shot setup@V` / `setup-PAGE@V` takes its
  picture (pages: welcome, lighting, controls, display, audio, gameplay, interface, ready).
- **`--preset original|balanced|modern`** applies a preset over the settings file at the start and saves it there, as a
  card does (and marks the setup as done). The command line's own options still win over it.

| Input | Does |
| --- | --- |
| Up / Down, W / S, d-pad, left stick | the row before / after |
| Left / Right, A / D | change a value |
| Enter, Space, E, A, a click | a card, Next, Finish; open a choice's list |
| C / Z, Page Down / Up, RB / LB | the next / previous page (the Presets page is left by a card the first time; come back to it, C goes on with nothing reset) |
| F (Details), Delete, X | on the Lighting page: Compare on or off, whatever row has the focus |
| Start | the next page |
| Escape, Backspace, Tab, B, a right click | the page before; on the Presets page run again: Cancel |
| a click on a page in the sidebar | that page, once reached |

## The lighting preview

The setup comes before the intro, when the game has no 3D view to show the lighting on. So the Lighting page shows a
still one: the chapel of area 4, from the place and angle in `port/platform/setup_preview_child.c`. Only those
numbers are in Zeptar; the scene is made from the player's disc each time.

- **How**: a second, hidden Zeptar (`zeptar --setup-preview DISC`, started by Zeptar alone) runs the real game from
  the disc with no window, sound, GPU, memory card, settings or files, teleports there, holds the view, and writes the
  newest frame record and the VRAM to its output (`render_record_pack`, port/render/render_frame.c): the world and its
  models, without creatures, their shadows, the hands or anything 2D. Then it ends. Zeptar reads it on a thread
  (port/ui/setup_preview.cpp) and the native renderer draws that record under the page with the settings as they are
  (`render_preview_show`), so each change shows at once.
- **The player's own game** takes no part: it stays held where it was, and nothing of it is saved, swapped or put
  back. That is why the boot goes on exactly as with no preview.
- **When**: started as the setup opens, behind the Presets page, at a low priority. A page opened before it is ready
  says "Loading preview..." and works as usual.
- **In play** (Run Setup) the page shows the player's own view, with no second Zeptar.
- **Without it** (it ended badly, took over 60 seconds or could not start): "Preview unavailable.", black beside the
  page, every row usable. The log has the reason (`[menu] setup preview: none, ...`). With the oracle renderer the page
  is passed, as in the PS1 look.
- **Closing** the setup or the game ends a hidden Zeptar still running (on Windows also if Zeptar crashes: a job
  object).
- **Compare** draws the view with the page's six settings off (`render_lighting_bypass`); no setting is changed, and
  a change of any of them or leaving the page ends it.
- Draw Distance is not on the page: 3x changes this view by at most 8 of 255 steps.

## Every setting, by class

- **a**: picture only. Original has the PS1's value, Balanced and Modern the upgrade (widescreen: Modern only).
- **a\***: picture only, but every preset keeps the PS1's value (borderline: see below).
- **b**: a convenience that leaves the game's balance alone. Modern; Balanced too where it only removes a wait.
- **d**: a change to how the game plays, or to what it tells. Off in every preset, but Seamless Doors and Enemy Tracking in Modern.
- **c**: personal or hardware. No preset touches it.
- **cheat**: a cheat or a spoiler (hidden in F1 until unlocked). No preset touches it.

`preset_values` in `cmake/setup_presets_check.cmake` reads this table: a value in the three preset columns is what
the setup must write for that key (`-`: the preset does not touch it).

| Key | F1 row | Class | Original | Balanced | Modern | Why |
| --- | --- | --- | --- | --- | --- | --- |
| `renderer` | (developers' menu) | a | native | native | native | The PS1 look and every upgrade need the native renderer. |
| `ps1_look` | Display > PS1 Look | a | 1 | 0 | 0 | The PS1's own picture: 320x240, wobble, 4:3. The picture only: the frame rate is `interpolate`'s. |
| `gpu` | Display > Graphics API | c | - | - | - | Hardware. |
| `fullscreen` | Display > Fullscreen | c | - | - | - | Personal (the setup's Display page asks). |
| `window` | Display > Window Size | c | - | - | - | Personal. |
| `aspect` | Display > Aspect Ratio | a | 4:3 | 4:3 | auto | Widescreen, in Modern alone, as holyland. |
| `scale` | Graphics > Internal Resolution | a | 1 | 0 | 0 | Original: the PS1's 240 lines, also with the PS1 look turned off later. |
| `msaa` | Graphics > MSAA | a | 0 | 4 | 4 | |
| `supersample` | Graphics > Supersampling | c | - | - | - | Hardware: costs N x N the pixels, so it stays the player's call. |
| `filter` | Graphics > Texture Filter | a | nearest | sharp | sharp | Crisp texels with smooth edges: the pixel art kept, without the stair steps. The default too (the owner's choice, 12-19; bicubic before). |
| `texture_aa` | Graphics > Anisotropic Filtering | a | 1 | 4 | 4 | |
| `draw_distance` | Graphics > Draw Distance | a\* | 1 | 1 | 1 | Borderline. The fog is the tower's atmosphere, and the M2 decision was retail fog by default. |
| `fov` | Graphics > Field of View | a\* | 56 | 56 | 56 | Borderline. Wider changes what you see around you; 56 is the PS1's. |
| `smooth_shading` | Graphics > Smooth Shading | a | 0 | 1 | 1 | |
| `geometry_fixes` | Graphics > Geometry Fixes | b | 0 | 0 | 1 | The models mended: the picture, and the floor of a stair it evens out ([GEOMETRY_FIXES.md](GEOMETRY_FIXES.md)). |
| `texture_deband` | Graphics > Texture Debanding | a | 0 | 1 | 1 | |
| `ssao` | Graphics > Ambient Occlusion | a\* | 0 | 0 | 0 | Borderline: a style, not a fix. Off by default. |
| `darkness` | Graphics > Deeper Shadows | a\* | 0 | 0 | 0 | Borderline: a style. |
| `fog_shape` | Graphics > Fog Shape | a\* | planar | planar | planar | Borderline: radial is a different look, not a better one. |
| `vignette` | Graphics > Vignette | a\* | 0 | 0 | 0 | Borderline: a style. |
| `film_grain` | Graphics > Film Grain | a\* | 0 | 0 | 0 | Borderline: a style. |
| `crt` | Display > CRT Filter | a\* | off | off | off | Borderline: a style. Original too: the PS1 look is the PS1's own picture, and a CRT filter is a taste on top of it (it works with the PS1 look). |
| `crt_scanlines` | Display > Scanlines | c | - | - | - | Personal: CRT Filter's Custom values. |
| `crt_mask` | Display > Phosphor Mask | c | - | - | - | Personal: as Scanlines. |
| `crt_mask_kind` | Display > Mask Type | c | - | - | - | Personal: as Scanlines. |
| `crt_curvature` | Display > Curvature | c | - | - | - | Personal: as Scanlines. |
| `crt_glow` | Display > Glow | c | - | - | - | Personal: as Scanlines. |
| `status_display` | Interface > Status Timers | b | 0 | 0 | 1 | Borderline: display only, but it tells you more (how much time is left) than the PS1 did. |
| `hud_fade` | Interface > HUD Fade | a\* | off | off | off | Borderline: a style; the PS1 always shows its HUD. |
| `interpolate` | Display > Frame Interpolation | a | 0 | 1 | 1 | The high frame rate. The game still ticks at its own rate. Original sets it off itself: the PS1 look no longer does (12-13), so Original's 20 fps is this row's. |
| `vsync` | Display > V-Sync | c | - | - | - | Hardware. |
| `frame_cap` | Display > Frame Cap | c | - | - | - | Hardware. |
| `show_fps` | Display > FPS Counter | c | - | - | - | Personal. |
| `volume` | Audio > Master Volume | c | - | - | - | Personal. |
| `music_volume` | Audio > Music | c | - | - | - | Personal. |
| `sfx_volume` | Audio > Sound Effects | c | - | - | - | Personal. |
| `video_volume` | Audio > Movies and Voices | c | - | - | - | Personal. |
| `mute_footsteps` | Audio > Mute Footsteps | c | - | - | - | Personal. |
| `game_speed` | Gameplay > Game Speed | c | - | - | - | Borderline: the game's speed. Left alone, as holyland's presets leave game speed alone; the default is 100, a typical PS1 speed. |
| `seamless_doors` | Gameplay > Seamless Doors | d | 0 | 0 | 1 | A change to play ([SEAMLESS.md](SEAMLESS.md)). |
| `enemy_tracking` | Gameplay > Enemy Tracking | d | off | off | auto | A change to play, against Modern's own fast turning ([GAMEPLAY.md](GAMEPLAY.md)). Off by itself with the pad's buttons. |
| `shot_leading` | Gameplay > Shot Leading | d | 0 | 0 | 0 | A change to play ([GAMEPLAY.md](GAMEPLAY.md)). |
| `run_button` | Shift+F1 > Gameplay > Run Button | d | 0 | 0 | 0 | A change to play: a button to run, and a slower walk ([GAMEPLAY.md](GAMEPLAY.md)). |
| `walk_speed` | Shift+F1 > Gameplay > Walk Speed | c | - | - | - | Personal; only with Run Button. |
| `versus_time` | Gameplay > Round Time | d | 30 | 30 | 30 | Seconds. A change to play, versus mode only: with Balanced Creatures fights last longer ([VERSUS.md](VERSUS.md)). |
| `versus_2d` | Gameplay > 2D Controls | d | 0 | 0 | 0 | A change to play, versus mode only ([VERSUS.md](VERSUS.md)). |
| `versus_balance` | Gameplay > Balanced Creatures | d | 0 | 0 | 0 | A change to play, versus mode only ([VERSUS.md](VERSUS.md)). |
| `skip_area_blackout` | Gameplay > Skip Blackout | b | 0 | 1 | 1 | A convenience, though display only. |
| `auto_key` | Gameplay > Auto Unlock | b | 0 | 0 | 1 | |
| `potions_first` | Interface > Potions First | b | 0 | 0 | 1 | |
| `item_categories` | Interface > Item Categories | d | 0 | 0 | 0 | One more step in the menu: taste, as in Holyland. |
| `merged_equipment` | Interface > Merged Equipment | d | 0 | 0 | 0 | One equipment screen instead of two: taste. |
| `fast_menu_loads` | Gameplay > Instant Menus | b | 0 | 1 | 1 | |
| `quick_interactions` | Gameplay > Quick Interactions | b | 0 | 1 | 1 | Only removes waits. |
| `shield_size` | Graphics > Shield Size | a\* | 100 | 100 | 100 | Borderline: a smaller shield shows more of the screen while blocking. |
| `shield_ghost` | Graphics > Transparent Shield | a\* | 0 | 0 | 0 | Borderline: as Shield Size. |
| `stats_overlay` | Interface > Item Stats | d | 0 | 0 | 0 | The extended stats. |
| `stats_special` | Interface > Special | d | 1 | 1 | 1 | What the pages show once on: on in every preset, so turning Item Stats on later shows them whole. |
| `stats_spoilers` | Cheats > Spoilers | cheat | - | - | - | Level 2 tells creatures' weaknesses before you meet them. |
| `fix_weapon_element` | Gameplay > Weapon Elements | d | 0 | 0 | 0 | Changes play: a retail bug fixed. |
| `fix_focus_speed` | Gameplay > Focus and Speed Gauges | d | 0 | 0 | 0 | Changes play: a retail bug fixed. |
| `ui_scale` | General > Menu Size | c | - | - | - | Personal. |
| `menu_language` | General > Language | c | - | - | - | Personal: the language of the menus. |
| `controller_layout` | Controls > Controller Layout | b | classic | classic | souls | Original is the PS1's own buttons (`classic`), Modern the hands on the bumpers (`souls`); a preset that changes it puts the layout's buttons into Key Bindings. |
| `japanese_controls` | Controls > Japanese Controls | c | - | - | - | Personal: which button confirms. |
| `instant_wasd` | Controls > Instant WASD | c | - | - | - | Personal: the walk keys at full speed at once. |
| `stick_controls` | Controls > Twin-Stick Controls | b | tank | twin | twin | Both are analog. Original keeps the PS1's layout; the others take the modern one (the owner's choice, though it changes how a controller plays in Balanced). |
| `stick_turn_speed` | Controls > Turn Speed | c | - | - | - | Personal. |
| `stick_invert_x` | Controls > Invert Right Stick X | c | - | - | - | Personal. |
| `stick_invert_y` | Controls > Invert Right Stick Y | c | - | - | - | Personal. |
| `pad_glyphs` | Controls > Button Prompts | c | - | - | - | Personal (the controller in hand). |
| `automap` | Interface > Automap | d | 0 | 0 | 0 | |
| `automap_minimap` | Interface > Minimap | d | 1 | 1 | 1 | Shown only with the automap on: on in every preset, so turning the automap on later brings the minimap. |
| `automap_pause` | Interface > Pause While Open | c | - | - | - | Personal. |
| `automap_full_opacity` | Interface > Map Opacity | c | - | - | - | Personal. |
| `automap_trail` | Interface > Trail | c | - | - | - | Personal. |
| `automap_minimap_corner` | Interface > Position | c | - | - | - | Personal layout. |
| `automap_minimap_size` | Interface > Size | c | - | - | - | Personal layout. |
| `automap_minimap_zoom` | Interface > Range | c | - | - | - | Personal layout. |
| `automap_minimap_opacity` | Interface > Opacity | c | - | - | - | Personal layout. |
| `automap_cheat_reveal` | Cheats > Reveal Map | cheat | - | - | - | |
| `automap_cheat_items` | Cheats > Items | cheat | - | - | - | |
| `automap_cheat_creatures` | Cheats > Creatures | cheat | - | - | - | |
| `automap_cheat_secrets` | Cheats > Secrets | cheat | - | - | - | |
| `automap_cheat_hints` | Cheats > Hints | cheat | - | - | - | The guide's hand-written hints. |
| `controls.*` | Controls, Key Bindings | c | - | - | - | The mouse's settings and every binding (the setup's Controls page asks the mouse's). |

Not in the list: the developers' menu's own keys (`debug`, `automap_cheat_ids`), the save slot (`current_slot`), versus mode's match
(`versus_opponent`, `versus_damage_1p`, `versus_damage_2p`: how the players want this one), and the setup's own
(`setup_version`, `preset`, `cheats_shown`). There is no "skip intro" setting (only `--skip-frontend`, for tests).

### Borderline, for the owner to decide

- Draw distance and fog: retail (1x) in every preset, Modern included.
- Field of view: the PS1's 56 everywhere.
- Ambient occlusion, deeper shadows, radial fog, vignette, film grain: off everywhere (styles, not upgrades).
- CRT filter: off everywhere, Original included (a style; Original is the PS1's picture as the console drew it, and
  the filter is one switch away in Display). Its Custom values are never touched.
- Shield size and transparent shield: the PS1's everywhere.
- Status timers: Modern only (they show how long an effect lasts, as holyland's Smith Job Timers).
- Game speed (`game_speed`): never touched.
- Supersampling: never touched (hardware).
- The PS1 look and the frame rate (WRAPUP "PS1 mode: allow an fps unlock", decided 12-13): the PS1 look is the
  picture only, the frame rate the player's ([M2_HIGHFPS.md](M2_HIGHFPS.md) section 10). Original keeps the PS1's
  frame rate through `interpolate = 0`; a player who turns the PS1 look on later keeps the frame rate they had.

## Tests

- `player_menu_shot`: the Presets page's picture (`setup@780`).
- `setup_presets` (`cmake/setup_presets_check.cmake`, which writes its key presses): `--first-start` with a fresh
  settings file; the keys pick each card in turn and walk to Finish; the written file must hold every value of this
  table's column for that preset, `setup_version = 1` and `preset = NAME`. A fourth run picks Skip and checks nothing
  of the table was written.
- `setup_lighting_picture`, `_state`, `_again`, `_classic` (`cmake/setup_lighting_check.cmake`): the view follows Ambient
  Occlusion and Deeper Shadows, and is black with no preview (`--setup-preview-test loading|fail`); the game's state
  and the files written are the same with the preview, without it and (from the boot) without the setup, in the
  opening movie and in a new game; Run Setup in play shows the game's view and Cancel puts every setting back;
  Original passes the page.
- `setup_controls` (`cmake/setup_controls.cmake`): Input Device, the layouts stepped through and Twin-Stick Controls off; the
  keys stay as they were.
- `setup_audio` (`tools/kbm/setup_audio.txt`): on the Audio page the volume is turned down, on Map and HUD
  Automap is turned on and its Map Opacity, which shows only then, is changed.
- `setup_at_launch` (`tools/kbm/setup_at_launch.txt`): `--first-start` from the boot, no `--skip-frontend`: the
  setup opens at vblank 1 in STR.EXE, its sounds come from the disc's bank, Original and Finish go through before the
  title.
