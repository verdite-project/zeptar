/*
 * The PS1 SPU from psx-spx (spu.h). One call of spu_render advances the whole unit sample by
 * sample at 44,100 Hz, in the order psx-spx gives: for each voice the pitch counter, the ADPCM
 * block and its flags, the Gaussian interpolation (or the noise level), the envelope, the voice
 * volumes; then the CD input, the reverb (at half rate, through the half-band filter), the main
 * volume and the capture buffers.
 */
#include "spu.h"
#include <port/savestate.h>

#include <string.h>

#include "spu_gauss.h"

#define ENV_OFF 0
#define ENV_ATTACK 1
#define ENV_DECAY 2
#define ENV_SUSTAIN 3
#define ENV_RELEASE 4

typedef struct {
    /* registers */
    uint16_t voll, volr, pitch, start, adsr1, adsr2, repeat;
    /* the volume sweeps: the current level of each side (fixed volumes are copied here) */
    int vol_level[2];
    uint32_t vol_counter[2];
    /* playback */
    uint32_t addr; /* byte address of the current ADPCM block */
    uint32_t counter; /* bits 12+: sample in the block, bits 4..11: interpolation phase */
    int16_t buf[3 + 28]; /* the three last samples of the previous block, then this block's 28 */
    int hist[2]; /* the decoder's two previous samples */
    uint8_t flags; /* the current block's loop flags */
    /* envelope */
    int phase, level;
    uint32_t env_counter;
    int out; /* the last sample after the envelope (pitch modulation of the next voice) */
} Voice;

static struct {
    uint8_t ram[SPU_RAM_SIZE];
    uint16_t regs[0x200]; /* every register as last written (reads of most return this) */
    Voice voice[SPU_VOICES];
    uint32_t endx;
    int mvol_level[2];
    uint32_t mvol_counter[2];
    uint32_t transfer_addr; /* bytes */
    /* noise */
    int noise_timer;
    uint16_t noise_level;
    /* reverb */
    uint32_t rev_addr; /* bytes, current position in the work area */
    int16_t rev_in[2][64]; /* 44.1 kHz input history (ring), per side */
    int16_t rev_out[2][64]; /* 44.1 kHz zero-stuffed output history (ring) */
    int rev_pos; /* ring position */
    int rev_phase; /* 0/1: which half of the 22.05 kHz period this sample is */
    /* capture buffers, halfword index 0..511 */
    uint32_t capture_pos;
    SpuCdSource cd_source;
} spu;

static const int adpcm_pos[5] = { 0, 60, 115, 98, 122 };
static const int adpcm_neg[5] = { 0, 0, -52, -55, -60 };

/* psx-spx "Reverb Buffer Resampling": the 39-tap half-band FIR (the odd taps, the centre 0x4000) */
static const int16_t halfband[39] = {
    -0x0001, 0, 0x0002, 0, -0x000a, 0, 0x0023, 0, -0x0067, 0, 0x010a, 0, -0x0268, 0, 0x0534, 0, -0x0b90, 0, 0x2806,
    0x4000,
    0x2806, 0, -0x0b90, 0, 0x0534, 0, -0x0268, 0, 0x010a, 0, -0x0067, 0, 0x0023, 0, -0x000a, 0, 0x0002, 0, -0x0001,
};

static int clamp16(int x) {
    return x < -0x8000 ? -0x8000 : x > 0x7fff ? 0x7fff : x;
}

unsigned char *spu_ram(void) {
    return spu.ram;
}

/* save states (port/include/port/savestate.h): all of the SPU, its sound RAM included */
void port_spu_state(PortStateIo *io) {
    PORT_STATE(io, spu);
    if (io->loading) {
        spu_heard_reverb_stop(); /* (its work area was the SPU's before the load) */
    }
}

void spu_set_cd_source(SpuCdSource source) {
    spu.cd_source = source;
}

/* the player's, outside the SPU's state (not saved, not reset): the gain asked for, and the one applied, which
 * follows it over SPU_GAIN_RAMP samples so that a jump of the slider is not a click */
static int voice_gain_target = SPU_GAIN_ONE, voice_gain = SPU_GAIN_ONE;

void spu_set_voice_gain(int gain) {
    voice_gain_target = gain < 0 ? 0 : gain > SPU_GAIN_ONE ? SPU_GAIN_ONE : gain;
}

