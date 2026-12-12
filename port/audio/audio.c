/*
 * port/audio: the SPU's output to the SDL3 device and/or a WAV file, the PCM streams fed into the
 * SPU's CD input, and the SPU event trace file (audio.h, README.md).
 */
#include "audio.h"
#include <port/menu_sounds.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/savestate.h>
#include <spu.h>

#include "rate.h"

#ifdef ST_AUDIO_SDL
#include <SDL3/SDL.h>
#endif

/* 737.24 SPU samples a vblank, counted exactly (audio.h) */
#define VBLANK_NUM AUDIO_VBLANK_NUM
#define VBLANK_DEN AUDIO_VBLANK_DEN
/* --spu-oracle-clock: PCSX-Redux's, 735 a vblank (its vblank is 1/60 s of the 33.8688 MHz clock,
 * 564,480 cycles, and a sample 768 cycles) */
#define ORACLE_VBLANK_SAMPLES 735u

#define STREAMS 4
#define STREAM_CAPACITY (44100 * 4) /* source frames a stream holds */
/* a stream starts playing this many output samples (two vblanks) after its first frames arrive:
 * a producer delivers on vblanks (the CD a sector at a time), so the queue just before a delivery
 * may be a vblank short of what the arrival times promise */
#define STREAM_START_DELAY 1475
/* the cross-fade after a save state's load: 10 ms */
#define FADE_SAMPLES 441

typedef struct {
    int active;
    int rate, channels;
    audio_s16 *ring; /* stereo frames at the source rate */
    unsigned int head, count; /* ring read position and frames queued */
    unsigned long long phase; /* position between ring[head] and the next frame, 32.32 fixed */
    unsigned long long step; /* source frames per output sample, 32.32 */
    int playing; /* 0: waiting for STREAM_START_DELAY samples after the first frames */
    int delay; /* output samples still to wait */
    int warned;
    int channel; /* AUDIO_MUSIC or AUDIO_VIDEO: the slider it follows (not saved) */
} Stream;

static struct {
    int initialised;
    int no_audio;
    const char *dump_path;
    const char *trace_path;
    FILE *dump;
    unsigned int dump_frames;
    FILE *trace;
    unsigned long long frac;
    int oracle_clock; /* --spu-oracle-clock */
    Stream streams[STREAMS];
    /* a save state's load (port_audio_state): the output fades from the last sample played before
     * it into the state's sound over FADE_SAMPLES, so the jump is not a click */
    audio_s16 last[2];
    int fade;
    audio_s16 fade_from[2];
    /* the vblank's samples, for audio_device_vblank */
    audio_s16 pending[2 * 800];
    unsigned int pending_frames;
    /* fast forward's sound (port/spu/spu.h, spu_overlap_start): up to the device's target at once */
    audio_s16 overlap[2 * (SPU_RATE * AUDIO_RATE_TARGET_MS / 1000)];
    int overlap_vblanks; /* at real time again, its late sounds playing out */
#ifdef ST_AUDIO_SDL
    SDL_AudioStream *device;
    AudioFeed feed;       /* the playback ratio, and the vblanks the game ran ahead of real time (rate.h) */
    int paused;           /* audio_device_pause: the device stopped (the F1 menu holds the game) */
    SDL_AudioStream *menu; /* the player menu's sounds (port/include/port/menu_sounds.h): a device stream of its
                              own, opened at the first sound, never paused */
#endif
    float gain;           /* audio_set_volume, 0..1 (set before the device opens, applied when it does) */
    int gain_set;
} au;

/* audio_set_channel_volume's, in 1/SPU_GAIN_ONE: asked for, and applied (following it over SPU_GAIN_RAMP samples:
 * a slider's jump is not a click); Master's too (audio_set_volume), applied to the device's samples */
static int channel_target[AUDIO_CHANNELS] = { SPU_GAIN_ONE, SPU_GAIN_ONE, SPU_GAIN_ONE };
static int channel_gain[AUDIO_CHANNELS] = { SPU_GAIN_ONE, SPU_GAIN_ONE, SPU_GAIN_ONE };
static int master_target = SPU_GAIN_ONE, master_gain = SPU_GAIN_ONE;
static int cd_heard_yet; /* cd_source has run: a stream's gain changes from here on follow in a ramp */

