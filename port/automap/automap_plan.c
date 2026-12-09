/*
 * The automap's floor plan builder (automap_plan.h, docs/AUTOMAP.md "The plan").
 *
 * An area is at most 512 map blocks (MapBlock, 12 bytes: part, ..., turn at 3, cell_x/y/z at 8..10, y_offset at
 * 11). A block's origin is (cell_x << 12, (cell_y << 12) + ((y_offset - 128) << 7), cell_z << 12)
 * (collision_source_positions, src/game/world/vis_sources.c); its collision part (the collision file's 40-byte
 * part header at 12 + part * 40: CollisionPart, include/game/world/vis.h) is turned by quarter_turn_matrices[turn
 * & 3] (src/game/core/tables.c) and moved there (src/game/collision/collision.c). A part's faces start after its
 * four render face lists (FT3 20 bytes, FT4 28, GT3 24, GT4 32 each, in that order): n_tris CollisionTri (12 bytes:
 * push x, z, u16 flags, u16 normal, u16 v[3]) then n_quads CollisionQuad (16 bytes, v[4], drawn 0 1 3 2); a
 * vertex is the SVECTOR at part.vertices + v (byte offsets from the file's start + 12).
 *
 * Face flags (collision_test_triangles): 1 floor, 2 wall, 4 ceiling; 0x40 water, 0x80 fire, 0x100 poison, 0x200
 * acid; 0x400 not a solid floor (its kinds count, it is never stood on: a water or acid surface); 0x800 a safe
 * patch (no fire, poison or acid).
 *
 * The plan is a grid of PORT_AUTOMAP_CELL cells over the area. Each floor face is rastered at the cells whose
 * centre it covers (a face too small to cover one gets the cell of its centroid), giving the floor's height
 * there; up to PORT_AUTOMAP_LAYERS floors one above the other are kept per cell (the stacked levels of a
 * multi-level area, ramps over passages). Wall faces leave wall spans (top and bottom y) in the cells their
 * edges and their area cross; a floor with a wall span over it from below head height to above it is flagged
 * PORT_AUTOMAP_WALL (a stair's riser is not: it does not reach WALL_REACH above the floor). The surfaces (0x400)
 * give their kind to the floors under them.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "automap_plan.h"

#define PART_BYTES 40
#define HEADER_BYTES 12
#define MERGE_Y 96       /* floors closer than this in a cell are one */
#define WALL_REACH 600   /* a wall span flags a floor when it rises at least this far above it */
#define WALL_LOW 1200    /* ... and starts below this height over it (not a wall far overhead) */
#define SURFACE_DEPTH 6000 /* a surface's kind reaches the floors at most this far under it */
#define MAX_CELLS (2048 * 2048)

typedef struct {
    float x, y, z;
} V3;

