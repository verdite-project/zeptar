# Architecture (M0, M1)

M0 compiles ST.EXE's game code and the 36 FDAT.T map overlays from the decomp
as one native 64-bit program and runs it headless; the SDK is replaced by host
code under `port/sdk/`, and the GTE (COP2) by the C GTE in `port/gte/`. M1
adds the platform layer (SDL3: window, GL, input) and a temporary reference
renderer, `port/gpu/`, which draws the game's ordering tables the way the PS1's
GPU did ([RENDERER_ORACLE.md](RENDERER_ORACLE.md)).

```
port/platform/   host side: main, logging and crashes, disc image, host buffers, image reset;
                 SDL3: the window and its GPU, GL or Vulkan (display.h; offscreen with --headless), events, pad input,
                 showing frames, real-time pacing (port/include/port/platform.h); the game's
                 fiber, save states, quick saves, the on-screen line (docs/SAVE_STATES.md)
port/gpu/        TEMPORARY (M1): the reference renderer (the oracle), a software PS1 GPU
port/render/     the native renderer (M2, docs/M2_CORE.md): the VRAM store (the game's texture
                 memory, which the oracle draws into too), frame records filled by the decomp's
                 KF_PORT_HOOK sites, the record -> draw pipeline, the GL 3.3 / GLES 3.0 backend and
                 the Vulkan 1.1 one (vk/, docs/VULKAN.md; --gpu gl|vulkan), the oracle comparison;
                 --renderer native|oracle (native by default)
port/ui/          the F1 menu (Dear ImGui over the picture: the settings live, save states, teleport;
                 docs/F1_MENU.md); third_party/imgui is Dear ImGui as released
port/sdk/        the PsyQ SDK the game calls (LIBCD, LIBETC, LIBAPI, LIBGPU, LIBPAD, LIBSND, ...)
port/sdk/include the SDK headers the decomp includes (LIBGPU.H, LIBCD.H, ...)
port/spu/        the SPU (docs/AUDIO.md)
port/audio/      the sound output: SDL3 device, --dump-audio, PCM streams into the SPU's CD input
port/gte/        the C GTE, DMPSX INLINE_C.H/GTEMAC.H and LIBGTE (st_gte; port/gte/README.md)
port/override/   decomp headers the port replaces (searched before the decomp's include/)
game/            port-side game code: the program state machine, overlay install, ST bounds,
                 quick saves and the teleport's arrival points (st_quicksave.c, st_teleport.c)
cmake/           units.toml reader, overlay renaming, layout tests
```

## What is compiled

The decomp's `config/units.toml` decides what each image is made of. Every
unit becomes one generated translation unit
(`out/<preset>/gen/tu/<unit>.c`): the unit's `defines`, then an `#include`
of each of its sources, straight from the `decomp` submodule, which the port
compiles unedited (changes the port needs go into the decomp, keeping its
retail build byte-identical, and the pin moves). The wrapper can also give a name
in one source another one (`ST_SOURCE_PORT_RENAMES` in `CMakeLists.txt`): six functions that take HP are compiled as
`st_<name>`, with the port's own in front of them ([GAMEPLAY.md](GAMEPLAY.md), "Cheats").
A header can come before one source of a unit (`ST_UNIT_PORT_BEFORE`), and the linker sends calls between units to the
port (`--wrap`): both for a seamless door's fights ([SEAMLESS.md](SEAMLESS.md)). ST.EXE's
units except `st.rdata_bss_bounds` form the `st_game` object library; that
one unit is replaced by `game/units/st/rdata_bss_bounds.c`, which places the
overlay area in the host's main RAM buffer.