/* ---- options ---------------------------------------------------------------------------- */

int audio_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    if (strcmp(arg, "--no-audio") == 0) {
        au.no_audio = 1;
        return 1;
    }
    if (strcmp(arg, "--dump-audio") == 0 && *i + 1 < argc) {
        au.dump_path = argv[++*i];
        return 1;
    }
    if (strcmp(arg, "--spu-trace") == 0 && *i + 1 < argc) {
        au.trace_path = argv[++*i];
        return 1;
    }
    if (strcmp(arg, "--spu-oracle-clock") == 0) {
        au.oracle_clock = 1;
        return 1;
    }
    return 0;
}

void audio_scan_args(int argc, char **argv) {
    const char *env = getenv("ST_NO_AUDIO");
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0 || strcmp(argv[i], "--no-audio") == 0) {
            au.no_audio = 1;
        }
    }
    if (env != NULL && env[0] != '\0' && strcmp(env, "0") != 0) {
        au.no_audio = 1;
    }
}

void audio_no_device(void) {
    au.no_audio = 1;
}

const char *audio_usage(void) {
    return "  --no-audio        no audio device (also with --headless or ST_NO_AUDIO=1; tests)\n"
           "  --dump-audio FILE write the sound to a WAV file (44,100 Hz stereo, in step with the frames)\n"
           "  --spu-trace FILE  write the SPU event trace (key on/off and the voices' registers)\n"
           "  --spu-oracle-clock render 735 SPU samples a vblank (PCSX-Redux's clock) instead of the\n"
           "                    PS1's 737.24: tools/state-compare, so sounds end on retail's vblank\n";
}

/* ---- the WAV file ---------------------------------------------------------------------- */

static void put32(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void wav_header(FILE *f, unsigned int frames) {
    unsigned char h[44];
    unsigned int bytes = frames * 4;

    memcpy(h, "RIFF", 4);
    put32(h + 4, 36 + bytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    h[20] = 1, h[21] = 0; /* PCM */
    h[22] = 2, h[23] = 0; /* stereo */
    put32(h + 24, SPU_RATE);
    put32(h + 28, SPU_RATE * 4);
    h[32] = 4, h[33] = 0;
    h[34] = 16, h[35] = 0;
    memcpy(h + 36, "data", 4);
    put32(h + 40, bytes);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), f);
    fseek(f, 0, SEEK_END);
}

/* ---- streams into the CD input ------------------------------------------------------------ */

static void stream_frame(const Stream *s, unsigned int k, int *l, int *r) {
    const audio_s16 *p;

    if (k >= s->count) {
        k = s->count - 1;
    }
    p = &s->ring[((s->head + k) % STREAM_CAPACITY) * 2];
    *l = p[0];
    *r = p[1];
}

/* Catmull-Rom between frames 0 and 1 of the queue (with -1 and 2 around them) */
static int cubic(int y0, int y1, int y2, int y3, int t /* 0..65535 */) {
    long long a = -y0 + 3LL * y1 - 3LL * y2 + y3;
    long long b = 2LL * y0 - 5LL * y1 + 4LL * y2 - y3;
    long long c = (long long)y2 - y0;
    long long tt = t;
    long long v = ((((a * tt >> 16) + b) * tt >> 16) + c) * tt >> 17;

    v += y1;
    return v < -32768 ? -32768 : v > 32767 ? 32767 : (int)v;
}

