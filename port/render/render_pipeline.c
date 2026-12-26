/*
 * Record -> draw (port/render/render.h): every chunk of the newest record through its emitter
 * into a list of primitives, then the depth and order rules of docs/M2_RENDERER_PLAN.md 2.5 into
 * one vertex array and a few batches for the backend. Host code.
 *
 * Order, per layer (R_LAYER_SCENE, _HANDS, _2D, _OVERLAY, drawn in that order; depth is cleared
 * before the hands):
 * - scene and hands, modern: opaque primitives first, depth tested and written, in any order
 *   (they are kept in insertion order, which batches them already: there is one texture and the
 *   material is per vertex); then semi-transparent ones (and R_PRIM_NO_DEPTH ones) in the PS1's
 *   order, depth tested, not written;
 * - 2D and overlay, and every layer in the PS1 look: the PS1's order only, no depth.
 * The PS1's order is the OT's: a higher ot_key first; within one key, the primitive added last
 * first (addPrim inserts at the head), except R_PRIM_IMMEDIATE ones (DrawPrim: call order).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/render_model.h>
#include "render.h"

/* a record draws the world (play, a shop, a dialogue over the live world) */
static int record_has_world(const RFrame *f) {
    r_u32 i;

    for (i = 0; i < f->chunk_count; i++) {
        if (render_chunk(f, i)->emitter == R_EMIT_WORLD) {
            return 1;
        }
    }
    return 0;
}

int render_finer_columns(int w, double hor, int screen_w) {
    int times = 1;

    while ((double)(w * times) / hor + 0.5 < (double)screen_w && times < 4) {
        times++;
    }
    return times;
}

int render_column_part(int w, int h, float wide) {
    int part = (int)((float)w / wide / ((float)h * 4.0f / 3.0f) + 0.5f);

    return part > 1 ? part : 1;
}

void render_map_point(double aspect, int win_w, int win_h, double x, double y, int screen_w, int screen_h, double *sx,
    double *sy) {
    double vw, vh, box_w, left, top;

    if (aspect < 4.0 / 3.0) {
        aspect = 4.0 / 3.0;
    }
    if (win_w <= 0 || win_h <= 0) {
        *sx = *sy = -1.0;
        return;
    }
    /* the picture fitted into the window (render_present), then the 4:3 screen in its middle */
    if ((double)win_w > (double)win_h * aspect) {
        vh = win_h;
        vw = (double)win_h * aspect;
    } else {
        vw = win_w;
        vh = (double)win_w / aspect;
    }
    box_w = vh * 4.0 / 3.0;
    left = ((double)win_w - vw) / 2.0 + (vw - box_w) / 2.0;
    top = ((double)win_h - vh) / 2.0;
    *sx = (x - left) * (double)screen_w / box_w;
    *sy = (y - top) * (double)screen_h / vh;
}

int render_record_pillar(const RFrame *f, int last, int saved) {
    if (f == NULL || f->front_end || f->base == R_BASE_VRAM || f->screen_w != 320) {
        return 1;
    }
    if (f->base == R_BASE_SNAPSHOT) {
        return saved >= 0 ? saved : 1; /* (no saved screen of ours: the game's 320x240 copy, 4:3) */
    }
    if (record_has_world(f)) {
        return 0;
    }
    if (f->base == R_BASE_KEEP || f->clip_empty) {
        return last >= 0 ? last : 1;
    }
    return 1;
}

RPrim *render_list_add(RDrawList *l, int path) {
    if (path < 0 || path >= 32 || !(l->path_mask & R_PATH_BIT(path))) {
        return NULL;
    }
    if (l->count == l->cap) {
        int cap = l->cap ? l->cap * 2 : 4096;
        RPrim *p = realloc(l->prims, (size_t)cap * sizeof *p);
        r_u32 *s = realloc(l->seq, (size_t)cap * sizeof *s);

        if (p == NULL || s == NULL) {
            if (p != NULL) {
                l->prims = p;
            }
            if (s != NULL) {
                l->seq = s;
            }
            l->dropped++;
            return NULL;
        }
        l->prims = p;
        l->seq = s;
        l->cap = cap;
    }
    l->seq[l->count] = (r_u32)l->count;
    memset(&l->prims[l->count], 0, sizeof l->prims[l->count]);
    l->prims[l->count].path = (r_u8)path;
    return &l->prims[l->count++];
}

