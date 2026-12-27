/*
 * The automap's fog of war (port/automap/automap_fog.c, docs/AUTOMAP.md "The fog of war").
 *
 * Pure code, like the plan builder: no game headers, no host library but the C library (the unit test feeds it
 * synthetic plans).
 *
 * What the player has seen and walked is kept per area and per map block, in the block's own frame: for each of an
 * area's 512 blocks, a byte per 256-unit cell of the block's 16 x 16, its low 4 bits "seen" and its high 4 "walked",
 * a bit per floor of that block in that cell (from the highest: a block can hold up to 4 floors over one cell). So it
 * is per floor, does not depend on the plan's bounds or cell rules, and a door's part swap (which keeps the block
 * indices) keeps it.
 * The plan's per-layer `seen` bits and PORT_AUTOMAP_WALKED flags are made from it (amap_fog_apply) and written into
 * it as the player reveals more (amap_fog_reveal, amap_fog_walk).
 */
#ifndef PORT_AUTOMAP_FOG_H
#define PORT_AUTOMAP_FOG_H

#include <stddef.h>

#include <port/automap.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AMAP_FOG_AREAS 252
#define AMAP_FOG_BLOCKS 512
#define AMAP_FOG_BLOCK_CELLS 16                                          /* a block is 16 x 16 plan cells */
#define AMAP_FOG_BLOCK_BYTES (AMAP_FOG_BLOCK_CELLS * AMAP_FOG_BLOCK_CELLS) /* a byte a cell: seen | walked << 4 */
#define AMAP_FOG_AREA_BYTES (AMAP_FOG_BLOCKS * AMAP_FOG_BLOCK_BYTES)
#define AMAP_FOG_SEEN 0x0F   /* a cell byte's seen bits (bit n: the block's n-th floor there, from the highest) */
#define AMAP_FOG_WALKED 0xF0 /* its walked bits */
/* versions 1 and 2: a bit per cell for seen, then one per cell for walked, whatever floor of the block (64 bytes a
 * block) */
#define AMAP_FOG_OLD_BLOCK_BYTES (2 * AMAP_FOG_BLOCK_CELLS * AMAP_FOG_BLOCK_CELLS / 8)
#define AMAP_FOG_OLD_AREA_BYTES (AMAP_FOG_BLOCKS * AMAP_FOG_OLD_BLOCK_BYTES)

#define AMAP_FOG_MAGIC "STAMAP\0\0"
#define AMAP_FOG_NAMED_VERSION 4u /* 3 and the names of areas after it; written only when there are any */
#define AMAP_FOG_VERSION 3u /* 3: per floor; 2: the trail after the areas; 1: without it (1 and 2 are still read) */

/* the world units of a step of the fog's reach: a map block, 4096 across and 4096 high (a block
 * record's origin is cell_x << 12, cell_y << 12, cell_z << 12), so the same reach holds across and up or down */
#define AMAP_FOG_REACH_UNIT 4096.0f

/* The trail (docs/AUTOMAP.md "The trail"): the cells the player has stepped into, in order, each with the distance he
 * had walked when he stepped into it (the fog's odometer, units along the floor). The Recent trail draws the cells
 * within the last N steps of AMAP_TRAIL_STEP units each: standing still erases nothing. Kept in a ring of
 * AMAP_TRAIL_MAX; the walked bits above stay the full trail */
#define AMAP_TRAIL_STEP 2048     /* units a step of the Recent trail: half a block (a walk is about 3,800 a second) */
#define AMAP_TRAIL_STEPS_MAX 400 /* the most steps the Recent trail can have */
#define AMAP_TRAIL_MAX 8192      /* cells the ring keeps (a step is about 8 cells walked straight) */
#define AMAP_TRAIL_JUMP 1024.0f  /* a move longer than this between two walks is a warp or a load, not walked */

typedef struct {
    unsigned short block;  /* the map block */
    unsigned char cell;    /* its cell, lj * 16 + li in the block's frame */
    unsigned char area;
    unsigned int distance; /* the odometer when the player stepped into it (or last stood in it) */
} AmapTrailPoint;

typedef struct {
    unsigned char *area[AMAP_FOG_AREAS]; /* AMAP_FOG_AREA_BYTES each, NULL: nothing seen there */
    AmapTrailPoint *trail;               /* the ring (AMAP_TRAIL_MAX), NULL: nothing walked yet */
    unsigned int trail_first, trail_count;
    unsigned int distance;               /* the odometer: units walked (kept in the file) */
    /* the last walk (not kept: a load starts the odometer's move again) */
    int last_valid, last_area;
    float last_x, last_z, carry;
} AmapFog;

