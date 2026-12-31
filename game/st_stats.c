/*
 * The extended stats' game side (port/include/port/stats.h, docs/STATS.md).
 *
 * - The hooks: KF_PORT_HOOK(menu_focus, screen, id) in the item screens' draw functions and
 *   KF_PORT_HOOK(ground_item_held, c) / (ground_item_released, take) in ground_item_pick_up (the decomp's
 *   acranon/port-hooks-stats) record what is in focus, with the vblank, nothing more.
 * - st_stats_read copies, read only, what the panels need, for the host at the vblank on the host's stack.
 * - The tests' steps (--stats-test): the equivalence of the model (port/stats/stats_model.c) with the game's own
 *   player_sum_equipment_bonuses + player_compute_derived_stats on random equipment, with the game's memory put
 *   back afterwards; items given and equipped; item durations measured.
 *
 * Nothing here writes game memory outside the test steps. Its globals are in st_sdk, outside the images a save
 * state holds, so the save states and the state comparison do not see them.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/world/vis.h>
#include <game/effect/effect.h>
#include <game/menu/menu.h>
#include <game/menu/menu_ids.h>
#include <game/menu/equip.h>
#include <game/item/item.h>
#include <game/item/item_ids.h>
#include <game/player/player.h>
#include <game/player/stats.h>
#include <port/asan.h>
#include <port/host.h>
#include <port/memory.h>
#include <port/names.h>
#include <port/quick_interactions.h>
#include <port/stats.h>

#include "../port/stats/stats_model.h"

extern int port_program_current; /* game/st_overlay.c */
extern int port_overlay_area;

/* the focus and pick-up lines with --stats-log (the panel tests) */
#define LOG(...)                                                                                                         do {                                                                                                                     if (port_stats_logging()) {                                                                                              port_log(__VA_ARGS__);                                                                                           }                                                                                                                } while (0)

#define FOCUS_VBLANKS 8 /* a screen drew its focus this recently (menus run at 20 or 60 Hz) */

static int focus_screen, focus_id;
static unsigned int focus_vblank;
static int held_item = -1;

/* What the focused screen shows of its lists in the game's heap, copied as it draws: the lists are freed as the
 * screen closes, which the focus outlasts by up to FOCUS_VBLANKS. */
static struct {
    int book_hp;                              /* the disc's page of a creature, or -1 */
    int spell_known;                          /* the ring in the equip info has the spell, or -1 */
    int shop_list, shop_rows, shop_cursor;
    short shop_row_item[5];
} shown;

static unsigned int hook_calls[PORT_FOCUS_COUNT];

static const char *const focus_names[PORT_FOCUS_COUNT] = {
    "none", "equip_item", "equip_slot", "equip_magic", "shop_buy", "shop_trade", "shop_repair", "shop_confirm",
    "arrange", "equip_info_item", "status", "use_item", "soul_pod", "book_entry", "ring_magic",
};

const char *port_stats_focus_name(int screen) {
    return screen >= 0 && screen < PORT_FOCUS_COUNT ? focus_names[screen] : "?";
}

static void copy_shown(int screen, int id) {
    const MenuScratch *sp = MENU_SCRATCH;
    int i;

    memset(&shown, 0, sizeof shown);
    shown.book_hp = -1;
    shown.spell_known = -1;
    if (screen == PORT_FOCUS_BOOK_ENTRY && sp->state.book.entries != NULL && id >= 0 && id < 151) {
        shown.book_hp = sp->state.book.entries[id].hp;
    }
    if (screen == PORT_FOCUS_RING_MAGIC) {
        if (port_magic_is_new(id)) {
            shown.spell_known = 1; /* (the grid shows those of the ring alone) */
        } else if (sp->ring_magic != NULL && id >= 0 && id < PORT_MAGIC_DISC) {
            shown.spell_known = (*sp->ring_magic >> id) & 1;
        }
    }
    if (screen >= PORT_FOCUS_SHOP_BUY && screen <= PORT_FOCUS_SHOP_CONFIRM) {
        /* which list (the confirm box asks about an entry of one); shop_draw_* draw rows 0..4 of
         * state.list.ids from scroll, the cursor on row `cursor` */
        shown.shop_list = (sp->mode & SHOP_MODE_BUY) ? PORT_FOCUS_SHOP_BUY
                          : (sp->mode & SHOP_MODE_REPAIR) ? PORT_FOCUS_SHOP_REPAIR
                                                          : PORT_FOCUS_SHOP_TRADE;
        if ((screen == PORT_FOCUS_SHOP_TRADE || screen == PORT_FOCUS_SHOP_REPAIR) && sp->state.list.ids != NULL &&
                sp->scroll >= 0) {
            int rows = sp->state.list.count < 5 ? sp->state.list.count : 5;

            shown.shop_cursor = sp->cursor;
            for (i = 0; i < rows; i++) {
                int item = sp->state.list.ids[sp->scroll + i];

                shown.shop_row_item[i] = (short)(item >= 0 && item < ITEM_LIMIT ? item : -1);
            }
            shown.shop_rows = rows > 0 ? rows : 0;
        }
    }
}