static audio_s16 clamp_s16(long long v) {
    return (audio_s16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

/* the CD input: the streams' sum as the SPU takes it, and as it is heard (each stream at its slider's volume) */
static void cd_source(audio_s16 *left, audio_s16 *right, audio_s16 *heard_left, audio_s16 *heard_right) {
    int l = 0, r = 0;
    long long hl = 0, hr = 0;
    int i;

    cd_heard_yet = 1;
    for (i = 0; i < AUDIO_CHANNELS; i++) {
        if (channel_gain[i] != channel_target[i]) {
            channel_gain[i] = spu_gain_follow(channel_gain[i], channel_target[i]);
        }
    }
    for (i = 0; i < STREAMS; i++) {
        Stream *s = &au.streams[i];
        int l0, r0, l1, r1, l2, r2, l3, r3;
        int t;

        if (!s->active) {
            continue;
        }
        if (!s->playing) {
            if (s->count < 2) {
                continue;
            }
            if (s->delay == 0) {
                s->delay = STREAM_START_DELAY;
            }
            if (--s->delay > 0) {
                continue;
            }
            s->playing = 1;
        }
        if (s->count < 2) {
            /* ran dry (the stream ended or its producer fell behind): start over when more comes */
            s->playing = 0;
            continue;
        }
        t = (int)((s->phase >> 16) & 0xffff);
        stream_frame(s, 0, &l1, &r1);
        stream_frame(s, 1, &l2, &r2);
        stream_frame(s, 2, &l3, &r3);
        l0 = l1, r0 = r1; /* the frame before the queue is gone: repeat the first */
        {
            int sl = cubic(l0, l1, l2, l3, t), sr = cubic(r0, r1, r2, r3, t);
            int g = channel_gain[s->channel];

            l += sl;
            r += sr;
            hl += ((long long)sl * g) >> 16;
            hr += ((long long)sr * g) >> 16;
        }
        s->phase += s->step;
        while (s->phase >= (1ull << 32) && s->count > 1) {
            s->phase -= 1ull << 32;
            s->head = (s->head + 1) % STREAM_CAPACITY;
            s->count--;
        }
    }
    *left = clamp_s16(l);
    *right = clamp_s16(r);
    *heard_left = clamp_s16(hl);
    *heard_right = clamp_s16(hr);
}

int audio_stream_open(int rate, int channels) {
    int i;

    if (rate <= 0 || (channels != 1 && channels != 2)) {
        return -1;
    }
    for (i = 0; i < STREAMS; i++) {
        Stream *s = &au.streams[i];

        if (!s->active) {
            if (s->ring == NULL) {
                s->ring = malloc(sizeof(audio_s16) * 2 * STREAM_CAPACITY);
                if (s->ring == NULL) {
                    return -1;
                }
            }
            s->active = 1;
            s->rate = rate;
            s->channels = channels;
            s->head = s->count = 0;
            s->phase = 0;
            s->playing = s->delay = 0;
            s->step = ((unsigned long long)rate << 32) / SPU_RATE;
            s->warned = 0;
            s->channel = AUDIO_MUSIC;
            spu_set_cd_source(cd_source);
            return i;
        }
    }
    return -1;
}

void audio_stream_push(int handle, const audio_s16 *pcm, int frames) {
    Stream *s;
    int f;

    if (handle < 0 || handle >= STREAMS || !au.streams[handle].active || pcm == NULL) {
        return;
    }
    s = &au.streams[handle];
    for (f = 0; f < frames; f++) {
        audio_s16 *p;

        if (s->count == STREAM_CAPACITY) {
            if (!s->warned) {
                port_log("[audio] stream %d is full: %d frames dropped\n", handle, frames - f);
                s->warned = 1;
            }
            return;
        }
        p = &s->ring[((s->head + s->count) % STREAM_CAPACITY) * 2];
        if (s->channels == 2) {
            p[0] = pcm[f * 2];
            p[1] = pcm[f * 2 + 1];
        } else {
            p[0] = p[1] = pcm[f];
        }
        s->count++;
    }
}

int audio_stream_queued(int handle) {
    if (handle < 0 || handle >= STREAMS || !au.streams[handle].active) {
        return 0;
    }
    return (int)au.streams[handle].count;
}

void audio_stream_set_channel(int handle, int channel) {
    if (handle >= 0 && handle < STREAMS && channel >= 0 && channel < AUDIO_CHANNELS) {
        au.streams[handle].channel = channel;
    }
}

void audio_set_channel_volume(int channel, int percent) {
    int gain = (percent < 0 ? 0 : percent > 100 ? 100 : percent) * SPU_GAIN_ONE / 100;

    if (channel < 0 || channel >= AUDIO_CHANNELS) {
        return;
    }
    channel_target[channel] = gain;
    if (!cd_heard_yet) {
        channel_gain[channel] = gain; /* (the settings file's, before any sound: no ramp from 100) */
    }
    if (channel == AUDIO_SFX) {
        spu_set_voice_gain(gain);
    }
}

void audio_stream_close(int handle) {
    if (handle >= 0 && handle < STREAMS) {
        au.streams[handle].active = 0;
        au.streams[handle].count = 0;
    }
}

/* ---- output --------------------------------------------------------------------------------- */

int audio_init(int sample_rate) {
    int ok = 0;

    if (au.initialised) {
        return 0;
    }
    au.initialised = 1;
    atexit(audio_shutdown);
    if (au.dump_path != NULL) {
        au.dump = fopen(au.dump_path, "wb");
        if (au.dump == NULL) {
            port_log("[audio] cannot write %s\n", au.dump_path);
        } else {
            wav_header(au.dump, 0);
        }
    }
    if (au.trace_path != NULL) {
        au.trace = fopen(au.trace_path, "w");
        if (au.trace == NULL) {
            port_log("[audio] cannot write %s\n", au.trace_path);
        }
    }
    if (au.no_audio) {
        return 0;
    }
#ifdef ST_AUDIO_SDL
    {
        SDL_AudioSpec src = { SDL_AUDIO_S16, 2, SPU_RATE };

        (void)sample_rate; /* SDL converts from the SPU's rate to the device's own */
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            port_log("[audio] SDL audio: %s\n", SDL_GetError());
            return -1;
        }
        if (audio_feed_init(&au.feed, SPU_RATE) != 0) {
            port_log("[audio] no memory for the ahead buffer: a hidden menu load's sound is cut short\n");
        }
        au.device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &src, NULL, NULL);
        if (au.device == NULL || !SDL_ResumeAudioStreamDevice(au.device)) {
            port_log("[audio] no audio device: %s\n", SDL_GetError());
            if (au.device != NULL) {
                SDL_DestroyAudioStream(au.device);
                au.device = NULL;
            }
            ok = -1;
        }
    }
#else
    (void)sample_rate;
    port_log("[audio] built without SDL3: no audio device (--dump-audio still works)\n");
    ok = -1;
#endif
    return ok;
}

