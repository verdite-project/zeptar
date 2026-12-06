/*
 * The automap's Tower view logic (port/automap/automap_tower.c, docs/AUTOMAP.md "Tests"): the groups cover the 36
 * areas once each, the Triangle page's kill percent (its totals, its rounding, the areas it does not list), a world
 * named once one of its areas is visited, the explored part of a plan (open floor cells seen) and the ways between
 * areas. Run from test_plan.c's main.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_tower.h"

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

static void test_groups(void) {
    /* the 36 areas (docs/AUTOMAP.md "Areas and blocks") */
    static const int areas[36] = { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 20, 21, 23, 24, 25, 26,
        27, 28, 30, 32, 33, 37, 38, 40, 41, 44, 45, 46, 47 };
    int seen[48] = { 0 }, g, k, total = 0, worlds = 0;

    for (g = 0; g < AMAP_TOWER_GROUPS; g++) {
        for (k = 0; k < amap_tower_groups[g].count; k++) {
            int a = amap_tower_groups[g].areas[k];

            CHECK(a >= 0 && a < 48, "group %d holds area %d", g, a);
            if (a >= 0 && a < 48) {
                seen[a]++;
            }
            total++;
            worlds += amap_tower_groups[g].world >= 0;
            CHECK(amap_tower_group_of(a) == g, "area %d's group %d, not %d", a, amap_tower_group_of(a), g);
        }
    }
    CHECK(total == 36, "%d areas in the groups, not 36", total);
    CHECK(worlds == 28, "%d areas in the seven worlds (the Triangle page lists 28)", worlds);
    for (k = 0; k < 36; k++) {
        CHECK(seen[areas[k]] == 1, "area %d in %d groups", areas[k], seen[areas[k]]);
    }
    CHECK(amap_tower_group_of(7) == -1 && amap_tower_group_of(39) == -1, "7 and 39 are no areas");
    CHECK(amap_tower_groups[0].world == 0 && amap_tower_groups[0].areas[0] == 4, "the page's first world, first area 4");
    CHECK(amap_tower_groups[7].world == -1, "the tower's own group last");
}

static void test_kills(void) {
    CHECK(amap_kill_total(1) == 18 && amap_kill_total(38) == 4 && amap_kill_total(0) == 255, "totals");
    CHECK(amap_kill_percent(1, 9) == 50, "9 of 18: 50");
    CHECK(amap_kill_percent(1, 18) == 100, "18 of 18: 100");
    CHECK(amap_kill_percent(3, 1) == 4, "1 of 21: 4 (rounded down, as the page draws it)");
    CHECK(amap_kill_percent(38, 3) == 75, "3 of 4: 75");
    CHECK(amap_kill_percent(12, 0) == 0, "none killed: 0");
    CHECK(amap_kill_percent(0, 5) == -1, "the stairwell: not on the page");
    CHECK(amap_kill_percent(30, 5) == -1, "VOID: not on the page (255)");
    CHECK(amap_kill_percent(47, 0) == -1, "a shop: not on the page (0)");
    CHECK(amap_kill_percent(7, 0) == -1, "no area: not on the page");
}

static void test_known(void) {
    int visited[48] = { 0 };

    CHECK(!amap_tower_group_known(0, visited), "nothing visited: \"???\"");
    visited[6] = 1;
    CHECK(amap_tower_group_known(0, visited), "area 6 visited: its world named");
    CHECK(!amap_tower_group_known(1, visited), "another world still \"???\"");
    CHECK(!amap_tower_group_known(-1, visited) && !amap_tower_group_known(AMAP_TOWER_GROUPS, visited), "bad groups");
}