/* ---- ordering ---------------------------------------------------------------------------------- */

static const RDrawList *sort_list;

static int ot_compare(const void *pa, const void *pb) {
    int a = *(const int *)pa, b = *(const int *)pb;
    const RPrim *x = &sort_list->prims[a], *y = &sort_list->prims[b];
    int ix = (x->flags & R_PRIM_IMMEDIATE) != 0, iy = (y->flags & R_PRIM_IMMEDIATE) != 0;
    r_u32 sx = sort_list->seq[a], sy = sort_list->seq[b];

    if (x->ot_key != y->ot_key) {
        return x->ot_key > y->ot_key ? -1 : 1; /* farther (higher) first */
    }
    if (ix != iy) {
        return ix - iy; /* (not met: immediate primitives have a layer of their own) */
    }
    if (sx == sy) {
        return 0;
    }
    if (ix) {
        return sx < sy ? -1 : 1; /* DrawPrim: in call order */
    }
    return sx > sy ? -1 : 1; /* the OT: the last added is drawn first */
}

static int depth_layer(int layer, int ps1_look) {
    return !ps1_look && (layer == R_LAYER_SCENE || layer == R_LAYER_HANDS);
}

static int is_ordered(const RPrim *p, int depth) {
    return !depth || (p->flags & R_PRIM_BACK) != 0 || (p->flags & (R_PRIM_SEMI | R_PRIM_NO_DEPTH)) != 0;
}

int render_order(const RDrawList *list, int ps1_look, int *order, int *layer_first, int *opaque_end) {
    int n = 0, layer, i;

    for (layer = 0; layer < R_LAYER_COUNT; layer++) {
        int depth = depth_layer(layer, ps1_look), start;

        layer_first[layer] = n;
        /* what is at the back of the table, before everything else and in its order (R_PRIM_BACK) */
        if (depth) {
            start = n;
            for (i = 0; i < list->count; i++) {
                if (list->prims[i].layer == layer && (list->prims[i].flags & R_PRIM_BACK)) {
                    order[n++] = i;
                }
            }
            sort_list = list;
            if (n > start) {
                qsort(order + start, (size_t)(n - start), sizeof *order, ot_compare);
            }
        }
        /* the opaque, depth-written part, in insertion order: those inside the ambient occlusion first (it is
         * worked out from their depth alone, before the rest is drawn: render_draw_out_ms), then R_PRIM_NO_AO ones */
        if (depth) {
            for (i = 0; i < list->count; i++) {
                if (list->prims[i].layer == layer && !is_ordered(&list->prims[i], 1) &&
                        !(list->prims[i].flags & R_PRIM_NO_AO)) {
                    order[n++] = i;
                }
            }
            for (i = 0; i < list->count; i++) {
                if (list->prims[i].layer == layer && !is_ordered(&list->prims[i], 1) &&
                        (list->prims[i].flags & R_PRIM_NO_AO)) {
                    order[n++] = i;
                }
            }
        }
        opaque_end[layer] = n;
        /* the rest in the PS1's order */
        start = n;
        for (i = 0; i < list->count; i++) {
            if (list->prims[i].layer == layer && is_ordered(&list->prims[i], depth) &&
                    !(depth && (list->prims[i].flags & R_PRIM_BACK))) {
                order[n++] = i;
            }
        }
        sort_list = list;
        if (n > start) {
            qsort(order + start, (size_t)(n - start), sizeof *order, ot_compare);
        }
    }
    layer_first[R_LAYER_COUNT] = n;
    return n;
}

/* ---- vertices and batches ---------------------------------------------------------------------- */

static int grow(void **p, int *cap, int need, size_t size) {
    if (need <= *cap) {
        return 1;
    }
    {
        int c = *cap ? *cap : 4096;
        void *q;

        while (c < need) {
            c *= 2;
        }
        q = realloc(*p, (size_t)c * size);
        if (q == NULL) {
            return 0;
        }
        *p = q;
        *cap = c;
    }
    return 1;
}

