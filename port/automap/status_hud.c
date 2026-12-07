/*
 * The status icons, the host's side (port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status
 * icons"): the poll at the vblank, the minimap's place clear of the game's icons and gauges, the status timers'
 * rows, --status-test.
 *
 * The layout rule (in edge coordinates, so the same at every aspect ratio):
 * - the minimap and the status timers by it make one block in the minimap's corner: the minimap at the corner, the
 *   timers above it in a bottom corner and under it in a top one (or in the corner when the minimap is not shown);
 * - the area's name (automap_minimap_area_name) has a band of its own just above the minimap, in every corner (in a
 *   top one the minimap moves down by it), between the minimap and the timers in a bottom one;
 * - the top corners start under the HP and MP gauges (PORT_STATUS_TOP), a bottom corner's timers stop there;
 * - the block moves inward, along its edge, just far enough to clear every icon the game draws now on its side and
 *   at its height (with PORT_STATUS_GAP between): the ailments' and timed effects' icons while the game draws them
 *   (the switch status_display off, or the PS1 look, or the oracle), and the damage numbers;
 * - the shift slides there in about a sixth of a second and comes back only once nothing has needed it for
 *   HOLD_VBLANKS, so a fight's damage numbers or an icon blinking on and off do not make it bounce.
 * Everything is stepped a vblank at a time from the game's state: headless pictures are the same every run.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/automap.h>
#include <port/host.h>
#include <port/status_hud.h>

#include "../render/render.h"
#include "automap_label.h"

PortStatusHud port_status_hud;
PortStatusLayout port_status_layout;
PortStatusRow port_status_rows[PORT_STATUS_MAX];
int port_status_row_count;

#define HOLD_VBLANKS 240   /* 4 seconds: a shift is kept this long after the last thing that needed it */
#define SLIDE 0.25f        /* of the way to the target a vblank (about 10 vblanks to settle) */
#define FADE_IN 0.084f     /* the timers' fade a vblank: in at once (a fifth of a second) ... */
#define FADE_OUT 0.034f    /* ... out over half a second (holyland's stats_timers.cpp) */
#define COLUMN_GAP 4.0f

static struct {
    char names[512];
    unsigned int vblank;
    int done;
} test;

static unsigned int log_every; /* --status-log: the rows every this many vblanks (0: never) */
static float shift_held;
static unsigned int held_until;
static float alpha;

int port_status_display_on(void) {
    return render_settings.status_display && render_settings.mode == RENDER_NATIVE && !render_settings.ps1_look;
}

/* ---- the rows ------------------------------------------------------------------------------------------------ */
static void rows_step(const PortStatusHud *h, int on) {
    int i, n = 0;
    int tick_vblanks = render_settings.tick_rate > 0 ? 60 / render_settings.tick_rate : PORT_TICK_VBLANKS_RETAIL;
    int active = on && h->ready && h->hud && h->count > 0;

    for (i = 0; i < h->count && active; i++) {
        const PortStatusIcon *ic = &h->icons[i];
        PortStatusRow *r = &port_status_rows[n++];
        r->icon = *ic;
        if (ic->frames < 0) {
            r->fraction = 1.0f;
            r->seconds = -1;
            continue;
        }
        /* of the whole time, from game memory (not what this view saw: a load or an area change keeps the bar) */
        r->fraction = ic->full_frames > 0 ? fminf(1.0f, (float)ic->frames / (float)ic->full_frames) : 0.0f;
        r->seconds = (ic->frames * tick_vblanks + 59) / 60;
    }
    if (active) {
        port_status_row_count = n;
        alpha = fminf(1.0f, alpha + FADE_IN);
    } else {
        /* the last one ended: the rows stay, at nothing left, while they fade out */
        for (i = 0; i < port_status_row_count; i++) {
            if (port_status_rows[i].seconds >= 0) {
                port_status_rows[i].seconds = 0;
                port_status_rows[i].fraction = 0.0f;
            }
        }
        alpha = fmaxf(0.0f, alpha - (on && h->ready && h->hud ? FADE_OUT : 0.2f));
        if (alpha <= 0.0f) {
            port_status_row_count = 0;
        }
    }
}