int spu_gain_follow(int now, int target) {
    int step = SPU_GAIN_ONE / SPU_GAIN_RAMP + 1;

    if (now < target) {
        return now + step < target ? now + step : target;
    }
    return now - step > target ? now - step : target;
}

static uint32_t voices_silenced;

void spu_set_voices_silenced(uint32_t mask) {
    voices_silenced = mask & 0xffffff;
}

uint32_t spu_voices_silenced(void) {
    return voices_silenced;
}

/* x * gain / 65536, exact at SPU_GAIN_ONE */
static int gain_apply(int x, int gain) {
    return (int)(((long long)x * gain) >> 16);
}

void spu_reset(void) {
    SpuCdSource source = spu.cd_source;

    memset(&spu, 0, sizeof(spu));
    spu.cd_source = source;
    spu.noise_level = 1;
    spu_heard_reverb_stop();
}

/* ---- ADPCM ---------------------------------------------------------------------------------- */

void spu_adpcm_decode(const unsigned char *block, int16_t *out, int hist[2]) {
    int shift = block[0] & 0x0f;
    int filter = (block[0] >> 4) & 0x07;
    int pos, neg;
    int i;

    if (shift > 12) {
        shift = 9; /* psx-spx: shift values 13..15 act as 9 */
    }
    if (filter > 4) {
        filter = 4; /* psx-spx: filters 5..7 act as 4 on the SPU */
    }
    pos = adpcm_pos[filter];
    neg = adpcm_neg[filter];
    for (i = 0; i < 28; i++) {
        int nibble = (block[2 + i / 2] >> ((i & 1) * 4)) & 0x0f;
        int s = (int16_t)(nibble << 12) >> shift;

        s += (hist[0] * pos + hist[1] * neg + 32) >> 6;
        s = clamp16(s);
        hist[1] = hist[0];
        hist[0] = s;
        out[i] = (int16_t)s;
    }
}

int spu_gauss_interpolate(int i, int s0, int s1, int s2, int s3) {
    int out;

    out = (spu_gauss[0x0ff - i] * s0) >> 15;
    out += (spu_gauss[0x1ff - i] * s1) >> 15;
    out += (spu_gauss[0x100 + i] * s2) >> 15;
    out += (spu_gauss[0x000 + i] * s3) >> 15;
    return out;
}

/* ---- envelopes ------------------------------------------------------------------------------ */

/* psx-spx "SPU ADSR Envelope": every AdsrCycles samples the level moves by AdsrStep, with
 * AdsrCycles = 1 << max(0, shift - 11) (four times that for an exponential increase above
 * 0x6000) and AdsrStep = step << max(0, 11 - shift) (scaled by level / 0x8000 for an exponential
 * decrease). The wait is counted as 0x8000 / AdsrCycles per sample. */
int spu_envelope_tick(int level, uint32_t *counter, int rate, int exponential, int decrease) {
    int shift = (rate >> 2) & 0x1f;
    int step = decrease ? -8 + (rate & 3) : 7 - (rate & 3);
    uint32_t inc = 0x8000u >> (shift > 11 ? shift - 11 : 0);

    if (shift < 11) {
        step *= 1 << (11 - shift); /* (a decrease's step is negative: no left shift of it) */
    }
    if (exponential && !decrease && level > 0x6000) {
        inc >>= 2;
    }
    if (exponential && decrease) {
        step = step * level >> 15;
    }
    *counter += inc;
    if (*counter >= 0x8000) {
        *counter -= 0x8000;
        level += step;
        if (level < 0) {
            level = 0;
        } else if (level > 0x7fff) {
            level = 0x7fff;
        }
    }
    return level;
}

