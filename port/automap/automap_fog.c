/*
 * The automap's fog of war (port/automap/automap_fog.h, docs/AUTOMAP.md "The fog of war"). Pure code.
 *
 * The rays follow KF4 holyland's automap (game/automap.c `reveal` there), on Shadow Tower's plan: a cell keeps up
 * to 4 floors and 4 wall spans.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "automap_fog.h"
#include "automap_plan.h"

#define CELL PORT_AUTOMAP_CELL
#define LAYERS PORT_AUTOMAP_LAYERS
#define SOLIDS PORT_AUTOMAP_SOLIDS
#define NO_Y PORT_AUTOMAP_NO_Y

#define RAYS 720       /* a ray every half degree: at 6 blocks (96 cells) they are 0.85 cells apart */
#define CLIMB 400      /* a step a ray takes from one cell to the next (the view's levels: automap_view.cpp) */
#define WALL_LOW 600   /* a wall span with no floor stops a ray when it rises this far over the ray's floor */
#define WALL_HIGH 1200 /* ... and starts lower than this over it (the plan's wall rule, automap_plan.c) */
#define AIR_CELLS 3    /* cells a ray goes on over a drop or nothing */
#define START_NEAR 400 /* the player's floor: within this of his feet, else the nearest within START_FAR */
#define START_FAR 2400
#define WALK_NEAR 300
#define AMAP_NO_AREA 255 /* a trail point's: in no area there is */

/* ---- The store ------------------------------------------------------------------------------------------------ */

void amap_fog_clear(AmapFog *fog) {
    int a;

    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        free(fog->area[a]);
        fog->area[a] = NULL;
    }
    free(fog->trail);
    fog->trail = NULL;
    fog->trail_first = fog->trail_count = 0;
    fog->distance = 0;
    fog->last_valid = 0;
    fog->carry = 0.0f;
}

int amap_fog_empty(const AmapFog *fog) {
    int a;

    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        if (fog->area[a] != NULL) {
            return 0;
        }
    }
    return 1;
}

static unsigned char *area_bits(AmapFog *fog, int area, int create) {
    if (area < 0 || area >= AMAP_FOG_AREAS) {
        return NULL;
    }
    if (fog->area[area] == NULL && create) {
        fog->area[area] = calloc(1, AMAP_FOG_AREA_BYTES);
    }
    return fog->area[area];
}

int amap_fog_count(const AmapFog *fog, int area, int walked) {
    const unsigned char *a = area >= 0 && area < AMAP_FOG_AREAS ? fog->area[area] : NULL;
    int b, k, n = 0;

    if (a == NULL) {
        return 0;
    }
    for (b = 0; b < AMAP_FOG_BLOCKS; b++) {
        for (k = 0; k < AMAP_FOG_BLOCK_BYTES; k++) {
            n += (a[b * AMAP_FOG_BLOCK_BYTES + k] & (walked ? AMAP_FOG_WALKED : AMAP_FOG_SEEN)) != 0;
        }
    }
    return n;
}

/* the cell of plan cell (i, j) in the frame of `block` (its origin, the centre: cell_x << 12, cell_z << 12):
 * lj * 16 + li; -1 when the block is not a valid record */
static int block_cell(const PortAutomapPlan *p, const unsigned char *records, int block, int i, int j) {
    const unsigned char *rec;
    float wx, wz;
    int li, lj;

    if (block < 0 || block >= AMAP_FOG_BLOCKS) {
        return -1;
    }
    rec = records + block * AMAP_RECORD_BYTES;
    if (!amap_record_valid(rec)) {
        return -1;
    }
    wx = p->x0 + ((float)i + 0.5f) * CELL;
    wz = p->z0 + ((float)j + 0.5f) * CELL;
    li = (int)floorf((wx - (float)(rec[8] << 12) + 2048.0f) / CELL);
    lj = (int)floorf((wz - (float)(rec[10] << 12) + 2048.0f) / CELL);
    li = li < 0 ? 0 : li >= AMAP_FOG_BLOCK_CELLS ? AMAP_FOG_BLOCK_CELLS - 1 : li;
    lj = lj < 0 ? 0 : lj >= AMAP_FOG_BLOCK_CELLS ? AMAP_FOG_BLOCK_CELLS - 1 : lj;
    return lj * AMAP_FOG_BLOCK_CELLS + li;
}

