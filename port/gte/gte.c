/*
 * gte.c - bit-exact C model of the PS1 GTE (COP2).
 *
 * Written from the public hardware documentation (psx-spx, "Geometry
 * Transformation Engine") and checked against verditeST's MIT-licensed
 * RecompOne Gte.cs; see README.md for the corner cases and where the two
 * references disagree.
 *
 * Arithmetic notes:
 *  - MAC1..3 accumulate in 44 bits. Every partial sum is checked for
 *    overflow (FLAG 30..25) and then sign-extended back to 44 bits, in the
 *    order the hardware adds: translation first, then the three products.
 *  - Right shifts of negative values are arithmetic (true for clang/gcc on
 *    every target this port builds for); left shifts go through uint64_t.
 */
#include "gte.h"

#include <string.h>

StGteState stgte;
double stgte_h_scale = 1.0;
StGteProjectHook stgte_project_hook;

#define G stgte

uint16_t stgte_scaled_h(uint16_t h)
{
    double scaled;
    if (stgte_h_scale == 1.0)
        return h;
    scaled = (double)(int16_t)h * stgte_h_scale;
    scaled = scaled < 1.0 ? 1.0 : scaled > 32767.0 ? 32767.0 : scaled;
    return (uint16_t)(scaled + 0.5);
}

void stgte_reset(void)
{
    memset(&G, 0, sizeof G);
}

/* ---- helpers ------------------------------------------------------------ */

static inline int64_t shl64(int64_t v, unsigned n)
{
    return (int64_t)((uint64_t)v << n);
}

static inline int64_t sext44(int64_t v)
{
    return (int64_t)((uint64_t)v << 20) >> 20;
}

/* 44-bit overflow check of a MAC1..3 partial sum (i = 1..3). */
static inline int64_t mac_chk(int i, int64_t v)
{
    if (v >= (INT64_C(1) << 43))
        G.flag |= 1u << (31 - i);
    else if (v < -(INT64_C(1) << 43))
        G.flag |= 1u << (28 - i);
    return sext44(v);
}

/* A partial sum inside a MAC1..3 accumulation. Hardware model: checked and
 * wrapped to 44 bits like the final sum. STGTE_COMPAT_FINAL_SUM (test-only)
 * models the simpler "check the final sum only, never wrap" behaviour that
 * verditeST's Gte.cs implements, so the differential harness can show that
 * every disagreement comes from this one modelling choice. */
#ifdef STGTE_COMPAT_FINAL_SUM
#define mac_step(i, v) (v)
#else
#define mac_step(i, v) mac_chk(i, v)
#endif

/* 32-bit overflow check of MAC0. Returns the value unchanged. */
static inline int64_t mac0_chk(int64_t v)
{
    if (v > INT64_C(0x7FFFFFFF))
        G.flag |= STGTE_FLAG_MAC0_P;
    else if (v < -INT64_C(0x80000000))
        G.flag |= STGTE_FLAG_MAC0_N;
    return v;
}

/* IR1..3 saturation (i = 1..3): -0x8000..0x7FFF, or 0..0x7FFF with lm. */
static inline int32_t sat_ir(int i, int64_t v, int lm)
{
    const int64_t lo = lm ? 0 : -0x8000;
    if (v < lo) {
        G.flag |= 1u << (25 - i);
        return (int32_t)lo;
    }
    if (v > 0x7FFF) {
        G.flag |= 1u << (25 - i);
        return 0x7FFF;
    }
    return (int32_t)v;
}

static inline uint32_t sat_color(int i, int32_t v) /* i = 0..2 -> R,G,B */
{
    if (v < 0) {
        G.flag |= 1u << (21 - i);
        return 0;
    }
    if (v > 0xFF) {
        G.flag |= 1u << (21 - i);
        return 0xFF;
    }
    return (uint32_t)v;
}

static inline uint16_t sat_sz(int64_t v)
{
    if (v < 0) {
        G.flag |= STGTE_FLAG_SZ3_OTZ;
        return 0;
    }
    if (v > 0xFFFF) {
        G.flag |= STGTE_FLAG_SZ3_OTZ;
        return 0xFFFF;
    }
    return (uint16_t)v;
}