/* ---- the layout ---------------------------------------------------------------------------------------------- */
/* an obstacle on the block's side, in edge coordinates */
static int obstacle(const PortStatusIcon *ic, int right, PortStatusRect *out) {
    if ((int)ic->right != right) {
        return 0;
    }
    out->x0 = right ? (float)(PORT_STATUS_SCREEN_W - ic->x - ic->w) : (float)ic->x;
    out->x1 = right ? (float)(PORT_STATUS_SCREEN_W - ic->x) : (float)(ic->x + ic->w);
    out->y0 = (float)ic->y;
    out->y1 = (float)(ic->y + ic->h);
    return 1;
}

/* how far inward a part of the block (edge distance x0.., rows y0 .. y1) must go to clear `o` */
static float clear_of(const PortStatusRect *o, float x0, float y0, float y1) {
    if (o->y1 + PORT_STATUS_GAP <= y0 || o->y0 - PORT_STATUS_GAP >= y1) {
        return 0.0f;
    }
    return fmaxf(0.0f, o->x1 + PORT_STATUS_GAP - x0);
}

static void layout_step(const PortStatusHud *h, int on) {
    PortStatusLayout *L = &port_status_layout;
    PortAutomapPlayer player;
    PortStatusRect obs[PORT_STATUS_MAX + 5];
    int nobs = 0, i, rows, cols;
    float need = 0.0f, avail_top, avail_bottom;

    port_automap_player(&player);
    L->corner = port_automap.minimap_corner;
    L->right = L->corner == 0 || L->corner == 1;
    L->bottom = L->corner == 1 || L->corner == 3;
    L->minimap = port_automap.enabled && port_automap.minimap && player.in_play && player.has_map &&
                 !port_automap_full_open() && port_automap_plan() != NULL;
    L->side = (float)PORT_STATUS_SCREEN_H * (float)port_automap.minimap_size / 100.0f;
    /* (the band is kept whenever the minimap shows with the name on, also while the name is hidden for the area's
     * title card: the minimap does not move as it comes and goes) */
    L->name = L->minimap && port_automap.minimap_name;
    L->name_h = L->name ? AMAP_LABEL_BAND : 0.0f;
    L->map_y = L->bottom ? PORT_STATUS_SCREEN_H - PORT_STATUS_MARGIN - L->side
                         : PORT_STATUS_TOP + PORT_STATUS_GAP + L->name_h;
    L->name_y = L->map_y - L->name_h;

    /* the timers: as many rows a column as fit between the gauges (or the minimap) and the picture's edge */
    rows = port_status_row_count;
    L->timers = alpha > 0.0f && !port_automap_full_open() ? rows : 0;
    L->timers_alpha = alpha;
    if (L->bottom) {
        avail_top = PORT_STATUS_TOP + PORT_STATUS_GAP;
        avail_bottom = L->minimap ? L->name_y - PORT_STATUS_GAP : PORT_STATUS_SCREEN_H - PORT_STATUS_MARGIN;
    } else {
        avail_top = L->minimap ? L->map_y + L->side + PORT_STATUS_GAP : PORT_STATUS_TOP + PORT_STATUS_GAP;
        avail_bottom = PORT_STATUS_SCREEN_H - PORT_STATUS_MARGIN;
    }
    L->list_rows = (int)floorf((avail_bottom - avail_top - 2.0f * PORT_STATUS_PAD + PORT_STATUS_ROW_GAP) /
                               (PORT_STATUS_ROW + PORT_STATUS_ROW_GAP));
    if (L->list_rows < 1) {
        L->list_rows = 1;
    }
    if (L->timers > 0) {
        int shown = L->timers < L->list_rows ? L->timers : L->list_rows;

        cols = (L->timers + L->list_rows - 1) / L->list_rows;
        L->list_w = (float)cols * PORT_STATUS_ROW_W + (float)(cols - 1) * COLUMN_GAP + 2.0f * PORT_STATUS_PAD;
        if (L->minimap && L->list_w < L->side) {
            L->list_w = L->side; /* as wide as the minimap, lined up with it */
        }
        L->list_h = (float)shown * (PORT_STATUS_ROW + PORT_STATUS_ROW_GAP) - PORT_STATUS_ROW_GAP +
                    2.0f * PORT_STATUS_PAD;
        L->list_y = L->bottom ? avail_bottom - L->list_h : avail_top;
    } else {
        L->list_w = L->list_h = 0.0f;
        L->list_y = L->map_y;
    }

    /* what the game draws on the block's side now */
    if (h->ready && h->hud) {
        if (!on) {
            for (i = 0; i < h->count; i++) {
                if (obstacle(&h->icons[i], L->right, &obs[nobs])) {
                    nobs++;
                }
            }
        }
        for (i = 0; i < 5 && !L->right; i++) {
            if (h->damage_rows & (1u << i)) {
                PortStatusRect d = { 10.0f, 144.0f + 16.0f * (float)i, 42.0f, 160.0f + 16.0f * (float)i };

                obs[nobs++] = d;
            }
        }
    }
    for (i = 0; i < nobs; i++) {
        if (L->minimap) {
            need = fmaxf(need, clear_of(&obs[i], PORT_STATUS_MARGIN, L->name_y, L->map_y + L->side));
        }
        if (L->timers > 0) {
            need = fmaxf(need, clear_of(&obs[i], PORT_STATUS_MARGIN, L->list_y, L->list_y + L->list_h));
        }
    }

    /* held for a while, slid to */
    if (need >= shift_held - 0.01f) {
        shift_held = need;
        held_until = port_vblank_count + HOLD_VBLANKS;
    } else if ((int)(port_vblank_count - held_until) >= 0) {
        shift_held = need;
    }
    L->shift += (shift_held - L->shift) * SLIDE;
    if (fabsf(shift_held - L->shift) < 0.02f) {
        L->shift = shift_held;
    }
    L->map_x = PORT_STATUS_MARGIN + L->shift;
    L->list_x = PORT_STATUS_MARGIN + L->shift;
}

