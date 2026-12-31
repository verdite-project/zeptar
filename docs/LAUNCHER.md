# The launcher

`zeptar-launcher` (`launcher/`) is what a player starts. On the first start it asks for the disc in a window of its
own, then runs the game, which shows its own first-start SETUP (presets, controls, display: [PRESETS.md](PRESETS.md)).
Later starts go straight into the game. When the game crashes or stops with an error it shows the end of the log. It
looks for a newer release while the game runs and can update itself from the project's GitHub releases.

It is Verdite1's launcher (verdite-project/verdite1, `launcher/` and `libverdite/`) in shape, drawn in the F1 menu's
look ([F1_MENU.md](F1_MENU.md)) instead of Verdite1's. Releases ship `zeptar.exe` already built: nothing is built on
the player's machine, unlike KF4 holyland's launcher.

## What it does

`zeptar-launcher [--launcher] [--disc PATH | PATH] [zeptar://install/MOD] [-- game options...]`

1. It asks the game what it has: `zeptar --data-status` (below).
2. **A disc that plays** and no `--launcher`: the game starts (`zeptar`, with the options after `--`), with no window of
   the launcher's. A release the last check found is offered first (below).
3. **No disc yet, or one that no longer plays** (moved, deleted, damaged): the setup page asks for it again, saying so (`res/setup.rml`,
   `setup_pages.cpp`). The disc is dropped on the window, chosen with the system's file chooser (`.cue`, `.bin`,
   `.iso`), or typed where the desktop has no file chooser. The game checks it (`zeptar --check-disc PATH`) while the page shows "Checking the disc"; a wrong
   disc's reason shows on the page (for example the serial of the disc it is). A good one is remembered and the game
   starts on its SETUP.
4. **`--launcher`** opens the home page (`res/home.rml`): Play, Change disc (the setup page again), Open data folder,
   and Update to vX when a newer release is known.
5. The game's output goes to the console the launcher was started from and to `zeptar.log` in the data folder (the
   last run's is kept as `zeptar.prev.log`). Under the launcher the game's stdout is unbuffered (`ZEPTAR_LAUNCHER=1`),
   so the log holds every line in order, also when the game dies.
6. After the game: the stopped page, if it stopped badly (below); the update the player asked for (below).

The disc is read where it is; nothing is copied. Verdite1 imports its disc once into a data folder because its game
reads files; Zeptar reads the `.cue`/`.bin` itself (`port/platform/disc.c`), so remembering the path is enough, and
`zeptar` alone (without the launcher, without `--disc`) also plays the remembered disc. A disc given to the launcher
when one is already remembered plays once and is not remembered.

The launcher's setup is only the disc: the game's SETUP follows in the game, unchanged, so the sidebar shows DISC lit
and then "then, in the game: PRESETS / CONTROLS / DISPLAY".

The home page also has Undub (docs/DISCS.md): "Undub (Japanese voices)" with the North American disc, "English voices" with
the Japanese one, a button for the disc it needs, and Turn off. `launcher/undub.h` has its words.

Its pages are in the language of the game's menus, English or Japanese (docs/F1_MENU.md, "Languages"), and in the
system's while there is no disc and no setting. The pages are written in English; `Window` translates every text it shows.

## The game's commands