static void adsr_tick(Voice *v) {
    int sustain_level;

    switch (v->phase) {
    case ENV_ATTACK:
        v->level = spu_envelope_tick(v->level, &v->env_counter, (v->adsr1 >> 8) & 0x7f, v->adsr1 >> 15, 0);
        if (v->level >= 0x7fff) {
            v->phase = ENV_DECAY;
            v->env_counter = 0;
        }
        break;
    case ENV_DECAY:
        v->level = spu_envelope_tick(v->level, &v->env_counter, ((v->adsr1 >> 4) & 0x0f) << 2, 1, 1);
        sustain_level = ((v->adsr1 & 0x0f) + 1) * 0x800;
        if (v->level <= sustain_level) {
            v->phase = ENV_SUSTAIN;
            v->env_counter = 0;
        }
        break;
    case ENV_SUSTAIN:
        v->level = spu_envelope_tick(v->level, &v->env_counter, (v->adsr2 >> 6) & 0x7f, v->adsr2 >> 15,
            (v->adsr2 >> 14) & 1);
        break;
    case ENV_RELEASE:
        v->level = spu_envelope_tick(v->level, &v->env_counter, (v->adsr2 & 0x1f) << 2, (v->adsr2 >> 5) & 1, 1);
        if (v->level == 0) {
            v->phase = ENV_OFF;
        }
        break;
    default:
        break;
    }
}

/* A volume register: bit 15 clear, a fixed volume (bits 0..14, doubled); set, a sweep (bit 14
 * exponential, bit 13 decreasing, bit 12 negative phase, bits 0..6 the rate). */
static int volume_tick(uint16_t reg, int *level, uint32_t *counter) {
    if (!(reg & 0x8000)) {
        *level = (int16_t)(reg << 1);
        return *level;
    }
    {
        int exponential = (reg >> 14) & 1;
        int decrease = (reg >> 13) & 1;
        int negative = (reg >> 12) & 1;
        int mag = *level < 0 ? -*level : *level;

        mag = spu_envelope_tick(mag, counter, reg & 0x7f, exponential, decrease);
        *level = negative ? -mag : mag;
        return *level;
    }
}

/* ---- voices --------------------------------------------------------------------------------- */

static void voice_decode(Voice *v) {
    const uint8_t *block = &spu.ram[v->addr & (SPU_RAM_SIZE - 1) & ~15u];

    v->flags = block[1];
    if (v->flags & 4) {
        v->repeat = (uint16_t)((v->addr & (SPU_RAM_SIZE - 1)) >> 3); /* loop start */
    }
    spu_adpcm_decode(block, &v->buf[3], v->hist);
}

static void voice_key_on(int n) {
    Voice *v = &spu.voice[n];

    v->addr = (uint32_t)v->start << 3;
    v->counter = 0;
    v->hist[0] = v->hist[1] = 0;
    memset(v->buf, 0, sizeof(v->buf));
    voice_decode(v);
    v->phase = ENV_ATTACK;
    v->level = 0;
    v->env_counter = 0;
    spu.endx &= ~(1u << n);
}

static void voice_key_off(int n) {
    Voice *v = &spu.voice[n];

    if (v->phase != ENV_OFF) {
        v->phase = ENV_RELEASE;
        v->env_counter = 0;
    }
}

/* the end of a block: its loop flags, then the next block */
static void voice_next_block(int n) {
    Voice *v = &spu.voice[n];

    v->buf[0] = v->buf[28];
    v->buf[1] = v->buf[29];
    v->buf[2] = v->buf[30];
    if (v->flags & 1) {
        spu.endx |= 1u << n;
        v->addr = (uint32_t)v->repeat << 3;
        if (!(v->flags & 2)) {
            /* a loop end without repeat: the voice is released at level 0 */
            v->phase = ENV_RELEASE;
            v->level = 0;
            v->env_counter = 0;
        }
    } else {
        v->addr = (v->addr + 16) & (SPU_RAM_SIZE - 1);
    }
    voice_decode(v);
}

/* one sample of voice n after its envelope */
static int voice_sample(int n, uint16_t pmon, uint16_t non) {
    Voice *v = &spu.voice[n];
    int idx = (int)(v->counter >> 12);
    int s;
    uint32_t step;

    if (non & 1) {
        s = (int16_t)spu.noise_level;
    } else {
        s = spu_gauss_interpolate((v->counter >> 4) & 0xff, v->buf[idx], v->buf[idx + 1], v->buf[idx + 2],
            v->buf[idx + 3]);
    }
    s = clamp16(s);
    s = (s * v->level) >> 15;

    step = v->pitch;
    if ((pmon & 1) && n > 0) {
        int factor = spu.voice[n - 1].out + 0x8000;

        step = (uint32_t)(((int32_t)(int16_t)step * factor) >> 15) & 0xffff;
    }
    if (step > 0x3fff) {
        step = 0x4000;
    }
    v->counter += step;
    while ((v->counter >> 12) >= 28) {
        v->counter -= 28 << 12;
        voice_next_block(n);
    }
    adsr_tick(v);
    v->out = s;
    return s;
}

