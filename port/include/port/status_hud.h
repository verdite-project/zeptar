/*
 * The game's status icons and the port's status timers (docs/AUTOMAP.md "The minimap and the status icons").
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
 *   time, so headless pictures are the same every run), the timers' bars, --status-test;
 * - port/ui/status_view.cpp: the status timers' drawing (the switch status_display) and the layout for the
 *   minimap (port/ui/automap_view.cpp).
 *
 * Safe to include from game-side code.
 */
#ifndef PORT_STATUS_HUD_H
#define PORT_STATUS_HUD_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_STATUS_MAX 13 /* the 5 ailments, the 7 timed effects and the durability warning */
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

/* the minimap's block (the minimap, the status timers by it) in its corner, in edge coordinates of its side */
typedef struct {
    int corner;           /* automap_minimap_corner: 0 top right, 1 bottom right, 2 top left, 3 bottom left */
    int right, bottom;
    int minimap;          /* the minimap is drawn */
    float side;           /* the minimap's side (logical pixels) */
    float map_x, map_y;   /* its top-left corner's edge distance and y (the edge distance of its outer side) */
    float shift;          /* how far it and the timers moved inward out of the icons' way (in map_x already) */
    int name;             /* the area's name has its band above the minimap (automap_minimap_area_name) */
    float name_y, name_h; /* that band: its top and height (AMAP_LABEL_BAND), across the minimap's width */
    int timers;           /* the status timers' rows shown (0: none) */
    float timers_alpha;   /* their fade, 0 .. 1 */
    float list_x, list_y, list_w, list_h; /* the timers' box (edge distance of its outer side, y, size) */
    int list_rows;        /* rows a column */
} PortStatusLayout;

/* one row of the status timers */
typedef struct {
    PortStatusIcon icon;
    float fraction;       /* of the ticks its timer lasts in all (full_frames), left; 0 .. 1 */
    int seconds;          /* left, rounded up, at the tick rate; -1 no timer */
} PortStatusRow;

/* layout sizes (logical pixels) */
#define PORT_STATUS_MARGIN 6.0f      /* the minimap's distance from the picture's edges (2.5% of 240) */
#define PORT_STATUS_GAP 4.0f         /* kept between the minimap (or the timers) and an icon or the gauges */
#define PORT_STATUS_TOP 42.0f        /* the gauges' frames' bottom (records 23, 24: y 32, 10 high) */
#define PORT_STATUS_SCALE 0.75f      /* the timers' rows at three quarters of the HUD's size (a 12-high icon) */
#define PORT_STATUS_ROW (18.0f * PORT_STATUS_SCALE)     /* a row: a 16-high icon and digits, a 2-high bar under */
#define PORT_STATUS_ROW_GAP (3.0f * PORT_STATUS_SCALE)
#define PORT_STATUS_ROW_W (54.0f * PORT_STATUS_SCALE)   /* icon 16, gap 4, then 4 digits of 8 over the bar, 2 */
#define PORT_STATUS_PAD 5.0f         /* the timers' box, inside its frame */

extern PortStatusHud port_status_hud;     /* the last poll's */
extern PortStatusLayout port_status_layout; /* the minimap's and the timers' place, stepped a vblank at a time */
extern PortStatusRow port_status_rows[PORT_STATUS_MAX];
extern int port_status_row_count;          /* rows shown (while fading out: the last ones, at 0 left) */

/* the vblank poll (port/platform/savestate.c host_vblank), after the automap's */
void port_status_hud_vblank(void);
/* the status timers in place of the game's icons now: the switch on (status_display), the native renderer in
 * its modern look (render_2d.c leaves the icons out then) */
int port_status_display_on(void);
/* --status-test [VBLANK:]NAME[,NAME...] (port/platform/main.c): 1 taken */
int port_status_hud_parse_option(int argc, char **argv, int *i);

#ifdef __cplusplus
}
#endif

#endif
