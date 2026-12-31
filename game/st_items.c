/*
 * The mods' items in the game's tables (port/include/port/items.h has what they are): the flags of the models a frame
 * needs, pictures on the use page, archives longer than their table's sector, and what a save keeps of them. A save's
 * image is the PlayStation's, with room for the disc's items: the mods' are taken out of it as it is made, and put back
 * in the game when it is read, by name.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/area/area_ids.h>
#include <game/cd/cd.h>
#include <game/core/data.h>
#include <game/world/vis.h>
#include <game/save/save.h>
#include <game/item/item.h>
#include <game/menu/menu.h>
#include <game/ui/text.h>
#include <game/item/item_ids.h>
#include <game/player/player.h>
#include <port/item_hooks.h>
#include <port/items.h>
#include <port/magic.h>
#include <port/area_room.h>
#include <port/areas.h>

#include "release_text.h"

#define BIT_WORD(id) ((id) / 32)
#define BIT_OF(id) (1u << ((id) % 32))
#define DROPS_EACH 16 /* on the ground: entries 32 to 47 by creatures, 48 to 63 by the player */

unsigned char port_item_model_flags[ITEM_MODEL_ROOM + 4];

void port_hook_use_item_picture(int item, unsigned int **picture) {
    const unsigned int *own = port_item_use_picture(item);

    if (own != NULL) {
        *picture = (unsigned int *)own; /* (read only: LoadImage copies it) */
    }
}

void port_hook_equip_info_words(int item) {
    const int x = 16, y = 152; /* (under its name, where the disc's pictures have theirs) */
    const unsigned short *words = port_item_text(item, PORT_ITEM_DESCRIPTION, PORT_ITEM_FONT_WIDE);

    release_lay_word_grid(RELEASE_ITEM_WORDS_X, RELEASE_ITEM_WORDS_Y, RELEASE_ITEM_WORDS_ROWS);
    if (words != NULL) {
        ui_draw_text((u16 *)words, x, y, &MENU_SCRATCH->style[0]);
    }
}

/* ---- Archives of more files than the 1023 a sector's table can name ---- */

#define ARCHIVES 9
#define ARCHIVE_ROOM 17000 /* files: the pictures of all the items there can be (port/mods/mods.cpp, add_item_icons) */
static u16 long_tables[ARCHIVES][ARCHIVE_ROOM];

void port_hook_archive_opened(int archive, const char *name) {
    if (archive < ARCHIVES && port_disc_long_table(name, long_tables[archive], ARCHIVE_ROOM) > 0) {
        cd_state.archives[archive].sectors = long_tables[archive];
    }
}

/* ---- Saves ---- */

static int is_magic_slot(int slot) {
    return slot == EQUIP_SLOT_RIGHT_MAGIC || slot == EQUIP_SLOT_LEFT_MAGIC;
}

static void keep(PortKeptKind kind, int item, const int *numbers, int count) {
    PortKeptItem kept = { kind, item, { 0 } };
    int i;

    for (i = 0; i < count; i++) {
        kept.numbers[i] = numbers[i];
    }
    port_items_keep(&kept);
}

static void keep_carried(void) {
    int id;

    for (id = PORT_ITEMS_FIRST; id < port_items_limit(); id++) {
        int numbers[5];

        numbers[0] = inventory.counts[id].count;
        numbers[1] = inventory.counts[id].in_bag;
        numbers[2] = vis_table_c.types[id].durability;
        numbers[3] = (vis_table_c.collected_bits[BIT_WORD(id)] & BIT_OF(id)) != 0;
        numbers[4] = (vis_table_c.placed_bits[BIT_WORD(id)] & BIT_OF(id)) != 0;
        if (numbers[0] != 0 || numbers[3] != 0 || numbers[4] != 0) {
            keep(PORT_KEPT_CARRIED, id, numbers, 5);
        }
    }
}

static void take_out_worn(StSaveData *save) {
    int slot;

    for (slot = 0; slot < EQUIP_SLOTS; slot++) {
        const int worn = save->versus.equipment[slot];

        if (is_magic_slot(slot) ? port_magic_is_new(worn) : port_item_is_new(worn)) {
            keep(is_magic_slot(slot) ? PORT_KEPT_MAGIC : PORT_KEPT_WORN, worn, &slot, 1);
            save->versus.equipment[slot] = EQUIP_NONE;
        }
    }
}

/* One of the two lists of dropped items, closed up over those taken out of it */
static void take_out_ground(StSaveData *save, int list) {
    StSaveGroundItem *items = &save->ground_items[(u32)list * DROPS_EACH];
    int count = save->ground_item_counts[list];
    int left = 0;
    int i;

    for (i = 0; i < count && i < DROPS_EACH; i++) {
        const StSaveGroundItem *from = &items[i];

        if (port_item_is_new(from->item)) {
            const int numbers[10] = { list, from->block, from->position[0], from->position[1], from->position[2],
                from->rotation[0], from->rotation[1], from->rotation[2], from->state, from->area };

            keep(PORT_KEPT_GROUND, from->item, numbers, 10);
        } else {
            items[left++] = *from;
        }
    }
    save->ground_item_counts[list] = (u8)left;
}

