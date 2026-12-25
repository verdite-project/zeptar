/*
 * The status icons' game side (port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status icons"):
 * the HUD records the game draws its status icons with, and the timers behind them, for the host's poll at the
 * vblank, on the host's stack.
 *
 * Read only, but for --status-test (tests and pictures only), which writes the statuses into viewer the way the
 * game's own code does (player_damage.c, item_use.c: the peak set, the level 0).
 *
 * The icons drawn are the records hud_update turned on (flags bit 0) while world_render_frame draws the HUD:
 * game_settings.show_status set and not in a shop (area < AREA_SHOP_BUY). Records 5, 6, 8 and 10 (a second and
 * third poison icon and a second paralysis and darkness icon, to the left of the first) are never turned on.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/area/area.h>
#include <game/area/area_ids.h>
#include <game/core/data.h>
#include <game/player/player_ids.h>
#include <game/ui/hud.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/status_hud.h>

extern int port_program_current;            /* game/st_overlay.c */
extern unsigned int port_frame_hook_vblank; /* game/st_overlay.c */

#define FRAME_VBLANKS 6 /* a main-loop frame (3 vblanks at 20 Hz) ran this recently (as game/st_automap.c) */
#define HUD_SPRITE_SIZE 0xff

/* the status icons' records and the viewer.timers index behind each (hud_update) */
static const struct {
    unsigned char record;
    signed char timer;
    unsigned char ailment, right;
} icon_records[PORT_STATUS_MAX] = {
    { 4, 0, 1, 1 },   /* poison */
    { 7, 1, 1, 1 },   /* paralysis */
    { 9, 2, 1, 1 },   /* darkness */
    { 11, 3, 1, 1 },  /* slow */
    { 12, 4, 1, 1 },  /* curse */
    { 37, 5, 0, 0 },  /* the left column: timers 5, 12, 7, 8 */
    { 38, 12, 0, 0 },
    { 39, 7, 0, 0 },
    { 40, 8, 0, 0 },
    { 41, 9, 0, 1 },  /* the right column: timers 9, 10, 11 */
    { 42, 10, 0, 1 },
    { 43, 11, 0, 1 },
    { 44, -1, 0, 1 }, /* the durability warning */
};

/* ticks until timer i is over: player_step_status_timer climbs the level to the peak, clears the peak, and falls
 * back to 0, a step a tick */
static int timer_frames(int i) {
    int level = viewer.timers.halves[i][0], peak = viewer.timers.halves[i][1];

    if (viewer.timers.words[i] == 0) {
        return -1;
    }
    if (peak != 0) {
        return level <= peak ? 2 * peak - level : level;
    }
    return level > 0 ? level : -1;
}

/* the peak timer i starts with (item_use.c, player_damage.c: the level 0, the peak this; a hit again or a refresh
 * sets the level 20 and the same peak), so a timer lasts 2 * peak ticks: the constants, but for the torch (268: 3000,
 * flag 0x10000; 269: 18000, flag 0x20000) and the ailments 0-3, which player_damage.c's `limits:` clamps by the
 * player's status recovery and status time scale (the same arithmetic) */
static int timer_start_peak(int i) {
    static const short peaks[13] = { 600, 75, 600, 300, 6000, 3000, 300, 3000, 600, 300, 6000, 3000, 6000 };
    int peak = peaks[i];

    if (i == 5 && (viewer.status_flags & 0x20000)) {
        peak = 18000;
    }
    if (i <= 3) {
        int base = (112 - viewer.status_recovery) * 50 / 59 + 50;
        int limit = base * peak / 100;

        limit = limit * viewer.status_time_scale / 100;
        if (limit < peak) {
            peak = limit;
        }
    }
    return peak;
}

/* the ticks timer i lasts in all: twice its peak, from game memory alone (it survives a state load, a quick load
 * and an area change): the peak itself while it is set (the first half; exact, a refresh too), after it clears the
 * peak it started with (timer_start_peak); at least what is left */
static int timer_full_frames(int i, int frames) {
    int peak = viewer.timers.halves[i][1];
    int full = 2 * (peak != 0 ? peak : timer_start_peak(i));

    return full < frames ? frames : full;
}

