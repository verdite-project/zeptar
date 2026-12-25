/*
 * A league of versus mode's creatures, for the balance table (--versus-league, tools/versus_balance.py, docs/VERSUS.md
 * "Balanced creatures"): compiled into VS.EXE. The first round of a match plays the host's list of fights instead, the
 * computer against itself (vs_cpu.c), with the game's own steps and nothing drawn.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <versus/cd/cd.h>
#include <RAND.H>
#include <LIBGTE.H>
#include <game/anim/anim.h>
#include <versus/core/buffer.h>
#include <versus/core/data.h>
#include <versus/core/main.h>
#include <versus/core/pad.h>
#include <versus/core/scratch.h>
#include <versus/effect/effect.h>
#include <versus/fighter/fighter.h>
#include <versus/fighter/fighter_ids.h>
#include <versus/menu/menu.h>
#include <port/versus.h>

#include "vs_port.h"

#define PHASE_FIGHT 1
#define ROUND 1800
#define STEP 2 /* vblanks a step (port_versus_fight_frame) */

extern u32 round_timer;

static int loaded[2] = { -1, -1 }; /* the creature whose model each fighter has */

/* a fighter as fighters_load_round sets it, but for its model */
static void place(int n, int creature) {
    VsFighter *f = &shared_buffer.fighter[n];

    if (loaded[n] != creature) {
        loaded[n] = creature;
        cd_read_member(VS_ARCHIVE_VS_CRT, creature * 5, (u_long *)f);
        f->model_kind = ((StAnimFile *)f->file)->node_count ? 1 : 2;
        anim_sets_free_all();
        if (f->model_kind == 2) {
            anim_register(n, (StAnimFile *)f->file);
        } else {
            anim_set_register(n, (StAnimFile *)f->file);
        }
        f->anim_set = 0;
    }
    f->anim_slot = 0;
    f->data = fighter_data[creature];
    f->state = FIGHTER_STATE_STAND;
    f->anim = f->data.anims[FIGHTER_ANIM_STAND].anim;
    f->anim_step = f->data.anims[FIGHTER_ANIM_STAND].anim_step;
    f->anim_frame = 0;
    f->hp = f->data.max_hp;
    f->gauge = f->data.max_gauge;
    f->position.vx = f->position.vz = 0;
    f->position.vy = -f->data.origin_height;
    f->facing = n == 0 ? 3072 : 1024;
    f->rot_x = f->rot_z = 0;
    f->brightness = 128;
    f->guard_flash = 0;
    f->hp_target = 0;
    f->hits_left = 0;
}

/* the drawing poses a skeleton; a special may start from a point of it (effect_update) */
static void pose(int n) {
    VsFighter *f = &shared_buffer.fighter[n];

    if (f->model_kind == 1 && f->anim_frame != -1 && (f->data.attacks[0].offset_x == -32768 ||
            f->data.attacks[1].offset_x == -32768 || f->data.attacks[2].offset_x == -32768)) {
        VS_SCRATCHPAD->model = (u8 *)f->file + ((StAnimFile *)f->file)->model;
        anim_set_pose(&f->anim_set, n, f->anim, (u32)f->anim_frame);
    }
}

static int part(int n) {
    const VsFighter *f = &shared_buffer.fighter[n];

    return f->hp * 1000 / f->data.max_hp;
}

void vs_league_run(void) {
    PortVersusFight fight;

    while (port_versus_league_next(&fight)) {
        VsFighter *f = shared_buffer.fighter;
        int n, t, how = 't', winner;
        int first = fight.seed & 1; /* (round_timer's odd vblank: one of them all round long) */

        effects_clear();
        for (n = 0; n < 2; n++) {
            VsBalance b;

            b.hp = fight.hp[n];
            b.damage = fight.damage[n];
            b.cap = fight.cap;
            if (fight.damage[n] == 0) {
                vs_balance_of(&b, fight.creature[n]);
            }
            place(n, fight.creature[n]);
            vs_balance_set(n, &b);
        }
        n = f[0].data.radius >= 1400 || f[1].data.radius >= 1400 ? 3072 : 2048;
        f[0].position.vx = -n;
        f[1].position.vx = n;
        srand((u32)fight.seed);
        vs_pad_state.vsync_count = 1000 + fight.seed * 7;
        vs_cpu_seed((u32)fight.seed);
        vs_cpu_round_start();
        vs_2d_round_start();
        round_phase = PHASE_FIGHT;
        round_timer = vs_pad_state.vsync_count + ROUND;
        frames_per_draw = STEP;
        for (t = 0; t < ROUND; t += STEP) {
            if (f[0].hp == 0 || f[1].hp == 0) {
                how = 'k';
                break;
            }
            if (fighter_is_out_of_bounds(0) || fighter_is_out_of_bounds(1)) {
                how = 'r';
                break;
            }
            current_fighter = &f[1]; /* (as the drawing leaves it: a special reads it) */
            effects_run();
            port_hook_vs_fight_frame();
            fighter_update(first);
            fighter_update(1 - first);
            port_hook_vs_fight_frame_end();
            fighters_push_apart();
            pose(0);
            pose(1);
            vs_pad_state.vsync_count += STEP;
        }
        winner = how == 'r' ? fighter_is_out_of_bounds(1) - fighter_is_out_of_bounds(0) :
            (part(0) > part(1)) - (part(0) < part(1));
        port_versus_league_result(&fight, winner, how, t, part(0), part(1), vs_attack_most[0], vs_attack_most[1]);
    }
}
