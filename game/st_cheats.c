/*
 * The player's cheats, the game's side (port/include/port/cheats.h; docs/GAMEPLAY.md "Cheats"). Compiled like the
 * game: it calls ST.EXE's own functions. With every cheat off each function here only calls the game's own.
 *
 * Invincible. The game takes HP and kills in these places (decomp, src/game and src/maps):
 * - player_hit (creatures, effects, traps, spikes and burning floors; player_hit_in_radius for blasts) ->
 *   player_take_damage -> player_kill at 0 HP;
 * - player_add_hp with a negative amount: poison, curses, acid, carrying too much, effect 512 of a hit;
 * - effect_update's kinds 243..245, which drain viewer.hp itself;
 * - player_check_fall_death (player_motion.c): falling at 1152 units a frame with no floor near;
 * - area 6's frame hook, which calls player_kill on block 68 (a deadly drop).
 * CMakeLists.txt (ST_SOURCE_PORT_RENAMES) compiles those functions as st_<name>, and the ones here, under the game's
 * names, stand in front of them. A hit still lands (the flash, the push, the shield and armour's wear, the ailments)
 * but the HP stay. A fall goes on until it lands; one that never does, and the deadly drop, put the player back on the
 * ground last stood on. A shop's repair, paid in HP by choice, still costs them.
 *
 * Enemies Ignore You. A creature notices through creature_choose_action (src/maps/common/creature_commands.c, reached
 * from the area's creature_pick_move and creature_step_script hooks, whichever variants the area has): its alert
 * state is status.bytes[1], from the player's distance against the type's alert and near ranges, or from the hurt
 * script ('@', 64). For the length of those hooks the player is far beyond every range and the creature not alerted,
 * so it keeps its default actions; a dormant one still wakes when hit. Those who can be talked to are left alone (they
 * turn to face the player).
 *
 * Freeze World. The main loop's four updates of the world (objects, creatures, items on the ground, effects) are not
 * run (CMakeLists.txt, --wrap; two of them in game/st_seam_fight.c), so everything stays as the last frame left it.
 *
 * Give. The inventory is a count for each of the 314 item ids (at most 99); ids 0..265 are equipment, one of each in
 * the world, with one durability for each id. Nothing is marked as found (collected_bits, items_found), so the world
 * still holds what it held.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/area/area_ids.h>
#include <game/creature/creature.h>
#include <game/effect/effect.h>
#include <game/item/item.h>
#include <game/item/item_ids.h>
#include <game/player/player.h>
#include <game/player/player_ids.h>
#include <game/player/stats.h>
#include <game/world/lighting.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <MEMORY.H>
#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/duel_test.h>
#include <port/gameplay.h>
#include <port/host.h>
#include <port/names.h>
#include <port/savestate.h>
#include "st_seam.h"

int sprintf(char *out, const char *format, ...);

/* the game's own, renamed (CMakeLists.txt) */
void st_player_kill(int unused);
void st_player_check_fall_death(void);
void st_player_add_hp(int delta);
void st_player_hit(u16 *damage, u16 scale, u16 effect, long *from);
void st_player_hit_in_radius(u16 *damage, u16 effect, long *pos, int min, int range, int kind);
void st_effect_update(void);

/* ---- Invincible ------------------------------------------------------------------------------------------------- */

#define HP_WHILE_HIT 30000     /* more than any hit takes */
#define FALL_FRAMES 60         /* frames at a deadly speed before the fall is given up (38 cells) */
#define LANDING_FALL_FRAMES 5  /* the same put down from the camera: no floor was under it */
#define LANDED_FRAMES 3        /* the floor under the new place is measured by then */
#define STANDING 1600          /* the eye's height over the floor */
#define DEADLY_DROP_BLOCK 68   /* area 6 (src/maps/062_forgotten_region/map.c) */

static int kill_refused;   /* player_kill was asked for and not done */
static int fall_frames;
static int lost;           /* put the player back on firm ground at the next frame hook */
static StWarp ground;      /* where the player last stood */
static int ground_known;
static int landing; /* put down where the camera was, not standing yet: the frames since (0: not) */

/* no HP lost, no death: the cheat, or on the way down from the camera's place */
static int unharmed(void) {
    return port_cheat_invincible() || landing != 0;
}

void player_kill(int unused) {
    if (st_seam_behind()) {
        return; /* (a seamless door's other area: nobody is in it) */
    }
    if (unharmed()) {
        kill_refused = 1;
        return;
    }
    st_player_kill(unused);
}

