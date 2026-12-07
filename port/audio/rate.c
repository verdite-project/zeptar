/* port/audio: the playback ratio that keeps the device's queue at its target (rate.h) */
#include "rate.h"

#include <stdlib.h>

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

/* ---- the ahead buffer (rate.h) ---- */

int audio_feed_init(AudioFeed *f, int rate) {
    audio_rate_init(&f->rate, rate);
    f->capacity = (unsigned int)rate * AUDIO_AHEAD_MS / 1000;
    f->head = f->count = f->dropped = 0;
    f->ring = malloc(sizeof(short) * 2 * f->capacity);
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
    f->capacity = f->head = f->count = 0;
}

void audio_feed_clear(AudioFeed *f) {
    f->head = f->count = 0;
}

unsigned int audio_feed_ahead(const AudioFeed *f) {
    return f->count;
}

static short clamp16(int v) {
    return (short)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

void audio_feed_vblank(AudioFeed *f, int queued, short *buf, int frames, int ahead, AudioFeedOut *out) {
    int target = f->rate.rate * AUDIO_RATE_TARGET_MS / 1000;
    int i, drop;

    out->silence = 0;
    out->set_ratio = 0;
    out->ratio = 1.0;
    if (ahead && f->ring != NULL) {
        int want = target - (queued > 0 ? queued : 0);

        /* keep the vblank's frames, then top the device up to its target from the oldest kept */
        for (i = 0; i < frames; i++) {
            unsigned int at;

            if (f->count == f->capacity) {
                f->dropped += (unsigned int)(frames - i);
                break;
            }
            at = (f->head + f->count) % f->capacity * 2;
            f->ring[at] = buf[i * 2];
            f->ring[at + 1] = buf[i * 2 + 1];
            f->count++;
        }
        if (want > (int)f->count) {
            want = (int)f->count;
        }
        for (i = 0; i < want; i++) {
            f->topup[i * 2] = f->ring[f->head * 2];
            f->topup[i * 2 + 1] = f->ring[f->head * 2 + 1];
            f->head = (f->head + 1) % f->capacity;
            f->count--;
        }
        out->frames = f->topup;
        out->count = want > 0 ? want : 0;
        return;
    }
    /* paced again: the kept frames play out under the new ones; their last AUDIO_AHEAD_FADE frames fade out, so
     * a sound still sounding at the load's end (its later part is already in the new frames) does not stop dead */
    for (i = 0; i < frames && f->count > 0; i++) {
        int l = f->ring[f->head * 2], r = f->ring[f->head * 2 + 1];

        if (f->count < AUDIO_AHEAD_FADE) {
            l = l * (int)f->count / AUDIO_AHEAD_FADE;
            r = r * (int)f->count / AUDIO_AHEAD_FADE;
        }
        buf[i * 2] = clamp16(buf[i * 2] + l);
        buf[i * 2 + 1] = clamp16(buf[i * 2 + 1] + r);
        f->head = (f->head + 1) % f->capacity;
        f->count--;
    }
    out->ratio = audio_rate_update(&f->rate, queued, frames, &out->silence, &drop);
    out->set_ratio = 1;
    out->frames = buf;
    out->count = drop ? 0 : frames;
}
