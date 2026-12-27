/* A controller's analog sticks in play: port/include/port/sticks.h, docs/CONTROLS.md "The sticks" */
#include <math.h>
#include <stdlib.h>

#include <port/sticks.h>

/* Verdite1's and Holyland's values */
#define STICK_DEADZONE 0.15f /* round: the push's length */
#define WALK_CURVE 1.0f
#define VIEW_CURVE 1.35f
#define FLIGHT_CURVE 1.0f
/* Tank reads each axis of the left stick on its own, so that a thumb a little off straight ahead walks straight and
 * a sideways push turns on the spot */
#define TANK_DEADZONE 0.3f
#define TANK_TURN_CURVE 2.0f

typedef struct {
    float x, y;
} Push;

/* 0 in the deadzone, then 0 .. 1 over the rest of the throw */
static float shaped(float length, float deadzone, float curve) {
    float share = (length - deadzone) / (1.0f - deadzone);

    if (length <= deadzone) {
        return 0.0f;
    }
    return powf(share > 1.0f ? 1.0f : share, curve);
}

static float shaped_axis(float position, float deadzone, float curve) {
    return copysignf(shaped(fabsf(position), deadzone, curve), position);
}

static Push shaped_stick(float x, float y, float curve) {
    Push out = { 0.0f, 0.0f };
    float length = sqrtf(x * x + y * y), scale;

    if (length <= STICK_DEADZONE) {
        return out;
    }
    scale = shaped(length, STICK_DEADZONE, curve) / length;
    out.x = x * scale;
    out.y = y * scale;
    return out;
}

/* the right stick; Tank reads only its up and down */
static Push view_push(const PortSticks *sticks, const PortStickOptions *options) {
    int twin = options->layout == PORT_STICKS_TWIN;
    Push push = shaped_stick(twin ? sticks->right_x : 0.0f, sticks->right_y, VIEW_CURVE);

    if (options->invert_x) {
        push.x = -push.x;
    }
    if (options->invert_y) {
        push.y = -push.y;
    }
    return push;
}

/* the left stick's walking */
static Push walk_push(const PortSticks *sticks, const PortStickOptions *options) {
    Push ahead = { 0.0f, 0.0f };

    if (options->layout == PORT_STICKS_TWIN) {
        return shaped_stick(sticks->left_x, sticks->left_y, WALK_CURVE);
    }
    ahead.y = shaped_axis(sticks->left_y, TANK_DEADZONE, WALK_CURVE);
    return ahead;
}

/* the turn: + right. Twin-Stick's is the right stick's, Tank's the left's */
static float turn_push(const PortSticks *sticks, const PortStickOptions *options) {
    return options->layout == PORT_STICKS_TWIN ? view_push(sticks, options).x
                                               : shaped_axis(sticks->left_x, TANK_DEADZONE, TANK_TURN_CURVE);
}

/* the whole units of `wanted`, its fraction kept for the next tick */
static int take_whole(PortStickAxis *axis, float wanted) {
    float total = wanted + axis->carry;
    int whole = (int)total;

    axis->carry = total - (float)whole;
    return whole;
}

/* `target`, at most `accel` from the speed of the tick before. The buttons' branch has already moved that speed (let
 * go, towards 0), so it is the one returned last; unless the game has set it since (a new area, a warp), which shows
 * as more than its one step away */
static int eased(const PortStickAxis *axis, PortViewSpeed now, int target) {
    int before = abs(now.speed - axis->speed) <= now.accel ? axis->speed : now.speed;

    if (target > before + now.accel) {
        return before + now.accel;
    }
    return target < before - now.accel ? before - now.accel : target;
}

/* one axis of the view, pushed by `push` (-1 .. 1, + the way the game's speed counts) */
static int view_speed(PortStickAxis *axis, float push, const PortStickOptions *options, PortViewSpeed now) {
    int twin = options->layout == PORT_STICKS_TWIN;

    if (push != 0.0f) {
        float top = (float)now.limit * (twin ? (float)options->view_speed_percent / 100.0f : 1.0f);
        int target = take_whole(axis, push * top);

        axis->speed = twin ? target : eased(axis, now, target);
        axis->driven = 1;
        return axis->speed;
    }
    axis->speed = twin && axis->driven && !now.button_held ? 0 : now.speed;
    axis->carry = 0.0f;
    axis->driven = 0;
    return axis->speed;
}

float port_stick_position(int sdl_value) {
    float position = (float)sdl_value / 32767.0f;

    return position < -1.0f ? -1.0f : position > 1.0f ? 1.0f : position;
}

int port_sticks_at_rest(const PortSticks *sticks, const PortStickOptions *options) {
    Push walk = walk_push(sticks, options);

    return walk.x == 0.0f && walk.y == 0.0f && view_push(sticks, options).y == 0.0f &&
           turn_push(sticks, options) == 0.0f;
}

PortSticks port_sticks_for_flight(const PortSticks *sticks) {
    Push left = shaped_stick(sticks->left_x, sticks->left_y, FLIGHT_CURVE);
    Push right = shaped_stick(sticks->right_x, sticks->right_y, FLIGHT_CURVE);
    PortSticks out = { left.x, left.y, right.x, right.y };

    return out;
}

int port_stick_turn(PortStickAxis *axis, const PortSticks *sticks, const PortStickOptions *options, PortViewSpeed now) {
    return view_speed(axis, -turn_push(sticks, options), options, now);
}

int port_stick_look(PortStickAxis *axis, const PortSticks *sticks, const PortStickOptions *options, PortViewSpeed now) {
    return view_speed(axis, view_push(sticks, options).y, options, now);
}

/* The game turns a velocity (r, a) into (r * |r|, a * |a|) / length(r, a). For that to be the push times the limit,
 * each part is the square root of its own share times the sum of both. */
static PortWalk walk_by(Push push, PortWalk now, int limit) {
    float across = fabsf(push.x), along = fabsf(push.y), top = (float)limit;

    if (push.x != 0.0f) {
        now.right = (int)lroundf(copysignf(top * sqrtf(across * (across + along)), push.x));
    }
    if (push.y != 0.0f) {
        now.ahead = (int)lroundf(copysignf(top * sqrtf(along * (across + along)), -push.y));
    }
    return now;
}

PortWalk port_stick_walk(const PortSticks *sticks, const PortStickOptions *options, PortWalk now, int limit) {
    return walk_by(walk_push(sticks, options), now, limit);
}

PortWalk port_keys_walk(PortWalkKeys keys, PortWalk now, int limit) {
    Push push = { (float)keys.right, (float)-keys.ahead };
    float length = sqrtf(push.x * push.x + push.y * push.y);

    if (length > 1.0f) { /* (a diagonal: a round stick's rim, no faster than straight ahead) */
        push.x /= length;
        push.y /= length;
    }
    return walk_by(push, now, limit);
}

int port_stick_walks_ahead(const PortSticks *sticks, const PortStickOptions *options) {
    return walk_push(sticks, options).y != 0.0f;
}
