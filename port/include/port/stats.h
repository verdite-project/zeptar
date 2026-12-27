/*
 * The extended stats (docs/STATS.md): panels beside the game's item screens with what the game keeps from you (the
 * true figures, the hidden effects, a compare against what you wear). Safe to include from game code.
 *
 * The game side (game/st_stats.c) records what the screens have in focus (the decomp's KF_PORT_HOOK menu_focus and
 * ground_item_held/released sites) and copies, read only, what the panels need (st_stats_read). The model
 * (port/stats/stats_model.h) computes the figures; the panels are port/ui/stats_view.cpp.
 */
#ifndef PORT_STATS_H
#define PORT_STATS_H

#include <port/area_room.h>
#include <port/items.h>
#include <port/magic.h>

#ifdef __cplusplus
extern "C" {
#endif

/* KF_PORT_HOOK(menu_focus, screen, id): the screens (the decomp passes these names; only the port defines them) */
enum {
    PORT_FOCUS_NONE = 0,
    PORT_FOCUS_EQUIP_ITEM,      /* menu_equip_draw_item_panel: id = the item shown for the slot (-1: none) */
    PORT_FOCUS_EQUIP_SLOT,      /* menu_equip_draw_slots: id = the slot list's row (0 helmet .. 14 left magic) */
    PORT_FOCUS_EQUIP_MAGIC,     /* menu_equip_draw_magic_list: id = the spell (effect definition 0..17; 255 none) */
    PORT_FOCUS_SHOP_BUY,        /* shop_draw_buy_list: id = the item under the cursor (-1: none) */
    PORT_FOCUS_SHOP_TRADE,      /* shop_draw_trade_list */
    PORT_FOCUS_SHOP_REPAIR,     /* shop_draw_repair_list */
    PORT_FOCUS_SHOP_CONFIRM,    /* shop_draw_confirm: the item asked about */
    PORT_FOCUS_ARRANGE,         /* the arrange screens' detail panels: the item under the cursor */
    PORT_FOCUS_EQUIP_INFO_ITEM, /* menu_equip_info_draw_item: the item shown */
    PORT_FOCUS_STATUS,          /* menu_equip_info_draw_stats: the status page (id 0) */
    PORT_FOCUS_USE_ITEM,        /* menu_use_item_draw: the item under the cursor */
    PORT_FOCUS_SOUL_POD,        /* menu_attribute_points_draw: the attribute selected (0..13) */
    PORT_FOCUS_BOOK_ENTRY,      /* menu_creature_book_draw_entry: the creature kind */
    PORT_FOCUS_RING_MAGIC,      /* menu_equip_info_draw_magic: the ring's spell grid, id = the spell under the cursor */
    PORT_FOCUS_COUNT
};

void port_hook_menu_focus(int screen, int id);
/* ground_item_pick_up: the GroundItem held (the pick-up's hold), then let go (`take`: picked up, else put back) */
void port_hook_ground_item_held(void *ground_item);
void port_hook_ground_item_released(int take);
/* the optional gameplay changes (docs/STATS.md; settings fix_weapon_element, fix_focus_speed, both off by
 * default; off, each hook changes nothing): game/st_stats.c */
void port_hook_fix_weapon_element(void);
/* (always on: the stats page's magic attacks are the ones the spells hit with; display only; not in an
 * --input replay) */
void port_hook_fix_magic_attack_display(void);
void port_hook_fix_focus_speed_magic(void);
void port_hook_fix_focus_speed_weapon(int *inc);

/* a screen's name for the logs ("equip_item", ...) */
const char *port_stats_focus_name(int screen);

/* what st_stats_read copies (read only, at the vblank, on the host's stack) */
typedef struct {
    int ready;        /* ST.EXE runs and the viewer is set up */
    int screen, id;   /* the focus drawn in the last few vblanks (PORT_FOCUS_NONE: none) */
    int slot;         /* PORT_FOCUS_EQUIP_ITEM: the equipment slot being changed (0..20); the spells: the magic
                       * slot (6 right, 12 left); else -1 */
    int spell_known;  /* PORT_FOCUS_RING_MAGIC: the ring can cast the spell under the cursor (1) or not (0); -1 */
    int held_item;    /* the item a pick-up holds, else -1 */
    /* the shops (PORT_FOCUS_SHOP_*): which list is up (PORT_FOCUS_SHOP_BUY, _TRADE or _REPAIR; the confirm box
     * asks about an entry of it), else 0; the TRADE and REPAIR lists: the rows drawn (at most 5, the item on each,
     * top down) and the row the cursor is on */
    int shop_list, shop_rows, shop_cursor;
    short shop_row_item[5];
    unsigned short equipment[21];
    unsigned short base_attributes[14];
    short attributes[14], attribute_bonuses[14];
    unsigned int status_flags;
    unsigned short hp, max_hp, mp, max_mp;
    unsigned short weapon_element_attack[6];
    unsigned short shield_element_defence;
    unsigned short timers[13][2]; /* level, peak */
    unsigned short cunes;
    /* the item records' fields the model reads (port/stats/stats_model.h StatsItem, kept apart from it) */
    struct {
        unsigned char attributes[14];
        unsigned char kind[3], amount[3];
        unsigned short weight;
        unsigned char category, max_durability, durability, price, repair_price;
        unsigned char carried; /* inventory.counts[id].count */
    } items[PORT_ITEMS_ROOM]; /* up to port_items_limit() */
    /* by the number of the magic, with the mods' (port/magic.h) */
    unsigned short spell_mp[PORT_MAGIC_ROOM];
    unsigned short spell_element_damage[PORT_MAGIC_ROOM][6];
    /* the attribute point screen: points left and those placed so far (bonus[14]) */
    short sp_left, sp_placed[14];
    /* the creature book: the kinds seen and killed (game_progress.creature_kind_bits), the book's HP for the kind in
     * focus (PORT_FOCUS_BOOK_ENTRY, else -1) */
    unsigned int kind_seen[5], kind_killed[5];
    int book_hp;
    unsigned short weapon_attack[3]; /* (weapon_element_attack follows it in the game: the 9 levels a swing hits with) */
    int area;                        /* the area loaded (-1 none) */
    /* the area's creature types (vis_table_a.types) and its placed creatures (vis_table_a.entries) */
    int type_count;
    struct {
        unsigned short kind, max_hp, resist[9];
    } types[PORT_CREATURE_TYPES_ROOM];
    int creature_count;
    struct {
        unsigned char type, alive;
        unsigned short hp;
        unsigned short drop[3];        /* item ids */
        unsigned char chance[3], open[3]; /* percent; the item can still drop (not collected) */
    } creatures[PORT_CREATURES_ROOM];
} PortStatsGame;

void st_stats_read(PortStatsGame *out);

/* a creature kind's record off the disc (port/stats/stats_creatures.c: each area's creature types; a kind placed in
 * several areas can differ between them, this is the one placed most often) */
typedef struct {
    int kind;
    unsigned short max_hp, resist[9]; /* resist: slash, smash, pierce, then the six elements */
    int placed, variants;             /* the records found for it, and how many differ */
} PortStatsCreature;
int port_stats_creature(int kind, PortStatsCreature *out); /* 0 found */

/* the settings (port/stats/stats_options.c; render.c's set_option and settings_write list the keys) */
int port_stats_set_option(const char *key, const char *value);
int port_stats_get_option(const char *key, char *out, int size);
/* the keys, NULL past the end */
const char *port_stats_option_key(int index);
int port_stats_option(const char *key); /* a key's value (0 for an unknown key) */

/*
 * --stats-test STEP[,STEP...] (the tests, docs/STATS.md): steps taken in play at the area's frame hook, each once its
 * vblank has come:
 *   V:equiv:N[:SEED]  N random equipment sets: the game's own player_sum_equipment_bonuses and
 *                     player_compute_derived_stats(0) against the model, every figure; the game's memory put back
 *   V:give:ID         item_add(ID)
 *   V:own:ID          item_add(ID), out of the bag (inventory in_bag clear: the equip info's lists show it)
 *   V:equip:SLOT:ID   put ID in SLOT as the equip screen does, and recompute as it does
 *   V:use:ID          item_use(ID), then log when each status timer it started runs out (the durations)
 *   V:report          log the viewer's figures and the model's
 *   V:seen:KIND       the creature book lists KIND (its seen bit); V:killed:KIND also counts it killed
 */
int port_stats_parse_option(int argc, char **argv, int *i);
/* The pages of figures over an item screen: page 0 is the game's own, 1 .. count those the view has for what is in focus
 * (port/ui/stats_view.cpp), one after the other at each press of the Stats key (PORT_ACT_STATS). All on the main thread.
 * port_stats_offer: the view, before each picture: `screen` (PORT_FOCUS_*) has `count` pages (0: none); the page to show,
 *   0 again when the screen is another one than the last time
 * port_stats_key: the key was pressed (the controls); `also_range`: it also selects the arrange screens' range, which
 *   keeps it there. 1: it turned a page
 * port_stats_back: Back was pressed; 1: it closed the pages and is not for the game (not on the equip screen, whose
 *   pages cover nothing the player works with) */
int port_stats_offer(int screen, int count);
int port_stats_key(int also_range);
int port_stats_back(void);
/* the page now on show is over the equip screen's own two columns of figures, which are not drawn (render_2d.c) */
int port_stats_covers_figures(void);
/* `screen` is one of the arrange screens */
int port_stats_range_screen(int screen);
/* --stats-log given */
int port_stats_logging(void);
const char *port_stats_usage(void);
typedef struct {
    unsigned int vblank;
    int op;
    int arg[3];
} PortStatsStep;
enum { PORT_STATS_EQUIV, PORT_STATS_GIVE, PORT_STATS_EQUIP, PORT_STATS_USE, PORT_STATS_REPORT, PORT_STATS_SEEN };
int port_stats_test_take(unsigned int vblank, PortStatsStep *out);
/* game/st_stats.c, from the area's frame hook (game/st_overlay.c) */
void st_stats_frame(void);

#ifdef __cplusplus
}
#endif

#endif
