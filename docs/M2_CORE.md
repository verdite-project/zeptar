# M2 render core (M2b): the API for the next phases

This is the guide for whoever builds M2c (world), M2d (models), M2e (2D, frame ops, draw distance),
M2f (front end, movies), M2g (picture features) and M2h (high frame rate) on top of the core. The
design and its reasons are in [M2_RENDERER_PLAN.md](M2_RENDERER_PLAN.md); this file says what
exists, where, and how to plug into it.

**Status:** the core is in, with M2c's world ([M2_WORLD.md](M2_WORLD.md)), M2d's models
([M2_MODELS.md](M2_MODELS.md)), M2e's 2D, frame operations and draw distance
([M2_2D.md](M2_2D.md)) and M2f's front end and movies ([M2_FRONTEND.md](M2_FRONTEND.md)), M2g's picture features
([M2_FEATURES.md](M2_FEATURES.md)) and M2h's high frame rate ([M2_HIGHFPS.md](M2_HIGHFPS.md)) on top of
it: `--renderer native` shows every picture the game makes (the world, the models and effects, the
HUD, text, menus, shops, tints, the loading picture, the logos, the movies, the title and the
ending) and the OSD, `--render-debug vram` shows the VRAM store live, and since 2026-12-06 the native renderer is the default. The
synthetic comparison (`st_render_test`) matches the oracle at 1x in the PS1 look on every case it
draws (coverage exact on axis-aligned edges, colours within one 5-bit step).

## 1. Files

| File | What |
| --- | --- |
| `port/include/port/render_record.h` | **Game-safe.** Records, identities (`RId`, `R_KIND_*`), draw paths (`R_PATH_*`), emitter ids (`R_EMIT_*`), the primitive type (`RPrim`), and the calls hooks make (`render_rec_*`) |
| `port/include/port/render_hooks.h` | **Game-safe.** One prototype per decomp hook site (`port_hook_<name>`) |
| `port/override/kf/lib/port_hook.h` | The port's `KF_PORT_HOOK(name, args...)` (calls `port_hook_<name>(args)`) |
| `port/render/vram_store.{h,c}` | The VRAM store: the game's texture memory, LIBGPU's transfers, the dirty-tile map. Outlives the oracle (`port/gpu` now draws into it) |
| `port/render/render_frame.c` | The record ring, `port_hook_frame_begin/draw`, `render_rec_*`, pairing by identity, tick stamps and `render_tick_factor` |
| `port/render/render_emitters.c` | The emitter table: one row per `R_EMIT_*` |
| `port/render/render_pipeline.c` | Record -> primitives -> ordering (depth and OT rules) -> vertices and batches |
| `port/render/render_backend.h`, `render_gl.c` | The backend interface and the GL 3.3 core / GLES 3.0 backend (shaders inline) |
| `port/render/render.c` | Settings and options, presentation, native `--dump-frames`, the in-game comparison |
| `port/render/render_compare.c` | Picture comparison at 5-bit precision |
| `port/render/render_png.c` | PNG writer (moved from `port/gpu/dump.c`) |
| `port/render/render_world.c`, `port/include/port/render_world.h`, `game/render/st_render_world.c` | M2c: the world emitter, its payload, its hooks ([M2_WORLD.md](M2_WORLD.md)) |
| `port/render/render_model.c`, `port/include/port/render_model.h`, `game/render/st_render_model.c` | M2d: the model emitter, its payload, its hooks ([M2_MODELS.md](M2_MODELS.md)) |
| `port/render/render_mesh.{h,c}`, `game/render/st_render_mesh.h` | M2d: the 3D helpers the world and model emitters share (GTE colour arithmetic, RTPS, NCLIP, RCpoly, the emits), and the game-side copy helpers |
| `port/render/render_interp.c` | M2h: the picture's camera between two ticks, the snap rules, pose lerp and slerp ([M2_HIGHFPS.md](M2_HIGHFPS.md)) |
| `port/render/tests/test_render.c` | `st_render_test`: core unit tests, then native vs oracle on synthetic records |

## 2. How a picture is made

1. The game runs its drawers unchanged. At hook points the port copies their inputs into the open
   **frame record** (`render_rec_alloc`), as **chunks**: `(emitter, identity, payload)`.