static void noise_tick(void) {
    uint16_t cnt = spu.regs[SPU_CNT / 2];
    int step = ((cnt >> 8) & 3) + 4;
    int shift = (cnt >> 10) & 0x0f;
    int parity = ((spu.noise_level >> 15) ^ (spu.noise_level >> 12) ^ (spu.noise_level >> 11) ^
                     (spu.noise_level >> 10) ^ 1) & 1;

    spu.noise_timer -= step;
    if (spu.noise_timer < 0) {
        spu.noise_level = (uint16_t)(spu.noise_level * 2 + parity);
        spu.noise_timer += 0x20000 >> shift;
        if (spu.noise_timer < 0) {
            spu.noise_timer += 0x20000 >> shift;
        }
    }
}

/* ---- reverb --------------------------------------------------------------------------------- */

/* A reverb unit's state: the SPU's own (its work area in sound RAM, in `spu`), or the heard reverb's (below) */
typedef struct {
    uint8_t *ram;
    uint32_t *addr;
    int16_t (*in)[64];
    int16_t (*out)[64];
    int *pos;
    int *phase;
} RevUnit;

static const RevUnit spu_reverb = { spu.ram, &spu.rev_addr, spu.rev_in, spu.rev_out, &spu.rev_pos, &spu.rev_phase };

/* The heard reverb (Mute Footsteps): while a voice is silenced, a second unit with a copy of the work area takes
 * only the heard voices' input, and its output is what is heard of the reverb; the SPU's own unit runs as ever (its
 * work area is sound RAM, state). Host state, not saved: started from the SPU's at the first silenced voice, let go
 * once no voice has been silenced for HEARD_REVERB_QUIET samples (the silenced voices' tails have died away). */
#define HEARD_REVERB_QUIET (2 * SPU_RATE)
static struct {
    int active;
    int quiet; /* samples with no voice silenced */
    uint8_t ram[SPU_RAM_SIZE];
    uint32_t addr;
    int16_t in[2][64];
    int16_t out[2][64];
    int pos, phase;
} heard;
static const RevUnit heard_reverb = { heard.ram, &heard.addr, heard.in, heard.out, &heard.pos, &heard.phase };

static void heard_reverb_start(void) {
    uint32_t base = (uint32_t)spu.regs[SPU_MBASE / 2] << 3;

    memcpy(heard.ram + base, spu.ram + base, SPU_RAM_SIZE - base);
    heard.addr = spu.rev_addr;
    memcpy(heard.in, spu.rev_in, sizeof heard.in);
    memcpy(heard.out, spu.rev_out, sizeof heard.out);
    heard.pos = spu.rev_pos;
    heard.phase = spu.rev_phase;
    heard.active = 1;
    heard.quiet = 0;
}

void spu_heard_reverb_stop(void) {
    heard.active = 0;
}

static uint32_t rev_base(void) {
    return (uint32_t)spu.regs[SPU_MBASE / 2] << 3;
}

/* the work-area address `offset` bytes from the current position, wrapping inside mBASE..512K */
static uint32_t rev_where(const RevUnit *u, int32_t offset) {
    uint32_t base = rev_base();
    uint32_t size = SPU_RAM_SIZE - base;
    int32_t rel;

    if (size == 0) {
        return 0;
    }
    rel = (int32_t)(*u->addr - base) + offset;
    rel %= (int32_t)size;
    if (rel < 0) {
        rel += (int32_t)size;
    }
    return (base + (uint32_t)rel) & ~1u;
}

static int rev_rd(const RevUnit *u, int32_t offset) {
    uint32_t a = rev_where(u, offset);

    return (int16_t)(u->ram[a] | u->ram[a + 1] << 8);
}

static void rev_wr(const RevUnit *u, int32_t offset, int value) {
    uint32_t a = rev_where(u, offset);

    if (!(spu.regs[SPU_CNT / 2] & 0x80)) {
        return; /* SPUCNT bit 7 off: no writes to the work area */
    }
    value = clamp16(value);
    u->ram[a] = (uint8_t)value;
    u->ram[a + 1] = (uint8_t)(value >> 8);
}

