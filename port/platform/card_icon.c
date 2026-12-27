/* Rurufon's picture from the memory card, off the disc (port/include/port/card_icon.h) */
#include <port/card_icon.h>

#include <stdint.h>
#include <string.h>

#include <port/disc.h>

/* card_save_game's tables in ST.EXE (decomp/src/game/save/card.c: cluts[7][16], then icons[7][256], two pictures of
 * 128 bytes each: the card screen shows them in turn) */
#define PALETTES_AT 8828u
#define PICTURES_AT 9052u
#define PICTURES_OF_A_SAVE 2u
#define RURUFON 6u
#define SCYTHE_RAISED 1u /* the second of her two: it fills the square, the first is narrow */

#define SECTOR_BYTES 2048u
#define SECTOR_DATA 12u /* where a raw sector's data starts (port_disc_read_raw) */

#define PICTURE_HASH 0xf0a8ad81u /* hash_of her palette, then her picture */

/* `size` bytes at `at` of the file that starts at sector `lba`; 0 on success */
static int read_at(unsigned int lba, unsigned int at, unsigned char *out, unsigned int size) {
    while (size > 0) {
        unsigned char sector[2340];
        unsigned int from = at % SECTOR_BYTES, some = SECTOR_BYTES - from;

        if (some > size) {
            some = size;
        }
        if (port_disc_read_raw(lba + at / SECTOR_BYTES, sector) != 0) {
            return -1;
        }
        memcpy(out, sector + SECTOR_DATA + from, some);
        out += some;
        at += some;
        size -= some;
    }
    return 0;
}

/* FNV-1a */
static uint32_t hash_of(uint32_t hash, const unsigned char *bytes, unsigned int size) {
    for (unsigned int i = 0; i < size; i++) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

int port_card_icon_read(PortCardIcon *out) {
    const unsigned int palette_at = PALETTES_AT + RURUFON * PORT_CARD_ICON_PALETTE_BYTES;
    const unsigned int picture_at =
        PICTURES_AT + (RURUFON * PICTURES_OF_A_SAVE + SCYTHE_RAISED) * PORT_CARD_ICON_PIXEL_BYTES;
    unsigned char palette[PORT_CARD_ICON_PALETTE_BYTES], pixels[PORT_CARD_ICON_PIXEL_BYTES];
    unsigned int lba, size;

    if (port_disc_sectors() == 0 || port_disc_find("\\ST.EXE", &lba, &size) != 0 ||
        size < picture_at + sizeof pixels || read_at(lba, palette_at, palette, sizeof palette) != 0 ||
        read_at(lba, picture_at, pixels, sizeof pixels) != 0) {
        return -1;
    }
    if (hash_of(hash_of(2166136261u, palette, sizeof palette), pixels, sizeof pixels) != PICTURE_HASH) {
        return -1;
    }
    port_card_icon_decode(palette, pixels, out);
    return 0;
}

static unsigned char eight_bits(unsigned int five_bits) {
    return (unsigned char)((five_bits & 31u) * 255u / 31u);
}

void port_card_icon_decode(const unsigned char palette[PORT_CARD_ICON_PALETTE_BYTES],
    const unsigned char pixels[PORT_CARD_ICON_PIXEL_BYTES], PortCardIcon *out) {
    memset(out, 0, sizeof *out);
    for (unsigned int i = 0; i < PORT_CARD_ICON_SIDE * PORT_CARD_ICON_SIDE; i++) {
        unsigned int index = (pixels[i / 2] >> (i % 2 * 4)) & 15u;
        unsigned int colour = palette[index * 2] | (unsigned int)palette[index * 2 + 1] << 8;
        unsigned char *rgba = out->rgba + (size_t)i * 4;

        if (colour != 0) {
            rgba[0] = eight_bits(colour);
            rgba[1] = eight_bits(colour >> 5);
            rgba[2] = eight_bits(colour >> 10);
            rgba[3] = 255;
        }
    }
}

void port_card_icon_enlarge(const PortCardIcon *icon, int times, unsigned char *rgba) {
    const int side = PORT_CARD_ICON_SIDE * times;

    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            memcpy(rgba, icon->rgba + (size_t)(y / times * PORT_CARD_ICON_SIDE + x / times) * 4, 4);
            rgba += 4;
        }
    }
}