static unsigned int rd16(const unsigned char *p) {
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

static int rd32(const unsigned char *p) {
    return (int)((unsigned int)p[0] | (unsigned int)p[1] << 8 | (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24);
}

int amap_record_valid(const unsigned char *r) {
    static const unsigned char zero[AMAP_RECORD_BYTES];

    /* (an unused record: all zero, or cell 255, 0, 0) */
    return memcmp(r, zero, AMAP_RECORD_BYTES) != 0 && r[8] != 0 && r[8] != 255 && r[10] != 0;
}

unsigned int amap_layout_hash(int area, const unsigned char *records) {
    unsigned int h = 2166136261u ^ (unsigned int)area;
    int i;

    for (i = 0; i < AMAP_RECORDS; i++) {
        const unsigned char *r = records + i * AMAP_RECORD_BYTES;

        h = (h ^ r[0]) * 16777619u;
        h = (h ^ (r[3] & 3u)) * 16777619u;
    }
    return h;
}

/* ---- reading a part ------------------------------------------------------------------------------------ */

typedef struct {
    const unsigned char *base; /* the file + 12 */
    unsigned int size;         /* bytes after base */
} File;

typedef struct {
    int vertices, n_vertices;
    int faces; /* the first CollisionTri */
    int n_tris, n_quads;
} Part;

static int part_of(const File *f, int part, Part *out) {
    const unsigned char *h;
    unsigned int faces;

    if ((unsigned int)(part + 1) * PART_BYTES > f->size) {
        return 0;
    }
    h = f->base + part * PART_BYTES;
    out->vertices = rd32(h + 0x00);
    out->n_vertices = rd32(h + 0x04);
    faces = (unsigned int)rd32(h + 0x10) + rd16(h + 0x18) * 20u + rd16(h + 0x1c) * 28u + rd16(h + 0x1a) * 24u +
            rd16(h + 0x1e) * 32u;
    out->faces = (int)faces;
    out->n_tris = (int)rd16(h + 0x20);
    out->n_quads = (int)rd16(h + 0x24);
    if (out->vertices < 0 || out->n_vertices < 0 || out->n_vertices > 4096 ||
        (unsigned int)out->vertices + (unsigned int)out->n_vertices * 8u > f->size ||
        faces + (unsigned int)out->n_tris * 12u + (unsigned int)out->n_quads * 16u > f->size) {
        return 0;
    }
    return 1;
}

/* a block's turn and origin */
typedef struct {
    int turn;
    float ox, oy, oz;
} Place;

static Place place_of(const unsigned char *r) {
    Place p;

    p.turn = r[3] & 3;
    p.ox = (float)(r[8] << 12);
    p.oy = (float)((r[9] << 12) + ((r[11] - 128) << 7));
    p.oz = (float)(r[10] << 12);
    return p;
}

/* vertex at byte offset v of the part, in the world (quarter_turn_matrices: 1 x' = -z, z' = x; 2 x' = -x,
 * z' = -z; 3 x' = z, z' = -x) */
static int vertex(const File *f, const Part *part, const Place *pl, unsigned int v, V3 *out) {
    const unsigned char *s;
    float x, y, z;

    if (v / 8u >= (unsigned int)part->n_vertices) {
        return 0;
    }
    s = f->base + part->vertices + v;
    x = (float)(short)rd16(s);
    y = (float)(short)rd16(s + 2);
    z = (float)(short)rd16(s + 4);
    switch (pl->turn) {
    case 1: out->x = -z; out->z = x; break;
    case 2: out->x = -x; out->z = -z; break;
    case 3: out->x = z; out->z = -x; break;
    default: out->x = x; out->z = z; break;
    }
    out->x += pl->ox;
    out->y = y + pl->oy;
    out->z += pl->oz;
    return 1;
}

/* the faces of a part as triangles: fn(ctx, flags, a, b, c) */
typedef void (*TriFn)(void *ctx, unsigned int flags, const V3 *a, const V3 *b, const V3 *c, int block);

static void part_faces(const File *f, const Part *part, const Place *pl, int block, TriFn fn, void *ctx) {
    const unsigned char *face = f->base + part->faces;
    int k;

    for (k = 0; k < part->n_tris; k++, face += 12) {
        V3 v[3];

        if (vertex(f, part, pl, rd16(face + 6), &v[0]) && vertex(f, part, pl, rd16(face + 8), &v[1]) &&
            vertex(f, part, pl, rd16(face + 10), &v[2])) {
            fn(ctx, rd16(face + 2), &v[0], &v[1], &v[2], block);
        }
    }
    for (k = 0; k < part->n_quads; k++, face += 16) {
        V3 v[4];

        if (vertex(f, part, pl, rd16(face + 6), &v[0]) && vertex(f, part, pl, rd16(face + 8), &v[1]) &&
            vertex(f, part, pl, rd16(face + 10), &v[2]) && vertex(f, part, pl, rd16(face + 12), &v[3])) {
            /* the PS1's quad order: 0 1 2 / 1 3 2 */
            fn(ctx, rd16(face + 2), &v[0], &v[1], &v[2], block);
            fn(ctx, rd16(face + 2), &v[1], &v[3], &v[2], block);
        }
    }
}

/* ---- bounds -------------------------------------------------------------------------------------------- */

typedef struct {
    float x0, z0, x1, z1;
    int any;
} Bounds;

static void bounds_fn(void *ctx, unsigned int flags, const V3 *a, const V3 *b, const V3 *c, int block) {
    Bounds *bd = ctx;
    const V3 *v[3] = { a, b, c };
    int i;

    (void)block;
    if (!(flags & 3)) {
        return; /* (ceilings only: not on the plan) */
    }
    for (i = 0; i < 3; i++) {
        if (!bd->any) {
            bd->x0 = bd->x1 = v[i]->x;
            bd->z0 = bd->z1 = v[i]->z;
            bd->any = 1;
        }
        bd->x0 = v[i]->x < bd->x0 ? v[i]->x : bd->x0;
        bd->x1 = v[i]->x > bd->x1 ? v[i]->x : bd->x1;
        bd->z0 = v[i]->z < bd->z0 ? v[i]->z : bd->z0;
        bd->z1 = v[i]->z > bd->z1 ? v[i]->z : bd->z1;
    }
}

/* ---- rastering ------------------------------------------------------------------------------------------ */

typedef struct {
    PortAutomapPlan *p;
    int *surface_y;               /* a cell's highest surface (0x400 face with a kind), NO_Y none */
    unsigned char *surface_kind;
} Raster;

static int kind_of(unsigned int flags) {
    if (flags & 0x800) {
        return PORT_AUTOMAP_FLOOR;
    }
    if (flags & 0x200) {
        return PORT_AUTOMAP_HURT;
    }
    if (flags & 0x80) {
        return PORT_AUTOMAP_FIRE;
    }
    if (flags & 0x100) {
        return PORT_AUTOMAP_POISON;
    }
    if (flags & 0x40) {
        return PORT_AUTOMAP_WATER;
    }
    return PORT_AUTOMAP_FLOOR;
}

/* a floor at height y in cell (kept sorted from the highest; a nearly equal one is merged into the higher) */
static void add_floor(PortAutomapPlan *p, long cell, int y, int kind, int block) {
    PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n, k;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (abs(l[n].y - y) <= MERGE_Y) {
            if (y < l[n].y) {
                l[n].y = y;
                l[n].block = (unsigned short)block;
            }
            if (kind != PORT_AUTOMAP_FLOOR && l[n].kind == PORT_AUTOMAP_FLOOR) {
                l[n].kind = (unsigned char)kind;
            }
            return;
        }
    }
    /* the place in the order */
    for (k = 0; k < n && l[k].y < y; k++) {
    }
    if (n == PORT_AUTOMAP_LAYERS) {
        p->dropped++;
        if (k == PORT_AUTOMAP_LAYERS) {
            return; /* (lower than four floors over it: dropped) */
        }
        n--; /* the lowest goes */
    }
    memmove(&l[k + 1], &l[k], (size_t)(n - k) * sizeof *l);
    l[k].y = y;
    l[k].kind = (unsigned char)kind;
    l[k].flags = 0;
    l[k].block = (unsigned short)block;
}

static void add_span(PortAutomapPlan *p, long cell, int top, int bottom) {
    int *t = &p->solid_top[cell * PORT_AUTOMAP_SOLIDS], *b = &p->solid_bottom[cell * PORT_AUTOMAP_SOLIDS];
    int n, best = 0, best_d = 0x7FFFFFFF;

    for (n = 0; n < PORT_AUTOMAP_SOLIDS && t[n] != PORT_AUTOMAP_NO_Y; n++) {
        if (top <= b[n] + MERGE_Y && bottom >= t[n] - MERGE_Y) { /* overlapping: one span */
            t[n] = top < t[n] ? top : t[n];
            b[n] = bottom > b[n] ? bottom : b[n];
            return;
        }
        if (abs(top - t[n]) < best_d) {
            best_d = abs(top - t[n]);
            best = n;
        }
    }
    if (n < PORT_AUTOMAP_SOLIDS) {
        t[n] = top;
        b[n] = bottom;
        return;
    }
    t[best] = top < t[best] ? top : t[best]; /* (full: joined to the nearest) */
    b[best] = bottom > b[best] ? bottom : b[best];
}

static long cell_at(const PortAutomapPlan *p, float x, float z) {
    int i = (int)floorf((x - p->x0) / PORT_AUTOMAP_CELL), j = (int)floorf((z - p->z0) / PORT_AUTOMAP_CELL);

    if (i < 0 || j < 0 || i >= p->width || j >= p->height) {
        return -1;
    }
    return (long)j * p->width + i;
}

long amap_plan_cell(const PortAutomapPlan *p, float x, float z) {
    return p != NULL && p->layers != NULL ? cell_at(p, x, z) : -1;
}

/* the cells whose centre the triangle covers (xz), with its height there: fn per cell */
typedef void (*CellFn)(Raster *r, long cell, int y, void *arg);

static int cover(Raster *r, const V3 *a, const V3 *b, const V3 *c, CellFn fn, void *arg) {
    PortAutomapPlan *p = r->p;
    float d = (b->x - a->x) * (c->z - a->z) - (c->x - a->x) * (b->z - a->z);
    float minx, maxx, minz, maxz;
    int i0, i1, j0, j1, i, j, n = 0;

    if (fabsf(d) < 1.0f) {
        return 0; /* (on edge, seen from above) */
    }
    minx = fminf(a->x, fminf(b->x, c->x));
    maxx = fmaxf(a->x, fmaxf(b->x, c->x));
    minz = fminf(a->z, fminf(b->z, c->z));
    maxz = fmaxf(a->z, fmaxf(b->z, c->z));
    i0 = (int)ceilf((minx - p->x0) / PORT_AUTOMAP_CELL - 0.5f);
    i1 = (int)floorf((maxx - p->x0) / PORT_AUTOMAP_CELL - 0.5f);
    j0 = (int)ceilf((minz - p->z0) / PORT_AUTOMAP_CELL - 0.5f);
    j1 = (int)floorf((maxz - p->z0) / PORT_AUTOMAP_CELL - 0.5f);
    i0 = i0 < 0 ? 0 : i0;
    j0 = j0 < 0 ? 0 : j0;
    i1 = i1 >= p->width ? p->width - 1 : i1;
    j1 = j1 >= p->height ? p->height - 1 : j1;
    for (j = j0; j <= j1; j++) {
        float z = p->z0 + ((float)j + 0.5f) * PORT_AUTOMAP_CELL;

        for (i = i0; i <= i1; i++) {
            float x = p->x0 + ((float)i + 0.5f) * PORT_AUTOMAP_CELL;
            /* barycentric weights of a, b, c */
            float wb = ((x - a->x) * (c->z - a->z) - (c->x - a->x) * (z - a->z)) / d;
            float wc = ((b->x - a->x) * (z - a->z) - (x - a->x) * (b->z - a->z)) / d;
            float wa = 1.0f - wb - wc;
            const float e = -1e-4f;

            if (wa < e || wb < e || wc < e) {
                continue;
            }
            fn(r, (long)j * p->width + i, (int)lrintf(wa * a->y + wb * b->y + wc * c->y), arg);
            n++;
        }
    }
    return n;
}

typedef struct {
    int kind, block;
} FloorArg;

static void floor_cell(Raster *r, long cell, int y, void *arg) {
    const FloorArg *f = arg;

    add_floor(r->p, cell, y, f->kind, f->block);
}

static void surface_cell(Raster *r, long cell, int y, void *arg) {
    const FloorArg *f = arg;

    if (r->surface_y[cell] == PORT_AUTOMAP_NO_Y || y < r->surface_y[cell]) {
        r->surface_y[cell] = y;
        r->surface_kind[cell] = (unsigned char)f->kind;
    }
}

typedef struct {
    int top, bottom;
} SpanArg;

static void wall_cell(Raster *r, long cell, int y, void *arg) {
    const SpanArg *s = arg;

    (void)y;
    add_span(r->p, cell, s->top, s->bottom);
}

/* the cells along a b (sampled every quarter cell) */
static void wall_edge(Raster *r, const V3 *a, const V3 *b, const SpanArg *s) {
    float dx = b->x - a->x, dz = b->z - a->z;
    float len = sqrtf(dx * dx + dz * dz);
    int steps = (int)(len / (PORT_AUTOMAP_CELL * 0.25f)) + 1, k, q;
    long last[4] = { -2, -2, -2, -2 };

    for (k = 0; k <= steps; k++) {
        float t = (float)k / (float)steps;

        /* a wall on a cell border is in the cells either side of it (both rooms see it) */
        for (q = 0; q < 4; q++) {
            long cell = cell_at(r->p, a->x + dx * t + ((q & 1) ? 1.0f : -1.0f), a->z + dz * t + ((q & 2) ? 1.0f : -1.0f));
            int seen = 0, m;

            for (m = 0; m < q; m++) {
                seen |= last[m] == cell;
            }
            if (cell >= 0 && !seen && cell != last[q]) {
                add_span(r->p, cell, s->top, s->bottom);
            }
            last[q] = cell;
        }
    }
}

static void raster_fn(void *ctx, unsigned int flags, const V3 *a, const V3 *b, const V3 *c, int block) {
    Raster *r = ctx;

    if ((flags & 1) && !(flags & 0x400)) {
        FloorArg f;

        f.kind = kind_of(flags);
        f.block = block;
        if (cover(r, a, b, c, floor_cell, &f) == 0) {
            long cell = cell_at(r->p, (a->x + b->x + c->x) / 3.0f, (a->z + b->z + c->z) / 3.0f);

            if (cell >= 0 && fabsf((b->x - a->x) * (c->z - a->z) - (c->x - a->x) * (b->z - a->z)) >= 1.0f) {
                add_floor(r->p, cell, (int)lrintf((a->y + b->y + c->y) / 3.0f), f.kind, block);
            }
        }
    } else if ((flags & 1) && (flags & 0x400) && kind_of(flags) != PORT_AUTOMAP_FLOOR) {
        FloorArg f;

        f.kind = kind_of(flags);
        f.block = block;
        cover(r, a, b, c, surface_cell, &f);
    }
    if (flags & 2) {
        SpanArg s;

        s.top = (int)fminf(a->y, fminf(b->y, c->y));
        s.bottom = (int)fmaxf(a->y, fmaxf(b->y, c->y));
        wall_edge(r, a, b, &s);
        wall_edge(r, b, c, &s);
        wall_edge(r, c, a, &s);
        cover(r, a, b, c, wall_cell, &s);
    }
}

/* ---- the plan ------------------------------------------------------------------------------------------- */

void amap_plan_free(PortAutomapPlan *p) {
    free(p->layers);
    free(p->solid_top);
    free(p->solid_bottom);
    free(p->seen);
    free(p->shut);
    free(p->alt);
    p->layers = NULL;
    p->solid_top = p->solid_bottom = NULL;
    p->seen = NULL;
    p->shut = NULL;
    p->alt = NULL;
    p->alt_count = 0;
    p->width = p->height = 0;
    p->area = -1;
}

/* every plan's versions from one count, so that a plan built again (a door's part swap) never takes a version the
 * fog already gave the old one (the view keeps its cells while the plan and its version are the same) */
static unsigned int versions;

void amap_plan_changed(PortAutomapPlan *p) {
    p->version = ++versions;
}

/* the blocks an area's script kills the player on (the survey of every overlay in the decomp, src/maps: player_kill
 * is called by one only): their floors are deadly. Area 6's spike pit, where its spikes (objects 24 and 25, type 123,
 * gates of mode 0xfb that only animate) stand: map_update_events kills the player whose block (viewer.block, the
 * record of the floor under him) is 68. The fall itself is not deadly there (9216 deep; a fall kills at 1152 a frame,
 * about 14800 down) */
static const struct {
    int area, block;
} deadly_blocks[] = { { 6, 68 } };

void amap_cover_hazards(PortAutomapPlan *p) {
    long cells = (long)p->width * p->height, c;
    int n;

    if (p->layers == NULL) {
        return;
    }
    for (c = 0; c < cells; c++) {
        PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];

        l[0].flags &= (unsigned char)~PORT_AUTOMAP_COVERED;
        for (n = 1; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
            l[n].flags &= (unsigned char)~PORT_AUTOMAP_COVERED;
            /* (the floor just over it: plain, a railing's wall and all; a hazard over a hazard covers nothing) */
            if (l[n].kind > PORT_AUTOMAP_FLOOR && l[n - 1].kind == PORT_AUTOMAP_FLOOR &&
                l[n].y - l[n - 1].y <= AMAP_COVER_GAP) {
                l[n].flags |= PORT_AUTOMAP_COVERED;
            }
        }
    }
}