void port_hook_menu_focus(int screen, int id) {
    if (screen <= PORT_FOCUS_NONE || screen >= PORT_FOCUS_COUNT) {
        return;
    }
    if (focus_screen != screen || focus_id != id || port_vblank_count - focus_vblank > FOCUS_VBLANKS) {
        LOG("[stats] focus %s %d at vblank %u\n", focus_names[screen], id, port_vblank_count);
    }
    focus_screen = screen;
    focus_id = id;
    focus_vblank = port_vblank_count;
    copy_shown(screen, id);
    hook_calls[screen]++;
}

void port_hook_ground_item_held(void *ground_item) {
    const GroundItem *c = (const GroundItem *)ground_item;

    st_quick_interactions_item_held(c);
    held_item = c->item < ITEM_LIMIT ? c->item : -1;
    LOG("[stats] holding item %d at vblank %u\n", held_item, port_vblank_count);
}

void port_hook_ground_item_released(int take) {
    st_quick_interactions_item_released();
    LOG("[stats] let go of item %d (%s) at vblank %u\n", held_item, take ? "taken" : "put back",
        port_vblank_count);
    held_item = -1;
}

static void copy_items(PortStatsGame *out) {
    int i, j;

    for (i = 0; i < ITEM_LIMIT; i++) {
        const ItemType *r = &vis_table_c.types[i];

        for (j = 0; j < 14; j++) {
            out->items[i].attributes[j] = r->attributes[j];
        }
        out->items[i].kind[0] = (unsigned char)r->kind0;
        out->items[i].kind[1] = (unsigned char)r->kind1;
        out->items[i].kind[2] = r->kind2;
        out->items[i].amount[0] = (unsigned char)r->amount0;
        out->items[i].amount[1] = (unsigned char)r->amount1;
        out->items[i].amount[2] = r->amount2;
        out->items[i].weight = r->weight;
        out->items[i].category = r->category;
        out->items[i].max_durability = r->max_durability;
        out->items[i].durability = r->durability;
        out->items[i].price = r->price;
        out->items[i].repair_price = r->repair_price;
        out->items[i].carried = inventory.counts[i].count;
    }
}

static void copy_creatures(PortStatsGame *out);

