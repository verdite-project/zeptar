/* Enemy Tracking's and Shot Leading's sums (port/include/port/enemy_tracking.h). */
#include <port/enemy_tracking.h>

#define TURN 4096
#define MOUSE_PACE 150      /* percent: the least that evens a mouse out with the pad (docs/GAMEPLAY.md, measured) */
#define FASTEST_TURN 128    /* units a tick: an enemy that turns this fast by itself gets no faster */
#define SLOWEST_SHOT 128    /* units a tick: slower ones are breath and clouds, not shots */
#define LEAD_PERCENT 50     /* of the way the player will have gone */
#define LONGEST_LEAD_TICKS 12

int port_tracking_pace(PortViewTurner turner, int stick_percent) {
    switch (turner) {
    case PORT_VIEW_BY_MOUSE:
        return MOUSE_PACE;
    case PORT_VIEW_BY_STICK:
        if (stick_percent < PORT_TRACKING_PACE_NONE) {
            return PORT_TRACKING_PACE_NONE;
        }
        return stick_percent < MOUSE_PACE ? stick_percent : MOUSE_PACE;
    case PORT_VIEW_BY_BUTTONS:
        break;
    }
    return PORT_TRACKING_PACE_NONE;
}

/* an angle as -2048 .. 2047 */
static int signed_angle(int angle) {
    return ((angle + TURN / 2) & (TURN - 1)) - TURN / 2;
}

int port_tracking_extra_turn(int facing, int target, int turned, int pace) {
    int left = signed_angle(target - facing);
    int way = turned < 0 ? -1 : 1;
    int speed = turned * way;
    int extra = speed * (pace - PORT_TRACKING_PACE_NONE) / 100;

    if (extra > FASTEST_TURN - speed) {
        extra = FASTEST_TURN - speed;
    }
    if (extra <= 0 || left * way <= 0) {
        return 0;
    }
    return way * (extra < left * way ? extra : left * way);
}

int port_shot_lead(int player_speed, int distance, int shot_speed) {
    int ticks;

    if (shot_speed < SLOWEST_SHOT || distance <= 0) {
        return 0;
    }
    ticks = distance / shot_speed;
    if (ticks > LONGEST_LEAD_TICKS) {
        ticks = LONGEST_LEAD_TICKS;
    }
    return player_speed * ticks * LEAD_PERCENT / 100;
}
