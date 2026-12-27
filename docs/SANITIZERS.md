# Sanitizer builds and the sanitizer tour

AddressSanitizer and UndefinedBehaviorSanitizer builds of the port. They check the host's own memory
and also the PS1's: the main-RAM arena, the Psy-Q heaps on it, the game's block heap and the scratchpad.
The tour (`tools/sanitizers/tour.py`) plays a fixed set of runs headless and fails on any new
report. These builds are for testing only and run about three times slower than a normal one.

## Building and running

| Preset | OS | Notes |
| --- | --- | --- |
| `linux-clang-asan` | Linux, clang | `-fsanitize=address,undefined` and `ST_STATE_COMPARE=ON` |
| `windows-clang-asan` | Windows, llvm-mingw clang | the same; `libclang_rt.asan_dynamic-x86_64.dll` (in the toolchain's `bin`) must be on `PATH` |

```sh
cmake --preset linux-clang-asan -DST_TEST_DISC="path/to/Shadow Tower (USA).cue"
cmake --build out/linux-clang-asan
ctest --test-dir out/linux-clang-asan --output-on-failure
out/linux-clang-asan/zeptar --disc "path/to/Shadow Tower (USA).cue" --headless --no-audio --start st
```

The presets set `ST_STATE_COMPARE=ON` so that the tour can use `--input`, `--poke` and the schedules.
`ST_SANITIZE` (any `-fsanitize=` list) also works on other presets. A normal build is the same as
before; everything described below exists only under `PORT_ASAN` (`port/include/port/asan.h`).

The program's defaults (`port/platform/asan.c`):

- ASan: `detect_leaks=0`, `detect_stack_use_after_return=0`, `detect_odr_violation=2` (1 on Windows, where
  VS.EXE's tentative definitions, A2's kind, are all registered twice),
  `halt_on_error=1`. The builds use `-fsanitize-recover=address`, so `halt_on_error=0` collects every
  report of a run.
- UBSan: `print_stacktrace=1`, `halt_on_error=1`, and `suppressions=` pointing at
  `tools/sanitizers/ubsan.supp`.
- `ASAN_OPTIONS` and `UBSAN_OPTIONS` add to these defaults and override them. On Windows the
  sanitizer runtime is a DLL and does not see the program's UBSan defaults, so name the suppressions
  in `UBSAN_OPTIONS`; the tour and ctest already do.

Under the sanitizer presets, ctest runs every test with `halt_on_error=0`. The findings that are
still waiting on a decomp pin (below) would otherwise end the runs that reach them. `cap_30`, `cap_30_ps1` and
`slow_picture` are disabled there: they measure the game against the clock, which this build is too slow for.

## What the port changes for ASan

- **Addresses.** The arena moves to `0x500000000000` and the game's fiber stack to `0x500100000000`.
  The usual fixed addresses fall inside ASan's shadow on x86-64. This applies on both OSes.
- **Fiber switches.** They are annotated with `__sanitizer_start/finish_switch_fiber`.
- **Bulk copies of PS1 memory** go through uninstrumented copies (`port_asan_copy`, `port_asan_fill`).
  These are the save-state buffers, the images' pristine data and the stack. They cross the
  globals' redzones and the poisoned heap space by design.
- **Shadow after a state load.** The shadow is not part of a state, so after a load it is rebuilt
  from the allocators' own bookkeeping (`port_asan_resync`).
- **Overlay renaming** (`cmake/overlay_rename.cmake`) leaves the runtimes' symbols alone:
  `__asan_*`, `__ubsan_*`, `__sancov_*` and the section bounds. `__odr_asan_gen_X` follows its
  global's new name, so every global is registered once.
- **COFF globals.** On Windows, `-mllvm -asan-globals-live-support=0` stops ASan from giving each
  global a section of its own. The linker would sort those sections by name and break the image
  markers (the `image_layout` test).
- **The OT walker** (`port/gpu/gpu_link.c`) bounds its candidates by the program's .data and .bss
  (`port_image_data_range`) and skips poisoned ones.
- **Allowed duplicate symbols.** `st_duplicates` ignores the sanitizers' own symbols.

## The game's allocators

| Memory | How it is checked |
| --- | --- |
| Arena (main RAM) | Poisoned at start and after every state load, except the overlay area. A disc read writes whole sectors, so the overlay area is open up to its size rounded up to 2 KB. |
| Psy-Q heap (`port/sdk/heap.c`: `malloc`, `free`, `InitHeap`) | Each block has a 96-byte header: size, state, magic, requested size, the allocating and freeing callers (3 PCs each), and a serial number. The header doubles as the left redzone; a 32-byte redzone follows the data. Free space and headers are poisoned. Freed blocks wait in a FIFO quarantine of 256 KB, so use after free is caught. A double free or a free of a pointer that is not a block is reported with a stack trace. ASan's own reports describe the block an address falls in (callers, serial, freed or not). |
| Block heap (`model_heap`; decomp `heap.c` and `memory.c`) | The 14 `heap_*` functions are wrapped (`-Wl,--wrap`, `game/st_asan_heap.c`). While the heap's own code runs, the heap is open. Afterwards the 16-byte headers, the end header and free blocks' data are poisoned, and used, loading and releasable blocks' data is open. Before `heap_init`, `model_heap` is scratch (FDAT member 480), so it stays open, and again whenever ST.EXE's image is reset. The wrapper depth goes into the state as section `asan`. |
| Scratchpad | The part past the largest record the game lays over it is poisoned. The port's buffer is larger than the PS1's 1 KB. |
| Static buffers | Globals get compiler redzones. The exception is the visibility tables (A1 below), which retail fills in one copy. |

## Suppressions, with evidence

A suppression is only for proven retail behaviour that stays harmless in the port's layout.

`tools/sanitizers/asan_ignorelist.txt` (compile time, no redzones):

- **A1:** `vis_records`, `vis_source_masks`, `vis_axis_masks`. `area_load_update` fills all three
  with one `copy_words(vis_records, cd_file_buffer, 0x3e00)`: 0x1800 + 0x8000 + 0x6000 bytes, the
  arrays back to back. The normal build lays them out the same way (checked with `nm`). With
  redzones between them the masks shifted, and the player died at frame 47.
- **A2:** `game_exit_request`, `overlay_area_hooks`. Two tentative definitions each, merged as
  retail's COMMON symbols were (`--allow-multiple-definition`, `st_duplicates`). ASan would register
  both copies and report an ODR violation on Windows.

- **A3:** `arena_model_0`, `packet_buffers` (VS.EXE). `match_load_resources` reads the creature names
  into `arena_model_0`, 20,000 bytes, and on into `packet_buffers` right after it, as on the PS1 (both are
  one unit's, `vs.bss_file_packet_buffers`; checked with `nm` in the Linux and Windows builds).
- **A4:** `requested_items`, `requested_item_2p`, `round_wins`, `round_wins_2p` (VS.EXE). Loops over the
  two players read the second word as `[1]` of the first; each pair is one unit's, back to back (`nm`).

`tools/sanitizers/ubsan.supp` (at run time):

- **U1:** `bounds:ground_items_clear`. It clears `collected_bits[0..9]`, one word past the 9-word
  array, into `model_slots[0..3]`. `item_model_slots_clear` sets those to 0xff right after.
- **U3:** `bounds:world_draw_objects`, `bounds:world_draw_ground_items`.
  `scratch.model_needed[40]` is indexed by model id (up to 332) and runs over the scratchpad's later
  fields, as `game/core/scratch.h` documents. There are no pointers there in the port.
- **U4:** `function:cd_request_sync_callback`, `function:objects_load`, `function:item_add`, `function:item_use`,
  `function:player_examine` (the area's hooks), `function:cd_queue_sync_callback`
  (VS.EXE's copy of the first). Callbacks are stored as one
  function type and called through a cast to their real type (the CD request's done callback; the
  area's `load_object` hook, which is `area_hook_none`). Harmless in the host's calling convention,
  as on the PS1.
- **U5:** `bounds:hud_draw_round_wins` (A4's second word) and `bounds:sound_play_tone` (VS.EXE), whose
  search for a free voice ends by reading `voice_status[-1]`, the byte before the 24 states.
- **U6:** `bounds:menu_attribute_points_run` walks `base[2][7]` and `bonus[2][7]` as `[0][0..13]`, the two columns back
  to back. `bounds:player_compute_derived_stats` reads `attributes_clamped[14..16]` for a magic of the last three
  elements: the first three of `attribute_bonuses_clamped`, the next row of the same struct, as on the PS1 (the figure
  is retail's; `port_hook_fix_magic_attack_display` corrects what EQUIP INFO shows).

These were known before and did not show up here: `KF_NULL_READ`, `KF_PAST_END_ROW` (END.EXE's
`staff_page_frames`) and the 8 bytes of `vis_table_c.types` that spill into `entries[0]`
(ARCHITECTURE.md). The port's macros make them safe, and an in-struct spill is no ASan finding.

`tools/sanitizers/known.txt` lists findings fixed elsewhere, or still open. The tour lists them as
"known" and does not fail on them. Remove a line once the decomp pin moves past its fix.

- **K1:** `loading_screen_show` reaches `draw[255]` and `draw[-254]` before the first `gfx_flip`
  (retail). ASan reports a global overflow in `PutDrawEnv`. Fixed by decomp PR #25
  (`KF_DRAW_INDEX`; the port's macro is ready).
- **K2:** `menu_equip_info_draw_slots` reads `vis_table_c.types[0xffff]` for an empty left hand or
  its reserve. That is 2.8 MB past the table. On the PS1 the address wraps in RAM's mirror to
  0x8008780a, a zero byte of library .data. Fixed by decomp PR #27 (`KF_PAST_END_RECORD`: a zeroed
  record; the port's macro is ready).

Found by the fuzzer ([FUZZING.md](FUZZING.md)), retail's as well, fixed in the decomp pin of this branch (the macros
are `kf/lib/abi.h`'s; on the PS1 each is what retail does):

- **F1:** `creature_take_damage` (`creatures.c:95`) marks the kind of a creature it kills in `creature_kind_bits[1]`.
  A creature of no kind (0xffff) set a bit 2047 words past it. `world_objects.c` skips that kind for the kinds met. Now
  it marks nothing (`KF_UNCHECKED_STORE`).
- **F2:** below the map (cell y 128 and more) `vis_collect_sources` read the next axis's masks. The records it then
  found could be more than `vis_lists.visible` holds (`vis_build_visible`). Now a cell outside the map has an empty
  mask (`KF_PAST_END_RECORD`), and both lists stop at their room (`KF_LIST_ROOM`): 128 sources and 256 visible blocks.
  Seen after a cheat had moved the player out of the map; whether play alone can fall that far is not known.
- **F3:** `sound_key_on` kept the sound's id in `voices[-1]` when `SsUtKeyOn` found no voice or no tone. That is the
  end of `sound_state.keys`, which the next sound overwrites. Now it is not kept (`KF_UNCHECKED_STORE`).
- **F4:** a damaged or made-up memory card on the game's card screens, versus mode's as well. `card_read_directory` took
  the two characters after `BASLUS-00863FS_ST` as a number without a check (`used[n]`, 8 long), and more than 7 such
  files ran past `CardDirectory.files`. `card_draw_file_list` took the area in a file's title without a check
  (`titles[]`, 48 long). Both could crash the port; no card the game wrote did. Now the first 7 files are listed, an odd
  number counts as 0 (`KF_CARD_INDEX`), and a file of an area that is not there says "DATA IS CORRUPTED". The test is
  `card_screens`.

Fixed in the decomp pin of this branch:

- **`effects_run`** formed `&effects.defs[kind]` for kinds 214..242 (UBSan bounds, 9 legs: creature
  spells in areas 3, 12, 13, 18, 21, 23 and 24). The kinds from 176 up are the drawn parts of
  creature spells and the drain/wound timers, and they have no definition. The common data fills
  `defs[0..169]`. On the PS1 their address lands in `effects.slots` (slot 10 +0x20 to slot 18).
  Nothing reads it: `effect_emit` is the only reader of `effects.def`, and `effect_update` reaches
  it for kinds below 176 only. The port's `StEffect` is 112 bytes instead of 88, so the same index
  lands elsewhere (slot 8 +0x10 to slot 14 +0x10). That address is unread too, so the game played
  the same on both. Decomp PR #28 (`KF_PAST_END_ADDRESS`) gives the port `port_unread_record`
  there. The ASan builds poison it, so a read through it would be reported. The 9 legs run
  clean with it.

## The tour

```sh
python3 tools/sanitizers/tour.py --exe out/linux-clang-asan/zeptar --disc "path/to/Shadow Tower (USA).cue" \
    --runs tools/state-compare/runs --card path/to/blank.mcd --out tour-out -j 12
```

The legs are headless and silent (`--list` names them all):

- **Front end:** a fresh boot (movies, AGETEC logo, title, new game, opening text, ST.EXE, a walk and
  an attack); the title left idle until its attract movie; END.EXE to the title.
- **Every arrival point of every area:** 64 points in 36 areas. Each leg walks, turns, attacks with
  both hands, looks up and down, strafes and idles. It then leaves the area: either by teleport to
  the next area, or by what happened first (a door's warp, the player's death, a shop's talk or
  menu). The quick-save code logs why a teleport waits.
- **F2 and F4** (a save and its exact state's load) at six of those points.
- **A death** in area 20 and the game over screen.
- **Save and quick-save keys** during and after an area change.
- **The 15 recorded schedules** (with `--runs`): idle, move, main, walk, area, area5, death,
  combat, items, soak, card (LOAD DATA), equip_info, menus (the pause menu pages), tablet (shops and
  the tablet warp), end. Each must still match its retail PCSX-Redux run. The front end must match
  too, except the known last frames of STR.EXE's movie.

A leg fails on an unexpected exit, on a missing expected line, or on a sanitizer report not in
`known.txt`. Every distinct report, with the legs that hit it, is written to `findings.txt`. The tour
also runs on a normal `*-compare` build (no reports expected) and on `windows-clang-asan`, without
`--runs`.

Not reached by the tour: casting magic, a save point and a card save in play. The card is only
covered by s_card's LOAD DATA.
