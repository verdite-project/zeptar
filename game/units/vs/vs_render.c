/*
 * Versus mode for the native renderer (docs/VERSUS.md "The picture"): compiled into VS.EXE (its symbols are prefixed
 * prg_vs_), called from the decomp's KF_PORT_HOOK sites in the fight's drawing (kf/lib/port_hook.h).
 *
 * VS.EXE has its own copies of ST.EXE's model drawers and draws them straight into one ordering table. These hooks
 * copy what they were given into the frame's record, in ST.EXE's formats (port/render_model.h, port/render_world.h),
 * so port/render draws the fight as it draws the game: in camera space, with depth, between the ticks, in a wide
 * picture. The fight's camera is an R_EMIT_WORLD chunk without blocks.
 *
 * - The fighters, the arena and the effects' models are the parts mesh_draw_part_nccs draws.
 * - What VS.EXE builds polygon by polygon (the shadows and glows on the ground, the opening's rings of light, the
 *   guard flash) is recorded as parts made here: the corners in model space, each corner's colour as a normal that the
 *   identity light matrices turn into that colour.
 * - The sparks are an R_EMIT_POINTS chunk.
 * - What VS.EXE puts at a fixed place at the back of the table (the arena, the ground's shadows, glows and spilt
 *   sparks) keeps it (RModelPart.fixed_key): it is drawn first, in the table's order, and never hides a fighter.
 *
 * Hook rules (docs/M2_CORE.md "Hooks"): observe only, the same work whatever renderer is selected, no library calls;
 * the GTE's registers are read, no command is run.
 */
#define VS_EXE
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <INLINE_C.H>
#include <game/model/mesh.h>
#include <versus/core/buffer.h>
#include <versus/core/data.h>
#include <versus/core/main.h>
#include <versus/core/scratch.h>
#include <versus/effect/effect.h>
#include <port/render_model.h>
#include <port/render_points.h>
#include <port/render_record.h>
#include <port/versus.h>

#include "../../render/st_render_mesh.h"
#include "../../render/st_render_skeleton.h"

#include "vs_port.h"

#define UNITY 4096
#define FLAT_TPAGE 56 /* RING_MODE's and FLASH_MODE's: additive */
#define ARENA_PARTS 3
/* R_ID slots of R_KIND_PLACEMENT: the arena's three models, then what is made here for each fighter */
enum { SLOT_ARENA = 0, SLOT_RING = 8, SLOT_FLASH = 16, SLOT_GROUND = 24 };

static int node; /* the skeletal model's node about to be drawn */
static int joint; /* 1 + the node's place in the fighter's skeleton as recorded in this frame, 0: none */
static int skeleton_of; /* the fighter whose skeleton is recorded last in this frame, -1: none */
static int effect_slot; /* the effect about to be drawn, -1: none */
static int arena_piece[ARENA_PARTS]; /* times each arena model was drawn in this frame */

/* ---- The frame --------------------------------------------------------------------------------------------------- */

static void copy_matrix(short to[3][3], const MATRIX *m) {
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            to[i][j] = m->m[i][j];
        }
    }
}

void port_hook_vs_frame_begin(void) {
    RProjection proj;
    RWorldView *w;
    r_u32 size = st_render_align8(sizeof(RWorldView));
    int i;
    u8 *zero;

    port_versus_fight_frame();
    render_rec_vs_begin();
    node = 0;
    joint = 0;
    skeleton_of = -1;
    effect_slot = -1;
    for (i = 0; i < ARENA_PARTS; i++) {
        arena_piece[i] = 0;
    }
    proj.h = (float)stgte.h;
    proj.ofs_x = (float)((int)stgte_cfc2(24) >> 16);
    proj.ofs_y = (float)((int)stgte_cfc2(25) >> 16);
    render_rec_projection(&proj);
    w = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), size);
    if (w == NULL) {
        return;
    }
    zero = (u8 *)w;
    for (i = 0; i < (int)size; i++) {
        zero[i] = 0;
    }
    w->eye[0] = vs_gfx_state.camera_pos.vx;
    w->eye[1] = vs_gfx_state.camera_pos.vy;
    w->eye[2] = vs_gfx_state.camera_pos.vz;
    w->rot[0] = vs_gfx_state.camera_rot.vx;
    w->rot[1] = vs_gfx_state.camera_rot.vy;
    w->rot[2] = vs_gfx_state.camera_rot.vz;
    copy_matrix(w->view_m, &vs_gfx_state.view_matrix);
    for (i = 0; i < 4; i++) {
        copy_matrix(w->quarter[i], &vs_gfx_state.view_matrix); /* (no blocks to turn) */
    }
    w->h = (int)stgte.h;
    w->ofx = (int)stgte_cfc2(24);
    w->ofy = (int)stgte_cfc2(25);
    w->blocks = w->pvs = w->meshes = size;
    w->size = size;
}

