/*
 * The names decoder (port/platform/names.c, docs/NAMES.md).
 *
 * Without arguments: on a made-up STAT.T (no game text: its fonts are made-up shapes and its words
 * the test's own), the message layout (line breaks and the skipped code, spaces trimmed, the first
 * line), blank cells as spaces, unknown codes counted, the shops' titles, the three fonts, and the
 * table check (aligned fonts line up, a font drawn one cell off does not).
 *
 * --disc <image> [--dump <file>]: the retail disc's names (a disc test: st_names_disc): known area,
 * world and item names, no unknown glyph, the tables line up with the disc's fonts, every real area,
 * creature and item named; the Japanese disc's are kana and kanji, all of them known; --dump writes the whole list.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/disc.h>
#include <port/disc_release.h>
#include <port/host.h>
#include <port/names.h>

void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

static int failures;

#define CHECK(cond)                                                                                                \
    do {                                                                                                           \
        if (!(cond)) {                                                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                            \
        }                                                                                                          \
    } while (0)

static void check_str(const char *got, const char *want, int line) {
    if (got == NULL || strcmp(got, want) != 0) {
        printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__, line, got ? got : "(null)", want);
        failures++;
    }
}
#define CHECK_STR(got, want) check_str(got, want, __LINE__)

/* ---- A made-up STAT.T ------------------------------------------------------------------------- */

enum { LOW, HIGH };
#define TEXT_CHUNK 0x4600
#define TIM_BYTES (8 + 12 + 32 + 12 + 128 * 256)
#define MEMBER_SECTORS ((4 + TEXT_CHUNK + 4 + TIM_BYTES + 2047) / 2048)
#define MEMBERS 5
#define ARCHIVE_BYTES ((1 + MEMBERS * MEMBER_SECTORS) * 2048)

typedef struct {
    unsigned char *base; /* the member */
    unsigned int text_used;
    int font;
} Build;

static unsigned char archive[ARCHIVE_BYTES];
static Build builds[MEMBERS];

static void put16(unsigned char *p, unsigned int v) {
    p[0] = v & 0xff;
    p[1] = v >> 8 & 0xff;
}

static void put32(unsigned char *p, unsigned int v) {
    put16(p, v & 0xffff);
    put16(p + 2, v >> 16);
}

static unsigned char *picture(Build *b) {
    return b->base + 4 + TEXT_CHUNK + 4 + 8 + 12 + 32 + 12;
}

static void set_ink(Build *b, int x, int y) {
    unsigned char *p = picture(b) + y * 128 + x / 2;

    *p = (unsigned char)(x & 1 ? (*p & 0x0f) | 0x10 : (*p & 0xf0) | 0x01); /* CLUT 1: white */
}

/* the cell of `code` (names.c's ui_draw_glyph layout, stated again here) */
static void cell(int font, int code, int *u, int *v, int *w, int *h) {
    int ch = font == LOW ? 12 : 10, half = font == LOW ? 6 : 7, cols = font == LOW ? 21 : 18;
    int split = font == LOW ? 64 : 4;

    if (code < split) {
        *u = code % (cols * 2) * half;
        *v = code / (cols * 2) * ch;
        *w = half;
    } else {
        *u = (code - split / 2) % cols * 12;
        *v = (code - split / 2) / cols * ch;
        *w = 12;
    }
    *h = ch;
}

/* a made-up shape for character `c`: 4x5 bits from a hash, its corners set so that it fills its box */
static int shape_bit(int c, int x, int y) {
    unsigned int hsh = (unsigned int)c * 2654435761u ^ (unsigned int)(y * 4 + x) * 40503u;

    hsh ^= hsh >> 13;
    hsh *= 0x5bd1e995u;
    hsh ^= hsh >> 15;
    return (x == 0 && y == 0) || (x == 3 && y == 4) || (hsh & 1);
}

/* draws character c's shape into code's cell (a margin of one pixel) */
static void draw_glyph(Build *b, int code, int c) {
    int u, v, w, h, x, y;

    cell(b->font, code, &u, &v, &w, &h);
    for (y = 1; y < h - 1; y++) {
        for (x = 1; x < w - 1; x++) {
            if (shape_bit(c, (x - 1) * 4 / (w - 2), (y - 1) * 5 / (h - 2))) {
                set_ink(b, u + x, v + y);
            }
        }
    }
}

/* the made-up fonts: the character order names.c's tables give (letters and digits, stated again) */
static int code_for(int font, char c, int full) {
    if (c >= 'A' && c <= 'Z') {
        return font == LOW ? (full ? 81 : 33) + (c - 'A') : 23 + (c - 'A');
    }
    if (c >= '0' && c <= '9') {
        return font == LOW ? (full ? 64 : 2) + (c - '0') : 4 + (c - '0');
    }
    if (c == '(') {
        return font == LOW ? 23 : 51;
    }
    if (c == ')') {
        return font == LOW ? 24 : 52;
    }
    if (c == '\'') {
        return font == LOW ? 22 : 50;
    }
    return font == LOW ? 32 : 49; /* blank */
}

