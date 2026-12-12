/*
 * Unit tests of port/spu against psx-spx and hand-computed vectors: ADPCM decoding (shift, the
 * five filters, clamping), the envelope steps, the Gaussian table, and a voice's life (key on,
 * loop flags, ENDX, release at a loop end without repeat, key off), pitch and interpolation.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spu.h"

static int failures;

#define CHECK(cond, ...)                                     \
    do {                                                     \
        if (!(cond)) {                                       \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);      \
            printf(__VA_ARGS__);                             \
            printf("\n");                                    \
            failures++;                                      \
        }                                                    \
    } while (0)

static void test_adpcm(void) {
    unsigned char block[16];
    int16_t out[28];
    int hist[2] = { 0, 0 };
    int i;

    /* shift 0, filter 0: a nibble n gives (n << 12) as s16 */
    memset(block, 0, sizeof(block));
    block[0] = 0x00;
    block[2] = 0xf1; /* samples 0 = 1, 1 = -1 */
    block[3] = 0x87; /* samples 2 = 7, 3 = -8 */
    spu_adpcm_decode(block, out, hist);
    CHECK(out[0] == 4096 && out[1] == -4096 && out[2] == 28672 && out[3] == -32768,
        "filter 0 shift 0: %d %d %d %d", out[0], out[1], out[2], out[3]);
    CHECK(out[4] == 0 && hist[0] == 0 && hist[1] == 0, "rest zero, history %d %d", hist[0], hist[1]);

    /* shift 12, filter 1 (60/64): s = n + (old * 60 + 32) >> 6 */
    memset(block, 0, sizeof(block));
    block[0] = 0x1c;
    block[2] = 0x07; /* 7, then zeros */
    hist[0] = 1000, hist[1] = 0;
    spu_adpcm_decode(block, out, hist);
    {
        int old = 1000, older = 0, k;

        for (k = 0; k < 28; k++) {
            int n = k == 0 ? 7 : 0;
            int s = n + ((old * 60 + older * 0 + 32) >> 6);

            older = old;
            old = s;
            CHECK(out[k] == s, "filter 1 sample %d: %d, expected %d", k, out[k], s);
        }
    }

    /* filter 2 (115, -52), filter 3 (98, -55), filter 4 (122, -60), shift 4 */
    for (i = 2; i <= 4; i++) {
        static const int pos[5] = { 0, 60, 115, 98, 122 }, neg[5] = { 0, 0, -52, -55, -60 };
        int old = -300, older = 200, k;

        memset(block, 0, sizeof(block));
        block[0] = (unsigned char)(i << 4 | 4);
        for (k = 0; k < 14; k++) {
            block[2 + k] = (unsigned char)(k * 0x37 + 0x15);
        }
        hist[0] = old, hist[1] = older;
        spu_adpcm_decode(block, out, hist);
        for (k = 0; k < 28; k++) {
            int n = (block[2 + k / 2] >> ((k & 1) * 4)) & 15;
            int s = ((int16_t)(n << 12) >> 4) + ((old * pos[i] + older * neg[i] + 32) >> 6);

            s = s < -32768 ? -32768 : s > 32767 ? 32767 : s;
            older = old;
            old = s;
            CHECK(out[k] == s, "filter %d sample %d: %d, expected %d", i, k, out[k], s);
        }
    }

    /* clamping: filter 4 on a large history saturates */
    memset(block, 0, sizeof(block));
    block[0] = 0x40;
    block[2] = 0x07;
    hist[0] = 32000, hist[1] = -32000;
    spu_adpcm_decode(block, out, hist);
    CHECK(out[0] == 32767, "clamp high: %d", out[0]);

    /* shift 13..15 act as 9 (psx-spx) */
    memset(block, 0, sizeof(block));
    block[0] = 0x0d;
    block[2] = 0x01;
    hist[0] = hist[1] = 0;
    spu_adpcm_decode(block, out, hist);
    CHECK(out[0] == 4096 >> 9, "shift 13 acts as 9: %d", out[0]);
}

