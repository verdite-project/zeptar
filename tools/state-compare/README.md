# State comparison with the retail game (M0)

The M0 gate: the port's game logic matches the retail game frame by frame. The retail game runs
in PCSX-Redux, which is only the oracle here, used locally: the port neither needs nor contains
it. Both sides play the same schedule of pad presses; at every main-loop frame both read the same
watched game state (by retail address in PCSX-Redux, by member offset in the port), hash it per
entity and write one line per frame. `compare.py` finds the first frame where they differ and
names the differing values.

Nothing here holds game bytes, a BIOS or emulator files: the disc, the save states and the
emulator come from your machine.

## What you need

- **PCSX-Redux 6d083a39** with its OpenBIOS: the build the decomp's flake pins
  (`decomp/nix/pcsx-redux.nix`, shell `.#boot`). Its download is gone, so it only exists where
  it was fetched before; here it is in the Nix store of the WSL distribution `Decomp`:
  - `/nix/store/9y1x0b68hl6wl2iamjjz5y0fnpai90ra-pcsx-redux-6d083a39/bin/pcsx-redux`
  - `/nix/store/p7c7axh3mddmg4akbizkyhaw2f6p1y2q-pcsx-redux-6d083a39-extracted/usr/share/pcsx-redux/resources/openbios.bin`

  Other builds: set `PCSX_REDUX_BIN` and `PCSX_REDUX_BIOS`. The Lua uses breakpoints, `PCSX.getRegisters`,
  `PCSX.getMemPtr`, the `GPU::Vsync` event, pad overrides and save states.
- **The retail disc**, Shadow Tower (USA) as `.cue` + `.bin`: `ST_DISC_CUE` for PCSX-Redux (a
  Linux path, default `/mnt/e/roms/psx/Shadow Tower (USA).cue`), `ST_DISC` for the port.
  On Linux under WSL, give the port a copy of the disc on the Linux filesystem: read sector by
  sector through `/mnt/e`, s_idle takes eight minutes instead of seconds.
- **Save states** for the schedules that start from one (`ST_STATES`, a Linux path): made once by
  the schedules themselves from a cold boot:
  1. `run_redux.sh runs/r_menu scripts/s_menu.txt` writes `runs/r_menu/r_title.sstate` (the title
     screen; the `save title` line);
  2. with `ST_STATES` holding `r_title.sstate`, `run_redux.sh runs/r_new scripts/s_new_x2.txt`
     writes `r_optxt_end.sstate` (a new game, just before ST.EXE starts).
- **The port**, built with the comparison: `cmake --preset windows-clang-compare` (or
  `linux-clang-compare`; `-DST_STATE_COMPARE=ON`), so `out/windows-clang-compare` or
  `out/linux-clang-compare`. A normal build has no replay or capture (`docs/BUILDING.md`).
  `run_case.sh` runs it with `--headless` (the comparison options imply it too): no window, and with
  `--renderer oracle`: the native renderer is the port's default, the comparison's VRAM and frames are the
  oracle's (`ST_PORT_ARGS="--renderer native"` comes after it and wins).

PCSX-Redux runs headless and silent: `-no-ui -testmode`, `SDL_AUDIODRIVER=dummy`, no `DISPLAY`. It
runs at about real speed (a 600-frame case takes a minute; `ST_SPEED=16` lifts the speed limit, and
gives the same capture and trace byte for byte, checked on s_idle). It keeps memory cards in its own
configuration directory (see "Save and load").

## Running a case

```sh
ST_STATES=/mnt/c/.../states tools/state-compare/run_case.sh s_idle 600 0:3
```

`run_case.sh <schedule> <frames> [A:B] [--port-only]` runs the schedule `scripts/<name>.txt` in
PCSX-Redux (through `wsl.exe -d $ST_WSL_DISTRO`, default `Decomp`; empty to run `run_redux.sh`
directly on Linux) into `runs/r_<name>/`, the port into `runs/p_<name>/`, then `compare.py`.
`A:B` also writes every watched value of frames A..B (`state.txt.full`), which names the fields
at a divergence; `--port-only` reuses the last PCSX-Redux run. `show.py <retail state.txt> <port
state.txt> <frame> <name filter> [--all]` prints values side by side.