static void put_vertex(RGpuVertex *o, const RPrim *p, const RVertex *v, const RVertex *colour, r_u16 flags,
    const r_u8 rect[4]) {
    o->x = v->x;
    o->y = v->y;
    o->z = v->z;
    o->u = v->u;
    o->v = v->v;
    o->r = colour->r;
    o->g = colour->g;
    o->b = colour->b;
    o->a = 0;
    o->tpage = p->tpage;
    o->clut = p->clut;
    o->flags = flags;
    o->pad = 0;
    o->uv_min[0] = rect[0];
    o->uv_min[1] = rect[1];
    o->uv_max[0] = rect[2];
    o->uv_max[1] = rect[3];
    if ((p->flags & R_PRIM_WHOLE) != 0 && p->pad != 0) {
        o->a = p->pad; /* (RModelPart.fade) */
    } else if ((flags & RGV_FADED) != 0) {
        o->a = p->pad;
    }
}

static void add_batch(RDrawOut *out, int first, int count, int blend, int test, int write, int pass, int merge) {
    RBatch *b;

    if (merge && out->nbatches > 0) {
        b = &out->batches[out->nbatches - 1];
        if (b->first + b->count == first && b->blend == blend && b->depth_test == test && b->depth_write == write &&
                b->pass == pass) {
            b->count += count;
            return;
        }
    }
    if (!grow((void **)&out->batches, &out->cap_batches, out->nbatches + 1, sizeof *out->batches)) {
        return;
    }
    b = &out->batches[out->nbatches++];
    b->first = first;
    b->count = count;
    b->blend = (r_u8)blend;
    b->depth_test = (r_u8)test;
    b->depth_write = (r_u8)write;
    b->pass = (r_u8)pass;
}

static r_u8 texel_byte(int t) {
    return (r_u8)(t < 0 ? 0 : t > 255 ? 255 : t);
}

/* the texel rectangle the corners span, u0, v0, u1, v1, the last inside it: bilinear and the modern nearest stay in it,
 * so a face never picks up its texture page neighbour. The 2D's is exact: the PS1 draws the texels up to the far
 * corner's, not that one, which is the next letter's in a font page (at some window sizes a line of it showed along the
 * letters' edges). The 3D's keeps the far corner's texel */
static void texel_rect(const RPrim *p, int corners, r_u8 rect[4]) {
    float u0 = p->v[0].u, v0 = p->v[0].v, u1 = u0, v1 = v0;
    int i, last_u, last_v;

    for (i = 1; i < corners; i++) {
        u0 = fminf(u0, p->v[i].u);
        v0 = fminf(v0, p->v[i].v);
        u1 = fmaxf(u1, p->v[i].u);
        v1 = fmaxf(v1, p->v[i].v);
    }
    last_u = (int)u1;
    last_v = (int)v1;
    if (p->flags & R_PRIM_2D) {
        last_u = u1 > u0 ? (int)ceilf(u1) - 1 : last_u;
        last_v = v1 > v0 ? (int)ceilf(v1) - 1 : last_v;
    }
    rect[0] = texel_byte((int)u0);
    rect[1] = texel_byte((int)v0);
    rect[2] = texel_byte(last_u);
    rect[3] = texel_byte(last_v);
}

/* A screen-space fill in modern (a fade, a tint, a black screen, a menu backdrop: a primitive spanning the
 * logical screen's width or height). The 2D is drawn half a logical pixel right and down (the shader's PIX:
 * the PS1 samples a pixel at its corner), which at the PS1's 1x moves no edge but at 2560x1440 left 4
 * columns at the left and 3 rows at the top uncovered: the world showed through the black screen between
 * areas. So the corners at or past the screen's left and top edges move one logical pixel further out,
 * their texture coordinates (and Gouraud colours) carried along the primitive's own gradients: inside the
 * screen every pixel samples what it did, and the extra pixels take the edge's. The texel rectangle stays
 * the corners' own, so they never reach outside it. 0 when the corners give no gradient (a degenerate
 * triangle): drawn as it is */
