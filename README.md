<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="port/ui/art/logo.png">
    <img width="700" alt="Zeptar logo" src="docs/images/logo_dark.png">
  </picture>
</p>

***

[![Release](https://img.shields.io/github/v/release/verdite-project/zeptar?include_prereleases)](https://github.com/verdite-project/zeptar/releases)
[![Downloads](https://img.shields.io/github/downloads/verdite-project/zeptar/total)](https://github.com/verdite-project/zeptar/releases)
[![Discord](https://img.shields.io/discord/1553561882843947149?label=Discord&logo=discord&logoColor=white&color=5865F2)](https://discord.gg/R4EKCs8RWH)

Zeptar is a native PC port of Shadow Tower, built from the [shadow-tower-decomp](https://github.com/verdite-project/shadow-tower-decomp) decompilation of the PlayStation game.

## Features

- Widescreen support (16:9, 16:10, 21:9, 32:9, or the shape of your screen)
- Internal resolution up to your window's, or a fixed 1x to 9x
- Anti-aliasing (MSAA, supersampling)
- Texture and anisotropic filtering
- High frame rates, up to unlocked
- Adjustable field of view and draw distance
- Ambient occlusion, smooth shading, film grain and a CRT filter
- PS1 look, for the original picture
- Seamless doors between areas, and no loading screens in the menus
- Save slots, with quick save and quick load anywhere
- New Game Plus
- Automap and minimap
- Extended stats (items, equipment and status effect timers)
- Keyboard and mouse support
- Modern twin-stick controls, with three controller layouts
- Quick items without opening the menu
- Enemy Tracking, so enemies keep up with a mouse's fast turning
- Adjustable game speed
- Versus mode against the computer
- [Mod support](docs/MODS.md) (items, creatures, places, stories and scripts)
- Launcher with updates in one step
- Three presets on the first start: Original, Balanced and Modern

Everything that changes the original can be turned off.

## Status

Zeptar is in preview: expect bugs, and settings and keys that change before 1.0.

- Default graphics settings are not yet tested on many GPUs. If the game runs slowly, lower the MSAA or resolution in F1, or switch Graphics API to OpenGL.
- The map shows some debug details.
- Overlays draw at full resolution when the internal resolution is low.

To report a problem, use **F1 > Report a Problem > Create Report** in the game.

## Requirements

A dump of the North American (`SLUS-00863`) or Japanese (`SLPS-01420`) PlayStation release in `.cue` / `.bin` or `.iso` format. Convert a `.chd` with `chdman extractcd -i game.chd -o game.cue`.

To undub (Japanese voices, English text), you need both releases: run `zeptar-launcher --launcher` and choose the Japanese disc under Undub. The Japanese release can have English voices the same way. The menus are in English or Japanese (F1 > General > Language).

Windows (x64) or Linux (x86-64, glibc 2.35 or newer). A Vulkan 1.1 or OpenGL 3.3 GPU.

## Install

Download the newest version from the [releases](https://github.com/verdite-project/zeptar/releases). The `Zeptar-preview-...` files are test builds, locked with a password: ask on the [Discord](https://discord.gg/R4EKCs8RWH).

- **Windows:** run `Zeptar-<version>-win-x64-setup.exe`, or unpack the `.zip` anywhere and run `zeptar-launcher.exe`. The programs are not code-signed, so SmartScreen may warn about an unknown publisher.
- **Linux:** make `Zeptar-<version>-x86_64.AppImage` executable and run it.

The launcher asks for your disc image, then the game opens its setup. Press **F1** (or L3 + R3) at any time for the options.

Saves and settings are in `%APPDATA%\zeptar` on Windows and `~/.local/share/zeptar` on Linux.

## Documentation

- [Controls](docs/CONTROLS.md)
- [Presets](docs/PRESETS.md)
- [Making mods](docs/MODS.md)
- [The discs of the two releases](docs/DISCS.md)
- [Building](docs/BUILDING.md)
- [How the port is put together](docs/ARCHITECTURE.md)

## Credits

Made by the verdite-project team: Acranon, Fatalis and Voicedrew11, with PerdueEgg. The launcher, problem reports and setup come from the other Verdite ports: [Verdite1](https://github.com/verdite-project/verdite1), [Holyland](https://github.com/verdite-project/holyland) and Citadel.

Built with SDL3, RmlUi, FreeType, Dear ImGui, cJSON, Monocypher and the fonts Cabin, Noto Sans JP and Fusion Pixel.

Zeptar is [MIT-licensed](LICENSE). *Shadow Tower* is the property of FromSoftware; this project ships no game data.