static void take_out_shop(StSaveData *save) {
    int place;

    for (place = 0; place < (int)(sizeof save->shop_ids / sizeof save->shop_ids[0]); place++) {
        if (port_item_is_new(save->shop_ids[place])) {
            const int numbers[2] = { place, save->shop_stock[place] };

            keep(PORT_KEPT_SHOP, save->shop_ids[place], numbers, 2);
            save->shop_ids[place] = 0;
            save->shop_stock[place] = 0; /* (nothing is sold there) */
        }
    }
}

void port_hook_save_packed(void *image) {
    StSaveData *save = (StSaveData *)image;
    int i;

    /* (two bytes more than the disc's items have, which on the PlayStation were the first shop's) */
    for (i = ITEM_TYPES; i < (int)sizeof save->versus.inventory_counts; i++) {
        save->versus.inventory_counts[i] = 0;
    }
    port_items_keep_none();
    keep_carried();
    take_out_worn(save);
    take_out_ground(save, 0);
    take_out_ground(save, 1);
    take_out_shop(save);
    port_area_room_save_packed();
    port_new_areas_save_packed();
}

static void forget_new_items(void) {
    int i;

    for (i = ITEM_TYPES; i < ITEM_ROOM; i++) {
        inventory.counts[i].count = 0;
        inventory.counts[i].in_bag = 0;
    }
    for (i = PORT_ITEMS_FIRST; i < port_items_limit(); i++) {
        vis_table_c.types[i].durability = (u8)port_item_durability(i);
    }
    for (i = PORT_ITEMS_FIRST / 32; i < ITEM_COLLECTED_WORDS; i++) {
        vis_table_c.collected_bits[i] = 0;
        vis_table_c.placed_bits[i] = 0;
    }
}

static void put_carried(const PortKeptItem *kept) {
    const int most = 99;
    const int count = kept->numbers[0];
    ItemType *type = &vis_table_c.types[kept->item];

    inventory.counts[kept->item].count = count < 0 ? 0 : count > most ? most : count;
    inventory.counts[kept->item].in_bag = kept->numbers[1] != 0;
    if (kept->numbers[2] >= 0 && kept->numbers[2] <= type->max_durability) {
        type->durability = (u8)kept->numbers[2];
    }
    if (kept->numbers[3] != 0) {
        vis_table_c.collected_bits[BIT_WORD(kept->item)] |= BIT_OF(kept->item);
        viewer.items_found += ITEM_IS_GEAR(kept->item) ? 1 : 0;
    }
    if (kept->numbers[4] != 0) {
        vis_table_c.placed_bits[BIT_WORD(kept->item)] |= BIT_OF(kept->item);
    }
}

static void put_worn(const PortKeptItem *kept) {
    const int slot = kept->numbers[0];

    if (slot >= 0 && slot < EQUIP_SLOTS && !is_magic_slot(slot) && viewer.equipment[slot] == EQUIP_NONE) {
        viewer.equipment[slot] = (u16)kept->item;
    }
}

static void put_magic(const PortKeptItem *kept) {
    const int slot = kept->numbers[0];

    if (is_magic_slot(slot) && viewer.equipment[slot] == EQUIP_NONE) {
        viewer.equipment[slot] = (u16)kept->item;
    }
}

static void put_ground(const PortKeptItem *kept) {
    const int *numbers = kept->numbers;
    GroundItem *entry;
    u8 *count;

    if (numbers[0] < 0 || numbers[0] > 1 || numbers[1] < 0 || numbers[1] >= 512 || numbers[9] < 0 || numbers[9] >= AREA_ROOM) {
        return;
    }
    count = &vis_table_c.ground_item_counts[2 + numbers[0]];
    if (*count >= DROPS_EACH) {
        return;
    }
    entry = &vis_table_c.entries[32 + numbers[0] * DROPS_EACH + *count];
    (*count)++;
    entry->item = (u16)kept->item;
    entry->block = (u16)numbers[1];
    entry->position.vx = numbers[2];
    entry->position.vy = numbers[3];
    entry->position.vz = numbers[4];
    entry->rotation.vx = (s16)numbers[5];
    entry->rotation.vy = (s16)numbers[6];
    entry->rotation.vz = (s16)numbers[7];
    entry->state = numbers[8] == GROUND_ITEM_FALLING ? GROUND_ITEM_FALLING : GROUND_ITEM_RESTING;
    entry->area = (u8)numbers[9];
    entry->anim_slot.slot = NULL;
    entry->item_flags = vis_table_c.types[kept->item].flags;
    entry->prev_state = 0;
    entry->draw_flags = 0;
    entry->bounces = 0;
    entry->vertical_speed = 0;
    entry->depth_bias = (s8)vis_table_c.types[kept->item].ground_depth_bias;
}

static void put_shop(const PortKeptItem *kept) {
    const int place = kept->numbers[0];

    if (place >= 0 && place < (int)(sizeof inventory.shop_ids / sizeof inventory.shop_ids[0]) && kept->numbers[1] >= 0 &&
            kept->numbers[1] <= 0xff) {
        inventory.shop_ids[place] = (u16)kept->item;
        inventory.shop_stock[place] = (u8)kept->numbers[1];
    }
}

void port_hook_save_unpacked(void) {
    static void (*const put[PORT_KEPT_KINDS])(const PortKeptItem *) = { put_carried, put_worn, put_ground, put_shop,
        put_magic };
    PortKeptItem kept;
    int i;

    forget_new_items();
    for (i = 0; port_items_kept(i, &kept) != 0; i++) {
        put[kept.kind](&kept);
    }
    port_new_areas_save_unpacked();
    port_area_room_save_unpacked();
}
