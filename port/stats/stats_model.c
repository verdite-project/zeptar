/*
 * The extended stats' model (port/stats/stats_model.h, docs/STATS.md): the game's stat formulas as a pure function.
 * Each block names the decomp lines it mirrors; the integer types follow the game's (s16 rows, u16 viewer figures,
 * u8 bonus fields) so that every truncation happens where the game's does.
 */
#include "stats_model.h"

/* no host headers: the game side builds this with long=int (stats_model.h) */
static void zero(void *p, unsigned int size) {
    unsigned char *b = (unsigned char *)p;

    while (size-- != 0) {
        *b++ = 0;
    }
}

/* player_total_attributes's 11 shown slots, in record order (recs[0..10]): the slots other than 4..6, 11, 12, 15
 * and 17..20 */
static const int rec_slot[11] = {0, 1, 2, 3, 7, 8, 9, 10, 13, 14, 16};

typedef struct {
    stats_u8 weight; /* (EquipSlotRecord.weight: the u8 copy, unused by the figures) */
    stats_u8 element;
    stats_u16 element_amount;
    stats_s16 attributes[STATS_ATTRIBUTES];
} Rec;

void stats_derive(const StatsInput *in, StatsDerived *out) {
    const StatsItem *items = in->items;
    StatsRetail *v = &out->retail;
    StatsTrue *t = &out->truth;
    stats_s16 base[STATS_ATTRIBUTES], bonus[STATS_ATTRIBUTES], total[STATS_ATTRIBUTES];
    /* attributes_clamped[14] then attribute_bonuses_clamped[14], adjacent as in the scratchpad (MenuAttrScratch
     * 0x1b4, 0x1d0): the magic attack's index reaches past the first row into the second */
    stats_s16 clamped[2 * STATS_ATTRIBUTES];
    stats_s16 *bonus_clamped = clamped + STATS_ATTRIBUTES;
    /* accessory_elements[6] then armour_elements[6] (0x27a, 0x286) */
    stats_u16 elements[12];
    stats_u16 *accessory = elements, *armour = elements + 6;
    Rec recs[11];
    stats_s16 equip_weight = 0;
    stats_u16 right_attr, right_bonus, left_attr, left_bonus;
    int i, j;

    zero(out, sizeof *out);

    /* ---- player_sum_equipment_bonuses (player_equipment.c 68-205) ---- */
    {
        int a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0, a6 = 0, a7 = 0, a8 = 0;

        for (i = 0; i < 17; i++) {
            const StatsItem *item;

            if ((i >= 4 && i <= 6) || i == 11 || i == 12 || i == 15 || in->equipment[i] == STATS_NONE) {
                continue;
            }
            item = &items[in->equipment[i]];
            for (j = 0; j < 3; j++) {
                int amount = item->amount[j];

                switch (item->kind[j]) {
                case 1:
                    a1 += amount;
                    if (a1 > 100) {
                        a1 = 100;
                    }
                    break;
                case 2:
                    a2 += amount;
                    if (a2 > 100) {
                        a2 = 100;
                    }
                    break;
                case 3:
                    a3 += amount;
                    if (a3 > 20) {
                        a3 = 20;
                    }
                    break;
                case 4:
                    if (a4 >= 0) {
                        if (amount == 1) {
                            a4 = 1;
                        } else if (amount == 2) {
                            a4 = -1;
                        }
                    }
                    break;
                case 5:
                    a5 += amount;
                    if (a5 > 100) {
                        a5 = 100;
                    }
                    break;
                case 6:
                    a6 += amount;
                    if (a6 > 100) {
                        a6 = 100;
                    }
                    break;
                case 7:
                    a7 += amount;
                    if (a7 > 100) {
                        a7 = 100;
                    }
                    break;
                case 8:
                    a8 = 1;
                    break;
                }
            }
        }
        v->hp_regen_interval = (stats_u8)(a1 ? 100 / a1 : 0);
        v->mp_regen_interval = (stats_u8)(a2 ? 100 / a2 : 0);
        v->double_damage_chance = (stats_u8)(a3 * 5);
        v->equipment_light = (stats_s8)(a4 < 0 ? -1 : a4 > 0 ? 1 : 0);
        v->status_time_scale = (stats_u8)(100 - a5 * 80 / 100);
        v->hp_drain_percent = (stats_u8)a6;
        v->mp_drain_percent = (stats_u8)a7;
        v->blocks_magic = (stats_u8)a8;
        t->hp_regen_sum = (stats_u8)a1;
        t->mp_regen_sum = (stats_u8)a2;
        t->double_damage_sum = (stats_u8)a3;
        t->ailment_shorten_sum = (stats_u8)a5;
    }

    /* ---- player_total_attributes (player_stats.c 25-163) ---- */
    for (i = 0; i < STATS_ATTRIBUTES; i++) {
        base[i] = (stats_s16)in->base_attributes[i];
        bonus[i] = 0;
    }
    for (i = 0; i < 11; i++) {
        stats_u16 id = in->equipment[rec_slot[i]];

        if (id != STATS_NONE) {
            for (j = 0; j < STATS_ATTRIBUTES; j++) {
                bonus[j] = (stats_s16)(bonus[j] + items[id].attributes[j]);
            }
        }
    }
    if (in->status_flags & STATS_STATUS_SLOW) {
        bonus[1] = (stats_s16)(bonus[1] >> 1);
        base[1] = (stats_s16)(base[1] >> 1);
    }
    for (i = 0; i < STATS_ATTRIBUTES; i++) {
        total[i] = (stats_s16)(base[i] + bonus[i]);
        if (total[i] >= 1000) {
            total[i] = 999;
        }
        clamped[i] = total[i] < 0 ? 0 : total[i];
        bonus_clamped[i] = bonus[i] < 0 ? 0 : bonus[i];
    }
    for (i = 0; i < 11; i++) {
        stats_u16 id = in->equipment[rec_slot[i]];
        Rec *r = &recs[i];

        zero(r, sizeof *r);
        if (id != STATS_NONE) {
            const StatsItem *rec = &items[id];

            r->weight = (stats_u8)rec->weight;
            for (j = 0; j < STATS_ATTRIBUTES; j++) {
                r->attributes[j] = rec->attributes[j];
            }
            if (rec->kind[2] >= 9) {
                r->element = (stats_u8)(rec->kind[2] - 9);
                r->element_amount = rec->amount[2];
            }
            equip_weight = (stats_s16)(equip_weight + rec->weight); /* (slots 4 and 17 are never among the 11) */
        }
    }
    if (in->equipment[STATS_SLOT_RIGHT_MAGIC] != STATS_NONE) {
        right_attr = (stats_u16)(in->equipment[STATS_SLOT_RIGHT_MAGIC] / 3);
        right_bonus = in->spell_element_damage[in->equipment[STATS_SLOT_RIGHT_MAGIC]][right_attr];
    } else {
        right_attr = 0xffff;
        right_bonus = 0;
    }
    if (in->equipment[STATS_SLOT_LEFT_MAGIC] != STATS_NONE) {
        left_attr = (stats_u16)(in->equipment[STATS_SLOT_LEFT_MAGIC] / 3);
        left_bonus = in->spell_element_damage[in->equipment[STATS_SLOT_LEFT_MAGIC]][left_attr];
    } else {
        left_attr = 0xffff;
        left_bonus = 0;
    }
    zero(elements, sizeof elements);
    /* an element index past 5 would spill from one row into the next as in the game (no item has one) */
#define ADD(row, r) ((row)[recs[r].element] = (stats_u16)((row)[recs[r].element] + recs[r].element_amount))
    if (recs[0].element < 12 && recs[1].element < 6 && recs[2].element < 6 && recs[4].element < 12 &&
        recs[5].element < 6 && recs[6].element < 6 && recs[7].element < 6 && recs[8].element < 12 &&
        recs[9].element < 6) {
        ADD(accessory, 0);
        ADD(accessory, 8);
        ADD(accessory, 1);
        ADD(accessory, 9);
        ADD(accessory, 4);
        ADD(armour, 5);
        ADD(armour, 6);
        ADD(armour, 2);
        ADD(armour, 7);
        ADD(armour, 1);
        ADD(armour, 9);
    }
#undef ADD

    /* ---- player_compute_derived_stats (player_stats.c 175-333), apply == 0 ---- */
    v->max_hp = (stats_u16)(clamped[0] * 5 + clamped[1] + clamped[2] + clamped[3] + clamped[4] + clamped[5] +
                           clamped[6]);
    v->max_mp = (stats_u16)(clamped[7] * 5 + clamped[8] + clamped[9] + clamped[10] + clamped[11] + clamped[12] +
                           clamped[13]);
    v->physical_base = (stats_u16)(v->max_hp / 80);
    v->magic_base = (stats_u16)(v->max_mp / 80);
    if (in->status_flags & STATS_STATUS_CURSED) {
        v->physical_base = (stats_u16)(v->physical_base / 2);
        v->magic_base = (stats_u16)(v->magic_base / 2);
    }
    if (v->max_hp == 0) {
        v->max_hp = 1;
    }
    if (v->max_mp == 0) {
        v->max_mp = 1;
    }
    if (v->physical_base == 0) {
        v->physical_base = 1;
    }
    if (v->magic_base == 0) {
        v->magic_base = 1;
    }
    if (in->equipment[STATS_SLOT_RIGHT_HAND] != STATS_NONE) {
        stats_u16 *p = v->weapon_element_attack;

        v->weapon_attack[0] = (stats_u16)(v->physical_base + (bonus_clamped[4] >> 1));
        v->weapon_attack[1] = (stats_u16)(v->physical_base + (bonus_clamped[5] >> 1));
        v->weapon_attack[2] = (stats_u16)(v->physical_base + (bonus_clamped[6] >> 1));
        /* retail: [1..5] keep what they held; the loop writes [0] only (p never advances) */
        for (i = 0; i < 6; i++) {
            v->weapon_element_attack[i] = in->prev_weapon_element_attack[i];
        }
        for (i = 0; i < 6; i++) {
            stats_u16 level = 0;

            if (recs[3].element == i) {
                level = (stats_u16)(v->magic_base + (recs[3].element_amount >> 1));
                if (recs[1].element == i) {
                    level = (stats_u16)(level + (recs[1].element_amount >> 2));
                }
                if (recs[9].element == i) {
                    level = (stats_u16)(level + (recs[9].element_amount >> 2));
                }
            }
            *p = level;              /* retail */
            t->weapon_element_attack[i] = level; /* the loop as meant: one slot per element */
        }
        /* an item without an element has element 0 and amount 0: "fire" at the magic base alone, which the meant
         * loop would count; only a real fire weapon (kind2 9) has a fire level */
        if (in->equipment[STATS_SLOT_RIGHT_HAND] != STATS_NONE && items[in->equipment[STATS_SLOT_RIGHT_HAND]].kind[2] != 9) {
            t->weapon_element_attack[0] = 0;
        }
    } else {
        v->weapon_attack[0] = v->weapon_attack[1] = v->weapon_attack[2] = 0;
        zero(v->weapon_element_attack, sizeof v->weapon_element_attack);
    }
    if (right_attr != 0xffff) {
        v->magic_attack_right = (stats_u16)(v->magic_base + right_bonus + clamped[right_attr + 11] / 6);
        t->magic_attack_right = (stats_u16)(v->magic_base + right_bonus + clamped[right_attr / 2 + 11] / 6);
    } else {
        v->magic_attack_right = 0;
    }
    if (left_attr != 0xffff) {
        v->magic_attack_left = (stats_u16)(v->magic_base + left_bonus + clamped[left_attr + 11] / 6);
        t->magic_attack_left = (stats_u16)(v->magic_base + left_bonus + clamped[left_attr / 2 + 11] / 6);
    } else {
        v->magic_attack_left = 0;
    }
    v->armour_defence = (stats_u16)(v->physical_base + ((clamped[2] - recs[10].attributes[2]) >> 2));
    v->magic_defence = (stats_u16)(v->magic_base + ((clamped[9] - recs[10].attributes[9]) >> 2));
    v->shield_defence = (stats_u16)recs[10].attributes[2];
    v->shield_magic_defence = (stats_u16)recs[10].attributes[9];
    v->impact_resistance = (stats_u16)((clamped[3] >> 4) + 50);
    v->status_recovery = (stats_u16)((clamped[10] >> 4) + 50);
    v->attack_speed = (stats_u16)((clamped[1] >> 3) + 100);
    v->magic_speed = (stats_u16)((clamped[8] >> 3) + 100);
    for (i = 0; i < 6; i++) {
        v->accessory_element_bonus[i] = (stats_u16)(accessory[i] / 5);
        v->element_defence[i] = (stats_u16)(((clamped[i / 2 + 11] >> 2) + armour[i]) / 7);
    }
    v->shield_element_defence = in->prev_shield_element_defence;
    for (i = 0; i < 6; i++) {
        if (recs[10].element == i) {
            v->shield_element_defence = (stats_u16)(clamped[i / 2 + 11] + (recs[10].element_amount >> 1));
        }
    }
    {
        stats_u16 min = 0xffff, max = 0;

        for (i = 0; i < 3; i++) {
            if (max < v->weapon_attack[i]) {
                max = v->weapon_attack[i];
            }
            if (v->weapon_attack[i] < min) {
                min = v->weapon_attack[i];
            }
        }
        v->weapon_attack_min = min;
        v->weapon_attack_max = max;
    }
    v->equip_weight = (stats_u16)equip_weight;
    v->equip_weight_limit = (stats_u16)(v->max_hp / 12 + 120);
    /* player_store_attributes: the two unclamped rows */
    for (i = 0; i < STATS_ATTRIBUTES; i++) {
        v->attributes[i] = total[i];
        v->attribute_bonuses[i] = bonus[i];
    }

    for (i = 0; i < 6; i++) {
        t->armour_elements[i] = armour[i];
        t->accessory_elements[i] = accessory[i];
    }
    if (in->equipment[STATS_SLOT_LEFT_HAND] != STATS_NONE && items[in->equipment[STATS_SLOT_LEFT_HAND]].kind[2] >= 9 &&
        items[in->equipment[STATS_SLOT_LEFT_HAND]].kind[2] <= 14) {
        t->shield_element = (stats_s8)(items[in->equipment[STATS_SLOT_LEFT_HAND]].kind[2] - 9);
        t->shield_element_amount = items[in->equipment[STATS_SLOT_LEFT_HAND]].amount[2];
    } else {
        t->shield_element = -1;
    }
}

