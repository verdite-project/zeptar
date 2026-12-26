# M2g: picture features

MSAA, supersampling, widescreen (Hor+, with the HUD at the edges and the 4:3 pictures
pillarboxed), the 3-point filter for the 3D and a sharp upscaler for the pictures, the PS1-look
switch over all of them, and the settings file. The core is [M2_CORE.md](M2_CORE.md), the 2D and
frame operations [M2_2D.md](M2_2D.md), the front end [M2_FRONTEND.md](M2_FRONTEND.md), the design
[M2_RENDERER_PLAN.md](M2_RENDERER_PLAN.md) (section 3, the M2g row of section 5).

**Status:** every feature is presentation only. The game's state, the records and the comparison
are unchanged: the comparison draws the PS1 look at 1x as before (no MSAA, no widescreen, nearest),
and every picture of every schedule stays within the limit. The state comparison MATCHes with both
renderers, also with every feature turned up. The oracle was the default until 2026-12-06 (it is now chosen by name, `--renderer oracle`, until M2i deletes it).

No decomp change: the HUD's records are read by the existing world hook (`port_hook_world_draw`), so
the port's submodule stays at the M2d hooks (`acranon/port-hooks-models` 35e9bce2).

## 1. Files

| File | What |
| --- | --- |
| `port/render/render.c` | The settings (`set_option`'s new keys, the settings file, the command line over it), the picture's shape (`picture_aspect`), which records are pillarboxed (`record_pillar`), the 4:3 box and the MSAA samples per record (`RView`), the saved screen at the box's size, read-back buffers grown to the picture, `ST_RENDER_STATS`' present times |
| `port/render/render_gl.c` | `u_wide` and the anchors in the scene shader; the 3-point filter; sharp bilinear in `vram_fs`; the box downsample in `quad_fs`; `view` (the 4:3 box: viewport and scissor), `ms_begin` / `ms_resolve` (one shared multisampled target), `finish` |
| `port/render/render_backend.h` | `RGV_ANCHOR_*` bits, `RF_3POINT`, `RF_SHARP`, `R_VRAM_RECT_SHARP`, `RUniforms.wide`, the new backend calls |
| `port/render/render_pipeline.c` | A screen-space primitive's anchor into its vertex flags (automatic: centred, or stretched when it covers the screen's width); `render_draw_out_ms`: the 3D layers multisampled and resolved before the 2D |
| `port/render/render_2d.c` | The HUD's primitives matched against the tick's `hud_sprites` and given the record's anchor (`hud_anchor[46]`, `hud_match`) |
| `port/render/render_frame.c` | `render_rec_hud` (the HUD's records per record), `RFrame.front_end` |
| `port/render/render_world.c` | `block_in_view`: the native pass's own frustum over the PVS, for the blocks the wider view sees |
| `game/render/st_render_world.c` | Passes `hud_sprites` to `render_rec_hud` every tick |
| `port/include/port/render_record.h` | `RPrim.anchor`, `R_ANCHOR_*`, `render_rec_hud` |
| `port/platform/platform_sdl.c`, `present_gl.c` | The window's size and fullscreen from the settings; headless, the offscreen picture's size (`--window`) |
| `port/render/tests/test_render.c` | `test_msaa`, `test_widescreen` |
| `tools/state_tests/render_settings.ini` | The settings file test's file |

## 2. MSAA

The 3D (the layers `R_LAYER_SCENE`, `R_LAYER_UNDER_HANDS` and `R_LAYER_HANDS`) is drawn into a
multisampled target and resolved into the picture's target before the 2D (`render_draw_out_ms`).
The picture's base (a clear, the last picture, a VRAM rectangle, the saved screen) is drawn into the
single-sampled target first; `ms_begin` starts the multisampled colour from it (a full-target quad),
or, for a cleared picture without a box, from the clear colour. Depth is cleared in the multisampled
target, and before the hands as before. After `ms_resolve` (`glBlitFramebuffer`, the same rectangle)
the 2D is drawn single-sampled, so text, icons and windows stay as sharp as without MSAA.

- **One multisampled target** serves every render target (the picture, the saved screens): it is used
  only between `ms_begin` and `ms_resolve`, and grows to the largest target it served. At 4K with 4x
  that is about 265 MB (colour and depth), once.
- **Read-backs need nothing more**: a target always holds the resolved picture once a record is drawn,
  so `read_rgba` (the dumps, the comparison) reads finished pictures.
- **The comparison** draws in the PS1 look (`draw_picture(1, ..., ps1_look 1, ..., wide 1)`), which
  never multisamples: `v.msaa` is 0 whenever the PS1 look is on.
- Samples are clamped to `GL_MAX_SAMPLES`; if the target cannot be made, MSAA turns itself off with
  one log line.

## 3. Supersampling

`supersample = N` (1..4) draws the picture at N times the window's size; `present` box-filters it
down (`quad_fs`, N x N texels per pixel, when the target is exactly N times the rectangle; otherwise
it is scaled with `GL_LINEAR`). The saved screens are drawn at the same multiple, so the menus'
backdrop matches. It combines with MSAA. Off by default (2x offered; 4K with 2x is an 8K target).

## 4. Widescreen (Hor+)

The picture's shape is `aspect`: `auto` (default) takes the window's when it is wider than 4:3, up
to 32:9; `4:3` turns widescreen off; any ratio (`16:9`, `21:9`, `1.85`) fixes it, letterboxed into
the window. A window narrower than 4:3 shows a 4:3 picture letterboxed. With `--render-scale N` the
picture is N x 240 lines at that shape.

`wide` = the picture's width over a 4:3 picture's of the same height. The scene shader:

- **3D**: `clip.x /= wide`. The projection plane (H) stays the PS1's unless `fov` sets it; the
  vertical view follows H and the picture widens (Hor+).
- **Field of view**: `fov` (native, modern) is the horizontal view in degrees, measured at
  4:3, 40 .. 110. The game projects with H = 300 (about 56.1 degrees); `56` keeps exactly that.
  Other values scale H (`render_fov_scale`) inside the GTE (`stgte_h_scale`, port/gte/gte.h), so
  the world, models, effects and the game's own clipping all agree. `stgte.h` keeps the game's
  value, so save states are unaffected. Frames record the unscaled H and the renderer scales it
  when drawing (`stgte_scaled_h`), so a paused frame (the F1 menu) follows the slider; effects
  the game already projected catch up on its next tick. Wider screens see more at the sides
  (Hor+): 90 is about 106 degrees at 16:9. The oracle and the PS1 look always use 56.
  The hands (`R_LAYER_HANDS`) keep the game's own H at any `fov` (`RUniforms.hands_h`, used by
  `draw_range` in port/render/render_pipeline.c): their model is open past the original view, and a
  wider view showed the arm's cut end and missing faces.
