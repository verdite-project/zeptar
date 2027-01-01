/*
 * The game's own names (port/include/port/names.h, docs/NAMES.md), read off the disc at run time.
 *
 * STAT.T (\ST\COM\STAT.T, the archive game_load_common_data opens as ARCHIVE_STAT; decomp
 * src/game/cd/cd_file.c cd_archive_open): a first sector of u16 member count and u16 start sectors
 * (count + 1 of them), then the members. Members 0..4 (include/game/cd/archives.h) are each
 *   [u32 size][MenuMessages: u16 offsets[1536], then the text]  [u32 size][TIM: the font picture]
 * (menu_load_main_messages, src/game/menu/menu_main.c). A message is u16 glyph codes from
 * text + offsets[id] to 0xffff; code 0 breaks the line and skips the next code (ui_draw_text,
 * src/game/ui/text.c). A code is a cell of that member's own font picture (ui_draw_glyph): in the
 * low-resolution font (the 320-wide pages: members 0 and 3) codes below 64 are 6x12 half-width cells,
 * 42 to a row, and code c >= 64 the 12x12 cell c - 32, 21 to a row; in the 640x240 screens' font
 * (members 1, 2, 4) codes below 4 are 7x10 cells, 36 to a row, and code c >= 4 the 12x10 cell c - 2,
 * 18 to a row.
 *
 * The glyph tables below say which character each cell of the two fonts draws. They hold no game
 * text, only the fonts' character order, and they are checked against the pictures on the disc: a
 * cell without ink is a space whatever the table says, a code the table does not know (or whose cell
 * is empty although the table names a character) decodes as "{code}" and is counted, and
 * st_names_check_tables compares each run of letters and digits with its twins in the other font
 * shapes (half width, full width, the serif font of the 640x240 screens), which a table shifted
 * by a cell fails. The disc test (st_names_disc) checks known names on top.
 *
 * The Japanese release's five fonts have kana and kanji after the letters, each its own at its own codes, and the
 * 640x240 fonts' cells are larger (port/include/port/release_text.h): what a cell draws is told by its picture
 * (names_glyphs.h) and not by its code.
 *
 * Which messages are names (the decomp's indexing, include/game/menu/menu_ids.h and the menus):
 *   areas: member 0, MSG_AREA_NAMES 700 + area (menu_area_info_draw, src/game/menu/menu_draw.c);
 *   worlds: member 0, MSG_WORLD_NAMES 610 + world, 617 the unknown world;
 *   creatures: member 2 (STAT_CREATURE_NAMES), by CreatureType.kind (creature_book_draw.c);
 *   items: member 3 (STAT_ITEM_NAMES), by item id (equip_open.c, shop.c, equip_draw.c);
 *   item descriptions: member 3, 374 + item id, the line USE ITEM shows under its list
 *   (menu_use_item_draw, src/game/menu/menu_draw.c), which lists ids 268.. (use_item.c).
 * The shops (areas 44..47) have no name message (their slots hold a filler): their titles are made
 * of the game's words for what each runs (MSG_SHOP_BUY 105, the healing and magic potions' item
 * names 284 and 285, MSG_SHOP_REPAIR 106; area_ids.h names the shops for these).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/areas.h>
#include <port/disc.h>
#include <port/disc_release.h>
#include <port/host.h>
#include <port/items.h>
#include <port/magic.h>
#include <port/names.h>
#include <port/pixel_glyphs.h>
#include <port/release_text.h>
#include <port/utf8.h>

#include "names_glyphs.h"

#define MEMBERS 5
#define MESSAGES 1536
#define TEXT_START 0xc00 /* the offsets */
#define PICTURE 256 /* the font pictures are 256x256 4-bit */
#define MAX_TEXT 4096

enum { FONT_LOW = PORT_FONT_PAGE, FONT_HIGH = PORT_FONT_WIDE };
#define CODES 448 /* more than any of the fonts has letters */
#define JAPANESE_LOW_LETTERS 33 /* the Japanese pages' font has no half-width letters: other pictures' halves are there */
#define JAPANESE_LOW_LETTERS_END 59

typedef struct {
    int font;
    const unsigned char *text; /* the message chunk (offsets, then text) */
    unsigned int text_size;
    unsigned short ink[PICTURE][PICTURE]; /* the picture's colours (15-bit; 0x0000: transparent) */
    char characters[CODES][4]; /* what each code draws, UTF-8; empty: not known. The Japanese release's only */
    char *messages[MESSAGES];
} Member;

static Member *members; /* [MEMBERS] */
static int loaded; /* 1 loaded, -1 failed */
static int unknown_glyphs;
static char *areas[ST_NAMES_AREAS];
static char *worlds[ST_NAMES_WORLDS];
static char *creatures[ST_NAMES_CREATURES];
static char *items[ST_NAMES_ITEMS];
static char *descriptions[ST_NAMES_ITEMS]; /* NULL below ST_NAMES_DESCRIBED_FIRST */

