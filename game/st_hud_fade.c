/*
 * What keeps the HUD in view, or brings it back (port/include/port/hud_fade.h), read from the game at each vblank.
 * Read only.
 *
 * The gauges after a swing or a spell: both the weapon's and the magic's fill to 5120 again; the HUD stays until they
 * stop climbing. Running (game/st_run.c) drains both and they climb back too, which does not bring the HUD: only a
 * swing or a spell does. A swing, a guard or a drawn bow is a hand's action timer running; a spell sets the magic
 * gauge to 0 with a wait of 30 ticks (player_hands.c), a run with a wait of 1.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/player/player.h>
#include <game/player/player_ids.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/hud_fade.h>

extern int port_program_current;            /* game/st_overlay.c */
extern unsigned int port_frame_hook_vblank; /* game/st_overlay.c */

#define GAP_VBLANKS 30    /* no main-loop frame for half a second: a menu, a load; then play starts again */
#define SPENT_VBLANKS 120 /* after a swing or a spell, at least this long: the gauges wait before they climb */
#define CLIMB_VBLANKS 30  /* a gauge that has not climbed for this long is done (the game's speed at its slowest) */
#define AILMENTS (STATUS_POISON | STATUS_PARALYZE | STATUS_DARK | STATUS_SLOW | STATUS_CURSED)

static struct {
    int ready;
    int hp, mp, weapon, magic, magic_delay;
    unsigned int timed;        /* the timed effects running, a bit each */
    int spent;                 /* a swing or a spell was made, and its gauge may still be filling */
    unsigned int spent_vblank, climb_vblank;
} was;

static int moved(int a, int b) {
    return a - b > 1 || b - a > 1; /* (not the single points of slow healing, or the HUD would never fade) */
}

static unsigned int timed_effects(void) {
    static const unsigned char timers[] = { 5, 7, 8, 9, 10, 11, 12 };
    unsigned int i, bits = 0;

    for (i = 0; i < sizeof timers; i++) {
        bits |= viewer.timers.words[timers[i]] != 0 ? 1u << i : 0u;
    }
    return bits | ((viewer.status_flags & STATUS_DURABILITY_WARNING) != 0 ? 1u << 31 : 0u);
}

static int number_shown(void) {
    int i;

    for (i = 0; i < 5; i++) {
        if (viewer.damage_number_timers[i] != 0) {
            return 1;
        }
    }
    return 0;
}

int st_hud_fade_woken(void) {
    unsigned int now = port_vblank_count, timed;
    int swing, spell, wake;

    if (port_program_current != 3 || port_frame_hook_vblank == 0 || now - port_frame_hook_vblank > GAP_VBLANKS) {
        was.ready = 0;
        return 1;
    }
    timed = timed_effects();
    swing = viewer.action_timers.halves[0] != -1 || viewer.action_timers.halves[1] != -1;
    spell = viewer.magic_gauge == 0 && viewer.magic_gauge_delay > 1 && viewer.magic_gauge_delay > was.magic_delay;
    if (swing || spell) {
        was.spent = 1;
        was.spent_vblank = now;
    }
    if (viewer.weapon_gauge > was.weapon || viewer.magic_gauge > was.magic) {
        was.climb_vblank = now;
    }
    if (was.spent && now - was.spent_vblank > SPENT_VBLANKS && now - was.climb_vblank > CLIMB_VBLANKS) {
        was.spent = 0;
    }
    wake = !was.ready || was.spent || moved(viewer.hp, was.hp) || moved(viewer.mp, was.mp) || timed != was.timed ||
           number_shown() || st_quick_items_strip() || viewer.hp * 4 <= viewer.max_hp ||
           (viewer.status_flags & AILMENTS) != 0;
    was.ready = 1;
    was.hp = viewer.hp;
    was.mp = viewer.mp;
    was.weapon = viewer.weapon_gauge;
    was.magic = viewer.magic_gauge;
    was.magic_delay = viewer.magic_gauge_delay;
    was.timed = timed;
    return wake;
}
