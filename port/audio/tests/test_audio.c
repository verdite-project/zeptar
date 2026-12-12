/*
 * port/audio tests: the periodic clicks of the first real-time run (docs/AUDIO.md, "Clocks").
 *
 * 1. XA through the SPU's CD input. A real-time CD read delivers the XA channel's sectors (one in
 *    eight, 2,016 stereo frames at 37,800 Hz each) on vblanks, and the SPU plays them at 737.24
 *    samples a vblank. Fed by the drive's clock (audio_cd_vblank_sectors) the stream never runs dry;
 *    fed at 150 sectors a second of 60000/1001 Hz vblanks (the old drive), it ran dry every 16
 *    vblanks (0.2675 s) and each gap was a click (still every few seconds with the stream's start
 *    delay, which only hides the drift for a while). A continuous sine goes through audio_stream_* and
 *    spu_render, and the output's sample-to-sample discontinuities are counted.
 * 2. The device. The vblanks are paced to the wall clock and the device plays by its own crystal.
 *    A simulated device (48 kHz, taking 10 ms buffers, its clock 0.1% off either way, the pacing
 *    jittering by up to 3 ms) plays the stream at the ratio rate.c sets: after the start, nothing
 *    may be dropped and the device may never run dry. The old fixed 200 ms queue, paced at
 *    59.94 Hz, dropped a whole vblank every 8.2 s, which the test also shows.
 * 3. A hidden pause-menu load (fast_menu_loads): the game runs the load's vblanks in a fraction of a
 *    millisecond each while the menu's selection sound plays. Fed as usual, the device queue passed
 *    250 ms and the rest of the load's sound was dropped (the sound cut off about halfway). With the
 *    ahead buffer (rate.h) the sound plays whole in real time, the device queue stays at its target
 *    (no delay for the sounds after the load), and the kept sound mixes under the next page's. A
 *    sequence of loads with short gaps (open, close, open, close) keeps every sound on time.
 * 4. The volume sliders: a stream is heard at its own slider's volume (Music or Video) and not the
 *    other's, and what the SPU takes in (the CD capture buffer) is the same at any volume.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <spu.h>

#include "../audio.h"
#include "../rate.h"

static int failures;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                            \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* port/host.h's, for audio.c */
unsigned int port_vblank_count;
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

/* ---- 1. XA into the CD input ---------------------------------------------------------------- */

#define PI 3.14159265358979323846
#define XA_RATE 37800
#define XA_SECTOR_FRAMES 2016 /* a stereo 37,800 Hz sector */
#define XA_INTERLEAVE 8 /* the channel's sectors: one in eight (150 / 8 * 2016 = 37,800 a second) */
#define SINE_HZ 441.0
#define SINE_AMP 8000.0

typedef struct {
    int clicks;
    double first, period; /* the first click (s) and the median spacing */
    double rms;
} ClickReport;

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;

    return x < y ? -1 : x > y;
}

/* a discontinuity: the second difference far above what the sine can do (A * (2 pi f / fs)^2,
 * about 8 here); a gap to silence or a jump is thousands */
#define CLICK_D2 400

static ClickReport xa_run(int old_drive, int seconds) {
    static audio_s16 out[2 * 800];
    static double times[100000];
    audio_s16 pcm[2 * XA_SECTOR_FRAMES];
    ClickReport rep = { 0, 0, 0, 0 };
    audio_u64 credit = 0;
    unsigned int old_credit = 0;
    unsigned long long frac = 0, t = 0, src = 0;
    unsigned int sector = 0, vblank;
    int prev[2] = { 0, 0 }, have = 0, handle, i;
    double sum = 0;
    unsigned long long counted = 0;

    spu_reset();
    spu_write(SPU_CNT, 0xc001); /* on, unmuted, CD audio on: what CdInit leaves */
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_CDVOLL, 0x7fff);
    spu_write(SPU_CDVOLR, 0x7fff);
    handle = audio_stream_open(XA_RATE, 2);
    CHECK(handle >= 0, "no stream");
    for (vblank = 0; vblank < (unsigned int)(seconds * 59.826); vblank++) {
        unsigned int n, sectors;

        /* the drive (port/sdk/cd.c's real-time read) */
        if (old_drive) {
            old_credit += 150 * 1001;
            for (sectors = 0; old_credit >= 60000; sectors++) {
                old_credit -= 60000;
            }
        } else {
            sectors = audio_cd_vblank_sectors(&credit, 1);
        }
        while (sectors-- > 0) {
            if (sector++ % XA_INTERLEAVE == 0) {
                for (i = 0; i < XA_SECTOR_FRAMES; i++, src++) {
                    audio_s16 v = (audio_s16)lround(SINE_AMP * sin(2 * PI * SINE_HZ * (double)src / XA_RATE));

                    pcm[i * 2] = pcm[i * 2 + 1] = v;
                }
                audio_stream_push(handle, pcm, XA_SECTOR_FRAMES);
            }
        }
        /* the SPU's vblank (audio.c's audio_vblank) */
        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        spu_render(out, (int)n);
        for (i = 0; i < (int)n; i++, t++) {
            int s = out[i * 2];

            if (have >= 2 && t > SPU_RATE / 5) {
                int d2 = s - 2 * prev[1] + prev[0];

                if ((d2 < 0 ? -d2 : d2) > CLICK_D2 && rep.clicks < 100000) {
                    times[rep.clicks++] = (double)t / SPU_RATE;
                }
                sum += (double)s * s;
                counted++;
            }
            prev[0] = prev[1];
            prev[1] = s;
            have++;
        }
    }
    audio_stream_close(handle);
    rep.rms = counted ? sqrt(sum / (double)counted) : 0;
    if (rep.clicks > 0) {
        rep.first = times[0];
    }
    if (rep.clicks > 2) {
        static double gaps[100000];
        int k = 0;

        for (i = 1; i < rep.clicks; i++) {
            if (times[i] - times[i - 1] > 0.01) { /* one click is a few samples */
                gaps[k++] = times[i] - times[i - 1];
            }
        }
        if (k > 0) {
            qsort(gaps, (size_t)k, sizeof(double), cmp_double);
            rep.period = gaps[k / 2];
        }
    }
    return rep;
}

