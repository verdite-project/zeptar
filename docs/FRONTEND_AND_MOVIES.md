# Front-end programs and movies (M1)

Shadow Tower is seven PS1 programs. PSX.EXE, the boot program, loads one at a
time at 0x80011000 and, when it returns, the one whose index it left in the
mailbox's next-program byte (0x800103f0). M0 ported only ST.EXE. M1 runs the
four front-end programs too, with the movies and the CD's XA audio they need.

| Index | Program | What it does | Next |
| --- | --- | --- | --- |
| 0 | STR.EXE | first run: AGETEC.STR (START cannot skip it), the FLOGO320.TIM logo, OPEN.STR; next run: DEMO.STR with the title blended over it | TITLE |
| 1 | TITLE.EXE | the title picture and menu, TITLE.XA, the menu sounds | new game: OPTXT; continue: ST (mailbox byte 1 = 2); versus: VS; timeout (1,320 frames without a press): STR |
| 2 | OPTXT.EXE | the opening text over OPTXT.XA; START ends it | ST |
| 3 | ST.EXE | the game | TITLE after a game over, END after the ending |
| 4 | END.EXE | END.STR (24-bit), then STAFF.STR (16-bit) with the staff roll drawn over it | TITLE |
| 5 | VS.EXE | versus mode: the setup page, the card screens (the port's Load screen), the team screens, the matches | TITLE |

## Building the programs

`CMakeLists.txt` ("The front-end programs") compiles each program's units from
the decomp's `config/units.toml` (`STR.EXE`, `TITLE.EXE`, `OPTXT.EXE`,
`END.EXE`) like the FDAT overlays: every symbol a program's objects define is
renamed with the prefix `prg_<name>_` (`cmake/overlay_rename.cmake`), so their
`main`, `display`, `next_program`, `pad_data` and the rest no longer collide
with each other's or ST's. Each program is an image between two markers
(`port/platform/image_marker.c`): its `.data` is put back and its `.bss`
cleared on every run, as loading it from disc did. The `image_layout` test
checks the `prg_` globals lie inside their markers.

`game/st_programs.c` is PSX.EXE's loop. Options:

| Option | Meaning |
| --- | --- |
| `--start PROGRAM` | the first program (`str`, `title`, `optxt`, `st`, `end`, `vs`); `st` is as after OPTXT.EXE (mailbox byte 1 = 1) |
| `--until-program P` | exit 0 when program P starts (the `frontend_*` tests) |
| `--skip-frontend` | M0's behaviour: STR, TITLE (as a new game), OPTXT and END are skipped, so a run with no input reaches ST (`boot_headless`) |

Without input a run never reaches ST on its own, as on the PS1: the title
times out to the attract movie and back.

## Skipping the boot movies

On the PS1, START cannot skip AGETEC.STR and the FromSoftware logo reads no
input. The port lets a new START or CROSS press (Enter on the keyboard) while
STR.EXE runs skip the piece on screen, without changing the decomp
(`port/sdk/intro_skip.c`): in a movie, the next frame StGetNext hands out says
it is past the end frame, so the game's own end-of-movie path stops it, and its
picture is cleared (the logo shows the movie's 24-bit buffer for a frame as
15-bit: black when the movie has run out, garbage when it was cut off); on the
logo, VSync returns at once until the next movie starts. The press is kept from
the game until it is released, so one press skips one piece (the logo's press
does not also end OPEN.STR). Replays (`--input`) are not affected.
`st_intro_skip_test` tests the logic.

## The title's PRESS START

On the PS1 only START opens the title's menu, which then takes START or CROSS.
The port lets CROSS open it too (the interact key E, or F in Keyboard Only, a click, a controller's
bottom button), without changing the decomp (`game/st_title.c`): while the title
waits, a held CROSS reads as CROSS and START. One press only opens the menu;
choosing takes another. Replays (`--input`) are not affected.
`frontend_title_interact` tests it.

## The title's VS MODE