void port_hook_vs_frame_draw(void) {
    vs_pause_draw();
    render_rec_vs_end(vs_gfx_state.ot_cur);
}

/* ---- The packets the 2D walk skips (render_rec_3d_begin) ---------------------------------------------------------- */

void port_hook_vs_prims_begin(void) {
    render_rec_3d_begin(vs_gfx_state.packet->cur, 0);
}

void port_hook_vs_prims_end(void) {
    render_rec_3d_end(vs_gfx_state.packet->cur);
}

/* ---- Model parts --------------------------------------------------------------------------------------------------- */

/* node `i`, counted from the last, of the current fighter's skeleton is drawn next; its skeleton is recorded before the
 * first */
void port_hook_vs_model_node(int i) {
    const StAnimSet *set = current_fighter->anim_set;
    int fighter = (int)(current_fighter - shared_buffer.fighter);

    node = i;
    joint = 0;
    if (set == NULL || VS_SCRATCHPAD->anims != set->list) {
        return;
    }
    if (skeleton_of != fighter) {
        if (!skeleton_record(R_KIND_CREATURE, fighter, set, vs_gfx_state.model_files[fighter],
                    current_fighter->anim_frame, &VS_SCRATCHPAD->matrix)) {
            return;
        }
        skeleton_of = fighter;
    }
    joint = (int)set->list->count - i;
}

void port_hook_vs_effect_part(const void *pos) {
    const u8 *p = pos, *slots = (const u8 *)vs_effects.slots;

    effect_slot = p >= slots && p < slots + sizeof(vs_effects.slots) ? (int)((p - slots) / sizeof(vs_effects.slots[0])) : -1;
}

void port_hook_vs_mesh_begin(void) {
    render_rec_3d_begin(VS_SCRATCHPAD->prim, 0);
}

/* the part's place in the frame's record with the GTE as it is; nothing else set but zeros */
static RModelPart *part_alloc(RId id, r_u32 size) {
    RModelPart *m = render_rec_alloc(R_EMIT_MODEL, id, size);
    u8 *zero = (u8 *)m;
    int k;

    if (m == NULL) {
        return NULL;
    }
    for (k = 0; k < (int)sizeof(*m); k++) {
        zero[k] = 0;
    }
    m->drawer = R_MODEL_NCCS;
    m->layer = R_LAYER_SCENE;
    m->path = R_PATH_MODEL;
    m->part = (r_u16)R_ID_PART(id);
    m->model = (r_u16)R_ID_MODEL(id);
    st_render_gte_matrix(m->rt, 0);
    for (k = 0; k < 3; k++) {
        m->tr[k] = (int)stgte_cfc2(5 + k);
    }
    m->h = (int)stgte.h;
    m->ofx = (int)stgte_cfc2(24);
    m->ofy = (int)stgte_cfc2(25);
    m->near_z = 4;
    m->far_z = 4096;
    m->size = size;
    return m;
}

