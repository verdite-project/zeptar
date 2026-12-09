/*
 * The automap's floor plan builder on synthetic collision parts (port/automap/automap_plan.c, docs/AUTOMAP.md
 * "Tests"): a room (a square floor with four walls), a ramp turned each of the four quarter turns, two floors one
 * above the other, a water surface, a stair riser that is no wall, the layout hash following a part swap, the stair under the player,
 * a bridge over lava (the lava under it covered, the rest exposed), and a door whose part swap changes its room (the
 * plan built with it open, its doorway marked while it is shut, the fog kept under either block).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_fog.h"
#include "automap_plan.h"

static int failures;

#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                      \
            printf(__VA_ARGS__);                                                                             \
            printf("\n");                                                                                    \
            failures++;                                                                                      \
        }                                                                                                    \
    } while (0)

/* ---- a collision file being written ------------------------------------------------------------------------ */
#define MAX_PARTS 8
#define MAX_VERTS 64
#define MAX_FACES 32

typedef struct {
    short v[MAX_VERTS][3];
    int nv;
    struct {
        unsigned short flags;
        int n;
        int v[4];
    } f[MAX_FACES];
    int nf;
} Part;

static Part parts[MAX_PARTS];
static int nparts;
static unsigned char file[65536];
static unsigned int file_size;

static int vert(Part *p, int x, int y, int z) {
    p->v[p->nv][0] = (short)x;
    p->v[p->nv][1] = (short)y;
    p->v[p->nv][2] = (short)z;
    return p->nv++;
}

/* a quad in the PS1's order (a b / c d: drawn a b c, b d c) */
static void quad(Part *p, unsigned short flags, int a, int b, int c, int d) {
    p->f[p->nf].flags = flags;
    p->f[p->nf].n = 4;
    p->f[p->nf].v[0] = a;
    p->f[p->nf].v[1] = b;
    p->f[p->nf].v[2] = c;
    p->f[p->nf].v[3] = d;
    p->nf++;
}

static void put16(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned int v) {
    put16(p, v & 0xffff);
    put16(p + 2, v >> 16);
}

/* the file: 12-byte header, the part headers, then each part's vertices and quads (no render faces) */
static void write_file(void) {
    unsigned int at = 12 + (unsigned int)nparts * 40; /* offsets count from 12 */
    int i, k, j;

    memset(file, 0, sizeof file);
    for (i = 0; i < nparts; i++) {
        Part *p = &parts[i];
        unsigned char *h = file + 12 + i * 40;
        unsigned int verts = at, faces = verts + (unsigned int)p->nv * 8;

        put32(h + 0x00, verts - 12);
        put32(h + 0x04, (unsigned int)p->nv);
        put32(h + 0x10, faces - 12);
        put16(h + 0x24, (unsigned int)p->nf);
        for (k = 0; k < p->nv; k++) {
            put16(file + verts + k * 8, (unsigned short)p->v[k][0]);
            put16(file + verts + k * 8 + 2, (unsigned short)p->v[k][1]);
            put16(file + verts + k * 8 + 4, (unsigned short)p->v[k][2]);
        }
        for (k = 0; k < p->nf; k++) {
            unsigned char *f = file + faces + k * 16;

            put16(f + 2, p->f[k].flags);
            for (j = 0; j < 4; j++) {
                put16(f + 6 + j * 2, (unsigned int)p->f[k].v[j] * 8);
            }
        }
        at = faces + (unsigned int)p->nf * 16;
    }
    file_size = at;
}

static unsigned char records[AMAP_RECORDS * AMAP_RECORD_BYTES];

static void block(int index, int part, int turn, int cx, int cy, int cz, int y_offset) {
    unsigned char *r = records + index * AMAP_RECORD_BYTES;

    memset(r, 0, AMAP_RECORD_BYTES);
    r[0] = (unsigned char)part;
    r[3] = (unsigned char)turn;
    r[8] = (unsigned char)cx;
    r[9] = (unsigned char)cy;
    r[10] = (unsigned char)cz;
    r[11] = (unsigned char)y_offset;
}

