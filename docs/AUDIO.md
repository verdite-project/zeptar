# Audio (M1)

Shadow Tower's sound is all sound effects: footsteps, creatures, doors, the area ambiences, the
menus. The game plays them with LIBSND's utility calls (`SsUtKeyOn`/`SsUtKeyOff`) from VAB banks it
streams into SPU RAM; no program of the game uses LIBSND's sequencer (SEQ/SEP). Speech and the
movies' sound are XA audio through the CD drive.

```
game (sound_key_on, sound_bank_load, ...)          C's XA/STR decoder
        |  Ss*/Spu* calls                                 |  audio_stream_push (PCM)
port/sdk/snd.c  LIBSND + LIBSPU (retail's code)           |
        |  register writes, once per vblank               v
port/spu        the SPU: voices, envelopes, reverb, CD input  <- streams, resampled to 44.1 kHz
        |  44,100 Hz stereo, 737.24 samples per vblank
port/audio      the volume sliders (in the mix; "Volume"); SDL3 device / --dump-audio WAV / nothing (--no-audio)
```

## LIBSND and LIBSPU (port/sdk/snd.c)

Written from the machine code of the Psy-Q 4.2 libraries retail ST.EXE links (the decomp's
`config/retail/functions_vendored.tsv` locates them; the same code is in TITLE.EXE), not from the
library manuals, because the game observes some of what they do:

- **Deferred writes.** `SsUtKeyOn`, `SsUtKeyOff(V)` and `SsUtSetVVol` only change libsnd's RAM: a
  shadow of each voice's registers with dirty bits, and pending key-on/key-off masks. `_SsVmFlush`
  writes them to the SPU (voice registers, then KOFF, KON, EON, NON) from LIBSND's tick, which
  `SsStart2` installs as the VSyncCallback (`SS_TICK60` on NTSC is the vsync tick): once per vertical
  blank. The port runs it in `port_vblank` (`port_snd_vblank`), after rendering the samples of the
  vblank that ended. A sound the game starts is heard from the next vblank, as on the PS1.
