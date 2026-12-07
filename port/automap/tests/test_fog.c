/*
 * The automap's fog of war on synthetic plans (port/automap/automap_fog.c, docs/AUTOMAP.md "Tests"): the reveal's
 * reach, a wall that stops it, a floor above that it does not climb to, the walked marks, the file form's round trip
 * (and a plan with other bounds made from it), bad files, the vertical reach (a floor far below a ledge, a ramp out of
 * reach, walking down it), the fog per floor and the old per-cell files. Run from test_plan.c's main.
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

#define BX 8 /* blocks across (x) */
#define BZ 2 /* and down (z) */
#define FLOOR_Y 40960
#define UPPER_BLOCK 100 /* the record of the floor above, over block (5, 0) */

static unsigned char records[AMAP_RECORDS * AMAP_RECORD_BYTES];

/* blocks (bi, bj) at cells (10 + bi, 10, 10 + bj): record bj * BX + bi; one more floor 4096 over block (5, 0) */
static void make_records(void) {
    int bi, bj, r;

    memset(records, 0, sizeof records);
    for (r = 0; r < AMAP_RECORDS; r++) {
        records[r * AMAP_RECORD_BYTES + 8] = 255;
    }
    for (bj = 0; bj < BZ; bj++) {
        for (bi = 0; bi < BX; bi++) {
            unsigned char *rec = records + (bj * BX + bi) * AMAP_RECORD_BYTES;

            rec[0] = 1;
            rec[8] = (unsigned char)(10 + bi);
            rec[9] = 10;
            rec[10] = (unsigned char)(10 + bj);
            rec[11] = 128;
        }
    }
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 0] = 2;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 8] = 15;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 9] = 9;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 10] = 10;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 11] = 128;
}

/* a plan over the blocks with `margin` empty cells around them; a wall across x at block cell wall_i (-1: none) */
static void make_plan(PortAutomapPlan *p, int margin, int wall_i) {
    int w = BX * 16 + 2 * margin, h = BZ * 16 + 2 * margin, i, j, c;

    memset(p, 0, sizeof *p);
    p->area = 5;
    p->x0 = (float)((10 << 12) - 2048 - margin * 256);
    p->z0 = (float)((10 << 12) - 2048 - margin * 256);
    p->width = w;
    p->height = h;
    p->layers = malloc((size_t)w * h * PORT_AUTOMAP_LAYERS * sizeof *p->layers);
    p->solid_top = malloc((size_t)w * h * PORT_AUTOMAP_SOLIDS * sizeof(int));
    p->solid_bottom = malloc((size_t)w * h * PORT_AUTOMAP_SOLIDS * sizeof(int));
    p->seen = calloc((size_t)w * h, 1);
    for (c = 0; c < w * h * PORT_AUTOMAP_LAYERS; c++) {
        p->layers[c].y = PORT_AUTOMAP_NO_Y;
        p->layers[c].kind = PORT_AUTOMAP_NONE;
        p->layers[c].flags = 0;
        p->layers[c].block = 0;
    }
    for (c = 0; c < w * h * PORT_AUTOMAP_SOLIDS; c++) {
        p->solid_top[c] = p->solid_bottom[c] = PORT_AUTOMAP_NO_Y;
    }
    for (j = 0; j < BZ * 16; j++) {
        for (i = 0; i < BX * 16; i++) {
            PortAutomapLayer *l = &p->layers[((size_t)(j + margin) * w + i + margin) * PORT_AUTOMAP_LAYERS];
            int bi = i / 16, n = 0;

            if (bi == 5 && j < 16) {
                l[n].y = FLOOR_Y - 4096; /* the floor above (the highest first) */
                l[n].kind = PORT_AUTOMAP_FLOOR;
                l[n].block = UPPER_BLOCK;
                n++;
            }
            l[n].y = FLOOR_Y;
            l[n].kind = PORT_AUTOMAP_FLOOR;
            l[n].block = (unsigned short)((j / 16) * BX + bi);
            if (i == wall_i) {
                l[n].flags |= PORT_AUTOMAP_WALL;
            }
        }
    }
}

/* the bit of block cell (i, j)'s layer at height y in plan p */
static int seen_at(const PortAutomapPlan *p, int margin, int i, int j, int y) {
    size_t cell = (size_t)(j + margin) * p->width + i + margin;
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (l[n].y == y) {
            return (p->seen[cell] >> n) & 1;
        }
    }
    return -1;
}