static int extend_fill(const RPrim *p, int n, RVertex *ev) {
    const RVertex *a = &p->v[0], *b = &p->v[1], *c = &p->v[2];
    float det = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
    float attr[3][5], grad[5][2];
    int i, k;

    if (det == 0.0f) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        attr[i][0] = p->v[i].u;
        attr[i][1] = p->v[i].v;
        attr[i][2] = p->v[i].r;
        attr[i][3] = p->v[i].g;
        attr[i][4] = p->v[i].b;
    }
    for (k = 0; k < 5; k++) {
        float d1 = attr[1][k] - attr[0][k], d2 = attr[2][k] - attr[0][k];

        grad[k][0] = (d1 * (c->y - a->y) - d2 * (b->y - a->y)) / det; /* per logical pixel in x */
        grad[k][1] = (d2 * (b->x - a->x) - d1 * (c->x - a->x)) / det; /* in y */
    }
    for (i = 0; i < n; i++) {
        float dx = p->v[i].x <= 0.0f ? -1.0f : 0.0f, dy = p->v[i].y <= 0.0f ? -1.0f : 0.0f;

        ev[i] = p->v[i];
        ev[i].x += dx;
        ev[i].y += dy;
        if (p->flags & R_PRIM_TEXTURED) {
            ev[i].u += grad[0][0] * dx + grad[0][1] * dy;
            ev[i].v += grad[1][0] * dx + grad[1][1] * dy;
        }
        if (p->flags & R_PRIM_GOURAUD) {
            r_u8 *rgb[3] = { &ev[i].r, &ev[i].g, &ev[i].b };

            for (k = 0; k < 3; k++) {
                float x = (float)*rgb[k] + grad[2 + k][0] * dx + grad[2 + k][1] * dy;

                *rgb[k] = (r_u8)((x < 0.0f ? 0.0f : x > 255.0f ? 255.0f : x) + 0.5f);
            }
        }
    }
    return 1;
}

/* A seamless door's scene ends at the plane: its faces from `first` on that lie wholly beyond it are not drawn at all
 * (the shader cuts what crosses it). An area's copy of the doorway's frame may begin right at the plane, painted black:
 * slivers of it would show between the two scenes' edges */
static void seam_drop(const RSeamCut *cut, RDrawList *list, int first) {
    int j, k = first, i;

    for (j = first; j < list->count; j++) {
        const RPrim *p = &list->prims[j];
        int n = (p->flags & R_PRIM_QUAD) != 0 ? 4 : 3, gone;
        float most = 0.0f;

        gone = p->space == R_SPACE_VIEW && p->layer == R_LAYER_SCENE && (p->flags & R_PRIM_WHOLE) == 0;
        for (i = 0; i < n && gone; i++) {
            const RVertex *v = &p->v[i];
            float past = cut->out[0] * v->x + cut->out[1] * v->y + cut->out[2] * v->z - cut->out[3];

            if (cut->cut == R_SEAM_FAR) { /* (whose own room is the side that is drawn) */
                gone = past > -0.5f;
            } else { /* only the doorway's own: elsewhere the area may go on */
                float a = cut->across[0] * v->x + cut->across[1] * v->y + cut->across[2] * v->z - cut->across[3];
                float h = cut->up[0] * v->x + cut->up[1] * v->y + cut->up[2] * v->z - cut->up[3];

                most = past > most ? past : most;
                gone = past > -0.5f && past < 700.0f && a > -cut->half - 2.0f && a < cut->half + 2.0f && h < 66.0f &&
                    h > -cut->top - 2.0f;
            }
        }
        if (cut->cut != R_SEAM_FAR && most < 8.0f) {
            gone = 0; /* (a wall that the doorway is in stands in the plane itself) */
        }
        if (!gone) {
            if (k != j) {
                list->prims[k] = list->prims[j];
            }
            list->seq[k] = (r_u32)k;
            k++;
        }
    }
    list->count = k;
}

/* RModelPart.fade at this picture, between the two ticks: the player's area's moves on from what it was; the other's,
 * under it, stays until his is all there */
