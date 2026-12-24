/*
 * Versus mode's music in rounds longer than it (docs/VERSUS.md "Rules"). VS_BGM.XA's tracks last 30 seconds, the PS1's
 * round, and stop there in the middle of a bar. In a longer round (port_versus_music, told by the game's side at every
 * vblank) the track loops where disc_tracks.c has its loop, a whole number of bars, its join crossfaded.
 *
 * The drive stays the clock: it goes round the file's sound (port_versus_music_wrap), so an XA sector of the round's
 * channel comes 18.75 times a second for as long as the round lasts, and each is given the frames the loop has at that
 * time (port_versus_music_frames). The time is the count of sectors played since the music began, so a pause and a save
 * state keep the place. Up to the loop's end they are the sector's own frames.
 */
#include <string.h>

#include <port/disc.h>
#include <port/host.h>
#include <port/versus.h>

#include "disc_tracks.h"

#define PROGRAM_VS 5              /* port_program_current: VS.EXE (game/st_programs.c) */
#define SOUND_SECTORS 4496u       /* a whole number of rounds of 8 channels, before the first channel's end */
#define SECTOR_FRAMES 2016
#define JOIN_FRAMES 1512u         /* the loop's crossfade (40 ms) */

extern int port_program_current; /* game/st_overlay.c */

static int looping;
static unsigned int first; /* the count of sectors played when the round's music began */

static const DiscTrack *track;
static DiscSound *sound;

void port_versus_music(int loop, unsigned int began) {
    looping = loop;
    first = began;
}

unsigned int port_versus_music_wrap(unsigned int lba) {
    static unsigned int start, size;
    static int found;

    if (!looping || port_program_current != PROGRAM_VS) {
        return lba;
    }
    if (found == 0) {
        found = port_disc_find("\\ST\\VS\\VS_BGM.XA", &start, &size) == 0 && size / 2048 >= SOUND_SECTORS ? 1 : -1;
    }
    return found > 0 && lba == start + SOUND_SECTORS ? start : lba;
}

static int track_of(int channel) {
    const DiscTrack *t = disc_track_versus(channel);

    if (t == NULL) {
        return 0;
    }
    if (t != track) {
        disc_sound_close(sound);
        sound = disc_sound_open(t);
        track = t;
    }
    return sound != NULL;
}

void port_versus_music_frames(int channel, unsigned int played, short *pcm, int frames) {
    static short tail[JOIN_FRAMES * 2];
    unsigned int at, length;
    int done = 0;

    if (!looping || played < first || !track_of(channel)) {
        return;
    }
    at = (played - first) * SECTOR_FRAMES;
    length = track->loop_end - track->loop_start;
    if (at + (unsigned int)frames <= track->loop_end) {
        return; /* (the sector's own) */
    }
    while (done < frames) {
        unsigned int t = at + (unsigned int)done, from = t, left = track->loop_end - t, into;
        int n, i;

        if (t >= track->loop_end) {
            into = (t - track->loop_end) % length;
            from = track->loop_start + into;
            left = length - into;
        } else {
            into = JOIN_FRAMES;
        }
        n = left < (unsigned int)(frames - done) ? (int)left : frames - done;
        n = disc_sound_read(sound, from, pcm + done * 2, n);
        if (n <= 0) {
            memset(pcm + done * 2, 0, (size_t)(frames - done) * 2 * sizeof *pcm);
            return;
        }
        if (into < JOIN_FRAMES) {
            /* what the track has past the loop's end fades out as the loop's start fades in */
            int m = n < (int)(JOIN_FRAMES - into) ? n : (int)(JOIN_FRAMES - into);
            int have = disc_sound_read(sound, track->loop_end + into, tail, m);

            for (i = 0; i < have * 2; i++) {
                float k = (float)(into + (unsigned int)i / 2) / JOIN_FRAMES;

                pcm[done * 2 + i] = (short)((float)pcm[done * 2 + i] * k + (float)tail[i] * (1.0f - k));
            }
        }
        done += n;
    }
}
