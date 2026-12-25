/*
 * Helpers the 3D emitters share (render_mesh.h): the GTE's colour arithmetic, the PS1 look's replay
 * pieces (RTPS, NCLIP, the GPU's vertex rules, RCpoly) and the modern camera-space emit. Moved out
 * of render_world.c (M2c) for the models (M2d). Host code.
 */
#include <math.h>
#include <string.h>

#include "render_mesh.h"

/* ---- the GTE's colour arithmetic (exact; port/gte/gte.c) ---------------------------------------- */

int64_t rg_clamp64(int64_t v, int64_t lo, int64_t hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

/* the light stages of NCS/NCCS/NCDS (lm = 1): IR = LLM * N, then IR = BK + LCM * IR */
static void light_ir(const RGteLight *l, const RWorldVec *n, int ir[3]) {
    int t[3], i;

    for (i = 0; i < 3; i++) {
        int64_t acc = (int64_t)l->llm[i][0] * n->x + (int64_t)l->llm[i][1] * n->y + (int64_t)l->llm[i][2] * n->z;

        t[i] = (int)rg_clamp64(acc >> 12, 0, 0x7fff);
    }
    for (i = 0; i < 3; i++) {
        int64_t acc = ((int64_t)l->bk[i] * 4096) + (int64_t)l->lcm[i][0] * t[0] + (int64_t)l->lcm[i][1] * t[1] +
                      (int64_t)l->lcm[i][2] * t[2];

        ir[i] = (int)rg_clamp64(acc >> 12, 0, 0x7fff);
    }
}

void rg_nccs(const RGteLight *l, const RWorldVec *n, const uint8_t rgb[3], uint8_t out[3]) {
    int ir[3], i;

    light_ir(l, n, ir);
    for (i = 0; i < 3; i++) {
        int64_t mac = ((int64_t)rgb[i] * ir[i] * 16) >> 12;

        out[i] = (uint8_t)rg_clamp64(mac >> 4, 0, 255);
    }
}

/* the depth-cue interpolation of NCDS/DPCS: in + (FC << 12 - in) * IR0, from 44-bit pre-shift values */
static void interpolate(const RGteLight *l, const int64_t in[3], int ir0, uint8_t out[3]) {
    int i;

    for (i = 0; i < 3; i++) {
        int64_t d = ((int64_t)l->fc[i] * 4096) - in[i];
        int64_t ir = rg_clamp64(d >> 12, -0x8000, 0x7fff);
        int64_t mac = (ir * ir0 + in[i]) >> 12;

        out[i] = (uint8_t)rg_clamp64(mac >> 4, 0, 255);
    }
}

void rg_ncds(const RGteLight *l, const RWorldVec *n, const uint8_t rgb[3], int ir0, uint8_t out[3]) {
    int ir[3], i;
    int64_t in[3];

    light_ir(l, n, ir);
    for (i = 0; i < 3; i++) {
        in[i] = (int64_t)rgb[i] * ir[i] * 16;
    }
    interpolate(l, in, ir0, out);
}

void rg_dpcs(const RGteLight *l, const uint8_t rgb[3], int ir0, uint8_t out[3]) {
    int64_t in[3];
    int i;

    for (i = 0; i < 3; i++) {
        in[i] = (int64_t)rgb[i] << 16;
    }
    interpolate(l, in, ir0, out);
}

void rg_tint(int mode, uint8_t c[3]) {
    if (mode & R_WORLD_TINT_A) {
        if (c[2] > 85) {
            c[2] = 85;
        }
        c[0] = (uint8_t)(c[2] * 3);
        c[1] = (uint8_t)(c[2] * 2);
    } else if (mode & R_WORLD_TINT_B) {
        if (c[0] > 85) {
            c[0] = 85;
        }
        c[2] = (uint8_t)(c[0] * 3);
        c[1] = (uint8_t)(c[0] * 3);
    }
}

/* ---- the PS1 look -------------------------------------------------------------------------------- */

/* port/gte/gte.c stgte_divide: through the UNR table and a Newton-Raphson step */
unsigned rg_divide(unsigned h, unsigned sz3) {
    static uint8_t table[0x101];
    static int ready;
    int z = 0;
    uint64_t n, d, u, q;

    h &= 0xffff;
    sz3 &= 0xffff;
    if (h >= sz3 * 2) {
        return 0x1ffff;
    }
    if (!ready) {
        int i;

        for (i = 0; i < 0x101; i++) {
            int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;

            table[i] = (uint8_t)(v < 0 ? 0 : v);
        }
        ready = 1;
    }
    while (!((sz3 << z) & 0x8000)) {
        z++;
    }
    n = (uint64_t)h << z;
    d = (uint64_t)sz3 << z;
    u = (uint64_t)table[(d - 0x7fc0) >> 7] + 0x101;
    d = (0x2000080 - d * u) >> 8;
    d = (0x0000080 + d * u) >> 8;
    q = (n * d + 0x8000) >> 16;
    return q > 0x1ffff ? 0x1ffff : (unsigned)q;
}

void ps_rtp(const PsXform *x, int vx, int vy, int vz, int *sx, int *sy, unsigned *sz) {
    int64_t acc[3];
    int ir1, ir2, i;
    unsigned q;

    for (i = 0; i < 3; i++) {
        acc[i] = ((int64_t)x->tr[i] * 4096) + (int64_t)x->m[i][0] * vx + (int64_t)x->m[i][1] * vy +
                 (int64_t)x->m[i][2] * vz;
    }
    ir1 = (int)rg_clamp64(acc[0] >> 12, -0x8000, 0x7fff);
    ir2 = (int)rg_clamp64(acc[1] >> 12, -0x8000, 0x7fff);
    *sz = (unsigned)rg_clamp64(acc[2] >> 12, 0, 0xffff);
    q = rg_divide(x->h, *sz);
    *sx = (int)rg_clamp64(((int64_t)q * ir1 + x->ofx) >> 16, -0x400, 0x3ff);
    *sy = (int)rg_clamp64(((int64_t)q * ir2 + x->ofy) >> 16, -0x400, 0x3ff);
}

int ps_nclip(const PsVertex *a, const PsVertex *b, const PsVertex *c) {
    int64_t v = (int64_t)a->sx * b->sy + (int64_t)b->sx * c->sy + (int64_t)c->sx * a->sy - (int64_t)a->sx * c->sy -
                (int64_t)b->sx * a->sy - (int64_t)c->sx * b->sy;

    return (int)(int32_t)v;
}

void ps_material(PsFace *f, r_u32 uv0_clut, r_u32 uv1_tpage, int code) {
    f->clut = (r_u16)(uv0_clut >> 16);
    f->tpage = (r_u16)(uv1_tpage >> 16);
    f->raw = code & 1;
    f->semi = (code & 2) != 0;
    f->abr = (f->tpage >> 5) & 3;
}

/* the GPU skips a triangle whose bounding box is 1024 or more pixels wide or 512 or more high
 * (port/gpu/raster.c), so a quad may lose a half */
static int too_large(const int *x, const int *y, int a, int b, int c) {
    int x0 = x[a], x1 = x[a], y0 = y[a], y1 = y[a];

    x0 = x[b] < x0 ? x[b] : x0;
    x0 = x[c] < x0 ? x[c] : x0;
    x1 = x[b] > x1 ? x[b] : x1;
    x1 = x[c] > x1 ? x[c] : x1;
    y0 = y[b] < y0 ? y[b] : y0;
    y0 = y[c] < y0 ? y[c] : y0;
    y1 = y[b] > y1 ? y[b] : y1;
    y1 = y[c] > y1 ? y[c] : y1;
    return x1 - x0 >= 1024 || y1 - y0 >= 512;
}

static void put(const PsFace *f, int n, const int *idx, const int *x, const int *y, const uint8_t (*uv)[2],
    const uint8_t (*c)[3], int gouraud) {
    RPrim *p = render_list_add(f->out, f->path);
    int k;

    if (p == NULL) {
        return;
    }
    p->flags = (f->flat ? 0 : R_PRIM_TEXTURED) | (n == 4 ? R_PRIM_QUAD : 0) | (gouraud ? R_PRIM_GOURAUD : 0) |
               (f->raw ? R_PRIM_RAW : 0) | (f->semi ? R_PRIM_SEMI : 0);
    p->space = R_SPACE_SCREEN;
    p->layer = (r_u8)f->layer;
    p->abr = (r_u8)f->abr;
    p->tpage = f->tpage;
    p->clut = f->clut;
    p->ot_key = f->ot_key;
    for (k = 0; k < n; k++) {
        RVertex *v = &p->v[k];
        int i = idx[k];

        v->x = (float)x[i];
        v->y = (float)y[i];
        v->z = 0.0f;
        v->u = (float)uv[i][0];
        v->v = (float)uv[i][1];
        v->r = c[gouraud ? i : 0][0]; /* (a flat face has one colour) */
        v->g = c[gouraud ? i : 0][1];
        v->b = c[gouraud ? i : 0][2];
        v->a = 0;
    }
}

void ps_emit(const PsFace *f, int n, const int *x, const int *y, const uint8_t (*uv)[2], const uint8_t (*c)[3],
    int gouraud) {
    static const int tri0[3] = { 0, 1, 2 }, tri1[3] = { 1, 2, 3 }, quad[4] = { 0, 1, 2, 3 };
    int wx[4] = { 0, 0, 0, 0 }, wy[4] = { 0, 0, 0, 0 }, k, big0, big1;

    /* the GPU's vertex: (the coordinate + the drawing offset) as an 11-bit signed number, so a corner the GTE
     * saturated far off screen can wrap to the other side in one of the two buffers (port/gpu/gp0.c) */
    for (k = 0; k < n; k++) {
        wx[k] = (int)((unsigned)(x[k] + f->ofs_x) << 21) / (1 << 21) - f->ofs_x;
        wy[k] = (int)((unsigned)(y[k] + f->ofs_y) << 21) / (1 << 21) - f->ofs_y;
    }
    x = wx;
    y = wy;
    big0 = too_large(x, y, 0, 1, 2);
    big1 = n == 4 && too_large(x, y, 1, 2, 3);

    if (n == 4 && !big0 && !big1) {
        put(f, 4, quad, x, y, uv, c, gouraud);
        return;
    }
    if (!big0) {
        put(f, 3, tri0, x, y, uv, c, gouraud);
    }
    if (n == 4 && !big1) {
        put(f, 3, tri1, x, y, uv, c, gouraud);
    }
}

/* RCpoly's cull: all corners nearer than H/2, or all off one side of the 320x240 window */
static int div_culled(const PsFace *f, const DivVertex *const *r, int n) {
    int32_t h2 = (int32_t)(int16_t)f->x.h >> 1;
    int32_t ofx = f->x.ofx >> 16, ofy = f->x.ofy >> 16;
    int i, all;

    for (all = 1, i = 0; i < n; i++) {
        all &= r[i]->sz < (uint32_t)h2;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= ofx + 160 < r[i]->sx;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= r[i]->sx < ofx - 160;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= ofy + 120 < r[i]->sy;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= r[i]->sy < ofy - 120;
    }
    return all;
}

static short mid16(short a, short b) {
    return (short)(((int)a + b) >> 1);
}
static uint8_t mid8(uint8_t a, uint8_t b) {
    return (uint8_t)((a + b) >> 1);
}

static void div_mid(const PsFace *f, DivVertex *m, const DivVertex *a, const DivVertex *b, int project) {
    int k;
    unsigned sz;

    m->vx = mid16(a->vx, b->vx);
    m->vy = mid16(a->vy, b->vy);
    m->vz = mid16(a->vz, b->vz);
    m->u = mid8(a->u, b->u);
    m->v = mid8(a->v, b->v);
    for (k = 0; k < 3; k++) {
        m->c[k] = mid8(a->c[k], b->c[k]);
    }
    ps_rtp(&f->x, m->vx, m->vy, m->vz, &m->sx, &m->sy, &sz);
    if (project) {
        m->sz = sz;
    }
}

static void div_emit(const PsFace *f, int n, const DivVertex *const *r) {
    int x[4], y[4], k;
    uint8_t uv[4][2], c[4][3];

    for (k = 0; k < n; k++) {
        x[k] = r[k]->sx;
        y[k] = r[k]->sy;
        uv[k][0] = r[k]->u;
        uv[k][1] = r[k]->v;
        memcpy(c[k], r[k]->c, 3);
    }
    ps_emit(f, n, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, f->gouraud);
}

/* DIVGT3A/DIVFT3A: four triangles per level */
static void div3(const PsFace *f, int d, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2) {
    const DivVertex *corner[3] = { r0, r1, r2 };
    DivVertex r01, r12, r20;
    int leaf = d + 1 == ndiv || d + 1 >= 5;

    if (div_culled(f, corner, 3)) {
        return;
    }
    div_mid(f, &r01, r0, r1, !leaf);
    div_mid(f, &r12, r1, r2, !leaf);
    div_mid(f, &r20, r2, r0, !leaf);
    if (leaf) {
        const DivVertex *t0[3] = { r1, &r12, &r01 }, *t1[3] = { &r01, &r12, &r20 }, *t2[3] = { r0, &r01, &r20 },
                        *t3[3] = { r2, &r20, &r12 };

        div_emit(f, 3, t0);
        div_emit(f, 3, t1);
        div_emit(f, 3, t2);
        div_emit(f, 3, t3);
        return;
    }
    div3(f, d + 1, ndiv, r0, &r01, &r20);
    div3(f, d + 1, ndiv, r1, &r12, &r01);
    div3(f, d + 1, ndiv, r2, &r20, &r12);
    div3(f, d + 1, ndiv, &r01, &r12, &r20);
}

/* DIVGT4A/DIVFT4A: four quads per level (corners 0..3, 3 opposite 0) */
static void div4(const PsFace *f, int d, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2,
    const DivVertex *r3) {
    const DivVertex *corner[4] = { r0, r1, r2, r3 };
    DivVertex r01, r02, r31, r32, rc;
    int k;

    if (div_culled(f, corner, 4)) {
        return;
    }
    div_mid(f, &r01, r0, r1, 1);
    div_mid(f, &r02, r0, r2, 1);
    div_mid(f, &r31, r3, r1, 1);
    div_mid(f, &r32, r3, r2, 1);
    rc.vx = (short)(((int)r0->vx + r1->vx + r3->vx + r2->vx) >> 2);
    rc.vy = (short)(((int)r0->vy + r1->vy + r3->vy + r2->vy) >> 2);
    rc.vz = (short)(((int)r0->vz + r1->vz + r3->vz + r2->vz) >> 2);
    rc.u = (uint8_t)((r0->u + r1->u + r3->u + r2->u) >> 2);
    rc.v = (uint8_t)((r0->v + r1->v + r3->v + r2->v) >> 2);
    for (k = 0; k < 3; k++) {
        rc.c[k] = (uint8_t)((r0->c[k] + r1->c[k] + r3->c[k] + r2->c[k]) >> 2);
    }
    ps_rtp(&f->x, rc.vx, rc.vy, rc.vz, &rc.sx, &rc.sy, &rc.sz);
    if (d + 1 == ndiv || d + 1 >= 5) {
        const DivVertex *q0[4] = { r0, &r01, &r02, &rc }, *q1[4] = { r1, &r31, &r01, &rc },
                        *q2[4] = { r2, &r02, &r32, &rc }, *q3[4] = { r3, &r32, &r31, &rc };

        div_emit(f, 4, q0);
        div_emit(f, 4, q1);
        div_emit(f, 4, q2);
        div_emit(f, 4, q3);
        return;
    }
    div4(f, d + 1, ndiv, r0, &r01, &r02, &rc);
    div4(f, d + 1, ndiv, r1, &r31, &r01, &rc);
    div4(f, d + 1, ndiv, r2, &r02, &r32, &rc);
    div4(f, d + 1, ndiv, r3, &r32, &r31, &rc);
}

void ps_div3(const PsFace *f, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2) {
    div3(f, 0, ndiv, r0, r1, r2);
}

void ps_div4(const PsFace *f, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2,
    const DivVertex *r3) {
    div4(f, 0, ndiv, r0, r1, r2, r3);
}

void ps_div_corner(DivVertex *d, const RWorldVec *v, const PsVertex *t, r_u16 uv, const uint8_t c[3]) {
    d->vx = v->x;
    d->vy = v->y;
    d->vz = v->z;
    d->u = (uint8_t)(uv & 0xff);
    d->v = (uint8_t)(uv >> 8);
    memcpy(d->c, c, 3);
    d->sx = t->sx;
    d->sy = t->sy;
    d->sz = (uint32_t)(int32_t)t->z; /* div.rN.sz = vN->z: a short into the RVECTOR's word */
}

/* ---- modern: camera space, perspective, depth, fog per pixel ------------------------------------- */

double m_det(const MVertex *a, const MVertex *b, const MVertex *c) {
    return (double)a->x * ((double)b->y * c->z - (double)b->z * c->y) -
           (double)a->y * ((double)b->x * c->z - (double)b->z * c->x) +
           (double)a->z * ((double)b->x * c->y - (double)b->y * c->x);
}

void m_material(MFace *f, r_u32 uv0_clut, r_u32 uv1_tpage, int code) {
    f->clut = (r_u16)(uv0_clut >> 16);
    f->tpage = (r_u16)(uv1_tpage >> 16);
    f->raw = code & 1;
    f->semi = (code & 2) != 0;
    f->abr = (f->tpage >> 5) & 3;
}

void m_uv(uint8_t uv[2], r_u16 word) {
    uv[0] = (uint8_t)(word & 0xff);
    uv[1] = (uint8_t)(word >> 8);
}

void m_emit(const MFace *f, int n, const MVertex *const *v, const uint8_t (*uv)[2], const uint8_t (*c)[3], int gouraud) {
    RPrim *p = render_list_add(f->out, f->path);
    int k;

    if (p == NULL) {
        return;
    }
    p->flags = (f->flat ? 0 : R_PRIM_TEXTURED) | (f->back ? R_PRIM_BACK : 0) | (f->fog ? R_PRIM_FOG : 0) | (n == 4 ? R_PRIM_QUAD : 0) |
               (gouraud ? R_PRIM_GOURAUD : 0) | (f->raw ? R_PRIM_RAW : 0) | (f->semi || f->ghost ? R_PRIM_SEMI : 0) | (f->ghost ? R_PRIM_GHOST : 0) |
               (f->no_ao ? R_PRIM_NO_AO : 0);
    p->space = R_SPACE_VIEW;
    p->layer = (r_u8)f->layer;
    p->abr = (r_u8)(f->ghost ? 0 : f->abr);
    p->tpage = f->tpage;
    p->clut = f->clut;
    p->ot_key = f->ot_key;
    for (k = 0; k < n; k++) {
        RVertex *o = &p->v[k];

        o->x = v[k]->x;
        o->y = v[k]->y;
        o->z = v[k]->z;
        o->u = (float)uv[k][0];
        o->v = (float)uv[k][1];
        /* a ghost (the transparent shield) is not lit: 128 is the texture as it is, with no highlights */
        o->r = f->ghost ? 128 : c[gouraud ? k : 0][0];
        o->g = f->ghost ? 128 : c[gouraud ? k : 0][1];
        o->b = f->ghost ? 128 : c[gouraud ? k : 0][2];
        o->a = 0;
    }
}