void audio_vblank(void) {
    audio_s16 buf[2 * 800];
    unsigned int n;

    if (au.oracle_clock) {
        n = ORACLE_VBLANK_SAMPLES;
    } else {
        au.frac += VBLANK_NUM;
        n = (unsigned int)(au.frac / VBLANK_DEN);
        au.frac %= VBLANK_DEN;
    }
    spu_render(buf, (int)n);
    if (n > 0) {
        unsigned int i;

        for (i = 0; i < n && au.fade > 0; i++, au.fade--) {
            int t = FADE_SAMPLES - au.fade; /* 0 .. FADE_SAMPLES - 1 of the new sound */
            int c;

            for (c = 0; c < 2; c++) {
                buf[i * 2 + c] = (audio_s16)((au.fade_from[c] * (FADE_SAMPLES - t) + buf[i * 2 + c] * t) / FADE_SAMPLES);
            }
        }
        au.last[0] = buf[(n - 1) * 2];
        au.last[1] = buf[(n - 1) * 2 + 1];
    }
    if (au.dump != NULL) {
        fwrite(buf, 4, n, au.dump);
        au.dump_frames += n;
    }
    memcpy(au.pending, buf, (size_t)n * 4);
    au.pending_frames = n;
}

#ifdef ST_AUDIO_SDL
/* no sound is this late (a cap, should one never end) */
#define OVERLAP_LATE_VBLANKS 900

/* fast forward's sound for this vblank: the sounds at their own speed over one another, as much as the device has
 * played since. Back at real time (`fast` 0) a vblank's worth as ever, until the late sounds are done; then the
 * SPU's own fades in over it. Returns the frames, in *frames */
