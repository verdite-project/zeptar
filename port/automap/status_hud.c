/*
 * The status icons, the host's side (port/include/port/status_hud.h, docs/AUTOMAP.md "The minimap and the status
 * icons"): the poll at the vblank, what is left of each timer (for port/render/render_status_row.c), the minimap's
 * place clear of the game's icons and gauges, --status-test.
 *
 * The layout rule (in edge coordinates, so the same at every aspect ratio):
 * - the minimap sits in its corner; the area's name (automap_minimap_area_name) is drawn over it, inside its frame: it
 *   takes no room;
 * - the top corners start under the HP and MP gauges (PORT_STATUS_TOP); the top left one under the status row too,
 *   while it shows;
 * - it moves inward, along its edge, just far enough to clear every icon the game draws now on its side and at its
 *   height (with PORT_STATUS_GAP between): the ailments' and timed effects' icons at the screen's edges (the switch
 *   status_display off, or the PS1 look, or the oracle), and the damage numbers;
 * - both moves slide there in about a sixth of a second and come back only once nothing has needed them for
 *   HOLD_VBLANKS, so a fight's damage numbers or an effect ending and starting again do not make it bounce.
 * Everything is stepped a vblank at a time from the game's state: headless pictures are the same every run.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/automap.h>
#include <port/host.h>
#include <port/status_hud.h>
#include <port/status_row.h>

#include "../render/render.h"

PortStatusHud port_status_hud;
PortStatusLayout port_status_layout;
float port_status_left[PORT_STATUS_RECORDS];

#define HOLD_VBLANKS 240   /* 4 seconds: a move is kept this long after the last thing that needed it */
#define SLIDE 0.25f        /* of the way to the target a vblank (about 10 vblanks to settle) */

static struct {
    char names[512];
    unsigned int vblank;
    int done;
} test;

static unsigned int log_every; /* --status-log: the rows every this many vblanks (0: never) */

/* a move out of the way: slid to at once, held for a while, slid back */
typedef struct {
    float held;
    unsigned int until;
} Dodge;

static Dodge inward, down;

int port_status_display_on(void) {
    return render_settings.status_display && render_settings.mode == RENDER_NATIVE && !render_settings.ps1_look;
}

/* ---- the timers ---------------------------------------------------------------------------------------------- */
/* the share of its time left, -1 with no timer */
static float icon_left(const PortStatusIcon *ic) {
    if (ic->frames < 0) {
        return -1.0f;
    }
    return ic->full_frames > 0 ? fminf(1.0f, (float)ic->frames / (float)ic->full_frames) : 0.0f;
}

static void timers_step(const PortStatusHud *h) {
    int i;

    for (i = 0; i < PORT_STATUS_RECORDS; i++) {
        port_status_left[i] = -1.0f;
    }
    for (i = 0; i < h->count; i++) {
        port_status_left[h->icons[i].record] = icon_left(&h->icons[i]);
    }
}

/* ---- the layout ---------------------------------------------------------------------------------------------- */
/* an obstacle on the minimap's side, in edge coordinates */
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

/* how far inward the minimap (edge distance x0.., rows y0 .. y1) must go to clear `o` */
static float clear_of(const PortStatusRect *o, float x0, float y0, float y1) {
    if (o->y1 + PORT_STATUS_GAP <= y0 || o->y0 - PORT_STATUS_GAP >= y1) {
        return 0.0f;
    }
    return fmaxf(0.0f, o->x1 + PORT_STATUS_GAP - x0);
}

/* `at` a vblank on, on its way to `need` or to what is still held */
static float dodge_step(Dodge *d, float at, float need) {
    if (need >= d->held - 0.01f) {
        d->held = need;
        d->until = port_vblank_count + HOLD_VBLANKS;
    } else if ((int)(port_vblank_count - d->until) >= 0) {
        d->held = need;
    }
    at += (d->held - at) * SLIDE;
    return fabsf(d->held - at) < 0.02f ? d->held : at;
}

/* how far down the minimap goes for the status row */
static float row_drop(const PortStatusHud *h, const PortStatusLayout *L, int on) {
    if (!on || L->right || L->bottom || h->count == 0) {
        return 0.0f;
    }
    return (float)port_status_row_bottom(h->count) - PORT_STATUS_TOP;
}

static void layout_step(const PortStatusHud *h, int on) {
    PortStatusLayout *L = &port_status_layout;
    PortAutomapPlayer player;
    PortStatusRect obs[PORT_STATUS_MAX + 5];
    int nobs = 0, i;
    float need = 0.0f;

    port_automap_player(&player);
    L->corner = port_automap.minimap_corner;
    L->right = L->corner == 0 || L->corner == 1;
    L->bottom = L->corner == 1 || L->corner == 3;
    L->minimap = port_automap.enabled && port_automap.minimap && player.in_play && player.has_map &&
                 !port_automap_full_open() && port_automap_plan() != NULL;
    L->side = (float)PORT_STATUS_SCREEN_H * (float)port_automap.minimap_size / 100.0f;
    L->name = L->minimap && port_automap.minimap_name;
    L->drop = dodge_step(&down, L->drop, row_drop(h, L, on));
    L->map_y = L->bottom ? PORT_STATUS_SCREEN_H - PORT_STATUS_MARGIN - L->side
                         : PORT_STATUS_TOP + PORT_STATUS_GAP + L->drop;

    /* what the game draws on the minimap's side now */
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
            need = fmaxf(need, clear_of(&obs[i], PORT_STATUS_MARGIN, L->map_y, L->map_y + L->side));
        }
    }

    L->shift = dodge_step(&inward, L->shift, need);
    L->map_x = PORT_STATUS_MARGIN + L->shift;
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
    timers_step(&h);
    layout_step(&h, on);
    if (log_every > 0 && port_vblank_count % log_every == 0 && h.ready) {
        int i;

        for (i = 0; i < h.count; i++) {
            const PortStatusIcon *ic = &h.icons[i];

            if (ic->frames >= 0) {
                fprintf(stderr, "[status] vblank %u: record %d timer %d: %d of %d ticks left, share %.4f, %d s\n",
                    port_vblank_count, ic->record, ic->timer, ic->frames, ic->full_frames, (double)icon_left(ic),
                    port_status_seconds(ic->frames, render_settings.game_speed));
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