- **Voice allocation** (`_SsVmAlloc`): the first voice whose libsnd key state is 0 and whose envelope
  read 0 at the last flush; a voice just allocated counts as busy (envelope 0x7fff) until the next
  flush. With none free, a voice of lower or equal priority (the VAB tone's) is stolen: the lowest
  priority, then the lowest envelope, then the oldest. Otherwise -1. A voice silent through 15
  flushes is released in libsnd's records (retail checks history slots 0..14 of 16).
- **Key status** (`SpuGetAllKeysStatus`, which the game uses to find a free voice and to forget a
  creature's sound): LIBSPU's software key word, which only the flush's `SpuSetKey` changes, with the
  live envelope: 0 off, 1 on, 2 released and sounding, 3 keyed on and silent (a one-shot that ended).
- **Volume and pitch** as `_SsVmKeyOnNow` computes them: the call's volume times the VAB's,
  program's and tone's (`vol * mvol * 16383 / 16129`, then `* pmvol * tvol / 16129`), three pan
  stages (tone, program, the call's left/right), no square law for utility voices; pitch from a
  193-entry table (`floor(4096 * 2^(i/192))`, generated) by note, fine tune, the tone's centre and
  shift, unclamped above 0x3fff (the SPU caps the step). `SsUtSetVVol` stores `vol * 129`.
- **Global settings**: `SsSetMVol` (`vol * 129`), `SsSetSerialVol` (`vol * 258`, clamped at 127),
  `SsSetSerialAttr` (SPUCNT's CD/external mix and reverb bits), `SsUtSetReverbType` (the type's
  work-area start and its 32 registers; a new type sets the depth to 0), `SsUtSetReverbDepth`
  (`depth * 0x7fff / 127`), `SsUtReverbOn/Off`. The game uses type 4 (studio C, work area from
  0x79020) at depth 20.
- **VABs**: `SsVabOpenHeadSticky`/`SsVabOpenHead` (the first free of 16 slots; like retail they write
  each program's tone-block index and the VAGs' SPU addresses into the header's reserved fields;
  `SsVabOpenHead` allocates SPU RAM first-fit from 0x1010), `SsVabTransBodyPartly` (`bufsize` bytes a
  call, -2 until the body is all sent), `SsVabTransBody`, `SsVabTransCompleted` (the DMA is
  instant), `SsVabClose` (a bank whose body never loaded stays open, as in retail). A transfer in
  progress makes a second open fail until `SsVabTransCompleted`, as in retail.
- `SsInit` replays LIBSPU's and libsnd's initial register writes; `SsStart`/`SsStart2`/`SsEnd`
  start and stop the tick.

Not implemented, with the reason: the sequencer (never used), noise tones (no tone of the game's
banks has VAG 255; logged if one appears), reverb presets other than types 0, 3 and 4 (the game
uses 4; others log). The tick for rates other than the vsync one (`SS_TICK120`/`240` on timer 2)
also runs once per vblank; no program uses them.

The M0 bookkeeping the game observes is kept (the slot `SsVabOpenHeadSticky` picks,
`SsVabTransBodyPartly`'s -2). `SsUtKeyOn` now returns the voice retail's allocator picks instead
of always 0, and the voices the game stores (each creature's and sound object's) are part of the
state comparison again, every frame.

## The SPU (port/spu)

From psx-spx ("Sound Processing Unit"), sample by sample at 44,100 Hz:

- 512 KiB sound RAM, manual (FIFO) and DMA transfers, the capture buffers (CD left/right at
  0x000/0x400, voices 1 and 3 at 0x800/0xC00).
- 24 voices: ADPCM blocks (5 filters, shifts 13..15 as 9, clamping), the loop flags (loop start sets
  the repeat address; loop end sets ENDX and jumps; loop end without repeat releases the voice at
  level 0), the 4-tap Gaussian interpolation with the hardware's 512-entry table, the pitch counter
  with the 0x4000 cap and pitch modulation from the previous voice, the noise generator.
- The ADSR envelope (psx-spx's cycles/step rule, exponential attack slowdown above 0x6000,
  exponential decrease), ENVX; fixed volumes and volume sweeps (voice and main).
- The CD input with its volume, mix and reverb bits (SPUCNT bits 0 and 2).
- Reverb: psx-spx's formula at 22,050 Hz in the work area from mBASE, input and output through the
  39-tap half-band filter, reverb output volume, SPUCNT bit 7 gating work-area writes.
- SPUCNT enable and mute. The IRQ address is stored; the SPU interrupt is never enabled by the game.

## Output (port/audio)

See port/audio/README.md: the contract, the options (`--no-audio`, `--dump-audio FILE`,
`--spu-trace FILE`) and the XA decision. In short, **XA and movie audio go through
`audio_stream_*` into the SPU's CD input**, so the game's CD volume and switches apply.

The SPU renders one vblank's worth of samples per simulated vblank: 263 lines of 3,413 clocks at
53.693175 MHz, so 59.826 Hz and 737.24 samples (counted exactly). The WAV dump is therefore in step
with the game's frames whatever the host does, headless included. The device is fed per vblank too
(`audio_device_vblank`), so the sound needs the vblanks at 59.826 a second: until 12-13 a frame cap under that
(30..59) slowed the vblanks to the cap's rate, and the device got half the samples it played (scratchy, lagging
sound, the game at half speed). The display loop now leaves a vblank without a picture instead
([M2_HIGHFPS.md](M2_HIGHFPS.md) section 2; test `cap_30`).

## Volume

The settings have four volumes (the F1 menu's Audio page, docs/F1_MENU.md), each 0..100%, default 100. Master is
over the other three: what is heard of a sound is Master x its own slider.

| Slider | Key | Option | What it scales | Where |
| --- | --- | --- | --- | --- |
| Master Volume | `volume` (the key of the earlier single Volume) | `--volume N` | everything, the player menu's own sounds too | the device's samples (`audio_device_vblank`), the menu's stream's gain; not in `--dump-audio` |
| Music | `music_volume` | `--music-volume N` | the XA of TITLE.EXE (TITLE.XA), OPTXT.EXE (OPTXT.XA) and VS.EXE (VS_BGM.XA, once the versus mode is ported) | the CD input's heard samples |
| Sound Effects | `sfx_volume` | `--sfx-volume N` | every SPU voice and the reverb: all the sounds the game keys on, the menus' and the player menu's | `spu_render`'s output |
| Movies and Voices | `video_volume` | `--video-volume N` | the XA of STR.EXE and END.EXE (the .STR movies' sound, the staff roll's music among them) and of ST.EXE (the spoken lines) | the CD input's heard samples |

What is what in Shadow Tower (decomp paths under `decomp/`):

- **No sequenced music, no CD-DA.** No program uses LIBSND's sequencer (no `SsSeq*`/`SsSep*` call), and none sends
  `CdlPlay`. ST.EXE has no music in play at all: `game_settings.bgm_volume` is saved and loaded but never read
  (`include/game/core/data.h`), and the options page edits only `sfx_volume`.
- **The SPU voices are all sound effects.** ST.EXE keys every sound on through `sound_key_on`
  (`src/game/sound/sound.c`: `SsUtKeyOn`, scaled by the game's own `sfx_volume`): footsteps, creatures, doors, the
  menus' four sounds, and each area's own sounds from its bank (`sound_buffer_area`). The front-end programs' voices
  are their menu sounds (TITLE.EXE's sound bank, VS.EXE's `sound_bank_open`). So one slider takes all 24 voices: no
  voice needs telling apart by who keyed it on.
- **XA is music, movies or speech, by program.** TITLE.XA (`src/frontend/title/main.c`), OPTXT.XA
  (`src/frontend/opening/main.c`) and VS_BGM.XA (`src/versus/sound/xa.c`, `xa_cue_bgm`) are music. STR.EXE's and
  END.EXE's XA are the movies' interleaved sound (AGETEC, OPEN, DEMO, END and STAFF.STR). ST.EXE's XA is
  `xa_start_stream` (`src/game/sound/xa.c`) from the talk screens (`src/game/ui/talk.c`) and the four shops
  (`src/maps/4[4-7]2_shop_*`): the characters' spoken lines (XA0\HAM.XA, SHOP0..3.XA and the numbered files,
  `src/game/area/area_load.c`). Speech goes with the movies: it is neither music nor an effect, and turning the
  music or the effects down should not lose it. `port/movie/xa_out.c` tags its stream by `port_program_current`
  (`audio_stream_set_channel`).

How it is applied: never to the SPU's state, so the state comparison with retail and the save states are the same
at any volume (`state_volume0_combat`, `state_volume0_movies`). `spu_render` scales its dry voice sum and the
reverb's output by the Sound Effects gain (`spu_set_voice_gain`) where they are summed for the output; the reverb's
input, the capture buffers, the envelopes and ENDX are the SPU's own. The CD input gives two samples
(`SpuCdSource`): what the SPU takes in (capture, CD reverb) and what is heard, each stream scaled by its slider in
port/audio's `cd_source`. The CD reverb is not heard apart: no program sets SPUCNT bit 2 (`SsSetSerialAttr`'s
`SS_REV`), so the reverb holds only the voices'. The slider values are the host's, outside the SPU's state and the
save states. At 100% the output is the same sample for sample as without the sliders.

A change of a slider is followed over 5 ms (`SPU_GAIN_RAMP`, 220 samples; `spu_gain_follow`), in a straight line from
the old gain to the new, for each of the four: a click far along a bar (100 to 0) would otherwise cut an 8,000 peak
to nothing between two samples, a click. The F1 menu's mouse moves a volume in 1% steps (docs/F1_MENU.md "The mouse on
a slider"); a step alone is about 80 on such a peak, under a click, and is ramped too. `st_audio_test` drags the
Music slider down a step a vblank and then jumps it to 0 over a sine: no click. A value set before any sound (the
settings file, the command line) applies at once.

The game's own options page still sets its sound effects level (0..63) under the slider, as on the PS1.

### Mute Footsteps

`mute_footsteps` (`--mute-footsteps 0|1`, default 0; the Audio page of both menus) leaves the player's own footsteps
out of what is heard. Creatures' steps, the landing and every other sound stay.

How a step is told apart, from the decomp:

- `play_footstep_sound` (`src/game/sound/sound.c`) keys on sound 17, 18 or 19 (`SOUND_FOOTSTEP`, `_2`, `_3` in
  `include/game/sound/sound_ids.h`, by the floor), and it is called from one place only: the walk's step timer in
  `src/game/player/player_motion.c` (`footstep_timer` below 0, by `walk_speed`).
- The landing is `play_landing_sound` (sound 20, `player_motion.c`), not a step. Creatures' sounds, their steps
  among them, are `model_slot*10+48+n` (`src/maps/common/creature_actions.c`, `src/game/creature/creature_damage.c`);
  objects are `type*3+208..210` and `+1108`, effects 28..36, the hands' swings and hits `viewer.slot_sounds` (22 and
  up). None of them is 17..19.
- Every `SsUtKeyOn` in ST.EXE goes through `sound_key_on` (`sound.c`), which writes the sound's id to
  `sound_state.voices[voice]` right after the key-on. So the voice of a step is known from the game's own table: no
  decomp hook is needed.

`game/st_footsteps.c` (`st_voice_is_muted_footstep`) answers for one voice: the setting on, ST.EXE running
(`port_program_current` 3) and the voice's id 17..19. LIBSND's `vm_flush` (`port/sdk/snd.c`, once a vblank) asks it
for each voice it keys on and sets or clears that voice's bit in the SPU's silenced mask
(`spu_set_voices_silenced`). The key-on itself happens as always: the voice plays in the SPU, its envelope, ENDX and
everything the game reads are retail's.

A silenced voice is left out of the output only. Its dry part is not summed into what is heard. Every voice has the
reverb on, so a step's echo would still be heard: while any voice is silenced, a second reverb unit runs beside the
SPU's own (`heard_reverb` in `port/spu/spu.c`), on its own copy of the reverb's work area taken when the mask turns
nonzero, fed only the voices that are heard, and its output is what is heard of the reverb. The SPU's reverb runs
unchanged on all the voices, into sound RAM as on retail. Two seconds after the last silenced voice the copy is
dropped and the SPU's own reverb is heard again (its tail of the steps has died out by then). The mask and the copy
are the host's, outside the SPU's state and the save states; a state load and the player menu's own sounds
(`port/platform/menu_sound.c`, which renders them on a copied state) clear them.

On exit the log says how many steps were left out (`[snd] Mute Footsteps: N of the player's steps not heard`).

Tests: `st_spu_test` (`test_silenced_voice`: a silenced voice leaves the same sound RAM, voices and registers and
is not heard, nor its echo), `mute_footsteps` (`cmake/footsteps_check.cmake`): the same walk in area 0 (`tools/kbm/footsteps_walk.txt`)
off and on; on, the steps are counted, the SPU's event traces (`--spu-trace`) are the same byte for byte, the dumps
differ, and from 14.6 s to 16.6 s, where only steps play, the dump is silent (RMS at most 3) on and not off.
`state_mute_footsteps`: a state saved in the walk, loaded with it on, reaches the same game and SPU state as the walk
without it. A sample by sample look at the two dumps: they differ only inside the steps' voices' spans.

Tests: `st_spu_test` (`test_output_gain`: full, half and 0 leave the same sound RAM, voices and registers; half is
half, 0 is silent), `st_audio_test` (a stream at its own slider's 0 is silent, the other slider leaves it alone, 50 is
half, the capture buffer is the same), and the disc's `volume_*` dumps (CMakeLists.txt: the title music, the boot
movies and area 0's sounds each silent at their slider's 0, as loud as at 100 with the other two at 0, half at 50).

## Clocks

Three clocks meet in the sound, and every place they disagreed was an audible click (the first
hands-on run, 2026-12-05):

- **The drive and the SPU.** On the PS1 the drive's sector clock and the SPU's sample clock share
  one 44.1 kHz timebase: at double speed a sector every 294 samples. A real-time read now delivers
  its sectors by that clock (`audio_cd_vblank_sectors` in audio.h, used by port/sdk/cd.c), 737.24 /
  294 = 2.5076 sectors a vblank. It used to count 150 sectors a second of 60000/1001 Hz vblanks
  (2.5025 a vblank), so XA arrived 0.19% slower than the CD input played it: TITLE.XA (one sector
  in eight, 2,016 frames at 37,800 Hz) ran dry on the 4-vblank gaps between its sectors, a gap of
  about 36 samples every 16 vblanks (0.2675 s) in `--dump-audio` with `--start title`.
- **The streams' start.** Sectors arrive on vblanks, so just before one arrives the queue can be a
  vblank short of what the arrival times promise. A stream starts playing two vblanks after its
  first frames come (and again after it ran dry). The CD input also drains while SPUCNT has the SPU
  off, as the hardware's does: the audio is lost rather than kept for later (the boot movies used
  to fill a stream that TITLE then played four seconds late).