/* the mods' (st_names_add_item) */
typedef struct {
    int like, spells; /* -1: the like's */
    char *name, *description; /* NULL: the like's */
} AddedItem;
static AddedItem added_items[PORT_ITEMS_ROOM - PORT_ITEMS_FIRST];
typedef struct {
    int like;   /* the disc's */
    char *name; /* NULL: the like's */
} AddedSpell;
static AddedSpell added_spells[PORT_MAGIC_ROOM - PORT_MAGIC_FIRST];
static int added_spell_count;
static int added_count;
static char *added_areas[PORT_AREAS_ROOM - PORT_AREAS_FIRST]; /* the mods' with a name (st_names_add_area) */
/* member 1's third block: a word of spell bits per ring (menu_equip_open, menu_equip_info_run); have_ring_spells 0
 * when the member has no such block (a made-up STAT.T) */
static unsigned int ring_spells[ST_NAMES_RINGS];
static int have_ring_spells;

/* ---- The fonts' character order ---------------------------------------------------------------- */

typedef struct {
    int first;
    const char *chars; /* one byte a code */
} GlyphRun;

#define AZ "ABCDEFGHIJKLMNOPQRSTUVWXYZ"

/* the low-resolution font: half-width cells, then full-width (codes 1, 25, 32, 61, 79, 107 are blank) */
static const GlyphRun low_runs[] = {
    { 2, "0123456789+-*/.,?!#&'()" },
    { 26, "|:;<>\"" },
    { 33, AZ "[]" },
    { 62, "=~" },
    { 64, "0123456789/~+-." },
    { 80, "%" AZ },
};
/* the 640x240 screens' font: four half-width cells, then full-width */
static const GlyphRun high_runs[] = {
    { 4, "0123456789/~+-." },
    { 23, AZ },
    { 50, "'()" },
};
#define LOW_CODES 110
#define HIGH_CODES 56
static const char *low_table[LOW_CODES];
static const char *high_table[HIGH_CODES];
static char run_chars[256][2];

static void tables_init(void) {
    static int done;
    unsigned int r;
    int i;

    if (done) {
        return;
    }
    done = 1;
    for (i = 0; i < 256; i++) {
        run_chars[i][0] = (char)i;
    }
    for (r = 0; r < sizeof low_runs / sizeof low_runs[0]; r++) {
        for (i = 0; low_runs[r].chars[i]; i++) {
            low_table[low_runs[r].first + i] = run_chars[(unsigned char)low_runs[r].chars[i]];
        }
    }
    for (r = 0; r < sizeof high_runs / sizeof high_runs[0]; r++) {
        for (i = 0; high_runs[r].chars[i]; i++) {
            high_table[high_runs[r].first + i] = run_chars[(unsigned char)high_runs[r].chars[i]];
        }
    }
    low_table[108] = "lb"; /* one cell: a pound sign's "lb" */
    high_table[19] = "\xe2\x86\x91"; /* the arrows: up, down, left, right */
    high_table[20] = "\xe2\x86\x93";
    high_table[21] = "\xe2\x86\x90";
    high_table[22] = "\xe2\x86\x92";
}

static int is_japanese(void) {
    return port_disc_release()->language == PORT_LANGUAGE_JAPANESE;
}

static const char *table_entry(const Member *m, unsigned int code) {
    if (is_japanese()) {
        return code < CODES && m->characters[code][0] != 0 ? m->characters[code] : NULL;
    }
    if (m->font == FONT_LOW) {
        return code < LOW_CODES ? low_table[code] : NULL;
    }
    return code < HIGH_CODES ? high_table[code] : NULL;
}

/* code's cell in the font picture (ui_draw_glyph) */
static void glyph_cell(int font, unsigned int code, int *u, int *v, int *w, int *h) {
    const PortFontCell cell = port_font_cell(port_disc_release()->language, (PortFont)font, code);

    *u = cell.u;
    *v = cell.v;
    *w = cell.w;
    *h = cell.h;
}

static int ink_at(const Member *m, int x, int y) {
    return x >= 0 && y >= 0 && x < PICTURE && y < PICTURE && m->ink[y][x] != 0;
}

static int cell_has_ink(const Member *m, unsigned int code) {
    int u, v, w, h, x, y;

    glyph_cell(m->font, code, &u, &v, &w, &h);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            if (ink_at(m, u + x, v + y)) {
                return 1;
            }
        }
    }
    return 0;
}