/* the bit of layer n of plan cell (i, j) in the frame of its block: the offset of the cell's byte in the area's fog
 * and the layer's seen bit there (its walked bit is that << 4): the n-th floor of that block in the cell, from the
 * highest (the layers are kept from the highest). -1 when the block is not a valid record */
static int layer_bit(const PortAutomapPlan *p, const unsigned char *records, int i, int j, int n, unsigned char *mask) {
    const PortAutomapLayer *l = &p->layers[((size_t)j * p->width + i) * LAYERS];
    int k = block_cell(p, records, l[n].block, i, j), m, rank = 0;

    if (k < 0) {
        return -1;
    }
    for (m = 0; m < n; m++) {
        rank += l[m].block == l[n].block;
    }
    *mask = (unsigned char)(1u << rank);
    return l[n].block * AMAP_FOG_BLOCK_BYTES + k;
}

void amap_fog_apply(const AmapFog *fog, PortAutomapPlan *p, const unsigned char *records) {
    const unsigned char *a = p->area >= 0 && p->area < AMAP_FOG_AREAS ? fog->area[p->area] : NULL;
    int i, j, n, k;

    if (p->layers == NULL) {
        return;
    }
    for (j = 0; j < p->height; j++) {
        for (i = 0; i < p->width; i++) {
            size_t cell = (size_t)j * p->width + i;
            PortAutomapLayer *l = &p->layers[cell * LAYERS];

            p->seen[cell] = 0;
            for (n = 0; n < LAYERS && l[n].y != NO_Y; n++) {
                unsigned char mask;
                int at;

                l[n].flags &= (unsigned char)~PORT_AUTOMAP_WALKED;
                if (a == NULL || (at = layer_bit(p, records, i, j, n, &mask)) < 0) {
                    continue;
                }
                if (a[at] & mask) {
                    p->seen[cell] |= (unsigned char)(1u << n);
                }
                if (a[at] & (mask << 4)) {
                    l[n].flags |= PORT_AUTOMAP_WALKED;
                }
            }
        }
    }
    /* the floors the fog may hold under another block (saved with the doors shut: amap_plan_doors): either counts */
    for (k = 0; a != NULL && k < p->alt_count; k++) {
        const PortAutomapAlt *alt = &p->alt[k];
        int cell_k = block_cell(p, records, alt->block, (int)(alt->cell % (unsigned int)p->width),
            (int)(alt->cell / (unsigned int)p->width));
        unsigned char mask = (unsigned char)(1u << alt->rank);
        size_t at;

        if (cell_k < 0 || alt->rank >= 4) {
            continue;
        }
        at = (size_t)alt->block * AMAP_FOG_BLOCK_BYTES + (size_t)cell_k;
        if (a[at] & mask) {
            p->seen[alt->cell] |= (unsigned char)(1u << alt->layer);
        }
        if (a[at] & (mask << 4)) {
            p->layers[(size_t)alt->cell * LAYERS + alt->layer].flags |= PORT_AUTOMAP_WALKED;
        }
    }
    amap_plan_changed(p);
}

/* whether the plan has a floor at (x, z) within `near` of y */
static int plan_floor_near(const PortAutomapPlan *p, float x, int y, float z, int near) {
    long c = amap_plan_cell(p, x, z);
    int n;

    for (n = 0; c >= 0 && n < LAYERS && p->layers[c * LAYERS + n].y != NO_Y; n++) {
        if (abs(p->layers[c * LAYERS + n].y - y) <= near) {
            return 1;
        }
    }
    return 0;
}

