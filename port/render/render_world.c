/*
 * The native world (M2c): the R_EMIT_WORLD emitter (port/include/port/render_world.h; recorded by
 * game/render/st_render_world.c). docs/M2_WORLD.md is the guide. Host code.
 *
 * Two ways to draw the same record:
 *
 * - Modern (default): each visible block's faces once, in camera space (R_SPACE_VIEW) from the
 *   model-space vertices, the block's quarter turn and the camera, in float: the GPU projects them
 *   with perspective-correct texturing, a depth buffer and near-plane clipping. No subdivision (it
 *   only hid affine warping), no near-face drop, back faces culled in 3D. The light is retail's,
 *   per face (FT) or corner (GT), computed with the GTE's integer NCCS; the depth cue (fog) and the
 *   tints are retail's formulas per pixel (R_PRIM_FOG, RFog), on every block, so the bands retail
 *   switched between (fogged near drawers, unfogged far ones) no longer pop.
 *
 * - PS1 look (--ps1-look, and the comparison with the oracle): a replay of the retail drawers in
 *   integer arithmetic, so the picture matches the oracle: the GTE's RTPT (with its UNR divide and
 *   saturations) on the recorded camera translations, world_project_parts' depth-cue values (with
 *   their 16-bit wraps and the RTPS-only cap), the eight face drawers' culling, OT keys, lighting
 *   (NCCS, NCCT, NCDS, DPCS) and tints, the RCpoly subdivision of large near faces, and the GPU's
 *   oversize-triangle drop. The faces come out as screen-space primitives in the drawers' order.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <port/render_world.h>
#include "render_mesh.h"
#include "../gte/gte.h"

/* ---- the record ------------------------------------------------------------------------------- */

typedef struct {
    const RWorldView *w;
    const unsigned char *base;
    const RWorldBlock *blocks;
    const RWorldMesh *meshes;
} World;

static int world_open(const RChunk *chunk, World *o) {
    const RWorldView *w = render_chunk_payload(chunk);

    if (chunk->size < sizeof *w || w->size > chunk->size) {
        return 0;
    }
    o->w = w;
    o->base = (const unsigned char *)w;
    o->blocks = (const RWorldBlock *)(const void *)(o->base + w->blocks);
    o->meshes = (const RWorldMesh *)(const void *)(o->base + w->meshes);
    return 1;
}

static const RWorldVec *mesh_vertex(const World *o, const RWorldMesh *m, unsigned offset) {
    return (const RWorldVec *)(const void *)(o->base + m->vertices + offset);
}

static const RWorldVec *mesh_normal(const World *o, const RWorldMesh *m, unsigned offset) {
    static const RWorldVec none = { 0, 0, 0, 0 };

    if (offset + 8u > (unsigned)m->n_normals * 8u) {
        return &none;
    }
    return (const RWorldVec *)(const void *)(o->base + m->normals + offset);
}

/* the face arrays, in the record's order (FT3, FT4, GT3, GT4) */
static const RWorldFT3 *faces_ft3(const World *o, const RWorldMesh *m) {
    return (const RWorldFT3 *)(const void *)(o->base + m->faces);
}
static const RWorldFT4 *faces_ft4(const World *o, const RWorldMesh *m) {
    return (const RWorldFT4 *)(const void *)(faces_ft3(o, m) + m->n_ft3);
}
static const RWorldGT3 *faces_gt3(const World *o, const RWorldMesh *m) {
    return (const RWorldGT3 *)(const void *)(faces_ft4(o, m) + m->n_ft4);
}
static const RWorldGT4 *faces_gt4(const World *o, const RWorldMesh *m) {
    return (const RWorldGT4 *)(const void *)(faces_gt3(o, m) + m->n_gt3);
}

/* the GTE's lighting per quarter turn (the light matrix turns with the block) */
static void world_lights(const RWorldView *w, RGteLight lights[4]) {
    int t;

    for (t = 0; t < 4; t++) {
        memcpy(lights[t].llm, w->llm[t], sizeof lights[t].llm);
        memcpy(lights[t].lcm, w->lcm, sizeof lights[t].lcm);
        memcpy(lights[t].bk, w->bk, sizeof lights[t].bk);
        memcpy(lights[t].fc, w->fc, sizeof lights[t].fc);
    }
}

/* ---- the PS1 look: the retail drawers replayed ---------------------------------------------------- */

static PsVertex *ps_verts;
static int ps_cap;

/* z_max and the OT key of a face, as the drawers compute them; 0: culled (z_ot >= 4096 or < 4) */
static int ps_ot_key(const PsVertex *const *v, int n, int depth_bias, int *key) {
    int z_max = v[0]->z, k;

    for (k = 1; k < n; k++) {
        if (z_max < v[k]->z) {
            z_max = v[k]->z;
        }
    }
    *key = (z_max >> 5) + depth_bias;
    return !(*key >= 4096 || *key < 4);
}

/* the blocks and the camera the replay draws: the record's, or (the PS1 look between the ticks) the picture's */
typedef struct {
    const RWorldBlock *blocks;
    int n;
    const short (*quarter)[3][3];
} PsView;