- **The game and the device.** port/platform paces the vblanks at the same 59.826 Hz (it paced
  59.94 Hz: 44,190 samples a second for a 44,100 Hz device), and the device stream's playback ratio
  (`SDL_SetAudioStreamFrequencyRatio`, port/audio/rate.c) holds its queue at 50 ms, changing the
  speed by at most 0.5% to follow the device's crystal and the pacing's jitter. Before, the queue
  grew by 90 frames a second up to its 200 ms cap and then a whole vblank (16.7 ms) was dropped
  every 737.24 / 90.2 = 8.2 s. Now samples are dropped only past 250 ms (a device that stopped taking them), and
  after the device ran dry the queue is refilled to the target at once.
- **Fast forward.** The SPU runs as fast as the game and makes many times the sound the device can play (sent
  as it was, whole vblanks were dropped, each a cut in the wave: a crackle), so what is heard is made apart
  (port/spu/spu.h, `spu_overlap_start`): each key-on starts a copy of its voice that plays at the sound's own
  speed and pitch, and what the game does to the voice afterwards (volumes, key-off, the next key-on) reaches
  the copy only once it has played for as long as the voice had. A footstep so lasts as long as ever and the
  next ones start over it. Looped sounds follow the game at most a second late. Music and movies, one
  continuous stream, play at their own speed and jump ahead with a 15 ms cross-fade about every 0.4 s at 5x.
  Let go, the sounds still late play out, then the output fades back to the SPU's own. The SPU's state is the
  game's at any speed, and `--dump-audio` holds the SPU's own output.
