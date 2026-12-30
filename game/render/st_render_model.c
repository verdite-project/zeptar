/*
 * The native models' hooks (M2d; docs/M2_MODELS.md). Game-side code (st_sdk, compiled with the
 * decomp's headers) that copies what the retail part drawers were given into the open frame record
 * (port/include/port/render_model.h); port/render/render_model.c draws it.
 *
 * - KF_PORT_HOOK(player_draw_equipment_model, slot) and KF_PORT_HOOK(model_draw, ...) say whose
 *   parts follow (the owner's identity, its draw path and layer);
 * - KF_PORT_HOOK(mesh_draw_part / mesh_draw_part_nccs / mesh_div_draw_part, part, flags), after
 *   each part drawer's face loops, record one R_EMIT_MODEL chunk: the GTE's matrices and lighting,
 *   the vertices (model space and as the face loops read them), the normals and the faces.
 *
 * Hook rules (docs/M2_CORE.md "Hooks"): observe only, the same work whatever renderer is selected
 * (this runs on the game's stack), no library calls, no allocation: plain copies into the record.
 * The GTE's registers are read through port/gte (stgte_cfc2), never by running a command. The
 * owner is kept in this file's statics (host memory, not game memory).
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <INLINE_C.H>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/core/scratch.h>
#include <game/model/mesh.h>
#include <game/world/vis.h>
#include <game/effect/effect.h>
#include <port/render_record.h>
#include <port/render_model.h>
#include <port/render_hooks.h>
#include "st_render_mesh.h"
#include "st_render_skeleton.h"
#include "st_render_fix.h"
#include "../st_seam.h"

typedef char model_vertex_size[sizeof(RModelVertex) == sizeof(MeshVertex) ? 1 : -1];

/* the owner of the parts that follow (set by the two entry hooks) */
static int owner_kind = R_KIND_NONE;
static int owner_slot;
static int owner_model;
static int owner_path = R_PATH_MODEL;
static int owner_layer = R_LAYER_SCENE;
static int owner_camera;
/* the last creature drawn: its shadow (a stack copy of the position, no animation) follows it */
static int last_creature;
/* the owner's animation (NULL: none): its state, its clip's frame (-1: not known), whether its skeleton is recorded,
 * and the node after the last one drawn */
static const StAnimState *owner_anim;
static int owner_frame;
static int owner_skeleton;
static int owner_node;

#define IN_TABLE(p, table) ((const u8 *)(p) >= (const u8 *)(table) && (const u8 *)(p) < (const u8 *)(table) + sizeof(table))
#define TABLE_SLOT(p, table) ((int)(((const u8 *)(p) - (const u8 *)(table)) / sizeof((table)[0])))

/* the parts that follow are posed by `anim`, at `frame` of its clip */
static void owner_animation(const StAnimState *anim, int frame) {
    owner_anim = anim;
    owner_frame = frame;
    owner_skeleton = 0;
    owner_node = 0;
}

void port_hook_player_draw_equipment_model(unsigned slot) {
    owner_kind = R_KIND_HANDS;
    owner_slot = (int)slot;
    owner_model = (int)slot + 32; /* world_state.model_files[slot + 32] */
    owner_path = R_PATH_MODEL;
    owner_layer = R_LAYER_HANDS;
    owner_camera = 0;
    owner_animation(&viewer.slot_anims[slot], viewer.action_timers.halves[slot]);
    render_rec_3d_begin(world_state.packet->cur, 1); /* (the 2D walk skips the packets that follow) */
}

