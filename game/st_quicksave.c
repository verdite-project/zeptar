/*
 * Quick saves and the teleport, the game's side (port/include/port/quicksave.h,
 * docs/SAVE_STATES.md). Compiled like the game: it calls ST.EXE's own functions.
 *
 * st_quick_frame runs at the start of the area's frame hook (game/st_overlay.c), which the main
 * loop reaches only in play: a menu, the game-over screen and the card screens run loops of their
 * own inside player_update, and an area load runs the frame hook of area_hook_none. There, at
 * the point of the frame where a warp object's door (objects_update) or the pause menu's load
 * (player_update) would have run, it:
 *
 * - saves: save_pack_data into an image, as the card save does, without its side effects: the
 *   card save first records the area the player is in (area_save_snapshot: its creatures killed,
 *   ground items taken, doors opened, in game_progress, which save_pack_data copies and from which
 *   save_unpack_data counts the area list's kills), and the first save draws game_progress.save_id
 *   from VSync and rand; both are undone, so a quick save changes nothing in the game;
 * - loads an image: save_unpack_data, then the pause menu's steps after a card load
 *   (player_update, src/game/player/player_update.c: the sound objects stopped, the equipment
 *   reloaded, the area loaded blocking, the motion stopped), as the game does when "Load data" is
 *   chosen in play;
 * - teleports: player_warp to the arrival point, as a door does.
 *
 * Returns 1 when the area changed (the frame hook of the area left is not called this frame).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/cd/cd.h>
#include <game/area/area.h>
#include <game/area/area_ids.h>
#include <game/effect/effect.h>
#include <game/input/pad.h>
#include <game/menu/menu.h>
#include <game/object/object.h>
#include <game/player/player.h>
#include <game/player/player_ids.h>
#include <game/save/save.h>
#include <game/sound/sound.h>
#include <game/world/lighting.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <port/cinematic.h>
#include <port/host.h>
#include <port/overlays.h>
#include <port/areas.h>
#include <port/quicksave.h>
#include <port/replay.h>

extern int port_program_current; /* game/st_overlay.c */

static StSaveData image;

static void info_now(PortQuickInfo *info) {
    info->area = area_state.loaded_area;
    info->position[0] = viewer.position.vx;
    info->position[1] = viewer.position.vy;
    info->position[2] = viewer.position.vz;
    info->rotation[0] = viewer.view_rot.vx;
    info->rotation[1] = viewer.view_rot.vy;
    info->rotation[2] = viewer.view_rot.vz;
    info->hp = viewer.hp;
    info->max_hp = viewer.max_hp;
    info->mp = viewer.mp;
    info->max_mp = viewer.max_mp;
    info->play_seconds = viewer.play_seconds;
}

/* why the game cannot take a request now (NULL: it can) */
static const char *not_now(int kind) {
    if (port_program_current != 3) {
        return "not in the game";
    }
    if (area_state.loading != 0) {
        return "an area is loading";
    }
    if (kind == PORT_QUICK_SAVE && viewer.state != VIEWER_STATE_NORMAL && viewer.state != VIEWER_STATE_HURT) {
        return "not now (the player is busy)";
    }
    if (kind != PORT_QUICK_SAVE && viewer.state == VIEWER_STATE_SCRIPTED) {
        return "not during a cutscene";
    }
    return NULL;
}

/* game_progress's rows for one area, the ones area_save_snapshot writes */
typedef struct {
    u32 creatures_gone[2];
    u32 ground_items_gone[1];
    u32 objects_removed[8];
    u32 objects_unlocked[8];
    u32 objects_finished[8];
} AreaRows;

/* copies an area's rows out of game_progress (to_game 0) or back into it (1) */
static void area_rows_copy(AreaRows *rows, int area, int to_game) {
    struct {
        void *game, *copy;
        unsigned int size;
    } row[] = {
        {game_progress.creatures_gone[area], rows->creatures_gone, sizeof(rows->creatures_gone)},
        {game_progress.ground_items_gone[area], rows->ground_items_gone, sizeof(rows->ground_items_gone)},
        {game_progress.objects_removed[area], rows->objects_removed, sizeof(rows->objects_removed)},
        {game_progress.objects_unlocked[area], rows->objects_unlocked, sizeof(rows->objects_unlocked)},
        {game_progress.objects_finished[area], rows->objects_finished, sizeof(rows->objects_finished)},
    };
    unsigned int i;

    for (i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
        if (to_game) {
            memcpy(row[i].game, row[i].copy, row[i].size);
        } else {
            memcpy(row[i].copy, row[i].game, row[i].size);
        }
    }
}