static inline int16_t sat_sxy(int64_t v, uint32_t flagbit)
{
    if (v < -0x400) {
        G.flag |= flagbit;
        return -0x400;
    }
    if (v > 0x3FF) {
        G.flag |= flagbit;
        return 0x3FF;
    }
    return (int16_t)v;
}

static inline int16_t sat_ir0(int64_t v)
{
    if (v < 0) {
        G.flag |= STGTE_FLAG_IR0;
        return 0;
    }
    if (v > 0x1000) {
        G.flag |= STGTE_FLAG_IR0;
        return 0x1000;
    }
    return (int16_t)v;
}

/* Store a finished 44-bit sum to MACi (shifted by sf) and saturate to IRi. */
static inline void set_mac_ir(int i, int64_t v, int sf, int lm)
{
    G.mac[i] = (int32_t)(v >> sf);
    G.ir[i] = (int16_t)sat_ir(i, G.mac[i], lm);
}

static inline void finish_flag(void)
{
    if (G.flag & 0x7F87E000u)
        G.flag |= STGTE_FLAG_ERROR;
}

/* MAC = (T << 12) + M * V, per row, with per-step 44-bit checks.
 * Returns nothing; leaves MAC1..3 and IR1..3 set. */
static void mat_vec(const int16_t m[3][3], const int32_t *t, int32_t vx, int32_t vy, int32_t vz, int sf, int lm)
{
    for (int i = 0; i < 3; i++) {
        int64_t acc = t ? mac_step(i + 1, shl64(t[i], 12)) : 0;
        acc = mac_step(i + 1, acc + (int64_t)m[i][0] * vx);
        acc = mac_step(i + 1, acc + (int64_t)m[i][1] * vy);
        acc = mac_chk(i + 1, acc + (int64_t)m[i][2] * vz);
        set_mac_ir(i + 1, acc, sf, lm);
    }
}

/* Push MAC1..3 / 16 into the colour FIFO with CODE. */
static void push_color(void)
{
    uint32_t r = sat_color(0, G.mac[1] >> 4);
    uint32_t g = sat_color(1, G.mac[2] >> 4);
    uint32_t b = sat_color(2, G.mac[3] >> 4);
    G.rgb[0] = G.rgb[1];
    G.rgb[1] = G.rgb[2];
    G.rgb[2] = r | (g << 8) | (b << 16) | ((uint32_t)G.rgbc[3] << 24);
}

/* Depth-cue interpolation: MAC = in + (FC*4096 - in) * IR0, then colour.
 * in1..3 are 44-bit pre-shift values. */
static void interpolate(int64_t in1, int64_t in2, int64_t in3, int sf, int lm)
{
    const int64_t in[3] = { in1, in2, in3 };
    for (int i = 0; i < 3; i++) {
        int64_t d = mac_step(i + 1, shl64(G.fc[i], 12) - in[i]);
        G.ir[i + 1] = (int16_t)sat_ir(i + 1, (int32_t)(d >> sf), 0);
    }
    for (int i = 0; i < 3; i++) {
        int64_t acc = mac_chk(i + 1, (int64_t)G.ir[i + 1] * G.ir[0] + in[i]);
        set_mac_ir(i + 1, acc, sf, lm);
    }
    push_color();
}

/* MAC = [R*IR1, G*IR2, B*IR3] << 4 (pre-shift values for colour stages). */
static inline int64_t col_ir(int i)
{
    return shl64((int64_t)G.rgbc[i] * G.ir[i + 1], 4);
}

/* ---- the UNR divider ---------------------------------------------------- */

static uint8_t unr_table[0x101];
static int unr_ready;

static void unr_init(void)
{
    for (int i = 0; i < 0x101; i++) {
        int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;
        unr_table[i] = (uint8_t)(v < 0 ? 0 : v);
    }
    unr_ready = 1;
}

static inline int clz16(uint32_t v) /* leading zeroes of a 16-bit value */
{
    int n = 0;
    if (v == 0)
        return 16;
    while (!(v & 0x8000)) {
        v <<= 1;
        n++;
    }
    return n;
}

