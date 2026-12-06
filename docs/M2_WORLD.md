# M2c: the native world

The world (the area's map blocks) is drawn by the native renderer. This file is the guide to what
was built, how it matches retail, and what the next phases (M2d models onwards) can take from it.
The core it plugs into is [M2_CORE.md](M2_CORE.md); the design is
[M2_RENDERER_PLAN.md](M2_RENDERER_PLAN.md) section 2.

**Status:** `--renderer native` shows the world (and the OSD); the models are M2d's
([M2_MODELS.md](M2_MODELS.md)), the 2D, frame operations and draw distance M2e's
([M2_2D.md](M2_2D.md)), where the frame-operation outliers of section 6 are fixed. The PS1 look matches the oracle on every schedule and in every area of the tour
(section 6). The oracle was still the default then (native since 2026-12-06).

## 1. Files

| File | What |
| --- | --- |
| `decomp/src/game/world/world_draw_far.c` | Two `KF_PORT_HOOK` sites in `world_draw` (decomp branch `acranon/port-hooks-world`) |
| `port/include/port/render_world.h` | **Game-safe.** The `R_EMIT_WORLD` payload: `RWorldView`, `RWorldBlock`, `RWorldMesh` and byte-for-byte copies of the four face records |
| `game/render/st_render_world.c` | The hooks (game side: it reads `vis_lists`, `world_state`, the scratchpad and the GTE) |
| `port/render/render_world.c` | The emitter: the PS1-look replay and the modern path |
| `port/render/render_gl.c` | The per-pixel depth cue and tints (`R_PRIM_FOG`), the texel-rectangle clamp |

## 2. Hook sites (decomp)

Both are in `world_draw` (`src/game/world/world_draw_far.c`), one line each:

- `KF_PORT_HOOK(world_draw_pvs)` after `vis_build_visible`: the potentially visible set before the
  view wedge and the range cut (kept for the draw distance, section 5).
- `KF_PORT_HOOK(world_draw, trans)` after the last drawer (`world_draw_gt4_near`): everything the
  eight drawers were given. `trans` is `world_transform_parts`' `VECTOR[n_visible]`.

Retail images stay byte-identical (the macro is empty there): 43 images built, hashes identical to
`acranon/port-hooks-core`, 41/43 retail matches as before (ST.EXE, FDAT_012).

The hook follows the core's rules: it only reads, with its own copy loops, no allocation, the GTE
through `stgte_cfc2`, and the same work whatever renderer is selected. It sets
`render_rec_projection` (H, OFX, OFY from the GTE) and `render_rec_fog` (`RFog`: the depth-cue
range, the far colour, the tint) for the record.

**The visible list holds up to 256 blocks, not 128.** `vis.h` declares `visible[128]`, but
`vis_build_visible` writes one id per set PVS bit with no bound and the 256 bytes after it
(`unk46CE`) take the overflow; the drawers walk all of them. Looking down area 0's stairwell
`n_visible` reaches 170. The hook reads the list through a pointer up to 256 entries (a static
assert checks the room before `floor_push_x`). The decomp's struct should probably say
`visible[256]`; that is a decomp question, not a hook change.

## 3. The record

One `R_EMIT_WORLD` chunk per tick, identity `R_ID(R_KIND_WORLD, 0, 0, 0)`, path `R_PATH_WORLD`.
See `render_world.h` for the fields. In short:

- the camera: the eye (`viewer.position` plus bob and eye height), `viewer.rotation`,
  `world_state.view_matrix` and its four quarter turns, the GTE's H/OFX/OFY;
- the lighting as the GTE holds it: the light matrix per quarter turn, the colour matrix, BK and
  FC, the depth-cue range, `part_rgb` (the NCCS input colour, which flickers with the tints) and
  `MESH_MODE`;
- the blocks retail drew, in `vis_lists` order: identity (`vis_records` index), mesh, quarter turn,
  band (`draw_flags`), cell origin, and retail's camera translation;
- each distinct mesh once (vertices, normals, face records, copied every tick);
- the PVS and the range values.

A typical tick is 20-60 KiB. Identities for M2h: the camera interpolates (eye, rot, view_m); the
blocks are static, so a block pairs by `id` and needs no interpolation of its own.

## 4. The emitter

`render_world_draw` (`port/render/render_world.c`) draws the same record two ways.

### PS1 look (`--ps1-look`, and `--render-compare`)

A replay of the retail drawers in integer arithmetic, producing screen-space primitives
(`R_SPACE_SCREEN`) in the drawers' order with their OT keys:

- projection: the GTE's RTPT/RTPS on retail's translations and quarter-turn matrices, with the UNR
  divide, IR saturation at +-0x7fff and SX/SY saturation to [-0x400, 0x3ff];
- `world_project_parts`' depth-cue values: `p = ((z - near) << 12) / (far - near)` and `z` stored
  as shorts (16-bit wraps), negative clamped to 0, 4065 cap only on the RTPS remainder (the last
  `n % 3` vertices);
- the eight drawers in retail order (FT3, FT4, GT3, GT4; far band then near band), each walking the
  blocks from the end of the list: NCLIP culls (quads: `opz <= 0 && opz2 >= 0`), the OT key
  `(z_max >> 5) + depth_bias` with the drop at `>= 4096` or `< 4`;
- light: far band NCCS per face (FT) / NCCT per corner (GT), no depth cue; near band NCCS then DPCS
  per corner with `p` (FT), NCDS per corner (GT); then the tints (`MESH_TINT_A`, `_B`);
- RCpoly subdivision of large near faces by `opz` (> 16384: 1 level, > 0x8000: 2, > 0x10000: 3;
  FT4 near stops at 2), with RCpoly's culls and leaf order (`port/gte/rcpoly.c`);
- the GPU's rules: vertex plus drawing offset wrapped to 11 bits, triangles with a bounding box of
  1024+ wide or 512+ high dropped (a quad may lose one half).

### Modern (default)

Each visible block's faces once, in camera space (`R_SPACE_VIEW`), from the model-space vertices,
the quarter turn and the camera in double precision. The GPU projects them with
perspective-correct texturing, a depth buffer and near-plane clipping (near 16 GTE units). No
subdivision (it only hid affine warping), no near-face drop, back faces culled in 3D (quads drawn
if either half faces the camera, as the PS1's NCLIP pair does). Light per face or corner is
retail's (the same integer NCCS). The depth cue and the tints are applied per pixel in the
fragment shader (`R_PRIM_FOG`, `RFog`): `c = lit + p * (fc - lit)`, `p = (z - near) / (far - near)`
from the pixel's camera z, clamped to [0, 1] on the result, then the tint. They apply to every
block, so the step retail showed where a block moved between the unfogged far band and the
fogged near band is gone; there are no 16-bit wraps and no halved translations.

Bilinear filtering samples are clamped to the primitive's texel rectangle (`RGpuVertex.uv_min/max`,
from its corners), so a face never picks up its neighbour in the texture page; the modern nearest
filter is clamped the same way.

### What retail did at the near plane (and modern does not)

- Faces with `z_max < 128` (OT key below 4 with no bias) are dropped whole: near walls vanish.
- RCpoly drops a sub-face whose corners are all nearer than H/2, or all off one side of the screen.
- The GTE saturates SX/SY at +-1024 and the GPU wraps the 11-bit sum with the drawing offset, so a
  corner behind the camera can fold to the other side; the GPU then drops oversize triangles.
  The result is the PS1's flicker of near floor and wall pieces.
- Large faces are split (RCpoly) only to limit affine warping.

The PS1 look keeps all of it (the comparison needs it); modern keeps none.

## 5. Draw distance

Retail by default. Plumbed: the record carries the PVS ids before the wedge and range cut, and the
three range values `vis_cull_by_range` used. `RenderSettings.draw_distance` (settings file key
`draw_distance`, 1..16, default 1) scales the modern depth-cue far distance. Drawing blocks beyond
retail's range needs their meshes and translations in the record (the hook only copies the blocks
retail drew): that, and lifting the range cut, is M2e's (done: [M2_2D.md](M2_2D.md) section 4; the
hook now also records the PVS blocks retail dropped, `RWorldView.n_extra`).

