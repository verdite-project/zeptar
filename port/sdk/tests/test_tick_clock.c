/* The game's speed as whole vblanks (port/sdk/tick_clock.h, docs/GAMEPLAY.md "Game speed"): every tick rate exact over a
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

static void start(int rate) {
    tick_clock_set_rate(rate);
    tick_clock_reset();
    tick_clock_blink_reset();
}

/* ticks on time from vblank 1000: tick k at floor(k * 1200 / rate), its even time k * 1200 / rate */
static void exact(int rate, int vblanks) {
    unsigned int now = 1000;
    int k, ticks = vblanks * rate / 1200;

    start(rate);
    for (k = 1; k <= ticks; k++) {
        int wait = tick_clock_next(now);
        double even;

        if (tick_clock_last() != wait) {
            CHECK(0, "rate %d: the last wait", rate);
            return;
        }
        now += (unsigned int)wait;
        tick_clock_arrived(now, 0);
        even = (double)k * 1200.0 / rate;
        if (wait < 1200 / rate || wait > (1200 + rate - 1) / rate || now - 1000 != (unsigned int)(k * 1200 / rate) ||
                fabs(now - 1000 + tick_clock_fraction(now) - even) > 1e-6) {
            CHECK(0, "rate %d: tick %d after %d vblanks, at %u + %.3f, not %.3f", rate, k, wait, now - 1000,
                tick_clock_fraction(now), even);
            return;
        }
    }
    CHECK(now - 1000 + tick_clock_fraction(now) + 1e-6 >= (double)ticks * 1200.0 / rate, "rate %d: the end", rate);
}

static void spacing(int rate, const int *waits, int n) {
    unsigned int now = 50;
    int i;

    start(rate);
    for (i = 0; i < n; i++) {
        int wait = tick_clock_next(now);

        CHECK(wait == waits[i], "rate %d: tick %d waits %d, not %d", rate, i, wait, waits[i]);
        now += (unsigned int)wait;
        tick_clock_arrived(now, 0);
    }
}

static void dropped(void) {
    unsigned int now = 100;

    start(500); /* 2.4 vblanks */
    now += (unsigned int)tick_clock_next(now);
    tick_clock_arrived(now, 0);
    CHECK(now == 102 && fabs(tick_clock_fraction(now) - 0.4) < 1e-12, "rate 500: the first tick carries 0.4");
    CHECK(tick_clock_fraction(now + 1) == 0.0, "no tick came at this vblank");
    CHECK(tick_clock_next(now + 1) == 2, "another wait came between: nothing carried");
    tick_clock_arrived(now + 3, 0);
    CHECK(fabs(tick_clock_fraction(now + 3) - 0.4) < 1e-12, "and the count starts again");
    tick_clock_next(now + 3);
    tick_clock_arrived(now + 9, 1);
    CHECK(tick_clock_fraction(now + 9) == 0.0, "a late tick carries nothing");
    tick_clock_next(now + 9);
    tick_clock_arrived(now + 11, 0);
    tick_clock_set_rate(500);
    CHECK(tick_clock_fraction(now + 11) > 0.0, "the same rate set again changes nothing");
    tick_clock_set_rate(400);
    CHECK(tick_clock_fraction(now + 11) == 0.0 && tick_clock_next(now + 11) == 3, "a new rate starts with nothing");
    tick_clock_set_rate(20);
    CHECK(tick_clock_next(0) == 1200 / PORT_TICK_RATE_SLOWEST, "held to the slowest");
    tick_clock_set_rate(4000);
    CHECK(tick_clock_next(0) == 2, "held to the fastest");
}

/* the blink, asked at every vblank: a step a tick on average; at whole ticks exactly one every so many vblanks */
static void blink(int rate) {
    unsigned int last = 0, v;
    int steps = 0;

    start(rate);
    for (v = 1; v <= 3600; v++) {
        if (tick_clock_blink_due(v - last)) {
            CHECK(1200 % rate != 0 || (int)(v - last) == 1200 / rate, "rate %d: a blink after %u", rate, v - last);
            last = v;
            steps++;
        }
    }
    CHECK(steps == 3 * rate, "rate %d: %d blinks a minute, not %d", rate, steps, 3 * rate);
}

/* the speeds that are whole vblanks a tick, and the PS1's exactly its VSync(3) */
static void rates(void) {
    CHECK(port_tick_rate(PORT_GAME_SPEED_DEFAULT) * 4 == PORT_TICK_RATE_VBLANKS, "100%%: 4 vblanks a tick");
    CHECK(port_tick_rate(PORT_GAME_SPEED_PS1) * PORT_TICK_VBLANKS_RETAIL == PORT_TICK_RATE_VBLANKS, "133%%: the PS1's");
    CHECK(port_tick_rate(PORT_GAME_SPEED_MIN) * 5 == PORT_TICK_RATE_VBLANKS, "80%%: 5 vblanks");
    CHECK(port_tick_rate(PORT_GAME_SPEED_MAX) * 2 == PORT_TICK_RATE_VBLANKS, "200%%: 2 vblanks");
    CHECK(port_tick_rate(132) < port_tick_rate(133) && port_tick_rate(133) < port_tick_rate(134), "in order");
}

static void seconds(void) {
    int ticks, p;

    /* 15 ticks a second at 100%, the PS1's 20 at 133% */
    CHECK(port_status_seconds(15, 100) == 1 && port_status_seconds(16, 100) == 2 && port_status_seconds(0, 100) == 0, "100%%");
    CHECK(port_status_seconds(20, 133) == 1 && port_status_seconds(21, 133) == 2, "133%%");
    /* 180%: 27 ticks a second; 3000 ticks (a torch) are 111.1 seconds */
    CHECK(port_status_seconds(27, 180) == 1 && port_status_seconds(28, 180) == 2, "180%%");
    CHECK(port_status_seconds(3000, 180) == 112 && port_status_seconds(3000, 100) == 200, "a torch");
    for (p = PORT_GAME_SPEED_MIN; p <= PORT_GAME_SPEED_MAX; p++) {
        const int rate = port_tick_rate(p);

        for (ticks = 0; ticks <= 18000; ticks += 7) {
            int s = port_status_seconds(ticks, p);

            /* (the fewest seconds whose ticks are enough: s * rate / 20 >= ticks) */
            if (s * rate < ticks * 20 || (s > 0 && (s - 1) * rate >= ticks * 20)) {
                CHECK(0, "%d ticks at %d%%: %d s", ticks, p, s);
                return;
            }
        }
    }
}

int main(void) {
    static const int at240[] = { 5, 5, 5 }, at300[] = { 4, 4, 4 }, at400[] = { 3, 3, 3 }, at600[] = { 2, 2, 2 };
    static const int at500[] = { 2, 2, 3, 2, 3, 2, 2, 3, 2, 3 };
    static const int at384[] = { 3, 3, 3, 3, 3, 3, 3, 4, 3 };
    int rate;

    for (rate = PORT_TICK_RATE_SLOWEST; rate <= port_tick_rate(PORT_GAME_SPEED_MAX); rate++) {
        exact(rate, 3600);
        exact(rate, 216000);
        blink(rate);
    }
    spacing(240, at240, 3);
    spacing(300, at300, 3);
    spacing(400, at400, 3);
    spacing(600, at600, 3);
    spacing(500, at500, 10);
    spacing(384, at384, 9);
    rates();
    dropped();
    seconds();
    if (failures == 0) {
        printf("tick_clock: ok\n");
    }
    return failures != 0;
}
