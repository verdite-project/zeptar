# Zeptar v0.1.0 (preview)

The first public build of Zeptar, a native PC port of Shadow Tower (PlayStation) for Windows and Linux, built from the
matching decompilation.

**No game data is included.** You need your own disc image of Shadow Tower for North America (`SLUS-00863`): a `.cue`
with its `.bin`, a `.bin` or an `.iso`.

## What "preview" means

- The game runs natively from its decompiled code, and its state matches the retail game frame by frame on every
  recorded test.
- It has not been tested on many PCs yet. Expect bugs, and settings, keys and menu text that change before 1.0.
- Your settings and saves are kept across updates. F2 quick saves still load after an update; exact save states load
  only in the build that made them.
- Please report problems: **F1 > Report a Problem > Create Report**.

## Install

- **Windows:** run `Zeptar-0.1.0-win-x64-setup.exe` (no administrator needed), or unpack `Zeptar-0.1.0-win-x64.zip`
  anywhere and run `zeptar-launcher.exe`.
- **Linux:** make `Zeptar-0.1.0-x86_64.AppImage` executable and run it (glibc 2.35 or later).

The launcher asks for your disc image on the first start, then the game opens Setup.

## Highlights

**Graphics**
- Native renderer: any resolution, widescreen (Hor+), MSAA, supersampling, texture filtering, field of view.
- High frame rates, interpolated over the game's 20 Hz logic; frame cap and V-Sync.
- Vulkan by default, OpenGL as the fallback.
- Optional lighting effects, film grain, CRT filter (scanlines, mask, curvature).
- PS1 look, with an optional frame rate unlock.
- Longer draw distance as an option; the original fog is the default.

**Setup and options**
- Launcher: choose the disc once, then play. Shows the end of the log if the game closes with an error.
- First-start Setup with three presets: Classic, Classic + Visuals, Remake.
- Options menu (F1) in the game's own style, with sliders, key pictures and help text.

**Controls**
- Three control schemes: Keyboard and Mouse (mouse look, E to interact), Keyboard Only, Controller; every key can be
  rebound, and the mouse works in the game's menus.
- Controllers: the right stick looks up and down; PlayStation, Xbox or Switch button pictures, chosen from the controller in use.
- Hold to fast-forward (5x).

**Saves**
- Save slots, one per playthrough, with Load and Save screens and thumbnails.
- Quick save (F2) and quick load (F4) anywhere.
- A second memory card slot.

**Quality of life** (on with the Remake preset, each one switchable in F1)
- Automap and minimap, with the area's name.
- Stats panels on the item, equip and shop screens; status effect timers.
- Fixes for the game's stat bugs.
- Keys used for you, potions listed first, no loading screens in the pause menu.

**Updates and reports**
- The launcher finds new releases and installs them in one step; only signed releases install.
- F1 > Updates shows a new release in the game.
- F1 > Report a Problem saves a zip and opens a GitHub issue form.

## Known issues

- Default graphics settings are not yet tested on many GPUs, including integrated graphics. If the game runs slowly,
  lower MSAA or the resolution in F1, or switch Graphics API to OpenGL.
- Menu text and the docs are still being revised.
- The extended stats panels are long.
- The map shows some debug details (object kinds, ids).
- Overlays draw at full resolution when the internal resolution is low.
- Loading a save may reset the per-area kill % on the secret stats page (seen once, not confirmed).
- A full controller-only run (every menu, F1, the map, the stats panels) has not been done.
- Versus mode (VS MODE on the title screen) is not available yet.
- The Windows programs are not code-signed; SmartScreen may warn about an unknown publisher.

## Thanks

The verdite-project team: Acranon, Fatalis, Voicedrew11. The launcher, problem reports and Setup come from the other
Verdite ports (Verdite1, Holyland, Citadel).
