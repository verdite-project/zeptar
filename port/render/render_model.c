/*
 * The native models (M2d): the R_EMIT_MODEL emitter (port/include/port/render_model.h; recorded
 * by game/render/st_render_model.c). docs/M2_MODELS.md is the guide. Host code.
 *
 * One chunk is one model part as a part drawer had it. Two ways to draw it:
 *
 * - Modern (default): the part's faces once, in camera space (R_SPACE_VIEW) from the model-space
 *   vertices and the GTE's rotation and translation, in double: the GPU projects them with
 *   perspective-correct texturing, a depth buffer and near-plane clipping. No subdivision, no
 *   near/far OT cut, back faces culled in 3D (a quad is kept if either half faces the camera). The
 *   light is retail's (the GTE's integer NCCS/NCCT per face or corner); the depth cue and the tints
 *   are applied per pixel (R_PRIM_FOG) to every part, as for the world, so a model no longer
 *   switches between the fogged and unfogged drawers with its distance. Shadows and decals (flat
 *   object and item parts: writing, markings laid on a wall or floor) are pulled a few units toward
 *   the eye (along the view ray: the picture does not move) so they do not fight the surface they
 *   lie on (part_is_decal), and so are single faces lying in a world face (face_on_surface: a closed
 *   door in its doorway); a decal the game lifts by an OT bias out of the wall it is set into comes out
 *   in front of that wall (decal_embed_depth), and a ground item or area object sunk into the floor it lies on
 *   comes out over it when retail's OT draws it after the floor, and a ground item does under any floor face
 *   lying right over it, within its collision body (ground_embed_depth). The hands are their own
 *   layer (depth cleared first).
 *
 * - PS1 look (--ps1-look, and the comparison with the oracle): a replay of the part drawers in
 *   integer arithmetic on the vertices as the face loops read them (screen x/y, z, p): NCLIP, the
 *   OT key and its near/far cut, NCDS/NCDT/NCCS/NCCT with each drawer's depth-cue value and tints,
 *   the RCpoly subdivision of large faces (mesh_div, with clut_base), and the GPU's 11-bit wrap and
 *   oversize-triangle drop. Screen-space primitives in the drawers' order with their OT keys.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <port/render_model.h>
#include "render_mesh.h"
#include "../gte/gte.h"

/* Effects and placements (R_PATH_EFFECT) go through the same part drawers: drawn as models (M2e
 * verified them against the oracle, docs/M2_2D.md; 0 skips them, for comparing models alone). */
#ifndef ST_RENDER_EFFECT_MODELS
#define ST_RENDER_EFFECT_MODELS 1
#endif

typedef struct {
    const RModelPart *m;
    const unsigned char *base;
    RGteLight light;
    int kind;              /* R_KIND_* of the chunk's identity */
    /* the GTE's rotation and translation and the vertices the face loops read: the record's, or (the PS1 look
     * between the ticks) the part replayed through the picture's pose (ps_between) */
    short rt[3][3];
    int tr[3];
    const PsVertex *screen;
    const RWorldVec *local; /* the vertices in place of the record's (the PS1 look: between two shapes), or NULL */
} Part;

static int part_open(const RChunk *chunk, Part *o) {
    const RModelPart *m = render_chunk_payload(chunk);
    int i;

    if (chunk->size < sizeof *m || m->size > chunk->size) {
        return 0;
    }
    o->m = m;
    o->kind = R_ID_KIND(chunk->id);
    o->base = (const unsigned char *)m;
    memcpy(o->rt, m->rt, sizeof o->rt);
    memcpy(o->tr, m->tr, sizeof o->tr);
    o->screen = NULL;
    o->local = NULL;
    memcpy(o->light.llm, m->llm, sizeof o->light.llm);
    memcpy(o->light.lcm, m->lcm, sizeof o->light.lcm);
    for (i = 0; i < 3; i++) {
        o->light.bk[i] = m->bk[i];
        o->light.fc[i] = m->fc[i];
    }
    return 1;
}

/* vertex and normal indices are byte offsets (8 bytes each); out-of-range ones read zero */
static const RWorldVec zero_vec = { 0, 0, 0, 0 };
static const PsVertex zero_screen = { 0, 0, 0, 0 };

static const RWorldVec *part_vertex(const Part *o, unsigned offset) {
    if (offset + 8u > (unsigned)o->m->n_vertices * 8u) {
        return &zero_vec;
    }
    if (o->local != NULL) {
        return (const RWorldVec *)(const void *)((const unsigned char *)o->local + offset);
    }
    return (const RWorldVec *)(const void *)(o->base + o->m->vertices + offset);
}

static const PsVertex *part_screen(const Part *o, unsigned offset) {
    if (offset + 8u > (unsigned)o->m->n_vertices * 8u) {
        return &zero_screen;
    }
    if (o->screen != NULL) {
        return (const PsVertex *)(const void *)((const unsigned char *)o->screen + offset);
    }
    return (const PsVertex *)(const void *)(o->base + o->m->screen + offset);
}

static const RWorldVec *part_normal(const Part *o, unsigned offset) {
    if (offset + 8u > (unsigned)o->m->n_normals * 8u) {
        return &zero_vec;
    }
    return (const RWorldVec *)(const void *)(o->base + o->m->normals + offset);
}

static const RWorldFT3 *faces_ft3(const Part *o) {
    return (const RWorldFT3 *)(const void *)(o->base + o->m->faces);
}
static const RWorldFT4 *faces_ft4(const Part *o) {
    return (const RWorldFT4 *)(const void *)(faces_ft3(o) + o->m->n_ft3);
}
static const RWorldGT3 *faces_gt3(const Part *o) {
    return (const RWorldGT3 *)(const void *)(faces_ft4(o) + o->m->n_ft4);
}
static const RWorldGT4 *faces_gt4(const Part *o) {
    return (const RWorldGT4 *)(const void *)(faces_gt3(o) + o->m->n_gt3);
}

/* the drawer's code and tpage bits from its flags (mesh_draw_part: mode = (flags >> 1) & 2 | (flags & 3) << 21) */
static int part_semi(const RModelPart *m) {
    return (m->flags & 4) ? 2 : 0;
}
static r_u32 part_abr(const RModelPart *m) {
    return (r_u32)(m->flags & 3) << 21;
}
/* depth-cued and tinted: mesh_draw_part, and mesh_div_draw_part unless MESH_NO_DEPTH_CUE */
static int part_cued(const RModelPart *m) {
    return m->drawer == R_MODEL_NCDS || (m->drawer == R_MODEL_DIV && !(m->mode & 0x10));
}

static void lit(const Part *o, const RWorldVec *n, int cued, int ir0, uint8_t out[3]) {
    if (cued) {
        rg_ncds(&o->light, n, o->m->rgb, ir0, out);
        rg_tint(o->m->mode, out);
    } else {
        rg_nccs(&o->light, n, o->m->rgb, out);
    }
}

static void uv_words(uint8_t uv[4][2], r_u32 uv0_clut, r_u32 uv1_tpage, r_u16 uv2, r_u16 uv3) {
    uv[0][0] = (uint8_t)uv0_clut;
    uv[0][1] = (uint8_t)(uv0_clut >> 8);
    uv[1][0] = (uint8_t)uv1_tpage;
    uv[1][1] = (uint8_t)(uv1_tpage >> 8);
    uv[2][0] = (uint8_t)uv2;
    uv[2][1] = (uint8_t)(uv2 >> 8);
    uv[3][0] = (uint8_t)uv3;
    uv[3][1] = (uint8_t)(uv3 >> 8);
}

/* the face's OT depth as the drawers compute it (a short); 0: cut (not near_z < z < far_z) */
static int keep_z(const RModelPart *m, int z, int *key) {
    short s = (short)z;

    if (m->fixed_key != 0) {
        *key = m->fixed_key;
        return 1;
    }
    *key = m->ot_base + s;
    return s < m->far_z && s > m->near_z;
}

