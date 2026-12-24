/*
 * Versus mode's 2D controls, an option (docs/VERSUS.md "2D controls"): compiled into VS.EXE (its symbols are prefixed
 * prg_vs_), called from the decomp's KF_PORT_HOOK(vs_fight_frame) and KF_PORT_HOOK(vs_fight_frame_end) around the two
 * fighter_update calls.
 *
 * The game's controls are a tank's: up and down walk along the facing, left and right turn. Here a fighter always
 * faces its opponent, and the directions are the screen's: toward or away from the opponent, whichever side it is on
 * now, and up and down around it, away from the camera or toward it.
 *
 * The walking is still the game's. For the update alone the fighter's facing is turned to the way it goes and Up (or,
 * going back, Down) is held, so each creature walks at its own speed, with its own steps and animations; then it faces
 * the opponent again. No creature has an animation for a side step, so for the picture alone (vs_fighter_draw) a walker
 * is drawn turned to where it goes and turns back when it stops; one that slides without walking is not. What the
 * facing decides (what an attack or a guard reaches) goes by the opponent all along.
 *
 * In an attack a fighter turns after the opponent at its own turning speed (half of what R1 gives the game's
 * controls), so walking round an attack can evade it.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <versus/core/buffer.h>
#include <versus/core/data.h>
#include <versus/core/main.h>
#include <versus/core/pad.h>
#include <versus/fighter/fighter_ids.h>
#include <game/input/pad_buttons.h>
#include <port/versus.h>

#include "vs_port.h"

#define PHASE_FIGHT 1 /* round_phase (src/versus/core/main.c) */
#define QUARTER 1024 /* a quarter turn */
#define FACE_STEP 256 /* the turn to the opponent, a vblank */
#define LEAN_STEP 128 /* the picture's turn to where it walks, a vblank (and twice that back, for an attack) */
#define UNSURE 819 /* a side is the other one once it is clearly so (0.2 of 4096): no flicker as they pass */
#define IMMOBILE 99 /* VsFighterData.move_kind */
#define SLIDES 2
#define MOVES (PAD_BUTTON_UP | PAD_BUTTON_DOWN | PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT | PAD_BUTTON_R1)

typedef struct {
    int side; /* the opponent is to its right on the screen (1) or left (-1) */
    int depth; /* its left hand (a quarter turn from the opponent) is the far side (1) or the near one (-1) */
    int walks; /* this update walks: the rest is to put back */
    int circle; /* and only around the opponent */
    int facing;
    int distance;
    int ox, oz;
    int lean, lean_to; /* the picture's turn off the facing */
} Mover;

static Mover movers[2];
static int drawn_facing; /* vs_fighter_draw: to put back */

/* (SquareRoot0 is a table's, off by up to one part in 128: going round would drift in and out) */
static int root(int n) {
    int bit = 1 << 15, r = 0;

    for (; bit != 0; bit >>= 1) {
        if ((r + bit) * (r + bit) <= n) {
            r += bit;
        }
    }
    return r;
}

static int wrap(int a) {
    return ((a + 2048) & 0xfff) - 2048;
}

static int approach(int from, int to, int step) {
    return from < to ? (from + step > to ? to : from + step) : (from - step < to ? to : from - step);
}

void vs_2d_round_start(void) {
    int n;

    for (n = 0; n < 2; n++) {
        movers[n].side = n == 0 ? 1 : -1;
        movers[n].depth = n == 0 ? 1 : -1;
        movers[n].walks = 0;
        movers[n].lean = movers[n].lean_to = 0;
    }
}

/* which way things are on the screen, from the camera */
static void look(Mover *m, int to_x, int to_z) {
    const MATRIX *view = &vs_gfx_state.view_matrix;
    int right = (view->m[0][0] * to_x + view->m[0][2] * to_z) >> 12;
    int far = (view->m[2][0] * to_z - view->m[2][2] * to_x) >> 12; /* (the left hand: (to_z, -to_x)) */
    int len = root(view->m[2][0] * view->m[2][0] + view->m[2][2] * view->m[2][2]);

    if (right > UNSURE || right < -UNSURE) {
        m->side = right > 0 ? 1 : -1;
    }
    /* (the camera looks down: its forward on the ground, at its full length) */
    far = len > 0 ? far * 4096 / len : 0;
    if (far > UNSURE || far < -UNSURE) {
        m->depth = far > 0 ? 1 : -1;
    }
}

