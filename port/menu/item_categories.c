/* What is in which category (port/include/port/item_categories.h) */
#include <port/item_categories.h>

#define NAMES_END 0xffff
#define SPACE 32

/* the disc's usable items, 268 to 313: runs of ids, the last run that starts at or before an id has it */
static const struct {
    short first;
    unsigned char category;
} runs[] = {
    { 268, PORT_ITEMS_TRAVEL },  /* TORCH, LAMP, SACRED FEATHER */
    { 271, PORT_ITEMS_KEYS },    /* FIERY KEY .. IRON KEY */
    { 284, PORT_ITEMS_CURES },   /* HEALING POTION .. DIVINE SYMBOL */
    { 289, PORT_ITEMS_WARDS },   /* EVIL EYE .. SPIRIT BOOK */
    { 297, PORT_ITEMS_SPECIAL }, /* SEALED SWORD STONE, YOUNG DRAGON GEM, PITCHER OF NADYA */
    { 302, PORT_ITEMS_CURES },   /* DORADO'S ASHES */
    { 303, PORT_ITEMS_KEYS },    /* SPIRIT KEY */
    { 304, PORT_ITEMS_SPECIAL }, /* BLUE CRYSTAL */
    { 305, PORT_ITEMS_KEYS },    /* FLAMING KEY */
    { 306, PORT_ITEMS_SPECIAL }, /* SOUL POD */
};

static const struct {
    const char *name, *description;
} words[PORT_ITEM_CATEGORIES] = {
    [PORT_ITEMS_CURES] = { "POTIONS AND CURES", "RESTORE HEALTH, MAGIC AND EQUIPMENT" },
    [PORT_ITEMS_WARDS] = { "WARDS AND BOOSTS", "PROTECT OR STRENGTHEN FOR A TIME" },
    [PORT_ITEMS_TRAVEL] = { "LIGHT AND TRAVEL", "LIGHT THE WAY OR TAKE YOU BACK" },
    [PORT_ITEMS_KEYS] = { "KEYS", "OPEN LOCKED DOORS" },
    [PORT_ITEMS_SPECIAL] = { "SPECIAL ITEMS", "SOUL PODS, STONES AND RELICS" },
};

PortItemCategory port_item_category(int like) {
    PortItemCategory category = PORT_ITEMS_SPECIAL;
    unsigned int i;

    for (i = 0; i < sizeof runs / sizeof runs[0] && runs[i].first <= like; i++) {
        category = (PortItemCategory)runs[i].category;
    }
    return category;
}

const char *port_item_category_name(PortItemCategory category) {
    return words[category].name;
}

const char *port_item_category_description(PortItemCategory category) {
    return words[category].description;
}

/* (the runs of port/platform/names.c's low_runs that the words need) */
static unsigned short glyph_code(char c) {
    return c >= 'A' && c <= 'Z' ? (unsigned short)(33 + (c - 'A')) : c == '.' ? 16 : c == ',' ? 17 : SPACE;
}

void port_menu_font_codes(const char *text, unsigned short *codes, int room) {
    int i;

    if (room <= 0) {
        return;
    }
    for (i = 0; text[i] != 0 && i + 1 < room; i++) {
        codes[i] = glyph_code(text[i]);
    }
    codes[i] = NAMES_END;
}