The launcher never reads the disc itself; it asks the game, which answers in report lines (`@key value`, `\n` and `\\`
escaped; `launcher/report_lines.h`, Verdite1's) on stdout, mixed with its ordinary log lines:

| Command | Answer |
|---|---|
| `zeptar --data-status` | `@user-folder` (the data folder), then, with a remembered disc, `@disc PATH` and `@disc-ok` and `@disc-language en` or `ja`, or `@disc-error WHY`, with a remembered voice disc `@voice-disc PATH` (and `@voice-disc-error WHY`), `@menu-language en` or `ja` when a setting or the disc says it; `@done` |
| `zeptar --check-disc PATH` | `@progress 0.5 Checking the disc`, then `@disc FULLPATH` and `@done` (exit 0) or `@error WHY` (exit 1) |
| `zeptar --check-voice-disc PATH` | the same with `@voice-disc FULLPATH`; the disc is remembered as the voice disc |
| `zeptar --forget-voice-disc` | `@done`; no voice disc is remembered |

The check (`port/platform/disc_check.c`, `port_disc_check`) is the game's own: the image opened by `port_disc_open`,
SYSTEM.CNF's `BOOT` line must name `SLUS_008.63` (Shadow Tower, North America) or `SLPS_014.20` (Japan; docs/DISCS.md), and `\ST\COM\FDAT.T` must be there. A
`.chd` is refused with the chdman command that makes a `.cue`/`.bin` of it. A good disc is remembered in `disc.txt` in
the data folder; without `--disc` or `ST_DISC` the game starts on it (`port/platform/main.c`).

## The game stopped

The game writes no crash reports of its own. So the launcher decides from the exit code (`launcher/game_stopped.cpp`):

- a crash: exit code 3 (the game's crash handler, `port/platform/host.c`, logs the fault and exits with 3), or a fault
  the system ended it for (Windows' `0xC0000005` and the like, a signal on Linux): "The game crashed";
- an error: any other code but 0, such as a missing file the game names in its log: "The game quit with an error";
- nothing for 0, Ctrl+C, closing the console or a kill asked for (SIGHUP, SIGINT, SIGTERM).

The page (`res/stopped.rml`, `stopped_page.cpp`) shows the log's last 12 lines (the launcher appends "the game ended
with exit code N"), Open folder, Copy log, Report problem and Close. Report problem
(`launcher/crash_report.cpp`) saves a report and opens the issue form: [PROBLEM_REPORTS.md](PROBLEM_REPORTS.md). Without a window, an SDL message box says the same.

## The window

RmlUi 6.3 (`cmake/rmlui.cmake`, the F1 menu's copy) drawn straight onto SDL3's renderer (`launcher/window.cpp`: a
`Rml::RenderInterface` over `SDL_RenderGeometryRaw`, premultiplied alpha), so no GL or Vulkan context: Direct3D 11 on
Windows, whatever SDL picks elsewhere, SDL's software renderer as the last resort (which blends textured triangles only
with straight alpha, so there the colours and textures are made straight). 900 x 640 at a display scale of 1,
resizable. The pages and the style sheet (`launcher/res/`) and the fonts (Cabin, Noto Sans JP) are carried inside the program
(`launcher_files.h`, written by CMake).

**The look** is the F1 menu's as it was until that menu went to one font (docs/F1_MENU.md, "Its look"): the sidebar with ZEPTAR over the lit lens, SHADOW TOWER under
it, the steps over their lenses (orange for the page's, blue for the rest); the heading in white with the page in
orange; buttons as the menu's tiles with the orange bar; `#f88000` for the accent, `#c48460` for labels, `#909090`
for values, Cabin for the text. The game's art and font are on the disc, which the launcher may not have yet, and no
game data is in the repository, so:

- **ZEPTAR and the headings** are in a pixel font of our own drawing (`launcher/pixel_font_glyphs.h`: A to Z, 0 to 9
  and some punctuation in a 10-row cell, `launcher/fonts.h`), drawn at whole multiples with a light top, a darker
  foot and a drop shadow, after the game font's manner but not copied from it;
- **the lenses** under the name and the steps are the F1 menu's drawn ones (`art:row-lit`, `art:row-dim`:
  `port/ui/game_art.h`), made from the game's recipe (`menu_main_draw`'s points and colours), not read from the disc;
- **the frame** is drawn in the style sheet (a bevel of four greys), not the disc's window tiles.

`ZEPTAR_LAUNCHER_SHOT=FILE.bmp` saves the window's picture and ends the launcher: the window is opened hidden (nothing
on the desktop, the real renderer), the picture is the 10th frame of a page, or of the page
`ZEPTAR_LAUNCHER_SHOT_PAGE=NAME.rml`, or frame `ZEPTAR_LAUNCHER_SHOT_FRAME=N`.

## Updates

The player can let Zeptar update itself in one step, as Verdite1's launcher does: download, check, put in place,
start again. The code is Verdite1's (`release_update`, `self_update`, `installation_*`, `curl_download`, `update_page`)
with Zeptar's names; the repository is `verdite-project/zeptar`.

**Finding a release.** Verdite1's game finds releases itself; Zeptar's launcher looks (`launcher/update_offer.cpp`,
`update_check.cpp`): while the game runs, a thread asks GitHub for `releases/latest` at most once an hour (kept in
`update.json` in the data folder). A newer tag is offered at the next start, before the game (`res/update_offer.rml`:
Update, Skip this version, Later), and on the home page. A developer's build (no `ZEPTAR_VERSION`) never looks.
`ZEPTAR_UPDATE_CHECK=0` turns the check off.

**The offer at the title** (`port/report/update_offer.cpp`, `port/include/port/update_offer.h`), as Holyland's: once a
run, when a newer release is known and not skipped while the title's picture is up, a small box over it says "Zeptar
v0.2.0 is available. You have 0.1.0." with **Update**, **Skip This Version** and **Later** (Escape too). It is the menu's
own window (a page as mods show, `port/include/port/mod_pages.h`, in a box), not a system dialog as Holyland's, so a
controller answers it, it works in full screen, and nothing is left open when the game closes. The game holds still
behind it. Update and Skip do what F1 > General's rows do; started without the launcher, Update is **Download**. A
release found in a run is so offered in that run, if the title is still up (the game reads `update.json` every 5
seconds). The launcher tells the game which release it has just offered itself (`ZEPTAR_UPDATE_OFFERED=TAG`), and the
title does not ask about that one again. Tests: `st_report_test`, `update_offer_*`.

**The notice in the game** (`port/report/update_notice.cpp`, `port/include/port/update_notice.h`), as Verdite1's: the
game asks no one, it reads the launcher's `update.json` (again every few seconds, so a release the launcher finds
while the game runs shows in the same run). With a newer release known and not skipped, **F1 > General > Updates**
says "Zeptar v0.2.0 is available. You have 0.1.0." with **Update to v0.2.0** and **Skip This Version** (written to
`update.json` as the launcher's Skip is), the sidebar's foot says "NEW: V0.2.0", and once a run, a few seconds into
play, the screen's message line says "Zeptar v0.2.0 is out: F1 > General", unless the title has offered it. Update, in a game the launcher started
(`ZEPTAR_LAUNCHER=1`), writes `update-request.json` (`{"tag": "v0.2.0"}`, `launcher/update_request.h`) and quits as
closing the window does; the launcher reads it after the game and updates (or opens the release's page where this copy
cannot update itself). Started without the launcher, Update is **Download v0.2.0**: the release's page in the
browser, and the status line says to start Zeptar from its launcher to update in one step; the game then knows only what
the launcher found on an earlier run. Without a newer release both rows are greyed. A developer's build says that update checks are off. `ZEPTAR_UPDATE_TEST_VERSION=0.1.0` (a test
only) has the game take itself for that version, so a made-up `update.json` shows the notice; `st_report_test`
checks newer, the same, older, skipped, none, broken and both kinds of Update.

