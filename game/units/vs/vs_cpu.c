/*
 * Versus mode's computer opponent (docs/VERSUS.md): compiled into VS.EXE (its symbols are prefixed prg_vs_), called
 * from the decomp's KF_PORT_HOOK(vs_round_start) and KF_PORT_HOOK(vs_fight_frame) in round_play.
 *
 * It plays as a player does: each frame, before fighter_update reads the two pads, it writes the buttons of the
 * fighter it plays (vs_pad_state.pads[n]) and nothing else, so it has a creature's own speed, reach, gauge and
 * attacks. It knows them from the fighter's data, as fighter_update and fighter_hit_test use them:
 *
 *   Up / Down walk along the facing, R1 turns to the opponent (Left / Right turn at half that speed);
 *   Triangle attacks, Circle or Cross within 20 vblanks of it change to the creature's second and third attacks;
 *   Square, with the gauge full, the special attack, with the same two changes;
 *   Circle held guards, against attacks from the front (not specials).
 *
 * The levels differ in how fast it answers, how often it guards, how long it waits between attacks, and whether it
 * turns with R1. The choices are drawn by lot from a generator of its own, seeded with the vblank count.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <versus/core/buffer.h>
#include <versus/core/data.h>
#include <versus/core/pad.h>
#include <versus/fighter/fighter_ids.h>
#include <versus/menu/menu.h>
#include <game/input/pad_buttons.h>
#include <port/versus.h>

#include "vs_port.h"

#define PHASE_FIGHT 1 /* round_phase (src/versus/core/main.c) */
#define PHASE_DRAW 4
#define PHASE_FIRST_WINS 8
#define PHASE_SECOND_WINS 9
#define NO_ANIM 255
#define CREATURES 151
#define IMMOBILE 99 /* VsFighterData.move_kind */
#define ATTACKS 3 /* the first attack, and those Circle and Cross change it to */
#define CHANGE_VBLANKS 20 /* fighter_update's, for that change */
#define GUARD_ARC 256 /* fighter_hit_test's: how far off its facing a guard blocks */
#define RING 15500 /* fighter_is_out_of_bounds: farther out from the centre loses */

typedef struct {
    int answer; /* vblanks before it answers the opponent's attack */
    int guard; /* percent of the attacks it guards against */
    int wait, wait_more; /* vblanks between its attacks: at least, and up to so many more */
    int back_off; /* percent of its attacks it steps back after */
    int special; /* percent chance to use a full gauge when it comes to attack */
    int quick_turn; /* turns with R1, in its attacks too */
} Level;

static const Level levels[PORT_VERSUS_OPPONENTS] = {
    { 0 },
    { 24, 15, 45, 75, 50, 30, 0 }, /* easy */
    { 12, 45, 12, 40, 30, 60, 1 }, /* normal */
    { 4, 85, 0, 10, 15, 90, 1 }, /* hard */
};

typedef struct {
    int wait; /* vblanks to its next attack */
    int back; /* vblanks left of a step back */
    int attack; /* the attack it goes for: 0..ATTACKS - 1 */
    int change_at; /* vblanks into it that it presses Circle or Cross */
    int seen; /* the opponent's state, last frame */
    int seen_special;
    int side, side_for; /* with the 2D controls: the way it walks around the opponent, the vblanks left of it */
    int answer; /* vblanks to its guard, -1: it lets this attack come */
} Cpu;

static Cpu cpu[2];
static u32 lot;
static int over; /* the phase that ended the round, -1 once its result is reported */

void vs_cpu_seed(unsigned int seed) {
    lot = seed * 2654435761u | 1;
}

/* 0 .. n - 1 */
static int draw(int n) {
    if (lot == 0) {
        lot = (u32)vs_pad_state.vsync_count * 2 + 1;
    }
    lot = lot * 1664525 + 1013904223;
    return (int)((lot >> 8) % (u32)n);
}

/* ---- What a creature can do -------------------------------------------------------------------------------------- */

static int has_attack(const VsFighterData *d, int first, int attack) {
    return d->anims[first].anim != NO_ANIM && d->anims[first + attack].anim != NO_ANIM;
}

/* how far an attack carries the fighter forward by `frame` of its animation */
static int lunge(const VsHitRecord *h, int frame) {
    int total = 0;
    int i;

    for (i = 0; i < h->move_count && i < 3; i++) {
        int from = h->moves[i].from, to = h->moves[i].to;

        if (frame >= to) {
            total += h->moves[i].speed;
        } else if (frame > from) {
            total += h->moves[i].speed * (frame - from) / (to - from);
        }
    }
    return total;
}