/* the characters of a Japanese font by their pictures (names_glyphs.h) */
static void read_characters(Member *m) {
    unsigned int code;

    for (code = 1; code < CODES; code++) {
        unsigned short rows[16] = { 0 };
        unsigned int character;
        int u, v, w, h, x, y;

        if (m->font == FONT_LOW && code >= JAPANESE_LOW_LETTERS && code < JAPANESE_LOW_LETTERS_END) {
            continue;
        }
        glyph_cell(m->font, code, &u, &v, &w, &h);
        for (y = 0; y < h; y++) {
            for (x = 0; x < w; x++) {
                rows[y] |= (unsigned short)(ink_at(m, u + x, v + y) << x);
            }
        }
        character = names_glyph_character(rows, h);
        if (character != 0) {
            port_utf8_put(character, m->characters[code]);
        }
    }
}

/* ---- Decoding ---------------------------------------------------------------------------------- */

static unsigned int le16(const unsigned char *p) {
    return p[0] | p[1] << 8;
}

static unsigned int le32(const unsigned char *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

static void append(char *out, size_t *len, const char *s) {
    size_t n = strlen(s);

    if (*len + n < MAX_TEXT) {
        memcpy(out + *len, s, n);
        *len += n;
        out[*len] = '\0';
    }
}

/* message `id` of `m` as UTF-8 into out[MAX_TEXT]; the codes nothing decodes are counted in *unknown */
static void decode_message(const Member *m, int id, char *out, int *unknown) {
    unsigned int at = TEXT_START + le16(m->text + id * 2);
    size_t len = 0;

    out[0] = '\0';
    while (at + 2 <= m->text_size) {
        unsigned int code = le16(m->text + at);
        const char *entry;
        int ink;

        at += 2;
        if (code == 0xffff) {
            break;
        }
        if (code == 0) {
            append(out, &len, "\n");
            at += 2; /* ui_draw_text skips the code after a line break */
            continue;
        }
        entry = table_entry(m, code);
        ink = cell_has_ink(m, code);
        if (!ink && entry == NULL) {
            append(out, &len, " ");
        } else if (ink && entry != NULL && strcmp(entry, " ") != 0) {
            append(out, &len, entry);
        } else {
            char unknown_code[16];

            snprintf(unknown_code, sizeof unknown_code, "{%u}", code);
            append(out, &len, unknown_code);
            (*unknown)++;
        }
    }
}

static char *dup_trimmed(const char *s, size_t n) {
    char *d;

    while (n > 0 && (*s == ' ' || *s == '\n')) {
        s++;
        n--;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\n')) {
        n--;
    }
    d = malloc(n + 1);
    if (d != NULL) {
        memcpy(d, s, n);
        d[n] = '\0';
    }
    return d;
}

/* a name: message `id`'s first line that holds anything, without the spaces around it */
static char *name_of(const Member *m, int id) {
    char text[MAX_TEXT];
    const char *line;
    int unknown = 0;

    decode_message(m, id, text, &unknown);
    unknown_glyphs += unknown;
    line = text;
    while (*line) {
        const char *end = strchr(line, '\n');
        size_t n = end ? (size_t)(end - line) : strlen(line);
        char *name = dup_trimmed(line, n);

        if (name == NULL || name[0] != '\0' || end == NULL) {
            return name;
        }
        free(name);
        line = end + 1;
    }
    return dup_trimmed("", 0);
}

/* a description: message `id`'s lines that hold anything, trimmed, joined by a space */
static char *text_of(const Member *m, int id) {
    char text[MAX_TEXT], out[MAX_TEXT];
    const char *line;
    size_t len = 0;
    int unknown = 0;

    decode_message(m, id, text, &unknown);
    unknown_glyphs += unknown;
    out[0] = '\0';
    for (line = text; line != NULL && *line;) {
        const char *end = strchr(line, '\n');
        size_t n = end ? (size_t)(end - line) : strlen(line);
        char *part = dup_trimmed(line, n);

        if (part != NULL && part[0] != '\0') {
            if (len > 0) {
                append(out, &len, " ");
            }
            append(out, &len, part);
        }
        free(part);
        line = end ? end + 1 : NULL;
    }
    return dup_trimmed(out, len);
}

static char *joined(const char *a, const char *b, const char *c) {
    size_t n = strlen(a) + strlen(b) + strlen(c);
    char *s = malloc(n + 1);

    if (s != NULL) {
        snprintf(s, n + 1, "%s%s%s", a, b, c);
    }
    return s;
}

/* ---- Loading ----------------------------------------------------------------------------------- */

/* member `index` of the archive: its messages and its font picture; 0 on success */
static int parse_member(Member *m, int index, const unsigned char *data, unsigned int size) {
    unsigned int text_size, tim_size, at, clut_len, w, h, x, y;
    const unsigned char *tim;
    unsigned int clut[16];
    int i;

    m->font = index == 0 || index == 3 ? FONT_LOW : FONT_HIGH;
    if (size < 8 || (text_size = le32(data)) < TEXT_START || text_size > size - 8) {
        return -1;
    }
    m->text = data + 4;
    m->text_size = text_size;
    at = 4 + text_size;
    tim_size = le32(data + at);
    tim = data + at + 4;
    if (tim_size > size - at - 4 || tim_size < 8 + 12 + 32 + 12 || le32(tim) != 0x10 || le32(tim + 4) != 8) {
        return -1; /* a 4-bit TIM with its CLUT */
    }
    clut_len = le32(tim + 8);
    if (clut_len < 12 + 32 || 8 + clut_len + 12 > tim_size) {
        return -1;
    }
    for (i = 0; i < 16; i++) {
        clut[i] = le16(tim + 8 + 12 + i * 2);
    }
    at = 8 + clut_len;
    w = le16(tim + at + 8) * 4;
    h = le16(tim + at + 10);
    if (at + 12 + w / 2 * h > tim_size) {
        return -1;
    }
    for (y = 0; y < h && y < PICTURE; y++) {
        for (x = 0; x < w && x < PICTURE; x++) {
            unsigned int b = tim[at + 12 + y * (w / 2) + x / 2];
            unsigned int index4 = x & 1 ? b >> 4 : b & 15;

            m->ink[y][x] = (unsigned short)clut[index4]; /* 0x0000: transparent */
        }
    }
    if (is_japanese()) {
        read_characters(m);
    }
    return 0;
}

/* the code `m` draws `character` with, a half-width one first; 0: none */
static unsigned int code_drawing(const Member *m, const char *character) {
    unsigned int code;

    /* (the half-width codes are the first) */
    for (code = 1; code < CODES; code++) {
        const char *e = table_entry(m, code);

        if (e != NULL && strcmp(e, character) == 0 && cell_has_ink(m, code)) {
            return code;
        }
    }
    return 0;
}

/* the columns a letter's ink takes, and one of air: a Latin letter in a cell for a kanji stands too far from the next */
static void trim_to_ink(const Member *m, int *u, int v, int *w, int h) {
    int first = *w, last = 0, x, y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < *w; x++) {
            if (ink_at(m, *u + x, v + y)) {
                first = x < first ? x : first;
                last = x > last ? x : last;
            }
        }
    }
    *u += first;
    *w = last - first + 2 < *w - first ? last - first + 2 : *w - first;
}