**Check for Updates** (F1 > General > Updates): the game still asks no one. It writes `update-check.json` with a
number; the launcher's thread (`launcher/update_check_thread.cpp`) takes the file, asks GitHub even if the hour is not
up, writes `update.json` and answers the number in `update-checked.json`. The game shows "Checking for updates...",
then the new version, that this one is the newest, that the check failed, or after 30 seconds that the launcher did not
answer (a later answer still counts). A press within 60 seconds of the last is refused with the reason, and the
launcher rests 30 seconds between two questions whatever the files say. Asking by hand brings a skipped release back.
The row is greyed in a developer's build, when the game was started without the launcher, and with
`ZEPTAR_UPDATE_CHECK=0`. Tests: `launcher` (the thread against a made-up answer in a file, never the live service) and
`st_report_test` (the game's side, the wait shortened by `ZEPTAR_UPDATE_TEST_WAIT_MS`).

**Updating** (`res/updating.rml`):
1. GitHub's answer about that release (`api.github.com/repos/verdite-project/zeptar/releases/tags/<tag>`): this way of
   installing's file, `SHA256SUMS` and `SHA256SUMS.sig`. A release without the two is not installed from here.
2. `SHA256SUMS.sig` must be `SHA256SUMS`'s Ed25519 signature by one of the release keys (`deploy/release-key.pub`, a line a key, read by
   CMake into `ZEPTAR_RELEASE_KEY_HEX`; checked with Monocypher). The first key was made on 2026-12-14, the
   second on 2026-12-26; each is kept by the maintainer who made it, and the file holds their public halves. A launcher
   already out knows only the keys it was built with. A build without that file has the all-zero key, and no
   release installs. The all-zero key is refused outright (`release_signed_by`): it is a point of small order, and
   Monocypher's check alone passes an all-zero signature for it (`tests/launcher_test.cpp` shows it). The test also
   checks that the key the build carries refuses a release that is unsigned, signed by another key or changed after
   signing; with `ZEPTAR_RELEASE_KEY_CHECK=FILE` (a SHA256SUMS listing `Zeptar-9.9.9-win-x64.zip`, signed with
   `scripts/release-sign.sh sign FILE`) it checks that a good one is taken.
