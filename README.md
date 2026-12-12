# Zeptar

Zeptar is a native PC port of **Shadow Tower** (PS1, SLUS-00863), built from the matching decompilation at [verdite-project/shadow-tower-decomp](https://github.com/verdite-project/shadow-tower-decomp) (included as the `decomp` submodule).

No game data is included. You need your own copy of the game disc.

## Goals

- The decomp's C compiled natively as a 64-bit program, with no emulation of PS1 hardware.
- A native renderer driven by the game itself, not by emulating the PS1 GPU: high resolution, widescreen, longer draw distance, and high frame rates with interpolation over the game's 20 Hz logic.
- Modern behaviour on by default, with a switch back to the original look where it matters.
- Windows and Linux.

## Plan

| Milestone | Scope | Gate | State |
|---|---|---|---|
| M0 | Native 64-bit build of ST and the 36 map overlays; C geometry (GTE) math; SDK replacements (CD, pad, memory card, timing) | Boots headless; per-frame game state matches the PCSX-Redux reference runs | Done |
| M1 | Reference renderer (walks the original ordering table at 1x); sound; STR movies and the front end | Playable; screen-by-screen comparison against the original | Done |
| M2 | Native renderer driven by the game: world, models, then 2D/HUD/menus/fades; widescreen, draw distance, interpolation | Every picture drawn natively; native is the default | Done |

Versus mode (VS.EXE) comes after the main game.

## Status

The plan is done: M0, M1 and M2 are finished, and the game is playable on Windows and Linux. Work now is quality-of-life features and fixing bugs as they turn up in play.

**Accuracy.** ST.EXE and the 36 map overlays build from the unedited decomp submodule (no patches) as one native 64-bit program, on Windows (clang) and Linux (clang, gcc). Its game state matches the retail game frame by frame in PCSX-Redux on every recorded schedule: standing, walking, area changes, combat, item pickup and the menus, death and game over, the memory card's LOAD DATA screen, and a soak from power-on ([tools/state-compare/README.md](tools/state-compare/README.md)). CI runs the comparison on every pull request. The reference BIOS is OpenBIOS (PCSX-Redux's), not Sony's. Saving at a save point and loading it back works in play, but no recorded schedule compares it with retail yet.

**Front end, movies and sound.** STR.EXE, TITLE.EXE, OPTXT.EXE and END.EXE run in PSX.EXE's order, with an MDEC model, STR streaming at the 2x drive's rate, XA audio and the SPU ([docs/FRONTEND_AND_MOVIES.md](docs/FRONTEND_AND_MOVIES.md), [docs/AUDIO.md](docs/AUDIO.md)). The boot movies can be skipped with START or CROSS.

**Renderer.** The native renderer draws every picture the game makes and is the default: high resolution, widescreen, MSAA, texture filtering, lighting options, field of view, smooth texture animation, and high frame rates interpolated over the game's 20 Hz logic ([docs/M2_FEATURES.md](docs/M2_FEATURES.md), [docs/M2_HIGHFPS.md](docs/M2_HIGHFPS.md)). It draws through OpenGL 3.3 / GLES 3.0 (default) or Vulkan 1.1 (`--gpu vulkan`, switchable live: [docs/VULKAN.md](docs/VULKAN.md)). `--ps1-look` switches back to the original picture. The M1 reference renderer stays selectable with `--renderer oracle` for the tests and the comparison with retail.

**Quality of life**, each with a switch in the F1 menu (in the game's own look; Shift+F1 opens the developers' menu) and `settings.ini` ([docs/F1_MENU.md](docs/F1_MENU.md)):

- Keyboard and mouse with rebindable controls, mouse look and the mouse in menus ([docs/CONTROLS.md](docs/CONTROLS.md)).
- An automap and corner minimap built from each area's own collision model ([docs/AUTOMAP.md](docs/AUTOMAP.md)).
- Extended stats beside the item screens, and status-effect timers ([docs/STATS.md](docs/STATS.md)).
- Unlocking with keys you carry, swap keys, no blackout between areas, and a steady tick rate (15 by default; retail runs at up to 20 and slows down when busy) ([docs/GAMEPLAY.md](docs/GAMEPLAY.md)).
- Save states (F5/F7, exact, for the build that made them), quick saves that survive updates (F2/F4) and a teleport to any area's arrival points (F9/F10, `--teleport`) ([docs/SAVE_STATES.md](docs/SAVE_STATES.md)).

The game's own area, world, creature and item names are decoded from the disc's STAT.T at run time for host-side labels (`port/include/port/names.h`, `--dump-names FILE`): [docs/NAMES.md](docs/NAMES.md).

See [docs/BUILDING.md](docs/BUILDING.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
