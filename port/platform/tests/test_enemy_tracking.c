/* Enemy Tracking's and Shot Leading's sums (port/include/port/enemy_tracking.h). */
#include <stdio.h>

#include <port/enemy_tracking.h>

static int failures;

static void expect(const char *what, int got, int want) {
    if (got != want) {
        printf("FAIL: %s: %d, not %d\n", what, got, want);
        failures++;
    }
}

static void test_pace(void) {
    int mouse = port_tracking_pace(PORT_VIEW_BY_MOUSE, 100);

    expect("the buttons change nothing", port_tracking_pace(PORT_VIEW_BY_BUTTONS, 300), PORT_TRACKING_PACE_NONE);
    expect("a stick at the game's speed changes nothing", port_tracking_pace(PORT_VIEW_BY_STICK, 100), PORT_TRACKING_PACE_NONE);
    expect("a stick below it neither", port_tracking_pace(PORT_VIEW_BY_STICK, 50), PORT_TRACKING_PACE_NONE);
    expect("a faster stick: as much", port_tracking_pace(PORT_VIEW_BY_STICK, 120), 120);
    expect("the fastest stick: as a mouse", port_tracking_pace(PORT_VIEW_BY_STICK, 300), mouse);
    expect("a mouse whatever the stick", port_tracking_pace(PORT_VIEW_BY_MOUSE, 300), mouse);
}

static void test_extra_turn(void) {
    expect("twice as fast", port_tracking_extra_turn(100, 1000, 20, 200), 20);
    expect("the other way", port_tracking_extra_turn(1000, 100, -20, 200), -20);
    expect("half as much again", port_tracking_extra_turn(100, 1000, 20, 150), 10);
    expect("not past the player", port_tracking_extra_turn(100, 107, 20, 200), 7);
    expect("across north", port_tracking_extra_turn(4090, 10, 20, 200), 16);
    expect("across north, a facing outside a turn", port_tracking_extra_turn(4096 + 4090, 10, 20, 200), 16);
    expect("there already", port_tracking_extra_turn(100, 100, 20, 200), 0);
    expect("did not turn", port_tracking_extra_turn(100, 1000, 0, 200), 0);
    expect("not against the game's turn", port_tracking_extra_turn(100, 50, 20, 200), 0);
    expect("the game's own pace", port_tracking_extra_turn(100, 1000, 20, 100), 0);
    expect("held to the fastest", port_tracking_extra_turn(0, 2000, 100, 200), 28);
    expect("a faster one keeps its own", port_tracking_extra_turn(0, 2000, 200, 200), 0);
}

static void test_lead(void) {
    expect("half of the way he will have gone", port_shot_lead(192, 2560, 256), 960);
    expect("backwards", port_shot_lead(-192, 2560, 256), -960);
    expect("he stands", port_shot_lead(0, 2560, 256), 0);
    expect("breath and clouds", port_shot_lead(192, 2560, 32), 0);
    expect("no speed", port_shot_lead(192, 2560, 0), 0);
    expect("no distance", port_shot_lead(192, 0, 256), 0);
    expect("a far one: 12 ticks' worth", port_shot_lead(192, 100000, 256), 1152);
}

int main(void) {
    test_pace();
    test_extra_turn();
    test_lead();
    if (failures == 0) {
        printf("enemy tracking: ok\n");
    }
    return failures != 0;
}