void st_stats_read(PortStatsGame *out) {
    int i;

    memset(out, 0, sizeof *out);
    out->slot = -1;
    out->spell_known = -1;
    out->held_item = -1;
    if (port_program_current != 3 || viewer.max_hp == 0) {
        return;
    }
    out->ready = 1;
    if (focus_screen != PORT_FOCUS_NONE && port_vblank_count - focus_vblank <= FOCUS_VBLANKS) {
        out->screen = focus_screen;
        out->id = focus_id;
        if (focus_screen == PORT_FOCUS_EQUIP_MAGIC && equip_menu_state.slot != NULL) {
            int s = (int)(equip_menu_state.slot - viewer.equipment);

            out->slot = s == 6 || s == 12 ? s : -1;
        }
        if (focus_screen == PORT_FOCUS_RING_MAGIC) {
            /* the equip info's grid cursor: 6 the right ring, 13 the left */
            out->slot = MENU_SCRATCH->cursor == 13 ? 12 : 6;
            out->spell_known = shown.spell_known;
        }
        if (focus_screen == PORT_FOCUS_EQUIP_ITEM && equip_menu_state.slot != NULL) {
            int s = (int)(equip_menu_state.slot - viewer.equipment);

            out->slot = s >= 0 && s < 21 ? (int)s : -1;
        }
        if (focus_screen >= PORT_FOCUS_SHOP_BUY && focus_screen <= PORT_FOCUS_SHOP_CONFIRM) {
            out->shop_list = shown.shop_list;
            out->shop_cursor = shown.shop_cursor;
            out->shop_rows = shown.shop_rows;
            for (i = 0; i < shown.shop_rows; i++) {
                out->shop_row_item[i] = shown.shop_row_item[i];
            }
        }
        if (focus_screen == PORT_FOCUS_SOUL_POD) {
            out->sp_left = MENU_SCRATCH->state.stats.value;
            for (i = 0; i < 14; i++) {
                out->sp_placed[i] = MENU_SCRATCH->state.stats.bonus[i / 7][i % 7];
            }
        }
    }
    out->held_item = held_item;
    out->book_hp = out->screen == PORT_FOCUS_BOOK_ENTRY ? shown.book_hp : -1;
    if (out->screen == PORT_FOCUS_BOOK_ENTRY && port_book_page_of_kind(focus_id) != NULL) {
        out->book_hp = ((const CreatureBookEntry *)port_book_page_of_kind(focus_id)->figures)->hp;
    }
    for (i = 0; i < 21; i++) {
        out->equipment[i] = viewer.equipment[i];
    }
    for (i = 0; i < 14; i++) {
        out->base_attributes[i] = viewer.base_attributes[i];
        out->attributes[i] = viewer.attributes[i];
        out->attribute_bonuses[i] = viewer.attribute_bonuses[i];
    }
    out->status_flags = viewer.status_flags;
    out->hp = viewer.hp;
    out->max_hp = viewer.max_hp;
    out->mp = viewer.mp;
    out->max_mp = viewer.max_mp;
    for (i = 0; i < 6; i++) {
        out->weapon_element_attack[i] = viewer.weapon_element_attack[i];
    }
    out->shield_element_defence = viewer.shield_element_defence;
    for (i = 0; i < 13; i++) {
        out->timers[i][0] = (unsigned short)viewer.timers.halves[i][0];
        out->timers[i][1] = (unsigned short)viewer.timers.halves[i][1];
    }
    out->cunes = inventory.counts[ITEM_CUNES].count;
    copy_items(out);
    for (i = 0; i < port_magic_limit(); i++) {
        int k;

        out->spell_mp[i] = effects.defs[i].mp_cost;
        for (k = 0; k < 6; k++) {
            out->spell_element_damage[i][k] = effects.defs[i].element_damage[k];
        }
    }
    copy_creatures(out);
}

/* the creature book's and the area's creatures */
static void copy_creatures(PortStatsGame *out) {
    int i, k;

    for (i = 0; i < 5; i++) {
        out->kind_seen[i] = game_progress.creature_kind_bits[0][i];
        out->kind_killed[i] = game_progress.creature_kind_bits[1][i];
    }
    for (i = 0; i < 3; i++) {
        out->weapon_attack[i] = viewer.weapon_attack[i];
    }
    out->area = port_overlay_area;
    for (i = 0; i < CREATURE_TYPE_ROOM; i++) {
        const CreatureType *t = &vis_table_a.types[i];

        if (t->unk00 == 0xff) { /* (not used, and none of the disc's after it: the mods' are) */
            i = i < PORT_CREATURE_TYPES_DISC ? PORT_CREATURE_TYPES_DISC - 1 : i;
            continue;
        }
        out->types[i].kind = t->kind;
        out->types[i].max_hp = t->max_hp;
        for (k = 0; k < 9; k++) {
            out->types[i].resist[k] = t->resistances[k];
        }
        out->type_count = i + 1;
    }
    for (i = 0; i < CREATURE_ROOM; i++) {
        const Creature *e = &vis_table_a.entries[i];
        int n = out->creature_count;

        if (e->spawn_chance == 255 || e->type >= out->type_count) {
            continue;
        }
        out->creatures[n].type = e->type;
        out->creatures[n].alive = e->hp != 0 && e->state != 5;
        out->creatures[n].hp = e->hp;
        out->creatures[n].drop[0] = e->drop_item0;
        out->creatures[n].drop[1] = e->drop_item1;
        out->creatures[n].drop[2] = e->drop_item2;
        out->creatures[n].chance[0] = e->drop_chance0;
        out->creatures[n].chance[1] = e->drop_chance1;
        out->creatures[n].chance[2] = e->drop_chance2;
        for (k = 0; k < 3; k++) {
            int id = out->creatures[n].drop[k];

            out->creatures[n].open[k] = id < ITEM_LIMIT && out->creatures[n].chance[k] != 0 && item_is_uncollected(id);
        }
        out->creature_count = n + 1;
    }
}