- **Hidden menu loads.** With `fast_menu_loads` (docs/GAMEPLAY.md) a pause-menu page's load runs 26 to 96
  vblanks unpaced, in a few milliseconds, while the selection sound it starts with plays. Those vblanks are "ahead"
  of real time (`audio_device_vblank(ahead)`, from `menu_load_hiding`): their samples are summed into a mix
  buffer of the sound still to play (`AudioFeed` in rate.c, 4 s, indexed from the play position), a load's hidden
  vblank k at k vblanks from the play position at the load's start. The device is topped up from it to the 50 ms
  target while the load runs, and once the vblanks are paced again each vblank's samples go out summed with the
  buffer's next ones (the last 50 ms a load wrote fading out). So a load's sound starts when the load starts and
  plays whole in real time, and no latency is added: the sounds after the load are heard at once, over the end of
  the load's, and a load that starts while an earlier one's sound still plays overlaps it instead of waiting. (The
  first version was a queue: a close keeps 1.6 s, and the next open's sound waited behind it, heard about when that
  page closed.) Sent as before, the queue passed 250 ms after about 12
  hidden vblanks and the rest was dropped, and the queue then stayed at 250 ms (the rate control takes 0.5%: 40 s
  to drain 200 ms). The trade-off: a sound that outlasts the load overlaps its own later part, which the game
  has already made, so its tail ends the load's length early. The alternatives were worse: queuing the load's
  sound in sequence makes everything after the load up to 1.6 s late (and each load's sound waits behind the
  last), and pacing the load while its sound plays
  makes the load as long as on the PS1. Fast forward overlaps its sounds instead: there the game is meant to run ahead.
  A save state's load empties the buffer.

