/*
 * The extended stats' model (port/stats/stats_model.c) on made-up items: each figure worked by hand from the decomp's
 * formulas (docs/STATS.md). The equivalence with the game's own functions on the real items is the disc test
 * stats_equiv (--stats-test V:equiv:N).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "stats_model.h"

static int failures;

#define EXPECT(what, got, want)                                                                                      \
    do {                                                                                                             \
        long g_ = (long)(got), w_ = (long)(want);                                                                    \
        if (g_ != w_) {                                                                                              \
            printf("FAIL %s:%d: %s = %ld, want %ld\n", __FILE__, __LINE__, what, g_, w_);                           \
            failures++;                                                                                              \
        }                                                                                                            \
    } while (0)

static StatsItem items[STATS_ITEMS];

enum { SWORD, DARK_SWORD, SHIELD, ARMOUR, RING, BRACELET, TWO_HANDER, FULL_PLATE, GLOVES, BOOTS };

static void make_items(void) {
    memset(items, 0, sizeof items);
    items[SWORD].category = STATS_CAT_WEAPON;
    items[SWORD].attributes[0] = 12;
    items[SWORD].attributes[1] = 78;
    items[SWORD].attributes[4] = 48;
    items[SWORD].attributes[5] = 9;
    items[SWORD].attributes[6] = 7;
    items[SWORD].weight = 11;
    items[SWORD].repair_price = 8;
    items[SWORD].max_durability = 12;
    items[SWORD].durability = 10;

    items[DARK_SWORD].category = STATS_CAT_WEAPON;
    items[DARK_SWORD].attributes[4] = 143;
    items[DARK_SWORD].attributes[5] = 26;
    items[DARK_SWORD].attributes[6] = 37;
    items[DARK_SWORD].attributes[7] = 48;
    items[DARK_SWORD].kind[2] = 14; /* dark */
    items[DARK_SWORD].amount[2] = 93;

    items[SHIELD].category = STATS_CAT_SHIELD;
    items[SHIELD].attributes[2] = 40;
    items[SHIELD].attributes[9] = 20;
    items[SHIELD].kind[2] = 9; /* fire */
    items[SHIELD].amount[2] = 30;

    items[ARMOUR].category = STATS_CAT_ARMOR;
    items[ARMOUR].attributes[2] = 60;
    items[ARMOUR].kind[2] = 10; /* cold */
    items[ARMOUR].amount[2] = 70;

    items[RING].category = STATS_CAT_RING;
    items[RING].kind[0] = STATS_BONUS_DOUBLE_DAMAGE;
    items[RING].amount[0] = 5;
    items[RING].kind[1] = STATS_BONUS_LIGHT;
    items[RING].amount[1] = 2;
    items[RING].kind[2] = 13; /* holy */
    items[RING].amount[2] = 40;

    items[BRACELET].category = STATS_CAT_BRACELET;
    items[BRACELET].kind[0] = STATS_BONUS_HP_REGEN;
    items[BRACELET].amount[0] = 15;
    items[BRACELET].kind[2] = 14; /* dark */
    items[BRACELET].amount[2] = 20;

    items[TWO_HANDER].category = STATS_CAT_TWO_HANDED;
    items[FULL_PLATE].category = STATS_CAT_FULL_PLATE;
    items[GLOVES].category = STATS_CAT_GLOVES;
    items[BOOTS].category = STATS_CAT_BOOTS;
}

static void fresh(StatsInput *in) {
    int i;

    memset(in, 0, sizeof *in);
    in->items = items;
    for (i = 0; i < STATS_SLOTS; i++) {
        in->equipment[i] = STATS_NONE;
    }
    for (i = 0; i < STATS_ATTRIBUTES; i++) {
        in->base_attributes[i] = 50;
    }
    in->spell_element_damage[15][5] = 52; /* a dark spell's power */
    for (i = 0; i < 6; i++) {
        in->prev_weapon_element_attack[i] = (uint16_t)(100 + i);
    }
    in->prev_shield_element_defence = 77;
}