void port_hook_model_draw(unsigned model, const void *pos, const void *anim, const void *view, unsigned part) {
    int frame = -1;

    owner_model = (int)model;
    owner_layer = R_LAYER_SCENE;
    owner_path = R_PATH_MODEL;
    owner_camera = view == NULL;
    render_rec_3d_begin(world_state.packet->cur, 0); /* (the 2D walk skips the packets that follow) */
    if (IN_TABLE(pos, vis_table_a.entries)) {
        owner_kind = R_KIND_CREATURE;
        owner_slot = TABLE_SLOT(pos, vis_table_a.entries);
        last_creature = owner_slot;
        frame = vis_table_a.entries[owner_slot].anim_frame;
    } else if (IN_TABLE(pos, vis_table_b.entries)) {
        owner_kind = R_KIND_OBJECT;
        owner_slot = TABLE_SLOT(pos, vis_table_b.entries);
        frame = vis_table_b.entries[owner_slot].anim_frame;
    } else if (IN_TABLE(pos, vis_table_c.entries)) {
        owner_kind = R_KIND_ITEM;
        owner_slot = TABLE_SLOT(pos, vis_table_c.entries);
    } else if (IN_TABLE(pos, effects.slots)) {
        owner_kind = R_KIND_EFFECT;
        owner_slot = TABLE_SLOT(pos, effects.slots);
        frame = effects.slots[owner_slot].anim_frame;
        owner_path = R_PATH_EFFECT;
    } else if (IN_TABLE(pos, placement_objects.objects)) {
        owner_kind = R_KIND_PLACEMENT;
        owner_slot = TABLE_SLOT(pos, placement_objects.objects);
        owner_path = R_PATH_EFFECT;
    } else if (anim != NULL && IN_TABLE(anim, vis_table_b.entries)) {
        /* an area object's shadow (world_draw_objects: a stack copy of the position, the object's
         * animation slot) */
        owner_kind = R_KIND_SHADOW;
        owner_slot = 0x100 + TABLE_SLOT(anim, vis_table_b.entries);
    } else {
        /* a creature's shadow (world_draw_creatures: a stack copy of the position, no animation) */
        owner_kind = R_KIND_SHADOW;
        owner_slot = last_creature;
    }
    /* (parts from 128 up are drawn alone, without a pose) */
    owner_animation(owner_kind == R_KIND_SHADOW || part >= 128 ? NULL : anim, frame);
}

/* the node model_draw_list has just drawn as `part`, counted from 1, and before the first of them the skeleton's
 * record; 0: the part is no skeleton's. Nodes are drawn in their order, those of kinds 1, 3 and 4 in turns */
static int drawn_joint(unsigned part) {
    StAnimFile *file = world_state.model_files[owner_model];
    const StAnimList *list;

    if (owner_anim == NULL || owner_camera || file == NULL || file->animated == 0 || file->node_count == 0 ||
            owner_anim->set == NULL || SCRATCHPAD->anims != owner_anim->set->list) {
        return 0;
    }
    if (owner_node == 0) {
        owner_skeleton = skeleton_record(owner_kind, owner_slot, owner_anim->set, file, owner_frame,
                SCRATCH_MATRIX(SCRATCHPAD));
    }
    list = owner_anim->set->list;
    while (owner_node < list->count) {
        const StAnimNode *n = &list->nodes[owner_node++];
        int turns = n->kind == 1 ? 6 : n->kind == 3 ? 4 : n->kind == 4 ? 8 : 1;

        if (n->key != -1 && n->part == part &&
                (list->count - owner_node) % turns == (int)(world_state.drawn_frames % turns)) {
            return owner_skeleton ? owner_node : 0;
        }
    }
    return 0;
}