static void test_xa(void) {
    ClickReport old_rep = xa_run(1, 120);
    ClickReport rep = xa_run(0, 600);

    printf("XA, old drive pacing (60000/1001 Hz vblanks): %d clicks in 120 s, first at %.3f s, every %.4f s\n",
           old_rep.clicks, old_rep.first, old_rep.period);
    printf("XA, drive on the SPU's clock: %d clicks in 600 s, rms %.0f\n", rep.clicks, rep.rms);
    /* the old drive still runs the stream dry: its sectors come 0.19% slower than the SPU plays
     * them, so the start delay's margin is used up after some seconds and the stream runs dry
     * again and again (without the start delay: every 16 vblanks, 0.2675 s, the click heard) */
    CHECK(old_rep.clicks > 3, "the old pacing should click (%d)", old_rep.clicks);
    CHECK(rep.clicks == 0, "%d clicks, the first at %.3f s", rep.clicks, rep.first);
    CHECK(rep.rms > SINE_AMP * 0.5 * 0.7071 * 0.9, "the sine is not all there: rms %.0f", rep.rms);
}

/* the drive's sector clock is the SPU's: 150 sectors a second of SPU time, exactly */
static void test_cd_clock(void) {
    audio_u64 credit = 0;
    unsigned long long frac = 0, samples = 0, sectors = 0;
    unsigned int v;

    for (v = 0; v < 59826u * 10; v++) { /* 10,000 s */
        sectors += audio_cd_vblank_sectors(&credit, 1);
        frac += AUDIO_VBLANK_NUM;
        samples += frac / AUDIO_VBLANK_DEN;
        frac %= AUDIO_VBLANK_DEN;
    }
    CHECK(samples / 294 - sectors <= 1, "%llu samples, %llu sectors", samples, sectors);
    credit = 0;
    sectors = 0;
    for (v = 0; v < 59826u; v++) {
        sectors += audio_cd_vblank_sectors(&credit, 0);
    }
    CHECK(sectors >= 74990 && sectors <= 75010, "single speed: %llu sectors in 1000 s", sectors);
}

/* ---- 2. the device ---------------------------------------------------------------------------- */

typedef struct {
    int drops, underruns; /* after the first second */
    double first_drop, drop_period;
    double min_queue_ms, max_queue_ms; /* after the first 20 s */
    double ratio_min, ratio_max;
} DeviceReport;

/* simple deterministic jitter */
static unsigned int lcg = 12345;
static unsigned int rnd(unsigned int n) {
    lcg = lcg * 1103515245u + 12345u;
    return (lcg >> 8) % n;
}

/* new_policy: rate.c; else the old fixed queue (drop the vblank's frames past 200 ms, ratio 1).
 * pace_hz: the vblanks a wall-clock second; device_ppm: the device crystal's error; jitter_us: the
 * most a vblank's push is late */
static DeviceReport device_run(int new_policy, double pace_hz, double device_ppm, int jitter_us, int seconds) {
    DeviceReport rep = { 0, 0, 0, 0, 1e9, 0, 10, 0 };
    AudioRate rate;
    double queue = 0; /* frames queued in the device stream (44,100 Hz input) */
    double ratio = 1.0;
    double device_period = 0.010 / (1.0 + device_ppm * 1e-6); /* a 480-frame buffer at 48 kHz */
    double next_pull = device_period, last_drop = -1;
    double drop_gaps = 0;
    int drop_gap_count = 0;
    unsigned long long frac = 0;
    unsigned int v;

    audio_rate_init(&rate, SPU_RATE);
    lcg = 12345;
    for (v = 0; v < (unsigned int)(seconds * pace_hz); v++) {
        double now = v / pace_hz + (jitter_us ? rnd((unsigned int)jitter_us) * 1e-6 : 0);
        unsigned int n;

        /* the device takes its buffers up to now: 441 input frames each at ratio 1 */
        while (next_pull <= now) {
            double want = 441.0 * ratio;

            if (queue + 1e-9 < want) {
                if (next_pull > 1.0 && new_policy) {
                    rep.underruns++; /* the device plays silence for the rest of its buffer */
                }
                queue = 0;
            } else {
                queue -= want;
            }
            next_pull += device_period;
        }
        if (now > 20.0) {
            double ms = queue * 1000.0 / SPU_RATE;

            if (ms < rep.min_queue_ms) rep.min_queue_ms = ms;
            if (ms > rep.max_queue_ms) rep.max_queue_ms = ms;
        }
        /* the vblank's samples (audio.c's audio_vblank) */
        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        if (new_policy) {
            int silence, drop;

            ratio = audio_rate_update(&rate, (int)queue, (int)n, &silence, &drop);
            if (now > 1.0) {
                if (ratio < rep.ratio_min) rep.ratio_min = ratio;
                if (ratio > rep.ratio_max) rep.ratio_max = ratio;
            }
            queue += silence;
            if (drop) {
                if (now > 1.0) rep.drops++;
            } else {
                queue += n;
            }
        } else {
            if (queue < SPU_RATE * 200 / 1000) {
                queue += n;
            } else if (now > 1.0) {
                if (rep.drops == 0) rep.first_drop = now;
                if (last_drop >= 0) {
                    drop_gaps += now - last_drop;
                    drop_gap_count++;
                }
                last_drop = now;
                rep.drops++;
            }
        }
    }
    rep.drop_period = drop_gap_count ? drop_gaps / drop_gap_count : 0;
    return rep;
}