static r_u8 leaf_fade(const RDrawCtx *ctx, const RChunk *c, const RChunk *pair) {
    int to = ((const RModelPart *)render_chunk_payload(c))->fade, from, at;

    if (ctx->seam_scene && ctx->seam_crossed) { /* (its picture is from before he came through) */
        return (r_u8)(to == 0 ? 0 : R_LEAF_UNSEEN);
    }
    if (pair == NULL || ctx->t >= 1.0f) {
        return (r_u8)(ctx->seam_scene && to != R_LEAF_UNSEEN ? 0 : to);
    }
    from = ((const RModelPart *)render_chunk_payload(pair))->fade;
    if (ctx->seam_scene) {
        return (r_u8)(to == R_LEAF_UNSEEN && from == R_LEAF_UNSEEN ? to : 0); /* (he may just have left it) */
    }
    /* (as an opacity: unseen 0, all of it 255) */
    from = from == R_LEAF_UNSEEN ? 0 : from == 0 ? 255 : from;
    to = to == R_LEAF_UNSEEN ? 0 : to == 0 ? 255 : to;
    at = from + (int)((float)(to - from) * ctx->t);
    if (from == 255 && to == 255) {
        return 0;
    }
    return (r_u8)(at > 254 ? 254 : at <= 0 ? R_LEAF_UNSEEN : at); /* (not yet 0: the other one is there too) */
}

/* a door's leaf over the other area's, which is in the same place: the same picture from a little nearer the eye, so that
 * it is the one in front */
static void leaf_nearer(RPrim *p, float by) {
    int i;

    for (i = 0; i < 4; i++) {
        float k = p->v[i].z > 2.5f * by ? 1.0f - by / p->v[i].z : 0.6f;

        p->v[i].x *= k;
        p->v[i].y *= k;
        p->v[i].z *= k;
    }
}