static void draw_font(Build *b, int shift_full) {
    int c;

    for (c = 0; c < 26; c++) {
        draw_glyph(b, code_for(b->font, (char)('A' + c), 0), 'A' + c);
        if (b->font == LOW) {
            draw_glyph(b, code_for(LOW, (char)('A' + c), 1) + shift_full, 'A' + c);
        }
    }
    for (c = 0; c < 10; c++) {
        draw_glyph(b, code_for(b->font, (char)('0' + c), 0), '0' + c);
        if (b->font == LOW) {
            draw_glyph(b, code_for(LOW, (char)('0' + c), 1) + shift_full, '0' + c);
        }
    }
    draw_glyph(b, code_for(b->font, '(', 0), '(');
    draw_glyph(b, code_for(b->font, ')', 0), ')');
    draw_glyph(b, code_for(b->font, '\'', 0), '\'');
    if (b->font == LOW) {
        draw_glyph(b, 120, '#'); /* a cell no table entry names */
    }
}

/* message `id` of member `m`: raw codes */
static void message_codes(int m, int id, const unsigned int *codes, int n) {
    Build *b = &builds[m];
    unsigned char *offsets = b->base + 4;
    unsigned char *text = b->base + 4 + 0xc00;
    int i;

    put16(offsets + id * 2, b->text_used);
    for (i = 0; i < n; i++) {
        put16(text + b->text_used, codes[i]);
        b->text_used += 2;
    }
    put16(text + b->text_used, 0xffff);
    b->text_used += 2;
}

/* message `id` of member `m`: `s` in the member's font (half width), '\n' a line break */
static void message(int m, int id, const char *s) {
    unsigned int codes[256];
    int n = 0;

    for (; *s; s++) {
        if (*s == '\n') {
            codes[n++] = 0;
            codes[n++] = 1; /* skipped */
        } else {
            codes[n++] = (unsigned int)code_for(builds[m].font, *s, 0);
        }
    }
    message_codes(m, id, codes, n);
}

static void build_archive(int shift_full) {
    int m, id;

    memset(archive, 0, sizeof archive);
    put16(archive, 6);
    for (m = 0; m <= MEMBERS; m++) {
        put16(archive + 2 + m * 2, 1 + m * MEMBER_SECTORS);
    }
    for (m = 0; m < MEMBERS; m++) {
        Build *b = &builds[m];
        unsigned char *tim;

        b->base = archive + (1 + m * MEMBER_SECTORS) * 2048;
        b->font = m == 0 || m == 3 ? LOW : HIGH;
        b->text_used = 0;
        put32(b->base, TEXT_CHUNK);
        tim = b->base + 4 + TEXT_CHUNK + 4;
        put32(tim - 4, TIM_BYTES);
        put32(tim, 0x10);
        put32(tim + 4, 8);
        put32(tim + 8, 12 + 32);
        put16(tim + 8 + 4 + 4, 16);
        put16(tim + 8 + 4 + 6, 1);
        put16(tim + 8 + 12 + 0, 0x0000); /* CLUT 0: transparent */
        put16(tim + 8 + 12 + 2, 0x7fff);
        put32(tim + 8 + 44, 12 + 128 * 256);
        put16(tim + 8 + 44 + 8, 64);
        put16(tim + 8 + 44 + 10, 256);
        draw_font(b, shift_full);
        /* every message an empty one at first */
        for (id = 0; id < 1536; id++) {
            put16(b->base + 4 + id * 2, 0);
        }
        message_codes(m, 0, NULL, 0); /* message 0 (and every unset one): just the end */
    }
}

