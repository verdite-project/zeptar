/*
 * port/audio: the sound output and its mixer (port/audio/README.md, docs/AUDIO.md).
 *
 * The SPU (port/spu) is the mixer: it renders the game's voices, its reverb and its CD audio
 * input at 44,100 Hz, one vertical blank's worth per vblank (audio_vblank), in step with the
 * game's simulated time. The output goes to the SDL3 audio device, to a WAV file (--dump-audio,
 * rendered offline and frame-exact, also headless), to both, or nowhere (--no-audio).
 *
 * Streams (audio_stream_*) are PCM sources such as XA audio and movie sound. As on the PS1, where
 * XA and STR audio reach the speakers through the SPU's CD input, every stream is resampled to
 * 44,100 Hz and summed into that input: the game's CD volume (SsSetSerialVol), its CD mix and CD
 * reverb switches (SsSetSerialAttr) and the master volume apply to it.
 *
 * Safe to include from game-side code (no host headers, no `long`).
 */
#ifndef PORT_AUDIO_H
#define PORT_AUDIO_H

#if defined(STGTE_NO_HOST_HEADERS) || defined(long)
typedef __INT16_TYPE__ audio_s16;
typedef unsigned int audio_u64 __attribute__((mode(DI))); /* 64-bit without naming `long` */
#else
#include <stdint.h>
typedef int16_t audio_s16;
typedef uint64_t audio_u64;
#endif

/* ---- the clocks ---- */

/* The PS1's NTSC vertical blank, 263 lines of 3,413 video clocks at 53.693175 MHz (59.826 Hz), in
 * SPU samples (44,100 Hz): AUDIO_VBLANK_NUM / AUDIO_VBLANK_DEN = 737.24 exactly. The SPU renders
 * this many samples a simulated vblank, port/platform paces the vblanks to this rate, and real-time
 * CD reads deliver their sectors by it, so the three keep one time. */
#define AUDIO_VBLANK_NUM (44100ull * 263 * 3413)
#define AUDIO_VBLANK_DEN 53693175ull
/* On the PS1 the drive's sector clock and the SPU's sample clock come from the same 44.1 kHz
 * timebase: at double speed a sector every 294 samples (150 a second), 588 at single speed. */
#define AUDIO_SAMPLES_PER_SECTOR_2X 294u

/* A real-time CD read (XA audio, movies): adds one vblank to *credit (0 when the read starts) and
 * returns how many sectors the drive delivers in it. The XA sectors' audio is then produced at
 * exactly the rate the SPU's CD input plays it; a drive paced by another clock (60000/1001 Hz
 * vblanks: 0.19% too slow) lets the XA stream run dry every few vblanks, a periodic click. */
static inline unsigned int audio_cd_vblank_sectors(audio_u64 *credit, int double_speed) {
    audio_u64 cost = AUDIO_VBLANK_DEN * AUDIO_SAMPLES_PER_SECTOR_2X * (double_speed ? 1u : 2u);
    unsigned int n = 0;

    *credit += AUDIO_VBLANK_NUM;
    while (*credit >= cost) {
        *credit -= cost;
        n++;
    }
    return n;
}

/* ---- the M1 contract (docs/AUDIO.md) ---- */

/* Opens the output at `sample_rate` Hz (0: the SPU's 44,100). Called once by the port at start;
 * later calls return at once. Returns 0, or -1 when no device could be opened (the SPU still runs
 * and --dump-audio still works). With --no-audio no device is opened. */
int audio_init(int sample_rate);
/* A PCM stream of `channels` (1 or 2) interleaved 16-bit samples at `rate` Hz into the SPU's CD
 * input. Returns a handle (>= 0), or -1 when all streams are in use. */
int audio_stream_open(int rate, int channels);
/* Queues `frames` sample frames. The stream is played at the SPU's pace, which follows the game's
 * vblanks; a stream may hold about four seconds, and what does not fit is dropped (logged once).
 * A stream starts playing two vblanks after its first frames arrive (and again after it ran dry),
 * so a producer that delivers in bursts on vblanks (a sector at a time) never leaves a gap. */