Game-side code (game units, `port/sdk`, `game/`, and the `port/gte` headers
they include) sees only the port's headers, the decomp's and the compiler's
own. `port/gte`'s `.c` files are host code with fixed-width types; its headers
take those types from the compiler (`gte_stdint.h`, `STGTE_NO_HOST_HEADERS`)
when game code includes them. Host code
(`port/platform`) uses the system headers. Where an SDK name collides with
the C library or Win32 (`open`, `read`, `printf`, `malloc`, `rand`, `exit`,
`EnterCriticalSection`, `catan`, ...), the SDK header renames it with a
function-like macro to `psx_*`, so game code calls the port's version and
the host keeps its own (LIBGTE's `catan` is `stgte_catan`).

`long` is a 32-bit word in the SDK and the game (`VECTOR`, `MATRIX.t`,
`u_long` primitives). On Windows it already is; on Linux the game side is
compiled with `-Dlong=int`, which is why game-side headers spell size types
as `__typeof__(sizeof(0))` rather than with `long`. LIBGTE's `long` fields and
arguments are `stgte_long`: `long` on Windows, so the decomp's `long *`
arguments match them, and `int32_t` (that is, `int`) on Linux.

## Overlays

On the PS1 each FDAT_NNN.BIN is linked at the same address, the overlay area,
and loaded there when the player enters its area. All 36 define the same
names (`fdat_header`, `map_init`, their local tables, ...).

The port links all 36 into the program at once:

- **Namespacing.** After compiling, every global an overlay's objects define
  is renamed with the prefix `fdat_NNN_` (`cmake/overlay_rename.cmake`:
  `nm` lists them, `objcopy --redefine-syms` renames them). References to
  ST.EXE's globals are not defined in the overlay and keep their names.
  This was chosen over compiling each overlay with `-D` renames or wrapping
  each in a namespace header because it needs no list of names, cannot miss
  one, and leaves the decomp's sources untouched.
- **Registration.** CMake generates `gen/overlay_table.c`: for each overlay
  its number, area, file name, its renamed `FdatHeader` and its image.
- **Pristine data.** Each image (ST and every overlay) is linked between a
  begin and an end marker object (`port/platform/image_marker.c`), whose
  `.data` and `.bss` variables bound the image's data. At start-up
  `port_images_init` copies every image's `.data` aside; `port_image_reset`
  copies it back and clears `.bss`. The `image_layout` test checks that
  every renamed global lies inside its overlay's markers.
- **Loading.** The game still reads FDAT_NNN.BIN from the disc into the
  overlay area (its request ring checksums what it reads). When the CD layer
  copies data to `overlay_area_start`, `port_overlay_copied` reads the
  overlay id from the header, resets that overlay's image and points
  `overlay_area_hooks` at a copy of the native overlay's `AreaHooks`. The
  disc bytes are left as read. The frame hook is wrapped to count main-loop
  frames (`--frames`).

## Program state machine

PSX.EXE is the PS1's boot program: it loads program 0 and, whenever a program
returns, the one whose index it left in the mailbox's next-program byte.
`game/st_programs.c` is that loop as host code. Only ST.EXE is ported; the
others are skipped to where their usual path leads:

| Program | M0 |
| --- | --- |
| 0 STR.EXE (attract movie) | skipped to TITLE |
| 1 TITLE.EXE (title menu) | skipped to OPTXT as a new game (mailbox byte 1 = 0) |
| 2 OPTXT.EXE (opening text) | skipped to ST |
| 3 ST.EXE | runs; its `.data`/`.bss` are reset before each run |
| 4 END.EXE (ending) | skipped to TITLE |
| 5 VS.EXE (versus mode) | run (docs/FRONTEND_AND_MOVIES.md, "The title's VS MODE") |

## Memory

`port/override/kf/lib/memory_layout.h` replaces the decomp's fixed PS1
addresses: main RAM (`KF_KSEG0_BASE`, 4 MiB), the 16 KiB scratchpad and the
mailbox are host buffers (`port/platform/memory.c`). The SDK heap
(`InitHeap`/`malloc`) is a first-fit allocator over the game's heap range.

## SDK layer

Time is simulated: each `VSync` is one vertical blank (`port_vblank`), at
which the work of the PS1's interrupt handlers runs: root counter events,
the controllers and the CD drive. Then the platform layer pumps events, shows
the picture and, with a window, waits until that vblank's real time (59.826 Hz, the PS1's NTSC vblank);
headless, nothing waits. The game cannot see the difference.

