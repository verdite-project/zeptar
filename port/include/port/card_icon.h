/*
 * Rurufon's picture from the memory card (port/platform/card_icon.c): the program's icon. The game gives a save one of
 * seven 16x16 pictures by its number (card_save_game); hers is the seventh. It is read off the player's disc
 * (ST.EXE), so nothing of the game's art is in the program. Host code; used by the game and the launcher.
 */
#ifndef PORT_CARD_ICON_H
#define PORT_CARD_ICON_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_CARD_ICON_SIDE 16
#define PORT_CARD_ICON_PALETTE_BYTES 32 /* 16 colours, 15-bit, little-endian */
#define PORT_CARD_ICON_PIXEL_BYTES 128  /* 4 bits a pixel, the left one in the low bits */

typedef struct {
    unsigned char rgba[PORT_CARD_ICON_SIDE * PORT_CARD_ICON_SIDE * 4]; /* rows from the top; see-through is 0 0 0 0 */
} PortCardIcon;

/* The picture off the open disc (port_disc_open). 0; -1 with no disc open or when its ST.EXE has another thing there */
int port_card_icon_read(PortCardIcon *out);

/* A card's picture decoded: the colour 0x0000 is see-through, as on the PS1 */
void port_card_icon_decode(const unsigned char palette[PORT_CARD_ICON_PALETTE_BYTES],
    const unsigned char pixels[PORT_CARD_ICON_PIXEL_BYTES], PortCardIcon *out);

/* Each pixel as a square of `times` by `times`: (16 * times)^2 * 4 bytes into rgba */
void port_card_icon_enlarge(const PortCardIcon *icon, int times, unsigned char *rgba);

#ifdef __cplusplus
}
#endif

#endif