void port_hook_vs_mesh_draw_part(int part) {
    VsScratchPad *sp = VS_SCRATCHPAD;
    const MeshHeader *h = sp->header;
    const u8 *model = sp->model, *faces;
    r_u32 nv, nb, fb, size, at;
    RId id;
    RModelPart *m;
    u8 *base;
    int k, n, arena = -1, drawn = 0;

    render_rec_3d_end(sp->prim);
    if (model == NULL || h == NULL) {
        return;
    }
    n = model >= (const u8 *)&shared_buffer.fighter[1] ? 1 : 0;
    if (model == (const u8 *)arena_model_0 || model == arena_model_1 || model == arena_model_2) {
        arena = model == (const u8 *)arena_model_0 ? 0 : model == arena_model_1 ? 1 : 2;
        id = R_ID(R_KIND_PLACEMENT, SLOT_ARENA + arena, arena_piece[arena]++, part);
    } else if (effect_slot >= 0) {
        id = R_ID(R_KIND_EFFECT, effect_slot, n, part);
        effect_slot = -1;
    } else {
        /* (a skeleton can draw one part at several nodes, and some nodes in turns: the node is the identity) */
        id = R_ID(R_KIND_CREATURE, n, node, part);
        node = 0;
        drawn = joint;
        joint = 0;
    }
    faces = model + MODEL_HEADER_SIZE + h->faces;
    nv = h->n_vertices;
    nb = st_render_normal_bytes(h, faces);
    fb = st_render_face_bytes(h);
    size = st_render_align8(sizeof(RModelPart)) + st_render_align8(nv * sizeof(SVECTOR)) +
           st_render_align8(nv * sizeof(MeshVertex)) + st_render_align8(nb) + st_render_align8(fb);
    m = part_alloc(id, size);
    if (m == NULL) {
        return;
    }
    base = (u8 *)m;
    m->path = R_ID_KIND(id) == R_KIND_EFFECT ? R_PATH_EFFECT : R_PATH_MODEL;
    m->joint = (r_u16)drawn;
    m->flags = mesh_semi_trans ? 4 : 0;
    m->rgb[0] = sp->rgb.r;
    m->rgb[1] = sp->rgb.g;
    m->rgb[2] = sp->rgb.b;
    m->ot_base = (int)(sp->ot - vs_gfx_state.ot_cur);
    m->near_z = sp->near_z;
    m->far_z = (int)sp->far_z;
    m->fixed_key = (r_u16)(mesh_fixed_depth ? sp->far_z - mesh_fixed_depth : 0);
    st_render_gte_matrix(m->llm, 8);
    st_render_gte_matrix(m->lcm, 16);
    for (k = 0; k < 3; k++) {
        m->bk[k] = (int)stgte_cfc2(13 + k);
        m->fc[k] = (int)stgte_cfc2(21 + k);
    }
    m->n_vertices = (r_u16)nv;
    m->n_normals = (r_u16)(nb / 8u);
    m->n_ft3 = h->n_ft3;
    m->n_ft4 = h->n_ft4;
    m->n_gt3 = h->n_gt3;
    m->n_gt4 = h->n_gt4;
    at = st_render_align8(sizeof(RModelPart));
    m->vertices = at;
    st_render_copy(base + at, sp->local_vertices, nv * sizeof(SVECTOR));
    at += st_render_align8(nv * sizeof(SVECTOR));
    m->screen = at;
    st_render_copy(base + at, sp->vertices, nv * sizeof(MeshVertex));
    for (k = 0; k < (int)nv; k++) {
        ((RModelVertex *)(void *)(base + at))[k].p = 0; /* (VS.EXE's projection has no depth cue: left from before) */
    }
    at += st_render_align8(nv * sizeof(MeshVertex));
    m->normals = at;
    st_render_copy(base + at, model + MODEL_HEADER_SIZE + h->normals, nb);
    at += st_render_align8(nb);
    m->faces = at;
    st_render_copy(base + at, faces, fb);
}

/* ---- Parts made here ------------------------------------------------------------------------------------------------ */

/* a part of `nv` corners, `nn` colours and faces of `fb` bytes: every array is the caller's to fill */
static RModelPart *made_part(int slot, int nv, int nn, r_u32 fb, RWorldVec **v, RModelVertex **s, RWorldVec **c, void **faces) {
    r_u32 at = st_render_align8(sizeof(RModelPart));
    r_u32 vb = (r_u32)nv * 8u, nb = (r_u32)nn * 8u;
    RModelPart *m = part_alloc(R_ID(R_KIND_PLACEMENT, slot, 0, 0), at + vb * 2u + nb + st_render_align8(fb));
    u8 *base = (u8 *)m;
    int k;

    if (m == NULL) {
        return NULL;
    }
    m->made = R_MADE_BOTH_SIDES;
    m->rgb[0] = m->rgb[1] = m->rgb[2] = 128;
    for (k = 0; k < 3; k++) {
        m->llm[k][k] = UNITY;
        m->lcm[k][k] = UNITY;
    }
    m->n_vertices = (r_u16)nv;
    m->n_normals = (r_u16)nn;
    m->vertices = at;
    m->screen = at + vb;
    m->normals = at + vb * 2u;
    m->faces = at + vb * 2u + nb;
    *v = (RWorldVec *)(void *)(base + m->vertices);
    *s = (RModelVertex *)(void *)(base + m->screen);
    *c = (RWorldVec *)(void *)(base + m->normals);
    *faces = base + m->faces;
    return m;
}

/* the normal the identity matrices and the input colour 128 light as (r, g, b): 32 for each step */
static void colour(RWorldVec *c, int r, int g, int b) {
    c->x = (short)((r & 0xff) * 32);
    c->y = (short)((g & 0xff) * 32);
    c->z = (short)((b & 0xff) * 32);
    c->pad = 0;
}