#define RR(i) ((int)(int16_t)spu.regs[(SPU_REVERB / 2) + (i)])
#define RA(i) ((int32_t)spu.regs[(SPU_REVERB / 2) + (i)] << 3)
#define MUL(a, b) (((a) * (b)) >> 15)

/* psx-spx "SPU Reverb Formula", both sides in one 22.05 kHz step */
static void reverb_step(const RevUnit *u, int lin, int rin, int *lout, int *rout) {
    int d_apf1 = RA(0), d_apf2 = RA(1);
    int v_iir = RR(2), v_comb1 = RR(3), v_comb2 = RR(4), v_comb3 = RR(5), v_comb4 = RR(6);
    int v_wall = RR(7), v_apf1 = RR(8), v_apf2 = RR(9);
    int m_lsame = RA(10), m_rsame = RA(11), m_lcomb1 = RA(12), m_rcomb1 = RA(13);
    int m_lcomb2 = RA(14), m_rcomb2 = RA(15), d_lsame = RA(16), d_rsame = RA(17);
    int m_ldiff = RA(18), m_rdiff = RA(19), m_lcomb3 = RA(20), m_rcomb3 = RA(21);
    int m_lcomb4 = RA(22), m_rcomb4 = RA(23), d_ldiff = RA(24), d_rdiff = RA(25);
    int m_lapf1 = RA(26), m_rapf1 = RA(27), m_lapf2 = RA(28), m_rapf2 = RA(29);
    int v_lin = RR(30), v_rin = RR(31);
    int l, r, t;

    lin = MUL(v_lin, lin);
    rin = MUL(v_rin, rin);

    /* same side and different side reflections */
    t = rev_rd(u, m_lsame - 2);
    rev_wr(u, m_lsame, MUL(clamp16(lin + MUL(rev_rd(u, d_lsame), v_wall) - t), v_iir) + t);
    t = rev_rd(u, m_rsame - 2);
    rev_wr(u, m_rsame, MUL(clamp16(rin + MUL(rev_rd(u, d_rsame), v_wall) - t), v_iir) + t);
    t = rev_rd(u, m_ldiff - 2);
    rev_wr(u, m_ldiff, MUL(clamp16(lin + MUL(rev_rd(u, d_rdiff), v_wall) - t), v_iir) + t);
    t = rev_rd(u, m_rdiff - 2);
    rev_wr(u, m_rdiff, MUL(clamp16(rin + MUL(rev_rd(u, d_ldiff), v_wall) - t), v_iir) + t);

    /* early echo (comb filters) */
    l = MUL(v_comb1, rev_rd(u, m_lcomb1)) + MUL(v_comb2, rev_rd(u, m_lcomb2)) + MUL(v_comb3, rev_rd(u, m_lcomb3)) +
        MUL(v_comb4, rev_rd(u, m_lcomb4));
    r = MUL(v_comb1, rev_rd(u, m_rcomb1)) + MUL(v_comb2, rev_rd(u, m_rcomb2)) + MUL(v_comb3, rev_rd(u, m_rcomb3)) +
        MUL(v_comb4, rev_rd(u, m_rcomb4));
    l = clamp16(l);
    r = clamp16(r);

    /* late reverb all-pass filters */
    l = clamp16(l - MUL(v_apf1, rev_rd(u, m_lapf1 - d_apf1)));
    rev_wr(u, m_lapf1, l);
    l = clamp16(MUL(l, v_apf1) + rev_rd(u, m_lapf1 - d_apf1));
    r = clamp16(r - MUL(v_apf1, rev_rd(u, m_rapf1 - d_apf1)));
    rev_wr(u, m_rapf1, r);
    r = clamp16(MUL(r, v_apf1) + rev_rd(u, m_rapf1 - d_apf1));

    l = clamp16(l - MUL(v_apf2, rev_rd(u, m_lapf2 - d_apf2)));
    rev_wr(u, m_lapf2, l);
    l = clamp16(MUL(l, v_apf2) + rev_rd(u, m_lapf2 - d_apf2));
    r = clamp16(r - MUL(v_apf2, rev_rd(u, m_rapf2 - d_apf2)));
    rev_wr(u, m_rapf2, r);
    r = clamp16(MUL(r, v_apf2) + rev_rd(u, m_rapf2 - d_apf2));

    *lout = l;
    *rout = r;

    /* the buffer address moves one halfword per 22.05 kHz step */
    {
        uint32_t base = rev_base();
        uint32_t next = (*u->addr + 2) & (SPU_RAM_SIZE - 2);

        *u->addr = next < base ? base : next;
    }
}

