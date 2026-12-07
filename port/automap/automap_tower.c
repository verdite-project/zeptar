/*
 * The automap's Tower view logic (port/automap/automap_tower.h, docs/AUTOMAP.md "The Tower view"). Pure code.
 */
#include <stddef.h>

#include "automap_tower.h"

const AmapTowerGroup amap_tower_groups[AMAP_TOWER_GROUPS] = {
    { 0, 4, { 4, 5, 1, 6 } },
    { 1, 6, { 11, 27, 12, 28, 15, 33 } },
    { 2, 4, { 3, 20, 24, 18 } },
    { 3, 4, { 10, 21, 32, 37 } },
    { 4, 4, { 9, 8, 13, 38 } },
    { 5, 2, { 2, 17 } },
    { 6, 4, { 25, 26, 14, 23 } },
    { -1, 8, { 0, 40, 41, 30, 44, 45, 46, 47 } },
};

/* menu_area_info_draw's u8 total[48] (src/game/menu/menu_draw.c) */
static const unsigned char kill_totals[48] = {
    255, 18, 25, 21, 20, 19, 20, 255, 25, 27, 29, 32, 28, 24, 26, 23,
    255, 19, 25, 255, 27, 13, 255, 22, 24, 23, 22, 32, 24, 255, 255, 255,
    32, 12, 255, 255, 255, 11, 4, 255, 255, 255, 255, 255, 255, 255, 255, 0,
};

int amap_tower_group_of(int area) {
    int g, k;

    for (g = 0; g < AMAP_TOWER_GROUPS; g++) {
        for (k = 0; k < amap_tower_groups[g].count; k++) {
            if (amap_tower_groups[g].areas[k] == area) {
                return g;
            }
        }
    }
    return -1;
}

int amap_tower_group_known(int group, const int visited[48]) {
    int k;

    if (group < 0 || group >= AMAP_TOWER_GROUPS) {
        return 0;
    }
    for (k = 0; k < amap_tower_groups[group].count; k++) {
        if (visited[amap_tower_groups[group].areas[k]]) {
            return 1;
        }
    }
    return 0;
}

int amap_kill_total(int area) {
    return area >= 0 && area < 48 ? kill_totals[area] : 255;
}

int amap_kill_percent(int area, int kills) {
    int g = amap_tower_group_of(area), total = amap_kill_total(area);

    if (g < 0 || amap_tower_groups[g].world < 0 || total == 255 || total == 0) {
        return -1;
    }
    return kills * 100 / total;
}

void amap_explored(const PortAutomapPlan *p, int *seen, int *floor) {
    long cells, c;
    int n;

    *seen = *floor = 0;
    if (p == NULL || p->layers == NULL) {
        return;
    }
    cells = (long)p->width * p->height;
    for (c = 0; c < cells; c++) {
        const PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];
        int open = 0, lit = 0;

        for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
            if (!(l[n].flags & PORT_AUTOMAP_WALL)) {
                open = 1;
                lit |= (p->seen[c] >> n) & 1;
            }
        }
        *floor += open;
        *seen += lit;
    }
}

int amap_percent(int part, int whole) {
    return whole > 0 ? (int)((long long)part * 100 / whole) : 0;
}

int amap_links_add(int *links, int count, int max, const PortAutomapMarker *markers, int n, int here) {
    int i, k;

    for (i = 0; i < n; i++) {
        int to = markers[i].area, known = 0;

        if (markers[i].kind != PORT_AUTOMAP_MARK_EXIT || to == here || to < 0 || to >= 48) {
            continue;
        }
        for (k = 0; k < count; k++) {
            known |= links[k] == to;
        }
        if (!known && count < max) {
            links[count++] = to;
        }
    }
    return count;
}