static void test_sword(void) {
    StatsInput in;
    StatsDerived d;
    const StatsRetail *v = &d.retail;
    int i;

    fresh(&in);
    in.equipment[STATS_SLOT_RIGHT_HAND] = SWORD;
    stats_derive(&in, &d);
    EXPECT("max_hp", v->max_hp, 752); /* 62*5 + 128 + 50 + 50 + 98 + 59 + 57 */
    EXPECT("max_mp", v->max_mp, 550);
    EXPECT("physical_base", v->physical_base, 9);
    EXPECT("magic_base", v->magic_base, 6);
    EXPECT("weapon_attack[0]", v->weapon_attack[0], 33); /* 9 + 48/2 */
    EXPECT("weapon_attack[1]", v->weapon_attack[1], 13);
    EXPECT("weapon_attack[2]", v->weapon_attack[2], 12);
    EXPECT("weapon_attack_min", v->weapon_attack_min, 12);
    EXPECT("weapon_attack_max", v->weapon_attack_max, 33);
    EXPECT("armour_defence", v->armour_defence, 21);
    EXPECT("magic_defence", v->magic_defence, 18);
    EXPECT("impact_resistance", v->impact_resistance, 53);
    EXPECT("status_recovery", v->status_recovery, 53);
    EXPECT("attack_speed", v->attack_speed, 116);
    EXPECT("magic_speed", v->magic_speed, 106);
    for (i = 0; i < 6; i++) {
        EXPECT("element_defence", v->element_defence[i], 1);
    }
    EXPECT("equip_weight", v->equip_weight, 11);
    EXPECT("equip_weight_limit", v->equip_weight_limit, 182);
    /* retail: [0] ends 0 (no element counts as fire, then the loop overwrites it), [1..5] kept */
    EXPECT("weapon_element_attack[0]", v->weapon_element_attack[0], 0);
    EXPECT("weapon_element_attack[3]", v->weapon_element_attack[3], 103);
    EXPECT("true weapon_element_attack[0]", d.truth.weapon_element_attack[0], 0);
    EXPECT("shield_element_defence", v->shield_element_defence, 50); /* no shield: element 0, PARTICLE */
    EXPECT("attributes[1]", v->attributes[1], 128);
    EXPECT("attribute_bonuses[1]", v->attribute_bonuses[1], 78);
    EXPECT("hp_regen_interval", v->hp_regen_interval, 0);
    EXPECT("status_time_scale", v->status_time_scale, 100);
}

static void test_dark_sword(void) {
    StatsInput in;
    StatsDerived d;

    fresh(&in);
    in.equipment[STATS_SLOT_RIGHT_HAND] = DARK_SWORD;
    in.equipment[STATS_SLOT_RIGHT_BRACELET] = BRACELET;
    stats_derive(&in, &d);
    EXPECT("max_mp", d.retail.max_mp, 790);
    EXPECT("magic_base", d.retail.magic_base, 9);
    /* the dark level lands in slot 0 (fire): 9 + 93/2 + 20/4 */
    EXPECT("weapon_element_attack[0]", d.retail.weapon_element_attack[0], 60);
    EXPECT("weapon_element_attack[5]", d.retail.weapon_element_attack[5], 105);
    EXPECT("true [5]", d.truth.weapon_element_attack[5], 60);
    EXPECT("true [0]", d.truth.weapon_element_attack[0], 0);
    EXPECT("max_hp", d.retail.max_hp, 756);
    EXPECT("element_defence[5]", d.retail.element_defence[5], 4); /* (50/4 + 20) / 7 */
    EXPECT("accessory_element_bonus[5]", d.retail.accessory_element_bonus[5], 4);
    EXPECT("armour_elements[5]", d.truth.armour_elements[5], 20);
    EXPECT("hp_regen_interval", d.retail.hp_regen_interval, 6);
    EXPECT("hp_regen_sum", d.truth.hp_regen_sum, 15);
}