int amap_plan_build(PortAutomapPlan *p, int area, const unsigned char *records, const unsigned char *collision,
    unsigned int collision_size) {
    File f;
    Bounds bd;
    Raster r;
    long cells, c;
    int i, n;

    amap_plan_free(p);
    if (records == NULL || collision == NULL || collision_size <= HEADER_BYTES) {
        return -1;
    }
    f.base = collision + HEADER_BYTES;
    f.size = collision_size - HEADER_BYTES;
    memset(&bd, 0, sizeof bd);
    p->blocks = 0;
    p->dropped = 0;
    for (i = 0; i < AMAP_RECORDS; i++) {
        const unsigned char *rec = records + i * AMAP_RECORD_BYTES;
        Part part;
        Place pl;

        if (!amap_record_valid(rec) || !part_of(&f, rec[0], &part)) {
            continue;
        }
        pl = place_of(rec);
        part_faces(&f, &part, &pl, i, bounds_fn, &bd);
        p->blocks++;
    }
    if (!bd.any) {
        return -1;
    }
    p->area = area;
    p->x0 = floorf(bd.x0 / PORT_AUTOMAP_CELL) * PORT_AUTOMAP_CELL - PORT_AUTOMAP_CELL;
    p->z0 = floorf(bd.z0 / PORT_AUTOMAP_CELL) * PORT_AUTOMAP_CELL - PORT_AUTOMAP_CELL;
    p->width = (int)ceilf((bd.x1 - p->x0) / PORT_AUTOMAP_CELL) + 2;
    p->height = (int)ceilf((bd.z1 - p->z0) / PORT_AUTOMAP_CELL) + 2;
    cells = (long)p->width * p->height;
    if (p->width <= 0 || p->height <= 0 || cells > MAX_CELLS) {
        p->width = p->height = 0;
        return -1;
    }
    p->layers = malloc((size_t)cells * PORT_AUTOMAP_LAYERS * sizeof *p->layers);
    p->solid_top = malloc((size_t)cells * PORT_AUTOMAP_SOLIDS * sizeof(int));
    p->solid_bottom = malloc((size_t)cells * PORT_AUTOMAP_SOLIDS * sizeof(int));
    p->seen = malloc((size_t)cells);
    r.p = p;
    r.surface_y = malloc((size_t)cells * sizeof(int));
    r.surface_kind = malloc((size_t)cells);
    if (p->layers == NULL || p->solid_top == NULL || p->solid_bottom == NULL || p->seen == NULL ||
        r.surface_y == NULL || r.surface_kind == NULL) {
        free(r.surface_y);
        free(r.surface_kind);
        amap_plan_free(p);
        return -1;
    }
    for (c = 0; c < cells * PORT_AUTOMAP_LAYERS; c++) {
        p->layers[c].y = PORT_AUTOMAP_NO_Y;
        p->layers[c].kind = PORT_AUTOMAP_NONE;
        p->layers[c].flags = 0;
        p->layers[c].block = 0;
    }
    for (c = 0; c < cells * PORT_AUTOMAP_SOLIDS; c++) {
        p->solid_top[c] = p->solid_bottom[c] = PORT_AUTOMAP_NO_Y;
    }
    for (c = 0; c < cells; c++) {
        r.surface_y[c] = PORT_AUTOMAP_NO_Y;
    }
    memset(p->seen, 0, (size_t)cells); /* (the fog of war sets it: automap_fog.c amap_fog_apply) */
    for (i = 0; i < AMAP_RECORDS; i++) {
        const unsigned char *rec = records + i * AMAP_RECORD_BYTES;
        Part part;
        Place pl;

        if (!amap_record_valid(rec) || !part_of(&f, rec[0], &part)) {
            continue;
        }
        pl = place_of(rec);
        part_faces(&f, &part, &pl, i, raster_fn, &r);
    }
    /* the surfaces' kinds onto the floors under them; the walls onto the floors they rise from */
    p->min_y = PORT_AUTOMAP_NO_Y;
    p->max_y = -PORT_AUTOMAP_NO_Y;
    for (c = 0; c < cells; c++) {
        PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];
        const int *t = &p->solid_top[c * PORT_AUTOMAP_SOLIDS], *b = &p->solid_bottom[c * PORT_AUTOMAP_SOLIDS];

        for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
            int k;

            if (r.surface_y[c] != PORT_AUTOMAP_NO_Y && r.surface_y[c] <= l[n].y + MERGE_Y &&
                l[n].y - r.surface_y[c] <= SURFACE_DEPTH && l[n].kind == PORT_AUTOMAP_FLOOR) {
                l[n].kind = r.surface_kind[c];
            }
            for (k = 0; k < (int)(sizeof deadly_blocks / sizeof deadly_blocks[0]); k++) {
                if (deadly_blocks[k].area == area && l[n].block == deadly_blocks[k].block) {
                    l[n].kind = PORT_AUTOMAP_DEATH;
                }
            }
            for (k = 0; k < PORT_AUTOMAP_SOLIDS && t[k] != PORT_AUTOMAP_NO_Y; k++) {
                if (t[k] <= l[n].y - WALL_REACH && b[k] >= l[n].y - WALL_LOW) {
                    l[n].flags |= PORT_AUTOMAP_WALL;
                }
            }
            p->min_y = l[n].y < p->min_y ? l[n].y : p->min_y;
            p->max_y = l[n].y > p->max_y ? l[n].y : p->max_y;
        }
    }
    free(r.surface_y);
    free(r.surface_kind);
    amap_cover_hazards(p);
    p->layout = amap_layout_hash(area, records);
    amap_plan_changed(p);
    return 0;
}

