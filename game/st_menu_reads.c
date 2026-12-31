/*
 * The pause menu's reads as you move in a page (docs/GAMEPLAY.md, "No loading screens in the pause menu"): a row of the
 * creature book, the arrange icons, an item's picture. Each waits 4 vblanks for the drive and the page stands still
 * meanwhile. Instant Menus hides them as it does a page's load.
 *
 * CMakeLists.txt has the game's reads (cd_file.c) and its vblank call these two for the ones they name. Main thread.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBCD.H>

#include <game/core/data.h>
#include <game/input/pad.h>

#include <port/gameplay.h>

/* cd_read_sectors begins with it (CdlSetmode) */
int st_read_control(u_char com, u_char *param, u_char *result) {
    port_hook_disc_read();
    return CdControlB(com, param, result);
}

/* A button held through a hidden load was held for no time: its repeat does not come nearer */
void st_menu_pad_read(void) {
    if (port_menu_load_running() && pad_state.repeat_timer != 0) {
        pad_state.repeat_timer++;
    }
    pad_read();
}
