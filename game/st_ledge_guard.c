/*
 * The stairwell ledge guard (the setting ledge_guard, on by default): in the Tower's stairwell (areas 0, 40 and 41)
 * a step that would leave the floor for a drop is refused, or turned along the edge.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <psyq/libc.h>
#include <game/core/data.h>
#include <game/player/player.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <game/math/math.h>
#include <game/collision/collision.h>
#include <port/gameplay.h>

#define EYE_HEIGHT 1600 /* the floor's distance below a standing viewer's position */
#define DROP_MAX 1024   /* further below the feet than this is a ledge, not a stair */
#define MAP_ONLY 2      /* collision_query's tests: the map's geometry */
#define WALLS (2 | 8)   /* its hits: a wall, a low wall */

/* Whether a step from `from` to `to` ends over floor, and (walled) crosses no wall on the way. Overwrites
 * vis_lists. */
static int step_ok(const VECTOR *from, const VECTOR *to, int walled) {
    vis_lists.position = *from;
    vis_lists.radius = 256;
    vis_lists.height = EYE_HEIGHT;
    vis_lists.tests = MAP_ONLY;
    if (walled) {
        vis_lists.velocity.vx = to->vx - from->vx;
        vis_lists.velocity.vy = to->vy - from->vy;
        vis_lists.velocity.vz = to->vz - from->vz;
        vis_lists.heading = ratan2(vis_lists.velocity.vz, vis_lists.velocity.vx);
        if (collision_query(&vis_lists) & WALLS) {
            return 0;
        }
    }

    vis_lists.position = *to;
    memset(&vis_lists.velocity, 0, sizeof(vis_lists.velocity));
    vis_lists.heading = 9999;
    collision_query(&vis_lists);
    return vis_lists.floor_dist - EYE_HEIGHT <= DROP_MAX;
}

static void guard(const VECTOR *from) {
    /* turns of the refused step to try, to slide along the edge: 22.5, 45 and 67.5 degrees either way */
    static const int turns[] = { 256, -256, 512, -512, 768, -768 };
    int dx = viewer.position.vx - from->vx;
    int dz = viewer.position.vz - from->vz;
    VECTOR at = viewer.position;
    int i;

    if ((dx == 0 && dz == 0) || step_ok(from, &at, 0)) {
        return;
    }

    at.vx = from->vx;
    at.vz = from->vz;
    if (!step_ok(from, &at, 0)) {
        return; /* already off the floor: falling */
    }

    for (i = 0; i < (int)(sizeof(turns) / sizeof(turns[0])); i++) {
        int c = rcos(turns[i]);
        int s = rsin(turns[i]);
        /* the step turned and shortened to its part along that heading */
        int x = (dx * c - dz * s) / 4096 * c / 4096;
        int z = (dx * s + dz * c) / 4096 * c / 4096;

        at.vx = from->vx + x;
        at.vz = from->vz + z;
        if (step_ok(from, &at, 1)) {
            viewer.position.vx = at.vx;
            viewer.position.vz = at.vz;
            return;
        }
    }

    viewer.position.vx = from->vx;
    viewer.position.vz = from->vz;
}

void port_hook_player_move(const void *from) {
    static CollisionState saved; /* the move's collision results, which player_update_motion still reads */
    VECTOR start;

    if (!port_ledge_guard_enabled() || (area_state.loaded_area != 0 && area_state.loaded_area != 40 &&
                                        area_state.loaded_area != 41)) {
        return;
    }

    saved = vis_lists;
    start = *(const VECTOR *)from;
    guard(&start);
    vis_lists = saved;
}