/* the layer of world point (x, z) nearest height y; NULL none */
static const PortAutomapLayer *layer_at(const PortAutomapPlan *p, float x, float z, int y) {
    long cell = amap_plan_cell(p, x, z);
    const PortAutomapLayer *l, *best = NULL;
    int n;

    if (cell < 0) {
        return NULL;
    }
    l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (best == NULL || abs(l[n].y - y) < abs(best->y - y)) {
            best = &l[n];
        }
    }
    return best;
}

/* part 0: a room, 0..4096 in x and z, floor at y 0, walls to y -2048; part 1: a ramp rising (y falling) along +x
 * from 0 to -1024, 0..4096 x 0..2048; part 2: a floor with a water surface 512 over it and a 256 riser across it; part
 * 3: a lava river (fire floor, 0x81) along z over x 1024..3072 between two banks at y 0, a bridge across it 512 over it
 * (z 1536..2560), a walkway 3000 over it (z 3072..3584) and a lava ledge 300 over it (z 512..1024) */
static void make_parts(void) {
    Part *p;
    int a, b, c, d, e, f, g, h;

    memset(parts, 0, sizeof parts);
    nparts = 4;
    p = &parts[0];
    a = vert(p, 0, 0, 0);
    b = vert(p, 4096, 0, 0);
    c = vert(p, 0, 0, 4096);
    d = vert(p, 4096, 0, 4096);
    quad(p, 1, a, b, c, d);
    e = vert(p, 0, -2048, 0);
    f = vert(p, 4096, -2048, 0);
    g = vert(p, 0, -2048, 4096);
    h = vert(p, 4096, -2048, 4096);
    quad(p, 2, e, f, a, b); /* z = 0 */
    quad(p, 2, g, h, c, d); /* z = 4096 */
    quad(p, 2, e, g, a, c); /* x = 0 */
    quad(p, 2, f, h, b, d); /* x = 4096 */
    p = &parts[1];
    a = vert(p, 0, 0, 0);
    b = vert(p, 4096, -1024, 0);
    c = vert(p, 0, 0, 2048);
    d = vert(p, 4096, -1024, 2048);
    quad(p, 1, a, b, c, d);
    p = &parts[2];
    a = vert(p, 0, 0, 0);
    b = vert(p, 2048, 0, 0);
    c = vert(p, 0, 0, 4096);
    d = vert(p, 2048, 0, 4096);
    quad(p, 1, a, b, c, d); /* the low floor, x 0..2048 */
    e = vert(p, 2048, -256, 0);
    f = vert(p, 4096, -256, 0);
    g = vert(p, 2048, -256, 4096);
    h = vert(p, 4096, -256, 4096);
    quad(p, 1, e, f, g, h); /* a step up, x 2048..4096 */
    quad(p, 2, e, g, b, d); /* its riser */
    a = vert(p, 0, -512, 0);
    b = vert(p, 1024, -512, 0);
    c = vert(p, 0, -512, 4096);
    d = vert(p, 1024, -512, 4096);
    quad(p, 1 | 0x400 | 0x40, a, b, c, d); /* water over x 0..1024 */
    p = &parts[3];
    a = vert(p, 0, 0, 0);
    b = vert(p, 1024, 0, 0);
    c = vert(p, 0, 0, 4096);
    d = vert(p, 1024, 0, 4096);
    quad(p, 1, a, b, c, d); /* the west bank */
    a = vert(p, 3072, 0, 0);
    b = vert(p, 4096, 0, 0);
    c = vert(p, 3072, 0, 4096);
    d = vert(p, 4096, 0, 4096);
    quad(p, 1, a, b, c, d); /* the east bank */
    a = vert(p, 1024, 0, 0);
    b = vert(p, 3072, 0, 0);
    c = vert(p, 1024, 0, 4096);
    d = vert(p, 3072, 0, 4096);
    quad(p, 1 | 0x80, a, b, c, d); /* the lava */
    a = vert(p, 1024, -512, 1536);
    b = vert(p, 3072, -512, 1536);
    c = vert(p, 1024, -512, 2560);
    d = vert(p, 3072, -512, 2560);
    quad(p, 1, a, b, c, d); /* the bridge */
    a = vert(p, 1024, -3000, 3072);
    b = vert(p, 3072, -3000, 3072);
    c = vert(p, 1024, -3000, 3584);
    d = vert(p, 3072, -3000, 3584);
    quad(p, 1, a, b, c, d); /* the walkway, high over it */
    a = vert(p, 1024, -300, 512);
    b = vert(p, 3072, -300, 512);
    c = vert(p, 1024, -300, 1024);
    d = vert(p, 3072, -300, 1024);
    quad(p, 1 | 0x80, a, b, c, d); /* a lava ledge over it */
    /* parts 4-6, about the block's middle (its origin, as the fog takes it): a door's swap run. Part 4 (open): a floor
     * over x -2048..2048, z -3072..2048, past the block's south edge into the next block's floor (area 6's cell
     * doors' part 15). Part 5 (shut): the same without its doorway (z -512..512) and not past the edge (part 44).
     * Part 6: the next block's plain floor, -2048..2048 */
    p = &parts[4];
    a = vert(p, -2048, 0, -3072);
    b = vert(p, 2048, 0, -3072);
    c = vert(p, -2048, 0, 2048);
    d = vert(p, 2048, 0, 2048);
    quad(p, 1, a, b, c, d);
    p = &parts[5];
    a = vert(p, -2048, 0, -2048);
    b = vert(p, 2048, 0, -2048);
    c = vert(p, -2048, 0, -512);
    d = vert(p, 2048, 0, -512);
    quad(p, 1, a, b, c, d);
    a = vert(p, -2048, 0, 512);
    b = vert(p, 2048, 0, 512);
    c = vert(p, -2048, 0, 2048);
    d = vert(p, 2048, 0, 2048);
    quad(p, 1, a, b, c, d);
    p = &parts[6];
    a = vert(p, -2048, 0, -2048);
    b = vert(p, 2048, 0, -2048);
    c = vert(p, -2048, 0, 2048);
    d = vert(p, 2048, 0, 2048);
    quad(p, 1, a, b, c, d);
    nparts = 7;
    write_file();
}