## 6. Comparison (PS1 look 1x, world only)

`--render-compare DIR --draw-only world` in the comparison build (`windows-clang-compare`), the
native world against the oracle's world primitives only. Exact = identical pixels; within one step
= also those one 5-bit step off. Over 3% = pictures with more than 3% of pixels off away from
edges.

| Run | Pictures | Over 3% | Exact | Within one step | The pictures over |
| --- | ---: | ---: | ---: | ---: | --- |
| s_idle | 598 | 1 | 99.63% | 99.90% | the loading picture |
| s_move_x | 281 | 1 | 99.51% | 99.84% | loading |
| s_main | 436 | 1 | 99.68% | 99.90% | loading |
| s_walk | 538 | 1 | 99.78% | 99.93% | loading |
| s_area | 720 | 1 | 99.31% | 99.85% | loading |
| s_combat | 761 | 1 | 99.20% | 99.87% | loading |
| s_area5 | 639 | 2 | 98.32% | 99.37% | loading; the warp's arrival (267) |
| s_tablet | 1116 | 4 | 98.99% | 99.49% | loading; the warps (267, 347, 479) |
| s_death | 614 | 144 | 89.15% | 92.35% | loading; the title after the game over (front end, M2f) |
| s_items | 1005 | 194 | 80.15% | 80.74% | loading; the pause menu's saved picture of the world (M2e) |
| s_equip_info | 301 | 50 | 90.67% | 90.73% | loading; the menu's saved picture (M2e) |
| tour, 35 areas | 15679 | 70 | 99.11% (lowest 98.45%, area 9) | 99.59% | per area: loading, the arrival picture; areas 44-46 one more arrival picture |
| tour, area 47 | 448 | 276 | 38.27% | 39.60% | the arrival point is a shop: a saved picture, no world drawn (M2e) |

