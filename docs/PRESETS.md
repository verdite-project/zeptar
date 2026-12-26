# The first-start setup and its presets

On the first start Zeptar shows a short setup in the F1 menu's window: pick a preset, tune the lighting over a still
view of the game, check the controls, the
buttons, the display and the optional features, and play. The other ports do the same (holyland, citadel and verdite1 all have one; this one copies their
shape). Code: `port/ui/setup.h` (the pages and their flow), `port/render/presets.c` (the values below).

## The presets

- **Classic**: Shadow Tower as it was on the PS1. The PS1 look, 4:3, the game's own frame rate, and nothing that
  changes how it plays.
- **Classic + Visuals**: the same game with every picture upgrade: the native renderer at the window's resolution,
  widescreen, the high frame rate, no wobble, MSAA, filtered textures, smoother lighting. Nothing that changes play but a
  controller's sticks, which are twin-stick ([CONTROLS.md](CONTROLS.md) section 5).
- **Remake**: Classic + Visuals, plus the map and minimap, the item stats, the fixes for the game's stat bugs and
  every convenience (keys used for you, potions first, no loading screens in the menus, and so on).

A preset is a list of values set once. The player can change any of them afterwards in F1. The file keeps which
preset was picked (`preset = remake`) for F1 to show; it sets nothing by itself.

## The setup