/* ---- the tests' steps (--stats-test) ------------------------------------------------------------------------------ */

static StatsItem test_items[ITEM_TYPES];

static void model_items_from_game(void) {
    static PortStatsGame g; /* (big: not on the game's stack) */
    int i;

    copy_items(&g);
    for (i = 0; i < ITEM_TYPES; i++) {
        memcpy(test_items[i].attributes, g.items[i].attributes, 14);
        memcpy(test_items[i].kind, g.items[i].kind, 3);
        memcpy(test_items[i].amount, g.items[i].amount, 3);
        test_items[i].weight = g.items[i].weight;
        test_items[i].category = g.items[i].category;
        test_items[i].max_durability = g.items[i].max_durability;
        test_items[i].durability = g.items[i].durability;
        test_items[i].price = g.items[i].price;
        test_items[i].repair_price = g.items[i].repair_price;
    }
}

static void model_input_from_viewer(StatsInput *in) {
    int i, k;

    memset(in, 0, sizeof *in);
    in->items = test_items;
    for (i = 0; i < 21; i++) {
        in->equipment[i] = viewer.equipment[i];
    }
    for (i = 0; i < 14; i++) {
        in->base_attributes[i] = viewer.base_attributes[i];
    }
    in->status_flags = viewer.status_flags;
    for (i = 0; i < port_magic_limit(); i++) {
        in->spell_like[i] = (u16)port_magic_like(i);
        for (k = 0; k < 6; k++) {
            in->spell_element_damage[i][k] = effects.defs[i].element_damage[k];
        }
    }
    for (i = 0; i < 6; i++) {
        in->prev_weapon_element_attack[i] = viewer.weapon_element_attack[i];
    }
    in->prev_shield_element_defence = viewer.shield_element_defence;
}

static unsigned int rng_state = 1;
static int comparing_retail; /* equivalence() runs: the viewer keeps the game's own figures */

static unsigned int rnd(unsigned int n) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return n ? rng_state % n : 0;
}

/* a random item of one of the categories (cat2 -1: one category), or none */
static u16 random_of(int cat, int cat2) {
    int tries;

    if (rnd(6) == 0) {
        return 0xffff;
    }
    for (tries = 0; tries < 2000; tries++) {
        int id = (int)rnd(ITEM_TYPES);

        if (vis_table_c.types[id].category == cat || vis_table_c.types[id].category == cat2) {
            return (u16)id;
        }
    }
    return 0xffff;
}

static void random_equipment(u16 *eq) {
    int i;

    for (i = 0; i < 21; i++) {
        eq[i] = 0xffff;
    }
    eq[STATS_SLOT_RIGHT_RING] = random_of(STATS_CAT_RING, -1);
    eq[STATS_SLOT_LEFT_RING] = random_of(STATS_CAT_RING, -1);
    eq[STATS_SLOT_RIGHT_BRACELET] = random_of(STATS_CAT_BRACELET, -1);
    eq[STATS_SLOT_LEFT_BRACELET] = random_of(STATS_CAT_BRACELET, -1);
    eq[STATS_SLOT_GLOVES] = eq[STATS_SLOT_GLOVES_MIRROR] = random_of(STATS_CAT_GLOVES, -1);
    eq[STATS_SLOT_RIGHT_HAND] = random_of(STATS_CAT_WEAPON, STATS_CAT_TWO_HANDED);
    eq[STATS_SLOT_RIGHT_RESERVE] = random_of(STATS_CAT_WEAPON, STATS_CAT_TWO_HANDED);
    eq[STATS_SLOT_AMULET] = random_of(STATS_CAT_AMULET, -1);
    eq[STATS_SLOT_HELMET] = random_of(STATS_CAT_HELMET, -1);
    eq[STATS_SLOT_ARMOR] = random_of(STATS_CAT_ARMOR, STATS_CAT_FULL_PLATE);
    eq[STATS_SLOT_BOOTS] = random_of(STATS_CAT_BOOTS, -1);
    eq[STATS_SLOT_LEFT_HAND] = random_of(STATS_CAT_SHIELD, -1);
    eq[STATS_SLOT_LEFT_RESERVE] = random_of(STATS_CAT_SHIELD, -1);
    eq[STATS_SLOT_RIGHT_MAGIC] = rnd(4) ? (u16)rnd(18) : 0xffff;
    eq[STATS_SLOT_LEFT_MAGIC] = rnd(4) ? (u16)rnd(18) : 0xffff;
    /* now and then any item anywhere (the formulas do not care what a slot "should" hold) */
    if (rnd(8) == 0) {
        static const int counted[] = {0, 1, 2, 3, 7, 8, 9, 10, 13, 14, 16};

        eq[counted[rnd(11)]] = (u16)rnd(ITEM_TYPES);
    }
}