/* The pages' Latin letters as wide as the North American font's, which the port's own words are laid out for: the
 * Japanese disc has them only as wide as its kanji. M, V, W and Y keep a column more for their slants */
#define PAGE_LETTER_WIDTH 7

static int page_letter_width(unsigned int c, int w) {
    const int most = strchr("MVWYmvwy", (int)c) != NULL ? PAGE_LETTER_WIDTH + 1 : PAGE_LETTER_WIDTH;

    return w < most ? w : most;
}

/* `narrow` columns of what were `w`: each the brightest of those it stands for, so no stroke is lost. The last, the air
 * before the next letter, stands for itself */
static void draw_narrowed(const Member *m, int u, int v, int w, int h, int narrow, unsigned short *out) {
    int x, y, from;

    for (y = 0; y < h; y++) {
        for (x = 0; x < narrow; x++) {
            const int first = x == narrow - 1 ? w - 1 : x * (w - 1) / (narrow - 1);
            const int end = x == narrow - 1 ? w : (x + 1) * (w - 1) / (narrow - 1);
            unsigned short brightest = 0;

            for (from = first; from < end; from++) {
                const unsigned short texel = m->ink[v + y][u + from];

                brightest = (texel & 0x7fff) > (brightest & 0x7fff) ? texel : brightest;
            }
            out[y * narrow + x] = brightest;
        }
    }
}

/* st_names_font_glyph's of the disc's own font */
static int disc_glyph(int member, unsigned int c, unsigned short *out, int *w, int *h) {
    const Member *m;
    unsigned int code;
    char character[4];
    int u, v, narrow;

    if (st_names_load() != 0 || member < 0 || member >= MEMBERS || c <= 32 || c == 127 || c > 0xffff) {
        return -1;
    }
    m = &members[member];
    port_utf8_put(c, character);
    code = code_drawing(m, character);
    if (code == 0 && m->font == FONT_LOW && is_japanese()) {
        m = &members[member == 0 ? 3 : 0]; /* (the pages' two fonts have the same cells, each its own kanji) */
        code = code_drawing(m, character);
    }
    if (code == 0) {
        return -1;
    }
    glyph_cell(m->font, code, &u, &v, w, h);
    narrow = *w;
    if (is_japanese() && c < 127 && code >= port_font_first_wide((PortFont)m->font)) {
        trim_to_ink(m, &u, v, w, *h);
        narrow = m->font == FONT_LOW ? page_letter_width(c, *w) : *w;
    }
    draw_narrowed(m, u, v, *w, *h, narrow, out);
    *w = narrow;
    return 0;
}

