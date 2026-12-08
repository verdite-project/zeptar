# Save states, quick saves and the teleport

Three ways back to a place in the game, for playing (the game is hard and its saves are far
apart) and for bug reports (a state reproduces the moment exactly):

- **Save states** (F5 / F7): everything, exact. A state loads only in the build that made it.
- **Quick saves** (F2 / F4): the game's own save data plus where you stand. They survive updates.
- **The teleport** (F9, F10, `--teleport`): to an area's arrival points, through the game's own warp.

## Keys and files

| Key | Does |
| --- | --- |
| F5 / F7 | save / load a state in the current slot |
| F6 / Shift+F6 | next / previous slot (0..9, shared by states and quick saves) |
| F2 / F4 | quick save / quick load in the current slot |
| F9 / Shift+F9 | pick the next / previous teleport target (the line on screen names it) |
| F10 | teleport to it |

The slot is remembered: F6 and the F1 menu's Slot write it into the settings file (`save_slot`, through
`settings_write`, docs/M2_FEATURES.md), and the next session starts in it. The default, slot 1, is not written (a
file without the key starts in slot 1; going back to slot 1 takes the line out); a value outside 0..9 is clamped. Headless runs read no settings file
unless `--render-settings` names one, so the tests start in slot 1. Test: `quick_slot_settings`
(`cmake/quick_slot_settings.cmake`).

### Where they work

| Where | F5 save | F7 load | F2 quick save | F4 quick load | F10 teleport |
| --- | --- | --- | --- | --- | --- |
| in play | yes | yes | yes | yes | yes |
| pause menu, its pages, the card screen | yes | yes | yes | yes | waits for play |
| boot movies, title, opening text, ending (and their XA) | yes | yes | refused | yes | yes |
| a card file open (the game reading or writing a save) | refused | refused | refused | refused | waits |
| a scene, an area loading | yes | yes | waits | waits | waits |

A load switches the program and the area overlay to the state's, wherever it is pressed: F7 on
the AGETEC logo with an in-game state in the slot puts you straight into the game. A quick load
or a teleport outside play (the front end, a menu) loads the exact state beside the quick save if
this build made it; otherwise the machine resets to a snapshot of its boot taken at start, goes
on into ST.EXE as a new game, and the save image (or the warp) is taken at the first frame in
play. In the front end F9 picks a place once the game has run in this session; F10 with nothing
picked starts the game. Refused cases say why on the screen:

- a quick save in the front end: there is no save data before the game starts;
- anything while a card file is open: the card image is yours, not the moment's (below), and the
  open file is not in a state; it lasts a fraction of a second;
- "waits": the request is taken when the game can (within two seconds for a key), else dropped
  with a message.

A line at the top left of the picture says what happened ("State saved: slot 1", or why not; a path's backslashes drawn as '/', the game's font has none);
the log gets the same line. The files are in the data folder: `ST_DATA_DIR` if set, else
`%APPDATA%\shadowtower` on Windows, `$XDG_DATA_HOME/shadowtower` or `~/.local/share/shadowtower`
on Linux:

- `states/slotN.ststate`: the save states;
- `quicksaves/quickN.stquick`: the quick saves, each with `quickN.ststate`, the exact state taken
  in the same vblank.

| Option | Meaning |
| --- | --- |
| `--load-state [VBLANK:]SLOT\|FILE` | load a state at the start (or when the run reaches that vblank) |
| `--save-state-at VBLANK:SLOT\|FILE[,...]` | save a state at the end of each of those vblanks |
| `--build-id` | print this build's id and exit |
| `--quick-save-at VBLANK:SLOT\|FILE` | a quick save, once in play at or after that vblank |
| `--quick-load [VBLANK:]SLOT\|FILE` | a quick load, once in play |
| `--quick-image-only` | quick loads use the save image even when the exact state would do |
| `--teleport [VBLANK:]AREA[:PLACE]` | warp to arrival point PLACE (from 1, default 1) of AREA, once in play |
| `--press VBLANK:KEY[,...]` | press a key (F2 F4 F5 F6 F7 F9 F10, `S-F6` with shift) at that vblank, through the keys' own path |

All of them work headless (`--headless --no-audio`), which is how the tests and bug reports use
them. A SLOT is 0..9; anything else is a file path.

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
the same build made the exact state beside it, that is loaded instead, so the creatures stand where
they stood; after an update the image is loaded. `--quick-image-only` always loads the image.
With the automap on, the fog of war goes beside it as `quickN.stamap` and comes back with it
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
start. F9 walks through them ("Teleport to area 13, point 2 of 5 (the way in from area 12)"), F10
goes, and the warp is the game's own `player_warp`, as a door does.

The F1 menu's Tools tab also copies where the player stands to the clipboard (Copy Position) as one
line, `area 0 pos 250160 263616 258048 heading 3072  # SHADOW TOWER (load: F1 > Tools > Paste Position)`: the area,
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
point, F saves). A point whose cell has no map block (area 4's doors stand on their block's edge, their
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
- `state_keys`: F5 in play, then F7 in the boot movie and F2 after it, by `--press`.
- `quick_image` (`cmake/quick_round_trip.cmake`): a quick save in area 3, loaded from its image in
  a new run, puts the player back in area 3 where it was; asked for in the title, it goes
  straight into the game; its image holds area 3 as the game records it on leaving the area.
- `st_osd_test`: the on-screen line.

The state-compare schedules, `s_end` and the front-end comparisons match as before
(`tools/state-compare/README.md`): states change nothing in a run that does not use them.