3. The file is downloaded beside what it replaces by the system's curl (https only) and its SHA-256 must be the one
   `SHA256SUMS` gives.
4. It is put in place and the new launcher started with the same arguments; settings and saves are in the data folder
   and are not touched.

Any failure shows why (`res/update_failed.rml`): Try again, Download page, Play this version, Close.

| Installed as | Found by | The file | Put in place |
|---|---|---|---|
| AppImage | `$APPIMAGE`, its folder writable | `*-x86_64.AppImage` | downloaded beside it, renamed over it, started again |
| Windows installer | `unins000.exe` beside the launcher | `*-win-x64-setup.exe` | the launcher and `SDL3.dll` renamed to `.old`, the installer run with `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /ZEPTARRELAUNCH`; `zeptar.iss` starts the new launcher |
| Windows zip | `zeptar.exe` beside the launcher, the folder writable | `*-win-x64.zip` | unpacked with Windows' `tar.exe`, each file put in place after the old one is renamed to `.old`; all moved back if one fails |

**Testing.** `ZEPTAR_UPDATE_URL` (a test only; `file://` works) answers instead of GitHub for the update, its files may
then be `file://` too, signed with `ZEPTAR_UPDATE_KEY` (64 hex digits). `ZEPTAR_UPDATE_LATEST_URL` answers instead of
`releases/latest` for the check.

Whole updates, from the old package to the new one playing, on a made-up release signed with a key made for the test
(`packaging/test_release.sh`):

- **AppImage**: `packaging/appimage/update_test.sh OLD.AppImage NEW.AppImage DISC.cue`, on a desktop: the real game, the
  title's offer, Enter on Update, the new version started by itself with the saves kept; then a file changed after
  signing, which is refused.
- **Windows zip and installer**: `packaging/windows/update_test.sh`, run by `release.yml` on GitHub's Windows for every
  release, preview and run by hand: this version updates itself to a next one built for the test. A pretend game asks
  for the update there, as CI has no disc.

## Mods from verdite.org

A Zeptar mod's page on verdite.org has **Install**, a link to `zeptar://install/<id>`. The system gives it to the
launcher, which does all of it; the game has no part but installing what it finds in the mods folder ([MODS.md](MODS.md)).

1. `mod_page.cpp` (`res/mod.rml`) opens and `mod_fetch.cpp` fetches `https://verdite.org/mods/zeptar/<id>/entry.json` and
   `entry.json.sig`.