static int fir(const int16_t *ring, int pos) {
    int32_t acc = 0;
    int k;

    for (k = 0; k < 39; k++) {
        acc += halfband[k] * ring[(pos - k) & 63];
    }
    return acc >> 15;
}

/* the reverb unit for one 44.1 kHz sample: input downsampled to 22.05 kHz through the half-band
 * filter, output upsampled back through it */
static void reverb_sample(const RevUnit *u, int in_l, int in_r, int *out_l, int *out_r) {
    int pos = *u->pos = (*u->pos + 1) & 63;
    int l = 0, r = 0;

    u->in[0][pos] = (int16_t)clamp16(in_l);
    u->in[1][pos] = (int16_t)clamp16(in_r);
    if (*u->phase) {
        if (spu.regs[SPU_MBASE / 2] != 0) {
            reverb_step(u, fir(u->in[0], pos), fir(u->in[1], pos), &l, &r);
        }
    }
    /* zero-stuffed 22.05 kHz output, filtered and doubled */
    u->out[0][pos] = (int16_t)l;
    u->out[1][pos] = (int16_t)r;
    *u->phase ^= 1;
    *out_l = clamp16(fir(u->out[0], pos) * 2);
    *out_r = clamp16(fir(u->out[1], pos) * 2);
}

/* ---- registers ------------------------------------------------------------------------------ */

void spu_write(uint32_t offset, uint16_t value) {
    offset &= 0x3fe;
    if (offset < 0x180) {
        Voice *v = &spu.voice[offset >> 4];

        switch (offset & 0xf) {
        case SPU_V_VOLL:
            v->voll = value;
            if (!(value & 0x8000)) {
                v->vol_level[0] = (int16_t)(value << 1);
            }
            break;
        case SPU_V_VOLR:
            v->volr = value;
            if (!(value & 0x8000)) {
                v->vol_level[1] = (int16_t)(value << 1);
            }
            break;
        case SPU_V_PITCH: v->pitch = value; break;
        case SPU_V_START: v->start = value; break;
        case SPU_V_ADSR1: v->adsr1 = value; break;
        case SPU_V_ADSR2: v->adsr2 = value; break;
        case SPU_V_ENVX: v->level = (int16_t)value; break; /* writable on the hardware */
        case SPU_V_REPEAT: v->repeat = value; break;
        }
        spu.regs[offset / 2] = value;
        return;
    }
    if (offset < 0x200) {
        spu.regs[offset / 2] = value;
    }
    switch (offset) {
    case SPU_KON:
    case SPU_KON + 2: {
        int first = offset == SPU_KON ? 0 : 16;
        int i;

        for (i = 0; i < 16 && first + i < SPU_VOICES; i++) {
            if (value & (1u << i)) {
                voice_key_on(first + i);
            }
        }
        break;
    }
    case SPU_KOFF:
    case SPU_KOFF + 2: {
        int first = offset == SPU_KOFF ? 0 : 16;
        int i;

        for (i = 0; i < 16 && first + i < SPU_VOICES; i++) {
            if (value & (1u << i)) {
                voice_key_off(first + i);
            }
        }
        break;
    }
    case SPU_ENDX:
    case SPU_ENDX + 2:
        break; /* read-only */
    case SPU_MVOLL:
    case SPU_MVOLR:
        /* A fixed main volume is the current level at once, as on the hardware (CURVOL follows within a sample)
         * and as a voice's volume already does here. Without this, END.EXE's CdInit reads the old CURVOL after
         * ST's sound_shutdown set the volume to 0 with no vblank between, so CD_initvol does not restore it and
         * the ending's movies play silent. */
        if (!(value & 0x8000)) {
            spu.mvol_level[(offset - SPU_MVOLL) / 2] = (int16_t)(value << 1);
        }
        break;
    case SPU_MBASE:
        spu.rev_addr = (uint32_t)value << 3;
        break;
    case SPU_TRANSFER_ADDR:
        spu.transfer_addr = (uint32_t)value << 3;
        break;
    case SPU_FIFO:
        spu.ram[spu.transfer_addr & (SPU_RAM_SIZE - 1)] = (uint8_t)value;
        spu.ram[(spu.transfer_addr + 1) & (SPU_RAM_SIZE - 1)] = (uint8_t)(value >> 8);
        spu.transfer_addr = (spu.transfer_addr + 2) & (SPU_RAM_SIZE - 1);
        break;
    default:
        break;
    }
}

