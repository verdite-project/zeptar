/*
 * The player menu's sounds (port/include/port/menu_sounds.h): the game's tone played on a copy of the sound state.
 *
 * Save the sound library's state (port/sdk/snd.c) and the SPU's (port/spu) into memory, silence every voice, the
 * reverb and the CD input, key the tone on, render it until its voice ends (at most MAX_SAMPLES), then load the
 * two states back: the game's voices, its sound RAM and its pending key-ons are as they were, sample for sample.
 * Main thread, between vblanks.
 */
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/menu_sounds.h>
#include <port/savestate.h>

#include "../spu/spu.h"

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

int port_menu_sound(PortMenuSound sound) {
    PortMenuTone tone;
    unsigned char *saved;
    short *frames;
    int count, peak = 0, i;

    if (st_menu_sound_tone(sound, &tone) != 0) {
        return 0;
    }
    frames = malloc(sizeof(short) * 2 * MAX_SAMPLES);
    saved = save_sound();
    if (frames == NULL || saved == NULL) {
        port_log("[menu] no memory for the menu sound\n");
        free(frames);
        free(saved);
        return 0;
    }
    count = render_alone(&tone, frames);
    load_sound(saved);
    free(saved);
    count = count > 0 ? menu_sound_finish(frames, count, FADE_SAMPLES) : 0;
    for (i = 0; i < count * 2; i++) {
        int s = frames[i] < 0 ? -frames[i] : frames[i];
        peak = s > peak ? s : peak;
    }
    port_log("[menu] sound %s: %d samples, peak %d\n", sound_names[sound], count, peak);
    if (count > 0) {
        audio_play_menu_sound(frames, count);
    }
    free(frames);
    return count;
}
