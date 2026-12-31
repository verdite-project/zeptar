/*
 * Unlock with keys you carry (settings key auto_key, default on; docs/GAMEPLAY.md): examining a door, gate or
 * key-worked mechanism locked with a key the player holds uses that key on it, as the item menu would, and the
 * examine goes on to open it.
 *
 * The game's own paths (decomp):
 * - player_examine (src/game/item/item.c) walks the table B entries in reach (object_find_usable from the
 *   viewer's position, 1600 up). A door, model door, gate or item gate whose params.door.lock is not
 *   DOOR_UNLOCKED only plays play_locked_sound (silent for the switch-worked codes 0xf0..0xf3); an unlocked
 *   shut one starts opening.
 * - item_use (src/game/item/item_use.c), from the item menu (menu_use_item_run) or a quick-use slot, for the
 *   keys 272..280 (FIERY KEY .. IRON KEY): walks the same entries from the same point and offers the key to
 *   each (object_try_key, src/game/object/object.c). A shut door/gate whose lock is key - DOOR_KEY_ITEM_BASE
 *   gets lock = DOOR_UNLOCKED; then play_unlock_sound, or for the FLOODGATE KEY (276) the area's item_used
 *   hook (map_use_key_on_object in area 21); the FLOODGATE KEY and the KEY OF DELUSION (278) are used up
 *   (item_take), the other keys are kept. An entry that is not a shut door ends the walk (nothing happens),
 *   a lock >= 0xfe is skipped, a lock of another key ends it with play_cancel_sound.
 *   area_save_snapshot records lock == DOOR_UNLOCKED in game_progress.objects_unlocked.
 *
 * KF_PORT_HOOK(examine_object, b) (the decomp's acranon/port-hook-examine) runs as player_examine reaches each
 * entry, before it acts on it. With auto_key on, for a shut door-like entry (the four kinds player_examine
 * plays the locked sound for) locked with key k (lock 0..8) while inventory holds item 272 + k, this first
 * replays item_use's walk without changing anything, and only if that walk would reach this entry and unlock
 * it, calls item_use(272 + k) itself: the game's own routine, so the lock, the key count, the quick-use slots,
 * the area hook, the sound and player_stop_motion are exactly what the menu's use would leave. player_examine
 * then finds the entry unlocked and opens it (the one press the menu path takes two for). item_use's walk sets
 * vis_lists (the radius) and the use result; both are put back so the rest of the examine runs as it would.
 * The port's on-screen line shows "Unlocked with <key>" (the game has no such message), the key's name the
 * game's own (port/include/port/names.h, read off the disc).
 *
 * Not covered: the area-specific key items (SPIRIT KEY 303, FLAMING KEY 305, and the other area items
 * 297..304) go only to the area's item_used hook, which decides by itself what they work on; group gates
 * (kind 52) never play the locked sound and their lock byte is a group; locks that open from one side (251,
 * 252) and the switch codes 0xf0..0xf3 need no key.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <game/item/item.h>
#include <game/menu/menu.h>
#include <game/object/object.h>
#include <game/player/player.h>
#include <port/gameplay.h>
#include <port/host.h>
#include <port/overlays.h>
#include <port/script_hooks.h>
#include <port/names.h>
#include <port/quick_interactions.h>
#include <port/savestate.h>

#define FIRST_KEY DOOR_KEY_ITEM_BASE /* FIERY KEY */
#define KEYS 9                       /* .. IRON KEY (280): item_use's object_try_key cases */

static unsigned int unlocked_count;
static int last_key = -1;

static int door_like(int kind) {
    return kind == OBJECT_KIND_DOOR || kind == OBJECT_KIND_MODEL_DOOR || kind == OBJECT_KIND_GATE ||
        kind == OBJECT_KIND_ITEM_GATE;
}

/* object_try_key's kinds (it also takes group gates) */
static int key_kind(int kind) {
    return door_like(kind) || kind == OBJECT_KIND_GROUP_GATE;
}

/* item_use's walk for key `id`, read only: the entry it would unlock, or -1 when it would stop first */
static int walk_target(int id) {
    CollisionState req = vis_lists;
    int i = 0;

    while ((i = object_find_usable(i, &req)) != -1) {
        const AreaObject *e = &vis_table_b.entries[i];

        if (!key_kind(e->kind) || e->state != 0) {
            return -1; /* object_try_key 0: the walk ends, nothing used */
        }
        if (e->params.door.lock < 0xfe) {
            return e->params.door.lock == id - FIRST_KEY ? i : -1; /* 1: this one; 3: the wrong key */
        }
        i++; /* 2: no lock, the walk goes on */
    }
    return -1;
}

void port_hook_examine_object(void *object) {
    AreaObject *b = (AreaObject *)object;
    int index = (int)(b - vis_table_b.entries);
    int lock = b->params.door.lock;
    int id = FIRST_KEY + lock;
    CollisionState saved_lists;
    s32 saved_result;
    const char *name;

    st_scripts_object_used(index);
    st_quick_interactions_examined(b);
    if (!port_auto_key_enabled() || !door_like(b->kind) || b->state != DOOR_STATE_SHUT || lock >= KEYS ||
        inventory.counts[id].count == 0) {
        return;
    }
    /* the menu's use would stop at another entry (or unlock another door locked with the same key) */
    if (walk_target(id) != index) {
        port_log("[autokey] object #%d (lock %d): item_use would not reach it, left locked\n", index, lock);
        return;
    }
    saved_lists = vis_lists;
    saved_result = game_progress.item_use_result;
    item_use(id);
    vis_lists = saved_lists;
    game_progress.item_use_result = saved_result;
    if (b->params.door.lock != DOOR_UNLOCKED) {
        port_log("[autokey] object #%d (lock %d): item_use left it locked\n", index, lock);
        return;
    }
    unlocked_count++;
    last_key = id;
    name = st_names_item(id);
    port_log("[autokey] object #%d: unlocked with item %d (%s), %d left\n", index, id, name != NULL ? name : "?",
        (int)inventory.counts[id].count);
    port_state_notify("Unlocked with %s", name != NULL ? name : "your key");
}