static void test_device(void) {
    static const double ppm[] = { 0, 1000, -1000, 300 };
    DeviceReport old_rep = device_run(0, 60000.0 / 1001.0, 0, 0, 300);
    unsigned int i;

    printf("device, old queue paced at 59.94 Hz: %d drops in 300 s, the first at %.1f s, every %.2f s\n",
           old_rep.drops, old_rep.first_drop, old_rep.drop_period);
    /* 737.24 * 59.94 = 44,190 frames a second into a 44,100 Hz device: 90 too many; a dropped vblank
     * every 737.24 / 90.2 = 8.17 s once the 200 ms queue is full */
    CHECK(old_rep.drops > 20, "the old queue should drop (%d)", old_rep.drops);
    CHECK(fabs(old_rep.drop_period - 8.17) < 0.2, "old drop period %.2f", old_rep.drop_period);

    for (i = 0; i < sizeof(ppm) / sizeof(ppm[0]); i++) {
        double pace[2] = { 59.826, 60000.0 / 1001.0 };
        int p;

        for (p = 0; p < 2; p++) {
            DeviceReport rep = device_run(1, pace[p], ppm[i], 3000, 1200);

            printf("device, rate control, pacing %.3f Hz, device %+5.0f ppm: %d drops, %d underruns, queue "
                   "%.1f..%.1f ms, ratio %.5f..%.5f\n",
                   pace[p], ppm[i], rep.drops, rep.underruns, rep.min_queue_ms, rep.max_queue_ms, rep.ratio_min,
                   rep.ratio_max);
            CHECK(rep.drops == 0 && rep.underruns == 0, "pacing %.3f, %+.0f ppm: %d drops, %d underruns", pace[p],
                  ppm[i], rep.drops, rep.underruns);
            CHECK(rep.min_queue_ms > 10 && rep.max_queue_ms < 150, "queue %.1f..%.1f ms", rep.min_queue_ms,
                  rep.max_queue_ms);
        }
    }
}

/* ---- 3. a hidden menu load -------------------------------------------------------------------- */

#define LOAD_START 60 /* vblanks */
#define SIM_VBLANKS 420
#define HIDDEN_VBLANK_S 0.0002 /* a hidden vblank's real time (0.17 ms measured) */
#define SOUND_LOUD_S 0.25 /* the selection sound (VAB 0 tone 12): a quarter second, */
#define SOUND_S 1.4 /* then its reverb tail, 30 dB down within a second */
#define SOUND_AMP 4000.0
#define BEEP_AFTER 10 /* a sound of the next page, this many vblanks after the load */
#define LOUD_LEVEL 1000 /* the sound's loud part: above this */
#define SIM_FIFO (SPU_RATE * 10)

typedef struct {
    double energy; /* of the sound as the device played it, relative to the game's */
    double loud_seconds; /* how long the device played it above LOUD_LEVEL (the game: SOUND_LOUD_S) */
    double beep_delay_ms; /* the next page's sound: from the real time its vblank ended to the device playing it */
    double queue_after_ms; /* the device queue a vblank after the kept sound has played out */
    unsigned int kept_after; /* frames still kept then */
} LoadReport;

/* the game's sound at sample k (44,100 Hz from the start): the selection sound keyed on at the load's first
 * vblank (a 600 Hz tone, flat for SOUND_LOUD_S, then decaying), and a beep BEEP_AFTER vblanks after the load */
static int load_sample(unsigned long long k, unsigned long long sound_at, unsigned long long beep_at) {
    double v = 0;

    if (k >= sound_at && k < sound_at + (unsigned long long)(SOUND_S * SPU_RATE)) {
        double t = (double)(k - sound_at) / SPU_RATE;
        double env = t < SOUND_LOUD_S ? 1.0 : 0.15 * exp(-(t - SOUND_LOUD_S) / 0.3);

        v += SOUND_AMP * env * sin(2 * PI * 600.0 * t);
    }
    if (k >= beep_at && k < beep_at + 441) {
        v += 12000.0 * sin(2 * PI * 2000.0 * (double)(k - beep_at) / SPU_RATE);
    }
    return (int)v;
}

/* The game paced to real time except the load's vblanks, which take HIDDEN_VBLANK_S each; a device that plays
 * 441 frames every 10 ms from its queue. ahead_buffer 0: the old feed (audio_rate_update alone, never ahead). */
