/*
 * --duel-test (port/include/port/duel_test.h): a fight against a player made of a few rules, to measure what a change to the
 * enemies does (tools/duel/duel.py). Compiled like the game. The creature is the game's own in every way: its scripts,
 * its choices, the area's walls. The player's rules see it as a person does, a little late (SEEN_LATE, REACTION).
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/area/area.h>
#include <game/area/hooks.h>
#include <game/creature/creature.h>
#include <game/math/math.h>
#include <game/player/player.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <port/duel_test.h>
#include <port/host.h>
#include "st_tracking.h"

#define ARRIVAL_TICKS 30 /* in the area before the creature comes */
#define SETTLE_TICKS 60 /* the creature falls to the floor, its model loads */
#define SEEN_LATE 2     /* ticks between where the creature is and where the player aims */
#define REACTION 3      /* ticks from an attack's start to the player's step */
#define PAD_TURN 40     /* player_update: the pad's top turn, standing or stepping aside; a quarter of it a tick gained */
#define MOUSE_TURN 200  /* a flick */
#define WALK 192
#define PLAYER_RADIUS 768 /* nearer than this to a creature's side he cannot move (collision_query) */
#define ELBOW_ROOM 256
#define WEAPON_REACH 1300 /* the middle one of the weapons (900 to 1760, equipment_model_placements) */
#define UNITS_A_RADIAN 652
#define ATTACK 32
#define ATTACK_FROM_AFAR 48

static struct {
    int ticks; /* since the creature came; below 0: until it does */
    int entry, kind, radius;
    int seen[SEEN_LATE + 1]; /* its headings, the oldest first */
    int turn;                /* the view's speed (the pad's) */
    int side;                /* 1 right, -1 left */
    int blocked_now;
    int attacking;
    int frame; /* its script's, as last seen: lower again as the next begins */
} fight = { -ARRIVAL_TICKS };

static struct {
    int attacks, hits;
    int reach;    /* ticks he could have struck it */
    int open;     /* ... with it facing over 45 degrees away: out of its attacks' usual arc */
    int behind;   /* ticks he stood behind it (over 90) */
    int apart;    /* ticks too far off to fight */
    int blocked;  /* ticks a wall held him */
} count;

static Creature *creature(void) {
    return &vis_table_a.entries[fight.entry];
}

static int signed_angle(int angle) {
    return ((angle + 2048) & 0xfff) - 2048;
}

static int held_to(int value, int most) {
    return value > most ? most : value < -most ? -most : value;
}

static int fighting_distance(void) {
    const PortDuel *duel = port_duel();

    return duel->distance != 0 ? duel->distance : creature()->radius + PLAYER_RADIUS + ELBOW_ROOM;
}

/* puts it before the player, facing him, as creature_update_spawn spawns one */
static void place_creature(Creature *e) {
    int away = fighting_distance(), heading = viewer.rotation.vy;

    /* (player_heading is the way from the player's place to it, less a quarter) */
    e->position.vx = viewer.position.vx + (away * rcos(heading + 1024) >> 12);
    e->position.vz = viewer.position.vz + (away * rsin(heading + 1024) >> 12);
    e->position.vy = viewer.position.vy;
    e->rotation.vy = (s16)heading;
    if (viewer.block >= 0) {
        e->block = (u16)viewer.block;
        e->region = vis_records[viewer.block].region;
    }
}

static void begin(void) {
    int i, chosen = -1;
    Creature *e;

    for (i = 0; i < CREATURE_ROOM; i++) {
        e = &vis_table_a.entries[i];
        if (e->spawn_chance == 0xff) {
            continue;
        }
        if (chosen < 0 && e->type == port_duel()->type) {
            chosen = i;
            continue;
        }
        e->spawn_chance = 0xff;
        e->state = CREATURE_STATE_GONE;
    }
    if (chosen < 0) {
        port_log("[duel] none: area %d has no creature of type %d\n", area_state.loaded_area, port_duel()->type);
        port_exit(0, "duel");
    }
    fight.entry = chosen;
    fight.side = 1;
    fight.kind = vis_table_a.types[port_duel()->type].kind;
    fight.radius = vis_table_a.entries[chosen].radius;
    fight.ticks = 0;
    e = creature();
    creature_set_current(e);
    vis_table_a.current_index = chosen;
    creature_spawn(e, vis_table_a.current_type);
    e->unk1B = 255;
    e->aggressive = e->range_bits = 0xffff;
    e->action = 0;
    e->zone = 255; /* (it stays while he is within 28672) */
    place_creature(e);
    area_state.hooks->creature_pick_move();
    creature_set_current(NULL);
}