/* one figure: the game's against the model's (index -1: not an array) */
#define CHECKI(field, index, a, b)                                                                                   \
    do {                                                                                                             \
        if ((int)(a) != (int)(b)) {                                                                                  \
            if (shown < 12) {                                                                                        \
                port_log("[stats] equiv set %d: %s[%d] game %d model %d\n", set, field, index, (int)(a), (int)(b)); \
            }                                                                                                        \
            shown++;                                                                                                 \
            bad = 1;                                                                                                 \
        }                                                                                                            \
    } while (0)
#define CHECK(field, a, b) CHECKI(field, -1, a, b)

static int compare_viewer(int set, const StatsRetail *m) {
    static int shown;
    int bad = 0, i;

    for (i = 0; i < 14; i++) {
        CHECKI("attributes", i, viewer.attributes[i], m->attributes[i]);
        CHECKI("attribute_bonuses", i, viewer.attribute_bonuses[i], m->attribute_bonuses[i]);
    }
    CHECK("max_hp", viewer.max_hp, m->max_hp);
    CHECK("max_mp", viewer.max_mp, m->max_mp);
    CHECK("physical_base", viewer.physical_base, m->physical_base);
    CHECK("magic_base", viewer.magic_base, m->magic_base);
    for (i = 0; i < 3; i++) {
        CHECKI("weapon_attack", i, viewer.weapon_attack[i], m->weapon_attack[i]);
    }
    for (i = 0; i < 6; i++) {
        CHECKI("weapon_element_attack", i, viewer.weapon_element_attack[i], m->weapon_element_attack[i]);
        CHECKI("accessory_element_bonus", i, viewer.accessory_element_bonus[i], m->accessory_element_bonus[i]);
        CHECKI("element_defence", i, viewer.element_defence[i], m->element_defence[i]);
    }
    CHECK("weapon_attack_min", viewer.weapon_attack_min, m->weapon_attack_min);
    CHECK("weapon_attack_max", viewer.weapon_attack_max, m->weapon_attack_max);
    CHECK("magic_attack_right", viewer.magic_attack_right, m->magic_attack_right);
    CHECK("magic_attack_left", viewer.magic_attack_left, m->magic_attack_left);
    CHECK("armour_defence", viewer.armour_defence, m->armour_defence);
    CHECK("magic_defence", viewer.magic_defence, m->magic_defence);
    CHECK("shield_defence", viewer.shield_defence, m->shield_defence);
    CHECK("shield_magic_defence", viewer.shield_magic_defence, m->shield_magic_defence);
    CHECK("attack_speed", viewer.attack_speed, m->attack_speed);
    CHECK("magic_speed", viewer.magic_speed, m->magic_speed);
    CHECK("impact_resistance", viewer.impact_resistance, m->impact_resistance);
    CHECK("status_recovery", viewer.status_recovery, m->status_recovery);
    CHECK("shield_element_defence", viewer.shield_element_defence, m->shield_element_defence);
    CHECK("equip_weight", viewer.equip_weight, m->equip_weight);
    CHECK("equip_weight_limit", viewer.equip_weight_limit, m->equip_weight_limit);
    CHECK("hp_regen_interval", viewer.hp_regen_interval, m->hp_regen_interval);
    CHECK("mp_regen_interval", viewer.mp_regen_interval, m->mp_regen_interval);
    CHECK("double_damage_chance", viewer.double_damage_chance, m->double_damage_chance);
    CHECK("equipment_light", viewer.equipment_light, m->equipment_light);
    CHECK("status_time_scale", viewer.status_time_scale, m->status_time_scale);
    CHECK("hp_drain_percent", viewer.hp_drain_percent, m->hp_drain_percent);
    CHECK("mp_drain_percent", viewer.mp_drain_percent, m->mp_drain_percent);
    CHECK("blocks_magic", viewer.blocks_magic, m->blocks_magic);
    return bad;
}

