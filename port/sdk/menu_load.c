/*
 * The pause menu's page loads, a port convenience: from menu_load_begin (the decomp's menu_load
 * hook) until the next menu screen's first picture is on the display, the host shows no picture and
 * does not pace the vblanks to real time (port/platform/platform_sdl.c). The game itself runs every
 * vblank of the load as on the PS1, so its state is the same either way. With the setting off nothing
 * is hidden.
 *
 * The end is counted in display flips, not vblanks: a menu frame waits one vblank with the menu mouse
 * on, the tick rate's (2 to 5) with it off, and the load's last picture stays on the display until the
 * screen's second flip (MENU_LOAD_SCREEN_FLIPS).
 *
 * Main thread (the game's, in the hooks, in PutDispEnv and in VSync's vblank work).
 */
#include "menu_load.h"

static int enabled; /* render_settings.fast_menu_loads */
static int active;  /* a load started and the screen after it is not shown yet */
static int screen_seen; /* a menu screen has drawn since the load started */
static int flips; /* the display flips since that screen's hook */
static unsigned int begun; /* the vblank of menu_load_begin */

void menu_load_begin(unsigned int vblank) {
    active = 1;
    screen_seen = 0;
    flips = 0;
    begun = vblank;
}

void menu_load_screen(void) {
    if (active) {
        screen_seen = 1;
    }
}

void menu_load_display(void) {
    if (active && screen_seen && ++flips >= MENU_LOAD_SCREEN_FLIPS) {
        active = 0;
    }
}

int menu_load_hiding(unsigned int vblank) {
    if (!active || !enabled) {
        return 0;
    }
    if (vblank - begun >= MENU_LOAD_MAX_VBLANKS) {
        active = 0;
        return 0;
    }
    return 1;
}

void menu_load_reset(void) {
    active = 0;
}

void menu_load_set_enabled(int on) {
    enabled = on != 0;
}
