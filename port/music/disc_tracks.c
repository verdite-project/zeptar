/*
 * Versus mode's music as whole tracks (port/music/disc_tracks.h, docs/VERSUS.md "Rules").
 *
 * Each track is one channel of an XA file: every 8th sector from the channel's number on, 4-bit stereo at 37,800 Hz,
 * 2,016 frames a sector. The sectors are read and decoded (port/movie/xa_adpcm.c) as far as they are asked for.
 *
 * Loops: the three tracks last 30 seconds, a round, and were cut there, in the middle of a bar. Played round whole they
 * would stumble, so each has a loop a whole number of bars long (tempo and bars measured from the sound): track 1 its
 * first 16 bars, track 2 16 bars, track 3 14 bars.
 */
#include <stdlib.h>
#include <string.h>

#include <port/disc.h>
#include <port/host.h>

#include "../movie/xa_adpcm.h"
#include "disc_tracks.h"

#define INTERLEAVE 8
#define SECTOR_FRAMES 2016

static const DiscTrack tracks[] = {
    { "vs1", "\\ST\\VS\\VS_BGM.XA", 0, 0, 1053183 },
    { "vs2", "\\ST\\VS\\VS_BGM.XA", 1, 122094, 1042184 },
    { "vs3", "\\ST\\VS\\VS_BGM.XA", 2, 198563, 1024259 },
};

const DiscTrack *disc_track_versus(int channel) {
    return channel >= 0 && channel < (int)(sizeof tracks / sizeof tracks[0]) ? &tracks[channel] : NULL;
}

struct DiscSound {
    const DiscTrack *track;
    unsigned int first;   /* the track's first sector on the disc */
    unsigned int sectors; /* how many it has (one in 8 of the file's) */
    unsigned int read;    /* decoded so far */
    XaDecoder decoder;
    short *pcm;           /* sectors * SECTOR_FRAMES stereo frames */
};

/* a sector's subheader (file, channel, submode, coding) says it is the track's, in the one format they all have */
static int track_sector(const DiscTrack *t, const unsigned char raw[2340]) {
    return raw[5] == t->channel && (raw[6] & 0x04) != 0 && (raw[7] & 0x15) == 0x01;
}

DiscSound *disc_sound_open(const DiscTrack *track) {
    unsigned char raw[2340];
    unsigned int lba, size, total, at;
    DiscSound *s;

    if (port_disc_find(track->file, &lba, &size) != 0) {
        port_log("[music] %s: no %s on the disc\n", track->name, track->file);
        return NULL;
    }
    total = size / 2048;
    for (at = 0; at < INTERLEAVE && at < total; at++) {
        if (port_disc_read_raw(lba + at, raw) == 0 && track_sector(track, raw)) {
            break;
        }
    }
    if (at == INTERLEAVE || at >= total) {
        port_log("[music] %s: no music in %s (an .iso image has none: use the .bin and .cue)\n", track->name,
            track->file);
        return NULL;
    }
    s = calloc(1, sizeof *s);
    if (s == NULL) {
        return NULL;
    }
    s->track = track;
    s->first = lba + at;
    s->sectors = (total - at + INTERLEAVE - 1) / INTERLEAVE;
    /* (the channels of a file need not end together: the empty sectors at the end are no music) */
    while (s->sectors > 1 && (port_disc_read_raw(s->first + (s->sectors - 1) * INTERLEAVE, raw) != 0 ||
                                 !track_sector(track, raw))) {
        s->sectors--;
    }
    s->pcm = malloc((size_t)s->sectors * SECTOR_FRAMES * 2 * sizeof(short));
    if (s->pcm == NULL) {
        free(s);
        return NULL;
    }
    xa_reset(&s->decoder);
    return s;
}

void disc_sound_close(DiscSound *s) {
    if (s != NULL) {
        free(s->pcm);
        free(s);
    }
}

static unsigned int disc_sound_length(const DiscSound *s) {
    return s->sectors * SECTOR_FRAMES;
}

int disc_sound_read(DiscSound *s, unsigned int at, short *out, int frames) {
    unsigned int length = disc_sound_length(s), end;

    if (frames <= 0 || at >= length) {
        return 0;
    }
    end = length - at < (unsigned int)frames ? length : at + (unsigned int)frames;
    while (s->read * SECTOR_FRAMES < end) {
        short *to = s->pcm + (size_t)s->read * SECTOR_FRAMES * 2;
        short sector[XA_SECTOR_MAX_SAMPLES];
        unsigned char raw[2340];
        int rate, channels, got = 0;

        /* (raw: the header's 4 bytes, the subheader's 8, the data) */
        if (port_disc_read_raw(s->first + s->read * INTERLEAVE, raw) == 0 && track_sector(s->track, raw)) {
            got = xa_decode_sector(&s->decoder, raw + 12, raw[7], sector, &rate, &channels);
        }
        if (got == SECTOR_FRAMES) {
            memcpy(to, sector, SECTOR_FRAMES * 2 * sizeof(short));
        } else {
            memset(to, 0, SECTOR_FRAMES * 2 * sizeof(short)); /* (a sector that is not the track's: silence) */
        }
        s->read++;
    }
    memcpy(out, s->pcm + (size_t)at * 2, (size_t)(end - at) * 2 * sizeof(short));
    return (int)(end - at);
}