- **2D** (screen-space primitives), by the primitive's anchor (`RPrim.anchor`, bits 10-11 of the
  vertex flags):
  - centred (the default): the 4:3 screen sits in the middle of the picture, with the 3D (so the
    projected screen-space items of the scene and every window, message and menu line up);
  - left / right: the item keeps its distance from that edge of the 4:3 screen, at the wide
    picture's edge;
  - stretched: an automatic item that covers the screen's whole width (fades, tints, flashes, the
    loading screen's darken) covers the wide picture's.
  - fills (modern, any aspect): the 2D is drawn half a logical pixel right and down (the shader's
    `PIX`: the PS1 samples a pixel at its corner). At 1x that moves no edge, but at 2560x1440 it left
    4 columns at the left and 3 rows at the top uncovered, so the world showed through the black
    screen between areas and through the menus' darkened backdrop. A screen-space primitive that spans
    the logical screen's width or height is a fill: `render_build` (`extend_fill`) moves its corners at
    or past the left and top edges one logical pixel further out, carrying the UVs and Gouraud colours
    along the primitive's gradients, so every pixel inside samples what it did and the edges are
    covered. The PS1 look is unchanged. `st_render_test`'s `test_fills`.
- **The HUD** (plan section 2.7): the 46 `hud_sprites` records. The world hook passes the records as
  the tick drew them (`render_rec_hud`); the ordering-table walk matches each primitive against them
  exactly (a sprite: position, UV, size, CLUT; a scaled sprite (FT4): position, UV, CLUT, width and
  height; a rectangle (F4): position and size) and takes the record's anchor from `hud_anchor[46]` in `render_2d.c`: the
  weapon gauge, HP's label and digits and the left timer column on the left; the magic gauge, MP's,
  the status icons and the right timer column on the right; the damage numbers on the left; the quick
  item row (26-30) and its selection frame stay centred. No decomp hook: the records' fields are
  copied verbatim into the packets (`src/game/ui/hud.c`).
  **The damage numbers** (32-35) are the exception to the exact match: they are the only records the game
  rewrites and draws more than once a tick (`world_render_frame`: each number's row, digits and hidden
  leading zeros), so the copy holds the last number drawn, the topmost. Their primitives match on
  what every number shares: the column, any of the five rows, the glyph's size, row and CLUT, and any of
  the ten digits. Until 2026-12-19 the digit itself had to match, so with two or more numbers up only the
  digits equal to the last number's in the same column went to the left edge and the others stayed with
  the centred 4:3 screen ("165" under "167": "16        5"). One number alone, 4:3, the PS1 look and the
  oracle were right. Tests: `st_render_test`'s `test_hud_damage`, the disc test `hud_damage_numbers`
  (`cmake/damage_numbers_check.cmake`, with `--fx-test V:damage:N`).