void player_check_fall_death(void) {
    if (st_seam_behind()) {
        return;
    }
    if (!unharmed()) {
        st_player_check_fall_death();
        return;
    }
    if (viewer.vertical_speed < 1152 || vis_lists.floor_dist < STANDING) {
        fall_frames = 0;
        return;
    }
    if (++fall_frames > (landing != 0 ? LANDING_FALL_FRAMES : FALL_FRAMES)) {
        lost = 1;
    }
}

void player_add_hp(int delta) {
    if (delta < 0 && unharmed()) {
        return;
    }
    st_player_add_hp(delta);
}

/* HP as they were before a hit (a curse may have lowered the maximum meanwhile) */
static void hp_back(int hp) {
    viewer.hp = viewer.max_hp < hp ? viewer.max_hp : hp;
    kill_refused = 0;
}

void player_hit(u16 *damage, u16 scale, u16 effect, long *from) {
    int hp = viewer.hp;
    StRunGuard guard;

    if (st_seam_blow(damage, scale, effect, (const VECTOR *)from)) {
        return; /* (through a seamless door: game/st_seam_fight.c) */
    }
    st_duel_hit(); /* (--duel-test counts it) */
    st_run_guard_open(&guard); /* (a runner's defense: game/st_run.c) */
    if (!port_cheat_invincible() || viewer.state == VIEWER_STATE_DYING) {
        st_player_hit(damage, scale, effect, from);
    } else {
        viewer.hp = HP_WHILE_HIT;
        st_player_hit(damage, scale, effect, from);
        hp_back(hp);
    }
    st_run_guard_close(&guard);
}

void player_hit_in_radius(u16 *damage, u16 effect, long *pos, int min, int range, int kind) {
    int hp = viewer.hp;

    if (!port_cheat_invincible() || viewer.state == VIEWER_STATE_DYING) {
        st_player_hit_in_radius(damage, effect, pos, min, range, kind);
        return;
    }
    viewer.hp = HP_WHILE_HIT;
    st_player_hit_in_radius(damage, effect, pos, min, range, kind);
    hp_back(hp);
}

void effect_update(void) {
    int hp = viewer.hp;

    st_effect_update();
    if (viewer.hp < hp && unharmed()) {
        hp_back(hp);
    }
}

static void warp_here(StWarp *to) {
    to->area = area_state.loaded_area;
    to->x = viewer.position.vx >> 12;
    to->y = viewer.position.vy >> 12;
    to->z = viewer.position.vz >> 12;
    to->dx = viewer.position.vx & 0xfff;
    to->dy = viewer.position.vy & 0xfff;
    to->dz = viewer.position.vz & 0xfff;
    to->yaw = viewer.view_rot.vy;
}

static int standing(void) {
    return viewer.state == VIEWER_STATE_NORMAL && viewer.vertical_speed == 0 && vis_lists.floor_dist <= STANDING + 32;
}

/* the Land Here key: the player where the camera was. 1 when moved */
static int land_frame(void) {
    PortLandingPlace at;
    StWarp to;

    if (area_state.loading != 0 || viewer.state != VIEWER_STATE_NORMAL || !port_cheat_land_take(&at)) {
        return 0;
    }
    if (standing()) { /* (back here when there is no floor under the camera) */
        warp_here(&ground);
        ground_known = 1;
    }
    to.area = area_state.loaded_area;
    to.x = at.eye[0] >> 12;
    to.y = at.eye[1] >> 12;
    to.z = at.eye[2] >> 12;
    to.dx = (s16)(at.eye[0] & 0xfff);
    to.dy = (s16)(at.eye[1] & 0xfff);
    to.dz = (s16)(at.eye[2] & 0xfff);
    to.yaw = at.yaw;
    port_cinematic_reset("landed here");
    kill_refused = lost = fall_frames = 0;
    player_warp(&to, 0);
    viewer.vertical_speed = 0; /* (player_warp keeps it) */
    landing = 1;
    return 1;
}