unsigned int port_auto_key_unlocked(void) {
    return unlocked_count;
}

int port_auto_key_last(void) {
    return last_key;
}

/* ---- the tests' steps (--auto-key-test, port/platform/gameplay.c) ------------------------------------------------ */

static void report(void) {
    const AreaObject *e = vis_table_b.entries;
    int i, k;

    port_log("[autokey] report: vblank %u area %d viewer %d %d %d yaw %d unlocked %u\n", port_vblank_count,
        area_state.loaded_area, (int)viewer.position.vx, (int)viewer.position.vy, (int)viewer.position.vz,
        viewer.view_rot.vy & 0xfff, unlocked_count);
    for (k = 0; k < KEYS; k++) {
        if (inventory.counts[FIRST_KEY + k].count != 0) {
            port_log("[autokey] report: key %d x%d\n", FIRST_KEY + k, (int)inventory.counts[FIRST_KEY + k].count);
        }
    }
    for (i = 0; i < OBJECT_ROOM; i++, e++) {
        if (e->type != 0xffff && key_kind(e->kind) && (e->params.door.lock < KEYS || e->examined)) {
            port_log("[autokey] report: object #%d kind %d lock %d state %d examined %d at %d %d %d\n", i, e->kind,
                e->params.door.lock, e->state, e->examined, (int)e->position.vx, (int)e->position.vy,
                (int)e->position.vz);
        }
    }
}

void st_auto_key_frame(void) {
    PortAutoKeyStep s;

    while (port_auto_key_test_take(port_vblank_count, &s)) {
        switch (s.op) {
        case PORT_AUTO_KEY_WARP: {
            StWarp to;

            to.area = (u8)s.arg[0];
            to.x = (u8)(s.arg[1] >> 12);
            to.y = (u8)(s.arg[2] >> 12);
            to.z = (u8)(s.arg[3] >> 12);
            to.dx = (s16)(s.arg[1] - (to.x << 12));
            to.dy = (s16)(s.arg[2] - (to.y << 12));
            to.dz = (s16)(s.arg[3] - (to.z << 12));
            to.yaw = (u16)s.arg[4];
            port_log("[autokey] test: warp to area %d at %d %d %d yaw %d\n", s.arg[0], s.arg[1], s.arg[2], s.arg[3],
                s.arg[4]);
            player_warp(&to, 0);
            return; /* the rest after the load, at a frame of the new area */
        }
        case PORT_AUTO_KEY_GIVE:
            item_add(s.arg[0]);
            port_log("[autokey] test: gave item %d (x%d)\n", s.arg[0], (int)inventory.counts[s.arg[0]].count);
            break;
        case PORT_AUTO_KEY_DROP:
            inventory.counts[s.arg[0]].count = 0;
            port_log("[autokey] test: dropped item %d\n", s.arg[0]);
            break;
        case PORT_AUTO_KEY_USE:
            item_use(s.arg[0]);
            port_log("[autokey] test: used item %d as the item menu does: result %d, x%d left\n", s.arg[0],
                (int)game_progress.item_use_result, (int)inventory.counts[s.arg[0]].count);
            break;
        case PORT_AUTO_KEY_REPORT:
            report();
            break;
        case PORT_AUTO_KEY_EQUIP: {
            /* EQUIP_SLOT_RIGHT_HAND, _RIGHT_RESERVE, _LEFT_HAND, _LEFT_RESERVE: model slots 0, 2, 1, 3 */
            u8 model = s.arg[0] == 3 ? 0 : s.arg[0] == 4 ? 2 : s.arg[0] == 16 ? 1 : 3;

            viewer.equipment[s.arg[0]] = (u16)s.arg[1];
            player_load_equipment_model((u16)s.arg[1], model, 0);
            player_recalc_stats();
            port_log("[autokey] test: equipment slot %d = item %d\n", s.arg[0], s.arg[1]);
            break;
        }
        case PORT_AUTO_KEY_GONE:
            game_progress.creatures_gone[s.arg[0]][s.arg[1] / 32] |= 1u << (s.arg[1] % 32);
            port_log("[autokey] test: area %d creature %d counted killed\n", s.arg[0], s.arg[1]);
            break;
        case PORT_AUTO_KEY_REMOVED:
            game_progress.objects_removed[s.arg[0]][s.arg[1] / 32] |= 1u << (s.arg[1] % 32);
            port_log("[autokey] test: area %d object %d counted removed\n", s.arg[0], s.arg[1]);
            break;
        case PORT_AUTO_KEY_FLAG:
            game_progress.event_flags.word |= 1u << s.arg[0];
            port_log("[autokey] test: event flag %d set\n", s.arg[0]);
            break;
        }
    }
}
