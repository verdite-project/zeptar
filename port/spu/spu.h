/*
 * port/spu: the PS1 SPU, written from psx-spx ("Sound Processing Unit").
 *
 * The SPU is driven at its register level, as the PS1's LIBSPU drives it: port/sdk/snd.c (LIBSND and
 * LIBSPU) writes the same registers at the same moments the retail libraries do, and port/audio
 * renders its output, 44,100 stereo samples a second, one vertical blank's worth at a time.
 *
 * What it models: 512 KiB of sound RAM; 24 voices with ADPCM decoding and its loop flags, the ADSR
 * envelope, the volume sweeps, pitch with pitch modulation, Gaussian interpolation (the hardware's
 * table) and the noise generator; ENDX; the CD audio input (fed by port/audio's streams) with its
 * volume, mix and reverb switches; the reverb unit (psx-spx's algorithm at 22,050 Hz with the
 * half-band resampling filter) in its work area; the capture buffers (CD left/right, voices 1 and
 * 3) at the start of sound RAM; manual and DMA transfers. The IRQ address is stored but raises
 * nothing: Shadow Tower never enables the SPU interrupt.
 *
 * Safe to include from game-side code (no host headers, no `long`).
 */
#ifndef PORT_SPU_H
#define PORT_SPU_H

#if defined(STGTE_NO_HOST_HEADERS) || defined(long)
typedef __INT16_TYPE__ spu_s16;
typedef __UINT16_TYPE__ spu_u16;
typedef __UINT32_TYPE__ spu_u32;
#else
#include <stdint.h>
typedef int16_t spu_s16;
typedef uint16_t spu_u16;
typedef uint32_t spu_u32;
#endif

#define SPU_RAM_SIZE 0x80000
#define SPU_VOICES 24
#define SPU_RATE 44100

/* register offsets from 0x1F801C00 (psx-spx); voice v's registers are at v * 16 */
#define SPU_V_VOLL 0x0
#define SPU_V_VOLR 0x2
#define SPU_V_PITCH 0x4
#define SPU_V_START 0x6
#define SPU_V_ADSR1 0x8
#define SPU_V_ADSR2 0xa
#define SPU_V_ENVX 0xc
#define SPU_V_REPEAT 0xe
#define SPU_MVOLL 0x180
#define SPU_MVOLR 0x182
#define SPU_RVOLL 0x184 /* reverb output volume (vLOUT), LIBSPU's reverb depth */
#define SPU_RVOLR 0x186
#define SPU_KON 0x188 /* and 0x18a */
#define SPU_KOFF 0x18c /* and 0x18e */
#define SPU_PMON 0x190
#define SPU_NON 0x194
#define SPU_EON 0x198
#define SPU_ENDX 0x19c
#define SPU_MBASE 0x1a2
#define SPU_IRQ_ADDR 0x1a4
#define SPU_TRANSFER_ADDR 0x1a6
#define SPU_FIFO 0x1a8
#define SPU_CNT 0x1aa
#define SPU_TRANSFER_CTRL 0x1ac
#define SPU_STAT 0x1ae
#define SPU_CDVOLL 0x1b0
#define SPU_CDVOLR 0x1b2
#define SPU_EXTVOLL 0x1b4
#define SPU_EXTVOLR 0x1b6
#define SPU_CURVOLL 0x1b8 /* the current main volume (read only) */
#define SPU_CURVOLR 0x1ba
#define SPU_REVERB 0x1c0 /* 32 reverb registers, dAPF1 .. vRIN */

/* the power-on state: all registers and sound RAM zero */
void spu_reset(void);
/* a 16-bit register write or read (offset from 0x1F801C00, even). Writing KON or KOFF starts or
 * releases the voices at once; writing the FIFO stores at the transfer address and advances it. */
void spu_write(spu_u32 offset, spu_u16 value);
spu_u16 spu_read(spu_u32 offset);
/* a DMA transfer to or from sound RAM at byte address `addr` (wraps at 512 KiB) */
void spu_dma_write(spu_u32 addr, const void *data, spu_u32 size);
void spu_dma_read(spu_u32 addr, void *data, spu_u32 size);
/* sound RAM itself (tests, debugging) */
unsigned char *spu_ram(void);

/* renders `frames` stereo samples (L, R interleaved) at 44,100 Hz, advancing the SPU */
void spu_render(spu_s16 *out, int frames);

/* the CD audio input, one stereo sample per SPU sample: spu_render calls this source for each
 * sample it renders (port/audio sums its streams there); NULL: silence. `left`/`right` are the input
 * as the SPU takes it (the capture buffers, the reverb); `heard_left`/`heard_right` the same with the
 * player's volume for each stream applied (port/audio's Music and Video sliders): what the output
 * plays of it */