static void quick_save(void) {
    PortQuickInfo info;
    AreaRows rows;
    s32 save_id = game_progress.save_id;
    unsigned int seed = port_rand_state();
    int area = area_state.loaded_area;
    int snapshot = area >= 0 && area < AREA_ROOM;

    memset(&image, 0, sizeof(image));
    /* The card saves record the area first (the save point, player_examine; the save prompt,
     * menu_save_prompt_run): without it the image holds the area as it was when the player last
     * came in, its kills (the area list's percentage), items taken and doors opened since then lost
     * on loading the image. */
    if (snapshot) {
        area_rows_copy(&rows, area, 0);
        area_save_snapshot(area);
    }
    save_pack_data(&image, 0);
    if (snapshot) {
        area_rows_copy(&rows, area, 1);
    }
    /* a first save draws its id from VSync and rand(): the game is left as it was */
    game_progress.save_id = save_id;
    port_rand_seed(seed);
    info_now(&info);
    port_quick_write(&image, (int)sizeof(image), &info);
}

/* the pause menu's load in play, after its card screen (player_update) */
static void quick_load_image(void) {
    AreaObject *entry;
    StEffect *fx;
    int left, k;

    lighting.paused = 1;
    anim_free_all_for_menu();
    pad_clear_input();
    pad_vibrate(0);
    entry = vis_table_b.entries;
    for (left = OBJECT_ROOM; left--; entry++) {
        if (entry->kind == OBJECT_KIND_SOUND && entry->kind_data.snd.voice != -1) {
            sound_stop(entry->kind_data.snd.voice, entry->params.snd.sound + 1108);
            entry->kind_data.snd.voice = -1;
        }
    }
    save_unpack_data(&image);
    hud_clear_damage_numbers();
    pad_clear_input();
    pad_state.disabled = 1;
    fade_reset();
    viewer.red_fade = viewer.red_fade_step = viewer.yellow_fade = viewer.yellow_fade_step = 0;
    fade_run_frames(2, 4096, 4096, 0);
    fade_run_frames(2, 4096, 4096, 0);
    cd_wait_idle();
    player_reload_equipment();
    vis_table_a.zone = 254;
    vis_table_a.zone_history[0] = vis_table_a.zone_history[1] = vis_table_a.zone_history[2] =
            vis_table_a.zone_history[3] = 255;
    pad_vibrate(0);
    fx = effects.slots;
    for (k = ST_EFFECT_SLOTS; k--; fx++) {
        fx->flags = ST_EFFECT_FREE;
    }
    area_load_set_blocking(area_state.loaded_area, area_state.loaded_area, area_state.loaded_area,
            area_state.loaded_sound_bank, area_state.unk8, 255);
    cd_wait_idle();
    player_stop_motion();
    player_sum_equipment_bonuses();
    player_update_durability_warning();
    pad_clear_input();
    lighting.paused = 2;
    viewer.state = VIEWER_STATE_NORMAL;
}

/* At the end of each vblank (port/sdk/etc.c): a quick save asked for while ST.EXE runs a loop of
 * its own (a menu page, the card screen), whose frame hook st_quick_frame never sees, is taken
 * here; the world stands still meanwhile. In play the frame hook takes it. */
