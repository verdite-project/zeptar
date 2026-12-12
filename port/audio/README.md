# port/audio

The sound output of the port: the SPU (`port/spu`) renders the game's sound, and this directory
sends it to the SDL3 audio device and/or a WAV file. It also takes PCM streams (XA audio, movie
sound) into the SPU's CD input. docs/AUDIO.md has the whole picture.

## The contract (`audio.h`)

| Function | Meaning |
| --- | --- |
| `audio_init(sample_rate)` | opens the output (the port calls it once at start; 0 = the SPU's 44,100 Hz, which SDL converts to the device's rate) |
| `audio_stream_open(rate, channels)` | a PCM stream (16-bit, 1 or 2 channels, any rate) into the SPU's CD input; returns a handle or -1 |
| `audio_stream_push(h, pcm, frames)` | queues interleaved frames (a stream holds about 4 s; more is dropped and logged once) |
| `audio_stream_queued(h)` | frames still queued (to pace a producer) |
| `audio_stream_close(h)` | ends the stream |

## XA and movie audio: through the SPU's CD input

**Decision (for the movies/XA work, agent C):** decode XA ADPCM to 16-bit PCM at its own rate
(37,800 or 18,900 Hz, mono or stereo) and push it with `audio_stream_*`. Do not resample and do not
apply volumes. Every stream is resampled to 44,100 Hz (Catmull-Rom) and summed into the **SPU's CD
input**, as XA and STR audio reach the speakers on the PS1. So the game's own controls apply as on
the hardware:

- the CD volume, `SsSetSerialVol(SS_SERIAL_A, l, r)` (the talk screens and the shops duck it);
- the CD mix and CD reverb switches, `SsSetSerialAttr(SS_SERIAL_A, SS_MIX/SS_REV, on)`;
- the master volume (`SsSetMVol`) and SPU mute.

The stream plays at the SPU's pace, which follows the game's vblanks (737.24 samples a vblank),
not the wall clock, and starts two vblanks after its first frames arrive. A producer must deliver
in the SPU's time: a real-time CD read does (`audio_cd_vblank_sectors`: a sector every 294 samples
at double speed, as the PS1's drive and SPU share a clock); any other producer should keep
`audio_stream_queued` around a few vblanks' worth. A producer only slightly slower than the SPU
runs the stream dry over and over, a periodic click (docs/AUDIO.md, "Clocks").

LIBCD's `CdlSetfilter`/`CdlSetmode` (which XA channel plays, XA on/off) stay in the CD layer.

Each stream follows a volume slider, Music or Video and Voices (`audio_stream_set_channel`; `port/movie/xa_out.c`
picks it by the program running). `cd_source` hands the SPU the streams' sum twice: as the SPU takes it in, and as it
is heard, each stream at its slider's volume (docs/AUDIO.md, "Volume").

## Options

| Option | Meaning |
| --- | --- |
| `--no-audio` | no audio device; tests use it (`boot_headless`, `tools/state-compare/run_case.sh`) |
| `--dump-audio FILE` | writes the output as a 16-bit stereo 44,100 Hz WAV, rendered offline in step with the game's vblanks (works headless and with `--no-audio`). Never commit a dump |
| `--spu-oracle-clock` | 735 SPU samples a vblank (PCSX-Redux's clock) instead of the PS1's 737.24; the state comparison passes it (docs/AUDIO.md, "The oracle's SPU clock") |
| `--spu-trace FILE` | the SPU event trace: SsUtKeyOn/Off calls and each key-on/key-off libsnd's flush writes, with the voice's registers (docs/AUDIO.md, "Verification") |
| `--volume N`, `--music-volume N`, `--sfx-volume N`, `--video-volume N` | the settings' volumes, 0..100 (port/render/render.c parses them): Master at the device, the other three in the mix, so a dump has them (docs/AUDIO.md, "Volume") |

## SDL

`audio_init` initialises only SDL's audio subsystem (`SDL_InitSubSystem(SDL_INIT_AUDIO)`, which is
reference-counted, beside port/platform's `SDL_Init`) and opens the default device through an
`SDL_AudioStream` fed 44,100 Hz stereo. `port_exit` closes it (`audio_shutdown`) before
`platform_shutdown` quits SDL. SDL3 is the build's (`cmake/sdl3.cmake`, target `SDL3::SDL3`); with
`-DST_SDL3=OFF` there is no device and `--dump-audio` still works. A headless run (`--headless`,
and every comparison run, which port/platform makes headless) never opens the device. On Linux the
SDL built from source has the audio drivers whose development files are installed (PipeWire,
PulseAudio, ALSA); with none, there is no device. The device stream's playback ratio keeps its queue
at 50 ms (`rate.c`, at most 0.5% off the nominal speed), so the device's own clock never makes it
drop or run dry; only past 250 ms (fast forward) are a vblank's samples dropped. The vblanks of a hidden
pause-menu load (`fast_menu_loads`) are mixed into a buffer of the sound to come instead, from the play position at
the load's start, and played out in real time under the next ones (`AudioFeed`,
rate.h; docs/AUDIO.md, "Clocks").