VS MODE runs VS.EXE, versus mode, as on the PS1 (`--start vs` starts there).
What the port adds to it, a computer opponent and a setup that one player can
run from one save, is in docs/VERSUS.md.
`frontend_title_versus` tests that the title starts it, `versus_saves` the
loads and saves below, `frontend_vs`, `render_compare_fe_vs` and `state_vs` its
setup page, pictures and save states.

- **The saves.** Each player fights with the creatures of one of their Shadow
  Tower saves. 1P LOAD/SAVE and 2P LOAD/SAVE show the card screen's own choice;
  LOAD then opens the port's Load screen, and SAVE writes the team chosen into
  the save that player loaded (`game/units/vs/vs_saves.c`, the decomp's
  `KF_PORT_TAKE_OVER(vs_card_choose, ...)`). A player without a save is
  lent the one the other loads, and both may load the same save; only a match for items needs the saves of two playthroughs, as on the
  PS1. Such a match's result is written back to both saves
  (`port_saves_vs_*`, `port/platform/saves.c`). What would go into a quick save
  goes to a new manual save in its slot instead (the quick save's exact state
  beside it would not have it). With `--card`/`--card2`, a replay, or headless
  without `--saves`, VS.EXE's own card screens run on the emulated cards.
- **The controllers.** Player 1: the keyboard's left side and the first
  controller; player 2: the arrows and the number pad, and the second
  controller (docs/CONTROLS.md, "Versus mode"); outside a two-player match
  either works everything (docs/VERSUS.md). VS.EXE reads the PS1's pad as
  it is, so the bindings do not apply there.
- **The port's side.** VS.EXE's link-time heap bounds become the main-RAM
  arena's (`game/units/vs/rdata_bss_bounds.c`, as ST.EXE's); the SDK gained
  what it calls that ST.EXE does not (`InitPAD`, `SetPolyG4`, `MoveImage2`,
  `FntPrint`, ...).

END.EXE writes one PS1 address by number (`STAFF_ROLL_WORD`, 0x8002fd7c, a
word of its own `.sbss` nothing reads). The decomp spells it through
`kf/lib/abi.h`'s `KF_FIXED_ADDRESS`, which the port's override defines as the
variable's address.

END.EXE's staff roll also reads a row past the end of its table:
`play_staff_roll` keeps testing `staff_page_frames[staff_page]` after the
seventh and last page has faded out, so it reads `staff_page_frames[7]`, on
the PS1 the next 8 bytes of END.EXE's `.data`: LIBCD's register pointers
0x1f801800 and 0x1f801801, which no frame count reaches, so the screen stays
faded out to the end of STAFF.STR. In the port those bytes were the next
global (a pointer), and the roll faded back in over the last 18 seconds. The
decomp spells the row as `KF_PAST_END_ROW`, empty on the PS1; the port's
`kf/lib/abi.h` makes it the table's eighth row with the retail values.

`CdSearchFile` now clears all 16 bytes of the `CdlFILE`'s name before
writing it, as LIBCD's copy from its directory cache does: STR.EXE searches
AGETEC, OPEN and DEMO into one `CdlFILE`, and a shorter name left the end of
the longer one behind.

SDK calls only the front-end programs make: `SetPolyF4`, `LoadImage2`,
`StoreImage2`, `ClearImage2` (`port/sdk/gpu.c`, the immediate transfers as
the queued ones), LIBETC's `PadInit`/`PadRead`/`PadStop` (END.EXE;
`port/sdk/pad_etc.c`, over LIBPAD's direct mode). TITLE's and OPTXT's LIBSND
calls (`SsStart`, `SsVabOpenHead`, `SsVabTransBody`, `SsUtSetVVol`,
`SsSetSerialVol`, ...) are the port's LIBSND (`port/sdk/snd.c`, docs/AUDIO.md).

