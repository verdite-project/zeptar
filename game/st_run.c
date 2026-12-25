/*
 * The Run Button (run_button, walk_speed, F1 > Gameplay; docs/GAMEPLAY.md "Run Button"). Compiled like the game.
 *
 * Running as King's Field II and III have it (KF3's player_update_actions_and_charge and player_update_frame): while the
 * button is held the player walks up to 1.68 times as fast, the weapon and the magic gauge fall by a tenth of a full one a
 * tick, nothing can be struck and the defense that is the player's own, not his gear's, falls to a quarter. With the weapon
 * gauge empty he runs on, but it neither fills nor lets him strike for RUN_WAIT ticks after he stops. Shadow Tower keeps
 * the same wait after a swing (viewer.weapon_gauge_delay), so its own code does the rest.
 *
 * Where: player_update sets viewer.walk_speed_max and calls the hands' update, player_update_look (at its end,
 * KF_PORT_HOOK(player_update_look): st_run_tick), player_update_walk and, last, the gauges' refills. With the setting off
 * nothing here writes to the game.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/input/pad.h>
#include <game/player/player.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/gameplay.h>
#include <port/host.h>
#include <port/platform.h>
#include <port/sticks.h>
#include "st_seam.h"

#define WALK_TOP 192 /* player_update's viewer.walk_speed_max */
#define GAUGE_FULL 5120
#define RUN_DRAIN (GAUGE_FULL / 10) /* a tick, of each gauge (KF: 500 of 5000) */
#define RUN_WAIT 40                 /* ticks an emptied weapon gauge waits, from the last one run (KF2's; KF3: 60) */
#define PRESS_KEPT 6                /* an attack pressed this many ticks before the wait's end comes at its end */
#define RUN_PACE 2800               /* the speed added at full run, of 4096 (KF) */
#define RUN_PACE_STEP 800           /* a tick, up and down */
#define GUARD_FULL 4096             /* the share of the player's own defense that counts */
#define GUARD_LEAST 1024
#define GUARD_STEP 128              /* a tick, down and up */

static int pace;               /* 0 .. RUN_PACE */
static int guard = GUARD_FULL; /* GUARD_LEAST .. GUARD_FULL */
static int running;            /* this tick */
static int waiting;            /* the weapon gauge was run empty and its wait is not over */

/* a key, button or stick asks to walk or step */
static int asks_to_move(void) {
    static const PortWalk still;
    PortSticks sticks = platform_pad_sticks();
    PortStickOptions options = port_stick_options();
    PortWalk walk = port_stick_walk(&sticks, &options, still, 4096);

    return walk.right != 0 || walk.ahead != 0 ||
           (pad_state.held & (pad_state.buttons[PAD_ACTION_FORWARD] | pad_state.buttons[PAD_ACTION_BACK] |
                                 pad_state.buttons[PAD_ACTION_MOVE_LEFT] | pad_state.buttons[PAD_ACTION_MOVE_RIGHT])) != 0;
}

/* not slowed or paralyzed, not carrying too much, the left hand (a shield, mostly) at rest */
static int able_to_run(void) {
    return viewer.timers.halves[3][0] == 0 && viewer.timers.halves[1][0] == 0 &&
           viewer.equip_weight <= viewer.equip_weight_limit && (viewer.action_timers.halves[1] == -1 || st_run_bow_drawn());
}

/* a bow (models 31 to 34; both hands' timers run) is in the right hand and being drawn: its gauge is how far, not stamina */
int st_run_bow_drawn(void) {
    return viewer.slot_model_ids[0] >= 31 && viewer.slot_model_ids[0] <= 34 && viewer.action_timers.halves[0] != -1;
}

static int step_to(int now, int to, int by) {
    return now < to ? (now + by < to ? now + by : to) : (now - by > to ? now - by : to);
}

static u16 drained(u16 gauge) {
    return gauge > RUN_DRAIN ? gauge - RUN_DRAIN : 0;
}

static int within(int value, int most) {
    return value <= most && value >= -most;
}

static int held_to(int value, int most) {
    return value > most ? most : value < -most ? -most : value;
}