void amap_plan_counts(const PortAutomapPlan *p, int *floor_cells, int *layers, int *wall_layers) {
    long cells = (long)p->width * p->height, c;
    int n;

    *floor_cells = *layers = *wall_layers = 0;
    for (c = 0; c < cells; c++) {
        const PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];
        int open = 0;

        for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
            (*layers)++;
            if (l[n].flags & PORT_AUTOMAP_WALL) {
                (*wall_layers)++;
            } else {
                open = 1;
            }
        }
        *floor_cells += open;
    }
}

/* ---- The doors (amap_plan_doors, docs/AUTOMAP.md "Doors keep the map's shape") ------------------------------------ */

int amap_plan_shut(const PortAutomapPlan *p, long cell, int n) {
    return p->shut != NULL && cell >= 0 && ((p->shut[cell] >> n) & 1);
}

/* the layer of plan q's cell under the middle of p's cell `cell` within MERGE_Y of y: -1 none */
static int layer_in(const PortAutomapPlan *q, const PortAutomapPlan *p, long cell, int y) {
    float x = p->x0 + ((float)(cell % p->width) + 0.5f) * PORT_AUTOMAP_CELL;
    float z = p->z0 + ((float)(cell / p->width) + 0.5f) * PORT_AUTOMAP_CELL;
    long c = amap_plan_cell(q, x, z);
    const PortAutomapLayer *l;
    int n;

    if (c < 0) {
        return -1;
    }
    l = &q->layers[c * PORT_AUTOMAP_LAYERS];
    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (abs(l[n].y - y) <= MERGE_Y) {
            return n;
        }
    }
    return -1;
}