static int category_of(const StatsItem *items, stats_u16 id) {
    return id == STATS_NONE ? -1 : items[id].category;
}

int stats_put(const StatsItem *items, stats_u16 eq[STATS_SLOTS], int slot, stats_u16 id) {
    if (slot < 0 || slot >= STATS_SLOTS) {
        return -1;
    }
    /* menu_equip_pick_item (equip.c 105-185), in its order */
    if (slot == STATS_SLOT_RIGHT_RING && id != eq[STATS_SLOT_RIGHT_RING]) {
        eq[STATS_SLOT_RIGHT_MAGIC] = STATS_NONE;
    }
    if (slot == STATS_SLOT_LEFT_RING && id != eq[STATS_SLOT_LEFT_RING]) {
        eq[STATS_SLOT_LEFT_MAGIC] = STATS_NONE;
    }
    eq[slot] = id;
    if (id == STATS_NONE) {
        return 0; /* (taking an item off clears only the slot, and a ring's magic) */
    }
    if (slot == STATS_SLOT_GLOVES) {
        eq[STATS_SLOT_GLOVES_MIRROR] = id;
    }
    if (slot == STATS_SLOT_ARMOR && category_of(items, eq[STATS_SLOT_ARMOR]) == STATS_CAT_FULL_PLATE) {
        eq[STATS_SLOT_GLOVES] = STATS_NONE;
        eq[STATS_SLOT_BOOTS] = STATS_NONE;
    }
    if ((slot == STATS_SLOT_BOOTS || slot == STATS_SLOT_GLOVES) &&
        category_of(items, eq[STATS_SLOT_ARMOR]) == STATS_CAT_FULL_PLATE) {
        eq[STATS_SLOT_ARMOR] = STATS_NONE;
    }
    if (slot == STATS_SLOT_RIGHT_HAND && category_of(items, eq[STATS_SLOT_RIGHT_HAND]) == STATS_CAT_TWO_HANDED) {
        eq[STATS_SLOT_LEFT_HAND] = STATS_NONE;
    }
    if (slot == STATS_SLOT_RIGHT_RESERVE &&
        category_of(items, eq[STATS_SLOT_RIGHT_RESERVE]) == STATS_CAT_TWO_HANDED) {
        eq[STATS_SLOT_LEFT_RESERVE] = STATS_NONE;
    }
    if (slot == STATS_SLOT_LEFT_HAND && category_of(items, eq[STATS_SLOT_RIGHT_HAND]) == STATS_CAT_TWO_HANDED) {
        eq[STATS_SLOT_RIGHT_HAND] = STATS_NONE;
    }
    if (slot == STATS_SLOT_LEFT_RESERVE &&
        category_of(items, eq[STATS_SLOT_RIGHT_RESERVE]) == STATS_CAT_TWO_HANDED) {
        eq[STATS_SLOT_RIGHT_RESERVE] = STATS_NONE;
    }
    return 0;
}