static void test_envelope(void) {
    uint32_t counter = 0;
    int level, n;

    /* rate 0 increase (shift 0, step +7): +7 << 11 every sample */
    level = spu_envelope_tick(0, &counter, 0, 0, 0);
    CHECK(level == 14336, "attack rate 0: %d", level);

    /* rate 0x7f never moves */
    counter = 0;
    for (n = 0, level = 100; n < 100000; n++) {
        level = spu_envelope_tick(level, &counter, 0x7f, 0, 0);
    }
    CHECK(level == 100, "rate 0x7f: %d", level);

    /* shift 12 (rate 48), step +7: one step of +7 every 2 samples */
    counter = 0;
    for (n = 0, level = 0; n < 20; n++) {
        level = spu_envelope_tick(level, &counter, 48, 0, 0);
    }
    CHECK(level == 70, "rate 48 after 20 samples: %d", level);

    /* exponential increase above 0x6000: four times slower */
    counter = 0;
    for (n = 0, level = 0x6001; n < 32; n++) {
        level = spu_envelope_tick(level, &counter, 48, 1, 0);
    }
    CHECK(level == 0x6001 + 7 * 4, "exponential attack above 0x6000: %#x", level);

    /* exponential decrease: step * level >> 15 (shift 0, step -8: -16384 * level >> 15) */
    counter = 0;
    level = spu_envelope_tick(0x7fff, &counter, 0, 1, 1);
    CHECK(level == 0x7fff + ((-16384 * 0x7fff) >> 15), "exponential decay: %d", level);

    /* linear decrease clamps at 0 */
    counter = 0;
    level = spu_envelope_tick(100, &counter, 0, 0, 1);
    CHECK(level == 0, "decrease clamps at 0: %d", level);
}

static void test_gauss(void) {
    int i;

    /* the four weights of every phase sum to just under 1.0 (psx-spx's table: 0x7f7f..0x8000) */
    for (i = 0; i < 256; i++) {
        int sum = spu_gauss_interpolate(i, 0x7fff, 0x7fff, 0x7fff, 0x7fff);

        CHECK(sum >= 0x7e00 && sum <= 0x7fff, "phase %d: flat input gives %#x", i, sum);
    }
    /* phase 0 weighs the second sample most (it is the one being played) */
    CHECK(spu_gauss_interpolate(0, 0, 0x4000, 0, 0) > spu_gauss_interpolate(0, 0, 0, 0x4000, 0),
        "phase 0 centres on the second sample");
    /* phase 255 is close to the third */
    CHECK(spu_gauss_interpolate(255, 0, 0, 0x4000, 0) > spu_gauss_interpolate(255, 0, 0x4000, 0, 0),
        "phase 255 nears the third sample");
}

/* a sample of `blocks` blocks of a constant positive level, flags on the last */
static void put_sample(uint32_t addr, int blocks, int last_flags, int first_flags) {
    unsigned char block[16];
    int b;

    for (b = 0; b < blocks; b++) {
        memset(block, 0x44, sizeof(block)); /* nibbles 4: 4 << 12 >> shift */
        block[0] = 0x02; /* shift 2, filter 0: 4096 per sample */
        block[1] = (unsigned char)((b == 0 ? first_flags : 0) | (b == blocks - 1 ? last_flags : 0));
        spu_dma_write(addr + (uint32_t)b * 16, block, 16);
    }
}