Away from frame operations every picture is under 3% off. Most of the remaining differences are
one 5-bit step of colour (mode-0 blending and dithering rounding) or lie on primitive edges.

The tour runs each area's first arrival point (`--teleport A:1`) with the sanitizer tour's input
(walk, turn, attack with both hands, look, idle): `out/m2c/tour_cmp.sh`.

The outliers are frame operations, not world drawing (M2e/M2f):

- loading screens ("Now Loading", picture 34 in every teleport run) and warp transients: the
  picture is drawn from the record while VRAM has already changed for the next area (s_area5 267,
  s_tablet's warps, the arrival picture in areas 44-46);
- the title after the game over (s_death): a front-end picture (M2f);
- the pause and equipment menus (s_items, s_equip_info): the game stops drawing the world and shows
  a saved picture of it (M2e's saved screen);
- area 47's arrival point is a shop: the game shows a saved picture (a 320x240 `LoadImage` into the
  draw buffer every tick) and does not draw the world, so native is black (M2e's saved screen).

State compares: every schedule, s_end and the front end MATCH with `--renderer native` and with
the oracle (the hooks change nothing in game state).

Scripts used (not in git): `out/m2c/cmp.sh` (per schedule), `out/m2c/tour_cmp.sh` (every area's
first arrival point with the tour's walk/turn/attack input), `out/m2c/state_all.sh`.

## 7. Tests

- `render_compare_world` (comparison build): area 0 from `--skip-frontend`, 600 frames, world only;
  598 pictures, at most one over the limit (the "Now Loading" picture, a frame op).
- `render_compare_world_stairs` (comparison build): area 0's first arrival point with the tour's
  walk/turn/attack input (`tools/state_tests/world_walk.txt`): looks down the stairwell, where
  `n_visible` passes 128 (the regression test for section 2): 448 pictures, at most the loading
  picture over (before the fix: 9).

## 8. Performance

Headless, `--start st`, 2,000 main-loop frames (6,192 vblanks, about 2,000 pictures with the world
in each, about 700 primitives a picture in area 0), RTX 5080, windows-clang release:

| Renderer | Wall time |
| --- | ---: |
| oracle | 3.19 s |
| native, modern, 640x480 | 1.65 s |
| native, modern, 960x720 (`--render-scale 3`) | 1.65 s |
| native, PS1 look | 1.68 s |

`render_build` (all emitters, ordering, vertices) averages 0.022 ms a picture in modern and
0.034 ms in the PS1 look (the integer replay with subdivision), well under the 1 ms budget. The
hook copies 20-60 KiB a tick. M2b's black native run took 1.6 s, so the world costs almost nothing.

## 9. For M2d (models) and later

(M2d is done: [M2_MODELS.md](M2_MODELS.md). The helpers named below now live in
`port/render/render_mesh.{h,c}` as `rg_nccs`, `rg_ncds`, `rg_dpcs`, `ps_rtp`, `ps_div3`/`ps_div4`.)

- The world hook already sets the record's projection and fog; model hooks can rely on
  `cur->proj` and `cur->fog` (models use the same depth cue in the near band: `mesh_draw_*` call
  DPCS/NCDS with the same far colour).
- Copy the PS1-look approach: replay the drawer exactly (GTE helpers in `render_world.c`:
  `gte_nccs`, `gte_ncds`, `gte_dpcs`, `gte_interpolate`, the UNR divide, `ps_rtp`, the RCpoly
  emulation `div3`/`div4`) and emit screen-space primitives with the drawer's OT keys. Move the
  helpers to a shared file when M2d needs them.
- Modern: `R_SPACE_VIEW` plus `R_PRIM_FOG` gives per-pixel fog for free; the shader applies the
  tint after the fog.
- Compare with `--draw-only model` (the census classes creatures, objects, items and hands as
  model) and run the tour script over every area: the per-area numbers above are the baseline.
- `render_displayed()` is the record whose picture is on screen (the game flips before
  `DrawOTag`); compare against it, not `render_latest()`.
- Record sizes: the record ring is 4 MiB per tick; the world uses well under 100 KiB.
