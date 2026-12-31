/* Which moments of a talk pass quickly (port/include/port/quick_interactions.h). */
#include <stdio.h>

#include <port/quick_interactions.h>

static int failures;

static void expect(const char *what, int got, int want) {
    if (got != want) {
        printf("FAIL: %s: %d, not %d\n", what, got, want);
        failures++;
    }
}

static void test_spoken_line(void) {
    expect("the screen darkens", port_quick_talk_pace(PORT_TALK_FADE_IN, 0, 0), PORT_TALK_HURRIES);
    expect("the line begins", port_quick_talk_pace(PORT_TALK_CARD_IN, 0, 0), PORT_TALK_PLAYS);
    expect("skipped as it begins: its words first", port_quick_talk_pace(PORT_TALK_CARD_IN, 0, 1), PORT_TALK_HURRIES);
    expect("the line is heard", port_quick_talk_pace(PORT_TALK_CARD, 0, 0), PORT_TALK_PLAYS);
    expect("skipped", port_quick_talk_pace(PORT_TALK_CARD, 0, 1), PORT_TALK_CUT);
    expect("the words go", port_quick_talk_pace(PORT_TALK_CARD_OUT, 0, 0), PORT_TALK_HURRIES);
    expect("cut once only", port_quick_talk_pace(PORT_TALK_CARD_OUT, 0, 1), PORT_TALK_HURRIES);
    expect("the screen brightens", port_quick_talk_pace(PORT_TALK_FADE_OUT, 0, 0), PORT_TALK_HURRIES);
}

static void test_sign(void) {
    expect("its words fade in", port_quick_talk_pace(PORT_TALK_CARD_IN, 1, 0), PORT_TALK_HURRIES);
    expect("it is read", port_quick_talk_pace(PORT_TALK_CARD, 1, 0), PORT_TALK_PLAYS);
    expect("the game closes it itself", port_quick_talk_pace(PORT_TALK_CARD, 1, 1), PORT_TALK_PLAYS);
}

static void test_no_talk(void) {
    expect("no talk", port_quick_talk_pace(PORT_TALK_NONE, 0, 1), PORT_TALK_PLAYS);
    expect("a shop's line just over", port_quick_talk_pace(PORT_TALK_CARD_DONE, 0, 1), PORT_TALK_PLAYS);
    expect("no such state", port_quick_talk_pace(99, 0, 1), PORT_TALK_PLAYS);
}

int main(void) {
    test_spoken_line();
    test_sign();
    test_no_talk();
    if (failures == 0) {
        printf("quick interactions: ok\n");
    }
    return failures != 0;
}