/* the rank of layer n among the layers of its own block in the cell (the fog's bit: automap_fog.c layer_bit) */
static int block_rank(const PortAutomapLayer *l, int n) {
    int m, rank = 0;

    for (m = 0; m < n; m++) {
        rank += l[m].block == l[n].block;
    }
    return rank;
}

int amap_plan_doors(PortAutomapPlan *p, const PortAutomapPlan *now, const PortAutomapPlan *shut) {
    long cells, c;
    int n, room = 0;

    free(p->shut);
    free(p->alt);
    p->shut = NULL;
    p->alt = NULL;
    p->alt_count = 0;
    if (p->layers == NULL) {
        return -1;
    }
    cells = (long)p->width * p->height;
    if (now != NULL && now->layers != NULL) {
        int any = 0;

        p->shut = calloc((size_t)cells, 1);
        if (p->shut == NULL) {
            return -1;
        }
        for (c = 0; c < cells; c++) {
            const PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];

            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                if (layer_in(now, p, c, l[n].y) < 0) {
                    p->shut[c] |= (unsigned char)(1u << n);
                    any = 1;
                }
            }
        }
        if (!any) {
            free(p->shut);
            p->shut = NULL;
        }
    }
    if (shut != NULL && shut->layers != NULL) {
        for (c = 0; c < cells; c++) {
            const PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];

            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                float x = p->x0 + ((float)(c % p->width) + 0.5f) * PORT_AUTOMAP_CELL;
                float z = p->z0 + ((float)(c / p->width) + 0.5f) * PORT_AUTOMAP_CELL;
                long sc = amap_plan_cell(shut, x, z);
                int m = layer_in(shut, p, c, l[n].y), rank;
                const PortAutomapLayer *sl;

                if (m < 0) {
                    continue;
                }
                sl = &shut->layers[sc * PORT_AUTOMAP_LAYERS];
                rank = block_rank(sl, m);
                if (sl[m].block == l[n].block && rank == block_rank(l, n)) {
                    continue; /* (kept under the same bit either way) */
                }
                if (p->alt_count == room) {
                    PortAutomapAlt *more;

                    room = room == 0 ? 64 : room * 2;
                    more = realloc(p->alt, (size_t)room * sizeof *more);
                    if (more == NULL) {
                        return -1;
                    }
                    p->alt = more;
                }
                p->alt[p->alt_count].cell = (unsigned int)c;
                p->alt[p->alt_count].layer = (unsigned char)n;
                p->alt[p->alt_count].rank = (unsigned char)rank;
                p->alt[p->alt_count].block = sl[m].block;
                p->alt_count++;
            }
        }
    }
    return 0;
}

