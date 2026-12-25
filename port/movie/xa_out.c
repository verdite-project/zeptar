/*
 * XA audio to the host's audio output (port/audio's audio_stream_*): each XA
 * sector of a real-time read is decoded (xa_adpcm.c) and pushed to a stream of
 * its rate and channel count, which the audio output resamples and mixes with
 * the SPU. The SPU's CD input volume (SsSetSerialVol) is not applied here: on the
 * PS1 it scales the CD audio inside the SPU, which is port/audio's and port/spu's
 * business (docs/FRONTEND_AND_MOVIES.md).
 *
 * Each stream follows a volume slider (audio_stream_set_channel, docs/AUDIO.md "Volume"), by the
 * program that reads the XA: TITLE.EXE's TITLE.XA, OPTXT.EXE's OPTXT.XA and VS.EXE's VS_BGM.XA are
 * music; STR.EXE's and END.EXE's are the movies' sound (the .STR files' interleaved XA); ST.EXE's
 * are the spoken lines (decomp src/game/sound/xa.c, xa_start_stream: the talk screens and shops),
 * which go with the movies' (Video).
 *
 * ST_DUMP_XA=<file> (a development aid) also appends the decoded frames to <file>
 * as raw 16-bit little-endian PCM, stereo at 37,800 Hz (mono doubled; 18,900 Hz
 * sectors doubled in time): headless runs can be checked without playing sound.
 */
#include <stdio.h>
#include <stdlib.h>

#include "../audio/audio.h"
#include "xa_adpcm.h"
#include <port/host.h>
#include <port/mod_title.h>
#include <port/movie.h>
#include <port/savestate.h>
#include <port/versus.h>

static XaDecoder decoder;
static int last_file = -1, last_channel = -1;
static int stream = -1, stream_rate, stream_channels;
static unsigned int played;
static FILE *dump;
static int dump_checked;

/* PSX.EXE's index of the program running (game/st_overlay.c; game/st_programs.c's order) */
extern int port_program_current;
enum { XA_PROGRAM_TITLE = 1, XA_PROGRAM_OPTXT = 2, XA_PROGRAM_VS = 5 };

/* the volume slider the XA of the program running follows */
static int xa_channel(void) {
    int p = port_program_current;

    return p == XA_PROGRAM_TITLE || p == XA_PROGRAM_OPTXT || p == XA_PROGRAM_VS ? AUDIO_MUSIC : AUDIO_VIDEO;
}

/* save states (port/include/port/savestate.h): the decoder and its stream (port/audio keeps what
 * the stream holds); not the ST_DUMP_XA file */
void port_xa_state(PortStateIo *io) {
    PORT_STATE(io, decoder);
    PORT_STATE(io, last_file);
    PORT_STATE(io, last_channel);
    PORT_STATE(io, stream);
    PORT_STATE(io, stream_rate);
    PORT_STATE(io, stream_channels);
    PORT_STATE(io, played);
    if (io->loading && stream >= 0) {
        audio_stream_set_channel(stream, xa_channel());
    }
}

void port_xa_reset(void) {
    xa_reset(&decoder);
    last_file = last_channel = -1;
}

unsigned int port_xa_sectors_played(void) {
    return played;
}

static void dump_frames(const short *pcm, int frames, int rate, int channels) {
    int rep = rate == 18900 ? 2 : 1;
    int i, r;

    if (!dump_checked) {
        const char *path = getenv("ST_DUMP_XA");

        dump_checked = 1;
        if (path != NULL && *path != '\0' && (dump = fopen(path, "wb")) == NULL) {
            port_log("[xa] cannot write %s\n", path);
        }
    }
    if (dump == NULL) {
        return;
    }
    for (i = 0; i < frames; i++) {
        short lr[2];

        lr[0] = pcm[i * channels];
        lr[1] = pcm[i * channels + channels - 1];
        for (r = 0; r < rep; r++) {
            fwrite(lr, sizeof(lr), 1, dump);
        }
    }
    fflush(dump);
}

void port_xa_sector(const unsigned char *raw) {
    static short pcm[XA_SECTOR_MAX_SAMPLES];
    int file = raw[4], channel = raw[5], coding = raw[7];
    int frames, rate, channels;

    /* another file or channel is another stream: its history starts at zero */
    if (file != last_file || channel != last_channel) {
        xa_reset(&decoder);
        last_file = file;
        last_channel = channel;
    }
    frames = xa_decode_sector(&decoder, raw + 12, (unsigned char)coding, pcm, &rate, &channels);
    if (port_program_current == XA_PROGRAM_VS && rate == 37800 && channels == 2) {
        port_versus_music_frames(channel, played, pcm, frames);
    }
    played++;
    if (port_program_current == XA_PROGRAM_TITLE && port_mod_title()->music != NULL) {
        return; /* (a mod's own plays: port_mod_title_music_begin) */
    }
    if (stream < 0 || rate != stream_rate || channels != stream_channels) {
        if (stream >= 0) {
            audio_stream_close(stream);
        }
        stream = audio_stream_open(rate, channels);
        stream_rate = rate;
        stream_channels = channels;
    }
    if (stream >= 0) {
        audio_stream_set_channel(stream, xa_channel());
        audio_stream_push(stream, pcm, frames);
    }
    dump_frames(pcm, frames, rate, channels);
}
