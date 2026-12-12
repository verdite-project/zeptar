# The F1 menu

Two menus share the settings below:

- **The player menu** (F1): the other ports' layout (sections left, rows, help right, keys along the bottom) in the
  game's own look, its window frame, OPTIONS plate, pause-menu lenses, sound bar and font read off the disc (the rows
  and help in Cabin, which reads better), laid out with RmlUi. Every setting a player needs, the key bindings and the Guide; no developers' tools. Section 2a.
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
| F11, Alt+Enter | fullscreen, as always |

While the menu is open the game sees no input (`menu_pad_filter`: no buttons; a button still held when it closes is
the game's again only once let go), fast forward does nothing, and the F2..F10 keys are the menu's (its Tools tab has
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
| | Window Size | `window` | maximized, 960x720 .. 3840x2160 | yes: the window is maximized or resized (and shown as a window) |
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
| Audio | Master Volume | `volume` (new) | 0..100 % | yes: heard while dragging (on the device's samples; `--dump-audio` keeps the full level) |
| | Music | `music_volume` (new) | 0..100 % | yes: heard while dragging (in the mix: [AUDIO.md](AUDIO.md) "Volume") |
| | Sound Effects | `sfx_volume` (new) | 0..100 % | yes: heard while dragging (in the mix) |
| | Video and Voices | `video_volume` (new) | 0..100 % | yes: heard while dragging (in the mix) |
| | Mute Footsteps | `mute_footsteps` (new) | 0, 1 | yes: the player's own steps from the next one on ([AUDIO.md](AUDIO.md) "Mute Footsteps") |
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
| | Menu Size | `ui_scale` (new) | 50..200 % (the developers' menu: over the display's scaling; the player menu: its rows' and help's text) | yes |

Load State, Quick Load, Teleport and Paste Position close the menu (the player then sees where they went); the saves leave it open.
A change is written into the settings file at once (`render_settings_save`): only the keys the menu changed, each on
its own line where the file has it (its comment after the value kept), the others added at the end of the general part
(before `[controls]`, under the default file's comment for the key); every other line stays as it was. The file's
layout is [M2_FEATURES.md](M2_FEATURES.md)'s "The settings file's layout". The footer says "Saved to ...". Headless runs have no settings file unless `--render-settings FILE` names one,
so a change there is applied and not saved.

## 2a. The player menu

Laid out as the other ports' player menus are (KF4 holyland, citadel, verdite1: the shared standard), in Shadow
Tower's own look. One window over a dark shade, centred:

- **Left**: the port's name (ZEPTAR, over the pause menu's lit lens), the sections as the pause menu's lenses, and the
  build at the foot (`ZEPTAR <git describe>`, set when CMake configures: `ZEPTAR_BUILD`).
- **Middle**: the option page's OPTIONS plate and the section's name, then its rows. The focused row is lit by a glow
  that fades out to the right (the pause menu's lit lens, `row-glow`); a choice or number shows `<` value `>` arrows.
- **Right**: the help column, at every window shape: the row's label, its whole help, and a note (why the row is dimmed now, a key
  another action shares). A dimmed row is skipped by the cursor; the pointer over it shows its help and why.
  Key Bindings and the Guide have no help column (their notes are over the rows).
- **Bottom**: the keys for what can be done now, as pictures (below).

The window is 576 x 336 dp, in whole 16-dp tiles. The dp is fitted to the picture as holyland's and verdite1's menus
fit theirs: the window and a margin (600 x 360 dp) as large as fits, so 2 screen pixels at 720 lines, 3 at 1080 and 4
at 1440 on a wide picture; a 4:3 picture fits by its width (1440x1080: 2.4), the window centred with room above and
below, the same layout and help column as on a wide one. Only a window under 600 x 360 pixels gets a smaller window. Changes apply and save at once (`menu_apply`, `port_controls_save`); nothing is
said when a change is saved, only when it could not be (right of the section's name, in the warning colour).

The sections: **Display, Graphics, Frame Rate, Sound, Controls, Key Bindings, Gameplay, Map, Guide**, and
**Cheats** once unlocked (below). They are the
same settings tables as the developers' menu (`port/ui/menu_tables.cpp`), less the rows marked `DEV_ONLY` (the
renderer, the automap cheats' ids), the rows marked `CHEAT` (in Cheats only) and the Tools tab: Display ends with
Run Setup Again (the first-start setup, [PRESETS.md](PRESETS.md)); Controls has the mouse settings and notes on the controller and
the fixed keys; Gameplay ends with This Menu's rows (Pause While Open, on by default; Menu Size); the Guide is the
extended stats' guide (`stats_guide()`). The section ids for `--ui-open` / `--ui-shot` are `display, graphics,
framerate, audio, controls, bindings, gameplay, map, guide`, and `cheats` while it is shown; the older `menu` opens
Gameplay. `setup` and `setup-PAGE` (welcome, controls, display, ready) open the first-start setup's pages.

### Cheats

The cheats and spoilers are hidden from players until they ask for them, as holyland hides its Cheats tab
(holyland `port/ui/player_ui.cpp` `click_logo`, `LOGO_CLICKS_FOR_CHEATS`; `docs/port/PLAYER_UI.md` "Cheats is
hidden until the player clicks the Holyland logo five times"). The same rules here, on the ZEPTAR name at the top of
the sidebar:

- **Five clicks in a row**, each within 1.5 s of the last (a later click starts the count again), show the
  **Cheats** section, last in the list. Five more hide it again.
- **Feedback**: each click lights the name toward white for 250 ms and makes the menu's cursor sound; the fifth
  lights it for 700 ms with the confirm sound.
- **Kept** in settings.ini (`cheats_shown = 1`), so it stays shown at the next start.
- **The mouse only**: holyland has no key or button for it, nor does this.
- **Unlocking turns nothing on**: Cheats holds the rows as they were (all off by default). Hiding it again leaves
  them as they are.
- **What it holds** (the shared rows marked `CHEAT`): the automap's Reveal Map, Items, Creatures, Secrets and Hints
  (the guide's hand-written hints), and the extended stats' Spoilers (its last level names creatures' weaknesses
  before you meet them). No other section shows them. The developers' menu (Shift+F1) shows them where they always
  were (Map, Gameplay), with its Tools tab (teleport, save states), which the player menu never had.

The help column shows the focused row's label, its whole help from the shared tables (what the developers' menu
shows; a row of the player menu's own has its own), and a note: why the row is dimmed now, that it takes effect at the
next start, or which of its keys another action also has.

The rows' and the help's text (Cabin) is 6.25dp at Menu Size 100%, in 14dp rows: at 2560x1440 that is 25 pixels of
text in 56-pixel rows (the size the owner chose in play; verdite1 and holyland draw 31 in about 62). Menu Size scales
this text alone (`size_text` in `player_menu.cpp`: 8.1dp, 32 pixels at 1440 lines, at 130%), not the window, which
already fills the picture; the game font's title, sections, headings and keys keep their sizes.

Every key picture (the key bar, the hint, the binding slots) sits on its line's top (`vertical-align: top` on `kc`),
and the words beside it are on a 14dp line, so they are centred on the key's face above its base. (With the default
baseline alignment a key with a letter on it sat on its letter's baseline and an arrow key, which has no text, on its
bottom edge, so Q, E, Enter and Esc sat a few pixels below the arrows.)

| Input | Does |
| --- | --- |
| Up / Down, W / S, d-pad, left stick | the row before / after (headings and notes are skipped, as are dimmed rows); held: again after 350 ms, then every 85 ms |
| Left / Right, A / D | a choice's previous / next, On / Off, a number's step, a binding's slot |
| Enter, keypad Enter, Space, F / A (cross) | a choice: opens its list; On / Off: turns it over; an action: does it; a binding: waits for its key |
| Delete / X (square), a right click on a slot | empties a binding's slot |
| Q / E, Page Up / Down, Tab / Shift+Tab, L1 / R1 | the previous / next section |
| Escape, Backspace / B (circle), a right click | closes the open list, else the menu; Start closes it |
| the mouse | moving it onto a row moves the focus there (a pointer at rest does not, whatever scrolls under it), a click confirms (on a row's arrow: steps), the wheel scrolls; on a number's bar, see below |

### The mouse on a slider

Every number row's bar takes the mouse (`MenuModel::press_number`, `drag_number`, `release_number`;
`PlayerRows::drag`, `drag_end`): a press on the bar gives the row the focus and sets the value under the pointer (one
cursor sound when it changed); while the button is held the value follows the pointer's x wherever it goes, off the
bar and over other rows (the focus stays, the bar's ends hold beyond them); the release, anywhere, keeps it. A live
row (the volumes, Field of View, Film Grain, Shield Size) applies at each move without saving (`render_set_option`);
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
| Map: Full Map Opacity, Opacity (minimap) | 40..100, 20..100% | 1 | 5 |
| Map: Size (minimap) | 10..45% | 1 | 1 |
| Map: Fog Reach, Range (minimap) | 1..6, 1..8 blocks | 1 block | 1 |
| Panel Text Size, Menu Size | 50..200% | 1.5, rounded (hundredths of 150) | 10 |
| Map: Recent Trail Length | 10..400 steps | 3.9, rounded | 10 |
| Mouse Sensitivity (Controls) | 0.05..5.00 | 0.05 (hundredths of 4.95, rounded) | 0.05 |

The number rows' arrows keep their place without the focus (drawn hidden), so the bar does not move when its row
takes the focus under the pointer. A volume that jumps (a click far along the bar) is followed over 5 ms
(`SPU_GAIN_RAMP`, docs/AUDIO.md "Volume"): no click. A 1% step alone is about 80 on the title music's 8,000 peak,
well under a click, and is ramped all the same.

The keys along the bottom say what can be done now (MOVE, CHANGE, CONFIRM, CLEAR, SECTIONS, CLOSE; in an open list
CHOOSE, PICK, CANCEL; while a binding waits PRESS A KEY / PRESS A BUTTON, CLEAR, CANCEL), as the keyboard's keys or,
once a controller was used, its buttons.

### Key Bindings

Each action has four slots: two keys or mouse buttons, then two controller buttons (the settings file's
`PORT_CONTROLS_MAX_BINDS` slots, in that order). Left / Right choose the slot; Enter (or a click) waits 5 seconds
for the press, the slot counting down (`port_controls_listen_kind`): a key slot takes a key, a mouse button or the
wheel, a controller slot a controller button, and a press of the other kind does nothing (a controller's B / Circle
gives up a key slot's wait). F1 or Escape gives up, Delete empties the slot, and the wait ends by itself after
5 s (`PORT_CONTROLS_LISTEN_MS`; in `--kbm-events` runs 300 vblanks). Delete (Square) on a slot empties it; Reset to
Defaults puts every binding and mouse setting back. A key that another action also has is drawn red, and its row's
note says which. A controller button bound here keeps its own PS1 button too (`platform_sdl.c`'s pad map), except for
an action of the port's own (the map, the stats, letting the mouse go), as in the developers' menu; the game's own
option page moves the PS1 buttons.

### Its look

| Part | From |
| --- | --- |
| The window | `ui_draw_window`'s 16x16 tiles (CLUT 544,504), corners, edges and middle, flipped as the game flips them, half see-through over a near-opaque wash |
| The title | the option page's OPTIONS plate (CLUT 544,511, added light) |
| The sections, the name | the pause menu's lenses (`menu_main_draw`'s gouraud trapezoids, orange lit, blue not), text centred |
| The focused row | `row-glow`: the lit lens's colours, fading out to the right |
| Numbers | the option page's sound bar and knob |
| Controller buttons | the BUTTON configuration's pad buttons (each with its CLUT); L3 / R3, the d-pad, Start and Select drawn |
| Keys, mouse buttons | drawn (`port/ui/key_caps.h`, `game_art.h`'s `keycap:W`, `keycap-arrow:DIR`, `mouse:BUTTON`): a dark key as wide as on a keyboard (Enter 2.25 keys, Space 3), its label on it in the game's font (smaller when longer than two letters); a mouse with the button lit |
| Title, sections, headings, keys | the game's font (STAT.T member 0, `st_names_font_glyph`), scaled by whole pixels; capitals only, as the game's (`font-family: st`) |
| Rows, lists, notes, help | Cabin (`third_party/cabin`, SIL Open Font License, the face verdite1's menus use), in mixed case (`font-family: text`) |
| Which face is which | one place: `faces` in `port/ui/menu_fonts.cpp` (a family not listed there is the game's font, so taking Cabin's line out puts the rows back in it) |
| Colours | the option page's tints: orange `#f88000` (titles, headings, arrows), labels `#c48460`, values `#909090`, the choice not taken `#646464`, dimmed `#484848`, warning `#c06048` |

The disc's pieces are FDAT.T member 481, the 4-bit page at VRAM 576,256 (`port/ui/game_art.h`). A dp is one game
pixel at the menu's size: 2 screen pixels at 720 lines, 3 at 1080 (above).

How it is drawn: RmlUi (`third_party/rmlui`, 6.3) lays out `port/ui/res/menu.rml` and `menu.rcss` (carried in the
program with Cabin's TTF: `cmake/rmlui.cmake` writes them into `ui_files.cpp`). Its font engine is
`port/ui/menu_fonts.h`, which hands the family `st` to the game's font (`port/ui/game_font.h`) and `text` to RmlUi's
own FreeType engine (FreeType 2.14.3 in `third_party/freetype`, built as verdite1 builds it), which loads Cabin from
memory as verdite1 does (`LoadFontFace` with the TTF's bytes). The menu draws through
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

Until the player opens a menu, a small plate in the top right corner (under the game's MP gauge) names the keys:
F1 and "OPTIONS", or L3 + R3 as pictures once a controller is in use (connected at the start, or its button pressed
last: `player_menu::note_device`). It fades in two seconds into play (the area's frame hook running) for 8 seconds,
and again for 5 when a controller is connected; once any menu has been opened it is not shown again that run. Counted
in the game's vblanks. Never shown headless or with `--kbm-events` (the tests' pictures stay as they were), except as
`--ui-shot hint@VBLANK`.

## 3. Files

| File | What |
| --- | --- |
| `port/ui/menu.cpp` | Both menus' opening and closing, which has the input, the pause decision, the developers' menu's drawing, the Tools tab, `--ui-*` |
| `port/ui/menu_tables.cpp` | The tables of rows and tabs both menus show; `row_blocked` (why a row cannot apply now) |
| `port/ui/menu_rows.h` | `Row`, `Choice`, `Tab`, `menu_draw_rows`, `menu_apply`, `settings_tabs`: how a tab is described |
| `port/ui/player_menu.h`, `.cpp` | The player menu: RmlUi's set-up, the page written as RML from the rows, keys, pad and mouse |
| `port/ui/player_rows.h`, `.cpp` | Its sections and rows over the shared tables, the controls, the key bindings and the guide; its one-sentence help |
| `port/ui/key_caps.h`, `.cpp` | How a key, mouse button or controller button is drawn: which picture, its label, its width |
| `port/ui/menu_model.h`, `.cpp` | Moving about the rows (focus, lists, slots), without RmlUi or settings (from KF4 holyland) |
| `port/ui/game_art.h`, `.cpp` | The disc's menu art: the image stream into a VRAM, the pieces cut from it; the drawn keys, mouse, stick, d-pad and glow |
| `port/ui/menu_fonts.h`, `.cpp` | RmlUi's font engine: which family is the game's font and which Cabin (through RmlUi's FreeType engine) |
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
| `port/platform/quicksave.c`, `savestate.c` | `port_teleport_select`, `port_teleport_describe`, `port_quick_slot_file`, `port_state_pending`, `port_state_slot_file` |
| `third_party/imgui` | Dear ImGui 1.92.9b (`UPSTREAM.md`) |

The menu runs on the host's stack (`host_vblank` -> `platform_vblank` and the pictures it presents), one thread, as
the save states' keys do. It uses SDL's GL functions (`imgl3wInit2(SDL_GL_GetProcAddress)`), so it works on a GLES 3.0
context too (`#version 300 es`). It is built only with SDL3 (`platform_none.c` has the option stubs).

## 4. Adding a setting

1. In `render.c`: the key in `set_option`, `render_get_option` and `option_names` (and the settings template).
2. In `menu_tables.cpp`: one `Row` line in the tab's table: key, label, help, kind (toggle, choice with a `Choice` list,
   slider with min / max / step / format) and what it needs (`NEEDS_NATIVE`, `NEEDS_MODERN`, `NEEDS_WINDOW`,
   `NEEDS_HIGH_RATE`, `NEEDS_RESTART` for one that applies at the next start, `DEV_ONLY` for one the player menu
   leaves out). Nothing else: both menus' drawing, applying, greying and saving follow from the row.
3. A tab of its own: a `Tab` line with a draw function (see `controls_tab`).

The **Controls tab** is `port/ui/menu_controls.cpp`: its `controls_rows` table and `controls_tab()` are the place for
key bindings and mouse sensitivity. A binding's "press a key" capture can read the events in `menu_event` before
ImGui does (the menu has every input while it is open). `menu_holds_input()` tells the controls' code that the menu
has the input; the menu turns relative mouse mode off when it opens and puts it back as it was when it closes, and
shows the cursor while open (hiding it again on close if it was hidden).

## 5. Headless and tests

| Option | Does |
| --- | --- |
| `--ui-open TAB` | a menu open at the start on TAB: a player menu section (display, graphics, framerate, audio, controls, bindings, gameplay, map, guide; menu opens gameplay), else a developers' menu tab (`tools`, or `dev-TAB` for one both have: `dev-display`) |
| `--ui-shot TAB@VBLANK[,...]` | (`hint@VBLANK`: the player menu's hint shown, its picture once it has faded in) the menu opened on TAB at that vblank; the window's picture (the menu over the game, at the window's resolution) written 4 pictures later as `DIR/ui_TAB_VBLANK.png`; closed after the last. `TAB:end@VBLANK`: the tab scrolled to its end (`DIR/ui_TAB_end_VBLANK.png`) |
| `--ui-shot-dir DIR` | where (default `.`) |
| `--automap-shot full@VBLANK\|mini@VBLANK[,...]` | the automap's full map or minimap, written as `DIR/amap_KIND_VBLANK.png` ([AUTOMAP.md](AUTOMAP.md)) |
| `--ui-set VBLANK:KEY=VALUE[,...]` | a setting changed at that vblank exactly as the menu changes it (applied, the window, saved) |

Headless, the menu starts only for `--ui-open` / `--ui-shot` / `--automap-shot`: tests and comparisons never create it. The menu is drawn
into the presented framebuffer only, after `render_present` / `present_gl_draw`: `--dump-frames`, `--dump-pictures` and
`--render-compare` read the renderer's own targets or VRAM and never contain it.

ctest: `st_player_menu_test` (`port/ui/tests/test_player_menu.cpp`: the rows' navigation on made-up rows, a binding's
four slots, each input's sound, the made sound trimmed and faded, an image stream and the cut pieces on a made-up
VRAM, each binding's picture and the drawn keys, arrows and glow), `player_menu_shot` (the hint, Display, Controls,
Key Bindings at its start and end, the Guide, Sound, `dev-display` and the setup's Welcome over play at 16:9; fails on any RmlUi warning or missing
art), `player_menu_shot_4x3` (Graphics, Key Bindings and the old id `menu` at 960x720: the help still a column),
`player_menu_mouse_rest` (the mouse at rest leaves the focus to the keys as the rows scroll under it),
`player_menu_bindings` (`tools/kbm/player_menu_bindings.txt`: a key slot takes a key, a controller slot ignores a key
and takes a button, Delete while waiting empties, F1 gives up and leaves the menu open, Delete empties a slot, a wait
with no press gives up after its 300 vblanks; nothing saved), `state_player_menu_sounds` (the menu's four sounds between two
save states change nothing in the game), `player_menu_input` (`tools/kbm/player_menu_events.txt`: keys and
the mouse move the focus, change section, open and close a list and close the menu, changing nothing; each press logs
`[menu] player menu: SECTION, row N (LABEL)`), `player_menu_slider` (`tools/kbm/player_menu_slider.txt`,
`cmake/player_menu_slider_check.cmake`, with a settings file of its own: Sound Effects' bar pressed at 50%, dragged off
the bar and over other rows, let go away from it at 31%; Music's bar clicked at 7%; Video and Voices' name clicked:
exactly one save for each slider, the file holding both values, the focus on Sound Effects through the drag),
`vulkan_gpu_switch` (the player menu open across API switches),
`menu_shot_native` (two tabs over play at 1280x720, native), `menu_shot_oracle` (800x600, the oracle),
`player_menu_cheats` (`tools/kbm/player_menu_cheats.txt`: no cheat row in any section, five clicks on the name, then
every cheat row in Cheats), `setup_presets` (the first-start setup, [PRESETS.md](PRESETS.md) "Tests"),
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

- The title, sections, headings and keys are in the game's font, so capitals only; a translation needing other letters
  would put them in Cabin too (`menu.rcss`'s `font-family: st`).
- No "changed from the default" note: the shared rows do not carry their defaults.