- **Pillarboxed records** (`record_pillar`): drawn into the 4:3 box in the middle of the target
  (`backend->view`: viewport and scissor), between black bars, with `wide` 1:
  - the front end's records (`RFrame.front_end`: movies, the title, the logos, the opening text,
    the ending; their `DrawPrim` items stay inside the box, over their picture);
  - a picture shown from VRAM (`R_BASE_VRAM`: the loading picture, the warp's arrival picture);
  - the 640x240 menu pages;
  - any other record without the world (the memory card screens, the window after a game over).
  A record drawn over the last picture (`R_BASE_KEEP`, or a 0x0 clip) without the world keeps the
  last picture's shape. Play, dialogue over the live world and the quick item menu are widescreen.
  The rule is `render_record_pillar` (`render_pipeline.c`; `st_render_test`'s `test_record_shape`).
- **The menus over the saved screen** (`R_BASE_SNAPSHOT`: the pause menu and its 320-wide pages, the
  pause screen, the shops, the equip screen) take the saved screen's shape (`saved_shape` in
  `render.c`, fixed per saved screen). Retail copies the shown picture into RAM when a menu opens
  (`gfx_store_screen`), then each menu tick loads it back as its backdrop and darkens it with a
  full-screen subtractive 32 (`menu_draw_backdrop`). The port keeps the saved record instead of the
  copy and draws it natively (M2e), so over a picture of play the saved screen is drawn at the whole
  widescreen picture's size, Hor+ with its lighting pass, as play showed it; the menu's darken covers
  the screen's width, so it is stretched over the whole picture, and the menu's 4:3 panels stay
  centred. Until 2026-12-05 the saved screen was drawn 4:3 into the pillarbox, which shrank the world
  behind the menu (the owner's report at 2560x1440). Over a 4:3 saved screen (a menu page, the game's
  own copy after a state loaded in a menu) the menu is pillarboxed as before. The PS1 look and the
  comparison are 4:3 and unchanged. The disc test `render_native_wide_menu_backdrop`
  (`cmake/menu_wide_check.cmake`, comparison build: it needs `--input`) checks the columns beside the
  4:3 box against the play picture before SELECT, darkened by 32.
- **Culling** (`render_world.c`, `block_in_view`): retail's world drawer cuts blocks by its yaw wedge
  (`vis_build_planes`) and range (`vis_cull_by_range`). The world hook already records the PVS blocks
  retail did not draw (`n_extra`, M2e). In modern with `wide` > 1, a field of view wider than the
  PS1's or an extended draw distance, the native pass adds those within the range (retail's
  measure, scaled by the draw distance) whose bounding sphere is inside its own frustum: the 4:3
  screen widened to `wide` around its centre, and the near plane, at the H the frame is drawn
  with. Blocks retail drew are always drawn. So a 16:9 picture, or a wider field of view, shows
  the walls and floors beside the old view, with no hole at the edges.
- **Known edge (game state, not changed):** creatures, objects, items, effects and placements are
  chosen by the game (`vis_collect_*`, `view.c:view_point_in_near_cone`: 24576 units, the 45-degree
  wedge whose apex is about 6144 behind the eye). At 16:9 the wedge still covers the picture's
  35-degree half-view, but at 21:9 and wider, and while turning between ticks, a model or an effect
  near the picture's edge can appear late. Changing the cone would change the game, so it stays; the
  fog hides most of it. Noted for the owner's playtest.
- The OSD's line is drawn over the picture's 4:3 middle.

## 5. Filtering