uint32_t stgte_divide(uint32_t h, uint32_t sz3, int *overflow)
{
    h &= 0xFFFF;
    sz3 &= 0xFFFF;
    if (h >= sz3 * 2) {
        if (overflow)
            *overflow = 1;
        return 0x1FFFF;
    }
    if (overflow)
        *overflow = 0;
    if (!unr_ready)
        unr_init();
    int z = clz16(sz3);
    uint64_t n = (uint64_t)h << z;
    uint64_t d = (uint64_t)sz3 << z;
    uint64_t u = (uint64_t)unr_table[(d - 0x7FC0) >> 7] + 0x101;
    d = (0x2000080 - d * u) >> 8;
    d = (0x0000080 + d * u) >> 8;
    uint64_t q = (n * d + 0x8000) >> 16;
    return q > 0x1FFFF ? 0x1FFFF : (uint32_t)q;
}

/* ---- commands ----------------------------------------------------------- */

static void rtp(int idx, int sf, int lm, int last)
{
    const int32_t vx = G.v[idx][0], vy = G.v[idx][1], vz = G.v[idx][2];
    int64_t m[3];
    for (int i = 0; i < 3; i++) {
        int64_t acc = mac_step(i + 1, shl64(G.tr[i], 12));
        acc = mac_step(i + 1, acc + (int64_t)G.rt[i][0] * vx);
        acc = mac_step(i + 1, acc + (int64_t)G.rt[i][1] * vy);
        acc = mac_chk(i + 1, acc + (int64_t)G.rt[i][2] * vz);
        m[i] = acc;
        G.mac[i + 1] = (int32_t)(acc >> sf);
    }
    G.ir[1] = (int16_t)sat_ir(1, G.mac[1], lm);
    G.ir[2] = (int16_t)sat_ir(2, G.mac[2], lm);
    /* IR3: the flag follows MAC3 at sf=1 regardless of sf and lm; the value
     * is saturated from MAC3 as usual. */
    {
        int64_t z12 = m[2] >> 12;
        if (z12 < -0x8000 || z12 > 0x7FFF)
            G.flag |= STGTE_FLAG_IR3;
        int32_t v = G.mac[3];
        int32_t lo = lm ? 0 : -0x8000;
        G.ir[3] = (int16_t)(v < lo ? lo : v > 0x7FFF ? 0x7FFF : v);
    }

    G.sz[0] = G.sz[1];
    G.sz[1] = G.sz[2];
    G.sz[2] = G.sz[3];
    G.sz[3] = sat_sz(m[2] >> 12);

    int ovf;
    int64_t q = stgte_divide(stgte_scaled_h(G.h), G.sz[3], &ovf);
    if (ovf)
        G.flag |= STGTE_FLAG_DIV;

    int64_t x = mac0_chk(q * G.ir[1] + G.ofx);
    int64_t y = mac0_chk(q * G.ir[2] + G.ofy);
    G.mac[0] = (int32_t)y;
    G.sxy[0][0] = G.sxy[1][0];
    G.sxy[0][1] = G.sxy[1][1];
    G.sxy[1][0] = G.sxy[2][0];
    G.sxy[1][1] = G.sxy[2][1];
    G.sxy[2][0] = sat_sxy(x >> 16, STGTE_FLAG_SX2);
    G.sxy[2][1] = sat_sxy(y >> 16, STGTE_FLAG_SY2);

    if (stgte_project_hook)
        stgte_project_hook(m[0], m[1], m[2], G.sxy[2][0], G.sxy[2][1], G.sz[3]);

    if (last) {
        int64_t dq = mac0_chk(q * G.dqa + G.dqb);
        G.mac[0] = (int32_t)dq;
        G.ir[0] = sat_ir0(dq >> 12);
    }
}

static void cmd_nclip(void)
{
    int64_t sx0 = G.sxy[0][0], sy0 = G.sxy[0][1];
    int64_t sx1 = G.sxy[1][0], sy1 = G.sxy[1][1];
    int64_t sx2 = G.sxy[2][0], sy2 = G.sxy[2][1];
    int64_t v = sx0 * sy1 + sx1 * sy2 + sx2 * sy0 - sx0 * sy2 - sx1 * sy0 - sx2 * sy1;
    G.mac[0] = (int32_t)mac0_chk(v);
}