/* the whole scratchpad, its poisoned spare tail included (port/include/port/asan.h) */
static void copy_scratchpad(void *to, const void *from) {
#if PORT_ASAN
    port_asan_copy(to, from, PORT_SCRATCHPAD_BYTES);
#else
    memcpy(to, from, PORT_SCRATCHPAD_BYTES);
#endif
}

static void equivalence(int sets, unsigned int seed) {
    static Viewer saved_viewer;
    static unsigned char saved_scratch[PORT_SCRATCHPAD_BYTES];
    int set, bad = 0, i;
    unsigned int fields_slow = 0, fields_cursed = 0, two_handed = 0, elemental = 0;

    rng_state = seed ? seed : 1;
    comparing_retail = 1;
    model_items_from_game();
    for (set = 0; set < sets; set++) {
        StatsInput in;
        StatsDerived m;
        int id;

        saved_viewer = viewer;
        copy_scratchpad(saved_scratch, port_scratchpad);

        random_equipment(viewer.equipment);
        for (i = 0; i < 14; i++) {
            viewer.base_attributes[i] = (u16)(rnd(5) == 0 ? 990 + rnd(10) : rnd(4) == 0 ? 50 : rnd(1000));
        }
        viewer.status_flags &= ~(STATS_STATUS_SLOW | STATS_STATUS_CURSED);
        viewer.status_flags |= (rnd(4) == 0 ? STATS_STATUS_SLOW : 0) | (rnd(4) == 0 ? STATS_STATUS_CURSED : 0);
        for (i = 0; i < 6; i++) {
            viewer.weapon_element_attack[i] = (u16)rnd(300);
        }
        viewer.shield_element_defence = (u16)rnd(300);
        fields_slow += (viewer.status_flags & STATS_STATUS_SLOW) != 0;
        fields_cursed += (viewer.status_flags & STATS_STATUS_CURSED) != 0;
        id = viewer.equipment[STATS_SLOT_RIGHT_HAND];
        two_handed += id != 0xffff && vis_table_c.types[id].category == STATS_CAT_TWO_HANDED;
        elemental += id != 0xffff && vis_table_c.types[id].kind2 >= 9;

        model_input_from_viewer(&in);
        stats_derive(&in, &m);
        player_sum_equipment_bonuses();
        player_compute_derived_stats(0);
        bad += compare_viewer(set, &m.retail);

        viewer = saved_viewer;
        copy_scratchpad(port_scratchpad, saved_scratch);
    }
    port_log("[stats] equiv: %d sets (seed %u; %u slowed, %u cursed, %u two-handed, %u elemental weapons): %d "
             "differ\n",
        sets, seed, fields_slow, fields_cursed, two_handed, elemental, bad);
    comparing_retail = 0;
}

