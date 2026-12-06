/*
 * The teleport's arrival points (port/include/port/quicksave.h, docs/SAVE_STATES.md).
 *
 * Shadow Tower has no table of arrival points: an area is entered by a warp object of another
 * area (a door or a passage: kinds 237, entered with the event button, and 239, entered by walking
 * in) whose parameters name the target (objects_update, src/game/object/objects_update.c):
 * params.b[0] the area, b[1..3] the cell less 64, b[4..6] signed offsets in 128ths of a cell, b[7]
 * the heading in 1024ths of a turn, and the player's eye 1600 above the point. The lifts and
 * seamless passages (kind 224, a shift of the world) have no target point.
 *
 * So the arrival points of area A are the targets of every area's warp objects whose b[0] is A,
 * read here from each area's FDAT.T member area * 10 + 3, the records area_load_update reads
 * (src/game/area/area_load.c: a chain of [u32 size][data] chunks: creature types, creatures, the
 * area's object types from 300 on (32 records of 24 bytes), the 240 object records of 24 bytes,
 * ...). An object's kind is its type record's byte 0: types below 300 are the common ones already
 * in vis_table_b.types, the others the area's chunk. Area 0 also has the new game's start
 * (player_reset_new_game). An area no warp leads to gets its own objects' positions instead (save
 * points, healing points and exits first), the player's eye 1600 above each.
 *
 * Read once, on first use, while ST.EXE runs (cd_state.archives is filled by
 * game_load_common_data). Nothing here is game state: it is not in a save state.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/cd/cd.h>
#include <game/cd/archives.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <port/automap.h>
#include <port/host.h>
#include <port/overlays.h>
#include <port/quicksave.h>
#include <port/savestate.h>


#define AREAS 48
#define MAX_PLACES 24
#define OBJECT_RECORDS 240
#define RECORD_BYTES 24
#define AREA_TYPES_FIRST 300
#define AREA_TYPES 32
#define MAX_MEMBER (256 * 1024)
#define FALLBACK_PLACES 6
#define STEP_AWAY 768 /* a fallback place: this far from its object */

static PortTeleportPlace places[AREAS][MAX_PLACES];
static int place_count[AREAS];
static int scanned;

/* the places are read once from ST.EXE's archive table, then known everywhere (the front end too) */
int st_teleport_ready(void) {
    return scanned || st_fdat_ready();
}

