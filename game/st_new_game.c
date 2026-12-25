/*
 * A mod's beginning of the game (port/include/port/new_game.h), put over the game's own in the moment before anything of it is
 * loaded: game_load_start_file has set the first area, and loads the models of what is worn next.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <kf/lib/countof.h>
#include <kf/lib/port_items.h>
#include <game/core/data.h>
#include <game/core/memory.h>
#include <game/item/item_ids.h>
#include <game/menu/menu.h>
#include <game/player/equip_slots.h>
#include <game/player/player.h>
#include <game/world/vis.h>
#include <port/areas.h>
#include <port/new_game.h>
#include "st_gear.h"
#include "st_new_game_plus.h"

#define EYES 1600

static void put_player(const PortNewGame *start) {
    const int eye = start->feet[1] - EYES;

    area_state.loaded_area = area_state.loaded_world = area_state.loaded_images = area_state.loaded_sound_bank = area_state.unk8 =
        area_state.area = (u8)start->area;
    viewer.position.vx = start->feet[0];
    viewer.position.vy = eye;
    viewer.position.vz = start->feet[2];
    viewer.view_rot.vy = (s16)start->heading;
    viewer.save_point.area = (u8)start->area;
    viewer.save_point.x = (u8)(start->feet[0] >> 12);
    viewer.save_point.y = (u8)(eye >> 12);
    viewer.save_point.z = (u8)(start->feet[2] >> 12);
    viewer.save_point.dx = (s16)(start->feet[0] & 0xfff);
    viewer.save_point.dy = (s16)(eye & 0xfff);
    viewer.save_point.dz = (s16)(start->feet[2] & 0xfff);
    viewer.save_point.yaw = (u16)start->heading;
}

static void wear(int item) {
    const int slot = st_gear_empty_slot(item);

    if (slot != ST_GEAR_ANY_PLACE) {
        viewer.equipment[slot] = (u16)item;
        if (slot == EQUIP_SLOT_GLOVES) {
            viewer.equipment[EQUIP_SLOT_GLOVES_MIRROR] = (u16)item;
        }
    }
}

static void give_only(const PortStartItem *items, int count) {
    int i;

    for (i = 0; i < ITEM_LIMIT; i++) {
        inventory.counts[i].count = 0;
    }
    for (i = 0; i < EQUIP_SLOTS; i++) {
        viewer.equipment[i] = EQUIP_NONE;
    }
    fill_words(vis_table_c.collected_bits, 0, WORD_COUNT(vis_table_c.collected_bits));
    viewer.items_found = 0;
    for (i = 0; i < count; i++) {
        inventory.counts[items[i].item].count = items[i].count;
        if (ITEM_IS_GEAR(items[i].item)) {
            vis_table_c.collected_bits[items[i].item / 32] |= 1u << (items[i].item % 32);
            viewer.items_found++;
        }
        if (items[i].is_worn) {
            wear(items[i].item);
        }
    }
}

static void mod_start(void) {
    const PortNewGame *start = port_new_game();
    int i;

    if (start == NULL) {
        return;
    }
    port_new_areas_light();
    if (start->area != PORT_START_AS_IT_IS) {
        put_player(start);
    }
    if (start->has_items) {
        give_only(start->items, start->item_count);
    }
    for (i = 0; i < ATTRIBUTES; i++) {
        if (start->attributes[i] != PORT_START_AS_IT_IS) {
            viewer.base_attributes[i] = (u16)start->attributes[i];
        }
    }
    for (i = 0; i < 2; i++) {
        const int ring = i == 0 ? EQUIP_SLOT_RIGHT_RING : EQUIP_SLOT_LEFT_RING;

        if (start->magic[i] != PORT_START_AS_IT_IS && viewer.equipment[ring] != EQUIP_NONE) {
            viewer.equipment[i == 0 ? EQUIP_SLOT_RIGHT_MAGIC : EQUIP_SLOT_LEFT_MAGIC] = (u16)start->magic[i];
        }
    }
    game_progress.event_flags.word |= start->flags;
    player_recalc_stats();
    viewer.hp = viewer.max_hp;
    viewer.mp = viewer.max_mp;
}

void port_hook_start_given(void) {
    mod_start();
    st_new_game_plus_start();
}