static void test_voice(void) {
    int16_t out[2 * 2048];
    SpuVoiceState st;
    int i, peak = 0;

    spu_reset();
    spu_write(SPU_CNT, 0xc000);
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    /* voice 0: 4 blocks at 0x2000, loop end without repeat on the last */
    put_sample(0x2000, 4, 1, 4);
    spu_write(0 * 16 + SPU_V_VOLL, 0x3fff);
    spu_write(0 * 16 + SPU_V_VOLR, 0x1000);
    spu_write(0 * 16 + SPU_V_PITCH, 0x1000); /* one sample per sample */
    spu_write(0 * 16 + SPU_V_START, 0x2000 >> 3);
    spu_write(0 * 16 + SPU_V_ADSR1, 0x00ff); /* attack rate 0 (fastest), sustain level max */
    spu_write(0 * 16 + SPU_V_ADSR2, 0x0000); /* sustain rate 0 increase, release rate 0 */
    spu_write(SPU_KON, 1);
    spu_voice_state(0, &st);
    CHECK(st.phase == 1 && st.level == 0, "key on: attack from 0 (phase %d level %d)", st.phase, st.level);
    CHECK(st.repeat == 0x2000 >> 3, "the first block's loop-start flag sets the repeat address: %#x", st.repeat);

    spu_render(out, 100);
    for (i = 0; i < 100; i++) {
        if (out[i * 2] > peak) {
            peak = out[i * 2];
        }
        CHECK(out[i * 2] >= out[i * 2 + 1], "left is louder (sample %d: %d %d)", i, out[i * 2], out[i * 2 + 1]);
    }
    /* 4096 * env(0x7fff) >> 15, * 0x7ffe >> 15, * main 0x7ffe >> 15: about 4093 */
    CHECK(peak > 4000 && peak <= 4096, "peak %d", peak);
    CHECK((spu_read(SPU_ENDX) & 1) == 0, "no ENDX before the end");

    /* 4 blocks = 112 samples: at the end the voice is released at level 0 and ENDX is set */
    spu_render(out, 20);
    CHECK((spu_read(SPU_ENDX) & 1) == 1, "ENDX after the loop end");
    CHECK(spu_read(SPU_V_ENVX) == 0, "envelope 0 after a loop end without repeat: %d", spu_read(SPU_V_ENVX));

    /* looping sample: loop start on block 0, loop end + repeat on block 1 */
    spu_reset();
    spu_write(SPU_CNT, 0xc000);
    put_sample(0x3000, 2, 3, 4);
    spu_write(1 * 16 + SPU_V_VOLL, 0x3fff);
    spu_write(1 * 16 + SPU_V_VOLR, 0x3fff);
    spu_write(1 * 16 + SPU_V_PITCH, 0x4000); /* 4 samples per sample */
    spu_write(1 * 16 + SPU_V_START, 0x3000 >> 3);
    spu_write(1 * 16 + SPU_V_ADSR1, 0x00ff);
    spu_write(1 * 16 + SPU_V_ADSR2, 0x0000);
    spu_write(SPU_KON, 2);
    spu_render(out, 1000);
    spu_voice_state(1, &st);
    CHECK(st.level > 0x7000, "a looping voice keeps sounding: %d", st.level);
    CHECK((spu_read(SPU_ENDX) & 2) == 2, "ENDX is set on each loop end");
    CHECK(st.addr >= 0x3000 && st.addr < 0x3020, "it stays in its loop: %#x", (unsigned)st.addr);
    /* key off: release (rate 0, linear: -8 << 11 a sample) */
    spu_write(SPU_KOFF, 2);
    spu_render(out, 10);
    spu_voice_state(1, &st);
    CHECK(st.phase == 0 && st.level == 0, "key off releases to 0 (phase %d level %d)", st.phase, st.level);
    /* a key on clears ENDX */
    spu_write(SPU_KON, 2);
    CHECK((spu_read(SPU_ENDX) & 2) == 0, "key on clears ENDX");

    /* pitch above 0x3fff is capped at 0x4000: 0x8000 plays like 0x4000 */
    {
        SpuVoiceState a, b;

        spu_reset();
        spu_write(SPU_CNT, 0xc000);
        put_sample(0x3000, 64, 1, 4);
        spu_write(SPU_V_START, 0x3000 >> 3);
        spu_write(SPU_V_ADSR1, 0x00ff);
        spu_write(SPU_V_PITCH, 0x4000);
        spu_write(16 + SPU_V_START, 0x3000 >> 3);
        spu_write(16 + SPU_V_ADSR1, 0x00ff);
        spu_write(16 + SPU_V_PITCH, 0x8000);
        spu_write(SPU_KON, 3);
        spu_render(out, 50);
        spu_voice_state(0, &a);
        spu_voice_state(1, &b);
        CHECK(a.addr == b.addr && a.addr == 0x3000 + 7 * 16 + 0, "pitch cap: %#x %#x", (unsigned)a.addr, (unsigned)b.addr);
    }
}

static int16_t cd_value = 0x2000;
static int cd_heard = SPU_GAIN_ONE; /* the player's volume for the stream (port/audio's cd_source) */
static void cd_source(int16_t *l, int16_t *r, int16_t *heard_l, int16_t *heard_r) {
    *l = cd_value;
    *r = (int16_t)-cd_value;
    *heard_l = (int16_t)(*l * cd_heard / SPU_GAIN_ONE);
    *heard_r = (int16_t)(*r * cd_heard / SPU_GAIN_ONE);
}

