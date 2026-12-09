/*
 * The automap's floor plan builder (port/automap/automap_plan.c, docs/AUTOMAP.md "The plan").
 *
 * Pure code: it reads an area's 512 map block records (vis_records, or FDAT.T member area * 10 + 1) and its
 * collision model (area_collision_buffer, or member area * 10 + 5) as bytes and builds the plan the views draw.
 * No game headers, no host library but the C library: the unit test (port/automap/tests) feeds it synthetic
 * parts.
 */
#ifndef PORT_AUTOMAP_PLAN_H
#define PORT_AUTOMAP_PLAN_H

#include <port/automap.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AMAP_RECORDS 512     /* MapBlock vis_records[512] */
#define AMAP_RECORD_BYTES 12 /* sizeof(MapBlock) */

/* builds `plan` (freed first) from the records and the collision file; area is only stored. 0, or -1 when
 * nothing could be read (no valid block, or the collision file is not one) */
int amap_plan_build(PortAutomapPlan *plan, int area, const unsigned char *records, const unsigned char *collision,
    unsigned int collision_size);
void amap_plan_free(PortAutomapPlan *plan);
/* the plan changed (its seen or walked bits): a new version, never one any plan had before */
void amap_plan_changed(PortAutomapPlan *plan);

/* bridges (docs/AUTOMAP.md "Bridges over hazards"): flags PORT_AUTOMAP_COVERED each hazard layer (lava, water, poison,
 * acid, a deadly floor) whose next floor up is a plain floor (a railing's wall floor too) at most AMAP_COVER_GAP over
 * it: a bridge, a walkway or a platform over it, which the views show in its place (where the hazard is exposed it is
 * drawn as before). amap_plan_build calls it; the layers and their order stay as they were (the fog keeps a bit per
 * layer) */
#define AMAP_COVER_GAP 2400 /* the views' level band (automap_view.cpp SLICE_BAND): a floor this near is on its level */
void amap_cover_hazards(PortAutomapPlan *p);

/* the doors (docs/AUTOMAP.md "Doors keep the map's shape"): p is built from the records with every door open
 * (st_automap_door_records); now from them as they are, shut from them with every door shut (either may be NULL, or
 * the same as p: nothing then). Marks p's layers that now has no floor at (p->shut: a shut door's doorway), and lists
 * p's floors that shut keeps under another block or bit (p->alt: the fog saved with the doors shut). 0, or -1 when
 * out of memory */
int amap_plan_doors(PortAutomapPlan *p, const PortAutomapPlan *now, const PortAutomapPlan *shut);
/* layer n of the cell is not there now: a shut door's doorway (p->shut) */
int amap_plan_shut(const PortAutomapPlan *p, long cell, int n);

/* the layout hash of the records (their parts and turns: a door's part swap changes it) */
unsigned int amap_layout_hash(int area, const unsigned char *records);

/* a valid block record: not all zero, not the unused records' cell (255, 0, 0) */
int amap_record_valid(const unsigned char *record);

/* the cell of world point (x, z), or -1 outside the plan */
long amap_plan_cell(const PortAutomapPlan *plan, float x, float z);

/* the counts docs/AUTOMAP.md and the dump test check: cells with a floor layer, layers, wall-flagged layers */
void amap_plan_counts(const PortAutomapPlan *plan, int *floor_cells, int *layers, int *wall_layers);

/* a door's span on the plan: the doorway it stands in, from its place (x, y, z: the object's) and its facing (yaw:
 * the line along (cos, sin)). A shut door's blocks have no floor in its doorway: a gap between the floors of its two
 * sides, the door across the way through it, as wide as the passage. An open door spans the narrower floor run
 * through its place. Its middle, the floor of its side nearer its height, the way it spans (radians, 0 along +x,
 * toward +z), its length, whether that is across the facing's line (1: its model faces along its way), shut */
typedef struct {
    float x, z;
    int y;
    float angle;
    float length;
    int turned;
    int shut;
} AmapDoorSpan;
/* 0, or -1 when no doorway is found there */
int amap_door_span(const PortAutomapPlan *plan, float x, int y, float z, int yaw, AmapDoorSpan *out);

/* the stair or ramp under the player (docs/AUTOMAP.md "The level shown on stairs"): the floors connected to his
 * (cell, a layer within AMAP_STAIR_STEP of y in it or a cell beside it) that slope, each with a floor 2 cells or
 * nearer that differs from it by more than AMAP_STAIR_FLAT and at most AMAP_STAIR_STEP (a stair's treads lie flat, 3
 * cells deep, a step of 512 between them), each within AMAP_STAIR_STEP of the one before and AMAP_STAIR_REACH of y;
 * seen ones only, unless all. Their heights in *lo .. *hi, a byte per layer in mask (width * height *
 * PORT_AUTOMAP_LAYERS, or NULL): their count, 0 when he is on no stair (none, or less than AMAP_STAIR_SPAN high) */
#define AMAP_STAIR_FLAT 64    /* a floor's own unevenness: no slope */
#define AMAP_STAIR_STEP 640   /* a stair's step (512 on the retail disc) and a little */
#define AMAP_STAIR_REACH 4096 /* how far up or down the stair is followed (a block: the stairwell's stair winds on) */
#define AMAP_STAIR_SPAN 1024  /* a stair rises at least this much (two steps; not a lone step in a floor) */
int amap_stair_span(const PortAutomapPlan *plan, long cell, int y, int all, unsigned char *mask, int *lo, int *hi);

#ifdef __cplusplus
}
#endif

#endif
