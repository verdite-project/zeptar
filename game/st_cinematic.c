/*
 * The cinematic camera's game side (port/include/port/cinematic.h, docs/F1_MENU.md "Cinematic Camera").
 *
 * The game has one Viewer for the player and the camera. KF4 Holyland flies the player; here that would run the area's
 * scripts, warps, spawn zones, floors and falls along the way. So the player stays, and the viewer holds the camera
 * only while the picture is drawn:
 *
 *   player_update_look hook   st_cinematic_tick: the flight moves; harm is kept off from here
 *   (the rest of the tick's logic: the player stands where they are)
 *   gfx_begin_frame hook      st_cinematic_harm_end: the player's figures as they were
 *   world_draw_pvs hook       st_cinematic_view_begin: what the drawing reads or writes is kept, the camera goes in
 *   world_draw hook           st_cinematic_world_drawn: the blocks whose creatures, objects and items are drawn
 *   the first vblank after    st_cinematic_restore: everything kept goes back
 *
 * The vblanks come only from VSync, so no logic, save or save state ever sees the camera in the viewer. With no flight
 * nothing here writes to the game.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/core/scratch.h>
#include <game/area/area.h>
#include <game/gfx/gfx.h>
#include <game/menu/menu.h>
#include <game/model/mesh.h>
#include <game/player/equip_slots.h>
#include <game/player/player.h>
#include <game/player/stats.h>
#include <game/sound/sound.h>
#include <game/world/vis.h>
#include <game/world/world.h>
#include <game/world/world_ids.h>
#include <port/cinematic.h>
#include <port/host.h>
#include <port/render_record.h>
#include <port/seam.h>

extern int port_program_current; /* game/st_overlay.c */

#define BLOCKS 512
#define DRAWN_MAX 240     /* blocks given to the retail drawers (the list's room is 256) */
#define VERTICES_MAX 2048 /* world_state.world_vertices; retail does not check it */
#define EYE_HEIGHT 1600   /* player_get_camera: world_state.camera_pos is this far above the drawn eye */

/* ---- why no flight now ---- */

static const char *busy(void) {
    if (port_program_current != 3) {
        return "not in the game";
    }
    if (viewer.state != VIEWER_STATE_NORMAL) {
        return viewer.state == VIEWER_STATE_DYING ? "the player died" : "the player is held by the game";
    }
    if (area_state.loading != 0) {
        return "an area is loading";
    }
    if (vis_table_a.object_sequence_state != 0) {
        return "a lift or a door scene";
    }
    if (viewer.save_warp_request || game_exit_request != 0) {
        return "the game is moving the player";
    }
    if (viewer.vertical_speed >= 256) {
        return "the player is falling";
    }
    return NULL;
}

static void player_now(PortCinematicPlayer *p) {
    p->eye[0] = viewer.position.vx;
    p->eye[1] = viewer.position.vy + viewer.bob_offset + viewer.eye_height_adjust;
    p->eye[2] = viewer.position.vz;
    p->yaw = viewer.rotation.vy & 0xfff;
    p->pitch = ((viewer.rotation.vx + 2048) & 0xfff) - 2048;
    p->area = area_state.loaded_area;
    p->busy = busy();
}

/* ---- no harm while flying ---------------------------------------------------------------------------- */

/* The player is out of sight and cannot dodge. From the look hook to the frame's start, which is where the game hurts
 * them (floors and poison in player_update, then objects, creatures, effects and the area's script), they have more
 * health than any hit takes and equipment too strong to break; then their own figures go back. One pair of functions:
 * a general invincibility cheat can take their place (st_cinematic_tick, st_cinematic_harm_end and a quick
 * save's pause are the only callers). */
#define HARM_HP 30000
#define HARM_DURABILITY 250 /* (a byte) */
static Viewer harm_kept;
static u16 harm_durability[21];
static u8 harm_no_plane_test;
static int harm_open;

static void harm_off_begin(void) {
    int i;

    if (harm_open) {
        return;
    }
    harm_open = 1;
    harm_kept = viewer;
    harm_no_plane_test = world_state.no_plane_test;
    for (i = 0; i < 21; i++) {
        harm_durability[i] = viewer.equipment[i] != EQUIP_NONE ? vis_table_c.types[viewer.equipment[i]].durability : 0;
    }
    for (i = 0; i < 21; i++) {
        if (harm_durability[i] != 0 && harm_durability[i] < HARM_DURABILITY) {
            vis_table_c.types[viewer.equipment[i]].durability = HARM_DURABILITY;
        }
    }
    viewer.max_hp = viewer.hp = HARM_HP;
    vis_table_a.push_x = vis_table_a.push_y = vis_table_a.push_z = 0; /* (a creature shoving them off a ledge) */
}