static audio_s16 *overlap_vblank(int queued, int fast, unsigned int *frames) {
    unsigned int n = *frames, i;
    int want = SPU_RATE * AUDIO_RATE_TARGET_MS / 1000 - queued, got;

    if (fast) {
        au.overlap_vblanks = 0;
        got = spu_overlap_render(au.overlap, want, 0);
    } else {
        got = spu_overlap_render(au.overlap, (int)n, 1);
        if ((unsigned int)got == n && (!spu_overlap_late() || ++au.overlap_vblanks > OVERLAP_LATE_VBLANKS)) {
            for (i = 0; i < n * 2; i++) {
                int t = (int)(i / 2);

                au.overlap[i] = (audio_s16)((au.overlap[i] * ((int)n - t) + au.pending[i] * t) / (int)n);
            }
            spu_overlap_stop();
        }
    }
    if (got > 0) {
        au.last[0] = au.overlap[(got - 1) * 2]; /* (a save state's load fades from what was heard) */
        au.last[1] = au.overlap[(got - 1) * 2 + 1];
    }
    *frames = (unsigned int)got;
    return au.overlap;
}
#endif

/* The vblank's samples to the device, on the host's stack (port/platform/savestate.c runs it after
 * the vblank): the audio library's calls leave nothing on the game's stack. `ahead`: the game runs this
 * vblank ahead of real time, unseen (a hidden pause-menu load): its samples are mixed into the sound to
 * come, as if paced, and played out in real time (rate.h, audio_feed_vblank). `speed`: fast forward's. */
void audio_device_vblank(int ahead, int speed) {
    unsigned int n = au.pending_frames;

    au.pending_frames = 0;
    (void)n;
    (void)ahead;
    (void)speed;
#ifdef ST_AUDIO_SDL
    if (au.device != NULL) {
        unsigned int i;
        int queued = SDL_GetAudioStreamQueued(au.device);
        audio_s16 *frames = au.pending;
        AudioFeedOut out;

        if (spu_overlap_active()) {
            frames = overlap_vblank(queued > 0 ? queued / 4 : 0, speed > 1 || ahead, &n);
            ahead = 0; /* (never more than the device has played) */
        }
        if (speed > 1 && !spu_overlap_active()) {
            spu_overlap_start(); /* (from the next vblank on) */
        }
        /* Master, here and not in the SPU's output: --dump-audio keeps its full level */
        for (i = 0; i < n; i++) {
            if (master_gain != master_target) {
                master_gain = spu_gain_follow(master_gain, master_target);
            }
            if (master_gain != SPU_GAIN_ONE) {
                frames[i * 2] = (audio_s16)(((long long)frames[i * 2] * master_gain) >> 16);
                frames[i * 2 + 1] = (audio_s16)(((long long)frames[i * 2 + 1] * master_gain) >> 16);
            }
        }
        /* the device plays by its own clock: its stream's playback ratio keeps the queue at the
         * target (rate.c), so nothing is dropped and no gap is played while the game keeps time */
        if (queued >= 0) {
            audio_feed_vblank(&au.feed, queued / 4, frames, (int)n, ahead, &out);
            if (out.set_ratio) {
                SDL_SetAudioStreamFrequencyRatio(au.device, (float)out.ratio);
            }
            if (out.silence > 0) {
                static const audio_s16 zero[2 * 256];
                int silence = out.silence;

                while (silence > 0) {
                    int k = silence < 256 ? silence : 256;

                    SDL_PutAudioStreamData(au.device, zero, k * 4);
                    silence -= k;
                }
            }
            if (out.count > 0) {
                SDL_PutAudioStreamData(au.device, out.frames, out.count * 4);
            }
        }
    }
#endif
}

void audio_set_volume(int percent) {
    percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    au.gain = (float)percent / 100.0f;
    au.gain_set = 1;
    master_target = percent * SPU_GAIN_ONE / 100;
    if (!au.initialised) {
        master_gain = master_target; /* (the settings file's, before any sound: no ramp from 100) */
    }
#ifdef ST_AUDIO_SDL
    if (au.menu != NULL) {
        SDL_SetAudioStreamGain(au.menu, au.gain);
    }
#endif
}