static void report(void) {
    StatsInput in;
    StatsDerived m;
    int i;

    model_items_from_game();
    model_input_from_viewer(&in);
    stats_derive(&in, &m);
    port_log("[stats] report: vblank %u hp %d/%d mp %d/%d weight %d/%d attack %d %d %d defence %d %d (model %d/%d %d %d "
             "%d %d %d) true magic %d %d\n",
        port_vblank_count, viewer.hp, viewer.max_hp, viewer.mp, viewer.max_mp, viewer.equip_weight,
        viewer.equip_weight_limit, viewer.weapon_attack[0], viewer.weapon_attack[1], viewer.weapon_attack[2],
        viewer.armour_defence, viewer.magic_defence, m.retail.max_hp, m.retail.max_mp, m.retail.weapon_attack[0],
        m.retail.weapon_attack[1], m.retail.weapon_attack[2], m.retail.armour_defence, m.retail.magic_defence,
        m.truth.magic_attack_right, m.truth.magic_attack_left);
    port_log("[stats] report: element attack %d %d %d %d %d %d magic attack shown %d %d\n",
        viewer.weapon_element_attack[0], viewer.weapon_element_attack[1], viewer.weapon_element_attack[2],
        viewer.weapon_element_attack[3], viewer.weapon_element_attack[4], viewer.weapon_element_attack[5],
        viewer.magic_attack_right, viewer.magic_attack_left);
    for (i = 0; i < ITEM_TYPES; i++) {
        const StatsItem *t = &test_items[i];

        if ((t->category == 6 || t->category == 9) && t->kind[2] >= 9 && t->kind[2] < 15) {
            port_log("[stats] report: element weapon %d element %d amount %d\n", i, t->kind[2] - 9, t->amount[2]);
        }
    }
    for (i = 0; i < 21; i++) {
        if (viewer.equipment[i] != 0xffff) {
            const char *name = i == 6 || i == 12 ? NULL : st_names_item(viewer.equipment[i]);

            port_log("[stats] report: slot %d item %d %s\n", i, viewer.equipment[i], name != NULL ? name : "");
        }
    }
    port_log("[stats] report: viewer at %d %d %d facing %d\n", (int)viewer.position.vx, (int)viewer.position.vy,
        (int)viewer.position.vz, (int)viewer.rotation.vy);
    /* the area's items on the ground (the pick-up tests warp beside one) */
    for (i = 0; i < GROUND_ITEM_ROOM; i++) {
        const GroundItem *c = &vis_table_c.entries[i];

        if (c->state != 0 && c->state != 4 && c->item < ITEM_LIMIT) {
            port_log("[stats] report: ground %d item %d category %d at %d %d %d area %d\n", i, c->item,
                vis_table_c.types[c->item].category, (int)c->position.vx, (int)c->position.vy,
                (int)c->position.vz, c->area);
        }
    }
}

/* the durations: item_use's timers counted down in main-loop frames (ticks) and vblanks */
static unsigned int ticks;
static struct {
    int item;
    unsigned int tick, vblank;
    s32 before[13];
    unsigned char watching[13];
    unsigned short peak[13];
} use = {-1};

static void watch_timers(void) {
    int i;

    if (use.item < 0) {
        return;
    }
    for (i = 0; i < 13; i++) {
        s32 w = viewer.timers.words[i];

        if (!use.watching[i] && w != 0 && use.before[i] == 0) {
            use.watching[i] = 1;
            use.peak[i] = (unsigned short)viewer.timers.halves[i][1];
            port_log("[stats] use %d: timer %d started (peak %d) %u ticks after the use\n", use.item, i, use.peak[i],
                ticks - use.tick);
        } else if (use.watching[i] && w == 0) {
            use.watching[i] = 0;
            port_log("[stats] use %d: timer %d ran out after %u ticks, %u vblanks (peak %d)\n", use.item, i,
                ticks - use.tick, port_vblank_count - use.vblank, use.peak[i]);
        }
        use.before[i] = w;
    }
}


/* ---- the optional gameplay changes (off by default; off, nothing changes) ----------------------------------------- */

/* player_compute_derived_stats: each element of the weapon into its own slot (the loop writes them all to slot 0) */
void port_hook_fix_weapon_element(void) {
    MenuAttrScratch *at = MENU_ATTR;
    int i;

    if (!port_stats_option("fix_weapon_element")) {
        return;
    }
    for (i = 0; i < 6; i++) {
        if (at->recs[3].element == i) {
            viewer.weapon_element_attack[i] = viewer.magic_base + (at->recs[3].element_amount >> 1);
            if (at->recs[1].element == i) {
                viewer.weapon_element_attack[i] += at->recs[1].element_amount >> 2;
            }
            if (at->recs[9].element == i) {
                viewer.weapon_element_attack[i] += at->recs[9].element_amount >> 2;
            }
        } else {
            viewer.weapon_element_attack[i] = 0;
        }
    }
}

