/* The letters, numbers, weights and titles of a release's menus (port/include/port/release_text.h), and UTF-8 */
#include <stdio.h>
#include <string.h>

#include <port/release_text.h>
#include <port/utf8.h>

static int failures;

#define CHECK(cond)                                                                                                \
    do {                                                                                                           \
        if (!(cond)) {                                                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                            \
        }                                                                                                          \
    } while (0)

static int cell_is(PortFontCell c, int u, int v, int w, int h, int drawn_w) {
    return c.u == u && c.v == v && c.w == w && c.h == h && c.drawn_w == drawn_w && c.drawn_h == h;
}

static void cells(void) {
    unsigned int code;

    /* the first wide letter follows the narrow ones, two of which take one place */
    CHECK(cell_is(port_font_cell(PORT_LANGUAGE_ENGLISH, PORT_FONT_WIDE, 4), 24, 0, 12, 10, 12));
    CHECK(cell_is(port_font_cell(PORT_LANGUAGE_JAPANESE, PORT_FONT_WIDE, 4), 28, 0, 14, 13, 14));
    CHECK(cell_is(port_font_cell(PORT_LANGUAGE_JAPANESE, PORT_FONT_WIDE, 49), 154, 26, 14, 13, 16));
    CHECK(cell_is(port_font_cell(PORT_LANGUAGE_JAPANESE, PORT_FONT_PAGE, 64), 132, 12, 12, 12, 12));
    CHECK(port_font_line(PORT_LANGUAGE_ENGLISH, PORT_FONT_WIDE) == 10 && port_font_line(PORT_LANGUAGE_JAPANESE, PORT_FONT_WIDE) == 15);
    for (code = 0; code < 0x10000; code++) { /* (any halfword of a disc's) */
        PortFontCell c = port_font_cell(PORT_LANGUAGE_JAPANESE, PORT_FONT_WIDE, code);

        CHECK(c.u + c.w <= 256 && c.v + c.h <= 256);
    }
    CHECK(port_font_cell(PORT_LANGUAGE_JAPANESE, PORT_FONT_WIDE, 0xffff).w == 0);
}

static void numbers(void) {
    PortNumberLetter out[PORT_NUMBER_LETTERS];
    unsigned int number;

    CHECK(port_number_letters(3u << 24 | 42, 4, 10, out) == 2 && out[0].code == 8 && out[0].x == 10 && out[1].code == 6 && out[1].x == 20);
    CHECK(port_number_letters(3u << 24, 4, 10, out) == 1 && out[0].code == 4 && out[0].x == 20);
    CHECK(port_number_letters(2u << 24 | 0xfffb, 4, 10, out) == 2 && out[0].code == 17 && out[0].x == -10 && out[1].code == 9);
    CHECK(port_number_letters(0x12000005u, 4, 10, out) == 2 && out[0].code == 16);
    CHECK(port_number_letters(2u << 24 | 500, 4, 10, out) == 2 && out[0].code == 13 && out[1].code == 13); /* 99 */
    for (number = 0; number < 0x100; number++) { /* (every size and sign: never more than there is room for) */
        CHECK(port_number_letters(number << 24 | 0x8000, 4, 10, out) <= PORT_NUMBER_LETTERS);
    }
}

static void weights(void) {
    int tenths;

    for (tenths = 0; tenths < 5000; tenths++) {
        CHECK(port_kilogram_tenths(port_shown_weight_tenths(PORT_LANGUAGE_ENGLISH, tenths)) == tenths);
        CHECK(port_shown_weight_tenths(PORT_LANGUAGE_JAPANESE, tenths) == tenths);
    }
}