`st_audio_test` puts a sine through the drive's clock, `audio_stream_*` and the SPU for 600 s and
counts discontinuities (none; the old drive pacing clicks), and simulates the device (48 kHz,
10 ms buffers, its crystal 0, +-300 and +-1000 ppm off, the pacing late by up to 3 ms) under
rate.c (no drop, no underrun; the old fixed queue drops every 8.15 s). With the disc,
`frontend_{str,title,optxt}_audio` dump the boot movies, the title music and the opening text and
`st_wav_check` requires sound (per-second RMS) at the expected level and no click.

## The boot movies' sound

STR.EXE never initialises the sound; its movies are heard because LIBCD's `CdInit` runs
`CD_initvol` (retail STR.EXE 0x80014f08): the main volume 0x3fff if the SPU's current main volume
reads 0, the CD input volume 0x3fff, SPUCNT 0xc001 (on, unmuted, CD audio on) and the drive's audio
matrix straight through. The port's `CdInit` does the same (the drive's matrix is always straight
through here). PCSX-Redux has exactly these SPU values while STR.EXE runs, with Sony's SCPH-1001
BIOS and with OpenBIOS. The port's movie level (RMS about 3,500 over the OPEN movie) is half of
PCSX-Redux's (5,000 to 7,000), as the CD input volume 0x3fff asks: PCSX-Redux ignores that register.