void st_quick_vblank(void) {
    const char *why = NULL;
    int kind = port_quick_wanted();

    if (kind == PORT_QUICK_NONE || port_program_current != 3 ||
            port_vblank_count - port_frame_hook_vblank <= 8 + port_slow_tick_vblanks()) {
        return;
    }
    /* A teleport or a quick load waits for the frame hook; only its reason is told here (a request
     * from the command line waits as long as it takes: the log says why, once). */
    if (area_state.loading != 0) {
        why = "an area is loading";
    } else if (viewer.state == VIEWER_STATE_SCRIPTED) {
        why = "not during a cutscene";
    } else if (kind != PORT_QUICK_SAVE) {
        why = area_state.hooks == NULL                ? "the game is starting"
              : viewer.state == VIEWER_STATE_DYING    ? "not on the game over screen"
              : viewer.state == VIEWER_STATE_SHOP || viewer.state == VIEWER_STATE_FROZEN
                  ? "not in a shop"
              : port_vblank_count - port_frame_hook_vblank > 60 ? "not in a menu"
                                                                : NULL; /* (a long frame) */
    }
    if (why != NULL) {
        port_quick_refuse(why);
        return;
    }
    if (kind != PORT_QUICK_SAVE) {
        return; /* taken by the frame hook */
    }
    port_quick_vblank_end = 1;
    quick_save();
    port_quick_vblank_end = 0;
}

int st_quick_frame(void) {
    int kind = port_quick_wanted();
    int flying;
    const char *why;
    PortQuickInfo info;

    port_quick_taking = 0; /* (a program start may have left a load half way) */
    if (kind == PORT_QUICK_NONE) {
        return 0;
    }
    why = not_now(kind);
    if (why != NULL) {
        port_quick_refuse(why);
        return 0;
    }
    flying = st_cinematic_harm_pause(); /* (the player's own health is what is saved, or replaced) */
    switch (kind) {
    case PORT_QUICK_SAVE:
        quick_save();
        st_cinematic_harm_resume(flying);
        return 0;
    case PORT_QUICK_LOAD:
        if (port_quick_load_exact()) {
            return 0; /* the save states load it at the end of this vblank */
        }
    {
        const void *src = port_quick_read((int)sizeof(image), &info);

        if (src == NULL) {
            return 0;
        }
        memcpy(&image, src, sizeof(image));
    }
        port_cinematic_reset("a quick save was loaded");
        port_quick_taking = 1;
        quick_load_image();
        port_quick_taking = 0;
        info_now(&info);
        port_quick_done(&info);
        return 1;
    case PORT_QUICK_TELEPORT: {
        int area, place;
        PortTeleportPlace p;
        StWarp to;

        port_quick_teleport_target(&area, &place);
        if (!port_quick_teleport_exact(&p) && place >= st_teleport_place(area, place, &p)) {
            port_quick_fail("no such arrival point");
            return 0;
        }
        if (!port_areas_has(p.area)) {
            port_quick_fail("there is no such area");
            return 0;
        }
        to.area = p.area;
        to.x = p.x;
        to.y = p.y;
        to.z = p.z;
        to.dx = p.dx;
        to.dy = p.dy;
        to.dz = p.dz;
        to.yaw = p.yaw;
        /* where a warp back (a shop's player_warp_back) returns: here, as a warp object leaves it
         * (objects_update), so a teleport into a shop comes back to where it was made */
        viewer.warp_return.area = area_state.loaded_area;
        viewer.warp_return.x = viewer.position.vx >> 12;
        viewer.warp_return.y = viewer.position.vy >> 12;
        viewer.warp_return.z = viewer.position.vz >> 12;
        viewer.warp_return.dx = viewer.position.vx - (viewer.warp_return.x << 12);
        viewer.warp_return.dy = viewer.position.vy - (viewer.warp_return.y << 12);
        viewer.warp_return.dz = viewer.position.vz - (viewer.warp_return.z << 12);
        viewer.warp_return.yaw = viewer.rotation.vy;
        port_quick_taking = 1;
        player_warp(&to, 0);
        port_quick_taking = 0;
        info_now(&info);
        port_quick_done(&info);
        return 1;
    }
    default:
        return 0;
    }
}

/* The problem report's "Where in the game" (port/report/problem_report.cpp): where the player is now, as a quick
 * save would say it; 0 when not in the game (the title, a movie) or while an area loads */
int st_quick_where(PortQuickInfo *info) {
    if (port_program_current != 3 || area_state.loading != 0) {
        return 0;
    }
    info_now(info);
    return 1;
}