/* ---- the poll ------------------------------------------------------------------------------------------------ */
void port_status_hud_vblank(void) {
    PortStatusHud h;
    int on = port_status_display_on();

    st_status_hud_read(&h);
    if (test.names[0] != 0 && !test.done && h.ready && port_vblank_count >= test.vblank) {
        test.done = 1;
        st_status_hud_poke(test.names);
    }
    port_status_hud = h;
    rows_step(&h, on);
    layout_step(&h, on);
    if (log_every > 0 && port_vblank_count % log_every == 0 && h.ready) {
        int i;

        for (i = 0; i < port_status_row_count && i < h.count; i++) {
            const PortStatusRow *r = &port_status_rows[i];

            if (r->seconds >= 0) {
                fprintf(stderr, "[status] vblank %u: record %d timer %d: %d of %d ticks left, bar %.4f, %d s\n",
                    port_vblank_count, r->icon.record, r->icon.timer, r->icon.frames, r->icon.full_frames,
                    (double)r->fraction, r->seconds);
            }
        }
    }
}

/* ---- --status-test ------------------------------------------------------------------------------------------- */
static void test_add(const char *name) {
    static const char *const groups[][2] = {
        { "ailments", "poison2,paralysis,dark2,slow,curse" },
        { "timed", "t5,t7,t8,t9,t10,t11,t12,durability" },
        { "all", "poison2,paralysis,dark2,slow,curse,t5,t7,t8,t9,t10,t11,t12,durability" },
    };
    size_t i, len = strlen(test.names);

    for (i = 0; i < sizeof groups / sizeof groups[0]; i++) {
        if (strcmp(name, groups[i][0]) == 0) {
            name = groups[i][1];
            break;
        }
    }
    snprintf(test.names + len, sizeof test.names - len, "%s%s", len > 0 ? "," : "", name);
}

int port_status_hud_parse_option(int argc, char **argv, int *i) {
    char buf[512], *item, *colon, *end;

    if (strcmp(argv[*i], "--status-log") == 0 && *i + 1 < argc) {
        log_every = (unsigned int)strtoul(argv[++*i], NULL, 10);
        return 1;
    }
    if (strcmp(argv[*i], "--status-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    snprintf(buf, sizeof buf, "%s", argv[++*i]);
    item = buf;
    colon = strchr(buf, ':');
    if (colon != NULL) {
        test.vblank = (unsigned int)strtoul(buf, &end, 10);
        if (end != colon) {
            fprintf(stderr, "--status-test %s: [VBLANK:]NAME[,NAME...]\n", argv[*i]);
            exit(1);
        }
        item = colon + 1;
    }
    for (item = strtok(item, ","); item != NULL; item = strtok(NULL, ",")) {
        test_add(item);
    }
    return 1;
}