static int walked_at(const PortAutomapPlan *p, int margin, int i, int j) {
    size_t cell = (size_t)(j + margin) * p->width + i + margin;
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (l[n].y == FLOOR_Y) {
            return (l[n].flags & PORT_AUTOMAP_WALKED) != 0;
        }
    }
    return -1;
}

/* the world point at the centre of block cell (i, j) */
static float wx(int i) {
    return (float)((10 << 12) - 2048) + ((float)i + 0.5f) * 256.0f;
}

static float wz(int j) {
    return (float)((10 << 12) - 2048) + ((float)j + 0.5f) * 256.0f;
}

static void test_reach(void) {
    PortAutomapPlan p;
    AmapFog fog;
    unsigned int v;

    memset(&fog, 0, sizeof fog);
    make_plan(&p, 0, -1);
    amap_fog_apply(&fog, &p, records);
    CHECK(seen_at(&p, 0, 20, 8, FLOOR_Y) == 0, "nothing seen before the reveal");
    v = p.version;
    CHECK(amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(8), 3 * 4096.0f, 3 * 4096.0f) == 1,
        "the first reveal sees");
    CHECK(p.version != v, "the plan's version moves on");
    CHECK(seen_at(&p, 0, 20, 8, FLOOR_Y) == 1, "the player's cell");
    CHECK(seen_at(&p, 0, 60, 8, FLOOR_Y) == 1, "40 cells (2.5 blocks) away");
    CHECK(seen_at(&p, 0, 20 + 52, 8, FLOOR_Y) == 0, "52 cells (3.25 blocks) away: fog");
    CHECK(seen_at(&p, 0, 0, 0, FLOOR_Y) == 1, "the corner, 22 cells away");
    CHECK(amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(8), 3 * 4096.0f, 3 * 4096.0f) == 0,
        "nothing new the second time");
    CHECK(amap_fog_count(&fog, 5, 0) > 2000 && amap_fog_count(&fog, 6, 0) == 0, "the fog holds it, in area 5 only");
    amap_fog_reveal(&fog, &p, records, wx(74), FLOOR_Y, wz(8), 3 * 4096.0f, 3 * 4096.0f);
    CHECK(seen_at(&p, 0, 85, 8, FLOOR_Y) == 1, "the floor goes on under the floor above");
    CHECK(seen_at(&p, 0, 85, 8, FLOOR_Y - 4096) == 0, "the floor 4096 above is not climbed to");
    amap_fog_clear(&fog);
    amap_plan_free(&p);
}

static void test_wall(void) {
    PortAutomapPlan p;
    AmapFog fog;

    memset(&fog, 0, sizeof fog);
    make_plan(&p, 0, 40);
    amap_fog_apply(&fog, &p, records);
    amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(8), 6 * 4096.0f, 6 * 4096.0f);
    CHECK(seen_at(&p, 0, 39, 8, FLOOR_Y) == 1, "the floor before the wall");
    CHECK(seen_at(&p, 0, 40, 8, FLOOR_Y) == 1, "the wall itself");
    CHECK(seen_at(&p, 0, 41, 8, FLOOR_Y) == 0, "behind the wall: fog");
    CHECK(seen_at(&p, 0, 70, 20, FLOOR_Y) == 0, "far behind it: fog");
    amap_fog_clear(&fog);
    amap_plan_free(&p);
}

/* through a secret door whose shut part keeps the floor (a kind 1 door): walked on both sides of its line */
static void test_walked_across(void) {
    PortAutomapPlan p;
    AmapFog fog;

    memset(&fog, 0, sizeof fog);
    make_plan(&p, 0, 40);
    amap_fog_apply(&fog, &p, records);
    CHECK(amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(5)) == 1, "a walk up to it");
    CHECK(amap_fog_walked_across(&fog, 5, records, wx(10), FLOOR_Y, wz(5) + 512.0f, 0.0f, 1536.0f, 256.0f) == 0,
          "one side only: not through");
    CHECK(amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(9)) == 1, "a walk past it");
    CHECK(amap_fog_walked_across(&fog, 5, records, wx(10), FLOOR_Y, wz(7), 0.0f, 1536.0f, 256.0f) == 1,
          "both sides of a line along x: through");
    CHECK(amap_fog_walked_across(&fog, 5, records, wx(10), FLOOR_Y, wz(7), 1.5707963f, 1536.0f, 256.0f) == 0,
          "a line along z (a door in the corridor's side wall): walking past is not through");
    CHECK(amap_fog_walked_across(&fog, 6, records, wx(10), FLOOR_Y, wz(7), 0.0f, 1536.0f, 256.0f) == 0,
          "not in another area");
}