int amap_fog_walked_near(const AmapFog *fog, int area, const unsigned char *records, const PortAutomapPlan *plan,
    float x, int y, float z, float reach) {
    const unsigned char *a = area >= 0 && area < AMAP_FOG_AREAS ? fog->area[area] : NULL;
    int b;

    if (a == NULL || records == NULL) {
        return 0;
    }
    for (b = 0; b < AMAP_FOG_BLOCKS; b++) {
        const unsigned char *rec = records + b * AMAP_RECORD_BYTES, *cells = a + b * AMAP_FOG_BLOCK_BYTES;
        float ox, oz;
        int oy, li, lj;

        if (!amap_record_valid(rec)) {
            continue;
        }
        ox = (float)(rec[8] << 12) - 2048.0f; /* (the block's corner: its frame's cell 0, 0) */
        oz = (float)(rec[10] << 12) - 2048.0f;
        oy = (rec[9] << 12) + (rec[11] - 128) * 128;
        if (abs(oy - y) > 4096 || x + reach < ox || x - reach >= ox + 4096.0f || z + reach < oz ||
            z - reach >= oz + 4096.0f) {
            continue;
        }
        for (lj = 0; lj < AMAP_FOG_BLOCK_CELLS; lj++) {
            for (li = 0; li < AMAP_FOG_BLOCK_CELLS; li++) {
                float cx = ox + ((float)li + 0.5f) * CELL, cz = oz + ((float)lj + 0.5f) * CELL;
                int k = lj * AMAP_FOG_BLOCK_CELLS + li;

                if ((cx - x) * (cx - x) + (cz - z) * (cz - z) <= reach * reach && (cells[k] & AMAP_FOG_WALKED) &&
                    (plan == NULL || plan->layers == NULL || !plan_floor_near(plan, cx, y, cz, 2000))) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

int amap_fog_walked_across(const AmapFog *fog, int area, const unsigned char *records, float x, int y, float z,
    float angle, float reach, float side) {
    const unsigned char *a = area >= 0 && area < AMAP_FOG_AREAS ? fog->area[area] : NULL;
    float nx = -sinf(angle), nz = cosf(angle); /* (across the line: the way through) */
    int b, sides = 0;

    if (a == NULL || records == NULL) {
        return 0;
    }
    for (b = 0; b < AMAP_FOG_BLOCKS && sides != 3; b++) {
        const unsigned char *rec = records + b * AMAP_RECORD_BYTES, *cells = a + b * AMAP_FOG_BLOCK_BYTES;
        float ox, oz;
        int oy, li, lj;

        if (!amap_record_valid(rec)) {
            continue;
        }
        ox = (float)(rec[8] << 12) - 2048.0f; /* (the block's corner: its frame's cell 0, 0) */
        oz = (float)(rec[10] << 12) - 2048.0f;
        oy = (rec[9] << 12) + (rec[11] - 128) * 128;
        if (abs(oy - y) > 4096 || x + reach < ox || x - reach >= ox + 4096.0f || z + reach < oz ||
            z - reach >= oz + 4096.0f) {
            continue;
        }
        for (lj = 0; lj < AMAP_FOG_BLOCK_CELLS; lj++) {
            for (li = 0; li < AMAP_FOG_BLOCK_CELLS; li++) {
                float cx = ox + ((float)li + 0.5f) * CELL, cz = oz + ((float)lj + 0.5f) * CELL;
                float d = (cx - x) * nx + (cz - z) * nz;

                if (!(cells[lj * AMAP_FOG_BLOCK_CELLS + li] & AMAP_FOG_WALKED) ||
                    (cx - x) * (cx - x) + (cz - z) * (cz - z) > reach * reach) {
                    continue;
                }
                sides |= d > side ? 1 : d < -side ? 2 : 0;
            }
        }
    }
    return sides == 3;
}

/* ---- Revealing ------------------------------------------------------------------------------------------------ */

typedef struct {
    AmapFog *fog;
    PortAutomapPlan *p;
    const unsigned char *records;
    unsigned char *bits;
    int changed;
} Reveal;

static const PortAutomapLayer *cell_layers(const PortAutomapPlan *p, int i, int j) {
    return &p->layers[((size_t)j * p->width + i) * LAYERS];
}

/* the layer of cell (i, j) within `reach` of height y, the nearest: -1 none */
static int layer_near(const PortAutomapPlan *p, int i, int j, int y, int reach) {
    const PortAutomapLayer *l = cell_layers(p, i, j);
    int n, best = -1, best_d = reach + 1;

    for (n = 0; n < LAYERS && l[n].y != NO_Y; n++) {
        int d = abs(l[n].y - y);

        if (d < best_d) {
            best = n;
            best_d = d;
        }
    }
    return best;
}

static void reveal_bit(Reveal *r, int i, int j, int n) {
    size_t cell = (size_t)j * r->p->width + i;
    unsigned char mask;
    int at;

    if (r->p->seen[cell] & (1u << n)) {
        return;
    }
    r->p->seen[cell] |= (unsigned char)(1u << n);
    r->changed = 1;
    if (r->bits != NULL && (at = layer_bit(r->p, r->records, i, j, n, &mask)) >= 0) {
        r->bits[at] |= mask;
    }
}

/* a wall span in the cell, with no floor, that stands in the way at floor height y */
static int wall_at(const PortAutomapPlan *p, size_t cell, int y) {
    int s;

    for (s = 0; s < SOLIDS && p->solid_top[cell * SOLIDS + s] != NO_Y; s++) {
        if (p->solid_top[cell * SOLIDS + s] < y - WALL_LOW && p->solid_bottom[cell * SOLIDS + s] > y - WALL_HIGH) {
            return 1;
        }
    }
    return 0;
}

int amap_fog_reveal(AmapFog *fog, PortAutomapPlan *p, const unsigned char *records, float x, int y, float z,
    float reach, float vreach) {
    Reveal r = { fog, p, records, NULL, 0 };
    float ox, oz;
    int pi, pj, start, y0, di, dj, k, band;

    if (p->layers == NULL || p->width <= 0) {
        return 0;
    }
    ox = (x - p->x0) / CELL;
    oz = (z - p->z0) / CELL;
    pi = (int)floorf(ox);
    pj = (int)floorf(oz);
    if (pi < 0 || pj < 0 || pi >= p->width || pj >= p->height) {
        return 0;
    }
    start = layer_near(p, pi, pj, y, START_NEAR);
    if (start < 0) {
        start = layer_near(p, pi, pj, y, START_FAR); /* (on something the plan has not: a lift, an object) */
    }
    if (start < 0) {
        return 0;
    }
    r.bits = area_bits(fog, p->area, 1);
    y0 = cell_layers(p, pi, pj)[start].y;
    band = vreach < 0.0f ? 0 : vreach > 1e9f ? 1000000000 : (int)vreach; /* (up or down from his floor) */
    for (dj = -1; dj <= 1; dj++) {
        for (di = -1; di <= 1; di++) {
            int i = pi + di, j = pj + dj, n;

            if (i >= 0 && j >= 0 && i < p->width && j < p->height && (n = layer_near(p, i, j, y0, CLIMB)) >= 0 &&
                !amap_plan_shut(p, (long)j * p->width + i, n)) {
                reveal_bit(&r, i, j, n);
            }
        }
    }
    for (k = 0; k < RAYS; k++) {
        float angle = (float)k * 6.2831853f / RAYS;
        float dx = cosf(angle), dz = sinf(angle);
        int i = pi, j = pj, step_i = dx >= 0 ? 1 : -1, step_j = dz >= 0 ? 1 : -1;
        float td_i = fabsf(dx) < 1e-6f ? 1e30f : fabsf(1.0f / dx), td_j = fabsf(dz) < 1e-6f ? 1e30f : fabsf(1.0f / dz);
        float t_i = fabsf(dx) < 1e-6f ? 1e30f : ((dx > 0 ? (float)(i + 1) - ox : ox - (float)i) * td_i);
        float t_j = fabsf(dz) < 1e-6f ? 1e30f : ((dz > 0 ? (float)(j + 1) - oz : oz - (float)j) * td_j);
        float cells = reach / CELL;
        int ry = y0, air = 0;

        while ((t_i < t_j ? t_i : t_j) < cells) {
            const PortAutomapLayer *l;
            size_t cell;
            int n, m, below = -1;

            if (t_i < t_j) {
                i += step_i;
                t_i += td_i;
            } else {
                j += step_j;
                t_j += td_j;
            }
            if (i < 0 || j < 0 || i >= p->width || j >= p->height) {
                break;
            }
            l = cell_layers(p, i, j);
            cell = (size_t)j * p->width + i;
            n = layer_near(p, i, j, ry, CLIMB);
            if (n >= 0 && abs(l[n].y - y0) > band) {
                break; /* a ramp or stair has taken the floor out of the vertical reach: what is further is further */
            }
            if (n >= 0 && amap_plan_shut(p, (long)cell, n)) {
                break; /* a shut door's doorway (the plan is built with the doors open): nothing seen through it */
            }
            if (n >= 0) {
                /* the floor goes on (or, after a gap, starts again at the height the ray goes) */
                reveal_bit(&r, i, j, n);
                if (l[n].flags & PORT_AUTOMAP_WALL) {
                    break;
                }
                if (air == 0) {
                    ry = l[n].y;
                }
                air = 0;
                continue;
            }
            if (wall_at(p, cell, ry)) {
                break;
            }
            /* off a ledge: the floor below is seen; the ray goes on at its own height, over it */
            for (m = 0; m < LAYERS && l[m].y != NO_Y; m++) {
                if (l[m].y > ry && below < 0) {
                    below = m;
                }
            }
            if (below >= 0 && l[below].y - y0 <= band && !amap_plan_shut(p, (long)cell, below)) {
                reveal_bit(&r, i, j, below); /* (the floor below, when it is within the vertical reach) */
            }
            if (++air > AIR_CELLS) {
                break;
            }
        }
    }
    if (r.changed) {
        amap_plan_changed(p);
    }
    return r.changed;
}

/* ---- The trail ------------------------------------------------------------------------------------------------ */

static AmapTrailPoint *trail_at(const AmapFog *fog, unsigned int k) { /* k: 0 the oldest */
    return &fog->trail[(fog->trail_first + k) % AMAP_TRAIL_MAX];
}

static void trail_push(AmapFog *fog, int area, int block, int cell) {
    AmapTrailPoint *t;

    if (fog->trail == NULL && (fog->trail = malloc(AMAP_TRAIL_MAX * sizeof *fog->trail)) == NULL) {
        return;
    }
    if (fog->trail_count > 0) {
        t = trail_at(fog, fog->trail_count - 1);
        if (t->area == area && t->block == block && t->cell == cell) {
            t->distance = fog->distance; /* (still in it: it stays the trail's head) */
            return;
        }
    }
    if (fog->trail_count == AMAP_TRAIL_MAX) {
        fog->trail_first = (fog->trail_first + 1) % AMAP_TRAIL_MAX;
        fog->trail_count--;
    }
    t = trail_at(fog, fog->trail_count++);
    t->area = (unsigned char)area;
    t->block = (unsigned short)block;
    t->cell = (unsigned char)cell;
    t->distance = fog->distance;
}

/* the odometer: the move since the last walk, along the floor, unless it is a jump or another area */
static void odometer(AmapFog *fog, int area, float x, float z) {
    if (fog->last_valid && fog->last_area == area) {
        float d = sqrtf((x - fog->last_x) * (x - fog->last_x) + (z - fog->last_z) * (z - fog->last_z));

        if (d <= AMAP_TRAIL_JUMP) {
            unsigned int whole;

            fog->carry += d;
            whole = (unsigned int)fog->carry;
            fog->distance += whole;
            fog->carry -= (float)whole;
        }
    }
    fog->last_valid = 1;
    fog->last_area = area;
    fog->last_x = x;
    fog->last_z = z;
}

int amap_fog_trail_count(const AmapFog *fog, int area) {
    unsigned int k;
    int n = 0;

    for (k = 0; k < fog->trail_count; k++) {
        n += area < 0 || trail_at(fog, k)->area == area;
    }
    return n;
}

int amap_fog_trail_cells(const AmapFog *fog, const PortAutomapPlan *p, const unsigned char *records, int steps,
    AmapTrailCell *out, int max) {
    unsigned int k, span;
    int n = 0;

    if (p->layers == NULL || records == NULL || steps <= 0 || fog->trail_count == 0) {
        return 0;
    }
    span = (unsigned int)steps * AMAP_TRAIL_STEP;
    for (k = fog->trail_count; k-- > 0 && n < max;) {
        const AmapTrailPoint *t = trail_at(fog, k);
        unsigned int age = fog->distance - t->distance;
        const unsigned char *rec;
        const PortAutomapLayer *l;
        unsigned char layers = 0;
        long cell;
        int m;

        if (age > span) {
            break; /* (older ones are further back) */
        }
        if (t->area != p->area || t->block >= AMAP_FOG_BLOCKS) {
            continue;
        }
        rec = records + t->block * AMAP_RECORD_BYTES;
        if (!amap_record_valid(rec)) {
            continue;
        }
        cell = amap_plan_cell(p,
            (float)(rec[8] << 12) - 2048.0f + ((float)(t->cell % AMAP_FOG_BLOCK_CELLS) + 0.5f) * CELL,
            (float)(rec[10] << 12) - 2048.0f + ((float)(t->cell / AMAP_FOG_BLOCK_CELLS) + 0.5f) * CELL);
        if (cell < 0) {
            continue;
        }
        l = &p->layers[cell * LAYERS];
        for (m = 0; m < LAYERS && l[m].y != NO_Y; m++) {
            if (l[m].block == t->block) {
                layers |= (unsigned char)(1u << m);
            }
        }
        if (layers == 0) {
            continue;
        }
        out[n].cell = (int)cell;
        out[n].layers = layers;
        out[n].strength = 1.0f - (float)age / (float)span;
        n++;
    }
    return n;
}

/* ---- Walking -------------------------------------------------------------------------------------------------- */

int amap_fog_walk(AmapFog *fog, PortAutomapPlan *p, const unsigned char *records, float x, int y, float z) {
    int i, j, n, at, k;
    unsigned char mask, *bits;
    PortAutomapLayer *l;

    if (p->layers == NULL) {
        return 0;
    }
    odometer(fog, p->area, x, z);
    i = (int)floorf((x - p->x0) / CELL);
    j = (int)floorf((z - p->z0) / CELL);
    if (i < 0 || j < 0 || i >= p->width || j >= p->height || (n = layer_near(p, i, j, y, WALK_NEAR)) < 0) {
        return 0;
    }
    l = &p->layers[((size_t)j * p->width + i) * LAYERS + n];
    if ((k = block_cell(p, records, l->block, i, j)) >= 0) { /* (the trail keeps the cell, whatever floor) */
        trail_push(fog, p->area, l->block, k);
    }
    if (l->flags & PORT_AUTOMAP_WALKED) {
        return 0;
    }
    l->flags |= PORT_AUTOMAP_WALKED;
    amap_plan_changed(p);
    bits = area_bits(fog, p->area, 1);
    if (bits != NULL && (at = layer_bit(p, records, i, j, n, &mask)) >= 0) {
        bits[at] |= (unsigned char)(mask << 4);
    }
    return 1;
}

/* ---- The file form -------------------------------------------------------------------------------------------- */

static void put32(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static unsigned int get32(const unsigned char *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

/* run-length packing: a byte c < 128 is followed by c + 1 bytes as they are; c >= 128 by one byte repeated
 * c - 125 times (3 to 130). out has room for n + n / 128 + 2 bytes */
static size_t pack(const unsigned char *in, size_t n, unsigned char *out) {
    size_t at = 0, o = 0;

    while (at < n) {
        size_t run = 1;

        while (at + run < n && run < 130 && in[at + run] == in[at]) {
            run++;
        }
        if (run >= 3) {
            out[o++] = (unsigned char)(run + 125);
            out[o++] = in[at];
            at += run;
        } else {
            size_t lit = 0;

            while (at + lit < n && lit < 128) {
                if (at + lit + 2 < n && in[at + lit] == in[at + lit + 1] && in[at + lit] == in[at + lit + 2]) {
                    break;
                }
                lit++;
            }
            out[o++] = (unsigned char)(lit - 1);
            memcpy(out + o, in + at, lit);
            o += lit;
            at += lit;
        }
    }
    return o;
}

static int unpack(const unsigned char *in, size_t n, unsigned char *out, size_t want) {
    size_t at = 0, o = 0;

    while (at < n) {
        unsigned int c = in[at++];

        if (c < 128) {
            if (at + c + 1 > n || o + c + 1 > want) {
                return -1;
            }
            memcpy(out + o, in + at, c + 1);
            at += c + 1;
            o += c + 1;
        } else {
            if (at >= n || o + (c - 125) > want) {
                return -1;
            }
            memset(out + o, in[at++], c - 125);
            o += c - 125;
        }
    }
    return o == want ? 0 : -1;
}

/* ---- The names of areas, at the file's end ---- */

static const char *name_of(const AmapFog *fog, const AmapAreaNames *names, int area) {
    const char *key = names != NULL && fog->area[area] != NULL ? names->key(area) : "";

    return strlen(key) < AMAP_AREA_KEY_MAX ? key : "";
}

/* how many areas seen have one, and the bytes that all take */
static unsigned int count_names(const AmapFog *fog, const AmapAreaNames *names, size_t *bytes) {
    unsigned int count = 0;
    int a;

    *bytes = 0;
    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        const size_t length = strlen(name_of(fog, names, a));

        count += length != 0;
        *bytes += length != 0 ? 8 + length : 0;
    }
    return count;
}

static size_t write_names(const AmapFog *fog, const AmapAreaNames *names, unsigned int count, unsigned char *out) {
    size_t o = 4;
    int a;

    put32(out, count);
    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        const char *key = name_of(fog, names, a);
        const size_t length = strlen(key);

        if (length != 0) {
            put32(out + o, (unsigned int)a);
            put32(out + o + 4, (unsigned int)length);
            memcpy(out + o + 8, key, length);
            o += 8 + length;
        }
    }
    return o;
}

/* fills `to`, by the area's number in the file, with its number now (-1 not there): 0, or -1 when these are no names */
static int read_names(const AmapAreaNames *names, const unsigned char *data, size_t size, int *to) {
    size_t at = 4;
    unsigned int count, k;

    if (size < 4) {
        return -1;
    }
    count = get32(data);
    for (k = 0; k < count; k++) {
        char key[AMAP_AREA_KEY_MAX];
        unsigned int area, length;

        if (size - at < 8) {
            return -1;
        }
        area = get32(data + at);
        length = get32(data + at + 4);
        at += 8;
        if (area >= AMAP_FOG_AREAS || length >= AMAP_AREA_KEY_MAX || length > size - at) {
            return -1;
        }
        memcpy(key, data + at, length);
        key[length] = 0;
        at += length;
        to[area] = names != NULL ? names->number(key) : -1;
        if (to[area] >= AMAP_FOG_AREAS) {
            to[area] = -1;
        }
    }
    return at == size ? 0 : -1;
}

/* gives the areas of a file their numbers of now; those of an area that is not there are let go */
static void renumber(AmapFog *fog, const int *to) {
    unsigned char *old[AMAP_FOG_AREAS];
    unsigned int k;
    int a;

    memcpy(old, fog->area, sizeof old);
    memset(fog->area, 0, sizeof fog->area);
    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        if (to[a] >= 0 && fog->area[to[a]] == NULL) {
            fog->area[to[a]] = old[a];
        } else {
            free(old[a]);
        }
    }
    for (k = 0; k < fog->trail_count; k++) {
        AmapTrailPoint *t = &fog->trail[k];

        t->area = t->area < AMAP_FOG_AREAS && to[t->area] >= 0 ? (unsigned char)to[t->area] : AMAP_NO_AREA;
    }
}

size_t amap_fog_serialize(const AmapFog *fog, const AmapAreaNames *names, unsigned char **out) {
    size_t names_bytes;
    const unsigned int named = count_names(fog, names, &names_bytes);
    size_t room = 16 + 4 + names_bytes, o;
    unsigned int count = 0;
    unsigned char *buf;
    int a;

    unsigned int first = 0, k, kept;

    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        if (fog->area[a] != NULL) {
            room += 8 + AMAP_FOG_AREA_BYTES + AMAP_FOG_AREA_BYTES / 128 + 2;
        }
    }
    /* the trail's points within the longest Recent trail */
    while (first < fog->trail_count &&
           fog->distance - trail_at(fog, first)->distance > (unsigned int)AMAP_TRAIL_STEPS_MAX * AMAP_TRAIL_STEP) {
        first++;
    }
    kept = fog->trail_count - first;
    room += 8 + (size_t)kept * 8;
    buf = malloc(room);
    *out = buf;
    if (buf == NULL) {
        return 0;
    }
    memcpy(buf, AMAP_FOG_MAGIC, 8);
    put32(buf + 8, named != 0 ? AMAP_FOG_NAMED_VERSION : AMAP_FOG_VERSION);
    o = 16;
    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        size_t n;

        if (fog->area[a] == NULL) {
            continue;
        }
        n = pack(fog->area[a], AMAP_FOG_AREA_BYTES, buf + o + 8);
        put32(buf + o, (unsigned int)a);
        put32(buf + o + 4, (unsigned int)n);
        o += 8 + n;
        count++;
    }
    put32(buf + 12, count);
    put32(buf + o, fog->distance);
    put32(buf + o + 4, kept);
    o += 8;
    for (k = first; k < fog->trail_count; k++) {
        const AmapTrailPoint *t = trail_at(fog, k);

        buf[o] = (unsigned char)t->block;
        buf[o + 1] = (unsigned char)(t->block >> 8);
        buf[o + 2] = t->cell;
        buf[o + 3] = t->area;
        put32(buf + o + 4, t->distance);
        o += 8;
    }
    if (named != 0) {
        o += write_names(fog, names, named, buf + o);
    }
    return o;
}

/* a version 1 or 2 area (a bit per cell for seen, then per cell for walked, whatever floor of the block) into the
 * form of version 3: a cell seen (walked) there has all its block's floors seen (walked), as the old fog showed them */
static int unpack_old(const unsigned char *in, size_t n, unsigned char *out) {
    unsigned char *old = malloc(AMAP_FOG_OLD_AREA_BYTES);
    int b, k;

    if (old == NULL || unpack(in, n, old, AMAP_FOG_OLD_AREA_BYTES) != 0) {
        free(old);
        return -1;
    }
    for (b = 0; b < AMAP_FOG_BLOCKS; b++) {
        const unsigned char *seen = old + b * AMAP_FOG_OLD_BLOCK_BYTES, *walked = seen + AMAP_FOG_OLD_BLOCK_BYTES / 2;

        for (k = 0; k < AMAP_FOG_BLOCK_CELLS * AMAP_FOG_BLOCK_CELLS; k++) {
            out[b * AMAP_FOG_BLOCK_BYTES + k] = (unsigned char)(((seen[k >> 3] >> (k & 7)) & 1 ? AMAP_FOG_SEEN : 0) |
                                                                ((walked[k >> 3] >> (k & 7)) & 1 ? AMAP_FOG_WALKED : 0));
        }
    }
    free(old);
    return 0;
}

int amap_fog_deserialize(AmapFog *fog, const AmapAreaNames *names, const unsigned char *data, size_t size) {
    int to[AMAP_FOG_AREAS];
    AmapFog got;
    unsigned int count, k, version;
    size_t at = 16;

    memset(&got, 0, sizeof got);
    if (size < 16 || memcmp(data, AMAP_FOG_MAGIC, 8) != 0 || (version = get32(data + 8)) < 1 ||
        version > AMAP_FOG_NAMED_VERSION) {
        return -1;
    }
    count = get32(data + 12);
    for (k = 0; k < count; k++) {
        unsigned int a, n;

        if (at + 8 > size) {
            amap_fog_clear(&got);
            return -1;
        }
        a = get32(data + at);
        n = get32(data + at + 4);
        at += 8;
        if (a >= AMAP_FOG_AREAS || got.area[a] != NULL || n > size - at ||
            (got.area[a] = malloc(AMAP_FOG_AREA_BYTES)) == NULL ||
            (version >= 3 ? unpack(data + at, n, got.area[a], AMAP_FOG_AREA_BYTES)
                          : unpack_old(data + at, n, got.area[a])) != 0) {
            amap_fog_clear(&got);
            return -1;
        }
        at += n;
    }
    if (version >= 2) {
        unsigned int points;

        if (size - at < 8 || (points = get32(data + at + 4)) > AMAP_TRAIL_MAX || (size - at - 8) / 8 < points) {
            amap_fog_clear(&got);
            return -1;
        }
        got.distance = get32(data + at);
        at += 8;
        if (points > 0 && (got.trail = malloc(AMAP_TRAIL_MAX * sizeof *got.trail)) == NULL) {
            amap_fog_clear(&got);
            return -1;
        }
        for (k = 0; k < points; k++, at += 8) {
            AmapTrailPoint *t = &got.trail[k];

            t->block = (unsigned short)(data[at] | data[at + 1] << 8);
            t->cell = data[at + 2];
            t->area = data[at + 3];
            t->distance = get32(data + at + 4);
        }
        got.trail_count = points;
    }
    for (k = 0; k < AMAP_FOG_AREAS; k++) {
        to[k] = (int)k;
    }
    if (version < AMAP_FOG_NAMED_VERSION ? at != size : read_names(names, data + at, size - at, to) != 0) {
        amap_fog_clear(&got);
        return -1;
    }
    renumber(&got, to);
    amap_fog_clear(fog);
    *fog = got;
    return 0;
}

unsigned long long amap_fog_hash(const unsigned char *data, size_t size) {
    unsigned long long h = 14695981039346656037ull;
    size_t k;

    for (k = 0; k < size; k++) {
        h = (h ^ data[k]) * 1099511628211ull;
    }
    return h;
}
