/*
 * The automap's game side (port/include/port/automap.h, docs/AUTOMAP.md): what the map needs from the game's
 * memory, for the host's poll (port/automap/automap.c) at the vblank, on the host's stack.
 *
 * Read only: nothing here writes game memory, and its own globals (none that matter) are in st_sdk, outside the
 * images a save state holds.
 *
 * Ready means: ST.EXE runs, a main-loop frame ran in the last few vblanks (the area's frame hook: never while an
 * area loads, game/st_overlay.c), and no load is under way or asked for (area_state.loading, request_area). (The
 * overlay installed is not always the area's: the stairwell's areas 40 and 41 run area 0's.) Then vis_records and area_collision_buffer hold the area as it is played
 * (the records with the doors' part swaps, src/game/object/objects_update.c SWAP_RECORDS).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/area/area.h>
#include <game/core/data.h>
#include <game/menu/menu.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <game/item/item_ids.h>
#include <port/automap.h>
#include <port/host.h>
#include "render/st_render_fix.h"

extern int port_program_current;            /* game/st_overlay.c */
extern unsigned int port_frame_hook_vblank; /* game/st_overlay.c */

#define FRAME_VBLANKS 6 /* a main-loop frame (3 vblanks at 20 Hz) ran this recently */

static const unsigned char *map_records(void);

void st_automap_read(PortAutomapGame *out) {
    memset(out, 0, sizeof *out);
    out->area = -1;
    out->program = port_program_current;
    /* (area_draw_entry_fade, src/game/gfx/fade.c: from the load until its title card has faded out) */
    out->entering = area_state.loading != 0 || area_state.entry_fade_start != -1;
    if (port_program_current != 3 || port_frame_hook_vblank == 0 ||
        port_vblank_count - port_frame_hook_vblank > FRAME_VBLANKS + port_slow_tick_vblanks()) {
        return;
    }
    if (area_state.loading != 0 || (area_state.request_area != 0xff && area_state.request_area != area_state.area)) {
        return;
    }
    out->ready = 1;
    out->area = area_state.area;
    out->records = map_records();
    out->collision = (const unsigned char *)area_collision_buffer;
    out->collision_size = AREA_COLLISION_BYTES;
    out->position[0] = viewer.position.vx;
    out->position[1] = viewer.position.vy;
    out->position[2] = viewer.position.vz;
    out->heading = viewer.view_rot.vy;
    out->block = viewer.block;
}

/* ---- The markers' sources --------------------------------------------------------------------------------------- */

static int book_has(unsigned int kind) {
    return kind < 160 && (game_progress.creature_kind_bits[0][kind >> 5] & (1u << (kind & 31))) != 0;
}

/* a creature's drop as creature_roll_drops sees it: an item not collected yet (item_is_uncollected) */
static unsigned short drop_of(unsigned int id) {
    if (id == 0xffff || id >= (unsigned int)ITEM_LIMIT || (ITEM_IS_GEAR(id) && (vis_table_c.collected_bits[id / 32] & (1u << (id % 32))))) {
        return 0xffff;
    }
    return (unsigned short)id;
}

/* ---- The door models off the disc (st_automap_model_extent, st_automap_door_wall_share) ------------------------- */
static u8 share_world[AREA_WORLD_BYTES];
static int share_world_area = -1, share_world_size;
static u8 share_model[0x20000];

int st_automap_model_extent(int type, int out[6]) {
    int size;
    unsigned int at;

    if (type < 0 || type >= 249 || !st_fdat_ready()) {
        return -1;
    }
    size = st_mo_read_member(type * 3, share_model, sizeof share_model);
    if (size <= 16) {
        return -1;
    }
    at = share_model[8] | share_model[9] << 8 | share_model[10] << 16 | (unsigned int)share_model[11] << 24;
    return at < (unsigned int)size ? amap_model_extent(share_model + at, (unsigned int)size - at, out) : -1;
}

/* a door's model extent into the thing (amap_object_lid), kept per type: read off the disc once */
static void door_extent(PortAutomapThing *t) {
    static int ext[249][6];
    static signed char known[249]; /* 0 not read, 1 read, -1 none */

    if (t->kind > 1 || t->type < 0 || t->type >= 249) {
        return;
    }
    if (known[t->type] == 0 && st_fdat_ready()) {
        known[t->type] = st_automap_model_extent(t->type, ext[t->type]) == 0 ? 1 : -1;
    }
    if (known[t->type] == 1) {
        t->has_extent = 1;
        memcpy(t->extent, ext[t->type], sizeof t->extent);
    }
}

