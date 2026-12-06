/*
 * The automap's Tower view logic (port/automap/automap_tower.c, docs/AUTOMAP.md "The Tower view").
 *
 * Pure code, like the plan builder: no game headers, no host library but the C library (the unit test feeds it
 * synthetic plans and markers). The grouping and the kill totals are the game's own (the Triangle page's list in
 * menu_area_info_run and its totals in menu_area_info_draw), copied as data.
 */
#ifndef PORT_AUTOMAP_TOWER_H
#define PORT_AUTOMAP_TOWER_H

#include <port/automap.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AMAP_TOWER_GROUPS 8
#define AMAP_TOWER_GROUP_AREAS 8

typedef struct {
    int world;  /* the world's name (st_names_world 0..6); -1 the tower's own group (area 0's name) */
    int count;
    int areas[AMAP_TOWER_GROUP_AREAS];
} AmapTowerGroup;
/* the seven worlds as the Triangle page lists them (src/game/menu/options.c menu_area_info_run's areas[]: world ids
 * 90..96 and their areas, in its order), then the areas it leaves out: the tower's stairwell (0, 40, 41), VOID (30)
 * and the shops (44-47) */
extern const AmapTowerGroup amap_tower_groups[AMAP_TOWER_GROUPS];

/* the group of an area, -1 when it is not one of the 36 */
int amap_tower_group_of(int area);
/* whether the Triangle page names a group: at least one of its areas visited (else it shows "???", its 99) */
int amap_tower_group_known(int group, const int visited[48]);
/* the Triangle page's total of an area (menu_area_info_draw's u8 total[48]: 255 for the areas it does not list) */
int amap_kill_total(int area);
/* the Triangle page's kill percent: kills * 100 / total (integer, as it draws it); -1 when the page does not list the
 * area (not in a world, or a total of 255 or 0) */
int amap_kill_percent(int area, int kills);
/* the plan's open floor cells (a layer not flagged wall) and the ones of them seen (a seen open layer) */
void amap_explored(const PortAutomapPlan *plan, int *seen, int *floor);
/* part * 100 / whole, rounded down; 0 when whole is 0 */
int amap_percent(int part, int whole);
/* the areas the ways out (exit markers) of area `here` lead to, added to links (count of them so far, at most max)
 * without repeats and without `here`; the new count */
int amap_links_add(int *links, int count, int max, const PortAutomapMarker *markers, int n, int here);

#ifdef __cplusplus
}
#endif

#endif