/* ---- A door's span (amap_door_span) ------------------------------------------------------------------------------
 * A shut door's map blocks have no floor in its doorway (the part swapped in when it opens has): on the plan a shut
 * door is a gap of three or four cells with no floor, between the floors of its two sides. The door stands in the gap
 * (its object's place is in it, often at the block's corner), across the way through it. An open door's doorway has
 * a floor: then the door spans the narrower open run through its place. */

#define SPAN_STEP 64.0f    /* the doorway is measured in steps of this */
#define SPAN_GAP 2048.0f   /* a side's floor at most this far from the door's place */
#define SPAN_REACH 4096.0f /* a run at most this far each way */
#define SPAN_CLIMB 1536    /* a floor this near the door's height is one of its sides' (a side may be a step up) */

/* the floor at (x, z) within SPAN_CLIMB of y (walls and all: a passage's edge cells have walls), nearest y; NO_Y */
static int floor_at(const PortAutomapPlan *p, float x, float z, int y) {
    long c = amap_plan_cell(p, x, z);
    const PortAutomapLayer *l;
    int n, best = PORT_AUTOMAP_NO_Y;

    if (c < 0) {
        return PORT_AUTOMAP_NO_Y;
    }
    l = &p->layers[c * PORT_AUTOMAP_LAYERS];
    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (amap_plan_shut(p, c, n)) {
            continue; /* (a shut door's doorway: no floor there now) */
        }
        if (abs(l[n].y - y) <= SPAN_CLIMB && (best == PORT_AUTOMAP_NO_Y || abs(l[n].y - y) < abs(best - y))) {
            best = l[n].y;
        }
    }
    return best;
}