static void cmd_op(int sf, int lm)
{
    const int64_t d1 = G.rt[0][0], d2 = G.rt[1][1], d3 = G.rt[2][2];
    const int64_t i1 = G.ir[1], i2 = G.ir[2], i3 = G.ir[3];
    int64_t a1 = mac_chk(1, mac_step(1, i3 * d2) - i2 * d3);
    int64_t a2 = mac_chk(2, mac_step(2, i1 * d3) - i3 * d1);
    int64_t a3 = mac_chk(3, mac_step(3, i2 * d1) - i1 * d2);
    set_mac_ir(1, a1, sf, lm);
    set_mac_ir(2, a2, sf, lm);
    set_mac_ir(3, a3, sf, lm);
}

static void cmd_sqr(int sf, int lm)
{
    for (int i = 1; i <= 3; i++)
        set_mac_ir(i, mac_chk(i, (int64_t)G.ir[i] * G.ir[i]), sf, lm);
}

static void cmd_avsz3(void)
{
    int64_t v = mac0_chk((int64_t)G.zsf3 * ((int64_t)G.sz[1] + G.sz[2] + G.sz[3]));
    G.mac[0] = (int32_t)v;
    G.otz = sat_sz(G.mac[0] >> 12);
}

static void cmd_avsz4(void)
{
    int64_t v = mac0_chk((int64_t)G.zsf4 * ((int64_t)G.sz[0] + G.sz[1] + G.sz[2] + G.sz[3]));
    G.mac[0] = (int32_t)v;
    G.otz = sat_sz(G.mac[0] >> 12);
}

static void cmd_mvmva(int sf, int lm, int mx, int vn, int cv)
{
    int16_t gm[3][3];
    int16_t(*m)[3];
    switch (mx) {
    case 0: m = G.rt; break;
    case 1: m = G.llm; break;
    case 2: m = G.lcm; break;
    default: /* "garbage" matrix */
        gm[0][0] = (int16_t)(-(int32_t)G.rgbc[0] * 16);
        gm[0][1] = (int16_t)((int32_t)G.rgbc[0] * 16);
        gm[0][2] = G.ir[0];
        gm[1][0] = gm[1][1] = gm[1][2] = G.rt[0][2];
        gm[2][0] = gm[2][1] = gm[2][2] = G.rt[1][1];
        m = gm;
        break;
    }
    int32_t vx, vy, vz;
    if (vn < 3) {
        vx = G.v[vn][0];
        vy = G.v[vn][1];
        vz = G.v[vn][2];
    } else {
        vx = G.ir[1];
        vy = G.ir[2];
        vz = G.ir[3];
    }
    if (cv == 2) {
        /* Hardware bug: with FC as translation the first column's partial
         * result only raises flags; MAC/IR come from the last two columns. */
        for (int i = 0; i < 3; i++) {
            int64_t p = mac_step(i + 1, shl64(G.fc[i], 12));
            p = mac_step(i + 1, p + (int64_t)m[i][0] * vx);
            sat_ir(i + 1, (int32_t)(p >> sf), lm);
            int64_t acc = mac_step(i + 1, (int64_t)m[i][1] * vy);
            acc = mac_chk(i + 1, acc + (int64_t)m[i][2] * vz);
            set_mac_ir(i + 1, acc, sf, lm);
        }
        return;
    }
    const int32_t *t = cv == 0 ? G.tr : cv == 1 ? G.bk : 0;
    mat_vec((const int16_t(*)[3])m, t, vx, vy, vz, sf, lm);
}

/* Light stages shared by NCS/NCCS/NCDS: IR = LLM*Vn, then IR = BK + LCM*IR */
static void light(int vn, int sf, int lm)
{
    mat_vec((const int16_t(*)[3])G.llm, 0, G.v[vn][0], G.v[vn][1], G.v[vn][2], sf, lm);
    mat_vec((const int16_t(*)[3])G.lcm, G.bk, G.ir[1], G.ir[2], G.ir[3], sf, lm);
}

static void ncs(int vn, int sf, int lm)
{
    light(vn, sf, lm);
    push_color();
}

static void nccs(int vn, int sf, int lm)
{
    light(vn, sf, lm);
    int64_t a1 = mac_chk(1, col_ir(0));
    int64_t a2 = mac_chk(2, col_ir(1));
    int64_t a3 = mac_chk(3, col_ir(2));
    set_mac_ir(1, a1, sf, lm);
    set_mac_ir(2, a2, sf, lm);
    set_mac_ir(3, a3, sf, lm);
    push_color();
}