void audio_play_menu_sound(const short *frames, int count) {
#ifdef ST_AUDIO_SDL
    if (au.device == NULL || frames == NULL || count <= 0) {
        return;
    }
    if (au.menu == NULL) {
        SDL_AudioSpec src = { SDL_AUDIO_S16, 2, SPU_RATE };

        au.menu = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &src, NULL, NULL);
        if (au.menu == NULL || !SDL_ResumeAudioStreamDevice(au.menu)) {
            port_log("[audio] no stream for the menu's sounds: %s\n", SDL_GetError());
            if (au.menu != NULL) {
                SDL_DestroyAudioStream(au.menu);
                au.menu = NULL;
            }
            return;
        }
        if (au.gain_set) {
            SDL_SetAudioStreamGain(au.menu, au.gain);
        }
    }
    /* (a new sound cuts the one before, as the game's menus' sounds follow one another) */
    if (!SDL_ClearAudioStream(au.menu) || !SDL_PutAudioStreamData(au.menu, frames, count * 4)) {
        port_log("[audio] the menu's sound: %s\n", SDL_GetError());
    }
#else
    (void)frames;
    (void)count;
#endif
}

void audio_device_pause(int paused) {
#ifdef ST_AUDIO_SDL
    if (au.device == NULL || paused == au.paused) {
        return;
    }
    au.paused = paused;
    if (paused) {
        SDL_PauseAudioStreamDevice(au.device);
    } else {
        SDL_ResumeAudioStreamDevice(au.device);
    }
#else
    (void)paused;
#endif
}

/* ---- save states (port/include/port/savestate.h) -------------------------------------------
 * The game's side of the sound output: the sample clock and the streams into the CD input with
 * what they hold (the XA a sector brought and the SPU has not played yet). The device, the WAV
 * file and the trace are the host's and stay as they are. */
void port_audio_state(PortStateIo *io) {
    int i;

    PORT_STATE(io, au.frac);
    for (i = 0; i < STREAMS; i++) {
        Stream *s = &au.streams[i];
        unsigned int f;

        PORT_STATE(io, s->active);
        PORT_STATE(io, s->rate);
        PORT_STATE(io, s->channels);
        PORT_STATE(io, s->count);
        PORT_STATE(io, s->phase);
        PORT_STATE(io, s->step);
        PORT_STATE(io, s->playing);
        PORT_STATE(io, s->delay);
        PORT_STATE(io, s->warned);
        if (io->loading) {
            s->head = 0;
            if (s->count > STREAM_CAPACITY) {
                s->count = 0; /* (cannot be: a state of this build) */
            }
            if (s->ring == NULL && (s->active || s->count > 0)) {
                s->ring = malloc(sizeof(audio_s16) * 2 * STREAM_CAPACITY);
                if (s->ring == NULL) {
                    abort();
                }
            }
        }
        /* the queued frames, oldest first (a load puts them at the ring's start) */
        for (f = 0; f < s->count; f++) {
            port_state_bytes(io, &s->ring[((s->head + f) % STREAM_CAPACITY) * 2], sizeof(audio_s16) * 2);
        }
        if (io->loading && s->active) {
            spu_set_cd_source(cd_source);
        }
    }
    if (io->loading) {
#ifdef ST_AUDIO_SDL
        audio_feed_clear(&au.feed); /* the sound a hidden menu load kept belongs to the game left behind */
#endif
        au.fade = FADE_SAMPLES;
        au.fade_from[0] = au.last[0];
        au.fade_from[1] = au.last[1];
    }
}

static int trace_paused;

int audio_trace_enabled(void) {
    return au.trace != NULL && !trace_paused;
}

void audio_trace_pause(int paused) {
    trace_paused = paused;
}

void audio_trace(const char *format, ...) {
    va_list args;

    if (au.trace == NULL) {
        return;
    }
    va_start(args, format);
    vfprintf(au.trace, format, args);
    va_end(args);
}

void audio_shutdown(void) {
    if (au.dump != NULL) {
        wav_header(au.dump, au.dump_frames);
        fclose(au.dump);
        au.dump = NULL;
    }
    if (au.trace != NULL) {
        fclose(au.trace);
        au.trace = NULL;
    }
#ifdef ST_AUDIO_SDL
    if (au.menu != NULL) {
        SDL_DestroyAudioStream(au.menu);
        au.menu = NULL;
    }
    if (au.device != NULL) {
        SDL_DestroyAudioStream(au.device);
        au.device = NULL;
        audio_feed_free(&au.feed);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
#endif
}
