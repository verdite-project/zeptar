/*
 * R_EMIT_POINTS (port/include/port/render_points.h): versus mode's sparks (docs/VERSUS.md "The picture"). Host code.
 *
 * Modern: each a square facing the camera, as many logical pixels wide as retail's tile at any distance, in camera
 * space with depth (those spilt on the ground at the back of the table, as retail's: under the fighters, over the
 * floor), and between the ticks where it was on its way. The PS1 look: retail's tiles, at the GTE's whole pixels.
 */
#include <math.h>

#include <port/render_points.h>
#include "render_mesh.h"
#include "../gte/gte.h"

static RPrim *square(RDrawList *out, const RPoint *p, r_u16 flags) {
    RPrim *q = render_list_add(out, R_PATH_EFFECT);
    int k;

    if (q == NULL) {
        return NULL;
    }
    q->flags = (r_u16)(R_PRIM_QUAD | R_PRIM_NO_DITHER | flags);
    q->layer = R_LAYER_SCENE;
    q->ot_key = p->key;
    for (k = 0; k < 4; k++) {
        q->v[k].r = p->rgb[0];
        q->v[k].g = p->rgb[1];
        q->v[k].b = p->rgb[2];
    }
    return q;
}

void render_points_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    const RPointsHeader *h = render_chunk_payload(chunk);
    const RPoint *p = (const RPoint *)(const void *)(h + 1);
    const RInterp *ip = ctx->ip;
    int between = ip != NULL && ip->on && ip->view.valid;
    PsXform x;
    r_u32 i;
    int k;

    (void)prev; /* (each point carries its own way) */
    if (chunk->size < sizeof *h || (chunk->size - sizeof *h) / sizeof *p < h->count) {
        return;
    }
    x.m = h->rt;
    x.tr = h->tr;
    x.h = (unsigned)h->h;
    x.ofx = h->ofx;
    x.ofy = h->ofy;
    for (i = 0; i < h->count; i++, p++) {
        double w[3], c[3], half;
        RPrim *q;

        if (ctx->settings->ps1_look) {
            int sx, sy;
            unsigned sz;

            ps_rtp(&x, p->at[0], p->at[1], p->at[2], &sx, &sy, &sz);
            if ((q = square(out, p, 0)) != NULL) {
                q->space = R_SPACE_SCREEN;
                for (k = 0; k < 4; k++) {
                    q->v[k].x = (float)(sx + ((k & 1) ? p->size : 0));
                    q->v[k].y = (float)(sy + ((k & 2) ? p->size : 0));
                }
            }
            continue;
        }
        for (k = 0; k < 3; k++) {
            w[k] = p->at[k] - (between ? p->move[k] * (1.0 - (double)ip->t) : 0.0);
        }
        for (k = 0; k < 3; k++) {
            if (between) {
                const RCamera *v = &ip->view;

                c[k] = v->t[k] + v->r[k][0] * (w[0] - v->eye[0]) + v->r[k][1] * (w[1] - v->eye[1]) +
                    v->r[k][2] * (w[2] - v->eye[2]);
            } else {
                c[k] = h->tr[k] + (h->rt[k][0] * w[0] + h->rt[k][1] * w[1] + h->rt[k][2] * w[2]) / 4096.0;
            }
        }
        if (!(c[2] > 16.0) || (q = square(out, p, p->fixed ? R_PRIM_BACK : 0)) == NULL) {
            continue;
        }
        q->space = R_SPACE_VIEW;
        half = 0.5 * p->size * c[2] / (h->h > 0 ? h->h : 300);
        for (k = 0; k < 4; k++) {
            q->v[k].x = (float)(c[0] + ((k & 1) ? 2.0 * half : 0.0));
            q->v[k].y = (float)(c[1] + ((k & 2) ? 2.0 * half : 0.0));
            q->v[k].z = (float)c[2];
        }
    }
}