The movies are 24-bit: the players set `isrgb24` and convert the display
width themselves (`SetDefDispEnv(..., 480, 240)`, then `disp.w * 2 / 3`, the
480 halfwords of a 320-pixel row), so `PutDispEnv` takes `disp.w` as pixels
in either depth, and the reference renderer (port/gpu) reads 3 bytes a pixel
from VRAM's byte stream for the window and `--dump-frames` alike. Checked
against PCSX-Redux: the port's dumped frames of AGETEC.STR match the MDEC
output captured in PCSX-Redux to within 1 in over 99% of colour bytes, and
never by more than 5 (the IDCT rounding below).
The native renderer (`--renderer native`) draws the same displays from VRAM
(both depths, bilinear when scaled) and records the programs' `DrawPrim`s:
docs/M2_FRONTEND.md.

LIBPAD now reports port 1's digital pad as PCSX-Redux does: disconnected until
the first exchange after `PadStartCom`, then `PadStateFindCTP1` (a pad that
takes no actuator commands), where M0 answered `PadStateStable` at once. The
front-end programs keep the state they read; ST does not. ST's
`pad_wait_stable` polls `PadGetState` with `VSync(-1)` between polls, which
lets no time pass here: after 61 polls with no exchange `PadGetState` lets
one vblank pass (`port_busy_wait`), so the exchange comes.

## Movies

The two movie players (STR.EXE and END.EXE) follow Sony's sample player:
`strKickCD` starts a streamed read with `CdRead2`, `strNext` polls
`StGetNext` for a whole frame, `DecDCTvlc` turns its bitstream into run-level
data, `DecDCTin` starts the MDEC and `DecDCTout` takes one column of
macroblocks (24 halfwords by 240 lines in 24-bit, 16 in 16-bit) at a time;
the `DecDCToutCallback` callback (`strCallback`) starts the next column and
`LoadImage`s the one just done into VRAM, through the normal LIBGPU path.

### MDEC (port/mdec, port/sdk/press.c)

