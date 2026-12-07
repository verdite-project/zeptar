/*
 * The pause menu's page loads (menu_load.c, docs/GAMEPLAY.md): while a page loads (the arrange item
 * list and icons, the creature book and the equip info screens open and close), the port shows none
 * of the load's pictures and does not pace its vblanks to real time. The game runs every vblank as
 * before. Host code with no dependencies, so it is tested on its own (port/sdk/tests/test_menu_load.c).
 * Main thread.
 */
#ifndef PORT_MENU_LOAD_H
#define PORT_MENU_LOAD_H

/* a load that has seen no menu screen after this many vblanks is dropped (10 seconds): a missed end can
 * never leave the game hidden */
#define MENU_LOAD_MAX_VBLANKS 600
/* the vblanks hidden after a menu screen draws: its first frame reaches the picture one frame after the
 * game shows it (the double buffer and the renderer's records), so the load's last picture must not show */
#define MENU_LOAD_SCREEN_VBLANKS 2

/* a menu load starts (the hook); vblank = port_vblank_count */
void menu_load_begin(unsigned int vblank);
/* a menu screen draws (port_hook_menu_screen): the load is over after this screen's first picture */
void menu_load_screen(void);
/* nonzero while this vblank's picture is to be hidden and not paced */
int menu_load_hiding(unsigned int vblank);
/* drop any load in progress (a program starts, a state is loaded) */
void menu_load_reset(void);
/* render_settings.fast_menu_loads (docs/GAMEPLAY.md) */
void menu_load_set_enabled(int enabled);

#endif
