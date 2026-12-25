/* What port/platform/controls.c shares with its parts: controls_menu.c (what a menu action presses on each of the
 * game's screens) and controls_synth.c (--kbm-events). Host code (SDL3). */
#ifndef PORT_CONTROLS_INT_H
#define PORT_CONTROLS_INT_H

#include <SDL3/SDL.h>

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

/* LIBPAD's bits */
enum {
    PAD_SELECT = 1 << 0,
    PAD_START = 1 << 3,
    PAD_UP = 1 << 4,
    PAD_RIGHT = 1 << 5,
    PAD_DOWN = 1 << 6,
    PAD_LEFT = 1 << 7,
    PAD_L2 = 1 << 8,
    PAD_R2 = 1 << 9,
    PAD_L1 = 1 << 10,
    PAD_R1 = 1 << 11,
    PAD_TRIANGLE = 1 << 12,
    PAD_CIRCLE = 1 << 13,
    PAD_CROSS = 1 << 14,
    PAD_SQUARE = 1 << 15,
};

/* inputs: a key's scancode, a mouse button, the wheel, a controller's button, its two triggers */
#define CODE_MOUSE 1000 /* + SDL_BUTTON_LEFT .. SDL_BUTTON_X2 (1 .. 5) */
#define CODE_WHEEL_UP 1100
#define CODE_WHEEL_DOWN 1101
#define CODE_PAD 1200 /* + SDL_GamepadButton */
#define CODE_TRIGGER (CODE_PAD + SDL_GAMEPAD_BUTTON_COUNT) /* + 0 the left, 1 the right */
#define CODE_COUNT (CODE_TRIGGER + 2)
#define CODE_NONE (-1)

#define MM_SYNTH_ID 0x4d4d4d4du /* --kbm-events' `move` lines: an absolute pointer position (motion.which) */

/* the code of a settings name ("W", "Mouse Left", "Pad righttrigger"); CODE_NONE for none */
int controls_code_of(const char *name);

/* ---- controls_menu.c ---- */

/* what a code is in menus without a binding (a PORT_ACT_* of the menus'; -1 none), and whether it is so even when bound
 * to something else there: Back and Confirm always have a key */
int controls_fixed_menu_action(int code);
int controls_fixed_always(int code);
/* the buttons the menu action presses on `screen` (PORT_MENU_*; PORT_MENU_NONE: a message, a movie, the title, the
 * pause screen); `pause`: the pause screen, which only START leaves; `flips`: left and right flip the screen's pages */
unsigned int controls_menu_bits(int action, int screen, int pause, int flips);
/* ... and as the PS1's pad has it, for the Classic layout's buttons (Confirm and Back leave the pause screen too) */
unsigned int controls_menu_ps1_bits(int action, int pause);
unsigned int controls_flip_bits(unsigned int bits);

/* Start on the Modern layout, out of the game's menu from any page: Back is pressed page after page until play goes on.
 * start: begins (`port_screen`: pressed on the port's Load screen, so once that has closed); bits: what it presses this
 * vblank, 0 for nothing. `open`: the game's menu is open; `screen`, `drawn`: the screen on show and the vblank it was drawn
 * last; `other`: the player presses something else, who then goes on by hand */
void controls_leave_start(int port_screen);
void controls_leave_stop(void);
void controls_leave_held(void); /* a menu of the port's is open */
int controls_leaving(void);
unsigned int controls_leave_bits(int open, int screen, unsigned int drawn, int other);

/* ---- controls_synth.c: --kbm-events ---- */

void controls_synth_path(const char *path);
int controls_synth_load(void);  /* 0, or -1 (logged) */
/* one line of the file, after those there are; 0, or -1 when it cannot be read (port/platform/fuzz.c makes some) */
int controls_synth_add(const char *line);
void controls_synth_skip(void); /* drops the events up to this vblank (a save state loaded) */

#endif
