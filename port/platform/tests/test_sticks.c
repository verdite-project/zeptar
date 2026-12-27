/* The sticks' arithmetic (port/include/port/sticks.h): the deadzones, the top speeds, the direction walked once the
 * game has evened out a diagonal, the carried fraction, easing, letting go, the options and the extremes. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <port/sticks.h>

#define DEGREES (3.14159265f / 180.0f)

static int failures;

#define CHECK(x) check((x), #x, __LINE__)
static void check(int ok, const char *what, int line) {
    if (!ok) {
        fprintf(stderr, "test_sticks.c:%d: %s\n", line, what);
        failures++;
    }
}

static const PortStickOptions tank = { PORT_STICKS_TANK, 100, 0, 0 };
static const PortStickOptions twin = { PORT_STICKS_TWIN, 100, 0, 0 };
static const PortViewSpeed standing = { 0, 40, 10, 0 }; /* (the turn's) */
static const PortWalk still = { 0, 0 };

static PortSticks left(float x, float y) {
    PortSticks s = { x, y, 0.0f, 0.0f };

    return s;
}

static PortSticks right(float x, float y) {
    PortSticks s = { 0.0f, 0.0f, x, y };

    return s;
}

static int turn_once(PortSticks s, const PortStickOptions *o) {
    PortStickAxis axis = { 0 };

    return port_stick_turn(&axis, &s, o, standing);
}

static int look_once(PortSticks s, const PortStickOptions *o) {
    PortStickAxis axis = { 0 };
    PortViewSpeed now = { 0, 32, 3, 0 };

    return port_stick_look(&axis, &s, o, now);
}

static PortWalk walk(PortSticks s, const PortStickOptions *o) {
    return port_stick_walk(&s, o, still, 192);
}

static void test_position(void) {
    CHECK(port_stick_position(0) == 0.0f);
    CHECK(port_stick_position(32767) == 1.0f);
    CHECK(port_stick_position(-32768) == -1.0f);
}

static void test_twin_view(void) {
    PortStickOptions fast = twin, inverted = twin;

    CHECK(turn_once(right(1, 0), &twin) == -40);
    CHECK(turn_once(right(-1, 0), &twin) == 40);
    CHECK(turn_once(right(0.15f, 0), &twin) == 0);
    CHECK(turn_once(left(1, 0), &twin) == 0);
    CHECK(look_once(right(0, -1), &twin) == -32);
    CHECK(look_once(right(0, 1), &twin) == 32);
    CHECK(look_once(right(0, -0.1f), &twin) == 0);
    /* half the throw past the deadzone, to the power 1.35: 0.306 of 40 */
    CHECK(turn_once(right(-0.5f, 0), &twin) == 12);
    /* past the rim (a square gate's corner): no more than the top speed */
    CHECK(turn_once(right(-1, -1), &twin) == 28);
    fast.view_speed_percent = 300;
    CHECK(turn_once(right(-1, 0), &fast) == 120);
    inverted.invert_x = inverted.invert_y = 1;
    CHECK(turn_once(right(1, 0), &inverted) == 40);
    CHECK(look_once(right(0, -1), &inverted) == 32);
}

static void test_twin_release(void) {
    PortStickAxis axis = { 0 };
    PortSticks pushed = right(-1, 0), rest = right(0, 0);
    PortViewSpeed now = standing;

    now.speed = port_stick_turn(&axis, &pushed, &twin, now);
    CHECK(now.speed == 40);
    now.speed = 30; /* the buttons' branch: let go, one step down */
    CHECK(port_stick_turn(&axis, &rest, &twin, now) == 0);
    now.speed = 10; /* the d-pad's own turn is the game's */
    now.button_held = 1;
    CHECK(port_stick_turn(&axis, &rest, &twin, now) == 10);
    now.speed = 5;
    now.button_held = 0;
    CHECK(port_stick_turn(&axis, &rest, &twin, now) == 5);
    /* let go of the stick with the d-pad held */
    now = standing;
    CHECK(port_stick_turn(&axis, &pushed, &twin, now) == 40);
    now.speed = 40;
    now.button_held = 1;
    CHECK(port_stick_turn(&axis, &rest, &twin, now) == 40);
}

