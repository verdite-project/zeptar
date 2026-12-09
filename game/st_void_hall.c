/*
 * The Void's last hall (area 30, FDAT_302.BIN, src/maps/302_void/): two fixes, always on (docs/GAMEPLAY.md, "The
 * Void's hall"), since without them the game cannot be finished.
 *
 * The game's own paths (decomp names; the overlay's words are static in its header.c):
 * - The hall is one stretch of corridor walked forever: map_update_events moves the player and every creature
 *   back 24576 when the viewer's z passes 288768 (hall word + 1) and forward 24576 when it falls below 264192
 *   (hall word - 1). The hall word, fdat_801ee470, is held at 1 at most until the lizard (table A entry 3) is
 *   beaten (fdat_801ee478 0xff, after its fade and talk 1). At exactly 3 the demon king (entry 5) is let in
 *   (map_set_block_zones(2), spawn_chance 100) and talks once the viewer is past z 266240.
 * - Table B entry 9's square (map_warp_player) starts it all: the viewer put in the hall at z 262144 facing +z,
 *   the hall word 1 (0 the same frame, as 262144 is below the hall), the armored knight (entry 0) woken. The
 *   knight's death runs map_transform_creature, which puts the lizard in its place and leaves fdat_801ee474
 *   0xff.
 * - map_restore_progress, the area's loaded hook, runs on every load of the area, after area_restore_snapshot
 *   has set the creatures killed here GONE: it zeroes the knight's and the lizard's words; the hall word starts
 *   over at 0 with the overlay's .bss.
 *
 * 1. void_hall_loaded, at the end of map_restore_progress. The PS1 has no save point in the Void, so the area is
 *    only ever loaded from outside the hall. The port's quick save works anywhere, and a quick save image made in
 *    the hall loads the area with the viewer already in it, past the square that sets the hall up. The knight
 *    and the lizard come back GONE but with their words 0, so the lizard is never seen beaten (its hp is the
 *    file's, not 0), the hall word stays at 1 at most and the king never comes; a knight or lizard not yet
 *    beaten is not there at all (only the square wakes the knight, only its death brings the lizard). With the
 *    viewer in the hall:
 *    - both beaten: the words are rebuilt from the killed list as the game left them, the knight's scene and the
 *      lizard 0xff and the hall word 1, the most it can be while the lizard lives (the knight's fight starts at
 *      0, one step from the hall's forward end), so two hall lengths forward bring the king;
 *    - otherwise the hall starts over: the viewer is put on the square, which map_update_events takes on its
 *      next frame, and the knight is woken again (a beaten knight too, since the lizard comes only from its
 *      death).
 * 2. void_hall_back, after the hall moves forward: the hall word has no floor, so a player who walks the wrong
 *    way after the lizard's speech drives it below 0 (-28 has been seen) and must walk as many hall lengths back
 *    before the king can come, with nothing to tell them. It is held at 0: however far the player wanders,
 *    turning round takes at most 3 hall lengths.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <port/gameplay.h>
#include <port/host.h>

/* map_update_events's bounds: below HALL_MIN the hall moves forward, above HALL_MAX back */
#define HALL_MIN 264192
#define HALL_MAX 288768
/* map_warp_player's arrival x and y: the hall is a corridor along z there. The way to the square runs beside it,
 * at x 262144 over the same z. */
#define HALL_X 284672
#define HALL_Y 260544
#define HALL_REACH 8192
#define KNIGHT 0 /* table A */
#define LIZARD 3
#define SQUARE 9 /* table B: map_warp_player's square */
#define DONE 0xff

static int in_hall(void) {
    int dx = viewer.position.vx - HALL_X;
    int dy = viewer.position.vy - HALL_Y;

    return viewer.position.vz >= HALL_MIN && viewer.position.vz <= HALL_MAX && dx > -HALL_REACH &&
           dx < HALL_REACH && dy > -HALL_REACH && dy < HALL_REACH;
}

void port_hook_void_hall_loaded(int *hall, int *knight_scene, int *lizard_beaten) {
    Creature *knight = &vis_table_a.entries[KNIGHT];
    Creature *lizard = &vis_table_a.entries[LIZARD];
    AreaObject *square = &vis_table_b.entries[SQUARE];

    if (!in_hall()) {
        return;
    }
    if (knight->state == CREATURE_STATE_GONE && lizard->state == CREATURE_STATE_GONE) {
        *knight_scene = DONE;
        *lizard_beaten = DONE;
        *hall = 1;
        port_log("[void] hall rebuilt at %d %d %d: knight and lizard beaten, hall 1\n", (int)viewer.position.vx,
            (int)viewer.position.vy, (int)viewer.position.vz);
        return;
    }
    port_log("[void] hall started over: knight %s, lizard %s; viewer %d %d %d to the square at %d %d\n",
        knight->state == CREATURE_STATE_GONE ? "beaten" : "not beaten",
        lizard->state == CREATURE_STATE_GONE ? "beaten" : "not beaten", (int)viewer.position.vx,
        (int)viewer.position.vy, (int)viewer.position.vz, (int)square->position.vx, (int)square->position.vz);
    viewer.position.vx = square->position.vx;
    viewer.position.vz = square->position.vz;
}

void port_hook_void_hall_back(int *hall) {
    if (*hall < 0) {
        *hall = 0;
        port_log("[void] hall word held at 0\n");
    }
}
