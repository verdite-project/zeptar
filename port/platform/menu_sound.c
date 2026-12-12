/*
 * The player menu's sounds (port/include/port/menu_sounds.h): the game's tone played on a copy of the sound state.
 *
 * Save the sound library's state (port/sdk/snd.c) and the SPU's (port/spu) into memory, silence every voice, the
 * reverb and the CD input, key the tone on, render it until its voice ends (at most MAX_SAMPLES), then load the
 * two states back: the game's voices, its sound RAM and its pending key-ons are as they were, sample for sample.
 * Where the game has no sounds loaded (the front end, ST.EXE before its first area) the copy is started afresh and
 * the disc's common bank opened on it first (the tone from the disc's sound table): the same load puts all back.
 * Main thread, between vblanks.
 */
#include <stdlib.h>
#include <string.h>

#include <port/disc.h>
#include <port/host.h>
#include <port/menu_sounds.h>
#include <port/savestate.h>

#include "../spu/spu.h"

extern int port_program_current; /* game/st_overlay.c: the running program */

#define MAX_SAMPLES (SPU_RATE * 3 / 2) /* the longest a menu sound may ring: 1.5 s */
#define FADE_SAMPLES 441               /* 10 ms faded out at the end, so a cut ring does not click */
#define CHUNK 735                      /* rendered a vblank's worth at a time, to stop when the voice ends */

/* ---- the states in memory ---- */
typedef struct {
    PortStateIo io;
    unsigned char *data; /* NULL: only counting */
    size_t at;
} MemoryIo;

static void memory_bytes(PortStateIo *io, void *data, port_state_size size) {
    MemoryIo *m = (MemoryIo *)io;

    if (m->data != NULL) {
        if (io->loading) {
            memcpy(data, m->data + m->at, size);
        } else {
            memcpy(m->data + m->at, data, size);
        }
    }
    m->at += size;
}

static void sound_states(PortStateIo *io) {
    port_snd_state(io);
    port_spu_state(io);
}

/* the sound states copied into a new block (free it), or NULL */
static unsigned char *save_sound(void) {
    MemoryIo m = { { memory_bytes, 0 }, NULL, 0 };

    sound_states(&m.io); /* (the size first) */
    m.data = malloc(m.at);
    if (m.data == NULL) {
        return NULL;
    }
    m.at = 0;
    sound_states(&m.io);
    return m.data;
}

static void load_sound(unsigned char *saved) {
    MemoryIo m = { { memory_bytes, 1 }, saved, 0 };

    sound_states(&m.io);
}

/* ---- the sound ---- */
static const char *const sound_names[] = { "move", "confirm", "back", "refused" };

/* the tone keyed on alone and rendered into frames (MAX_SAMPLES stereo); how many, or -1 */
static int render_alone(const PortMenuTone *tone, short *frames) {
    spu_u32 silenced = spu_voices_silenced(); /* (Mute Footsteps' voices: the menu's voice is heard, whichever) */
    int v, others, n = 0;

    spu_set_voices_silenced(0);
    spu_heard_reverb_stop(); /* (and the reverb's own: its sound reverbs off, RVOL 0; started again after) */
    for (others = 0; others < SPU_VOICES; others++) {
        spu_write((spu_u32)others * 16 + SPU_V_VOLL, 0);
        spu_write((spu_u32)others * 16 + SPU_V_VOLR, 0);
    }
    v = port_snd_key_on_flushed(tone->vab, tone->prog, tone->tone, tone->note, tone->volume, tone->volume);
    if (v < 0) {
        spu_set_voices_silenced(silenced);
        return -1;
    }
    for (others = 0; others < SPU_VOICES; others++) {
        if (others != v) { /* (the flush wrote the game's own voices' volumes: silent again) */
            spu_write((spu_u32)others * 16 + SPU_V_VOLL, 0);
            spu_write((spu_u32)others * 16 + SPU_V_VOLR, 0);
        }
    }
    spu_write(SPU_RVOLL, 0);
    spu_write(SPU_RVOLR, 0);
    spu_set_cd_source(NULL); /* (the streams' sound is the game's: not taken) */
    while (n < MAX_SAMPLES) {
        SpuVoiceState state;
        int chunk = MAX_SAMPLES - n < CHUNK ? MAX_SAMPLES - n : CHUNK;

        spu_render((spu_s16 *)frames + n * 2, chunk);
        n += chunk;
        spu_voice_state(v, &state);
        if (state.phase == 0) {
            break;
        }
    }
    spu_set_voices_silenced(silenced);
    return n;
}

/* ---- the disc's: where the game has not loaded its sounds (port/include/port/menu_sounds.h) ---- */
#define ST_EXE 3              /* port_program_current's ST.EXE (game/st_programs.c) */
#define TABLES_MEMBER 480     /* area_load's cd_read_member(ARCHIVE_FDAT, 480): blocks of a u32 size and the bytes */
#define SOUND_TABLE_BLOCK 5   /* its sixth: sound_state.sounds, 10-byte entries */
#define BANK_HEADER_MEMBER 482 /* sound_bank_load(ARCHIVE_FDAT, 482, 0): the common bank's header */
#define BANK_BODY_MEMBER 483  /* and its body, the sectors after it (sound_bank_transfer_body) */
#define BANK_SPU 0x1000       /* slot 0's SPU address (sound_bank_load) */
#define FIRST_SFX_VOLUME 63   /* player_init's game_settings.sfx_volume */

static const int disc_sound_ids[] = { 11, 12, 13, 14 }; /* SOUND_CURSOR, _CONFIRM, _CANCEL, _REFUSE */

static struct {
    int state; /* 0 not read yet, 1 read, -1 not there */
    short entry[4][4]; /* each sound's slot, program, tone, note */
    unsigned char *header, *work, *body;
    unsigned int header_size;
} disc_bank;