static int ndiv3(int opz) {
    return opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
}
static int ndiv4(int opz, int opz2) {
    return (opz > 0x10000 || opz2 < -0x10000) ? 3 : (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1;
}

/* ---- the PS1 look: the part drawers replayed ------------------------------------------------------ */

static void ps_part(const Part *o, const RFrame *frame, RDrawList *out) {
    const RModelPart *m = o->m;
    int div = m->drawer == R_MODEL_DIV, cued = part_cued(m), semi = part_semi(m), k, j;
    int both = m->made & R_MADE_BOTH_SIDES;
    r_u32 abr = part_abr(m);
    PsFace f;

    memset(&f, 0, sizeof f);
    f.out = out;
    f.path = m->path;
    f.layer = m->layer;
    f.x.m = (const short(*)[3])o->rt;
    f.x.tr = o->tr;
    f.x.h = stgte_scaled_h((uint16_t)m->h); /* the field of view */
    f.x.ofx = m->ofx;
    f.x.ofy = m->ofy;
    f.flat = (m->made & R_MADE_FLAT) != 0;
    f.ofs_x = frame != NULL ? frame->draw_ofs_x : 0;
    f.ofs_y = frame != NULL ? frame->draw_ofs_y : 0;

#define SV(index) part_screen(o, (index))
#define MV(index) part_vertex(o, (index))
#define NV(index) part_normal(o, (index))
    {
        const RWorldFT3 *fc = faces_ft3(o);

        for (k = 0; k < m->n_ft3; k++, fc++) {
            const PsVertex *v[3] = { SV(fc->i0), SV(fc->i1), SV(fc->i2) };
            int x[3], y[3], opz = ps_nclip(v[0], v[1], v[2]);
            uint8_t uv[4][2], c[1][3];

            if ((opz <= 0 && !both) || !keep_z(m, ((v[0]->z + v[1]->z + v[2]->z) >> 5) / 3 + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            lit(o, NV(fc->normal), cued, (v[0]->p + v[1]->p + v[2]->p) / 3, c[0]);
            if (div && opz > 16384) {
                DivVertex d[3];
                const r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };
                const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 0;
                for (j = 0; j < 3; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[0]);
                }
                ps_div3(&f, ndiv3(opz), &d[0], &d[1], &d[2]);
                continue;
            }
            for (j = 0; j < 3; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldFT4 *fc = faces_ft4(o);

        for (k = 0; k < m->n_ft4; k++, fc++) {
            const PsVertex *v[4] = { SV(fc->i0), SV(fc->i1), SV(fc->i2), SV(fc->i3) };
            int x[4], y[4], opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]);
            uint8_t uv[4][2], c[1][3];

            if (div ? (opz <= 0 && opz2 >= 0) : (opz <= 0 && !both)) {
                continue;
            }
            if (!keep_z(m, ((v[0]->z + v[1]->z + v[2]->z + v[3]->z) >> 7) + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            lit(o, NV(fc->normal), cued, (v[0]->p + v[1]->p + v[2]->p + v[3]->p) >> 2, c[0]);
            if (div && (opz > 16384 || opz2 < -16384)) {
                DivVertex d[4];
                const r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };
                const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 0;
                for (j = 0; j < 4; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[0]);
                }
                ps_div4(&f, ndiv4(opz, opz2), &d[0], &d[1], &d[2], &d[3]);
                continue;
            }
            for (j = 0; j < 4; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldGT3 *fc = faces_gt3(o);

        for (k = 0; k < m->n_gt3; k++, fc++) {
            const PsVertex *v[3] = { SV(fc->i0), SV(fc->i1), SV(fc->i2) };
            const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
            int x[3], y[3], opz = ps_nclip(v[0], v[1], v[2]), ir0;
            uint8_t uv[4][2], c[3][3];

            if ((opz <= 0 && !both) || !keep_z(m, ((v[0]->z + v[1]->z + v[2]->z) >> 5) / 3 + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            /* mesh_draw_gt3 weighs corner 0 twice; mesh_div_draw_gt3 takes the mean */
            ir0 = div ? (v[0]->p + v[1]->p + v[2]->p) / 3 : (v[0]->p * 2 + v[1]->p + v[2]->p) >> 2;
            for (j = 0; j < 3; j++) {
                lit(o, nv[j], cued, ir0, c[j]);
            }
            if (div && opz > 16384) {
                DivVertex d[3];
                const r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };
                const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 1;
                for (j = 0; j < 3; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                }
                ps_div3(&f, ndiv3(opz), &d[0], &d[1], &d[2]);
                continue;
            }
            for (j = 0; j < 3; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
    {
        const RWorldGT4 *fc = faces_gt4(o);

        for (k = 0; k < m->n_gt4; k++, fc++) {
            const PsVertex *v[4] = { SV(fc->i0), SV(fc->i1), SV(fc->i2), SV(fc->i3) };
            const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
            int x[4], y[4], opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]), ir0;
            uint8_t uv[4][2], c[4][3];

            if (div ? (opz <= 0 && opz2 >= 0) : (opz <= 0 && !both)) {
                continue;
            }
            if (!keep_z(m, ((v[0]->z + v[1]->z + v[2]->z + v[3]->z) >> 7) + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            ir0 = (v[0]->p + v[1]->p + v[2]->p + v[3]->p) >> 2;
            for (j = 0; j < 3; j++) {
                lit(o, nv[j], cued, ir0, c[j]);
            }
            /* corner 3: mesh_draw_gt4 cues it by corner 0's p, mesh_div_draw_gt4 keeps the mean */
            lit(o, nv[3], cued, div ? ir0 : v[0]->p, c[3]);
            if (div && (opz > 16384 || opz2 < -16384)) {
                DivVertex d[4];
                const r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };
                const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 1;
                for (j = 0; j < 4; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                }
                ps_div4(&f, ndiv4(opz, opz2), &d[0], &d[1], &d[2], &d[3]);
                continue;
            }
            for (j = 0; j < 4; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
#undef SV
#undef MV
#undef NV
}

/* ---- modern: camera space, perspective, depth, fog per pixel --------------------------------------- */

static MVertex *m_verts;
static int m_cap;

static int m_key(const RModelPart *m, const MVertex *const *v, int n, int depth_bias) {
    double z = 0.0;
    int k, s;

    if (m->fixed_key != 0) {
        return m->fixed_key;
    }
    for (k = 0; k < n; k++) {
        z += v[k]->z;
    }
    z = floor(z);
    z = z < -2.0e9 ? -2.0e9 : z > 2.0e9 ? 2.0e9 : z;
    s = (int)z;
    return m->ot_base + (n == 4 ? s >> 7 : (s >> 5) / 3) + depth_bias;
}

/* a face retail split (mesh_div's NCLIP test on the screen vertices) gets clut_base, as retail
 * does (docs/M2_RENDERER_PLAN.md section 6, decision 5) */
static r_u16 m_clut(const Part *o, r_u32 uv0_clut, int split) {
    return (r_u16)((uv0_clut >> 16) + (split ? o->m->clut_base : 0));
}

/* ---- M2h: the part's pose between two ticks ---------------------------------------------------------- */

/* the pose the part drawer had (model space -> camera space), from the GTE's integers (scaled by a power of
 * two: the vertices come out as from the integers) */
static void part_pose(const RModelPart *m, RPose *p) {
    int i, j;

    for (i = 0; i < 3; i++) {
        p->t[i] = (double)m->tr[i];
        for (j = 0; j < 3; j++) {
            p->m[i][j] = (double)m->rt[i][j] / 4096.0;
        }
    }
}

/* the previous tick's part that pairs with this one (same identity, the same mesh), or NULL */
static const RModelPart *part_prev(const RChunk *chunk, const RChunk *prev) {
    const RModelPart *m = render_chunk_payload(chunk), *p;

    if (prev == NULL || prev->size < sizeof *p) {
        return NULL;
    }
    p = render_chunk_payload(prev);
    if (p->size > prev->size || p->camera != m->camera || p->layer != m->layer || p->part != m->part ||
            p->model != m->model) {
        return NULL;
    }
    return p;
}

/* the id of the skeleton the part's joint is of */
static RId part_skeleton(const RChunk *chunk) {
    return R_ID(R_ID_KIND(chunk->id), R_ID_SLOT(chunk->id), 0, 0);
}

/* how far the pose interpolates (0..1: from the previous tick's; 1: the latest's), the camera-space pose to
 * draw and its world pose (*world_ok: there is a camera). Hands are camera space: they interpolate there. */
static double part_interp(const RDrawCtx *ctx, const RChunk *chunk, const RModelPart *pm, RPose *cam, RPose *world,
    int *world_ok) {
    const RInterp *ip = ctx->ip;
    const RModelPart *m = render_chunk_payload(chunk);
    int hands = R_ID_KIND(chunk->id) == R_KIND_HANDS || m->layer == R_LAYER_HANDS;
    RPose cur, prv, wc, wp;
    double s = 1.0, d2 = 0.0;
    int i;

    part_pose(m, &cur);
    *cam = cur;
    *world_ok = 0;
    if (ip == NULL || m->camera) {
        return 1.0;
    }
    if (render_skeleton_part(ctx, part_skeleton(chunk), m->joint, &cur, cam, world)) {
        *world_ok = !hands;
        return 1.0; /* (posed whole; its vertices are the model's) */
    }
    if (ip->snap) {
        return 1.0;
    }
    if (hands) {
        /* camera space, by slot */
        if (ip->on && pm != NULL) {
            part_pose(pm, &prv);
            for (i = 0; i < 3; i++) {
                double d = cur.t[i] - prv.t[i];

                d2 += d * d;
            }
            if (d2 <= R_SNAP_PART_DIST * R_SNAP_PART_DIST) {
                s = ip->t;
                render_pose_lerp(&prv, &cur, s, cam);
            }
        }
        return s;
    }
    if (!ip->cur.valid) {
        return 1.0;
    }
    render_pose_to_world(&ip->cur, &cur, &wc);
    *world = wc;
    *world_ok = 1;
    if (!ip->on) {
        return 1.0; /* (the tick itself: drawn from the integers) */
    }
    if (pm != NULL && ip->prev.valid) {
        part_pose(pm, &prv);
        render_pose_to_world(&ip->prev, &prv, &wp);
        for (i = 0; i < 3; i++) {
            double d = wc.t[i] - wp.t[i];

            d2 += d * d;
        }
        if (d2 <= R_SNAP_PART_DIST * R_SNAP_PART_DIST) {
            s = ip->t;
            render_pose_lerp(&wp, &wc, s, world);
        }
    }
    /* a new identity, or one that jumped: the latest pose, seen from the picture's camera */
    render_pose_to_camera(&ip->view, world, cam);
    return s;
}

int render_model_pose(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RPose *cam, RPose *world,
    int *world_ok) {
    const RModelPart *m;
    const RChunk *skeleton;

    if (chunk->emitter != R_EMIT_MODEL || chunk->size < sizeof *m) {
        return 0;
    }
    m = render_chunk_payload(chunk);
    if (m->size > chunk->size) {
        return 0;
    }
    skeleton = m->joint != 0 ? render_find_pair(ctx->cur, R_EMIT_SKELETON, part_skeleton(chunk)) : NULL;
    if (skeleton != NULL) {
        render_skeleton_pose(ctx, skeleton, render_find_pair(ctx->prev, R_EMIT_SKELETON, skeleton->id));
    }
    (void)part_interp(ctx, chunk, part_prev(chunk, prev), cam, world, world_ok);
    return 1;
}

/* A decal: an area object's or ground item's part whose vertices all lie in one plane (within a unit), such as
 * the painted writing of area 4, a flat quad set on a wall. Retail draws it over the wall by the OT alone: the
 * world's key is a face's farthest corner, a model's its mean depth, so a part lying in the wall's plane always
 * comes after the wall. The depth buffer has no such order: the part's pose comes from the GTE's 12-bit matrices
 * and wobbles by a unit around the wall's plane (-0.3 .. +0.9 units at 3,300 in area 4), and the wall won the
 * depth test whenever it was behind (decal-zfight, docs/M2_MODELS.md section 4). Solid parts and creatures are
 * not decals: only something flat can lie in a surface. */
static int part_is_decal(const Part *o) {
    const RModelPart *m = o->m;
    const RWorldVec *a, *b;
    double n[3], len, d, far2 = 0.0;
    int k, ib = 0, ic = -1;

    if ((o->kind != R_KIND_OBJECT && o->kind != R_KIND_ITEM) || m->n_vertices < 3) {
        return 0;
    }
    /* the plane through the first vertex, the one farthest from it and the one farthest off that line */
    a = part_vertex(o, 0);
    for (k = 1; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        double dx = v->x - a->x, dy = v->y - a->y, dz = v->z - a->z, d2 = dx * dx + dy * dy + dz * dz;

        if (d2 > far2) {
            far2 = d2;
            ib = k;
        }
    }
    if (far2 < 1.0) {
        return 0;
    }
    b = part_vertex(o, (unsigned)ib * 8u);
    len = 0.0;
    for (k = 1; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        double ux = b->x - a->x, uy = b->y - a->y, uz = b->z - a->z;
        double wx = v->x - a->x, wy = v->y - a->y, wz = v->z - a->z;
        double cx = uy * wz - uz * wy, cy = uz * wx - ux * wz, cz = ux * wy - uy * wx, l2 = cx * cx + cy * cy + cz * cz;

        if (l2 > len) {
            len = l2;
            ic = k;
            n[0] = cx;
            n[1] = cy;
            n[2] = cz;
        }
    }
    /* (|n| = |ab| times the third vertex's distance off the line ab: under a unit, a line, no plane) */
    if (ic < 0 || len < far2) {
        return 0;
    }
    len = sqrt(len);
    for (k = 0; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);

        d = (n[0] * (v->x - a->x) + n[1] * (v->y - a->y) + n[2] * (v->z - a->z)) / len;
        if (d > 1.0 || d < -1.0) {
            return 0;
        }
    }
    return 1;
}

/* shadows, decals and faces lying in a world face are pulled toward the eye along the view ray (the picture
 * does not move) so the depth test keeps them over the surface they lie on: 4 + z/512 units, several times the
 * GTE pose's wobble (a unit at 3,300; it grows with the distance, as the depth buffer's step does) and far less
 * than a wall's thickness */
static void pull_to_eye(double *x, double *y, double *z) {
    if (*z > 64.0) {
        double s = (*z - (4.0 + *z / 512.0)) / *z;

        *x *= s;
        *y *= s;
        *z *= s;
    }
}

/* ---- door-zfight: model faces lying in a world face -------------------------------------------------- */

/* A model's face can lie in the plane of a world face as well as a whole flat part can: a closed door (model
 * 131, drawn as a creature: the doors are vis_table_a entries) stands in its doorway with its front in the plane
 * of the doorway's own faces (the door block's frame and its picture of the closed door), within a unit or two.
 * Retail draws whichever the OT puts last: the world's key is a face's farthest corner, a model's its mean, both
 * land in the same few OT slots, and the order flips as the view turns (the PS1 look and the oracle show the
 * doorway's faces over the door's frame in some views and the door in others). With the depth buffer the GTE
 * pose's wobble decided: the door was up to 2.5 units in front of its doorway in some views and up to 1.1 behind
 * in others, where the doorway won. So a face of a creature, area object or ground item that lies in a visible
 * opaque world face (facing the same way, every corner within 3 units of its plane, overlapping it) is pulled
 * toward the eye like a decal and stays over it. Only such faces move, by far less than a wall's thickness, into
 * the open space in front of the world face they lie in: the part's other faces keep their depth, so nothing
 * shows through a wall. The world is drawn before the models (world_render_frame: world_draw, then
 * world_draw_creatures, world_draw_objects, world_draw_ground_items), so its faces are in the draw list when the
 * parts come (the hands come before the world, but they are their own layer and not tested). */
typedef struct {
    float lo[3], hi[3];    /* the face's box, camera space */
    double n[3], d;        /* its plane: n . p = d, n the unit normal of corners 0 1 2 (m_det's order) */
    float slo[2], shi[2];  /* (ground-embed) its screen box (x/z, y/z) when every corner is in front of the eye */
    int near_eye;          /* a corner at z <= 1: no screen box */
    int prim;              /* the draw list's primitive */
} Surface;

static Surface *surf;
static int surf_n, surf_cap;
static int *surf_near;
static int surf_near_n, surf_near_cap;
static const RDrawList *surf_list;
static unsigned int surf_build;

#define SURFACE_DIST 3.0       /* a face's corners at most this far from the world face's plane */
#define SURFACE_COS 0.995      /* and its normal within about 6 degrees of the world face's */

static int plane_of(const float *a, const float *b, const float *c, double n[3], double *d) {
    double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, w[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] }, l;

    n[0] = u[1] * w[2] - u[2] * w[1];
    n[1] = u[2] * w[0] - u[0] * w[2];
    n[2] = u[0] * w[1] - u[1] * w[0];
    l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(l > 1e-6)) {
        return 0;
    }
    n[0] /= l;
    n[1] /= l;
    n[2] /= l;
    *d = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
    return 1;
}

/* the picture's opaque world faces (once a picture: the list's build count) */
static void surfaces_collect(const RDrawList *out) {
    int k, j, c;

    if (surf_list == out && surf_build == out->build) {
        return;
    }
    surf_list = out;
    surf_build = out->build;
    surf_n = 0;
    for (k = 0; k < out->count; k++) {
        const RPrim *p = &out->prims[k];
        int nv = (p->flags & R_PRIM_QUAD) ? 4 : 3;
        Surface *s;

        if (p->path != R_PATH_WORLD || p->space != R_SPACE_VIEW || p->layer != R_LAYER_SCENE ||
                (p->flags & (R_PRIM_SEMI | R_PRIM_NO_DEPTH))) {
            continue;
        }
        if (surf_n == surf_cap) {
            int cap = surf_cap ? surf_cap * 2 : 1024;
            Surface *q = realloc(surf, (size_t)cap * sizeof *q);

            if (q == NULL) {
                return;
            }
            surf = q;
            surf_cap = cap;
        }
        s = &surf[surf_n];
        if (!plane_of(&p->v[0].x, &p->v[1].x, &p->v[2].x, s->n, &s->d)) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            s->lo[c] = s->hi[c] = (&p->v[0].x)[c];
        }
        for (j = 1; j < nv; j++) {
            for (c = 0; c < 3; c++) {
                float x = (&p->v[j].x)[c];

                s->lo[c] = x < s->lo[c] ? x : s->lo[c];
                s->hi[c] = x > s->hi[c] ? x : s->hi[c];
            }
        }
        s->near_eye = 0;
        s->slo[0] = s->slo[1] = 1e30f;
        s->shi[0] = s->shi[1] = -1e30f;
        for (j = 0; j < nv; j++) {
            if (!(p->v[j].z > 1.0f)) {
                s->near_eye = 1;
                continue;
            }
            for (c = 0; c < 2; c++) {
                float x = (&p->v[j].x)[c] / p->v[j].z;

                s->slo[c] = x < s->slo[c] ? x : s->slo[c];
                s->shi[c] = x > s->shi[c] ? x : s->shi[c];
            }
        }
        s->prim = k;
        surf_n++;
    }
}

/* the world faces near a part (its camera-space box, grown by SURFACE_DIST): the candidates for its faces */
static int surfaces_near(const MVertex *v, int n) {
    float lo[3], hi[3];
    int k, c;

    surf_near_n = 0;
    if (n <= 0 || surf_n == 0) {
        return 0;
    }
    lo[0] = hi[0] = v[0].x;
    lo[1] = hi[1] = v[0].y;
    lo[2] = hi[2] = v[0].z;
    for (k = 1; k < n; k++) {
        const float p[3] = { v[k].x, v[k].y, v[k].z };

        for (c = 0; c < 3; c++) {
            lo[c] = p[c] < lo[c] ? p[c] : lo[c];
            hi[c] = p[c] > hi[c] ? p[c] : hi[c];
        }
    }
    for (k = 0; k < surf_n; k++) {
        const Surface *s = &surf[k];

        for (c = 0; c < 3; c++) {
            if (s->lo[c] > hi[c] + SURFACE_DIST || s->hi[c] < lo[c] - SURFACE_DIST) {
                break;
            }
        }
        if (c < 3) {
            continue;
        }
        if (surf_near_n == surf_near_cap) {
            int cap = surf_near_cap ? surf_near_cap * 2 : 64;
            int *q = realloc(surf_near, (size_t)cap * sizeof *q);

            if (q == NULL) {
                break;
            }
            surf_near = q;
            surf_near_cap = cap;
        }
        surf_near[surf_near_n++] = k;
    }
    return surf_near_n;
}

/* the face lies in one of the part's nearby world faces */
static int face_on_surface(const MVertex *const *v, int n) {
    double fn[3], fd;
    float lo[3], hi[3];
    int k, j, c;

    if (surf_near_n == 0 || !plane_of(&v[0]->x, &v[1]->x, &v[2]->x, fn, &fd)) {
        return 0;
    }
    for (c = 0; c < 3; c++) {
        lo[c] = hi[c] = (&v[0]->x)[c];
    }
    for (j = 1; j < n; j++) {
        for (c = 0; c < 3; c++) {
            float x = (&v[j]->x)[c];

            lo[c] = x < lo[c] ? x : lo[c];
            hi[c] = x > hi[c] ? x : hi[c];
        }
    }
    for (k = 0; k < surf_near_n; k++) {
        const Surface *s = &surf[surf_near[k]];

        if (fn[0] * s->n[0] + fn[1] * s->n[1] + fn[2] * s->n[2] < SURFACE_COS) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            if (s->lo[c] > hi[c] + 1.0f || s->hi[c] < lo[c] - 1.0f) {
                break;
            }
        }
        if (c < 3) {
            continue;
        }
        for (j = 0; j < n; j++) {
            double e = s->n[0] * v[j]->x + s->n[1] * v[j]->y + s->n[2] * v[j]->z - s->d;

            if (e > SURFACE_DIST || e < -SURFACE_DIST) {
                break;
            }
        }
        if (j == n) {
            return 1;
        }
    }
    return 0;
}

/* ---- effect-bias: an effect drawn its OT slots nearer ------------------------------------------------------ */

/* Retail draws an effect 7 OT slots nearer than its faces' depth: world_draw_effects_placements sets sp->ot to
 * world_state.ot_cur - 7, and a slot is 32 units of camera z, so an effect's face (its mean depth) sorts as if it were
 * 224 units nearer and comes after the world faces it reaches up to 224 units into (their key: the farthest corner).
 * Some effects rely on it. The Berserker's flame (kind 89; 85 and 151 run the same update, effect_update) starts
 * with its vertical scale at -4096 and turns it over to +4096 as it grows, so for its first frames the flames point
 * down into the floor the effect stands on: retail (and the oracle, and the PS1 look) shows them over the floor,
 * and the depth buffer hid them until they turned up (reported by Fatalis).
 *
 * So the faces of an effect (R_KIND_EFFECT, in the scene, not camera space) are drawn as the OT sorts them: each
 * face pulled toward the eye along its view rays by its part's OT bias (32 x -ot_base units of its mean depth), the
 * whole face by one factor, so its picture and its texturing do not move (as pull_to_eye). The depth test then lets
 * it through what retail lets it through: a floor or wall it reaches less than 224 units into, never a wall it
 * stands well behind. (Placements, -20 slots, are left as they were: nothing of theirs was seen hidden.) */
static double m_fx_bias;         /* modern_part: the part's pull (camera z), 0 for none */
static double m_fx_need;         /* effect-floor: the face's own pull (camera z) past the floors retail draws first */

/* the factor (0..1] an effect face is scaled toward the eye by: its mean depth less the larger of m_fx_bias and
 * m_fx_need, to a quarter at most */
static double effect_bias_scale(int n, const MVertex *const *v) {
    double z = 0.0, s;
    int j;

    for (j = 0; j < n; j++) {
        z += v[j]->z;
    }
    z /= n;
    if (!(z > 64.0)) {
        return 1.0;
    }
    s = (z - (m_fx_need > m_fx_bias ? m_fx_need : m_fx_bias)) / z;
    return s < 0.25 ? 0.25 : s;
}

/* effect-near: retail's near cut of an effect face (keep_z's near side on the face's OT depth, from camera z
 * clamped as the GTE's SZ is); 1: retail drops it */
static int effect_near_cut(const RModelPart *m, int n, const MVertex *const *v, int depth_bias) {
    int k, sum = 0;

    for (k = 0; k < n; k++) {
        const double z = v[k]->z;

        sum += z <= 0.0 ? 0 : z >= 65535.0 ? 65535 : (int)z;
    }
    return (short)((n == 3 ? (sum >> 5) / 3 : sum >> 7) + depth_bias) <= m->near_z;
}

/* effect-size: the GPU skips a triangle whose box is 1024 or more pixels wide or 512 or more high (ps_emit); for an
 * effect face, from its recorded screen corners: bit 0 the triangle (0, 1, 2) is skipped, bit 1 (1, 2, 3).
 * m_seam_h (a seamless door's other side: its record's camera stands in the doorway, where its shots fly past it): from
 * where the picture's camera has them, projected as the GTE does with this H */
static int m_seam_h;

static int effect_too_large(const PsVertex *const *sv, const MVertex *const *v, int n) {
    int mask = 0, h, k;
    PsVertex at[4];
    const PsVertex *atp[4];

    if (m_seam_h != 0) {
        for (k = 0; k < n; k++) {
            double q = v[k]->z * 2.0 > m_seam_h ? (double)m_seam_h / v[k]->z : 2.0;
            double x = v[k]->x * q, y = v[k]->y * q;

            at[k].sx = (int16_t)(x < -1024.0 ? -1024.0 : x > 1023.0 ? 1023.0 : x);
            at[k].sy = (int16_t)(y < -1024.0 ? -1024.0 : y > 1023.0 ? 1023.0 : y);
            atp[k] = &at[k];
        }
        sv = atp;
    }

    for (h = 0; h < (n == 4 ? 2 : 1); h++) {
        int x0 = sv[h]->sx, x1 = x0, y0 = sv[h]->sy, y1 = y0;

        for (k = h + 1; k < h + 3; k++) {
            x0 = sv[k]->sx < x0 ? sv[k]->sx : x0;
            x1 = sv[k]->sx > x1 ? sv[k]->sx : x1;
            y0 = sv[k]->sy < y0 ? sv[k]->sy : y0;
            y1 = sv[k]->sy > y1 ? sv[k]->sy : y1;
        }
        mask |= (x1 - x0 >= 1024 || y1 - y0 >= 512) << h;
    }
    return mask;
}

/* m_emit, a face lying in a world face pulled toward the eye first */
static void m_emit_part(const MFace *f, int n, const MVertex *const *v, const uint8_t (*uv)[2], const uint8_t (*c)[3],
    int gouraud) {
    if (m_fx_bias > 0.0) {
        double sc = effect_bias_scale(n, v);

        if (sc < 1.0) {
            MVertex q[4];
            const MVertex *qv[4];
            int k;

            for (k = 0; k < n; k++) {
                q[k].x = (float)(v[k]->x * sc);
                q[k].y = (float)(v[k]->y * sc);
                q[k].z = (float)(v[k]->z * sc);
                qv[k] = &q[k];
            }
            m_emit(f, n, qv, uv, c, gouraud);
            return;
        }
        m_emit(f, n, v, uv, c, gouraud);
        return;
    }
    if (face_on_surface(v, n)) {
        MVertex q[4];
        const MVertex *qv[4];
        int k;

        for (k = 0; k < n; k++) {
            double x = v[k]->x, y = v[k]->y, z = v[k]->z;

            pull_to_eye(&x, &y, &z);
            q[k].x = (float)x;
            q[k].y = (float)y;
            q[k].z = (float)z;
            qv[k] = &q[k];
        }
        m_emit(f, n, qv, uv, c, gouraud);
        return;
    }
    m_emit(f, n, v, uv, c, gouraud);
}

/* a quad with the half the GPU skips left out (effect-size: bit 0 the triangle (0, 1, 2), bit 1 (1, 2, 3)) */
static void m_emit_quad(const MFace *f, int skip, const MVertex *const *v, const uint8_t (*uv)[2],
    const uint8_t (*c)[3], int gouraud) {
    if (skip == 0) {
        m_emit_part(f, 4, v, uv, c, gouraud);
    } else if (skip != 3) {
        const int o = skip == 1; /* the half drawn starts at corner 1 when the first one is skipped */
        const MVertex *tv[3] = { v[o], v[o + 1], v[o + 2] };
        const uint8_t tuv[3][2] = { { uv[o][0], uv[o][1] }, { uv[o + 1][0], uv[o + 1][1] },
            { uv[o + 2][0], uv[o + 2][1] } };

        m_emit_part(f, 3, tv, tuv, gouraud ? c + o : c, gouraud);
    }
}

/* ---- decal-embed: a decal set into the wall it is drawn on, lifted by its OT depth bias ---------------- */

/* Some decals are not in their wall's plane but inside the wall: area 27's red writing (object model 477, the
 * same picture as area 4's) lies in the plane of the upper wall, 120 units behind the face of the lower wall
 * that steps out under it, where it shows. Retail draws it there by the object's OT depth bias (`depth_bias` -5
 * in its area record: world_draw_objects sets sp->ot 5 slots, 160 units of camera z, nearer): the wall's key is
 * its farthest corner, the writing's its mean depth minus 160, so it always comes after the wall. The depth
 * buffer knows no OT, the wall won, and the writing was gone (walltext-invisible). So a decal with a negative OT
 * bias that lies behind an opaque world face of the picture, parallel to it (within about 6 degrees), seen
 * through it (its corners' view rays meet the face's plane inside the face's box) and no deeper than the bias
 * (each corner's camera z behind the face's plane along its view ray, 32 units a slot) is pulled toward the eye
 * by that depth as well as the usual 4 + z/512: it lands just in front of the face, as a decal lying in it
 * would. Only decals the game itself lifts move, and only out of a face they are embedded in by less than the
 * game's own lift; a decal behind a face it does not run parallel to (a corner, a pillar's side) stays hidden.
 * Returns the depth (camera z), 0 when the decal lies in no such face. */
static double decal_embed_depth(const MVertex *v, int n, double bound) {
    double pn[3] = { 0.0, 0.0, 0.0 }, far2 = 0.0, len = 0.0, best = 0.0;
    int k, j, c, ib = 0;

    if (n < 3 || surf_n == 0 || !(bound > 0.0)) {
        return 0.0;
    }
    /* the part's plane in camera space: vertex 0, the one farthest from it, the one farthest off that line */
    for (k = 1; k < n; k++) {
        double dx = v[k].x - v[0].x, dy = v[k].y - v[0].y, dz = v[k].z - v[0].z, d2 = dx * dx + dy * dy + dz * dz;

        if (d2 > far2) {
            far2 = d2;
            ib = k;
        }
    }
    for (k = 1; k < n; k++) {
        double ux = v[ib].x - v[0].x, uy = v[ib].y - v[0].y, uz = v[ib].z - v[0].z;
        double wx = v[k].x - v[0].x, wy = v[k].y - v[0].y, wz = v[k].z - v[0].z;
        double cx = uy * wz - uz * wy, cy = uz * wx - ux * wz, cz = ux * wy - uy * wx, l2 = cx * cx + cy * cy + cz * cz;

        if (l2 > len) {
            len = l2;
            pn[0] = cx;
            pn[1] = cy;
            pn[2] = cz;
        }
    }
    if (!(far2 > 1.0) || !(len > far2)) {
        return 0.0;
    }
    len = sqrt(len);
    for (c = 0; c < 3; c++) {
        pn[c] /= len;
    }
    for (k = 0; k < surf_n; k++) {
        const Surface *s = &surf[k];
        double dot = pn[0] * s->n[0] + pn[1] * s->n[1] + pn[2] * s->n[2], deepest = 0.0;
        float lo[3] = { 0.0f, 0.0f, 0.0f }, hi[3] = { 0.0f, 0.0f, 0.0f };

        if ((dot < 0.0 ? -dot : dot) < SURFACE_COS || (s->d < 1.0 && s->d > -1.0)) {
            continue;
        }
        for (j = 0; j < n; j++) {
            double nv = s->n[0] * v[j].x + s->n[1] * v[j].y + s->n[2] * v[j].z, t, q[3], deficit;

            /* the corner's view ray meets the face's plane at t (t > 0: in front of the eye; t < 1: before the
             * corner, which is behind the face) */
            if (nv < 1e-9 && nv > -1e-9) {
                break;
            }
            t = s->d / nv;
            q[0] = v[j].x * t;
            q[1] = v[j].y * t;
            q[2] = v[j].z * t;
            deficit = v[j].z - q[2];
            if (!(t > 0.0) || q[2] < 16.0 || deficit > bound) {
                break;
            }
            deepest = deficit > deepest ? deficit : deepest;
            for (c = 0; c < 3; c++) {
                float x = (float)q[c];

                lo[c] = (j == 0 || x < lo[c]) ? x : lo[c];
                hi[c] = (j == 0 || x > hi[c]) ? x : hi[c];
            }
        }
        /* not seen through this face, deeper than the bias, or lying in it (the plain decal pull does) */
        if (j < n || deepest <= SURFACE_DIST) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            if (s->lo[c] > hi[c] + 1.0f || s->hi[c] < lo[c] - 1.0f) {
                break;
            }
        }
        if (c == 3 && deepest > best) {
            best = deepest;
        }
    }
    return best;
}

/* ---- ground-embed: ground items and area objects sunk into the floor they lie on --------------------- */

/* Some ground items and area objects lie partly or wholly under the floor face they rest on: a Cune a creature
 * dropped in area 12 (item model 663, 175 vertices) rests 56 to 74 units under the floor's face, and the bone
 * piles of area 12 (object models 440, 441) and area 11 (256, 258) are sunk by up to 150. The game places them
 * by its collision floor, not the faces drawn. Retail shows them whole by the OT alone: the floor's key is its
 * farthest corner (72 for the Cune's floor face at camera z 1,900), a model face's its mean depth (60 to 63
 * for the Cune), so the whole part comes after the floor. The depth buffer has no OT and the floor hid them
 * (cune-underfloor). So a part of a ground item or area object seen through a floor face (an opaque world
 * face facing the eye that lies within 60 degrees of level) is pulled toward the eye in front of that face when
 * retail draws the whole part after it (the face's OT key is above every face key of the part), and the part lies
 * on the floor: every corner within GROUND_EMBED_MAX of the face's plane, above or below it (the 512-unit body a
 * falling item has in the collision test, halved: not an item on the floor of a room below, nor a pillar, a
 * tablet or a hanging sheet standing on the floor with its foot in it). Every other world face in front of the
 * part (a wall, a pillar, a floor retail draws after the part) keeps hiding what it hid: the pull stops short
 * of it. The picture does not move (the pull is along the view rays). Returns the depth to pull by (camera
 * z), 0 for none.
 *
 * One part can hold several separate pieces: a table setting on area 5's floor is one area object part (model
 * 310, 67 vertices) holding two plates lying on the floor and a vase standing beside them, 557 units tall
 * (floor-plates). Judged as one, the vase's height failed "lies on the floor" for the plates too, and the far
 * plate's face keys were above those of the small floor faces the near plate's edge dips under, so the plates'
 * inner discs (up to 36 units under the floor face, drawn over it by retail's OT) stayed cut off. So the rule is applied to each
 * piece on its own: the vertices the part's faces join (part_pieces), each with its own corners, keys and
 * pull (a vertex no face uses is in no piece: it is not drawn).
 *
 * A ground item can also lie deeper under a floor face that lies right over it, where retail's OT itself draws the
 * floor last (cune-under-ground, 2026-12-07): in area 32 a Cune (item model 663) rests 230 to 300 units under a
 * sloping floor face 1,000 units across (level 0.94). The face's key, its farthest corner (camera z 1,744: 54), is
 * under the Cune's (its mean depth, z 1,920: 60), so the PS1 and the oracle hide it too: an item the player can
 * walk to and pick up but never see. The game rests items on its collision floor (ground_items_update: the fall
 * stops where the floor is 512 under the body's top), and a drawn floor face over an item and within that body is
 * not a floor it could have landed on: it is the drawn floor of the spot the item lies on. So a piece of a ground
 * item is also pulled in front of a floor face when a corner of the piece lies straight under the face (along the
 * world's up, inside it) and every corner is within GROUND_ITEM_EMBED_MAX of its plane, whatever the keys. A floor
 * the item lies past (a ledge's top face hiding an item on the floor beyond its edge: no corner is under it) and an
 * item 512 or more under keep the depth test; area objects (pillars, tablets, bones) keep the rule above. */
#define GROUND_EMBED_MAX 256.0  /* a part's corners at most this far from the floor face's plane */
#define GROUND_EMBED_LEVEL 0.5  /* a floor: its normal within 60 degrees of up */
#define GROUND_ITEM_EMBED_MAX 512.0 /* (cune-under-ground) a ground item's corners under a floor face over it: its
                                       collision body (ground_items_update's req.height) */

static double m_up[3];          /* the world's up in camera space (the picture's camera), m_up_ok 0: unknown */
static int m_up_ok;

static int *m_piece;            /* (ground-embed) each vertex's piece (the vertices the part's faces join), -1: none */
static int *m_piece_id;         /* (part_pieces' work: each root's piece) */
static unsigned char *m_piece_used;
static double *m_sunk;          /* each piece's pull (camera z), 0 for none */
static int m_piece_cap, m_sunk_cap;

static int piece_root(int *up, int a) {
    while (up[a] != a) {
        up[a] = up[up[a]];
        a = up[a];
    }
    return a;
}

/* a face's corners ia and ib (byte offsets) are in one piece */
static void piece_join(int n, unsigned ia, unsigned ib) {
    int a, b;

    /* (out-of-range indices read vertex 0, as the face loops do) */
    a = ia + 8u > (unsigned)n * 8u ? 0 : (int)(ia / 8u);
    b = ib + 8u > (unsigned)n * 8u ? 0 : (int)(ib / 8u);
    m_piece_used[a] = m_piece_used[b] = 1;
    a = piece_root(m_piece, a);
    b = piece_root(m_piece, b);
    if (a != b) {
        m_piece[a > b ? a : b] = a > b ? b : a;
    }
}

/* the part's pieces: m_piece[j] for each of its n vertices (0 .. count - 1, in the order of their first vertex;
 * -1 for a vertex no face uses); returns the count, 0 when out of memory */
static int part_pieces(const Part *o, int n) {
    const RModelPart *m = o->m;
    int k, count = 0;

    if (n > m_piece_cap) {
        int *p = realloc(m_piece, (size_t)n * sizeof *p), *q;
        unsigned char *u;

        if (p == NULL) {
            return 0;
        }
        m_piece = p;
        q = realloc(m_piece_id, (size_t)n * sizeof *q);
        if (q == NULL) {
            return 0;
        }
        m_piece_id = q;
        u = realloc(m_piece_used, (size_t)n);
        if (u == NULL) {
            return 0;
        }
        m_piece_used = u;
        m_piece_cap = n;
    }
    for (k = 0; k < n; k++) {
        m_piece[k] = k;
        m_piece_used[k] = 0;
    }
    {
        const RWorldFT3 *fc = faces_ft3(o);

        for (k = 0; k < m->n_ft3; k++, fc++) {
            piece_join(n, fc->i0, fc->i1);
            piece_join(n, fc->i0, fc->i2);
        }
    }
    {
        const RWorldFT4 *fc = faces_ft4(o);

        for (k = 0; k < m->n_ft4; k++, fc++) {
            piece_join(n, fc->i0, fc->i1);
            piece_join(n, fc->i0, fc->i2);
            piece_join(n, fc->i0, fc->i3);
        }
    }
    {
        const RWorldGT3 *fc = faces_gt3(o);

        for (k = 0; k < m->n_gt3; k++, fc++) {
            piece_join(n, fc->i0, fc->i1);
            piece_join(n, fc->i0, fc->i2);
        }
    }
    {
        const RWorldGT4 *fc = faces_gt4(o);

        for (k = 0; k < m->n_gt4; k++, fc++) {
            piece_join(n, fc->i0, fc->i1);
            piece_join(n, fc->i0, fc->i2);
            piece_join(n, fc->i0, fc->i3);
        }
    }
    /* (a root is its piece's lowest vertex: number the roots in order, then give each vertex its root's number) */
    for (k = 0; k < n; k++) {
        m_piece[k] = piece_root(m_piece, k);
        if (m_piece[k] == k && m_piece_used[k]) {
            m_piece_id[k] = count++;
        }
    }
    for (k = 0; k < n; k++) {
        m_piece[k] = m_piece_used[k] ? m_piece_id[m_piece[k]] : -1;
    }
    return count;
}

/* the highest OT key of the faces of one piece of the part (the key the drawers give each: its mean depth,
 * m_key) */
static int part_key_max(const Part *o, const MVertex *mv, int n, int piece) {
    const RModelPart *m = o->m;
    int k, key = -0x7fffffff;
#define KV(index) (((unsigned)(index) + 8u > (unsigned)n * 8u) ? &mv[0] : &mv[(index) / 8u])
#define KP(index) (m_piece[((unsigned)(index) + 8u > (unsigned)n * 8u) ? 0 : (index) / 8u] == piece)
    {
        const RWorldFT3 *fc = faces_ft3(o);

        for (k = 0; k < m->n_ft3; k++, fc++) {
            const MVertex *v[3] = { KV(fc->i0), KV(fc->i1), KV(fc->i2) };
            int s = m_key(m, v, 3, fc->depth_bias);

            key = KP(fc->i0) && s > key ? s : key;
        }
    }
    {
        const RWorldFT4 *fc = faces_ft4(o);

        for (k = 0; k < m->n_ft4; k++, fc++) {
            const MVertex *v[4] = { KV(fc->i0), KV(fc->i1), KV(fc->i2), KV(fc->i3) };
            int s = m_key(m, v, 4, fc->depth_bias);

            key = KP(fc->i0) && s > key ? s : key;
        }
    }
    {
        const RWorldGT3 *fc = faces_gt3(o);

        for (k = 0; k < m->n_gt3; k++, fc++) {
            const MVertex *v[3] = { KV(fc->i0), KV(fc->i1), KV(fc->i2) };
            int s = m_key(m, v, 3, fc->depth_bias);

            key = KP(fc->i0) && s > key ? s : key;
        }
    }
    {
        const RWorldGT4 *fc = faces_gt4(o);

        for (k = 0; k < m->n_gt4; k++, fc++) {
            const MVertex *v[4] = { KV(fc->i0), KV(fc->i1), KV(fc->i2), KV(fc->i3) };
            int s = m_key(m, v, 4, fc->depth_bias);

            key = KP(fc->i0) && s > key ? s : key;
        }
    }
#undef KP
#undef KV
    return key;
}

/* q (on the face's plane) inside the convex face p (normal n; a quad's corners in the PS1's order, 0 1 / 2 3) */
static int prim_contains(const RPrim *p, int nv, const double n[3], const double q[3]) {
    static const int ring3[3] = { 0, 1, 2 }, ring4[4] = { 0, 1, 3, 2 };
    const int *ring = nv == 4 ? ring4 : ring3;
    int j, sign = 0;

    for (j = 0; j < nv; j++) {
        const RVertex *a = &p->v[ring[j]], *b = &p->v[ring[(j + 1) % nv]];
        double e[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, w[3] = { q[0] - a->x, q[1] - a->y, q[2] - a->z };
        double c = n[0] * (e[1] * w[2] - e[2] * w[1]) + n[1] * (e[2] * w[0] - e[0] * w[2]) +
                   n[2] * (e[0] * w[1] - e[1] * w[0]);
        int s = c > 1e-6 ? 1 : c < -1e-6 ? -1 : 0;

        if (s != 0) {
            if (sign != 0 && s != sign) {
                return 0;
            }
            sign = s;
        }
    }
    return 1;
}

/* the world's up in camera space, from the picture's camera (the interpolated one, else the tick's) */
static void ground_camera(const RDrawCtx *ctx) {
    RCamera c;
    const RCamera *cc = NULL;
    double l;

    m_up_ok = 0;
    if (ctx->ip != NULL && ctx->ip->on && ctx->ip->view.valid) {
        cc = &ctx->ip->view;
    } else if (render_camera_of(ctx->cur, &c)) {
        cc = &c;
    }
    if (cc == NULL) {
        return;
    }
    /* (camera = r (world - eye) + t; the PS1's y grows downward: up is r times (0, -1, 0)) */
    m_up[0] = -cc->r[0][1];
    m_up[1] = -cc->r[1][1];
    m_up[2] = -cc->r[2][1];
    l = sqrt(m_up[0] * m_up[0] + m_up[1] * m_up[1] + m_up[2] * m_up[2]);
    if (l > 1e-9) {
        m_up[0] /= l;
        m_up[1] /= l;
        m_up[2] /= l;
        m_up_ok = 1;
    }
}

static double ground_embed_depth(const Part *o, const MVertex *v, int n, int piece) {
    double need = 0.0, limit = 1e30, zmax = 0.0;
    float slo[2] = { 1e30f, 1e30f }, shi[2] = { -1e30f, -1e30f };
    int k, j, c, key_max = 0, keyed = 0, covered;
    double level;

    if (!m_up_ok || n < 1 || surf_list == NULL) {
        return 0.0;
    }
    /* the piece's screen box (x/z, y/z) and depth; none near the eye */
    for (j = 0; j < n; j++) {
        if (m_piece[j] != piece) {
            continue;
        }
        if (!(v[j].z > 16.0f)) {
            return 0.0;
        }
        for (c = 0; c < 2; c++) {
            float x = (&v[j].x)[c] / v[j].z;

            slo[c] = x < slo[c] ? x : slo[c];
            shi[c] = x > shi[c] ? x : shi[c];
        }
        zmax = v[j].z > zmax ? v[j].z : zmax;
    }
    for (k = 0; k < surf_n; k++) {
        const Surface *s = &surf[k];
        const RPrim *p = &surf_list->prims[s->prim];
        int nv = (p->flags & R_PRIM_QUAD) ? 4 : 3, hidden = 0;
        double pn[3], pd, deepest = 0.0, shallowest = 1e30, reach = 0.0;

        /* behind the part, or beside it on the screen */
        if (s->lo[2] >= zmax || (!s->near_eye && (s->slo[0] > shi[0] || s->shi[0] < slo[0] || s->slo[1] > shi[1] ||
                                                     s->shi[1] < slo[1]))) {
            continue;
        }
        /* the eye's side positive: e = n . p - d, the eye at e = -d */
        for (c = 0; c < 3; c++) {
            pn[c] = s->d > 0.0 ? -s->n[c] : s->n[c];
        }
        pd = s->d > 0.0 ? -s->d : s->d;
        if (pd > -1.0) {
            continue;
        }
        for (j = 0; j < n; j++) {
            double nv3 = pn[0] * v[j].x + pn[1] * v[j].y + pn[2] * v[j].z, e = nv3 - pd, t, q[3];

            if (m_piece[j] != piece || e >= -0.5 || nv3 > -1e-9) {
                continue;
            }
            /* the corner's view ray meets the face's plane at t (0 < t < 1: before the corner) inside the face */
            t = pd / nv3;
            q[0] = v[j].x * t;
            q[1] = v[j].y * t;
            q[2] = v[j].z * t;
            if (!(t > 0.0 && t < 1.0) || !prim_contains(p, nv, pn, q)) {
                continue;
            }
            hidden++;
            deepest = v[j].z - q[2] > deepest ? v[j].z - q[2] : deepest;
            shallowest = v[j].z - q[2] < shallowest ? v[j].z - q[2] : shallowest;
        }
        if (hidden == 0) {
            continue;
        }
        /* lying on the floor: every corner within GROUND_EMBED_MAX of its plane, above or below (not a pillar, a
         * tablet or a hanging sheet standing on it, whose foot is meant to be in the floor) */
        for (j = 0; j < n; j++) {
            double e = pn[0] * v[j].x + pn[1] * v[j].y + pn[2] * v[j].z - pd;

            e = e > 0.0 ? e : -e;
            reach = m_piece[j] == piece && e > reach ? e : reach;
        }
        if (!keyed) {
            key_max = part_key_max(o, v, n, piece);
            keyed = 1;
        }
        /* cune-under-ground: a ground item under this floor face (a corner of the piece straight under it, from the
         * world's up) and within its body of it is drawn over it whatever the OT keys say */
        level = pn[0] * m_up[0] + pn[1] * m_up[1] + pn[2] * m_up[2];
        covered = 0;
        if (o->kind == R_KIND_ITEM && level >= GROUND_EMBED_LEVEL && reach <= GROUND_ITEM_EMBED_MAX) {
            for (j = 0; j < n && !covered; j++) {
                double e = pn[0] * v[j].x + pn[1] * v[j].y + pn[2] * v[j].z - pd, sh = -e / level, q[3];

                if (m_piece[j] != piece || e >= 0.0) {
                    continue;
                }
                for (c = 0; c < 3; c++) {
                    q[c] = (&v[j].x)[c] + m_up[c] * sh;
                }
                covered = prim_contains(p, nv, pn, q);
            }
        }
        if ((level >= GROUND_EMBED_LEVEL && p->ot_key > key_max && reach <= GROUND_EMBED_MAX) || covered) {
            need = deepest > need ? deepest : need;
        } else {
            limit = shallowest < limit ? shallowest : limit;
        }
    }
    if (need > limit - 1.0) {
        need = limit - 1.0;
    }
    return need > 0.0 ? need : 0.0;
}

/* effect-floor: how far (camera z) an effect face must come toward the eye to be over the floor faces retail draws
 * before it. Retail orders an effect face by its own key (its mean depth, 7 slots nearer) against a world face's
 * key (its farthest corner), so a face of the Berserker's flame reaching hundreds of units down into the floor in
 * front of the caster is drawn over the floor tile it lies under whenever that tile's far corner is behind it; the
 * 224 units of effect-bias only let the top of it through. Each effect face is pulled in front of the level world
 * faces (floors, within 60 degrees of the world's up) it overlaps on the screen with a corner under their plane,
 * reaching behind its nearest corner (the floor it stands in, not one wholly in front of it that a depth bias
 * sorts late: retail cuts those near faces into pieces with their own keys) and whose key is above the face's
 * (drawn before it); never up to a wall or other non-level face covering one of its corners (the pull stops a unit
 * short), so an effect still never shows through a wall. A floor retail draws after the face neither pulls nor
 * stops it. */
static double effect_floor_need(const MVertex *const *v, int n, int key) {
    double need = 0.0, limit = 1e30;
    float slo[2] = { 1e30f, 1e30f }, shi[2] = { -1e30f, -1e30f };
    double zmax = 0.0, zmin = 1e30;
    int k, j, c;

    if (!m_up_ok || surf_list == NULL) {
        return 0.0;
    }
    for (j = 0; j < n; j++) {
        if (!(v[j]->z > 16.0f)) {
            return 0.0;
        }
        for (c = 0; c < 2; c++) {
            float x = (&v[j]->x)[c] / v[j]->z;

            slo[c] = x < slo[c] ? x : slo[c];
            shi[c] = x > shi[c] ? x : shi[c];
        }
        zmax = v[j]->z > zmax ? v[j]->z : zmax;
        zmin = v[j]->z < zmin ? v[j]->z : zmin;
    }
    for (k = 0; k < surf_n; k++) {
        const Surface *s = &surf[k];
        const RPrim *p = &surf_list->prims[s->prim];
        int nv = (p->flags & R_PRIM_QUAD) ? 4 : 3, hidden = 0, under = 0;
        double pn[3], pd, deepest = 0.0, shallowest = 1e30, level;

        if (s->lo[2] >= zmax || (!s->near_eye && (s->slo[0] > shi[0] || s->shi[0] < slo[0] || s->slo[1] > shi[1] ||
                                                     s->shi[1] < slo[1]))) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            pn[c] = s->d > 0.0 ? -s->n[c] : s->n[c];
        }
        pd = s->d > 0.0 ? -s->d : s->d;
        if (pd > -1.0) {
            continue;
        }
        level = pn[0] * m_up[0] + pn[1] * m_up[1] + pn[2] * m_up[2];
        for (j = 0; j < n; j++) {
            double nv3 = pn[0] * v[j]->x + pn[1] * v[j]->y + pn[2] * v[j]->z, e = nv3 - pd, t, q[3];

            if (e >= -0.5 || nv3 > -1e-9) {
                continue;
            }
            t = pd / nv3;
            if (!(t > 0.0 && t < 1.0)) {
                continue;
            }
            q[0] = v[j]->x * t;
            q[1] = v[j]->y * t;
            q[2] = v[j]->z * t;
            /* (a floor: any corner under its plane; the face can cross the floor face with no corner under it on
             * the screen, a long flame does) */
            under++;
            deepest = v[j]->z - q[2] > deepest ? v[j]->z - q[2] : deepest;
            if (level < GROUND_EMBED_LEVEL && prim_contains(p, nv, pn, q)) {
                hidden++;
                shallowest = v[j]->z - q[2] < shallowest ? v[j]->z - q[2] : shallowest;
            }
        }
        if (level >= GROUND_EMBED_LEVEL) {
            if (under > 0 && p->ot_key > key && s->hi[2] > zmin) {
                need = deepest > need ? deepest : need;
            }
        } else if (hidden > 0) {
            limit = shallowest < limit ? shallowest : limit;
        }
    }
    if (need > limit - 1.0) {
        need = limit - 1.0;
    }
    return need > 0.0 ? need + 4.0 : 0.0;
}

/* M2h: a vertex-animated part's vertices jumped between the ticks (every one moved more than R_SNAP_PART_DIST, measured
 * through the pose: world units): the animation restarted, or set the mesh somewhere else. Area 6's falling
 * corpses (objects 24 and 25) drop by their posed vertices, about 800 units a tick, then go back up to the ceiling
 * in one tick (about 9,900 units) and fall again; lerped, the corpse flew back up through the picture. A shape that
 * stays where it is and throws a part of itself out as far (area 5's worm biting) is in motion, no jump. */
static int part_vertices_jumped(const Part *o, const RWorldVec *pv, const RPose *pose) {
    int n = o->m->n_vertices, k, i;

    for (k = 0; k < n; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        double d[3] = { v->x - pv[k].x, v->y - pv[k].y, v->z - pv[k].z }, d2 = 0.0;

        for (i = 0; i < 3; i++) {
            double e = pose->m[i][0] * d[0] + pose->m[i][1] * d[1] + pose->m[i][2] * d[2];

            d2 += e * e;
        }
        if (d2 <= R_SNAP_PART_DIST * R_SNAP_PART_DIST) {
            return 0;
        }
    }
    return n > 0;
}

/* set by render_model_draw around modern_part: the part is the first-person shield and drawn transparent */
static int m_ghost;

static void modern_part(const Part *o, const RPose *pose, const RModelPart *pm, double s, RDrawList *out) {
    const RModelPart *m = o->m;
    int n = m->n_vertices, k, j, semi = part_semi(m), div = m->drawer == R_MODEL_DIV;
    r_u32 abr = part_abr(m);
    double part_pull = 0.0, part_embed;
    int decal_lift, ground, pieces = 0, sunk_any = 0, inside, near_cut;
    /* M2h: vertex-animated parts (the posed vertices change) lerp their vertices when the counts match */
    const RWorldVec *pv = pm != NULL && s < 1.0 && pm->n_vertices == m->n_vertices
                              ? (const RWorldVec *)(const void *)((const unsigned char *)pm + pm->vertices)
                              : NULL;
    MFace f;

    if (pv != NULL && part_vertices_jumped(o, pv, pose)) {
        pv = NULL; /* the animation restarted: the latest tick's vertices, as a moved part snaps */
    }
    if (n > m_cap) {
        MVertex *p = realloc(m_verts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        m_verts = p;
        m_cap = n;
    }
    /* shadows lie on the floor and decals on a wall or floor: the whole part pulled toward the eye */
    if (o->kind == R_KIND_SHADOW || part_is_decal(o)) {
        part_pull = 1.0;
    }
    /* decal-embed: a decal the game lifts by its OT bias, set into a world face, comes out in front of it;
     * ground-embed: a piece of a ground item or area object sunk into the floor retail draws it over, likewise */
    part_embed = 0.0;
    decal_lift =
        part_pull != 0.0 && o->kind != R_KIND_SHADOW && m->ot_base < 0 && m->layer == R_LAYER_SCENE && !m->camera;
    ground = (o->kind == R_KIND_OBJECT || o->kind == R_KIND_ITEM) && m->layer == R_LAYER_SCENE && !m->camera;
    if (decal_lift || ground) {
        for (k = 0; k < n; k++) {
            const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
            MVertex *c = &m_verts[k];
            double vx = v->x, vy = v->y, vz = v->z;

            if (pv != NULL) {
                vx = pv[k].x + (vx - pv[k].x) * s;
                vy = pv[k].y + (vy - pv[k].y) * s;
                vz = pv[k].z + (vz - pv[k].z) * s;
            }
            c->x = (float)(pose->t[0] + (pose->m[0][0] * vx + pose->m[0][1] * vy + pose->m[0][2] * vz));
            c->y = (float)(pose->t[1] + (pose->m[1][0] * vx + pose->m[1][1] * vy + pose->m[1][2] * vz));
            c->z = (float)(pose->t[2] + (pose->m[2][0] * vx + pose->m[2][1] * vy + pose->m[2][2] * vz));
        }
        surfaces_collect(out);
        if (decal_lift) {
            part_embed = decal_embed_depth(m_verts, n, 32.0 * -m->ot_base);
        }
        /* (each piece on its own: a plate and the vase beside it can be one part) */
        if (ground) {
            pieces = part_pieces(o, n);
            if (pieces > m_sunk_cap) {
                double *p = realloc(m_sunk, (size_t)pieces * sizeof *p);

                if (p == NULL) {
                    pieces = 0;
                } else {
                    m_sunk = p;
                    m_sunk_cap = pieces;
                }
            }
            for (j = 0; j < pieces; j++) {
                m_sunk[j] = ground_embed_depth(o, m_verts, n, j);
                sunk_any |= m_sunk[j] > 0.0;
            }
        }
    }
    for (k = 0; k < n; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        MVertex *c = &m_verts[k];
        double vx = v->x, vy = v->y, vz = v->z, x, y, z;
        double sunk = sunk_any && m_piece[k] >= 0 ? m_sunk[m_piece[k]] : 0.0;
        double pull = part_pull != 0.0 || sunk > 0.0 ? 1.0 : 0.0, embed = sunk > part_embed ? sunk : part_embed;

        if (pv != NULL) {
            vx = pv[k].x + (vx - pv[k].x) * s;
            vy = pv[k].y + (vy - pv[k].y) * s;
            vz = pv[k].z + (vz - pv[k].z) * s;
        }
        x = pose->t[0] + (pose->m[0][0] * vx + pose->m[0][1] * vy + pose->m[0][2] * vz);
        y = pose->t[1] + (pose->m[1][0] * vx + pose->m[1][1] * vy + pose->m[1][2] * vz);
        z = pose->t[2] + (pose->m[2][0] * vx + pose->m[2][1] * vy + pose->m[2][2] * vz);

        if (pull != 0.0 && embed > 0.0 && z > 64.0) {
            double sc = (z - (4.0 + z / 512.0) - embed) / z;

            x *= sc;
            y *= sc;
            z *= sc;
        } else if (pull != 0.0) {
            pull_to_eye(&x, &y, &z);
        }
        c->x = (float)x;
        c->y = (float)y;
        c->z = (float)z;
    }
    /* door-zfight: the other parts of creatures (the doors are creatures: vis_table_a), area objects and ground
     * items, face by face against the world faces near them */
    surf_near_n = 0;
    if (part_pull == 0.0 && !sunk_any &&
            (o->kind == R_KIND_CREATURE || o->kind == R_KIND_OBJECT || o->kind == R_KIND_ITEM) &&
            m->layer == R_LAYER_SCENE && !m->camera) {
        surfaces_collect(out);
        surfaces_near(m_verts, n);
    }
    /* effect-bias: an effect's faces as near as its OT slots put them */
    m_fx_bias = o->kind == R_KIND_EFFECT && m->layer == R_LAYER_SCENE && !m->camera && m->ot_base < 0
                    ? 32.0 * -m->ot_base
                    : 0.0;
    if (m_fx_bias > 0.0) {
        surfaces_collect(out);
    }
    /* effect-inside: the eye inside an effect (the Hallow Mage's and the Necron's clouds grow around the player):
     * retail's GTE still projected the faces beside and behind the eye (near_z 11 drops only those with a short
     * z of 11 or less) into polygons over much of the screen, so the cloud tints the view; with back faces culled
     * the inside of the cloud showed nothing. Both sides of its faces are drawn, so the far wall of the cloud is
     * seen from within; effect-floor is off for it (pulled over the floor, the cloud's lower half tinted the floor,
     * which retail's cut pieces keep clear) */
    inside = 0;
    if (o->kind == R_KIND_EFFECT && m->layer == R_LAYER_SCENE && !m->camera && n > 0) {
        float lo[3] = { m_verts[0].x, m_verts[0].y, m_verts[0].z }, hi[3] = { lo[0], lo[1], lo[2] };

        for (k = 1; k < n; k++) {
            const float p3[3] = { m_verts[k].x, m_verts[k].y, m_verts[k].z };

            for (j = 0; j < 3; j++) {
                lo[j] = p3[j] < lo[j] ? p3[j] : lo[j];
                hi[j] = p3[j] > hi[j] ? p3[j] : hi[j];
            }
        }
        inside = lo[0] < 0.0f && hi[0] > 0.0f && lo[1] < 0.0f && hi[1] > 0.0f && lo[2] < 0.0f && hi[2] > 0.0f;
    }
    inside |= (m->made & R_MADE_BOTH_SIDES) != 0;
    /* effect-near: an effect keeps retail's near cut. world_draw_effects_placements draws effects with near_z 11:
     * a face whose OT depth is 11 or less (a mean camera z under about 380) is not drawn. The areas' ambient
     * particles (area 13's, model 118: additive billboards drifting about the player) pass within that of the
     * eye all the time; drawn there, a few of them filled the screen and washed the whole view out to yellow.
     * effect-size: those billboards are large (about 1,300 units); within a couple of thousand units they project
     * to 512 or more pixels high on the PS1's 320x240 screen, and its GPU skips such a triangle, so retail shows
     * the haze only at a distance. An effect face, or the half of a quad, the GPU skips is not drawn either */
    near_cut = o->kind == R_KIND_EFFECT && m->layer == R_LAYER_SCENE && !m->camera;
    memset(&f, 0, sizeof f);
    f.ghost = m_ghost;
    f.flat = (m->made & R_MADE_FLAT) != 0;
    f.back = m->fixed_key != 0;
    /* no-ao: a ground item is outside the ambient occlusion (render_draw_out_ms): small beside its 1000-unit disc,
     * it cast a dark halo about as wide as itself on the floor, which the pick-up (the same item, moved up to the
     * camera) slid over the floor and left around the held item */
    f.no_ao = o->kind == R_KIND_ITEM;
    f.out = out;
    f.path = m->path;
    f.layer = m->layer;
    /* effect-glow: an effect (effects.slots) is only ever drawn by mesh_draw_part_nccs (world_draw_effects_placements'
     * draw flags have neither 0x80 nor 0x40, model_draw): no depth cue, no tint, at any distance. Fogged per pixel as
     * the other models are, the player's magics came out in the area's fog colour (ICE SABRE's blue crystal brown in
     * the fire world, grey in area 6) and their additive glows, fogged toward black, all but vanished */
    f.fog = !(o->kind == R_KIND_EFFECT && m->drawer == R_MODEL_NCCS);
#define MVV(index) (((unsigned)(index) + 8u > (unsigned)n * 8u) ? &m_verts[0] : &m_verts[(index) / 8u])
#define SV(index) part_screen(o, (index))
#define NV(index) part_normal(o, (index))
    {
        const RWorldFT3 *fc = faces_ft3(o);

        for (k = 0; k < m->n_ft3; k++, fc++) {
            const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
            const PsVertex *sv[3] = { SV(fc->i0), SV(fc->i1), SV(fc->i2) };
            uint8_t uv[4][2], c[1][3];

            if (!inside && !(m_det(v[0], v[1], v[2]) > 0.0)) {
                continue;
            }
            if (near_cut && (effect_near_cut(m, 3, v, fc->depth_bias) || effect_too_large(sv, v, 3))) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut, div && ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384);
            f.ot_key = m_key(m, v, 3, fc->depth_bias);
            m_fx_need = m_fx_bias > 0.0 && !inside ? effect_floor_need(v, 3, f.ot_key) : 0.0;
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            rg_nccs(&o->light, NV(fc->normal), m->rgb, c[0]);
            m_emit_part(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldFT4 *fc = faces_ft4(o);

        for (k = 0; k < m->n_ft4; k++, fc++) {
            const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
            const PsVertex *sv[4] = { SV(fc->i0), SV(fc->i1), SV(fc->i2), SV(fc->i3) };
            int half;
            uint8_t uv[4][2], c[1][3];

            if (!inside && !(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                continue;
            }
            half = near_cut ? effect_too_large(sv, v, 4) : 0;
            if (near_cut && (effect_near_cut(m, 4, v, fc->depth_bias) || half == 3)) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut,
                div && (ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384 ||
                           ps_nclip(SV(fc->i3), SV(fc->i1), SV(fc->i2)) < -16384));
            f.ot_key = m_key(m, v, 4, fc->depth_bias);
            m_fx_need = m_fx_bias > 0.0 && !inside ? effect_floor_need(v, 4, f.ot_key) : 0.0;
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            rg_nccs(&o->light, NV(fc->normal), m->rgb, c[0]);
            m_emit_quad(&f, half, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldGT3 *fc = faces_gt3(o);

        for (k = 0; k < m->n_gt3; k++, fc++) {
            const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
            const PsVertex *sv[3] = { SV(fc->i0), SV(fc->i1), SV(fc->i2) };
            const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
            uint8_t uv[4][2], c[3][3];

            if (!inside && !(m_det(v[0], v[1], v[2]) > 0.0)) {
                continue;
            }
            if (near_cut && (effect_near_cut(m, 3, v, fc->depth_bias) || effect_too_large(sv, v, 3))) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut, div && ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384);
            f.ot_key = m_key(m, v, 3, fc->depth_bias);
            m_fx_need = m_fx_bias > 0.0 && !inside ? effect_floor_need(v, 3, f.ot_key) : 0.0;
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            for (j = 0; j < 3; j++) {
                rg_nccs(&o->light, nv[j], m->rgb, c[j]);
            }
            m_emit_part(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
    {
        const RWorldGT4 *fc = faces_gt4(o);

        for (k = 0; k < m->n_gt4; k++, fc++) {
            const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
            const PsVertex *sv[4] = { SV(fc->i0), SV(fc->i1), SV(fc->i2), SV(fc->i3) };
            int half;
            const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
            uint8_t uv[4][2], c[4][3];

            if (!inside && !(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                continue;
            }
            half = near_cut ? effect_too_large(sv, v, 4) : 0;
            if (near_cut && (effect_near_cut(m, 4, v, fc->depth_bias) || half == 3)) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut,
                div && (ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384 ||
                           ps_nclip(SV(fc->i3), SV(fc->i1), SV(fc->i2)) < -16384));
            f.ot_key = m_key(m, v, 4, fc->depth_bias);
            m_fx_need = m_fx_bias > 0.0 && !inside ? effect_floor_need(v, 4, f.ot_key) : 0.0;
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            for (j = 0; j < 4; j++) {
                rg_nccs(&o->light, nv[j], m->rgb, c[j]);
            }
            m_emit_quad(&f, half, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
#undef MVV
#undef SV
#undef NV
    m_fx_bias = 0.0;
    m_fx_need = 0.0;
}

/* ---- the PS1 look between the ticks ------------------------------------------------------------------ */

/* A part in a PS1-look picture between the ticks (M2h; docs/M2_HIGHFPS.md section 10): its pose for the picture
 * (part_interp: the world pose lerped and seen through the picture's camera; the hands lerped in camera space) as
 * the GTE holds one, the rotation in 4096ths and the translation whole, and its vertices projected again by RTPS
 * (ps_rtp: the UNR divide, whole pixels) with MODEL_PROJECT's depth-cue p. The drawers' replay then culls, keys,
 * lights and subdivides them as on a tick picture. Camera-space parts (screen-space effects) stay the tick's, as in
 * the modern picture. A part whose shape changes (vertex animation) is projected in the shape between the ticks'. */

static PsVertex *bt_verts;
static RWorldVec *bt_shape;
static int bt_cap;
static unsigned bt_build = ~0u, bt_index = ~0u;
static int bt_check;

static short bt_fix12(double v) {
    double r = floor(v * 4096.0 + 0.5);

    return (short)(r < -32768.0 ? -32768 : r > 32767.0 ? 32767 : r);
}

/* MODEL_PROJECT (src/game/model/model_draw.c): RTPS, SXY, SZ3 and the depth-cue p */
static void bt_project(const Part *o, const short rt[3][3], const int tr[3], PsVertex *dst) {
    const RModelPart *m = o->m;
    PsXform x;
    int k, near = m->depth_cue_near, far = m->depth_cue_far;

    x.m = rt;
    x.tr = tr;
    x.h = stgte_scaled_h((uint16_t)m->h);
    x.ofx = m->ofx;
    x.ofy = m->ofy;
    for (k = 0; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        int sx, sy, p;
        unsigned sz;

        ps_rtp(&x, v->x, v->y, v->z, &sx, &sy, &sz);
        dst[k].sx = (short)sx;
        dst[k].sy = (short)sy;
        dst[k].z = (short)sz;
        p = near != far ? (int)((int32_t)((uint32_t)(dst[k].z - near) << 12) / (far - near)) : 0;
        dst[k].p = (short)(p > 4065 ? 4065 : p < 0 ? 0 : p);
    }
}

/* room for a part's `n` vertices; 0: none */
static int bt_room(int n) {
    PsVertex *verts;
    RWorldVec *shape;

    if (n <= bt_cap) {
        return 1;
    }
    verts = realloc(bt_verts, (size_t)n * sizeof *verts);
    if (verts == NULL) {
        return 0;
    }
    bt_verts = verts;
    shape = realloc(bt_shape, (size_t)n * sizeof *shape);
    if (shape == NULL) {
        return 0;
    }
    bt_shape = shape;
    bt_cap = n;
    return 1;
}

/* the part's vertices s of the way from the previous tick's, whole as the game's posed ones; 0: they are the latest
 * tick's (the same, or they jumped) */
static int bt_between_shapes(Part *o, const RModelPart *pm, double s, const RPose *pose) {
    const RModelPart *m = o->m;
    const RWorldVec *from, *to = (const RWorldVec *)(const void *)(o->base + m->vertices);
    int k;

    if (pm == NULL || s >= 1.0 || pm->n_vertices != m->n_vertices) {
        return 0;
    }
    from = (const RWorldVec *)(const void *)((const unsigned char *)pm + pm->vertices);
    if (memcmp(from, to, (size_t)m->n_vertices * sizeof *to) == 0 || part_vertices_jumped(o, from, pose)) {
        return 0;
    }
    for (k = 0; k < m->n_vertices; k++) {
        bt_shape[k].x = (short)floor(from[k].x + (to[k].x - from[k].x) * s + 0.5);
        bt_shape[k].y = (short)floor(from[k].y + (to[k].y - from[k].y) * s + 0.5);
        bt_shape[k].z = (short)floor(from[k].z + (to[k].z - from[k].z) * s + 0.5);
        bt_shape[k].pad = to[k].pad;
    }
    o->local = bt_shape;
    return 1;
}

static void ps_between(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, Part *o, unsigned build) {
    const RInterp *ip = ctx->ip;
    const RModelPart *m = o->m, *pm = part_prev(chunk, prev);
    RPose cam, world;
    double s;
    int world_ok, i, j, same = 1;
    short rt[3][3];
    int tr[3];

    if (ip == NULL || m->n_vertices == 0 || !bt_room(m->n_vertices)) {
        return;
    }
    if (build != bt_build) {
        /* a new picture: its parts are checked when it is the first of a record */
        bt_build = build;
        bt_check = ctx->cur != NULL && ctx->cur->index != bt_index;
        if (bt_check) {
            bt_index = ctx->cur->index;
        }
    }
    if (bt_check) {
        /* the check: the record's own pose projected again gives the vertices it holds */
        bt_project(o, (const short(*)[3])m->rt, m->tr, bt_verts);
        render_ps1_interp.parts_checked++;
        render_ps1_interp.parts_differ +=
            memcmp(bt_verts, o->base + m->screen, (size_t)m->n_vertices * sizeof *bt_verts) != 0;
    }
    if (!ip->on && m->joint == 0) {
        return;
    }
    s = part_interp(ctx, chunk, pm, &cam, &world, &world_ok);
    for (i = 0; i < 3; i++) {
        tr[i] = (int)floor(cam.t[i] + 0.5);
        same &= tr[i] == m->tr[i];
        for (j = 0; j < 3; j++) {
            rt[i][j] = bt_fix12(cam.m[i][j]);
            same &= rt[i][j] == m->rt[i][j];
        }
    }
    if (!bt_between_shapes(o, pm, s, &cam) && same) {
        return; /* (it stands where the tick has it: the record's vertices) */
    }
    memcpy(o->rt, rt, sizeof rt);
    memcpy(o->tr, tr, sizeof tr);
    bt_project(o, (const short(*)[3])o->rt, o->tr, bt_verts);
    o->screen = bt_verts;
    render_ps1_interp.parts++;
}

void render_model_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    Part o;

    /* M2h: a part pairs by (kind, slot, model, part) and its rank (render_find_pair_nth) and interpolates its
     * pose (part_interp) */
    if (!part_open(chunk, &o)) {
        return;
    }
    if (R_ID_KIND(chunk->id) == R_KIND_HANDS && (ctx->no_hands || (ctx->cur != NULL && ctx->cur->flight.flight != 0))) {
        return; /* (the Hide Hands cheat; the cinematic camera is not the player's eyes) */
    }
    if (o.m->path == R_PATH_EFFECT && !ST_RENDER_EFFECT_MODELS) {
        return;
    }
    /* camera-space parts (model_draw without a view matrix: effects only) hand the face loops camera
     * x/y as screen coordinates */
    if (ctx->settings->ps1_look) {
        if (!o.m->camera) {
            ps_between(ctx, chunk, prev, &o, out->build);
        }
        ps_part(&o, ctx->cur, out);
    } else if (o.m->camera) {
        /* modern: the replay too (these are screen-space sprites: MODEL_TRANSFORM's x and y are the
         * screen position, no projection), ordered by their OT key after the opaque scene, without
         * depth (a screen-space primitive has no camera z to test) */
        int first = out->count, k;

        ps_part(&o, ctx->cur, out);
        for (k = first; k < out->count; k++) {
            out->prims[k].flags |= R_PRIM_NO_DEPTH;
        }
    } else {
        const RModelPart *pm = part_prev(chunk, prev);
        RPose cam, world;
        int world_ok;
        double s = part_interp(ctx, chunk, pm, &cam, &world, &world_ok);

        ground_camera(ctx);
        if (o.kind == R_KIND_HANDS && R_ID_SLOT(chunk->id) == 1 && ctx->settings->shield_size < 100) {
            /* the left hand's model is the shield (viewer slot 1): scaled about its grip, so a raised shield covers
             * less of the screen. The vertices go through `cam` (the pose's rotation), the position stays */
            double k = ctx->settings->shield_size / 100.0;
            int a, b;

            for (a = 0; a < 3; a++) {
                for (b = 0; b < 3; b++) {
                    cam.m[a][b] *= k;
                }
            }
        }
        m_ghost = o.kind == R_KIND_HANDS && R_ID_SLOT(chunk->id) == 1 && ctx->settings->shield_ghost;
        m_seam_h = ctx->seam_scene ? ctx->cur->proj.h : 0;
        modern_part(&o, &cam, s < 1.0 ? pm : NULL, s, out);
        m_ghost = 0;
    }
}