`port/mdec` is a model of the MDEC written from psx-spx: the run-level
decoding with its quantisation rules, the IDCT as psx-spx's `real_idct_core`
(two passes against the scale table), YUV to RGB with psx-spx's constants,
and 24-bit, 15-bit, 8-bit and 4-bit output, readable in any word counts; and
`DecDCTvlc`'s bitstream decoding for BS versions 1, 2 and 3. Its README lists
where psx-spx leaves the hardware's exact rounding open and what was chosen.
`st_mdec_test` checks the tables, the IDCT against a double-precision
reference (all within 1), the colour conversion, run-level decoding, the VLC
codes (every AC code, escapes, v3's DC) and reads in odd sizes.

LIBPRESS (`press.c`): `DecDCTin` writes the depth (mode bit 0: 24-bit, else
15-bit) and the STP bit (mode bit 1) into the run-level command word as
LIBPRESS does. `DecDCTout` decodes in the call. On the PS1 the transfer runs
while the game goes on and its end raises the callback; here a transfer the
callback starts is decoded at once and its callback runs after the current
one returns, never nested, so the two column buffers alternate as on the PS1.

### Streaming (port/sdk/cd.c, port/sdk/cd_stream.c)

`CdRead2(CdlModeStream | ...)` starts a real-time read. Each data sector's
`StHEADER` (frame number, sector number and count, size) places its 2016 data
bytes in its frame's slot of the game's ring (`StSetRing`'s buffer); a frame
whose sectors have all come is handed out by `StGetNext` (data and header,
whose `frameCount` the players increment) and freed by `StFreeRing`. A frame
that cannot get room, or whose sectors stop coming, is lost, as on the PS1.

Playback speed: the players are paced by the stream, not by a clock of their
own. A real-time read (`CdlModeRT`: movies, XA music and voices) delivers 150
sectors a second at double speed (75 at single), counted in the SPU's clock
(a sector every 294 samples, 2.5076 a 59.826 Hz vblank) without drift, so XA
arrives exactly as fast as it plays (docs/AUDIO.md, "Clocks"); other reads keep M0's 8 sectors a
vblank, so loads stay fast. Time passes only in VSync here, so a `StGetNext`
that finds no frame while the drive is still streaming lets one vblank pass
(as `KF_BUSY_WAIT` does); after 600 such vblanks without a frame it stops
waiting and the players' own poll count runs out, as their 0x800000 polls do
on the PS1. Measured: AGETEC.STR 103 frames in 314 vblanks (6 sectors a
frame), OPEN.STR 2,089 frames in 4,184 vblanks (5 sectors: 30 frames a
second), DEMO.STR 2,159 frames in 6,475, END.STR 2,465 in 4,929, STAFF.STR
1,619 in 3,243; no frame lost.

### XA audio (port/movie)

In a real-time read the drive sends XA audio sectors to the sound hardware,
not to the game: `cd.c` gives them to `port_xa_sector`, only the
`CdlSetfilter` file and channel when `CdlModeSF` is set (TITLE.XA, OPTXT.XA),
every one otherwise (the movies' interleaved sound). `xa_adpcm.c` decodes them
per psx-spx (4- and 8-bit, mono and stereo, 37.8 and 18.9 kHz, the four
filters, per-channel history across sectors); `st_xa_test` checks values
worked by hand. `xa_out.c` pushes each sector's frames to an audio stream of
its rate and channel count (`audio_stream_open`/`audio_stream_push`, the
contract with port/audio, which resamples it and sums it into the SPU's CD
input, as the PS1's drive feeds the SPU), so the game's CD volume and mix
(`SsSetSerialVol`, `SsSetSerialAttr`) apply to it. `ST_DUMP_XA=<file>` appends the
decoded audio to a raw 16-bit stereo 37,800 Hz file, to check it without
playing it. ST.EXE's own XA (music and voices, `src/game/sound/xa.c`) goes
the same way.

## Comparison with the retail game

`tools/state-compare` covers the front-end programs (its README, "Front-end
programs"): their frames' globals, and the movies' MDEC output transfer by
transfer. Results at M1 (Windows and Linux alike):

- The ten ST.EXE schedules still match on every frame. The power-on ones
  (s_main, s_walk, s_soak) and the game-over ones (s_death, s_soak) were
  re-recorded in PCSX-Redux to get the front-end runs' sync lines; their ST
  sync points did not move.
- TITLE.EXE (497 and 144 frames) and OPTXT.EXE (2,545 and 48) match on every
  frame. END.EXE (s_end) matches on all 4,083 frames.
- STR.EXE matches on 383 of its 385 frames. The two programs reach a frame at
  different vblanks (PCSX-Redux's player takes 3 vblanks for some frames
  where the port takes 2: 18 vblanks over 382 frames), so the START press of
  the schedule, which lands at the same vblank on both sides, reaches the
  port 9 frames later in OPEN.STR. The port's stream timing is the 2x
  drive's average rate, not a model of PCSX-Redux's seek and sector timing.
- Movie pixels (both players decode 24-bit): 1,122 of STR's 2,580 transfers
  and 13,455 of END's 81,620 are identical. In the 600 kept transfers of each,
  4.5% (STR) and 11.8% (END) of the colour bytes differ, by 1 in 90% and 99.99%
  of cases, never more than 5: rounding in the IDCT and colour conversion.
  The port follows psx-spx; PCSX-Redux's MDEC is not bit-exact either, so
  neither side is the hardware's reference.

## Decomp-side changes

Merged upstream (decomp PR #20, db134618, the submodule's pin), both with
every retail image byte-identical:

- 43d19b72: `KF_FIXED_ADDRESS` in `include/kf/lib/abi.h`, used by END.EXE's
  `STAFF_ROLL_WORD`.
- 43f79912: `KF_PAST_END_ROW` in `include/kf/lib/abi.h`, the row END.EXE's
  staff roll reads past `staff_page_frames`.

Pinned from decomp PR #21 (30bf8b03, every retail image byte-identical; merge it
before this port change): `menu_use_item_draw` reads the USE ITEM rows' icon
positions from `page_list.icons` instead of the `MenuState.icons[1..5]` alias,
which with 8-byte pointers read `page_list.messages`' high half and the wrong
slots (the icons were drawn from the wrong VRAM).
