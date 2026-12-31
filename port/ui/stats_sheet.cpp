// What the game keeps from you about what is in focus, as words and numbers: port/ui/stats_sheet.h
//
// - The figures: the item in focus against what is worn in its slot, as they would be with it on (the model,
//   port/stats/stats_model.c, the game's own formulas).
// - Special: what the item does that no screen shows (regeneration, double damage, drain, light, seal, its element
//   and what that element does from this slot, the shield's figures that count only while raised), its durability
//   and repair price; a ring's magics (the spells it lets you equip, with the spell card's figures).
// - An item held up in play: its name; the figures a piece of equipment changes most, a ring's spells, what is
//   wrong with it; a consumable the game's own description.
#include "stats_sheet.h"

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "stats_names.h"
#include "ui_text.h"

extern "C" {
#include <port/magic.h>
#include <port/names.h>
#include <port/release_text.h>
#include <port/stats.h>
#include "../stats/stats_model.h"
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace {

using hud::Ink;

PortStatsGame game; // (big: kept here, not on the stack)
StatsItem items[STATS_ITEMS];

std::string words(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string words(const char *format, ...) {
    char buf[256];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    return buf;
}

// a sheet being written, with the line the log has of it (in the order written, which the sheet does not keep)
class Writer {
public:
    explicit Writer(StatsSheet &sheet) : sheet_(sheet) {}

    void title(const std::string &text) {
        sheet_.title = text;
        log(text);
    }
    void against(const std::string &shown, const std::string &logged) {
        sheet_.against = shown;
        log(logged);
    }
    // (nothing for an empty row)
    void held(const hud::Row &row) {
        for (const hud::Words &words : row) {
            log(words.text);
        }
        if (!row.empty()) {
            sheet_.held.push_back(row);
        }
    }
    void note(Ink ink, const std::string &text) {
        sheet_.notes.push_back({ink, text});
        log(text);
    }
    void special(Ink ink, const std::string &text) {
        sheet_.special.push_back({ink, text});
        log(text);
    }
    // the value `then`, and how it differs from `now` (more is better)
    void figure(StatsGroup group, const std::string &label, int now, int then) {
        const std::string change = then != now ? words("%+d", then - now) : "";
        sheet_.figures.push_back({group, label, std::to_string(then), change, then > now ? Ink::good : Ink::bad});
        log(label + " " + std::to_string(then) + (change.empty() ? "" : " " + change));
    }
    void value(StatsGroup group, const std::string &label, const std::string &value, const std::string &logged_label) {
        sheet_.figures.push_back({group, label, value, "", Ink::good});
        log(logged_label + " " + value);
    }
    // a weight in the game's units (as the equip screen shows it): `logged` its line in the log
    void weight(const std::string &label, const std::string &value, int tenths, Ink ink, const std::string &logged) {
        sheet_.figures.push_back({StatsGroup::more, label, value, tenths != 0 ? words("%+.1f", tenths / 10.0) : "", ink});
        log(logged);
    }
    // (nothing for an empty text)
    void log(const std::string &text) {
        if (!text.empty()) {
            log_ += (log_.empty() ? "" : " | ") + text;
        }
    }
    const std::string &logged() const { return log_; }

private:
    StatsSheet &sheet_;
    std::string log_;
};

const char *spell_name(int kind) {
    const char *s = st_names_spell(kind);
    return s != nullptr && s[0] != 0 ? s : "?";
}

const char *item_name(int id) {
    const char *s = id >= 0 && id < STATS_ITEMS ? st_names_item(id) : nullptr;
    return s != nullptr ? s : "?";
}

std::string weight_text(unsigned int w) {
    const int tenths = port_shown_weight_tenths(port_disc_release()->language, (int)w);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d.%d", tenths / 10, tenths % 10);
    return buf;
}

// Regeneration as points a second: the game gives 1 point on each tick the interval divides (player_update), so
// 15 / interval a second (Game Speed 100%). The interval is 100 / the bonus sum, whole ticks, so past a sum of 50 it
// stays at 1 tick.
std::string regen_rate(int interval) {
    char buf[64];
    double r = (double)STATS_TICKS_PER_SECOND / interval;
    if (r == (int)r) {
        std::snprintf(buf, sizeof buf, "%d a second", (int)r);
    } else {
        std::snprintf(buf, sizeof buf, "%.1f a second", r);
    }
    if (interval == 1) {
        std::strncat(buf, " (the most)", sizeof buf - std::strlen(buf) - 1);
    }
    return buf;
}

std::string seconds(double ticks) {
    char buf[32];
    double s = ticks / STATS_TICKS_PER_SECOND;
    std::snprintf(buf, sizeof buf, s < 10.0 ? "%.1f s" : "%.0f s", s);
    return buf;
}

// ---- the model's input from the snapshot ------------------------------------------------------------------------
void load_items() {
    for (int i = 0; i < port_items_limit(); i++) {
        StatsItem &it = items[i];
        std::memcpy(it.attributes, game.items[i].attributes, 14);
        std::memcpy(it.kind, game.items[i].kind, 3);
        std::memcpy(it.amount, game.items[i].amount, 3);
        it.weight = game.items[i].weight;
        it.category = game.items[i].category;
        it.max_durability = game.items[i].max_durability;
        it.durability = game.items[i].durability;
        it.price = game.items[i].price;
        it.repair_price = game.items[i].repair_price;
    }
}

void input_from(StatsInput &in, const uint16_t *equipment) {
    std::memset(&in, 0, sizeof in);
    in.items = items;
    std::memcpy(in.equipment, equipment, sizeof in.equipment);
    std::memcpy(in.base_attributes, game.base_attributes, sizeof in.base_attributes);
    in.status_flags = game.status_flags;
    std::memcpy(in.spell_element_damage, game.spell_element_damage, sizeof in.spell_element_damage);
    for (int i = 0; i < port_magic_limit(); i++) {
        in.spell_like[i] = static_cast<uint16_t>(port_magic_like(i));
    }
    std::memcpy(in.prev_weapon_element_attack, game.weapon_element_attack, sizeof in.prev_weapon_element_attack);
    in.prev_shield_element_defence = game.shield_element_defence;
}

// a swing's element level for element e, as the game means it (each element its own, what fix_weapon_element
// makes it; the owner's call: the panels show the intended effect, the fix switch or not, docs/STATS.md)
int element_attack(const StatsDerived &s, int e) {
    return s.truth.weapon_element_attack[e];
}

bool is_equipment(int category) {
    return stats_slot_for_category(category) >= 0;
}

// the equip screen's slot list rows (menu_equip_draw_slots) -> equipment slots
const int row_slot[15] = {8, 9, 2, 10, 3, 4, 16, 17, 1, 14, 7, 0, 6, 13, 12};

// the quick items' slots in player_update's order (quick item 1 .. 5)
const int quick_slot[5] = {5, 19, 11, 20, 18};

// a slot's name as the equip screen's slot list names it (STAT.T member 0, 900 + row: "R HAND"); the quick items,
// which that list does not show, "QUICK 1" .. "QUICK 5"
std::string slot_name(int s) {
    for (int r = 0; r < 15; r++) {
        if (row_slot[r] == s) {
            const char *m = st_names_message(0, 900 + r);
            if (m != nullptr && m[0] != 0) {
                return m;
            }
            static const char *const fallback[15] = {"HELMET", "ARMOR",  "GLOVES", "BOOTS",  "R HAND",
                                                     "R RESR", "L HAND", "L RESR", "R BRAC", "L BRAC",
                                                     "AMULET", "R RING", "R MAG",  "L RING", "L MAG"};
            return fallback[r];
        }
    }
    for (int q = 0; q < 5; q++) {
        if (quick_slot[q] == s) {
            return "QUICK " + std::to_string(q + 1);
        }
    }
    return "?";
}

// the slots an item is worn in. The slots hold item ids and the inventory a count per id (inventory.counts), so the
// copies of one item are one entry everywhere (one row in a list, one durability in its record): "which copy" does
// not exist in the game's data, only how many of the id are in slots. Not the magic slots (they hold spells) nor
// the gloves' mirror (set with the gloves)
int worn_slots(int item, int out[STATS_SLOTS]) {
    int n = 0;
    for (int s = 0; s < STATS_SLOTS && item >= 0; s++) {
        if (s != STATS_SLOT_RIGHT_MAGIC && s != STATS_SLOT_LEFT_MAGIC && s != STATS_SLOT_GLOVES_MIRROR &&
            game.equipment[s] == (uint16_t)item) {
            out[n++] = s;
        }
    }
    return n;
}

// ---- what is in focus -------------------------------------------------------------------------------------------
struct Focus {
    int item = -1;      // the item the panels are about
    int slot = -1;      // the slot it would go to (compare), -1 none
    bool compare = false;
    bool take_off = false; // the equip list's "none": the slot emptied
    bool status = false;   // the equip info's figure page: the figures it does not show
    bool pick_up = false;  // in play, an item held up to take or put back
    bool shop = false;     // a shop's list or its confirm box (they show no description)
    bool own = false;      // a shop list of the player's own items (TRADE, REPAIR) or its confirm box: worn or not
    int soul_attr = -1;    // the Soul Pod's attribute screen: the attribute selected (0..13)
    int spell = -1;        // the equip screen's magic list, the ring's spell grid: the spell (0..17, a mod's from 256)
    int spell_slot = -1;   // its magic slot (6 right, 12 left), -1 unknown
    int kind = -1;         // the creature book's entry page: the creature kind
    const char *where = "";
};

Focus focus_now() {
    Focus f;
    const PortStatsGame &g = game;
    switch (g.screen) {
    case PORT_FOCUS_EQUIP_ITEM:
        f.where = "equip";
        f.slot = g.slot;
        f.compare = g.slot >= 0;
        f.item = g.id;
        f.take_off = g.id < 0;
        break;
    case PORT_FOCUS_EQUIP_SLOT:
        f.where = "equip slots";
        if (g.id >= 0 && g.id < 15 && g.id != 12 && g.id != 14) {
            int s = row_slot[g.id];
            f.item = g.equipment[s] != STATS_NONE ? g.equipment[s] : -1;
            f.slot = s;
        }
        break;
    case PORT_FOCUS_EQUIP_MAGIC:
    case PORT_FOCUS_RING_MAGIC:
        f.where = port_stats_focus_name(g.screen);
        if (port_magic_like(g.id) >= 0 && port_magic_like(g.id) < PORT_MAGIC_DISC) {
            f.spell = g.id;
            f.spell_slot = g.slot;
        }
        break;
    case PORT_FOCUS_SOUL_POD:
        f.where = "soul pod";
        f.soul_attr = g.id >= 0 && g.id < 14 ? g.id : 0;
        break;
    case PORT_FOCUS_BOOK_ENTRY:
        f.where = "book";
        f.kind = g.id >= 0 && g.id < 151 ? g.id : -1;
        break;
    case PORT_FOCUS_STATUS:
        f.where = "status";
        f.status = true;
        break;
    case PORT_FOCUS_SHOP_BUY:
    case PORT_FOCUS_SHOP_TRADE:
    case PORT_FOCUS_SHOP_REPAIR:
    case PORT_FOCUS_SHOP_CONFIRM:
        f.shop = true;
        f.own = g.shop_list == PORT_FOCUS_SHOP_TRADE || g.shop_list == PORT_FOCUS_SHOP_REPAIR;
        [[fallthrough]];
    case PORT_FOCUS_ARRANGE:
    case PORT_FOCUS_EQUIP_INFO_ITEM:
        f.where = port_stats_focus_name(g.screen);
        f.item = g.id >= 0 && g.id < STATS_ITEMS ? g.id : -1;
        break;
    default:
        if (g.held_item >= 0) {
            f.where = "pick-up";
            f.item = g.held_item;
            f.pick_up = true;
        }
        break;
    }
    if (f.item >= 0 && f.slot < 0 && g.screen != PORT_FOCUS_EQUIP_SLOT && is_equipment(items[f.item].category)) {
        f.slot = stats_slot_for_category(items[f.item].category);
        f.compare = true;
    }
    return f;
}

// what the shops' lists of your own items (TRADE, REPAIR) and their confirm box say of the entry: whether it is worn, and
// where (the equip screen's slot names). An item's copies are one entry (worn_slots): with more carried than worn, the
// line says how many of them are worn. The TRADE lists leave out every item worn (shop_run skips an id that is in
// any slot, spare copies too), so there it is never worn. True: it is worn
bool write_worn(Writer &w, const Focus &f) {
    int s[STATS_SLOTS];
    int n = worn_slots(f.item, s);
    if (n == 0) {
        w.note(Ink::dim, game.shop_list == PORT_FOCUS_SHOP_TRADE ? "Not worn (this list hides worn items)." : "Not worn.");
        return false;
    }
    std::string where;
    for (int i = 0; i < n; i++) {
        where += (i ? ", " : "") + slot_name(s[i]);
    }
    w.note(Ink::good, "Equipped (" + where + ")");
    int carried = game.items[f.item].carried;
    if (carried > n) {
        w.note(Ink::dim, words("%d of the %d carried; copies share this row and one durability.", n, carried));
    }
    return true;
}

std::string element_label(int e, const char *what) {
    return std::string(element_name(e)) + " " + what;
}

int tenths_of(unsigned int weight) {
    return port_shown_weight_tenths(port_disc_release()->language, (int)weight);
}

void write_magic_attacks(Writer &w, const StatsDerived &a, const StatsDerived &b) {
    if (a.truth.magic_attack_right != 0 || b.truth.magic_attack_right != 0) {
        w.figure(StatsGroup::more, "Magic R", a.truth.magic_attack_right, b.truth.magic_attack_right);
    }
    if (a.truth.magic_attack_left != 0 || b.truth.magic_attack_left != 0) {
        w.figure(StatsGroup::more, "Magic L", a.truth.magic_attack_left, b.truth.magic_attack_left);
    }
}

void write_element_defenses(Writer &w, const StatsRetail &x, const StatsRetail &y) {
    for (int e = 0; e < 6; e++) {
        w.figure(StatsGroup::element, element_label(e, "def"), x.element_defence[e], y.element_defence[e]);
    }
}

// the attacks: the three kinds', then those of the elements the damage code adds to a swing
void write_attacks(Writer &w, const StatsDerived &a, const StatsDerived &b) {
    for (int i = 0; i < 3; i++) {
        w.figure(StatsGroup::gear, std::string(attribute_short(4 + i)) + " atk", a.retail.weapon_attack[i],
                 b.retail.weapon_attack[i]);
    }
    for (int e = 0; e < 6; e++) {
        int u = element_attack(a, e), v = element_attack(b, e);
        if (u != 0 || v != 0) {
            w.figure(StatsGroup::gear, element_label(e, "atk"), u, v);
        }
    }
}

// the item against what is worn in its slot: `a` the figures now, `b` with it on
void write_compare(Writer &w, const Focus &f, const StatsDerived &a, const StatsDerived &b) {
    const StatsRetail &x = a.retail, &y = b.retail;
    const int worn = f.slot >= 0 ? game.equipment[f.slot] : STATS_NONE;
    if (f.take_off) {
        const std::string without = std::string("Without ") + (worn != STATS_NONE ? item_name(worn) : "anything");
        w.title(without);
        w.against(without, "");
    } else {
        w.title(item_name(f.item));
        const bool said = f.own && write_worn(w, f);
        if (worn != f.item) {
            w.against(std::string("vs ") + (worn != STATS_NONE ? item_name(worn) : "nothing"),
                      std::string("against ") + (worn != STATS_NONE ? item_name(worn) : "nothing worn"));
        } else {
            w.against("Worn now", said ? "" : "worn now");
        }
    }
    if (f.slot == STATS_SLOT_RIGHT_RESERVE || f.slot == STATS_SLOT_LEFT_RESERVE) {
        w.note(Ink::dim, "Reserve slots add no weight or stats until swapped into the hand.");
    }
    w.figure(StatsGroup::health, "Max HP", x.max_hp, y.max_hp);
    w.figure(StatsGroup::magic, "Max MP", x.max_mp, y.max_mp);
    write_attacks(w, a, b);
    w.figure(StatsGroup::gear, "Defense", x.armour_defence, y.armour_defence);
    w.figure(StatsGroup::gear, "Magic def", x.magic_defence, y.magic_defence);
    if (x.shield_defence != 0 || y.shield_defence != 0) {
        w.figure(StatsGroup::more, "Shield up", x.shield_defence, y.shield_defence);
    }
    write_element_defenses(w, x, y);
    write_magic_attacks(w, a, b);
    // the weight against the limit
    const int tenths = tenths_of(y.equip_weight) - tenths_of(x.equip_weight);
    const std::string weight = weight_text(y.equip_weight), limit = weight_text(y.equip_weight_limit);
    w.weight("WGT", weight + "/" + limit, tenths, tenths < 0 ? Ink::good : Ink::bad,
             words("Weight %s / %s %+.1f", weight.c_str(), limit.c_str(), tenths / 10.0));
    if (y.equip_weight > y.equip_weight_limit) {
        w.note(Ink::bad, "Over the limit: slower walk, HP lost every second.");
    }
    for (int i = 0; i < 14; i++) {
        if (x.attributes[i] != y.attributes[i]) {
            w.figure(StatsGroup::attribute, attribute_short(i), x.attributes[i], y.attributes[i]);
        }
    }
    if (game.max_hp > y.max_hp && game.hp > y.max_hp) {
        w.note(Ink::bad, words("HP would drop to %d.", y.max_hp));
    }
}

// the shots a cast fires (player_cast_magic, player_fire_magic_shot), 0: not a spell anyone casts
int spell_shots(int kind) {
    static const int shots[18] = {1, 1, 0, 4, 1, 0, 1, 2, 0, 3, 1, 0, 2, 1, 0, 1, 1, 0};
    kind = port_magic_like(kind);
    return kind >= 0 && kind < 18 ? shots[kind] : 0;
}

// the level a spell's hit carries with figures `x` (effect_emit: magic base + the spell's element power + PARTICLE /
// MELTING / SOUL / 6; the hit then x3), as the spell card shows it
int spell_level(const StatsRetail &x, int kind) {
    int e = port_magic_like(kind) / 3, attr = 11 + port_magic_like(kind) / 6;
    int a = x.attributes[attr] < 0 ? 0 : x.attributes[attr] > 999 ? 999 : x.attributes[attr];
    return x.magic_base + game.spell_element_damage[kind][e] + a / 6;
}

// the spells ring `item` lets you equip, the disc's then the mods'; none for any other item
std::vector<int> spells_of_ring(int item) {
    std::vector<int> out;
    if (items[item].category != STATS_CAT_RING) {
        return out;
    }
    const int spells = st_names_ring_spells(item);
    for (int k = 0; spells > 0 && k < STATS_SPELLS; k++) {
        if ((spells >> k & 1) != 0 && spell_shots(k) != 0) {
            out.push_back(k);
        }
    }
    std::array<unsigned short, PORT_MAGIC_OF_RING> added{};
    const int count = port_magic_of_ring(item, added.data());
    out.insert(out.end(), added.begin(), added.begin() + count);
    return out;
}

// one of a ring's magics on the ring's card
void write_ring_spell(Writer &w, const StatsRetail &x, int kind) {
    w.special(Ink::text, spell_name(kind));
    w.special(Ink::dim, words("%s, %d MP, %d shot%s, level %d", element_name(port_magic_like(kind) / 3), game.spell_mp[kind],
                              spell_shots(kind), spell_shots(kind) == 1 ? "" : "s", spell_level(x, kind)));
}

// one of an item's three hidden bonuses, `kind` by `n`, in our words; false for none that does anything from its slot
bool write_bonus(Writer &w, const StatsItem &it, int j, const StatsDerived &with, const StatsDerived &without) {
    const int k = it.kind[j], n = it.amount[j], cat = it.category;
    if (k == 0 || (n == 0 && k != STATS_BONUS_SEAL)) {
        return false;
    }
    switch (k) {
    case STATS_BONUS_HP_REGEN:
    case STATS_BONUS_MP_REGEN: {
        int sum = k == STATS_BONUS_HP_REGEN ? with.truth.hp_regen_sum : with.truth.mp_regen_sum;
        int interval = sum ? 100 / sum : 0;
        w.special(Ink::text, words("%s regeneration %d: with your gear %s %s while below half.", k == STATS_BONUS_HP_REGEN ? "HP" : "MP",
             n, k == STATS_BONUS_HP_REGEN ? "HP" : "MP", interval ? regen_rate(interval).c_str() : "none"));
        return true;
    }
    case STATS_BONUS_DOUBLE_DAMAGE:
        w.special(Ink::text, words("Double damage: %d%% a hit (with your gear %d%%).", n * 5, with.retail.double_damage_chance));
        return true;
    case STATS_BONUS_LIGHT:
        w.special(Ink::text, n == 2 ? "Darkens vision (overrides brighter gear)." : "Brightens vision a little.");
        return true;
    case STATS_BONUS_AILMENT_SHORTEN:
        w.special(Ink::text, words("Shorter ailments: %d (with your gear: %d%% of normal length).", n,
             with.retail.status_time_scale));
        return true;
    case STATS_BONUS_HP_DRAIN:
        w.special(Ink::text, words("Drains HP: heals %d%% of the damage you deal.", n));
        return true;
    case STATS_BONUS_MP_DRAIN:
        w.special(Ink::text, words("Drains MP: %d%% of the damage you deal back as MP.", n));
        return true;
    case STATS_BONUS_SEAL:
        w.special(Ink::text, words("Seals magic: no spells while worn (unless %s is active).", item_name(296)));
        return true;
    default:
        break;
    }
    if (j != 2 || k < 9 || k > 14) {
        return false;
    }
    int e = k - 9;
    if (cat == STATS_CAT_HELMET || cat == STATS_CAT_ARMOR || cat == STATS_CAT_FULL_PLATE ||
        cat == STATS_CAT_GLOVES || cat == STATS_CAT_BOOTS || cat == STATS_CAT_BRACELET) {
        w.special(Ink::text, words("%s %d: %s defense %+d.", element_name(e), n, element_name(e),
             with.retail.element_defence[e] - without.retail.element_defence[e]));
    } else if (cat == STATS_CAT_SHIELD) {
        w.special(Ink::text, words("%s %d: %s defense +%d while the shield is raised.", element_name(e), n,
             element_name(e), n / 2));
    } else if (cat == STATS_CAT_WEAPON || cat == STATS_CAT_TWO_HANDED) {
        w.special(Ink::text, words("%s %d: %s damage on each hit, level %d.", element_name(e), n, element_name(e),
             with.truth.weapon_element_attack[e]));
    } else {
        // rings and the amulet: the game's accessory element bonus (amount / 5)
        w.special(Ink::text, words("%s %d: %s attacks +%d.", element_name(e), n, element_name(e),
             with.retail.accessory_element_bonus[e] - without.retail.accessory_element_bonus[e]));
    }
    return true;
}

// what an item does that no screen shows: our words, from its record
void write_special(Writer &w, const Focus &f, const StatsDerived &with, const StatsDerived &without) {
    const StatsItem &it = items[f.item];
    const int cat = it.category;
    const bool equipment = is_equipment(cat);
    bool any = false;
    w.log("Special");
    if (game.items[f.item].carried != 0) {
        w.special(Ink::dim, words("You carry %d.", game.items[f.item].carried));
    }
    if (port_stats_option("stats_spoilers") >= 1 && equipment) {
        for (int j = 0; j < 3; j++) {
            any = write_bonus(w, it, j, with, without) || any;
        }
        if (cat == STATS_CAT_SHIELD && (it.attributes[2] != 0 || it.attributes[9] != 0)) {
            any = true;
            w.special(Ink::text, words("Its %s %d and %s %d count only while the shield is raised.", attribute_short(2),
                                       it.attributes[2], attribute_short(9), it.attributes[9]));
        }
        int hp = 0, mp = 0;
        for (int i = 0; i < 7; i++) {
            hp += it.attributes[i] * (i == 0 ? 5 : 1);
            mp += it.attributes[7 + i] * (i == 0 ? 5 : 1);
        }
        if (hp != 0 || mp != 0) {
            any = true;
            w.special(Ink::text, words("Its attributes add %d max HP and %d max MP when worn.", hp, mp));
        }
        // a ring: the magics it lets you equip (the disc's spell word for the ring, as the equip screen's magic list
        // and EQUIP INFO's ring grid read it), each with what the spell card shows: the game has no description
        if (const std::vector<int> spells = spells_of_ring(f.item); !spells.empty()) {
            any = true;
            w.special(Ink::title, "Magic");
            for (int spell : spells) {
                write_ring_spell(w, with.retail, spell);
            }
        }
    }
    if (!any) {
        w.special(Ink::dim, equipment ? "Nothing hidden." : "Not equippable.");
    }
    if (it.max_durability != 0) {
        w.special(Ink::text, words("Durability %d / %d", it.durability, it.max_durability));
        if (it.durability < it.max_durability) {
            w.special(Ink::text, words("Repair: %d HP%s", stats_repair_cost(&it), it.durability == 0 ? " (broken: double)" : ""));
        }
    } else if (equipment) {
        w.special(Ink::dim, "Never wears out.");
    }
}

// an item's effect time in ticks, as measured (--stats-test V:use:ID), 0 unknown or none
int item_duration_ticks(int item) {
    switch (item) {
    case 268:
        return 6000;
    case 290:
    case 293:
        return 600;
    case 292:
        return 1200;
    default:
        return 0;
    }
}

// the game's own description of a consumable (USE ITEM's line, st_names_item_description), NULL where the game has
// none (stats_item_described) or the disc's text is empty
const char *consumable_description(int id) {
    const char *what = stats_item_described(items, id) ? st_names_item_description(id) : nullptr;
    return what != nullptr && what[0] != 0 ? what : nullptr;
}

// a held item's hidden effect in a few words when it does harm, else empty
std::string harm_short(int k, int n) {
    switch (k) {
    case STATS_BONUS_HP_DRAIN: return n != 0 ? words("Drains HP %d%%", n) : "";
    case STATS_BONUS_MP_DRAIN: return n != 0 ? words("Drains MP %d%%", n) : "";
    case STATS_BONUS_LIGHT: return n == 2 ? "Darkens vision" : "";
    case STATS_BONUS_SEAL: return "Seals magic";
    default: return "";
    }
}

// one of a held item's figures; what changes nothing to speak of (one point) is left out
void add_held(hud::Row &row, const std::string &label, int d) {
    if (d > 1 || d < -1) {
        row.push_back({d > 0 ? Ink::text : Ink::bad, words("%s %+d", label.c_str(), d)});
    }
}

hud::Row held_attacks(const StatsDerived &with, const StatsDerived &without) {
    hud::Row row;
    for (int i = 0; i < 3; i++) {
        add_held(row, damage_kind_name(i), with.retail.weapon_attack[i] - without.retail.weapon_attack[i]);
    }
    for (int e = 0; e < 6; e++) {
        add_held(row, element_name(e), element_attack(with, e) - element_attack(without, e));
    }
    return row;
}

hud::Row held_protection(const StatsRetail &with, const StatsRetail &without) {
    hud::Row row;
    add_held(row, "Defense", with.armour_defence - without.armour_defence);
    add_held(row, "Magic def", with.magic_defence - without.magic_defence);
    add_held(row, "Shield", with.shield_defence - without.shield_defence);
    return row;
}

hud::Row held_health(const StatsRetail &with, const StatsRetail &without) {
    hud::Row row;
    add_held(row, "Max HP", with.max_hp - without.max_hp);
    add_held(row, "Max MP", with.max_mp - without.max_mp);
    return row;
}

// what is wrong with it: nearly worn out, a hidden effect that does harm
hud::Row held_warnings(const StatsItem &it) {
    hud::Row row;
    if (it.durability * 4 < it.max_durability) {
        row.push_back({Ink::bad, words("Dura %d/%d", it.durability, it.max_durability)});
    }
    if (port_stats_option("stats_spoilers") >= 1) {
        for (int j = 0; j < 3; j++) {
            if (const std::string harm = harm_short(it.kind[j], it.amount[j]); !harm.empty()) {
                row.push_back({Ink::bad, harm});
            }
        }
    }
    return row;
}

// a held piece of equipment: only what it gives itself (its part of the figures: worn against its slot empty, the rest of
// the gear kept)
void write_held_equipment(Writer &w, int item, const StatsDerived &with, const StatsDerived &without) {
    hud::Row spells;
    for (int spell : spells_of_ring(item)) {
        spells.push_back({Ink::text, spell_name(spell)});
    }
    const hud::Row attacks = held_attacks(with, without), warnings = held_warnings(items[item]);
    hud::Row protection = held_protection(with.retail, without.retail), health = held_health(with.retail, without.retail);
    health.insert(health.end(), warnings.begin(), warnings.end());
    if (!spells.empty() || !attacks.empty()) { // (two rows: one of them for all the rest)
        protection.insert(protection.end(), health.begin(), health.end());
        health.clear();
    }
    w.held(hud::shortened(hud::Font::page, spells, held_row_most));
    w.held(attacks);
    w.held(protection);
    w.held(health);
}

// what is not worn: the game's own description (USE ITEM's line; no spoiler, the game shows it), then the measured
// duration, which no screen gives (an item's timer runs twice its peak, docs/STATS.md)
void write_consumable(Writer &w, int item, bool description, bool duration) {
    const char *what = description ? consumable_description(item) : nullptr;
    const int ticks = duration && port_stats_option("stats_spoilers") >= 1 ? item_duration_ticks(item) : 0;
    if (what == nullptr && ticks <= 0) {
        return;
    }
    w.title(item_name(item));
    if (what != nullptr) {
        w.note(Ink::text, what);
    }
    if (ticks > 0) {
        w.note(Ink::text, "Lasts " + seconds(ticks));
    }
}

// ---- the Soul Pod's attribute screen (menu_attribute_points_run) ----
// what a point in each attribute does (port/stats/stats_model.c, player_hands.c, player_damage.c), our words
const char *const attribute_blurb[14] = {
    "+5 max HP.",                                                         // STR
    "+1 max HP. Swings and bow draws faster (+1% per 16).",               // SPD
    "+1 max HP. Defense +1 per 4.",                                       // DEF
    "+1 max HP. Shorter stagger when hit (+1 impact per 16).",            // BAL
    "+1 max HP. A weapon's slash attack counts only your gear's SLA.",    // SLA
    "+1 max HP. A weapon's smash attack counts only your gear's SMH.",    // SMH
    "+1 max HP. A weapon's pierce attack counts only your gear's PIR.",   // PIR
    "+5 max MP.",                                                         // SPR
    "+1 max MP. Spells recharge faster.",                                 // FOC
    "+1 max MP. Magic defense +1 per 4.",                                 // HAM
    "+1 max MP. Ailments end sooner (+1 recovery per 16).",               // PUR
    "+1 max MP. Fire and cold: spell level +1 per 6, defense +1 per 28.", // PAR
    "+1 max MP. Poison and acid: spell level +1 per 6, defense +1 per 28; resist poison +3% per 80.", // MEL
    ("+1 max MP. Holy and dark: spell level +1 per 6, defense +1 per 28; resist paralysis, darkness, slow "
    "and curse +3% per 80."), // SOL
};

// the figures a point changes, as "Max HP +5, ..." (only those that change)
std::string figure_changes(const StatsDerived &a, const StatsDerived &b) {
    std::string out;
    auto add = [&out](const char *label, int u, int v) {
        if (u != v) {
            char buf[64];
            std::snprintf(buf, sizeof buf, "%s%s %+d", out.empty() ? "" : ", ", label, v - u);
            out += buf;
        }
    };
    const StatsRetail &x = a.retail, &y = b.retail;
    add("Max HP", x.max_hp, y.max_hp);
    add("Max MP", x.max_mp, y.max_mp);
    for (int i = 0; i < 3; i++) {
        char label[32];
        std::snprintf(label, sizeof label, "%s atk", attribute_short(4 + i));
        add(label, x.weapon_attack[i], y.weapon_attack[i]);
    }
    add("Defense", x.armour_defence, y.armour_defence);
    add("Magic def", x.magic_defence, y.magic_defence);
    for (int e = 0; e < 6; e++) {
        char label[32];
        std::snprintf(label, sizeof label, "%s def", element_name(e));
        add(label, x.element_defence[e], y.element_defence[e]);
    }
    add("Magic R", a.truth.magic_attack_right, b.truth.magic_attack_right);
    add("Magic L", a.truth.magic_attack_left, b.truth.magic_attack_left);
    add("Impact", x.impact_resistance, y.impact_resistance);
    add("Recovery", x.status_recovery, y.status_recovery);
    add("Attack speed", x.attack_speed, y.attack_speed);
    add("Magic speed", x.magic_speed, y.magic_speed);
    if (x.equip_weight_limit != y.equip_weight_limit) {
        int tenths = tenths_of(y.equip_weight_limit) - tenths_of(x.equip_weight_limit);
        char buf[64];
        std::snprintf(buf, sizeof buf, "%sweight limit %+.1f", out.empty() ? "" : ", ", tenths / 10.0);
        out += buf;
    }
    return out.empty() ? "nothing shown" : out;
}

void write_soul_pod(Writer &w, int attr) {
    StatsInput in;
    StatsDerived now, after, next;
    input_from(in, game.equipment);
    stats_derive(&in, &now);
    int placed = 0;
    for (int i = 0; i < 14; i++) {
        in.base_attributes[i] = (uint16_t)(in.base_attributes[i] + game.sp_placed[i]);
        placed += game.sp_placed[i];
    }
    stats_derive(&in, &after);
    in.base_attributes[attr] = (uint16_t)(in.base_attributes[attr] + 1);
    stats_derive(&in, &next);

    w.title(attribute_short(attr));
    w.note(Ink::text, attribute_blurb[attr]);
    if (game.sp_left > 0) {
        w.note(Ink::text, "Next point: " + figure_changes(after, next) + ".");
    }
    const std::string points = words("%d placed, %d left", placed, game.sp_left);
    w.against(points, points);
    const StatsRetail &x = now.retail, &y = after.retail;
    w.figure(StatsGroup::health, "Max HP", x.max_hp, y.max_hp);
    w.figure(StatsGroup::magic, "Max MP", x.max_mp, y.max_mp);
    w.figure(StatsGroup::gear, "Defense", x.armour_defence, y.armour_defence);
    w.figure(StatsGroup::gear, "Magic def", x.magic_defence, y.magic_defence);
    write_element_defenses(w, x, y);
    write_magic_attacks(w, now, after);
    w.figure(StatsGroup::more, "Impact", x.impact_resistance, y.impact_resistance);
    w.figure(StatsGroup::more, "Recovery", x.status_recovery, y.status_recovery);
    const int tenths = tenths_of(y.equip_weight_limit) - tenths_of(x.equip_weight_limit);
    const std::string limit = weight_text(y.equip_weight_limit);
    w.weight("WGT limit", limit, tenths, Ink::good, words("Weight limit %s %+.1f", limit.c_str(), tenths / 10.0));
}

// ticks from a cast to the gauge full again (player_start_cast, player_update_cast: both hands' runs each tick,
// a 30-run delay, then (FOC / (FOC + 1000) x 36 + 36) x 2 a run up to 5120: FOCUS's part as meant (what
// fix_focus_speed makes it; the panels show the intended effect, the fix switch or not)
int spell_recast_ticks(int focus) {
    int add = (focus * 36 / (focus + 1000) + 36) * 2;
    int runs = 30 + (5120 + add - 1) / add;
    return (runs + 1) / 2;
}

// a spell: what the game's list does not say (it shows the name and the MP)
void write_spell(Writer &w, const Focus &f, const StatsDerived &now) {
    int k = f.spell, e = port_magic_like(k) / 3, attr = 11 + port_magic_like(k) / 6; // element: fire .. dark; PARTICLE, MELTING, SOUL
    const StatsRetail &x = now.retail;
    w.title(spell_name(k));
    if (game.spell_known == 0) {
        w.note(Ink::dim, "Not on this ring");
    }
    int power = game.spell_element_damage[k][e];
    int a = game.attributes[attr] < 0 ? 0 : game.attributes[attr] > 999 ? 999 : game.attributes[attr];
    int level = x.magic_base + power + a / 6;
    w.note(Ink::text, words("%s, %d MP, %d shot%s", element_name(e), game.spell_mp[k], spell_shots(k), spell_shots(k) == 1 ? "" : "s"));
    w.note(Ink::text, words("Level %d, x3 on a hit", level));
    w.note(Ink::dim, words("base %d + spell %d + %s %d / 6", x.magic_base, power, attribute_short(attr), a));
    w.note(Ink::text, words("+1 level: %s %d or max MP %d", attribute_short(attr), (a / 6 + 1) * 6, (x.max_mp / 80 + 1) * 80));
    int ring = f.spell_slot == 12 ? STATS_SLOT_LEFT_RING : f.spell_slot == 6 ? STATS_SLOT_RIGHT_RING : -1;
    int ring_item = ring >= 0 ? game.equipment[ring] : STATS_NONE;
    if (ring_item != STATS_NONE) {
        w.note(Ink::text, words("Ring wear 1 a cast (%d / %d)", game.items[ring_item].durability, game.items[ring_item].max_durability));
    } else {
        w.note(Ink::text, "Ring wear 1 a cast");
    }
    w.note(Ink::text, "Recast " + seconds(spell_recast_ticks(game.attributes[8])));
    if (x.blocks_magic) {
        w.note(Ink::bad, "Sealed by your gear");
    }
}

// ---- the creature book ---------------------------------------------------------------------------------------
// The book's entry page shows the kind's type, HP, Soul Points, size, attacks, traits and (second page) what killing
// it adds to each attribute. Not shown: how it takes each kind of damage (creature_calc_damage: a level L against its
// weight R does L * 50000 / (R * (1000 - L)), so damage goes as 1 / R; 50 is the usual weight), the HP it really has
// where you are, how many swings it takes, and what it drops.

bool kind_bit(const unsigned int bits[5], int kind) {
    return kind >= 0 && kind < 160 && (bits[kind >> 5] >> (kind & 31) & 1) != 0;
}

// the weight's word: Weak at 40 or less (x1.25 or more against the usual 50), Strong at 63 or more (x0.8 or less),
// Immune from 1000
const char *resist_word(int r) {
    return r >= 1000 ? "Immune" : r <= 40 ? "Weak" : r >= 63 ? "Strong" : nullptr;
}

// one line of the damage kinds with the given word, each with its weight; false when there is none
bool write_resists(Writer &w, const char *word, Ink ink, const unsigned short resist[9]) {
    std::string kinds;
    for (int i = 0; i < 9; i++) {
        const char *is = resist_word(resist[i]);
        if (is != nullptr && std::strcmp(is, word) == 0) {
            kinds += (kinds.empty() ? "" : ", ") + words("%s %d", damage_kind_name(i), resist[i]);
        }
    }
    if (!kinds.empty()) {
        w.note(ink, std::string(word) + ": " + kinds);
    }
    return !kinds.empty();
}

// the record: this area's if the kind is placed here (*here), else the disc's most common one; false: none
bool creature_record(int kind, PortStatsCreature &c, bool &here) {
    here = false;
    for (int t = 0; t < game.type_count; t++) {
        if (game.types[t].kind == kind) {
            c.kind = kind;
            c.max_hp = game.types[t].max_hp;
            std::memcpy(c.resist, game.types[t].resist, sizeof c.resist);
            here = true;
            return true;
        }
    }
    return port_stats_creature(kind, &c) == 0;
}

// a full swing of what you hold (the swing's 9 levels: the three attacks, then the element attacks)
void write_swing(Writer &w, const PortStatsCreature &c, const StatsDerived &now) {
    stats_u16 levels[9];
    for (int i = 0; i < 3; i++) {
        levels[i] = now.retail.weapon_attack[i];
    }
    for (int i = 0; i < 6; i++) {
        levels[3 + i] = game.weapon_element_attack[i];
    }
    int dmg = stats_damage_to_creature(levels, c.resist, 5120, 0, 0);
    if (dmg <= 0) {
        w.note(Ink::text, "Your swing does no damage");
        return;
    }
    int hits = (c.max_hp + dmg - 1) / dmg, centre = (c.max_hp + dmg * 2 - 1) / (dmg * 2);
    w.note(Ink::text, words("Full swing %d: %d hit%s to kill", dmg, hits, hits == 1 ? "" : "s"));
    w.note(Ink::dim, words("dead center and close: %d", centre));
}

// what the placed ones drop here: each roll takes the first item in order whose chance it falls under; one line
// an item, with the range of its chance over the ones placed
void write_drops(Writer &w, int kind) {
    struct Drop {
        int item, lo, hi;
    };
    std::vector<Drop> drops;
    for (int n = 0; n < game.creature_count; n++) {
        const auto &e = game.creatures[n];
        if (game.types[e.type].kind != kind || !e.alive) {
            continue;
        }
        int below = 0;
        for (int k = 0; k < 3; k++) {
            if (!e.open[k]) {
                continue;
            }
            int chance = e.chance[k] > below ? e.chance[k] - below : 0;
            below = std::max(below, (int)e.chance[k]);
            if (chance == 0) {
                continue;
            }
            auto d = std::find_if(drops.begin(), drops.end(), [&](const Drop &x) { return x.item == e.drop[k]; });
            if (d == drops.end()) {
                drops.push_back(Drop{e.drop[k], chance, chance});
            } else {
                d->lo = std::min(d->lo, chance);
                d->hi = std::max(d->hi, chance);
            }
        }
    }
    for (const auto &d : drops) {
        w.note(Ink::text, d.lo == d.hi ? words("Drops %s %d%%", item_name(d.item), d.lo)
                                       : words("Drops %s %d-%d%%", item_name(d.item), d.lo, d.hi));
    }
}

void write_creature(Writer &w, int kind, const StatsDerived &now) {
    PortStatsCreature c;
    bool here;
    if (!creature_record(kind, c, here)) {
        return;
    }
    const char *name = st_names_creature(kind);
    bool met = kind_bit(game.kind_killed, kind);
    int spoilers = port_stats_option("stats_spoilers");
    bool show = spoilers >= 2 || (spoilers >= 1 && met);
    bool hp_differs = game.book_hp >= 0 && c.max_hp != game.book_hp && c.max_hp != 0xffff;
    if (!show && !hp_differs) {
        return;
    }
    w.title(name != nullptr ? name : "?");
    if (hp_differs) {
        w.note(Ink::text, words(here ? "HP %d here (book %d)" : "HP %d (book %d)", c.max_hp, game.book_hp));
    }
    if (!show) {
        w.note(Ink::dim, "Kill one to see more");
        return;
    }
    if (c.max_hp == 0xffff) {
        w.note(Ink::text, "Cannot be killed");
    } else {
        write_resists(w, "Weak", Ink::good, c.resist);
        write_resists(w, "Strong", Ink::bad, c.resist);
        write_resists(w, "Immune", Ink::bad, c.resist);
        write_swing(w, c, now);
    }
    write_drops(w, kind);
}

// the equip info's figure page shows HP, MP, the attack range, the magic attacks, the defences, the speeds and the
// weights: this is the rest of what the game works out for the gear worn
void write_status(Writer &w, const StatsDerived &now) {
    const StatsRetail &x = now.retail;
    w.title("More figures");
    write_attacks(w, now, now);
    write_element_defenses(w, x, x);
    write_magic_attacks(w, now, now);
    if (now.truth.shield_element >= 0 && now.truth.shield_element_amount / 2 != 0) {
        w.note(Ink::text, words("Shield raised: %s def +%d.", element_name(now.truth.shield_element), now.truth.shield_element_amount / 2));
    }
    if (port_stats_option("stats_spoilers") < 1) {
        return;
    }
    if (x.hp_regen_interval != 0) {
        w.note(Ink::text, "HP regen: " + regen_rate(x.hp_regen_interval) + " while below half.");
    }
    if (x.mp_regen_interval != 0) {
        w.note(Ink::text, "MP regen: " + regen_rate(x.mp_regen_interval) + " while below half.");
    }
    if (x.double_damage_chance != 0) {
        w.note(Ink::text, words("Double damage: %d%% a hit.", x.double_damage_chance));
    }
    if (x.hp_drain_percent != 0) {
        w.note(Ink::text, words("Drains HP: %d%% of the damage you deal.", x.hp_drain_percent));
    }
    if (x.mp_drain_percent != 0) {
        w.note(Ink::text, words("Drains MP: %d%% of the damage you deal.", x.mp_drain_percent));
    }
    if (now.truth.ailment_shorten_sum != 0) {
        w.note(Ink::text, words("Ailments last %d%% of normal length.", x.status_time_scale));
    }
    if (x.equipment_light != 0) {
        w.note(Ink::text, x.equipment_light < 0 ? "Your gear darkens vision." : "Your gear brightens vision.");
    }
    if (x.blocks_magic != 0) {
        w.note(Ink::text, "Magic sealed by your gear.");
    }
}

// the figures with what is in focus on, and with its slot empty (what is left is the item's own part)
struct ItemFigures {
    StatsDerived now, with, without;
};

ItemFigures figures_of(const Focus &f) {
    ItemFigures out;
    StatsInput in;
    input_from(in, game.equipment);
    stats_derive(&in, &out.now);
    uint16_t eq[STATS_SLOTS];
    std::memcpy(eq, game.equipment, sizeof eq);
    if (f.compare) {
        stats_put(items, eq, f.slot, f.take_off ? (uint16_t)STATS_NONE : (uint16_t)f.item);
    }
    input_from(in, eq);
    stats_derive(&in, &out.with);
    out.without = out.with;
    int own_slot = f.slot >= 0 ? f.slot : f.item >= 0 ? stats_slot_for_category(items[f.item].category) : -1;
    if (own_slot >= 0 && !f.take_off) {
        if (eq[own_slot] == (uint16_t)f.item) {
            eq[own_slot] = STATS_NONE;
        }
        input_from(in, eq);
        stats_derive(&in, &out.without);
    }
    return out;
}

void write_item(Writer &w, const Focus &f, const ItemFigures &figures) {
    const bool special = port_stats_option("stats_special") != 0;
    if (f.item >= 0 && !is_equipment(items[f.item].category)) {
        write_consumable(w, f.item, f.shop, special);
        return;
    }
    if (f.compare) {
        write_compare(w, f, figures.now, figures.with);
    }
    if (f.item >= 0 && special) {
        if (!f.compare) { // (nothing named it)
            w.title(item_name(f.item));
            if (f.own) {
                write_worn(w, f);
            }
        }
        write_special(w, f, figures.with, figures.without);
    }
}

void write_focus(Writer &w, const Focus &f) {
    const ItemFigures figures = figures_of(f);
    if (f.soul_attr >= 0) {
        write_soul_pod(w, f.soul_attr);
    } else if (f.spell >= 0) {
        write_spell(w, f, figures.now);
    } else if (f.kind >= 0) {
        write_creature(w, f.kind, figures.now);
    } else if (f.status) {
        write_status(w, figures.now);
    } else if (f.pick_up && is_equipment(items[f.item].category)) {
        w.title(item_name(f.item));
        write_held_equipment(w, f.item, figures.with, figures.without);
    } else if (f.pick_up) {
        w.title(item_name(f.item));
        if (const char *what = consumable_description(f.item); what != nullptr) {
            w.held({{Ink::text, what}});
        }
    } else {
        write_item(w, f, figures);
    }
}

void log_sheet(const Focus &f, const Writer &w) {
    static std::string last;
    if (!port_stats_logging()) {
        return;
    }
    const std::string all = std::string(f.where) + " " + std::to_string(f.item) + ": " + w.logged();
    if (all != last) {
        last = all;
        port_log("[stats] panel %s\n", all.c_str());
    }
}

// the game as it stands; false: not in a game
bool read_game() {
    st_stats_read(&game);
    if (!game.ready) {
        return false;
    }
    load_items();
    return true;
}

// `sheet` in the menus' language (docs/F1_MENU.md, "Languages"); its log is written in English before
void translate_sheet(StatsSheet &sheet) {
    const auto translate = [](std::string &text) { text = ui_text::shown(text); };
    translate(sheet.title);
    translate(sheet.against);
    for (StatsFigure &figure : sheet.figures) {
        translate(figure.label);
        translate(figure.value);
    }
    for (StatsNote &note : sheet.notes) {
        translate(note.text);
    }
    for (StatsNote &note : sheet.special) {
        translate(note.text);
    }
    for (hud::Row &row : sheet.held) {
        for (hud::Words &words : row) {
            translate(words.text);
        }
    }
}

} // namespace

StatsSheet stats_sheet_now() {
    StatsSheet sheet;
    if (!port_stats_option("stats_overlay") || !read_game()) {
        return sheet;
    }
    const Focus f = focus_now();
    sheet.screen = game.screen;
    if (f.item < 0 && !f.take_off && !f.status && f.spell < 0 && f.soul_attr < 0 && f.kind < 0) {
        return sheet;
    }
    Writer w(sheet);
    write_focus(w, f);
    log_sheet(f, w);
    translate_sheet(sheet);
    if (f.pick_up) {
        sheet.layout = StatsSheet::Layout::held; // (its name, with nothing else to say too)
    } else if (!sheet.blank()) {
        sheet.layout = game.screen == PORT_FOCUS_EQUIP_ITEM ? StatsSheet::Layout::equip
                                                              : StatsSheet::Layout::page;
    }
    return sheet;
}

bool stats_two_handed_shown() {
    return read_game() && game.screen == PORT_FOCUS_EQUIP_ITEM && game.id >= 0 &&
           game.id < STATS_ITEMS && items[game.id].category == STATS_CAT_TWO_HANDED;
}

StatsShopRows stats_shop_rows() {
    StatsShopRows rows;
    if (!port_stats_option("stats_overlay") || !read_game() ||
        (game.screen != PORT_FOCUS_SHOP_TRADE && game.screen != PORT_FOCUS_SHOP_REPAIR)) {
        return rows;
    }
    rows.trade = game.screen == PORT_FOCUS_SHOP_TRADE;
    std::string logged;
    for (int i = 0; i < game.shop_rows && i < 5; i++) {
        int slots[STATS_SLOTS];
        const bool worn = worn_slots(game.shop_row_item[i], slots) > 0;
        rows.worn.push_back(worn);
        logged += (i ? " " : "") + std::to_string(game.shop_row_item[i]) + (worn ? "*" : "");
    }
    static std::string last;
    logged = std::string(port_stats_focus_name(game.screen)) + ": " + logged + ", cursor " + std::to_string(game.shop_cursor);
    if (port_stats_logging() && logged != last && !rows.worn.empty()) {
        last = logged;
        port_log("[stats] marks %s\n", logged.c_str());
    }
    return rows;
}
