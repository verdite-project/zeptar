/*
 * The game's status icons and the port's status row (docs/AUTOMAP.md "The minimap and the status icons").
 *
 * Retail draws its status icons from fixed records of hud_sprites (decomp src/game/core/main.c; hud_update and
 * world_render_frame, src/game/ui/hud.c and src/game/world/world_frame.c), on a 320 x 240 screen:
 * - the ailments, a column on the right: poison (record 4, x 291, y 144), paralysis (7, y 160), darkness (9, y 176),
 *   slow (11, y 192), curse (12, y 208), 16 x 16 each. Each has its own row: they never stack or move up. Poison's
 *   and the others' second level tint the icon (flags 4: yellow, 8: red);
 * - the timed effects of items, 24 x 24: a column on the left (records 37-40, x 13, y 40, 64, 88, 112: timers 5,
 *   12, 7, 8) and one on the right (41-43, x 283, y 40, 64, 88: timers 9, 10, 11), with the durability warning
 *   under them (44, x 283, y 112, no timer). Each has its own place too;
 * - the damage numbers (records 32-35, x 10 .. 42, y 144 + 16 * slot, slots 0-4) and the HP and MP gauges and
 *   numbers along the top (records 0-3, 13-24, y 16 .. 42).
 * The port's widescreen keeps each at its distance from its edge of the picture (render_2d.c hud_anchor). So in
 * "edge" coordinates (logical pixels of the 240-high screen, measured inward from the picture's left or right
 * edge) the HUD is the same at every aspect ratio, and so is the minimap's place.
 *
 * Parts:
 * - game/st_status_hud.c (game side, read only but for the test option): copies the records, the timers and the
 *   HUD's switches into a PortStatusHud at the vblank;
 * - port/automap/status_hud.c (host): the poll, the minimap's shift out of the icons' way (stepped a vblank at a
 *   time, so headless pictures are the same every run), what is left of each timer, --status-test;
 * - port/render/render_status_row.c: the status row (the switch status_display): the game's own icons drawn under the
 *   HP gauge, side by side, the part of each one's time that has passed dark;
 * - port/ui/status_view.cpp: the layout for the minimap (port/ui/automap_view.cpp).
 *
 * Safe to include from game-side code.
 */
#ifndef PORT_STATUS_HUD_H
#define PORT_STATUS_HUD_H

#include "port/host.h" /* port_tick_rate */

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_STATUS_MAX 13 /* the 5 ailments, the 7 timed effects and the durability warning */
#define PORT_STATUS_RECORDS 46 /* hud_sprites */
#define PORT_STATUS_SCREEN_W 320
#define PORT_STATUS_SCREEN_H 240

/* one status icon the game draws now: its hud_sprites record as it stands */
typedef struct {
    unsigned char record; /* hud_sprites index: 4, 7, 9, 11, 12 (ailments), 37 .. 44 (timed, durability) */
    unsigned char flags;  /* the record's flags (bit 0 drawn; 4 yellow, 8 red tint) */
    unsigned char right;  /* anchored to the right edge (render_2d.c hud_anchor) */
    unsigned char ailment; /* one of the 5 ailments (else a timed effect or the durability warning) */
    short x, y, w, h;     /* its screen rectangle (320 x 240) */
    unsigned char u, v;   /* its texture */
    unsigned short clut, tpage;
    int timer;            /* viewer.timers index running it, -1 none (the durability warning; an ailment whose
                             timer is 0: kept by something else) */
    int frames;           /* game ticks until that timer ends (player_step_status_timer: 2 * peak - level while
                             the peak is set, then the level); -1 no timer */
    int full_frames;      /* the ticks that timer lasts in all, from game memory (2 * its peak; the peak it starts
                             with once the peak cleared, game/st_status_hud.c timer_full_frames); -1 no timer */
} PortStatusIcon;

typedef struct {
    int ready;          /* a main-loop frame of ST.EXE ran in the last vblanks (game/st_automap.c's test) */
    int hud;            /* the game draws its HUD this frame: game_settings.show_status, not in a shop
                           (world_render_frame) */
    int quick_item;     /* viewer.state is VIEWER_STATE_QUICK_ITEM: the quick item row (records 26-30, y 192 .. 216,
                           centred) shows */
    unsigned char damage_rows; /* bit i: damage number slot i shows (x 10 .. 42, y 144 + 16 * i, 16 high) */
    int count;
    PortStatusIcon icons[PORT_STATUS_MAX]; /* those drawn, in record order */
} PortStatusHud;

/* (game side) the HUD as the game holds it now; ready 0 when not in play */
void st_status_hud_read(PortStatusHud *out);
/* (game side, tests) --status-test: puts the named statuses on now (game memory written; never in play) */
void st_status_hud_poke(const char *names);

/* ---- The host (port/automap/status_hud.c) -------------------------------------------------------------- */
/* a rectangle in edge coordinates: x from the edge inward (side: 1 right, 0 left), y down from the top */
typedef struct {
    float x0, y0, x1, y1;
} PortStatusRect;

/* the minimap in its corner, in edge coordinates of its side */
typedef struct {
    int corner;           /* automap_minimap_corner: 0 top right, 1 bottom right, 2 top left, 3 bottom left */
    int right, bottom;
    int minimap;          /* the minimap is drawn */
    float side;           /* the minimap's side (logical pixels) */
    float map_x, map_y;   /* its top-left corner's edge distance and y (the edge distance of its outer side) */
    float shift;          /* how far it moved inward out of the icons' way (in map_x already) */
    float drop;           /* how far it moved down out of the status row's way (top left only; in map_y already) */
    int name;             /* the area's name is drawn over the minimap */
} PortStatusLayout;

/* layout sizes (logical pixels) */
#define PORT_STATUS_MARGIN 6.0f      /* the minimap's distance from the picture's edges (2.5% of 240) */
#define PORT_STATUS_GAP 4.0f         /* kept between the minimap and an icon or the gauges */
#define PORT_STATUS_TOP 42.0f        /* the gauges' frames' bottom (records 23, 24: y 32, 10 high) */

/* a timer's game ticks as seconds, rounded up, at a game speed in percent (100: 15 ticks a second) */
static inline int port_status_seconds(int ticks, int speed) {
    int rate = port_tick_rate(speed); /* in 20 seconds */

    return (ticks * 20 + rate - 1) / rate;
}

extern PortStatusHud port_status_hud;     /* the last poll's */
extern PortStatusLayout port_status_layout; /* the minimap's place, stepped a vblank at a time */
/* by hud_sprites record: the share of its timer left, 0 .. 1 (of the whole time from game memory, so a load or an area
 * change keeps it); -1 for a record with no timer or not drawn */
extern float port_status_left[PORT_STATUS_RECORDS];

/* the vblank poll (port/platform/savestate.c host_vblank), after the automap's */
void port_status_hud_vblank(void);
/* the status row in place of the game's places for its icons now: the switch on (status_display), the native renderer
 * in its modern look */
int port_status_display_on(void);
/* --status-test [VBLANK:]NAME[,NAME...] (port/platform/main.c): 1 taken */
int port_status_hud_parse_option(int argc, char **argv, int *i);

#ifdef __cplusplus
}
#endif

#endif