static void test_magic_attack(void) {
    StatsInput in;
    StatsDerived d;

    fresh(&in);
    in.equipment[STATS_SLOT_RIGHT_RING] = RING;
    in.equipment[STATS_SLOT_RIGHT_MAGIC] = 15;
    in.equipment[STATS_SLOT_ARMOR] = ARMOUR;
    stats_derive(&in, &d);
    /* retail reads attribute 5 + 11 = 16: past SOUL into the bonus row, its [2] (DEFENSE's bonus, 60) */
    EXPECT("magic_attack_right", d.retail.magic_attack_right, 6 + 52 + 10);
    /* the damage code: SOUL / 6 */
    EXPECT("true magic_attack_right", d.truth.magic_attack_right, 6 + 52 + 8);
    EXPECT("magic_attack_left", d.retail.magic_attack_left, 0);
    EXPECT("double_damage_chance", d.retail.double_damage_chance, 25);
    EXPECT("equipment_light", d.retail.equipment_light, -1);
    EXPECT("accessory_elements[4]", d.truth.accessory_elements[4], 40);
    EXPECT("element_defence[4]", d.retail.element_defence[4], 1); /* rings give no element defence */
    EXPECT("element_defence[1]", d.retail.element_defence[1], 11); /* (12 + 70) / 7 */
}

static void test_slow_cursed(void) {
    StatsInput in;
    StatsDerived d;

    fresh(&in);
    in.status_flags = STATS_STATUS_SLOW | STATS_STATUS_CURSED;
    stats_derive(&in, &d);
    EXPECT("attributes[1]", d.retail.attributes[1], 25);
    EXPECT("max_hp", d.retail.max_hp, 525);
    EXPECT("physical_base", d.retail.physical_base, 3);
    EXPECT("magic_base", d.retail.magic_base, 3);
    EXPECT("attack_speed", d.retail.attack_speed, 103);
    EXPECT("weapon_attack[0]", d.retail.weapon_attack[0], 0);
    EXPECT("weapon_element_attack[2]", d.retail.weapon_element_attack[2], 0); /* no weapon: all cleared */
    EXPECT("weapon_attack_min", d.retail.weapon_attack_min, 0);
}

static void test_shield(void) {
    StatsInput in;
    StatsDerived d;

    fresh(&in);
    in.equipment[STATS_SLOT_LEFT_HAND] = SHIELD;
    in.equipment[STATS_SLOT_ARMOR] = ARMOUR;
    stats_derive(&in, &d);
    EXPECT("max_hp", d.retail.max_hp, 650);
    EXPECT("armour_defence", d.retail.armour_defence, 8 + 27); /* the shield's DEF only while raised */
    EXPECT("shield_defence", d.retail.shield_defence, 40);
    EXPECT("shield_magic_defence", d.retail.shield_magic_defence, 20);
    EXPECT("max_mp", d.retail.max_mp, 570);
    EXPECT("magic_defence", d.retail.magic_defence, 7 + 12);
    EXPECT("shield_element_defence", d.retail.shield_element_defence, 65);
    EXPECT("shield_element", d.truth.shield_element, 0);
    EXPECT("shield_element_amount", d.truth.shield_element_amount, 30);
    EXPECT("element_defence[0]", d.retail.element_defence[0], 1); /* the shield's fire not in it */
}

static void test_cap(void) {
    StatsInput in;
    StatsDerived d;

    fresh(&in);
    in.base_attributes[0] = 999;
    in.equipment[STATS_SLOT_RIGHT_HAND] = SWORD;
    stats_derive(&in, &d);
    EXPECT("attributes[0]", d.retail.attributes[0], 999);
    EXPECT("max_hp", d.retail.max_hp, 999 * 5 + 128 + 50 + 50 + 98 + 59 + 57);
}