/* each frame in play: the ground stood on, or back to it. 1 when the player was moved */
static int invincible_frame(void) {
    StWarp to;

    if (landing > LANDED_FRAMES && standing()) {
        landing = 0;
    } else if (landing != 0) {
        landing++;
    }
    if (!unharmed()) {
        kill_refused = lost = ground_known = fall_frames = 0;
        return 0;
    }
    if (kill_refused || lost) {
        kill_refused = lost = fall_frames = landing = 0;
        if (ground_known && ground.area == area_state.loaded_area) {
            to = ground;
        } else if (viewer.save_point.area != 0xff) {
            to = viewer.save_point; /* (turned on while falling) */
        } else {
            return 0;
        }
        port_state_notify("Returned to solid ground");
        player_warp(&to, 0);
        viewer.vertical_speed = 0; /* (player_warp keeps it) */
        return 1;
    }
    if (landing == 0 && standing() && !(area_state.loaded_area == AREA_FORGOTTEN_REGION && viewer.block == DEADLY_DROP_BLOCK)) {
        warp_here(&ground);
        ground_known = 1;
    }
    return 0;
}

/* ---- Infinite MP, Freeze World ------------------------------------------------------------------------------------- */

static int frozen_area = -1; /* the area Freeze World holds (-1: it is off) */

static void magic_frame(void) {
    if (port_cheat_infinite_mp() && viewer.state != VIEWER_STATE_DYING && viewer.mp < viewer.max_mp) {
        viewer.mp = viewer.max_mp;
    }
}

/* the cheat ends with the area it holds */
static void freeze_frame(void) {
    if (port_cheat_world_frozen() && frozen_area >= 0 &&
            (area_state.loading == 1 || area_state.loaded_area != frozen_area)) {
        port_cheat_set_world_frozen(0);
    }
    frozen_area = port_cheat_world_frozen() ? area_state.loaded_area : -1;
}

/* Not held: a scene, whose steps the doors and lifts it moves carry; and the frame after a warp, which brings the
 * creatures of the new place in */
int st_cheats_world_held(void) {
    return port_cheat_world_frozen() && area_state.loading != 1 && vis_table_a.object_sequence_state == 0 &&
           !viewer.update_all_spawns && !st_seam_behind();
}

void __real_objects_update(void);
void __real_ground_items_update(void);
void __wrap_objects_update(void);
void __wrap_ground_items_update(void);

void __wrap_objects_update(void) {
    if (!st_cheats_world_held()) {
        __real_objects_update();
    }
}

void __wrap_ground_items_update(void) {
    if (!st_cheats_world_held()) {
        __real_ground_items_update();
    }
}

/* ---- Enemies Ignore You ------------------------------------------------------------------------------------------ */

#define FAR_SQ 0x40000000 /* creatures_update's distances for a player too far to measure */
#define FAR_XZ 0x8000

static void steer_undone(Creature *e, int before) {
    int step = viewer.position.vy > e->position.vy ? 16 : viewer.position.vy < e->position.vy ? -16 : 0;

    /* creature_run_script_command's last line steers a flier (move_mode 4) to the player's height */
    if (step != 0 && e->vertical_speed == before + step) {
        e->vertical_speed = before + (e->spawn_y > e->position.vy ? 16 : e->spawn_y < e->position.vy ? -16 : 0);
    }
}

void st_cheats_creature(void (*hook)(void)) {
    Creature *e = vis_table_a.current;
    CreatureType *type = vis_table_a.current_type;
    CreatureScript *script;
    u32 dist_sq;
    s32 dist_xz;
    int alert_range, near_range, wake_range = 0, speed, attacking;

    if (!port_cheat_enemies_ignore() || e == NULL || type == NULL || (e->flags & CREATURE_FLAG_TALKS)) {
        hook();
        return;
    }
    script = e->script;
    dist_sq = e->player_dist_sq;
    dist_xz = e->player_dist_xz;
    alert_range = type->alert_range;
    near_range = type->near_range;
    speed = e->vertical_speed;
    /* (the attack commands' reach; the areas' own scenes measure player_dist_xz too, and keep it) */
    attacking = e->command == 32 || e->command == 48;
    e->player_dist_sq = FAR_SQ;
    if (attacking) {
        e->player_dist_xz = FAR_XZ;
    }
    e->touched_player = 0;
    type->alert_range = type->near_range = 0;
    if (script != NULL) {
        wake_range = script->wake_range;
        script->wake_range = 0;
    }
    e->status.bytes[1] = 1; /* alerted and out of range: creature_choose_action calms it, hurt or not */
    hook();
    e->status.bytes[1] = 0;
    if (script != NULL) {
        script->wake_range = wake_range;
    }
    type->alert_range = alert_range;
    type->near_range = near_range;
    if (e->player_dist_sq == FAR_SQ) {
        e->player_dist_sq = dist_sq;
    }
    if (attacking && e->player_dist_xz == FAR_XZ) {
        e->player_dist_xz = dist_xz;
    }
    if (e->move_mode == 4) {
        steer_undone(e, speed);
    }
}

