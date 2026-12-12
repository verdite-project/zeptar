# The first-start setup and its presets

On the first start Zeptar shows a short setup in the F1 menu's window: pick a preset, check the controls and the
display, and play. The other ports do the same (holyland, citadel and verdite1 all have one; this one copies their
shape). Code: `port/ui/setup.h` (the pages and their flow), `port/render/presets.c` (the values below).

## The presets

- **Classic**: Shadow Tower as it was on the PS1. The PS1 look, 4:3, the game's own frame rate, and nothing that
  changes how it plays.
- **Classic + Visuals**: the same game with every picture upgrade: the native renderer at the window's resolution,
  widescreen, the high frame rate, no wobble, MSAA, filtered textures, smoother lighting. Nothing that changes play.
- **Remake**: Classic + Visuals, plus the map and minimap, the stats panels, the fixes for the game's stat bugs and
  every convenience (keys used for you, potions first, no loading screens in the menus, and so on).

A preset is a list of values set once. The player can change any of them afterwards in F1. The file keeps which
preset was picked (`preset = remake`) for F1 to show; it sets nothing by itself.

## The setup

| Page | What it asks |
| --- | --- |
| Welcome | the three presets as cards; **Current Settings** (when there was a settings file); **Skip** (first start) or **Cancel** (run again) |
| Controls | Playing With (keyboard and mouse, or controller: only which rows show); the mouse's sensitivity, look and invert, or a note on the controller |
| Display | Fullscreen, PS1 Look, Aspect Ratio, Interpolate, MSAA (the F1 rows themselves) |
| Ready | Finish |

Its title is SETUP where the F1 menu's is OPTIONS (`game-art:plate-setup`: the letters cut from the same row of the
game's plates as OPTIONS, port/ui/game_art.cpp), first start and Run Setup Again alike.

- **When**: at launch, the first vblank the menu has started (`setup_at_launch`, port/ui/menu.cpp), over STR.EXE's
  boot logo, while settings.ini's `setup_version` is below `PORT_SETUP_VERSION` (1). The menu's art and font are
  read off the disc, not from the game, so it can draw before any picture of the game's. The picture settings are
  chosen before the intro, and they apply at once (the renderer reads them at each picture). holyland and citadel
  show theirs at the start of play in the hint's place; the owner wanted it at launch. The F1 hint is then not shown
  at the start of play (the Ready page names the keys).
- **Held**: the game holds still under it, whatever Pause While Open says (`menu_paused`, `menu_pause_loop` in
  platform_sdl.c): the game's vblank is not counted, so the logos and movies stop where they are, their XA and the
  game's sound device pause, and no title timeout or demo runs. Its input is the menu's (a key held at Finish is not
  passed on to the game until let go, so Enter does not skip the intro). After Finish or Skip the boot goes on where
  it was. A save state loaded meanwhile goes through as with the F1 menu (`port_state_pending`). F1 does not close
  it.
- **New players** (no settings.ini): the Welcome has the three cards and Skip.
- **Existing players** (a settings.ini from before the setup, which has no `setup_version`): they see it once too,
  with a fourth card, **Current Settings**, which goes on with every value as it is. Nothing changes unless they pick
  a preset. Skip also leaves everything as it is.
- **Again**: F1 > Display > Run Setup Again. Its Welcome has Cancel (and Escape there does the same), which puts
  back everything the setup changed. The help of Run Setup Again names the preset last picked.
- **Done**: Finish, Skip or Cancel write `setup_version = 1`. Closing the game in the middle does not: the setup
  shows again next time. Raise `PORT_SETUP_VERSION` (`port/include/port/presets.h`) to show it to everyone again.
- **Never in tests**: not headless, not under a test's input (`--kbm-events`, `--input`), not with `--ui-shot` or
  `--ui-open`, as the hint. `--first-start` shows it in any run; `--ui-shot setup@V` / `setup-PAGE@V` takes its
  picture (pages: welcome, controls, display, ready).
