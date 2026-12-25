/*
 * Helpers the 3D emitters share (render_world.c, M2c; render_model.c, M2d). Host code.
 *
 * - The GTE's colour arithmetic, exact (port/gte/gte.c): NCCS, NCDS, DPCS on a light record
 *   (RGteLight: the light, colour, back and far colour registers), and the tints.
 * - The PS1 look's replay pieces: RTPS with the UNR divide and saturations (ps_rtp), NCLIP, the
 *   GPU's 11-bit vertex wrap and oversize-triangle drop (ps_emit), and RCpoly's subdivision with its
 *   culls and leaf order (ps_div3/ps_div4, port/gte/rcpoly.c).
 * - The modern path's camera-space faces: the 3D facing test and the emit (R_SPACE_VIEW, R_PRIM_FOG).
 */
#ifndef PORT_RENDER_MESH_H
#define PORT_RENDER_MESH_H

#include <stdint.h>

#include <port/render_world.h>
#include "render.h"

/* ---- the GTE's colour arithmetic ----------------------------------------------------------------- */

typedef struct {
    short llm[3][3];       /* light matrix */
    short lcm[3][3];       /* light colour matrix */
    int bk[3];             /* back colour (colour << 4) */
    int fc[3];             /* far colour (colour << 4) */
} RGteLight;

int64_t rg_clamp64(int64_t v, int64_t lo, int64_t hi);
/* NCCS/NCCT: the lit colour (lm = 1) */
void rg_nccs(const RGteLight *l, const RWorldVec *n, const uint8_t rgb[3], uint8_t out[3]);
/* NCDS/NCDT: lit, then depth-cued toward FC by ir0 (0..4096) */
void rg_ncds(const RGteLight *l, const RWorldVec *n, const uint8_t rgb[3], int ir0, uint8_t out[3]);
/* DPCS: a colour depth-cued toward FC by ir0 */
void rg_dpcs(const RGteLight *l, const uint8_t rgb[3], int ir0, uint8_t out[3]);
/* the drawers' tints (MESH_TINT_A: r = 3b, g = 2b, b <= 85; MESH_TINT_B: b = g = 3r, r <= 85) */
void rg_tint(int mode, uint8_t c[3]);

/* ---- the PS1 look ------------------------------------------------------------------------------- */

/* the GTE's RTPS/RTPT divide: min(0x1FFFF, H * 0x20000 / SZ3 rounded) */
unsigned rg_divide(unsigned h, unsigned sz3);

/* RTPS with a rotation and translation */
typedef struct {
    const short (*m)[3];
    const int *tr;
    unsigned h;
    int ofx, ofy;          /* 16.16 */
} PsXform;
void ps_rtp(const PsXform *x, int vx, int vy, int vz, int *sx, int *sy, unsigned *sz);

/* a transformed vertex as the face loops read it (MeshVertex: sxy, z and p, 16-bit each) */
typedef struct {
    short sx, sy, z, p;
} PsVertex;

/* the GTE's NCLIP */
int ps_nclip(const PsVertex *a, const PsVertex *b, const PsVertex *c);

/* one face's material and where its primitives go */
typedef struct {
    RDrawList *out;
    PsXform x;             /* for the subdivision's midpoints */
    int path, layer;       /* R_PATH_*, R_LAYER_* */
    int ot_key;
    r_u16 tpage, clut;
    int semi, raw, abr;
    int ofs_x, ofs_y;      /* the drawing offset: the GPU adds it and wraps the sum to 11 bits */
    int flat;              /* no texture */
    int gouraud;           /* (subdivision) the corners carry their own colours, else corner 0's */
} PsFace;

/* the material of a face: the CLUT and tpage halfwords, the code's raw and semi bits */
void ps_material(PsFace *f, r_u32 uv0_clut, r_u32 uv1_tpage, int code);
/* a primitive of n (3 or 4) corners as the GPU gets it; c holds n colours (gouraud) or one */
void ps_emit(const PsFace *f, int n, const int *x, const int *y, const uint8_t (*uv)[2], const uint8_t (*c)[3],
    int gouraud);

/* RCpoly's division vertex (port/gte/rcpoly.c RVECTOR) */
typedef struct {
    short vx, vy, vz;
    uint8_t u, v;
    uint8_t c[3];
    int sx, sy;
    uint32_t sz;
} DivVertex;

/* a corner: model-space vertex, its transformed vertex (sz = the short z), uv word and colour */
void ps_div_corner(DivVertex *d, const RWorldVec *v, const PsVertex *t, r_u16 uv, const uint8_t c[3]);
/* RCpolyGT3/FT3 and GT4/FT4 (f->gouraud) from the corners, ndiv 1..3 */
void ps_div3(const PsFace *f, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2);
void ps_div4(const PsFace *f, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2,
    const DivVertex *r3);

/* ---- modern: camera space ----------------------------------------------------------------------- */

typedef struct {
    float x, y, z;
} MVertex;

typedef struct {
    RDrawList *out;
    int path, layer;
    int fog;               /* R_PRIM_FOG */
    int ot_key;
    r_u16 tpage, clut;
    int semi, raw, abr;
    int ghost;             /* R_PRIM_GHOST: see-through and unlit (the first-person shield) */
    int no_ao;             /* R_PRIM_NO_AO: outside the ambient occlusion (ground items) */
    int flat;              /* no texture */
    int back;              /* R_PRIM_BACK: at the back of the table (RModelPart.fixed_key) */
} MFace;

/* the camera sees the front of the triangle (the sign of det[a b c]: the PS1's NCLIP > 0, from
 * camera space, correct across the eye plane too) */
double m_det(const MVertex *a, const MVertex *b, const MVertex *c);
void m_material(MFace *f, r_u32 uv0_clut, r_u32 uv1_tpage, int code);
void m_uv(uint8_t uv[2], r_u16 word);
void m_emit(const MFace *f, int n, const MVertex *const *v, const uint8_t (*uv)[2], const uint8_t (*c)[3], int gouraud);

#define PS_UV(word) ((r_u16)((word) & 0xffff))

#endif