2. `mod_list.cpp` checks the signature (Ed25519 over the entry's exact bytes, by the key in `mod_list_key.h`: the site's
   list's, not the release key), that the entry is this mod's and Zeptar's, its download on `https://github.com/`, its size
   and its folder's name.
3. The page shows the mod's name, version, author and size, whether it has scripts and which mods it needs, with
   **Install** and Cancel. Nothing of the mod is downloaded before Install.
4. The package is downloaded to `mods/.download-<id>`, its SHA-256 checked against the entry's, and renamed to
   `mods/<folder>.stmod`. The game checks and unpacks it at its next start. **Play** starts it. A mod with scripts is off
   until the player turns it on (F1 > Mods).

A game already running is not told: the mod waits for its next start, and the page says so.

**The links** are registered for the player at each start of a release: `mod_links_windows.cpp`
(`HKEY_CURRENT_USER\Software\Classes\zeptar`, which the installer writes too and removes) and `mod_links_linux.cpp`
(`~/.local/share/applications/zeptar-link.desktop`, pointing at the AppImage, with `xdg-mime`). A developer's build
registers nothing.

**Testing** without the site: `ZEPTAR_MODS_URL=file:///a/folder` (with `<id>/entry.json` and `.sig` in it) and
`ZEPTAR_MODS_KEY` (the public half of the key they are signed with, 64 hex digits); the downloads are then `file://` too.
The test `launcher` covers links, entries good and bad, and a whole fetch from such a folder.

## The icon

Zeptar's icon is Rurufon's picture from the memory card, the last of the seven the game gives its saves (the second of her
two, with the scythe raised). As in Verdite1 to 3 it is read off the player's disc, so no package has the game's art:
`port/platform/card_icon.c` takes it from ST.EXE (palettes at byte 8828, pictures at 9052: `card_save_game`'s tables) and
checks a hash of it, so a disc with anything else there gives no icon.

- **The windows**, the game's and the launcher's, have it as they open (`port/platform/window_icon.c`): 192 pixels a side,
  which shrinks evenly to 16, 32, 48, 64 and 96. The launcher's has none before the first disc is chosen.
- **Linux**, a release's AppImage (`desktop_icon_linux.cpp`): the icon theme in `~/.local/share/icons/hicolor` (16 to 256
  pixels), which comes before the AppImage's own drawing, and `~/.local/share/applications/zeptar.desktop` when neither the
  system nor the player has an entry of that name. Desktops that take no icon from a window find it by the two.
- **Windows**, a release (`desktop_icon_windows.cpp`): `icon.ico` in the data folder, and the shortcuts to this launcher on
  the desktop, in the Start menu and pinned to the taskbar are pointed at it. The programs' files keep Windows' plain icon.

It is looked at each start and written only when it differs. `ZEPTAR_ICON_INSTALL=0` leaves the desktop alone; a
developer's build always does. Tests: `st_card_icon_test`, `st_card_icon_disc`, and `launcher` (the files, and Linux's
folders in one of its own).

## Running it here

The launcher is built beside the game (`ST_LAUNCHER`, on with SDL3): `out/<preset>/zeptar-launcher(.exe)`. Point the
data folder elsewhere to see a first start without touching your own: `ST_DATA_DIR=<empty folder>`.
`ZEPTAR_LAUNCHER_GAME` names another game program (the tests' pretend game). The test `launcher`
(`launcher/tests/launcher_test.cpp` with `tests/fake_game.cpp`) covers the report lines, the commands, the log, the
stopped decision, the crash report, the setup flow and the update checks; `check_disc`, `check_disc_wrong` and `data_status` run the
game's commands (the first and last on the retail disc).

## Not done

- A stack of its own in the crash report (the log holds the crash handler's).
- Delta updates (Holyland's): the packages are small enough without.
- macOS: Zeptar has no Mac build.
- `.chd` discs: the game reads `.cue`/`.bin`/`.iso` only.
- A disc path with characters outside the system's code page on Windows (the game opens files with `fopen`).