- **`--preset classic|visuals|remake`** applies a preset over the settings file at the start and saves it there, as a
  card does (and marks the setup as done). The command line's own options still win over it.

| Input | Does |
| --- | --- |
| Up / Down, W / S, d-pad, left stick | the row before / after |
| Left / Right, A / D | change a value |
| Enter, Space, F, Cross / A, a click | a card, Next, Finish; open a choice's list |
| E / Q, Page Down / Up, Tab, R1 / L1 | the next / previous page (the Welcome is left by a card) |
| Start | the next page |
| Escape, Backspace, Circle / B, a right click | the page before; on the Welcome run again: Cancel |
| a click on a page in the sidebar | that page, once reached |

## Every setting, by class

- **a**: picture only. Classic has the PS1's value, Classic + Visuals and Remake the upgrade.
- **a\***: picture only, but every preset keeps the PS1's value (borderline: see below).
- **b**: a convenience or a change to play. Remake only.
- **c**: personal or hardware. No preset touches it.
- **cheat**: a cheat or a spoiler (hidden in F1 until unlocked). No preset touches it.

`preset_values` in `cmake/setup_presets_check.cmake` reads this table: a value in the three preset columns is what
the setup must write for that key (`-`: the preset does not touch it).

| Key | F1 row | Class | Classic | Classic + Visuals | Remake | Why |
| --- | --- | --- | --- | --- | --- | --- |
| `renderer` | (developers' menu) | a | native | native | native | The PS1 look and every upgrade need the native renderer. |
| `ps1_look` | Display > PS1 Look | a | 1 | 0 | 0 | The PS1's own picture: 320x240, wobble, 20 fps, 4:3. |
| `gpu` | Display > Graphics API | c | - | - | - | Hardware. |
| `fullscreen` | Display > Fullscreen | c | - | - | - | Personal (the setup's Display page asks). |
| `window` | Display > Window Size | c | - | - | - | Personal. |
| `aspect` | Display > Aspect Ratio | a | 4:3 | auto | auto | Widescreen. |
| `scale` | Display > Internal Resolution | a | 1 | 0 | 0 | Classic: the PS1's 240 lines, also with the PS1 look turned off later. |
| `msaa` | Graphics > MSAA | a | 0 | 4 | 4 | |
| `supersample` | Graphics > Supersampling | c | - | - | - | Hardware: costs N x N the pixels, so it stays the player's call. |
| `filter` | Graphics > 3D Textures | a | nearest | bicubic | bicubic | |
| `sharpness` | Graphics > Sharpness | a | 100 | 100 | 100 | Only with Sharp; its default everywhere. |
| `texture_aa` | Graphics > Texture Anti-Aliasing | a | 1 | 4 | 4 | |
| `filter_2d` | Graphics > 2D (Text, HUD, Menus) | a | nearest | nearest | nearest | Nearest is the better look for the pixel art too. |
| `filter_picture` | Graphics > Pictures and Movies | a | nearest | bilinear | bilinear | |
| `draw_distance` | Graphics > Draw Distance and Fog | a\* | 1 | 1 | 1 | Borderline. The fog is the tower's atmosphere, and the M2 decision was retail fog by default. |
| `fov` | Graphics > Field of View | a\* | 56 | 56 | 56 | Borderline. Wider changes what you see around you; 56 is the PS1's. |
| `smooth_shading` | Graphics > Smooth Shading | a | 0 | 1 | 1 | |
| `texture_deband` | Graphics > Smooth Painted Shadows | a | 0 | 1 | 1 | |
| `dither` | Graphics > Dither | a | 0 | 1 | 1 | The 10-bit picture's dither (no banding), not the PS1's. |
| `ssao` | Graphics > Ambient Occlusion | a\* | 0 | 0 | 0 | Borderline: a style, not a fix. Off by default. |
| `darkness` | Graphics > Deeper Shadows | a\* | 0 | 0 | 0 | Borderline: a style. |
| `fog_shape` | Graphics > Darkness Shape | a\* | planar | planar | planar | Borderline: radial is a different look, not a better one. |
| `vignette` | Graphics > Vignette | a\* | 0 | 0 | 0 | Borderline: a style. |
| `film_grain` | Graphics > Film Grain | a\* | 0 | 0 | 0 | Borderline: a style. |
| `status_display` | Graphics > Status Timers | b | 0 | 0 | 1 | Borderline: display only, but it tells you more (seconds left) than the PS1 did. |
| `message_dim` | Graphics > Dim Behind Inscriptions | a | 0 | 1 | 1 | Fixes a PS1 flash; reads the same. |
| `interpolate` | Frame Rate > Interpolate | a | 0 | 1 | 1 | The high frame rate. The game still ticks at its own rate. |
| `vsync` | Frame Rate > Vertical Sync | c | - | - | - | Hardware. |
| `frame_cap` | Frame Rate > Frame Cap | c | - | - | - | Hardware. |
| `extrapolate_camera` | Frame Rate > Extrapolate Camera | a\* | 0 | 0 | 0 | Borderline: can overshoot, and is one of the mouse-jitter suspects (WRAPUP). |
| `smooth_texture_anim` | Frame Rate > Smooth Texture Animation | a | 0 | 1 | 1 | Borderline but picture only: the lava moves between the ticks. |
| `show_fps` | Frame Rate > FPS Counter | c | - | - | - | Personal. |
| `volume` | Sound > Master Volume | c | - | - | - | Personal. |
| `music_volume` | Sound > Music | c | - | - | - | Personal. |
| `sfx_volume` | Sound > Sound Effects | c | - | - | - | Personal. |
| `video_volume` | Sound > Video and Voices | c | - | - | - | Personal. |
| `mute_footsteps` | Sound > Mute Footsteps | c | - | - | - | Personal. |
| `tick_rate` | Gameplay > Tick Rate | c | - | - | - | Borderline: the game's speed. Left alone, as holyland's presets leave game speed alone; the default is the PS1's typical 15. |
| `skip_area_blackout` | Gameplay > No Blackout Between Areas | b | 0 | 0 | 1 | A convenience, though display only. |
| `auto_key` | Gameplay > Unlock With Keys You Carry | b | 0 | 0 | 1 | |
| `potions_first` | Gameplay > Potion Items First | b | 0 | 0 | 1 | |
| `two_handed_note` | Gameplay > Two-Handed Weapon Note | b | 0 | 0 | 1 | |
| `fast_menu_loads` | Gameplay > No Loading Screens In Menus | b | 0 | 0 | 1 | |
| `shield_size` | Gameplay > Shield Size | a\* | 100 | 100 | 100 | Borderline: a smaller shield shows more of the screen while blocking. |
| `shield_ghost` | Gameplay > Transparent Shield | a\* | 0 | 0 | 0 | Borderline: as Shield Size. |
| `stats_overlay` | Gameplay > Stats Panels | b | 0 | 0 | 1 | The extended stats. |
| `stats_compare` | Gameplay > Compare | b | 1 | 1 | 1 | What the panels show once on: on in every preset, so turning the panels on later shows them whole. |
| `stats_special` | Gameplay > Special | b | 1 | 1 | 1 | As Compare. |
| `stats_spoilers` | Cheats > Spoilers | cheat | - | - | - | Level 2 tells creatures' weaknesses before you meet them. |
| `stats_side` | Gameplay > Panel Side | c | - | - | - | Personal layout. |
| `stats_scale` | Gameplay > Panel Text Size | c | - | - | - | Personal. |
| `fix_weapon_element` | Gameplay > Weapon Elements | b | 0 | 0 | 1 | Changes play: a retail bug fixed. |
| `fix_focus_speed` | Gameplay > Focus and Speed Gauges | b | 0 | 0 | 1 | Changes play: a retail bug fixed. |
| `fix_magic_attack_display` | Gameplay > Magic Attack Figure | b | 0 | 0 | 1 | Display only, but a stat fix. |
| `menu_pause` | Gameplay > Pause While Open | c | - | - | - | Personal. |
| `ui_scale` | Gameplay > Menu Size | c | - | - | - | Personal. |
| `automap` | Map > Automap | b | 0 | 0 | 1 | |
| `automap_minimap` | Map > Minimap | b | 1 | 1 | 1 | Shown only with the automap on: on in every preset, so turning the automap on later brings the minimap. |
| `automap_pause` | Map > Pause While Open | c | - | - | - | Personal. |
| `automap_full_opacity` | Map > Full Map Opacity | c | - | - | - | Personal. |
| `automap_fog_reach` | Map > Fog Reach | c | - | - | - | Personal. |
| `automap_trail` | Map > Trail | c | - | - | - | Personal. |
| `automap_trail_steps` | Map > Recent Trail Length | c | - | - | - | Personal. |
| `automap_minimap_corner` | Map > Corner | c | - | - | - | Personal layout. |
| `automap_minimap_size` | Map > Size | c | - | - | - | Personal layout. |
| `automap_minimap_zoom` | Map > Range | c | - | - | - | Personal layout. |
| `automap_minimap_opacity` | Map > Opacity | c | - | - | - | Personal layout. |
| `automap_minimap_area_name` | Map > Area Name | c | - | - | - | Borderline: part of the minimap's look; on by default. |
| `automap_cheat_reveal` | Cheats > Reveal Map | cheat | - | - | - | |
| `automap_cheat_items` | Cheats > Items | cheat | - | - | - | |
| `automap_cheat_creatures` | Cheats > Creatures | cheat | - | - | - | |
| `automap_cheat_secrets` | Cheats > Secrets | cheat | - | - | - | |
| `automap_cheat_hints` | Cheats > Hints | cheat | - | - | - | The guide's hand-written hints. |
| `controls.*` | Controls, Key Bindings | c | - | - | - | The mouse's settings and every binding (the setup's Controls page asks the mouse's). |

Not in the list: the developers' menu's own keys (`debug`, `automap_cheat_ids`, `save_slot`), and the setup's own
(`setup_version`, `preset`, `cheats_shown`). There is no "skip intro" setting (only `--skip-frontend`, for tests).

### Borderline, for the owner to decide

- Draw distance and fog: retail (1x) in every preset, Remake included.
- Field of view: the PS1's 56 everywhere.
- Ambient occlusion, deeper shadows, radial darkness, vignette, film grain: off everywhere (styles, not upgrades).
- Shield size and transparent shield: the PS1's everywhere.
- Status timers: Remake only (they tell more than the PS1 did).
- Smooth texture animation: picture only, so on in Classic + Visuals.
- Extrapolate camera: off everywhere until the mouse jitter is understood.
- Tick rate: never touched (game speed).
- Area name over the minimap: never touched.
- Supersampling: never touched (hardware).
- The PS1 look and the frame rate (WRAPUP "PS1 mode: allow an fps unlock"): Classic keeps the PS1's frame rate.
  Today the PS1 look forces interpolation off anyway.

## Tests

- `player_menu_shot`: the Welcome's picture (`setup@780`).
- `setup_presets` (`cmake/setup_presets_check.cmake`, which writes its key presses): `--first-start` with a fresh
  settings file; the keys pick each card in turn and walk to Finish; the written file must hold every value of this
  table's column for that preset, `setup_version = 1` and `preset = NAME`. A fourth run picks Skip and checks nothing
  of the table was written.
- `setup_at_launch` (`tools/kbm/setup_at_launch.txt`): `--first-start` from the boot, no `--skip-frontend`: the
  setup opens at vblank 1 in STR.EXE, its sounds come from the disc's bank, Classic and Finish go through before the
  title.