/* the distance between two fighters' centres an attack reaches over (fighter_hit_test's, and its lunge) */
static int attack_reach(const VsFighterData *d, int attack, int opponent_radius) {
    const VsHitRecord *h = &d->combo_hits[attack];
    int best = 0;
    int i;

    if (h->hit_count == 3 && h->hits[0].frame == 0 && h->hits[1].frame == 0 && h->hits[2].frame == 0) {
        best = d->radius + lunge(h, 4096); /* (hits as it touches, at any frame) */
    } else {
        for (i = 0; i < h->hit_count && i < 3; i++) {
            int reach = h->hits[i].range + d->radius + lunge(h, h->hits[i].frame);

            best = reach > best ? reach : best;
        }
    }
    return best + opponent_radius;
}

static int longest_reach(const VsFighterData *d, int opponent_radius) {
    int best = 0;
    int i;

    for (i = 0; i < ATTACKS; i++) {
        if (has_attack(d, FIGHTER_ANIM_COMBO, i)) {
            int reach = attack_reach(d, i, opponent_radius);

            best = reach > best ? reach : best;
        }
    }
    return best;
}

/* one of the attacks the creature has, -1 when it has none (specials only) */
static int draw_attack(const VsFighterData *d) {
    int have[ATTACKS];
    int n = 0;
    int i;

    for (i = 0; i < ATTACKS; i++) {
        if (has_attack(d, FIGHTER_ANIM_COMBO, i)) {
            have[n++] = i;
        }
    }
    return n == 0 ? -1 : have[draw(n)];
}

int vs_cpu_pick_creature(const s32 *team) {
    /* menu_creature_select_run's: no fighters of these */
    static const u8 none[] = { 3, 5, 6, 7, 9, 10, 11, 19, 25, 26, 33, 38, 42, 54, 55, 67, 70, 73, 83, 84, 85, 86, 89,
        90, 91, 92, 106, 108, 109, 116, 118, 131, 132, 133, 135, 140, 142, 150 };

    for (;;) {
        int kind = draw(CREATURES);
        int i, ok = fighter_data[kind].move_kind != IMMOBILE && fighter_data[kind].anims[FIGHTER_ANIM_COMBO].anim != NO_ANIM;

        for (i = 0; i < (int)sizeof(none); i++) {
            ok &= kind != none[i];
        }
        for (i = 0; i < 3; i++) {
            ok &= kind != team[i];
        }
        if (ok) {
            return kind;
        }
    }
}

/* ---- The fight --------------------------------------------------------------------------------------------------- */

static void press(int n, u32 button) {
    vs_pad_state.pads[n].held |= button;
    vs_pad_state.pads[n].pressed |= button;
}

static void next_attack(Cpu *c, const Level *level, const VsFighterData *d) {
    c->wait = level->wait + draw(level->wait_more);
    c->attack = draw_attack(d);
    c->change_at = 2 + draw(CHANGE_VBLANKS - 8);
}

/* the opponent's attack: when to guard against it, once as it starts */
static void watch(Cpu *c, const Level *level, const VsFighter *o) {
    int attacking = o->state == FIGHTER_STATE_COMBO;

    if (attacking && c->seen != FIGHTER_STATE_COMBO) {
        c->answer = draw(100) < level->guard ? level->answer : -1;
    } else if (attacking && c->answer > 0) {
        c->answer -= frames_per_draw;
        c->answer = c->answer < 0 ? 0 : c->answer;
    }
    c->seen = o->state;
}

/* with the 2D controls: around the opponent now and then between its attacks, and out of a special's way, which no guard
 * stops */
static void side_step(Cpu *c, const Level *level, const VsFighter *f, const VsFighter *o) {
    int special = o->state == FIGHTER_STATE_GAUGE_ATTACK && c->seen_special == 0;
    int edge = SquareRoot0(f->position.vx * f->position.vx + f->position.vz * f->position.vz) > RING - 3000;

    c->seen_special = o->state == FIGHTER_STATE_GAUGE_ATTACK;
    if (c->side_for > 0 && !edge) {
        c->side_for -= frames_per_draw;
        return;
    }
    c->side = 0;
    if (!port_versus_2d() || edge || (f->state != FIGHTER_STATE_STAND && f->state != FIGHTER_STATE_WALK)) {
        return;
    }
    if (special ? draw(100) < level->guard : c->wait > 0 && draw(90) < frames_per_draw) {
        c->side = draw(2) ? 1 : -1;
        c->side_for = 20 + draw(40);
    }
}

int vs_cpu_side(int n) {
    return cpu[n].side;
}