The output of each side: `state.txt` (`F <frame> <vblanks since frame 0> <hash>...`, one hash per
group entity), `state.txt.full`, and for PCSX-Redux `drive.log` (presses, the sync frame) and
`timing.txt` (below).

Schedules: one command per line, at a PCSX-Redux frame (vblank) counted from power-on:
`press <BUTTON> <frames>`, `load <state>`, `save <name>`, `copy32 <to> <from>` (a RAM word),
`poke8 <address> <value>` (a RAM byte), `quit`. `${VAR}` expands an environment
variable.

| Schedule | Starts from | What it plays |
| --- | --- | --- |
| `s_idle` | `r_optxt_end` | a new game: area 0's first frames, standing still |
| `s_move_x` | `r_optxt_end` | the same, then forward, right, forward, left, turn right and left |
| `s_main` | power-on | title, new game, then moves and turns |
| `s_walk` | power-on | title, new game, a longer walk, then L1, R2, L2 and SQUARE |
| `s_area` | `r_optxt_end` | the lift from area 0 to area 4 and back (the area change and its loads) |
| `s_death` | `r_optxt_end` | killed, game over (back through TITLE.EXE and OPTXT.EXE), a new game: two ST.EXE sessions |
| `s_combat` | `r_optxt_end` | area 4: kills a creature with the planner's `fight`, takes damage, picks up its drop |
| `s_items` | `r_optxt_end` | the same, then the pause menu, uses the potion, the equip page (loops of their own) |
| `s_soak` | power-on | title, new game, lift, fight, pickup, menus, lift back, death, game over, a second new game (15,000 vblanks) |
| `s_card` | `r_optxt_end` | the menu's LOAD DATA with `ST_CARD` (a blank card in slot 1, slot 2 empty) |
| `s_area5` | `r_optxt_end` | a warp to area 5 (Hidden Region, "Warps" below), where a creature spawns dormant, then a walk with L1 and R1 that goes on past a long sound, so the voice a creature's next sound gets depends on when it ended (641 frames) |
| `s_equip_info` | `r_optxt_end` | the pause menu's EQUIP INFO page: CROSS on a weapon slot (the reported crash: its list), then out |
| `s_menus` | `r_optxt_end` | each menu screen from a freshly opened menu: use item, area info, equip (two item lists, equipping), arrange items (list, then icons with R1), creature book, EQUIP INFO's list for every slot kind (equipping a weapon, the ring magic grid), options (8,600 frames) |
| `s_tablet` | `r_optxt_end` | a warp to the tablet in area 5, CROSS: to area 44, the buy shop, whose keeper sends a character without Cunes away after her XA line, and the warp back (the reported black screen) |
| `s_menu`, `s_new_x2` | power-on, `r_title` | make the save states |