static LoadReport load_run(int ahead_buffer, int load_vblanks, int beep) {
    static short fifo[2 * SIM_FIFO], played[2 * SIM_FIFO], buf[2 * 800];
    unsigned int fifo_head = 0, fifo_count = 0, played_n = 0, i;
    LoadReport rep = { 0, 0, -1, -1, 0 };
    AudioFeed feed;
    unsigned long long frac = 0, sample = 0, never = ~0ull, sound_at = never, beep_at = never;
    double now = 0, next_pull = 0.010, beep_made = -1, energy_game = 0, energy_played = 0;
    int load_end = LOAD_START + load_vblanks, v, loud = 0;

    CHECK(audio_feed_init(&feed, SPU_RATE) == 0, "audio_feed_init");
    for (v = 0; v < SIM_VBLANKS; v++) {
        int hidden = v >= LOAD_START && v < load_end;
        unsigned int n;
        AudioFeedOut out;

        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        if (v == LOAD_START) {
            sound_at = sample;
        }
        if (beep && v == load_end + BEEP_AFTER) {
            beep_at = sample;
        }
        for (i = 0; i < n; i++) {
            int x = load_sample(sample + i, sound_at, beep_at);

            buf[i * 2] = buf[i * 2 + 1] = (short)x;
            energy_game += (double)x * x;
        }
        sample += n;
        /* real time: the vblank's run */
        now += hidden ? HIDDEN_VBLANK_S : (double)AUDIO_VBLANK_NUM / (double)AUDIO_VBLANK_DEN / SPU_RATE;
        if (beep && v == load_end + BEEP_AFTER) {
            beep_made = now;
        }
        /* the device plays what it took up to now */
        while (next_pull <= now) {
            for (i = 0; i < 441 && played_n < SIM_FIFO; i++, played_n++) {
                played[played_n * 2] = played[played_n * 2 + 1] = 0;
                if (fifo_count > 0) {
                    played[played_n * 2] = fifo[fifo_head * 2];
                    played[played_n * 2 + 1] = fifo[fifo_head * 2 + 1];
                    fifo_head = (fifo_head + 1) % SIM_FIFO;
                    fifo_count--;
                }
            }
            next_pull += 0.010;
        }
        /* the vblank's end (savestate.c's host_vblank): its samples to the device */
        audio_feed_vblank(&feed, (int)fifo_count, buf, (int)n, ahead_buffer && hidden, &out);
        for (i = 0; i < (unsigned int)(out.silence + out.count); i++) {
            unsigned int at = (fifo_head + fifo_count) % SIM_FIFO;
            int from = (int)i - out.silence;

            fifo[at * 2] = from < 0 ? 0 : out.frames[from * 2];
            fifo[at * 2 + 1] = from < 0 ? 0 : out.frames[from * 2 + 1];
            fifo_count++;
        }
        if (v == load_end + load_vblanks + 1) {
            rep.queue_after_ms = fifo_count * 1000.0 / SPU_RATE;
            rep.kept_after = audio_feed_ahead(&feed);
        }
    }
    for (i = 0; i < played_n; i++) {
        double x = played[i * 2];

        energy_played += x * x;
        if (abs(played[i * 2]) > LOUD_LEVEL) {
            loud = 1;
        }
    }
    (void)loud;
    /* the loud part: from the first sample above LOUD_LEVEL to the last before the beep (a sample above it within
     * 2 ms: the tone's peaks) */
    {
        int first = -1, last = -1;
        unsigned int end = played_n;

        if (beep_made >= 0) {
            end = (unsigned int)(beep_made * SPU_RATE);
        }
        for (i = 0; i < end && i < played_n; i++) {
            if (abs(played[i * 2]) > LOUD_LEVEL) {
                if (first < 0) {
                    first = (int)i;
                }
                last = (int)i;
            }
        }
        rep.loud_seconds = first >= 0 ? (double)(last - first) / SPU_RATE : 0;
    }
    if (beep_made >= 0) {
        for (i = (unsigned int)(beep_made * SPU_RATE); i < played_n; i++) {
            if (abs(played[i * 2]) > 9000) { /* (the beep's peaks; the sound's never pass 4,000 + 600) */
                rep.beep_delay_ms = ((double)i / SPU_RATE - beep_made) * 1000.0;
                break;
            }
        }
    }
    rep.energy = energy_game > 0 ? energy_played / energy_game : 0;
    audio_feed_free(&feed);
    return rep;
}

