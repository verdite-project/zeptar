/*
 * The native world's hooks (M2c; docs/M2_WORLD.md): KF_PORT_HOOK(world_draw_pvs) and
 * KF_PORT_HOOK(world_draw, trans) in src/game/world/world_draw_far.c, world_draw. Game-side code
 * (st_sdk, compiled with the decomp's headers) that copies what the retail drawers were given into
 * the open frame record (port/include/port/render_world.h): the camera, the lighting, the visible
 * blocks and their meshes. port/render/render_world.c draws it.
 *
 * Hook rules (docs/M2_CORE.md "Hooks"): observe only, the same work whatever renderer is selected
 * (this runs on the game's stack), no library calls, no allocation: plain copies into the record.
 * The GTE's registers are read through port/gte (stgte_cfc2), never by running a command.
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
#include <game/world/world.h>
#include <game/ui/hud.h>
#include <game/cd/cd.h>
#include <port/render_record.h>
#include <port/render_world.h>
#include <port/render_hooks.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include "st_render_mesh.h"
#include "st_render_fix.h"
#include "../st_seam.h"

/* the face records' layouts are the decomp's */
typedef char world_ft3_size[sizeof(RWorldFT3) == sizeof(MeshFaceFT3) ? 1 : -1];
typedef char world_ft4_size[sizeof(RWorldFT4) == sizeof(MeshFaceFT4) ? 1 : -1];
typedef char world_gt3_size[sizeof(RWorldGT3) == sizeof(MeshFaceGT3) ? 1 : -1];
typedef char world_gt4_size[sizeof(RWorldGT4) == sizeof(MeshFaceGT4) ? 1 : -1];
typedef char world_vec_size[sizeof(RWorldVec) == sizeof(SVECTOR) ? 1 : -1];
typedef char world_vecs_size[sizeof(VECTOR) == 16 ? 1 : -1];
typedef char hud_record_size[sizeof(StHudSprite) == 20 ? 1 : -1]; /* (render_rec_hud's records) */
typedef char texanim_slot_size[sizeof(StTexAnim) == 24 ? 1 : -1]; /* (render_rec_texanim's slots) */

/* The visible list's room: vis_build_visible writes one id per set PVS bit (looking down area 0's stairwell,
 * n_visible reaches 170), up to the 256 entries that fit before floor_push_x. */
#define VIS_MAX 256
typedef char vis_room[sizeof(vis_lists.visible) == VIS_MAX * sizeof(vis_lists.visible[0]) ? 1 : -1];

static const u16 *vis_ids(void) {
    return vis_lists.visible;
}

/* the potentially visible set of this tick (port_hook_world_draw_pvs) */
static r_u16 pvs_ids[512]; /* (512: the cinematic camera's, the whole area) */
static int pvs_count;

#define MESHES (4 * 256)
/* per area part: the mesh index in this tick's record (valid while mesh_tick matches) */
static r_u16 mesh_tick[MESHES + ST_RENDER_FIX_BLOCKS]; /* (256 a section: this area's, then the Shadow Tower's three;
                                                          then a geometry fix's own copy of a block's part) */
/* the PVS blocks retail did not draw (the extended draw distance's) */
static r_u16 extra_ids[4 * 512];
/* the Shadow Tower's other sections (game/st_shaft.c): extra_ids' 512 * index + the block */
static ShaftSection sections[4];
static unsigned int drawn[512 / 32];
static r_u16 mesh_slot[MESHES + ST_RENDER_FIX_BLOCKS];
static r_u16 tick;

