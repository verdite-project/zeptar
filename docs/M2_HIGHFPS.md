# M2h: high frame rate

The game runs at 20 Hz (VSync(3)) and stays there. M2h draws pictures between its ticks: the native
renderer presents once per display refresh (vsync), per frame-cap period, or as fast as it draws, and
each picture is the latest tick's record with the camera and the models moved back toward the previous
tick's by how far the picture's time is between the two ticks' timestamps. The picture is one tick
behind the game (accepted, plan section 6.2); a camera-extrapolation option takes that latency off the
turns. The game, its timing and its state are untouched: every state comparison matches with it on.

The plan is [M2_RENDERER_PLAN.md](M2_RENDERER_PLAN.md) (sections 3, 4 and 6), the core
[M2_CORE.md](M2_CORE.md). M2h needed no decomp change: the hooks are M2d's (decomp submodule at
`35e9bce2`, `acranon/port-hooks-models`).

## 1. Files

| File | What |
| --- | --- |
| `port/render/render_interp.c` | The camera of a record (`render_camera_of`), the snap rules and the picture's camera (`render_interp_setup`, `render_camera_lerp`), pose lerp and slerp (`render_pose_lerp`), world <-> camera space (`render_pose_to_world/to_camera`), quaternions |
| `port/render/render.h` | `RCamera`, `RPose`, `RInterp`, the snap thresholds (`R_SNAP_*`, `R_TICK_GAP_NS`), `RDrawCtx.ip`, the new settings |
| `port/render/render_frame.c` | Pairing by identity with repeats (`render_find_pair_nth`, `render_chunk_rank`: the n-th chunk of an identity pairs with the previous record's n-th) |
| `port/render/render_model.c` | Per-part interpolation (`part_prev`, `part_interp`, `render_model_pose`), vertex lerp when the vertex counts match |
| `port/render/render_world.c` | The world drawn through the interpolated camera; the extra blocks chosen from it (`select_blocks`, `block_in_view`) |
| `port/render/render_2d.c` | The HUD gauges between the ticks (`emit_2d`, `lerp_gauge`) |
| `port/render/render.c` | Settings and options, the per-picture factor and `RInterp` (`draw_prims`), `--picture-log`, `--dump-pictures`, the exit count |
| `port/platform/platform_sdl.c` | The display loop (`display_loop`), `--display-hz` (headless simulated display), `--realtime`, vsync, the frame cap, `--frame-log` |
| `port/render/tests/test_interp.inc` | The synthetic test (in `st_render_test`): records at 20/30/60 Hz and at uneven intervals, the snap rules |
| `tools/highfps/judder.py`, `tools/highfps/timing.py` | The judder/snap measurements and the frame pacing of a picture log |

## 2. How an in-between picture is made

1. **Records and timestamps.** Each closed record (one game tick) is stamped at the vblank that closed
   it: with a window (or `--realtime`) the time that vblank was due on the pacing clock (so a slice's
   own running time does not shake the interpolation); headless the simulated vblank time (runs repeat
   exactly). `render_tick_factor` gives `t = (now - latest) / (latest - previous)`, clamped to 0..1;
   a gap over `R_TICK_GAP_NS` (250 ms: a load, a hitch, a pause) gives 1 (the latest tick as it is).
   Nothing assumes 20 Hz: the factor is from the actual interval.
2. **The camera** (`render_interp_setup`): the world chunk's eye, view rotation and translation of both
   records (`render_camera_of`). The picture's camera lerps the eye and slerps the rotation by `tcam`
   (= `t`, or `1 + t` with the extrapolation option). The world's quarter-turn matrices are rebuilt
   from the interpolated rotation. At `t` = 1 the camera is the latest record's exactly
   (`exact`): the world then takes retail's integer path, so a picture at a tick is bit-identical to
   M2g's (the test checks it).
3. **The world** (`render_world.c`) is the latest record's blocks drawn through the picture's camera.
   The extra blocks (draw distance, widescreen) are chosen per picture from the interpolated camera, out
   of the latest and the previous record's blocks, so blocks do not pop at the edges while turning.
4. **Models** (`render_model.c`): each part is paired with the previous record's same part (same model
   identity by rank, same camera, layer and part index), taken to world space with its own tick's camera
   (`render_pose_to_world`), its translation lerped and its rotation slerped (scale split off by columns;
   elementwise if it is not a rotation), then brought back through the picture's camera. The hands
   (camera-space layer) lerp in camera space. Vertices lerp when the counts match (animated meshes).
   Camera-space effect sprites (`m->camera`) are drawn as they are.