static void test_menu_load(void) {
    static const int loads[] = { 26, 40, 96 }; /* ARRANGE ITEMS' opening, EQUIP INFO's, a closing (vblanks) */
    unsigned int i;

    for (i = 0; i < sizeof(loads) / sizeof(loads[0]); i++) {
        LoadReport old_rep = load_run(0, loads[i], 0), rep = load_run(1, loads[i], 0);
        LoadReport old_beep = load_run(0, loads[i], 1), beep = load_run(1, loads[i], 1);

        printf("menu load of %d vblanks, old feed: loud part %.3f s of %.3f, energy %.3f; the next page's sound "
               "%.0f ms late\n",
               loads[i], old_rep.loud_seconds, SOUND_LOUD_S, old_rep.energy, old_beep.beep_delay_ms);
        printf("menu load of %d vblanks, ahead buffer: loud part %.3f s, energy %.3f; the next page's sound %.0f ms "
               "late; afterwards queue %.1f ms, %u frames kept\n",
               loads[i], rep.loud_seconds, rep.energy, beep.beep_delay_ms, rep.queue_after_ms, rep.kept_after);
        CHECK(old_rep.loud_seconds < SOUND_LOUD_S - 0.03, "the old feed should cut the sound (%.3f s)",
              old_rep.loud_seconds);
        CHECK(old_beep.beep_delay_ms > 150, "the old feed leaves 250 ms queued (%.0f ms)", old_beep.beep_delay_ms);
        /* whole: the loud part as long as the game's, and the energy the game made: exactly when the load
         * outlasts the sound; when it does not, the sound's own later part plays at the same time as the kept
         * part, and the two tones add or cancel a little (the same 600 Hz here; a reverb tail in the game) */
        CHECK(fabs(rep.loud_seconds - SOUND_LOUD_S) < 0.005, "load %d: loud part %.3f s", loads[i],
              rep.loud_seconds);
        if (loads[i] * (double)AUDIO_VBLANK_NUM / (double)AUDIO_VBLANK_DEN / SPU_RATE >= SOUND_S) {
            CHECK(fabs(rep.energy - 1.0) < 0.005, "load %d: energy %.3f", loads[i], rep.energy);
        } else {
            CHECK(rep.energy > 0.85 && rep.energy < 1.15, "load %d: energy %.3f", loads[i], rep.energy);
        }
        /* no delay after the load: the device at its target, nothing kept */
        CHECK(beep.beep_delay_ms >= 0 && beep.beep_delay_ms < 80, "load %d: the next sound %.0f ms late", loads[i],
              beep.beep_delay_ms);
        CHECK(rep.queue_after_ms < 80 && rep.kept_after == 0, "load %d: queue %.1f ms, %u kept", loads[i],
              rep.queue_after_ms, rep.kept_after);
    }
}

/* The owner's sequence: open a page (26 hidden vblanks), ~20 paced, close it (96), ~20 paced, open the next
 * (40), ~20 paced, close it (96). Each load starts with its selection or close sound. With the first ahead
 * buffer (a queue) the close's 1.6 s of kept sound was still waiting when the next page opened, so that open's
 * sound was appended behind it and came out about when the page closed. Each sound must start within 50 ms of
 * its key-on vblank's real time and play its loud part whole. */
#define SEQ_LOADS 4
#define SEQ_GAP 20
#define SEQ_MAX_SOUNDS 4

typedef struct {
    double onset_ms[SEQ_MAX_SOUNDS]; /* from the real time of the key-on vblank's end to the device playing it */
    double loud_ms[SEQ_MAX_SOUNDS]; /* how long it stays above LOUD_LEVEL (the game's: SOUND_LOUD_S) */
} SeqReport;

static SeqReport seq_run(int ahead_buffer) {
    static const int loads[SEQ_LOADS] = { 26, 96, 40, 96 };
    static short fifo[2 * SIM_FIFO], played[2 * SIM_FIFO], buf[2 * 800];
    unsigned int fifo_head = 0, fifo_count = 0, played_n = 0, i;
    unsigned long long frac = 0, sample = 0, key_sample[SEQ_MAX_SOUNDS];
    double now = 0, next_pull = 0.010, key_time[SEQ_MAX_SOUNDS];
    int start[SEQ_LOADS], v, s, total;
    SeqReport rep;
    AudioFeed feed;

    /* the schedule: 60 paced vblanks, then each load and SEQ_GAP paced after it, then 120 more */
    total = 60;
    for (s = 0; s < SEQ_LOADS; s++) {
        start[s] = total;
        total += loads[s] + SEQ_GAP;
    }
    total += 120;
    CHECK(audio_feed_init(&feed, SPU_RATE) == 0, "audio_feed_init");
    for (v = 0; v < total; v++) {
        int hidden = 0;
        unsigned int n;
        AudioFeedOut out;

        for (s = 0; s < SEQ_LOADS; s++) {
            if (v >= start[s] && v < start[s] + loads[s]) {
                hidden = 1;
            }
            if (v == start[s]) {
                key_sample[s] = sample;
            }
        }
        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        for (i = 0; i < n; i++) {
            int x = 0;

            for (s = 0; s < SEQ_LOADS; s++) {
                if (v >= start[s]) {
                    x += load_sample(sample + i, key_sample[s], ~0ull);
                }
            }
            buf[i * 2] = buf[i * 2 + 1] = (short)(x < -32768 ? -32768 : x > 32767 ? 32767 : x);
        }
        sample += n;
        now += hidden ? HIDDEN_VBLANK_S : (double)AUDIO_VBLANK_NUM / (double)AUDIO_VBLANK_DEN / SPU_RATE;
        for (s = 0; s < SEQ_LOADS; s++) {
            if (v == start[s]) {
                key_time[s] = now;
            }
        }
        while (next_pull <= now) {
            for (i = 0; i < 441 && played_n < SIM_FIFO; i++, played_n++) {
                played[played_n * 2] = played[played_n * 2 + 1] = 0;
                if (fifo_count > 0) {
                    played[played_n * 2] = fifo[fifo_head * 2];
                    played[played_n * 2 + 1] = fifo[fifo_head * 2 + 1];
                    fifo_head = (fifo_head + 1) % SIM_FIFO;
                    fifo_count--;
                }
            }
            next_pull += 0.010;
        }
        audio_feed_vblank(&feed, (int)fifo_count, buf, (int)n, ahead_buffer && hidden, &out);
        for (i = 0; i < (unsigned int)(out.silence + out.count); i++) {
            unsigned int at = (fifo_head + fifo_count) % SIM_FIFO;
            int from = (int)i - out.silence;

            fifo[at * 2] = from < 0 ? 0 : out.frames[from * 2];
            fifo[at * 2 + 1] = from < 0 ? 0 : out.frames[from * 2 + 1];
            fifo_count++;
        }
    }
    /* each sound's onset: its first sample above 2,500 after its key-on (the loud part; the earlier sounds' tails
     * stay under 700); its loud part: to the last sample above LOUD_LEVEL within 0.4 s, before the next onset */
    {
        unsigned int first[SEQ_LOADS];
        int found[SEQ_LOADS];

        for (s = 0; s < SEQ_LOADS; s++) {
            found[s] = 0;
            first[s] = 0;
            for (i = (unsigned int)(key_time[s] * SPU_RATE); i < played_n; i++) {
                if (abs(played[i * 2]) > 2500) {
                    first[s] = i;
                    found[s] = 1;
                    break;
                }
            }
            rep.onset_ms[s] = found[s] ? ((double)first[s] / SPU_RATE - key_time[s]) * 1000.0 : -1;
        }
        for (s = 0; s < SEQ_LOADS; s++) {
            unsigned int end = first[s] + (unsigned int)(0.4 * SPU_RATE), last = first[s];

            if (s + 1 < SEQ_LOADS && found[s + 1] && first[s + 1] > first[s] && first[s + 1] - 88 < end) {
                end = first[s + 1] - 88; /* (2 ms before: the next sound's rise) */
            }
            for (i = first[s]; found[s] && i < played_n && i < end; i++) {
                if (abs(played[i * 2]) > LOUD_LEVEL) {
                    last = i;
                }
            }
            rep.loud_ms[s] = found[s] ? (double)(last - first[s]) * 1000.0 / SPU_RATE : 0;
        }
    }
    audio_feed_free(&feed);
    return rep;
}