2. `KF_PORT_HOOK(frame_begin)` (end of `gfx_begin_frame`) opens a record;
   `KF_PORT_HOOK(frame_draw)` (in `gfx_draw_ot`, before `DrawOTag`) closes it. A closed record is the
   newest **tick**. The ring keeps the newest two closed records (`render_latest`,
   `render_previous`) while another is built (four slots since M2f: the front end can close a
   display record beside an open one, [M2_FRONTEND.md](M2_FRONTEND.md) section 2).
3. At the vblank (host stack) `render_records_stamp(now)` gives the newest record its **tick
   timestamp**: real time with a window, simulated vblank time headless (runs repeat exactly).
4. Each picture (`render_present`, from `platform_present`): dirty VRAM tiles are uploaded, every
   chunk of the latest record goes through its emitter's `draw` (with the same identity's chunk of
   the previous record, and the interpolation factor `t`), producing `RPrim`s into a draw list.
5. `render_build` orders them (section 5), turns them into one vertex array and a few batches;
   `render_draw_out` hands them to the backend; the target is scaled 4:3 into the window with the
   OSD over it.

Records are host memory: the game never reads them, they are never in a save state (a state load
calls `render_records_reset`, the next picture snaps), and drawing them never touches game memory.

## 3. Hooks (the decomp side)

The decomp has `include/kf/lib/port_hook.h` (decomp PR verdite-project/shadow-tower-decomp#26,
branch `acranon/port-hooks-core`, commit f5496ad4; the port's submodule points at it):

```c
#define KF_PORT_HOOK(name, args...)   /* retail: nothing */
```

The GNU `args...` form is required: the retail preprocessors (GCC 2.5.7 to 2.7.2) reject C99's
`...`. The port's copy, `port/override/kf/lib/port_hook.h`, expands it to `port_hook_<name>(args)`.

**Adding a hook site (M2c onwards):**

1. On a decomp branch stacked on the previous phase's hook branch (`acranon/port-hooks-core` for
   M2c), add `#include <kf/lib/port_hook.h>` and one line `KF_PORT_HOOK(world_draw_enter, ...);` at
   the site. Check retail is byte-identical (all 43 image hashes, `kf check`, the formatter;
   E:\code\st-wsl\README.md has the WSL workflow; the M2b worktree `/work/st-w10` can be reused).