static void test_carry(void) {
    PortStickAxis axis = { 0 };
    PortSticks slow = right(-0.25f, 0);
    float a_tick = 40.0f * powf(0.1f / 0.85f, 1.35f);
    int turned = 0, i;

    for (i = 0; i < 100; i++) {
        turned += port_stick_turn(&axis, &slow, &twin, standing);
    }
    CHECK(fabsf((float)turned - 100.0f * a_tick) <= 1.0f);
}

/* the game's own step for an axis nothing holds: towards 0 by accel */
static int let_go(int speed, int accel) {
    return speed > accel ? speed - accel : speed < -accel ? speed + accel : 0;
}

static void test_tank_view(void) {
    static const int up[] = { 10, 20, 30, 40, 40 };
    PortStickAxis axis = { 0 };
    PortSticks pushed = left(-1, 0), rest = left(0, 0);
    PortViewSpeed now = standing;
    PortStickOptions fast = tank;
    int i;

    for (i = 0; i < 5; i++) {
        now.speed = let_go(port_stick_turn(&axis, &pushed, &tank, now), now.accel);
        CHECK(axis.speed == up[i]);
    }
    CHECK(port_stick_turn(&axis, &rest, &tank, now) == 30); /* the game slows it */
    /* the game stopped the player since: from there, not from the speed before */
    axis.speed = 40;
    now.speed = 0;
    CHECK(port_stick_turn(&axis, &pushed, &tank, now) == 10);
    CHECK(turn_once(left(0.3f, -1), &tank) == 0); /* nearly straight ahead: no turn */
    CHECK(turn_once(right(1, 0), &tank) == 0);
    fast.view_speed_percent = 300; /* (Twin-Stick's alone) */
    axis.speed = now.speed = 40;
    CHECK(port_stick_turn(&axis, &pushed, &fast, now) == 40);
    CHECK(look_once(right(1, 0), &tank) == 0);
    CHECK(look_once(right(0, -1), &tank) == -3);
}

static void test_walk(void) {
    CHECK(walk(left(0, -1), &twin).ahead == 192 && walk(left(0, -1), &twin).right == 0);
    CHECK(walk(left(0, 1), &twin).ahead == -192);
    CHECK(walk(left(1, 0), &twin).right == 192 && walk(left(1, 0), &twin).ahead == 0);
    CHECK(walk(left(0.1f, 0.1f), &twin).right == 0 && walk(left(0.1f, 0.1f), &twin).ahead == 0);
    CHECK(walk(left(0, -1), &tank).ahead == 192);
    CHECK(walk(left(1, 0), &tank).right == 0);
    CHECK(walk(left(0, -0.3f), &tank).ahead == 0);
    CHECK(walk(right(1, 1), &twin).right == 0 && walk(right(1, 1), &twin).ahead == 0);
}

/* what player_update_walk makes of a velocity, against the push */
static void test_walk_direction(void) {
    int degrees;

    for (degrees = 0; degrees < 360; degrees += 5) {
        float x = cosf((float)degrees * DEGREES), y = sinf((float)degrees * DEGREES);
        PortWalk w = walk(left(x, y), &twin);
        float r = (float)w.right, a = (float)w.ahead, length = sqrtf(r * r + a * a);
        float got_x = r * fabsf(r) / length, got_y = -a * fabsf(a) / length;

        CHECK(fabsf(got_x - 192.0f * x) < 2.0f);
        CHECK(fabsf(got_y - 192.0f * y) < 2.0f);
    }
}

static void test_walk_keeps_buttons(void) {
    PortSticks ahead = left(0, -1), rest = left(0, 0);
    PortWalk stepping = { 96, 48 }, w = port_stick_walk(&ahead, &twin, stepping, 192);

    CHECK(w.right == 96 && w.ahead == 192);
    w = port_stick_walk(&rest, &twin, stepping, 192);
    CHECK(w.right == 96 && w.ahead == 48);
    w = port_stick_walk(&ahead, &twin, stepping, 0); /* paralysed */
    CHECK(w.ahead == 0);
}

