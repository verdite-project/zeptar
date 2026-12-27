/*
 * The extended stats' model (docs/STATS.md): a port copy of the game's stat formulas, as a pure function of the
 * inputs below. No game header, no game memory: the game side (game/st_stats.c) fills a StatsInput from a read-only
 * snapshot, the panels (port/ui/stats_view.cpp) ask "what if this item were in that slot".
 *
 * stats_derive mirrors, integer for integer, player_sum_equipment_bonuses (decomp src/game/player/player_equipment.c,
 * 0x8003cb88) followed by player_compute_derived_stats(0) (src/game/player/player_stats.c, 0x8005a3a8, with its
 * player_total_attributes): the "retail" figures are what the game would store in the viewer, retail's quirks
 * included (the weapon element loop that never advances, the magic attack's attribute index). The equivalence test
 * (--stats-test, game/st_stats.c) runs the game's own functions on random equipment and checks every figure.
 * The "true" figures beside them are what the damage code really uses (creature_take_damage, effect_emit).
 */
#ifndef PORT_STATS_MODEL_H
#define PORT_STATS_MODEL_H

/* plain C types, no <stdint.h>: the game side (st_sdk) builds with long=int on 64-bit Linux, which the system
 * headers do not survive */
typedef unsigned char stats_u8;
typedef signed char stats_s8;
typedef unsigned short stats_u16;
typedef short stats_s16;
typedef unsigned int stats_u32;