typedef void (*SpuCdSource)(spu_s16 *left, spu_s16 *right, spu_s16 *heard_left, spu_s16 *heard_right);
void spu_set_cd_source(SpuCdSource source);

/* The player's volume for the voices (the Sound Effects slider), in 1/65536 (SPU_GAIN_ONE: as the
 * SPU makes them, the default): scales the voices and the reverb in the output only. The SPU's state
 * (the envelopes the game reads, ENDX, sound RAM with the capture buffers and the reverb work area)
 * is the same at any value, and the value is not part of a save state. */
#define SPU_GAIN_ONE 65536
void spu_set_voice_gain(int gain);
/* A volume change is followed over this many samples (5 ms), a straight line from the old gain to the new: a
 * slider's jump is not a click. spu_gain_follow: one sample's move of `now` towards `target` (port/audio's gains use
 * it too) */
#define SPU_GAIN_RAMP 220
int spu_gain_follow(int now, int target);

/* The voices not heard (a bit each): the player's own footsteps with Mute Footsteps on (port/sdk/snd.c tags a voice
 * at each key-on). A silenced voice runs as ever, in the SPU's state and in the reverb's input (which is sound RAM);
 * only its dry part of the output is left out. Host state, not saved. */
void spu_set_voices_silenced(spu_u32 mask);
spu_u32 spu_voices_silenced(void);
/* What is heard of the reverb while a voice is silenced: a second reverb unit, a copy of the SPU's work area fed
 * only the heard voices, so a silenced voice's echo is not heard either; the SPU's own unit and work area run as
 * ever. Started at the first silenced voice, stopped 2 s after the last (and by a state load, spu_reset, or this:
 * port/platform/menu_sound.c's render on a copy). */
void spu_heard_reverb_stop(void);

/* ---- fast forward: the sounds at their own speed, over one another ----
 *
 * The game runs several times real time, the SPU with it (its state is the game's), and what it renders is too much
 * to play. From spu_overlap_start on, what is heard is made apart, at the rate the device plays: every key-on starts a
 * copy of its voice, which plays at the sound's own speed and pitch. The next key-on of the same voice does not cut
 * it: what the game does to the voice (volumes, key-off, the next key-on) reaches the copy once it has played for as
 * long as the voice had, so a sound lasts as long as it does in normal play and the next ones start over it. A looped
 * sound follows the game at most SPU_OVERLAP_LOOP_LATE samples late. The copies have a reverb unit of their own. The CD
 * input (music, movies) is continuous: it plays at its own speed too, and jumps ahead, cross-faded, when it is
 * SPU_OVERLAP_CD_LATE samples behind the game.
 *
 * Started where the last spu_render ended, it goes on from there without a step. Back at real time, rendering as many
 * samples as the SPU does, it is the SPU's own sound again once the late copies are done (spu_overlap_late). Host
 * state, not saved; a state load and spu_reset stop it. */
#define SPU_OVERLAP_LOOP_LATE SPU_RATE
#define SPU_OVERLAP_CD_LATE (SPU_RATE * 8 / 5)
void spu_overlap_start(void);
void spu_overlap_stop(void);
int spu_overlap_active(void);
/* up to `frames` stereo samples of what is heard, no more than the SPU has rendered since; returns how many. `live`:
 * the game is at real time: the CD input goes on from its newest `frames` */
int spu_overlap_render(spu_s16 *out, int frames, int live);
/* whether a copy is still behind its voice */
int spu_overlap_late(void);
/* 1: the SPU is borrowed (port/platform/menu_sound.c plays on a copy of its state and puts it back): nothing done to
 * it until 0 reaches the copies */
void spu_overlap_hold(int on);

/* a voice's state for traces and tests */
typedef struct {
    int phase; /* 0 off, 1 attack, 2 decay, 3 sustain, 4 release */
    int level; /* the envelope (ENVX) */
    spu_u32 addr; /* the byte address being played */
    spu_u16 repeat; /* the repeat address register (>> 3) */
} SpuVoiceState;
void spu_voice_state(int voice, SpuVoiceState *state);

/* ---- the pieces, exposed for the unit tests (port/spu/tests) ---- */
/* decodes one 16-byte ADPCM block into 28 samples; `hist` holds the two previous samples
 * (hist[0] the newest) and is updated */
void spu_adpcm_decode(const unsigned char *block, spu_s16 *out, int hist[2]);
/* one envelope step at the 7-bit rate (shift << 2 | step) of psx-spx's ADSR description:
 * advances *counter and returns the new level */
int spu_envelope_tick(int level, spu_u32 *counter, int rate, int exponential, int decrease);
/* Gaussian interpolation of four samples (oldest first) at the 8-bit phase `i` */
int spu_gauss_interpolate(int i, int s0, int s1, int s2, int s3);

#endif