/* Instant WASD: each way the keys can point is the twin layout's stick at its rim; no key leaves the walk alone */
static void test_walk_keys(void) {
    PortWalk stepping = { 96, 48 };
    int right, ahead;

    for (right = -1; right <= 1; right++) {
        for (ahead = -1; ahead <= 1; ahead++) {
            PortWalkKeys keys = { right, ahead };
            float length = sqrtf((float)(right * right + ahead * ahead));
            PortSticks pushed = left(0, 0);
            PortWalk got = port_keys_walk(keys, stepping, 192), want;

            if (length > 0) {
                pushed = left((float)right / length, (float)-ahead / length);
            }
            want = port_stick_walk(&pushed, &twin, stepping, 192);
            CHECK(abs(got.right - want.right) <= 1 && abs(got.ahead - want.ahead) <= 1);
        }
    }
    {
        PortWalkKeys ahead_key = { 0, 1 }, back_key = { 0, -1 }, none = { 0, 0 };
        PortWalk still = { 0, 0 }, forward = { 0, 192 };

        CHECK(port_keys_walk(ahead_key, still, 192).ahead == 192); /* at once */
        CHECK(port_keys_walk(back_key, forward, 192).ahead == -192); /* and round at once */
        CHECK(port_keys_walk(none, forward, 192).ahead == 192);
        CHECK(port_keys_walk(ahead_key, still, 0).ahead == 0); /* paralysed */
    }
}

static void test_walks_ahead(void) {
    PortSticks ahead = left(0, -0.5f), aside = left(1, 0);

    CHECK(port_stick_walks_ahead(&ahead, &twin) && port_stick_walks_ahead(&ahead, &tank));
    CHECK(!port_stick_walks_ahead(&aside, &twin) && !port_stick_walks_ahead(&aside, &tank));
}

/* let go, a real stick rests a little off its middle; each layout has its own reach before anything answers */
static void test_at_rest(void) {
    PortSticks middle = { 0.0f, 0.0f, 0.0f, 0.0f }, worn = { 0.05f, -0.06f, -0.04f, 0.08f };
    PortSticks walking = left(0, -0.5f), turning = right(0.5f, 0), looking = right(0, 0.5f), aside = left(0.2f, 0);

    CHECK(port_sticks_at_rest(&middle, &twin) && port_sticks_at_rest(&middle, &tank));
    CHECK(port_sticks_at_rest(&worn, &twin) && port_sticks_at_rest(&worn, &tank));
    CHECK(!port_sticks_at_rest(&walking, &twin) && !port_sticks_at_rest(&walking, &tank));
    CHECK(!port_sticks_at_rest(&looking, &twin) && !port_sticks_at_rest(&looking, &tank));
    CHECK(!port_sticks_at_rest(&turning, &twin) && port_sticks_at_rest(&turning, &tank));
    CHECK(!port_sticks_at_rest(&aside, &twin) && port_sticks_at_rest(&aside, &tank));
}

static void test_flight(void) {
    PortSticks worn = { 0.05f, -0.06f, -0.04f, 0.08f }, full = { 0.0f, -1.0f, 1.0f, 0.0f }, half = left(0.575f, 0);
    PortSticks got = port_sticks_for_flight(&worn);

    CHECK(got.left_x == 0.0f && got.left_y == 0.0f && got.right_x == 0.0f && got.right_y == 0.0f);
    got = port_sticks_for_flight(&full);
    CHECK(got.left_x == 0.0f && got.left_y == -1.0f && got.right_x == 1.0f && got.right_y == 0.0f);
    got = port_sticks_for_flight(&half); /* half the throw past the deadzone */
    CHECK(fabsf(got.left_x - 0.5f) < 0.001f);
}

static void test_no_limit(void) {
    PortStickAxis axis = { 0 };
    PortSticks pushed = right(1, 0);
    PortViewSpeed stopped = { 0, 0, 0, 0 };

    CHECK(port_stick_turn(&axis, &pushed, &twin, stopped) == 0);
}

int main(void) {
    test_position();
    test_twin_view();
    test_twin_release();
    test_carry();
    test_tank_view();
    test_walk();
    test_walk_direction();
    test_walk_keeps_buttons();
    test_walk_keys();
    test_walks_ahead();
    test_at_rest();
    test_flight();
    test_no_limit();
    if (failures == 0) {
        printf("sticks: ok\n");
    }
    return failures != 0;
}