void port_hook_world_draw_pvs(void) {
    int i;
    int n;
    const u16 *vis = vis_ids();

    st_quick_items_frame_drawn(); /* (the quick item strip is in the picture: the player's state is play's again) */
    vis_lists.n_visible = (u16)st_shaft_trim((u16 *)vis_ids(), vis_lists.n_visible);
    vis_lists.n_visible = (u16)st_shaft_visible((u16 *)vis_ids(), vis_lists.n_visible, VIS_MAX, SHAFT_REACH);
    n = vis_lists.n_visible;

    /* the drawers write their packets from here (the 2D walk skips them) */
    render_rec_3d_begin(SCRATCHPAD->prim, 0);

    /* the cinematic camera goes into the viewer here, until the vblank (game/st_cinematic.c); -1: no flight */
    pvs_count = st_cinematic_view_begin(pvs_ids);
    if (pvs_count >= 0) {
        return;
    }
    if (n > VIS_MAX) {
        n = VIS_MAX;
    }
    for (i = 0; i < n; i++) {
        pvs_ids[i] = vis[i];
    }
    /* (a longer draw distance: the rest of the shaft) */
    if (st_shaft_sight() > SHAFT_REACH) {
        n = st_shaft_visible(pvs_ids, n, 512, st_shaft_sight() + 4096);
    }
    pvs_count = n;
}

/* The area entry's blackout (docs/GAMEPLAY.md "No blackout between areas"). area_draw_entry_fade
 * (src/game/gfx/fade.c), which world_render_frame runs just before world_draw, times its fade from
 * area_state.entry_fade_start (cd_state.vsync_count counts vblanks) once the area load reaches step 2:
 * for 120 vblanks it draws a full-screen subtractive quad (OT entry 0, tpage 896,256 ABR 2, CLUT 560,496) of
 * level elapsed * 2, which blacks the picture out within a few vblanks; then the area's title card fades in
 * additively over the world. Its level this tick, -1 when it drew none; the same tests in the same order as
 * area_draw_entry_fade (which changes entry_fade_start only where it draws no black quad). */
static int entry_fade_dark_level(void) {
    int elapsed = cd_state.vsync_count - area_state.entry_fade_start;

    if (area_state.loading == 0 && area_state.entry_fade_start == -1) {
        return -1;
    }
    if ((s16)area_state.load_step < 2 || elapsed < 0 || elapsed >= 120) {
        return -1;
    }
    return (u8)(elapsed * 2);
}

static void copy_matrix(short to[3][3], const short from[3][3]) {
    int r;
    int c;

    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            to[r][c] = from[r][c];
        }
    }
}

static const MapBlock *block_of(int id) {
    return id < 512 ? &vis_records[id] : &sections[id >> 9].blocks[id & 511];
}

/* the Shadow Tower's sections over and under this one, as far as one sees: their blocks' ids; how many */
/* the mesh a block draws: its part's, or (past MESHES) a geometry fix's for that block alone */
static int mesh_key(int id, const u8 *own_model) {
    int which = id < 512 ? st_render_fix_block(id, own_model) : -1;

    return which >= 0 ? MESHES + which : id < 512 ? st_render_fix_part(block_of(id)->part) : (id >> 9) * 256 + block_of(id)->part;
}

/* a mesh's model, part and fix */
static void mesh_source(int k, const u8 *own_model, const u8 **model, int *part, const StFix **fix) {
    if (k >= MESHES) {
        *fix = st_render_fix_block_fix(k - MESHES);
        *model = own_model;
        *part = (*fix)->part;
        return;
    }
    *model = k < 256 ? own_model : sections[k >> 8].model;
    *part = k & 255;
    *fix = k < 256 ? st_render_fix_world(k, MODEL_PARTS(*model) + *part) : NULL;
}

static int section_blocks(r_u16 *ids) {
    ShaftSection found[2];
    int n = st_shaft_sections(found), i, k, count = 0, sight = n > 0 ? st_shaft_sight() + 4096 : 0;

    for (i = 0; i < n; i++) {
        const ShaftSection *s = &found[i];

        sections[s->index] = *s;
        for (k = 0; k < 512; k++) {
            const MapBlock *b = &s->blocks[k];
            int y = (b->cell_y << 12) + ((b->y_offset - 128) << 7), away = y + s->at[1] - viewer.position.vy;

            if (b->cell_x != 255 && y > s->top && y <= s->bottom && away < sight && away > -sight) {
                ids[count++] = (r_u16)(s->index * 512 + k);
            }
        }
    }
    return count;
}