/* the stats page's magic attacks: the level a hit carries (effect_emit: the spell's own attribute, SPELL / 6), x3 */
static u16 true_magic_attack(int spell) {
    MenuAttrScratch *at = MENU_ATTR;
    const int like = port_magic_like(spell);
    int v;

    if (like >= PORT_MAGIC_DISC) {
        return 0;
    }
    v = (viewer.magic_base + effects.defs[spell].element_damage[like / 3] + at->attributes_clamped[like / 6 + 11] / 6) *
        3;
    return (u16)(v > 999 ? 999 : v);
}

void port_hook_fix_magic_attack_display(void) {
    if (port_options.input != NULL || comparing_retail) {
        return; /* (an --input replay is compared with retail's memory, equivalence() with its formula) */
    }
    viewer.magic_attack_right = true_magic_attack(viewer.equipment[6]);
    viewer.magic_attack_left = true_magic_attack(viewer.equipment[12]);
}

/* the magic gauge's refill: FOCUS's part, FOC x 36 / (FOC + 1000), doubled as the rest */
void port_hook_fix_focus_speed_magic(void) {
    int foc = viewer.attributes[8] < 0 ? 0 : viewer.attributes[8];

    if (port_stats_option("fix_focus_speed")) {
        viewer.magic_gauge += foc * 36 / (foc + 1000) << 1;
    }
}

/* the weapon gauge's refill step: SPEED's part, SPD x 96 / (SPD + 1000) */
void port_hook_fix_focus_speed_weapon(int *inc) {
    int spd = viewer.attributes[1] < 0 ? 0 : viewer.attributes[1];

    if (port_stats_option("fix_focus_speed")) {
        *inc += spd * *inc / (spd + 1000);
    }
}

void st_stats_frame(void) {
    PortStatsStep s;
    int i;

    ticks++;
    watch_timers();
    while (port_stats_test_take(port_vblank_count, &s)) {
        switch (s.op) {
        case PORT_STATS_EQUIV:
            equivalence(s.arg[0], (unsigned int)s.arg[1]);
            break;
        case PORT_STATS_GIVE:
            item_add(s.arg[0]);
            if (s.arg[1]) {
                inventory.counts[s.arg[0]].in_bag = 0; /* own: as if arranged out of the bag (equip info lists it) */
            }
            port_log("[stats] test: gave item %d (x%d%s)\n", s.arg[0], (int)inventory.counts[s.arg[0]].count,
                s.arg[1] ? ", out of the bag" : "");
            break;
        case PORT_STATS_EQUIP:
            model_items_from_game();
            stats_put(test_items, viewer.equipment, s.arg[0], (u16)s.arg[1]);
            player_recalc_stats();
            if (s.arg[0] == EQUIP_SLOT_RIGHT_MAGIC || s.arg[0] == EQUIP_SLOT_LEFT_MAGIC) {
                player_load_magic((u16)s.arg[1], s.arg[0] == EQUIP_SLOT_LEFT_MAGIC); /* (as the equip screen: to cast it) */
            }
            port_log("[stats] test: item %d in slot %d\n", s.arg[1], s.arg[0]);
            break;
        case PORT_STATS_USE:
            use.item = s.arg[0];
            use.tick = ticks;
            use.vblank = port_vblank_count;
            for (i = 0; i < 13; i++) {
                use.before[i] = viewer.timers.words[i];
                use.watching[i] = 0;
            }
            item_use(s.arg[0]);
            port_log("[stats] test: used item %d: result %d\n", s.arg[0], (int)game_progress.item_use_result);
            watch_timers();
            break;
        case PORT_STATS_REPORT:
            report();
            break;
        case PORT_STATS_SEEN:
            game_progress.creature_kind_bits[0][s.arg[0] >> 5] |= 1u << (s.arg[0] & 31);
            if (s.arg[1]) {
                game_progress.creature_kind_bits[1][s.arg[0] >> 5] |= 1u << (s.arg[0] & 31);
            }
            port_log("[stats] test: creature kind %d seen%s\n", s.arg[0], s.arg[1] ? " and killed" : "");
            break;
        }
    }
}

/* (the hooks' counts, for the tests' logs) */
unsigned int st_stats_hook_calls(int screen) {
    return screen >= 0 && screen < PORT_FOCUS_COUNT ? hook_calls[screen] : 0;
}