static unsigned int le16(const unsigned char *p) {
    return p[0] | (unsigned int)p[1] << 8;
}

/* FDAT.T's member (a new block: free it) and its size in bytes (whole sectors), or NULL */
static unsigned char *read_member(unsigned int member, unsigned int *size) {
    unsigned char raw[2340], *data;
    unsigned int lba, file_size, first, end, i;

    if (port_disc_find("\\ST\\COM\\FDAT.T", &lba, &file_size) != 0 || port_disc_read_raw(lba, raw) != 0 ||
        member >= le16(raw + 12) || 2 + (member + 2) * 2 > 2048) {
        return NULL;
    }
    first = le16(raw + 12 + 2 + member * 2);
    end = le16(raw + 12 + 2 + (member + 1) * 2);
    if (end <= first || end - first > 64) { /* (the members read here are 2 to 46 sectors) */
        return NULL;
    }
    data = malloc((size_t)(end - first) * 2048);
    if (data == NULL) {
        return NULL;
    }
    for (i = 0; i < end - first; i++) {
        if (port_disc_read_raw(lba + first + i, raw) != 0) {
            free(data);
            return NULL;
        }
        memcpy(data + (size_t)i * 2048, raw + 12, 2048);
    }
    *size = (end - first) * 2048;
    return data;
}

static int read_disc_bank(void) {
    unsigned char *tables;
    unsigned int size, at = 0, body_size, block, i, k;

    if (disc_bank.state != 0) {
        return disc_bank.state;
    }
    disc_bank.state = -1;
    tables = read_member(TABLES_MEMBER, &size);
    if (tables == NULL) {
        port_log("[menu] no sound table on the disc: no menu sounds outside play\n");
        return -1;
    }
    for (block = 0; block < SOUND_TABLE_BLOCK && at + 4 <= size; block++) {
        at += 4 + (le16(tables + at) | le16(tables + at + 2) << 16);
    }
    for (i = 0; i < 4; i++) {
        unsigned int e = at + 4 + (unsigned int)disc_sound_ids[i] * 10;

        if (e + 8 > size) {
            free(tables);
            port_log("[menu] the disc's sound table is short: no menu sounds outside play\n");
            return -1;
        }
        for (k = 0; k < 4; k++) {
            disc_bank.entry[i][k] = (short)le16(tables + e + k * 2);
        }
    }
    free(tables);
    disc_bank.header = read_member(BANK_HEADER_MEMBER, &disc_bank.header_size);
    disc_bank.body = read_member(BANK_BODY_MEMBER, &body_size);
    disc_bank.work = malloc(disc_bank.header_size > 0 ? disc_bank.header_size : 1);
    if (disc_bank.header == NULL || disc_bank.body == NULL || disc_bank.work == NULL ||
        memcmp(disc_bank.header, "pBAV", 4) != 0) {
        port_log("[menu] no common sound bank on the disc: no menu sounds outside play\n");
        return -1;
    }
    disc_bank.state = 1;
    return 1;
}

/* the tone from the disc's table, its bank opened on the copy (after save_sound); 0, or -1 */
static int open_disc_tone(PortMenuSound sound, PortMenuTone *tone) {
    short vab;

    if (read_disc_bank() != 1 || disc_bank.entry[sound][0] != 0) { /* (slot 0, the common bank: all four) */
        return -1;
    }
    memcpy(disc_bank.work, disc_bank.header, disc_bank.header_size); /* (the open writes into its header) */
    vab = port_snd_open_bank_alone(disc_bank.work, disc_bank.body, BANK_SPU);
    if (vab < 0) {
        return -1;
    }
    tone->vab = vab;
    tone->prog = disc_bank.entry[sound][1];
    tone->tone = disc_bank.entry[sound][2];
    tone->note = (short)(disc_bank.entry[sound][3] < 0 ? 0 : disc_bank.entry[sound][3] > 127 ? 127
                                                                                            : disc_bank.entry[sound][3]);
    tone->volume = (short)(128 * FIRST_SFX_VOLUME >> 7);
    return 0;
}

int port_menu_sound(PortMenuSound sound) {
    PortMenuTone tone;
    unsigned char *saved;
    short *frames;
    int count, peak = 0, i, from_disc;

    if ((unsigned int)sound >= sizeof sound_names / sizeof sound_names[0]) {
        return 0;
    }
    /* (outside ST.EXE its sound state is not the one playing: the front end's own, or none) */
    i = port_program_current == ST_EXE ? st_menu_sound_tone(sound, &tone) : -2;
    if (i == -1) {
        return 0;
    }
    from_disc = i == -2;
    frames = malloc(sizeof(short) * 2 * MAX_SAMPLES);
    saved = save_sound();
    if (frames == NULL || saved == NULL) {
        port_log("[menu] no memory for the menu sound\n");
        free(frames);
        free(saved);
        return 0;
    }
    spu_overlap_hold(1); /* (fast forward's copies of the game's sounds play on) */
    count = from_disc && open_disc_tone(sound, &tone) != 0 ? -1 : render_alone(&tone, frames);
    load_sound(saved);
    spu_overlap_hold(0);
    free(saved);
    count = count > 0 ? menu_sound_finish(frames, count, FADE_SAMPLES) : 0;
    for (i = 0; i < count * 2; i++) {
        int s = frames[i] < 0 ? -frames[i] : frames[i];
        peak = s > peak ? s : peak;
    }
    port_log("[menu] sound %s%s: %d samples, peak %d\n", sound_names[sound], from_disc ? " (the disc's bank)" : "",
             count, peak);
    if (count > 0) {
        audio_play_menu_sound(frames, count);
    }
    free(frames);
    return count;
}
