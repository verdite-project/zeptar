/*
 * Versus mode's controls window and its menus' button prompts, the game's side (docs/VERSUS.md "The controls window"):
 * compiled into VS.EXE (its symbols are prefixed prg_vs_). It tells the host which screen is up, for the prompts, and
 * what the creatures the window is about can do; port/ui/versus_view.cpp draws both.
 *
 * TRIANGLE (Details) opens the window on the setup page (the controls alone) and in the pause menu (both fighters' moves), SELECT
 * in creature select and a creature's entry (that creature's). It has two pages, the controls and the moves (the setup page
 * has no creatures: only the first), turned with left and right. While it is up the screen behind gets no buttons.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <versus/core/data.h>
#include <versus/core/buffer.h>
#include <versus/core/pad.h>
#include <versus/fighter/fighter.h>
#include <versus/menu/menu.h>
#include <game/sound/sound.h>
#include <port/versus.h>

#include "vs_port.h"

#define NO_ANIM 255
#define CLOSES (PAD_BUTTON_CROSS | PAD_BUTTON_CIRCLE | PAD_BUTTON_TRIANGLE | PAD_BUTTON_START | PAD_BUTTON_SELECT)

#define TURNS (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT | PAD_BUTTON_L1 | PAD_BUTTON_R1)

static int page; /* the window's (PORT_VERSUS_PAGE_*); 0: it is closed */

/* what `damage` (by kind) takes off fighter `to`: fighter_apply_attack_hit's sum */
static int against(const u16 *damage, int to) {
    const u16 *resist = shared_buffer.fighter[to].data.resistances;
    int total = 0, i;

    for (i = 0; i < 9; i++) {
        if (damage[i] != 0) {
            total += resist[i] == 0 ? damage[i] * 100000 / (1000 - damage[i]) :
                                      damage[i] * 50000 / (resist[i] * (1000 - damage[i]));
        }
    }
    return total;
}

/* one of the three attacks, all of its hits */
static int blow(const VsHitRecord *h, int from) {
    int still = h->hit_count == 3 && h->hits[0].frame == 0 && h->hits[1].frame == 0 && h->hits[2].frame == 0;
    int n = still ? 1 : h->hit_count, total = 0, i; /* (fighter_update: three without a frame are one, whenever it touches) */

    for (i = 0; i < n && i < 3; i++) {
        u16 damage[10] = { 0 };

        damage[0] = h->hits[i].hit.damage[0];
        damage[1] = h->hits[i].hit.damage[1];
        damage[2] = h->hits[i].hit.damage[2];
        damage[3 + h->hits[i].hit.kind] = h->hits[i].hit.amount;
        total += vs_rules_estimate(from, against(damage, 1 - from));
    }
    return total;
}

static void moves_of(PortVersusMoves *m, int creature, const VsFighterData *d, int fighter) {
    int i;

    m->creature = creature;
    m->gauge = d->max_gauge;
    for (i = 0; i < PORT_VERSUS_MOVES; i++) {
        int special = i >= 3, taken = 0, full;

        /* (a follow-up needs the attack it follows) */
        m->has[i] = d->anims[FIGHTER_ANIM_COMBO + i].anim != NO_ANIM && (i % 3 == 0 || m->has[i - i % 3]);
        m->cost[i] = special ? d->attacks[i - 3].gauge_cost : 0;
        m->damage[i] = -1;
        if (fighter < 0 || !m->has[i]) {
            continue;
        }
        taken = special ? vs_rules_estimate(fighter, against(d->attacks[i - 3].damage, 1 - fighter)) :
                          blow(&d->combo_hits[i], fighter);
        taken = vs_rules_estimate_cap(fighter, taken);
        full = shared_buffer.fighter[1 - fighter].data.max_hp;
        m->damage[i] = full <= 0 ? 0 : taken >= full ? 100 : (taken * 100 + full / 2) / full;
        m->damage[i] += m->damage[i] == 0 && taken > 0; /* (0 is an opponent it does nothing to) */
    }
}

static void swallow(void) {
    int n;

    for (n = 0; n < 2; n++) {
        vs_pad_state.pads[n].pressed = 0;
        vs_pad_state.pads[n].pressed_repeat = 0;
        vs_pad_state.pads[n].held = 0;
    }
}

void vs_moves_close(void) {
    page = 0;
    port_versus_screen(PORT_VERSUS_SCREEN_NONE, 0, NULL, 0);
}

int vs_moves_frame(int screen, int width, int creature) {
    int pressed = vs_pad_state.pads[0].pressed | vs_pad_state.pads[1].pressed;
    int opens = screen == PORT_VERSUS_SCREEN_SETUP || screen == PORT_VERSUS_SCREEN_PAUSE ? PAD_BUTTON_TRIANGLE :
                screen == PORT_VERSUS_SCREEN_CREATURES || screen == PORT_VERSUS_SCREEN_ENTRY ? PAD_BUTTON_SELECT : 0;
    PortVersusMoves moves[2];
    int count = 0, was = page, only_controls = screen == PORT_VERSUS_SCREEN_SETUP;

    if (page) {
        PortVersusMouse mouse;
        int has_mouse = port_versus_menu(width, &mouse);

        if ((has_mouse && (mouse.released || mouse.right)) || (pressed & CLOSES)) {
            page = 0;
        } else if (!only_controls && ((has_mouse && mouse.wheel != 0) || (pressed & TURNS))) {
            page = PORT_VERSUS_PAGE_CONTROLS + PORT_VERSUS_PAGE_MOVES - page;
        }
    } else if (pressed & opens) {
        /* (SELECT asks for a creature's moves, TRIANGLE for the controls) */
        page = opens == PAD_BUTTON_SELECT ? PORT_VERSUS_PAGE_MOVES : PORT_VERSUS_PAGE_CONTROLS;
    }
    if (page != was) {
        play_cursor_sound();
    }
    if (page && screen == PORT_VERSUS_SCREEN_PAUSE) {
        for (count = 0; count < 2; count++) {
            moves_of(&moves[count], lineups[count].slot[round_index], &shared_buffer.fighter[count].data, count);
        }
    } else if (page && creature >= 0 && creature < 151) {
        moves_of(&moves[count++], creature, &fighter_data[creature], -1);
    }
    port_versus_screen(screen, page, moves, count);
    if (page || was) {
        swallow();
        return 1;
    }
    return 0;
}
