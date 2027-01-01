# The discs of the two releases

zeptar plays two discs of Shadow Tower:

| Release | Serial | Its data |
| --- | --- | --- |
| North America | SLUS-00863 | what the program was written for |
| Japan | SLPS-01420 | Japanese words, voices and pictures; a few errors that the North American release fixed |

The program is always our build of the North American one, whatever the disc. The disc brings the data: maps, creatures,
pictures, words, voices, movies. This works because the two releases' data is laid out the same way: almost every
archive member is identical or differs only in its words. What a disc's data needs beyond that is described by the
modules below. With the North American disc none of them does anything.

A release is known by the program its SYSTEM.CNF boots. An unknown one is refused by the disc check
(docs/LAUNCHER.md). A new release is a new row in `port/platform/disc_release.c`.

## What is in front of the game

| Module | What it does with the Japanese disc |
| --- | --- |
| `port/include/port/disc_release.h` | which release the open disc is, and where its ST.EXE keeps the voices' lengths and the card's picture |
| `port/include/port/disc_fixes.h` | corrects single words of the data as they are read ("The fixes") |
| `port/include/port/release_text.h` | the font's cells, numbers, weights and the titles' pieces: pure tables |
| `game/release_text.h`, `st_release.c`, `units/vs/vs_release.c` | the menus' letters, titles, boxes and messages, drawn with those tables in ST.EXE and VS.EXE; where each word, number and picture goes |
| `game/release_card.c`, `release_book.c` | the memory card's pages and a creature's figures, in both programs |
| `game/st_release_pages.c` | the pages laid out as the Japanese program has them: the areas, the creature book, EQUIP INFO |
| `game/units/vs/vs_release_hud.c` | versus mode's banners and the fighters' names |
| `port/platform/names_glyphs.h` | the characters of its fonts (docs/NAMES.md) |
| `port/include/port/voice_disc.h` | the voices of the other disc ("Undub") |
| `port/sdk/cd.c`, `find_absent` | the files it has not: AGETEC.STR is passed over, the staff roll's extra pages are empty |

The coordinates in the tables are the Japanese program's own, read from its ST.EXE and VS.EXE. Every page of the pause
menu and of versus mode's setup was compared with the original's picture, pixel by pixel, in an emulator: the words,
numbers and pictures are in the same places. The colours are the North American program's, some of them darker (the
equipment pages' words, the answer not chosen).

## The fixes

The North American release corrected a few values in the areas' data. `port/platform/disc_fixes.c` makes the same
corrections to the Japanese disc's as it is read: the number of an overlay, single values of objects, an entry of the
common tables, and checksums that creatures' files lack (the program would read those files over and over). Each fix
names the word it expects, so a disc changed by hand is played as it is. Mods come over the fixes.

Left as the Japanese disc has them: small differences of geometry in FDAT members 25, 55 and 155, a model in M28, and
STAT.T's missing member 10.

## What stays North American

- The controls: Cross confirms and examines, Circle goes back and has the quick items. F1 > Controls > Japanese Controls
  changes them over, as the Japanese program has them (docs/CONTROLS.md section 1).
- The colours of words, and the layout of zeptar's own screens, such as Merged Equipment.
- The memory card's file names, so a save made with one disc loads with the other.

Weights are shown in kilograms, as the disc's words say; the North American program shows pounds.

zeptar's own menus are in the disc's language unless F1 > General > Language says otherwise (docs/F1_MENU.md, "Languages").

## Undub

The voices of one release with the text of the other: Japanese voices with the North American disc, or English voices with
the Japanese disc. The second disc (the "voice disc" in the code) gives the voices, the first everything else. Both discs are needed. It is chosen in the launcher (`zeptar-launcher --launcher`: "Undub (Japanese voices)", or "English voices" with the Japanese disc) and
remembered in the data folder; `--voices-from FILE` plays one once and `--voices-from none` plays without.

- It gives the files of `\ST\XA0` and `\ST\XA1` and its ST.EXE's table of the voices' lengths (the two releases' lines differ in
  length). `port/platform/voice_disc.c` puts its sectors after the first disc's, so the game finds them as its own.
- The ending movie has its sound in it, so its voice is the first disc's.
- The two must be different releases, and the voice disc a `.cue`/`.bin`: an `.iso` lacks the voices' raw sectors.
- The remembered voice disc is used with the remembered disc only. A disc played once by `--disc` has its own voices.
- When it cannot be read the game starts with its own voices, and the launcher's home page says why.

## Save states and mods

A save state holds pictures and words of the disc, so it loads only with the release it was made with, and with the
same voice disc or none. Ordinary saves
and quick saves have no such limit; a quick save made with the other disc loads without its exact state.

Mods' texts are written with the Japanese fonts' Latin letters, which are wider in the 320-wide pages: a long name may
not fit. The 640-wide pages' font has no `'`, `(` or `)`, so those are left out there. Mods that replace a picture or a
page of the North American disc bring its English words with them.