With `--timing` (the M0 comparison, `tools/state-compare/README.md`) the port
replays a trace of the retail game's timing instead (`port/sdk/timing.c`):
VSync returns, LIBCD calls and polls, CD callbacks and the game's vblank
handler land on the PS1's vblanks. ST.EXE's units are compiled with
`-finstrument-functions` so that an interrupt the PS1 took in the middle of
a frame is delivered at the same main-loop stage (`game/st_timing_stages.c`);
without a trace the hook returns at once.

| Library | M0 |
| --- | --- |
| LIBCD | reads the disc image (`.cue`/`.bin`/`.iso`). With a window a thread reads the whole image once at the start (`port/platform/disc_ahead.c`, `--disc-ahead 0\|1`), so that it is in the system's file cache and the game's own reads, which its pictures wait for, do not wait for a hard disk; `--disc-log` logs those waits, `--slow-disc 12,100` makes the image as slow as on one. The drive is stepped each vblank, 8 sectors per vblank (faster than the PS1's 2.5); XA audio sectors are skipped in real-time reads. As LIBCD does, the sync callback follows `CdlSeekL`, `CdlPause`/`CdlStop` and the acknowledge of a non-blocking `CdlReadN`/`CdlReadS`. `CdRead` leaves the drive in whole-sector mode (`CdlModeSize1`, as LIBCD's does to check the headers), and `CdGetSector` reads on through the drive's data FIFO from where the last call stopped (as LIBCD's DMA and PCSX-Redux do): the game's request ring takes each sector as header, data and EDC/ECC. With `--timing` a real-time read keeps the drive's rate and its data sectors go to the XA player's callback at the trace's `X` |
| LIBETC | `VSync`, `ResetCallback`, `StopCallback` |
| LIBAPI, LIBCARD | events and root counter callbacks; the BIOS's memory cards and their file system, slot 1 and slot 2 each on an image file (`--card`, `--card2`, `port/sdk/card.c`; with a window `card1.mcd` and `card2.mcd` in the data folder by default, headless none), else no card in the slot (every access times out) |
| LIBPAD | a digital pad on port 1: the keyboard and mouse and the first gamepad (`port/platform`, docs/CONTROLS.md), nothing when headless (but `--kbm-events`), or the presses of a schedule in the comparison build (`--input`, which wins) |
| LIBGPU | the VRAM store (`port/render/vram_store.c`): transfers with the PS1's wrapping and mask rules; `DrawOTag` and `DrawPrim` draw at once (the PS1 drew while the CPU went on; the game waits with `DrawSync` before it reuses a packet); `PutDrawEnv` sends the drawing area, offset, mode, window and background clear as GP0 words; `PutDispEnv` sets the area shown. With `--renderer native` the OTs and DrawPrim items are not drawn (the native renderer draws from frame records); fills, clears and transfers still are |
| LIBSND, LIBSPU | (M1) retail's Psy-Q 4.2 voice manager over the SPU of `port/spu`: register writes deferred to the once-per-vblank flush, retail's voice allocation, volume and pitch math, key status, reverb, VAB loading (`SsVabOpenHeadSticky` takes the first free slot, `SsVabTransBodyPartly` returns -2 until the body is all sent). docs/AUDIO.md |
| LIBPRESS (MDEC) | stubs |
| LIBGTE, DMPSX | the C GTE (`port/gte`): every COP2 command bit-exact, LIBGTE as literal translations of the retail routines. The game's DMPSX macros store into `POLY_*` members by name (`STGTE_HAVE_LIBGPU`), and `RCpoly*` link primitives into the OT with the same 24-bit link as `setaddr` (`stgte_prim_addr`, set by `ResetGraph`) |