5. **2D** is the latest record's (the HUD, menus, fades, tints change per tick), except the HUD's weapon and
   magic gauges (`hud_gauges` in `render_2d.c`): the walk tags each primitive that draws a HUD record with the
   record's index (`R2DItem.hud`), and a gauge's corners' x lerp by `t` from the previous record's same gauge
   to the latest's, so the bars fill and drain smoothly instead of in 20 Hz steps. A gauge with no partner in
   the previous record (it just appeared) is drawn as it is.
6. **The display loop** (`display_loop`, with a window): while the host waits for the next simulated
   vblank it presents at each display refresh (vsync on), or each `frame_cap` period, or as fast as it
   draws; each picture's time is when it starts, and `render_finish` waits for the GPU (and the swap)
   before the next. The first picture of a vblank is always drawn, and a later one whenever it can
   **start** before the next vblank is due, even if it ends after it: the game's vblank then runs up to
   one picture late (with vsync less than a refresh; its records keep the due time and the pacing clock
   is absolute, so nothing drifts), and every refresh gets a picture. (Until 12-06 a picture that would
   end after the vblank was dropped; then a refresh went without a picture whenever the game's slice
   and the next picture did not fit between the vblank and the next refresh. 59.826 Hz drifts against a
   240 Hz display through that phase every 1.4 s, so a focused fullscreen window, whose swap waits for
   the real refresh, showed 240 and 180 fps by turns: section 6.) The frame cap's slots run on an even
   clock (each from the last slot, not the last start). The PS1 look,
   interpolation off, fast forward (backtick) and the oracle keep the old path (a picture per vblank; fast
   forward one per refresh). The records' stamps and the pictures' times are on a clock that fast forward
   moves on by a whole vblank per vblank (`clock_ahead`), so a tick is 50 ms on it at any speed and the
   pictures go on evenly when the key is pressed or let go.

## 3. Snap rules

A snap draws the latest tick as it is (no blend) for the thing that snapped:

| Case | Rule |
| --- | --- |
| Warp, teleport, camera cut | the eye moved more than 4000 units (`R_SNAP_CAMERA_DIST`) or the view turned more than a quarter turn (`R_SNAP_CAMERA_TURN`, cos of the half angle under 0.7071) between the ticks: the camera and every model snap |
| Area change, loading picture | either record has no world chunk: no interpolation (the arrival's first tick is drawn as it is) |
| State load (F-load, `--load-state`) | the records are reset; the first tick after the load has no previous record: drawn as it is, interpolation resumes from the next |
| A part jumps | more than 3000 units in world space (`R_SNAP_PART_DIST`, a creature respawned in place): that part at the latest pose through the picture's camera |
| Vertices jump | a vertex-animated part's vertex moved more than 3000 units (`R_SNAP_PART_DIST`, through the pose) between the ticks (`part_vertices_jumped`): its latest vertices, not lerped. Area 6's falling corpses (objects 24 and 25) fall by their vertices, then go back up to the ceiling in one tick and fall again; lerped, they flew back up through the picture |
| New identity | no previous chunk: drawn at its latest pose through the picture's camera |
| Removed identity | gone at the tick (it is not in the latest record) |
| Long gap (load, hitch over 250 ms, pause) | `t` = 1 |
| Repeated identities (placements sharing an id) | paired in order (the n-th with the n-th) |

`R_BASE_KEEP` records (drawn over the last picture: the loading screen, menus over a frozen picture)
are drawn once per tick, not per picture, so an interpolated KEEP record never stacks its darkening
(M2g's rule, kept).

## 4. Settings

| Key / option | Default | |
| --- | --- | --- |
| `interpolate` / `--interpolate 0\|1` | 1 | in-between pictures (native, not the PS1 look; 0: the ticks as they are, 20 fps) |
| `vsync` / `--vsync 0\|1` | 1 | one picture per display refresh (with a window) |
| `frame_cap` / `--frame-cap N` | 0 | at most N pictures a second (20..1000; 0: none; with vsync 0 and no cap, uncapped) |
| `extrapolate_camera` / `--extrapolate-camera 0\|1` | 0 | the camera a tick ahead (`tcam = 1 + t`): no latency on turns, may overshoot when a turn stops. Models stay interpolated |
| `smooth_texture_anim` / `--smooth-texture-anim 0\|1` | 1 | the game's scrolling texture pages (the lava) placed between the ticks too (section 9); 0: in the game's steps |
| `--display-hz N` | 0 | headless: a simulated N Hz display, pictures at `k / N` seconds between the vblanks (deterministic: one-picture glitches reproduce) |
| `--realtime` | off | headless: paced at real time through the display loop (the timing harness); with `--display-hz N` a simulated vsync: each picture's swap waits for the next of N refreshes a second, as a real display's does |
| `--frame-log FILE` | off | one line per picture of the display loop (a window or `--realtime`): `vblank pic start_ms slice_ms events_ms present_ms finish_ms vsync_ms ahead_ms focus` (pic: the picture's number in its vblank; slice: the game's run before the vblank's first picture; events: the event pump; present: building and submitting the picture; finish: the wait for the GPU and the swap; vsync: the simulated refresh's wait; ahead: the time left until the next vblank at its start; focus: the window has the keyboard, 1/0, -1 headless). `tools/highfps/frame_log.py` sums it up |
| `--picture-log FILE` | off | one line per picture: `vblank picture_ns wall_ms cost_ms record t tcam on snap eye_x eye_y eye_z yaw_deg tag_slot tag_x tag_y tag_z tag_sx tag_sy qw qx qy qz tex_rows` (the tag: the first creature's root in world space and on screen; q: the view rotation; tex_rows: the first scrolling page's rows, section 9, `-` when none moves) |
| `--dump-pictures DIR`, `--dump-pictures-at A:B` | off | every picture presented in vblanks A..B as `pic_<vblank>_<us>.png` |

The first four and `smooth_texture_anim` are in `settings.ini` (written with the defaults). Headless without `--display-hz` or
`--realtime` there is one picture per frame shown, at the tick: no interpolation, exactly as M2g
(`--dump-frames`, the comparison, the tests unchanged). The comparison (`--render-compare`) and the PS1
look are never interpolated (the plan: 1x, 20 fps). The exit log says
`[render] pictures: N presented, M interpolated, S snapped (interpolate X[, the PS1 look])`, and with a
window `[platform] display loop: P pictures in V vblanks (R a second), L vblanks behind, B started late
(mean X ms, max Y)` (B: vblanks whose due time had passed when the picture before it finished).
The native settings line adds `interpolate, vsync, frame cap, extrapolate camera`.

## 5. Tests

- `st_render_test` (`test_interp.inc`): a synthetic world, a creature, two placements sharing an id and
  the hands, moving at constant speed, presented at 20, 30 and 60 Hz: every picture exact (the expected
  position at its time), never backward, never a jump, never still. At uneven intervals: exact and never
  backward; it prints the jumps and holds the simple scheme gives (a short tick after a long one jumps,
  a long one after a short one holds: inherent in interpolating over the actual intervals). Then: the
  hands lerp in camera space, repeated identities pair in order, a warp snaps, a new identity appears at
  its latest pose, a record after a load is not interpolated, a hitch over 250 ms gives `t` = 1, `t` = 1
  is bit-identical to the tick's primitives, `t` = 0.5 moves. `test_hud_gauges` (`test_render.c`): a gauge's edge
  lerps, and t = 1, interpolation off and the other HUD records draw the latest tick's.
- ctest `render_highfps` (240 Hz simulated, at least 100 interpolated pictures), `render_highfps_extrapolate`
  (area 20, 144 Hz, extrapolation), `render_highfps_ps1` (the PS1 look: none interpolated).
- Save-state round trips with interpolation on at a simulated 240 Hz: `state_area0_highfps`,
  `state_combat_highfps` (with extrapolation).

## 6. Measurements

Commands (the comparison build has `--input`):

```sh
# judder/snap: a walk at a simulated 240 Hz display, the log measured per tick
zeptar --disc ... --headless --no-audio --start st --teleport 0:1 --input tools/state_tests/world_walk.txt \
  --input-sync 300000 --renderer native --display-hz 240 --picture-log out/walk.log --frames 1100
python tools/highfps/judder.py out/walk.log
# pacing: real time, 4K 4x MSAA, cap 240 (or --frame-cap 0 --vsync 0 for uncapped)
zeptar --disc ... --headless --no-audio --start st --teleport 12:1 --renderer native --realtime --frame-cap 240 \
  --window 3840x2160 --msaa 4 --picture-log out/timing.log --frames 400
python tools/highfps/timing.py out/timing.log
# in-between pictures
zeptar ... --display-hz 240 --picture-log out/p.log --dump-pictures out/pics --dump-pictures-at 560:600
```

Results (RTX 5080, Windows, 2026-12-05):

- **Judder** (area 0 walk script, 240 Hz simulated): camera turn 157 moving pictures, 0% still, 0
  backward, 0 jumps; walking 819 pictures 0/0/0 (largest step 1.09x the tick's mean); a creature 205
  pictures 0/0/0. Share of still pictures in a moving window: 5.9% / 2.5% / 0% (the still ones are ticks
  where the game itself did not move); with `--interpolate 0` (20 fps): 91.9% / 92.0% / 92.6%. Area 20
  camera: 638 pictures 0/0/0.
- **Pacing** (`--realtime`, 4K 4x MSAA, cap 240, area 12): 238.7 pictures a second, interval mean 4.190
  ms, sd 0.088, median 4.167, p99 4.612, max 5.626; 99.97% within 1 ms of the median; cost to the GPU's
  finish mean 0.540 ms, p99 0.934; 14 dropped late, 0 vblanks behind. Uncapped (vsync 0, no cap):
  about 2,900 pictures a second, interval mean 0.345 ms, 99.34% within 1 ms.
- **Cost**: `render_build` 0.0382 ms per picture interpolated vs 0.0373 without; present 0.438 vs
  0.435 ms (4K 4x, area 12).
- **Frame pacing at a 240 Hz display** (12-06, `--realtime --display-hz 240`, 2560x1440 4x MSAA, SSAO 30,
  darkness 60, area 12, `--frame-log` through `tools/highfps/frame_log.py`): before the fix 195.9
  pictures a second, 2,100 dropped late; per 125 ms 176..240 in a cycle of about 1.4 s (the owner's
  report: 180..240 while focused); 1,291 of 5,289 intervals over 6 ms. After: 237.9 a second (the load
  included), a steady 240 per 125 ms, interval median 4.166 ms, p99 4.81, max 5.76, none over 6 ms; the
  vblanks start 2.1 ms late on average. Frame cap 240 (vsync 0): 192.7 a second before, 240 per 125 ms
  after. 60 / 144 / 165 Hz: every refresh a picture (60.0 / 144.0 / 165.0 a second). The game's slice is
  0.3 ms there: the CPU was never the limit.
- **Hitches**: a tick the game takes long over (area 23 at vblank 1127: 7 vblanks) shows as a hold then a
  jump; this is the game's own timing, interpolated honestly.

## 7. Known edges (for the owner's playtest)

- Models and effects the game culled at the latest tick stay missing until the next tick: at the screen
  edges while turning, one tick (game state; M2_FEATURES.md section 11).
- Camera-space effect sprites are drawn at their tick's place (not interpolated).
- After a state load the first pictures are black, then a pillarboxed HUD-only record, then the world
  (the records are reset, M2g's behaviour); it never interpolates from the old scene.
- Warps fade per tick (the fade is 2D, latest record); the arrival's first tick snaps under the fade.

## 8. For M2i (deleting the oracle)

- Nothing in M2h draws through the oracle. Two things in `port/gpu` are still used by native code and
  must move before the folder goes: `gpu_link_resolve` (`port/gpu/gpu_link.c`, a 24-bit OT link back to
  its host address; `render_2d.c` walks the front end's OTs with it) and `gpu_frames_shown()`
  (`port/gpu/dump.c`; `platform_vblank` uses it to see a new frame shown: native needs its own count,
  bumped where `DrawOTag` becomes a counter or from the `frame_draw` hook). Move `gpu_link.c` to
  `port/render` (or `port/platform`) as it is.
- `--render-compare` and the comparison build's per-path census are the oracle's; when it goes, the
  high-rate tests (`render_highfps*`, `state_*_highfps`) and `st_render_test`'s interpolation cases stay
  as they are (they need no oracle).
- With native the default, the display loop runs by default with a window; the per-vblank path stays for
  the PS1 look, interpolation off and fast forward (backtick).

## 9. Smooth texture animation

The lava flows in steps at a high refresh rate: the game scrolls its texture by editing VRAM once a tick, and
the in-between pictures showed the latest tick's VRAM. `smooth_texture_anim` (default 1, native, modern,
interpolating; display only) moves it between the ticks with the camera's factor.

**The mechanism** (`src/game/gfx/texanim.c`): `texanim_update`, called by `world_render_frame` every tick before
`gfx_begin_frame`, runs up to 16 slots (`world_state.texanim`, `StTexAnim`). A slot updates when its countdown is
0, then waits `period` ticks. Types 1..5 scroll a page: the source rows (to the right of the page) are copied
into the page rolled down by a phase that grows by `step` rows per update, wrapping at the page's height
(`MoveImage`, two copies when it wraps). Type 49 rotates CLUT entries 1..14 by one (`LoadImage` of the row).
Types 6..9 (rows scrolled sideways, skewed), 33..37 (columns waved by `rsin`) and 17..20 (a flipbook of frames
stacked below the page) exist in the code but no area starts them. The game starts three slots:

| Area | Where | Slot | Rate |
| --- | --- | --- | --- |
| 3 (Phoenix Cave) | `maps/032_phoenix_cave/map.c:map_start_texanim` | type 2, the page at (768, 0), 64 x 64 texels (4-bit): the lava floor | 4 rows every tick (period 0): 80 texel rows a second at 20 Hz, a lap every 16 ticks |
| 24 (Molten Cavern) | `maps/242_molten_cavern/map.c:map_update_events` | type 2, the page at (480, 64), 64 x 96: the lava cone | 4 rows every tick |
| 24 | the same | type 49, CLUT (512, 483): the lava floor's and cone's palette | one entry every third tick (period 2), 6.7 a second |

After area 24's scene, `map_wind_down_texanims` raises both periods every 4th tick for 32 ticks, then parks the
slots (area 254) and `map_move_texture_pages` puts the still pages in place.

**The records.** The world hook records the active slots after each tick's update (`render_rec_texanim`, the
slots of the area or of every area into `RFrame.texanim`). Nothing in the game or VRAM changes.

**A picture** (`render_texanim.c`, from `draw_record` when the camera would interpolate: native, modern, interpolate
on, a window or `--display-hz` / `--realtime`): each scrolling slot of the latest record that continues the
previous record's (the same slot one tick on: its phase grew by `step` where the countdown was 0, else the
countdown fell by one and the phase held) is placed where its steady motion is at the picture's time:
`x = (since - 1 + t) / (period + 1)` updates from the latest one (`since`: ticks since that update). With period 0
(both lava pages) that is `t - 1`, plain interpolation between the two ticks; a slower slot (the wind-down)
glides over its whole period instead of moving in one tick and holding. The page holds the source rolled by the
latest phase, so the picture samples the page `rows = -step * x` rows further down (0..4 rows, wrapping inside
the page): `render_texanim_verts` moves the v of every textured primitive whose texel rectangle lies inside the
page and sets `RGpuVertex.pad` to the page's rows (page-relative first row | count << 8); the scene shader
(GL `scene_fs`, Vulkan `scene.frag`) then wraps each tap's row inside the page instead of clamping it to the
face's texel rectangle. The filters stay exact (bicubic, sharp, texture AA): the shift is sub-texel and the taps
read the page's real neighbouring rows. A slot that started, stopped or jumped (a state load, an area change) is
drawn as it is; at `t` = 1 the picture is the tick's.

**The seam.** The game's tiles map a scrolling page edge to edge with texel coordinates 0 .. size - 1: area 3's
floor faces run u and v 0..63 across each tile (the faces cut by the lava's edge meet at 31, 54 and 7), the area
24 cone 128..191 by 64..159. A page's last row and column are squeezed into nothing, so two tiles meet one texel
out of step: a seam retail has too (the oracle and the PS1 look show it, and the native picture with the switch
off), faint on a still page and plain once the page glides across it, the eye following the flow. With the switch
on, every page's faces are stretched by size / (size - 1) from the page's corner, in u and v, in every picture
(the ticks' too, so nothing pops): a tile ends on the next one's first texel, the rows wrapping in the shader and
the columns ending on the last, clamped. Faces outside the pages are untouched; the PS1 look and the switch off keep
retail's seam.

**The colour cycle is left in its steps.** A crossfade (each entry blended toward the colour the next rotation
gives it, uploaded over the VRAM mirror for the picture) was tried on area 24: at the mid-points between two
rotations every texel is halfway between two palette colours, so the lava's bright and dark blobs lose their
contrast and come back, a pulse 6.7 times a second that reads worse than the step (pictures in the bug folder,
`clut_crossfade_REJECTED_*`). It is not shipped.

**Checks** (`--picture-log`'s last column `tex_rows`): the owner's area 3 save at a simulated 240 Hz display:
with the switch off the lava moves 9 to 10 screen pixels at each tick and not at all in the 11 pictures between;
on, it moves about 0.8 pixels every picture, 9.9 over each 12 (`tex_rows` falls 3.72 .. 0.06 through each tick, by
0.332 = 4 / 12.04 a picture, and the page's next phase takes over without a jump). Outside the lava every pixel is
the same with it on and off (area 3's walls and HUD; area 24's walls and floor). Area 24's cone glides the same
way. Tests: `st_render_test`'s `test_texanim` (the factor, the snaps, the vertices, the wrap bits, the cycle left
alone, a slower slot), ctest `render_texanim` (area 3 at 240 Hz: pictures moved) and `render_texanim_off`.