static int harm_off_end(void) {
    int i, recompute;

    if (!harm_open) {
        return 0;
    }
    harm_open = 0;
    for (i = 0; i < 21; i++) {
        if (harm_durability[i] != 0) {
            vis_table_c.types[harm_kept.equipment[i]].durability = harm_durability[i];
        }
    }
    recompute = viewer.status_flags != harm_kept.status_flags || viewer.max_hp != HARM_HP;
    viewer.status_flags = harm_kept.status_flags;
    viewer.timers = harm_kept.timers;
    viewer.max_hp = harm_kept.max_hp;
    if (recompute) {
        player_compute_derived_stats(0); /* (slowness or a curse just taken back, or a kill's bonus) */
    }
    viewer.hp = harm_kept.hp;
    viewer.mp = harm_kept.mp;
    viewer.shield_wear = harm_kept.shield_wear;
    viewer.armour_wear = harm_kept.armour_wear;
    viewer.action_recoil = harm_kept.action_recoil;
    viewer.red_fade = harm_kept.red_fade;
    viewer.red_fade_step = harm_kept.red_fade_step;
    viewer.yellow_fade = harm_kept.yellow_fade;
    viewer.yellow_fade_step = harm_kept.yellow_fade_step;
    viewer.shake_timer = harm_kept.shake_timer;
    viewer.hand_rot_x = harm_kept.hand_rot_x;
    viewer.hand_rot_y = harm_kept.hand_rot_y;
    viewer.hand_rot_z = harm_kept.hand_rot_z;
    if (viewer.state == VIEWER_STATE_HURT || viewer.state == VIEWER_STATE_DYING) {
        viewer.state = harm_kept.state;
        viewer.rot_offset = harm_kept.rot_offset;
        viewer.roll_offset = harm_kept.roll_offset;
        viewer.death_timer = harm_kept.death_timer;
        viewer.death_pitch_step = harm_kept.death_pitch_step;
        viewer.unk17C = harm_kept.unk17C;
        viewer.fall_death = harm_kept.fall_death;
        world_state.no_plane_test = harm_no_plane_test;
    }
    return 1;
}

/* ---- the tick ---------------------------------------------------------------------------------------- */

int st_cinematic_tick(void) {
    PortCinematicPlayer p;

    player_now(&p);
    if (!port_cinematic_tick(&p)) {
        return 0;
    }
    harm_off_begin();
    return 1;
}

void st_cinematic_harm_end(void) {
    harm_off_end();
}

int st_cinematic_harm_pause(void) {
    return harm_off_end();
}

void st_cinematic_harm_resume(int paused) {
    if (paused) {
        harm_off_begin();
    }
}

/* ---- the camera in the viewer, for the drawing only -------------------------------------------------- */

static struct {
    int on;
    VECTOR position;
    SVECTOR rotation;
    short bob_offset, eye_height_adjust;
    VECTOR camera_pos;
    SVECTOR camera_rot;
    MATRIX view_matrix, pitch_matrix, quarter[4];
    u8 no_plane_test;
    u16 visible[256];
    u16 n_visible;
    u8 block_flags[BLOCKS];
    u32 kind_bits[sizeof game_progress.creature_kind_bits / 4];
    struct {
        u32 dist_sq;
        s32 dist_xz;
        u8 draw_state, range_bits;
    } creature[CREATURE_ROOM];
    struct {
        u32 dist_sq;
        s32 dist_xz;
        u8 drawn, flags, draw_flags;
    } object[OBJECT_ROOM];
    struct {
        s32 dist_xz;
        u8 draw_flags;
    } item[GROUND_ITEM_ROOM];
    u16 creature_count, object_count, item_count;
} kept;

/* the blocks in the camera's range, nearest first */
static u16 near_ids[BLOCKS];
static int near_d[BLOCKS];
static int near_count;

static u16 *visible_ids(void) {
    return vis_lists.visible;
}

static void distances(const VECTOR *at, u32 *sq, s32 *xz) {
    int dx = at->vx - viewer.position.vx;
    int dy = at->vy - viewer.position.vy;
    int dz = at->vz - viewer.position.vz;

    /* (creatures_update's and objects_update's) */
    if (dx < -0x8000 || dx > 0x8000 || dy > 0x8000 || dy < -0x8000 || dz > 0x8000 || dz < -0x8000) {
        *sq = 0x40000000;
        *xz = 0x8000;
    } else {
        *sq = dx * dx + dy * dy + dz * dz;
        *xz = SquareRoot0(dx * dx + dz * dz);
    }
}