/* ---- Give -------------------------------------------------------------------------------------------------------- */

#define COUNT_MAX 99       /* item_add's */
#define ATTRIBUTE_MAX 999  /* the soul pods' page's and player_total_attributes' */
#define SP_MAX 9999        /* the status menu and the card's title have four digits */

/* The Equip page's lists (menu_equip_info_run, src/game/menu/equip_info.c): what each has room for, and the list of
 * an item's category (-1: none) */
static const u8 list_room[10] = {20, 30, 20, 20, 35, 15, 70, 35, 20, 46};

static int equip_list(int id) {
    int category = vis_table_c.types[id].category;

    return category <= 8 ? category : category == 9 ? 6 : category == 10 ? 1
        : category == 20 || category == 30 ? (id == ITEM_CUNES || id >= 310 ? -1 : 9) : -1;
}

static void count_lists(int held[10]) {
    int id, list;

    memset(held, 0, 10 * sizeof held[0]);
    for (id = 0; id < ITEM_LIMIT; id++) {
        if (inventory.counts[id].count != 0 && (list = equip_list(id)) >= 0) {
            held[list]++;
        }
    }
}

/* equipment the game has: not the unused ids, named BLANK */
static int is_equipment(int id) {
    const char *name = st_names_item(id);

    return ITEM_IS_GEAR(id) && equip_list(id) >= 0 &&
        !(name != NULL && name[0] == 'B' && name[1] == 'L' && name[2] == 'A' && name[3] == 'N' && name[4] == 'K');
}

static int give_equipment(void) {
    int held[10];
    int id, n = 0;

    count_lists(held);
    for (id = 0; id < ITEM_LIMIT; id++) {
        if (!is_equipment(id) || inventory.counts[id].count != 0 || held[equip_list(id)] >= list_room[equip_list(id)]) {
            continue;
        }
        if (item_add(id) == 0) {
            vis_table_c.types[id].durability = vis_table_c.types[id].max_durability;
            held[equip_list(id)]++;
            n++;
        }
    }
    return n;
}

/* cunes, the light sources, the feather, the potions and cures, the wards and boosts, the ashes: item_use's own
 * effects. Left out: the keys (272..280, 303, 305), what only an area's script uses (297..301, 304) and the soul pods
 * (Max Stats does their work) */
static const u16 usable[] = {ITEM_CUNES, 268, 269, ITEM_SACRED_FEATHER, 284, 285, 286, 287, ITEM_DIVINE_SYMBOL, 290,
    291, 292, 293, 294, 295, 296, 302};

static int give_items(void) {
    unsigned int i;
    int n = 0;

    for (i = 0; i < sizeof usable / sizeof usable[0]; i++) {
        while (inventory.counts[usable[i]].count < COUNT_MAX && item_add(usable[i]) == 0) {
            n++;
        }
    }
    return n;
}

static int give_stats(void) {
    int i, total = viewer.sp_total, n = 0;

    for (i = 0; i < ATTRIBUTES; i++) {
        if (viewer.base_attributes[i] < ATTRIBUTE_MAX) {
            total += ATTRIBUTE_MAX - viewer.base_attributes[i];
            viewer.base_attributes[i] = ATTRIBUTE_MAX;
            n++;
        }
    }
    if (viewer.sp_total < SP_MAX) {
        viewer.sp_total = total < SP_MAX ? total : SP_MAX;
    }
    player_recalc_stats();
    viewer.hud_redraw = 2;
    return n;
}

static int give_repair(void) {
    int id, n = 0;

    for (id = 0; id < ITEM_LIMIT; id++) {
        ItemType *t = &vis_table_c.types[id];

        if (ITEM_IS_GEAR(id) && inventory.counts[id].count != 0 && t->durability < t->max_durability) {
            t->durability = t->max_durability;
            n++;
        }
    }
    player_update_durability_warning();
    player_recalc_stats();
    return n;
}

static void give_restore(void) {
    int i;

    if (viewer.status_flags & STATUS_DARK) {
        lighting.row_request |= 4; /* (as player_update_status when it ends) */
    }
    for (i = 0; i < 5; i++) { /* poison, paralysis, darkness, slowness, curse */
        viewer.timers.halves[i][0] = viewer.timers.halves[i][1] = 0;
    }
    viewer.status_flags &= ~(STATUS_POISON | STATUS_PARALYZE | STATUS_DARK | STATUS_SLOW | STATUS_CURSED);
    player_recalc_stats();
    viewer.hp = viewer.max_hp;
    viewer.mp = viewer.max_mp;
}