static void test_menu_sequence(void) {
    SeqReport old_rep = seq_run(0), rep = seq_run(1);
    int s;

    for (s = 0; s < SEQ_LOADS; s++) {
        printf("menu sequence, sound %d: old feed onset %+.0f ms, loud %.0f ms; ahead buffer onset %+.0f ms, loud "
               "%.0f ms\n",
               s, old_rep.onset_ms[s], old_rep.loud_ms[s], rep.onset_ms[s], rep.loud_ms[s]);
        CHECK(rep.onset_ms[s] >= 0 && rep.onset_ms[s] < 60, "sequence sound %d: onset %.0f ms", s, rep.onset_ms[s]);
        CHECK(fabs(rep.loud_ms[s] - SOUND_LOUD_S * 1000.0) < 5.0, "sequence sound %d: loud part %.0f ms", s,
              rep.loud_ms[s]);
    }
}

/* a load that starts while an earlier load's sound is still in the buffer: summed in at the play position, not
 * queued behind it (the first ahead buffer was a queue: the owner heard each open's sound at the page's close) */
static void test_feed_overlap(void) {
    AudioFeed f;
    AudioFeedOut out;
    static short buf[2 * 800];
    int target = SPU_RATE * AUDIO_RATE_TARGET_MS / 1000, i, k;

    CHECK(audio_feed_init(&f, SPU_RATE) == 0, "init");
    /* load A: six hidden vblanks of 100, the device at its target (past AUDIO_AHEAD_FADE: no fade below) */
    for (k = 0; k < 6; k++) {
        for (i = 0; i < 737 * 2; i++) {
            buf[i] = 100;
        }
        audio_feed_vblank(&f, target, buf, 737, 1, &out);
        CHECK(out.count == 0, "load A sent %d", out.count);
    }
    CHECK(audio_feed_ahead(&f) == 6 * 737, "load A kept %u", audio_feed_ahead(&f));
    /* one paced vblank of silence plays A's first */
    memset(buf, 0, sizeof(buf));
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    CHECK(out.count == 737 && buf[0] == 100 && buf[736 * 2] == 100, "paced: %d %d", buf[0], buf[736 * 2]);
    /* load B: its first frames go to the play position, over A's rest; the device 10 frames short */
    for (i = 0; i < 737 * 2; i++) {
        buf[i] = 1;
    }
    audio_feed_vblank(&f, target - 10, buf, 737, 1, &out);
    CHECK(out.count == 10 && out.frames[0] == 101 && out.frames[9 * 2 + 1] == 101, "load B top-up %d: %d", out.count,
          out.frames[0]);
    CHECK(audio_feed_ahead(&f) == 5 * 737 - 10, "after B %u", audio_feed_ahead(&f));
    /* B's second vblank (2) follows its first, not the play position */
    for (i = 0; i < 737 * 2; i++) {
        buf[i] = 2;
    }
    audio_feed_vblank(&f, target, buf, 737, 1, &out);
    CHECK(out.count == 0 && audio_feed_ahead(&f) == 5 * 737 - 10, "B's second: %d sent, %u", out.count,
          audio_feed_ahead(&f));
    memset(buf, 0, sizeof(buf));
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    CHECK(buf[0] == 101 && buf[726 * 2] == 101 && buf[727 * 2] == 102, "B over A: %d %d %d", buf[0], buf[726 * 2],
          buf[727 * 2]);
    for (k = 0; k < 5; k++) {
        audio_feed_vblank(&f, target, buf, 737, 0, &out);
    }
    CHECK(audio_feed_ahead(&f) == 0, "played out %u", audio_feed_ahead(&f));
    audio_feed_free(&f);
}

