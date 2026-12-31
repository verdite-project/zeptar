/* How the letters of a release's fonts stand in their pictures (port/include/port/release_text.h) */
#include <port/release_text.h>

#define PICTURE_SIDE 256u

/* A font picture: narrow cells (two to a wide one's place in the count of codes), then `columns` wide ones a row */
typedef struct {
    unsigned char narrow_w, wide_w, h, columns;
    unsigned char drawn_wide_w; /* a wide letter on the screen */
    unsigned char line;
} FontGrid;

/* the game's own (decomp game/ui/text.c, ui_draw_glyph and ui_draw_text), and the Japanese program's */
static const FontGrid page_grid = { 6, 12, 12, 21, 12, 14 };
static const FontGrid wide_grid = { 7, 12, 10, 18, 12, 10 };
static const FontGrid japanese_wide_grid = { 7, 14, 13, 18, 16, 15 };
/* the Japanese digits, signs and capitals are drawn as wide as their cells, kana and kanji wider */
#define JAPANESE_FIRST_PLAIN 4u
#define JAPANESE_LAST_PLAIN 42u

static const FontGrid *grid_of(PortLanguage language, PortFont font) {
    if (font == PORT_FONT_PAGE) {
        return &page_grid;
    }
    return language == PORT_LANGUAGE_JAPANESE ? &japanese_wide_grid : &wide_grid;
}

unsigned int port_font_first_wide(PortFont font) {
    return font == PORT_FONT_PAGE ? 64 : 4;
}

int port_font_line(PortLanguage language, PortFont font) {
    return grid_of(language, font)->line;
}

PortFontCell port_font_cell(PortLanguage language, PortFont font, unsigned int code) {
    static const PortFontCell none = { 0, 0, 0, 0, 0, 0 };
    const FontGrid *grid = grid_of(language, font);
    const unsigned int first_wide = port_font_first_wide(font);
    const int narrow = code < first_wide;
    const unsigned int w = narrow ? grid->narrow_w : grid->wide_w;
    const unsigned int columns = narrow ? grid->columns * 2u : grid->columns;
    const unsigned int cell = narrow ? code : code - first_wide / 2;
    const unsigned int u = cell % columns * w, v = cell / columns * grid->h;
    PortFontCell out;

    if (u + w > PICTURE_SIDE || v + grid->h > PICTURE_SIDE) {
        return none;
    }
    out.u = (unsigned char)u;
    out.v = (unsigned char)v;
    out.w = (unsigned char)w;
    out.h = grid->h;
    out.drawn_w = narrow ? grid->narrow_w : grid->drawn_wide_w;
    out.drawn_h = grid->h;
    if (grid == &japanese_wide_grid && code >= JAPANESE_FIRST_PLAIN && code <= JAPANESE_LAST_PLAIN) {
        out.drawn_w = grid->wide_w;
    }
    return out;
}

#define SIGNS 0xf0000000u /* game/ui/ui_number.h, NUMBER_SIGNED */
#define PLUS_AFTER_ZERO 12u
#define MINUS_AFTER_ZERO 13u
#define VALUE_DIGITS 5 /* the most a halfword has */

int port_number_letters(unsigned int number, unsigned int zero, int step, PortNumberLetter out[PORT_NUMBER_LETTERS]) {
    static const int units[VALUE_DIGITS] = { 1, 10, 100, 1000, 10000 };
    const int digits = (int)(number >> 24 & 15);
    int value = (short)(number & 0xffff);
    int count = 0, blank = 1, place, too_wide;

    if (value == 0) {
        out[0].code = (unsigned short)zero;
        out[0].x = (short)(step * (digits - 1));
        return 1;
    }
    if (value < 0 || (number & SIGNS) != 0) {
        out[count].code = (unsigned short)(zero + (value < 0 ? MINUS_AFTER_ZERO : PLUS_AFTER_ZERO));
        out[count++].x = (short)-step;
        value = value < 0 ? -value : value;
    }
    too_wide = digits < VALUE_DIGITS && value >= units[digits];
    for (place = digits - 1; place >= 0; place--) {
        const int digit = too_wide ? 9 : place >= VALUE_DIGITS ? 0 : value / units[place] % 10;

        blank = blank && digit == 0;
        if (!blank) {
            out[count].code = (unsigned short)(zero + (unsigned int)digit);
            out[count++].x = (short)(step * (digits - 1 - place));
        }
    }
    return count;
}

int port_kilogram_tenths(int pound_tenths) {
    return (pound_tenths * 454 + 999) / 1000;
}

int port_shown_weight_tenths(PortLanguage language, int kilogram_tenths) {
    return language == PORT_LANGUAGE_ENGLISH ? kilogram_tenths * 1000 / 454 : kilogram_tenths;
}