static void test_walk_and_file(void) {
    PortAutomapPlan p, q;
    AmapFog fog, back;
    unsigned char *data = NULL, *again = NULL;
    size_t size, size2;
    int i, j, same = 1;

    memset(&fog, 0, sizeof fog);
    memset(&back, 0, sizeof back);
    make_plan(&p, 0, 40);
    amap_fog_apply(&fog, &p, records);
    CHECK(amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(5)) == 1, "a walk marks");
    CHECK(amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(5)) == 0, "once");
    CHECK(amap_fog_walk(&fog, &p, records, wx(11), FLOOR_Y + 2000, wz(5)) == 0, "not when far over the floor");
    CHECK(walked_at(&p, 0, 10, 5) == 1 && walked_at(&p, 0, 11, 5) == 0, "the walked flag");
    CHECK(amap_fog_count(&fog, 5, 1) == 1, "one walked cell in the fog (%d)", amap_fog_count(&fog, 5, 1));
    /* a secret door's doorway walked through (M7): a walked mark near, where the plan has no floor */
    CHECK(amap_fog_walked_near(&fog, 5, records, NULL, wx(10), FLOOR_Y, wz(5), 512.0f) == 1, "walked near");
    CHECK(amap_fog_walked_near(&fog, 5, records, NULL, wx(14), FLOOR_Y, wz(5), 512.0f) == 0, "not 4 cells off");
    CHECK(amap_fog_walked_near(&fog, 6, records, NULL, wx(10), FLOOR_Y, wz(5), 512.0f) == 0, "not in another area");
    CHECK(amap_fog_walked_near(&fog, 5, records, NULL, wx(10), FLOOR_Y + 9000, wz(5), 512.0f) == 0, "not far below");
    CHECK(amap_fog_walked_near(&fog, 5, records, &p, wx(10), FLOOR_Y, wz(5), 512.0f) == 0,
          "not where the plan has a floor (no gap: an ordinary walk)");
    {
        long c = amap_plan_cell(&p, wx(10), wz(5));
        PortAutomapLayer keep[PORT_AUTOMAP_LAYERS];
        memcpy(keep, &p.layers[c * PORT_AUTOMAP_LAYERS], sizeof keep);
        for (i = 0; i < PORT_AUTOMAP_LAYERS; i++) {
            p.layers[c * PORT_AUTOMAP_LAYERS + i].y = PORT_AUTOMAP_NO_Y;
        }
        CHECK(amap_fog_walked_near(&fog, 5, records, &p, wx(10), FLOOR_Y, wz(5), 512.0f) == 1,
              "where the plan has a gap (the door shut)");
        memcpy(&p.layers[c * PORT_AUTOMAP_LAYERS], keep, sizeof keep);
    }
    amap_fog_reveal(&fog, &p, records, wx(10), FLOOR_Y, wz(5), 2 * 4096.0f, 2 * 4096.0f);

    size =amap_fog_serialize(&fog, &data);
    CHECK(size > 16 && size < 4000, "the file form is small (%u bytes)", (unsigned)size);
    CHECK(amap_fog_deserialize(&back, data, size) == 0, "it reads back");
    size2 = amap_fog_serialize(&back, &again);
    CHECK(size2 == size && memcmp(data, again, size) == 0, "the same bytes again");

    /* a plan of other bounds (8 more cells around) gets the same cells from it */
    make_plan(&q, 8, 40);
    amap_fog_apply(&back, &q, records);
    for (j = 0; j < BZ * 16; j++) {
        for (i = 0; i < BX * 16; i++) {
            if (seen_at(&p, 0, i, j, FLOOR_Y) != seen_at(&q, 8, i, j, FLOOR_Y) || walked_at(&p, 0, i, j) != walked_at(&q, 8, i, j)) {
                same = 0;
            }
        }
    }
    CHECK(same, "a plan with other bounds shows the same fog");

    /* bad files leave the fog as it is */
    data[8] = 99;
    CHECK(amap_fog_deserialize(&back, data, size) != 0 && amap_fog_count(&back, 5, 1) == 1, "another version");
    data[8] = AMAP_FOG_VERSION;
    CHECK(amap_fog_deserialize(&back, data, size - 1) != 0 && amap_fog_count(&back, 5, 1) == 1, "a short file");
    CHECK(amap_fog_deserialize(&back, (const unsigned char *)"nonsense nonsense", 17) != 0, "not a fog file");
    amap_fog_clear(&back);
    CHECK(amap_fog_empty(&back), "cleared");
    size2 = 0;
    free(again);
    size2 = amap_fog_serialize(&back, &again);
    CHECK(size2 == 24 && amap_fog_deserialize(&fog, again, size2) == 0 && amap_fog_empty(&fog), "an empty fog");
    CHECK(amap_fog_hash((const unsigned char *)"a", 1) == 0xaf63dc4c8601ec8cull, "FNV-1a 64");
    free(data);
    free(again);
    amap_fog_clear(&fog);
    amap_plan_free(&p);
    amap_plan_free(&q);
}