void st_run_tick(void) {
    int top;

    if (st_seam_behind()) {
        return; /* (a seamless door's other area: nobody is in it) */
    }
    if (!port_run_button()) {
        pace = running = waiting = 0;
        guard = GUARD_FULL;
        return;
    }
    running = !port_cinematic_flying() && viewer.state != VIEWER_STATE_DYING && port_controls_run_held() &&
              asks_to_move() && able_to_run();
    pace = step_to(pace, running ? RUN_PACE : 0, RUN_PACE_STEP);
    guard = step_to(guard, running ? GUARD_LEAST : GUARD_FULL, GUARD_STEP);
    if (running) {
        if (!st_run_bow_drawn()) {
            viewer.weapon_gauge = drained(viewer.weapon_gauge);
            /* (the hand's update takes one off it later this tick) */
            if (viewer.weapon_gauge == 0) {
                viewer.weapon_gauge_delay = RUN_WAIT;
                waiting = 1;
            } else if (viewer.weapon_gauge_delay == 0) {
                viewer.weapon_gauge_delay = 1;
            }
        }
        viewer.magic_gauge = drained(viewer.magic_gauge);
        if (viewer.magic_gauge_delay == 0) {
            viewer.magic_gauge_delay = 1;
        }
    }
    waiting = waiting && viewer.weapon_gauge_delay != 0;
    if (viewer.state != VIEWER_STATE_QUICK_ITEM && (running || (waiting && viewer.weapon_gauge_delay > PRESS_KEPT))) {
        /* the game keeps a press until it is used: one from the run would strike seconds later, by itself. (With the PS1's
         * quick items open the press is their "next": the game uses it this tick, and strikes nothing) */
        pad_state.pressed &= ~pad_state.buttons[PAD_ACTION_RIGHT_HAND];
    }
    /* the slower walk, and the run by that. At 80 percent both are KF2's and KF3's by the clock, not the tick: 200 and 336 a
     * tick at 15 ticks a second there are 3000 and 5040 a second, 153 and 257 at 20 here 3060 and 5140 */
    top = viewer.walk_speed_max;
    viewer.walk_speed_max = top * port_walk_speed() / 100;
    viewer.walk_speed_max += viewer.walk_speed_max * pace / 4096;
    if (!running) { /* a run ends as its speed does, not in a long slide */
        viewer.walk_velocity.vx = held_to(viewer.walk_velocity.vx, top > viewer.walk_speed_max ? top : viewer.walk_speed_max);
        viewer.walk_velocity.vz = held_to(viewer.walk_velocity.vz, top > viewer.walk_speed_max ? top : viewer.walk_speed_max);
    }
    if (port_controls_log) {
        port_log("[run] vblank %u %s speed %d top %d gauges %d %d wait %d guard %d hp %d quick %d\n", port_vblank_count,
            running ? "running" : "walking", viewer.walk_speed, (int)viewer.walk_speed_max, viewer.weapon_gauge,
            viewer.magic_gauge, viewer.weapon_gauge_delay, guard, viewer.hp, viewer.quick_item_index);
    }
}

/* A run's step is longer than the player is wide (his radius is 256): in one piece it can pass a wall out of a corner, as
 * player_move's pushes out of a wall and along the next are not looked at again. So past the game's own top speed the step
 * is made in several, none longer than the game's longest. In place of player_update_walk (game/st_seam_fight.c); a mod's
 * faster walk (game/st_player_moves.c) is made so too. */
void st_run_walk(void) {
    SVECTOR way = { 0, 0, 0, 0 };
    int stopped = viewer.motion_stopped, speed, heading, right, ahead, push_x, push_z, vertical, steps;

    if (pace == 0 && within(viewer.walk_velocity.vx, WALK_TOP) && within(viewer.walk_velocity.vz, WALK_TOP) &&
            viewer.walk_speed_max <= WALK_TOP) {
        player_update_walk();
        return;
    }
    viewer.motion_stopped = 1; /* (all of it but the step) */
    player_update_walk();
    viewer.motion_stopped = stopped;
    speed = viewer.walk_speed;
    if (speed == 0 || stopped != 0) {
        return;
    }
    /* the way it goes, as player_update_walk has it: each part of the velocity by its own share, turned by the view */
    right = viewer.walk_velocity.vx * (viewer.walk_velocity.vx < 0 ? -viewer.walk_velocity.vx : viewer.walk_velocity.vx);
    ahead = viewer.walk_velocity.vz * (viewer.walk_velocity.vz < 0 ? -viewer.walk_velocity.vz : viewer.walk_velocity.vz);
    heading = (ratan2(ahead, right) + viewer.view_rot.vy) & 0xfff;
    push_x = viewer.push_x;
    push_z = viewer.push_z;
    vertical = viewer.vertical_speed;
    for (steps = (speed + WALK_TOP - 1) / WALK_TOP; steps > 0; steps--) {
        int step = speed / steps;

        /* once a tick: the fall, and what a moving floor adds */
        viewer.push_x = push_x;
        viewer.push_z = push_z;
        player_move(heading, step);
        viewer.vertical_speed = 0;
        way.vx += viewer.velocity.vx;
        way.vy += viewer.velocity.vy;
        way.vz += viewer.velocity.vz;
        speed -= step;
    }
    viewer.vertical_speed = vertical;
    viewer.velocity = way;
}

/* player_update_hands' call: no blow or shot starts at a run (KF2 and KF3 read the attack only when not running). The left hand's stops it (able_to_run) */
void st_run_start_hand_action(u8 value, u8 slot) {
    if (slot == 0 && running && !st_seam_behind()) {
        return;
    }
    player_start_hand_action(value, slot);
}

/* around the game's player_hit (game/st_cheats.c): the player's own share of both defenses, the part max HP and MP and his
 * own DEF and magic DEF make, not his gear's, counts by `guard` */
static u16 lowered(u16 defense, int own) {
    int less = own * (GUARD_FULL - guard) / GUARD_FULL;

    return less <= 0 ? defense : less < defense ? defense - less : 1;
}

void st_run_guard_open(StRunGuard *g) {
    g->on = guard < GUARD_FULL && port_run_button();
    if (!g->on) {
        return;
    }
    g->armour = viewer.armour_defence;
    g->magic = viewer.magic_defence;
    viewer.armour_defence = g->low_armour = lowered(g->armour, viewer.physical_base + (viewer.base_attributes[2] >> 2));
    viewer.magic_defence = g->low_magic = lowered(g->magic, viewer.magic_base + (viewer.base_attributes[9] >> 2));
}

void st_run_guard_close(const StRunGuard *g) {
    if (!g->on) {
        return;
    }
    /* (a piece of gear the hit broke has the game work both out again: then they stand) */
    if (viewer.armour_defence == g->low_armour) {
        viewer.armour_defence = g->armour;
    }
    if (viewer.magic_defence == g->low_magic) {
        viewer.magic_defence = g->magic;
    }
}
