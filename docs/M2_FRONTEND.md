# M2f: the native front end and movies

With `--renderer native` everything from power-on to the title is drawn by the native renderer: the
AGETEC movie, the FROM SOFTWARE logo and its fades, the opening movie, the title with PUSH START and
its NEW / LOAD / VS menu, the attract movie (DEMO.STR with the title blended over it), the opening
text (OPTXT.EXE) and the ending (END.STR, then the staff roll over STAFF.STR). ST.EXE's own screens
before and after play (the "Now Loading" picture, the memory card screens, the NEW GAME / LOAD GAME
window after a game over) were native since M2e; M2f fixes the last of them. The core is
[M2_CORE.md](M2_CORE.md), the 2D and frame operations [M2_2D.md](M2_2D.md), the programs and the
movie path [FRONTEND_AND_MOVIES.md](FRONTEND_AND_MOVIES.md), the design
[M2_RENDERER_PLAN.md](M2_RENDERER_PLAN.md).

**Status:** every picture of every schedule, s_end and the tour is native and within the limit
(section 6): no picture over 3% anywhere, the front end counted with the rest. The census (the
plan's deletion gate) finds no primitive of a class the native renderer does not draw. The oracle
stays the default until M2i.

No decomp change: the front end is recorded inside LIBGPU (`DrawPrim`, `PutDrawEnv`, `PutDispEnv`
and the transfers), as M2e recorded ST.EXE's 2D at `DrawOTag`. The port's submodule stays at the M2d
hooks (`acranon/port-hooks-models` 35e9bce2).

## 1. Files

| File | What |
| --- | --- |
| `port/render/render_frame.c` | The front end's records (section 2): `fe_*`, `render_rec_draw_prim`, `render_note_vram_done`; a ring of four records; the whole-buffer `ClearImage` of a tick (section 4) |
| `port/render/render_2d.c` | `render_2d_rec_prim`: one `DrawPrim` packet as an `R_EMIT_2D` chunk (path `R_PATH_FRONTEND`), through the same decoder (`emit_item`) as the OT walk's |
| `port/render/render_gl.c`, `render_backend.h` | `vram_rect` with flags: `R_VRAM_RECT_24` (a 24-bit display: 3 bytes a pixel from the rectangle's byte offset) and `R_VRAM_RECT_BILINEAR` (filtered in the shader, clamped to the rectangle) |
| `port/render/render.c` | a record's VRAM base drawn 24-bit and filtered; the saved screen's fallback after a state load; the comparison counts the front end with the rest |
| `port/sdk/gpu.c` | `DrawPrim` records before the oracle draws; `PutDrawEnv` notes before its clear lands in VRAM; the transfers report when they are done (`render_note_vram_done`); `ClearImage` passes its colour |
| `port/gpu/gp0.c`, `gpu.h` | `gpu_census_prim`: the draw census counts a `DrawPrim` the oracle does not draw (`--renderer native`) |
| `tools/draw-census/census.py` | `front end` (and the empty `VRAM trick`) are native classes now |

## 2. Recording the front end

The four front-end programs (STR, TITLE, OPTXT, END: `port_program_current != 3`) never build an
ordering table. Each frame they put the next drawing environment (`PutDrawEnv`, with `isbg`: the
buffer is cleared), show the last buffer (`PutDispEnv`), transfer a picture into the buffer they draw
(`MoveImage` of the title picture, the logo strip, OPTXT's part 2 picture; the MDEC columns of a
movie frame) and draw a few primitives over it with `DrawPrim` (the menu's words, the fades, the
opening text, the staff roll). The movies are shown with `PutDispEnv` alone, 24-bit.

So their records are bracketed by LIBGPU, and every front-end record's base is the VRAM rectangle of
its buffer, copied when its first primitive comes (before the oracle draws it in the comparison):

| Event (front end) | Record |
| --- | --- |
| `PutDrawEnv` (an area) | the open record is closed (its picture is complete); a new one opens for the area |
| `DrawPrim` | the open record copies VRAM (once: its buffer as the clears and transfers left it, and the textures) and records the packet, with the E1h draw mode in force (DR_MODE packets update it) |
| `PutDispEnv` of the open record's buffer | it is closed with the display's rectangle and depth (END's staff roll shows the buffer it drew, then puts the next environment) |
| `PutDispEnv` of the buffer the last record closed with | nothing: that record is on display (the title, the logo, OPTXT put the next environment first) |
| `PutDispEnv` otherwise | a record of its own, built and closed at once beside the open one: VRAM now, the display's rectangle and depth (a movie frame) |
| a transfer done into the buffer on display | a record of its own (a program clearing VRAM as it ends; a movie's size change clearing 480x480) |
| a transfer into the open record's buffer after its copy | at its next primitive or close it starts again from VRAM, its primitives dropped (only at program changes: the movie decoded into the buffer of the logo's last frame) |
| the program changes | a record the last program left open is dropped |

The display record is why the ring has four slots now: the open record, the latest, the previous and
the one closed beside them. ST.EXE's records are unchanged (its paths call `fe_leave`, which drops a
front-end record left open when ST.EXE starts). Everything runs on the game's stack and does the
same work with either renderer: a copy of VRAM per front-end record (1 MiB, at most one a vblank).

`DrawPrim` packets go through `render_2d.c`'s decoder: polygons, rectangles, E1h. The front end uses
FT4 (textured: the menu's words, the text pages, the staff roll), F4 (the fades: subtract at E1h's
blend mode, set by a DR_MODE packet before them) and DR_MODE. They are `R_LAYER_2D`, immediate,
`R_PRIM_2D` (the 2D filter: nearest by default) and `R_PATH_FRONTEND` (`--draw-only frontend`).

## 3. Pictures shown from VRAM

`backend->vram_rect(x, y, w, h, flags)` draws a VRAM rectangle over the whole target:

- **24-bit** (`R_VRAM_RECT_24`, the record's `base_24`): the movies' displays (`isrgb24`). The
  rectangle's x is in halfwords and w in pixels (the display's `w*2/3` rule, docs/FRONTEND_AND_MOVIES.md);
  pixel p of a row is the 3 bytes from byte `x*2 + p*3`, read as two halfwords of the R16UI store.
- **Filtered** (`R_VRAM_RECT_BILINEAR`): bilinear in the shader (four fetches, clamped to the
  rectangle, so nothing from beside it bleeds in), in either depth. The PS1 look is always nearest.

Sharp bilinear (always, since 2026-12-26) is used
for every picture shown from VRAM: the movies, the title and the logo, OPTXT's picture, the staff
roll's movie and ST.EXE's loading picture. The words drawn over them (`DrawPrim`) are sampled
nearest, so the title's menu and the staff roll stay crisp over a smooth picture. The
picture fills the 4:3 output (widescreen is M2g's: the pictures are 4:3 and stay pillarboxed).

## 4. ST.EXE: the window after a game over, the saved screen after a load

**The game-over window.** `menu_game_over_draw` (src/game/menu/dialog_draw.c) clears its buffer with
`ClearImage` between `gfx_flip` and `gfx_draw_ot` every tick. M2e made that a VRAM base (a transfer
covering the buffer), which is right with `--renderer native` (the buffer is black) but, in the
comparison, drew the window over what the oracle had drawn into that buffer two ticks before: the
additive words and orange box came out about 1.4 times too bright (0.913% off in every game-over
run). A tick whose last frame-buffer operation is a `ClearImage` of its whole buffer is now a clear
of that colour (`pend_cleared`, applied at `port_hook_frame_draw`; a transfer after the clear makes
it a picture again, as the loading picture's band does when ST.EXE starts). The window now matches
(worst 0.004% on s_main, from 0.913%).

**The saved screen after a state load.** A state loaded in a menu has no saved screen of ours (the
records are not in the state). The backdrop record now shows the buffer the game loaded the saved
screen into (its `LoadImage` from game RAM) instead of black. With `--renderer native` the game's own
RAM copy is what VRAM held (no world drawn into it: docs/M2_RENDERER_PLAN.md 2.7), so a state saved
in a native session shows a black backdrop in both renderers; one saved with the oracle shows it.

## 5. Settings

| Option | Settings key | Default | |
| --- | --- | --- | --- |

## 6. Comparison (PS1 look 1x, all paths)

`--render-compare` with every path, every picture, against the oracle's display (windows-clang-compare).
The front end's pictures are counted with the rest now (and also apart: the exit line's `front end:
N pictures, M over`); `compare.txt` keeps column 9 (1: a front-end program's picture), and `cmp.sh`
no longer filters it out.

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

Against M2e: the front end's 3,436 pictures of s_main had 1,889 over (black); the game-over window's
0.913% (s_move_x, s_walk, s_main, s_death, s_soak and the tour) is gone. s_end is exact: the movie
frames are the VRAM the MDEC output went into, and the staff roll's FT4 words and subtractive fade
come out bit-exact at 1x (checked: with the front end's primitives left out natively, 811 of the
4,082 pictures are over).

**The tour** (`out/m2f/tour_cmp.sh`, the front-end filter gone): 36 areas, 17,279 pictures, **0 over
3%**; worst 0.51% (area 9), exact 98.29% (area 47, the shop) to 99.77% (area 14), within one step
99.35% to 100.00%.

The state comparison MATCHes on every schedule, s_end and the front end with `--renderer native`
and with the oracle (s_card: the known 2 card bytes; `fe_0_str` stops at frame 383 of 385, the
pad timing difference documented in docs/FRONTEND_AND_MOVIES.md, unchanged).

**Census** (`tools/draw-census`, comparison build, `--renderer native`): s_main, s_soak and s_end
have no primitive of a class the native renderer does not draw (the "not native yet" table is all
zeros; 804,736 primitives, 16,639 of them the front end's): the plan's deletion gate for M2i. With
`--renderer native` the census used to miss every `DrawPrim` (the oracle draws none, and the census
hook sat in `gpu_draw_prim`); `DrawPrim` now calls `gpu_census_prim` instead (`port/gpu/gp0.c`).

### Scenes

Headless dumps (not in git) under `out/m2f/` in the worktree, modern 3x / PS1 look / oracle side by
side in `out/m2f/sheets/`: `boot_agetec` (AGETEC.STR, 24-bit), `boot_logo` (FROM SOFTWARE),
`movie_open` (OPEN.STR, 24-bit, bilinear in modern), `title_press_start`, `title_menu` (NEW / LOAD /
VS over the title picture), `optxt` (the opening text over part 2's picture), `card_screen` (ST.EXE's
LOAD DATA screen), `gameover_title` (the NEW GAME / LOAD GAME window), `ending_movie` (END.STR) and
`ending_staff_roll` (STAFF.STR under the staff roll).

## 7. Tests

New in the comparison build, each requiring "N pictures, 0 over the limit" and "front end: N
pictures, 0 over" (they end at the vblank limit):

- `render_compare_fe_boot`: power-on, 1,500 vblanks (AGETEC.STR, the logo, OPEN.STR);
- `render_compare_fe_title`: `--start title`, 1,700 vblanks (the title, its timeout's fade, DEMO.STR);
- `render_compare_fe_optxt`: `--start optxt`, 1,700 vblanks (the text pages, part 2's picture);
- `render_compare_fe_end`: `--start end`, 5,600 vblanks (END.STR, then the staff roll).

In every build: `render_native_dump_fe` (power-on with `--renderer native`, 3x, dumps), and the
save-state round trips with the native renderer in the front end: `state_logo_native` (in the logo's
fade), `state_movies_native` (in a 24-bit movie), `state_title_native`, `state_optxt_native`. Every
comparison test requires 0 over 3% (M2e's already did).

Save states loaded with `--renderer native` at the boot logo, in a movie, in the title, in the
opening text and in ST.EXE's pause menu show the right picture from the next frame on
(`out/m2f/states_sheet.png`, `out/m2f/menu_load.png`).

## 8. Performance

Headless and silent, windows-clang release, RTX 5080, `ST_RENDER_STATS=1` (`out/m2f/perf.sh`; the
power-on runs twice, within 2%):

| Run | Oracle | Native modern 640x480 | Native modern 960x720 | Native PS1 look | `render_build` mean / max (modern) | Primitives a picture | Record mean / max |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| power-on, 3,000 vblanks (1,541 pictures: AGETEC.STR, the logo, OPEN.STR) | 1.69 s | 1.63 s | 1.63 s | 1.66 s | 0.0001 / 0.017 ms | 0 | 0.0 / 0.1 KiB |
| `--start title`, 1,700 vblanks (1,422 pictures: the title, its fade, DEMO.STR) | 1.05 s | 0.96 s | 0.94 s | 0.96 s | 0.0003 / 0.014 ms | 1 | 0.1 / 0.2 KiB |
| `--start optxt`, 1,700 vblanks (1,691 pictures) | 1.26 s | 0.81 s | 0.80 s | 0.82 s | 0.0003 / 0.011 ms | 2 | 0.1 / 0.2 KiB |
| `--start end`, 6,000 vblanks (2,995 pictures: END.STR, the staff roll over STAFF.STR) | 3.52 s | 2.99 s | 3.02 s | 3.00 s | 0.0002 / 0.025 ms | 1 | 0.0 / 0.3 KiB |

The front end is cheap: most of its pictures are one VRAM rectangle (a movie frame or a still), and
the time goes to the MDEC decode and the VRAM uploads, the same for every renderer. A record copies
VRAM (1 MiB) once, at its first `DrawPrim` (or when a transfer makes it stale), and a display record
copies nothing.

## 9. For M2g (picture features)

- **Pictures stay 4:3.** The front end's pictures, ST.EXE's loading picture and the saved screen are
  4:3 images: with widescreen, show them pillarboxed (black or a blurred extension) and keep the
  front end's `DrawPrim` items in the same 4:3 box (they are positioned over the picture). Only
  ST.EXE's in-game 3D and HUD widen (the HUD anchors of the plan, section 2.7).
- **Filters.** Only the 3D's is a setting (`filter`); the 2D is nearest and the pictures sharp bilinear (section 5).
  The plan's 3-point filter for the 3D goes in the scene shader; a sharper upscaler for the
  pictures (e.g. a Lanczos or a sharp-bilinear) goes in `vram_fs` (`render_gl.c`), which already
  reads both depths and clamps to the rectangle. Keep the PS1 look nearest.
- **Supersampling / MSAA.** `vram_rect` and `blit` draw full-target quads: with MSAA targets they
  need no change, but the read-back for the comparison and the dumps (`read_rgba`) must resolve
  first. The comparison always draws at 1x in the PS1 look: keep that path without MSAA.
- **Settings plumbing.** The config file of M2g
  should carry every key of `set_option` (`render.c`).
- **Do not touch the front end's bracketing** (section 2) for picture features: every rule there is
  matched by the comparison (`render_compare_fe_*`, s_main, s_soak, s_end), and a change shows up as
  pictures over the limit at the program changes first.
- `port/gpu/gpu_link.c` is still used by the OT walk (`render_rec_ot`): M2i keeps it (or moves it
  next to `render_2d.c`) when it deletes the oracle.
