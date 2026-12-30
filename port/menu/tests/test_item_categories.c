/* Item Categories: every usable item of the disc in its category, and the words in the font's codes */
#include <stdio.h>
#include <string.h>

#include <port/item_categories.h>

static int failures;

#define CHECK(ok, ...)                                                                                                 \
    do {                                                                                                               \
        if (!(ok)) {                                                                                                   \
            printf("FAIL line %d: ", __LINE__);                                                                        \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void test_categories(void) {
    /* (docs/NAMES.md: the disc's names; the ids between are blanks) */
    static const struct {
        int first, last;
        PortItemCategory category;
    } items[] = {
        { 268, 270, PORT_ITEMS_TRAVEL }, { 272, 280, PORT_ITEMS_KEYS }, { 284, 288, PORT_ITEMS_CURES },
        { 290, 296, PORT_ITEMS_WARDS }, { 297, 301, PORT_ITEMS_SPECIAL }, { 302, 302, PORT_ITEMS_CURES },
        { 303, 303, PORT_ITEMS_KEYS }, { 304, 304, PORT_ITEMS_SPECIAL }, { 305, 305, PORT_ITEMS_KEYS },
        { 310, 313, PORT_ITEMS_SPECIAL },
    };
    unsigned int i;
    int item;

    for (i = 0; i < sizeof items / sizeof items[0]; i++) {
        for (item = items[i].first; item <= items[i].last; item++) {
            CHECK(port_item_category(item) == items[i].category, "item %d in category %d", item,
                port_item_category(item));
        }
    }
    /* never out of the page's rows, whatever the number */
    for (item = -1; item < 20000; item++) {
        CHECK((unsigned)port_item_category(item) < PORT_ITEM_CATEGORIES, "item %d", item);
    }
}

static void test_words(void) {
    const unsigned short want[] = { 43, 37, 57, 51, 17, 32, 16, 0xffff }; /* KEYS, a space and a full stop */
    unsigned short codes[64];
    int i, k;

    port_menu_font_codes("KEYS, .", codes, 64);
    CHECK(memcmp(codes, want, sizeof want) == 0, "the codes of KEYS, .");
    memset(codes, 0x55, sizeof codes);
    port_menu_font_codes("KEYS", codes, 3);
    CHECK(codes[0] == 43 && codes[1] == 37 && codes[2] == 0xffff && codes[3] == 0x5555, "cut to its room");
    port_menu_font_codes("KEYS", codes, 1);
    CHECK(codes[0] == 0xffff, "room for the end alone");
    for (i = 0; i < PORT_ITEM_CATEGORIES; i++) {
        const PortItemCategory category = (PortItemCategory)i;
        const char *words[2] = { port_item_category_name(category), port_item_category_description(category) };

        /* the page: 7 pixels a letter, from x 32 to the count (274) and to the frame (304) */
        CHECK(words[0] != NULL && strlen(words[0]) * 7 <= 274 - 32, "category %d's name", i);
        CHECK(words[1] != NULL && strlen(words[1]) * 7 <= 304 - 32, "category %d's description", i);
        for (k = 0; k < 2; k++) {
            CHECK(strspn(words[k], "ABCDEFGHIJKLMNOPQRSTUVWXYZ ,.") == strlen(words[k]), "\"%s\"", words[k]);
        }
    }
}

int main(void) {
    test_categories();
    test_words();
    printf("item categories: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