static void test_room(void) {
    PortAutomapPlan plan = { .area = -1 };
    const PortAutomapLayer *l;
    int floor_cells, layers, walls;

    memset(records, 0, sizeof records);
    block(0, 0, 0, 10, 10, 20, 128); /* origin (40960, 40960, 81920) */
    CHECK(amap_plan_build(&plan, 7, records, file, file_size) == 0, "the room builds");
    CHECK(plan.area == 7 && plan.blocks == 1, "area %d blocks %d", plan.area, plan.blocks);
    amap_plan_counts(&plan, &floor_cells, &layers, &walls);
    /* a block of cells of floor (4096 / CELL a side), the outer ring under the walls */
    {
        int side = (int)(4096.0f / PORT_AUTOMAP_CELL);

        CHECK(layers == side * side, "room layers %d", layers);
        CHECK(floor_cells == (side - 2) * (side - 2), "room open cells %d", floor_cells);
    }
    l = layer_at(&plan, 40960 + 2048, 81920 + 2048, 40960);
    CHECK(l != NULL && l->y == 40960 && !(l->flags & PORT_AUTOMAP_WALL) && l->kind == PORT_AUTOMAP_FLOOR,
        "the room's middle: floor at 40960");
    l = layer_at(&plan, 40960 + 30, 81920 + 2048, 40960);
    CHECK(l != NULL && (l->flags & PORT_AUTOMAP_WALL), "the room's west edge is wall");
    l = layer_at(&plan, 40960 + 2048, 81920 + 4096 - 30, 40960);
    CHECK(l != NULL && (l->flags & PORT_AUTOMAP_WALL), "the room's north edge is wall");
    CHECK(amap_plan_cell(&plan, 40960 - 1000, 81920) < 0, "outside the plan");
    amap_plan_free(&plan);
}

