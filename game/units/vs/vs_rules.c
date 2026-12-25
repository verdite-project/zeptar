/*
 * Versus mode's rules, the port's options (docs/VERSUS.md "Rules"): compiled into VS.EXE (its symbols are prefixed
 * prg_vs_), called from the decomp's KF_PORT_HOOK sites (kf/lib/port_hook.h). The settings are the host's
 * (port/platform/versus.c); with the game's own values nothing here changes anything.
 *
 * - The round's time: the clock starts at the setting's seconds. Without a limit it is wound on before it runs out
 *   and shows an infinity sign, its own 8 lying down.
 * - The damage each fighter does, in percent, at least 1 for a hit that does any.
 * - The music of a round longer than the PS1's loops (port/music/versus_music.c).
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/core/data.h>
#include <versus/core/main.h>
#include <versus/core/pad.h>
#include <port/versus.h>

#include "vs_port.h"

#define PHASE_START 0 /* round_phase (src/versus/core/main.c) */
#define PHASE_FIGHT 1
#define SECOND 60 /* vblanks, as the clock counts them */

extern u32 round_timer; /* (main_data.c: a round's end in vblanks, or what is left of it) */

static int seconds = PORT_VERSUS_TIME; /* this round's, from its start on (0: no limit) */
static unsigned int music_began; /* port_xa_sectors_played as the round's music started */

void vs_rules_round_start(void) {
    seconds = port_versus_time();
}

/* at every vblank of a match */
void vs_rules_vblank(int fighting) {
    if (round_phase == PHASE_START) {
        music_began = port_xa_sectors_played(); /* (the last time before the fight starts the drive) */
    }
    port_versus_music(fighting && seconds != PORT_VERSUS_TIME && (seconds == 0 || seconds > PORT_VERSUS_TIME), music_began);
}

void vs_rules_fight_frame(void) {
    if (seconds == 0 && round_phase == PHASE_FIGHT &&
            round_timer - (u32)vs_pad_state.vsync_count < (PORT_VERSUS_TIME / 2) * SECOND) {
        round_timer += (PORT_VERSUS_TIME / 2) * SECOND;
    }
}

void port_hook_vs_round_time(void *timer) {
    if (seconds != 0) {
        *(u32 *)timer = vs_pad_state.vsync_count + (u32)seconds * SECOND;
    }
}

void port_hook_vs_clock_value(int *value) {
    if (seconds != 0) {
        *value = seconds;
    }
}

void port_hook_vs_clock_digit(void *packet, int i, int still) {
    POLY_FT4 *p = packet;

    if (seconds != 0) {
        return;
    }
    if (i != 0) {
        setRGB0(p, 0, 0, 0); /* (added to the picture: nothing) */
        return;
    }
    if (!still) {
        setRGB0(p, 127, 128, 128); /* (no crossfade from second to second) */
    }
    /* the 8 (the digits' second row, its fourth) a quarter turn round, across both digits' place */
    setXY4(p, 134, 14, 186, 14, 134, 50, 186, 50);
    setUV4(p, 96, 63, 96, 31, 128, 63, 128, 31);
}

void port_hook_vs_damage(int id, int *total) {
    int percent = port_versus_damage(id);

    *total = vs_balance_damage(id, *total);
    if (percent != 100 && *total > 0) {
        *total = *total * percent / 100;
        *total += *total == 0;
    }
    vs_balance_count(id, *total);
}

/* (the cap comes before the players' percentage, as above) */
static int scaled(int id, int total) {
    int percent = port_versus_damage(id);

    if (percent != 100 && total > 0) {
        total = total * percent / 100;
        total += total == 0;
    }
    return total;
}

int vs_rules_estimate(int id, int total) {
    return vs_balance_estimate(id, total, 0);
}

int vs_rules_estimate_cap(int id, int total) {
    return scaled(id, vs_balance_estimate(id, total, 1));
}
