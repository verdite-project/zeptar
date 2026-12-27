/* The program's icon on a window (port/platform/window_icon.c). Host code, main thread; the game and the launcher. */
#ifndef PORT_WINDOW_ICON_H
#define PORT_WINDOW_ICON_H

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Rurufon's picture off the open disc (port/card_icon.h) on the window. 0; -1 when the disc has none or the desktop takes
 * no icon from a window: the window then keeps the one it has */
int port_window_icon_set(SDL_Window *window);

#ifdef __cplusplus
}
#endif

#endif