/* the ramp turned: its high end (y -1024 over the origin) lies along the turned +x */
static void test_turns(void) {
    static const int hx[4] = { 1, 0, -1, 0 }, hz[4] = { 0, 1, 0, -1 }; /* turn t: x' of +x */
    int t;

    for (t = 0; t < 4; t++) {
        PortAutomapPlan plan = { .area = -1 };
        const PortAutomapLayer *hi, *lo;
        float ox = 20 * 4096.0f, oz = 20 * 4096.0f, oy = 4 * 4096.0f;
        /* points along the ramp's own +x, at its middle in z (1024), turned */
        float sx = 1024.0f, fx = 3600.0f, w = 1024.0f;
        float hxs = ox + hx[t] * fx - hz[t] * w, hzs = oz + hz[t] * fx + hx[t] * w;
        float lxs = ox + hx[t] * sx - hz[t] * w, lzs = oz + hz[t] * sx + hx[t] * w;

        memset(records, 0, sizeof records);
        block(0, 1, t, 20, 4, 20, 128);
        CHECK(amap_plan_build(&plan, 1, records, file, file_size) == 0, "the ramp builds (turn %d)", t);
        hi = layer_at(&plan, hxs, hzs, (int)oy);
        lo = layer_at(&plan, lxs, lzs, (int)oy);
        CHECK(hi != NULL && lo != NULL, "turn %d: the ramp is where it should be", t);
        if (hi != NULL && lo != NULL) {
            CHECK(hi->y < lo->y - 400, "turn %d: high end %d over low end %d", t, hi->y, lo->y);
            CHECK(abs(hi->y - (int)(oy - 900)) < 120, "turn %d: high end at %d", t, hi->y);
        }
        amap_plan_free(&plan);
    }
}

/* two rooms one above the other (cell_y 5 and 6, y_offset 128): two layers a cell, 4096 apart, the upper first;
 * and the y_offset step (128 units) */
static void test_levels(void) {
    PortAutomapPlan plan = { .area = -1 };
    long cell;
    const PortAutomapLayer *l;
    unsigned int h0, h1;

    memset(records, 0, sizeof records);
    block(0, 0, 0, 30, 5, 30, 128);
    block(1, 0, 0, 30, 6, 30, 130);
    CHECK(amap_plan_build(&plan, 2, records, file, file_size) == 0, "the levels build");
    cell = amap_plan_cell(&plan, 30 * 4096 + 2048, 30 * 4096 + 2048);
    l = &plan.layers[cell * PORT_AUTOMAP_LAYERS];
    CHECK(l[0].y == 5 * 4096 && l[1].y == 6 * 4096 + 256 && l[2].y == PORT_AUTOMAP_NO_Y,
        "two layers: %d, %d, %d", l[0].y, l[1].y, l[2].y);
    CHECK(l[0].block == 0 && l[1].block == 1, "their blocks %d %d", l[0].block, l[1].block);
    CHECK(plan.min_y == 5 * 4096 && plan.max_y == 6 * 4096 + 256, "y range %d .. %d", plan.min_y, plan.max_y);
    h0 = amap_layout_hash(2, records);
    records[0] = 1; /* a door's part swap */
    h1 = amap_layout_hash(2, records);
    CHECK(h0 == plan.layout && h1 != h0, "the layout hash follows the parts");
    amap_plan_free(&plan);
}