static void ncds(int vn, int sf, int lm)
{
    light(vn, sf, lm);
    interpolate(col_ir(0), col_ir(1), col_ir(2), sf, lm);
}

static void cmd_cc(int sf, int lm)
{
    mat_vec((const int16_t(*)[3])G.lcm, G.bk, G.ir[1], G.ir[2], G.ir[3], sf, lm);
    int64_t a1 = mac_chk(1, col_ir(0));
    int64_t a2 = mac_chk(2, col_ir(1));
    int64_t a3 = mac_chk(3, col_ir(2));
    set_mac_ir(1, a1, sf, lm);
    set_mac_ir(2, a2, sf, lm);
    set_mac_ir(3, a3, sf, lm);
    push_color();
}

static void cmd_cdp(int sf, int lm)
{
    mat_vec((const int16_t(*)[3])G.lcm, G.bk, G.ir[1], G.ir[2], G.ir[3], sf, lm);
    interpolate(col_ir(0), col_ir(1), col_ir(2), sf, lm);
}

static void cmd_gpf(int sf, int lm)
{
    for (int i = 1; i <= 3; i++)
        set_mac_ir(i, mac_chk(i, (int64_t)G.ir[0] * G.ir[i]), sf, lm);
    push_color();
}

static void cmd_gpl(int sf, int lm)
{
    for (int i = 1; i <= 3; i++) {
        int64_t acc = mac_step(i, shl64(G.mac[i], (unsigned)sf));
        acc = mac_chk(i, acc + (int64_t)G.ir[0] * G.ir[i]);
        set_mac_ir(i, acc, sf, lm);
    }
    push_color();
}

void stgte_command(uint32_t cmd)
{
    const int sf = (cmd & (1u << 19)) ? 12 : 0;
    const int lm = (cmd >> 10) & 1;
    const int mx = (cmd >> 17) & 3;
    const int vn = (cmd >> 15) & 3;
    const int cv = (cmd >> 13) & 3;

    G.flag = 0;
    switch (cmd & 0x3F) {
    case 0x01: rtp(0, sf, lm, 1); break;                   /* RTPS  */
    case 0x06: cmd_nclip(); break;                         /* NCLIP */
    case 0x0C: cmd_op(sf, lm); break;                      /* OP    */
    case 0x10:                                             /* DPCS  */
        interpolate(shl64(G.rgbc[0], 16), shl64(G.rgbc[1], 16), shl64(G.rgbc[2], 16), sf, lm);
        break;
    case 0x11:                                             /* INTPL */
        interpolate(shl64(G.ir[1], 12), shl64(G.ir[2], 12), shl64(G.ir[3], 12), sf, lm);
        break;
    case 0x12: cmd_mvmva(sf, lm, mx, vn, cv); break;       /* MVMVA */
    case 0x13: ncds(0, sf, lm); break;                     /* NCDS  */
    case 0x14: cmd_cdp(sf, lm); break;                     /* CDP   */
    case 0x16:                                             /* NCDT  */
        ncds(0, sf, lm);
        ncds(1, sf, lm);
        ncds(2, sf, lm);
        break;
    case 0x1B: nccs(0, sf, lm); break;                     /* NCCS  */
    case 0x1C: cmd_cc(sf, lm); break;                      /* CC    */
    case 0x1E: ncs(0, sf, lm); break;                      /* NCS   */
    case 0x20:                                             /* NCT   */
        ncs(0, sf, lm);
        ncs(1, sf, lm);
        ncs(2, sf, lm);
        break;
    case 0x28: cmd_sqr(sf, lm); break;                     /* SQR   */
    case 0x29:                                             /* DCPL  */
        interpolate(col_ir(0), col_ir(1), col_ir(2), sf, lm);
        break;
    case 0x2A:                                             /* DPCT  */
        for (int k = 0; k < 3; k++) {
            uint32_t c = G.rgb[0];
            interpolate(shl64(c & 0xFF, 16), shl64((c >> 8) & 0xFF, 16), shl64((c >> 16) & 0xFF, 16), sf, lm);
        }
        break;
    case 0x2D: cmd_avsz3(); break;                         /* AVSZ3 */
    case 0x2E: cmd_avsz4(); break;                         /* AVSZ4 */
    case 0x30:                                             /* RTPT  */
        rtp(0, sf, lm, 0);
        rtp(1, sf, lm, 0);
        rtp(2, sf, lm, 1);
        break;
    case 0x3D: cmd_gpf(sf, lm); break;                     /* GPF   */
    case 0x3E: cmd_gpl(sf, lm); break;                     /* GPL   */
    case 0x3F:                                             /* NCCT  */
        nccs(0, sf, lm);
        nccs(1, sf, lm);
        nccs(2, sf, lm);
        break;
    default:
        /* Unassigned opcodes: no defined effect beyond clearing FLAG. */
        break;
    }
    finish_flag();
}