/* whether the story flag a key slot's scene sets is set (amap_key_slot_flag): its item is in */
static int slot_flag_set(int word, int bit) {
    unsigned int w = word == 0 ? game_progress.event_flags.word : game_progress.event_flags2.word;

    return (w >> bit) & 1;
}

static int is_slot(int area, int source, int index) {
    int word, bit;

    return amap_key_slot_flag(area, source, index, &word, &bit) >= 0;
}

/* a key slot's fields of a thing (amap_key_slot_flag): done from the story flag when `live` */
static void slot_fields(PortAutomapThing *t, int area, int live) {
    int word = 0, bit = 0, s = amap_key_slot_flag(area, t->source, t->index, &word, &bit);

    if (s >= 0) {
        t->slot = s + 1;
        t->slot_done = live ? slot_flag_set(word, bit) : 0;
        t->absent = 0;
    }
}

int st_automap_read_things(PortAutomapThing *out, int max) {
    int i, n = 0, area = area_state.area;

    /* table B: the objects (objects_load: an entry per record of the area file; type 0xffff removed) */
    for (i = 0; i < OBJECT_ROOM && n < max; i++) {
        const AreaObject *e = &vis_table_b.entries[i];
        PortAutomapThing *t;
        int kind;

        /* the kind of its type record, as player_examine reads it: objects_load leaves the entry's own kind at
         * NONE for the kinds it hands to the area's load_object hook (a healing point, 226, among them) */
        if (e->type == 0xffff || e->type >= 332) {
            continue;
        }
        kind = vis_table_b.types[e->type].kind;
        if (!amap_object_marked(kind, e->params.door.mode) &&
            !is_slot(area, PORT_AUTOMAP_THING_OBJECT, i)) {
            continue; /* (a key slot is marked whatever its kind: none, a model in the wall) */
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_OBJECT;
        t->index = (unsigned short)i;
        t->kind = (unsigned short)kind;
        /* taken out by the area's script for now (its entry's kind NONE: objects_load sets it for every marked kind
         * but the healing point, which it hands to the area's hook) */
        t->absent = e->kind == OBJECT_KIND_NONE && kind != OBJECT_KIND_HEALING;
        t->link = kind == OBJECT_KIND_GROUP_GATE ? e->params.b[3] : kind == OBJECT_KIND_ITEM_GATE ? e->params.b[4] : -1;
        t->x = e->position.vx;
        t->y = e->position.vy;
        t->z = e->position.vz;
        t->yaw = e->rotation.vy & 0xfff;
        t->state = e->state;
        t->lock = kind == OBJECT_KIND_WARP || kind == OBJECT_KIND_WALK_IN_WARP ? e->params.b[0]
                  : kind == OBJECT_KIND_SEQUENCE                              ? e->params.b[5]
                                                                              : e->params.door.lock;
        /* a passage (objects_update): with params.b[0..2] set it is started with the event button */
        t->arg = kind == OBJECT_KIND_SEQUENCE && (e->params.words[0] & 0xffffff) != 0xffffff;
        if (kind <= OBJECT_KIND_GROUP_GATE) {
            t->mode = e->params.door.mode;
        }
        t->type = e->type;
        t->radius = vis_table_b.types[e->type].radius;
        t->no_use = vis_table_b.types[e->type].use_radius == 0;
        t->use_radius = vis_table_b.types[e->type].use_radius;
        t->type_flags = vis_table_b.types[e->type].flags;
        if (kind <= OBJECT_KIND_GROUP_GATE) {
            t->swing = e->params.door.swing_step;
        }
        door_extent(t);
        t->wall_share = kind <= OBJECT_KIND_MODEL_DOOR ? st_automap_door_wall_share(area, i) : -1;
        slot_fields(t, area, 1);
    }
    /* table C: the ground items (0-31 the area's, 32-63 drops, then the mods'); NONE and PICKED_UP are not on the ground */
    for (i = 0; i < GROUND_ITEM_ROOM && n < max; i++) {
        const GroundItem *g = &vis_table_c.entries[i];
        PortAutomapThing *t;

        if (g->state == GROUND_ITEM_NONE || g->state == GROUND_ITEM_PICKED_UP) {
            continue;
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_ITEM;
        t->index = (unsigned short)i;
        t->link = -1;
        t->kind = g->item;
        t->x = g->position.vx;
        t->y = g->position.vy;
        t->z = g->position.vz;
        t->yaw = g->rotation.vy & 0xfff;
        t->state = g->state;
        t->no_pickup = g->item < ITEM_LIMIT && vis_table_c.types[g->item].pickup_radius == 0;
    }
    /* table A: the creatures (0xff in spawn_chance: a free entry; GONE: killed for good) */
    for (i = 0; i < CREATURE_ROOM && n < max; i++) {
        const Creature *c = &vis_table_a.entries[i];
        const CreatureType *type;
        PortAutomapThing *t;

        if (c->spawn_chance == 0xff || c->state == CREATURE_STATE_GONE || c->type >= CREATURE_TYPE_ROOM) {
            continue;
        }
        type = &vis_table_a.types[c->type];
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_CREATURE;
        t->index = (unsigned short)i;
        t->kind = type->kind;
        t->x = c->position.vx;
        t->y = c->position.vy;
        t->z = c->position.vz;
        t->yaw = c->rotation.vy & 0xfff;
        t->state = c->state;
        t->flags = c->flags;
        t->hp = c->hp;
        t->max_hp = type->max_hp;
        t->known = book_has(type->kind);
        t->link = -1;
        t->drops[0] = drop_of(c->drop_item0);
        t->drops[1] = drop_of(c->drop_item1);
        t->drops[2] = drop_of(c->drop_item2);
        t->drop_chances[0] = c->drop_chance0;
        t->drop_chances[1] = c->drop_chance1;
        t->drop_chances[2] = c->drop_chance2;
        slot_fields(t, area, 1);
        if (c->state == CREATURE_STATE_WAITING) {
            /* not spawned: where it appears (creature_return_home: its home record's cell and its offset in it) */
            t->absent = 1;
            if (c->home_block < 512) {
                const MapBlock *r = &vis_records[c->home_block];

                t->x = (r->cell_x << 12) + c->home_offset_x;
                t->y = (r->cell_y << 12) + c->home_offset_y;
                t->z = (r->cell_z << 12) + c->home_offset_z;
            }
        }
    }
    return n;
}

/* An area's objects off the disc (FDAT.T member area * 10 + 3, as game/st_teleport.c reads it: a chain of
 * [u32 size][data] chunks; the third holds the area's own object types from 300 on, the fourth the 240 object
 * records of 24 bytes). As each would be when the area is loaded with nothing opened yet. */
static unsigned int le32(const u8 *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

/* the object records (240 x 24 bytes) and the area's own object types (from 300 on) of member area * 10 + 3 read
 * into buf; then the ground item records (32 x 24) when items is not NULL. 0, or -1 */
static int disc_objects(int area, u8 *buf, int max, const u8 **records, const u8 **types, const u8 **items) {
    int size = st_fdat_read_member(area * 10 + 3, buf, max);
    unsigned int at = 0;
    int chunk;

    if (size < 0) {
        return -1;
    }
    for (chunk = 0; chunk < 3; chunk++) {
        if (at + 4 > (unsigned int)size) {
            return -1;
        }
        if (chunk == 2) {
            *types = buf + at + 4;
        }
        at += le32(buf + at) + 4;
    }
    if (at + 4 > (unsigned int)size || le32(buf + at) > (unsigned int)size - at - 4 || le32(buf + at) < 240 * 24) {
        return -1;
    }
    *records = buf + at + 4;
    if (items != NULL) {
        at += le32(buf + at) + 4;
        if (at + 4 > (unsigned int)size || le32(buf + at) > (unsigned int)size - at - 4 || le32(buf + at) < 32 * 24) {
            return -1;
        }
        *items = buf + at + 4;
    }
    return port_objects_in_file(*records);
}

/* an object record's kind (its type record's: the common types, then the area's own from 300) */
static int record_kind(const u8 *rec, const u8 *types) {
    unsigned int type = rec[4] | rec[5] << 8;

    return type == 0xffff ? -1 : type < 300 ? vis_table_b.types[type].kind : type < 332 ? types[(type - 300) * 24] : -1;
}

static u8 disc_buf[256 * 1024];

int st_automap_disc_things(int area, PortAutomapThing *out, int max) {
    const u8 *types = NULL, *rec;
    int r, count, n = 0;

    count = disc_objects(area, disc_buf, sizeof disc_buf, &rec, &types, NULL);
    if (count < 0) {
        return -1;
    }
    for (r = 0; r < count && n < max; r++, rec += 24) {
        int kind = record_kind(rec, types);
        PortAutomapThing *t;

        /* (the record's params start at 16: params.door.mode is rec[17]) */
        if (!amap_object_marked(kind, rec[17]) && !(kind >= 0 && is_slot(area, PORT_AUTOMAP_THING_OBJECT, r))) {
            continue;
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_OBJECT;
        t->index = (unsigned short)r;
        t->kind = (unsigned short)kind;
        t->type = rec[4] | rec[5] << 8;
        t->radius = t->type < 300 ? vis_table_b.types[t->type].radius
                    : t->type < 332 ? (types[(t->type - 300) * 24 + 4] | types[(t->type - 300) * 24 + 5] << 8) : 0;
        /* (AreaObjectType.use_radius, at 6 of the record: object_find_usable's reach) */
        t->no_use = t->type < 300   ? vis_table_b.types[t->type].use_radius == 0
                    : t->type < 332 ? (types[(t->type - 300) * 24 + 6] | types[(t->type - 300) * 24 + 7]) == 0
                                    : 0;
        t->use_radius = t->type < 300   ? vis_table_b.types[t->type].use_radius
                        : t->type < 332 ? (types[(t->type - 300) * 24 + 6] | types[(t->type - 300) * 24 + 7] << 8)
                                        : 0;
        t->type_flags = t->type < 300 ? vis_table_b.types[t->type].flags
                        : t->type < 332 ? types[(t->type - 300) * 24 + 3] : 0;
        if (kind >= 0 && kind <= OBJECT_KIND_GROUP_GATE) {
            t->swing = rec[16];
        }
        door_extent(t);
        t->wall_share = kind >= 0 && kind <= OBJECT_KIND_MODEL_DOOR ? st_automap_door_wall_share(area, r) : -1;
        t->x = rec[0] * 4096 + (s16)(rec[8] | rec[9] << 8);
        t->y = rec[1] * 4096 + (s16)(rec[10] | rec[11] << 8);
        t->z = rec[2] * 4096 + (s16)(rec[12] | rec[13] << 8);
        t->yaw = (rec[6] | rec[7] << 8) & 0xfff;
        /* (the record's params start at 16: a group gate's group is params.b[3], an item gate's item params.b[4]) */
        t->link = kind == OBJECT_KIND_GROUP_GATE ? rec[19] : kind == OBJECT_KIND_ITEM_GATE ? rec[20] : -1;
        t->lock = kind == OBJECT_KIND_WARP || kind == OBJECT_KIND_WALK_IN_WARP ? rec[16]
                  : kind == OBJECT_KIND_SEQUENCE                              ? rec[21]
                                                                              : rec[23];
        if (kind >= 0 && kind <= OBJECT_KIND_GROUP_GATE) {
            t->mode = rec[17];
        }
        if (kind == OBJECT_KIND_SEQUENCE) {
            /* (objects_load moves a passage's point to its cell's corner) */
            t->x += 2048;
            t->z += 2048;
            t->arg = (rec[16] & rec[17] & rec[18]) != 0xff;
        }
        slot_fields(t, area, 0);
    }
    /* table A's doors (entries 56-63: the leaves of the doors a passage of the event button swings open), from the
     * creatures chunk (the second: CreatureFileEntry, 24 bytes) at their home block (creature_return_home); and the
     * key slots of table A */
    {
        static u8 blocks[0x10000]; /* member area * 10 + 1: vis_records first (512 x 12) */
        const u8 *c = disc_buf + le32(disc_buf) + 4 + 4;
        int i, size = st_fdat_read_member(area * 10 + 1, blocks, sizeof blocks);

        for (i = 0; i < 64 && n < max && size >= 512 * 12; i++) {
            const u8 *e = c + i * 24;
            unsigned int home = e[2] | e[3] << 8;
            PortAutomapThing *t;

            /* (and a creature that is a key slot: area 27's #48) */
            if (e[0] == 0xff || home >= 512 || (i < 56 && !is_slot(area, PORT_AUTOMAP_THING_CREATURE, i))) {
                continue;
            }
            t = &out[n++];
            memset(t, 0, sizeof *t);
            t->source = PORT_AUTOMAP_THING_CREATURE;
            t->index = (unsigned short)i;
            t->kind = 0xffff;
            t->link = -1;
            t->x = (blocks[home * 12 + 8] << 12) + (s16)(e[18] | e[19] << 8);
            t->y = (blocks[home * 12 + 9] << 12) + (s16)(e[20] | e[21] << 8);
            t->z = (blocks[home * 12 + 10] << 12) + (s16)(e[22] | e[23] << 8);
            t->yaw = (e[16] | e[17] << 8) & 0xfff;
            t->state = CREATURE_STATE_WAITING;
            t->absent = 1;
            slot_fields(t, area, 0);
        }
    }
    return n;
}

/* (the dump's census) the objects of an area off the disc the map does not mark: every record with a type but
 * NONE, its kind and params.door.mode in kind and mode, its type in arg */
int st_automap_disc_unmarked(int area, PortAutomapThing *out, int max) {
    const u8 *types = NULL, *rec;
    int r, count, n = 0;

    count = disc_objects(area, disc_buf, sizeof disc_buf, &rec, &types, NULL);
    if (count < 0) {
        return -1;
    }
    for (r = 0; r < count && n < max; r++, rec += 24) {
        int kind = record_kind(rec, types);
        PortAutomapThing *t;

        if (kind < 0 || kind == OBJECT_KIND_NONE || amap_object_marked(kind, rec[17]) ||
            is_slot(area, PORT_AUTOMAP_THING_OBJECT, r)) {
            continue;
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_OBJECT;
        t->index = (unsigned short)r;
        t->kind = (unsigned short)kind;
        t->mode = rec[17];
        t->arg = rec[4] | rec[5] << 8;
        t->x = rec[0] * 4096 + (s16)(rec[8] | rec[9] << 8);
        t->y = rec[1] * 4096 + (s16)(rec[10] | rec[11] << 8);
        t->z = rec[2] * 4096 + (s16)(rec[12] | rec[13] << 8);
    }
    return n;
}

/* ---- Another area, as the player would find it on entering it (the map browser, M5) ------------------------------ */

static int bit_of(const u32 *bits, int i) {
    return (bits[i / 32] >> (i % 32)) & 1;
}

/* whether object `i` was left so: one of the disc's by its bit, one of the mods' by its state (PORT_THING_GONE...) */
static int object_was(const u32 *bits, int state, int area, int i) {
    return i < PORT_OBJECTS_DISC ? bit_of(bits, i) : (port_thing_state(PORT_THING_OBJECT, area, i) & state) != 0;
}

int st_automap_area_state(int area, PortAutomapAreaState *out) {
    int i;

    memset(out, 0, sizeof *out);
    if (port_program_current != 3 || area < 0 || area >= AREA_ROOM) {
        return -1;
    }
    out->visited = game_progress.areas_visited[area] & 1;
    out->kills = game_progress.area_kills[area];
    for (i = 0; i < 8; i++) {
        out->removed[i] = game_progress.objects_removed[area][i];
        out->unlocked[i] = game_progress.objects_unlocked[area][i];
        out->finished[i] = game_progress.objects_finished[area][i];
    }
    out->items_gone = game_progress.ground_items_gone[area][0];
    return 0;
}

/* swaps the parts of n records from a with those from b (SWAP_RECORDS, objects_update.c) */
static void swap_parts(unsigned char *records, unsigned int a, unsigned int b, unsigned int n) {
    if (a + n > 512 || b + n > 512) {
        return;
    }
    while (n--) {
        u8 t = records[(b + n) * 12];

        records[(b + n) * 12] = records[(a + n) * 12];
        records[(a + n) * 12] = t;
    }
}

int st_automap_disc_records(int area, unsigned char *buf, int max) {
    PortAutomapAreaState st;
    const u8 *types = NULL, *rec;
    int size, count, r;

    size = st_fdat_read_member(area * 10 + 1, buf, max);
    if (size < 512 * 12 || st_automap_area_state(area, &st) != 0) {
        return -1;
    }
    count = disc_objects(area, disc_buf, sizeof disc_buf, &rec, &types, NULL);
    if (count < 0) {
        return -1;
    }
    for (r = 0; r < count; r++, rec += 24) {
        int kind = record_kind(rec, types);
        unsigned int a = rec[18] | rec[19] << 8, b = rec[20] | rec[21] << 8, n = rec[22];

        if (kind != OBJECT_KIND_DOOR && kind != OBJECT_KIND_MODEL_DOOR) {
            continue;
        }
        swap_parts(buf, a, b, n); /* objects_load: every door, as the area is loaded */
        if (!object_was(st.removed, PORT_THING_GONE, area, r) && object_was(st.finished, PORT_THING_FINISHED, area, r)) {
            swap_parts(buf, a, b, n); /* area_restore_snapshot: a door the player left open */
        }
    }
    return size;
}

/* ---- The doors' runs as they stand open or shut (st_automap_door_records, docs/AUTOMAP.md "Doors keep the map's
 * shape") -------------------------------------------------------------------------------------------------------
 * The disc's records hold every door open: objects_load swaps every door's run (SWAP_RECORDS) as the area is loaded,
 * shutting it, and opening swaps it back. So a run whose parts are the disc's stands open, and one holding its other
 * run's disc parts stands shut. Kept per area: the doors' runs and the disc's parts of both. */
#define DOOR_RUNS PORT_OBJECTS_ROOM
static struct {
    int area;      /* -1: none read */
    int count;
    struct {
        unsigned short a, b;
        unsigned char n;
    } run[DOOR_RUNS];
    u8 parts[512]; /* the disc's part of each record */
} door_runs = { -1 };

static int door_runs_of(int area) {
    static u8 objects[256 * 1024], blocks[0x10000];
    const u8 *types = NULL, *rec;
    int r, i, count;

    if (door_runs.area == area) {
        return 0;
    }
    door_runs.area = -1;
    door_runs.count = 0;
    count = disc_objects(area, objects, sizeof objects, &rec, &types, NULL);
    if (count < 0 || st_fdat_read_member(area * 10 + 1, blocks, sizeof blocks) < 512 * 12) {
        return -1;
    }
    for (i = 0; i < 512; i++) {
        door_runs.parts[i] = blocks[i * 12];
    }
    for (r = 0; r < count; r++, rec += 24) {
        int kind = record_kind(rec, types);
        unsigned int a = rec[18] | rec[19] << 8, b = rec[20] | rec[21] << 8, n = rec[22];

        if ((kind != OBJECT_KIND_DOOR && kind != OBJECT_KIND_MODEL_DOOR) || n == 0 || a + n > 512 || b + n > 512) {
            continue;
        }
        door_runs.run[door_runs.count].a = (unsigned short)a;
        door_runs.run[door_runs.count].b = (unsigned short)b;
        door_runs.run[door_runs.count].n = (unsigned char)n;
        door_runs.count++;
    }
    door_runs.area = area;
    return 0;
}

/* vis_records as the map reads them. A geometry fix gives a block its own collision in a part slot of its own
 * (st_render_fix_floors); in a door's run that slot is neither of the disc's parts, and the door would be taken for
 * neither open nor shut. There the fix's part is given instead. The other blocks keep their slot: the map's floors are
 * then those the player walks on */
static const unsigned char *map_records(void) {
    static unsigned char records[512 * 12];
    static u8 in_door[512];
    static int in_door_area = -1;
    int i, k, d, area = area_state.area;

    for (i = 0; i < 512 && st_render_fix_part(vis_records[i].part) == vis_records[i].part; i++) {
    }
    if (i == 512 || !st_fdat_ready()) {
        return (const unsigned char *)vis_records;
    }
    if (in_door_area != area) {
        memset(in_door, 0, sizeof in_door);
        in_door_area = area;
        if (door_runs_of(area) == 0) {
            for (d = 0; d < door_runs.count; d++) {
                for (k = 0; k < door_runs.run[d].n; k++) {
                    in_door[door_runs.run[d].a + k] = in_door[door_runs.run[d].b + k] = 1;
                }
            }
        }
    }
    memcpy(records, vis_records, sizeof records);
    for (i = 0; i < 512; i++) {
        if (in_door[i]) {
            records[i * 12] = (unsigned char)st_render_fix_part(records[i * 12]);
        }
    }
    return records;
}

int st_automap_door_records(int area, const unsigned char *now, unsigned char *out, int open,
    const unsigned char *except) {
    int d;

    memcpy(out, now, 512 * 12);
    if (area < 0 || area >= AREA_ROOM || !st_fdat_ready() || door_runs_of(area) != 0) {
        return -1;
    }
    for (d = 0; d < door_runs.count; d++) {
        unsigned int a = door_runs.run[d].a, b = door_runs.run[d].b, n = door_runs.run[d].n, k;
        int as_disc = 1, swapped = 1;

        for (k = 0; k < n; k++) {
            as_disc &= out[(a + k) * 12] == door_runs.parts[a + k] && out[(b + k) * 12] == door_runs.parts[b + k];
            swapped &= out[(a + k) * 12] == door_runs.parts[b + k] && out[(b + k) * 12] == door_runs.parts[a + k];
        }
        if (as_disc == swapped || (except != NULL && except[a])) {
            continue; /* (the same parts both ways, or neither, or left as it is) */
        }
        if (open ? swapped : as_disc) {
            swap_parts(out, a, b, n);
        }
    }
    return 0;
}

int st_automap_door_run_of(int area, int block) {
    int d;

    if (area < 0 || area >= AREA_ROOM || block < 0 || block >= 512 || !st_fdat_ready() || door_runs_of(area) != 0) {
        return -1;
    }
    for (d = 0; d < door_runs.count; d++) {
        int a = door_runs.run[d].a, b = door_runs.run[d].b, n = door_runs.run[d].n;

        if ((block >= a && block < a + n) || (block >= b && block < b + n)) {
            return a;
        }
    }
    return -1;
}

/* ---- A door in the walls' own look (st_automap_door_wall_share, docs/AUTOMAP.md "Secret doors") ----------------
 * The share of door object `index`'s model faces whose texture the area's walls wear: the world model's parts
 * (FDAT.T member area * 10 + 4) of every map block but the doors' swap runs (params.door block_a, block_b, n_blocks:
 * the record's bytes 18-22). Those runs hold the doorways, shut and open, and a kind 1 door's shut look is its run's
 * part (objects_update skips its model while it is shut), so they would match any door's model to itself. Off the
 * disc, kept per area and entry. */
static short wall_share_of[AREA_ROOM][PORT_OBJECTS_ROOM]; /* per mille + 1; 0 not known yet, -1 none */

int st_automap_door_wall_share(int area, int index) {
    static u8 blocks[0x10000];
    static u8 objects[256 * 1024]; /* (its own: st_automap_disc_things walks disc_buf while it asks) */
    const u8 *types = NULL, *rec, *all;
    short *s;

    if (area < 0 || area >= AREA_ROOM || index < 0 || index >= PORT_OBJECTS_ROOM || !st_fdat_ready()) {
        return -1;
    }
    s = &wall_share_of[area][index];
    if (*s == 0) {
        int share = -1, size, count, r, kind;
        unsigned int type;
        u8 parts[256], in_run[512];

        *s = -1;
        count = disc_objects(area, objects, sizeof objects, &all, &types, NULL);
        if (count <= index) {
            return -1;
        }
        rec = all + index * 24;
        kind = record_kind(rec, types);
        type = rec[4] | rec[5] << 8;
        if ((kind != OBJECT_KIND_DOOR && kind != OBJECT_KIND_MODEL_DOOR) || type >= 249) {
            return -1;
        }
        memset(in_run, 0, sizeof in_run);
        for (r = 0; r < count; r++) {
            const u8 *d = all + r * 24;
            int k = record_kind(d, types);
            unsigned int a = d[18] | d[19] << 8, b = d[20] | d[21] << 8, n = d[22], j;

            if (k != OBJECT_KIND_DOOR && k != OBJECT_KIND_MODEL_DOOR) {
                continue;
            }
            for (j = 0; j < n; j++) {
                if (a + j < 512) {
                    in_run[a + j] = 1;
                }
                if (b + j < 512) {
                    in_run[b + j] = 1;
                }
            }
        }
        size = st_fdat_read_member(area * 10 + 1, blocks, sizeof blocks);
        if (size < 512 * 12) {
            return -1;
        }
        memset(parts, 0, sizeof parts);
        for (r = 0; r < 512; r++) {
            if (blocks[r * 12 + 8] != 255 && !in_run[r]) {
                parts[blocks[r * 12]] = 1;
            }
        }
        if (share_world_area != area) {
            share_world_size = st_fdat_read_member(area * 10 + 4, share_world, sizeof share_world);
            share_world_area = area;
        }
        size = st_mo_read_member((int)type * 3, share_model, sizeof share_model);
        if (share_world_size > 0 && size > 16) {
            unsigned int at = share_model[8] | share_model[9] << 8 | share_model[10] << 16 |
                              (unsigned int)share_model[11] << 24; /* (StAnimFile.model) */

            if (at < (unsigned int)size) {
                share = amap_model_texture_share(share_model + at, (unsigned int)size - at, share_world,
                    (unsigned int)share_world_size, parts);
            }
        }
        *s = (short)(share < 0 ? -1 : share + 1);
    }
    return *s < 0 ? -1 : *s - 1;
}

int st_automap_browse_things(int area, PortAutomapThing *out, int max) {
    PortAutomapAreaState st;
    const u8 *types = NULL, *rec, *items = NULL;
    int n, k, r, count, kept = 0;

    if (st_automap_area_state(area, &st) != 0) {
        return -1;
    }
    n = st_automap_disc_things(area, out, max);
    if (n < 0) {
        return -1;
    }
    /* area_restore_snapshot: removed objects go, unlocked doors and gates are unlocked, finished ones stand open */
    for (k = 0; k < n; k++) {
        PortAutomapThing t = out[k];
        int door = t.kind == OBJECT_KIND_DOOR || t.kind == OBJECT_KIND_MODEL_DOOR || t.kind == OBJECT_KIND_GATE ||
                   t.kind == OBJECT_KIND_ITEM_GATE || t.kind == OBJECT_KIND_GROUP_GATE;

        if (t.source == PORT_AUTOMAP_THING_OBJECT && object_was(st.removed, PORT_THING_GONE, area, t.index)) {
            continue;
        }
        if (door && object_was(st.unlocked, PORT_THING_UNLOCKED, area, t.index)) {
            t.lock = 255;
        }
        if (door && object_was(st.finished, PORT_THING_FINISHED, area, t.index)) {
            t.state = 255;
        }
        slot_fields(&t, area, 1); /* (a key slot: its item in or not, by the story flag) */
        out[kept++] = t;
    }
    /* the ground items (ground_items_load): the area's 32, resting unless an item the player has already picked up
     * (the last four always), and the mods' (from 64), then the ones gone when he left (area_restore_snapshot). Drops (32-63) are left out */
    if (disc_objects(area, disc_buf, sizeof disc_buf, &rec, &types, &items) < 0) {
        return kept;
    }
    count = (int)(le32(items - 4) / 24);
    for (r = 0; r < count && r < GROUND_ITEM_ROOM && kept < max; r++, items += 24) {
        unsigned int id = items[0] | items[1] << 8;
        PortAutomapThing *t;

        if (id == 0xffff || id >= (unsigned int)ITEM_LIMIT || (r < 32 && bit_of(&st.items_gone, r)) ||
            port_thing_state(PORT_THING_ITEM, area, r) != 0) {
            continue;
        }
        if (r < 28 && ITEM_IS_GEAR(id) && (vis_table_c.collected_bits[id / 32] & (1u << (id % 32)))) {
            continue;
        }
        t = &out[kept++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_ITEM;
        t->index = (unsigned short)r;
        t->link = -1;
        t->kind = (unsigned short)id;
        t->x = (items[4] << 12) + (s16)(items[8] | items[9] << 8);
        t->y = (items[5] << 12) + (s16)(items[10] | items[11] << 8);
        t->z = (items[6] << 12) + (s16)(items[12] | items[13] << 8);
        t->yaw = (items[16] | items[17] << 8) & 0xfff;
        t->state = GROUND_ITEM_RESTING;
        t->no_pickup = vis_table_c.types[id].pickup_radius == 0;
    }
    return kept;
}