static void model_part(int drawer, unsigned part, unsigned flags) {
    ScratchPad *sp = SCRATCHPAD;
    const MeshHeader *h = sp->header;
    const u8 *faces;
    const StFix *fix = NULL;
    int joint;
    r_u32 nv, nb, nbf, fb, size, at;
    u8 *base;
    RModelPart *m;
    int k;

    render_rec_3d_end(sp->prim); /* the part's packets end here */
    if (sp->model == NULL || h == NULL) {
        return;
    }
    faces = sp->model + MODEL_HEADER_SIZE + h->faces;
    nv = h->n_vertices;
    if (owner_kind == R_KIND_OBJECT) {
        fix = st_render_fix_object(vis_table_b.entries[owner_slot].type, (int)part, h);
    }
    nb = st_render_normal_bytes(h, faces);
    nbf = st_render_fix_normal_bytes(fix, nb);
    fb = st_render_fix_face_bytes(fix, st_render_face_bytes(h));
    joint = drawn_joint(part);
    size = st_render_align8(sizeof(RModelPart)) + st_render_align8(nv * sizeof(SVECTOR)) +
           st_render_align8(nv * sizeof(MeshVertex)) + st_render_align8(nbf) + st_render_align8(fb);
    base = render_rec_alloc(R_EMIT_MODEL, R_ID(owner_kind, owner_slot, owner_model, part), size);
    if (base == NULL) {
        return;
    }
    m = (RModelPart *)base;
    m->drawer = (r_u8)drawer;
    m->layer = (r_u8)owner_layer;
    m->path = (r_u8)owner_path;
    m->mode = MESH_MODE;
    m->flags = (r_u8)flags;
    m->camera = (r_u8)owner_camera;
    m->rgb[0] = sp->rgb.r;
    m->rgb[1] = sp->rgb.g;
    m->rgb[2] = sp->rgb.b;
    m->fade = (r_u8)(owner_kind == R_KIND_CREATURE ? st_seam_leaf_fade(owner_slot) : 0);
    m->part = (r_u16)part;
    m->model = (r_u16)owner_model;
    m->ot_base = (int)(sp->ot - (owner_layer == R_LAYER_HANDS ? world_state.ot2_cur : world_state.ot_cur));
    m->near_z = sp->near_z;
    m->far_z = sp->far_z;
    m->clut_base = sp->clut_base;
    m->fixed_key = 0;
    m->made = 0;
    m->joint = (r_u16)joint;
    st_render_gte_matrix(m->rt, 0);
    st_render_gte_matrix(m->llm, 8);
    st_render_gte_matrix(m->lcm, 16);
    for (k = 0; k < 3; k++) {
        m->tr[k] = (int)stgte_cfc2(5 + k);
        m->bk[k] = (int)stgte_cfc2(13 + k);
        m->fc[k] = (int)stgte_cfc2(21 + k);
    }
    m->h = (int)stgte.h; /* unscaled: the renderer applies the field of view when drawing */
    m->ofx = (int)stgte_cfc2(24);
    m->ofy = (int)stgte_cfc2(25);
    m->depth_cue_near = sp->depth_cue_near;
    m->depth_cue_far = sp->depth_cue_far;
    m->n_vertices = (r_u16)nv;
    m->n_normals = (r_u16)(nbf / 8u);
    m->n_ft3 = h->n_ft3;
    m->n_ft4 = (r_u16)(h->n_ft4 + (fix != NULL ? fix->n_faces : 0));
    m->n_gt3 = h->n_gt3;
    m->n_gt4 = h->n_gt4;
    m->size = size;
    at = st_render_align8(sizeof(RModelPart));
    m->vertices = at;
    st_render_copy(base + at, sp->local_vertices, nv * sizeof(SVECTOR));
    at += st_render_align8(nv * sizeof(SVECTOR));
    m->screen = at;
    st_render_copy(base + at, sp->vertices, nv * sizeof(MeshVertex));
    at += st_render_align8(nv * sizeof(MeshVertex));
    m->normals = at;
    at += st_render_align8(nbf);
    m->faces = at;
    st_render_fix_copy(fix, h, base + m->normals, (const u8 *)sp->normals, nb, base + at, faces);
}

void port_hook_mesh_draw_part(unsigned part, unsigned flags) {
    model_part(R_MODEL_NCDS, part, flags);
}

void port_hook_mesh_draw_part_nccs(unsigned part, unsigned flags) {
    model_part(R_MODEL_NCCS, part, flags);
}

void port_hook_mesh_div_draw_part(unsigned part, unsigned flags) {
    model_part(R_MODEL_DIV, part, flags);
}