| Setting | Values | Default | |
| --- | --- | --- | --- |
| `filter` (3D) | nearest, bilinear, 3point, sharp, bicubic | sharp (was bicubic, bilinear before that; [M2_TEXTURES.md](M2_TEXTURES.md)) | sharp, bicubic and `texture_aa`: [M2_TEXTURES.md](M2_TEXTURES.md). 3point: the N64's three-tap filter (the triangle of the texel square the sample falls in; three CLUT lookups; transparent texels weighed out and the taps kept inside the face's texel rectangle, as bilinear does) |
| `filter_2d` | nearest, bilinear | nearest | unchanged (M2e) |
| `filter_picture` | nearest, bilinear, sharp | sharp (was bilinear) | sharp: sharp bilinear in `vram_fs`: each texel an integer-scaled block, blended only across the last output pixel of its edge (no blur, no uneven pixels at non-integer scales); for the movies, the title, the loading picture, the saved screen's fallback |

The PS1 look is nearest everywhere, as before.

## 6. Settings

Every key of `set_option` (`render.c`) is a command-line option and a line of the settings file:

| Key | Option | Values | Default |
| --- | --- | --- | --- |
| `renderer` | `--renderer` | native, oracle | native (since 2026-12-06; the oracle by name for the tests and comparisons, until M2i deletes it) |
| `ps1_look` | `--ps1-look` | 0, 1 | 0 |
| `window` | `--window` | maximized, WxH | maximized (headless: 640x480) |
| `fullscreen` | `--fullscreen` | 0, 1 | 0 (F11, rebindable, and Alt+Enter toggle) |
| `aspect` | `--aspect` | auto, 4:3, W:H, a ratio (4:3 .. 32:9) | auto |
| `fov` | `--fov` | 40 .. 110 (horizontal degrees at 4:3; 56 is the PS1's) | 56 |
| `scale` | `--render-scale` | 0 (the window's), N (N x 240), at most 16 | 0 |
| `msaa` | `--msaa` | 0 (off), 2, 4, 8 | 4 |
| `supersample` | `--supersample` | 1 (off) .. 4 | 1 |
| `filter` | `--render-filter` | nearest, bilinear, 3point, sharp, bicubic | sharp ([M2_TEXTURES.md](M2_TEXTURES.md)) |
| `shield_size` | `--shield-size` | 60 .. 100 | 100 | the first-person shield's size in percent (modern): scaled about its grip so a raised shield covers less of the screen; 100 is the PS1's |
| `shield_ghost` | `--shield-ghost` | 0, 1 | 0 | the first-person shield drawn 65% opaque (modern), whatever its texels' STP bits, and unlit (no lighting highlights) |
| `sharpness` | `--sharpness` | 0 .. 100 (filter sharp: 100 crispest, 0 bilinear) | 100 |
| `texture_aa` | `--texture-aa` | 1 (off), 2, 4, 8, 16 | 4 |
| `filter_2d` | `--render-filter-2d` | nearest, bilinear | nearest |
| `filter_picture` | `--render-filter-picture` | nearest, bilinear, sharp | sharp |
| `draw_distance` | `--draw-distance` | 1 .. 16 | 1 (retail's fog and range) |
| `smooth_shading`, `texture_deband`, `dither`, `ssao`, `darkness`, `fog_shape`, `vignette`, `film_grain` | `--smooth-shading` ... | see [M2_LIGHTING.md](M2_LIGHTING.md) | 1, 1, 1, 0, 0, planar, 0, 0 |
| `crt` | `--crt` | off, subtle, strong, custom (section 12) | off |
| `crt_scanlines`, `crt_mask`, `crt_curvature`, `crt_glow` | `--crt-scanlines` ... | 0 .. 100 (with `crt = custom`) | 60, 30, 25, 20 |
| `crt_mask_kind` | `--crt-mask-kind` | aperture, slot, shadow (with `crt = custom`) | aperture |
| `debug` | `--render-debug` | none, vram, lighting, albedo, occlusion ([M2_LIGHTING.md](M2_LIGHTING.md)) | none |
| `message_dim` | `--message-dim` | 0, 1 | 1 (the screen stays dimmed behind an inscription's text; 0: retail's, [M2_2D.md](M2_2D.md) section 4a) |
| `volume` | (the F1 menu) | 0..100 | 100 |
| `menu_pause`, `show_fps`, `ui_scale` | (the F1 menu) | 0/1, 0/1, 50..300 | 1, 0, 100 |

- **The file:** `settings.ini` in the port's data folder (the save states' folder): Windows
  `%APPDATA%\zeptar\settings.ini`, Linux `$XDG_DATA_HOME/zeptar/settings.ini` (else
  `~/.local/share/zeptar/settings.ini`); `ST_DATA_DIR` moves it. A session with a window reads
  it, and writes it with every key at its default (commented) when it is missing. `key = value`
  lines; `#` starts a comment, also after a value; unknown keys and bad values are logged and
  ignored.
- **The settings file's layout**: the general keys first (the renderer's, the menu's, every key without a section;
  a `[render]` section is read as them too), then each section (`[controls]`, [CONTROLS.md](CONTROLS.md)). Both
  savers, the F1 menu's (`render_settings_save`) and the controls' (`port_controls_save`), rewrite the whole file
  through one writer (`render.c`, `settings_write`) that keeps it: a changed key's lines take the new value where they
  are, a changed key the file lacks goes at the end of the general part under the default file's comment for it, the
  other lines, comments and unknown keys stay. Earlier builds appended the menu's new keys at the end of the file,
  inside `[controls]`, where the reader skipped them (the settings came back at their defaults at the next start):
  the reader now takes a key in `[controls]` that is not a controls key as a general key, and the next save moves it
  back before the section. `--print-settings 1` prints every value read (the tests).
- **Only the keys a player changed are added**: once the file exists, a key is written into it when it changes
  (the F1 menu, the Controls tab); a key at its default that the file lacks stays out, so a file made by an older
  build lists only the keys its template had plus the ones changed since (the owner's file of 2026-12-06 has no
  `smooth_shading`, `texture_deband`, `dither`, `texture_aa`, `fov`, `message_dim` or `auto_key`: they were added
  to the template later, and read at their defaults). This is by design: a default written into the file would
  pin it when a later build changes the default, which is exactly what happened to `renderer`. A missing file is
  written whole from the template. `current_slot` (the save slot played, `--save-slot`) is not in the template at
  all: it is in the file only while it differs from its default (slot 1), with its own comment; back at slot 1, the
  line and that comment leave the file again (docs/SAVE_STATES.md). Versus mode's keys
  (`versus_*`, docs/VERSUS.md) are not in the template either: they join the file once they are changed. Keys an earlier build wrote that mean nothing now
  (`save_slot`, F6's quick-save slot until 2026-12-12) are read without a word and left out, with the comment right
  above them, the next time the file is written (`render.c`, `retired_keys`).
- **The format's version** (`settings_version`, the first key; `render.c`, `SETTINGS_VERSION`): 2 since the native
  renderer became the default (2026-12-06). Files written before have no such key: their template wrote
  `renderer = oracle` into every new file while the oracle was the default, so a player who always ran
  `--renderer native` still had it. **The migration**: in a file without `settings_version` (or older than 2),
  `renderer = oracle` reads as unset, so the native renderer runs; `renderer = native` and every other key read as
  they are. The writer (`settings_write`) brings such a file to the current format at its next save: it adds
  `settings_version = 2` above the first key (with the template's comment) and rewrites the `renderer` line with
  the renderer read (native, unless the player chose the oracle in the menu); the data folder's file is saved so
  at the start of a session with a window (logged `moved to settings_version 2`). Files named by
  `--render-settings` (the tests' fixtures) are only read. In a current file `renderer = oracle` is the player's
  choice and is kept. Test: `settings_migration` (`cmake/settings_migration.cmake`).
- **Headless runs** (the tests, the comparisons) read no settings file unless `--render-settings FILE`
  names one, so a player's settings never change a test. `--render-settings none` turns the file off
  with a window too.
- **The command line wins** over the file (it is applied after it).
- At start the native renderer logs what it runs with: `[render] native: modern; msaa 4, supersample
  1, aspect auto, scale 0, filter bilinear / 2d nearest / picture bilinear, draw distance 1`.
- The in-game settings menu is the F1 menu ([F1_MENU.md](F1_MENU.md)): every key below live, written into
  this file at once; it adds `volume`, `menu_pause`, `show_fps` and `ui_scale`.
  1, aspect auto, scale 0, filter bilinear / 2d nearest / picture bilinear, draw distance 1` (since the texture-sharpness change:
  `filter bicubic / 2d nearest / picture bilinear, sharpness 100, texture aa 4, draw distance 1`).
- The in-game settings menu is out of M2's scope (QoL, later); it would call `set_option` and write
  the file.

**The PS1-look switch** turns every M2g feature off: 4:3 at the logical screen's size, no MSAA, no
supersampling, nearest, no widescreen extras (`v.wide` 1, `v.msaa` 0, `ss` 1 in `render_present`).
Its pictures are identical to M2f's (checked pixel for pixel with every feature asked for).

## 7. Comparison and state (PS1 look 1x, all paths)

`--render-compare` with every path and every picture, with `--window 1920x1080 --msaa 8 --supersample 2
--render-filter 3point` asked for (windows-clang-compare). The numbers are M2f's to the last digit: the
comparison draws the PS1 look at 1x, where every feature is off.

| Schedule | Pictures (front end) | Over 3% | Worst | Exact | Within one 5-bit step | State |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| s_menus | 9,100 | 0 | 0.00003 | 98.69% | 99.98% | MATCH 8,587 |
| s_equip_info | 491 | 0 | 0.00003 | 98.70% | 100.00% | MATCH 280 |
| s_items | 1,195 | 0 | 0.00077 | 98.74% | 99.89% | MATCH 1,007 |
| s_tablet | 1,306 | 0 | 0.00100 | 99.42% | 99.81% | MATCH 1,118 |
| s_combat | 951 | 0 | 0.00077 | 99.24% | 99.87% | MATCH 763 |
| s_idle | 788 | 0 | 0.00003 | 99.77% | 99.96% | MATCH 600 |
| s_move_x | 471 | 0 | 0.00004 | 99.76% | 99.97% | MATCH 283 |
| s_area | 910 | 0 | 0.00077 | 99.40% | 99.86% | MATCH 722 |
| s_area5 | 829 | 0 | 0.00154 | 98.88% | 99.66% | MATCH 641 |
| s_walk | 4,165 (3,436) | 0 | 0.00003 | 99.95% | 100.00% | MATCH 540 |
| s_main | 4,063 (3,436) | 0 | 0.00004 | 99.95% | 100.00% | MATCH 438 |
| s_death | 996 (192) | 0 | 0.00043 | 99.75% | 99.94% | MATCH 425 |
| s_card | 500 | 0 | 0.00004 | 99.17% | 99.98% | card image: OpenBIOS's 2 bytes (README) |
| s_soak | 5,827 (3,628) | 0 | 0.00035 | 99.68% | 99.95% | MATCH 1,819 |
| s_end | 4,082 (4,082) | 0 | 0.00000 | 100.00% | 100.00% | MATCH 4,083 (fe_0_end) |

**The tour** (36 areas, 17,279 pictures): 0 over 3%; worst 0.51% (area 9), as in M2f.

**The state comparison** MATCHes on every schedule, s_end and the front end three times: with the
oracle, with `--renderer native`, and with `--renderer native --window 1920x1080 --msaa 8
--supersample 2 --render-filter 3point` (s_card: the known 2 card bytes; `fe_0_str` stops at frame
383 of 385, the documented pad timing difference). The save-state round trips pass with the
features on (`state_area0_wide`, `state_title_wide`).

**The PS1 look** with `--window 1920x1080 --msaa 8 --supersample 2 --render-filter 3point` gives the
same picture as M2f's build with `--ps1-look` alone: 0 pixels differ (area 12, frame 300).

### Scenes

Headless dumps and sheets (not in git) under `out/m2g/` in the worktree: `out/m2g/sheets/`
`1_play_169_hud.png` (16:9 in play, the HUD at the edges), `2_43_vs_169.png`, `3_msaa_off_vs_4x.png`
(zoomed edges; and 2x supersampling), `4_filters.png` (nearest, bilinear, 3-point, zoomed),
`5_pillarbox_menu_movie.png` (the pause menu over the saved screen, OPEN.STR), `6_ps1_look_unchanged.png`.

## 8. Tests

New in every build: `render_native_dump_wide` (play at 1280x720 with 4x MSAA; requires the
renderer's settings line), `render_native_dump_features` (the front end at 21:9, pillarboxed, with
2x supersampling, the 3-point filter and sharp pictures), `render_settings_file` (a settings file read
headless, an unknown key ignored, the command line over the file), `state_area0_wide` and
`state_title_wide` (save-state round trips with the features on), and in `st_render_test`
`test_msaa` (4x smooths the 3D's edges, the 2D after the resolve is not multisampled, off has no
partly covered pixel) and `test_widescreen` (left, right, centred and stretched items and Hor+ 3D at
427x240). In the comparison build: `render_compare_features_menu` (the pause menu's comparison with
16:9, 8x MSAA, 2x supersampling and the 3-point filter asked for: 0 over) and
`render_native_dump_wide_menu` (the pause menu and its pages at 16:9).

## 9. Performance

Headless and silent, windows-clang release, RTX 5080, `ST_RENDER_STATS=1` (`out/m2g/perf.sh`). Area 12's
arrival (`--start st --teleport 12:1 --frames 600`, 666 pictures, 621 primitives a picture). "Picture"
is the whole picture from the start of `render_present` to the GPU's `glFinish` (build, submit, MSAA,
resolve, 2D, present); the max is the first picture, which allocates the targets.

| Run | Wall | Picture mean / max |
| --- | ---: | ---: |
| oracle | 1.54 s | |
| native 640x480, no MSAA | 1.01 s | 0.27 / 1.3 ms |
| native 1920x1080 16:9, 4x MSAA | 1.06 s | 0.33 / 2.0 ms |
| native 3840x2160 16:9, no MSAA | 1.17 s | 0.45 / 1.2 ms |
| **native 3840x2160 16:9, 4x MSAA** | 1.20 s | **0.53** / 4.1 ms |
| native 3840x2160 16:9, 8x MSAA | 1.25 s | 0.60 / 6.0 ms |
| native 3840x2160 16:9, 4x MSAA, 2x supersampling (7680x4320) | 1.62 s | 1.15 / 12.4 ms |
| native 3840x2160 16:9, 4x MSAA, 3-point | 1.20 s | 0.53 / 3.8 ms |
| native PS1 look | 1.01 s | 0.26 / 1.4 ms |
| front end (power-on, 1,500 vblanks) 3840x2160, 4x MSAA | 1.10 s | 0.20 / 1.4 ms |

`render_build` is unchanged (0.033 ms a picture). 4K with 4x MSAA leaves the 5080 idle: about 1,900
pictures a second.

**Software floor** (WSL2, Mesa 25.2 llvmpipe, 256-bit, linux-clang, same run, 366 pictures): 1080p 4x
MSAA 11.3 ms a picture (max 84), 1080p without MSAA 7.0 ms, 720p 4.4 ms, PS1 look 2.5 ms. A software
rasteriser holds 60 fps at 1080p even with MSAA, so an iGPU should too; the owner's playtest on a
real iGPU (Linux) is still the check the plan asks for (not possible here).

## 10. Not done, and for later

- Reversed-Z float depth (`ARB_clip_control`): no z-fighting was seen in the captures at 4K (the
  near plane is 16 units and the world's far range a few tens of thousands), so it was left out.
- FXAA/SMAA: MSAA covers the 3D's edges; the 2D is pixel art drawn at the output's resolution.
- A blurred extension of the 4:3 pictures instead of black bars. (The widescreen backdrop for the
  menus is done: section 4, "The menus over the saved screen".)
- The in-game settings menu (QoL): done, the F1 menu ([F1_MENU.md](F1_MENU.md)).

## 11. For M2h (high frame rate)

(Done: [M2_HIGHFPS.md](M2_HIGHFPS.md). The notes below were M2g's hand-over, kept for the record.)

- **What a picture is now.** `render_present` -> `draw_picture(0, w, h, ..., wide)` -> `draw_record`:
  begin (clear or keep), `view` (the 4:3 box of a pillarboxed record), the base (blit / `vram_rect`),
  then `draw_prims` -> `render_build` -> `render_draw_out_ms` (the 3D multisampled, resolved, then the
  2D). M2h's in-between pictures go through the same path with `now_ns` between two ticks; nothing in
  M2g caches per tick except the saved screen (`saved_screen`, keyed by its id and size) and the
  `R_BASE_KEEP` shortcut (a record drawn over the last picture is drawn once; keep that rule, or an
  interpolated KEEP record would stack its darken).
- **Interpolate in the emitters, not here.** `RDrawCtx.t` and `prev` reach every emitter; `ctx.wide` is
  per picture. The HUD's anchors come from the 2D chunk (`R2DItem.anchor`) and need nothing per
  picture. The world's extra blocks (`block_in_view`) are chosen per picture from the camera in the
  chunk: once the camera interpolates, choose them from the interpolated camera (the same function
  with the interpolated view), or blocks will pop at the edges while turning.
- **Cost per picture** at 4K 4x MSAA is 0.53 ms on the 5080 including the MSAA copy of the base
  (`ms_begin` with NULL draws the target into the multisampled one: a full-screen quad, skipped for a
  cleared unboxed picture). At 240 Hz that is about 13% of the frame. If it matters, draw the base
  directly into the multisampled target instead of copying.
- **Presentation.** `render_present` paces nothing; M2h's display-rate loop calls it per vblank of the
  display. `ST_RENDER_STATS=1` prints `[render] present: ... ms mean, ... ms max to the GPU's finish`:
  use it for M2h's frame times (it adds a `glFinish` per picture, only with the variable set).
- **The PS1 look** is 20 fps by the plan: keep `t` = 1 there (no interpolation), as the features are
  off there too. (Changed 12-13: the PS1 look is the picture only and keeps the player's frame rate, its in-between
  pictures replayed in the PS1's arithmetic: [M2_HIGHFPS.md](M2_HIGHFPS.md) section 10.)
- **Effects and models at the edges** (section 4's known edge) get worse with interpolation while
  turning: a model the game culled at the last tick stays missing until the next. That is game state;
  leave it, but mention it in the playtest notes.
- Tests to copy: `state_area0_wide` / `state_title_wide` (round trips with the features on) and
  `render_native_dump_wide` (a log line to match).

## 12. CRT filter

The finished picture drawn into the window as a tube shows it (`crt`, F1 Display > CRT Filter; off by default and in
every preset, [PRESETS.md](PRESETS.md)). It works in the modern look and with the PS1 look.

**Where.** One pass at present (`render_present` hands the backend an `RCrt`, render_backend.h): target 0 (the 3D and
the game's own 2D, so the HUD, the game's pause menus and the movies) goes through it instead of the plain scale. What
is drawn after present is not filtered: the F1 menu, the save screens and the automap (port UI, kept crisp). The port's
layers over play (messages, FPS counter, hint, item stats, versus mode's window: [ON_SCREEN.md](ON_SCREEN.md)) are laid
over a copy of target 0 before the filter, so they go through it. With `crt = off` the present is the one from before, byte for byte.
Screenshots of the game (`render_thumbnail`, `--dump-pictures`) read target 0, so they have no filter either.

**The shader.** `port/render/vk/shaders/crt.glsl`, written for the port (MIT), after the ideas of Timothy Lottes'
public-domain CRT shader that holyland, citadel and verdite1 carry (their Hyllian CRT is MIT too, but it is two passes;
nothing GPL is used). Vulkan includes it from `crt.frag`; the GL backend builds the same file in (CMake writes
`<build>/gen/crt_glsl.h`), so the backends cannot drift. Per window pixel:

- the tube's curve (a barrel, each axis bent by the other's distance from the middle; Lottes' warp at curvature 0.5),
  rounded corners with a pixel's soft edge, black outside;
- the beams: the two nearest **game lines** (the game's 240, or 120 beams of two lines for a 480-line screen; never
  the window's rows, so the lines look the same at any window size or internal resolution), each a Gaussian across
  its line, wider where brighter (per channel), over the line's colour sampled with three taps along it (the beam's
  softness, a fraction of a game column) and, when the picture has several rows a line (a high internal resolution),
  at the line's upper and lower quarter, so no row is skipped. Fewer than ~3 window pixels a line cannot draw a beam
  and its gap without moire, so the lines fade out below that (720p and smaller);
- glow: the picture blurred over a line and a half around (8 taps), added;
- the phosphor mask in window pixels: aperture grille (stripes), slot mask (staggered slots) or shadow mask (rows
  offset by half a triad), the mean given back; stripes two pixels wide from 1800 rows up (4K), or they vanish;
- dark corners; gamma 2 for the light sums.

**Presets.**

| `crt` | Scanlines | Mask | Curvature | Glow | Vignette |
| --- | --- | --- | --- | --- | --- |
| subtle | 0.45 | 0.20 aperture grille | flat | 0.12 | 0.20 |
| strong | 0.85 | 0.45 slot mask | 0.5 | 0.25 | 0.40 |
| custom | `crt_scanlines` | `crt_mask`, `crt_mask_kind` | `crt_curvature` | `crt_glow` | 0.15 + 0.4 x curvature |

**Cost** (headless, windows-clang, RTX 5080, GL, area 0 at vblanks 1300..1700, median picture cost from
`--picture-log`): 2560x1440 1.91 ms off, 2.25 subtle, 2.15 strong; 3840x2160 3.12 ms off, 3.50 subtle, 3.53 strong.
About 0.3-0.4 ms at 4K on this card: 6 to 12 bilinear taps for the beams and 8 for the glow a pixel, one pass, no
extra target.

**Tests.** `st_render_test`'s `test_crt` (both backends, and in `gl-vs-vulkan` its pictures against each other):
target 0 presented into a 1280x960 window picture; off is byte-identical to the plain present; subtle changes the
picture, keeps its brightness within 25%, and draws one gap per game line (40 over 160 rows; 20 with 120 lines); the
mask alone draws red, green and blue stripes; strong is black past the tube's corner. `menu_settings` round-trips
`crt`, `crt_scanlines` and `crt_mask_kind`; `setup_presets` checks `crt = off` in every preset.