/* the ahead buffer's own arithmetic: kept while ahead, the device topped up to its target, mixed and clamped
 * afterwards, a full buffer counts its drops, a clear forgets */
static void test_feed_buffer(void) {
    AudioFeed f;
    AudioFeedOut out;
    static short buf[2 * 800];
    int target = SPU_RATE * AUDIO_RATE_TARGET_MS / 1000, i;

    CHECK(audio_feed_init(&f, SPU_RATE) == 0, "init");
    for (i = 0; i < 737; i++) {
        buf[i * 2] = (short)i;
        buf[i * 2 + 1] = (short)-i;
    }
    /* ahead with the device at its target: all kept, nothing sent (four vblanks) */
    for (i = 0; i < 4; i++) {
        audio_feed_vblank(&f, target, buf, 737, 1, &out);
        CHECK(out.count == 0 && out.silence == 0 && !out.set_ratio, "at the target: sent %d", out.count);
    }
    CHECK(audio_feed_ahead(&f) == 4 * 737, "kept %u", audio_feed_ahead(&f));
    /* ahead with the device 100 frames short: the oldest 100 sent, the vblank's kept */
    audio_feed_vblank(&f, target - 100, buf, 737, 1, &out);
    CHECK(out.count == 100 && out.frames[0] == 0 && out.frames[99 * 2] == 99 && out.frames[99 * 2 + 1] == -99,
          "top-up %d", out.count);
    CHECK(audio_feed_ahead(&f) == 5 * 737 - 100, "kept %u", audio_feed_ahead(&f));
    /* paced: mixed with the kept frames from the 101st on; the last AUDIO_AHEAD_FADE kept fade out */
    for (i = 0; i < 737; i++) {
        buf[i * 2] = 1000;
        buf[i * 2 + 1] = 32000;
    }
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    CHECK(out.set_ratio && out.count == 737 && out.frames == buf, "paced: %d sent", out.count);
    CHECK(buf[0] == 1000 + 100 && buf[636 * 2] == 1000 + 736 && buf[637 * 2] == 1000 + 0, "mixed %d %d %d", buf[0],
          buf[636 * 2], buf[637 * 2]);
    CHECK(buf[1] == 32000 - 100, "right %d", buf[1]);
    CHECK(audio_feed_ahead(&f) == 4 * 737 - 100, "kept %u", audio_feed_ahead(&f));
    /* two vblanks on: from kept frame 100 + 2 * 737 = 1,574 (value 100), with 2,111 left, all fading */
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    for (i = 0; i < 737; i++) {
        buf[i * 2] = 0;
        buf[i * 2 + 1] = 0;
    }
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    /* kept frame k holds k % 737 (and its negative on the right) */
    CHECK(buf[0] == 100 * 2111 / AUDIO_AHEAD_FADE && buf[1] == -100 * 2111 / AUDIO_AHEAD_FADE, "fading %d %d",
          buf[0], buf[1]);
    CHECK(buf[636 * 2] == 736 * (2111 - 636) / AUDIO_AHEAD_FADE, "fading %d", buf[636 * 2]);
    CHECK(audio_feed_ahead(&f) == 2111 - 737, "kept %u", audio_feed_ahead(&f));
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    CHECK(audio_feed_ahead(&f) == 0, "played out: %u", audio_feed_ahead(&f));
    /* clamping */
    for (i = 0; i < 737; i++) {
        buf[i * 2] = 32767;
        buf[i * 2 + 1] = -32768;
    }
    audio_feed_clear(&f);
    audio_feed_vblank(&f, target, buf, 737, 1, &out);
    audio_feed_vblank(&f, target, buf, 737, 0, &out);
    CHECK(buf[0] == 32767 && buf[1] == -32768, "clamped %d %d", buf[0], buf[1]);
    CHECK(audio_feed_ahead(&f) == 0, "cleared and played: %u", audio_feed_ahead(&f));
    /* full: the rest is dropped and counted */
    for (i = 0; i < SPU_RATE * AUDIO_AHEAD_MS / 1000 / 737 + 2; i++) {
        audio_feed_vblank(&f, target, buf, 737, 1, &out);
    }
    CHECK(audio_feed_ahead(&f) == (unsigned int)(SPU_RATE * AUDIO_AHEAD_MS / 1000) && f.dropped > 0,
          "full: %u kept, %u dropped", audio_feed_ahead(&f), f.dropped);
    audio_feed_clear(&f);
    CHECK(audio_feed_ahead(&f) == 0, "clear");
    audio_feed_free(&f);
}

/* ---- 4. The volume sliders on the streams (docs/AUDIO.md "Volume") --------------------------- */

