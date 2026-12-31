/*
 * The port's gameplay conveniences (docs/GAMEPLAY.md). Safe to include from game code.
 *
 * Unlock with keys you carry (settings key auto_key, game/st_auto_key.c): examining a door locked with a key the
 * player holds uses the key on it as the item menu would, through the game's own item_use.
 */
#ifndef PORT_GAMEPLAY_H
#define PORT_GAMEPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

/* KF_PORT_HOOK(examine_object, b) (src/game/item/item.c, player_examine): b is the AreaObject reached */
void port_hook_examine_object(void *object);
/* KF_PORT_HOOK(use_item_listed, entries, count) (src/game/menu/use_item.c, menu_use_item_run): the item use page's
 * list is made (item ids), its icons not loaded yet. Leaves the chosen category's
 * (port/item_categories.h) and moves the potions to the top (game/st_use_item.c). */
void port_hook_use_item_listed(short *entries, int count);
/* render_settings.potions_first (render.c) */
int port_potions_first_enabled(void);
/* KF_PORT_HOOK(menu_load): a pause-menu page's load starts (menu_show_loading_screen, menu_reload_assets,
 * menu_equip_info_run, menu_equip_close's reload of changed equipment). Hides the load's pictures until the next menu screen draws (port/sdk/menu_load.c). */
void port_hook_menu_load(void);
/* such a load is hidden and takes no time (render_settings.fast_menu_loads) */
int port_menu_loads_hidden(void);
/* the game is about to read the disc and wait for it (game/st_menu_reads.c): on a page of the pause menu that has pictures
 * to read as you move in it (the creature book, the arrange icons, the equipment) that is such a load too */
void port_hook_disc_read(void);
/* a hidden load runs: its vblanks take no time */
int port_menu_load_running(void);
/* KF_PORT_HOOK(void_hall_loaded, &hall, &knight_scene, &lizard_beaten) (src/maps/302_void/map.c, end of
 * map_restore_progress) and KF_PORT_HOOK(void_hall_back, &hall) (map_update_events, after the hall moves
 * forward): the Void hall's two fixes and its door's, always on (game/st_void_hall.c) */
void port_hook_void_hall_loaded(int *hall, int *knight_scene, int *lizard_beaten);
void port_hook_void_hall_back(int *hall);
/* KF_PORT_HOOK(creature_model_wait, file) (src/maps/common/creature_scenes.c, creature_finish_fade_in): a creature
 * about to talk waits for its model. While file is NULL one vertical blank passes, in which the CD loads it
 * (port/sdk/etc.c) */
void port_hook_creature_model_wait(const void *file);
/* the Run Button (game/st_run.c, docs/GAMEPLAY.md): render_settings.run_button and .walk_speed, the walk's percent of the
 * game's with it on (render.c: settings.ini, --run-button, --walk-speed) */
int port_run_button(void);
int port_walk_speed(void);
void st_run_tick(void);      /* from KF_PORT_HOOK(player_update_look) (game/st_controls.c), the walk's update next */
void st_run_walk(void);      /* in place of player_update_walk (game/st_seam_fight.c) */
int st_run_bow_drawn(void);
/* around the game's player_hit: the defense a runner lacks (game/st_cheats.c) */
typedef struct {
    int on;
    unsigned short armour, magic, low_armour, low_magic;
} StRunGuard;
void st_run_guard_open(StRunGuard *guard);
void st_run_guard_close(const StRunGuard *guard);
/* render_settings.auto_key (port/render/render.c: set_option, settings.ini, --auto-key) */
int port_auto_key_enabled(void);
/* render_settings.mute_footsteps (render.c: settings.ini, --mute-footsteps; docs/AUDIO.md "Mute Footsteps") */
int port_mute_footsteps_enabled(void);
/* (game/st_footsteps.c) port/sdk/snd.c's flush, for each voice it keys on: 1 when the voice's sound is one of the
 * player's own footsteps and Mute Footsteps is on (the voice is then left out of the output, spu.h's
 * spu_set_voices_silenced), else 0 */
int st_voice_is_muted_footstep(int voice);
/* (port/sdk/snd.c) logs how many of the player's steps Mute Footsteps left out this run, if any (port_exit) */
void port_snd_footsteps_report(void);
/* doors unlocked this run, and the last key used (-1: none); the tests' */
unsigned int port_auto_key_unlocked(void);
int port_auto_key_last(void);

/*
 * --auto-key-test STEP[,STEP...] (port/platform/gameplay.c; the tests, docs/GAMEPLAY.md): steps taken in play, at
 * the area's frame hook, each once its vblank has come and the step before it was taken:
 *   V:warp:AREA:X:Y:Z:YAW  player_warp to that position (the viewer's, in world units) and yaw, as the teleport does
 *   V:give:ID              item_add(ID): one more of the item, as a pick-up adds it
 *   V:drop:ID              none of the item left
 *   V:use:ID               item_use(ID), the call the item menu makes when the item is chosen
 *   V:report               log the viewer, the keys held and every key-locked door, gate and mechanism of the area
 *   V:equip:SLOT:ID        a hand or reserve (EQUIP_SLOT_* 3, 4, 16, 17) holds item ID (65535: none), its model
 *                          loaded as a new game loads the right hand's (the swap keys' test, docs/CONTROLS.md)
 *   V:gone:AREA:ENTRY      table A entry ENTRY of AREA counted killed (game_progress.creatures_gone), as leaving
 *                          the area after killing it records (the Void hall's test, docs/GAMEPLAY.md)
 *   V:removed:AREA:ENTRY   table B entry ENTRY of AREA counted removed (game_progress.objects_removed)
 *   V:flag:N               event flag N (0..31, game_progress.event_flags) set
 */
enum { PORT_AUTO_KEY_WARP, PORT_AUTO_KEY_GIVE, PORT_AUTO_KEY_DROP, PORT_AUTO_KEY_USE, PORT_AUTO_KEY_REPORT,
    PORT_AUTO_KEY_EQUIP, PORT_AUTO_KEY_GONE, PORT_AUTO_KEY_REMOVED, PORT_AUTO_KEY_FLAG };
typedef struct {
    unsigned int vblank;
    int op;
    int arg[5];
} PortAutoKeyStep;
int port_auto_key_parse_option(int argc, char **argv, int *i);
const char *port_auto_key_usage(void);
/* the next step if it is due at `vblank` (it is then taken: 1), else 0 */
int port_auto_key_test_take(unsigned int vblank, PortAutoKeyStep *out);
/* game/st_auto_key.c, from the area's frame hook (game/st_overlay.c): takes the steps due */
void st_auto_key_frame(void);

#ifdef __cplusplus
}
#endif

#endif