static unsigned int le32(const u8 *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

static void add_place(int area, const PortTeleportPlace *p) {
    int i;

    if (area < 0 || area >= AREAS || place_count[area] == MAX_PLACES) {
        return;
    }
    for (i = 0; i < place_count[area]; i++) {
        const PortTeleportPlace *q = &places[area][i];

        if (q->x == p->x && q->y == p->y && q->z == p->z && q->dx == p->dx && q->dy == p->dy && q->dz == p->dz) {
            return;
        }
    }
    places[area][place_count[area]++] = *p;
}

/* the object records of `area`'s member, and its own types' kinds */
static const u8 *area_objects(int area, u8 *buf, const u8 **types) {
    int size = st_fdat_read_member(area * 10 + 3, buf, MAX_MEMBER);
    unsigned int at = 0;
    int chunk;

    if (size < 0) {
        return NULL;
    }
    for (chunk = 0; chunk < 3; chunk++) {
        if (at + 4 > (unsigned int)size) {
            return NULL;
        }
        if (chunk == 2) {
            *types = buf + at + 4;
        }
        at += le32(buf + at) + 4;
    }
    if (at + 4 + OBJECT_RECORDS * RECORD_BYTES > (unsigned int)size) {
        return NULL;
    }
    return buf + at + 4;
}

static int kind_of(unsigned int type, const u8 *types) {
    if (type < AREA_TYPES_FIRST) {
        return vis_table_b.types[type].kind;
    }
    if (type < AREA_TYPES_FIRST + AREA_TYPES) {
        return types[(type - AREA_TYPES_FIRST) * RECORD_BYTES];
    }
    return -1;
}

/* a map block of `records` (member area * 10 + 1, vis_records: cell x, y, z at 8-10, x 255 unused) in cell (x, z)
 * within a cell of height y */
static int has_block(const u8 *records, int records_size, int x, int y, int z) {
    int r;

    for (r = 0; r < 512 && (r + 1) * 12 <= records_size; r++) {
        const u8 *b = records + r * 12;

        if (b[8] != 255 && b[8] == x && b[10] == z && b[9] - y <= 1 && y - b[9] <= 1) {
            return 1;
        }
    }
    return 0;
}

/* the cell a block-relative offset falls in (a block's origin is its centre, -2048 .. 2048 around it) */
static int offset_cell(int cell, int offset) {
    return cell + (offset + 2048 + 4096 * 8) / 4096 - 8;
}

static void scan(void) {
    static u8 buf[MAX_MEMBER];
    static u8 records[MAX_MEMBER];
    int i, r;

    scanned = 1;
    /* area 0: the new game's start (player_reset_new_game: cell 61, 64, 63, dy 1472, heading 3072) */
    {
        PortTeleportPlace start = { 0, 61, 64, 63, 0, 1472, 0, 3072, -1 };

        add_place(0, &start);
    }
    for (i = 0; i < port_overlay_count; i++) {
        int area = port_overlays[i].area;
        const u8 *types = NULL;
        const u8 *rec = area_objects(area, buf, &types);

        if (rec == NULL || types == NULL) {
            port_log("[teleport] cannot read area %d's records\n", area);
            continue;
        }
        for (r = 0; r < OBJECT_RECORDS; r++, rec += RECORD_BYTES) {
            unsigned int type = rec[4] | rec[5] << 8;
            int kind;
            PortTeleportPlace p;

            if (type == 0xffff) {
                continue;
            }
            kind = kind_of(type, types);
            if (kind != OBJECT_KIND_WARP && kind != OBJECT_KIND_WALK_IN_WARP) {
                continue;
            }
            p.area = rec[16];
            p.x = (u8)(rec[17] + 64);
            p.y = (u8)(rec[18] + 64);
            p.z = (u8)(rec[19] + 64);
            p.dx = (short)((s8)rec[20] << 7);
            p.dy = (short)(((s8)rec[21] << 7) - 1600);
            p.dz = (short)((s8)rec[22] << 7);
            p.yaw = (unsigned short)(rec[23] << 10);
            p.from_area = area;
            add_place(p.area, &p);
        }
    }
    /* an area no warp leads to (entered by a lift, a seamless passage or a script): by its own
     * objects, the eye 1600 above each: its save points and healing points, else its exits, else any */
    for (i = 0; i < port_overlay_count; i++) {
        int area = port_overlays[i].area;
        int pass;

        int records_size = place_count[area] == 0 ? st_fdat_read_member(area * 10 + 1, records, MAX_MEMBER) : 0;

        for (pass = 0; pass < 3 && place_count[area] == 0; pass++) {
            const u8 *types = NULL;
            const u8 *rec = area_objects(area, buf, &types);

            if (rec == NULL || types == NULL) {
                break;
            }
            for (r = 0; r < OBJECT_RECORDS && place_count[area] < FALLBACK_PLACES; r++, rec += RECORD_BYTES) {
                unsigned int type = rec[4] | rec[5] << 8;
                int kind;
                PortTeleportPlace p;

                if (type == 0xffff) {
                    continue;
                }
                kind = kind_of(type, types);
                if (kind < 0 || kind == OBJECT_KIND_NONE ||
                    (pass == 0 && kind != OBJECT_KIND_SAVE_POINT && kind != OBJECT_KIND_HEALING) ||
                    (pass == 1 && kind != OBJECT_KIND_WARP && kind != OBJECT_KIND_WALK_IN_WARP)) {
                    continue;
                }
                /* objects_load: the cell, then signed offsets */
                p.area = (u8)area;
                p.x = rec[0];
                p.y = rec[1];
                p.z = rec[2];
                p.dx = (short)(rec[8] | rec[9] << 8);
                p.dy = (short)((short)(rec[10] | rec[11] << 8) - 1600);
                p.dz = (short)(rec[12] | rec[13] << 8);
                p.yaw = (unsigned short)(((rec[6] | rec[7] << 8) + 2048) & 0xfff); /* away from it */
                p.from_area = -2;
                /* not on the object itself (a save point's or a door's own collision holds the player still): a step
                 * away from it, then turned to face it (forward is (-sin, cos) of the heading; the objects stand at
                 * quarter turns) */
                {
                    static const short away_x[4] = { 0, -STEP_AWAY, 0, STEP_AWAY };
                    static const short away_z[4] = { STEP_AWAY, 0, -STEP_AWAY, 0 };
                    int q = ((p.yaw + 512) >> 10) & 3;

                    p.dx = (short)(p.dx + away_x[q]);
                    p.dz = (short)(p.dz + away_z[q]);
                    p.yaw = (unsigned short)((p.yaw + 2048) & 0xfff);
                }
                /* an exit stands on its block's edge, its offset reaching past it (area 4's doors: 2560), often
                 * into a cell with no block, where the player would fall to his death: then the point is
                 * brought back inside the object's own block, and an object outside any block is left out */
                if (records_size > 0 &&
                    !has_block(records, records_size, offset_cell(p.x, p.dx), p.y, offset_cell(p.z, p.dz))) {
                    p.dx = (short)(p.dx > 1536 ? 1536 : p.dx < -1536 ? -1536 : p.dx);
                    p.dz = (short)(p.dz > 1536 ? 1536 : p.dz < -1536 ? -1536 : p.dz);
                    if (!has_block(records, records_size, p.x, p.y, p.z)) {
                        continue;
                    }
                }
                add_place(area, &p);
            }
        }
    }
    for (i = 0; i < port_overlay_count; i++) {
        int area = port_overlays[i].area;

        if (port_options.verbose || place_count[area] == 0) {
            port_log("[teleport] area %d: %d arrival points\n", area, place_count[area]);
        }
    }
}

static void scan_on_host(void *unused) {
    (void)unused;
    scan();
}

int st_teleport_place(int area, int place, PortTeleportPlace *out) {
    if (!st_teleport_ready() || area < 0 || area >= AREAS) {
        return 0;
    }
    if (!scanned) {
        port_fiber_call_host(scan_on_host, NULL); /* its disc reads and log on the host's stack */
    }
    if (out != NULL && place >= 0 && place < place_count[area]) {
        *out = places[area][place];
    }
    return place_count[area];
}