int st_names_font_glyph(int member, unsigned int c, unsigned short *out, int *w, int *h) {
    if (disc_glyph(member, c, out, w, h) == 0) {
        return 0;
    }
    if (st_names_load() != 0 || member < 0 || member >= MEMBERS || port_pixel_glyph(c, out) != 0) {
        return -1;
    }
    *w = *h = PORT_PIXEL_GLYPH_SIDE;
    return 0;
}

/* `character` after the `count` in `out`, unless it is one of them or there is no room; how many there are then */
static int with_character(unsigned int *out, int count, int room, unsigned int character) {
    int i;

    for (i = 0; i < count; i++) {
        if (out[i] == character) {
            return count;
        }
    }
    if (count < room) {
        out[count++] = character;
    }
    return count;
}

/* the disc's own */
static int disc_characters(int member, unsigned int *out, int room) {
    int count = 0, table;

    if (!is_japanese()) {
        return 0;
    }
    for (table = 0; table < 2; table++) {
        /* (as disc_glyph looks for them) */
        const int of = table == 0 ? member : members[member].font != FONT_LOW ? -1 : member == 0 ? 3 : 0;
        unsigned int code;

        for (code = 1; of >= 0 && code < CODES; code++) {
            const char *e = table_entry(&members[of], code);
            int bytes;

            if (e == NULL || (unsigned char)e[0] < 0x80) {
                continue;
            }
            count = with_character(out, count, room, port_utf8_character(e, (unsigned int)strlen(e), &bytes));
        }
    }
    return count;
}

int st_names_font_characters(int member, unsigned int *out, int room) {
    int count, i;

    if (st_names_load() != 0 || member < 0 || member >= MEMBERS) {
        return 0;
    }
    count = disc_characters(member, out, room);
    for (i = 0; i < port_pixel_glyph_count(); i++) {
        count = with_character(out, count, room, port_pixel_glyph_character(i));
    }
    return count;
}

void st_names_reset(void) {
    int i, j;

    if (members != NULL) {
        for (i = 0; i < MEMBERS; i++) {
            for (j = 0; j < MESSAGES; j++) {
                free(members[i].messages[j]);
            }
        }
        free(members);
        members = NULL;
    }
    for (i = 0; i < ST_NAMES_AREAS; i++) {
        free(areas[i]);
        areas[i] = NULL;
    }
    for (i = 0; i < ST_NAMES_WORLDS; i++) {
        free(worlds[i]);
        worlds[i] = NULL;
    }
    for (i = 0; i < ST_NAMES_CREATURES; i++) {
        free(creatures[i]);
        creatures[i] = NULL;
    }
    for (i = 0; i < ST_NAMES_ITEMS; i++) {
        free(items[i]);
        items[i] = NULL;
        free(descriptions[i]);
        descriptions[i] = NULL;
    }
    memset(ring_spells, 0, sizeof ring_spells);
    have_ring_spells = 0;
    unknown_glyphs = 0;
    loaded = 0;
}

