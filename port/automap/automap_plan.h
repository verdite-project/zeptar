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

#ifdef __cplusplus
}
#endif

#endif