| Page | What it asks |
| --- | --- |
| Presets | the three presets as cards; **Current Settings** (when there was a settings file); **Skip** (first start) or **Cancel** (run again) |
| Lighting | Ambient Occlusion, Deeper Shadows, Fog Shape, Smooth Shading, Vignette, Film Grain (the F1 rows themselves), and Compare: a panel at the left, a view of the game beside it (below). Not in the PS1 look, which turns them all off: Classic goes on to Controls, and the page stays dim in the sidebar |
| Controls | Default Bindings: Keyboard and Mouse, Keyboard Only, Controller (Modern) or Controller (Classic) ([CONTROLS.md](CONTROLS.md) section 1). Picking one, the one shown included, puts its default keys (or controller buttons, with the layout's stick controls) into Key Bindings at once, keeping the other kind's, and saves; it starts on the scheme picked last (on Controller when a controller was used). Then the mouse's sensitivity, look and invert (Keyboard and Mouse), a note naming the turn, look and interact keys as bound (Keyboard Only), or Stick Controls, Button Prompts and a note on the two layouts (Controller). Cancel puts the bindings back too |
| Buttons | The hands (attack and guard, magic, swap), Interact and the quick items: Key Bindings' own rows, set and cleared the same way. It starts on the column of the device picked on Controls. Cancel puts them back. Picking Default Bindings again, or a preset with another controller layout, replaces them |
| Display | Fullscreen, PS1 Look, Aspect Ratio, Frame Interpolation, MSAA (the F1 rows themselves) |
| Quality of Life | The optional features as the preset set them, each to turn on or off: Run Button, Seamless Doors, Skip Blackout, Auto Unlock, Automap, Minimap; Instant Menus, Potions First, Two-Handed Note, Item Stats, Status Timers; the three gameplay fixes. Those the PS1 look cannot show are dim there |
| Finish | Finish |

Its title is the page's name alone, first start and Run Setup alike.

- **When**: at launch, the first vblank the menu has started (`setup_at_launch`, port/ui/menu.cpp), over STR.EXE's
  boot logo, while settings.ini's `setup_version` is below `PORT_SETUP_VERSION` (1). The menu's art and font are
  read off the disc, not from the game, so it can draw before any picture of the game's. The picture settings are
  chosen before the intro, and they apply at once (the renderer reads them at each picture). holyland and citadel
  show theirs at the start of play in the hint's place; the owner wanted it at launch. The F1 hint is then not shown
  at the start of play (the Finish page names the keys).
- **Held**: the game holds still under it, whatever Pause While Open says (`menu_paused`, `menu_pause_loop` in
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
  picture (pages: welcome, lighting, controls, buttons, display, qol, ready).
- **`--preset classic|visuals|remake`** applies a preset over the settings file at the start and saves it there, as a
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
| `ps1_look` | Display > PS1 Look | a | 1 | 0 | 0 | The PS1's own picture: 320x240, wobble, 4:3. The picture only: the frame rate is `interpolate`'s. |
| `gpu` | Display > Graphics API | c | - | - | - | Hardware. |
| `fullscreen` | Display > Fullscreen | c | - | - | - | Personal (the setup's Display page asks). |
| `window` | Display > Window Size | c | - | - | - | Personal. |
| `aspect` | Display > Aspect Ratio | a | 4:3 | auto | auto | Widescreen. |
| `scale` | Graphics > Internal Resolution | a | 1 | 0 | 0 | Classic: the PS1's 240 lines, also with the PS1 look turned off later. |
| `msaa` | Graphics > MSAA | a | 0 | 4 | 4 | |
| `supersample` | Graphics > Supersampling | c | - | - | - | Hardware: costs N x N the pixels, so it stays the player's call. |
| `filter` | Graphics > Texture Filter | a | nearest | sharp | sharp | Crisp texels with smooth edges: the pixel art kept, without the stair steps. The default too (the owner's choice, 12-19; bicubic before). |
| `sharpness` | Graphics > Sharpness | a | 100 | 100 | 100 | Only with Sharp; its default everywhere. |
| `texture_aa` | Graphics > Anisotropic Filtering | a | 1 | 4 | 4 | |
| `filter_2d` | Graphics > 2D Filter | a | nearest | nearest | nearest | Nearest is the better look for the pixel art too. |
| `filter_picture` | Graphics > Movie Filter | a | nearest | sharp | sharp | The same reason: no blur, and no uneven pixels at sizes that are not whole. The default too (12-19; bilinear before). |
| `draw_distance` | Graphics > Draw Distance | a\* | 1 | 1 | 1 | Borderline. The fog is the tower's atmosphere, and the M2 decision was retail fog by default. |
| `fov` | Graphics > Field of View | a\* | 56 | 56 | 56 | Borderline. Wider changes what you see around you; 56 is the PS1's. |
| `smooth_shading` | Graphics > Smooth Shading | a | 0 | 1 | 1 | |
| `draw_to_fog` | Graphics > Reduce Pop-In | b | 0 | 0 | 1 | The fog stays where it is; only what it already shows is no longer cut off. |
| `geometry_fixes` | Graphics > Geometry Fixes | b | 0 | 0 | 1 | The models mended: the picture, and the floor of a stair it evens out ([GEOMETRY_FIXES.md](GEOMETRY_FIXES.md)). |
| `texture_deband` | Graphics > Texture Debanding | a | 0 | 1 | 1 | |
| `dither` | Graphics > Dithering | a | 0 | 1 | 1 | The 10-bit picture's dither (no banding), not the PS1's. |
| `ssao` | Graphics > Ambient Occlusion | a\* | 0 | 0 | 0 | Borderline: a style, not a fix. Off by default. |
| `darkness` | Graphics > Deeper Shadows | a\* | 0 | 0 | 0 | Borderline: a style. |
| `fog_shape` | Graphics > Fog Shape | a\* | planar | planar | planar | Borderline: radial is a different look, not a better one. |
| `vignette` | Graphics > Vignette | a\* | 0 | 0 | 0 | Borderline: a style. |
| `film_grain` | Graphics > Film Grain | a\* | 0 | 0 | 0 | Borderline: a style. |
| `crt` | Display > CRT Filter | a\* | off | off | off | Borderline: a style. Classic too: the PS1 look is the PS1's own picture, and a CRT filter is a taste on top of it (it works with the PS1 look). |
| `crt_scanlines` | Display > Scanlines | c | - | - | - | Personal: CRT Filter's Custom values. |
| `crt_mask` | Display > Phosphor Mask | c | - | - | - | Personal: as Scanlines. |
| `crt_mask_kind` | Display > Mask Type | c | - | - | - | Personal: as Scanlines. |
| `crt_curvature` | Display > Curvature | c | - | - | - | Personal: as Scanlines. |
| `crt_glow` | Display > Glow | c | - | - | - | Personal: as Scanlines. |
| `status_display` | Interface > Status Timers | b | 0 | 0 | 1 | Borderline: display only, but it tells you more (how much time is left) than the PS1 did. |
| `hud_fade` | Interface > HUD Fade | a\* | off | off | off | Borderline: a style; the PS1 always shows its HUD. |
| `message_dim` | Graphics > Inscription Dimming | a | 0 | 1 | 1 | Fixes a PS1 flash; reads the same. |
| `interpolate` | Display > Frame Interpolation | a | 0 | 1 | 1 | The high frame rate. The game still ticks at its own rate. Classic sets it off itself: the PS1 look no longer does (12-13), so Classic's 20 fps is this row's. |
| `vsync` | Display > V-Sync | c | - | - | - | Hardware. |
| `frame_cap` | Display > Frame Cap | c | - | - | - | Hardware. |
| `extrapolate_camera` | Display > Camera Prediction | a\* | 0 | 0 | 0 | Borderline: can overshoot, and is one of the mouse-jitter suspects (WRAPUP). |
| `smooth_texture_anim` | Display > Smooth Texture Animation | a | 0 | 1 | 1 | Borderline but picture only: the lava moves between the ticks. |
| `show_fps` | Display > FPS Counter | c | - | - | - | Personal. |
| `volume` | Audio > Master Volume | c | - | - | - | Personal. |
| `music_volume` | Audio > Music | c | - | - | - | Personal. |
| `sfx_volume` | Audio > Sound Effects | c | - | - | - | Personal. |
| `video_volume` | Audio > Movies and Voices | c | - | - | - | Personal. |
| `mute_footsteps` | Audio > Mute Footsteps | c | - | - | - | Personal. |
| `game_speed` | Gameplay > Game Speed | c | - | - | - | Borderline: the game's speed. Left alone, as holyland's presets leave game speed alone; the default is 100, the PS1's limit. |
| `seamless_doors` | Gameplay > Seamless Doors | b | 0 | 0 | 1 | A change to play ([SEAMLESS.md](SEAMLESS.md)). |
| `run_button` | Gameplay > Run Button | b | 0 | 0 | 1 | A change to play: a button to run, and a slower walk ([GAMEPLAY.md](GAMEPLAY.md)). |
| `walk_speed` | Gameplay > Walk Speed | c | - | - | - | Personal; only with Run Button. |
| `versus_time` | Gameplay > Round Time | b | 30 | 30 | 60 | Seconds. A change to play, versus mode only: with Balanced Creatures fights last longer ([VERSUS.md](VERSUS.md)). |
| `versus_2d` | Gameplay > 2D Controls | b | 0 | 0 | 1 | A change to play, versus mode only ([VERSUS.md](VERSUS.md)). |
| `versus_balance` | Gameplay > Balanced Creatures | b | 0 | 0 | 1 | A change to play, versus mode only ([VERSUS.md](VERSUS.md)). |
| `versus_prompts` | Gameplay > Button Prompts | b | 0 | 0 | 1 | Words the PS1 does not have, in versus mode's menus ([VERSUS.md](VERSUS.md)). |
| `skip_area_blackout` | Gameplay > Skip Blackout | b | 0 | 0 | 1 | A convenience, though display only. |
| `auto_key` | Gameplay > Auto Unlock | b | 0 | 0 | 1 | |
| `potions_first` | Interface > Potions First | b | 0 | 0 | 1 | |
| `two_handed_note` | Interface > Two-Handed Note | b | 0 | 0 | 1 | |
| `fast_menu_loads` | Gameplay > Instant Menus | b | 0 | 0 | 1 | |
| `shield_size` | Graphics > Shield Size | a\* | 100 | 100 | 100 | Borderline: a smaller shield shows more of the screen while blocking. |
| `shield_ghost` | Graphics > Transparent Shield | a\* | 0 | 0 | 0 | Borderline: as Shield Size. |
| `stats_overlay` | Interface > Item Stats | b | 0 | 0 | 1 | The extended stats. |
| `stats_compare` | Interface > Compare | b | 1 | 1 | 1 | What the pages show once on: on in every preset, so turning Item Stats on later shows them whole. |
| `stats_special` | Interface > Special | b | 1 | 1 | 1 | As Compare. |
| `stats_spoilers` | Cheats > Spoilers | cheat | - | - | - | Level 2 tells creatures' weaknesses before you meet them. |
| `fix_weapon_element` | Gameplay > Weapon Elements | b | 0 | 0 | 1 | Changes play: a retail bug fixed. |
| `fix_focus_speed` | Gameplay > Focus and Speed Gauges | b | 0 | 0 | 1 | Changes play: a retail bug fixed. |
| `fix_magic_attack_display` | Gameplay > Magic Attack Display | b | 0 | 0 | 1 | Display only, but a stat fix. |
| `menu_pause` | General > Pause While Open | c | - | - | - | Personal. |
| `ui_scale` | General > Menu Size | c | - | - | - | Personal. |
| `controller_layout` | Controls > Controller Layout | b | classic | modern | modern | Classic is the PS1's own buttons; a preset that changes it puts the layout's buttons into Key Bindings. |
| `stick_controls` | Controls > Stick Controls | b | tank | twin | twin | Both are analog. Classic keeps the PS1's layout; the others take the modern one (the owner's choice, though it changes how a controller plays in Classic + Visuals). |
| `stick_turn_speed` | Controls > Turn Speed | c | - | - | - | Personal. |
| `stick_invert_x` | Controls > Invert Right Stick X | c | - | - | - | Personal. |
| `stick_invert_y` | Controls > Invert Right Stick Y | c | - | - | - | Personal. |
| `pad_glyphs` | Controls > Button Prompts | c | - | - | - | Personal (the controller in hand). |
| `automap` | Interface > Automap | b | 0 | 0 | 1 | |
| `automap_minimap` | Interface > Minimap | b | 1 | 1 | 1 | Shown only with the automap on: on in every preset, so turning the automap on later brings the minimap. |
| `automap_pause` | Interface > Pause While Open | c | - | - | - | Personal. |
| `automap_full_opacity` | Interface > Map Opacity | c | - | - | - | Personal. |
| `automap_fog_reach` | Interface > Reveal Radius | c | - | - | - | Personal. |
| `automap_trail` | Interface > Trail | c | - | - | - | Personal. |
| `automap_trail_steps` | Interface > Trail Length | c | - | - | - | Personal. |
| `automap_minimap_corner` | Interface > Position | c | - | - | - | Personal layout. |
| `automap_minimap_size` | Interface > Size | c | - | - | - | Personal layout. |
| `automap_minimap_zoom` | Interface > Range | c | - | - | - | Personal layout. |
| `automap_minimap_opacity` | Interface > Opacity | c | - | - | - | Personal layout. |
| `automap_minimap_area_name` | Interface > Area Name | c | - | - | - | Borderline: part of the minimap's look; on by default. |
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

- Draw distance and fog: retail (1x) in every preset, Remake included.
- Field of view: the PS1's 56 everywhere.
- Ambient occlusion, deeper shadows, radial fog, vignette, film grain: off everywhere (styles, not upgrades).
- CRT filter: off everywhere, Classic included (a style; Classic is the PS1's picture as the console drew it, and
  the filter is one switch away in Display). Its Custom values are never touched.
- Shield size and transparent shield: the PS1's everywhere.
- Status timers: Remake only (they tell more than the PS1 did).
- Smooth texture animation: picture only, so on in Classic + Visuals.
- Camera prediction: off everywhere until the mouse jitter is understood.
- Game speed (`game_speed`): never touched.
- Area name over the minimap: never touched.
- Supersampling: never touched (hardware).
- The PS1 look and the frame rate (WRAPUP "PS1 mode: allow an fps unlock", decided 12-13): the PS1 look is the
  picture only, the frame rate the player's ([M2_HIGHFPS.md](M2_HIGHFPS.md) section 10). Classic keeps the PS1's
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
  Classic passes the page.
- `setup_buttons` (`tools/kbm/setup_buttons.txt`): on the Buttons page a key is bound and another emptied, on Quality of
  Life a feature is turned on.
- `setup_at_launch` (`tools/kbm/setup_at_launch.txt`): `--first-start` from the boot, no `--skip-frontend`: the
  setup opens at vblank 1 in STR.EXE, its sounds come from the disc's bank, Classic and Finish go through before the
  title.
