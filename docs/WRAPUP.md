# Zeptar 1.0 wrap-up checklist

Everything we want done or decided before calling Zeptar finished. It comes from the Discord talk on 2026-12-11.

Tick an item off in a PR once it's done, and write down what was decided next to it. Put your name on an item if you're taking it.

## Release blockers

- [x] **New F1 menu**: Voicedrew's #95 (player menu in the game's own look, RmlUi). Done in #95.
- [x] **Launcher and onboarding presets**. First run should cover the disc, a preset (for example Modern / PS1 / Low-end), and controls (KBM or pad). Done as an in-game first-start setup, not a separate launcher program: at launch, over the boot logo, the F1 window (titled SETUP) shows Classic, Classic + Visuals and Remake, then Controls (keyboard and mouse or controller) and Display. The disc is still given on the command line. [PRESETS.md](PRESETS.md) has the presets and which setting each one sets.
- [ ] **Default video settings**. These are part of onboarding. Test them on several machines and GPUs, including low-end ones and integrated graphics. Write the chosen values here.
- [ ] **Mouse jitter**. Fatalis saw jitter from a mouse extrapolation setting. Two settings could be the cause: `mouse_lead` (on by default, controls.c) and `extrapolate_camera` (off by default, render.c). Find out which one it is, then fix it or turn it off by default.
- [ ] **PS1 mode: more testing**. Check menus, movies, automap, stats panels and save states with `ps1_look = 1`.
- [ ] **PS1 mode: allow an fps unlock**. Right now `ps1_look` turns interpolation off: `high_rate()` in platform_sdl.c, render.c, and the `NEEDS_HIGH_RATE` gate in menu.cpp. Decide what PS1 mode should cover: only the look, or the look and the frame rate.
- [x] **Rename the data folder `shadowtower` to `zeptar`** (port/platform/data_dir.c). It needs a migration for existing players: if only the old folder exists, move settings.ini, the cards, quick saves, states and automap files. Rename the exe and the CMake target too. Done in #108 (Fatalis): the folder, the exe (`zeptar.exe`) and the CMake target (`zeptar`) are renamed. No migration, on purpose: nothing was released under the old name.
- [ ] **Build-dependent save states** (F5/F7 exact states): remove them, or show them only in debug builds. F2/F4 quick saves stay.
- [ ] **Remove the temporary F12 oracle/native toggle** (#99), or keep it only in debug builds.
- [ ] **LICENSE**. The repo doesn't have one yet (the decomp is CC0).
- [ ] **Release packaging**: how players supply the disc, Windows and Linux builds, release notes.

## Same across all the ports

- [ ] **Feature parity with the other ports**. Make a table of features by port, then decide what Zeptar is missing.
- [ ] **Standard default binds**. Zeptar now uses: menu = Escape, interact = F, turn = Q/E, Tab = held fast-forward. Agree on one set for every port (menu on Esc or Tab? interact on E or F?). E is turn right here, so E for interact would move turning.
- [ ] **Rewrite user-facing strings so they don't read as AI-written**: F1 menu labels and hints, stats panels, automap labels and notes, `--help`, README and docs.

## Polish

- [ ] **Shorten the extended stats panels**.
- [ ] **Automap: hide the under-the-hood info** players don't care about (object kinds, ids, raw states). Make it debug or cheat only.
- [ ] **Overlays at low internal resolution**. Overlays draw at full resolution and look out of place when the internal resolution is low. Match them to the internal resolution, or add an option for it.

## Smaller loose ends

- [x] The `kbm_menu_mouse` / `kbm_menu_mouse_fast` tests fail on main. Fixed in #95: the tests were stale after #96 changed the wheel to one entry a notch.
- [ ] Check that #107 (no warnings) also removed the lld duplicate-symbol warnings (`game_exit_request`, `overlay_area_hooks`). Checked 12-12: they're still printed; the build allows them through `ST_ALLOWED_DUPLICATES`. Still to do: remove them in the decomp, or decide they stay.
- [ ] Check whether loading a save resets the per-area kill % on the secret stats page (seen once, not confirmed).
- [ ] A hands-on Linux play session. So far Linux has only been run headless and in CI.
- [ ] A controller-only run: every menu, F1, the automap and the stats panels without a keyboard.
- [ ] README pass: screenshots, settings, known issues, credits.
- [ ] Clean up stale remote branches.
- [ ] Confirm these are out of scope for 1.0: VS.EXE (versus mode) and a configurable logic rate.
