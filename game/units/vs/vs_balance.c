/*
 * Versus mode's balanced creatures, an option (docs/VERSUS.md "Balanced creatures"): compiled into VS.EXE (its symbols
 * are prefixed prg_vs_), called from the decomp's KF_PORT_HOOK sites (kf/lib/port_hook.h).
 *
 * A fighter gets its creature's hit points of vs_balance_table.h as a round loads, and does the table's percentage of
 * its own damage. No attack takes more than a part of the opponent's full hit points, all of its hits together, so
 * none can win a round alone. Nothing else about a creature changes, and nothing of the save's.
 *
 * Without the option this only counts what each attack does (vs_league.c).
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <versus/core/buffer.h>
#include <versus/core/data.h>
#include <versus/fighter/fighter_ids.h>
#include <versus/menu/menu.h>
#include <port/versus.h>

#include "vs_port.h"

static const struct {
    u16 hp, damage; /* full hit points (0: the game's), and percent of the game's damage */
} table[151] = {
#include "vs_balance_table.h"
};

static VsBalance now[2];
static int state[2], anim[2], frame[2]; /* the attack each fighter is in, to know the next one */
int vs_attack_done[2]; /* what the attack each fighter is in, or did last, has taken off in hit points */
int vs_attack_most[2]; /* the most one attack took, in thousandths of the opponent's full hit points */

void vs_balance_set(int n, const VsBalance *b) {
    VsFighter *f = &shared_buffer.fighter[n];

    now[n] = *b;
    if (b->hp > 0) {
        f->data.max_hp = (s16)b->hp;
        f->hp = (s16)b->hp;
    }
    state[n] = anim[n] = frame[n] = 0;
    vs_attack_done[n] = vs_attack_most[n] = 0;
}

void vs_balance_of(VsBalance *b, int creature) {
    b->hp = 0;
    b->damage = 100;
    b->cap = VS_BALANCE_CAP;
    if (creature >= 0 && creature < 151 && table[creature].hp != 0) {
        b->hp = table[creature].hp;
        b->damage = table[creature].damage;
    }
}

void port_hook_vs_fighters_loaded(void) {
    static const VsBalance plain = { 0, 100, 0 };
    int n;

    for (n = 0; n < 2; n++) {
        VsBalance b = plain;

        if (port_versus_balance()) {
            vs_balance_of(&b, lineups[n].slot[round_index]);
        }
        vs_balance_set(n, &b);
    }
}

/* before the fighters are updated: a new attack starts its count again */
void vs_balance_fight_frame(void) {
    int n;

    for (n = 0; n < 2; n++) {
        const VsFighter *f = &shared_buffer.fighter[n];
        int attacks = f->state == FIGHTER_STATE_COMBO || f->state == FIGHTER_STATE_GAUGE_ATTACK;

        if (attacks && (f->state != state[n] || f->anim != anim[n] || f->anim_frame < frame[n])) {
            vs_attack_done[n] = 0;
        }
        state[n] = f->state;
        anim[n] = f->anim;
        frame[n] = f->anim_frame;
    }
}

int vs_balance_damage(int id, int total) {
    const VsBalance *b = &now[id];

    if (b->damage != 100 && total > 0) {
        total = total * b->damage / 100;
        total += total == 0;
    }
    if (b->cap > 0) {
        int most = shared_buffer.fighter[1 - id].data.max_hp * b->cap / 100 - vs_attack_done[id];

        total = total > most ? most : total;
    }
    return total < 0 ? 0 : total;
}

int vs_balance_estimate(int id, int total, int cap) {
    const VsBalance *b = &now[id];
    int most = shared_buffer.fighter[1 - id].data.max_hp * b->cap / 100;

    if (cap) {
        return b->cap > 0 && total > most ? most : total;
    }
    if (b->damage != 100 && total > 0) {
        total = total * b->damage / 100;
        total += total == 0;
    }
    return total;
}

/* what is taken off in the end (after vs_rules.c's percentage) */
void vs_balance_count(int id, int total) {
    int full = shared_buffer.fighter[1 - id].data.max_hp;
    int part;

    vs_attack_done[id] += total;
    part = full > 0 ? vs_attack_done[id] * 1000 / full : 0;
    vs_attack_most[id] = part > vs_attack_most[id] ? part : vs_attack_most[id];
}