/* the stair under the player (amap_stair_span): a corridor along x, a flat floor at 0 (cells 0-11), a stair down of
 * four steps of 512, three cells each (12-23: the last at the floor below), a flat floor at 2048 (24-39); a lone step of 512 in it at cell 32 */
static void test_stair(void) {
    enum { W = 40, H = 5 };
    PortAutomapPlan plan;
    PortAutomapLayer layers[W * H * PORT_AUTOMAP_LAYERS];
    unsigned char seen[W * H], mask[W * H * PORT_AUTOMAP_LAYERS];
    int i, j, n, lo = 0, hi = 0;

    memset(&plan, 0, sizeof plan);
    plan.area = 1;
    plan.width = W;
    plan.height = H;
    plan.layers = layers;
    plan.seen = seen;
    for (j = 0; j < H; j++) {
        for (i = 0; i < W; i++) {
            PortAutomapLayer *l = &layers[(j * W + i) * PORT_AUTOMAP_LAYERS];

            for (n = 0; n < PORT_AUTOMAP_LAYERS; n++) {
                l[n].y = PORT_AUTOMAP_NO_Y;
                l[n].kind = PORT_AUTOMAP_FLOOR;
                l[n].flags = 0;
            }
            l[0].y = i < 12 ? 0 : i < 24 ? ((i - 12) / 3 + 1) * 512 : 2048;
            if (i >= 32) {
                l[0].y = 2048 + 512; /* (the lone step down) */
            }
            l[0].flags = j == 0 || j == H - 1 ? PORT_AUTOMAP_WALL : 0;
            seen[j * W + i] = 1;
        }
    }
    /* mid-stair: the whole stair and the treads at its ends, 0 .. 2048 */
    n = amap_stair_span(&plan, 2 * W + 17, 1024 + 100, 0, mask, &lo, &hi);
    CHECK(n > 0 && lo == 0 && hi == 2048, "mid-stair: %d layers, %d .. %d", n, lo, hi);
    CHECK(mask[(2 * W + 12) * PORT_AUTOMAP_LAYERS] && mask[(2 * W + 21) * PORT_AUTOMAP_LAYERS] &&
              mask[(2 * W + 10) * PORT_AUTOMAP_LAYERS] && !mask[(2 * W + 5) * PORT_AUTOMAP_LAYERS] &&
              !mask[(2 * W + 30) * PORT_AUTOMAP_LAYERS],
        "the stair's cells and 2 cells of flat floor at each end, no further");
    CHECK(mask[(0 * W + 17) * PORT_AUTOMAP_LAYERS], "its wall cells are of it");
    /* his height lags a step behind the floor (going down) */
    CHECK(amap_stair_span(&plan, 2 * W + 15, 512 + 500, 0, NULL, &lo, &hi) > 0, "a step behind: still on the stair");
    /* on the flat floors: no stair; nor on a lone step */
    CHECK(amap_stair_span(&plan, 2 * W + 4, 0, 0, NULL, &lo, &hi) == 0, "the top floor: no stair");
    CHECK(amap_stair_span(&plan, 2 * W + 27, 2048, 0, NULL, &lo, &hi) == 0, "the bottom floor: no stair");
    CHECK(amap_stair_span(&plan, 2 * W + 32, 2048 + 512, 0, NULL, &lo, &hi) == 0, "a lone step: no stair");
    /* unseen, it is no stair (unless all: the reveal cheat) */
    memset(seen, 0, sizeof seen);
    CHECK(amap_stair_span(&plan, 2 * W + 17, 1024, 0, NULL, &lo, &hi) == 0, "unseen: no stair");
    CHECK(amap_stair_span(&plan, 2 * W + 17, 1024, 1, NULL, &lo, &hi) > 0 && hi - lo == 2048, "with all: the stair");
    /* a long stair is followed AMAP_STAIR_REACH up and down */
    for (j = 0; j < H; j++) {
        for (i = 0; i < W; i++) {
            layers[(j * W + i) * PORT_AUTOMAP_LAYERS].y = (i / 3) * 512;
            seen[j * W + i] = 1;
        }
    }
    CHECK(amap_stair_span(&plan, 2 * W + 20, 6 * 512, 0, NULL, &lo, &hi) > 0 && lo >= 6 * 512 - AMAP_STAIR_REACH &&
              hi <= 6 * 512 + AMAP_STAIR_REACH && hi - lo >= AMAP_STAIR_REACH,
        "a long stair: %d .. %d", lo, hi);
}