void render_build(const RDrawCtx *ctx, RDrawList *list, RDrawOut *out) {
    static int *order;
    static int order_cap;
    int layer_first[R_LAYER_COUNT + 1], opaque_end[R_LAYER_COUNT];
    int n, k, layer, ao_k;
    r_u32 i;

    list->count = 0;
    list->dropped = 0;
    list->build++;
    out->nverts = 0;
    out->nbatches = 0;
    if (ctx->cur != NULL) {
        for (i = 0; i < ctx->cur->chunk_count; i++) {
            const RChunk *c = render_chunk(ctx->cur, i), *pair;
            const RenderEmitter *e;
            int first = list->count, j, guest;

            if (c->emitter >= R_EMIT_COUNT) {
                continue;
            }
            if (ctx->seam_scene && (c->emitter == R_EMIT_2D || R_ID_KIND(c->id) == R_KIND_HANDS)) {
                continue;
            }
            /* (its shots at the doorway: a build of their own, drawn over this side's scene) */
            guest = ctx->seam_scene && R_ID_KIND(c->id) == R_KIND_EFFECT && R_ID_SLOT(c->id) < 128 &&
                (ctx->seam_guests[R_ID_SLOT(c->id) / 32] >> (R_ID_SLOT(c->id) % 32) & 1) != 0;
            if (ctx->seam_scene && guest != (ctx->seam_scene == R_SEAM_SHOTS)) {
                continue;
            }
            e = &render_emitters[c->emitter];
            if (e->draw == NULL) {
                continue;
            }
            /* the same identity's chunk of the previous record (M2h: a repeated identity pairs in order) */
            pair = ctx->prev != NULL && c->id != 0
                ? render_find_pair_nth(ctx->prev, c->emitter, c->id, render_chunk_rank(ctx->cur, i))
                : NULL;
            e->draw(ctx, c, pair, list);
            if (guest || (ctx->seam_leaf != 0 && R_ID_KIND(c->id) == R_KIND_CREATURE && R_ID_SLOT(c->id) == ctx->seam_leaf)) {
                r_u8 fade = !guest && c->emitter == R_EMIT_MODEL ? leaf_fade(ctx, c, pair) : 0;

                if (fade == R_LEAF_UNSEEN) {
                    list->count = first;
                }
                for (j = first; j < list->count; j++) {
                    list->prims[j].flags |= R_PRIM_WHOLE;
                    list->prims[j].pad = fade;
                    if (fade != 0) {
                        leaf_nearer(&list->prims[j], 48.0f);
                    }
                }
            }
            if (ctx->seam_cut != NULL) {
                seam_drop(ctx->seam_cut, list, first);
            }
            if (ctx->seam_scene) {
                /* (a kept scene: what has a place in the world, so the doorway can cut it) */
                int k = first;

                for (j = first; j < list->count; j++) {
                    if (list->prims[j].space == R_SPACE_VIEW && list->prims[j].layer == R_LAYER_SCENE) {
                        if (k != j) {
                            list->prims[k] = list->prims[j];
                        }
                        list->seq[k] = (r_u32)k;
                        k++;
                    }
                }
                list->count = k;
            }
        }
    }
    if (!grow((void **)&order, &order_cap, list->count, sizeof *order) ||
            !grow((void **)&out->verts, &out->cap_verts, list->count * 6, sizeof *out->verts)) {
        return;
    }
    n = render_order(list, ctx->settings->ps1_look, order, layer_first, opaque_end);
    for (layer = 0; layer <= R_LAYER_COUNT; layer++) {
        out->layer_first[layer] = 0;
    }
    /* where the scene's opaque faces inside the ambient occlusion end (render_order puts them first) */
    ao_k = layer_first[R_LAYER_SCENE];
    while (ao_k < opaque_end[R_LAYER_SCENE] && !(list->prims[order[ao_k]].flags & R_PRIM_NO_AO)) {
        ao_k++;
    }
    out->ao_end = 0;
    layer = -1;
    for (k = 0; k < n; k++) {
        const RPrim *p = &list->prims[order[k]];
        int depth, first = out->nverts, count, quad = (p->flags & R_PRIM_QUAD) != 0, merge = 1;
        r_u16 flags = 0;
        static const int tri[2][3] = { { 0, 1, 2 }, { 1, 2, 3 } };
        int t, j, fill;
        r_u8 rect[4];
        RVertex ext[4];
        const RVertex *vs;

        /* a new layer starts a new batch (the backend clears depth between some) */
        while (layer < R_LAYER_COUNT - 1 && k >= layer_first[layer + 1]) {
            layer++;
            out->layer_first[layer] = out->nbatches;
            merge = 0;
        }
        /* the faces inside the occlusion end a batch of their own */
        if (k == ao_k) {
            out->ao_end = out->nbatches;
            merge = 0;
        }
        depth = depth_layer(layer, ctx->settings->ps1_look);
        if ((p->flags & R_PRIM_FOG) && p->space == R_SPACE_VIEW) {
            flags |= RGV_FOG;
        }
        if (p->space == R_SPACE_VIEW) {
            flags |= RGV_VIEW;
        }
        if (p->flags & R_PRIM_TEXTURED) {
            flags |= RGV_TEXTURED;
            if (p->flags & R_PRIM_RAW) {
                flags |= RGV_RAW;
            }
        }
        if (p->flags & R_PRIM_GHOST) {
            flags |= RGV_GHOST;
        }
        if (p->flags & R_PRIM_WHOLE) {
            flags |= RGV_WHOLE;
        } else if ((p->flags & R_PRIM_2D) && p->pad != 0) {
            flags |= RGV_FADED;
        }
        if (p->flags & R_PRIM_SEMI) {
            flags |= RGV_SEMI | (r_u16)((p->abr & 3) << RGV_ABR_SHIFT);
        }
        /* the PS1 dithers Gouraud-shaded and texture-blended primitives (RENDERER_ORACLE.md) */
        if (((p->flags & R_PRIM_GOURAUD) || ((p->flags & R_PRIM_TEXTURED) && !(p->flags & R_PRIM_RAW))) &&
                !(p->flags & R_PRIM_NO_DITHER)) {
            flags |= RGV_DITHER;
        }
        /* 2D samples with its own filter (nearest by default: crisp text and icons at any scale) */
        if (p->flags & R_PRIM_2D) {
            flags |= ctx->settings->filter_2d == RF_BILINEAR ? RGV_BILINEAR : RGV_NEAREST;
        }
        /* M2g: where a screen-space primitive sits in a widescreen picture (R_ANCHOR_*): automatic is
         * centred with the 3D, or across the whole width when it covers the screen's (fades, tints).
         * In modern a primitive that spans the logical screen's width or height (a fade, a tint, a black
         * screen, a menu backdrop) is a fill and reaches the picture's edges (extend_fill) */
        fill = 0;
        if (p->space == R_SPACE_SCREEN) {
            int anchor = p->anchor, across;
            float lo = p->v[0].x, hi = p->v[0].x, top = p->v[0].y, bottom = p->v[0].y;
            float sw = ctx->cur != NULL ? (float)ctx->cur->screen_w : 320.0f;
            float sh = ctx->cur != NULL ? (float)ctx->cur->screen_h : 240.0f;

            for (j = 1; j < (quad ? 4 : 3); j++) {
                lo = p->v[j].x < lo ? p->v[j].x : lo;
                hi = p->v[j].x > hi ? p->v[j].x : hi;
                top = p->v[j].y < top ? p->v[j].y : top;
                bottom = p->v[j].y > bottom ? p->v[j].y : bottom;
            }
            across = lo <= 0.0f && hi >= sw;
            if (anchor == R_ANCHOR_AUTO) {
                anchor = across ? R_ANCHOR_STRETCH : R_ANCHOR_CENTRE;
            }
            flags |= (r_u16)((anchor == R_ANCHOR_LEFT ? 1 : anchor == R_ANCHOR_RIGHT ? 2 : anchor == R_ANCHOR_STRETCH ? 3 : 0)
                             << RGV_ANCHOR_SHIFT);
            fill = !ctx->settings->ps1_look && (across || (top <= 0.0f && bottom >= sh));
        }
        texel_rect(p, quad ? 4 : 3, rect);
        vs = fill && extend_fill(p, quad ? 4 : 3, ext) ? ext : p->v;
        for (t = 0; t < (quad ? 2 : 1); t++) {
            for (j = 0; j < 3; j++) {
                const RVertex *v = &vs[tri[t][j]];

                put_vertex(&out->verts[out->nverts++], p, v, (p->flags & R_PRIM_GOURAUD) ? v : &p->v[0], flags, rect);
            }
        }
        count = out->nverts - first;
        {
            int test = depth && !(p->flags & (R_PRIM_NO_DEPTH | R_PRIM_BACK));
            int write = test && k < opaque_end[layer];

            if ((p->flags & R_PRIM_WHOLE) != 0 && p->pad != 0) { /* (its depth too: what is behind it stays behind) */
                add_batch(out, first, count, RB_BLEND_HALF, test, write, RB_PASS_ALL, merge);
            } else if ((flags & RGV_FADED) != 0) { /* (additive, half or opaque: all by the shader's colour and alpha) */
                add_batch(out, first, count, RB_BLEND_ADD, test, 0, RB_PASS_ALL, merge);
            } else if (!(p->flags & R_PRIM_SEMI)) {
                add_batch(out, first, count, RB_BLEND_OFF, test, write, RB_PASS_ALL, merge);
            } else if ((p->abr & 3) == 2) {
                /* B - F: the texels without STP opaque, then the STP ones subtracted (never merged
                 * with neighbours: the two passes of one primitive stay together, in order) */
                if (p->flags & R_PRIM_TEXTURED) {
                    add_batch(out, first, count, RB_BLEND_OFF, test, 0, RB_PASS_OPAQUE_TEXELS, 0);
                }
                add_batch(out, first, count, RB_BLEND_SUB, test, 0, RB_PASS_SEMI_TEXELS, 0);
            } else {
                add_batch(out, first, count, (p->abr & 3) == 0 ? RB_BLEND_HALF : RB_BLEND_ADD, test, 0, RB_PASS_ALL,
                    merge && !(k > 0 && (list->prims[order[k - 1]].abr & 3) == 2));
            }
        }
    }
    /* layers with no primitive start where the next one does */
    for (layer = layer + 1; layer <= R_LAYER_COUNT; layer++) {
        out->layer_first[layer] = out->nbatches;
    }
    if (ao_k >= n) {
        out->ao_end = out->nbatches;
    }
}

