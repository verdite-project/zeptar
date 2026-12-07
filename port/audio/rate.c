/* port/audio: the playback ratio that keeps the device's queue at its target (rate.h) */
#include "rate.h"

#include <stdlib.h>
#include <string.h>

void audio_rate_init(AudioRate *r, int rate) {
    r->rate = rate;
    r->started = 0;
    r->average = 0.0;
}

double audio_rate_update(AudioRate *r, int queued, int frames, int *silence, int *drop) {
    int target = r->rate * AUDIO_RATE_TARGET_MS / 1000;
    double error, ratio;

    *silence = 0;
    *drop = 0;
    if (queued <= 0) {
        /* the start, or the queue ran dry (a hitch longer than the queue): fill it to the target
         * at once, so the device has the whole margin again */
        *silence = target > frames ? target - frames : 0;
        r->started = 1;
        r->average = (double)target;
        return 1.0;
    }
    if (queued > r->rate * AUDIO_RATE_DROP_MS / 1000) {
        *drop = 1; /* far ahead of the device (fast forward): only then is anything dropped */
        r->average = (double)queued;
        return 1.0 + AUDIO_RATE_MAX_ADJUST;
    }
    /* the queue measured at each vblank jitters with the device's own period (it takes its
     * buffer in chunks): average it over about half a second */
    r->average += ((double)queued - r->average) / 32.0;
    error = (r->average - target) / target;
    if (error > 1.0) error = 1.0;
    if (error < -1.0) error = -1.0;
    ratio = 1.0 + AUDIO_RATE_MAX_ADJUST * error;
    return ratio;
}

/* ---- the mix buffer of the hidden loads' sound (rate.h) ---- */

int audio_feed_init(AudioFeed *f, int rate) {
    audio_rate_init(&f->rate, rate);
    f->capacity = (unsigned int)rate * AUDIO_AHEAD_MS / 1000;
    f->play = f->write = f->end = 0;
    f->was_ahead = 0;
    f->dropped = 0;
    f->ring = calloc((size_t)f->capacity * 2, sizeof(short));
    f->topup = malloc(sizeof(short) * 2 * (unsigned int)(rate * AUDIO_RATE_TARGET_MS / 1000));
    if (f->ring == NULL || f->topup == NULL) {
        audio_feed_free(f);
        return -1;
    }
    return 0;
}

void audio_feed_free(AudioFeed *f) {
    free(f->ring);
    free(f->topup);
    f->ring = f->topup = NULL;
    f->capacity = 0;
    f->play = f->write = f->end = 0;
}

void audio_feed_clear(AudioFeed *f) {
    if (f->ring != NULL) {
        memset(f->ring, 0, sizeof(short) * 2 * f->capacity);
    }
    f->write = f->end = f->play;
    f->was_ahead = 0;
}

unsigned int audio_feed_ahead(const AudioFeed *f) {
    return f->end > f->play ? (unsigned int)(f->end - f->play) : 0;
}

static short clamp16(int v) {
    return (short)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

/* the buffer's next frame (zeroed behind it, so the slot is free for the future); `fade`: the loads are over, and
 * the last AUDIO_AHEAD_FADE frames before the end of what they wrote fade out, so a sound still sounding at its
 * load's end (its later part is in the game's own frames after the load) does not stop dead */
static void take(AudioFeed *f, int fade, int *l, int *r) {
    short *p = &f->ring[(f->play % f->capacity) * 2];

    *l = p[0];
    *r = p[1];
    p[0] = p[1] = 0;
    if (fade && f->end > f->play && f->end - f->play < AUDIO_AHEAD_FADE) {
        int left = (int)(f->end - f->play);

        *l = *l * left / AUDIO_AHEAD_FADE;
        *r = *r * left / AUDIO_AHEAD_FADE;
    }
    f->play++;
}

void audio_feed_vblank(AudioFeed *f, int queued, short *buf, int frames, int ahead, AudioFeedOut *out) {
    int target = f->rate.rate * AUDIO_RATE_TARGET_MS / 1000;
    int i, drop;

    out->silence = 0;
    out->set_ratio = 0;
    out->ratio = 1.0;
    if (ahead && f->ring != NULL) {
        int want = target - (queued > 0 ? queued : 0);

        /* a load's first hidden vblank goes to the play position: the load is heard when it starts */
        if (!f->was_ahead || f->write < f->play) {
            f->write = f->play;
        }
        f->was_ahead = 1;
        for (i = 0; i < frames; i++, f->write++) {
            short *p;

            if (f->write - f->play >= f->capacity) {
                f->dropped += (unsigned int)(frames - i);
                break;
            }
            p = &f->ring[(f->write % f->capacity) * 2];
            p[0] = clamp16(p[0] + buf[i * 2]);
            p[1] = clamp16(p[1] + buf[i * 2 + 1]);
        }
        if (f->write > f->end) {
            f->end = f->write;
        }
        /* top the device up to its target (real time passes during the load, a little) */
        if (want > (int)(f->end - f->play)) {
            want = (int)(f->end - f->play);
        }
        for (i = 0; i < want; i++) {
            int l, r;

            take(f, 0, &l, &r);
            f->topup[i * 2] = (short)l;
            f->topup[i * 2 + 1] = (short)r;
        }
        out->frames = f->topup;
        out->count = want > 0 ? want : 0;
        return;
    }
    f->was_ahead = 0;
    /* paced: the vblank's own frames, with the buffer's next ones under them */
    for (i = 0; i < frames && f->end > f->play; i++) {
        int l, r;

        take(f, 1, &l, &r);
        buf[i * 2] = clamp16(buf[i * 2] + l);
        buf[i * 2 + 1] = clamp16(buf[i * 2 + 1] + r);
    }
    if (f->end <= f->play) {
        f->play += (unsigned int)(frames - i); /* (nothing kept: the buffer is all zero) */
        f->end = f->write = f->play;
    }
    out->ratio = audio_rate_update(&f->rate, queued, frames, &out->silence, &drop);
    out->set_ratio = 1;
    out->frames = buf;
    out->count = drop ? 0 : frames;
}