int port_attribute_place(int x, int y, int across, int *out_x, int *out_y) {
    enum { ATTRIBUTES = 14, ROWS = 4, COLUMNS = 4, TOP = 135, LINE = 15, ACROSS = 70 };
    const int down = y - TOP;
    int slot;

    if (x < 0 || x % across != 0 || x / across >= COLUMNS || down < 0 || down % LINE != 0 || down / LINE >= ROWS) {
        return 0;
    }
    slot = x / across * ROWS + down / LINE;
    if (slot >= ATTRIBUTES) {
        return 0;
    }
    slot += slot >= 11 ? 2 : slot >= 4 ? 1 : 0; /* (4 and 12 are left empty) */
    *out_x = slot / ROWS * ACROSS;
    *out_y = TOP + slot % ROWS * LINE;
    return 1;
}

const PortWordGrid *port_word_grid(PortLanguage language) {
    static const PortWordGrid japanese = { 15, 14, 13, 16, 18, 15 };

    return language == PORT_LANGUAGE_JAPANESE ? &japanese : 0;
}

int port_button_picture(PortLanguage language, int circle_confirms, int x, int y, PortButtonPicture *out) {
    static const PortButtonPicture circle = { 896, 480, 503 }, cross = { 904, 480, 504 };
    const int is_circle = x == circle.x && y == circle.y;
    const int swapped = (language == PORT_LANGUAGE_JAPANESE) != (circle_confirms != 0);

    if (!is_circle && !(x == cross.x && y == cross.y)) {
        return 0;
    }
    *out = is_circle != swapped ? circle : cross;
    return 1;
}

int port_title_parts(PortLanguage language, int x, int y, PortTitlePart parts[PORT_TITLE_PARTS]) {
    static const struct {
        short x, y; /* the North American word's */
        PortTitlePart parts[PORT_TITLE_PARTS];
    } japanese[] = {
        { 633, 448, { { 576, 464, 64, 0 }, { 592, 480, 32, 64 } } },  /* USE: use an item */
        { 631, 464, { { 576, 464, 64, 0 }, { 592, 464, 32, 64 } } },  /* BUY: buy an item */
        { 576, 480, { { 576, 464, 64, 0 }, { 584, 480, 32, 64 } } },  /* REPAIR: repair an item */
        { 624, 448, { { 0, 0, 0, 0 } } },                             /* ITEM */
        { 621, 480, { { 0, 0, 0, 0 } } },                             /* SOUL POD */
        { 576, 464, { { 576, 480, 32, -8 }, { 592, 432, 32, 24 } } }, /* EQUIP: change the equipment */
        { 596, 448, { { 600, 448, 112, 0 } } },                       /* OPTIONS */
        { 576, 432, { { 576, 432, 96, 0 } } },                        /* BUTTON: change the buttons */
        { 590, 480, { { 0, 0, 0, 0 } } },                             /* CONFIGURATION */
        { 586, 448, { { 576, 448, 48, 0 }, { 588, 448, 48, 48 } } },  /* LOAD: load data */
        { 613, 448, { { 576, 448, 48, 0 }, { 628, 448, 48, 48 } } },  /* SAVE: save data */
        { 576, 448, { { 0, 0, 0, 0 } } },                             /* DATA */
        { 588, 464, { { 0, 0, 0, 0 } } },                             /* TRADE FOR */
        { 617, 464, { { 0, 0, 0, 0 } } },                             /* POTION */
        { 612, 464, { { 600, 464, 160, -97 } } },                     /* HP: trade for an HP potion */
        { 591, 432, { { 600, 480, 32, -96 }, { 608, 464, 128, -64 } } }, /* MP */
        { 906, 512, { { 896, 512, 48, 0 }, { 908, 512, 48, 48 } } },  /* versus mode's LOAD: load data */
        { 934, 512, { { 896, 512, 48, 0 }, { 948, 512, 48, 48 } } },  /* versus mode's SAVE: save data */
        { 896, 512, { { 0, 0, 0, 0 } } },                             /* versus mode's DATA */
        { 896, 480, { { 896, 480, 32, -161 } } }, /* the buttons of the question where an item moves to */
        { 904, 480, { { 904, 480, 32, 96 } } },
        { 597, 433, { { 624, 480, 10, 0 } } },                        /* the arrow from a figure to the next */
    };
    unsigned int i;
    int part;

    for (i = 0; language == PORT_LANGUAGE_JAPANESE && i < sizeof japanese / sizeof japanese[0]; i++) {
        if (japanese[i].x != x || japanese[i].y != y) {
            continue;
        }
        for (part = 0; part < PORT_TITLE_PARTS && japanese[i].parts[part].w != 0; part++) {
            parts[part] = japanese[i].parts[part];
        }
        return part;
    }
    return -1;
}