/* a cell of the Recent trail on a plan (port/include/port/automap.h) */
typedef PortAutomapTrailCell AmapTrailCell;

void amap_fog_clear(AmapFog *fog); /* forgets everything (frees) */
int amap_fog_empty(const AmapFog *fog);
/* cells in an area (all blocks) with a floor seen (walked: one walked), for tests and logs */
int amap_fog_count(const AmapFog *fog, int area, int walked);

/* the plan's seen bits and walked flags from the fog (records: the 512 map block records the plan was built
 * from); bumps plan->version */
void amap_fog_apply(const AmapFog *fog, PortAutomapPlan *plan, const unsigned char *records);

/* reveals what the player sees from (x, z) with his feet at height y, out to `reach` units across and `vreach` up
 * or down from the floor he stands on: rays along the floor (a step of at most 400 a cell) stop at a wall or where
 * the floor has climbed or fallen past vreach; off a ledge the floor below is seen when it is within vreach. Into the
 * plan and the fog; 1 when anything new was seen (plan->version bumped) */
int amap_fog_reveal(AmapFog *fog, PortAutomapPlan *plan, const unsigned char *records, float x, int y, float z,
    float reach, float vreach);
/* the floor under the player's feet is walked; 1 when new. Also runs the odometer (the move since the last walk in the
 * same area, unless a jump) and adds the cell to the trail when it is not the last one there */
int amap_fog_walk(AmapFog *fog, PortAutomapPlan *plan, const unsigned char *records, float x, int y, float z);

/* the Recent trail on `plan` (its area): the cells stepped into within the last `steps` steps (AMAP_TRAIL_STEP), the
 * newest first (a cell stepped into twice comes twice, the fresher first); their count, at most max */
int amap_fog_trail_cells(const AmapFog *fog, const PortAutomapPlan *plan, const unsigned char *records, int steps,
    AmapTrailCell *out, int max);
/* points in the ring, and of them those of `area` (-1: all) */
int amap_fog_trail_count(const AmapFog *fog, int area);

/* whether the player has walked anywhere within `reach` units of (x, z), in a block near height y (its origin within
 * a block's height, 4096), where `plan` has no floor near y now (none within 2000; plan NULL: anywhere): a shut secret
 * door's doorway, a gap in the plan, walked through while it stood open (M7). Read only */
int amap_fog_walked_near(const AmapFog *fog, int area, const unsigned char *records, const PortAutomapPlan *plan,
    float x, int y, float z, float reach);
/* whether the player has walked on both sides of a door's line within `reach` units of its middle (x, z), in blocks
 * near height y as amap_fog_walked_near: cells more than `side` units off the line through (x, z) along `angle`
 * (radians, 0 along +x, toward +z: the way the door spans), one on each side. Been through its doorway, wherever the
 * plan has floor (a kind 1 door's shut part keeps the floor under its wall). Read only */
int amap_fog_walked_across(const AmapFog *fog, int area, const unsigned char *records, float x, int y, float z,
    float angle, float reach, float side);

/* Areas whose number is another at each start (the mods', port/areas.h): their names, which a file has beside them. NULL
 * in place of the whole: an area is known by its number alone */
typedef struct {
    const char *(*key)(int area);     /* "": it is known by its number */
    int (*number)(const char *key);   /* its number now, -1: there is no such area */
} AmapAreaNames;
#define AMAP_AREA_KEY_MAX 256

/* the file (and save state section) form: AMAP_FOG_MAGIC, the version, the area count, then per area its number,
 * its packed size and its AMAP_FOG_AREA_BYTES (versions 1 and 2: AMAP_FOG_OLD_AREA_BYTES) run-length packed; then
 * (version 2 on) the odometer, the trail's point count and its points, oldest first, 8 bytes each (block, cell,
 * area, distance), those within AMAP_TRAIL_STEPS_MAX steps only; then (version 4) how many areas have a name, and for
 * each its number, the name's length and the name. A malloc'd buffer (free it), its size; 0 when out
 * of memory */
size_t amap_fog_serialize(const AmapFog *fog, const AmapAreaNames *names, unsigned char **out);
/* replaces *fog with the data: 0, or -1 when it is not a fog file of version 1 to 4 (fog unchanged). A version 1 file
 * has no trail: the trail starts empty. Versions 1 and 2 kept a bit per cell, not per floor: every floor of the block
 * in a cell seen (walked) there is seen (walked), as they showed before. What was seen in an area with a name that is not
 * there now is left out */
int amap_fog_deserialize(AmapFog *fog, const AmapAreaNames *names, const unsigned char *data, size_t size);

/* FNV-1a 64 of bytes (the card saves' sidecar name) */
unsigned long long amap_fog_hash(const unsigned char *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