uint16_t spu_read(uint32_t offset) {
    offset &= 0x3fe;
    if (offset < 0x180) {
        const Voice *v = &spu.voice[offset >> 4];

        switch (offset & 0xf) {
        case SPU_V_ENVX: return (uint16_t)v->level;
        case SPU_V_REPEAT: return v->repeat;
        default: return spu.regs[offset / 2];
        }
    }
    switch (offset) {
    case SPU_ENDX: return (uint16_t)spu.endx;
    case SPU_ENDX + 2: return (uint16_t)(spu.endx >> 16);
    case SPU_STAT: return spu.regs[SPU_CNT / 2] & 0x3f;
    case SPU_TRANSFER_ADDR: return (uint16_t)(spu.transfer_addr >> 3);
    case SPU_CURVOLL: return (uint16_t)(spu.mvol_level[0] >> 1);
    case SPU_CURVOLR: return (uint16_t)(spu.mvol_level[1] >> 1);
    default: break;
    }
    if (offset >= 0x200 && offset < 0x260) {
        /* current voice volumes */
        const Voice *v = &spu.voice[(offset - 0x200) >> 2];

        return (uint16_t)(v->vol_level[(offset >> 1) & 1] >> 1);
    }
    return offset < 0x200 ? spu.regs[offset / 2] : 0;
}

void spu_dma_write(uint32_t addr, const void *data, uint32_t size) {
    const uint8_t *p = data;
    uint32_t i;

    for (i = 0; i < size; i++) {
        spu.ram[(addr + i) & (SPU_RAM_SIZE - 1)] = p[i];
    }
}

void spu_dma_read(uint32_t addr, void *data, uint32_t size) {
    uint8_t *p = data;
    uint32_t i;

    for (i = 0; i < size; i++) {
        p[i] = spu.ram[(addr + i) & (SPU_RAM_SIZE - 1)];
    }
}

void spu_voice_state(int voice, SpuVoiceState *state) {
    const Voice *v = &spu.voice[voice];

    state->phase = v->phase;
    state->level = v->level;
    state->addr = v->addr;
    state->repeat = v->repeat;
}

/* ---- mixing --------------------------------------------------------------------------------- */

static void capture(uint32_t area, int value) {
    uint32_t a = area + spu.capture_pos * 2;

    spu.ram[a] = (uint8_t)value;
    spu.ram[a + 1] = (uint8_t)(value >> 8);
}