static void give_frame(void) {
    char text[200];
    int at = 0;
    unsigned int what;

    if (port_cheat_give_pending() == 0 || area_state.loading != 0 || viewer.state != VIEWER_STATE_NORMAL) {
        return;
    }
    what = port_cheat_give_take();
    if (what & PORT_GIVE_EQUIPMENT) {
        int n = give_equipment();

        at += sprintf(text + at, n == 1 ? "%d piece of equipment added. " : "%d pieces of equipment added. ", n);
    }
    if (what & PORT_GIVE_ITEMS) {
        at += sprintf(text + at, "%d items added. ", give_items());
    }
    if (what & PORT_GIVE_STATS) {
        at += sprintf(text + at, give_stats() != 0 ? "Stats raised to the maximum. "
                                                   : "Stats are already at the maximum. ");
    }
    if (what & PORT_GIVE_REPAIR) {
        int n = give_repair();

        at += sprintf(text + at, n == 0 ? "Nothing needs repair. " : n == 1 ? "%d piece of equipment repaired. "
                                                                           : "%d pieces of equipment repaired. ", n);
    }
    if (what & PORT_GIVE_RESTORE) {
        give_restore();
        at += sprintf(text + at, "HP and MP restored. ");
    }
    if (what == PORT_GIVE_ALL) {
        port_cheat_done("Everything added and restored."); /* the parts together are too long for one line */
    } else if (at > 0) {
        text[at - 1] = 0;
        port_cheat_done(text);
    }
}

/* ---- The tests' steps (--cheat-test) ------------------------------------------------------------------------------ */

static int log_every;

static void log_player(const char *what) {
    port_log("[cheat] %s: vblank %u area %d state %d hp %d/%d mp %d/%d flags %08x at %d %d %d fall %d\n", what,
        port_vblank_count, area_state.loaded_area, viewer.state, viewer.hp, viewer.max_hp, viewer.mp, viewer.max_mp,
        (unsigned int)viewer.status_flags, (int)viewer.position.vx, (int)viewer.position.vy, (int)viewer.position.vz,
        viewer.vertical_speed);
}

static void log_creatures(void) {
    const Creature *e = vis_table_a.entries;
    int i;

    for (i = 0; i < CREATURE_ROOM; i++, e++) {
        if (e->spawn_chance != 0xff && e->state == CREATURE_STATE_ACTIVE) {
            port_log("[cheat] creature #%d type %d alert %d action %d command %d range %d distance %d hp %d talks %d "
                     "dormant %d\n", i, e->type, e->status.bytes[1], (int)e->action, e->command,
                vis_table_a.types[e->type].alert_range * 256, (int)e->player_dist_xz, e->hp,
                (e->flags & CREATURE_FLAG_TALKS) != 0, e->status.bytes[3] == 2);
        }
    }
}

static void report(void) {
    int held[10];
    int i, id, kinds = 0, least = COUNT_MAX, most = 0, worn = 0;

    log_player("report");
    log_creatures();
    count_lists(held);
    for (i = 0; i < 10; i++) {
        port_log("[cheat] list %d: %d of %d\n", i, held[i], list_room[i]);
    }
    for (id = 0; id < ITEM_LIMIT; id++) {
        if (ITEM_IS_GEAR(id) && inventory.counts[id].count != 0) {
            kinds++;
            most = most > (int)inventory.counts[id].count ? most : (int)inventory.counts[id].count;
            worn += vis_table_c.types[id].durability < vis_table_c.types[id].max_durability;
        }
    }
    port_log("[cheat] equipment: %d kinds, most of one %d, worn %d, found %d\n", kinds, most, worn, viewer.items_found);
    for (id = 0; id < ITEM_LIMIT; id++) {
        if (is_equipment(id) && inventory.counts[id].count == 0) {
            least = 0;
        }
    }
    port_log("[cheat] equipment missing: %s\n", least == 0 ? "some" : "none");
    for (id = ITEM_CUNES; id < ITEM_LIMIT; id++) {
        if (inventory.counts[id].count != 0 && !ITEM_IS_GEAR(id)) {
            port_log("[cheat] item %d x%d\n", id, (int)inventory.counts[id].count);
        }
    }
    for (i = 0; i < ATTRIBUTES; i++) {
        least = i == 0 || viewer.base_attributes[i] < least ? viewer.base_attributes[i] : least;
        most = i == 0 || viewer.base_attributes[i] > most ? viewer.base_attributes[i] : most;
    }
    port_log("[cheat] attributes: %d to %d, SP %d\n", least, most, viewer.sp_total);
}

