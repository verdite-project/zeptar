# M2: the native renderer (plan, for review)

> **Status: M2b (render core), M2c (world) and M2d (models) implemented**: [M2_CORE.md](M2_CORE.md)
> is what exists and how the next phases plug in; [M2_WORLD.md](M2_WORLD.md) is the native world,
> [M2_MODELS.md](M2_MODELS.md) the native models. Effects, 2D and the front end (M2e onwards) are
> not native yet. Also built: the draw census
> ([tools/draw-census](../tools/draw-census/README.md)). The open questions were decided by the
> owner, with Fatalis's input, on PR #14; the decisions are recorded in
> [section 6](#6-decisions-and-remaining-risks) and folded into the sections they affect.

M2 replaces the M1 reference renderer (`port/gpu`, [RENDERER_ORACLE.md](RENDERER_ORACLE.md)) with a
renderer that draws what the game means, not the PS1 GPU packets it builds. The goals, set by the
owner:

- **KF4 quality is the minimum bar**: native resolution, anti-aliasing, widescreen, a longer draw
  distance, and high frame rates over the 20 Hz game. Doing better than KF4 is welcome.
- **Fully native, for speed and robustness.** Visuals and performance come first; QoL comes later.
- **Modern behaviour on by default**, with a switch back to the PS1 look where it matters.
- **No hybrid in play at the end.** `port/gpu` is deleted once the census shows zero draws through it.

Prior art this plan builds on (the lessons are in [section 2.0](#20-lessons-from-kf1-kf4-eltale-and-verditest)):

- the KF1 decomp port (`DrawFace` records, `smooth_present`);
- KF4 "holyland" (GS emulation, then packet replay, then a game-level scene renderer);
- Eltale (every draw kind native, census at 0);
- verditeST's docs (`GPU_RENDERER.md`, `GPU_MODELS.md`, `SMOOTHING.md`, `WIDESCREEN.md`,
  `GPU_RETAINED.md`). These were checked against the decomp here; where they disagree, the decomp
  wins (noted inline).

All decomp paths below are under `decomp/src/`.

---

## 1. Inventory: what the game draws

### 1.1 How it was counted

The draw census is new in this PR and is compiled into the comparison build only.

- It shadows the game's call stack through the `-finstrument-functions` hooks the timing replay
  already uses.
- It samples the packet allocator's cursor at every call and return (`world_state.packet->cur`, or
  the scratchpad's `sp->prim` inside `world_draw`/`model_draw`).
- Each primitive the oracle draws is attributed to the function that allocated it, together with
  its five callers. Primitives outside the packet buffers are attributed to the function that
  linked them, through `addPrim`.
- LIBGPU's VRAM transfers are attributed to their calling function.

The game is not changed: every schedule still matches retail frame for frame with the census on.

The census was run on all 13 state-compare schedules plus `s_end` (END.EXE). Together they cover:

- power-on, the front end and the movies;
- areas 0, 4 and 5, walking, the lift and an area change;
- combat and an item pickup;
- every pause-menu page, the card screen, death and game over;
- a 15,000-vblank soak.

Raw files: `out/census/*.txt`. Tables: `tools/draw-census/census.py`.

**Headline (13 schedules + s_end, 19,793 OT walks, 5.24 million primitives):**

- **265 primitives per OT walk on average.** The busiest schedules average about 410 (s_combat,
  s_items). The busiest single site peaks at 528 in one walk (`mesh_draw_gt3_nccs`, creatures).
- **In play** (all schedules but s_menus, which is 8,600 frames of menus), the split is:
  - world 47.6%;
  - models 35.4% (creatures 915k, area objects 212k, ground items 68k, hands 11k, over all
    schedules);
  - 2D 16.1%;
  - effects under 0.1%;
  - front end 0.8%.
- **Everything is attributed.** 0 unattributed, 0 "other". 429 primitives are "static": the
  loading-screen darken's F4, which lives on a stack and is linked without `addPrim`. Its
  DR_MODE partner is attributed to `loading_screen_show`.
- **54 site rows in all:**
  - world: 4 (`world_draw_ft{3,4}_{near,far}`);
  - models: the 12 face writers of `mesh.c`, `mesh_nccs.c` and `mesh_div.c`, under 4 contexts:
    creatures, objects, items, hands;
  - effects: 1;
  - 2D: 14 helpers (`ui_draw_glyph` alone is 1.19M; `ui_draw_image` 527k);
  - front end: `DrawPrim` from STR/TITLE/OPTXT/END.
- **VRAM transfers per caller.** The front end's movie uploads dominate: about 90k `LoadImage`
  and 6.4k `MoveImage`. In ST.EXE:
  - `image_stream_update` (1,289 async uploads);
  - `tim_load_images*` (543);
  - the menu backdrop: `menu_draw_backdrop` 1,540 and `menu_equip_draw_backdrop` 498
    `LoadImage`s of the saved screen, with `gfx_store_screen` 13 `StoreImage`s of the frame;
  - `loading_screen_show`, the post-menu `MoveImage` in `player_update` (12);
  - `menu_game_over_draw`'s 649 clears;
  - icon `ClearImage`s;
  - `menu_equip_save/restore_vram`.
- No schedule here reaches texanim; it only starts in areas 032 and 242.
- **No change to the game.** Every schedule still matched retail with the census on (`MATCH` on
  all 13).

Primitives per schedule and class (`static` is the loading-screen F4 above):

| schedule | OT walks | world | model | effect | 2D | VRAM trick | front end | static | other | unattributed | total | per walk |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| s_area | 927 | 116971 | 35049 | 0 | 16070 | 0 | 0 | 17 | 0 | 0 | 168107 | 181 |
| s_area5 | 630 | 83276 | 134475 | 0 | 9428 | 0 | 0 | 17 | 0 | 0 | 227196 | 361 |
| s_card | 517 | 26820 | 9355 | 0 | 33395 | 0 | 0 | 17 | 0 | 0 | 69587 | 135 |
| s_combat | 968 | 186627 | 191579 | 256 | 18100 | 0 | 0 | 17 | 0 | 0 | 396579 | 410 |
| s_death | 836 | 52572 | 22238 | 0 | 10446 | 0 | 505 | 34 | 0 | 0 | 85795 | 103 |
| s_end | 0 | 0 | 0 | 0 | 0 | 0 | 5372 | 0 | 0 | 0 | 5372 | - |
| s_equip_info | 524 | 5993 | 996 | 0 | 86319 | 0 | 0 | 33 | 0 | 0 | 93341 | 178 |
| s_idle | 805 | 134918 | 48555 | 0 | 13195 | 0 | 0 | 17 | 0 | 0 | 196685 | 244 |
| s_items | 1212 | 198255 | 197393 | 256 | 93560 | 0 | 0 | 17 | 0 | 0 | 489481 | 404 |
| s_main | 643 | 43549 | 12298 | 0 | 21480 | 0 | 5381 | 17 | 0 | 0 | 82725 | 129 |
| s_menus | 9268 | 691568 | 253565 | 0 | 1603798 | 0 | 0 | 175 | 0 | 0 | 2549106 | 275 |
| s_move_x | 488 | 43195 | 12215 | 0 | 9349 | 0 | 0 | 17 | 0 | 0 | 64776 | 133 |
| s_soak | 2230 | 343728 | 274694 | 312 | 91985 | 0 | 5886 | 34 | 0 | 0 | 716639 | 321 |
| s_walk | 745 | 45653 | 13706 | 0 | 30963 | 0 | 5381 | 17 | 0 | 0 | 95720 | 128 |
| **all** | 19793 | 1973125 | 1206118 | 824 | 2038088 | 0 | 22525 | 429 | 0 | 0 | 5241109 | 265 |

The model rows are the same 12 face writers repeated per context. Summed per context:

| context | primitives | face writers seen | most in one walk (one writer) |
|---|---:|---:|---:|
| creatures and their shadows | 915,256 | 12 | 528 |
| area objects | 212,160 | 11 | 305 |
| ground items | 67,992 | 4 | 112 |
| hands | 10,710 | 4 | 79 |

The full per-site table (every face writer, every 2D helper, every VRAM caller) is in
[appendix A](#appendix-a-full-census-tables).


### 1.2 Draw paths, classified

Every way a picture is made, with the evidence. The class column decides which M2 phase owns the
path.

| class | path | decomp | what it emits today | notes |
|---|---|---|---|---|
| world | map blocks, near band | `world/world_draw_near.c` (`world_draw_ft4_near`, `_ft3_near`, GT variants) | GT4/GT3: flat NCCS light per face, then DPCS depth cue per corner; RCpoly subdivision by screen area (ndiv up to 2 for quads, 3 for triangles) | the bulk of all primitives (table above) |
| world | map blocks, middle band ("far" in the decomp) | `world/world_draw_far.c` (`world_draw_ft4_far`, ...) | FT4/FT3 with one NCCS per face, no fog; GT records NCCT/NCCS per corner | "far" is a per-frame distance band (`vis_cull_by_range`), not a property of the cell; verditeST's GPU_RENDERER.md treats it as a cell flag |
| world | visibility | `world/vis.c`, `world/vis_sources.c` | the visible block list: a precomputed PVS (`vis_source_masks`), a yaw wedge of two planes, a range cut at `depth_cue_far + 4096` | game state other code reads (`vis_lists`); kept as is |
| model | creatures, shadows (model 44) | `world/world_objects.c:world_draw_creatures` -> `model/model_draw.c:model_draw` -> `mesh.c` / `mesh_nccs.c` / `mesh_div.c` | FT3/FT4/GT3/GT4, semi-transparent faces from the face `code` or the caller's flags | up to 12 visible of 64 slots |
| model | area objects | `world_draw_objects` -> `model_draw` | same | 240 `AreaObject`s, 96 visible |
| model | ground items | `world_draw_ground_items` -> `model_draw` | same, mostly GT semi (glinting items) | 64 visible |
| model | hands (first-person weapon, shield) | `model/model_draw.c:player_draw_equipment_model` | same, into the 64-entry `ot2`, drawn over the world with no depth | camera-space; `far_z` 64 |
| effect | effects and placements | `world_draw_effects_placements` -> `model_draw` (OT -7 / -20, flags 5 and 7: additive) | models, not sprites; `src/game/effect` builds no primitives | `placement_objects.frame++` per drawn frame |
| 2D | text | `ui/text.c:ui_draw_glyph` (FT4 semi from the font page at 960,256 or 896,256) | one FT4 per glyph | the glyph sheet is reloaded per screen (message banks) |
| 2D | HUD | `ui/hud.c:hud_draw_sprite`, `_scaled`, `hud_draw_rect` (SPRT + DR_MODE, FT4, F4) | 46 `hud_sprites` records at fixed 320x240 positions | all at OT 0 |
| 2D | windows, menus, card screen | `ui/ui_draw.c` (`ui_draw_image`, `ui_fill_rect`, `ui_draw_window`, `ui_draw_panel`, `ui_add_draw_mode`, ...), `menu/equip_info_draw.c:ui_draw_cell_grid` | FT4 tiles, F4/G4 fills, DR_MODE for the blend mode of the *next drawn* fill | menus and save screens build no primitives of their own; about 20 helpers do it all |
| 2D | fades, status tints, death, entry fade | `gfx/fade.c` (`fade_draw_additive`, `fade_draw_subtractive`, `quad_add_at_depth`, `area_draw_entry_fade`) | one full-screen FT4 semi (abr 1, 2 or 3) tinted by the accumulated RGB | |
| 2D | talk overlay | `ui/ui_draw.c:talk_draw_overlay` | fade, then a 255x255 4-bit subtitle card | subtitles are pictures, not text |
| VRAM trick | saved screen behind the menus | `world/world_frame.c:gfx_store_screen` (StoreImage of the draw area into RAM), `ui/ui_draw.c:menu_draw_backdrop` and `menu/equip_draw.c:menu_equip_draw_backdrop` (LoadImage back into the draw buffer each menu frame) | a frame-buffer read-back | must become a render-target snapshot |
| VRAM trick | loading screen, fade to black | `ui/loading_screen.c:loading_screen_show` (draws over the last frame without clearing, LOAD02.TIM loaded straight into the frame buffer, MoveImage to the other buffer), `menu/equip_info.c:fade_screen_to_black` | accumulating darken; an image in the frame buffer | "keep the previous picture" semantics |
| VRAM trick | the frame kept after a menu closes | `player/player_update.c:354` (MoveImage of the shown buffer into the draw buffer, clip 0x0, hidden frame) | buffer-to-buffer copy | re-present the last picture |
| VRAM trick | texture animation | `gfx/texanim.c` (scrolls and waves by MoveImage, CLUT rotation by StoreImage + LoadImage) | VRAM edits each tick | only 3 starts in the game: `maps/032_phoenix_cave`, `maps/242_molten_cavern` (2) |
| VRAM trick | palette and page swaps | `area/area_load.c:91-111`, `maps/242_molten_cavern/step_creature.c`, `maps/272_poisonous_cavern/map.c:map_fade_palette_row` (CPU blend of 2 CLUT rows), menu icon composition (`equip_pictures.c`, `equip_info.c`, `arrange_icons.c`, `use_item.c`) | VRAM edits | handled by a VRAM texture store that is sampled through its CLUT at draw time |
| front end | STR.EXE, TITLE.EXE, OPTXT.EXE, END.EXE | `src/frontend/*` | DrawPrim (15 sites, no OT); 24-bit MDEC movies LoadImage'd into the display; TITLE/OPTXT pictures MoveImage'd into the draw buffer; END's STAFF.STR into the draw buffer under FT4 staff rolls; DEMO's CPU blend through StoreImage2 | the census attributes these by primitive address |
| (none) | the 36 FDAT map overlays | `src/maps` | no primitives of their own; they call `world_run_frame`, `fade_run_frames`, `talk_load_image`, `texanim_start` | nothing to port per area |

The primitive kinds used, from the census: GT4, GT3, FT4, FT3 and their semi-transparent forms;
F4, G4 and F3 semi; SPRT semi; DR_MODE/DR_TPAGE (E1h); fills (02h). There are no lines, no
texture windows (E2h) and no 8/16 sprites. The 3D path uses no DR_MODE at all: tpage, ABR and the
semi-transparency bit are per primitive.

### 1.3 What the inventory means for the design

- The load is small: a few hundred primitives a frame on average, a few thousand at most. The
  renderer does not need to be clever about throughput. It needs to be correct, and it needs to
  be cheap to draw many times per game tick, for interpolation.
- 3D has exactly two funnels: `world_draw` (map blocks) and `model_draw` (everything else, through
  three part drawers: `mesh_draw_part`, `mesh_div_draw_part`, `mesh_draw_part_nccs`). That is
  where the native path takes its input.
- 2D is about 20 helpers in `ui/`, `gfx/fade.c` and `ui/hud.c`. Nothing in `menu/` or `save/`
  builds primitives.
- The VRAM tricks are few and named. Only three need frame-buffer semantics: the saved screen,
  the loading-screen darken, and the post-menu frame. All the others are edits to texture memory,
  which a VRAM-backed texture store handles for free.
- The front end is small: 15 `DrawPrim` sites plus movie frames.

---

## 2. Architecture

### 2.0 Lessons from KF1, KF4, Eltale and verditeST

1. **Go game-level, never emulate.** KF4 spent about two months on GS emulation, then packet
   replay, then a hybrid. Each layer brought whack-a-mole bugs at high resolution and high fps
   (Z ties, guessed interpolation, VRAM write-back stalls). It only settled when it drew a
   game-level scene (`port/gs/scene`). KF1 was clean because it started game-level.
2. **The oracle is a reference, never a fallback.** KF4's "hosted" mode and PC renderer
   re-introduced the GS's order, depth and cost. Here the oracle stays only for comparisons and
   is then deleted.
3. **Stable identity on every draw from day one.** Pairing draws by hash or by order was KF4's
   top source of bugs in the in-between pictures. KF1's entity tag worked first time.
4. **In-between pictures re-draw an immutable per-tick record.** Snap on warps, never hold the
   game, drop a late picture rather than wait for it.
5. **Depth: keep the game's order for what blends, and use a real depth buffer for what does
   not.** Never emulate exact integer depth in a shader. KF4 measured its D16 depth as closer to
   the reference than its emulated GS Z, and cheaper.
6. **Fix culling at the source** for widescreen and for turning between ticks. KF1 had to widen
   its cell windows.
7. **Batch.** KF1 calls `glBufferData` + `glDrawArrays` per triangle and does a
   `glCopyTexSubImage2D` per blended triangle. That is fine for its load but must not be copied.
8. **Census and comparison tools before the renderer**, and an owner gate on every look change:
   agents cannot judge looks.

verditeST's retained renderer (`GPU_RETAINED.md`) has the right idea: instances placed by the
GTE's own matrices, poses kept as key plus deltas. But it was never looked at, and it filters
packets after the face writers run. Some of its facts are wrong for this decomp:

- `+0x98` is `clut_base`, a CLUT offset, not a UV offset;
- there are 64 creature slots, not 117;
- skeletal poses step (`anim/anim_set_pose.c`); only vertex animation blends (`anim_pose`).

### 2.1 Shape: observe the game's drawers, do not replace them

**Recommendation: the retail drawers keep running, unchanged, and the native renderer reads their
inputs at a handful of hook points. The OT they build is simply never walked.**

- The game's logic stays identical by construction. The drawers have side effects that game code
  reads:
  - `world_draw` calls `rand()` once per drawn frame (`world/world_draw_far.c:472`);
  - `vis_build_visible` fills `vis_lists`;
  - the drawers write counters back to `world_state`;
  - `model_draw_list` reads `drawn_frames`;
  - `world_draw_effects_placements` advances `placement_objects.frame`;
  - they leave the GTE's registers set, and later code may read them.

  Re-implementing all of that is exactly the whack-a-mole KF4 warned about. Letting the drawers
  run keeps every one of them, and the state comparison stays the gate.
- It costs almost nothing. The census shows at most a few thousand primitives a frame; the C GTE
  and the face writers run them in well under a millisecond on a desktop CPU. M2's last phase can
  measure whether skipping the face writers is worth it (verditeST found that blocked on proving
  no later reader of the scratchpad and GTE state; we would gate it the same way).
- It is not a hybrid. Nothing the oracle rasterises reaches the screen; the packets are just
  unread memory. When `port/gpu` is deleted, `DrawOTag` becomes a counter.

### 2.2 What the game hands the renderer

The renderer builds one **frame record** per game tick (20 Hz in play; menus and the front end
draw per vblank in their own loops). Each in-between picture re-draws that record, and the
previous tick's record, with interpolation. The record is plain data owned by the host. It is
never read by the game and never saved in a save state.

| record | taken at | holds |
|---|---|---|
| `RCamera` | `world_draw` entry (the eye is `viewer.position + bob_offset + eye_height_adjust`, read directly by the drawers; `world_state.camera_pos` is never read by them) | eye position, `viewer.rotation`, `view_matrix`, GeomScreen H and offset (300; 160,120 or 320,120 for the 640x240 pages), the frame's light record and depth-cue range, far colour, the tint mode (`MESH_MODE`, `MESH_TINT_LEVEL`) |
| `RBlock` (world) | `world_draw` exit, from `vis_records` / `vis_lists` | per visible block: mesh (`area_geometry[0]` part), quarter turn, cell origin (`cx<<12, (cy<<12)+((y_off-128)<<7), cz<<12`), band flags; the block's light matrix (`light[turn]`) |
| `RInstance` (models) | `model_draw` entry | owner identity (below), model slot, flags (blend, fog, subdivision), view kind (world, camera-space, billboard), clip/frame, light weight |
| `RPart` | entry of `mesh_draw_part`, `mesh_div_draw_part`, `mesh_draw_part_nccs` | the part's `MeshHeader` and face records, the vertex source (`sp->local_vertices`: the model's own, or the posed vertices `anim_pose` wrote), a snapshot of the GTE's rotation/translation, light, colour and back-colour registers (read from `port/gte`, no decomp edit), `sp->ot`/`near_z`/`far_z` (the OT key range), `sp->clut_base`, the face `mode` |
| `RItem2D` | the 2D helpers (section 2.6) | screen-space quad/triangle/sprite in the drawing environment's logical coordinates (320 or 640 wide), UVs, tpage, CLUT, colours, semi-transparency + ABR, raw/modulated, its OT slot and the order it was added in |
| `RVramOp` | LIBGPU (`LoadImage`, `MoveImage`, `ClearImage`, `StoreImage`) | the edit to the texture store, in order with the draws |
| `RFrameOp` | `gfx_begin_frame`, `gfx_store_screen`, `menu_draw_backdrop`, `PutDrawEnv` (`isbg`, clip), `PutDispEnv` (24-bit) | clear or keep, snapshot the picture, draw the snapshot, show a VRAM rect (movies) |

The parts carry **pre-projection geometry**: model-space vertices plus the GTE matrices the PS1
would have used. The GPU does the projection. This is what makes resolution, widescreen,
perspective-correct texturing, a depth buffer and interpolation all work without per-feature
patches.

- **Projection.** The PS1 projects with `x = OFX + H * X / Z` (H = 300). The vertex shader does the
  same in float with a widened horizontal range for widescreen. In PS1-look mode it snaps to the
  integer grid.
- **Faces** are re-read from the face records every tick rather than cached. They are small, and
  `model_offset_textures` (`model/mesh.c:38`) edits UVs and CLUTs in place, so a cache would need
  invalidating. Face fields (`model/mesh.h`):
  - FT3 0x14, FT4 0x1C, GT3 0x18, GT4 0x20 bytes;
  - `uv0_clut`, `uv1_tpage`, `depth_bias`, `code` (carries the semi bit), normal(s), vertex
    indices as byte offsets.
- **World meshes** use the same format. All 512 blocks of an area and the whole area mesh are
  resident in RAM.
- **Identity for interpolation.** The `pos` and `anim` arguments of `model_draw` point into the
  owner's record. Their address range gives the kind and slot:
  - creatures: `vis_table_a.entries`, 64;
  - objects: 240 `AreaObject`s;
  - ground items;
  - effects: `effects.slots`, 128;
  - placements: `pos = &f->position`;
  - the hands: slot 0/1 from `player_draw_equipment_model`.

  Shadows pass a stack copy of `pos`. They take the identity of the creature being drawn, which
  is known from the enclosing `world_draw_creatures` iteration (the instance hook records the
  last creature seen). A part's key is `(kind, slot, model, part or node index)`. No decomp edit
  is needed for any of this.

### 2.3 Where the hooks go

There are two mechanisms, and both keep the retail build byte-identical.

1. **Port-side observation, no decomp edit**, wherever the input is visible from outside:
   - LIBGPU (`port/sdk/gpu.c`): VRAM transfers, draw and display environments, `DrawPrim` for the
     front end.
   - The GTE register snapshot at part entry, read by host code from `port/gte`.
   - Reading `vis_records`, `vis_lists`, `viewer` and `world_state` from game globals.
2. **A one-line entry hook macro in the decomp** where the port must run at a precise point inside
   ST.EXE: `KF_PORT_HOOK(name, args...)`, in a header the port overrides (as with `KF_NULL_READ`
   and `KF_BUSY_WAIT`, `kf/lib/abi.h`).
   - Retail defines it as nothing, so there is no code change and the build stays byte-identical.
   - The port defines it as a call into `port/render`.
   - The hooks observe only: none returns early or changes an argument.
   - Proposed sites, about 25:
     - 3D, 6: `world_draw` (entry and exit), `model_draw`, the three part drawers,
       `player_draw_equipment_model`;
     - 2D, about 15: the helpers listed in section 2.6;
     - frame, about 6: `gfx_begin_frame`, `gfx_end_frame`/`gfx_draw_ot`, `gfx_store_screen`, the
       two backdrop drawers, `loading_screen_show`.
   - They land in the decomp as one PR per M2 phase, each reviewed for byte-identity with the
     decomp's normal checks.

Why not replace whole functions on the port side? A port-side replacement of `world_draw` would
have to be linked over the decomp's definition. Units are compiled as one translation unit each
(`gen/tu/<unit>.c`), so calls inside a unit bind directly and can be inlined. Renaming symbols
with objcopy does not reach them. A replacement would also have to reproduce every side effect
(section 2.1). The macro is smaller, explicit and cannot be missed by the linker.

### 2.4 GPU backend: OpenGL 3.3 core / OpenGL ES 3.0

**Decided: GL 3.3 core / GLES 3.0**, on the context M1 already creates
(`port/platform/platform_sdl.c`, `present_gl.c`). The team prefers GLES3. The renderer is written
behind a small backend interface, so a Vulkan backend can still be added later if a measured need
appears.

*Later:* a Vulkan 1.1 backend was added behind the same interface (`gpu = vulkan`, docs/VULKAN.md). It avoids the
costs listed below by staying small: no bindless, one queue, full barriers, pipelines made on first use. GL stays the
default.

**Granite/Vulkan, as KF4 and Eltale use, was considered** (the owner raised it). GL won for the
reasons below. In short, Vulkan's advantages pay off for a GS-packet-sized load, and Shadow Tower's
load is two orders of magnitude smaller. Meanwhile the integration cost KF4 paid would be paid in
full.

- **Load.** Thousands of triangles, a few dozen state changes and one 1 MiB texture is nothing for
  GL. Vulkan's wins (bindless, explicit sync, timestamps, multi-queue) mattered for KF4's GS
  stream and its hundreds of thousands of small draws. They do not matter here.
- **Platforms.** GL 3.3 runs everywhere the port runs:
  - Windows (ANGLE is not needed);
  - Linux Mesa on every iGPU, including old Intel HD and Raspberry Pi 5 class through GLES 3.0;
  - headless through SDL's offscreen driver, which the tests already use.
- **Cost of Vulkan, as KF4 experienced it:**
  - pipeline compile stalls (fixed with a shipped pipeline list, a warm-up screen and a disk cache);
  - patched Granite;
  - a bundled sync2 layer;
  - validation work;
  - NVIDIA vs AMD UV rounding;
  - lavapipe quirks and a device-lost bug.

  None of that buys anything at this load.
- **Team experience.** KF1's renderer is GLES 3.0 and M1's present path is GL. KF4's lessons that
  matter are about structure (records, identity, scheduling), and they carry over to any API.
- **What we take from GL 4.x where available, with GL 3.3 fallbacks:**
  - `ARB_clip_control` for reversed-Z float depth (fallback: a 24-bit depth buffer);
  - `ARB_buffer_storage` for persistent mapped streaming (fallback: orphaned `glBufferData`);
  - `KHR_debug` in debug builds.

Batching: one streamed vertex buffer per frame record. Draws are grouped by
(pipeline state, blend mode) in the order the depth rules allow (section 2.5). There is one VRAM
texture for all of them, so texture binds never split a batch. That means a few dozen draw calls
per picture, against KF1's one per triangle.

### 2.5 Depth and transparency

**Recommendation: a real depth buffer for opaque geometry. Semi-transparent faces are drawn after
it, sorted back to front by the game's own OT key, depth-tested, with no depth write. The PS1-look
mode switches back to pure OT order.**

- **Opaque world and model faces** (the census's GT4/GT3/FT4/FT3 without the semi bit) write and
  test a reversed-Z float depth buffer built from the camera-space z. This removes the OT's sort
  errors:
  - the map keys on the farthest corner (`z_max>>5 + depth_bias`);
  - models key on the mean (`>>7` for quads, `>>5)/3` for triangles);
  - effects are pulled 7 OT slots nearer, placements 20, shadows 4-5.

  Order within the opaque pass is free, and the batching sorts by state.
- **Semi-transparent faces** keep the PS1's order: bucket by the same OT key the game computed.
  Within a bucket, later-added faces are drawn first, as `addPrim`'s head insertion does on the
  PS1 (KF1's `compare_faces` tie rule). Then they are drawn over the opaque pass with depth test
  on and depth write off. That is what the PS1's picture means for glass, glows and the
  half-and-half shadows, and the depth test only removes what the PS1 got wrong (KF1's experience
  with its optional depth buffer).
- **The hands** (`ot2`, linked in at OT 0) are a separate layer: clear depth, draw them, then
  draw 2D.
- **2D** (all at OT 0) is drawn last, in the PS1's order (reverse insertion), carrying the
  DR_MODE ABR state the way the GPU does. `ui_fill_rect(..,1); ui_add_draw_mode(2,0,0)` means
  the DR_MODE added after the fill is drawn before it.

Semi-transparency modes map onto fixed-function blending, with the texel's bit 15 (STP) deciding
per fragment:

| PS1 mode | formula | GL |
|---|---|---|
| 0 | B/2 + F/2 | shader outputs alpha 0.5 where STP is set, 1 elsewhere; `SRC_ALPHA, ONE_MINUS_SRC_ALPHA` |
| 1 | B + F | alpha 0 where STP is set, 1 elsewhere; `ONE, ONE_MINUS_SRC_ALPHA` |
| 2 | B - F | two draws: non-STP texels opaque, then STP texels with `FUNC_REVERSE_SUBTRACT` (untextured faces need only the second) |
| 3 | B + F/4 | the shader scales F by 1/4 where STP is set; then as mode 1 |

Texel 0x0000 is discarded. Untextured semi faces take their ABR from the DR_MODE state.
`glCopyTexSubImage2D` read-backs are never needed (KF1 needed them for every blended triangle).

### 2.6 Textures: VRAM as a texture store, sampled through its CLUT

**Recommendation: keep LIBGPU's 1024x512 VRAM as the single texture store, mirrored to one
`R16UI` GPU texture by dirty rectangles once per picture. The fragment shader reads 4-bit, 8-bit
or 15-bit texels from it and looks up the CLUT at sample time.**

- Every VRAM trick in the inventory is then free and always right:
  - texanim scrolls and waves (`MoveImage` inside VRAM);
  - CLUT rotation (texanim type 49);
  - `map_fade_palette_row`'s blended CLUT rows;
  - the page and CLUT swaps in `area_load.c` and molten cavern;
  - the menu's composed icons and the per-screen glyph sheets;
  - `model_offset_textures`' moved UVs;
  - the asynchronous uploads from the CD callback (`cd/image_stream.c`).

  There is no cache to invalidate.
- `StoreImage` of texture areas keeps returning real data, which the game needs:
  - texanim's CLUT read (`gfx/texanim.c:75`);
  - the poisonous cavern's palette fade;
  - `equip_open.c`'s save and restore.
- Filtering is done in the shader on the indexed data: nearest by default; bilinear and a
  3-point "N64" filter as options. Each is four (or three) CLUT lookups. This is KF1's set,
  without decoding.
- A **decoded cache** (RGBA8 per tpage+CLUT, invalidated by rectangle overlap) is added only if it
  is needed. It would serve mipmaps and anisotropic filtering, or texture packs later (QoL, not
  M2). The store stays the source of truth.
- The frame-buffer band (x 0-639, y 0-479) is never written by native drawing. The 640x240 menu
  pages overwrite textures at x 320-639. Since nothing is drawn there, the textures survive, and
  the game reloads that band anyway (`player/player_update.c:321`).

### 2.7 2D, HUD, menus, fades, movies

- **Logical space.** 2D items are in the drawing environment's coordinates: 320x240, or 640x240 on
  the four high-resolution pages (`arrange_icons`, `arrange_list`, `creature_book`, `equip_info`
  call `gfx_setup_640x240`). They are scaled to the output by a single transform.
  - Pixel-exact layouts need care: windows of adjacent 16x16 tiles, flips with `u-1/v-1`, the
    1-pixel arrow shadow, 1-pixel outline bars. Positions snap to the scaled pixel grid, and UVs
    are inset half a texel with nearest sampling, so tiles do not seam at 4K.
  - Glyphs stay sampled from VRAM. They are 12x12 or 12x10 cells, nearest or a sharp bilinear.
- **HUD in widescreen.** `hud_sprites` (46 records, `core/main.c:254`) get an anchor (left,
  centre or right), from a port-side table keyed by record index. The HUD then sits at the edges
  of a 16:9 picture, not inside a 4:3 box. Menus stay 4:3, centred, over the widescreen saved
  screen.
- **Fades** are full-screen quads drawn with the blend modes above, at the output resolution.
  Fades and tints under the HUD are drawn in place, as KF4's scene renderer does.
- **Saved screen.** `gfx_store_screen` snapshots the last native picture into a render target, at
  full resolution. `menu_draw_backdrop` and `menu_equip_draw_backdrop` draw it as a full-screen
  item. The RAM copy the game asked for is still written from VRAM, so the game's memory matches
  retail: the frame-buffer band holds whatever uploads left there, and nothing reads those pixels
  but the backdrop's `LoadImage`.
- **"Keep the previous picture"** (`isbg=0` with no clear: the loading-screen darken,
  `fade_screen_to_black`, `loading_screen_step`) is a frame op that loads the previous target
  instead of clearing it. KF1 has the same thing as `FrameClear::Retain`. The post-menu frame
  (`player_update.c:354`, clip 0x0) re-presents the last picture.
- **Images placed in the frame buffer** (LOAD02.TIM, movie frames, the front end's `MoveImage`
  of a picture into the draw buffer) become a "VRAM rect to screen" item. It draws that VRAM
  rectangle, 15-bit or 24-bit, scaled to the picture. This is the one place the renderer shows
  VRAM content directly. It is an image blit of uploaded pixels, not GPU emulation.
  - The 24-bit movies are decoded from the store as RGB888 (the display's `w*2/3` rule).
  - Movies get a filter option (bilinear default; nearest in PS1 look).
- **Front-end programs** draw through `DrawPrim` (15 sites). LIBGPU turns each into a 2D item
  directly. These are screen-space primitives with no OT, so the translation is 1:1 and needs no
  ordering logic.
- **The on-screen line** (`port/platform/osd.c`, 5x7 font into the 320x240 buffer today) moves to
  an overlay pass at window resolution.

### 2.8 Threading and pacing

The game runs on its fiber and stops at every vblank (`port_vblank`). The host's stack then shows
the picture and paces to 59.826 Hz (docs/SAVE_STATES.md, `platform_sdl.c:pace`).

M2 keeps the game's clock exactly as it is: the vblanks and the SPU's samples per vblank. It
changes only presentation:

- after each tick's `world_render_frame` completes, the frame record is closed;
- the record is stamped with the real time of its tick;
- while the host waits for the next vblanks, it draws in-between pictures at the display's rate
  (vsync, or a cap). The interpolation factor comes from real time and the two records' own
  timestamps, never from an assumed 20 Hz (section 3.2).

This is KF1's `smooth_present` placement, inside the wait. Rendering stays on the main thread at
first, because GL contexts are single-threaded and the load is light. If profiling shows the
GL submit competing with the game, it can move to a render thread with the frame record as the
hand-off, the shape KF4 ended with.

---

## 3. Features and how each falls out

| feature | how | default |
|---|---|---|
| internal resolution | the whole picture renders at the window size, or at N x 240 (integer scale, KF1's "native" mode) for a sharper PS1 look | window resolution |
| supersampling | render at k x the output, then a box/Lanczos downsample | off; 2x offered |
| MSAA | GL multisample render target (2/4/8x), resolved before 2D. Cheap at this load; KF1 has none, KF4 added it | 4x |
| FXAA/SMAA | post pass on the 3D layer only | off (MSAA covers it) |
| perspective-correct texturing | free: the GPU interpolates with w. **RCpoly subdivision is not reproduced**: the native path draws the face once. `mesh_div` still runs (retail logic, packets unread) | on |
| near-plane clipping | the GPU clips at a near plane of 16 units. Faces crossing the eye plane are drawn clipped, not dropped (the PS1 drops faces with max z < 128 and those the RCpoly screen clip saturates) | on |
| widescreen | Hor+: H stays 300 vertically, x is widened. Culling: the native pass ignores the yaw wedge (`vis_build_planes`) and range-cuts by its own frustum over the PVS. Effects and placements are culled by `view.c:view_point_in_near_cone` (24576 units, the same wedge), and that decision is game state: at 16:9 the wedge (45 degrees half-angle, apex about 6144 behind) still covers a 35-degree half-view, but wider FOVs and turning between ticks pop at the edges. M2 lists that as a known edge (section 6) | 16:9 if the window is wider than 4:3 |
| draw distance | an option that scales the fog's far term and the range cut together (below) | **retail**: the fog and range culling are part of the game's atmosphere |
| high frame rate | interpolation over the game's ticks, at their real timestamps (below) | on, display rate |
| texture filtering | nearest / bilinear / 3-point, all in the indexed-texture shader | **bilinear for 3D, nearest for 2D**, each with a setting (decided; to be confirmed on M2d captures) |
| colour depth | 8-bit per channel targets, no 15-bit truncation, no dither | modern |
| PS1 look (one switch) | 1x (320x240 integer), integer-snapped vertices (the "wobble"), affine texturing with retail's subdivision, OT order with no depth buffer, 15-bit colour with the 4x4 dither on Gouraud and texture-blended faces, nearest filtering, retail fog per face/corner, 20 fps (no interpolation), 4:3 | off |

### 3.1 Draw distance

What limits the view today:

- **The fog.** Depth cue runs from `depth_cue_near` to `depth_cue_far` to a nearly black far
  colour: (5,5,5), or (6,4,2) / (2,6,6) with the tints (`world/world_draw_far.c:484-488`). The ranges
  come from the area's light records, blended over 64 frames (`world/lighting.c`).
- **The range cut.** Blocks beyond `depth_cue_far + 4096` are dropped (`vis_cull_by_range`,
  tested at the block corner). The map key also caps at z = 131072 (`z_ot >= 4096`).
- **The PVS** (`vis_source_masks`): only blocks visible from the viewer's source cells are drawn.

**Decided: the default is the original look.** The fog, the depth cue and the range culling are
part of the game's atmosphere, so they stay retail by default. A setting lets the player extend
the draw distance and the fog together.

Every area's 512 blocks are in RAM, so there is geometry to draw beyond the PS1's range. The
option scales the fog's far term and the range cut together, as KF4's `DrawDistance_ScaleFog`
did: fog is what ends the view. Two measurements are done in M2e before the option ships:

1. Does the PVS include the far blocks? If it does not, a longer draw distance needs either all
   blocks within range (the depth buffer handles occlusion, and 512 blocks are cheap) or a looser
   source set.
2. How visible is the pop-in? Creatures cap at 12 visible, objects at 96, and the effect cone is
   24576 units. Those lists are game logic, so **creatures, objects and effects still appear at
   retail distances** even with an extended map draw distance (decided). Revisit if the pop-in
   looks jarring in M2e's captures.

### 3.2 High frame rate: interpolation over the game's ticks

**The game's tick rate.** On the PS1 the game aims for 20 Hz: `gfx_flip` waits with `VSync(3)`
(`gfx/display.c:157`). When a frame takes too long it slows to 15 or 12 Hz. The per-frame logic is
fixed: `world_state.frame_rate` is only measured, never used to scale movement, so the whole game
slows down. The port always runs a steady 20 Hz, because its frames never miss.

**The renderer is tick-rate-agnostic (owner requirement).**
- Each per-tick frame record carries the real time of its tick: the host time of the vblank that
  closed it.
- Interpolation uses the actual interval between the two records it blends, never a hard-coded
  1/20 s.
- Snap rules and pacing work on those timestamps too.

So a later option to run the game's logic at another rate (30 or 60 Hz, a separate gameplay
project that scales the per-tick constants) needs no renderer change. It also handles uneven
ticks (loading hitches, the front end's per-vblank loops) without special cases.

- **What is interpolated.** Everything that moves between two tick records, matched by identity:
  - **Camera:** eye position lerp, `viewer.rotation` angle-wrapped lerp. Snap on a jump of more
    than 4000 units, more than a quarter turn, or a warp, area change or load (KF1's thresholds).
  - **Model parts:** the part's model-to-camera transform is converted to world space with the
    tick's camera (KF1's `V^T * c + P` step), then paired by `(kind, slot, model, part/node)`.
    Rigid parts interpolate the matrix (translation lerp, rotation slerp). Vertex-animated parts
    with the same vertex count lerp the posed vertices.
    - This interpolates limb animation too, which KF1 left at 20 Hz.
    - It also smooths `anim_set_pose`'s stepped skeletal poses, which verditeST's SMOOTHING.md
      misses.
    - A pair is dropped (snapped) if it moved more than 3000 units: a new occupant of the slot,
      or a warp.
  - **The hands:** camera-space; they interpolate in camera space by slot.
  - **Effects and placements:** by slot, translation and rotation.
  - **Not interpolated:**
    - texture animation, the lighting blend, flicker, the HUD blink and damage numbers stay on
      the tick, as on the PS1;
    - 2D is drawn from the newest tick.
- **What it costs.** Up to one tick of latency on the picture (50 ms at 20 Hz). The picture shows
  between the last two ticks, as KF1 and KF4 do. **Decided:** this is accepted for now. Camera
  extrapolation is offered as an option in M2h, and this is revisited if it feels bad.
- **What it must not touch.** The renderer reads copies made at the hooks. It never writes game
  memory, never calls game code, and is not in a save state: after a load the first picture
  snaps. The state comparison runs with the hooks compiled in and must keep matching on every
  schedule (section 4). Frame-rate-coupled game behaviour stays coupled to the tick, because the
  game still draws once per tick:
  - `model_draw_list`'s `drawn_frames` modulo;
  - `placement_objects.frame++`;
  - texanim;
  - the lighting blend.
- **Loops of their own** (picking an item up, menu pages, cutscene loops in the overlays through
  `world_run_frame`) call `world_render_frame` themselves. Each call closes a record, so they
  interpolate like play.

### 3.3 PS1 quirks fixed by default (modern-default rule)

Each fix has a switch back, and all of them are under the single PS1-look switch.

- affine texture warping, and retail's area-based subdivision that half-fixes it;
- vertex snapping to integer pixels (wobble);
- near-plane holes: faces with max z < 128 dropped, faces crossing the eye plane dropped by the
  RCpoly screen clip;
- OT sort errors between opaque faces (max-z map key, mean-z model key, the -7/-20 effect and
  placement pulls);
- band popping: blocks and models switch shading path (fog on/off, subdivision on/off) at
  `depth_cue_near - 1024` and at 4096 units;
- per-face model fog (one `IR0` per face, GT4's corner-0 bias) becomes per-pixel fog with the same
  curve;
- depth-cue banding (a 12-bit linear `p`), plus the far-vertex wrap: the 4065 cap is applied only
  on the RTPS remainder path (`world/world_draw_near.c:176`, `world_project_parts`), so very distant RTPT corners can wrap to
  no fog;
- 15-bit colour, dithering, 5-bit blend saturation;
- the 16-bit translation halving for distant blocks (`world_transform_parts`): it costs up to
  2^n units, and shows as cracks;
Kept as retail, by decision: `sp->clut_base` is added only on subdivided (near) model faces
(`mesh_div.c:90,237,381,538`). The owner believes this is common to all King's Field games, so it
is intended engine behaviour, not a bug. It is re-evaluated on M2d's captures, once affine wobble
is gone.

Game-breaking retail bugs, if found, are fixed always-on (the KF4 policy). Gameplay quirks stay.

---

## 4. Verification

- **The oracle stays as the reference** until the end of M2. It is the comparison target, never
  a fallback.
  - `--renderer oracle|native` selects what is shown.
  - The oracle stays the default until the native renderer covers every path. Native mode never
    walks the OT: a path that is not native yet is simply missing, and the census names it.
- **Census gate.** In native mode the census counts primitives built by sites the native renderer
  does not cover yet. Each phase removes its paths from that list. `port/gpu` is deleted when the
  list is empty on every schedule, including the front end and `s_end`.
- **Per-path picture comparison against the oracle**, at 1x in PS1-look mode, on the same
  deterministic schedule:
  - The census tool's chains say which sites each frame used. A `--draw-only world|model|2D|...`
    filter in both renderers makes per-path frames comparable.
  - The comparison is tolerance-based, not bit-exact. Native projection is float and native
    blending is 8-bit. Rule of thumb: coverage agrees except along edges (at most 1-pixel
    differences); colours within one 5-bit step on 97%+ of pixels; a heat-map PNG for every
    frame over the limit.
  - Bit-exactness was the oracle's job, against retail.
  - Comparison tooling extends `tools/frame-compare`.
- **The state comparison must keep matching** on all 13 schedules with the hooks compiled in and
  `--renderer native`. The renderer must not change game logic; this is the hard gate on every
  M2 PR.
- **The owner's eye.** Each phase ends with captures from the same spots in both renderers, and
  the owner signs off on the look. A short list of "look spots" (areas, menus, effects) is agreed
  in M2b and kept as save states (F5 files plus `--load-state` for headless captures).
- **Interpolation checks** (M2h), modelled on KF1's measurements:
  - the per-picture centroid of tagged parts: no backwards steps, no jumps above a threshold;
  - the share of presented pictures that show no motion while the camera turns;
  - a deterministic headless run with a fixed fake display rate (e.g. 240 Hz) so one-picture
    glitches reproduce.
- **Performance targets:**
  - The owner's RTX 5080: 4K, 4x MSAA, 240+ fps presented, with frame time stable to 1 ms.
  - Floor: 1080p at 60 fps on a 2017-class Intel iGPU (UHD 620) under Mesa or Windows, with MSAA
    off.
  - CPU for the renderer under 1 ms per picture on the owner's machine.
  - GPU timer queries (`GL_TIME_ELAPSED`, where available) feed a per-pass timing line in debug
    builds.

---

## 5. Phases

Each phase is small and mergeable. Each ends with a gate, and the state comparison matching on
every schedule is part of every gate.

| phase | scope | gate |
|---|---|---|
| **M2a** (this PR) | the draw census and this plan | owner and team review (decided, section 6) |
| **M2b** render core | `port/render/`: frame record types, GL 3.3/GLES3 backend behind a small interface, VRAM store mirrored to an `R16UI` texture, the indexed-texture shader, the depth/blend rules, presentation at window resolution, `--renderer native` (opt-in), native `--dump-frames`. No game hooks yet: native mode shows black plus the OSD | builds and tests pass on Windows and Linux (clang, gcc); state comparison unchanged; a synthetic-records unit test renders known quads against reference PNGs |
| **M2c** world | decomp PR: `KF_PORT_HOOK` macro plus the `world_draw` hooks. Port: `RCamera`/`RBlock`, block meshes from the face records, lighting (NCCS per face) and depth cue in the shader (per-face/corner in PS1 look, per-pixel modern), own frustum culling over the PVS | census: the four world sites gone in native mode; per-path comparison (world only, PS1 look 1x) within tolerance on s_idle, s_walk, s_area, s_area5; owner sign-off on world look spots |
| **M2d** models | hooks: `model_draw`, the three part drawers, `player_draw_equipment_model`. Port: `RInstance`/`RPart`, GTE snapshot, identity by address range, shadows, effects and placements, the hands layer, semi-transparent sort | census: every model and effect site gone; comparison within tolerance on s_combat, s_items, s_area5; owner sign-off |
| **M2e** 2D, frame ops and draw distance | hooks on the 2D helpers and frame functions; DR_MODE state; saved screen; retain; 640x240 pages; HUD anchors; the draw-distance measurements (section 3.1) and option | census: every 2D site gone; s_menus, s_equip_info, s_card, s_death within tolerance; owner sign-off on menus |
| **M2f** front end and movies | `DrawPrim` items, VRAM-rect-to-screen (15/24-bit), END's staff roll over STAFF.STR, DEMO's CPU blend (already in VRAM), the boot logo | census: zero sites on every schedule including s_main, s_walk, s_soak and s_end. **This is the deletion gate** |
| **M2g** picture features | supersampling, MSAA, widescreen (Hor+, HUD anchors, culling), filtering, the PS1-look switch, settings plumbing (command line plus a config file; the in-game menu is QoL, later) | owner playtest on the 5080; floor check on an iGPU (Linux) |
| **M2h** high frame rate | per-tick records with real tick timestamps, pairing, interpolation by actual tick intervals, pacing inside the host wait, snap rules, late-picture drop, the camera-extrapolation option; a test that feeds records at uneven intervals (and at 30/60 Hz) | interpolation checks (section 4); state comparison and save-state tests unchanged; owner playtest |
| **M2i** delete the oracle | flip the default to native (done 2026-12-06, ahead of the rest: the oracle stays selectable with `--renderer oracle` for the tests and comparisons), delete `port/gpu` (its README lists the steps), turn `DrawOTag` into a counter, retire or repoint `tools/frame-compare`, update ARCHITECTURE.md | census reports zero; all tests pass; the owner plays a session on native only |

M2g and M2h can overlap M2e/M2f once M2d is in, since they do not depend on 2D. Skipping the
retail face writers (section 2.1) is not in M2. It is measured after M2i, if ever.

### The first three PRs

1. **"M2: native renderer plan (design for review)"**: this PR.
   - `docs/M2_RENDERER_PLAN.md`.
   - The census: `port/platform/draw_census.c`, `game/st_draw_census_cursor.c`,
     `port/include/port/draw_census.h`, hooks in `port/gpu/gp0.c`, `port/sdk/gpu.c`,
     `port/sdk/timing.c` and LIBGPU.H's `addPrim` (comparison build only), `tools/draw-census/`.
   - No behaviour change in a normal build.
2. **"M2b: render core (port/render, GL backend, VRAM texture store)"**:
   - `port/render/render.h` (records), `render_gl.c` (backend), `vram_store.c` (LIBGPU's VRAM moved
     out of `port/gpu` so it outlives the oracle), `shaders/` (indexed sampling, blend modes,
     depth);
   - `--renderer native|oracle` in `port/platform`;
   - a records-to-PNG test.
   - No decomp change.
3. **"M2c: native world"**, in two parts:
   - decomp: `KF_PORT_HOOK` (retail: empty) and its 2 sites in `world/world_draw_far.c`, checked
     byte-identical;
   - port: the world records, block meshes, lighting/fog shader, frustum culling, the per-path
     comparison script, and the census's "covered sites" list.

---

## 6. Decisions and remaining risks

The owner decided the open questions on PR #14, with Fatalis's input:

1. **Backend: GL 3.3 core / GLES 3.0. Decided.** The team prefers GLES3. Granite/Vulkan (KF4,
   Eltale) was considered at the owner's suggestion and lost on cost against this load
   (section 2.4). The thin backend interface stays, so Vulkan remains possible.
2. **Interpolation latency** (up to one tick). **Accepted for now.** Camera extrapolation is an M2h
   option; revisit if it feels bad.
3. **Draw distance.** **The default is the original look**: the fog, the depth cue and the range
   culling stay retail, as part of the game's atmosphere. A setting extends the draw distance and
   the fog. Creatures, objects and effects still appear at retail distances, because that is game
   logic, even with the map extended. Revisit if the pop-in looks jarring (section 3.1).
4. **Texture filtering.** **Bilinear for 3D, nearest for 2D** by default, each with a setting.
   To be confirmed on M2d's captures.
5. **`clut_base` only on near, subdivided faces.** **Keep retail behaviour.** The owner believes it
   is common to all King's Field games, so it is intended engine behaviour. Re-evaluate on M2d's
   captures once affine wobble is gone.
6. **New requirement: tick-rate-agnostic renderer.**
   - Each frame record carries its real tick timestamp.
   - Interpolation uses actual tick times, never a hard-coded 1/20 s.
   - So a future option to run the logic at 30 or 60 Hz (a separate gameplay project) needs no
     renderer change (section 3.2).

Still open, for the team:

7. **The decomp hook macro (Voicedrew, Fatalis).** About 25 one-line `KF_PORT_HOOK` sites in
   ST.EXE sources, empty in retail and so byte-identical. *Recommend accepting it, as
   `KF_NULL_READ` and `KF_BUSY_WAIT` were, with one decomp PR per phase.*

Risks noted, with no decision needed now:

8. **Observe, not replace.** Retail drawers keep running and their packets go unread. This costs a
   little CPU but makes logic divergence impossible. Skipping them is measured only after M2i.
9. **Widescreen edge pop-in for effects and placements.** Their cone (`view.c`) is game state. It
   covers the view at 16:9. At 21:9, or while turning between ticks, effects at the edge appear
   late. Widening it on the port side would change which effects advance
   (`placement_objects.frame`), so that is out of scope.
10. **Saved-screen memory.** The game's `StoreImage` of the frame buffer will read the VRAM store,
    not the picture. Nothing but the backdrop reads it, and the state comparison does not watch the
    packet buffers. No 1x read-back unless a reader turns up.
11. **Frame-rate-coupled behaviour stays on the tick.** Texanim, the lighting blend and the
    `drawn_frames` modulo nodes step once per tick, so they look the same as retail at 240 fps.
    They would follow a faster logic rate automatically, because they are per-tick game code.

---

## Appendix A: full census tables

Generated by `tools/draw-census/census.py` from the runs above (main 750ecf2 plus this PR).

### Draw sites (all schedules)

| class | context | how | site | primitives | most in one walk | kinds | schedules |
|---|---|---|---|---:|---:|---|---:|
| world | map blocks | P | `world_draw_ft4_near` | 1566536 | 445 | GT4 1566536 | 13 |
| world | map blocks | P | `world_draw_ft3_near` | 230381 | 188 | GT3 230381 | 13 |
| world | map blocks | P | `world_draw_ft4_far` | 156595 | 150 | FT4 156595 | 13 |
| world | map blocks | P | `world_draw_ft3_far` | 19613 | 36 | FT3 19613 | 4 |
| model | creatures and their shadows | P | `mesh_draw_ft4` | 333303 | 83 | FT4 293811, FT4 semi 39492 | 13 |
| model | creatures and their shadows | P | `mesh_draw_gt3_nccs` | 174560 | 528 | GT3 137466, GT3 semi 37094 | 5 |
| model | creatures and their shadows | P | `mesh_div_draw_gt3` | 148539 | 387 | GT3 89596, GT3 semi 58943 | 5 |
| model | creatures and their shadows | P | `mesh_draw_gt3` | 107051 | 399 | GT3 74073, GT3 semi 32978 | 13 |
| model | area objects | P | `mesh_draw_gt3` | 91248 | 305 | GT3 91248 | 4 |
| model | creatures and their shadows | P | `mesh_draw_ft4_nccs` | 70353 | 83 | FT4 69733, FT4 semi 620 | 5 |
| model | area objects | P | `mesh_draw_ft4_nccs` | 50230 | 116 | FT4 45561, FT4 semi 4669 | 6 |
| model | creatures and their shadows | P | `mesh_draw_ft3` | 37710 | 10 | FT3 33185, FT3 semi 4525 | 13 |
| model | ground items | P | `mesh_draw_gt4_nccs` | 26367 | 90 | GT4 semi 21272, GT4 5095 | 3 |
| model | ground items | P | `mesh_draw_gt3_nccs` | 25644 | 112 | GT3 17834, GT3 semi 7810 | 3 |
| model | creatures and their shadows | P | `mesh_div_draw_ft4` | 21850 | 171 | FT4 21850 | 4 |
| model | area objects | P | `mesh_draw_gt3_nccs` | 16992 | 114 | GT3 16992 | 2 |
| model | area objects | P | `mesh_draw_ft4` | 15478 | 40 | FT4 13722, FT4 semi 1756 | 6 |
| model | area objects | P | `mesh_div_draw_gt3` | 11128 | 262 | GT3 11128 | 1 |
| model | ground items | P | `mesh_draw_gt4` | 9684 | 60 | GT4 semi 9442, GT4 242 | 4 |
| model | area objects | P | `mesh_draw_gt4` | 9428 | 142 | GT4 9428 | 1 |
| model | creatures and their shadows | P | `mesh_draw_ft3_nccs` | 9024 | 10 | FT3 8994, FT3 semi 30 | 5 |
| model | area objects | P | `mesh_draw_ft3` | 6682 | 104 | FT3 6682 | 3 |
| model | hands (first-person weapon/shield) | P | `mesh_draw_gt3` | 6354 | 79 | GT3 6354 | 3 |
| model | ground items | P | `mesh_draw_gt3` | 6297 | 94 | GT3 5099, GT3 semi 1198 | 4 |
| model | creatures and their shadows | P | `mesh_draw_gt4_nccs` | 6155 | 8 | GT4 6131, GT4 semi 24 | 5 |
| model | area objects | P | `mesh_div_draw_gt4` | 5919 | 118 | GT4 5919 | 1 |
| model | area objects | P | `mesh_div_draw_ft4` | 3849 | 91 | FT4 3849 | 4 |
| model | hands (first-person weapon/shield) | P | `mesh_draw_gt4` | 3672 | 48 | GT4 3672 | 3 |
| model | creatures and their shadows | P | `mesh_div_draw_ft3` | 2654 | 10 | FT3 2654 | 4 |
| model | creatures and their shadows | P | `mesh_div_draw_gt4` | 2183 | 10 | GT4 2183 | 4 |
| model | creatures and their shadows | P | `mesh_draw_gt4` | 1874 | 9 | GT4 1166, GT4 semi 708 | 9 |
| model | area objects | P | `mesh_draw_ft3_nccs` | 1190 | 34 | FT3 1190 | 2 |
| model | hands (first-person weapon/shield) | P | `mesh_draw_ft4` | 522 | 6 | FT4 522 | 3 |
| model | hands (first-person weapon/shield) | P | `mesh_draw_ft3` | 162 | 2 | FT3 162 | 3 |
| model | area objects | P | `mesh_div_draw_ft3` | 16 | 1 | FT3 16 | 1 |
| effect | effects and placements | P | `mesh_draw_ft4_nccs` | 824 | 4 | FT4 semi 824 | 3 |
| 2D | game/ui/text.c | P | `ui_draw_glyph` | 1188915 | 200 | FT4 semi 1188915 | 9 |
| 2D | game/ui/ui_draw.c | P | `ui_draw_image` | 526659 | 234 | FT4 semi 460381, FT4 66278 | 9 |
| 2D | game/ui/hud.c | P | `hud_draw_sprite` | 149650 | 13 | DR_TPAGE/DR_MODE 74825, SPRT semi 74825 | 13 |
| 2D | game/ui/hud.c | P | `hud_draw_rect` | 36956 | 2 | F4 semi 18478, DR_TPAGE/DR_MODE 18478 | 13 |
| 2D | game/ui/ui_draw.c | P | `ui_add_draw_mode` | 30843 | 4 | DR_TPAGE/DR_MODE 30843 | 9 |
| 2D | game/ui/ui_draw.c | P | `ui_fill_rect` | 23659 | 4 | F4 semi 23639, F4 20 | 9 |
| 2D | game/menu/equip_info_draw.c | P | `ui_draw_cell_grid` | 18875 | 125 | FT4 semi 18875 | 2 |
| 2D | game/ui/hud.c | P | `hud_draw_sprite_scaled` | 18478 | 2 | FT4 18478 | 13 |
| 2D | game/ui/ui_draw.c | P | `ui_draw_arrow` | 17918 | 4 | F3 semi 17918 | 4 |
| 2D | game/ui/ui_draw.c | P | `ui_draw_rect_outline` | 14108 | 8 | F4 semi 14108 | 9 |
| 2D | game/ui/ui_draw.c | P | `ui_draw_gouraud_quad` | 10096 | 8 | G4 semi 10096 | 5 |
| 2D | fade/quad | P | `quad_add_at_depth` | 1502 | 1 | FT4 semi 1502 | 9 |
| 2D | game/ui/loading_screen.c | L | `loading_screen_show` | 397 | 1 | DR_TPAGE/DR_MODE 397 | 13 |
| 2D | game/menu/equip_info.c | L | `fade_screen_to_black` | 32 | 1 | DR_TPAGE/DR_MODE 32 | 2 |
| front end | front-end program | D | `DrawPrim of a stack/RAM primitive` | 20389 | 3854 | FT4 semi 11656, FT4 3269, F4 semi 2732, DR_TPAGE/DR_MODE 2732 | 5 |
| front end | END.EXE | D | `DrawPrim of prg_end_staff_poly_left` | 1068 | 1068 | FT4 1068 | 1 |
| front end | END.EXE | D | `DrawPrim of prg_end_staff_poly_right` | 1068 | 1068 | FT4 1068 | 1 |
| static | - | S | `main RAM / stack` | 429 | 1 | F4 semi 429 | 13 |

### VRAM transfers (all schedules)

| call | game function | calls | pixels | schedules |
|---|---|---:|---:|---:|
| ClearImage | `menu_game_over_draw` | 649 | 49843200 | 5 |
| ClearImage | `equip_load_item_slot_pictures` | 135 | 77760 | 13 |
| ClearImage | `menu_arrange_icons_run` | 40 | 62720 | 1 |
| ClearImage | `(no game function: front end)` | 28 | 13504512 | 5 |
| ClearImage | `loading_screen_show` | 22 | 3379200 | 13 |
| ClearImage | `clear_vram` | 5 | 1536000 | 2 |
| ClearImage | `menu_equip_info_run` | 2 | 196608 | 2 |
| ClearImage2 | `(no game function: front end)` | 6 | 3145728 | 3 |
| LoadImage | `(no game function: front end)` | 89997 | 457507420 | 5 |
| LoadImage | `menu_draw_backdrop` | 1540 | 118272000 | 5 |
| LoadImage | `image_stream_update` | 1289 | 4297632 | 13 |
| LoadImage | `tim_load_images_at` | 521 | 3313788 | 13 |
| LoadImage | `menu_equip_draw_backdrop` | 498 | 38246400 | 3 |
| LoadImage | `tim_load_images` | 22 | 844800 | 13 |
| LoadImage | `menu_equip_restore_vram` | 6 | 98304 | 3 |
| LoadImage | `menu_use_item_run` | 1 | 576 | 1 |
| MoveImage | `(no game function: front end)` | 6414 | 441477120 | 4 |
| MoveImage | `loading_screen_show` | 22 | 1689600 | 13 |
| MoveImage | `player_update` | 12 | 921600 | 4 |
| StoreImage | `gfx_store_screen` | 13 | 998400 | 5 |
| StoreImage | `menu_equip_save_vram` | 6 | 98304 | 3 |
