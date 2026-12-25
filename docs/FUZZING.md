# Fuzzing

Two ways to look for what makes the port crash or hang, without a person at it:

- **The random player** plays the whole game headless from a seed: the controller, the keyboard and mouse, the
  menus, and what the menus and cheats can do. Everything it does is written to a file, so a run can be done again.
- **The fuzz targets** give the readers of files from outside (saves, mods, the disc) damaged files, many
  thousands a second, with clang's libFuzzer.

Both are for testing only. Nothing of them runs unless asked for.

## The random player

```sh
python3 tools/fuzz/fuzz.py --exe out/windows-clang-asan/zeptar.exe --disc "path/to/Shadow Tower (USA).cue" \
    --budget 1200 -j 8 --ticks 8000
```

This plays new seeds for 20 minutes, 8 at once. `--seed N --runs M` plays M seeds from N instead. The runs' folders
and `findings.txt` go to `--out` (`fuzz-out`). Exit code 1 when anything broke.

Use a sanitizer build ([SANITIZERS.md](SANITIZERS.md)): most of what it finds is not a crash in a normal one. A normal
build is still worth a run, as ASan never gives a freed address out again soon and so hides some mistakes. On Windows
`libclang_rt.asan_dynamic-x86_64.dll` must be on `PATH` or beside the program. On Linux without a GPU the pictures are
drawn in software, and a run takes many times longer.

A tick is a vblank, or a picture of a menu that holds the game. 3600 are a minute of play.

### What a seed decides

- The start: the program (mostly ST.EXE, also the title, versus mode, the movies, the opening text and the ending),
  invincible or not, enemies that ignore the player, gifts, the renderer, the window's size, the memory card or the
  save slots, some settings, the game's own random seed (`fuzz.py`, `start_of`).
- What is pressed: keys, mouse buttons, moves, the wheel, controller buttons, sticks, by weights that depend on where
  the game is (play, the game's menus, the port's menus, the front end, versus mode).
- What it asks for besides, about one decision in 30: a teleport to any area's arrival points, the player put beside an
  object (doors, chests, people, shops), a setting changed to any value, gifts, HP, a creature wounded, a quick save or
  load.

The tables are at the top of `port/platform/fuzz.c`. `--fuzz-requests PERCENT` changes how often it asks.

### What counts as broken

| Kind | What happened |
| --- | --- |
| `crash` | an exception, or an exit the game did not mean |
| `report` | ASan or UBSan, except what `tools/sanitizers/known.txt` lists |
| `hang` | no vblank for 2 minutes (the stack is printed) |
| `stuck` | vblanks, but no frame of ST.EXE for 40000 ticks |
| `broken` | the game's state is impossible: an area that is not there, more HP or MP than the most |

The same cause counts once, by the first two functions of its stack.

### A run again

Every run's folder has `log.txt`, `input.txt` (what was done) and `run.json` (how it was started).

```sh
python3 tools/fuzz/fuzz.py --exe ... --disc ... --seed 5042 --runs 1 --ticks 2000   # from its seed: give the same --ticks
python3 tools/fuzz/fuzz.py --exe ... --disc ... --replay fuzz-out/005042            # from its file
python3 tools/fuzz/fuzz.py --exe ... --disc ... --minimise fuzz-out/005042          # the fewest lines that still break
```

A seed means the same only in the same build: any change to the game, the menus or the tables changes what follows.
The file goes on working for longer. By hand:

```sh
zeptar --disc ... --headless --no-audio --fuzz 5042 --fuzz-ticks 2000 --fuzz-file input.txt
zeptar --disc ... --headless --no-audio --fuzz-replay input.txt --fuzz-ticks 2000
```

`input.txt` is a `--kbm-events` file ([CONTROLS.md](CONTROLS.md)) with ticks in place of vblanks, and lines of its own:
`<tick> do teleport AREA POINT`, `do key N` (F2 and F4: 2 and 4), `do set KEY VALUE`, `do cheat STEP`.

So that a run repeats exactly, the host's clock is simulated in it (`port/platform/run_clock.c`): it moves with the
ticks. Quick saves' times, the menus' animations and double clicks go by it. A crash that depends on where the
allocator puts things may still come only now and then.

`--twice` checks this: each seed played twice and once from its file must log the same.

### Damaged files in the whole game

`--damage save` starts each run by loading a quick save of its own with some bytes changed. The good one is made
first, by the game from the player's disc, and stays in `--out`. The game refuses one whose image
does not match its hash. A save made up with a right hash is not tested: the game trusts what is in it, as the PS1
trusts a card with a right sum. `--damage settings` starts it with a settings file with odd
values, `--damage script` with an input script of odd lines. `--replay` keeps the damaged file.

## The fuzz targets

`port/tests/fuzz/`, one file each:

| Target | Reads |
| --- | --- |
| `disc_image` | a `.cue`; an image's directories, as the game looks files up |
| `names` | STAT.T's text and fonts, which a mod can replace |
| `save_files` | a save slot's files: the save, its picture, the save state's blocks, what the mods keep |
| `memory_card` | a card's image: its directory, and its files read, written, made and deleted as the game does it |
| `automap_fog` | `.stamap`, used on a plan and written again |
| `mod_files` | a `.stmod` package (read and installed), `mod.json`, `mods.json`, `.delta`, a disc archive's table |
| `mod_entry` | a `zeptar://` link and the mods site's entry, as if it were signed |

In a normal build each reads the files in `port/tests/fuzz/corpus/<target>` once: the tests `fuzz_corpus_*`. To look
for more (Linux, clang):

```sh
cmake --preset linux-clang-fuzz && cmake --build --preset linux-clang-fuzz
python3 tools/fuzz/fuzz.py --targets out/linux-clang-fuzz --budget 600 --out fuzz-out
```

A finding is written beside its target's folder in `--out` (`mod_files-crash-...`). Run it again with
`out/linux-clang-fuzz/fuzz_mod_files FILE`. Once fixed, put it in the corpus as `regress_WHAT`.

The corpus is made up by `port/tests/fuzz/seeds.py`. **Never add anything read from the disc, a save or somebody's mod.**

Save states (`.ststate`) are the game's memory as it is, for one build only, and are trusted once their hash is right.
The targets read their file format, not what is in the memory.

What the game itself makes of a card's files (`card_read_directory`, `card_draw_file_list`) is not fuzzed. The test
`card_screens` gives its screens a dozen made-up cards ([SANITIZERS.md](SANITIZERS.md), F4).

## Tests

- `fuzz_smoke` (needs the disc): a short run, twice from its seed and once from its file, all three the same.
- `card_screens` (needs the disc): the game's own card screens, in play and in versus mode, with cards the game did not
  write (odd numbers, 15 files, areas that are not there), and a card saved to twice, saved over and loaded
  (`tools/card_test/run.py`).
- `fuzz_corpus_*`: every corpus file. In a sanitizer build these fail on a read past the end.