static void before(int n) {
    VsFighter *f = &shared_buffer.fighter[n], *o = &shared_buffer.fighter[1 - n];
    VsPad *pad = &vs_pad_state.pads[n];
    Mover *m = &movers[n];
    int dx = o->position.vx - f->position.vx, dz = o->position.vz - f->position.vz;
    int target = ratan2(-dx, -dz) & 0xfff;
    int off = wrap(target - f->facing);
    int turn = 0, ahead, around;
    u32 held;

    m->walks = 0;
    m->lean_to = 0;
    switch (f->state) {
    case FIGHTER_STATE_STAND:
    case FIGHTER_STATE_WALK:
    case FIGHTER_STATE_GUARD:
        turn = FACE_STEP * frames_per_draw;
        break;
    case FIGHTER_STATE_COMBO:
    case FIGHTER_STATE_GAUGE_ATTACK:
        turn = f->data.turn_speed * frames_per_draw;
        break;
    }
    f->facing = (f->facing + approach(0, off, turn)) & 0xfff;

    look(m, -rsin(target), -rcos(target));
    if (port_versus_cpu(n)) {
        held = pad->held;
        ahead = held & PAD_BUTTON_UP ? 1 : held & PAD_BUTTON_DOWN ? -1 : 0;
        around = vs_cpu_side(n);
    } else {
        held = pad_buffers[n].status == 0 ? (u16)~pad_buffers[n].buttons : 0;
        ahead = ((held & PAD_BUTTON_RIGHT ? 1 : 0) - (held & PAD_BUTTON_LEFT ? 1 : 0)) * m->side;
        around = ((held & PAD_BUTTON_UP ? 1 : 0) - (held & PAD_BUTTON_DOWN ? 1 : 0)) * m->depth;
    }
    pad->held = held & ~MOVES;
    if ((ahead == 0 && around == 0) || (f->state != FIGHTER_STATE_STAND && f->state != FIGHTER_STATE_WALK) ||
            (held & PAD_BUTTON_CIRCLE) || f->data.move_kind == IMMOBILE) {
        return;
    }
    m->walks = 1;
    m->circle = ahead == 0;
    m->facing = f->facing;
    m->distance = root(dx * dx + dz * dz);
    m->ox = o->position.vx;
    m->oz = o->position.vz;
    /* ahead and to a side: half way between; back and to a side: back to front, the other way round */
    turn = around * (ahead == 0 ? QUARTER : ahead * QUARTER / 2);
    f->facing = (target + turn) & 0xfff;
    pad->held |= ahead < 0 ? PAD_BUTTON_DOWN : PAD_BUTTON_UP;
    if (f->data.move_kind != SLIDES) {
        m->lean_to = turn;
    }
}

static void after(int n) {
    VsFighter *f = &shared_buffer.fighter[n];
    Mover *m = &movers[n];
    int step = LEAN_STEP * frames_per_draw;

    if (m->walks) {
        f->facing = m->facing;
        if (m->circle) {
            /* (a straight step would lead away) */
            int x = f->position.vx - m->ox, z = f->position.vz - m->oz, now = root(x * x + z * z);

            if (now > 0) {
                f->position.vx = m->ox + x * m->distance / now;
                f->position.vz = m->oz + z * m->distance / now;
            }
        }
    }
    if (f->state != FIGHTER_STATE_STAND && f->state != FIGHTER_STATE_WALK) {
        m->lean_to = 0;
        step *= 2;
    }
    m->lean = approach(m->lean, m->lean_to, step);
}

void vs_2d_fight_frame(void) {
    int n;

    for (n = 0; n < 2; n++) {
        if (round_phase == PHASE_FIGHT && port_versus_2d()) {
            before(n);
        } else {
            movers[n].walks = 0;
            movers[n].lean_to = 0;
            if (port_versus_2d()) {
                vs_pad_state.pads[n].held &= ~MOVES; /* (as the time is up: no step on the game's controls) */
            }
        }
    }
}

void port_hook_vs_fight_frame_end(void) {
    after(0);
    after(1);
}

void port_hook_vs_fighter_draw(int i) {
    VsFighter *f = &shared_buffer.fighter[i];

    drawn_facing = f->facing;
    f->facing = (f->facing + movers[i].lean) & 0xfff;
}

void port_hook_vs_fighter_drawn(int i) {
    shared_buffer.fighter[i].facing = (s16)drawn_facing;
}