static void corner(RWorldVec *v, int x, int y, int z) {
    v->x = (short)x;
    v->y = (short)y;
    v->z = (short)z;
    v->pad = 0;
}

static void on_screen(RModelVertex *s, int x, int y, int z) {
    s->sx = (short)x;
    s->sy = (short)y;
    s->z = (short)z;
    s->p = 0;
}

/* a textured square of half width r on the ground, at a fixed OT entry: a fighter's shadow (4090) or the glow under it
 * in the opening (4091); q: its packet, the last built */
void port_hook_vs_ground_quad(int n, int r, const void *q, int key) {
    const POLY_FT4 *p = q;
    RWorldVec *v, *c;
    RModelVertex *s;
    void *faces;
    RWorldFT4 *f;
    RModelPart *m;
    int z[4], k;

    render_rec_3d_begin(p, 0);
    render_rec_3d_end(p + 1);
    m = made_part(SLOT_GROUND + n * 2 + (key & 1), 4, 1, sizeof(RWorldFT4), &v, &s, &c, &faces);
    if (m == NULL) {
        return;
    }
    corner(&v[0], -r, 0, -r);
    corner(&v[1], r, 0, -r);
    corner(&v[2], -r, 0, r);
    corner(&v[3], r, 0, r);
    /* (RTPS's camera z: the drawing did not keep it) */
    for (k = 0; k < 4; k++) {
        z[k] = (m->rt[2][0] * v[k].x + m->rt[2][2] * v[k].z + m->tr[2] * 4096) >> 12;
        z[k] = z[k] < 0 ? 0 : z[k] > 0xffff ? 0xffff : z[k];
    }
    on_screen(&s[0], p->x0, p->y0, z[0]);
    on_screen(&s[1], p->x1, p->y1, z[1]);
    on_screen(&s[2], p->x2, p->y2, z[2]);
    on_screen(&s[3], p->x3, p->y3, z[3]);
    colour(&c[0], p->r0, p->g0, p->b0);
    f = faces;
    f->uv0_clut = p->u0 | p->v0 << 8 | (r_u32)p->clut << 16;
    f->uv1_tpage = p->u1 | p->v1 << 8 | (r_u32)p->tpage << 16;
    f->uv2 = (r_u16)(p->u2 | p->v2 << 8);
    f->uv3 = (r_u16)(p->u3 | p->v3 << 8);
    f->depth_bias = 0;
    f->unk0e = 0;
    f->code = 2;
    f->normal = 0;
    f->i0 = 0;
    f->i1 = 8;
    f->i2 = 16;
    f->i3 = 24;
    m->n_ft4 = 1;
    m->fixed_key = (r_u16)key;
}

static void gt4(RWorldGT4 *f, int semi, const int *i, const int *n) {
    f->uv0_clut = 0;
    f->uv1_tpage = FLAT_TPAGE << 16;
    f->uv2 = f->uv3 = f->unk0e = 0;
    f->depth_bias = 0;
    f->code = (r_u8)(semi ? 2 : 0);
    f->i0 = (r_u16)(i[0] * 8);
    f->i1 = (r_u16)(i[1] * 8);
    f->i2 = (r_u16)(i[2] * 8);
    f->i3 = (r_u16)(i[3] * 8);
    f->n0 = (r_u16)(n[0] * 8);
    f->n1 = (r_u16)(n[1] * 8);
    f->n2 = (r_u16)(n[2] * 8);
    f->n3 = (r_u16)(n[3] * 8);
}

static int floor0(int x) {
    return x < 0 ? 0 : x;
}

/* the opening's ring of light around fighter n (round_draw_opening): a wall of 16 quads from the ground (v[0..15],
 * already on the screen) up to the camera's height (v[16..31]); `ring` the top's and the ground's grey, `fade` what
 * each corner's blue loses */
