/*
 * The pause menu's page loads, a port convenience: from menu_load_begin (the decomp's menu_load
 * hook) to the next menu screen's draw, the host shows no picture and does not pace the vblanks to
 * real time (port/platform/platform_sdl.c). The game itself runs every vblank of the load as on the
 * PS1, so its state is the same either way. With the setting off nothing is hidden.
 *
 * Main thread (the game's, in the hook and in VSync's vblank work).
 */
#include "menu_load.h"

static int enabled; /* render_settings.fast_menu_loads */
static int active;  /* a load started and no menu screen has drawn since */
static int ending;  /* vblanks still hidden after a menu screen drew (its first picture is not shown yet) */
static unsigned int begun; /* the vblank of menu_load_begin */

void menu_load_begin(unsigned int vblank) {
    active = 1;
    ending = 0;
    begun = vblank;
}

void menu_load_screen(void) {
    if (active && ending == 0) {
        ending = MENU_LOAD_SCREEN_VBLANKS;
    }
}

int menu_load_hiding(unsigned int vblank) {
    if (!active || !enabled) {
        return 0;
    }
    if (vblank - begun >= MENU_LOAD_MAX_VBLANKS) {
        active = 0;
        ending = 0;
        return 0;
    }
    if (ending > 0 && --ending == 0) {
        /* the screen calls this hook before its frame is drawn (gfx_flip's VSync and PutDispEnv come first):
         * the vblanks now ending still show the load's last picture, so hide them and show the next */
        active = 0;
    }
    return 1;
}

void menu_load_reset(void) {
    active = 0;
    ending = 0;
}

void menu_load_set_enabled(int on) {
    enabled = on != 0;
}