static void report(void) {
    int counted = fight.ticks > SETTLE_TICKS ? fight.ticks - SETTLE_TICKS : 0;

    port_log("[duel] area %d type %d kind %d ticks %d attacks %d hits %d strikes %d open %d behind %d apart %d blocked %d "
             "radius %d\n",
        port_duel()->area, port_duel()->type, fight.kind, counted, count.attacks, count.hits,
        count.reach, count.open, count.behind, count.apart, count.blocked, fight.radius);
    port_exit(0, "duel");
}

static void see(void) {
    const Creature *e = creature();
    int off = signed_angle(viewer.rotation.vy - e->player_heading), i;
    int half = ratan2(e->radius, e->player_dist_xz);
    int strikes = (off < half && off > -half) && e->player_dist_xz < e->radius + WEAPON_REACH;
    int attacking = e->command == ATTACK || e->command == ATTACK_FROM_AFAR;

    for (i = 0; i < SEEN_LATE; i++) {
        fight.seen[i] = fight.seen[i + 1];
    }
    fight.seen[SEEN_LATE] = e->player_heading;
    if (fight.ticks > SETTLE_TICKS) {
        count.attacks += attacking && (!fight.attacking || (s16)e->anim_frame < fight.frame);
        count.reach += strikes;
        count.open += strikes && e->player_bearing > 512;
        count.behind += e->player_bearing > 1024;
        count.apart += e->player_dist_xz > 3 * fighting_distance();
    }
    fight.attacking = attacking;
    fight.frame = (s16)e->anim_frame;
}

void st_duel_look(void) {
    int off;

    if (port_duel() == NULL) {
        return;
    }
    if (area_state.loaded_area != port_duel()->area) {
        if (fight.ticks >= 0) {
            report(); /* (he walked out of a door) */
        }
        return;
    }
    if (fight.ticks < 0) {
        if (++fight.ticks == 0) {
            begin();
        }
        return;
    }
    if (++fight.ticks <= SETTLE_TICKS) {
        if (fight.ticks < SETTLE_TICKS / 2) {
            s32 floor = creature()->position.vy;

            place_creature(creature());
            creature()->position.vy = floor;
        }
    } else if (fight.ticks > SETTLE_TICKS + port_duel()->ticks || creature()->state != CREATURE_STATE_ACTIVE) {
        report();
    }
    see();
    off = signed_angle(fight.seen[0] - viewer.view_rot.vy);
    if (port_duel()->mouse) {
        fight.turn = held_to(off, MOUSE_TURN);
    } else {
        fight.turn = held_to(held_to(off, PAD_TURN), (fight.turn < 0 ? -fight.turn : fight.turn) + PAD_TURN / 4);
    }
    viewer.view_rot.vy = (viewer.view_rot.vy + fight.turn) & 0xfff;
    st_view_turned(port_duel()->mouse ? PORT_VIEW_BY_MOUSE : PORT_VIEW_BY_BUTTONS);
}

/* an attack he has had time to see and that has not struck yet (its first half) */
static int sees_attack(void) {
    const Creature *e = creature();

    return fight.attacking && (s16)e->anim_frame > REACTION * e->anim_step;
}

void st_duel_walk(void) {
    int right = 0, ahead, farther, most;

    if (port_duel() == NULL || fight.ticks <= SETTLE_TICKS) {
        return;
    }
    farther = creature()->player_dist_xz - fighting_distance();
    ahead = held_to(farther, WALK);
    switch (port_duel()->move) {
    case PORT_DUEL_CIRCLE:
        /* (with the pad no faster round it than he can turn) */
        most = port_duel()->mouse ? WALK : PAD_TURN * creature()->player_dist_xz / UNITS_A_RADIAN;
        right = fight.side * (most < WALK ? most : WALK);
        break;
    case PORT_DUEL_DODGE:
        if (sees_attack()) {
            right = fight.side * WALK;
        }
        break;
    case PORT_DUEL_RETREAT:
        if (sees_attack()) {
            ahead = -WALK;
        }
        break;
    }
    if ((right != 0 || ahead < -WALK / 2) && vector_length_xz(viewer.velocity.vx, viewer.velocity.vz) < WALK / 4) {
        count.blocked++;
        if (++fight.blocked_now > 4) {
            fight.side = -fight.side;
            fight.blocked_now = 0;
        }
    } else {
        fight.blocked_now = 0;
    }
    viewer.walk_velocity.vx = (s16)right;
    viewer.walk_velocity.vz = (s16)ahead;
}

void st_duel_hit(void) {
    count.hits += fight.ticks > SETTLE_TICKS;
}