static void test_made_up(void) {
    static const unsigned int unknown_codes[] = { 33, 120, 34, 25, 35, 59 }; /* A {120} B blank C [ (not drawn) */
    /* "  G", a break (A skipped), H, a break whose skipped code is a 0, B */
    static const unsigned int break_codes[] = { 32, 32, 39, 0, 33, 40, 0, 0, 34 };
    char report[2048];

    build_archive(0);
    message(0, 700 + 4, "  MADE UP AREA \nSECOND LINE");
    message(0, 700 + 0, "\nAFTER A BLANK LINE");
    message_codes(0, 700 + 1, unknown_codes, 6);
    message_codes(0, 700 + 2, break_codes, 9);
    message(0, 610 + 0, "WORLD ONE");
    message(0, 105, "PAY");
    message(3, 284, "RED JAR");
    message(3, 285, "BLUE JAR");
    message(0, 106, "MEND");
    message(2, 0, "BEAST 12");
    message(2, 150, "LAST'S (2)");
    message(3, 0, "SWORD (9)");
    message(3, 313, "LAST ITEM");
    message(3, 374 + 268, " DOES A THING \n\nTWICE ");
    message(3, 374 + 313, "LAST WORDS");
    message(3, 374 + 267, "NOT LISTED");
    /* the rings' spell words: member 1's block after its font picture, a word per ring from 196 */
    {
        unsigned char *rings = builds[1].base + 4 + TEXT_CHUNK + 4 + TIM_BYTES;

        put32(rings, 36 * 4);
        put32(rings + 4, 0x3);                  /* 196: spells 0 and 1 */
        put32(rings + 4 + 27 * 4, 0x6c0);       /* 223: spells 6, 7, 9 and 10 */
        put32(rings + 4 + 35 * 4, 0x100000u | 0x10000u); /* 231: past the 18 spells is not a spell */
    }

    CHECK(st_names_load_from(archive, sizeof archive) == 0);
    CHECK(st_names_ring_spells(196) == 0x3);
    CHECK(st_names_ring_spells(223) == 0x6c0);
    CHECK(st_names_ring_spells(231) == 0x10000);
    CHECK(st_names_ring_spells(197) == 0);
    CHECK(st_names_ring_spells(195) == -1);
    CHECK(st_names_ring_spells(232) == -1);
    CHECK_STR(st_names_area(4), "MADE UP AREA");
    CHECK_STR(st_names_area(0), "AFTER A BLANK LINE");
    /* an unknown code, and a known one whose cell is blank, show their codes; a blank unknown is a space */
    CHECK_STR(st_names_area(1), "A{120}B C{59}");
    /* the code after a line break is skipped (A), a break straight after a break skips the 0 */
    CHECK_STR(st_names_message(0, 702), "G\nH\nB");
    CHECK_STR(st_names_area(2), "G");
    CHECK_STR(st_names_message(0, 704), "MADE UP AREA \nSECOND LINE");
    CHECK_STR(st_names_area(3), "");
    CHECK_STR(st_names_area(44), "SHOP (PAY)");
    CHECK_STR(st_names_area(45), "SHOP (RED JAR)");
    CHECK_STR(st_names_area(46), "SHOP (BLUE JAR)");
    CHECK_STR(st_names_area(47), "SHOP (MEND)");
    CHECK(st_names_area(48) == NULL);
    CHECK(st_names_area(-1) == NULL);
    CHECK_STR(st_names_world(0), "WORLD ONE");
    CHECK(st_names_world(8) == NULL);
    CHECK_STR(st_names_creature(0), "BEAST 12");
    CHECK_STR(st_names_creature(150), "LAST'S (2)");
    CHECK(st_names_creature(151) == NULL);
    CHECK_STR(st_names_item(0), "SWORD (9)");
    CHECK_STR(st_names_item(313), "LAST ITEM");
    CHECK(st_names_item(314) == NULL);
    /* descriptions: message 374 + id, the lines that hold anything joined by a space; only from id 268 */
    CHECK_STR(st_names_item_description(268), "DOES A THING TWICE");
    CHECK_STR(st_names_item_description(313), "LAST WORDS");
    CHECK_STR(st_names_item_description(269), "");
    CHECK(st_names_item_description(267) == NULL);
    CHECK(st_names_item_description(314) == NULL);
    CHECK(st_names_message(5, 0) == NULL);
    CHECK(st_names_unknown_glyphs() == 2); /* {120} and {59} in area 1's name */
    CHECK(st_names_check_tables(report, sizeof report) == 0);
    if (failures) {
        printf("%s", report);
    }

    /* the full-width font drawn one cell on from where the tables say: the check finds it */
    build_archive(1);
    CHECK(st_names_load_from(archive, sizeof archive) == 0);
    CHECK(st_names_check_tables(report, sizeof report) == 4); /* letters and digits: full width / the two others */
    CHECK(st_names_ring_spells(196) == -1); /* (this member 1 has no spell block) */

    /* not a STAT.T */
    memset(archive, 0, 4096);
    CHECK(st_names_load_from(archive, sizeof archive) != 0);
    CHECK(st_names_area(4) == NULL);
    CHECK(st_names_check_tables(NULL, 0) == -1);
    st_names_reset();
}

/* ---- The disc ---------------------------------------------------------------------------------- */