#ifdef __cplusplus
extern "C" {
#endif

#define STATS_ITEMS 4096 /* with the mods' (port/include/port/items.h, PORT_ITEMS_ROOM) */
#define STATS_ATTRIBUTES 14
#define STATS_SLOTS 21
#define STATS_SPELLS 18     /* the disc's; the mods' are from 256 on (port/magic.h) */
#define STATS_SPELL_ROOM 512
#define STATS_NONE 0xffff

/* the equipment slots (decomp include/game/player/equip_slots.h) */
enum {
    STATS_SLOT_RIGHT_RING = 0,
    STATS_SLOT_RIGHT_BRACELET = 1,
    STATS_SLOT_GLOVES = 2,
    STATS_SLOT_RIGHT_HAND = 3,
    STATS_SLOT_RIGHT_RESERVE = 4,
    STATS_SLOT_RIGHT_MAGIC = 6,
    STATS_SLOT_AMULET = 7,
    STATS_SLOT_HELMET = 8,
    STATS_SLOT_ARMOR = 9,
    STATS_SLOT_BOOTS = 10,
    STATS_SLOT_LEFT_MAGIC = 12,
    STATS_SLOT_LEFT_RING = 13,
    STATS_SLOT_LEFT_BRACELET = 14,
    STATS_SLOT_GLOVES_MIRROR = 15,
    STATS_SLOT_LEFT_HAND = 16,
    STATS_SLOT_LEFT_RESERVE = 17,
};

/* the item categories (ItemType.category) */
enum {
    STATS_CAT_HELMET = 0,
    STATS_CAT_ARMOR = 1,
    STATS_CAT_GLOVES = 2,
    STATS_CAT_BOOTS = 3,
    STATS_CAT_RING = 4,
    STATS_CAT_AMULET = 5,
    STATS_CAT_WEAPON = 6,
    STATS_CAT_SHIELD = 7,
    STATS_CAT_BRACELET = 8,
    STATS_CAT_TWO_HANDED = 9,
    STATS_CAT_FULL_PLATE = 10,
    STATS_CAT_USABLE = 20,
    STATS_CAT_KEY = 30,
};

/* the bonus kinds (ItemType kind0..2; player_sum_equipment_bonuses) */
enum {
    STATS_BONUS_HP_REGEN = 1,
    STATS_BONUS_MP_REGEN = 2,
    STATS_BONUS_DOUBLE_DAMAGE = 3,
    STATS_BONUS_LIGHT = 4,
    STATS_BONUS_AILMENT_SHORTEN = 5,
    STATS_BONUS_HP_DRAIN = 6,
    STATS_BONUS_MP_DRAIN = 7,
    STATS_BONUS_SEAL = 8,
    STATS_BONUS_ELEMENT = 9, /* 9..14: fire, cold, poison, acid, holy, dark (kind2 only) */
};

#define STATS_STATUS_SLOW 0x80    /* viewer.status_flags (decomp player_ids.h) */
#define STATS_STATUS_CURSED 0x100

/* what the model reads of an item record (ItemType, decomp include/game/world/vis.h) */
typedef struct {
    stats_u8 attributes[STATS_ATTRIBUTES];
    stats_u8 kind[3];   /* kind0, kind1 (4 bits each), kind2 */
    stats_u8 amount[3]; /* amount0, amount1 (4 bits each), amount2 */
    stats_u16 weight;
    stats_u8 category;
    stats_u8 max_durability;
    stats_u8 durability;
    stats_u8 price;
    stats_u8 repair_price;
} StatsItem;

typedef struct {
    const StatsItem *items; /* STATS_ITEMS records */
    stats_u16 equipment[STATS_SLOTS];
    stats_u16 base_attributes[STATS_ATTRIBUTES];
    stats_u32 status_flags;
    /* effects.defs[].element_damage (the spells' element power), and the disc's spell that each of the mods' is like */
    stats_u16 spell_element_damage[STATS_SPELL_ROOM][6];
    stats_u16 spell_like[STATS_SPELL_ROOM];
    /* what the game leaves in place: weapon_element_attack[1..5] and shield_element_defence are only written on
     * some paths (the viewer's values before the recompute) */
    stats_u16 prev_weapon_element_attack[6];
    stats_u16 prev_shield_element_defence;
} StatsInput;

/* the viewer's figures (decomp include/game/core/data.h, Viewer) the two functions write */
typedef struct {
    stats_s16 attributes[STATS_ATTRIBUTES];        /* totals, at most 999 */
    stats_s16 attribute_bonuses[STATS_ATTRIBUTES]; /* equipment sums */
    stats_u16 max_hp, max_mp;
    stats_u16 physical_base, magic_base;
    stats_u16 weapon_attack[3];
    stats_u16 weapon_element_attack[6];
    stats_u16 weapon_attack_min, weapon_attack_max;
    stats_u16 magic_attack_right, magic_attack_left;
    stats_u16 armour_defence, magic_defence, shield_defence, shield_magic_defence;
    stats_u16 attack_speed, magic_speed, impact_resistance, status_recovery;
    stats_u16 accessory_element_bonus[6];
    stats_u16 element_defence[6];
    stats_u16 shield_element_defence;
    stats_u16 equip_weight, equip_weight_limit;
    stats_u8 hp_regen_interval, mp_regen_interval, double_damage_chance;
    stats_s8 equipment_light;
    stats_u8 status_time_scale, hp_drain_percent, mp_drain_percent, blocks_magic;
} StatsRetail;

/* the figures the damage code really uses where retail's stored or shown one differs, and a few sums */
typedef struct {
    /* the weapon's element levels as written with the loop advancing (what the stored array was meant to be) */
    stats_u16 weapon_element_attack[6];
    /* a spell's element level against a creature (effect_emit): magic base + the spell's element power +
     * PARTICLE (fire, cold) / MELTING (poison, acid) / SOUL (holy, dark) / 6; 0 with no spell */
    stats_u16 magic_attack_right, magic_attack_left;
    /* the element amount of each worn slot group (for the panels' notes) */
    stats_u16 armour_elements[6];    /* helmet, armour, gloves, boots, bracelets: element defence */
    stats_u16 accessory_elements[6]; /* rings, amulet, bracelets: read by nothing */
    /* the shield's element: its kind (0..5, -1 none) and amount; while raised, amount / 2 adds to that defence */
    stats_s8 shield_element;
    stats_u16 shield_element_amount;
    /* bonus sums before their conversion (capped as the game caps them) */
    stats_u8 hp_regen_sum, mp_regen_sum, double_damage_sum, ailment_shorten_sum;
} StatsTrue;

typedef struct {
    StatsRetail retail;
    StatsTrue truth;
} StatsDerived;

/* the game's two functions on `in` (a pure function: `in` is not changed) */
void stats_derive(const StatsInput *in, StatsDerived *out);

/*
 * What the equipment would be with item `id` put in slot `slot` as the equip screen puts it (menu_equip_pick_item):
 * a two-handed weapon (category 9) in the right hand empties the left hand; full plate (10) in the armour slot
 * empties the gloves and boots; the gloves slot sets its mirror (15); a shield in the left hand while a two-hander
 * is held empties the right hand; a ring change clears that hand's magic. STATS_NONE takes the slot's item off.
 * Returns 0, or -1 for a slot the model does not know.
 */
int stats_put(const StatsItem *items, stats_u16 equipment[STATS_SLOTS], int slot, stats_u16 id);

/* the slot an item of `category` goes to first (the right hand for weapons, the right ring/bracelet), -1 none */
int stats_slot_for_category(int category);

/*
 * 1 if the game describes item `id` itself: USE ITEM (use_item.c, menu_use_item_draw) lists the items from 268 of
 * category 20 or 30 and shows each one's description (STAT.T member 3, message 374 + id; st_names_item_description).
 * Not 300 and 301 (the later two of the three records 299..301 of one pitcher): their message is a developers'
 * placeholder that says nothing about the item. 0 for the rest.
 */
int stats_item_described(const StatsItem *items, int id);

/* the weight as the menus show it: weight * 100 / 454 whole, and tenths (menu_equip_draw_item_panel) */
void stats_weight_shown(unsigned int weight, unsigned int *whole, unsigned int *tenths);

/* ticks to seconds at Game Speed 100% (docs/GAMEPLAY.md) */
#define STATS_TICKS_PER_SECOND 15

/* repair cost in HP (shop_draw_repair_list) */
int stats_repair_cost(const StatsItem *item);

/*
 * The player's damage to a creature (creature_calc_damage / creature_take_damage): levels L[9] (slash, smash,
 * pierce, fire, cold, poison, acid, holy, dark) against resistances R[9] (0 counts as 1), `power` 0..5120 (a swing's
 * gauge; 5120 full), `crit` (x3: spells), `kind2` (x2: a dead-centre close swing). No double-damage roll, no attack boost
 * (item 293; the caller multiplies).
 */
int stats_damage_to_creature(const stats_u16 levels[9], const stats_u16 resist[9], int power, int crit, int kind2);

#ifdef __cplusplus
}
#endif

#endif
