/*
 * The save picture that is the program's icon (port/include/port/card_icon.h). Without arguments, on a made-up picture
 * (none of the game's art): the pixels' order, the colours, what is see-through, the enlarging, and that nothing is read
 * with no disc open. --disc IMAGE: hers is where the reader looks on the retail disc (a disc test).
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <port/card_icon.h>
#include <port/disc.h>
#include <port/disc_release.h>
#include <port/host.h>

void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static int is(const unsigned char *rgba, int r, int g, int b, int a) {
    return rgba[0] == r && rgba[1] == g && rgba[2] == b && rgba[3] == a;
}

static void test_made_up(void) {
    static unsigned char large[48 * 48 * 4];
    unsigned char palette[PORT_CARD_ICON_PALETTE_BYTES] = { 0x1f, 0x00, 0xe0, 0x03, 0x00, 0x7c }; /* red, green, blue */
    unsigned char pixels[PORT_CARD_ICON_PIXEL_BYTES];
    PortCardIcon icon;

    memset(pixels, 0x33, sizeof pixels); /* (colour 3 is 0x0000) */
    pixels[0] = 0x10;                    /* the left pixel is the low half: red, then green */
    pixels[127] = 0x23;                  /* the last pixel: blue */
    port_card_icon_decode(palette, pixels, &icon);
    CHECK(is(icon.rgba, 255, 0, 0, 255));
    CHECK(is(icon.rgba + 4, 0, 255, 0, 255));
    CHECK(is(icon.rgba + 8, 0, 0, 0, 0));
    CHECK(is(icon.rgba + 254 * 4, 0, 0, 0, 0));
    CHECK(is(icon.rgba + 255 * 4, 0, 0, 255, 255));

    port_card_icon_enlarge(&icon, 3, large);
    CHECK(is(large, 255, 0, 0, 255) && is(large + (2 * 48 + 2) * 4, 255, 0, 0, 255));
    CHECK(is(large + 3 * 4, 0, 255, 0, 255) && is(large + 3 * 48 * 4, 0, 0, 0, 0));
    CHECK(is(large + (48 * 48 - 1) * 4, 0, 0, 255, 255));
}

static void test_disc(const char *path) {
    PortCardIcon icon;
    int seen = 0;

    CHECK(port_disc_open(path) == 0);
    CHECK(port_disc_release_read() == 0);
    CHECK(port_card_icon_read(&icon) == 0);
    for (int i = 0; i < PORT_CARD_ICON_SIDE * PORT_CARD_ICON_SIDE; i++) {
        seen += icon.rgba[i * 4 + 3] != 0;
    }
    printf("card icon: %d pixels of 256\n", seen);
    CHECK(seen > 50 && seen < 200 && icon.rgba[3] == 0); /* (a figure with nothing around it) */
}

int main(int argc, char **argv) {
    PortCardIcon icon;

    CHECK(port_card_icon_read(&icon) == -1);
    test_made_up();
    if (argc == 3 && strcmp(argv[1], "--disc") == 0) {
        test_disc(argv[2]);
    }
    printf(failures == 0 ? "card icon: all checks passed\n" : "card icon: %d checks failed\n", failures);
    return failures != 0;
}
