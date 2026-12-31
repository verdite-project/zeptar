/* Item Categories: every usable item of the disc in its category, and the names in the font's codes */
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

static void test_names(void) {
    const unsigned short want[] = { 43, 37, 57, 51, 32, 33, 0xffff }; /* KEYS, a space, A */
    unsigned short codes[16];
    int i;

    port_menu_font_codes("KEYS A", codes, 16);
    CHECK(memcmp(codes, want, sizeof want) == 0, "the codes of KEYS A");
    memset(codes, 0x55, sizeof codes);
    port_menu_font_codes("KEYS", codes, 3);
    CHECK(codes[0] == 43 && codes[1] == 37 && codes[2] == 0xffff && codes[3] == 0x5555, "cut to its room");
    port_menu_font_codes("KEYS", codes, 1);
    CHECK(codes[0] == 0xffff, "room for the end alone");
    for (i = 0; i < PORT_ITEM_CATEGORIES; i++) {
        const char *name = port_item_category_name((PortItemCategory)i);

        /* 7 pixels a letter, from x 32 to the count at 274 */
        CHECK(name != NULL && name[0] != 0 && strlen(name) * 7 <= 274 - 32, "category %d's name", i);
        CHECK(strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ ") == strlen(name), "\"%s\"", name);
    }
}

int main(void) {
    test_categories();
    test_names();
    printf("item categories: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
