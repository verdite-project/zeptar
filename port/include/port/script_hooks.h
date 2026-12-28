/*
 * What the game tells the mods' scripts (game/st_scripts.c): the decomp's hooks (kf/lib/port_hook.h, "the mods' hooks")
 * and the port's own calls. Safe to include from game code. With no scripts running each costs a test.
 */
#ifndef PORT_SCRIPT_HOOKS_H
#define PORT_SCRIPT_HOOKS_H

#ifdef __cplusplus
extern "C" {
#endif

struct Creature;

/* `lost`: the hit points about to be lost, which may be changed */
void port_hook_player_hurt(int *lost);
void port_hook_creature_hurt(struct Creature *e, int kind, int *lost);
void port_hook_creature_spawned(struct Creature *e);
void port_hook_creature_gone(struct Creature *e);
/* a script has turned it to a heading of its own, which it keeps until its next action */
int port_scripts_turn_creature(const struct Creature *e);
/* KF_PORT_TAKE_OVER(creature_choice, e): 1 when a script started an action, 0: the creature chooses */
int port_take_over_creature_choice(int *result, struct Creature *e);
/* KF_PORT_SKIP(creature_examined, e): the player faces it and uses it; 1: a mod talks in the game's place */
int port_skip_creature_examined(struct Creature *e);
/* `result`: game_progress.item_use_result, 1 used up / 2 not */
void port_hook_item_used(int item, int *result);
void port_hook_item_picked_up(int item);
/* `cost`: the magic points it is about to take, which may be changed */
void port_hook_magic_cast(int magic, int *cost);

/* (port/mods/mods.cpp) the number of the weapon or shield `item` is in the player's hand; `model`: what the game takes, the item's own */
int port_mods_held_model(int item, int model);
/* puts the mods' own mesh for `item`, if there is one, in the file of the hand that holds it; `room`: bytes at `hand` */
void port_mods_hold(int item, unsigned char *hand, int room);

/* (game/st_mods.c) the model an item is in the hand, which the game takes from the item on the floor */
void port_hook_held_model(int item, unsigned char *model);
/* ... and its file, just read into `hand` */
void port_hook_held_model_read(int item, void *hand, int room);
/* KF_PORT_SKIP(model_offset_textures, model): 1 for a mod's model whose texture is not in the game's memory, so not moved */
int port_skip_model_offset_textures(const void *model);

/* (the area's frame hook, st_overlay.c) 1 when a script's warp changed the area: the frame is over */
int st_scripts_frame(void);
/* (st_auto_key.c's examine_object) the player used the area's object `index` */
void st_scripts_object_used(int index);

/* --invincible (the editor's Play Here): the player is never hurt; a fall or a mod can still kill */
int st_scripts_parse_option(int argc, char **argv, int *i);

#ifdef __cplusplus
}
#endif

#endif
