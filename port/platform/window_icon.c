/* The program's icon on a window (window_icon.h) */
#include "window_icon.h"

#include <port/card_icon.h>

/* One picture, 192 pixels a side: 16, 32, 48, 64 and 96 divide it evenly, so a desktop that shrinks it to one of those
 * keeps the pixels' edges */
#define TIMES 12
#define SIDE (PORT_CARD_ICON_SIDE * TIMES)

int port_window_icon_set(SDL_Window *window) {
    static unsigned char pixels[SIDE * SIDE * 4];
    PortCardIcon icon;
    SDL_Surface *surface;
    bool set;

    if (port_card_icon_read(&icon) != 0) {
        return -1;
    }
    port_card_icon_enlarge(&icon, TIMES, pixels);
    surface = SDL_CreateSurfaceFrom(SIDE, SIDE, SDL_PIXELFORMAT_RGBA32, pixels, SIDE * 4);
    if (surface == NULL) {
        return -1;
    }
    set = SDL_SetWindowIcon(window, surface); /* (SDL keeps a copy) */
    SDL_DestroySurface(surface);
    return set ? 0 : -1;
}