static void test_cd_and_mute(void) {
    int16_t out[2 * 64];

    spu_reset();
    spu_set_cd_source(cd_source);
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_CDVOLL, 0x7ffe);
    spu_write(SPU_CDVOLR, 0x7ffe);
    spu_write(SPU_CNT, 0xc000); /* CD audio off */
    spu_render(out, 8);
    CHECK(out[14] == 0, "CD input off: %d", out[14]);
    spu_write(SPU_CNT, 0xc001); /* CD audio on */
    spu_render(out, 8);
    CHECK(out[14] > 0x1f00 && out[15] < -0x1f00, "CD input on: %d %d", out[14], out[15]);
    /* the capture buffer at 0x000 holds the CD's left samples */
    CHECK((int16_t)(spu_ram()[0x10] | spu_ram()[0x11] << 8) == 0x2000, "CD capture");
    spu_write(SPU_CNT, 0x8001); /* muted */
    spu_render(out, 8);
    CHECK(out[14] == 0, "muted: %d", out[14]);
    spu_set_cd_source(NULL);
}

static void test_reverb(void) {
    static int16_t out[2 * 22050];
    int i, tail = 0;

    /* type 4 (studio C) work area at 0xf204 << 3 with psx-spx's register values; one short
     * burst in a voice with reverb on must leave a tail after the voice is silent */
    static const uint16_t preset[32] = { 0x00e3, 0x00a9, 0x6f60, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xa680, 0x5680,
        0x52c0, 0x0dfb, 0x0b58, 0x0d09, 0x0a3c, 0x0bd9, 0x0973, 0x0b59, 0x08da, 0x08d9, 0x05e9, 0x07ec, 0x04b0,
        0x06ef, 0x03d2, 0x05ea, 0x031d, 0x031c, 0x0238, 0x0154, 0x00aa, 0x8000, 0x8000 };

    spu_reset();
    for (i = 0; i < 32; i++) {
        spu_write(SPU_REVERB + i * 2, preset[i]);
    }
    spu_write(SPU_MBASE, 0xf204);
    spu_write(SPU_CNT, 0xc080);
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_RVOLL, 0x4000);
    spu_write(SPU_RVOLR, 0x4000);
    put_sample(0x2000, 8, 1, 4);
    spu_write(SPU_V_VOLL, 0x3fff);
    spu_write(SPU_V_VOLR, 0x3fff);
    spu_write(SPU_V_PITCH, 0x1000);
    spu_write(SPU_V_START, 0x2000 >> 3);
    spu_write(SPU_V_ADSR1, 0x00ff);
    spu_write(SPU_EON, 1);
    spu_write(SPU_KON, 1);
    spu_render(out, 22050);
    for (i = 4000; i < 22050; i++) {
        if (out[i * 2] != 0 || out[i * 2 + 1] != 0) {
            tail++;
        }
    }
    CHECK(tail > 1000, "reverb tail: %d non-zero samples after the voice ended", tail);
    /* reverb output volume 0: nothing of it is heard */
    spu_write(SPU_RVOLL, 0);
    spu_write(SPU_RVOLR, 0);
    spu_render(out, 100);
    CHECK(out[99 * 2] == 0, "reverb volume 0: %d", out[99 * 2]);
}

/* The player's volumes (port/audio's sliders) change only what is heard: a voice with reverb and the CD input,
 * rendered at full volume, at half and at 0, leave the same SPU behind (sound RAM with the capture buffers and the
 * reverb work area, every voice's envelope and position, the registers the game reads). */
static void output_gain_run(int voice_gain, int heard, int16_t *out, int frames, unsigned char *ram,
                            SpuVoiceState *voices, uint16_t *regs) {
    static const uint16_t preset[32] = { 0x00e3, 0x00a9, 0x6f60, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xa680, 0x5680,
        0x52c0, 0x0dfb, 0x0b58, 0x0d09, 0x0a3c, 0x0bd9, 0x0973, 0x0b59, 0x08da, 0x08d9, 0x05e9, 0x07ec, 0x04b0,
        0x06ef, 0x03d2, 0x05ea, 0x031d, 0x031c, 0x0238, 0x0154, 0x00aa, 0x8000, 0x8000 };
    int i;

    spu_reset();
    spu_set_voice_gain(voice_gain);
    cd_heard = heard;
    spu_set_cd_source(cd_source);
    for (i = 0; i < 32; i++) {
        spu_write(SPU_REVERB + i * 2, preset[i]);
    }
    spu_write(SPU_MBASE, 0xf204);
    spu_write(SPU_CNT, 0xc081); /* on, reverb writes, CD audio on */
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_RVOLL, 0x4000);
    spu_write(SPU_RVOLR, 0x4000);
    spu_write(SPU_CDVOLL, 0x4000);
    spu_write(SPU_CDVOLR, 0x4000);
    put_sample(0x2000, 8, 1, 4);
    spu_write(SPU_V_VOLL, 0x3fff);
    spu_write(SPU_V_VOLR, 0x3fff);
    spu_write(SPU_V_PITCH, 0x1000);
    spu_write(SPU_V_START, 0x2000 >> 3);
    spu_write(SPU_V_ADSR1, 0x00ff);
    spu_write(SPU_EON, 1);
    spu_write(SPU_KON, 1);
    spu_render(out, frames);
    memcpy(ram, spu_ram(), SPU_RAM_SIZE);
    for (i = 0; i < SPU_VOICES; i++) {
        spu_voice_state(i, &voices[i]);
    }
    for (i = 0; i < 0x200; i++) {
        regs[i] = spu_read((uint32_t)i * 2);
    }
    spu_set_voice_gain(SPU_GAIN_ONE);
    cd_heard = SPU_GAIN_ONE;
    spu_set_cd_source(NULL);
}

