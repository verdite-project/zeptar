/*
 * port/audio: keeping the audio device fed (rate.c). Host code, no SDL: the unit test drives it with
 * a simulated device (tests/test_audio.c).
 *
 * The SPU renders one simulated vblank's samples per vblank, and port/platform paces the vblanks
 * to the wall clock; the device plays by its own crystal. However close the two clocks are, they
 * are never equal, so a fixed queue slowly fills (and something must be dropped) or empties (and
 * the device plays silence): either is an audible click, at a period set by the clocks' difference.
 * So the device stream is played at a ratio that keeps its queue at a target: a small change of
 * playback speed (at most 0.5%, inaudible), never a drop or a gap while the game keeps time.
 */
#ifndef PORT_AUDIO_RATE_H
#define PORT_AUDIO_RATE_H

#define AUDIO_RATE_TARGET_MS 50 /* the queue the device stream is held at */
#define AUDIO_RATE_MAX_ADJUST 0.005 /* the most the playback speed is changed */
#define AUDIO_RATE_DROP_MS 250 /* past this (fast forward, Tab) the vblank's samples are dropped */

typedef struct {
    int rate; /* the stream's sample rate (Hz) */
    int started; /* 0 until the first samples are queued, and again after the queue ran dry */
    double average; /* the queue (frames) as measured before each vblank's samples, smoothed */
} AudioRate;

void audio_rate_init(AudioRate *r, int rate);

/* Once per vblank, before `frames` frames are queued: `queued` is the frames the device has not
 * played yet. Sets *silence to the frames of silence to queue first (when the queue starts, or has
 * run dry: the gap is there already, and this keeps it to one rather than many), *drop to 1 when
 * the vblank's frames should be dropped (the game is running ahead of real time), and returns the
 * playback ratio to set (1.0 = the nominal rate; above it the device plays faster). */
double audio_rate_update(AudioRate *r, int queued, int frames, int *silence, int *drop);

/* ---- the vblanks the game runs ahead of real time, unseen (a hidden pause-menu load) ----
 *
 * With fast_menu_loads a pause-menu page's load runs its vblanks as fast as the CPU goes (port/sdk/menu_load.c):
 * a second of the game's sound is made in a few milliseconds. The menu's selection sound starts on the load's
 * first vblank and lasts longer than the 200 ms the device queue takes beyond its target before
 * audio_rate_update drops: sent as usual, the rest of the sound was dropped, cut off about halfway.
 *
 * So those vblanks' samples are kept here instead (the "ahead" buffer): the device is topped up from it to its
 * target while the load runs, and once the game is paced again each vblank's samples are mixed (summed) with
 * the buffer's oldest, which plays out in real time. Nothing is dropped and nothing waits: the sound the load
 * made plays whole, and the next page's sounds are heard at once over its end. The cost: a sound that outlasts
 * the load overlaps its own later part (its tail, quiet by then) for the rest of the buffer. */
#define AUDIO_AHEAD_MS 4000 /* the most kept (the longest load is about 1.6 s; MENU_LOAD_MAX_VBLANKS is 10 s) */
#define AUDIO_AHEAD_FADE 2205 /* the kept sound's last 50 ms fade out */

typedef struct {
    AudioRate rate;
    short *ring; /* stereo frames, AUDIO_AHEAD_MS of them */
    unsigned int capacity, head, count;
    unsigned int dropped; /* frames that did not fit (counted; a load that long is mostly silence) */
    short *topup; /* the frames sent while ahead: up to the target */
} AudioFeed;

/* What to send the device this vblank: `silence` frames of silence, then `count` frames from `frames`; set the
 * stream's playback ratio to `ratio` when `set_ratio` (not while ahead: a few ms, nothing to measure). */
typedef struct {
    int silence;
    const short *frames;
    int count;
    int set_ratio;
    double ratio;
} AudioFeedOut;

/* Allocates the buffer; returns 0, or -1 (the feed then works as audio_rate_update alone). */
int audio_feed_init(AudioFeed *f, int rate);
void audio_feed_free(AudioFeed *f);
/* One vblank: `buf` holds its `frames` stereo frames (mixed with the buffer in place when not ahead), `queued`
 * the frames the device has not played, `ahead` 1 when the game runs this vblank ahead of real time. */
void audio_feed_vblank(AudioFeed *f, int queued, short *buf, int frames, int ahead, AudioFeedOut *out);
/* Forgets what is kept (a save state's load: the game's sound jumps). */
void audio_feed_clear(AudioFeed *f);
/* frames kept and not yet played */
unsigned int audio_feed_ahead(const AudioFeed *f);

#endif