int st_names_load_from(const unsigned char *stat_t, unsigned int size) {
    unsigned int count;
    int i, j;

    tables_init();
    st_names_reset();
    loaded = -1;
    if (size < 2 || (count = le16(stat_t)) < MEMBERS || 2 + (count + 1) * 2 > size) {
        return -1;
    }
    members = calloc(MEMBERS, sizeof *members);
    if (members == NULL) {
        return -1;
    }
    for (i = 0; i < MEMBERS; i++) {
        unsigned int first = le16(stat_t + 2 + i * 2) * 2048u;
        unsigned int end = le16(stat_t + 2 + (i + 1) * 2) * 2048u;

        if (first >= end || end > size || parse_member(&members[i], i, stat_t + first, end - first) != 0) {
            port_log("[names] STAT.T member %d is not a message table and font\n", i);
            st_names_reset();
            loaded = -1;
            return -1;
        }
    }
    /* the rings' spells: member 1's [u32 size][messages] [u32 size][TIM] is followed by [u32 size][36 words]
     * (menu_equip_open skips the first two blocks and copies the words) */
    {
        unsigned int first = le16(stat_t + 2 + 1 * 2) * 2048u, end = le16(stat_t + 2 + 2 * 2) * 2048u;
        unsigned int at = first + 4 + le32(stat_t + first);

        if (at + 4 <= end) {
            at += 4 + le32(stat_t + at);
        }
        if (at + 4 + ST_NAMES_RINGS * 4 <= end && le32(stat_t + at) >= ST_NAMES_RINGS * 4) {
            for (j = 0; j < ST_NAMES_RINGS; j++) {
                ring_spells[j] = le32(stat_t + at + 4 + j * 4);
            }
            have_ring_spells = 1;
        }
    }
    /* every message table whole (st_names_message): their own unknown codes are not counted */
    for (i = 0; i < MEMBERS; i++) {
        for (j = 0; j < MESSAGES; j++) {
            char text[MAX_TEXT];
            int unknown = 0;

            decode_message(&members[i], j, text, &unknown);
            members[i].messages[j] = dup_trimmed(text, strlen(text));
        }
    }
    /* (the names below decode again to count their unknown codes; then the text is the caller's again) */
    for (i = 0; i < ST_NAMES_AREAS; i++) {
        areas[i] = name_of(&members[0], 700 + i);
    }
    for (i = 0; i < 4; i++) {
        static const struct {
            int member, id;
        } shop_words[4] = { { 0, 105 }, { 3, 284 }, { 3, 285 }, { 0, 106 } };
        char *word = name_of(&members[shop_words[i].member], shop_words[i].id);

        free(areas[44 + i]);
        areas[44 + i] = word != NULL ? joined("SHOP (", word, ")") : NULL;
        free(word);
    }
    for (i = 0; i < ST_NAMES_WORLDS; i++) {
        worlds[i] = name_of(&members[0], 610 + i);
    }
    for (i = 0; i < ST_NAMES_CREATURES; i++) {
        creatures[i] = name_of(&members[2], i);
    }
    for (i = 0; i < ST_NAMES_ITEMS; i++) {
        items[i] = name_of(&members[3], i);
    }
    for (i = ST_NAMES_DESCRIBED_FIRST; i < ST_NAMES_ITEMS; i++) {
        descriptions[i] = text_of(&members[3], ST_NAMES_DESCRIPTIONS + i);
    }
    for (i = 0; i < MEMBERS; i++) {
        members[i].text = NULL;
        members[i].text_size = 0;
    }
    loaded = 1;
    return 0;
}

int st_names_load(void) {
    unsigned int lba, size, sectors, i;
    unsigned char raw[2340];
    unsigned char *buf;
    int result;

    if (loaded != 0) {
        return loaded == 1 ? 0 : -1;
    }
    loaded = -1;
    /* cd_archive_open's path (src/game/cd/cd_file.c) */
    if (port_disc_find("\\ST\\COM\\STAT.T", &lba, &size) != 0 || size == 0 || size > 4u << 20) {
        port_log("[names] no ST\\COM\\STAT.T on the disc\n");
        return -1;
    }
    sectors = (size + 2047) / 2048;
    buf = malloc(sectors * 2048);
    if (buf == NULL) {
        return -1;
    }
    for (i = 0; i < sectors; i++) {
        if (port_disc_read_raw(lba + i, raw) != 0) {
            free(buf);
            return -1;
        }
        memcpy(buf + i * 2048, raw + 12, 2048);
    }
    /* the members keep copies of what they need (the decoded text and the pictures' ink) */
    result = st_names_load_from(buf, sectors * 2048);
    free(buf);
    return result;
}

static int ready(void) {
    return loaded == 1 || (loaded == 0 && st_names_load() == 0);
}

void st_names_add_area(int area, const char *title) {
    if (area >= PORT_AREAS_FIRST && area < PORT_AREAS_ROOM) {
        free(added_areas[area - PORT_AREAS_FIRST]);
        added_areas[area - PORT_AREAS_FIRST] = strdup(title);
    }
}

const char *st_names_area(int area) {
    if (area >= PORT_AREAS_FIRST && area < PORT_AREAS_ROOM) {
        return added_areas[area - PORT_AREAS_FIRST];
    }
    return ready() && area >= 0 && area < ST_NAMES_AREAS ? areas[area] : NULL;
}

const char *st_names_world(int world) {
    return ready() && world >= 0 && world < ST_NAMES_WORLDS ? worlds[world] : NULL;
}

const char *st_names_creature(int kind) {
    return ready() && kind >= 0 && kind < ST_NAMES_CREATURES ? creatures[kind] : NULL;
}

int st_names_add_item(int like, const char *name, const char *description, int spells) {
    AddedItem *item = &added_items[added_count];

    if (added_count >= PORT_ITEMS_ROOM - PORT_ITEMS_FIRST) {
        return 0;
    }
    item->like = like;
    item->spells = spells;
    item->name = name[0] != 0 ? strdup(name) : NULL;
    item->description = description[0] != 0 ? strdup(description) : NULL;
    added_count++;
    return 1;
}

static const AddedItem *added_item(int item) {
    return item >= PORT_ITEMS_FIRST && item - PORT_ITEMS_FIRST < added_count ? &added_items[item - PORT_ITEMS_FIRST] : NULL;
}

const char *st_names_item(int item) {
    const AddedItem *added = added_item(item);

    if (added != NULL) {
        return added->name != NULL ? added->name : st_names_item(added->like);
    }
    return ready() && item >= 0 && item < ST_NAMES_ITEMS ? items[item] : NULL;
}