static void play(int n) {
    const Level *level = &levels[port_versus_cpu(n)];
    VsFighter *f = &shared_buffer.fighter[n];
    VsFighter *o = &shared_buffer.fighter[1 - n];
    VsFighterData *d = &f->data;
    VsPad *pad = &vs_pad_state.pads[n];
    Cpu *c = &cpu[n];
    int dx = f->position.vx - o->position.vx, dz = f->position.vz - o->position.vz;
    int distance = SquareRoot0(dx * dx + dz * dz);
    int from_centre =
            SquareRoot0(f->position.vx * f->position.vx + f->position.vz * f->position.vz);
    /* how far its facing is off the opponent, -2048..2047 (positive: Right turns to it) */
    int off = ((((int)ratan2(dx, dz) - f->facing) + 2048) & 0xfff) - 2048;
    int to_side = off < 0 ? -off : off;
    int can_move = d->move_kind != IMMOBILE;
    int reach;

    pad->held = 0;
    pad->pressed = 0;
    watch(c, level, o);
    side_step(c, level, f, o);
    if (c->back > 0) {
        c->back -= frames_per_draw;
    }

    switch (f->state) {
    case FIGHTER_STATE_COMBO:
    case FIGHTER_STATE_GAUGE_ATTACK:
        if (level->quick_turn) {
            pad->held |= PAD_BUTTON_R1;
        }
        if (c->attack > 0 && c->change_at >= 0) {
            c->change_at -= frames_per_draw;
            if (c->change_at < 0) {
                press(n, c->attack == 1 ? PAD_BUTTON_CIRCLE : PAD_BUTTON_CROSS);
            }
        }
        c->wait = -1; /* (over: what to do next is drawn below) */
        return;
    case FIGHTER_STATE_HURT:
    case FIGHTER_STATE_DOWN:
        return;
    }

    if (c->wait < 0) {
        next_attack(c, level, d);
        if (draw(100) < level->back_off) {
            c->back = 20 + draw(30);
        }
    } else if (c->wait > 0) {
        c->wait -= frames_per_draw;
        c->wait = c->wait < 0 ? 0 : c->wait;
    }

    /* guard, faced to the attack */
    if (c->seen == FIGHTER_STATE_COMBO && c->answer == 0 && to_side < GUARD_ARC - 32 &&
            distance <= longest_reach(&o->data, d->radius) + 200) {
        pad->held |= PAD_BUTTON_CIRCLE;
        return;
    }

    /* turn to it */
    if (level->quick_turn) {
        pad->held |= PAD_BUTTON_R1;
    } else if (to_side > 64) {
        pad->held |= off > 0 ? PAD_BUTTON_RIGHT : PAD_BUTTON_LEFT;
    }

    if (c->back > 0 && can_move && from_centre < RING - 4500) {
        pad->held |= PAD_BUTTON_DOWN;
        return;
    }

    if (c->wait == 0 && o->state != FIGHTER_STATE_DOWN) {
        /* the special, a full gauge: drawn once for each attack */
        if (d->anims[FIGHTER_ANIM_GAUGE_ATTACK].anim != NO_ANIM && f->gauge == d->max_gauge && to_side < 96) {
            if (c->attack < 0 || draw(100) < level->special) {
                c->attack = draw(ATTACKS);
                if (!has_attack(d, FIGHTER_ANIM_GAUGE_ATTACK, c->attack)) {
                    c->attack = 0;
                }
                press(n, PAD_BUTTON_SQUARE);
                return;
            }
        }
        if (c->attack >= 0) {
            reach = attack_reach(d, c->attack, o->data.radius);
            if (distance * 20 <= reach * 19 && to_side < 256 &&
                    from_centre + lunge(&d->combo_hits[c->attack], 4096) - distance < RING - 1000) {
                press(n, PAD_BUTTON_TRIANGLE);
                return;
            }
            if (!can_move && draw(30) == 0) {
                c->attack = draw_attack(d); /* (one that reaches, perhaps) */
            }
        }
    }

    /* walk up to it, close enough for the attack to come */
    if (can_move && to_side < 512) {
        reach = c->attack >= 0 ? attack_reach(d, c->attack, o->data.radius) * 9 / 10 : 4000;
        if (distance > reach) {
            pad->held |= PAD_BUTTON_UP;
        }
    }
}

void vs_cpu_round_start(void) {
    int n;

    over = 0;
    for (n = 0; n < 2; n++) {
        cpu[n].wait = -1;
        cpu[n].back = 0;
        cpu[n].attack = 0;
        cpu[n].seen = FIGHTER_STATE_STAND;
        cpu[n].answer = -1;
        cpu[n].side = 0;
        cpu[n].side_for = 0;
        cpu[n].seen_special = 0;
    }
}

void port_hook_vs_fight_frame(void) {
    int n;

    port_versus_menu_done(); /* (the pause menu's) */
    port_controls_versus_fight();
    vs_balance_fight_frame();
    vs_rules_fight_frame();
    if (round_phase != PHASE_FIGHT) {
        if (over == 0) {
            over = round_phase;
        }
        if (over > 0 && (round_phase == PHASE_DRAW || round_phase == PHASE_FIRST_WINS ||
                                round_phase == PHASE_SECOND_WINS)) {
            port_versus_round_over(over, round_phase, lineups[0].slot[round_index], shared_buffer.fighter[0].hp,
                lineups[1].slot[round_index], shared_buffer.fighter[1].hp);
            over = -1;
        }
        vs_2d_fight_frame();
        return;
    }
    for (n = 0; n < 2; n++) {
        if (port_versus_cpu(n) && !port_versus_idle()) {
            play(n);
        }
    }
    vs_2d_fight_frame(); /* (what the pads mean with the 2D controls) */
}
