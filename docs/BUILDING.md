# Building

The port compiles the decomp's C (the `decomp` submodule) as a native 64-bit
program. It needs your own copy of the game disc to run; nothing from the
disc is built in.

## Requirements

- CMake 3.21 or later and Ninja.
- clang (Windows: an llvm-mingw toolchain, which brings `llvm-nm` and
  `llvm-objcopy`; Linux: clang or gcc with `nm`/`objcopy` or their LLVM
  versions).
- git, for the submodules: the decomp, and Verdot (`third_party/verdot`), whose Zeptar classes mods' scripts use. Scripts
  also need Verdot's `libverdot` (`third_party/verdot/runtime` builds it), looked for in `out/verdot/linux` or
  `out/verdot/windows` (`ST_VERDOT_PREBUILT` names another folder); without it the game builds, with scripts off.
  The packages must have it (`packaging/mods.sh`; [PACKAGING.md](PACKAGING.md), The script engine).
- SDL3 (the window, OpenGL, input, sound). An installed SDL3 is used when CMake finds
  it; otherwise the build fetches the pinned release (3.2.30, checked by
  SHA-256): on Windows SDL's MinGW development package, whose `SDL3.dll` is
  copied beside the program; on Linux SDL's source, built static with the
  program (install the X11/Wayland/EGL development packages first for a
  window, and PipeWire/PulseAudio/ALSA's for sound; without them SDL has
  only its offscreen driver, enough for `--headless`). `-DST_SDL3_ARCHIVE=<file>` uses a local copy of the archive;
  `-DST_SDL3=OFF` builds without SDL3, headless only.
- OpenGL 3.3 or OpenGL ES 3.0 for the window.
- Vulkan's headers and `glslangValidator` for the Vulkan backend (`gpu = vulkan`, docs/VULKAN.md). On Windows
  `cmake/vulkan.cmake` fetches them when they are missing; on Linux it is then left out. `-DST_VULKAN=OFF` builds
  without it. Running it needs a Vulkan 1.1 driver.

## Steps

```sh
git clone --recurse-submodules https://github.com/verdite-project/shadow-tower-pc
cd shadow-tower-pc
cmake --preset windows-clang        # or linux-clang, linux-gcc
cmake --build out/windows-clang
```

The program is `out/<preset>/zeptar(.exe)`.

On Windows it is linked at a fixed base, `0x7ff600000000`, so that save states load at the same
addresses (docs/SAVE_STATES.md). `-DST_IMAGE_BASE=<hex>` picks another base, and
`-DST_IMAGE_BASE=ASLR` makes it relocatable. Use these for test builds: the game runs the same
either way.

The build compiles the decomp submodule as it is, at its pinned commit; the
port never edits it and carries no patches to it. A change the port needs in
the decomp source (one that keeps the retail build byte-identical) is made in
shadow-tower-decomp first, then the submodule is moved to it. After moving it,
rerun `tools/state-compare/gen_watch.py` (`tools/state-compare/README.md`).

## Building for Windows on Linux

With llvm-mingw's Linux release in `$LM` (its compilers are in `$LM/bin`):

```
cmake -G Ninja -S . -B out/windows-cross -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_C_COMPILER=$LM/bin/x86_64-w64-mingw32-clang \
  -DCMAKE_CXX_COMPILER=$LM/bin/x86_64-w64-mingw32-clang++ -DCMAKE_RC_COMPILER=$LM/bin/x86_64-w64-mingw32-windres \
  -DCMAKE_FIND_ROOT_PATH=$LM/x86_64-w64-mingw32 -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
  -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY -DVulkanHeaders_DIR=<Vulkan-Headers' own folder>/share/cmake/VulkanHeaders \
  -DSDL3_DIR=<SDL's MinGW package>/x86_64-w64-mingw32/lib/cmake/SDL3
```

Vulkan-Headers is installed in a folder of its own for this: from `/usr`, Linux's own headers would come with it. Without
`VulkanHeaders_DIR` the program is built with OpenGL only.

Wine runs the result, and `tools/scripts_test/run.py` with a small script that starts it.

## Running

