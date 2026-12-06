/*
 * gte.h - the PS1 Geometry Transformation Engine (COP2) in plain C.
 *
 * One global GTE state and the operations the CPU can perform on it:
 * register moves (mtc2/mfc2/ctc2/cfc2/lwc2/swc2) and the COP2 commands.
 * Every result, saturation and FLAG bit is meant to match the PS1 hardware
 * bit for bit, including the UNR division used by RTPS/RTPT. See README.md
 * in this directory for the sources of the semantics and the known corners.
 *
 * This header is SDK-neutral: it only uses <stdint.h> types. The DMPSX
 * macros (inline_c.h) and the LIBGTE replacement (libgte.h) are built on it.
 */
#ifndef ST_GTE_H
#define ST_GTE_H

#include "gte_stdint.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The complete programmer-visible GTE state. Field order is not the
 * register order; use stgte_mfc2/stgte_cfc2 for register-exact views. */
typedef struct StGteState {
    /* data registers */
    int16_t  v[3][3];      /* V0..V2: VX, VY, VZ                 (r0-r5)  */
    uint8_t  rgbc[4];      /* R, G, B, CODE                       (r6)     */
    uint16_t otz;          /*                                     (r7)     */
    int16_t  ir[4];        /* IR0..IR3                            (r8-r11) */
    int16_t  sxy[3][2];    /* SXY0..SXY2 FIFO: [i][0]=SX [i][1]=SY (r12-r15) */
    uint16_t sz[4];        /* SZ0..SZ3 FIFO                       (r16-r19)*/
    uint32_t rgb[3];       /* RGB0..RGB2 FIFO                     (r20-r22)*/
    uint32_t res1;         /* prohibited register, plain storage  (r23)    */
    int32_t  mac[4];       /* MAC0..MAC3                          (r24-r27)*/
    uint32_t lzcs, lzcr;   /*                                     (r30,r31)*/
    /* control registers */
    int16_t  rt[3][3];     /* rotation matrix                     (c0-c4)  */
    int32_t  tr[3];        /* translation                         (c5-c7)  */
    int16_t  llm[3][3];    /* light matrix                        (c8-c12) */
    int32_t  bk[3];        /* background colour                   (c13-c15)*/
    int16_t  lcm[3][3];    /* light colour matrix                 (c16-c20)*/
    int32_t  fc[3];        /* far colour                          (c21-c23)*/
    int32_t  ofx, ofy;     /* screen offset, 16.16                (c24,c25)*/
    uint16_t h;            /* projection plane distance           (c26)    */
    int16_t  dqa;          /* depth cue coefficient               (c27)    */
    int32_t  dqb;          /* depth cue offset                    (c28)    */
    int16_t  zsf3, zsf4;   /* average-Z scale factors             (c29,c30)*/
    uint32_t flag;         /*                                     (c31)    */
} StGteState;

/* The single GTE the game talks to. Plain global: the game is single
 * threaded, and a state-hash comparison may snapshot it directly. */
extern StGteState stgte;

/* The field of view setting. RTPS/RTPT and reads of H (c26) use the game's H times this scale; at 1.0, the
 * default, H is untouched. stgte.h always keeps the value the game set, so save states are unaffected. */
extern double stgte_h_scale;
/* h times stgte_h_scale, rounded. The renderer also uses this when drawing a recorded frame, so a paused frame
 * follows the setting. */
uint16_t stgte_scaled_h(uint16_t h);

/* Reset to all zeroes (the state after power-on is not defined; the game
 * initialises every register it uses through InitGeom and the Set* calls). */
void stgte_reset(void);

/* ---- register moves ---------------------------------------------------- */
uint32_t stgte_mfc2(unsigned reg);              /* read data register    */
void     stgte_mtc2(unsigned reg, uint32_t v);  /* write data register   */
uint32_t stgte_cfc2(unsigned reg);              /* read control register */
void     stgte_ctc2(unsigned reg, uint32_t v);  /* write control register*/

/* lwc2/swc2: one little-endian 32-bit word between memory and a data
 * register. The address needs no particular alignment on the host. */
void stgte_lwc2(unsigned reg, const void *addr);
void stgte_swc2(unsigned reg, void *addr);

/* ---- commands ---------------------------------------------------------- */
/* Execute a COP2 command. Accepts the full instruction word (0x4Axxxxxx)
 * or just its low 25 bits. */
void stgte_command(uint32_t cmd);

/* The COP2 command words DMPSX emits for INLINE_C.H's macros (bit-identical
 * to what is in the retail executables). */
