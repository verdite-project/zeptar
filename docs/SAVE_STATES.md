# Save states, quick saves and the teleport

Ways back to a place in the game, for playing (the game is hard and its saves are far apart) and
for bug reports (a state reproduces the moment exactly):

- **F2 / F4**: save and load, in the current save slot (one folder per playthrough), which keeps the last
  three. F2 writes two files: a quick save (the game's own save data plus where you stand, which survives
  updates) and an exact save state beside it (everything, but it loads only in the build that made it).
  F4 loads the newest: its exact state when it can, else its quick save.
- **Save states** on the command line (`--save-state-at`, `--load-state`): exact, for tests and bug
  reports.
- **The teleport** (F9, F10, `--teleport`): to an area's arrival points, through the game's own warp.

## Keys and files

| Key | Does |
| --- | --- |
| F2 | save into the save slot's ring of three (an empty member, else the oldest): the quick save and the exact state beside it ("Saved") |
| F4 | load the newest of the three: its exact state if it can, else its quick save (below) |
| F9 / Shift+F9 | pick the next / previous teleport target (the line on screen names it) |
| F10 | teleport to it |

### What F4 loads

F4 takes the newest quick save of the slot's ring (by its stamp, below), then the exact state when it is this
build's and was taken by the same F2 as that quick save ("Loaded": everything as it was, the creatures where they
stood). Otherwise the quick save's image, and the message says why, briefly:

| Message | Why |
| --- | --- |
| `Loaded quick save (state from another build)` | the state was made by another build (after an update) |
| `Loaded quick save (state with other mods)` | other mods were on when the state was made ([MODS.md](MODS.md)) |
| `Loaded quick save (no state)` | there is no state beside the quick save |
| `Loaded quick save (state damaged)` | the state file does not read (cut short, its hash does not match) |
| `Loaded quick save (state from an earlier save)` | the state is left from an earlier F2 (say an old build's next to a newer quick save) |
| `Loaded quick save (state does not match)` | the state is newer than the quick save (its quick save could not be written) |
| `Load: no quick save yet` | no quick save in the slot; nothing changes |

Each member of the ring is its own pair: the checks are those of the newest member's quick save and state. A
`--quick-load FILE` names its file in the messages (`Loaded: FILE`, `Loaded quick save: FILE (no state)`).

The pair is tied by a stamp in both headers: the quick save's `time` (seconds) and `vblank`. The
state is written with the quick save's time, not the clock's (`port_state_request_quick_save`), and
at the end of the same vblank, so the two match; F4 uses the state only when its build id, time and
vblank are the quick save's. A state is never loaded in place of a quick save it was not taken with:
two F2s match only if the same build made them in the same second at the same vblank count. A state
still being written in the background is finished before F4 reads it. A state that passes these
checks but turns out damaged when it is read hands the load back to the quick save
(`port_quick_exact_failed`).

### Save slots

A save slot is a playthrough: a folder `saves/slotNN/` in the data folder (`port/platform/save_slots.c`):

```
saves/slot01/
  slot.ini              name (automatic: "Slot 1", or the one typed on the Load screen), created, last_played
  quick/q0.stquick      the quick-save ring: q0..q2, each with qN.ststate (its exact state),
  quick/q0.ststate      qN.stamap (the automap's fog) and qN.stthumb (its picture) beside it
  quick/q0.stamap
  quick/q0.stthumb
  saves/s0001.stsave    the manual saves (save points, the save prompt): numbered from 1, with
  saves/s0001.stamap    sNNNN.stamap and sNNNN.stthumb beside them; no exact state
  saves/s0001.stthumb
  ...
```

- **The ring:** F2 writes into a member that holds no quick save (none, or one that does not read), else into the
  one with the oldest stamp (time, then vblank). Nothing is renamed: each F2 writes one member's files, as before
  (the state through `.part`, then renamed), so a crash loses at most the save being written. F4 loads the member with
  the newest stamp.
- **The current slot** is remembered in the settings file (`current_slot`, through `settings_write`,
  docs/M2_FEATURES.md), and the next session starts in it. The default, slot 1, is not written (a file without the
  key starts in slot 1; going back to slot 1 takes the line out); a value that is not a slot (1..9999) is ignored.
  A load from another slot on the Load screen (below) makes that slot the current one; `--save-slot N` chooses
  it on the command line, and remembers it the same way.
- **From the F1 menu** (General > Save Slot): choosing a slot there changes nothing by itself. Quick Load from another
  slot makes it the current one; Quick Save writes only into the current slot or one with no saves, which then becomes
  the current one (`port_quick_request_save_in`, `port_quick_request_load_from`; the slot is looked at again when the
  save is written, and another playthrough's is refused). The automap's fog comes with the save loaded, as with F4.
  Headless runs read no settings file unless `--render-settings` names one, so the tests start in slot 1.
- A slot's folder and its `slot.ini` are made by its first save; F2 and F4 set `last_played`.
- F6 / Shift+F6 (the quick-save slots 0..9, until 2026-12-12) are gone, with the `save_slot` key (an older file's
  line is left out the next time the file is written). The old `quicksaves/` and `states/` folders are not read
  for play (`states/` stays the command line's, below); nothing is imported from them.

Tests: `save_slots` (`cmake/save_slots.cmake`), `menu_save_slots` (`cmake/menu_save_slots.cmake`), `quick_state_pair`, `save_screens`.

### Save screens

The game's memory card screen (`card_screen_run`: the save points, the save prompt, the pause menu's "Load data",
the title's CONTINUE, the load after a game over) is taken over by the port's Load and Save screens
(`port/ui/save_screen.cpp`), which look like the card screen: "The look" below. The decomp marks the place: `KF_PORT_TAKE_OVER(card_screen,
arg)` at the top of `card_screen_run` expands to nothing in the retail build (the byte match stays), and to a call
of `port_take_over_card_screen` (`game/st_saves.c`) in the port, which returns what the card screen would have
(1: a save or a load done, 0: backed out, with `viewer.card_screen_done` set as the card screen sets it).

- **Load**: first the slot picker: every `saves/slotNN` folder as a row (four in view, scrolling, no limit) with its name and the
  world and region of its newest save; beside the rows the focused slot's picture (its newest quick save's), how many
  saves it has, SP, play time and when it was last played. The focus starts on the current slot. Enter shows that
  slot's saves: its quick saves (newest first), then its manual saves (newest first). Each row: QUICK or SAVE N, the
  date saved, world and region, NG+ and CLEARED; beside them the focused save's picture, HP, MP, SP, play time, kills
  and items. A quick save loads as F4 does (its exact state when it pairs, else its data, "What F4 loads"; the line at
  the bottom says which); a manual save is the game's own save data, loaded through `save_unpack_data` as the card's.
  A load from another slot makes it the current slot.
- **Save**: the current slot's manual saves, NEW SAVE at the top with where the player stands beside it (picture, place, HP,
  MP, play time: `port_saves_here`), laid out as the Load screen's. Writing over one asks first. Z / C (Previous / Next Page, LB / RB, or a click on the SLOT prompt) choose
  another slot to save in: every slot, then a new one (the first unused number, "SLOT N (NEW)"); the title shows the
  slot saved in. A save in another slot makes it the current slot (F2 saves there from then on). The save is
  written through `save_pack_data` as the card's (the same bytes: test `save_screens`), with
  `viewer.save_point` set as `card_save_game` sets it; the file is the quick-save format (`port/platform/
  save_file.c`, header version 2, `kind` = manual) with its fog and picture beside it.
- **Delete**: a save (on a slot's saves), or a whole slot (in the slot picker), after a warning that it cannot be
  brought back. There is no trash: the files are removed.
- **Back** (Escape, Backspace, Tab, the controller's B, the right mouse button) on a slot's saves returns to the slot picker; on the picker it
  returns what the card screen's cancel returns: the pause menu's
  "Load data" goes back to the pause menu, a save point to play, the save prompt to its choice, the game over to
  its menu. While a screen waits for its choice it holds the game still (`menu_paused`, with a window); once chosen
  it lets the game run, which takes the choice and closes it (`port_saves_waiting`).
- **The title** (`game/st_title.c`): CONTINUE opens the same picker in TITLE.EXE, before ST.EXE starts; the press is
  kept from the title and its timeout held while the picker is open. Back on the picker is the title's menu again
  (retail's CONTINUE backed out would start a new game: `game_load_start_file`). A save chosen gives the title one
  START: it goes on to ST.EXE as for CONTINUE, and ST.EXE's take-over of its first card screen loads that save at
  once, with no screen (`port_saves_title_open`, `port_saves_title_poll`).
  NEW GAME with nothing saved in any slot starts in slot 1 with no picker. Otherwise the picker opens in its new
  game form ("NEW GAME: CHOOSE A SLOT"): "New slot" first and focused (the first slot number without a folder),
  then the slots. A slot with saves asks first ("START A NEW GAME IN THIS SLOT?", its saves deleted for good); yes
  clears it and makes it current. Back is the title's menu. The game then starts as retail's NEW GAME (the opening
  text, then ST.EXE).
- **New Game+**: a save in which the game was finished shows CLEARED, and under the title's CONTINUE it offers NEW GAME+ (N, or
  the controller's Y; "New Game+" below).
- **F1 > General > Save Slot** ([F1_MENU.md](F1_MENU.md), "General") quick saves and loads in a chosen slot, and has
  Open Saves Folder (`<data>/saves` in the file manager).
- **One press, one choice**: a key or controller button that chooses, backs out or deletes and is held when a
  screen opens, or when a press shows its next page or a question, is ignored there until let go and pressed again;
  a key's auto-repeat never chooses. (A real controller's state is ahead of its event: the title saw CROSS held and
  opened the picker, then the same press's event chose New slot, the owner's report of 2026-12-13. Since 2026-12-19 the game's buttons come
  from the events too.) `--kbm-events`'
  `padlead down|up BUTTON` gives that order in tests (the state at once, the event a vblank later).
- **Rename**: a slot's name, typed in the slot picker (R, or the controller's Y); empty goes back to
  "Slot N".
- Keys: arrows / d-pad move, Enter, E / A chooses, Escape / B backs out, Z / C or LB / RB change the slot,
  Delete / X deletes, R / Y renames (the picker), N / Y starts a New Game+ (a cleared save); the mouse points and clicks (rows, arrows, prompts, YES and NO), the
  wheel moves the focus; the game's menu sounds. F1, F2, F4 and the other keys of `keys.c` do nothing while a screen is open.
- **Pictures** (`.stthumb`): the play picture when F2 is pressed or the Save screen opens, at most 256x144 (the
  picture's shape: 4:3 is 192x144), RGBA, behind a 16-byte header (`STTHUMB`, then the width and height, u16 at 8
  and 10). The native renderer's last picture shown, or the oracle's display; a picture almost all black (a fade)
  is not kept. Older quick saves have none ("NO PICTURE").
- **The look** (`port/ui/save_view.cpp`): the card screen's panel, boxes, question and title (its letters off the disc; NEW GAME is
  put together from them) in the game's font, on the HUD's canvas ([ON_SCREEN.md](ON_SCREEN.md)): all of it is in the 4:3
  screen's 320 x 240 pixels, so it is whole at 240 lines, follows the internal resolution and goes through the CRT
  filter. Menu Size does not change it. The game behind is darkened. A long name passes by while it has the focus and
  is cut short elsewhere. The oracle renderer has it too (`port_osd_set_menu`). `save_screen.h` says what is on a screen as
  words (`save_sheet.h`), `save_view.h` draws that and says what is under the pointer.
- **Where the card screen still runs**: with `--card` (the developers' memory cards), `--input` replays, `--timing`
  and `--state-out` runs, and headless runs without `--saves` or `--saves-pick`, so the PCSX-Redux comparisons and
  the card tests run the game's own screen as before. The card saves are not imported (owner's decision,
  2026-12-12).

| Option | Meaning |
| --- | --- |
| `--saves` | headless too: the port's screens in place of the card screen (tests) |
| `--saves-pick VBLANK:WHAT[,...]` | (implies `--saves`, without drawing) a choice on the screen open at or after that vblank: `new` (save as new), `back`, `quick` (the newest quick save), `newest` (the newest manual save), `qN`, `sN` |


### New Game+

The game marks a playthrough finished itself: the Void sets story flag 39 (`event_flags2` bit 7) as the king dies, and the save
offered after the ending, and every later one, has it. Retail does no more with it than take the warp to the Void away. The Load
screen shows such a save as CLEARED (`SaveFileFacts.cleared`), so saves from before this existed, and a memory card's, have it too.

NEW GAME+ on the title's CONTINUE (N, Y or a click; asked first) starts a **new game** in the first unused slot
(`port_saves_choose_new_game_plus`): the title goes on as for NEW GAME, opening text and all, and the cleared save is only read. When
ST.EXE has set the new game up and before it loads anything (`KF_PORT_HOOK(start_given)`), `game/st_new_game_plus.c` adds from it:

| Brought | Not brought |
|---|---|
| gear (items 0..265) with its wear and its place in the bag | what was worn (it lies in the inventory) |
| Cunes, torches, lamps, Sacred Feathers, potions and the other things used up, Dorado's Ashes | keys (272..280), the story's items (297..301, 303..305), Soul Pods (310..313) |
| the creature book (creatures seen) and the creatures owned in versus mode (killed), the versus team | stats and SP, play time, counts, items lost in versus |
| the pause menu's options and buttons | everything in the tower: creatures, items, doors, story, shops, the automap's fog, mods' data and items |

- Quest items would break it: with a Spirit Key (303) in the inventory the Rotting Cavern's creature is gone from the start.
- Only the gear brought counts as collected (`collected_bits`), so nothing the player has turns up a second time: not on the ground, from a
  creature (whose next drop then has the chance) or in a shop. The scenes that hand gear over give something else, as the game made them
  to. Gear the save had once and has no more (traded, lost in versus) can be found again.
- A piece that every new game begins with stays one, new.
- (The LONG SWORD in area 27's list is no piece to find: it is the model of the sword the player leaves in the slot there.)
- Which New Game+ it is (1..63) is kept in `event_flags2` bits 26..31, which the game never uses, so any save keeps it. The Load screen shows
  NEW GAME+, NEW GAME+2, ...
- The pause menu's and the game over's Load screens show CLEARED, but only the title can start one.

Tests: `st_save_screen_test` (the screens' words and places on made-up saves), `new_game_plus` (`tools/new_game_plus_test.py`): the first quick save is byte for byte a new game's but for the table's left side and
what counts as collected.

### Where they work

| Where | F2 save | F4 load (state) | F4 load (quick save) | F10 teleport |
| --- | --- | --- | --- | --- |
| in play | yes | yes | yes | yes |
| pause menu, its pages, the card screen | yes | yes | yes | waits for play |
| boot movies, title, opening text, ending (and their XA) | refused | yes | yes | yes |
| a card file open (the game reading or writing a save) | refused | refused | refused | waits |
| a scene, an area loading | waits | yes | waits | waits |

A state's load switches the program and the area overlay to the state's, wherever it is pressed:
F4 on the AGETEC logo puts you straight into the game. When F4 falls back to the quick save
outside play (the front end, a menu), or F10 is pressed there, the machine resets to a snapshot of
its boot taken at start, goes on into ST.EXE as a new game, and the save image (or the warp) is
taken at the first frame in play. In the front end F9 picks a place once the game has run in this session; F10 with nothing
picked starts the game. Refused cases say why on the screen:

- a quick save in the front end: there is no save data before the game starts;
- anything while a card file is open: the card image is yours, not the moment's (below), and the
  open file is not in a state; it lasts a fraction of a second;
- "waits": the request is taken when the game can (within two seconds for a key), else dropped
  with a message.

A line at the top left of the picture says what happened ("Saved", or why not; a path's backslashes drawn as '/', the game's font has none);
the log gets the same line. The files are in the data folder: `ST_DATA_DIR` if set, else
`%APPDATA%\zeptar` on Windows, `$XDG_DATA_HOME/zeptar` or `~/.local/share/zeptar`
on Linux:

- `saves/slotNN/quick/qN.stquick`: the quick saves (F2), each with `qN.ststate`, the exact state
  taken in the same vblank ("Save slots" above);
- `states/slotN.ststate`: the save states of `--save-state-at` and `--load-state` with a SLOT (no
  key uses them; F5 and F7 did before 2026-12-12).

| Option | Meaning |
| --- | --- |
| `--load-state [VBLANK:]SLOT\|FILE` | load a state at the start (or when the run reaches that vblank) |
| `--save-state-at VBLANK:SLOT\|FILE[,...]` | save a state at the end of each of those vblanks |
| `--build-id` | print this build's id and exit |
| `--quick-save-at VBLANK[:FILE]` | a quick save and its state (as F2: into the save slot's ring, or FILE), once in play at or after that vblank |
| `--quick-load VBLANK\|[VBLANK:]FILE` | a load (as F4: the slot's newest, or FILE; the state, else the quick save) |
| `--save-slot N` | play in save slot N (remembered: `current_slot`) |
| `--quick-image-only` | quick loads use the save image even when the exact state would do |
| `--teleport [VBLANK:]AREA[:PLACE]` | warp to arrival point PLACE (from 1, default 1) of AREA, once in play |
| `--press VBLANK:KEY[,...]` | press a key (F2 F4 F9 F10, `S-F9` with shift; other F keys do nothing) at that vblank, through the keys' own path |

All of them work headless (`--headless --no-audio`), which is how the tests and bug reports use
them. A state's SLOT is 0..9 (`states/slotN.ststate`); anything else is a file path.

## Save states

### What a state holds

The whole PS1 side, as named sections (`st_state_tool info FILE` lists them):

- main RAM (2 MiB), the scratchpad and the mailbox;
- every image's data and bss, between its markers: ST.EXE, the front-end programs, every FDAT
  overlay (the same ranges `image_layout` checks);
- the game's stack (4 MiB, the fiber below) and where the game stopped;
- the vblank counters, the events, the heaps, `rand()`, the pad, the CD drive and its stream
  ring, MDEC, LIBSND, the overlay installed and the program running;
- the GPU (VRAM, the drawing and display state), the GTE, the SPU (all of it, with the reverb
  work area), the XA decoder, the audio output's queues;
- in the comparison build also the input replay and the timing hooks' call depth;
- the automap's fog of war (`amap`: host data, empty with the automap off; `st_state_tool same` leaves it out,
  [AUTOMAP.md](AUTOMAP.md)).

A state is 16.2 MB in memory and about 1 MB on disk: a versioned header (`port/platform/
state_file.h`: magic `STSTATE`, build id, vblank, frame, program, area, the body's size and hash),
then the body in 4 MiB LZ4 blocks. It is written by a background thread (`.part`, then renamed),
so saving costs the game one copy.

Not in a state: the memory card. The card image belongs to you, not to the moment: loading a
state does not roll it back, and saving is refused while the game has a card file open (in the
card screens).

### How it works

The game runs on a fiber, a stack of its own at a fixed address (`port/platform/fiber.c`). At
the end of every vblank (`port_vblank`) it switches to the host's stack, which runs the window,
the audio device, the quick saves and the save states, then switches back. So when a state is
taken the game is stopped at the same point every time, inside `port_vblank`, and its whole stack
is plain memory to copy. Everything else the game points at is at a fixed address too: main RAM is
mapped at `0x100000000000`, and the program is linked without ASLR (Windows at
`0x7ff600000000`, Linux `-no-pie`). A pointer in a state therefore means the same in the next run
of the same build. Nothing is built with a stack protector (its canary is per process, and the
game's stack holds frames of host code); on Linux every library symbol is bound at start (`-z now`:
the lazy resolver would otherwise run on the game's stack at a first call), and the disc image is
read unbuffered.

Host work the game asks for between vblanks (the quick saves' files and messages, the teleport's
disc scan) runs on the host's stack too (`port_fiber_call_host`): the game reads some locals it
never set, so library frames that one run left on its stack would make that run differ from a run
that loaded a state.

A load copies every part back and switches to the game's restored stack. The audio output
cross-fades from its last sample over 441 samples (10 ms), so a load does not click.

The base only has to be the same every run; the game itself runs the same at any base or with
ASLR. Build a test program elsewhere with `-DST_IMAGE_BASE=0x140000000` (any hex base) or
`-DST_IMAGE_BASE=ASLR`; its states work only in that build, like any other build's.

History: the base `0x7ff600000000` was first chosen to dodge a decomp bug. A sound bank slot's
buffer pointer was typed `s16 *` and its state read as `block[2]` (retail's offset 4), which on a
64-bit host is bits 32..47 of the buffer's data pointer; `model_load` wrote 2 there when it read 1.
At the default base `0x140000000` those bits are 1, and s_area, s_combat, s_items and s_soak
crashed. The decomp now names the field (`StVabSlot.buf`, a `StSoundBuf *`, decomp PR #24), and
all 13 schedules match with the program at `0x140000000`, at `0x300000000` and with ASLR.

### Builds: a state loads only in its own build

A state is the program's memory: its structures' layout, its code's addresses. So it loads only
in the build that made it. Each build has an id, a hash of its code sections and their layout
(`--build-id`); a state carries it, and a load in another build is refused with a message saying
so, nothing changed. Any rebuild that changes code changes the id; the comparison build and the
normal build differ, and so do Windows and Linux.

For play across updates use quick saves. To keep old states usable, keep the build:
`tools/archive_build.sh` copies the program, its SDL3 library and `st_state_tool` to
`../st-builds/<commit>/` (or `$ST_BUILDS`), with `build_id.txt`. Put bug states in `st-builds/bugs/`,
named after the build folder they load in.

### Bug reports

`--save-state-at` takes states headless, at exact vblanks; with the comparison build's input
replay the same run can be taken again and again. A bug report is the state file plus the build
folder it loads in. Saving refuses with `--timing` (the timing replay's place in its trace is not
in a state).

### `st_state_tool`

- `st_state_tool info FILE...`: the header and the sections.
- `st_state_tool same A B`: whether two states hold the same game: every section but the stack's
  unused part. The game's stack also holds garbage from host library calls made on it (`fread`,
  the log) below and between its live frames, which differs from run to run without mattering; the
  differing stack bytes are counted, not compared. Exit 0 when the same.
- `st_state_tool diff A B [MAX]`: the first differing ranges of each section.
- `st_state_tool spoil FILE build|body` (tests): gives the file another build's id, or damages its body.

## Quick saves

A quick save is the game's own save data: the `StSaveData` image `save_pack_data` fills for the
memory card (the area, the player's position and heading, HP and MP, stats, items, equipment, the
world's flags), behind a small PC header (`quicksave.c`: magic `STQUICK`, the vblank, the build,
the area and position for the message). Like the card saves (the save point, the save prompt), it
first records the area the player is in (`area_save_snapshot`: its creatures killed, ground items
taken, doors opened), from which a load counts the area list's kill percentages. Taking one changes
nothing in the game (that record and the first card save's `save_id`, drawn from VSync and
`rand()`, are put back). Quick saves made before 2026-12-05 lack the record of the area they were
taken in: their image loads that area as it was when the player last entered it (or saved on a
card), with its kills since then at 0%.

F4 loads it the way the pause menu's "Load data" does after its card screen (`player_update`):
the sound sources stopped, the save unpacked, the fades, the equipment reloaded, the area loaded
blocking, the motion stopped (`game/st_quicksave.c`). The game goes on from there, in play. If
the same build made the exact state beside it with the same F2, that is loaded instead, so the
creatures stand where they stood; otherwise the image is loaded ("What F4 loads" above).
`--quick-image-only` always loads the image.
The header keeps a hash of the image, as the card's file list keeps a sum of each save: a file that is damaged is
not loaded (`[saves] ... damaged, not read`). Saves from before 2026-12 have none and load unchecked.
With the automap on, the fog of war goes beside it as `qN.stamap` and comes back with it
([AUTOMAP.md](AUTOMAP.md), "Where the fog is kept").

Quick saves and loads are taken in play at the start of the area's frame hook, where the
game's own doors and loads run; a quick save asked for in a menu page or on the card screen (the
frame hook idle) is taken at the end of the vblank (`st_quick_vblank`). Not while an area loads;
a quick save in play also only while the player's state is normal or hurt (`viewer.state`), a load or a
teleport not during a scene. Outside play see "Where they work". A key's request the game cannot take within two seconds is dropped with a message; the
command line's wait.

## The teleport

The game has no table of arrival points. An area is entered through another area's warp object
(kind 237, entered with the event button, or 239, walked into), whose parameters name the
target area, cell, offset and heading (`objects_update`). `game/st_teleport.c` reads every
area's object records from `ST\COM\FDAT.T` (member `area * 10 + 3`, the records
`area_load_update` reads) and collects those targets per area; area 0 also gets the new game's
start. F9 walks through them ("Teleport to area 13, point 2 of 5"; the log and the F1 menu also say where it leads in from), F10
goes, and the warp is the game's own `player_warp`, as a door does.

The F1 menu's Tools tab also copies where the player stands to the clipboard (Copy Position) as one
line, `area 0 pos 250160 263616 258048 heading 3072  # SHADOW TOWER (load: Shift+F1 > Tools > Paste Position)`: the area,
`viewer.position` (4096 a cell, the eye) and `viewer.view_rot.vy` (4096 a turn), then, after `#`, the
area's name and how to load it, for whoever reads it. Paste Position teleports to such a line
through the same `player_warp` (`port_teleport_exact`: the cell and the rest of each coordinate, as
`viewer.warp_return` holds them); what follows `#` is ignored, so the line can be edited or shared.

A teleport also sets where a warp back returns (`viewer.warp_return`, which a warp object sets): the
shops (areas 44..47) send the player back there when the visit ends, so a teleport into one comes
back to where it was made.

Areas no warp leads to (1, 3, 4, 40: reached by seamless passages or lifts) get their own objects'
positions instead, save and healing points first: 768 units in front of the object, facing it (on the
object itself its collision holds the player still; area 1's first point is now one step from its save
point, E saves). A point whose cell has no map block (area 4's doors stand on their block's edge, their
offset 2560 past it, over nothing: the player fell to his death) is brought back inside the object's own
block. Known limits:

- a new character teleported deep into the game is killed quickly (areas 13, 20, 33, 37, 44..47
  within seconds);

## Tests

With `ST_TEST_DISC` (docs/BUILDING.md, "Tests"):

- `state_*` (`cmake/state_round_trip.cmake`): a run saves at vblanks A and B; a second run loads
  the state from A (at its start, or at a vblank of a run of its own: an overlay switch) and saves
  at B; `st_state_tool same` must find the same game, VRAM and SPU included. Cases: area 0 idle
  (`area0`, `area0_mid`), during and just after an area change (`area_loading`, `area_changed`), a
  creature attacking (`combat`), saved in area 4 and loaded in area 0 (`overlay_switch`), the boot
  movies with their XA (`movies`), the title music (`title`), the opening text (`optxt`), and in
  the comparison build the menu open with the input replay (`menu`) and the memory card screen
  (`card`, `tools/state_tests/menu_card.txt`). An in-game state loaded elsewhere: in the boot
  movie's first frames (`from_boot`), in the opening movie's XA (`from_movie`), in the title
  (`from_title`), and in the comparison build in the pause menu (`from_menu`) and on the card
  screen (`from_card`). (A state saved without an input replay ends the replay of the run that
  loads it.)
- `state_audio`: a state loaded in the title music at 10.8 s; `st_wav_check` finds no click.
  `state_audio_movie`: the same for an in-game state loaded in the opening movie's XA (25 s).
- `state_keys`: F2 in play, then F4 in the boot movie (the state) and F2 after it, by `--press`.
- `quick_state_pair` (`cmake/quick_state_pair.cmake`): F2 writes the quick save and its state into
  q0, q1, q2, then the oldest (q0) again; F4 loads the newest's state; it falls back to that quick save
  when the state is another build's, missing, damaged, or an earlier F2's with the same vblank
  (`st_state_tool spoil FILE build|body` fakes the first and the third); with the newest gone F4 loads
  the next newest from its own state (and falls back for it alone), and F2 fills the empty member; F4
  in an empty slot changes nothing.
- `save_slots` (`cmake/save_slots.cmake`): `--save-slot` chooses a slot and the settings file
  remembers it (an older file's `save_slot` leaves it), F2 / F4 use that slot's folder, and F6 does
  nothing.
- `save_screens` (`cmake/save_screens.cmake`): a save at area 1's save point through the Save screen equals, byte
  for byte, the card's save at the same vblank (but for the bytes `save_pack_data` leaves as they were); it loads
  from the pause menu's "Load data"; a quick save loads from the Load screen exactly, and from its data without its
  state; the keyboard deletes a save and renames the slot.
- `save_screens_back` (`cmake/save_screens_back.cmake`): Escape, the controller's B and the right mouse button
  back out of the pause menu's Load screen (to the pause menu, which opens it again), the save point's Save screen
  (to play) and the slot picker's own back (to the picker, then out), with the menus holding the game as with a
  window (`--menu-pause-headless`); the game goes on each time (F2 saves in play). The Save screen's C to a new slot
  and a save there (slot 2 current, F2 saves in it), then LB back to slot 1 and a save there (slot 1 current).
- `save_screens_held` (`cmake/save_screens_held.cmake`): controller presses held 8 vblanks, with `padlead`'s order,
  at each hand-over (the title's NEW GAME and CONTINUE, a slot's saves, the new game's question, the pause menu's
  LOAD DATA, the save point, the write-over question): each screen or question waits for the next press.
- `save_screens_title` (`cmake/save_screens_title.cmake`): the title's NEW GAME with nothing saved (slot 1, no
  picker), with a saved slot (New slot: slot 2; back to the title's menu, then the slot, the warning, yes: the slot
  cleared, slot 1 current) and CONTINUE (back to the title's menu, CONTINUE again, the slot, its quick save loaded
  exactly, F2 in play), each with the keyboard, the controller and the mouse.
- `quick_image` (`cmake/quick_round_trip.cmake`): a quick save in area 3, loaded from its image in
  a new run, puts the player back in area 3 where it was; asked for in the title, it goes
  straight into the game; its image holds area 3 as the game records it on leaving the area.
- `st_osd_test`: the on-screen line.

The state-compare schedules, `s_end` and the front-end comparisons match as before
(`tools/state-compare/README.md`): states change nothing in a run that does not use them.