static void keep(void) {
    const u16 *vis = visible_ids();
    int i;

    kept.on = 1;
    kept.position = viewer.position;
    kept.rotation = viewer.rotation;
    kept.bob_offset = viewer.bob_offset;
    kept.eye_height_adjust = viewer.eye_height_adjust;
    kept.camera_pos = world_state.camera_pos;
    kept.camera_rot = world_state.camera_rot;
    kept.view_matrix = world_state.view_matrix;
    kept.pitch_matrix = world_state.pitch_matrix;
    for (i = 0; i < 4; i++) {
        kept.quarter[i] = world_state.view_quarter_turns[i];
    }
    kept.no_plane_test = world_state.no_plane_test;
    kept.n_visible = vis_lists.n_visible;
    for (i = 0; i < 256; i++) {
        kept.visible[i] = vis[i];
    }
    for (i = 0; i < BLOCKS; i++) {
        kept.block_flags[i] = vis_records[i].draw_flags;
    }
    memcpy(kept.kind_bits, game_progress.creature_kind_bits, sizeof kept.kind_bits);
    for (i = 0; i < CREATURE_ROOM; i++) {
        const Creature *e = &vis_table_a.entries[i];

        kept.creature[i].dist_sq = e->player_dist_sq;
        kept.creature[i].dist_xz = e->player_dist_xz;
        kept.creature[i].draw_state = e->draw_state;
        kept.creature[i].range_bits = e->status.bytes[2];
    }
    for (i = 0; i < GROUND_ITEM_ROOM; i++) {
        const GroundItem *g = &vis_table_c.entries[i];

        kept.item[i].dist_xz = g->player_dist_xz;
        kept.item[i].draw_flags = g->draw_flags;
    }
    for (i = 0; i < OBJECT_ROOM; i++) {
        const AreaObject *e = &vis_table_b.entries[i];

        kept.object[i].dist_sq = e->player_dist_sq;
        kept.object[i].dist_xz = e->player_dist_xz;
        kept.object[i].drawn = e->drawn;
        kept.object[i].flags = e->flags;
        kept.object[i].draw_flags = e->draw_flags;
    }
}

void st_cinematic_restore(void) {
    u16 *vis = visible_ids();
    int i;

    harm_off_end(); /* (a wait inside the tick's logic) */
    if (!kept.on) {
        return;
    }
    kept.on = 0;
    viewer.position = kept.position;
    viewer.rotation = kept.rotation;
    viewer.bob_offset = kept.bob_offset;
    viewer.eye_height_adjust = kept.eye_height_adjust;
    world_state.camera_pos = kept.camera_pos;
    world_state.camera_rot = kept.camera_rot;
    world_state.view_matrix = kept.view_matrix;
    world_state.pitch_matrix = kept.pitch_matrix;
    for (i = 0; i < 4; i++) {
        world_state.view_quarter_turns[i] = kept.quarter[i];
    }
    world_state.no_plane_test = kept.no_plane_test;
    vis_lists.n_visible = kept.n_visible;
    for (i = 0; i < 256; i++) {
        vis[i] = kept.visible[i];
    }
    for (i = 0; i < BLOCKS; i++) {
        vis_records[i].draw_flags = kept.block_flags[i];
    }
    memcpy(game_progress.creature_kind_bits, kept.kind_bits, sizeof kept.kind_bits);
    for (i = 0; i < CREATURE_ROOM; i++) {
        Creature *e = &vis_table_a.entries[i];

        e->player_dist_sq = kept.creature[i].dist_sq;
        e->player_dist_xz = kept.creature[i].dist_xz;
        e->draw_state = kept.creature[i].draw_state;
        e->status.bytes[2] = kept.creature[i].range_bits;
    }
    for (i = 0; i < GROUND_ITEM_ROOM; i++) {
        GroundItem *g = &vis_table_c.entries[i];

        g->player_dist_xz = kept.item[i].dist_xz;
        g->draw_flags = kept.item[i].draw_flags;
    }
    for (i = 0; i < OBJECT_ROOM; i++) {
        AreaObject *e = &vis_table_b.entries[i];

        e->player_dist_sq = kept.object[i].dist_sq;
        e->player_dist_xz = kept.object[i].dist_xz;
        e->drawn = kept.object[i].drawn;
        e->flags = kept.object[i].flags;
        e->draw_flags = kept.object[i].draw_flags;
    }
}

/* The area's blocks: every one some place in the area can see (the game's own table, vis_source_masks; the rest are
 * spares a script swaps in). Inside a wall or above a roof the camera stands in no block, so the game's table for the
 * place it stands has nothing to give. */
static int area_blocks(u16 *ids) {
    const u8 *model = world_state.area_geometry[0];
    u_long seen[16];
    int i, k, parts, n = 0;

    if (model == NULL) {
        return 0;
    }
    parts = *(const s32 *)(model + 8); /* (the model file's header: id, flags, parts) */
    for (k = 0; k < 16; k++) {
        seen[k] = 0;
    }
    for (i = 0; i < BLOCKS; i++) {
        if (vis_records[i].cell_x != 255) {
            for (k = 0; k < 16; k++) {
                seen[k] |= vis_source_masks[i].bits[k];
            }
        }
    }
    for (i = 0; i < BLOCKS; i++) {
        const MapBlock *b = &vis_records[i];

        if (b->cell_x != 255 && b->part < parts && (seen[i >> 5] >> (i & 31) & 1)) {
            ids[n++] = (u16)i;
        }
    }
    return n;
}