/* a stream of a sine on `channel`, rendered with the sliders at music, video: the output's RMS, and the CD capture
 * buffer (what the SPU took in) copied to `capture` */
static double channel_run(int channel, int music, int video, unsigned char *capture) {
    static audio_s16 pcm[2 * 8000], out[2 * 4000];
    double sum = 0;
    int handle, i;

    spu_reset();
    spu_write(SPU_CNT, 0xc001);
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_CDVOLL, 0x7fff);
    spu_write(SPU_CDVOLR, 0x7fff);
    audio_set_channel_volume(AUDIO_MUSIC, music);
    audio_set_channel_volume(AUDIO_VIDEO, video);
    handle = audio_stream_open(SPU_RATE, 2);
    audio_stream_set_channel(handle, channel);
    for (i = 0; i < 8000; i++) {
        pcm[i * 2] = pcm[i * 2 + 1] = (audio_s16)lround(SINE_AMP * sin(2 * PI * SINE_HZ * i / SPU_RATE));
    }
    audio_stream_push(handle, pcm, 8000);
    spu_render(out, 4000);
    for (i = 2000; i < 4000; i++) {
        sum += (double)out[i * 2] * out[i * 2];
    }
    memcpy(capture, spu_ram(), 0x800);
    audio_stream_close(handle);
    audio_set_channel_volume(AUDIO_MUSIC, 100);
    audio_set_channel_volume(AUDIO_VIDEO, 100);
    return sqrt(sum / 2000);
}

static void test_channels(void) {
    static unsigned char cap[5][0x800];
    double full = channel_run(AUDIO_MUSIC, 100, 100, cap[0]);
    double music0 = channel_run(AUDIO_MUSIC, 0, 100, cap[1]);
    double video0 = channel_run(AUDIO_MUSIC, 100, 0, cap[2]);
    double half = channel_run(AUDIO_MUSIC, 50, 100, cap[3]);
    double movie0 = channel_run(AUDIO_VIDEO, 100, 0, cap[4]);
    int k;

    printf("volume sliders: full %.0f, music 0 %.0f, video 0 %.0f, music 50 %.0f, a movie at video 0 %.0f\n", full,
           music0, video0, half, movie0);
    CHECK(full > 2000, "full: %.0f", full);
    CHECK(music0 == 0 && movie0 == 0, "a stream at its slider's 0 is heard: %.0f %.0f", music0, movie0);
    CHECK(video0 == full, "the video slider changes a music stream: %.0f %.0f", video0, full);
    CHECK(half > full * 0.49 && half < full * 0.51, "music 50: %.0f of %.0f", half, full);
    for (k = 1; k < 5; k++) {
        CHECK(memcmp(cap[k], cap[0], 0x800) == 0, "run %d: the CD capture buffer differs", k);
    }
}

/* A slider dragged in 1% steps, one a vblank, then a click that jumps it from 100 to 0: the music stream has no
 * click (the gain follows each change over SPU_GAIN_RAMP samples) */
static void test_slider_clicks(void) {
    static audio_s16 pcm[2 * 44100], out[2 * 800];
    unsigned long long frac = 0;
    int handle, i, vblank, prev[2] = { 0, 0 }, have = 0, clicks = 0, worst = 0;

    spu_reset();
    spu_write(SPU_CNT, 0xc001);
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_CDVOLL, 0x7fff);
    spu_write(SPU_CDVOLR, 0x7fff);
    handle = audio_stream_open(SPU_RATE, 2);
    audio_stream_set_channel(handle, AUDIO_MUSIC);
    for (i = 0; i < 44100; i++) {
        pcm[i * 2] = pcm[i * 2 + 1] = (audio_s16)lround(SINE_AMP * sin(2 * PI * SINE_HZ * i / SPU_RATE));
    }
    audio_stream_push(handle, pcm, 44100);
    for (vblank = 0; vblank < 50; vblank++) {
        unsigned int n;

        if (vblank >= 10 && vblank < 40) {
            audio_set_channel_volume(AUDIO_MUSIC, 100 - (vblank - 9)); /* down to 70, a step a vblank */
        } else if (vblank == 40) {
            audio_set_channel_volume(AUDIO_MUSIC, 0); /* a click on the bar's start */
        }
        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        spu_render(out, (int)n);
        for (i = 0; i < (int)n; i++) {
            int s = out[i * 2];

            if (have >= 2 && vblank >= 5) {
                int d2 = s - 2 * prev[1] + prev[0];

                d2 = d2 < 0 ? -d2 : d2;
                worst = d2 > worst ? d2 : worst;
                clicks += d2 > CLICK_D2;
            }
            prev[0] = prev[1];
            prev[1] = s;
            have++;
        }
    }
    audio_stream_close(handle);
    audio_set_channel_volume(AUDIO_MUSIC, 100);
    printf("slider steps and a jump to 0: %d clicks, largest second difference %d\n", clicks, worst);
    CHECK(clicks == 0, "%d clicks (largest second difference %d)", clicks, worst);
    CHECK(prev[1] == 0, "not silent after the jump to 0: %d", prev[1]);
}

int main(void) {
    test_cd_clock();
    test_slider_clicks();
    test_channels();
    test_xa();
    test_device();
    test_feed_buffer();
    test_feed_overlap();
    test_menu_load();
    test_menu_sequence();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("all audio tests passed\n");
    return 0;
}