/* batches [from, to) of the out, with depth cleared before the hands' when they are in the range. The hands are
 * drawn with u->hands_h: their model is open past the original view, so a wider `fov` must not reach them */
static void draw_range(const RenderBackend *b, const RDrawOut *out, const RUniforms *u, int from, int to) {
    int hands = out->layer_first[R_LAYER_HANDS], hands_end = out->layer_first[R_LAYER_HANDS + 1];
    RUniforms hu = *u;

    if (u->hands_h > 0.0f) {
        hu.proj.h = u->hands_h;
    }
    hands = hands < from ? from : hands > to ? to : hands;
    hands_end = hands_end < hands ? hands : hands_end > to ? to : hands_end;
    if (hands > from) {
        b->draw(out->verts, out->nverts, out->batches + from, hands - from, u);
    }
    if (hands_end > hands) {
        if (out->layer_first[R_LAYER_HANDS] >= from) {
            b->clear_depth();
        }
        b->draw(out->verts, out->nverts, out->batches + hands, hands_end - hands, &hu);
    }
    if (to > hands_end) {
        b->draw(out->verts, out->nverts, out->batches + hands_end, to - hands_end, u);
    }
}

/* a seamless door's other side, first of the 3D: only what shows through the doorway, under everything else */
static void draw_beyond(const RenderBackend *b, const RDrawOut *beyond, const RUniforms *bu) {
    if (beyond != NULL && beyond->nbatches > 0) {
        b->draw(beyond->verts, beyond->nverts, beyond->batches, beyond->nbatches, bu);
    }
}