static void test_output_gain(void) {
    enum { FRAMES = 8000 };
    static int16_t out[3][2 * FRAMES];
    static unsigned char ram[3][SPU_RAM_SIZE];
    static SpuVoiceState voices[3][SPU_VOICES];
    static uint16_t regs[3][0x200];
    static const int gains[3] = { SPU_GAIN_ONE, SPU_GAIN_ONE / 2, 0 };
    int k, i, loud = 0, silent = 1, half = 1;

    for (k = 0; k < 3; k++) {
        output_gain_run(gains[k], gains[k], out[k], FRAMES, ram[k], voices[k], regs[k]);
    }
    for (k = 1; k < 3; k++) {
        CHECK(memcmp(ram[k], ram[0], SPU_RAM_SIZE) == 0, "volume %d: sound RAM differs", gains[k]);
        CHECK(memcmp(voices[k], voices[0], sizeof(voices[0])) == 0, "volume %d: a voice differs", gains[k]);
        CHECK(memcmp(regs[k], regs[0], sizeof(regs[0])) == 0, "volume %d: a register differs", gains[k]);
    }
    for (i = 2 * 512; i < 2 * FRAMES; i++) { /* (after the gain's ramp from full, SPU_GAIN_RAMP samples) */
        int full = out[0][i], h = out[1][i];

        loud += full > 0x400 || full < -0x400;
        silent &= out[2][i] == 0;
        half &= h - full / 2 >= -2 && h - full / 2 <= 2;
    }
    CHECK(loud > 1000, "full volume: %d loud samples", loud);
    CHECK(silent, "volume 0: not silent");
    CHECK(half, "half volume: not half the full one");
}

/* Mute Footsteps: a silenced voice plays in the SPU as always (the same sound RAM with the reverb's work area, voices
 * and registers) but is not heard, its echo neither (the heard reverb is fed only the voices heard) */
static void test_silenced_voice(void) {
    enum { FRAMES = 8000 };
    static int16_t out[2][2 * FRAMES];
    static unsigned char ram[2][SPU_RAM_SIZE];
    static SpuVoiceState voices[2][SPU_VOICES];
    static uint16_t regs[2][0x200];
    int k, i, loud = 0, silent = 1;

    for (k = 0; k < 2; k++) {
        spu_set_voices_silenced(k ? 1u : 0u);
        output_gain_run(SPU_GAIN_ONE, 0, out[k], FRAMES, ram[k], voices[k], regs[k]);
        spu_set_voices_silenced(0);
    }
    CHECK(memcmp(ram[1], ram[0], SPU_RAM_SIZE) == 0, "silenced: sound RAM differs");
    CHECK(memcmp(voices[1], voices[0], sizeof(voices[0])) == 0, "silenced: a voice differs");
    CHECK(memcmp(regs[1], regs[0], sizeof(regs[0])) == 0, "silenced: a register differs");
    for (i = 0; i < 2 * FRAMES; i++) {
        loud += out[0][i] > 0x400 || out[0][i] < -0x400;
        silent &= out[1][i] == 0;
    }
    CHECK(loud > 200, "heard: %d loud samples", loud);
    CHECK(silent, "silenced: not silent");
    spu_heard_reverb_stop();
}

