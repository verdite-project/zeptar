/*
 * Versus mode's music (port/music/disc_tracks.c): the disc's VS_BGM.XA, read from the player's own disc as it plays, for
 * rounds longer than it (port/music/versus_music.c).
 */
#ifndef PORT_MUSIC_DISC_TRACKS_H
#define PORT_MUSIC_DISC_TRACKS_H

typedef struct {
    const char *name;                  /* for the log */
    const char *file;                  /* on the disc */
    int channel;                       /* the XA channel, every 8th sector of the file */
    unsigned int loop_start, loop_end; /* frames at 37,800 Hz */
} DiscTrack;

/* round `channel`'s track (0..2), or NULL */
const DiscTrack *disc_track_versus(int channel);

/* a track being read: decoded as far as it was asked for, and kept, so that its loops need no disc */
typedef struct DiscSound DiscSound;
DiscSound *disc_sound_open(const DiscTrack *track);
void disc_sound_close(DiscSound *s);
/* frames from `at` on into out (stereo, 16-bit); how many (0: the end, or the disc cannot be read) */
int disc_sound_read(DiscSound *s, unsigned int at, short *out, int frames);

#endif