Each stub counts its calls (`PORT_STUB()`); the counts print at exit.

Where the port stands in for the BIOS (`rand`, the memory card and its file
system, the card's timing), the reference is OpenBIOS, the BIOS of the
PCSX-Redux build the M0 comparison runs against, not a Sony BIOS: the
comparison starts `rand` from OpenBIOS's seed (`--rand-seed 0`) and replays
OpenBIOS's card timing. Where OpenBIOS strays from what psx-spx documents for
Sony's BIOS in a way nothing in the game reads (`_card_clear`'s frame 63), the
port follows Sony's.

## 64-bit

- The decomp's own changes, spelled so retail compiles them as before (the
  port overrides the headers): `kf/lib/abi.h` (effect_spawn's variadic
  argument words, a pointer used as an integer address, pointers returned
  as `int`, a value returned in v0 without `return`, `ui_draw_image`'s CLUT
  and the FDAT overlays' `creature_choose_action` wake range (a creature
  spawned dormant has no script on its first pass: areas 5, 9 and 14) read
  through NULL as `KF_NULL_READ`, the card screen's busy waits as
  `KF_BUSY_WAIT`, one vblank per pass in the port, and `effects_run`'s
  definition address for the effect kinds from 176 up, which have none and
  which nothing reads, as `KF_PAST_END_ADDRESS`: the port's
  `port_unread_record`, poisoned in the ASan builds; the indices retail does
  not check, as `KF_CARD_INDEX` (a card file's number and area),
  `KF_LIST_ROOM` (a card's files, the visible list), `KF_UNCHECKED_STORE`
  and `KF_PAST_END_RECORD`: [SANITIZERS.md](SANITIZERS.md), F1 to F4) and
  `game/creature/creature_types_load.h` (the area file's creature type
  records hold 32-bit script offsets; the port converts them to its own
  `CreatureType`, `game/st_creature_types.c`).
- Retail merged two COMMON globals (`game_exit_request`,
  `overlay_area_hooks`); the port links with `--allow-multiple-definition`
  and the `st_duplicates` test keeps any other duplicate out.

Known gaps:

- Ordering table links are 24-bit (`setaddr`, `addPrim`, and the game's own
  `mesh_set_ot`: the low 24 bits of the address). The reference renderer
  (`port/gpu/gpu_link.c`) maps a link back to the host address in the
  program's image, the main-RAM arena or the drawing caller's stack whose
  low 24 bits it holds; the nearest wins if two regions offer one (counted;
  none seen). The M2 renderer does not use the OT.
- About 35 places cast a primitive or creature pointer to a 32-bit integer
  (mostly OT linking, also `effect_random_offset`'s seed and
  `player_kill`'s unused argument); they compile with a warning.
- About 89 of the decomp's `KF_RETAIL_LAYOUT` asserts (on some 19 ST.EXE
  types) do not hold on 64-bit (pointer members); the macro passes them
  there. Of the types filled from disc or card bytes, only CreatureType has
  pointers, and it is converted. The startup member (FDAT 480) also fills the
  pointer-free leading arrays of three tables that hold pointers further on;
  measured: `vis_table_b.types` 7,200 bytes (exactly records 0..299),
  `effects.defs` 4,080 of 4,224, and `vis_table_c.types` 13,824 bytes into a
  13,816-byte array: 8 bytes spill into `entries[0]` (its item and block, then
  in retail the low word of its animation pointer, in the port padding), in
  retail as well; `ground_items_clear` resets the entry before use. Save data
  (StSaveData, CardHeader) has no pointers; a real save and load is not yet
  compared with retail.
- `texanim_start`, `world_run_frame` and `main` fall off their end in
  retail; their values are unused.
- `player_update_walk` copies an unset local (`v.vy`) into the GTE's V0 each
  frame, as retail does. Only the unused Y result depends on it, but the
  GTE's register trace then differs between Windows and Linux builds (with
  that one value fixed, a 2000-frame trace of 7.5M commands is identical on
  both).