void audio_stream_push(int handle, const audio_s16 *pcm, int frames);
/* Frames queued and not yet played (to pace a producer). */
int audio_stream_queued(int handle);
/* Ends the stream; what is still queued is dropped. */
void audio_stream_close(int handle);

/* ---- the player's volumes (the settings' volume keys, docs/AUDIO.md "Volume") ---- */

/* the sliders under Master: what a stream is (audio_stream_set_channel) and the SPU's voices */
enum {
    AUDIO_MUSIC, /* XA music: the title's, the opening text's, the versus mode's */
    AUDIO_SFX,   /* the SPU's voices, every sound the game keys on, and their reverb */
    AUDIO_VIDEO, /* the movies' sound, and the spoken lines (ST.EXE's own XA) */
    AUDIO_CHANNELS
};
/* which slider a stream follows (a new stream: AUDIO_MUSIC); not part of a save state (port/movie/xa_out.c
 * sets it again from the program running) */
void audio_stream_set_channel(int handle, int channel);
/* (host) a slider, 0..100 (100: as the game makes it): applied where the output is mixed, never to the SPU's
 * state (port/spu's spu_set_voice_gain, the CD input's heard samples), so --dump-audio has it too */
void audio_set_channel_volume(int channel, int percent);

/* ---- the port's side ---- */

/* the command line: consumes argv[*i] (and its value) if it is an audio option and returns 1:
 *   --no-audio          no audio device
 *   --dump-audio FILE   write the output to a 16-bit stereo 44,100 Hz WAV file
 *   --spu-trace FILE    write the SPU event trace (key on/off with each voice's registers) */
int audio_parse_option(int argc, char **argv, int *i);
/* before the options are parsed: --headless (port/platform's offscreen mode) or ST_NO_AUDIO=1 in the
 * environment also mean --no-audio, so headless runs and tests stay silent */
void audio_scan_args(int argc, char **argv);
/* the usage lines of those options */
const char *audio_usage(void);
/* no audio device whatever the options say (a headless run, which a comparison run always is);
 * before audio_init. --dump-audio and --spu-trace still work */
void audio_no_device(void);
/* one simulated vertical blank: renders the samples of the vblank that ends now (port_vblank) */
void audio_vblank(void);
/* (host) sends what audio_vblank rendered to the device: port/platform/savestate.c runs it on the
 * host's stack at the end of each vblank. `speed`: how many times real time the game runs, at most (fast forward;
 * else 1): above 1 its sounds are played at their own speed, over one another (port/spu/spu.h). `ahead`: the host will not pace this vblank to real time and shows
 * no picture of it (a hidden pause-menu load, port/sdk/menu_load.c): its samples are mixed into the sound to come
 * (from the play position at the load's start) and played out in real time under the next vblanks' (port/audio/rate.h), instead of overfilling the device */
void audio_device_vblank(int ahead, int speed);
/* (host) the Master volume at the device, 0..100 (the settings' volume key), over the sliders above: applied to the
 * device's samples (ramped, as the sliders are) and the menu's own stream; the WAV file of --dump-audio keeps the
 * full level of it */
void audio_set_volume(int percent);
/* (host) stops the device (1) while the F1 menu holds the game still, and starts it again (0): the queue is kept,
 * so the sound goes on where it stopped */
void audio_device_pause(int paused);
/* the SPU event trace (--spu-trace): whether it is on, and one line of it (port/sdk/snd.c) */
int audio_trace_enabled(void);
/* the front-end programs' LIBSND calls stay out of the trace (game/st_programs.c): PCSX-Redux's
 * spu_trace.lua traces ST.EXE's LIBSND by its addresses, which the other programs do not share */
void audio_trace_pause(int paused);
void audio_trace(const char *format, ...) __attribute__((format(printf, 1, 2)));
/* flushes the WAV file and closes the device; port_exit runs it before the platform quits SDL
 * (also run at exit) */
void audio_shutdown(void);

#endif
