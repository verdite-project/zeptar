# Zeptar

Zeptar is a native PC port of **Shadow Tower** (PlayStation) for Windows and Linux. It is built from the matching
decompilation at [verdite-project/shadow-tower-decomp](https://github.com/verdite-project/shadow-tower-decomp), not an
emulator: the game's own code runs as a 64-bit program, with a new renderer (high resolution, widescreen, high frame
rates) and optional quality-of-life features.

**No game data is included.** You need your own disc image of Shadow Tower for North America (`SLUS-00863`): a
`.cue` with its `.bin`, a `.bin` or an `.iso`. Convert a `.chd` with `chdman extractcd -i game.chd -o game.cue`.

Zeptar is in **preview**: expect bugs, and settings and keys that change before 1.0.

## Download and install

Get the newest release from the [Releases page](https://github.com/verdite-project/zeptar/releases). The
`Zeptar-preview-...` files there are test builds, locked with a password: ask on the
[Verdite Project Discord](https://discord.gg/R4EKCs8RWH).

| System | File | Install |
| --- | --- | --- |
| Windows, 64-bit | `Zeptar-VERSION-win-x64-setup.exe` | Run it. Installs for your user only (no administrator) and adds Zeptar to the Start menu. |
| Windows, 64-bit | `Zeptar-VERSION-win-x64.zip` | Unpack anywhere and run `zeptar-launcher.exe`. |
| Linux, x86-64 | `Zeptar-VERSION-x86_64.AppImage` | Make it executable (`chmod +x`) and run it. Needs glibc 2.35 or later (Ubuntu 22.04 or newer). |

Graphics: Vulkan 1.1 (the default) or OpenGL 3.3 (used when Vulkan does not start; also in F1 > Display > Graphics
API). The Windows programs are not code-signed, so SmartScreen may warn about an unknown publisher.

## First start

1. Start **Zeptar** (`zeptar-launcher`). Choose your disc image: drop the `.cue` on the window, click to browse, or
   type the path. The image is read in place, never copied.
2. The game opens **Setup**. Choose a preset:
   - **Original**: the PS1 look, 4:3 and frame rate. No gameplay changes.
   - **Balanced**: 4:3 with native resolution, high frame rate, MSAA, texture filtering, twin-stick controller
     controls and no loading screens in menus. No gameplay changes.
   - **Modern**: Balanced with widescreen, seamless doors between areas, enemies that keep up with a mouse's fast
     turning, and small conveniences such as automatic unlocking.

   The map, item stats, run button and other gameplay changes are off in every preset. Turn on the ones you
   want on the **Gameplay** and **Map and HUD** pages, or in F1.
3. On **Controls**, set the mouse, or pick **Controller** to choose its button layout. Then check **Display** and choose **Finish**.

Change any setting later in the options menu (**F1**); **F1 > General > Run Setup** runs Setup again. Later starts go straight into
the game. Preset details: [docs/PRESETS.md](docs/PRESETS.md).

## Controls

Keyboard, mouse and controller work at the same time. Rebind anything, or reset it, in **F1 > Key Bindings**. The
defaults:

| Action | Keyboard and mouse | Controller (Modern) |
| --- | --- | --- |
| Move, step sideways | W S, A D | Left stick |
| Turn and look | Mouse (or Left Right, PageUp PageDown) | Right stick |
| Right hand (attack), left hand | Left, right mouse button (or Space, Left Ctrl) | RB, LB |
| Magic (right, left hand) | 1, 2 or the side buttons | RT, LT |
| Swap weapon (right, left hand) | R, T | Y, X |
| Interact | E or middle mouse button | A |
| Choose a quick item, use it | Mouse wheel (or Z, C), Q | D-pad left / right, B |
| Map (when on) | M | View (Back) |
| Level the view | Home | D-pad down |
| Game menu, pause | Escape or Tab, P | Menu (Start), none |
| Options | F1 | L3 + R3 |
| Quick save, quick load | F2, F4 | |
| Fast forward (hold) | `` ` `` | Right stick click |
| Fullscreen | F11 or Alt+Enter | |
| **In menus**: confirm, go back | E, Enter, Space or left click; Escape, Backspace, Tab or right click | A, B |
| Pages, details | Z C, F | LB RB, Y |
| Item stats (when on) | X | X |

Escape (or B) always gets you out: menus, the pause screen, the map and the movies. Start closes the game menu from any
page. **F1 > Controls > Controller Layout** has three:

- **Original**: the PS1's own buttons.
- **Modern** (the default): the buttons above.
- **Modern (Triggers)**: Modern with the hands on the triggers and magic on the bumpers.

**Twin-Stick Controls**, below it, makes the left stick strafe and the right stick turn. The modern layouts turn it on; turn it
off with Original for the PS1's stick controls. Full list and mouse settings: [docs/CONTROLS.md](docs/CONTROLS.md).

## Saves and settings

Settings, saves and the log (`zeptar.log`) are in the data folder:

- Windows: `%APPDATA%\zeptar`
- Linux: `~/.local/share/zeptar` (or `$XDG_DATA_HOME/zeptar`)

`zeptar-launcher --launcher` opens the launcher's home page, which can open this folder. Saves go into save slots,
one per playthrough. F2 quick saves still load after an update. Details: [docs/SAVE_STATES.md](docs/SAVE_STATES.md).

## Updates

While you play, the launcher checks GitHub for a newer release, at most once an hour. The title screen offers it, or else the next start, and
**F1 > General > Updates** shows it and can check at once. Updating is one step and keeps your settings and saves. Only releases signed with the
project's key are installed. `ZEPTAR_UPDATE_CHECK=0` turns the check off.

## Report a problem

In the game: **F1 > Report a Problem > Create Report**. It saves a zip (log, settings, system details, a
screenshot and your saves) and opens a GitHub issue form in your browser. Attach the zip and describe what happened. Nothing is sent automatically.

If the game closes with an error, the launcher shows the end of the log, and **Report problem** there does the
same.

## Known issues

- Default graphics settings are not yet tested on many GPUs, including integrated graphics. If the game runs slowly,
  lower MSAA or the resolution in F1, or switch Graphics API to OpenGL.
- Menu text and the docs are still being revised.
- The map shows some debug details (object kinds, ids).
- Overlays draw at full resolution when the internal resolution is low.

## License

Zeptar is MIT-licensed ([LICENSE](LICENSE)), as is the decompilation it is built from
([decomp/LICENSE](decomp/LICENSE)). Neither grants any rights to FromSoftware's game or Sony's libraries. No game data
is included. Third-party code in `third_party/` keeps its own license; the packages carry every license in
`licenses/`.

## Credits

- The verdite-project team behind Zeptar and shadow-tower-decomp: Acranon, Fatalis, Voicedrew11.
- The launcher, problem reports and first-start setup come from the other Verdite ports: Verdite1, Holyland and
  Citadel.
- Libraries and assets: SDL3, RmlUi, FreeType, Dear ImGui, cJSON, Monocypher, the Cabin font.

## Development

The plan is done: M0 (native 64-bit build), M1 (reference renderer, sound, movies) and M2 (native renderer). The
game's state matches the retail game frame by frame in PCSX-Redux on every recorded test schedule
([tools/state-compare/README.md](tools/state-compare/README.md)). What is left before 1.0:
[docs/WRAPUP.md](docs/WRAPUP.md).

- Building, running and command-line options: [docs/BUILDING.md](docs/BUILDING.md)
- How the port is put together: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Renderer: [docs/M2_FEATURES.md](docs/M2_FEATURES.md), [docs/M2_HIGHFPS.md](docs/M2_HIGHFPS.md),
  [docs/VULKAN.md](docs/VULKAN.md)
- Launcher and packaging: [docs/LAUNCHER.md](docs/LAUNCHER.md), [docs/PACKAGING.md](docs/PACKAGING.md)
- Versus mode and its computer opponent: [docs/VERSUS.md](docs/VERSUS.md)