/* a plan of 5 x 1 cells, set by hand */
static void test_explored(void) {
    PortAutomapLayer layers[5 * PORT_AUTOMAP_LAYERS];
    unsigned char seen[5] = { 0 };
    PortAutomapPlan p;
    int s, f, i;

    memset(&p, 0, sizeof p);
    for (i = 0; i < 5 * PORT_AUTOMAP_LAYERS; i++) {
        layers[i].y = PORT_AUTOMAP_NO_Y;
        layers[i].kind = PORT_AUTOMAP_NONE;
        layers[i].flags = 0;
        layers[i].block = 0;
    }
    p.width = 5;
    p.height = 1;
    p.layers = layers;
    p.seen = seen;
    /* 0: a floor, seen; 1: a floor, not seen; 2: a wall only, seen (not floor); 3: a wall over a floor below, the
     * wall seen, the floor not; 4: nothing */
    layers[0].y = 0;
    layers[0].kind = PORT_AUTOMAP_FLOOR;
    seen[0] = 1;
    layers[PORT_AUTOMAP_LAYERS].y = 0;
    layers[PORT_AUTOMAP_LAYERS].kind = PORT_AUTOMAP_WATER;
    layers[2 * PORT_AUTOMAP_LAYERS].y = 0;
    layers[2 * PORT_AUTOMAP_LAYERS].kind = PORT_AUTOMAP_FLOOR;
    layers[2 * PORT_AUTOMAP_LAYERS].flags = PORT_AUTOMAP_WALL;
    seen[2] = 1;
    layers[3 * PORT_AUTOMAP_LAYERS].y = -4096;
    layers[3 * PORT_AUTOMAP_LAYERS].kind = PORT_AUTOMAP_FLOOR;
    layers[3 * PORT_AUTOMAP_LAYERS].flags = PORT_AUTOMAP_WALL;
    layers[3 * PORT_AUTOMAP_LAYERS + 1].y = 0;
    layers[3 * PORT_AUTOMAP_LAYERS + 1].kind = PORT_AUTOMAP_FLOOR;
    seen[3] = 1;
    amap_explored(&p, &s, &f);
    CHECK(f == 3 && s == 1, "3 open floor cells, 1 seen (not %d, %d)", f, s);
    CHECK(amap_percent(s, f) == 33, "a third: 33%%");
    seen[3] = 3;
    seen[1] = 1;
    amap_explored(&p, &s, &f);
    CHECK(f == 3 && s == 3 && amap_percent(s, f) == 100, "all seen: 100%% (not %d of %d)", s, f);
    amap_explored(NULL, &s, &f);
    CHECK(s == 0 && f == 0, "no plan: nothing");
    CHECK(amap_percent(0, 0) == 0 && amap_percent(1, 3) == 33 && amap_percent(2, 3) == 66, "percents round down");
}

static PortAutomapMarker mark(int kind, int area) {
    PortAutomapMarker m;

    memset(&m, 0, sizeof m);
    m.kind = kind;
    m.area = area;
    return m;
}

static void test_links(void) {
    PortAutomapMarker m[6];
    int links[3], n;

    m[0] = mark(PORT_AUTOMAP_MARK_EXIT, 3);
    m[1] = mark(PORT_AUTOMAP_MARK_EXIT, 3);
    m[2] = mark(PORT_AUTOMAP_MARK_DOOR, 9);
    m[3] = mark(PORT_AUTOMAP_MARK_EXIT, 7); /* (a passage within area 7) */
    m[4] = mark(PORT_AUTOMAP_MARK_EXIT, 5);
    m[5] = mark(PORT_AUTOMAP_MARK_EXIT, 60);
    n = amap_links_add(links, 0, 3, m, 6, 7);
    CHECK(n == 2 && links[0] == 3 && links[1] == 5, "ways to 3 and 5, once each (not %d)", n);
    n = amap_links_add(links, n, 3, m, 6, 3);
    CHECK(n == 3 && links[2] == 7, "then 7 from area 3's list (%d)", n);
    m[0] = mark(PORT_AUTOMAP_MARK_EXIT, 11);
    n = amap_links_add(links, n, 3, m, 1, 3);
    CHECK(n == 3, "no more than max");
}

int test_tower_run(void) {
    test_groups();
    test_kills();
    test_known();
    test_explored();
    test_links();
    return failures;
}
