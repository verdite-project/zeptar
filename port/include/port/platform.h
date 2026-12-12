/*
 * The platform layer (port/platform): SDL3, the window and its GL context (or,
 * with --headless, an offscreen one), the event pump, the pad from keyboard
 * and gamepads, and showing a frame. The M1 contract the other M1 pieces build
 * on (audio is port/audio's, movies upload through LIBGPU's LoadImage).
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_PLATFORM_H
#define PORT_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PLATFORM_HEADLESS = 1, /* no visible window, no real-time pacing; an offscreen GL context if one
                              can be had (tests, the comparison, frame dumps) */
};

/* SDL, then the window and GL context (hidden and offscreen when headless). 0: ready. A
 * headless run goes on without SDL or GL when they are not there. */
int platform_init(int flags);
/* window and input events; a closed window ends the run (port_exit) */
void platform_pump(void);
/* shows the GPU's display area (port/gpu): scaled to the window, or drawn offscreen */
void platform_present(void);
void platform_shutdown(void);
int platform_headless(void);
/* how many times real time the game is run, at most: 1, or fast forward's while its key is held */
int platform_speed(void);

/* pad `port` (0 or 1): the buttons held, active high, in LIBPAD's bit order (bit 0 SELECT, 3
 * START, 4 UP .. 7 LEFT, 8 L2, 9 R2, 10 L1, 11 R1, 12 TRIANGLE, 13 CIRCLE, 14 CROSS, 15 SQUARE) */
unsigned int platform_pad_buttons(int port);
/* whether a controller is present at `port` (port 0 always is: the keyboard) */
int platform_pad_connected(int port);

/* the settings changed (the F1 menu, port/ui/menu.cpp): the window's size and fullscreen, vsync and the title
 * follow render_settings at once */
void platform_apply_settings(void);

/* one simulated vertical blank (port/sdk/etc.c): events, a frame shown when the game showed a
 * new one, and with a window the wait for real time (59.826 Hz, the PS1's NTSC vblank) */
void platform_vblank(void);

#ifdef __cplusplus
}
#endif

#endif