/* ---- register moves ----------------------------------------------------- */

static inline uint32_t pack16(int16_t lo, int16_t hi)
{
    return (uint32_t)(uint16_t)lo | ((uint32_t)(uint16_t)hi << 16);
}

uint32_t stgte_mfc2(unsigned reg)
{
    switch (reg & 31) {
    case 0: return pack16(G.v[0][0], G.v[0][1]);
    case 1: return (uint32_t)(int32_t)G.v[0][2];
    case 2: return pack16(G.v[1][0], G.v[1][1]);
    case 3: return (uint32_t)(int32_t)G.v[1][2];
    case 4: return pack16(G.v[2][0], G.v[2][1]);
    case 5: return (uint32_t)(int32_t)G.v[2][2];
    case 6: return G.rgbc[0] | (G.rgbc[1] << 8) | (G.rgbc[2] << 16) | ((uint32_t)G.rgbc[3] << 24);
    case 7: return G.otz;
    case 8: case 9: case 10: case 11:
        return (uint32_t)(int32_t)G.ir[reg - 8];
    case 12: case 13: case 14:
        return pack16(G.sxy[reg - 12][0], G.sxy[reg - 12][1]);
    case 15: return pack16(G.sxy[2][0], G.sxy[2][1]);
    case 16: case 17: case 18: case 19:
        return G.sz[reg - 16];
    case 20: case 21: case 22:
        return G.rgb[reg - 20];
    case 23: return G.res1;
    case 24: case 25: case 26: case 27:
        return (uint32_t)G.mac[reg - 24];
    case 28: case 29: {
        uint32_t c[3];
        for (int i = 0; i < 3; i++) {
            int32_t v = G.ir[i + 1] >> 7;
            c[i] = (uint32_t)(v < 0 ? 0 : v > 0x1F ? 0x1F : v);
        }
        return c[0] | (c[1] << 5) | (c[2] << 10);
    }
    case 30: return G.lzcs;
    default: return G.lzcr; /* 31 */
    }
}

void stgte_mtc2(unsigned reg, uint32_t v)
{
    switch (reg & 31) {
    case 0: case 2: case 4:
        G.v[reg / 2][0] = (int16_t)v;
        G.v[reg / 2][1] = (int16_t)(v >> 16);
        break;
    case 1: case 3: case 5:
        G.v[reg / 2][2] = (int16_t)v;
        break;
    case 6:
        G.rgbc[0] = (uint8_t)v;
        G.rgbc[1] = (uint8_t)(v >> 8);
        G.rgbc[2] = (uint8_t)(v >> 16);
        G.rgbc[3] = (uint8_t)(v >> 24);
        break;
    case 7: G.otz = (uint16_t)v; break;
    case 8: case 9: case 10: case 11:
        G.ir[reg - 8] = (int16_t)v;
        break;
    case 12: case 13: case 14:
        G.sxy[reg - 12][0] = (int16_t)v;
        G.sxy[reg - 12][1] = (int16_t)(v >> 16);
        break;
    case 15: /* SXYP: push onto the FIFO */
        G.sxy[0][0] = G.sxy[1][0];
        G.sxy[0][1] = G.sxy[1][1];
        G.sxy[1][0] = G.sxy[2][0];
        G.sxy[1][1] = G.sxy[2][1];
        G.sxy[2][0] = (int16_t)v;
        G.sxy[2][1] = (int16_t)(v >> 16);
        break;
    case 16: case 17: case 18: case 19:
        G.sz[reg - 16] = (uint16_t)v;
        break;
    case 20: case 21: case 22:
        G.rgb[reg - 20] = v;
        break;
    case 23: G.res1 = v; break;
    case 24: case 25: case 26: case 27:
        G.mac[reg - 24] = (int32_t)v;
        break;
    case 28: /* IRGB: 5:5:5 colour expanded into IR1..3 */
        G.ir[1] = (int16_t)((v & 0x1F) << 7);
        G.ir[2] = (int16_t)(((v >> 5) & 0x1F) << 7);
        G.ir[3] = (int16_t)(((v >> 10) & 0x1F) << 7);
        break;
    case 29: break; /* ORGB is read-only */
    case 30: {
        G.lzcs = v;
        uint32_t t = (v & 0x80000000u) ? ~v : v;
        int n = 0;
        while (n < 32 && !(t & 0x80000000u)) {
            t <<= 1;
            n++;
        }
        G.lzcr = (uint32_t)n;
        break;
    }
    default: break; /* LZCR is read-only */
    }
}

