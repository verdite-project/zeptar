/*
 * New Game+ (docs/SAVE_STATES.md, "New Game+"): the title's NEW GAME as it is, then, before anything of it is loaded, what the
 * player brings from the cleared save chosen on the Load screen. Everything else is a new game's, as nothing of the save
 * but the parts below is read.
 */
#include <kf/lib/countof.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/input/pad.h>
#include <game/item/item_ids.h>
#include <game/menu/menu.h>
#include <game/player/player.h>
#include <game/save/save.h>
#include <game/world/vis.h>
#include <kf/lib/port_items.h>
#include <port/saves.h>
#include "st_new_game_plus.h"

#define CYCLE_BITS (~0u << PORT_NEW_GAME_PLUS_SHIFT) /* of event_flags2: the game's own flags end at bit 17 */
#define COUNT_MOST 99
#define COUNT_MASK 0x7f

/* The items the story runs on would open or break parts of it, and the Soul Pods would go round the stats' reset */
static int is_brought(int item) {
    if (item < ITEM_CUNES) {
        return 1;
    }
    switch (item) {
    case ITEM_CUNES:
    case 268: /* torch */
    case 269: /* lamp */
    case ITEM_SACRED_FEATHER:
    case 302: /* Dorado's ashes */
        return 1;
    default: /* (272 to 280 keys; 297 to 301 and 303 to 305 the story's; 310 to 313 Soul Pods) */
        return item >= 284 && item <= 296; /* potions, cures and the other things that are used up */
    }
}

/* Gear brought is collected already, so it lies nowhere, drops from nothing and is in no shop. Gear the save had once and
 * has no more, however it went, is not: it can be found again */
static void bring_gear(int item, int is_in_bag, int durability) {
    if (inventory.counts[item].count != 0) {
        return; /* (what every new game begins with, worn and new) */
    }
    inventory.counts[item].count = 1;
    inventory.counts[item].in_bag = is_in_bag;
    vis_table_c.types[item].durability = durability;
    vis_table_c.collected_bits[item / 32] |= 1u << (item % 32);
    viewer.items_found++;
}

static void bring_items(const StSaveVersus *save) {
    int i;

    for (i = 0; i < ITEM_TYPES; i++) {
        int count = save->inventory_counts[i] & COUNT_MASK;
        int is_in_bag = save->inventory_counts[i] >> 7;

        if (count == 0 || !is_brought(i)) {
            continue;
        }
        if (ITEM_IS_GEAR(i)) {
            bring_gear(i, is_in_bag, save->item_durability[i]);
        } else {
            count += inventory.counts[i].count;
            inventory.counts[i].count = count < COUNT_MOST ? count : COUNT_MOST;
            inventory.counts[i].in_bag = is_in_bag;
        }
    }
}

void st_new_game_plus_start(void) {
    StSaveData *save = (StSaveData *)port_saves_new_game_plus((int)sizeof(StSaveData));
    unsigned int cycle = 0;
    int i;

    if (save != NULL) {
        cycle = (save->event_flags[1].word >> PORT_NEW_GAME_PLUS_SHIFT) + 1;
        cycle = cycle > PORT_NEW_GAME_PLUS_MOST ? PORT_NEW_GAME_PLUS_MOST : cycle;
        bring_items(&save->versus);
        copy_words(game_progress.creature_kind_bits[0], save->creature_seen_bits, WORD_COUNT(save->creature_seen_bits));
        copy_words(game_progress.creature_kind_bits[1], save->versus.creature_killed_bits,
            WORD_COUNT(save->versus.creature_killed_bits));
        for (i = 0; i < ARRAY_COUNT(save->versus.lineup); i++) {
            game_progress.vs_lineup[i] = save->versus.lineup[i];
        }
        /* the pause menu's options and buttons (save_unpack_data) */
        game_settings.bgm_volume = save->settings[0];
        game_settings.sfx_volume = save->settings[1];
        game_settings.walk_bob = save->settings[2];
        game_settings.show_status = save->settings[3];
        game_settings.subtitles = save->settings[4];
        game_settings.vibration = save->settings[5];
        copy_halfwords(pad_state.buttons, save->buttons, ARRAY_COUNT(save->buttons));
    }
    game_progress.event_flags2.word = (game_progress.event_flags2.word & ~CYCLE_BITS) | cycle << PORT_NEW_GAME_PLUS_SHIFT;
}
