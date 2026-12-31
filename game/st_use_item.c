/*
 * Potion items first (settings key potions_first): the pause menu's item use page lists
 * the usable items held in item id order, which puts the healing and magic potions among the rest. With the setting
 * on they are moved to the top, healing then magic, the others keeping their order. The hook runs once the list is
 * made and before the first rows' icons load (src/game/menu/use_item.c, menu_use_item_run), so the page's icons,
 * names and cursor all follow the list. With Item Categories it lists one category (game/st_item_categories.c).
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <game/menu/menu.h>

#include <port/gameplay.h>
#include <port/item_categories.h>

#define HEALING_POTION 284 /* what FDAT_452 trades for (SHOP_MODE_TRADE_HEALING_POTION) */
#define MAGIC_POTION 285   /* what FDAT_462 trades for (SHOP_MODE_TRADE_MAGIC_POTION) */

/* moves item `id` to entries[at], those between down one; 1 when the list holds it */
static int bring_up(short *entries, int count, int at, int id) {
    int i;

    for (i = at; i < count; i++) {
        if (entries[i] == id) {
            for (; i > at; i--) {
                entries[i] = entries[i - 1];
            }
            entries[at] = (short)id;
            return 1;
        }
    }
    return 0;
}

void port_hook_use_item_listed(short *entries, int count) {
    int at = 0;

    count = st_item_categories_listed(entries, count);
    MENU_SCRATCH->state.page_list.count = (s16)count; /* (the page reads it after this) */
    if (!port_potions_first_enabled()) {
        return;
    }
    at += bring_up(entries, count, at, HEALING_POTION);
    bring_up(entries, count, at, MAGIC_POTION);
}