static inline void mat_write(int16_t m[3][3], unsigned idx, uint32_t v)
{
    /* idx 0..3 hold two elements each (row-major), idx 4 holds m33 */
    int16_t *e = &m[0][0];
    if (idx < 4) {
        e[idx * 2] = (int16_t)v;
        e[idx * 2 + 1] = (int16_t)(v >> 16);
    } else {
        e[8] = (int16_t)v;
    }
}

static inline uint32_t mat_read(const int16_t m[3][3], unsigned idx)
{
    const int16_t *e = &m[0][0];
    if (idx < 4)
        return pack16(e[idx * 2], e[idx * 2 + 1]);
    return (uint32_t)(int32_t)e[8];
}

uint32_t stgte_cfc2(unsigned reg)
{
    reg &= 31;
    if (reg <= 4) return mat_read((const int16_t(*)[3])G.rt, reg);
    if (reg <= 7) return (uint32_t)G.tr[reg - 5];
    if (reg <= 12) return mat_read((const int16_t(*)[3])G.llm, reg - 8);
    if (reg <= 15) return (uint32_t)G.bk[reg - 13];
    if (reg <= 20) return mat_read((const int16_t(*)[3])G.lcm, reg - 16);
    if (reg <= 23) return (uint32_t)G.fc[reg - 21];
    switch (reg) {
    case 24: return (uint32_t)G.ofx;
    case 25: return (uint32_t)G.ofy;
    case 26: return (uint32_t)(int32_t)(int16_t)stgte_scaled_h(G.h); /* hardware sign-extends H on read */
    case 27: return (uint32_t)(int32_t)G.dqa;
    case 28: return (uint32_t)G.dqb;
    case 29: return (uint32_t)(int32_t)G.zsf3;
    case 30: return (uint32_t)(int32_t)G.zsf4;
    default: return G.flag;
    }
}

void stgte_ctc2(unsigned reg, uint32_t v)
{
    reg &= 31;
    if (reg <= 4) { mat_write(G.rt, reg, v); return; }
    if (reg <= 7) { G.tr[reg - 5] = (int32_t)v; return; }
    if (reg <= 12) { mat_write(G.llm, reg - 8, v); return; }
    if (reg <= 15) { G.bk[reg - 13] = (int32_t)v; return; }
    if (reg <= 20) { mat_write(G.lcm, reg - 16, v); return; }
    if (reg <= 23) { G.fc[reg - 21] = (int32_t)v; return; }
    switch (reg) {
    case 24: G.ofx = (int32_t)v; break;
    case 25: G.ofy = (int32_t)v; break;
    case 26: G.h = (uint16_t)v; break;
    case 27: G.dqa = (int16_t)v; break;
    case 28: G.dqb = (int32_t)v; break;
    case 29: G.zsf3 = (int16_t)v; break;
    case 30: G.zsf4 = (int16_t)v; break;
    default:
        G.flag = v & 0x7FFFF000u;
        finish_flag();
        break;
    }
}

void stgte_lwc2(unsigned reg, const void *addr)
{
    const uint8_t *p = (const uint8_t *)addr;
    stgte_mtc2(reg, (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

void stgte_swc2(unsigned reg, void *addr)
{
    uint32_t v = stgte_mfc2(reg);
    uint8_t *p = (uint8_t *)addr;
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