/* water over the low floor; the riser between the floor and the step is no wall */
static void test_kinds(void) {
    PortAutomapPlan plan = { .area = -1 };
    const PortAutomapLayer *l;
    float ox = 50 * 4096.0f, oz = 50 * 4096.0f;
    int y = 10 * 4096;

    memset(records, 0, sizeof records);
    block(0, 2, 0, 50, 10, 50, 128);
    CHECK(amap_plan_build(&plan, 3, records, file, file_size) == 0, "the kinds build");
    l = layer_at(&plan, ox + 500, oz + 2048, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_WATER && l->y == y, "water over the low floor");
    l = layer_at(&plan, ox + 1500, oz + 2048, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_FLOOR, "no water beyond the surface");
    l = layer_at(&plan, ox + 2048 + 20, oz + 2048, y);
    CHECK(l != NULL && !(l->flags & PORT_AUTOMAP_WALL), "a riser is no wall");
    l = layer_at(&plan, ox + 3000, oz + 2048, y - 256);
    CHECK(l != NULL && l->y == y - 256, "the step at %d", l != NULL ? l->y : 0);
    amap_plan_free(&plan);
}

/* a bridge over lava (amap_cover_hazards): the lava under it covered, the lava beside it exposed; a walkway further
 * over it than AMAP_COVER_GAP and a hazard over it cover nothing */
static void test_bridge(void) {
    PortAutomapPlan plan = { .area = -1 };
    const PortAutomapLayer *l;
    float ox = 30 * 4096.0f, oz = 30 * 4096.0f;
    int y = 10 * 4096;

    memset(records, 0, sizeof records);
    block(0, 3, 0, 30, 10, 30, 128);
    CHECK(amap_plan_build(&plan, 3, records, file, file_size) == 0, "the bridge builds");
    l = layer_at(&plan, ox + 2048, oz + 2048, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_FIRE && (l->flags & PORT_AUTOMAP_COVERED), "the lava under the bridge");
    CHECK(l != NULL && l[-1].y == y - 512 && l[-1].kind == PORT_AUTOMAP_FLOOR && !(l[-1].flags & PORT_AUTOMAP_COVERED),
        "the bridge over it");
    l = layer_at(&plan, ox + 2048, oz + 1300, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_FIRE && !(l->flags & PORT_AUTOMAP_COVERED) && l->y == y &&
              l == &plan.layers[amap_plan_cell(&plan, ox + 2048, oz + 1300) * PORT_AUTOMAP_LAYERS],
        "the lava beside it, exposed");
    l = layer_at(&plan, ox + 500, oz + 2048, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_FLOOR && !(l->flags & PORT_AUTOMAP_COVERED), "the bank");
    l = layer_at(&plan, ox + 2048, oz + 3300, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_FIRE && !(l->flags & PORT_AUTOMAP_COVERED) && l[-1].y == y - 3000,
        "a walkway 3000 over it covers nothing (its own level)");
    l = layer_at(&plan, ox + 2048, oz + 800, y);
    CHECK(l != NULL && l->kind == PORT_AUTOMAP_FIRE && !(l->flags & PORT_AUTOMAP_COVERED) && l[-1].y == y - 300 &&
              l[-1].kind == PORT_AUTOMAP_FIRE,
        "a hazard over a hazard covers nothing");
    amap_plan_free(&plan);
}