enum {
    STGTE_RTPS     = 0x4a180001, /* sf=1 lm=0 */
    STGTE_RTPT     = 0x4a280030, /* sf=1 lm=0 */
    STGTE_NCLIP    = 0x4b400006,
    STGTE_OP0      = 0x4b70000c, /* sf=0 */
    STGTE_OP12     = 0x4b78000c, /* sf=1 */
    STGTE_DPCS     = 0x4a780010,
    STGTE_DPCT     = 0x4af8002a,
    STGTE_INTPL    = 0x4a980011,
    STGTE_SQR0     = 0x4aa00428, /* sf=0 lm=1 */
    STGTE_SQR12    = 0x4aa80428, /* sf=1 lm=1 */
    STGTE_DCPL     = 0x4a680029,
    STGTE_NCS      = 0x4ac8041e,
    STGTE_NCT      = 0x4ad80420,
    STGTE_NCDS     = 0x4ae80413,
    STGTE_NCDT     = 0x4af80416,
    STGTE_NCCS     = 0x4b08041b,
    STGTE_NCCT     = 0x4b18043f,
    STGTE_CDP      = 0x4b280414,
    STGTE_CC       = 0x4b38041c,
    STGTE_AVSZ3    = 0x4b58002d,
    STGTE_AVSZ4    = 0x4b68002e,
    STGTE_GPF0     = 0x4b90003d,
    STGTE_GPF12    = 0x4b98003d,
    STGTE_GPL0     = 0x4ba0003e,
    STGTE_GPL12    = 0x4ba8003e,
    STGTE_RTV0TR   = 0x4a480012, /* MVMVA sf=1 RT*V0+TR  (gte_rt, gte_rtv0tr) */
    STGTE_RTV0     = 0x4a486012, /* MVMVA sf=1 RT*V0                         */
    STGTE_RTV1     = 0x4a48e012,
    STGTE_RTV2     = 0x4a496012,
    STGTE_RTIR     = 0x4a49e012, /* MVMVA sf=1 RT*IR                         */
    STGTE_RTIR_SF0 = 0x4a41e012, /* MVMVA sf=0 RT*IR                         */
    STGTE_LLV0     = 0x4a4a6012, /* MVMVA sf=1 LLM*V0                        */
    STGTE_LCIR     = 0x4a4de012, /* MVMVA sf=1 LCM*IR                        */
    STGTE_LLV0BK   = 0x4a4a2012, /* MVMVA sf=1 LLM*V0+BK                     */
    STGTE_LCV0BK   = 0x4a4c2012  /* MVMVA sf=1 LCM*V0+BK                     */
};

/* Build an MVMVA command word. mx: 0=RT 1=LLM 2=LCM 3=garbage;
 * v: 0..2=Vn 3=IR; cv: 0=TR 1=BK 2=FC(buggy) 3=none. */
#define STGTE_MVMVA(sf, mx, v, cv, lm) \
    (0x4a400012u | ((uint32_t)(sf) << 19) | ((uint32_t)(mx) << 17) | \
     ((uint32_t)(v) << 15) | ((uint32_t)(cv) << 13) | ((uint32_t)(lm) << 10))

/* FLAG register bits */
enum {
    STGTE_FLAG_IR0     = 1u << 12,
    STGTE_FLAG_SY2     = 1u << 13,
    STGTE_FLAG_SX2     = 1u << 14,
    STGTE_FLAG_MAC0_N  = 1u << 15,
    STGTE_FLAG_MAC0_P  = 1u << 16,
    STGTE_FLAG_DIV     = 1u << 17,
    STGTE_FLAG_SZ3_OTZ = 1u << 18,
    STGTE_FLAG_B3      = 1u << 19,
    STGTE_FLAG_G2      = 1u << 20,
    STGTE_FLAG_R1      = 1u << 21,
    STGTE_FLAG_IR3     = 1u << 22,
    STGTE_FLAG_IR2     = 1u << 23,
    STGTE_FLAG_IR1     = 1u << 24,
    STGTE_FLAG_MAC3_N  = 1u << 25,
    STGTE_FLAG_MAC2_N  = 1u << 26,
    STGTE_FLAG_MAC1_N  = 1u << 27,
    STGTE_FLAG_MAC3_P  = 1u << 28,
    STGTE_FLAG_MAC2_P  = 1u << 29,
    STGTE_FLAG_MAC1_P  = 1u << 30
};
/* bit 31 does not fit a C11 enum constant (int) */
#define STGTE_FLAG_ERROR 0x80000000u

/* The divide RTPS/RTPT perform: min(0x1FFFF, H*0x20000/SZ3 rounded), via
 * the hardware's reciprocal table and Newton-Raphson step. Returns 0x1FFFF
 * and sets *overflow when h >= 2*sz3. Exposed for tests and for a future
 * higher-precision renderer path that wants to know what the GTE did. */
uint32_t stgte_divide(uint32_t h, uint32_t sz3, int *overflow);

/* Hook point for the future renderer (not used in M0): when non-null it is
 * called after each RTPS/RTPT vertex with the untruncated view-space
 * position (MAC1..3 before shift, i.e. 44-bit fixed point *4096) and the
 * FIFO slot it landed in (always 2). Kept out of the bit-exact path. */
typedef void (*StGteProjectHook)(int64_t x, int64_t y, int64_t z, int16_t sx, int16_t sy, uint16_t sz);
extern StGteProjectHook stgte_project_hook;

#ifdef __cplusplus
}
#endif

#endif /* ST_GTE_H */