static void test_put(void) {
    uint16_t eq[STATS_SLOTS];
    int i;

    for (i = 0; i < STATS_SLOTS; i++) {
        eq[i] = STATS_NONE;
    }
    eq[STATS_SLOT_LEFT_HAND] = SHIELD;
    stats_put(items, eq, STATS_SLOT_RIGHT_HAND, TWO_HANDER);
    EXPECT("two-hander clears the shield", eq[STATS_SLOT_LEFT_HAND], STATS_NONE);
    stats_put(items, eq, STATS_SLOT_LEFT_HAND, SHIELD);
    EXPECT("a shield clears the two-hander", eq[STATS_SLOT_RIGHT_HAND], STATS_NONE);
    EXPECT("shield in", eq[STATS_SLOT_LEFT_HAND], SHIELD);
    eq[STATS_SLOT_GLOVES] = GLOVES;
    eq[STATS_SLOT_BOOTS] = BOOTS;
    stats_put(items, eq, STATS_SLOT_ARMOR, FULL_PLATE);
    EXPECT("full plate clears the gloves", eq[STATS_SLOT_GLOVES], STATS_NONE);
    EXPECT("and the boots", eq[STATS_SLOT_BOOTS], STATS_NONE);
    stats_put(items, eq, STATS_SLOT_GLOVES, GLOVES);
    EXPECT("gloves clear full plate", eq[STATS_SLOT_ARMOR], STATS_NONE);
    EXPECT("gloves mirror", eq[STATS_SLOT_GLOVES_MIRROR], GLOVES);
    eq[STATS_SLOT_RIGHT_RING] = RING;
    eq[STATS_SLOT_RIGHT_MAGIC] = 15;
    stats_put(items, eq, STATS_SLOT_RIGHT_RING, RING);
    EXPECT("the same ring keeps its magic", eq[STATS_SLOT_RIGHT_MAGIC], 15);
    stats_put(items, eq, STATS_SLOT_RIGHT_RING, STATS_NONE);
    EXPECT("a ring off clears its magic", eq[STATS_SLOT_RIGHT_MAGIC], STATS_NONE);
    EXPECT("unknown slot", stats_put(items, eq, 21, SWORD), -1);
    EXPECT("slot for a two-hander", stats_slot_for_category(STATS_CAT_TWO_HANDED), STATS_SLOT_RIGHT_HAND);
    EXPECT("slot for a key", stats_slot_for_category(STATS_CAT_KEY), -1);
}

/* which items the game describes itself (USE ITEM: ids 268.., category 20 or 30) */
static void test_described(void) {
    items[268].category = STATS_CAT_USABLE;
    items[275].category = STATS_CAT_KEY;
    items[271].category = 255; /* an unused slot */
    items[267].category = STATS_CAT_USABLE; /* below USE ITEM's list */
    items[300].category = items[301].category = items[299].category = STATS_CAT_USABLE;
    EXPECT("usable", stats_item_described(items, 268), 1);
    EXPECT("key", stats_item_described(items, 275), 1);
    EXPECT("unused slot", stats_item_described(items, 271), 0);
    EXPECT("below the list", stats_item_described(items, 267), 0);
    EXPECT("weapon", stats_item_described(items, SWORD), 0);
    EXPECT("first pitcher", stats_item_described(items, 299), 1);
    EXPECT("placeholder 300", stats_item_described(items, 300), 0);
    EXPECT("placeholder 301", stats_item_described(items, 301), 0);
    EXPECT("past the table", stats_item_described(items, STATS_ITEMS), 0);
    EXPECT("none", stats_item_described(items, -1), 0);
}

static void test_small(void) {
    unsigned int whole, tenths;
    uint16_t levels[9] = {33, 13, 12, 0, 0, 0, 0, 0, 0}, resist[9] = {100, 100, 100, 0, 0, 0, 0, 0, 0};

    stats_weight_shown(11, &whole, &tenths);
    EXPECT("weight whole", whole, 2);
    EXPECT("weight tenths", tenths, 4);
    EXPECT("repair cost", stats_repair_cost(&items[SWORD]), 10); /* 8*2/3 = 5, x (12 - 10) */
    items[SWORD].durability = 0;
    EXPECT("repair cost broken", stats_repair_cost(&items[SWORD]), 120);
    items[SWORD].durability = 10;
    EXPECT("damage", stats_damage_to_creature(levels, resist, 5120, 0, 0), 29); /* 17 + 6 + 6 */
    EXPECT("damage crit", stats_damage_to_creature(levels, resist, 5120, 1, 0), 87);
    EXPECT("damage centre", stats_damage_to_creature(levels, resist, 5120, 0, 1), 58);
    EXPECT("damage half gauge", stats_damage_to_creature(levels, resist, 2560, 0, 0), 14);
}

int main(void) {
    make_items();
    test_sword();
    test_dark_sword();
    test_magic_attack();
    test_slow_cursed();
    test_shield();
    test_cap();
    test_put();
    test_small();
    test_described();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("stats model: all figures as worked by hand\n");
    return 0;
}