static void titles(void) {
    PortTitlePart parts[PORT_TITLE_PARTS];

    CHECK(port_title_parts(PORT_LANGUAGE_ENGLISH, 633, 448, parts) == -1);
    CHECK(port_title_parts(PORT_LANGUAGE_JAPANESE, 0, 0, parts) == -1);
    CHECK(port_title_parts(PORT_LANGUAGE_JAPANESE, 624, 448, parts) == 0);
    CHECK(port_title_parts(PORT_LANGUAGE_JAPANESE, 633, 448, parts) == 2 && parts[0].x == 576 && parts[1].across == 64);
    CHECK(port_title_parts(PORT_LANGUAGE_JAPANESE, 576, 432, parts) == 1 && parts[0].w == 96);
    CHECK(port_word_grid(PORT_LANGUAGE_ENGLISH) == NULL && port_word_grid(PORT_LANGUAGE_JAPANESE)->columns == 15);
}

static void utf8(void) {
    char out[4];
    int bytes;

    CHECK(port_utf8_character("A", 1, &bytes) == 'A' && bytes == 1);
    CHECK(port_utf8_character("\xe3\x82\xa2", 3, &bytes) == 0x30a2 && bytes == 3);
    CHECK(port_utf8_character("\xe3\x82\xa2", 2, &bytes) == 0xfffd && bytes == 1); /* cut short */
    CHECK(port_utf8_character("\xe3" "A", 4, &bytes) == 0xfffd && bytes == 1);
    CHECK(port_utf8_character("\xa2", 4, &bytes) == 0xfffd && bytes == 1);
    port_utf8_put(0x30a2, out);
    CHECK(strcmp(out, "\xe3\x82\xa2") == 0);
    port_utf8_put(0xe9, out);
    CHECK(strcmp(out, "\xc3\xa9") == 0);
    CHECK(port_utf8_is_wide(0x30a2) && !port_utf8_is_wide('A') && !port_utf8_is_wide(0xfffd));
}

/* an item's fourteen attributes, in the Japanese program's columns of four with two places left empty */
static void attributes(void) {
    static const int places[14][2] = { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 1 }, { 1, 2 }, { 1, 3 },
        { 2, 0 }, { 2, 1 }, { 2, 2 }, { 2, 3 }, { 3, 1 }, { 3, 2 }, { 3, 3 } };
    int i, x, y;

    for (i = 0; i < 14; i++) {
        CHECK(port_attribute_place(i / 4 * 73, 135 + i % 4 * 15, 73, &x, &y) && x == places[i][0] * 70 && y == 135 + places[i][1] * 15);
    }
    CHECK(!port_attribute_place(3 * 73, 135 + 2 * 15, 73, &x, &y)); /* (a fifteenth) */
    CHECK(!port_attribute_place(4 * 73, 135, 73, &x, &y) && !port_attribute_place(-73, 135, 73, &x, &y));
    CHECK(!port_attribute_place(1, 135, 73, &x, &y) && !port_attribute_place(0, 136, 73, &x, &y) && !port_attribute_place(0, 120, 73, &x, &y));
}

/* the question's buttons: the one that confirms now stands where the release's program has its own */
static void buttons(void) {
    PortButtonPicture b;

    CHECK(port_button_picture(PORT_LANGUAGE_ENGLISH, 0, 904, 480, &b) && b.x == 904 && b.clut_y == 504);
    CHECK(port_button_picture(PORT_LANGUAGE_ENGLISH, 1, 904, 480, &b) && b.x == 896 && b.clut_y == 503);
    CHECK(port_button_picture(PORT_LANGUAGE_JAPANESE, 1, 896, 480, &b) && b.x == 896 && b.clut_y == 503);
    CHECK(port_button_picture(PORT_LANGUAGE_JAPANESE, 0, 896, 480, &b) && b.x == 904 && b.clut_y == 504);
    CHECK(!port_button_picture(PORT_LANGUAGE_JAPANESE, 0, 896, 512, &b) && !port_button_picture(PORT_LANGUAGE_ENGLISH, 1, 0, 0, &b));
}

int main(void) {
    attributes();
    buttons();
    cells();
    numbers();
    weights();
    titles();
    utf8();
    printf("release text: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