void port_hook_vs_ring(int n, int r, int open, int semi, const void *screen, const void *greys, const unsigned char *fade) {
    static const short sins[16] = { 0, 1567, 2896, 3784, 4096, 3784, 2896, 1567, 0, -1567, -2896, -3784, -4096, -3784,
        -2896, -1567 };
    const SVECTOR *at = screen;
    const CVECTOR *ring = greys;
    RWorldVec *v, *c;
    RModelVertex *s;
    void *faces;
    RModelPart *m;
    int i;

    render_rec_3d_end(vs_gfx_state.packet->cur);
    m = made_part(SLOT_RING + n, 32, 32, 16 * sizeof(RWorldGT4), &v, &s, &c, &faces);
    if (m == NULL) {
        return;
    }
    for (i = 0; i < 32; i++) {
        int k = i & 15, grey = ring[i >= 16].r;

        corner(&v[i], r * sins[(k + 4) & 15] * open / 409600, i >= 16 ? vs_gfx_state.camera_pos.vy : 0,
            r * sins[k] * open / 409600);
        on_screen(&s[i], at[i].vx, at[i].vy, at[i].vz);
        colour(&c[i], grey, grey, floor0(grey - fade[k]));
    }
    for (i = 0; i < 16; i++) {
        int j = (i + 1) & 15;
        int corners[4] = { i + 16, j + 16, i, j };

        gt4((RWorldGT4 *)faces + i, semi, corners, corners);
    }
    m->n_gt4 = 16;
    m->made |= R_MADE_FLAT;
}

/* fighter n's guard flash: guard_flash_model's centre and three rings of 16, the four in colours c */
void port_hook_vs_guard_flash(int n, const void *colours) {
    VsScratchPad *sp = VS_SCRATCHPAD;
    const CVECTOR *four = colours;
    const MeshVertex *at = (const MeshVertex *)(const void *)sp->vertices;
    RWorldVec *v, *c;
    RModelVertex *s;
    void *faces;
    RModelPart *m;
    RWorldGT4 *f;
    int i, k;

    render_rec_3d_end(vs_gfx_state.packet->cur);
    m = made_part(SLOT_FLASH + n, 49, 4, 48 * sizeof(RWorldGT4), &v, &s, &c, &faces);
    if (m == NULL) {
        return;
    }
    st_render_copy(v, sp->local_vertices, 49 * sizeof(RWorldVec));
    for (i = 0; i < 49; i++) {
        on_screen(&s[i], at[i].sxy.vx, at[i].sxy.vy, at[i].z);
    }
    for (k = 0; k < 4; k++) {
        colour(&c[k], four[k].r, four[k].g, four[k].b);
    }
    f = faces;
    for (i = 1; i <= 16; i++) {
        int j = i % 16 + 1;

        for (k = 0; k < 3; k++) {
            /* (the centre's triangles are quads with two corners in the centre) */
            int corners[4] = { k == 0 ? 0 : i + (k - 1) * 16, k == 0 ? 0 : j + (k - 1) * 16, i + k * 16, j + k * 16 };
            int shade[4] = { k, k, k + 1, k + 1 };

            gt4(f++, 1, corners, shade);
        }
    }
    m->n_gt4 = 48;
    m->made |= R_MADE_FLAT;
}

/* ---- Sparks ----------------------------------------------------------------------------------------------------------- */

void port_hook_vs_sparks(void) {
    const VsSpark *rec = sparks;
    RPointsHeader *h;
    RPoint *p;
    int i, n = 0;

    render_rec_3d_begin(vs_gfx_state.packet->cur, 0);
    for (i = 0; i < 2000; i++) {
        n += rec[i].life != 0;
    }
    h = render_rec_alloc(R_EMIT_POINTS, R_ID(R_KIND_EFFECT, 0x200, 0, 0), (r_u32)(sizeof(*h) + (unsigned)n * sizeof(*p)));
    if (h == NULL) {
        return;
    }
    st_render_gte_matrix(h->rt, 0);
    for (i = 0; i < 3; i++) {
        h->tr[i] = (int)stgte_cfc2(5 + i);
    }
    h->pad = 0;
    h->h = (int)stgte.h;
    h->ofx = (int)stgte_cfc2(24);
    h->ofy = (int)stgte_cfc2(25);
    h->count = (r_u32)n;
    p = (RPoint *)(void *)(h + 1);
    for (i = 0; i < 2000; i++) {
        int ground = rec[i].position.vy == 0;

        if (rec[i].life == 0) {
            continue;
        }
        p->at[0] = rec[i].position.vx;
        p->at[1] = rec[i].position.vy;
        p->at[2] = rec[i].position.vz;
        p->move[0] = rec[i].velocity.vx;
        p->move[1] = (short)(ground ? 0 : rec[i].velocity.vy - 20); /* (sparks_update: moved, then the gravity added) */
        p->move[2] = rec[i].velocity.vz;
        p->size = (r_u8)(ground ? 2 : 1);
        p->rgb[0] = (r_u8)(ground && rec[i].life < 32 ? rec[i].life * 100 / 32 : 100);
        p->rgb[1] = p->rgb[2] = 0;
        p->key = (r_u16)(ground ? 4091 : 1);
        p->fixed = (r_u16)ground;
        p++;
    }
}