/* an old file (version 1 or 2: a bit per cell, whatever floor) of fog's areas: a cell with any floor seen (walked) has
 * its bit; version 2 gets `trail` (the odometer, the count and the points: a version 3 file's tail) after them */
static size_t old_file(const AmapFog *fog, unsigned int version, const unsigned char *trail, size_t trail_size,
    unsigned char **out) {
    size_t room = 16 + trail_size, o = 16;
    unsigned char *buf, *bits = calloc(1, AMAP_FOG_OLD_AREA_BYTES);
    unsigned int count = 0;
    int a, b, k;

    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        room += fog->area[a] != NULL ? 8 + AMAP_FOG_OLD_AREA_BYTES + AMAP_FOG_OLD_AREA_BYTES / 128 + 1 : 0;
    }
    buf = malloc(room);
    memcpy(buf, AMAP_FOG_MAGIC, 8);
    buf[8] = (unsigned char)version, buf[9] = buf[10] = buf[11] = 0;
    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        size_t start, at;

        if (fog->area[a] == NULL) {
            continue;
        }
        memset(bits, 0, AMAP_FOG_OLD_AREA_BYTES);
        for (b = 0; b < AMAP_FOG_BLOCKS; b++) {
            for (k = 0; k < 256; k++) {
                unsigned char v = fog->area[a][b * AMAP_FOG_BLOCK_BYTES + k];

                bits[b * 64 + (k >> 3)] |= (unsigned char)((v & AMAP_FOG_SEEN ? 1 : 0) << (k & 7));
                bits[b * 64 + 32 + (k >> 3)] |= (unsigned char)((v & AMAP_FOG_WALKED ? 1 : 0) << (k & 7));
            }
        }
        start = o + 8;
        for (at = 0, o = start; at < AMAP_FOG_OLD_AREA_BYTES; at += 128) { /* (literal runs of 128) */
            buf[o++] = 127;
            memcpy(buf + o, bits + at, 128);
            o += 128;
        }
        buf[start - 8] = (unsigned char)a, buf[start - 7] = buf[start - 6] = buf[start - 5] = 0;
        buf[start - 4] = (unsigned char)(o - start), buf[start - 3] = (unsigned char)((o - start) >> 8);
        buf[start - 2] = (unsigned char)((o - start) >> 16), buf[start - 1] = 0;
        count++;
    }
    buf[12] = (unsigned char)count, buf[13] = buf[14] = buf[15] = 0;
    if (version >= 2) {
        memcpy(buf + o, trail, trail_size);
        o += trail_size;
    }
    free(bits);
    *out = buf;
    return o;
}

