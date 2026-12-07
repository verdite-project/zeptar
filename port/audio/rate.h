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
 * So those vblanks' samples go to a mix buffer of the sound still to play, indexed from the play position (its
 * first frame is the next to play), instead of the device. A load's hidden vblank k is summed in at k vblanks
 * from the play position at the load's start, so the load's sound plays as if the load had been paced: it
 * starts when the load starts, whatever an earlier load left in the buffer (that tail and this load's sound
 * overlap; nothing waits behind it). While the load runs the device is topped up to its target from the buffer;
 * once the game is paced again each vblank's own samples go out summed with the buffer's next ones. Nothing is
 * dropped and nothing is later than with the setting off. The cost: a sound that outlasts its load overlaps
 * its own later part (its tail, quiet by then), which the game makes after the load. */
#define AUDIO_AHEAD_MS 4000 /* the most kept (the longest load is about 1.6 s; MENU_LOAD_MAX_VBLANKS is 10 s) */
#define AUDIO_AHEAD_FADE 2205 /* the last 50 ms of what a load kept fade out */

typedef struct {
    AudioRate rate;
    short *ring; /* stereo frames, AUDIO_AHEAD_MS of them: frame p of the future at ring[p % capacity] */
    unsigned int capacity;
    unsigned long long play; /* the next frame to play */
    unsigned long long write; /* where the running load's next hidden vblank goes */
    unsigned long long end; /* past the last frame any load wrote (zero from there on) */
    int was_ahead; /* the last vblank was hidden (the next hidden one continues that load) */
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
/* frames in the buffer from the play position to the end of what loads wrote */
unsigned int audio_feed_ahead(const AudioFeed *f);

#endif
