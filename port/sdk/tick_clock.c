/* The game's speed as whole vblanks: tick_clock.h. */
#include <port/host.h>

#include "tick_clock.h"

#define TICK_UNITS (100 * PORT_TICK_VBLANKS_RETAIL) /* a tick, in percent-ths of a vblank */

static int speed = 100;
static int carried;         /* the last tick's even time is carried / speed vblanks after its vblank */
static int tick_seen;       /* a tick's wait returned ... */
static unsigned int tick_at; /* ... at this vblank */
static int blink_carried;
static int waited = PORT_TICK_VBLANKS_RETAIL; /* what tick_clock_next gave last */

void tick_clock_set_speed(int percent) {
    percent = percent < PORT_GAME_SPEED_SLOWEST ? PORT_GAME_SPEED_SLOWEST
              : percent > PORT_GAME_SPEED_MAX ? PORT_GAME_SPEED_MAX : percent;
    if (percent != speed) {
        speed = percent;
        tick_clock_reset();
        tick_clock_blink_reset();
    }
}

void tick_clock_reset(void) {
    carried = 0;
    tick_seen = 0;
}

int tick_clock_next(unsigned int last) {
    int units;

    if (!tick_seen || tick_at != last) {
        carried = 0;
    }
    units = TICK_UNITS + carried;
    carried = units % speed;
    waited = units / speed;
    return waited;
}

int tick_clock_last(void) {
    return waited;
}

void tick_clock_arrived(unsigned int now, int late) {
    if (late) {
        carried = 0;
    }
    tick_seen = 1;
    tick_at = now;
}

double tick_clock_fraction(unsigned int now) {
    return tick_seen && tick_at == now ? (double)carried / (double)speed : 0.0;
}

int tick_clock_blink_due(unsigned int elapsed) {
    int units;

    if (elapsed > 100) {
        elapsed = 100; /* (long ago) */
    }
    units = (int)elapsed * speed + blink_carried - TICK_UNITS;
    if (units < 0) {
        return 0;
    }
    blink_carried = units < speed ? units : 0; /* (a vblank or more late: counted from now) */
    return 1;
}

void tick_clock_blink_reset(void) {
    blink_carried = 0;
}
