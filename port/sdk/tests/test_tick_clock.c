/* The game's speed as whole vblanks (port/sdk/tick_clock.h, docs/GAMEPLAY.md "Game speed"): every percent exact over a
 * minute and over an hour, the spacing even to a vblank, the carried fraction the even time's, what drops it, the menu
 * cursor's blink, and the status timers' seconds at any speed. */
#include <math.h>
#include <stdio.h>

#include <port/host.h>
#include <port/status_hud.h>

#include "../tick_clock.h"

static int failures;

#define CHECK(c, ...)                     \
    do {                                  \
        if (!(c)) {                       \
            printf("FAIL: " __VA_ARGS__); \
            printf("\n");                 \
            failures++;                   \
        }                                 \
    } while (0)

static void start(int percent) {
    tick_clock_set_speed(percent);
    tick_clock_reset();
    tick_clock_blink_reset();
}

/* ticks on time from vblank 1000: tick k at floor(k * 300 / percent), its even time k * 300 / percent */
static void exact(int percent, int vblanks) {
    unsigned int now = 1000;
    int k, ticks = vblanks * percent / 300;

    start(percent);
    for (k = 1; k <= ticks; k++) {
        int wait = tick_clock_next(now);
        double even;

        if (tick_clock_last() != wait) {
            CHECK(0, "%d%%: the last wait", percent);
            return;
        }
        now += (unsigned int)wait;
        tick_clock_arrived(now, 0);
        even = (double)k * 300.0 / percent;
        if (wait < 300 / percent || wait > (300 + percent - 1) / percent || now - 1000 != (unsigned int)(k * 300 / percent) ||
                fabs(now - 1000 + tick_clock_fraction(now) - even) > 1e-6) {
            CHECK(0, "%d%%: tick %d after %d vblanks, at %u + %.3f, not %.3f", percent, k, wait, now - 1000,
                tick_clock_fraction(now), even);
            return;
        }
    }
    CHECK(now - 1000 + tick_clock_fraction(now) + 1e-6 >= (double)ticks * 300.0 / percent, "%d%%: the end", percent);
}

static void spacing(int percent, const int *waits, int n) {
    unsigned int now = 50;
    int i;

    start(percent);
    for (i = 0; i < n; i++) {
        int wait = tick_clock_next(now);

        CHECK(wait == waits[i], "%d%%: tick %d waits %d, not %d", percent, i, wait, waits[i]);
        now += (unsigned int)wait;
        tick_clock_arrived(now, 0);
    }
}

static void dropped(void) {
    unsigned int now = 100;

    start(125); /* 2.4 vblanks */
    now += (unsigned int)tick_clock_next(now);
    tick_clock_arrived(now, 0);
    CHECK(now == 102 && fabs(tick_clock_fraction(now) - 0.4) < 1e-12, "125%%: the first tick carries 0.4");
    CHECK(tick_clock_fraction(now + 1) == 0.0, "no tick came at this vblank");
    CHECK(tick_clock_next(now + 1) == 2, "another wait came between: nothing carried");
    tick_clock_arrived(now + 3, 0);
    CHECK(fabs(tick_clock_fraction(now + 3) - 0.4) < 1e-12, "and the count starts again");
    tick_clock_next(now + 3);
    tick_clock_arrived(now + 9, 1);
    CHECK(tick_clock_fraction(now + 9) == 0.0, "a late tick carries nothing");
    tick_clock_next(now + 9);
    tick_clock_arrived(now + 11, 0);
    tick_clock_set_speed(125);
    CHECK(tick_clock_fraction(now + 11) > 0.0, "the same speed set again changes nothing");
    tick_clock_set_speed(100);
    CHECK(tick_clock_fraction(now + 11) == 0.0 && tick_clock_next(now + 11) == 3, "a new speed starts with nothing");
    tick_clock_set_speed(5);
    CHECK(tick_clock_next(0) == 300 / PORT_GAME_SPEED_SLOWEST, "held to the slowest");
    tick_clock_set_speed(1000);
    CHECK(tick_clock_next(0) == 2, "held to 150%%");
}

/* the blink, asked at every vblank: a step a tick on average; at whole ticks exactly one every so many vblanks */
static void blink(int percent) {
    unsigned int last = 0, v;
    int steps = 0;

    start(percent);
    for (v = 1; v <= 3600; v++) {
        if (tick_clock_blink_due(v - last)) {
            CHECK(300 % percent != 0 || (int)(v - last) == 300 / percent, "%d%%: a blink after %u", percent, v - last);
            last = v;
            steps++;
        }
    }
    CHECK(steps == 12 * percent, "%d%%: %d blinks a minute, not %d", percent, steps, 12 * percent);
}

static void seconds(void) {
    int ticks, p;

    /* as before at the whole ticks: 20 ticks a second at 100%, 15 at 75% */
    CHECK(port_status_seconds(20, 100) == 1 && port_status_seconds(21, 100) == 2 && port_status_seconds(0, 100) == 0, "100%%");
    CHECK(port_status_seconds(15, 75) == 1 && port_status_seconds(16, 75) == 2, "75%%");
    /* 137%: 27.4 ticks a second; 3000 ticks (a torch) are 109.49 seconds */
    CHECK(port_status_seconds(27, 137) == 1 && port_status_seconds(28, 137) == 2, "137%%");
    CHECK(port_status_seconds(3000, 137) == 110 && port_status_seconds(3000, 125) == 120, "a torch");
    for (p = PORT_GAME_SPEED_SLOWEST; p <= PORT_GAME_SPEED_MAX; p++) {
        for (ticks = 0; ticks <= 18000; ticks += 7) {
            int s = port_status_seconds(ticks, p);

            /* (the fewest seconds whose ticks are enough: s * p / 5 >= ticks) */
            if (s * p < ticks * 5 || (s > 0 && (s - 1) * p >= ticks * 5)) {
                CHECK(0, "%d ticks at %d%%: %d s", ticks, p, s);
                return;
            }
        }
    }
}

int main(void) {
    static const int at60[] = { 5, 5, 5 }, at75[] = { 4, 4, 4 }, at100[] = { 3, 3, 3 }, at150[] = { 2, 2, 2 };
    static const int at125[] = { 2, 2, 3, 2, 3, 2, 2, 3, 2, 3 };
    static const int at96[] = { 3, 3, 3, 3, 3, 3, 3, 4, 3 };
    int p;

    for (p = PORT_GAME_SPEED_SLOWEST; p <= PORT_GAME_SPEED_MAX; p++) {
        exact(p, 3600);
        exact(p, 216000);
        blink(p);
    }
    spacing(60, at60, 3);
    spacing(75, at75, 3);
    spacing(100, at100, 3);
    spacing(150, at150, 3);
    spacing(125, at125, 10);
    spacing(96, at96, 9);
    dropped();
    seconds();
    if (failures == 0) {
        printf("tick_clock: ok\n");
    }
    return failures != 0;
}
