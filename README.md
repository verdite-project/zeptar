# shadow-tower-pc (working name)

A native PC port of **Shadow Tower** (PS1, SLUS-00863), built from the matching decompilation at [verdite-project/shadow-tower-decomp](https://github.com/verdite-project/shadow-tower-decomp) (included as the `decomp` submodule).

No game data is included. You need your own copy of the game disc.

## Goals

- The decomp's C compiled natively as a 64-bit program, with no emulation of PS1 hardware.
- A native renderer driven by the game itself, not by emulating the PS1 GPU: high resolution, widescreen, longer draw distance, and high frame rates with interpolation over the game's 20 Hz logic.
- Modern behaviour on by default, with a switch back to the original look where it matters.
- Windows and Linux.

## Plan

| Milestone | Scope | Gate |
|---|---|---|
| M0 | Native 64-bit build of ST and the 36 map overlays; C geometry (GTE) math; SDK replacements (CD, pad, memory card, timing) | Boots headless; per-frame game state matches the PCSX-Redux reference runs |
| M1 | Temporary reference renderer (walks the original ordering table at 1x); sound; STR movies | Playable; screen-by-screen comparison against the original. Deleted after M2 |
| M2 | Native renderer driven by the game: world, models, then 2D/HUD/menus/fades; widescreen, draw distance, interpolation | Nothing draws through the M1 path |

Versus mode (VS.EXE) comes after the main game.

## Status

M0 is done, except a real save and load, which is deferred. ST.EXE and the 36 map overlays build from the unedited decomp submodule (no patches) as one native 64-bit program, on Windows (clang) and Linux (clang, gcc), and run headless and silent. Its game state matches the retail game frame by frame in PCSX-Redux on every recorded schedule: standing, walking, an area change, combat, item pickup and the menus, death and game over, the memory card's LOAD DATA screen, and a 15,000-vblank soak from power-on ([tools/state-compare/README.md](tools/state-compare/README.md)). The reference BIOS is OpenBIOS (PCSX-Redux's), not Sony's. No schedule reaches a save point yet, so writing a save and loading it back has not been compared with retail.

M1, front end and movies: the port runs STR.EXE, TITLE.EXE, OPTXT.EXE and END.EXE in PSX.EXE's order (VS.EXE not yet), with an MDEC model, STR streaming at the 2x drive's rate and XA audio ([docs/FRONTEND_AND_MOVIES.md](docs/FRONTEND_AND_MOVIES.md)). The front-end programs' frames match retail on the recorded schedules except the end of STR.EXE's movie, whose frame pacing differs; movie pixels differ from PCSX-Redux's MDEC by rounding (mostly 1). The movies show in 24-bit colour on the reference renderer, and their XA sound plays through the SPU's CD input.

M2, the native renderer, draws every picture the game makes and is the default since 2026-12-06 (widescreen, MSAA, texture filtering, lighting options, high frame rates; the F1 menu and `settings.ini`: [docs/M2_FEATURES.md](docs/M2_FEATURES.md)). The M1 reference renderer stays selectable with `--renderer oracle` for the tests and the comparison with retail until it is deleted. A `settings.ini` written by an earlier build says `renderer = oracle` only because that was its template's default: it is read as native ([docs/M2_FEATURES.md](docs/M2_FEATURES.md), "The format's version").

Save states (F5/F7, exact, for the build that made them), quick saves that survive updates (F2/F4) and a teleport to any area's arrival points (F9/F10, `--teleport`): [docs/SAVE_STATES.md](docs/SAVE_STATES.md).

The game's own area, world, creature and item names are decoded from the disc's STAT.T at run time for host-side labels (`port/include/port/names.h`, `--dump-names FILE`): [docs/NAMES.md](docs/NAMES.md).

Unlock with keys you carry (`auto_key`, on by default; the F1 menu's Gameplay tab): examining a door, gate or mechanism locked with a key in the bag uses the key on it as the item menu would, through the game's own `item_use`: [docs/GAMEPLAY.md](docs/GAMEPLAY.md).

The native renderer draws through OpenGL 3.3 / GLES 3.0 (default) or Vulkan 1.1 (`--gpu vulkan`, the same pictures): [docs/VULKAN.md](docs/VULKAN.md).

See [docs/BUILDING.md](docs/BUILDING.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