```sh
out/windows-clang/zeptar --disc "Shadow Tower (USA).cue"
out/windows-clang/zeptar --disc "Shadow Tower (USA).cue" --headless --frames 300 --dump-frames shots --dump-every 30
```

The first opens a window and plays at the PS1's speed; the second runs
headless (no window, as fast as it goes) and writes every 30th frame shown as
a PNG. The picture is the native renderer's (M2, the default: [M2_CORE.md](M2_CORE.md)); with
`--renderer oracle` it is the temporary M1 reference renderer's, the PS1 GPU's work in software at its
own resolution, scaled 4:3 to the window ([RENDERER_ORACLE.md](RENDERER_ORACLE.md)), which the tests
and the state comparison name.

| Option | Meaning |
| --- | --- |
| `--disc PATH` | the disc image: `.cue` (with its 2352-byte `.bin`), `.bin` or a 2048-byte `.iso`. Or set `ST_DISC` |
| `--frames N` | exit 0 after N main-loop frames (the area's frame hook) |
| `--max-vblanks N` | exit 2 if N simulated vertical blanks pass first |
| `-v` | log each SDK stub's first call; `-v -v` also logs every CD command |
| `--no-audio` | no audio device (also implied by `--headless` and `ST_NO_AUDIO=1`); tests use it |
| `--dump-audio FILE` | write the sound as a 44,100 Hz stereo WAV, in step with the game's vblanks (docs/AUDIO.md) |
| `--spu-trace FILE` | write the SPU event trace (docs/AUDIO.md) |
| `--spu-oracle-clock` | render 735 SPU samples a vblank, PCSX-Redux's clock, instead of the PS1's 737.24 (tools/state-compare passes it; docs/AUDIO.md) |
| `--card FILE\|none` | the memory card in slot 1, a raw 128 KiB image (PCSX-Redux `.mcd`), created formatted when missing and written as the game saves. With a window the default is `card1.mcd` in the data folder (beside `settings.ini`: `%APPDATA%\zeptar`, `~/.local/share/zeptar`, or `ST_DATA_DIR`); headless runs (the tests, the comparison) have no card unless given one. `none`: no card (in slot 2 either, without `--card2`) |
| `--card2 FILE\|none` | the memory card in slot 2, as `--card`. With a window the default is `card2.mcd` in the data folder; headless none. `none`: no card in slot 2 |
| `--rand-seed N` | the BIOS `rand()` seed at start (default 1, Sony's BIOS; OpenBIOS, the comparison's reference BIOS, starts at 0) |
| `--headless` | no window and no real-time pacing; a hidden offscreen GL context (or Vulkan device, `--gpu vulkan`) when there is one (tests, dumps; the comparison options imply it) |
| `--dump-frames DIR` | write each frame the game shows (each `PutDispEnv`) as `DIR/frame_NNNNNN.png`: with the oracle the display area at 1x, with the native renderer its picture at its internal resolution |
| `--dump-every N` | only every Nth frame shown (default 1) |
| `--renderer native\|oracle` | what draws the picture: the native renderer (default) or the M1 reference renderer (the oracle: the tests and comparisons name it; also shown when the native renderer cannot start, without a GL 3.3 / GLES 3.0 context). `--render-scale N`, `--ps1-look`, `--render-filter nearest\|bilinear\|3point\|sharp\|bicubic`, `--texture-aa N` ([M2_TEXTURES.md](M2_TEXTURES.md)), `--render-debug vram`, `--render-settings FILE`, `--msaa N`, `--supersample N`, `--aspect A`, `--fov N`, `--window WxH`, `--fullscreen` ([M2_FEATURES.md](M2_FEATURES.md)), `--render-compare DIR`, `--draw-only PATHS`: [M2_CORE.md](M2_CORE.md), section 7. `--gpu gl\|vulkan`: the graphics API ([VULKAN.md](VULKAN.md)). In native mode `--dump-frames` writes the native picture at its internal resolution |
| `--load-state [VBLANK:]SLOT\|FILE` | load a save state at the start, or at that vblank ([SAVE_STATES.md](SAVE_STATES.md)) |
| `--save-state-at VBLANK:SLOT\|FILE[,...]` | save a state at the end of that vblank (headless bug reports, tests) |
| `--build-id` | print this build's id (a state loads only in the build that made it) and exit |
| `--quick-save-at VBLANK[:FILE]`, `--quick-load VBLANK\|[VBLANK:]FILE` | a save or load as F2 / F4 (the save slot's ring, or FILE), once in play |
| `--save-slot N` | play in save slot N (`saves/slotNN`; remembered in the settings file as `current_slot`) |
| `--saves` | the port's Load and Save screens in place of the memory card screen, headless too (tests; with a window they are the default) |
| `--saves-pick VBLANK:WHAT[,...]` | a choice on the Load or Save screen at that vblank: `new`, `back`, `quick`, `newest`, `qN`, `sN` (tests) |
| `--quick-image-only` | quick loads use the save image even when this build's exact state is beside it |
| `--teleport [VBLANK:]AREA[:PLACE]` | warp to arrival point PLACE (from 1) of AREA once in play |
| `--teleport-to AREA:X:Y:Z:HEADING` | warp to an exact place once in play (4096 a cell, y down; 4096 a turn) |
| `--area-export AREA\|list:DIR` | write an area's lists and models for the editor, then exit ([AREA_FILES.md](AREA_FILES.md)) |
| `--invincible` | no HP lost and no death, this run only ([GAMEPLAY.md](GAMEPLAY.md), "Cheats") |
| `--enemies-ignore` | creatures never notice the player, this run only |
| `--infinite-mp`, `--move-speed 25..200` | the cheats of those names, this run only |
| `--film-mode`, `--hide-hud`, `--hide-hands`, `--freeze-world`, `--slow-motion 25..100` | the filming cheats, this run only ([GAMEPLAY.md](GAMEPLAY.md), "Filming") |
| `--give LIST` | once in play: `equipment`, `items`, `stats`, `repair`, `restore` or `all`, comma separated |
| `--cheat-test STEP[,...]` | the cheats' tests' steps in play |
| `--press VBLANK:KEY[,...]` | press a save, load or teleport key (F2 F4 F9 F10, `S-F9`) at that vblank (tests) |
| `--ui-open TAB`, `--ui-shot TAB@VBLANK[,...]`, `--ui-shot-dir DIR`, `--ui-set VBLANK:KEY=VALUE[,...]` | the F1 menu open, its pictures headless, a setting changed as it does ([F1_MENU.md](F1_MENU.md)) |
| `--cinematic-camera` | the Cinematic Camera cheat on for this run ([F1_MENU.md](F1_MENU.md)) |
| `--cinematic-log` | log the camera and the player at every tick of a flight |
| `--cinematic-path FILE`, `--cinematic-path-seconds 1..120`, `--cinematic-sway 0..100` | the camera path's marks from and into FILE instead of the area's own, its time, the hand's sway ([F1_MENU.md](F1_MENU.md)) |
| `--cinematic-test STEP[,...]` | flights without keys (tests), each step at the first tick in play from vblank V: `V:fly`, `V:at:DX:DY:DZ:YAW:PITCH` (the camera put there, from the player's eyes; 4096 a turn), `V:zoom:STEPS`, `V:play` (the camera path), `V:land` (Land Here), `V:end`, `V:off` (the cheat off) |
| `--automap`, `--automap-cheats`, `--automap-shot full@VBLANK\|mini@VBLANK[,...]`, `--automap-shot-dir DIR`, `--automap-level N` | the automap on, its cheats, its pictures headless ([AUTOMAP.md](AUTOMAP.md)) |
| `--automap-dump DIR[@VBLANK]` | every area's automap floor plan from the disc as pictures, then exit ([AUTOMAP.md](AUTOMAP.md)) |

Controls: the keyboard and mouse, and a gamepad in SDL's standard layout as the PS1 pad (left stick as the
d-pad), all at once. The full table, rebinding (`settings.ini`'s `[controls]` section) and mouse look are in
[CONTROLS.md](CONTROLS.md). The
defaults (the Verdite ports' standard):

| Does | Keyboard / mouse | Gamepad |
| --- | --- | --- |
| walk, step sideways | W S, A D | d-pad, left stick; L1 / R1 |
| turn, look | the mouse; Left Right, PageUp PageDown or I K | d-pad; L2 / R2, the right stick |
| right hand (attack), left hand | Space or left button, Left Ctrl or right button | triangle, square |
| a hand's magic | 1 / 2, the side buttons | circle, then the hand |
| swap a hand with its reserve | R / T, the wheel | cross, then the hand |
| examine, take, confirm | E, middle button | cross |
| quick items / cancel, the menu, pause | X or Backspace, Tab or Escape, Return | circle, select, start |
| item stats (item screens), the map | X, M | square, |
| let the mouse go / take it back | F8 (or click) | |

F11 or Alt+Enter toggles full screen; in a developer's build (no `ZEPTAR_VERSION`), F12 switches between the native and oracle renderers (for debugging; not saved; a release has no F12); holding the backtick (`` ` ``) or a controller's R3 (both can be rebound) runs the game at 5 times its speed. F1 (or a controller's L3 + R3)
opens the settings menu, which also has the save states and the teleport ([F1_MENU.md](F1_MENU.md)).
Closing the window ends the run.

Save states and quick saves ([SAVE_STATES.md](SAVE_STATES.md)); a line at the top left says
what happened:

| Key | Does |
| --- | --- |
| F2 | save into the save slot's last three: a quick save (`saves/slotNN/quick/qN.stquick`, survives updates) and the exact state beside it (`qN.ststate`) |
| F4 | load the newest of them: the exact state if this build made it with that save, else the quick save |
| F9 / Shift+F9 | pick the next / previous teleport target (shown on screen) |
| F10 | teleport there |

The comparison with the retail game in PCSX-Redux (`tools/state-compare/README.md`) is test-only. It
is compiled only with `-DST_STATE_COMPARE=ON`, which the `windows-clang-compare` and
`linux-clang-compare` presets set (output in `out/<preset>-compare`). That build compiles ST.EXE's
units with `-finstrument-functions` (the timing replay counts the main loop's stages) and adds the
input replay, the state capture and the timing replay. A normal build has none of them: no
`-finstrument-functions`, no `__cyg_profile_*` symbols, and the options below are rejected. They are:

| Option | Meaning |
| --- | --- |
| `--input FILE` | press pad 1's buttons from a PCSX-Redux schedule (`<frame> press <BUTTON> <frames>` lines) |
| `--input-sync F`, `--input-delay D` | the schedule frame of the first main-loop frame; a shift in vblanks |
| `--state-out FILE` | write each main-loop frame's state hashes (one per watched entity) |
| `--state-full A:B` | also write every watched value of frames A..B to `FILE.full` |
| `--timing FILE` | replay the PS1's timing from a PCSX-Redux trace (`timing.txt`) |
| `--timing-log` | log each replayed timing event (twice: also each main-loop stage) |
| `--vram-out DIR`, `--vram-every N` | write the whole VRAM every Nth captured frame (default 10), for `tools/frame-compare` |
| `--fe-vram-out DIR`, `--fe-vram-every N` | write the whole VRAM every Nth front-end frame (default 10), for `frontend_compare.py` |
| `--vram-frames F1,F2,...`, `--vram-frames-out DIR` | write the whole VRAM at those schedule frames, for `frontend_compare.py` |

There is no audio yet. At exit the program prints the SDK stubs the run
called, with counts (and with `-v` the reference renderer's primitive census). A crash prints the
exception, the program offset and a backtrace; `tools/symbolize.sh <program>
<offset>...` names the offsets.

## Tests

```sh
cmake -B out/windows-clang -DST_TEST_DISC="path/to/Shadow Tower (USA).cue"
ctest --test-dir out/windows-clang --output-on-failure
```

`-DST_TEST_DISC_JP="path/to/Shadow Tower (Japan).cue"` (or `ST_DISC_JP`) adds the `japanese_*` tests: the disc check,
the names, and every program run with the Japanese disc (docs/DISCS.md).

Without a disc (no `ST_TEST_DISC` or `ST_DISC`, or the file is missing), the tests that need it are
still registered and report themselves skipped. CI (`.github/workflows/ci.yml`) runs this way: it
builds linux-gcc, linux-clang, windows-clang and linux-clang-compare on every pull request and on
main, runs ctest on each, and checks that the normal build holds none of the comparison build's code.

The `linux-clang-asan` and `windows-clang-asan` presets build with AddressSanitizer and UBSan,
including checks on the game's own heaps; `tools/sanitizers/tour.py` plays every area headless on
them ([SANITIZERS.md](SANITIZERS.md)). `tools/fuzz/fuzz.py` plays at random from a seed and repeats what it
found, and the files a player can have are fuzzed one by one ([FUZZING.md](FUZZING.md)).

- `image_layout`: every overlay's renamed globals lie between its image
  markers, so resetting an overlay covers all of its data.
- `st_duplicates`: ST.EXE's objects define no global twice except the two
  retail merged as COMMON symbols.
- `boot_headless` (with `ST_TEST_DISC`): boots and runs 300 main-loop frames
  with `--headless`.
  On Linux under WSL give it a copy of the disc on the Linux filesystem.
- `st_gpu_test`, `st_libgpu_test`: the reference renderer's unit tests, and LIBGPU's
  `ClearImage`/`ClearImage2` on it (a whole-VRAM clear clears 1023x511, as Psy-Q's `_clr`).
- `st_audio_test`: the sound's clocks (XA through the CD input without a gap,
  the device fed without drops or underruns; never opens a device), and with
  `ST_TEST_DISC` `frontend_{str,title,optxt}_audio`: the boot movies, the
  title music and the opening text dumped and checked by `st_wav_check` (sound
  at the expected level, no click) (docs/AUDIO.md, "Clocks").
- `state_*` (with `ST_TEST_DISC`): save state round trips: a run saves at two vblanks, a second
  run loads the first state and saves at the second vblank, and `st_state_tool same` finds the
  same game (area 0, an area change, a creature attacking, an overlay switch, the front end; the
  menu with the input replay in the comparison build); `state_audio`: no click where a state
  loads in the title music; `quick_image`: a quick save loaded from its save image
  ([SAVE_STATES.md](SAVE_STATES.md), "Tests"). `st_osd_test`: the on-screen line.
- `shop_warp_back_{44,45,46}` (with `ST_TEST_DISC`): a teleport into a shop; its keeper sends the new
  character away and the warp back must come back to area 0 (it hung after the XA line); in the
  comparison build also `tablet_warp`, the tablet in area 5 to the shop and back by `s_tablet`'s presses.
- `st_render_test`: the native renderer's core (dirty VRAM tiles, tick factor, records, order) and,
  with a GL context (skipped otherwise), native against the oracle on synthetic primitives at 1x in
  the PS1 look; with `ST_TEST_DISC`, `boot_headless_{oracle,native}`, `render_native_dump`,
  `render_compare_none` (the in-game comparison; in the comparison build both pictures black with
  `--draw-only none`), `state_{area0,combat}_native` ([M2_CORE.md](M2_CORE.md), section 8).
- `st_automap_test`, `automap_dump` (with `ST_TEST_DISC`): the automap's floor plans, from synthetic parts and from
  every area of the disc; `automap_shot_{native,oracle}`, `automap_off`, `automap_keys`,
  `state_automap{,_keys}`: its views, its keys, and the game unchanged by it ([AUTOMAP.md](AUTOMAP.md), "Tests").
- `st_render_test_vulkan_{gpu,llvmpipe}`, `st_render_test_gl_vs_vulkan`: the same suite on the Vulkan backend with
  the validation layer, and every picture of it against GL's; with `ST_TEST_DISC`, `vulkan_*`
  ([VULKAN.md](VULKAN.md), section 4).
- `st_gte_test_gte`, `st_gte_test_libgte`: the C GTE's and LIBGTE's unit tests
  (`port/gte/tests`).
- `st_gte_test_libgte_retail`: LIBGTE's generated lookup tables against your
  own `ST.EXE`/`VS.EXE`, when `ST_RETAIL_EXE`/`ST_RETAIL_VS_EXE` are set in the
  environment; it passes without checking otherwise.

The GTE's differential harnesses (against verditeST's `Gte.cs` and the retail
LIBGTE code) are not part of the build: see `tools/gte-verify/README.md`.