/* the blocks of `ids` the camera's range and view hold (vis_cull_by_range's tests), nearest first */
static void find_near(const u16 *ids, int n) {
    ScratchPad *sp = SCRATCHPAD;
    int far_d = (world_state.light->depth_cue_far / 2048 + 2) * (world_state.light->depth_cue_far / 2048 + 2);
    int pitch = ((viewer.rotation.vx + 2048) & 0xfff) - 2048;
    int steep = pitch > 600 || pitch < -600; /* (the two side planes close up looking down: the distance alone) */
    int i, k;

    vis_build_planes();
    near_count = 0;
    for (i = 0; i < n; i++) {
        const MapBlock *b = &vis_records[ids[i]];
        int d, all;

        sp->x = b->cell_x << 12;
        sp->y = (b->cell_y << 12) + ((b->y_offset - 128) << 7);
        sp->z = b->cell_z << 12;
        sp->no_plane_test = 1;
        all = vis_measure_position();
        sp->no_plane_test = 0;
        d = steep || all <= 16 ? all : vis_measure_position();
        if (all > far_d || (d == 256 && all != 256)) {
            continue;
        }
        for (k = near_count++; k > 0 && near_d[k - 1] > all; k--) {
            near_d[k] = near_d[k - 1];
            near_ids[k] = near_ids[k - 1];
        }
        near_d[k] = all;
        near_ids[k] = ids[i];
    }
}

int st_cinematic_view_begin(unsigned short *ids) {
    PortCinematicPlayer p;
    PortCinematicMotion m;
    VECTOR at;
    SVECTOR rot;
    u16 *vis = visible_ids();
    const u8 *model;
    int i, n, vertices = 0;

    if (!port_cinematic_flying() || kept.on || port_seam_ahead()) {
        return -1; /* (a seamless door's other area is seen through its doorway: port/render) */
    }
    player_now(&p);
    if (!port_cinematic_view(&p, &m)) {
        return -1;
    }
    /* the player's own list first, as the game would have left it */
    vis_build_planes();
    vis_cull_by_range();
    keep();

    viewer.position.vx = m.whole_eye[0];
    viewer.position.vy = m.whole_eye[1];
    viewer.position.vz = m.whole_eye[2];
    viewer.bob_offset = viewer.eye_height_adjust = 0;
    viewer.rotation.vx = m.whole_pitch & 0xfff;
    viewer.rotation.vy = m.whole_yaw & 0xfff;
    viewer.rotation.vz = 0;
    at = viewer.position;
    at.vy -= EYE_HEIGHT;
    rot = viewer.rotation;
    gfx_set_camera(&at, &rot);
    sound_set_listener(&at, &rot); /* (the next tick's sounds are heard from the camera; every tick sets it) */
    for (i = 0; i < CREATURE_ROOM; i++) {
        distances(&vis_table_a.entries[i].position, &vis_table_a.entries[i].player_dist_sq,
            &vis_table_a.entries[i].player_dist_xz);
    }
    for (i = 0; i < GROUND_ITEM_ROOM; i++) {
        u32 sq;

        distances(&vis_table_c.entries[i].position, &sq, &vis_table_c.entries[i].player_dist_xz);
        vis_table_c.entries[i].draw_flags &= 0x7f;
    }
    for (i = 0; i < OBJECT_ROOM; i++) {
        distances(&vis_table_b.entries[i].position, &vis_table_b.entries[i].player_dist_sq,
            &vis_table_b.entries[i].player_dist_xz);
    }

    n = area_blocks(ids);
    find_near(ids, n);
    /* the retail drawers get the nearest that fit their vertex buffer; the native renderer draws the others from the
     * record (port_hook_world_draw's extra blocks) */
    model = world_state.area_geometry[0];
    for (i = 0; i < near_count && i < DRAWN_MAX; i++) {
        vertices += MODEL_PARTS(model)[vis_records[near_ids[i]].part].n_vertices;
        if (vertices > VERTICES_MAX) {
            break;
        }
        vis[i] = near_ids[i];
    }
    vis_lists.n_visible = (u16)i;
    world_state.no_plane_test = 1; /* (chosen already) */
    render_rec_flight(&m);
    return n;
}

void st_cinematic_world_drawn(void) {
    u16 *vis = visible_ids();
    int i;

    if (!kept.on) {
        return;
    }
    for (i = 0; i < near_count && i < DRAWN_MAX; i++) {
        vis[i] = near_ids[i];
    }
    vis_lists.n_visible = (u16)i;
}