/* the vertical reach (docs/AUTOMAP.md "The fog of war"): as far up and down from the player's floor as across */
static void test_vertical(void) {
    PortAutomapPlan p, q;
    AmapFog fog, back;
    unsigned char *data = NULL, *old = NULL;
    size_t size, old_size;
    int i, j;

    memset(&fog, 0, sizeof fog);
    memset(&back, 0, sizeof back);
    /* a ledge at cell 40: beyond it the floor drops by `drop` (a shaft's lower landing) */
    {
        static const int drops[3] = { 8192, 12288, 20480 };
        static const int want3[3] = { 1, 1, 0 }, want1[3] = { 0, 0, 0 };
        int d;

        for (d = 0; d < 3; d++) {
            make_plan(&p, 0, -1);
            for (j = 16; j < BZ * 16; j++) {
                for (i = 40; i < BX * 16; i++) {
                    p.layers[((size_t)j * p.width + i) * PORT_AUTOMAP_LAYERS].y = FLOOR_Y + drops[d];
                }
            }
            amap_fog_reveal(&fog, &p, records, wx(30), FLOOR_Y, wz(24), 3 * 4096.0f, 3 * 4096.0f);
            CHECK(seen_at(&p, 0, 41, 24, FLOOR_Y + drops[d]) == want3[d], "reach 3: a floor %d below the ledge %s",
                drops[d], want3[d] ? "seen" : "fogged");
            amap_fog_clear(&fog);
            amap_plan_free(&p);
            make_plan(&p, 0, -1);
            for (j = 16; j < BZ * 16; j++) {
                for (i = 40; i < BX * 16; i++) {
                    p.layers[((size_t)j * p.width + i) * PORT_AUTOMAP_LAYERS].y = FLOOR_Y + drops[d];
                }
            }
            amap_fog_reveal(&fog, &p, records, wx(36), FLOOR_Y, wz(24), 3 * 4096.0f, 1 * 4096.0f);
            CHECK(seen_at(&p, 0, 41, 24, FLOOR_Y + drops[d]) == want1[d], "vertical reach 1: %d below fogged",
                drops[d]);
            CHECK(seen_at(&p, 0, 38, 24, FLOOR_Y) == 1, "the ledge's own floor seen");
            amap_fog_clear(&fog);
            amap_plan_free(&p);
        }
    }
    /* a ramp down from cell 20, 300 a cell (within a ray's step): reach 6 across, 1 block (4096) up or down */
    make_plan(&p, 0, -1);
    for (j = 16; j < BZ * 16; j++) {
        for (i = 21; i < BX * 16; i++) {
            p.layers[((size_t)j * p.width + i) * PORT_AUTOMAP_LAYERS].y = FLOOR_Y + (i - 20) * 300;
        }
    }
    amap_fog_apply(&fog, &p, records);
    amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(24), 6 * 4096.0f, 4096.0f);
    CHECK(seen_at(&p, 0, 33, 24, FLOOR_Y + 13 * 300) == 1, "the ramp seen down to 3900 below");
    CHECK(seen_at(&p, 0, 34, 24, FLOOR_Y + 14 * 300) == 0, "4200 below: fog");
    CHECK(seen_at(&p, 0, 60, 24, FLOOR_Y + 40 * 300) == 0, "the ramp's foot: fog");
    amap_fog_reveal(&fog, &p, records, wx(30), FLOOR_Y + 10 * 300, wz(24), 6 * 4096.0f, 4096.0f);
    CHECK(seen_at(&p, 0, 43, 24, FLOOR_Y + 23 * 300) == 1 && seen_at(&p, 0, 44, 24, FLOOR_Y + 24 * 300) == 0,
        "walking down it reveals as he goes");
    amap_fog_reveal(&fog, &p, records, wx(50), FLOOR_Y + 30 * 300, wz(24), 6 * 4096.0f, 4096.0f);
    CHECK(seen_at(&p, 0, 60, 24, FLOOR_Y + 40 * 300) == 1 && seen_at(&p, 0, 20, 24, FLOOR_Y) == 1,
        "further down: the foot seen, the top kept");
    amap_fog_clear(&fog);
    amap_plan_free(&p);

    /* two floors of one block over one cell, 6000 apart (areas 5, 18 and 27 have such): the fog keeps each */
    make_plan(&p, 0, -1);
    for (j = 16; j < BZ * 16; j++) {
        for (i = 0; i < 16; i++) {
            PortAutomapLayer *l = &p.layers[((size_t)j * p.width + i) * PORT_AUTOMAP_LAYERS];

            l[1] = l[0];
            l[1].y = FLOOR_Y + 6000;
        }
    }
    amap_fog_apply(&fog, &p, records);
    amap_fog_reveal(&fog, &p, records, wx(8), FLOOR_Y, wz(24), 3 * 4096.0f, 3 * 4096.0f);
    amap_fog_walk(&fog, &p, records, wx(8), FLOOR_Y, wz(24));
    CHECK(seen_at(&p, 0, 8, 24, FLOOR_Y) == 1 && seen_at(&p, 0, 8, 24, FLOOR_Y + 6000) == 0, "the upper floor only");
    size = amap_fog_serialize(&fog, &data);
    CHECK(data[8] == 3 && amap_fog_deserialize(&back, data, size) == 0, "version 3 reads back");
    make_plan(&q, 0, -1);
    for (j = 16; j < BZ * 16; j++) {
        for (i = 0; i < 16; i++) {
            PortAutomapLayer *l = &q.layers[((size_t)j * q.width + i) * PORT_AUTOMAP_LAYERS];

            l[1] = l[0];
            l[1].y = FLOOR_Y + 6000;
        }
    }
    amap_fog_apply(&back, &q, records);
    CHECK(seen_at(&q, 0, 8, 24, FLOOR_Y) == 1 && seen_at(&q, 0, 8, 24, FLOOR_Y + 6000) == 0 &&
              (q.layers[((size_t)24 * q.width + 8) * PORT_AUTOMAP_LAYERS + 1].flags & PORT_AUTOMAP_WALKED) == 0 &&
              (q.layers[((size_t)24 * q.width + 8) * PORT_AUTOMAP_LAYERS].flags & PORT_AUTOMAP_WALKED) != 0,
        "after a load: the lower floor of the block still fogged, not walked");
    /* the same fog as an old file (a bit per cell): both floors seen and walked, nothing lost */
    old_size = old_file(&fog, 2, data + size - 8 - (size_t)amap_fog_trail_count(&fog, -1) * 8,
        8 + (size_t)amap_fog_trail_count(&fog, -1) * 8, &old);
    CHECK(amap_fog_deserialize(&back, old, old_size) == 0 && amap_fog_count(&back, 5, 0) == amap_fog_count(&fog, 5, 0) &&
              amap_fog_count(&back, 5, 1) == 1 && amap_fog_trail_count(&back, 5) == 1,
        "version 2 reads, the same cells (%d, %d)", amap_fog_count(&back, 5, 0), amap_fog_count(&fog, 5, 0));
    amap_fog_apply(&back, &q, records);
    CHECK(seen_at(&q, 0, 8, 24, FLOOR_Y) == 1 && seen_at(&q, 0, 8, 24, FLOOR_Y + 6000) == 1 &&
              (q.layers[((size_t)24 * q.width + 8) * PORT_AUTOMAP_LAYERS + 1].flags & PORT_AUTOMAP_WALKED) != 0,
        "an old file's cell: every floor of its block seen and walked, as before");
    free(data);
    free(old);
    amap_fog_clear(&back);
    amap_fog_clear(&fog);
    amap_plan_free(&p);
    amap_plan_free(&q);
}