void st_status_hud_read(PortStatusHud *out) {
    int i, n = 0;

    memset(out, 0, sizeof *out);
    if (port_program_current != 3 || port_frame_hook_vblank == 0 ||
            port_vblank_count - port_frame_hook_vblank > FRAME_VBLANKS + port_slow_tick_vblanks()) {
        return;
    }
    out->ready = 1;
    out->hud = game_settings.show_status != 0 && area_state.area < AREA_SHOP_BUY;
    out->quick_item = st_quick_items_strip(); /* (the PS1's own selection open, or the port's strip) */
    if (!out->hud) {
        return;
    }
    for (i = 0; i < 5; i++) {
        if (viewer.damage_number_timers[i] != 0) {
            out->damage_rows |= (unsigned char)(1u << i);
        }
    }
    for (i = 0; i < PORT_STATUS_MAX; i++) {
        const StHudSprite *r = &hud_sprites[icon_records[i].record];
        PortStatusIcon *o;

        if (!(r->flags & 1) || r->flags == 0xff) {
            continue;
        }
        o = &out->icons[n++];
        o->record = icon_records[i].record;
        o->flags = r->flags;
        o->right = icon_records[i].right;
        o->ailment = icon_records[i].ailment;
        o->x = r->r.x;
        o->y = r->r.y;
        o->w = (u16)r->r.w == HUD_SPRITE_SIZE ? r->uw : r->r.w;
        o->h = (u16)r->r.h == HUD_SPRITE_SIZE ? r->vh : r->r.h;
        o->u = r->u;
        o->v = r->v;
        o->clut = r->clut;
        o->tpage = r->tpage;
        o->timer = icon_records[i].timer;
        o->frames = o->timer >= 0 ? timer_frames(o->timer) : -1;
        if (o->frames < 0) {
            o->timer = -1;
        }
        o->full_frames = o->frames >= 0 ? timer_full_frames(o->timer, o->frames) : -1;
    }
    out->count = n;
}

/* ---- --status-test ------------------------------------------------------------------------------------------ */
/* a status as the game puts it on: its flag bits and its timer (its peak the game's: timer_start_peak) */
static const struct {
    const char *name;
    u32 flags;
    signed char timer;
} test_statuses[] = {
    { "poison", STATUS_POISON_1, 0 },
    { "poison2", STATUS_POISON_2, 0 },
    { "poison3", STATUS_POISON_3, 0 },
    { "paralysis", STATUS_PARALYZE_1, 1 },
    { "paralysis2", STATUS_PARALYZE_1 | STATUS_PARALYZE_2, 1 },
    { "dark", 0x20, 2 },
    { "dark2", STATUS_DARK, 2 },
    { "slow", STATUS_SLOW, 3 },
    { "curse", STATUS_CURSED, 4 },
    /* the timed effects (src/game/item/item_use.c) */
    { "t5", 0x10000, 5 },
    { "t5long", 0x20000, 5 }, /* (the long torch, item 269) */
    { "t7", STATUS_FIRE_WARD, 7 },
    { "t8", STATUS_POISON_WARD, 8 },
    { "t9", STATUS_ATTACK_BOOST, 9 },
    { "t10", 0x400000, 10 },
    { "t11", STATUS_ACID_WARD, 11 },
    { "t12", 0x800, 12 },
    { "durability", STATUS_DURABILITY_WARNING, -1 },
};

static void poke_one(const char *name, int length) {
    unsigned int i;

    for (i = 0; i < sizeof test_statuses / sizeof test_statuses[0]; i++) {
        const char *n = test_statuses[i].name;
        int k = 0;

        while (k < length && n[k] == name[k]) {
            k++;
        }
        if (k == length && n[k] == 0) {
            viewer.status_flags |= test_statuses[i].flags;
            if (test_statuses[i].timer >= 0) {
                viewer.timers.halves[(int)test_statuses[i].timer][0] = 0;
                viewer.timers.halves[(int)test_statuses[i].timer][1] =
                    (short)timer_start_peak(test_statuses[i].timer);
            }
            port_log("[status] test: %s on\n", n);
            return;
        }
    }
    port_log("[status] test: no status named %.*s\n", length, name);
}

void st_status_hud_poke(const char *names) {
    const char *at = names;

    while (*at != 0) {
        const char *end = at;

        while (*end != 0 && *end != ',') {
            end++;
        }
        poke_one(at, (int)(end - at));
        at = *end == ',' ? end + 1 : end;
    }
    viewer.hud_redraw = 2;
}
