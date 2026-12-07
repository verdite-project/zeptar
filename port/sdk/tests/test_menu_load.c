/* The pause menu's page loads (port/sdk/menu_load.c): hidden only between the hook and the next
 * menu screen, only while enabled, and never past the safety limit. */
#include <stdio.h>

#include "../menu_load.h"

static int failures;

static void check(int ok, const char *what) { if (!ok) {
        printf("FAIL: %s\n", what);
        failures++;
    }
}

int main(void) {
    menu_load_set_enabled(1);

    check(!menu_load_hiding(100), "nothing hidden before a load starts");
    menu_load_begin(100);
    check(menu_load_hiding(100), "hidden as the load starts");
    check(menu_load_hiding(200), "hidden while it runs");
    menu_load_screen();
    check(menu_load_hiding(201), "the screen's first vblank is still hidden");
    check(menu_load_hiding(202), "and the next");
    check(!menu_load_hiding(203), "shown once the screen's first picture is");
    menu_load_screen();
    check(!menu_load_hiding(204), "a screen after the load changes nothing");

    menu_load_begin(300);
    menu_load_set_enabled(0);
    check(!menu_load_hiding(301), "nothing hidden when disabled");
    menu_load_set_enabled(1);
    check(menu_load_hiding(301), "hidden again when enabled");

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
