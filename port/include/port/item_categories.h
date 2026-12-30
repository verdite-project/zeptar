/*
 * Item Categories (settings key item_categories, docs/GAMEPLAY.md; Holyland's row of that name): the pause menu's USE
 * ITEM lists the kinds of items the player has first, then the chosen kind's items on the game's own page.
 *
 * What is in which category, its words and the cut of a list are here (port/menu/item_categories.c: no state, no
 * game headers); the page is game/st_item_categories.c. Safe to include from game code.
 */
#ifndef PORT_ITEM_CATEGORIES_H
#define PORT_ITEM_CATEGORIES_H

#ifdef __cplusplus
extern "C" {
#endif

/* in the order the page lists them; as many as it has rows, so it never scrolls */
typedef enum {
    PORT_ITEMS_CURES,   /* the potions, the cures, what mends equipment */
    PORT_ITEMS_WARDS,   /* those that last for a time */
    PORT_ITEMS_TRAVEL,  /* the lights and the way back to the save point */
    PORT_ITEMS_KEYS,
    PORT_ITEMS_SPECIAL, /* Soul Pods, and the things one place asks for */
    PORT_ITEM_CATEGORIES
} PortItemCategory;

/* of an item of the disc (port_item_like(id) of a mod's) */
PortItemCategory port_item_category(int like);
/* The menus' words for it, in capitals: the game's fonts have no others */
const char *port_item_category_name(PortItemCategory category);
const char *port_item_category_description(PortItemCategory category);

/* `text` in the glyph codes of the 320-wide pages' font (STAT.T members 0 and 3), ended by 0xffff, cut to `room` codes
 * with the end; a character the font does not have is a space */
void port_menu_font_codes(const char *text, unsigned short *codes, int room);

/* render_settings.item_categories (port/render/render.c) */
int port_item_categories_enabled(void);
/* (game/st_item_categories.c) takes the items of other categories out of the page's list as it is made, when the page
 * was opened from a category; the number left */
int st_item_categories_listed(short *entries, int count);

#ifdef __cplusplus
}
#endif

#endif