/* the seen bit of the layer of (x, z) nearest y: -1 no layer */
static int seen_here(const PortAutomapPlan *p, float x, float z, int y) {
    const PortAutomapLayer *l = layer_at(p, x, z, y);
    long cell = amap_plan_cell(p, x, z);

    if (l == NULL) {
        return -1;
    }
    return (p->seen[cell] >> (int)(l - &p->layers[cell * PORT_AUTOMAP_LAYERS])) & 1;
}

/* a door whose part swap changes its room (docs/AUTOMAP.md "Doors keep the map's shape"): block 0 its run (part 4
 * open, part 5 shut), block 1 the floor south of it, which part 4 reaches into */
static void test_doors(void) {
    static unsigned char open_rec[AMAP_RECORDS * AMAP_RECORD_BYTES], shut_rec[AMAP_RECORDS * AMAP_RECORD_BYTES];
    PortAutomapPlan open_p = { .area = -1 }, shut_p = { .area = -1 }, bare = { .area = -1 };
    const float ox = 10 * 4096.0f, oz = 20 * 4096.0f; /* block 0's middle */
    const int y = 10 * 4096;
    const float south = oz - 2048.0f - 512.0f; /* in block 1, where part 4 reaches */
    const PortAutomapLayer *l;
    AmapDoorSpan span;
    AmapFog fog;
    long cell;
    int k, found;

    memset(records, 0, sizeof records);
    block(0, 4, 0, 10, 10, 20, 128);
    block(1, 6, 0, 10, 10, 19, 128);
    memcpy(open_rec, records, sizeof records);
    block(0, 5, 0, 10, 10, 20, 128);
    memcpy(shut_rec, records, sizeof records);
    CHECK(amap_plan_build(&open_p, 6, open_rec, file, file_size) == 0, "the door open builds");
    CHECK(amap_plan_build(&shut_p, 6, shut_rec, file, file_size) == 0, "the door shut builds");
    CHECK(amap_plan_build(&bare, 6, open_rec, file, file_size) == 0, "the door open builds again");

    /* what the swap changes: the doorway, and whose the floor south of the block is */
    CHECK(layer_at(&open_p, ox, oz, y) != NULL && layer_at(&shut_p, ox, oz, y) == NULL, "the doorway: open only");
    l = layer_at(&open_p, ox, south, y);
    CHECK(l != NULL && l->block == 0, "open, the floor south of the block is block 0's (merged, the first)");
    l = layer_at(&shut_p, ox, south, y);
    CHECK(l != NULL && l->block == 1, "shut, block 1's");

    /* the plan with the door open, as it stands shut */
    CHECK(amap_plan_doors(&open_p, &shut_p, &shut_p) == 0, "the doors");
    cell = amap_plan_cell(&open_p, ox, oz);
    CHECK(amap_plan_shut(&open_p, cell, 0), "the doorway is shut");
    CHECK(!amap_plan_shut(&open_p, amap_plan_cell(&open_p, ox, oz + 1500.0f), 0), "the room is not");
    CHECK(!amap_plan_shut(&open_p, amap_plan_cell(&open_p, ox, south), 0), "nor the floor south of it");
    cell = amap_plan_cell(&open_p, ox, south);
    for (k = 0, found = 0; k < open_p.alt_count; k++) {
        found |= open_p.alt[k].cell == (unsigned int)cell && open_p.alt[k].layer == 0 && open_p.alt[k].block == 1 &&
                 open_p.alt[k].rank == 0;
        CHECK(open_p.alt[k].block == 1, "only the floor block 1 has while shut is listed (%u)", open_p.alt[k].block);
    }
    CHECK(found, "the floor south of the block: kept under block 1 too");

    /* a shut door's span: as its doorway's gap (amap_door_span sees no floor where the plan is shut) */
    CHECK(amap_door_span(&open_p, ox, y, oz, 0, &span) == 0 && span.shut, "shut: a shut door's span");
    CHECK(amap_door_span(&bare, ox, y, oz, 0, &span) == 0 && !span.shut, "the plan without its doors: open");

    /* the fog seen with the door shut (block 1's floor where part 4 reaches) shows on the plan with it open. Seen from
     * block 1's south end, short of block 0 (a floor of block 0 past its edge shares the fog byte of its edge's cell:
     * block_cell keeps to the block's 16 x 16) */
    memset(&fog, 0, sizeof fog);
    amap_fog_apply(&fog, &shut_p, shut_rec);
    amap_fog_reveal(&fog, &shut_p, shut_rec, ox, y, oz - 4096.0f - 1700.0f, 3700.0f, 3700.0f);
    CHECK(seen_here(&shut_p, ox, south, y) == 1, "seen, the door shut");
    CHECK(seen_here(&shut_p, ox, oz - 2048.0f + 128.0f, y) == 0, "block 0's edge is not");
    amap_fog_apply(&fog, &open_p, open_rec);
    CHECK(seen_here(&open_p, ox, south, y) == 1, "the plan with the door open: seen (under block 1)");
    CHECK(seen_here(&open_p, ox, oz - 2048.0f + 128.0f, y) == 0 && seen_here(&open_p, ox, oz, y) == 0,
        "not block 0's edge, nor the doorway");
    amap_fog_apply(&fog, &bare, open_rec);
    CHECK(seen_here(&bare, ox, south, y) == 0, "(without the list: not seen, its bit is block 1's)");

    /* the rays stop at a shut doorway */
    amap_fog_reveal(&fog, &open_p, open_rec, ox, y, oz - 1500.0f, 6 * 4096.0f, 6 * 4096.0f);
    CHECK(seen_here(&open_p, ox, oz, y) == 0 && seen_here(&open_p, ox, oz + 1500.0f, y) == 0,
        "shut: nothing seen through the doorway");
    amap_fog_reveal(&fog, &bare, open_rec, ox, y, oz - 1500.0f, 6 * 4096.0f, 6 * 4096.0f);
    CHECK(seen_here(&bare, ox, oz + 1500.0f, y) == 1, "open: the room past it seen");
    amap_fog_apply(&fog, &open_p, open_rec);
    CHECK(seen_here(&open_p, ox, oz + 1500.0f, y) == 1, "and kept: the plan with the door shut shows it");

    amap_fog_clear(&fog);
    amap_plan_free(&open_p);
    CHECK(open_p.shut == NULL && open_p.alt == NULL && open_p.alt_count == 0, "freed");
    amap_plan_free(&shut_p);
    amap_plan_free(&bare);
}