Some schedules were written by `planner.lua` (`run_plan.sh`), which plays a goal-driven plan
(`walk_to`, `face_to`, `fight`, ...) in PCSX-Redux and writes the presses it made as a schedule.
`ST_DEBUG=1` starts PCSX-Redux with `-debugger` (needed by the planner's `bp` and `trace16`).

A schedule may hold several sessions (a `load` after the first): each session's frame 0 is synced
on its own (the `sync` lines of `drive.log`).

## Save and load

`ST_CARD=<image>` (a raw 128 KiB memory card image, kept outside the repo; a blank one is
enough) puts a copy of it in slot 1 of both sides, slot 2 empty: PCSX-Redux's configuration
directory (`HOME` is set to the run's directory) and the port's `--card` (`port/sdk/card.c`, the
BIOS's card file system on a file). At the end `run_case.sh` compares the two images. The card's
calls take vblanks on the PS1 (the card answers over the serial port): state.lua records each
BIOS card and file call and the game's `card_wait_sw_event` / `card_wait_hw_event` as `C <function>
0` ... `E <function>`, and the port meets them in `card.c` and the timing hooks.

The card screen's "press a button" waits spin on what the controller interrupt sets, with no
VSync: each pass is one vblank in the port (`KF_BUSY_WAIT` in the decomp), so the trace's
vblanks pass there. The screen draws with `card_screen_draw` alone; its frames are captured as a
loop's own. PCSX-Redux's OpenBIOS writes frame 63 in `_card_clear` from a buffer holding two
stray bytes (0x02 at 0x60, 0xff at 0x68); the port writes it zero-filled, as psx-spx documents for Sony's BIOS, so the
images differ in those 2 bytes, which nothing reads. A save point (where the game saves) has not
been reached by a schedule yet: s_card covers LOAD DATA with a blank card and an empty slot 2.

## Warps

A schedule reaches an area without walking there by the game's own warp to the save point
(`player_warp_to_save_point`, what the item that returns there uses): `poke8` lines write
`viewer.save_point` (retail 0x80199154: area, cell x, y, z, then the s16 offsets dx, dy, dz and the
yaw) and then set `viewer.save_warp_request` (0x80198f53); `player_update` warps at its next frame.
s_area5 lands at cell (64, 63, 64) with dy 0x9c0 (the eye 1,600 units above a floor at y 64).
The port takes a schedule's `poke8` lines that write a watched value: run_case.sh resolves each
retail address to the watched group, entity and the port's offset of the byte (`poke_map.py`, from
`watch_gen.lua` and `fields.tsv`) and passes them as `--poke`; the port writes them at the vblank
that reaches their frame, without `ST_INPUT_DELAY` (a RAM write is seen at once, a press a vblank
later). Other pokes (s_end's mailbox) are left out. `planner.lua` has the same `poke8` step, so a
plan can warp and then plan from there (`dump`, `ramview.py`, `mapview.py`).

## Alignment

- **Frames**: a main-loop frame is captured on entering `area_run_frame_hook` (0x8005735c in
  PCSX-Redux, while ST.EXE is the running program: PSX.EXE's program byte at 0x103F0 is 3; the
  port's frame hook counter). The first one is frame 0 on both sides.
- **Input**: the PCSX-Redux frame of frame 0 is the sync point (`sync <frame>` in `drive.log`).
  The port presses a schedule line at vblank `v` of its own when `sync + (v - v0) + delay` reaches
  the line's frame, `v0` being the port's vblank at frame 0. state.lua sets a pad override in the
  vblank event, after that vblank's controller poll, so the game sees it one vblank later: the
  delay is -1 (`ST_INPUT_DELAY`; s_move_x diverges at its first press with 0, -2 or -3).
  Presses before an ST.EXE session's sync point drive the front-end programs, each run of which
  syncs on its own ("Front-end programs" below).
- **rand()**: ST's `rand` is the BIOS's (A(2Fh)). OpenBIOS keeps its seed at 0x8424, 0 when ST.EXE
  starts; the port starts it at the same value (`--rand-seed 0`) and the seed is watched.

## Front-end programs

Since M1 the port runs STR.EXE, TITLE.EXE, OPTXT.EXE and END.EXE (`docs/FRONTEND_AND_MOVIES.md`).
A schedule from power-on (s_main, s_walk, s_soak) goes through STR, TITLE and OPTXT before ST, and a
game over (s_death, s_soak) through TITLE and OPTXT, on both sides. A schedule that starts from
`r_optxt_end` starts the port at ST.EXE (`--start st`, run_case.sh does it when the first command is
`load`).

- **Runs and frames**: a front-end run starts at the program's `main` (state.lua: a breakpoint on
  each program's `main`, while PSX.EXE's `program_index` at 0x80010394 names it); a front-end frame
  is each `VSync(0)` the program calls (state.lua: a breakpoint on the program's own LIBETC
  `VSync` with a0 = 0; the port: `port_frontend_vsync` in VSync). The runs are numbered from 0 on
  both sides; the tail of OPTXT.EXE after loading `r_optxt_end` is not a run (its `main` was not
  seen).
- **Input**: a run's first frame is its sync point (`fe <run> <program> <frame>` in `drive.log`;
  the port's `--input-fe F0,F1,...`): its presses land on the port's run frame for frame from there,
  whatever its loads took on either side. ST.EXE sessions keep their own sync (`--input-st`).
- **What is watched** (`frontend_spec.py` generates `game/st_frontend_watch.inc` and
  `frontend_watch.lua`; rerun it from the repository root after changing it): per program the
  mailbox word, the display buffers' settings (not LIBGPU's packet), the pad's receive word and
  the pad state, and each program's own globals (TITLE's menu state, OPTXT's `opening_state`,
  STR's and END's movie size, END's staff roll counters and polygons). The programs' file-static
  variables are local symbols in the port and are not watched. Output: `fe_<run>_<program>.txt`
  in both run directories, an F line of group hashes and a V line of every watched word per frame.
- **Movies**: each MDEC transfer (one column of macroblocks) is hashed on both sides, state.lua at
  the players' `strCallback` (the DECENV's `imgbuf[imgid]`, `slice.w * slice.h / 2` words), the
  port in `DecDCTout` (`--movie-dump`), into `movie.txt`; the first 600 transfers (30 frames;
  `ST_MOVIE_SLICES`) are kept whole in `movie.bin`.
- **VRAM**: `ST_FE_VRAM_EVERY=N` has both sides write the whole VRAM every Nth front-end frame
  (`vram/fe_<run>_<program>_NNNNNN.bin`; state.lua at the program's `VSync(0)`, the port with
  `--fe-vram-out`), and `ST_VRAM_FRAMES=F1,F2,...` at those schedule frames (`vram/at_NNNNNN.bin`;
  state.lua in its vblank event, the port with `--vram-frames`): screens no capture point reaches,
  such as a menu page's own loop. frontend_compare.py compares them: TITLE's, OPTXT's and the
  `at_` dumps must match outside the draw buffers exactly, and inside them hold at most 64 pixels
  a dump more than 3 steps off (a texture drawn from the wrong VRAM is hundreds). Regression
  cases: `ST_FE_VRAM_EVERY=10 run_case.sh s_death 425` (the title after a game over: PUSH START's
  transparent margin showed ST.EXE's textures while `ClearImage` cleared nothing) and
  `ST_VRAM_FRAMES=4190,4200 run_case.sh s_items 1007` (the USE ITEM page: its row icons were read
  through a 64-bit-unsafe alias in the menu scratch, fixed in the decomp).
- `frontend_compare.py <retail run> <port run>` (run_case.sh calls it after compare.py; it does not
  change the exit code) prints per run the frames that match and the first difference by group and
  word, and for the movies how many transfers match and how the kept pixels differ.
- **s_end** plays END.EXE: it loads `r_optxt_end`, has PSX.EXE load END.EXE in ST.EXE's slot
  (`copy32` of its path) and leaves the mailbox as ST.EXE does on its way out (`poke8`). It never
  reaches ST.EXE, so run it with `ST_FRONTEND_ONLY=1 ST_PORT_ARGS="--start end --until-program
  title --max-vblanks 12000" ./run_case.sh s_end 1`: only the front-end and movie comparisons run.

## The watch list

`watch_spec.py` lists the groups: a game global by its decomp name, optionally a member path and
an entity count (one hash per entity, so a divergence names the creature or object). Every scalar
leaf of the group's type is watched except pointers (and unions holding one) and the listed
exclusions, each with its reason. `gen_watch.py` pairs the leaves of the retail layout (clang
record layouts for i686, 4-byte pointers) with the port's (x86_64) by member path and writes
`game/st_state_watch.inc`, `watch_gen.lua` and `fields.tsv` (every leaf and its offsets on both
sides), and the main-loop stage list `game/st_timing_stages.inc`. Rerun it from the repository
root after the decomp moves (it reads the submodule's headers with clang).

Groups: the vsync clock (`cd_state`), the rand seed and play time, the player (`viewer`), the pad
state and buffers, settings, inventory, progress, the area, the camera, render counters, the
creature table and its 64 creatures, the object table and its 240 objects, the ground-item table
and its 64 items, the effect slots (128), the sound listener and the lighting: 48,690 values a
frame.

Kinds: a value that depends on how long the PS1 took to load rather than on the game's logic is
compared relative to frame 0 (`rel`: the vsync clock, play time) or to frame 0's vsync count
(`tick`: timers holding a vsync count; `sound_tick`: an object's timer word while it is a sound
source). The SPU voices LIBSND gives creatures' and objects' sounds are compared raw: the port's
LIBSND allocates them as retail's does (docs/AUDIO.md). Which voice is free depends on when the
last sound on it ended, so run_case.sh gives the port `--spu-oracle-clock`: its SPU renders 735
samples a vblank, PCSX-Redux's clock, instead of the PS1's 737.24 (docs/AUDIO.md, "The oracle's
SPU clock").

## Timing replay

The game observes time: its vblank handler counts ticks and reads the pad, its sound and fade
timers hold vsync counts, and its CD requests complete in callbacks. On its own the port's clock
differs from the PS1's while the game loads, so state.lua records how the retail game met the
PS1's time (`timing.txt`) and the port replays it (`--timing`, `port/sdk/timing.c`). The clock is
vblanks since ST.EXE's main was entered.

| Event | Recorded by state.lua | Replayed by the port |
| --- | --- | --- |
| `M` | ST.EXE's main entered (the clock's 0) | `port_timing_st_start` |
| `V <mode> <caller>` | a VSync(mode) of the main thread returned (matched to its call by sp) | VSync advances to that vblank |
| `C <function> <arg>`, `E <function>` | the game called LIBCD (CdInit, CdControl/F/B, CdRead, CdSearchFile) and the call returned | the same calls, advancing the clock (CdInit, CdSearchFile and CdControlB take many vblanks) |
| `K <function>` | `_bu_init`, `PadInitDirect` called (OpenBIOS's memory card initialisation takes about 150 vblanks) | the port's stubs |
| `P <value>`, `Q <value>` | a CdReadSync / CdSync poll in ST.EXE's code returned (breakpoints after each call site) | the poll returns the value |
| `R S D X <status> <stage>` | LIBCD called the game's ready, sync, read or XA callback | delivered at that vblank, after the main thread's preceding event; one that landed in the game's code (not a wait) at the next main-loop stage |
| `c <function> <arg>`, `v` | the same calls made inside a callback | not consumed |
| `H <times>` | the game's vblank handler ran this many times (not once) in that vblank | the handler runs that often |
| `J <times>` | the controller interrupt (LIBPAD's vblank routine) ran this many times (not once): it can miss a vblank the game's handler does not, and the other way round | the pad is read that often; what it stores is the exchange of its previous run |
| `C <function> 0`, `E <function>` (card) | a BIOS card or file call (`_card_info`, `open`, `read`, ...) or the game's card event wait, and its return | `port/sdk/card.c`, the timing hooks |
| `I <stage>` | the vblank's interrupt landed in the game's code, after that many main-loop stages since the main thread's last VSync | delivered on entering the next stage |

A frame of a loop of its own (a menu page, picking an item up) runs no main-loop frame: it is
captured where the loop calls `frame_rate_update` or `world_render_frame` itself, not from
game_loop (state.lua tells it by `ra`, the port by call depth).

The stages (`watch_spec.STAGES`) are the functions game_loop and world_render_frame call in order.
PCSX-Redux counts their entries with breakpoints; the port with `-finstrument-functions` on
ST.EXE's units (`__cyg_profile_func_enter` in `port/sdk/timing.c`, a hash lookup that returns at
once without a trace). If the port asks for something the trace does not hold next, the replay
stops with a log line (`[timing] ... the game left the trace`) and the port's own timing takes
over.

What the traces show about the PS1:

- each frame takes three vblanks; the game's code and drawing run past the first, so one vblank
  interrupt a frame lands during the drawing (`world_draw` and after). The sound sources read the
  vsync count in `world_draw_objects`, so where it lands matters;
- the vblank handler sometimes does not run for a vblank (8 times in the first 2,900 vblanks of
  s_idle), so the game's vsync count falls behind the vblanks;
- CdInit takes 8 vblanks, `_bu_init` 147 (no card answers), a CdSearchFile up to 50.

The port's SDK had to change where the game observes it (see the PR): LIBSND's bank bookkeeping,
the sync callback after `CdlReadN`.

## Uninitialised locals

game_loop's `VECTOR a; SVECTOR b;` are filled by `player_get_camera` without their `pad` words,
so `gfx_set_camera` and `sound_set_listener` copy stack garbage into `world_state.camera_pos.pad`,
`camera_rot.pad` and `sound_state.listener(_rot).pad` (in PCSX-Redux a stale return address,
0x80057AC8). Nothing reads them; they are excluded. `player_update_walk`'s `v.vy` is also never
set: it is rotated about Y only (`rot.vx = rot.vz = 0`), so it comes out in `v.vy` alone, which
nothing reads; the walk's state does not depend on it. Neither needs a port policy: zeroing locals
(`-ftrivial-auto-var-init=zero`) would not reproduce retail's garbage and changes no watched
value.

## Status

See the pull request that added this directory for the results per schedule.