static void ps_world(const World *o, const PsView *pview, const RFrame *frame, RDrawList *out) {
    const RWorldView *w = o->w;
    int n = pview->n, i, total = 0, pass;
    int *first = NULL;
    static int *firsts;
    static int firsts_cap;
    PsFace f;
    RGteLight lights[4];

    /* world_project_parts: every block's vertices */
    if (n > firsts_cap) {
        int *p = realloc(firsts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        firsts = p;
        firsts_cap = n;
    }
    first = firsts;
    for (i = 0; i < n; i++) {
        first[i] = total;
        total += o->meshes[pview->blocks[i].mesh].n_vertices;
    }
    if (total > ps_cap) {
        PsVertex *p = realloc(ps_verts, (size_t)total * sizeof *p);

        if (p == NULL) {
            return;
        }
        ps_verts = p;
        ps_cap = total;
    }
    memset(&f, 0, sizeof f);
    world_lights(w, lights);
    f.out = out;
    f.path = R_PATH_WORLD;
    f.layer = R_LAYER_SCENE;
    f.gouraud = 1;
    f.x.h = stgte_scaled_h((uint16_t)w->h); /* the field of view */
    f.x.ofx = w->ofx;
    f.x.ofy = w->ofy;
    f.ofs_x = frame != NULL ? frame->draw_ofs_x : 0;
    f.ofs_y = frame != NULL ? frame->draw_ofs_y : 0;
    for (i = 0; i < n; i++) {
        const RWorldBlock *b = &pview->blocks[i];
        const RWorldMesh *m = &o->meshes[b->mesh];
        int nv = m->n_vertices, k, near = w->depth_cue_near, far = w->depth_cue_far;

        f.x.m = (const short(*)[3])pview->quarter[b->turn & 3];
        f.x.tr = b->trans;
        for (k = 0; k < nv; k++) {
            const RWorldVec *v = mesh_vertex(o, m, (unsigned)k * 8u);
            PsVertex *t = &ps_verts[first[i] + k];
            int sx, sy, p;
            unsigned sz;

            ps_rtp(&f.x, v->x, v->y, v->z, &sx, &sy, &sz);
            t->sx = (short)sx;
            t->sy = (short)sy;
            t->z = (short)sz;
            p = near != far ? (int)(((int32_t)((uint32_t)(t->z - near) << 12)) / (far - near)) : 0;
            t->p = (short)p;
            /* the RTPS remainder (the last n_vertices % 3) is also capped at 4065 */
            if (k >= nv - nv % 3 && t->p > 4065) {
                t->p = 4065;
            }
            if (t->p < 0) {
                t->p = 0;
            }
        }
    }

    /* the drawers, in world_draw's order: FT3, FT4, GT3, GT4 far, then the same near; each walks
     * the visible list from its end */
    for (pass = 0; pass < 8; pass++) {
        int near_pass = pass >= 4, kind = pass & 3;

        for (i = n - 1; i >= 0; i--) {
            const RWorldBlock *b = &pview->blocks[i];
            const RWorldMesh *m = &o->meshes[b->mesh];
            const PsVertex *pv = &ps_verts[first[i]];
            int turn = b->turn & 3, k;

            if (((b->draw_flags & 3) != 0) != near_pass) {
                continue;
            }
            f.x.m = (const short(*)[3])pview->quarter[turn];
            f.x.tr = b->trans;
#define PV(index) ((const PsVertex *)(const void *)((const unsigned char *)pv + (index)))
#define MV(index) mesh_vertex(o, m, (index))
#define NV(index) mesh_normal(o, m, (index))
            if (kind == 0) {
                const RWorldFT3 *fc = faces_ft3(o, m);

                for (k = 0; k < m->n_ft3; k++, fc++) {
                    const PsVertex *v[3] = { PV(fc->i0), PV(fc->i1), PV(fc->i2) };
                    int x[3], y[3], j, opz = ps_nclip(v[0], v[1], v[2]);
                    uint8_t uv[3][2], c[3][3], lit[3];

                    if (opz <= 0 || !ps_ot_key(v, 3, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 3; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    rg_nccs(&lights[turn], NV(fc->normal), w->rgb, lit);
                    if (!near_pass) {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                        continue;
                    }
                    for (j = 0; j < 3; j++) {
                        rg_dpcs(&lights[0], lit, v[j]->p, c[j]);
                        rg_tint(w->mode, c[j]);
                    }
                    if (opz > 16384) {
                        DivVertex d[3];
                        int ndiv = opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
                        const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };
                        r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };

                        for (j = 0; j < 3; j++) {
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div3(&f, ndiv, &d[0], &d[1], &d[2]);
                    } else {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            } else if (kind == 1) {
                const RWorldFT4 *fc = faces_ft4(o, m);

                for (k = 0; k < m->n_ft4; k++, fc++) {
                    const PsVertex *v[4] = { PV(fc->i0), PV(fc->i1), PV(fc->i2), PV(fc->i3) };
                    int x[4], y[4], j, opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]);
                    uint8_t uv[4][2], c[4][3], lit[3];

                    if ((opz <= 0 && opz2 >= 0) || !ps_ot_key(v, 4, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 4; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    uv[3][0] = (uint8_t)fc->uv3;
                    uv[3][1] = (uint8_t)(fc->uv3 >> 8);
                    rg_nccs(&lights[turn], NV(fc->normal), w->rgb, lit);
                    if (!near_pass) {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                        continue;
                    }
                    for (j = 0; j < 4; j++) {
                        rg_dpcs(&lights[0], lit, v[j]->p, c[j]);
                        rg_tint(w->mode, c[j]);
                    }
                    if (opz > 16384 || opz2 < -16384) {
                        DivVertex d[4];
                        int ndiv = (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1; /* (FT4 near stops at 2) */
                        const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };
                        r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };

                        for (j = 0; j < 4; j++) {
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div4(&f, ndiv, &d[0], &d[1], &d[2], &d[3]);
                    } else {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            } else if (kind == 2) {
                const RWorldGT3 *fc = faces_gt3(o, m);

                for (k = 0; k < m->n_gt3; k++, fc++) {
                    const PsVertex *v[3] = { PV(fc->i0), PV(fc->i1), PV(fc->i2) };
                    const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
                    int x[3], y[3], j, opz = ps_nclip(v[0], v[1], v[2]);
                    uint8_t uv[3][2], c[3][3];

                    if (opz <= 0 || !ps_ot_key(v, 3, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 3; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                        if (near_pass) {
                            rg_ncds(&lights[turn], nv[j], w->rgb, v[j]->p, c[j]);
                            rg_tint(w->mode, c[j]);
                        } else {
                            rg_nccs(&lights[turn], nv[j], w->rgb, c[j]);
                        }
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    if (near_pass && opz > 16384) {
                        DivVertex d[3];
                        int ndiv = opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
                        const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };
                        r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };

                        for (j = 0; j < 3; j++) {
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div3(&f, ndiv, &d[0], &d[1], &d[2]);
                    } else {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            } else {
                const RWorldGT4 *fc = faces_gt4(o, m);

                for (k = 0; k < m->n_gt4; k++, fc++) {
                    const PsVertex *v[4] = { PV(fc->i0), PV(fc->i1), PV(fc->i2), PV(fc->i3) };
                    const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
                    int x[4], y[4], j, opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]);
                    uint8_t uv[4][2], c[4][3];

                    if ((opz <= 0 && opz2 >= 0) || !ps_ot_key(v, 4, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 4; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                        if (near_pass) {
                            rg_ncds(&lights[turn], nv[j], w->rgb, v[j]->p, c[j]);
                            rg_tint(w->mode, c[j]);
                        } else {
                            rg_nccs(&lights[turn], nv[j], w->rgb, c[j]);
                        }
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    uv[3][0] = (uint8_t)fc->uv3;
                    uv[3][1] = (uint8_t)(fc->uv3 >> 8);
                    if (near_pass && (opz > 16384 || opz2 < -16384)) {
                        DivVertex d[4];
                        int ndiv = (opz > 0x10000 || opz2 < -0x10000) ? 3 : (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1;
                        const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };
                        r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };

                        for (j = 0; j < 4; j++) {
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div4(&f, ndiv, &d[0], &d[1], &d[2], &d[3]);
                    } else {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            }
#undef PV
#undef MV
#undef NV
        }
    }
}

/* ---- modern: camera space, perspective, depth, fog per pixel -------------------------------------- */

static MVertex *m_verts;
static int m_cap;

static int m_ot_key(const MVertex *const *v, int n, int depth_bias) {
    float z = v[0]->z;
    int k;

    for (k = 1; k < n; k++) {
        z = v[k]->z > z ? v[k]->z : z;
    }
    return ((int)floorf(z) >> 5) + depth_bias;
}

/* the blocks modern draws: retail's, and with the extended draw distance (draw_distance > 1) the
 * potentially visible ones it did not draw that lie within the extended range: retail's measure
 * (vis_cull_by_range: squared 2048-unit steps from the eye to the block's corner, against
 * (depth_cue_far / 2048 + 2) squared) with the depth cue's far distance scaled */
typedef struct {
    const World *o;        /* M2h: the record the block comes from (the latest, or the previous one's blocks the
                              interpolated camera sees) */
    int i;
} Sel;
static Sel *sel;
static int sel_cap;

/* M2g: whether a block lies at least partly inside the native view: the PS1's 4:3 screen widened to
 * `wide` (Hor+, around the screen's centre) and the near plane. A sphere around the block's mesh, in camera
 * space, against the frustum's planes (conservative: only blocks wholly outside one plane are dropped). `nearest`: the
 * depth it begins at */
static int block_in_view(const World *o, const RCamera *cam, const RWorldBlock *b, float wide, double *nearest) {
    const RWorldView *w = o->w;
    const RWorldMesh *m = &o->meshes[b->mesh];
    const double (*q)[3] = cam->q[b->turn & 3];
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 }, c[3], d[3], t[3], r = 0.0;
    double h = w->h > 0 ? (double)stgte_scaled_h((uint16_t)w->h) : 300.0;
    double ox = (double)w->ofx / 65536.0, oy = (double)w->ofy / 65536.0;
    double sx[2], sy[2];
    int k, a;

    if (m->n_vertices == 0) {
        return 0;
    }
    for (k = 0; k < m->n_vertices; k++) {
        const RWorldVec *v = mesh_vertex(o, m, (unsigned)k * 8u);
        double p[3] = { v->x, v->y, v->z };

        for (a = 0; a < 3; a++) {
            lo[a] = p[a] < lo[a] ? p[a] : lo[a];
            hi[a] = p[a] > hi[a] ? p[a] : hi[a];
        }
    }
    for (a = 0; a < 3; a++) {
        c[a] = (lo[a] + hi[a]) * 0.5;
        r += (hi[a] - lo[a]) * (hi[a] - lo[a]) * 0.25;
        d[a] = (double)b->cell[a] - cam->eye[a];
    }
    r = sqrt(r) + 64.0;
    for (a = 0; a < 3; a++) {
        t[a] = cam->t[a] + (cam->r[a][0] * d[0] + cam->r[a][1] * d[1] + cam->r[a][2] * d[2] + q[a][0] * c[0] +
                               q[a][1] * c[1] + q[a][2] * c[2]);
    }
    *nearest = t[2] - r;
    if (t[2] + r < 16.0) {
        return 0; /* behind the near plane */
    }
    /* the screen's edges as slopes x/z, y/z: x in 160 -+ 160 * wide (the picture's centre stays at 160) */
    sx[0] = (160.0 - 160.0 * wide - ox) / h;
    sx[1] = (160.0 + 160.0 * wide - ox) / h;
    sy[0] = (0.0 - oy) / h;
    sy[1] = (240.0 - oy) / h;
    /* a plane x = s z, its inside x >= s z (left) or x <= s z (right): the signed distance against r */
    if ((t[0] - sx[0] * t[2]) / sqrt(1.0 + sx[0] * sx[0]) < -r || (sx[1] * t[2] - t[0]) / sqrt(1.0 + sx[1] * sx[1]) < -r ||
            (t[1] - sy[0] * t[2]) / sqrt(1.0 + sy[0] * sy[0]) < -r || (sy[1] * t[2] - t[1]) / sqrt(1.0 + sy[1] * sy[1]) < -r) {
        return 0;
    }
    return 1;
}

/* the extra blocks are added when they lie within the range and the view; `seen` marks the identities chosen */
static unsigned char seen[65536 / 8];

static int add_block(int n, const World *o, int i) {
    sel[n].o = o;
    sel[n].i = i;
    seen[o->blocks[i].id >> 3] |= (unsigned char)(1u << (o->blocks[i].id & 7));
    return n + 1;
}

static int block_seen(const RWorldBlock *b) {
    return (seen[b->id >> 3] >> (b->id & 7)) & 1;
}

/* the Shadow Tower's shaft with seamless doors: the record has blocks of its other sections (game/st_shaft.c) */
static int in_shaft(const World *o) {
    int i = o->w->n_blocks, end = i + o->w->n_extra;

    while (i < end && o->blocks[i].id < 512) {
        i++;
    }
    return i < end;
}

/* the blocks modern draws: retail's (the latest tick's); with the extended draw distance or a wider view
 * the PVS blocks it did not draw that are in range and view; M2h, when the camera interpolates: those seen
 * from the picture's camera, and the previous tick's blocks the latest did not draw (they are static: one
 * pairs by its vis_records index).
 * Seen as far as the fog (docs/M2_2D.md section 4): `fog_far` > 0, at any draw distance. Retail's range is measured to a
 * block's corner, in a straight line, and the fog by the depth in the picture: a long hall's walls at the picture's edges,
 * a cave's rocks and the tower's large blocks come into view before the fog has covered them, popping in. A block is drawn
 * until all of it is past that depth: with Reduce Pop-In (draw_to_fog), and always with a seamless door open or down the
 * Shadow Tower's shaft (`fog_far` 0: retail's range, scaled by the draw distance) */
static int select_blocks(const World *o, const World *po, const RCamera *cam, int moved, float draw_distance,
    float wide, double fog_far) {
    const RWorldView *w = o->w;
    /* a wider field of view (scale below 1) also sees past retail's wedge */
    int more = draw_distance > 1.0f || wide > 1.0001f || moved || stgte_h_scale < 1.0;
    int total = w->n_blocks + w->n_extra, n = 0, i, pass;
    long r, range;
    double nearest;

    if (po != NULL) {
        total += po->w->n_blocks + po->w->n_extra;
    }
    if (total > sel_cap) {
        Sel *p = realloc(sel, (size_t)total * sizeof *p);

        if (p == NULL) {
            return 0;
        }
        sel = p;
        sel_cap = total;
    }
    memset(seen, 0, sizeof seen);
    for (i = 0; i < w->n_blocks; i++) {
        n = add_block(n, o, i);
    }
    r = (long)((double)w->depth_cue_far * draw_distance) / 2048 + 2;
    range = r * r;
    for (pass = 0; pass < 2; pass++) {
        const World *src = pass == 0 ? o : po;
        int first = pass == 0 ? src->w->n_blocks : 0, end;

        if (src == NULL) {
            continue;
        }
        end = src->w->n_blocks + src->w->n_extra;
        for (i = first; i < end; i++) {
            const RWorldBlock *b = &src->blocks[i];
            long dx = (long)floor(((double)b->cell[0] - cam->eye[0]) / 2048.0);
            long dy = (long)floor(((double)b->cell[1] - cam->eye[1]) / 2048.0);
            long dz = (long)floor(((double)b->cell[2] - cam->eye[2]) / 2048.0);

            if (cam->exact) {
                /* (the tick's own camera: retail's integer measure, as M2e/M2g chose them) */
                dx = (b->cell[0] - w->eye[0]) / 2048;
                dy = (b->cell[1] - w->eye[1]) / 2048;
                dz = (b->cell[2] - w->eye[2]) / 2048;
            }
            if (!more && fog_far <= 0.0) {
                continue;
            }
            if (block_seen(b) || b->mesh >= src->w->n_meshes) {
                continue;
            }
            /* M2g: within the range, and inside the native view (the widescreen picture sees past retail's wedge) */
            if ((fog_far > 0.0 || dx * dx + dy * dy + dz * dz <= range) &&
                    block_in_view(src, cam, b, wide > 1.0f ? wide : 1.0f, &nearest) &&
                    (fog_far <= 0.0 || nearest <= fog_far)) {
                n = add_block(n, src, i);
            }
        }
    }
    return n;
}

/* ---- lighting: smooth shading (docs/M2_LIGHTING.md) ------------------------------------------------ */

/* Retail lights an FT face with one normal: a round pillar or a cave wall built of FT facets shows one flat
 * brightness per facet, distinct steps around the curve. Modern with smooth_shading gives each FT corner the
 * average of the normals of the FT faces that meet at its position (in the same mesh) and lie within 50 degrees
 * of the face's own, then lights the corners with the same integer NCCS and draws the face Gouraud. Coplanar
 * neighbours have the same normal (floors, flat walls: unchanged); creases sharper than 50 degrees (boxes,
 * steps, door frames) keep their hard edge */
#define SMOOTH_COS 0.6428 /* cos 50 degrees */

static RWorldVec *sm_out;
static int sm_out_cap;
static int *sm_order, *sm_canon, *sm_start, *sm_list;
static int sm_order_cap, sm_canon_cap, sm_start_cap, sm_list_cap;
static double (*sm_fn)[3];
static int sm_fcap;
static const RWorldVec *sm_sort_v;

static int sm_cmp(const void *a, const void *b) {
    const RWorldVec *p = &sm_sort_v[*(const int *)a], *q = &sm_sort_v[*(const int *)b];

    if (p->x != q->x) {
        return p->x < q->x ? -1 : 1;
    }
    if (p->y != q->y) {
        return p->y < q->y ? -1 : 1;
    }
    if (p->z != q->z) {
        return p->z < q->z ? -1 : 1;
    }
    return *(const int *)a - *(const int *)b;
}

static int sm_grow(void **p, int *cap, int n, size_t size) {
    if (n > *cap) {
        void *q = realloc(*p, (size_t)n * size);

        if (q == NULL) {
            return -1;
        }
        *p = q;
        *cap = n;
    }
    return 0;
}

/* the vertex index of FT face f's corner c (FT3 first, then FT4) */
static int sm_corner(const World *o, const RWorldMesh *m, int f, int c) {
    if (f < m->n_ft3) {
        const RWorldFT3 *fc = &faces_ft3(o, m)[f];
        const r_u16 idx[3] = { fc->i0, fc->i1, fc->i2 };

        return idx[c] / 8;
    } else {
        const RWorldFT4 *fc = &faces_ft4(o, m)[f - m->n_ft3];
        const r_u16 idx[4] = { fc->i0, fc->i1, fc->i2, fc->i3 };

        return idx[c] / 8;
    }
}

/* the smoothed corner normals of mesh m's FT faces: FT3's 3 each, then FT4's 4 each; NULL: out of memory */
static const RWorldVec *smooth_normals(const World *o, const RWorldMesh *m) {
    int nv = m->n_vertices, nf = m->n_ft3 + m->n_ft4, ncorner = m->n_ft3 * 3 + m->n_ft4 * 4, i, f, c, k;

    if (nf == 0 || nv == 0) {
        return NULL;
    }
    if (sm_grow((void **)&sm_out, &sm_out_cap, ncorner, sizeof *sm_out) != 0 ||
            sm_grow((void **)&sm_fn, &sm_fcap, nf, sizeof *sm_fn) != 0 ||
            sm_grow((void **)&sm_order, &sm_order_cap, nv + 1, sizeof(int)) != 0 ||
            sm_grow((void **)&sm_canon, &sm_canon_cap, nv + 1, sizeof(int)) != 0 ||
            sm_grow((void **)&sm_start, &sm_start_cap, nv + 1, sizeof(int)) != 0 ||
            sm_grow((void **)&sm_list, &sm_list_cap, ncorner, sizeof(int)) != 0) {
        return NULL;
    }
    /* one id per distinct position (faces may not share vertex indices) */
    sm_sort_v = mesh_vertex(o, m, 0);
    for (i = 0; i < nv; i++) {
        sm_order[i] = i;
    }
    qsort(sm_order, (size_t)nv, sizeof(int), sm_cmp);
    for (i = 0; i < nv; i++) {
        const RWorldVec *p = &sm_sort_v[sm_order[i]], *q = i > 0 ? &sm_sort_v[sm_order[i - 1]] : NULL;

        sm_canon[sm_order[i]] = q != NULL && p->x == q->x && p->y == q->y && p->z == q->z ? sm_canon[sm_order[i - 1]]
                                                                                          : sm_order[i];
    }
    /* the faces' normals, and the faces at each position */
    for (i = 0; i <= nv; i++) {
        sm_start[i] = 0;
    }
    for (f = 0; f < nf; f++) {
        const RWorldVec *n = mesh_normal(o, m, f < m->n_ft3 ? faces_ft3(o, m)[f].normal
                                                            : faces_ft4(o, m)[f - m->n_ft3].normal);
        double len = sqrt((double)n->x * n->x + (double)n->y * n->y + (double)n->z * n->z);

        sm_fn[f][0] = len > 0.0 ? n->x / len : 0.0;
        sm_fn[f][1] = len > 0.0 ? n->y / len : 0.0;
        sm_fn[f][2] = len > 0.0 ? n->z / len : 0.0;
        for (c = 0; c < (f < m->n_ft3 ? 3 : 4); c++) {
            int v = sm_corner(o, m, f, c);

            if (v < nv) {
                sm_start[sm_canon[v] + 1]++;
            }
        }
    }
    for (i = 0; i < nv; i++) {
        sm_start[i + 1] += sm_start[i];
    }
    /* (sm_order is reused as the fill cursor) */
    for (i = 0; i < nv; i++) {
        sm_order[i] = sm_start[i];
    }
    for (f = 0; f < nf; f++) {
        for (c = 0; c < (f < m->n_ft3 ? 3 : 4); c++) {
            int v = sm_corner(o, m, f, c);

            if (v < nv) {
                sm_list[sm_order[sm_canon[v]]++] = f;
            }
        }
    }
    /* each corner: its face's normal averaged with the neighbours' within the crease angle */
    k = 0;
    for (f = 0; f < nf; f++) {
        for (c = 0; c < (f < m->n_ft3 ? 3 : 4); c++, k++) {
            int v = sm_corner(o, m, f, c), j;
            double s[3] = { sm_fn[f][0], sm_fn[f][1], sm_fn[f][2] }, len;

            if (v < nv) {
                int cv = sm_canon[v];

                s[0] = s[1] = s[2] = 0.0;
                for (j = sm_start[cv]; j < sm_start[cv + 1]; j++) {
                    const double *g = sm_fn[sm_list[j]];

                    if (g[0] * sm_fn[f][0] + g[1] * sm_fn[f][1] + g[2] * sm_fn[f][2] >= SMOOTH_COS) {
                        s[0] += g[0];
                        s[1] += g[1];
                        s[2] += g[2];
                    }
                }
            }
            len = sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
            if (!(len > 0.0)) {
                s[0] = sm_fn[f][0];
                s[1] = sm_fn[f][1];
                s[2] = sm_fn[f][2];
                len = 1.0;
            }
            sm_out[k].x = (short)floor(s[0] / len * 4096.0 + 0.5);
            sm_out[k].y = (short)floor(s[1] / len * 4096.0 + 0.5);
            sm_out[k].z = (short)floor(s[2] / len * 4096.0 + 0.5);
            sm_out[k].pad = 0;
        }
    }
    return sm_out;
}

static void modern_world(const World *o, const World *po, const RCamera *cam, int moved, RDrawList *out,
    float draw_distance, float wide, int smooth, double fog_far) {
    int n = select_blocks(o, po, cam, moved, draw_distance, wide, fog_far), i, total = 0, pass;
    static int *firsts;
    static int firsts_cap;
    MFace f;
    RGteLight lights[2][4];

    if (n > firsts_cap) {
        int *p = realloc(firsts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        firsts = p;
        firsts_cap = n;
    }
    for (i = 0; i < n; i++) {
        firsts[i] = total;
        total += sel[i].o->meshes[sel[i].o->blocks[sel[i].i].mesh].n_vertices;
    }
    if (total > m_cap) {
        MVertex *p = realloc(m_verts, (size_t)total * sizeof *p);

        if (p == NULL) {
            return;
        }
        m_verts = p;
        m_cap = total;
    }
    /* camera space: the block's quarter turn of the view on its vertices, plus the view on the
     * block's offset from the eye, in double (retail halves the offset to 16 bits and rounds) */
    for (i = 0; i < n; i++) {
        const World *so = sel[i].o;
        const RWorldBlock *b = &so->blocks[sel[i].i];
        const RWorldMesh *m = &so->meshes[b->mesh];
        const double (*q)[3] = cam->q[b->turn & 3];
        double d[3], t[3];
        int k, r;

        for (k = 0; k < 3; k++) {
            d[k] = (double)b->cell[k] - cam->eye[k];
        }
        for (r = 0; r < 3; r++) {
            t[r] = cam->t[r] + cam->r[r][0] * d[0] + cam->r[r][1] * d[1] + cam->r[r][2] * d[2];
        }
        for (k = 0; k < m->n_vertices; k++) {
            const RWorldVec *v = mesh_vertex(so, m, (unsigned)k * 8u);
            MVertex *c = &m_verts[firsts[i] + k];

            c->x = (float)(t[0] + (q[0][0] * (double)v->x + q[0][1] * (double)v->y + q[0][2] * (double)v->z));
            c->y = (float)(t[1] + (q[1][0] * (double)v->x + q[1][1] * (double)v->y + q[1][2] * (double)v->z));
            c->z = (float)(t[2] + (q[2][0] * (double)v->x + q[2][1] * (double)v->y + q[2][2] * (double)v->z));
        }
    }
    memset(&f, 0, sizeof f);
    world_lights(o->w, lights[0]);
    if (po != NULL) {
        world_lights(po->w, lights[1]);
    }
    f.out = out;
    f.path = R_PATH_WORLD;
    f.layer = R_LAYER_SCENE;
    f.fog = 1;
    /* every face once, lit, in the drawers' order (only semi-transparent faces care) */
    for (pass = 0; pass < 4; pass++) {
        for (i = n - 1; i >= 0; i--) {
            const World *so = sel[i].o;
            const RWorldView *w = so->w;
            const RWorldBlock *b = &so->blocks[sel[i].i];
            const RWorldMesh *m = &so->meshes[b->mesh];
            const MVertex *mv = &m_verts[firsts[i]];
            const RGteLight *lt = lights[so == o ? 0 : 1];
            int turn = b->turn & 3, k, j;
            /* lighting: the FT faces' smoothed corner normals (NULL: flat, as retail) */
            const RWorldVec *sn = smooth && pass < 2 ? smooth_normals(so, m) : NULL;

#define MVV(index) (&mv[(index) / 8u])
#define NV(index) mesh_normal(so, m, (index))
            if (pass == 0) {
                const RWorldFT3 *fc = faces_ft3(so, m);

                for (k = 0; k < m->n_ft3; k++, fc++) {
                    const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
                    uint8_t uv[3][2], lit[1][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 3, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    if (sn != NULL) {
                        uint8_t c[3][3];

                        for (j = 0; j < 3; j++) {
                            rg_nccs(&lt[turn], &sn[k * 3 + j], w->rgb, c[j]);
                        }
                        m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                        continue;
                    }
                    rg_nccs(&lt[turn], NV(fc->normal), w->rgb, lit[0]);
                    m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                }
            } else if (pass == 1) {
                const RWorldFT4 *fc = faces_ft4(so, m);

                for (k = 0; k < m->n_ft4; k++, fc++) {
                    const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
                    uint8_t uv[4][2], lit[1][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 4, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    m_uv(uv[3], fc->uv3);
                    if (sn != NULL) {
                        uint8_t c[4][3];

                        for (j = 0; j < 4; j++) {
                            rg_nccs(&lt[turn], &sn[m->n_ft3 * 3 + k * 4 + j], w->rgb, c[j]);
                        }
                        m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                        continue;
                    }
                    rg_nccs(&lt[turn], NV(fc->normal), w->rgb, lit[0]);
                    m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                }
            } else if (pass == 2) {
                const RWorldGT3 *fc = faces_gt3(so, m);

                for (k = 0; k < m->n_gt3; k++, fc++) {
                    const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
                    const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
                    uint8_t uv[3][2], c[3][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 3, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    for (j = 0; j < 3; j++) {
                        rg_nccs(&lt[turn], nv[j], w->rgb, c[j]);
                    }
                    m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                }
            } else {
                const RWorldGT4 *fc = faces_gt4(so, m);

                for (k = 0; k < m->n_gt4; k++, fc++) {
                    const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
                    const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
                    uint8_t uv[4][2], c[4][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 4, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    m_uv(uv[3], fc->uv3);
                    for (j = 0; j < 4; j++) {
                        rg_nccs(&lt[turn], nv[j], w->rgb, c[j]);
                    }
                    m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                }
            }
#undef MVV
#undef NV
        }
    }
}

/* ---- the PS1 look between the ticks ------------------------------------------------------------------ */

/* A picture between two ticks in the PS1 look (M2h; docs/M2_HIGHFPS.md section 10) replays the drawers through the
 * picture's camera as the PS1 would have held it: the view rotation and its quarter turns in the GTE's 4096ths, the
 * eye in whole units, and each block's translation by world_transform_parts' own integer steps (the offset from the
 * eye halved until it fits 16 bits, RTV0TR, doubled back). The projection, the culls, the OT keys, the lighting and
 * the subdivision are then the tick pictures' own, so an in-between picture is one the PS1 could have drawn: whole
 * pixels, the same wobble. The blocks are the latest tick's, and those the previous tick drew that the latest left
 * out (turning, they are still at the screen's edge one tick behind; from the latest record's undrawn PVS blocks,
 * with the previous tick's band). */

static short ps_fix12(double v) {
    double r = floor(v * 4096.0 + 0.5);

    return (short)(r < -32768.0 ? -32768 : r > 32767.0 ? 32767 : r);
}

static int ps_round(double v) {
    return (int)floor(v + 0.5);
}

/* world_transform_parts for one block (src/game/world/world_draw_near.c) */
static void ps_block_trans(const short vm[3][3], const int tr[3], const int eye[3], const int cell[3], int out[3]) {
    int d[3], shift = 0, i;

    for (i = 0; i < 3; i++) {
        d[i] = cell[i] - eye[i];
    }
    while (d[0] > 32767 || d[0] < -0x8000 || d[1] > 32767 || d[1] < -0x8000 || d[2] > 32767 || d[2] < -0x8000) {
        d[0] >>= 1;
        d[1] >>= 1;
        d[2] >>= 1;
        shift++;
    }
    for (i = 0; i < 3; i++) {
        int64_t acc = ((int64_t)tr[i] * 4096) + (int64_t)vm[i][0] * d[0] + (int64_t)vm[i][1] * d[1] +
                      (int64_t)vm[i][2] * d[2];

        out[i] = (int)((uint32_t)(int32_t)(acc >> 12) << shift);
    }
}

/* a camera as the GTE holds it: the view in 4096ths, its quarter turns, the translation and the eye whole */
typedef struct {
    short vm[3][3];
    short q[4][3][3];
    int tr[3], eye[3];
} PsCamera;

static void ps_camera(const RCamera *c, PsCamera *g) {
    int i, j, k;

    for (i = 0; i < 3; i++) {
        g->tr[i] = ps_round(c->t[i]);
        g->eye[i] = ps_round(c->eye[i]);
        for (j = 0; j < 3; j++) {
            g->vm[i][j] = ps_fix12(c->r[i][j]);
            for (k = 0; k < 4; k++) {
                g->q[k][i][j] = ps_fix12(c->q[k][i][j]);
            }
        }
    }
}

static RWorldBlock *ps_blocks;
static short ps_quarter[4][3][3];
static int ps_blocks_cap;
static unsigned last_checked = ~0u;

static void ps_view(const RDrawCtx *ctx, const World *o, const World *po, PsView *v) {
    const RInterp *ip = ctx->ip;
    const RWorldView *w = o->w;
    int n = w->n_blocks, total, i, k;
    PsCamera g;

    v->blocks = o->blocks;
    v->n = n;
    v->quarter = (const short(*)[3][3])w->quarter;
    if (ip == NULL || !ip->cur.valid) {
        return;
    }
    if (ctx->cur != NULL && ctx->cur->index != last_checked) {
        /* the check, once a record: world_transform_parts through the tick's own camera gives the record's
         * translations (the arithmetic below is the PS1's) */
        int differ = 0;

        last_checked = ctx->cur->index;
        ps_camera(&ip->cur, &g);
        for (i = 0; i < n; i++) {
            int t[3];

            ps_block_trans((const short(*)[3])g.vm, g.tr, g.eye, o->blocks[i].cell, t);
            differ += memcmp(t, o->blocks[i].trans, sizeof t) != 0;
        }
        differ += memcmp(g.q, w->quarter, sizeof g.q) != 0;
        render_ps1_interp.checked++;
        render_ps1_interp.differ += differ != 0;
    }
    if (!ip->on || !ip->view.valid || ip->view.exact) {
        return; /* the tick itself: the record as it is */
    }
    total = n + (po != NULL ? po->w->n_blocks : 0);
    if (total > ps_blocks_cap) {
        RWorldBlock *p = realloc(ps_blocks, (size_t)total * sizeof *p);

        if (p == NULL) {
            return;
        }
        ps_blocks = p;
        ps_blocks_cap = total;
    }
    memset(seen, 0, sizeof seen);
    for (i = 0; i < n; i++) {
        ps_blocks[i] = o->blocks[i];
        seen[o->blocks[i].id >> 3] |= (unsigned char)(1u << (o->blocks[i].id & 7));
    }
    if (po != NULL) {
        /* the previous tick's drawn blocks the latest left out, from the latest record's undrawn PVS blocks (their
         * meshes are in it) */
        for (k = 0; k < po->w->n_blocks; k++) {
            const RWorldBlock *pb = &po->blocks[k];

            if (block_seen(pb)) {
                continue;
            }
            for (i = n; i < n + w->n_extra; i++) {
                if (o->blocks[i].id == pb->id) {
                    ps_blocks[v->n] = o->blocks[i];
                    ps_blocks[v->n].draw_flags = pb->draw_flags;
                    seen[pb->id >> 3] |= (unsigned char)(1u << (pb->id & 7));
                    v->n++;
                    break;
                }
            }
        }
    }
    ps_camera(&ip->view, &g);
    for (i = 0; i < v->n; i++) {
        ps_block_trans((const short(*)[3])g.vm, g.tr, g.eye, ps_blocks[i].cell, ps_blocks[i].trans);
    }
    memcpy(ps_quarter, g.q, sizeof ps_quarter);
    v->blocks = ps_blocks;
    v->quarter = (const short(*)[3][3])ps_quarter;
    render_ps1_interp.world++;
}

void render_world_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    World o, po;
    const RInterp *ip = ctx->ip;
    RCamera cam;
    int moved;
    double fog_far = 0.0;

    if (!world_open(chunk, &o)) {
        return;
    }
    if (ctx->settings->ps1_look) {
        PsView v;

        ps_view(ctx, &o, prev != NULL && world_open(prev, &po) ? &po : NULL, &v);
        ps_world(&o, &v, ctx->cur, out);
        return;
    }
    /* M2h: the picture's camera (interpolated between the ticks; the blocks are static), else the tick's */
    moved = ip != NULL && ip->on && ip->view.valid && !ip->view.exact;
    if (moved) {
        cam = ip->view;
    } else if (!render_camera_of(ctx->cur, &cam)) {
        return;
    }
    /* drawn until the fog covers them (select_blocks): with Reduce Pop-In, and always through an open seamless door and
     * down the tower's shaft, whose large blocks would pop in at the doorway (the depth the fog covers all from:
     * render.c, RUniforms.fog) */
    if (ctx->settings->draw_to_fog > 0 || ctx->seam_cut != NULL || in_shaft(&o)) {
        fog_far = o.w->depth_cue_near + (double)(o.w->depth_cue_far - o.w->depth_cue_near) * ctx->settings->draw_distance;
    }
    /* (a flight's tick gives the drawers only the nearest blocks: the rest are the record's extra ones) */
    modern_world(&o, moved && prev != NULL && world_open(prev, &po) ? &po : NULL, &cam,
        moved || (ctx->cur != NULL && ctx->cur->flight.flight != 0), out,
        ctx->settings->draw_distance, ctx->wide, ctx->settings->smooth_shading, fog_far);
}