const char *st_names_item_description(int item) {
    const AddedItem *added = added_item(item);

    if (added != NULL) {
        return added->description != NULL ? added->description : st_names_item_description(added->like);
    }
    return ready() && item >= ST_NAMES_DESCRIBED_FIRST && item < ST_NAMES_ITEMS ? descriptions[item] : NULL;
}

int st_names_add_spell(int like, const char *name) {
    AddedSpell *spell = &added_spells[added_spell_count];

    if (added_spell_count >= PORT_MAGIC_ROOM - PORT_MAGIC_FIRST) {
        return 0;
    }
    spell->like = like;
    spell->name = name[0] != 0 ? strdup(name) : NULL;
    added_spell_count++;
    return 1;
}

const char *st_names_spell(int spell) {
    if (spell >= PORT_MAGIC_FIRST && spell - PORT_MAGIC_FIRST < added_spell_count) {
        const AddedSpell *added = &added_spells[spell - PORT_MAGIC_FIRST];

        return added->name != NULL ? added->name : st_names_spell(added->like);
    }
    return st_names_message(0, st_names_spell_message(spell));
}

int st_names_ring_spells(int item) {
    const AddedItem *added = added_item(item);

    if (added != NULL) {
        return added->spells >= 0 ? added->spells : st_names_ring_spells(added->like);
    }
    if (!ready() || !have_ring_spells || item < ST_NAMES_FIRST_RING || item >= ST_NAMES_FIRST_RING + ST_NAMES_RINGS) {
        return -1;
    }
    return (int)(ring_spells[item - ST_NAMES_FIRST_RING] & ST_NAMES_SPELL_BITS);
}

const char *st_names_message(int member, int id) {
    return ready() && member >= 0 && member < MEMBERS && id >= 0 && id < MESSAGES ? members[member].messages[id] : NULL;
}

int st_names_unknown_glyphs(void) {
    return ready() ? unknown_glyphs : -1;
}

/* ---- The tables against the pictures ----------------------------------------------------------- */

#define SHAPE_W 8
#define SHAPE_H 10

/* code's ink scaled from its bounding box to SHAPE_W x SHAPE_H (4x4 samples a point); 0 if blank */
static int glyph_shape(const Member *m, unsigned int code, float out[SHAPE_W * SHAPE_H]) {
    int u, v, w, h, x, y, x0 = 99, y0 = 99, x1 = -1, y1 = -1, gx, gy, sx, sy;

    glyph_cell(m->font, code, &u, &v, &w, &h);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            if (ink_at(m, u + x, v + y)) {
                x0 = x < x0 ? x : x0;
                y0 = y < y0 ? y : y0;
                x1 = x > x1 ? x : x1;
                y1 = y > y1 ? y : y1;
            }
        }
    }
    if (x1 < 0) {
        return 0;
    }
    for (gy = 0; gy < SHAPE_H; gy++) {
        for (gx = 0; gx < SHAPE_W; gx++) {
            int hits = 0;

            for (sy = 0; sy < 4; sy++) {
                for (sx = 0; sx < 4; sx++) {
                    int px = x0 + (int)((gx + (sx + 0.5f) / 4) * (x1 - x0 + 1) / SHAPE_W);
                    int py = y0 + (int)((gy + (sy + 0.5f) / 4) * (y1 - y0 + 1) / SHAPE_H);

                    hits += ink_at(m, u + px, v + py);
                }
            }
            out[gy * SHAPE_W + gx] = hits / 16.0f;
        }
    }
    return 1;
}

static float shape_distance(const float *a, const float *b) {
    float d = 0;
    int i;

    for (i = 0; i < SHAPE_W * SHAPE_H; i++) {
        d += (a[i] - b[i]) * (a[i] - b[i]);
    }
    return d;
}

/* the code the table gives `c` (a one-byte entry) at or after `from`, or -1 */
static int code_of(const Member *m, char c, unsigned int from) {
    unsigned int n = m->font == FONT_LOW ? LOW_CODES : HIGH_CODES;
    unsigned int code;

    for (code = from; code < n; code++) {
        const char *e = table_entry(m, code);

        if (e != NULL && e[0] == c && e[1] == '\0') {
            return (int)code;
        }
    }
    return -1;
}

typedef struct {
    const char *name;
    const Member *m;
    int first; /* the code of the run's first character */
} ShapeRun;