/* the 3D's batches from `first` on, with a seamless door's shots (NULL: none) after the scene's, under the hands: they
 * are often semi-transparent, so all that is behind them has to be there */
static void draw_3d(const RenderBackend *b, const RDrawOut *out, const RUniforms *u, int first, int end,
    const RDrawOut *shots, const RUniforms *bu) {
    int scene = out->layer_first[R_LAYER_SCENE + 1];

    if (shots == NULL || shots->nbatches == 0) {
        draw_range(b, out, u, first, end);
        return;
    }
    scene = scene < first ? first : scene > end ? end : scene;
    draw_range(b, out, u, first, scene);
    draw_beyond(b, shots, bu);
    draw_range(b, out, u, scene, end);
}

void render_draw_out_ms(const RenderBackend *b, const RDrawOut *out, const RUniforms *u, int samples,
    const float clear_rgb[3], const RDrawOut *beyond, const RDrawOut *shots, const RUniforms *bu) {
    int first2d = out->layer_first[R_LAYER_2D];

    if (out->nbatches == 0) {
        return;
    }
    first2d = first2d > out->nbatches ? out->nbatches : first2d;
    if (u->look.on && first2d > 0 && b->look_begin != NULL && b->look_begin(samples, clear_rgb) == 0) {
        /* lighting (docs/M2_LIGHTING.md): the 3D at 10 bits, then the look pass into the picture before the 2D.
         * The ambient occlusion is worked out from the depth of the scene's opaque faces but the ground items'
         * (R_PRIM_NO_AO) and multiplied into them before the rest is drawn: the ground items (also while a
         * pick-up holds one), the semi-transparent faces, the 2D under the hands and the hands come after it, so
         * an item neither casts occlusion nor takes it. A ground item cast a dark halo up to the 1000-unit disc
         * wide over the floor, which moved with it through the pick-up and stayed around it while held */
        int ao_end = out->ao_end;

        ao_end = ao_end < 0 ? 0 : ao_end > first2d ? first2d : ao_end;
        draw_beyond(b, beyond, bu);
        draw_range(b, out, u, 0, ao_end);
        b->look_scene(u);
        draw_3d(b, out, u, ao_end, first2d, shots, bu);
        b->look_resolve(u);
    } else if (samples > 1 && first2d > 0 && b->ms_begin != NULL && b->ms_begin(samples, clear_rgb) == 0) {
        /* M2g: the 3D (the scene, the 2D under the hands, the hands) multisampled, resolved before the 2D */
        draw_beyond(b, beyond, bu);
        draw_3d(b, out, u, 0, first2d, shots, bu);
        b->ms_resolve();
    } else {
        draw_beyond(b, beyond, bu);
        draw_3d(b, out, u, 0, first2d, shots, bu);
    }
    if (out->nbatches > first2d) {
        draw_range(b, out, u, first2d, out->nbatches);
    }
}

void render_draw_out(const RenderBackend *b, const RDrawOut *out, const RUniforms *u) {
    render_draw_out_ms(b, out, u, 0, NULL, NULL, NULL, NULL);
}