static void record_world(const void *trans_arg) {
    ScratchPad *sp = SCRATCHPAD;
    const VECTOR *trans = trans_arg;
    const u8 *own_model = sp->model;
    const StLight *light = sp->light;
    int n = vis_lists.n_visible;
    const u16 *vis = vis_ids();
    int i;
    int k;
    int meshes = 0;
    int extra;
    r_u32 size;
    r_u32 at;
    u8 *base;
    RWorldView *w;
    RWorldBlock *blocks;
    RWorldMesh *mesh;
    r_u16 *pvs;
    RProjection proj;
    RFog fog;

    port_controls_camera_captured(); /* (the mouse turn this camera holds: the mouse lead, docs/CONTROLS.md) */
    unsigned int reg;

    render_rec_3d_end(sp->prim);
    /* M2g: the HUD's records as this tick drew them (world_render_frame drew the HUD just before; the
     * walk anchors their primitives to the edges of a widescreen picture) */
    render_rec_hud(hud_sprites, 46);
    /* the message dim (docs/M2_2D.md): talk_show_message's card (talk_overlay_mode 2) fading in, shown or fading
     * out (talk_overlay_state 2..4: CARD_SHOW_IN, CARD_SHOW, CARD_SHOW_OUT), the states in which
     * talk_draw_overlay holds a spoken line's card (mode 0) over a dimmed screen. This tick's talk_draw_overlay
     * runs after this hook and draws in these states (it may move 2 to 3 or 4 to 5 as it goes; it is never
     * entered in 5) */
    render_rec_message_dim(world_state.talk_overlay_mode == 2 && world_state.talk_overlay_state >= 2 &&
                           world_state.talk_overlay_state <= 4);
    /* the area entry fade's black quad, drawn this tick before world_draw (skip_area_blackout leaves it out) */
    render_rec_entry_fade_dark(entry_fade_dark_level());
    /* smooth texture animation: the texture animation slots as this tick's texanim_update left them (world_render_frame
     * ran it before gfx_begin_frame opened the record) */
    render_rec_texanim(world_state.texanim, ST_TEXANIM_SLOTS, area_state.area);
    if (own_model == NULL || light == NULL) {
        return;
    }
    if (n > VIS_MAX) {
        n = VIS_MAX;
    }
    /* the projection and the depth cue (the record's, for every R_SPACE_VIEW / R_PRIM_FOG item) */
    proj.h = (float)stgte.h; /* unscaled: the renderer applies the field of view when drawing */
    proj.ofs_x = (float)(int)stgte_cfc2(24) / 65536.0f;
    proj.ofs_y = (float)(int)stgte_cfc2(25) / 65536.0f;
    render_rec_projection(&proj);
    fog.on = 1;
    fog.near_z = (float)sp->depth_cue_near;
    fog.far_z = (float)sp->depth_cue_far;
    for (k = 0; k < 3; k++) {
        fog.rgb[k] = (float)(int)stgte_cfc2(21 + k) / 16.0f;
    }
    fog.tint = (MESH_MODE & MESH_TINT_A) ? 1 : (MESH_MODE & MESH_TINT_B) ? 2 : 0;
    render_rec_fog(&fog);

    /* the size: the view, the blocks, the PVS, then each distinct mesh once */
    tick++;
    if (tick == 0) {
        for (k = 0; k < MESHES + ST_RENDER_FIX_BLOCKS; k++) {
            mesh_tick[k] = 0;
        }
        tick = 1;
    }
    /* the potentially visible blocks retail did not draw (past its range, outside the view wedge):
     * the extended draw distance draws them (M2e; modern only, chosen at draw time: the hook records
     * them whatever the setting) */
    for (k = 0; k < 512 / 32; k++) {
        drawn[k] = 0;
    }
    for (i = 0; i < n; i++) {
        drawn[(vis[i] >> 5) & 15] |= 1u << (vis[i] & 31);
    }
    extra = 0;
    for (i = 0; i < pvs_count; i++) {
        int id = pvs_ids[i] & 511;

        if (!(drawn[id >> 5] & (1u << (id & 31)))) {
            drawn[id >> 5] |= 1u << (id & 31); /* (once) */
            extra_ids[extra++] = (r_u16)id;
        }
    }
    extra += section_blocks(extra_ids + extra);
    size = st_render_align8(sizeof(RWorldView)) + st_render_align8((n + extra) * sizeof(RWorldBlock)) + st_render_align8(pvs_count * sizeof(r_u16));
    for (i = 0; i < n + extra; i++) {
        int id = i < n ? vis[i] : extra_ids[i - n], part = mesh_key(id, own_model);

        if (mesh_tick[part] != tick) {
            mesh_tick[part] = tick;
            mesh_slot[part] = (r_u16)meshes++;
        }
    }
    size += st_render_align8(meshes * sizeof(RWorldMesh));
    for (k = 0; k < MESHES + ST_RENDER_FIX_BLOCKS; k++) {
        if (mesh_tick[k] == tick) {
            const u8 *model;
            const StFix *fix;
            const MeshHeader *h;
            const u8 *faces;
            int part;

            mesh_source(k, own_model, &model, &part, &fix);
            h = MODEL_PARTS(model) + part;
            faces = model + MODEL_HEADER_SIZE + h->faces;
            size += st_render_align8(h->n_vertices * sizeof(SVECTOR)) +
                    st_render_align8(st_render_fix_normal_bytes(fix, st_render_normal_bytes(h, faces))) +
                    st_render_align8(st_render_fix_face_bytes(fix, st_render_face_bytes(h)));
        }
    }
    base = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), size);
    if (base == NULL) {
        return;
    }

    /* the view */
    w = (RWorldView *)base;
    w->eye[0] = viewer.position.vx;
    w->eye[1] = viewer.position.vy + viewer.bob_offset + viewer.eye_height_adjust;
    w->eye[2] = viewer.position.vz;
    w->rot[0] = viewer.rotation.vx;
    w->rot[1] = viewer.rotation.vy;
    w->rot[2] = viewer.rotation.vz;
    w->pad0 = w->pad1 = w->pad2 = 0;
    copy_matrix(w->view_m, world_state.view_matrix.m);
    for (k = 0; k < 3; k++) {
        w->view_t[k] = world_state.view_matrix.t[k];
    }
    for (k = 0; k < 4; k++) {
        copy_matrix(w->quarter[k], world_state.view_quarter_turns[k].m);
        copy_matrix(w->llm[k], light->light[k].m);
    }
    w->h = (int)stgte.h; /* unscaled, like proj.h */
    w->ofx = (int)stgte_cfc2(24);
    w->ofy = (int)stgte_cfc2(25);
    for (k = 0; k < 9; k++) {
        /* LCM: control registers 16..20, two halfwords each (the last one alone) */
        reg = stgte_cfc2(16 + k / 2);
        w->lcm[k / 3][k % 3] = (short)((k & 1) ? reg >> 16 : reg);
    }
    for (k = 0; k < 3; k++) {
        w->bk[k] = (int)stgte_cfc2(13 + k);
        w->fc[k] = (int)stgte_cfc2(21 + k);
    }
    w->depth_cue_near = sp->depth_cue_near;
    w->depth_cue_far = sp->depth_cue_far;
    w->rgb[0] = sp->part_rgb.r;
    w->rgb[1] = sp->part_rgb.g;
    w->rgb[2] = sp->part_rgb.b;
    w->mode = MESH_MODE;
    w->range_near = world_state.range_near;
    w->range_mid = world_state.range_mid;
    w->range_far = (light->depth_cue_far / 2048 + 2) * (light->depth_cue_far / 2048 + 2);
    w->n_blocks = (r_u16)n;
    w->n_pvs = (r_u16)pvs_count;
    w->n_meshes = (r_u16)meshes;
    w->n_extra = (r_u16)extra;
    w->size = size;
    at = st_render_align8(sizeof(RWorldView));

    /* the blocks retail drew, in vis_lists order (the drawers walk it from the end) */
    w->blocks = at;
    blocks = (RWorldBlock *)(base + at);
    for (i = 0; i < n; i++) {
        const MapBlock *rec = &vis_records[vis[i]];
        RWorldBlock *b = &blocks[i];

        b->id = vis[i];
        b->mesh = mesh_slot[mesh_key(vis[i], own_model)];
        b->part = rec->part;
        b->turn = rec->turn & 3;
        b->draw_flags = rec->draw_flags;
        b->pad = 0;
        b->cell[0] = rec->cell_x << 12;
        b->cell[1] = (rec->cell_y << 12) + ((rec->y_offset - 128) << 7);
        b->cell[2] = rec->cell_z << 12;
        b->trans[0] = trans[i].vx;
        b->trans[1] = trans[i].vy;
        b->trans[2] = trans[i].vz;
    }
    for (i = n; i < n + extra; i++) {
        int id = extra_ids[i - n], from = id >> 9;
        const MapBlock *rec = block_of(id);
        RWorldBlock *b = &blocks[i];

        b->id = (r_u16)id;
        b->mesh = mesh_slot[mesh_key(id, own_model)];
        b->part = rec->part;
        b->turn = rec->turn & 3;
        b->draw_flags = from == 0 ? rec->draw_flags : 2;
        b->pad = 0;
        b->cell[0] = rec->cell_x << 12;
        b->cell[1] = (rec->cell_y << 12) + ((rec->y_offset - 128) << 7);
        b->cell[2] = rec->cell_z << 12;
        for (k = 0; k < 3 && from != 0; k++) {
            b->cell[k] += sections[from].at[k];
        }
        b->trans[0] = b->trans[1] = b->trans[2] = 0; /* (retail never transformed them) */
    }
    at += st_render_align8((n + extra) * sizeof(RWorldBlock));

    w->pvs = at;
    pvs = (r_u16 *)(base + at);
    for (i = 0; i < pvs_count; i++) {
        pvs[i] = pvs_ids[i];
    }
    at += st_render_align8(pvs_count * sizeof(r_u16));

    /* the meshes, in slot order */
    w->meshes = at;
    mesh = (RWorldMesh *)(base + at);
    at += st_render_align8(meshes * sizeof(RWorldMesh));
    for (k = 0; k < MESHES + ST_RENDER_FIX_BLOCKS; k++) {
        if (mesh_tick[k] == tick) {
            const u8 *model;
            const StFix *fix;
            const MeshHeader *h;
            const u8 *faces;
            RWorldMesh *m = &mesh[mesh_slot[k]];
            r_u32 nb, nbf, fb;
            int part;

            mesh_source(k, own_model, &model, &part, &fix);
            h = MODEL_PARTS(model) + part;
            faces = model + MODEL_HEADER_SIZE + h->faces;
            nb = st_render_normal_bytes(h, faces);
            nbf = st_render_fix_normal_bytes(fix, nb);
            fb = st_render_fix_face_bytes(fix, st_render_face_bytes(h));

            m->part = (r_u16)((k >= MESHES ? 0 : k & ~255) + part);
            m->n_vertices = (r_u16)h->n_vertices;
            m->n_normals = (r_u16)(nbf / 8u);
            m->n_ft3 = h->n_ft3;
            m->n_ft4 = (r_u16)(h->n_ft4 + (fix != NULL ? fix->n_faces : 0));
            m->n_gt3 = h->n_gt3;
            m->n_gt4 = h->n_gt4;
            m->pad = 0;
            m->vertices = at;
            st_render_fix_vertices(fix, (SVECTOR *)(base + at), (const SVECTOR *)(model + MODEL_HEADER_SIZE + h->vertices),
                h->n_vertices);
            at += st_render_align8(h->n_vertices * sizeof(SVECTOR));
            m->normals = at;
            at += st_render_align8(nbf);
            m->faces = at;
            st_render_fix_copy(fix, h, base + m->normals, model + MODEL_HEADER_SIZE + h->normals, nb, base + at, faces);
            at += st_render_align8(fb);
        }
    }
}

void port_hook_world_draw(const void *trans) {
    record_world(trans);
    st_cinematic_world_drawn();
}