## Verification

### Unit tests (`st_spu_test`)

ADPCM against hand-computed vectors (every filter, shifts, clamping, the 13..15 rule), the envelope
steps (rates, the 0x7f rate that never moves, the exponential rules), the Gaussian table (every
phase's weights sum to just under 1.0, the centring), a voice's life (key on, loop start/end/repeat,
ENDX, release at a loop end without repeat, key off, the pitch cap), the CD input, capture, mute, and
a reverb tail.

### Against retail (PCSX-Redux)

`tools/state-compare` records an SPU event trace on both sides: `ST_SPU_TRACE=1 run_case.sh ...`
loads `spu_trace.lua` into the PCSX-Redux run (breakpoints on retail's `SsUtKeyOn` and its return,
`SsUtKeyOff(V)` and `_SsVmFlush`'s entry, reading libsnd's pending masks and register shadow) and
gives the port `--spu-trace`. `spu_compare.py` puts both on the vblank of the first main-loop frame
and compares every event: each `SsUtKeyOn` with its arguments and the voice it returned, each key-off,
and each key-on the flush wrote with the voice's pitch, volumes, start address and ADSR.

`ST_REDUX_AUDIO=1` also records PCSX-Redux's sound output (SDL's disk driver: `sdlaudio.raw`, still
silent) and `ST_PORT_ARGS="--dump-audio .../audio.wav"` the port's. `spu_compare.py ... --audio
<raw> <wav>` aligns them by their RMS envelopes and reports the envelope correlation, the level
ratio and the band-spectrum correlation. PCSX-Redux's SPU is not the hardware either (its own
interpolation and reverb), and its output is paced by the host, so the waveforms are compared, not
the samples. Never commit the dumps.

### Results (2026-12-04, retail in PCSX-Redux 6d083a39 against the port with the timing replay)

| Schedule | Events (U/f/O/K) | Event timeline | Waveform (envelope corr. / level / band-spectrum corr.) |
| --- | --- | --- | --- |
| s_main (power-on, title, new game, moves) | 29 (11/4/3/11) | **identical**: every call, returned voice, key-off mask and key-on registers on the same vblank | 0.92 / +0.3 dB / 0.91 |
| s_area (lift 0 -> 4 -> 0) | 74 (35/2/2/35) | **identical** | 0.82 / -0.6 dB / 0.92 |
| s_combat (fight, damage, pickup) | 144 (70/2/2/70) | **identical** (vblanks; the main-loop frame count of 52 events differs, a counter of the trace, not of the sound) | 0.69 / +3.5 dB / 0.90 |

So libsnd's behaviour is retail's to the register: the voices `SsUtKeyOn` picks, the vblank each
key-on and key-off reaches the SPU, and each voice's pitch, volumes, start address and ADSR words.

The waveforms are close but not equal, as expected: PCSX-Redux's audio is paced by the host
(silence or skips around loads, which is why the alignment is weakest in s_combat) and its SPU is
not the hardware. Below 1 kHz the band levels agree within a few dB; above it PCSX-Redux has 10 to
16 dB more energy, and 30 to 50 dB more above 12 kHz. The port uses the hardware's Gaussian
interpolation, which muffles; PCSX-Redux's interpolation setting could not be read from Lua, and
a non-Gaussian interpolation leaves exactly this kind of treble and imaging (the game's samples
mostly play at pitch 0x0800, half rate). A listening check is still worth doing.

### The oracle's SPU clock

When a sound ends is game state: LIBSND frees a voice only after its envelope has read 0 at 15
flushes in a row, and `SsUtKeyOn` returns the first free voice, which the game keeps (a creature's
`voice`). PCSX-Redux's vblank is 1/60 s of the 33.8688 MHz clock (564,480 cycles) and its SPU makes
a sample every 768 cycles: 735 samples a vblank. The PS1's vblank (263 lines of 3,413 clocks at
53.693175 MHz) holds 737.24. So a sound lasts 0.3% more vblanks in PCSX-Redux: a 30-vblank sound
ends on the same vblank, a long one often a vblank later. In s_area5 an 85-vblank sound (VAB 3,
pitch 0x023e) on voice 1 read 0 one flush later in PCSX-Redux, voice 1 was released a vblank later
there, and the creature's next sound, keyed on in exactly that vblank, got voice 2 in PCSX-Redux and
voice 1 in the port (`creature[1].voice`, frames 476..539; found by reading libsnd's voice records,
0x801e8f00 with a stride of 0x36, at each `_SsVmFlush` on both sides).

The port keeps the PS1's clock. For the comparison `--spu-oracle-clock` (run_case.sh passes it)
renders 735 samples a vblank instead, so the envelope that LIBSND and `SpuGetAllKeysStatus` read
follows PCSX-Redux's. With it every sound of s_area5 (641 frames, 52 key-ons) goes silent on the same
flush on both sides; without it five did a flush early in the port, all of 85 vblanks or longer, none
of the 30-vblank ones. Only the samples a vblank change, not the drive's sector clock or the pacing;
a `--dump-audio` made with it plays 0.3% slow.

Not exercised by these schedules: voice stealing, key-off by
voice (`SsUtKeyOffV`), XA (agent C), TITLE's `SsUtSetVVol`.

The 10 state-compare schedules still match retail on Windows and Linux with the real LIBSND.
