/*
 * The emitters (port/render/render.h): one row per RenderEmitterId (render_record.h). A phase that
 * adds a kind of chunk adds its enum value there, its row here and its draw function in a file of
 * its own (render_world.c, render_model.c, ...). docs/M2_CORE.md "Adding an emitter".
 */
#include <stddef.h>

#include "render.h"

/* R_EMIT_PRIM: the chunk is one ready RPrim, drawn as it is (no interpolation) */
static void prim_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    const RPrim *p = render_chunk_payload(chunk);
    RPrim *d;
    int path;

    (void)ctx;
    (void)prev;
    if (chunk->size < sizeof *p) {
        return;
    }
    path = p->path != 0xff ? p->path : chunk->path;
    d = render_list_add(out, path);
    if (d != NULL) {
        *d = *p;
        d->path = (r_u8)path;
    }
}

const RenderEmitter render_emitters[R_EMIT_COUNT] = {
    [R_EMIT_PRIM] = { "prim", R_PATH_TEST, prim_draw },
    [R_EMIT_WORLD] = { "world", R_PATH_WORLD, render_world_draw },
    [R_EMIT_MODEL] = { "model", R_PATH_MODEL, render_model_draw },
    [R_EMIT_2D] = { "2d", R_PATH_2D, render_2d_draw },
    [R_EMIT_POINTS] = { "points", R_PATH_EFFECT, render_points_draw },
    [R_EMIT_SKELETON] = { "skeleton", R_PATH_MODEL, render_skeleton_draw },
};