/* how far the floor runs from (x, z) along (dx, dz) both ways, within SPAN_REACH, staying near the height y0 */
static float floor_run(const PortAutomapPlan *p, float x, float z, int y0, float dx, float dz, float *lo, float *hi) {
    float t;
    int y;

    for (t = 0.0f, y = y0; t + SPAN_STEP <= SPAN_REACH; t += SPAN_STEP) {
        int y2 = floor_at(p, x + dx * (t + SPAN_STEP), z + dz * (t + SPAN_STEP), y);

        if (y2 == PORT_AUTOMAP_NO_Y || abs(y2 - y) > 256) {
            break;
        }
        y = y2;
    }
    *hi = t;
    for (t = 0.0f, y = y0; t - SPAN_STEP >= -SPAN_REACH; t -= SPAN_STEP) {
        int y2 = floor_at(p, x + dx * (t - SPAN_STEP), z + dz * (t - SPAN_STEP), y);

        if (y2 == PORT_AUTOMAP_NO_Y || abs(y2 - y) > 256) {
            break;
        }
        y = y2;
    }
    *lo = t;
    return *hi - *lo;
}

/* the first floor from (x, z) along (dx, dz) within SPAN_GAP: its distance (and floor), or -1 */
static float side_floor(const PortAutomapPlan *p, float x, float z, int y, float dx, float dz, int *floor_y) {
    float t;

    for (t = SPAN_STEP; t <= SPAN_GAP; t += SPAN_STEP) {
        int f = floor_at(p, x + dx * t, z + dz * t, y);

        if (f != PORT_AUTOMAP_NO_Y) {
            *floor_y = f;
            return t;
        }
    }
    return -1.0f;
}

int amap_door_span(const PortAutomapPlan *p, float x, int y, float z, int yaw, AmapDoorSpan *out) {
    float h = (float)yaw * (6.2831853f / 4096.0f);
    float ax[2], az[2];
    int axis;

    if (p == NULL || p->layers == NULL || amap_plan_cell(p, x, z) < 0) {
        return -1;
    }
    /* the facing's line (cos h, sin h), and across it */
    ax[0] = cosf(h);
    az[0] = sinf(h);
    ax[1] = -az[0];
    az[1] = ax[0];
    if (floor_at(p, x, z, y) == PORT_AUTOMAP_NO_Y) {
        /* shut: the way through is the axis with a floor on both sides nearest (the gap's other axis runs along
         * the wall the door is set in, with no floor) */
        float best = 1e30f, near[2], far[2];
        int fy[2][2], pass = -1, a;

        for (a = 0; a < 2; a++) {
            near[a] = side_floor(p, x, z, y, ax[a], az[a], &fy[a][0]);
            far[a] = side_floor(p, x, z, y, -ax[a], -az[a], &fy[a][1]);
            if (near[a] > 0.0f && far[a] > 0.0f && near[a] + far[a] < best) {
                best = near[a] + far[a];
                pass = a;
            }
        }
        if (pass < 0) {
            return -1;
        }
        {
            /* the door: across the way through, in the gap's middle; as wide as the narrower of the two sides' floors
             * (the passage, not the room) at the gap's edges; its floor the side's nearer the door's own height */
            int across = 1 - pass, k;
            float mid = 0.5f * (near[pass] - far[pass]), width = 1e30f, centre = 0.0f;
            float cx = x + ax[pass] * mid, cz = z + az[pass] * mid;

            for (k = 0; k < 2; k++) {
                float t = k == 0 ? near[pass] : -far[pass], lo, hi, w;
                float sx = x + ax[pass] * t, sz = z + az[pass] * t;

                w = floor_run(p, sx, sz, fy[pass][k], ax[across], az[across], &lo, &hi);
                if (w < width) {
                    width = w;
                    /* (its middle, as an offset across from the door's line through (cx, cz)) */
                    centre = 0.5f * (lo + hi) + (sx - cx) * ax[across] + (sz - cz) * az[across];
                }
            }
            out->x = cx + ax[across] * centre;
            out->z = cz + az[across] * centre;
            out->y = abs(fy[pass][0] - y) <= abs(fy[pass][1] - y) ? fy[pass][0] : fy[pass][1];
            out->angle = h + (across == 0 ? 0.0f : 1.5707963f);
            out->length = width + SPAN_STEP;
            out->turned = across;
            out->shut = 1;
        }
        return 0;
    }
    /* open: the narrower floor run through its place is across the doorway */
    {
        float lo[2], hi[2], w[2];
        int f = floor_at(p, x, z, y);

        for (axis = 0; axis < 2; axis++) {
            w[axis] = floor_run(p, x, z, f, ax[axis], az[axis], &lo[axis], &hi[axis]);
        }
        axis = w[0] <= w[1] ? 0 : 1;
        out->x = x + ax[axis] * 0.5f * (lo[axis] + hi[axis]);
        out->z = z + az[axis] * 0.5f * (lo[axis] + hi[axis]);
        out->y = f;
        out->angle = h + (axis == 0 ? 0.0f : 1.5707963f);
        out->length = w[axis] + SPAN_STEP;
        out->turned = axis;
        out->shut = 0;
    }
    return 0;
}