static void test_drain(int kind) {
    StEffect *was = effects.cur;
    struct StEffectDef *def = effects.def;
    StEffect e;
    Creature owner;
    int i;

    memset(&e, 0, sizeof e);
    memset(&owner, 0, sizeof owner);
    e.kind = kind;
    e.life = 100;
    e.owner.entry = &owner;
    effects.cur = &e;
    effects.def = &effects.defs[0];
    for (i = 0; i < 8; i++) {
        effect_update();
    }
    effects.cur = was;
    effects.def = def;
}

static void test_frame(void) {
    PortCheatStep s;

    while (port_cheat_test_take(port_vblank_count, &s)) {
        u16 power[9];
        int i, id;

        switch (s.op) {
        case PORT_CHEAT_STEP_INVINCIBLE:
            port_cheat_set_invincible(s.arg[0]);
            break;
        case PORT_CHEAT_STEP_IGNORE:
            port_cheat_set_enemies_ignore(s.arg[0]);
            break;
        case PORT_CHEAT_STEP_MP:
            port_cheat_set_infinite_mp(s.arg[0]);
            break;
        case PORT_CHEAT_STEP_FREEZE:
            port_cheat_set_world_frozen(s.arg[0]);
            break;
        case PORT_CHEAT_STEP_CAST:
            player_cast_magic(s.arg[0], 0);
            log_player("cast");
            break;
        case PORT_CHEAT_STEP_GIVE:
            port_cheat_give(s.arg[0]);
            break;
        case PORT_CHEAT_STEP_HP:
            viewer.hp = s.arg[0] < viewer.max_hp ? s.arg[0] : viewer.max_hp;
            break;
        case PORT_CHEAT_STEP_HIT:
            for (i = 0; i < 9; i++) {
                power[i] = s.arg[0];
            }
            log_player("before the hit");
            player_hit(power, 4096, s.arg[1], NULL);
            log_player("after the hit");
            break;
        case PORT_CHEAT_STEP_HURT:
            log_player("before the loss");
            player_add_hp(-s.arg[0]);
            log_player("after the loss");
            break;
        case PORT_CHEAT_STEP_LIFT:
            viewer.position.vy -= s.arg[0];
            log_player("lifted");
            break;
        case PORT_CHEAT_STEP_OBJECT: {
            const AreaObject *o = &vis_table_b.entries[s.arg[0]];

            if (o->position.vx == 0 && o->position.vz == 0) {
                port_log("[cheat] the area has no object %d\n", s.arg[0]);
                break;
            }
            viewer.position.vx = o->position.vx;
            viewer.position.vy = o->position.vy - STANDING;
            viewer.position.vz = o->position.vz;
            log_player("moved");
            break;
        }
        case PORT_CHEAT_STEP_DRAIN:
            log_player("before the drain");
            test_drain(s.arg[0]);
            log_player("after the drain");
            break;
        case PORT_CHEAT_STEP_WOUND: {
            Creature *e = &vis_table_a.entries[s.arg[0]];

            for (i = 0; i < 9; i++) {
                power[i] = 60;
            }
            if (e->spawn_chance != 0xff && e->state == CREATURE_STATE_ACTIVE) {
                i = creature_take_damage(e, 0, 400, power, 0);
                port_log("[cheat] creature #%d wounded by %d: hp %d\n", s.arg[0], i, e->hp);
            } else {
                port_log("[cheat] creature #%d is not in play\n", s.arg[0]);
            }
            break;
        }
        case PORT_CHEAT_STEP_WEAR:
            for (id = 0; id < ITEM_LIMIT; id++) {
                if (ITEM_IS_GEAR(id) && inventory.counts[id].count != 0 && vis_table_c.types[id].max_durability > 1) {
                    vis_table_c.types[id].durability = 1;
                }
            }
            break;
        case PORT_CHEAT_STEP_LOG:
            log_every = s.arg[0];
            break;
        case PORT_CHEAT_STEP_REPORT:
            report();
            break;
        }
    }
    if (log_every > 0 && viewer.frame_count % log_every == 0) {
        log_player("log");
        log_creatures();
    }
}

int st_cheats_frame(void) {
    freeze_frame();
    if (land_frame() || invincible_frame()) {
        return 1;
    }
    magic_frame();
    test_frame();
    give_frame();
    return 0;
}