2. Declare `void port_hook_<name>(...)` in `port/include/port/render_hooks.h`, with the site. (The gameplay
   hooks go in `port/include/port/gameplay.h` instead: `examine_object`, `menu_load`, and the auto key's; the
   port's `port_hook.h` includes both headers.)
3. Define it. A hook that only needs host data goes in `port/render/`; one that reads game
   structures (`MeshHeader`, `world_state`, `vis_records`) goes in a game-side file (for example
   `game/render/st_render_world.c`, added to `st_sdk`'s sources so it is compiled like the game,
   with the decomp's headers) and calls the game-safe `render_rec_*` API.
4. Point the port's submodule at the new decomp commit and say so in both PRs.

**Hook rules** (the state comparison and the save-state round trips depend on them):

- Observe only: never write game memory, never call game code, never return early, never change
  an argument. Read the GTE's registers through `port/gte` if needed, never by running a command.
- **Do the same work whatever renderer is selected.** Hooks run on the game's fiber stack; what
  they leave below the stack pointer can be read by the game's uninitialised locals (docs/
  SAVE_STATES.md). So a hook must not branch on `--renderer`, must not allocate (`render_rec_alloc`
  takes from a ring allocated at start-up), must not call the C library, read a clock, log, or
  touch GL. Copy, and return. Anything heavy happens at draw time, on the host's stack.
- Record what the drawer was given, not what it produced: model-space vertices plus the GTE
  matrices, the face records, the OT key the game computed. Faces are re-read every tick (the game
  edits UVs and CLUTs in place).

## 4. Records, chunks, identities

`render_rec_alloc(emitter, id, size)` returns 8-byte-aligned payload space in the open record, or
`NULL` (no record open, or the 4 MiB / 65,536-chunk record is full: counted in `RFrame.dropped`).
`render_rec_prim(id, &prim)` is the shortcut for an `R_EMIT_PRIM` chunk.

Per record (`RFrame`): `index`, `vblank_open/close`, `tick_ns`, the logical screen (`screen_w/h`,
from `PutDrawEnv`'s drawing area: 320x240 or 640x240), the projection (`RProjection`: H and the
offset; the world hook sets it with `render_rec_projection`), the depth cue (`RFog`: on, near and
far camera z, the far colour, the tint; the world hook sets it with `render_rec_fog`), the display
area, the drawing offset the tick was drawn with (`draw_ofs_x/y`), the chunks. Since M2e also the
frame operation the picture starts from (`base`: clear, keep the last picture, a VRAM rectangle, the
saved screen) and, once a texture transfer follows it, a copy of VRAM as it was
([M2_2D.md](M2_2D.md) section 3).

**Which record is on screen:** the game flips (`PutDispEnv`) before `DrawOTag`, so the picture
displayed at a vblank is the *previous* tick's. `render_displayed()` returns the record whose
picture is on screen (noted at `PutDispEnv`); the comparison draws that one.

**Identity** (`RId`, `R_ID(kind, slot, model, part)`): what a chunk is in the game, stable across
ticks while it is the same thing. Kinds are listed in `render_record.h` with their slot tables
(creatures `vis_table_a.entries`, objects, items, effects, placements, hands 0/1; shadows take
their creature's slot). Use the address-range rules of the plan (section 2.2): no decomp edit is
needed for identity. Id 0 never pairs. `render_find_pair(prev, emitter, id)` finds the previous
tick's chunk (the pipeline does this for every chunk and passes it to `draw` as `prev`).

## 5. Primitives and the order rules

Emitters produce `RPrim`s: a triangle or quad (`R_PRIM_QUAD`; vertices 0,1,2 and 1,2,3), with:

- `space`: `R_SPACE_SCREEN` (logical pixels) or `R_SPACE_VIEW` (camera space in GTE units: the
  GPU projects `sx = ofs + H * x / z` with perspective, a depth buffer and near-plane clipping;
  the PS1 look snaps to whole pixels and goes affine);
- `layer`: `R_LAYER_SCENE`, `R_LAYER_UNDER_HANDS` (M2e: 2D drawn after the scene but before the
  hands, no depth), `R_LAYER_HANDS` (depth cleared first), `R_LAYER_2D`, `R_LAYER_OVERLAY`;
- material: `R_PRIM_TEXTURED` with `tpage` (PS1 texpage halfword: page x/y and depth 4/8/15-bit)
  and `clut` (PS1 CLUT halfword), `R_PRIM_RAW`, `R_PRIM_GOURAUD` (else vertex 0's colour),
  `R_PRIM_SEMI` with `abr` 0..3; colours are the PS1's (0x80 = 1.0 when modulating);
- `ot_key`: the game's OT index (higher = farther = drawn first); `R_PRIM_IMMEDIATE` for DrawPrim
  items (call order); `R_PRIM_NO_DEPTH` for scene items that must not test depth;
- `R_PRIM_FOG` (with `R_SPACE_VIEW`, modern): the colours are the lit ones before the depth cue;
  the fragment shader applies the record's `RFog` per pixel from the camera z, then its tint;
- `R_PRIM_2D` (M2e): sampled with the 2D filter (`filter_2d`) instead of the 3D one;
  `R_PRIM_NO_DITHER`: not dithered in the PS1 look (what the GPU drew with E1h bit 9 clear, and
  every rectangle).

Texture sampling (bilinear and the modern nearest) is clamped to the primitive's texel rectangle
(the min/max of its corners' UVs, `RGpuVertex.uv_min/max`), so a face never bleeds into its
neighbour in the texture page. For the 2D the far edge's texel is left out (`texel_rect`): the PS1 never draws it. With
it, some window sizes (2226x1252; not 1080, 1440 or 2160 lines) showed a line of what comes next in the page, as under the
opening text's pages while they scroll, and `texture_deband` drew seams between the menus' background tiles at any size.

Order (`render_order`), per layer:

- scene and hands, modern: opaque first, depth tested and written, insertion order (it batches
  already: the material is per vertex and there is one texture); then semi-transparent and
  `NO_DEPTH` ones in the PS1's order, depth tested, not written;
- 2D, overlay, and everything in the PS1 look: the PS1's order only, no depth;
- the PS1's order: `ot_key` descending, then within a key the last added first (addPrim inserts at
  the head), except `IMMEDIATE` (call order).

Blending (`render_gl.c`, the plan's table): mode 0 alpha 0.5 where STP, mode 1 and 3 additive
(F/4 for 3), mode 2 in two passes (texels without STP opaque, then the STP ones reverse-
subtracted; never merged with neighbours so the per-primitive order holds). Texel 0x0000 is
discarded; untextured semi primitives are semi everywhere. Mask bits (E6h) are not modelled
natively: the game only clears them.

## 6. Adding an emitter

1. Add `R_EMIT_<NAME>` to `RenderEmitterId` in `render_record.h`.
2. Add its row to `render_emitters[]` in `port/render/render_emitters.c`: name, `R_PATH_*`, draw
   function. Put the draw function in its own file (`render_world.c`, ...) and add the file to
   `st_render` in CMakeLists.txt.
3. Define the payload struct (game-safe header if a game-side hook fills it).
4. The hook fills it with `render_rec_alloc(R_EMIT_<NAME>, R_ID(...), sizeof payload)`.
5. `draw(ctx, chunk, prev, out)`: read `render_chunk_payload(chunk)`, and for each face
   `RPrim *p = render_list_add(out, path)` (NULL: filtered out by `--draw-only`, skip), fill it.
   `ctx->t` and `prev` are there for interpolation; since M2h `ctx->ip` (`RInterp`, NULL when the picture
   is a tick as it is) carries the picture's camera and the snap state: draw through `ctx->ip->view`
   and pair parts with `prev` as `render_model.c` does ([M2_HIGHFPS.md](M2_HIGHFPS.md) section 2).
   `ctx->settings->ps1_look` selects PS1 behaviour (per-face fog, OT order) where an emitter must
   differ.

`R_EMIT_PRIM` (a ready `RPrim` per chunk) is the simplest example, and fine for items that need no
per-picture work (most 2D).

## 7. Settings and switches

| Option | Default | |
| --- | --- | --- |
| `--renderer native\|oracle` | native (oracle until 2026-12-06) | what is shown. Native: the oracle never walks an OT nor draws a DrawPrim (fills, clears and transfers still land in VRAM). The census still walks the OTs to count, drawing nothing |
| `--render-scale N` | 0 | internal resolution: the output's size, or N x 240 |
| `--ps1-look` | off | 1x, snapped, affine, OT order, 15-bit with dither, nearest (the one switch of the plan, section 3) |
| `--render-filter nearest\|bilinear\|3point` | bilinear | 3D texture filtering (3point: M2g) |
| `--render-filter-2d nearest\|bilinear` | nearest | the 2D's filtering (text, icons, windows, menus; M2e) |
| `--render-filter-picture nearest\|bilinear\|sharp` | bilinear | movies and pictures shown from VRAM, scaled to the output (M2f; sharp bilinear: M2g) |
| `--msaa N`, `--supersample N`, `--aspect A`, `--fov N`, `--window WxH`, `--fullscreen` | 4, 1, auto, 56, maximized, off | M2g's picture features: [M2_FEATURES.md](M2_FEATURES.md) |
| `--render-debug vram\|lighting\|albedo\|occlusion` | off | the VRAM store over the picture; the 3D's light alone, its textures alone, its ambient occlusion alone ([M2_LIGHTING.md](M2_LIGHTING.md)) |
| `--render-settings FILE\|none` | the data folder's `settings.ini` (with a window) | the settings file: `key = value` lines of every key of `set_option`; written with the defaults when missing; the command line wins ([M2_FEATURES.md](M2_FEATURES.md) section 6) |
| `--draw-distance N` (settings `draw_distance`) | 1 | 1..16: scales the modern depth-cue far distance and, in modern only, draws world blocks past retail's range (M2e, [M2_2D.md](M2_2D.md) section 4); models stay at retail's set |
| `--interpolate`, `--vsync`, `--frame-cap N`, `--extrapolate-camera`, `--display-hz N`, `--realtime`, `--picture-log FILE`, `--frame-log FILE`, `--dump-pictures DIR` | 1, 1, 0, 0, 0, off | M2h's high frame rate: [M2_HIGHFPS.md](M2_HIGHFPS.md) section 4 |
| `--draw-only PATHS` | all | `world,model,effect,2d,frontend,other,all,none` |
| `--render-compare DIR` | off | see below |
| `--render-compare-look ps1\|modern`, `--render-compare-scale N`, `--render-compare-all 1`, `--render-compare-from V`, `--render-compare-effects 1` | ps1, 1, 0, 0, 0 | the comparison's native picture in the modern look, drawn at N times 1x and box-filtered down; every picture written (`index.txt`: picture, vblank); nothing before vblank V; the native effect pixels counted (with and without `effect`): [FX_COMPARE.md](FX_COMPARE.md) |

`--dump-frames DIR` in native mode writes the native picture at its internal resolution (headless:
640x480 unless `--render-scale`/`--ps1-look`), on the host's stack after the picture.

The switch strategy was the plan's: the oracle stayed the default while the phases landed. Since
2026-12-06 native is the default (the plan's M2i default flip, ahead of M2i's deletion of the oracle):
the tests and the state comparison that rely on the oracle name it (`--renderer oracle`; the
`--render-compare` harness always shows it). `--renderer native` shows only what is native; nothing
falls back to the oracle while it runs. Only a native renderer that cannot start at all (no GL 3.3 /
GLES 3.0 context: headless on a machine without one, CI's Windows runner, `ST_SDL3=OFF`) shows the
oracle instead, logged (`render_platform_ready`), so that such a run still draws.

## 8. Comparison

**Synthetic** (`st_render_test`, every build with SDL3; exit 77 = skipped without a GL context):
records drawn through the whole native path at 1x in the PS1 look, against the same primitives as
GP0 packets drawn by the oracle. Cases: flat, Gouraud, 4/8/15-bit textures (CLUT, transparent
texel 0, raw), semi-transparency modes 0-3 untextured and textured with mixed STP, a projected
camera-space quad, OT order. Gate: at most 0.1% of pixels off by more than one 5-bit step away
from edges, 1% in all, 97% within a step. `ST_RENDER_TEST_PNG=1` writes every case's pictures to
`out/<preset>/test_render`. Add a case for any new primitive feature (`build_cases`).

**In game** (`--render-compare DIR`): the oracle is shown; after each shown frame (every
`--render-compare-every`) the native picture is drawn at 1x in the PS1 look into a second target,
read back and compared with the oracle's display area. `DIR/compare.txt` gets one line per picture
(`frame w h same near off off_edge off_share frontend`); pictures over `--render-compare-limit`
(default 3% off away from edges) are written as `frame_N_{oracle,native,heat}.png` (the first 50).
The exit log says `[render] compare: N pictures, M over the limit (...); front end: F
pictures, G over`. Since M2e every picture is compared (the loading screen too); since M2f a
front-end program's pictures (`port_program_current` not ST.EXE: the title, the movies, the title
after a game over; column 9 = 1) are counted in N and M as well as apart, and written as PNGs. With
`--render-compare-every N` the pictures in between are still drawn natively (not read back), so a
picture drawn over the last one has it.

**Per path**: `--draw-only` filters the native emitters by path and, in the comparison build
(`-DST_STATE_COMPARE=ON`), the oracle too: `port/platform/draw_census.c`'s
`port_census_prim_path` classifies every primitive the oracle is about to draw by its allocating
chain, as `census.py` does (the hands, creatures, objects, items: model; effects and placements:
effect; `world_draw`: world; any other ST.EXE function: 2D; DrawPrim with no ST.EXE caller: front
end; unclaimed: other). So `--render-compare out/cmp --draw-only world` compares the world alone.
The `render_compare_none` ctest is the template (in the comparison build: both black, 0 over).
**Each phase adds its own tests** next to it, for its paths and schedules, for example for M2c:

```sh
zeptar --disc ... --headless --skip-frontend --frames 600 --render-compare out/cmp_world --draw-only world
```

or with a schedule's inputs (`--input`, as `tablet_warp` does) and a pass regex on "0 over the
limit". The census gate (zero oracle draws) is `tools/draw-census` on the comparison build with
`--renderer native`.

## 9. Stacking the next phase

- Port: branch `m2/world` (M2c) from `m2/core`; later phases from the previous phase's branch.
  If `main` moves, merge it in; never rebase or force-push. PR base = the previous phase's branch.
- Decomp: branch from `acranon/port-hooks-core` (M2c: e.g. `acranon/port-hooks-world`), PR base =
  that branch. Point the port submodule at your commit.
- Gates on every phase: ctest on windows-clang, windows-clang-compare, linux-clang, linux-gcc,
  linux-clang-compare; every state-compare schedule, s_end and the front end MATCH, also with
  `ST_PORT_ARGS="--renderer native"`; the save-state round trips (`state_*`, including
  `state_area0_native`, `state_combat_native`).

## 10. Known gaps (for M2c and later)

- Native draws the world (M2c), the models (M2d), and since M2e the effects as models
  (`ST_RENDER_EFFECT_MODELS`, now on), all of ST.EXE's 2D and its frame operations, and since M2f
  the front-end programs (logos, movies, title, opening text, ending).
- The world hook sets `render_rec_projection` and `render_rec_fog` each tick (before it, the record
  carries the default 300 at (160,120) and no fog). ST.EXE's records are opened by
  `gfx_begin_frame`; the front-end programs' by LIBGPU (`DrawPrim`, `PutDrawEnv`, `PutDispEnv`,
  the transfers: [M2_FRONTEND.md](M2_FRONTEND.md) section 2).
- (Fixed in M2e: a record that a texture transfer follows keeps a copy of VRAM as it was, so the
  arrival picture of a warp is drawn with its own textures.)
- (Done in M2h: the camera, the world and the models interpolate between ticks; 2D and camera-space
  effect sprites are per tick. [M2_HIGHFPS.md](M2_HIGHFPS.md).)
- Depth is a 24-bit buffer with a standard projection (near 16, far 2^20 GTE units); reversed-Z
  float depth (`ARB_clip_control`) was left out of M2g (no z-fighting seen at 4K; see M2_FEATURES.md).
  M2g added MSAA (resolved before the 2D), supersampling and widescreen (Hor+): [M2_FEATURES.md](M2_FEATURES.md).
- Filtering: nearest and bilinear on the indexed data (3D, 2D) and on pictures shown from VRAM
  (M2f, `filter_picture`); M2g added the 3-point filter (3D) and sharp bilinear (pictures).
- PS1 look: mode 0 blending is done in 8 bits, so it can differ by one 5-bit step from the PS1's
  `(B + F) >> 1` (within tolerance); dithering follows the hardware (PCSX-Redux's `ST_GPU_REDUX`
  quirk does not apply to native).
- The texture window (E2h) is not supported; the census found none.
- The saved screen, "keep the previous picture" and the VRAM-rectangle frame operations are
  native since M2e (ST.EXE), the front-end programs' since M2f (24-bit movie displays included).
- (M2e dropped `--render-compare`'s `gpu_prims_given` skip: the loading screen is compared.)
- `--render-compare` compares the display area at the oracle's size; 24-bit displays (movies) are
  decoded from VRAM by both sides (M2f).

## 11. Performance

`ST_RENDER_STATS=1` (environment) times `render_build` (every emitter, the ordering, the vertices)
per picture and prints at exit `[render] build: N pictures, X ms mean, Y ms max, P primitives mean;
record R KiB mean, M KiB max`. M2c's, M2d's, M2e's, M2f's, M2g's and M2h's numbers are in their files'
"Performance" sections.

### M2b

Headless, 2,000 main-loop frames from power-on (6,192 vblanks, about 2,060 pictures, RTX 5080):
3.2 s with the oracle, 1.6 s with native (black, 640x480, VRAM dirty-tile uploads). The native
side's per-picture cost here is a clear, a present and the uploads; the real load arrives with
M2c/M2d and is measured there (target: under 1 ms CPU per picture).
