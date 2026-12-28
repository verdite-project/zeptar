/*
 * Enemy Tracking and Shot Leading, the game's side (port/include/port/enemy_tracking.h; docs/GAMEPLAY.md). Compiled like
 * the game. With both off nothing here writes to the game.
 *
 * An enemy's scripts turn it to Creature.target_heading, which the area's creature_pick_move sets as a script begins: to
 * player_heading for the four actions that go for the player, bent by the map block it stands on (most have a bias, which
 * steers it off walls and edges). creatures_update has worked out player_heading afresh by the time it calls the area's
 * creature_step_script, so following the player is doing the same again before each step. The turning is creature_turn_toward's, in every area's own copy of the scripts'
 * commands: how far it went shows in the facing, and what is to be added is a share of that, after the step.
 *
 * Attacks (commands 32 and 48) do not turn, on the PS1 or here.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/creature/creature.h>
#include <game/math/math.h>
#include <game/world/vis.h>
#include <port/script_hooks.h>
#include <port/sticks.h>
#include "st_tracking.h"

/* Creature.action (creature_choose_action, src/maps/common/creature_commands.c): the bits of those that go for the
 * player: turn to him, come nearer, attack, attack from afar */
#define ACTIONS_AT_PLAYER (2 | 4 | 16 | 32)

/* the game's own, renamed (CMakeLists.txt, ST_SOURCE_PORT_RENAMES) */
int st_creature_aim_shot(Creature *e, VECTOR *pos, int speed, VECTOR *target, SVECTOR *dir, SVECTOR *out, int pitch,
    int turn, int n);

static int turns(int command) {
    return command <= 1 || (command >= 16 && command <= 23); /* (on the spot; walking, hopping, flying) */
}

/* the script turns it to the player, not away or where a mod's script says */
static int turns_at_player(const Creature *e) {
    return e->state == CREATURE_STATE_ACTIVE && e->script != NULL && turns(e->command) &&
           (e->action & ACTIONS_AT_PLAYER) != 0 && !port_scripts_turn_creature(e);
}

/* the way to the player from the block it stands on, as creature_pick_move has it */
static s16 heading_to_player(const Creature *e) {
    const MapBlock *block = &vis_records[e->block];
    s16 x, z;

    if (block->heading_bias_x == 0 && block->heading_bias_z == 0) {
        return (s16)e->player_heading;
    }
    x = (rcos((s16)e->player_heading - 1024) >> 5) + block->heading_bias_x;
    z = (rsin((s16)e->player_heading - 1024) >> 5) + block->heading_bias_z;
    return (s16)((ratan2(z, x) + 1024) & 0xfff);
}

void st_tracking_step(void (*step_script)(void)) {
    Creature *e = vis_table_a.current;
    int pace = PORT_TRACKING_PACE_NONE;
    int before = e->rotation.vy;

    if (port_enemy_tracking()) {
        pace = port_tracking_pace(st_view_turner(), port_stick_options().view_speed_percent);
    }
    if (pace == PORT_TRACKING_PACE_NONE) {
        step_script();
        return;
    }
    if (turns_at_player(e)) {
        e->target_heading = heading_to_player(e);
    }
    step_script();
    if (turns_at_player(e)) {
        e->rotation.vy += port_tracking_extra_turn(e->rotation.vy, e->target_heading, (s16)(e->rotation.vy - before), pace);
    }
}

/* in front of the game's: `pos` is the player's place, `target` where the shot starts (the decomp's names) */
int creature_aim_shot(Creature *e, VECTOR *pos, int speed, VECTOR *target, SVECTOR *dir, SVECTOR *out, int pitch, int turn,
    int n) {
    VECTOR ahead = *pos;

    if (port_shot_leading()) {
        int distance = vector_length_xz(pos->vx - target->vx, pos->vz - target->vz);

        ahead.vx += port_shot_lead(viewer.velocity.vx, distance, speed);
        ahead.vz += port_shot_lead(viewer.velocity.vz, distance, speed);
    }
    return st_creature_aim_shot(e, &ahead, speed, target, dir, out, pitch, turn, n);
}