/* ---- The stair under the player (amap_stair_span) ----------------------------------------------------------- */
static int stair_floor(const PortAutomapPlan *p, long cell, int n, int all) {
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS + n];

    return !(l->flags & PORT_AUTOMAP_FAR) && l->kind != PORT_AUTOMAP_DEATH &&
           (all || (p->seen != NULL && (p->seen[cell] & (1u << n))));
}

/* a floor that slopes: one 2 cells or nearer along x or z differs from it by more than the flat and at most a step */
static int stair_slopes(const PortAutomapPlan *p, long cell, int n, int all) {
    static const int di[4] = { 1, -1, 0, 0 }, dj[4] = { 0, 0, 1, -1 };
    int i = (int)(cell % p->width), j = (int)(cell / p->width), y = p->layers[cell * PORT_AUTOMAP_LAYERS + n].y;
    int k, d, m;

    for (k = 0; k < 4; k++) {
        for (d = 1; d <= 2; d++) {
            int ii = i + di[k] * d, jj = j + dj[k] * d;
            long o;

            if (ii < 0 || jj < 0 || ii >= p->width || jj >= p->height) {
                break;
            }
            o = (long)jj * p->width + ii;
            for (m = 0; m < PORT_AUTOMAP_LAYERS && p->layers[o * PORT_AUTOMAP_LAYERS + m].y != PORT_AUTOMAP_NO_Y; m++) {
                int dy = abs(p->layers[o * PORT_AUTOMAP_LAYERS + m].y - y);

                if (dy > AMAP_STAIR_FLAT && dy <= AMAP_STAIR_STEP && stair_floor(p, o, m, all)) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

int amap_stair_span(const PortAutomapPlan *p, long cell, int y, int all, unsigned char *mask, int *lo, int *hi) {
    static const int di[4] = { 1, -1, 0, 0 }, dj[4] = { 0, 0, 1, -1 };
    size_t total;
    unsigned char *in;
    unsigned int *todo;
    int count = 0, top = 0, low = PORT_AUTOMAP_NO_Y, high = PORT_AUTOMAP_NO_Y, si, sj, a, b, k, n;

    if (p == NULL || p->layers == NULL || cell < 0 || cell >= (long)p->width * p->height) {
        return 0;
    }
    total = (size_t)p->width * p->height * PORT_AUTOMAP_LAYERS;
    in = calloc(total, 1);
    todo = malloc(total * sizeof *todo);
    if (in == NULL || todo == NULL) {
        free(in);
        free(todo);
        return 0;
    }
    si = (int)(cell % p->width);
    sj = (int)(cell / p->width);
    for (b = -1; b <= 1; b++) { /* (his floor: in his cell or one beside it, a step or less from his height: down a
                                 * step his height lags behind the floor's) */
        for (a = -1; a <= 1; a++) {
            long c;

            if (si + a < 0 || sj + b < 0 || si + a >= p->width || sj + b >= p->height) {
                continue;
            }
            c = (long)(sj + b) * p->width + si + a;
            for (n = 0; n < PORT_AUTOMAP_LAYERS && p->layers[c * PORT_AUTOMAP_LAYERS + n].y != PORT_AUTOMAP_NO_Y; n++) {
                if (abs(p->layers[c * PORT_AUTOMAP_LAYERS + n].y - y) <= AMAP_STAIR_STEP && stair_floor(p, c, n, all) &&
                    stair_slopes(p, c, n, all)) {
                    in[c * PORT_AUTOMAP_LAYERS + n] = 1;
                    todo[top++] = (unsigned int)(c * PORT_AUTOMAP_LAYERS + n);
                }
            }
        }
    }
    while (top > 0) {
        unsigned int node = todo[--top];
        long c = (long)(node / PORT_AUTOMAP_LAYERS);
        int ly = p->layers[node].y, i = (int)(c % p->width), j = (int)(c / p->width);

        count++;
        low = low == PORT_AUTOMAP_NO_Y || ly < low ? ly : low;
        high = high == PORT_AUTOMAP_NO_Y || ly > high ? ly : high;
        if (p->layers[node].flags & PORT_AUTOMAP_WALL) {
            continue; /* (a wall is reached, not crossed: the view's slice) */
        }
        for (k = 0; k < 4; k++) {
            int ii = i + di[k], jj = j + dj[k];
            long o;

            if (ii < 0 || jj < 0 || ii >= p->width || jj >= p->height) {
                continue;
            }
            o = (long)jj * p->width + ii;
            for (n = 0; n < PORT_AUTOMAP_LAYERS && p->layers[o * PORT_AUTOMAP_LAYERS + n].y != PORT_AUTOMAP_NO_Y; n++) {
                size_t to = (size_t)o * PORT_AUTOMAP_LAYERS + n;
                int my = p->layers[to].y;

                if (in[to] || abs(my - ly) > AMAP_STAIR_STEP || abs(my - y) > AMAP_STAIR_REACH ||
                    !stair_floor(p, o, n, all) || !stair_slopes(p, o, n, all)) {
                    continue;
                }
                in[to] = 1;
                todo[top++] = (unsigned int)to;
            }
        }
    }
    free(todo);
    if (count == 0 || high - low < AMAP_STAIR_SPAN) {
        free(in);
        return 0;
    }
    if (mask != NULL) {
        memcpy(mask, in, total);
    }
    free(in);
    *lo = low;
    *hi = high;
    return count;
}