static void test_bad_input(void) {
    PortAutomapPlan plan = { .area = -1 };

    memset(records, 0, sizeof records);
    CHECK(amap_plan_build(&plan, 0, records, file, file_size) != 0, "no block: no plan");
    block(0, nparts, 0, 10, 10, 10, 128); /* a part the file has not */
    CHECK(amap_plan_build(&plan, 0, records, file, file_size) != 0, "a part out of the file: no plan");
    block(0, 0, 0, 10, 10, 10, 128);
    CHECK(amap_plan_build(&plan, 0, records, file, 20) != 0, "a short file: no plan");
    CHECK(plan.layers == NULL, "nothing kept");
}

int test_fog_run(void);     /* test_fog.c */
int test_markers_run(void); /* test_markers.c */
int test_tower_run(void);   /* test_tower.c */
int test_guide_run(void);   /* test_guide.c */
int test_label_run(void);   /* test_label.c */

int main(void) {
    make_parts();
    test_room();
    test_turns();
    test_levels();
    test_kinds();
    test_stair();
    test_bridge();
    test_doors();
    test_bad_input();
    failures += test_fog_run();
    failures += test_markers_run();
    failures += test_tower_run();
    failures += test_guide_run();
    failures += test_label_run();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("automap plan: all tests passed\n");
    return 0;
}