/* the trail (docs/AUTOMAP.md "The trail"): the odometer, the Recent trail's cells by distance walked, standing still,
 * a jump, the file form (version 2 keeps the trail; version 1 still reads, without one) */
static void test_trail(void) {
    PortAutomapPlan p, q;
    AmapFog fog, back;
    AmapTrailCell cells[AMAP_TRAIL_MAX];
    unsigned char *data = NULL, *v1 = NULL;
    size_t size, v1_size;
    unsigned int odo;
    float x;
    int n, k, ordered = 1, newest_i;

    memset(&fog, 0, sizeof fog);
    memset(&back, 0, sizeof back);
    make_plan(&p, 0, -1);
    amap_fog_apply(&fog, &p, records);
    /* a walk along row 20, 64 units a vblank (the game's walk: about 63), from cell 2 to cell 100 */
    for (x = wx(2); x <= wx(100); x += 64.0f) {
        amap_fog_walk(&fog, &p, records, x, FLOOR_Y, wz(20));
    }
    odo = fog.distance;
    CHECK(odo >= 98 * 256 - 64 && odo <= 98 * 256, "the odometer: %u units for 98 cells", odo);
    CHECK(amap_fog_trail_count(&fog, 5) == 99 && amap_fog_trail_count(&fog, 6) == 0, "a point a cell (%d)",
        amap_fog_trail_count(&fog, 5));
    CHECK(amap_fog_count(&fog, 5, 1) == 99, "every cell walked (%d)", amap_fog_count(&fog, 5, 1));

    /* the last 2 steps (4096 units, 16 cells): cells 100 back to 85, the newest first, fading */
    n = amap_fog_trail_cells(&fog, &p, records, 2, cells, AMAP_TRAIL_MAX);
    CHECK(n >= 16 && n <= 17, "2 steps: 16 cells (%d)", n);
    newest_i = n > 0 ? (int)(cells[0].cell % p.width) : -1;
    CHECK(newest_i == 100, "the newest first (cell %d)", newest_i);
    CHECK(n > 0 && cells[0].strength > 0.95f && cells[n - 1].strength < 0.1f, "fading to the end (%.2f .. %.2f)",
        n > 0 ? cells[0].strength : 0.0f, n > 0 ? cells[n - 1].strength : 0.0f);
    for (k = 1; k < n; k++) {
        ordered &= cells[k].strength <= cells[k - 1].strength && cells[k].cell == cells[k - 1].cell - 1 &&
                   cells[k].layers == 1;
    }
    CHECK(ordered, "one cell back each, fading");
    CHECK(amap_fog_trail_cells(&fog, &p, records, 60, cells, AMAP_TRAIL_MAX) == 99, "60 steps: all of it");

    /* standing still erases nothing */
    for (k = 0; k < 600; k++) {
        amap_fog_walk(&fog, &p, records, wx(100), FLOOR_Y, wz(20));
    }
    CHECK(fog.distance == odo && amap_fog_trail_cells(&fog, &p, records, 2, cells, AMAP_TRAIL_MAX) == n,
        "standing still: the same trail");
    /* a jump (a warp) is not walked; the cell it lands in joins the trail */
    amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(25));
    CHECK(fog.distance == odo, "a jump adds nothing (%u)", fog.distance - odo);
    CHECK(amap_fog_trail_cells(&fog, &p, records, 2, cells, AMAP_TRAIL_MAX) == n + 1 &&
              cells[0].cell == (long)25 * p.width + 10,
        "the cell landed in is the newest");
    /* walking on: the oldest drop off the Recent trail; the walked bits stay */
    for (x = wx(10); x <= wx(30); x += 64.0f) {
        amap_fog_walk(&fog, &p, records, x, FLOOR_Y, wz(25));
    }
    n = amap_fog_trail_cells(&fog, &p, records, 2, cells, AMAP_TRAIL_MAX);
    CHECK(n >= 16 && n <= 17 && cells[n - 1].cell / p.width == 25, "walked on: only row 25 (%d cells)", n);
    CHECK(amap_fog_count(&fog, 5, 1) == 99 + 21, "the full trail kept (%d)", amap_fog_count(&fog, 5, 1));
    CHECK(amap_fog_trail_cells(&fog, &p, records, 0, cells, AMAP_TRAIL_MAX) == 0, "0 steps: none");

    /* another area's plan has none of it */
    make_plan(&q, 0, -1);
    q.area = 6;
    CHECK(amap_fog_trail_cells(&fog, &q, records, 60, cells, AMAP_TRAIL_MAX) == 0, "not in another area");
    amap_plan_free(&q);

    /* the file form keeps the trail and the odometer */
    size = amap_fog_serialize(&fog, &data);
    CHECK(amap_fog_deserialize(&back, data, size) == 0 && back.distance == fog.distance &&
              amap_fog_trail_count(&back, 5) == amap_fog_trail_count(&fog, 5) &&
              amap_fog_trail_cells(&back, &p, records, 2, cells, AMAP_TRAIL_MAX) == n,
        "version 2 reads back with its trail");
    /* a version 1 file (the areas only, a bit per cell): read, the walked bits kept, no trail */
    v1_size = old_file(&fog, 1, NULL, 0, &v1);
    CHECK(amap_fog_deserialize(&back, v1, v1_size) == 0 && amap_fog_count(&back, 5, 1) == 99 + 21 &&
              amap_fog_trail_count(&back, -1) == 0 && back.distance == 0,
        "version 1 still reads (no trail)");
    CHECK(amap_fog_deserialize(&back, data, size - 8 - (size_t)amap_fog_trail_count(&fog, -1) * 8) != 0,
        "version 3 without its trail is not a file");
    free(data);
    free(v1);
    amap_fog_clear(&back);
    amap_fog_clear(&fog);
    CHECK(fog.trail == NULL && fog.distance == 0, "cleared: the trail too");
    amap_plan_free(&p);
}

int test_fog_run(void) {
    make_records();
    test_reach();
    test_wall();
    test_walk_and_file();
    test_walked_across();
    test_vertical();
    test_trail();
    if (failures == 0) {
        printf("automap fog: all tests passed\n");
    }
    return failures;
}