/* a slider's jump is followed in a straight line over SPU_GAIN_RAMP samples */
static void test_gain_ramp(void) {
    int g = SPU_GAIN_ONE, n = 0, biggest = 0;

    while (g != 0 && n < 10000) {
        int next = spu_gain_follow(g, 0);

        biggest = g - next > biggest ? g - next : biggest;
        g = next;
        n++;
    }
    CHECK(n >= SPU_GAIN_RAMP - 2 && n <= SPU_GAIN_RAMP, "full to 0 in %d samples", n);
    CHECK(biggest <= SPU_GAIN_ONE / SPU_GAIN_RAMP + 1, "a step of %d", biggest);
    CHECK(spu_gain_follow(1000, 1000) == 1000 && spu_gain_follow(1000, 1100) == 1100, "near the target");
}

/* ---- fast forward: the sounds over one another ---- */

/* a tone (a square wave, 28 samples a period) of `blocks` blocks at `addr`, ended as the discs' samples are: by a block
 * of silence that loops on itself */
static void put_one_shot(uint32_t addr, int blocks) {
    unsigned char *ram = spu_ram() + addr;
    int b;

    memset(ram, 0, (size_t)(blocks + 1) * 16);
    for (b = 0; b < blocks; b++) {
        ram[b * 16] = 0x02; /* shift 2, filter 0 */
        memset(ram + b * 16 + 2, 0x77, 7);
        memset(ram + b * 16 + 9, 0x99, 7);
    }
    ram[blocks * 16 + 1] = 7;
}

static void overlap_setup(uint16_t vol) {
    spu_reset();
    spu_set_voices_silenced(0);
    spu_set_cd_source(NULL);
    spu_write(SPU_CNT, 0xc000);
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_V_VOLL, vol);
    spu_write(SPU_V_VOLR, vol);
    spu_write(SPU_V_PITCH, 0x1000);
    spu_write(SPU_V_START, 0x2000 >> 3);
    spu_write(SPU_V_ADSR1, 0x00ff);
    spu_write(SPU_V_ADSR2, 0);
}

/* the copies at real time are the SPU's own sound: started in the middle of a note with reverb and the CD input, through
 * a volume change, a key-off and a key-on; and the SPU's state is the same with them as without */
static void test_overlap_same(void) {
    enum { FRAMES = 7370 };
    static int16_t out[2 * FRAMES], plain[2 * FRAMES], copy[2 * FRAMES];
    static unsigned char ram[2][SPU_RAM_SIZE];
    static SpuVoiceState voices[2][SPU_VOICES];
    static uint16_t regs[0x200];
    int k, v, i, got = 0, worst = 0;

    for (k = 0; k < 2; k++) {
        output_gain_run(SPU_GAIN_ONE, SPU_GAIN_ONE, out, 3000, ram[k], voices[k], regs);
        spu_set_cd_source(cd_source);
        cd_heard = SPU_GAIN_ONE;
        if (k) {
            spu_overlap_start();
        }
        for (v = 0; v < 10; v++) {
            if (v == 3) spu_write(SPU_V_VOLL, 0x1000);
            if (v == 5) spu_write(SPU_KOFF, 1);
            if (v == 7) spu_write(SPU_KON, 1);
            spu_render(plain + v * 737 * 2, 737);
            if (k) {
                got += spu_overlap_render(copy + v * 737 * 2, 737, 1);
            }
        }
        memcpy(ram[k], spu_ram(), SPU_RAM_SIZE);
        for (i = 0; i < SPU_VOICES; i++) {
            spu_voice_state(i, &voices[k][i]);
        }
        spu_set_cd_source(NULL);
    }
    CHECK(got == FRAMES, "%d frames", got);
    for (i = 0; i < 2 * FRAMES; i++) {
        int d = abs(copy[i] - plain[i]);

        worst = d > worst ? d : worst;
    }
    CHECK(worst <= 2, "the copies differ from the SPU's sound by %d", worst);
    CHECK(!spu_overlap_late(), "late at real time");
    CHECK(memcmp(ram[0], ram[1], SPU_RAM_SIZE) == 0 && memcmp(voices[0], voices[1], sizeof voices[0]) == 0,
        "the copies changed the SPU");
    spu_overlap_stop();
}