void spu_render(int16_t *out, int frames) {
    int f;

    for (f = 0; f < frames; f++) {
        uint16_t cnt = spu.regs[SPU_CNT / 2];
        uint32_t pmon = spu.regs[SPU_PMON / 2] | (uint32_t)spu.regs[SPU_PMON / 2 + 1] << 16;
        uint32_t non = spu.regs[SPU_NON / 2] | (uint32_t)spu.regs[SPU_NON / 2 + 1] << 16;
        uint32_t eon = spu.regs[SPU_EON / 2] | (uint32_t)spu.regs[SPU_EON / 2 + 1] << 16;
        int dry_l = 0, dry_r = 0, wet_l = 0, wet_r = 0, heard_wet_l = 0, heard_wet_r = 0;
        int rev_l, rev_r, l, r;
        int16_t cd_l = 0, cd_r = 0, heard_l = 0, heard_r = 0;
        int n;

        if (!(cnt & 0x8000)) {
            /* SPU disabled: the CD audio still streams in at the drive's pace and is lost */
            if (spu.cd_source != NULL) {
                spu.cd_source(&cd_l, &cd_r, &heard_l, &heard_r);
            }
            out[f * 2] = out[f * 2 + 1] = 0;
            continue;
        }
        noise_tick();
        for (n = 0; n < SPU_VOICES; n++) {
            Voice *v = &spu.voice[n];
            int s, vl, vr, sl, sr;

            /* a silent voice keeps running through sound RAM, as on the hardware (ENDX) */
            s = voice_sample(n, (uint16_t)(pmon >> n), (uint16_t)(non >> n));
            vl = volume_tick(v->voll, &v->vol_level[0], &v->vol_counter[0]);
            vr = volume_tick(v->volr, &v->vol_level[1], &v->vol_counter[1]);
            sl = (s * vl) >> 15;
            sr = (s * vr) >> 15;
            if (!((voices_silenced >> n) & 1)) { /* (what is heard only) */
                dry_l += sl;
                dry_r += sr;
            }
            if ((eon >> n) & 1) {
                wet_l += sl;
                wet_r += sr;
                if (!((voices_silenced >> n) & 1)) {
                    heard_wet_l += sl;
                    heard_wet_r += sr;
                }
            }
            if (n == 1) capture(0x800, s);
            if (n == 3) capture(0xc00, s);
        }
        /* what is heard of the voices: at the player's Sound Effects volume (this sum feeds nothing else) */
        if (voice_gain != voice_gain_target) {
            voice_gain = spu_gain_follow(voice_gain, voice_gain_target);
        }
        dry_l = gain_apply(dry_l, voice_gain);
        dry_r = gain_apply(dry_r, voice_gain);
        if (spu.cd_source != NULL) {
            spu.cd_source(&cd_l, &cd_r, &heard_l, &heard_r);
        }
        capture(0x000, cd_l);
        capture(0x400, cd_r);
        if (cnt & 1) {
            int cdvol_l = (int16_t)spu.regs[SPU_CDVOLL / 2], cdvol_r = (int16_t)spu.regs[SPU_CDVOLR / 2];

            /* heard at the player's volume for its stream; the reverb takes the SPU's own input */
            dry_l += (heard_l * cdvol_l) >> 15;
            dry_r += (heard_r * cdvol_r) >> 15;
            if (cnt & 4) {
                wet_l += (cd_l * cdvol_l) >> 15;
                wet_r += (cd_r * cdvol_r) >> 15;
                heard_wet_l += (cd_l * cdvol_l) >> 15;
                heard_wet_r += (cd_r * cdvol_r) >> 15;
            }
        }
        spu.capture_pos = (spu.capture_pos + 1) & 0x1ff;

        if (voices_silenced != 0 && !heard.active) {
            heard_reverb_start();
        }
        reverb_sample(&spu_reverb, clamp16(wet_l), clamp16(wet_r), &rev_l, &rev_r);
        if (heard.active) {
            /* what is heard of the reverb: the heard voices' alone (Mute Footsteps) */
            reverb_sample(&heard_reverb, clamp16(heard_wet_l), clamp16(heard_wet_r), &rev_l, &rev_r);
            heard.quiet = voices_silenced != 0 ? 0 : heard.quiet + 1;
            if (heard.quiet >= HEARD_REVERB_QUIET) {
                heard.active = 0; /* (the two units hold the same sound again, give or take the clamps) */
            }
        }
        l = (clamp16(dry_l) * volume_tick(spu.regs[SPU_MVOLL / 2], &spu.mvol_level[0], &spu.mvol_counter[0])) >> 15;
        r = (clamp16(dry_r) * volume_tick(spu.regs[SPU_MVOLR / 2], &spu.mvol_level[1], &spu.mvol_counter[1])) >> 15;
        /* the reverb at the voices' volume: it holds only theirs, as no program turns the CD's reverb on
         * (SsSetSerialAttr's SS_REV is never called; CdInit and SsInit leave SPUCNT bit 2 off) */
        l += (gain_apply(rev_l, voice_gain) * (int16_t)spu.regs[SPU_RVOLL / 2]) >> 15;
        r += (gain_apply(rev_r, voice_gain) * (int16_t)spu.regs[SPU_RVOLR / 2]) >> 15;
        if (!(cnt & 0x4000)) {
            l = r = 0; /* muted */
        }
        out[f * 2] = (int16_t)clamp16(l);
        out[f * 2 + 1] = (int16_t)clamp16(r);
    }
}
