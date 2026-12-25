/*
 * How mods' scripts change the way the player moves (port/include/port/player_moves.h).
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/world/vis.h>
#include <game/player/player.h>
#include <game/player/player_ids.h>

#include <port/cheats.h>
#include <port/player_moves.h>

#define GRAVITY 48         /* a tick, as player_update_motion's */
#define LONGEST_STEP 192   /* the game's own walk: its collision is made for no more at once */
#define EYES 1600
#define NEAR_GROUND 32     /* player_update_motion's own */
#define HEAD_ROOM 256      /* collision_test_map's, over the eyes */
#define LEAST_PUSH 8

static int pace = PORT_PACE_USUAL;
static struct {
    int x, z;
    int up;     /* of a leap that has not begun */
    int rising; /* of one that goes on: units this tick */
} push;
static int is_on_ground;

int port_player_pace(void) {
    return pace;
}

void port_player_set_pace(int percent) {
    pace = percent < 0 ? 0 : percent > PORT_PACE_MOST ? PORT_PACE_MOST : percent;
}

void port_player_push(int x, int up, int z) {
    push.x = x;
    push.z = z;
    push.up = up > 0 ? up : 0;
}

int port_player_on_ground(void) {
    return is_on_ground;
}

void port_player_moves_as_before(void) {
    pace = PORT_PACE_USUAL;
    push.x = push.z = push.up = push.rising = 0;
}

/* The push's part of the way, along walls as in walking */
static void move_along(void) {
    int length = SquareRoot0(push.x * push.x + push.z * push.z);
    int heading = ratan2(push.z, push.x);
    int vertical = viewer.vertical_speed;

    viewer.vertical_speed = 0; /* (walking and falling are after this) */
    while (length > 0) {
        int step = length < LONGEST_STEP ? length : LONGEST_STEP;

        player_move(heading, step);
        length -= step;
    }
    viewer.vertical_speed = vertical;
}

void port_hook_player_limits(void) {
    int may_move = (viewer.state == VIEWER_STATE_NORMAL || viewer.state == VIEWER_STATE_QUICK_ITEM) && area_state.loading != 1 &&
                   vis_table_a.object_sequence_state == 0;
    int walk;

    walk = pace * port_cheat_move_speed() / PORT_MOVE_SPEED_USUAL;
    walk = walk > PORT_PACE_MOST ? PORT_PACE_MOST : walk; /* (the longest step the walls stop) */
    viewer.walk_speed_max = viewer.walk_speed_max * walk / PORT_PACE_USUAL;
    if (!may_move) {
        push.x = push.z = push.up = push.rising = 0;
        return;
    }
    if (push.x == 0 && push.z == 0) {
        return;
    }
    move_along();
    if (is_on_ground && push.up == 0) { /* (none is lost in the air) */
        push.x -= push.x / 4;
        push.z -= push.z / 4;
        if (push.x * push.x + push.z * push.z < LEAST_PUSH * LEAST_PUSH) {
            push.x = push.z = 0;
        }
    }
}

void port_hook_player_vertical_speed(void) {
    int over_floor = vis_lists.next_floor_dist - EYES;

    if (push.up > 0) {
        push.rising = push.up;
        push.up = 0;
    } else if (over_floor < 0) {
        push.rising = 0; /* (stepped on something) */
    }
    if (push.rising > 0 && vis_lists.ceiling_dist < HEAD_ROOM + push.rising) {
        push.rising = 0;
        viewer.vertical_speed = 0;
    }
    is_on_ground = push.rising == 0 && over_floor >= -NEAR_GROUND * 8 && over_floor < NEAR_GROUND;
    if (push.rising > 0) {
        viewer.vertical_speed = -push.rising;
        push.rising -= GRAVITY;
    }
}