static void english_words(void) {
    char report[2048];
    int off;

    /* the stats page and the area ids' names (decomp include/game/area/area_ids.h) */
    CHECK_STR(st_names_area(4), "SOLITARY REGION");
    CHECK_STR(st_names_area(0), "SHADOW TOWER");
    CHECK_STR(st_names_area(40), "SHADOW TOWER");
    CHECK_STR(st_names_area(14), "LINGERING CURSE LAYER");
    CHECK_STR(st_names_area(38), "DREAM DOMAIN");
    CHECK_STR(st_names_world(0), "HUMAN WORLD");
    CHECK_STR(st_names_world(7), "UNKNOWN WORLD");
    CHECK_STR(st_names_message(0, 618), "???"); /* MSG_AREA_UNKNOWN */
    CHECK_STR(st_names_area(44), "SHOP (BUY)");
    CHECK_STR(st_names_area(47), "SHOP (REPAIR)");
    /* the apostrophe and the brackets */
    CHECK_STR(st_names_item(273), "KING'S KEY");
    CHECK_STR(st_names_item(310), "SOUL POD (5 SP)");
    off = st_names_check_tables(report, sizeof report);
    printf("%s", report);
    CHECK(off == 0);
}

/* kana and kanji, each known by its picture (names_glyphs.c): the names are in them, and both fonts draw one of each */
static void japanese_words(void) {
    unsigned int characters[ST_NAMES_MOST_PAST_ASCII];
    unsigned short pixels[ST_NAMES_GLYPH_SIDE * ST_NAMES_GLYPH_SIDE];
    int member, w, h;

    CHECK((unsigned char)st_names_area(4)[0] >= 0xe3 && (unsigned char)st_names_item(273)[0] >= 0xe3);
    for (member = 0; member < 2; member++) {
        CHECK(st_names_font_characters(member, characters, ST_NAMES_MOST_PAST_ASCII) > 100);
        CHECK(st_names_font_glyph(member, characters[0], pixels, &w, &h) == 0 && w > 0 && h > 0);
        CHECK(st_names_font_glyph(member, 'A', pixels, &w, &h) == 0);
    }
}

static int test_disc(const char *disc, const char *dump) {
    static const int real_areas[] = { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 20, 21, 23, 24, 25,
        26, 27, 28, 30, 32, 33, 37, 38, 40, 41, 44, 45, 46, 47 };
    unsigned int i;

    if (port_disc_open(disc) != 0) {
        printf("FAIL: cannot open %s\n", disc);
        return 1;
    }
    port_disc_release_read();
    st_names_reset();
    CHECK(st_names_load() == 0);
    if (port_disc_release()->language == PORT_LANGUAGE_JAPANESE) {
        japanese_words();
    } else {
        english_words();
    }
    CHECK(st_names_unknown_glyphs() == 0);
    for (i = 0; i < sizeof real_areas / sizeof real_areas[0]; i++) {
        const char *n = st_names_area(real_areas[i]);

        CHECK(n != NULL && n[0] != '\0');
    }
    for (i = 0; i < ST_NAMES_CREATURES; i++) {
        const char *n = st_names_creature((int)i);

        if (n == NULL || n[0] == '\0') {
            printf("FAIL: creature %u has no name\n", i);
            failures++;
        }
    }
    for (i = 0; i < ST_NAMES_ITEMS; i++) {
        const char *n = st_names_item((int)i);

        if (n == NULL || n[0] == '\0') {
            printf("FAIL: item %u has no name\n", i);
            failures++;
        }
    }
    /* the descriptions USE ITEM shows (member 3, 374 + id): text from 268 on, none before */
    CHECK(st_names_item_description(267) == NULL);
    for (i = ST_NAMES_DESCRIBED_FIRST; i < ST_NAMES_ITEMS; i++) {
        const char *d = st_names_item_description((int)i);

        if (d == NULL || d[0] == '\0') {
            printf("FAIL: item %u has no description\n", i);
            failures++;
        }
    }
    /* the rings' spells (member 1's block): every ring has its word, only spells with a name (not 2, 5, .., 17,
     * which magic_name_messages leaves unnamed); the first ring casts spell 0 */
    for (i = ST_NAMES_FIRST_RING; i < ST_NAMES_FIRST_RING + ST_NAMES_RINGS; i++) {
        int bits = st_names_ring_spells((int)i);

        if (bits < 0 || (bits & 0x24924) != 0) {
            printf("FAIL: ring %u spells 0x%x\n", i, (unsigned int)bits);
            failures++;
        }
    }
    CHECK(st_names_ring_spells(ST_NAMES_FIRST_RING) == 1);
    if (dump != NULL) {
        CHECK(st_names_dump(dump) == 0);
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *disc = NULL, *dump = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--disc") == 0 && i + 1 < argc) {
            disc = argv[++i];
        } else if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc) {
            dump = argv[++i];
        } else {
            printf("usage: st_names_test [--disc <image> [--dump <file>]]\n");
            return 2;
        }
    }
    if (disc != NULL) {
        if (test_disc(disc, dump) != 0) {
            return 1;
        }
    } else {
        test_made_up();
    }
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