/* 1 if run a's characters look most like run b's at the table's alignment (no shift of 1..3 does better) */
static int runs_line_up(const ShapeRun *a, const ShapeRun *b, int length, char *line, size_t line_size) {
    float mean[7], nearest = 0;
    int k, i, ok = 1;

    for (k = -3; k <= 3; k++) {
        float sum = 0;
        int pairs = 0;

        for (i = 0; i < length; i++) {
            float sa[SHAPE_W * SHAPE_H], sb[SHAPE_W * SHAPE_H];
            int j = i + k;

            if (j < 0 || j >= length) {
                continue;
            }
            if (glyph_shape(a->m, (unsigned int)(a->first + i), sa) && glyph_shape(b->m, (unsigned int)(b->first + j), sb)) {
                sum += shape_distance(sa, sb);
            } else {
                sum += SHAPE_W * SHAPE_H; /* a blank cell: as far as can be */
            }
            pairs++;
        }
        mean[k + 3] = sum / pairs;
    }
    for (k = 0; k < 7; k++) {
        if (k == 3) {
            continue;
        }
        if (nearest == 0 || mean[k] < nearest) {
            nearest = mean[k];
        }
        /* the table's place must be clearly nearer than every shift */
        if (mean[3] * 1.5f >= mean[k]) {
            ok = 0;
        }
    }
    snprintf(line, line_size, "%s / %s: distance %.2f at the table's place, %.2f at the nearest shift: %s\n", a->name,
            b->name, mean[3], nearest, ok ? "lines up" : "OFF");
    return ok;
}

int st_names_check_tables(char *report, unsigned int report_size) {
    const Member *low, *high;
    int off = 0, set, a, b;
    size_t used = 0;
    const int narrowest = is_japanese() ? 1 : 0; /* (the Japanese pages' font has no half-width letters) */

    if (!ready()) {
        return -1;
    }
    low = &members[0];
    high = &members[2];
    if (report != NULL && report_size > 0) {
        report[0] = '\0';
    }
    for (set = 0; set < 2; set++) {
        char first = set == 0 ? 'A' : '0';
        int length = set == 0 ? 26 : 10;
        ShapeRun runs[3] = {
            { set == 0 ? "letters, half width" : "digits, half width", low, code_of(low, first, 0) },
            { set == 0 ? "letters, full width" : "digits, full width", low, code_of(low, first, 64) },
            { set == 0 ? "letters, 640x240 font" : "digits, 640x240 font", high, code_of(high, first, 4) },
        };

        for (a = set == 0 ? narrowest : 0; a < 3; a++) {
            for (b = a + 1; b < 3; b++) {
                char line[256];

                if (runs[a].first < 0 || runs[b].first < 0) {
                    snprintf(line, sizeof line, "%s / %s: not in the tables: OFF\n", runs[a].name, runs[b].name);
                    off++;
                } else if (!runs_line_up(&runs[a], &runs[b], length, line, sizeof line)) {
                    off++;
                }
                if (report != NULL && used + strlen(line) < report_size) {
                    memcpy(report + used, line, strlen(line) + 1);
                    used += strlen(line);
                }
            }
        }
    }
    return off;
}

/* ---- The list ---------------------------------------------------------------------------------- */

static void dump_list(FILE *f, const char *title, char **names, int count) {
    int i;

    fprintf(f, "\n[%s]\n", title);
    for (i = 0; i < count; i++) {
        fprintf(f, "%d\t%s\n", i, names[i] != NULL ? names[i] : "");
    }
}

int st_names_dump(const char *path) {
    char report[2048];
    FILE *f;
    int off;

    if (!ready()) {
        return -1;
    }
    off = st_names_check_tables(report, sizeof report);
    f = fopen(path, "wb");
    if (f == NULL) {
        port_log("[names] cannot write %s\n", path);
        return -1;
    }
    fprintf(f, "# The game's names, decoded from \\ST\\COM\\STAT.T on the disc (port/platform/names.c)\n");
    fprintf(f, "# glyph codes no table decodes: %d (shown as {code})\n", unknown_glyphs);
    fprintf(f, "# the glyph tables against the fonts' pictures: %d of 6 runs off\n", off);
    fprintf(f, "%s", report);
    dump_list(f, "areas", areas, ST_NAMES_AREAS);
    dump_list(f, "worlds", worlds, ST_NAMES_WORLDS);
    dump_list(f, "creatures", creatures, ST_NAMES_CREATURES);
    dump_list(f, "items", items, ST_NAMES_ITEMS);
    dump_list(f, "item descriptions", descriptions, ST_NAMES_ITEMS);
    if (have_ring_spells) {
        int i, k;

        fprintf(f, "\n[ring spells]\n");
        for (i = 0; i < ST_NAMES_RINGS; i++) {
            fprintf(f, "%d\t0x%05x\t", ST_NAMES_FIRST_RING + i, ring_spells[i]);
            for (k = 0; k < ST_NAMES_SPELLS; k++) {
                if (ring_spells[i] >> k & 1) {
                    fprintf(f, " %d", k);
                }
            }
            fprintf(f, "\n");
        }
    }
    if (fclose(f) != 0) {
        return -1;
    }
    return 0;
}
