/* The pause menu's page loads (port/sdk/menu_load.c): hidden from the hook until the next menu
 * screen's first picture is on the display (its second flip), only while enabled, and never past
 * the safety limit. */
#include <stdio.h>

#include "../menu_load.h"

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        failures++;
    }
}

/* one menu frame as the game draws it: the screen's hook, then `wait` vblanks in gfx_flip's VSync, then
 * the flip; gives the number of those vblanks hidden */
static int frame(unsigned int *vblank, int wait) {
    int hidden = 0;

    menu_load_screen();
    while (wait--) {
        hidden += menu_load_hiding(++*vblank) != 0;
    }
    menu_load_display();
    return hidden;
}

int main(void) {
    unsigned int v;
    int i;

    menu_load_set_enabled(1);

    check(!menu_load_hiding(100), "nothing hidden before a load starts");
    menu_load_begin(100);
    check(menu_load_hiding(100), "hidden as the load starts");
    menu_load_display();
    menu_load_display();
    check(menu_load_hiding(200), "the load's own flips do not end it");

    /* the menu mouse on: a menu frame waits 1 vblank */
    v = 200;
    check(frame(&v, 1) == 1, "1 vblank a frame: the screen's first frame is hidden");
    check(frame(&v, 1) == 1, "and its second frame's wait (the load's picture still on the display)");
    check(!menu_load_hiding(v + 1), "shown once the screen's first picture is");
    check(frame(&v, 1) == 0, "a screen after the load changes nothing");

    /* the menu mouse off: a menu frame waits the tick rate's vblanks (4 at 15, 5 at 12) */
    for (i = 4; i <= 5; i++) {
        v = 300;
        menu_load_begin(v);
        check(frame(&v, i) == i, "a long wait: the screen's first frame is hidden throughout");
        check(frame(&v, i) == i, "and its second frame's wait");
        check(!menu_load_hiding(v + 1), "shown after the second flip");
    }

    menu_load_begin(400);
    menu_load_set_enabled(0);
    check(!menu_load_hiding(401), "nothing hidden when disabled");
    menu_load_set_enabled(1);
    check(menu_load_hiding(401), "hidden again when enabled");

    menu_load_begin(1000);
    check(menu_load_hiding(1000 + MENU_LOAD_MAX_VBLANKS - 1), "hidden until the limit");
    check(!menu_load_hiding(1000 + MENU_LOAD_MAX_VBLANKS), "not hidden at the limit");
    check(!menu_load_hiding(1002), "and the load is dropped");

    menu_load_begin(2000);
    menu_load_reset();
    check(!menu_load_hiding(2001), "reset ends a load");

    if (failures == 0) {
        printf("menu_load: ok\n");
    }
    return failures != 0;
}