/* a footstep keyed on the same voice every 20 vblanks at `speed`: where it is heard, its pitch and how many at once */
static void test_overlap_steps(void) {
    enum { BLOCKS = 500, LENGTH = BLOCKS * 28, SPEED = 5, VBLANKS = 200, SPAN = 737 * VBLANKS };
    static int16_t out[2 * 737], heard_out[2 * SPAN];
    int v, i, n = 0, first = -1, last = 0, crossings = 0, peak = 0, steps;

    /* one, then keyed off and on again silent by the game long before it has played out */
    overlap_setup(0x1000);
    put_one_shot(0x2000, BLOCKS);
    put_one_shot(0x8000, 1);
    spu_overlap_start();
    for (v = 0; v < VBLANKS; v++) {
        if (v == 0) spu_write(SPU_KON, 1);
        if (v == 25) {
            spu_write(SPU_V_START, 0x8000 >> 3);
            spu_write(SPU_V_VOLL, 0);
            spu_write(SPU_KON, 1);
        }
        spu_render(out, 737);
        n += spu_overlap_render(heard_out + n * 2, 147, 0);
    }
    for (i = 1; i < n; i++) {
        if (heard_out[i * 2] > 200 || heard_out[i * 2] < -200) {
            first = first < 0 ? i : first;
            last = i;
        }
        crossings += heard_out[i * 2 - 2] < 0 && heard_out[i * 2] >= 0;
    }
    CHECK(first >= 0 && first < 50 && last > LENGTH - 60 && last < LENGTH + 60, "one step heard from %d to %d of %d",
        first, last, LENGTH);
    CHECK(crossings >= BLOCKS - 2 && crossings <= BLOCKS + 2, "%d periods of %d: not its own pitch", crossings, BLOCKS);
    CHECK(!spu_overlap_late(), "late after it has played out");
    for (i = first; i < LENGTH; i++) {
        int a = abs(heard_out[i * 2]);
        peak = a > peak ? a : peak;
    }

    /* four of them, one every 20 vblanks of the game (4 real ones): each starts over the ones before */
    overlap_setup(0x1000);
    put_one_shot(0x2000, BLOCKS);
    spu_overlap_start();
    for (v = n = 0; v < VBLANKS; v++) {
        if (v % 20 == 0 && v < 80) spu_write(SPU_KON, 1);
        spu_render(out, 737);
        n += spu_overlap_render(heard_out + n * 2, 147, 0);
    }
    for (steps = 0, i = 0; i < n; i++) {
        int a = abs(heard_out[i * 2]);
        steps = a > steps ? a : steps;
        last = a > 200 ? i : last;
    }
    CHECK(steps > peak * 2, "four steps: at most %d, one is %d: not over one another", steps, peak);
    CHECK(last > 3 * 20 * 147 + LENGTH - 60, "the last step ends at %d", last);
    spu_overlap_stop();

    /* a loop stops soon after the game stops it, however long it had played */
    overlap_setup(0x1000);
    put_sample(0x2000, 8, 3, 4);
    spu_overlap_start();
    for (v = n = 0; v < 600; v++) {
        if (v == 0) spu_write(SPU_KON, 1);
        if (v == 200) spu_write(SPU_KOFF, 1);
        spu_render(out, 737);
        n = spu_overlap_render(heard_out, 147, 0);
        if (v == 199) {
            CHECK(abs(heard_out[0]) > 200, "the loop is not heard: %d", heard_out[0]);
        }
    }
    for (i = peak = 0; i < n; i++) {
        peak |= heard_out[i * 2];
    }
    CHECK(peak == 0 && !spu_overlap_late(), "the loop plays on");

    /* other sounds loaded over one that is playing: silent, without a cut */
    overlap_setup(0x1000);
    put_one_shot(0x2000, BLOCKS);
    spu_overlap_start();
    spu_write(SPU_KON, 1);
    for (v = 0; v < 8; v++) {
        static const unsigned char other[BLOCKS * 16];

        if (v == 4) spu_dma_write(0x2000, other, sizeof other);
        spu_render(out, 737);
        n = spu_overlap_render(heard_out, 147, 0);
    }
    CHECK(abs(heard_out[(n - 1) * 2]) < 200, "sound RAM replaced: still %d", heard_out[(n - 1) * 2]);
    spu_overlap_stop();
    spu_reset();
}

int main(void) {
    test_adpcm();
    test_envelope();
    test_gauss();
    test_voice();
    test_cd_and_mute();
    test_reverb();
    test_output_gain();
    test_gain_ramp();
    test_silenced_voice();
    test_overlap_same();
    test_overlap_steps();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("st_spu_test: all passed\n");
    return 0;
}