int stats_item_described(const StatsItem *items, int id) {
    if (id < 268 || id >= STATS_ITEMS || id == 300 || id == 301) {
        return 0;
    }
    return items[id].category == STATS_CAT_USABLE || items[id].category == STATS_CAT_KEY;
}

int stats_slot_for_category(int category) {
    switch (category) {
    case STATS_CAT_HELMET:
        return STATS_SLOT_HELMET;
    case STATS_CAT_ARMOR:
    case STATS_CAT_FULL_PLATE:
        return STATS_SLOT_ARMOR;
    case STATS_CAT_GLOVES:
        return STATS_SLOT_GLOVES;
    case STATS_CAT_BOOTS:
        return STATS_SLOT_BOOTS;
    case STATS_CAT_RING:
        return STATS_SLOT_RIGHT_RING;
    case STATS_CAT_AMULET:
        return STATS_SLOT_AMULET;
    case STATS_CAT_WEAPON:
    case STATS_CAT_TWO_HANDED:
        return STATS_SLOT_RIGHT_HAND;
    case STATS_CAT_SHIELD:
        return STATS_SLOT_LEFT_HAND;
    case STATS_CAT_BRACELET:
        return STATS_SLOT_RIGHT_BRACELET;
    default:
        return -1;
    }
}

void stats_weight_shown(unsigned int weight, unsigned int *whole, unsigned int *tenths) {
    unsigned int w = weight * 100 / 454, t = weight * 1000 / 454;

    *whole = w;
    *tenths = (stats_u16)(t - w * 10);
}

int stats_repair_cost(const StatsItem *item) {
    int price = item->repair_price * 2 / 3 * (item->max_durability - item->durability);

    if (item->durability == 0) {
        price *= 2;
    }
    return price;
}

int stats_damage_to_creature(const stats_u16 levels[9], const stats_u16 resist[9], int power, int crit, int kind2) {
    /* creature_calc_damage (0x8004de24): sum over L != 0 of L * 50000 / (R * (1000 - L)) */
    int base = 0, i, dmg;

    for (i = 0; i < 9; i++) {
        int l = levels[i], r = resist[i] ? resist[i] : 1;

        if (l != 0 && l != 1000) { /* (1000 would divide by zero; no level comes near) */
            base += l * 50000 / (r * (1000 - l));
        }
    }
    dmg = base * (crit ? 3 : 1) * power / 5120;
    if (kind2) {
        dmg *= 2;
    }
    return dmg;
}
