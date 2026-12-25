/*
 * The cinematic camera (docs/F1_MENU.md "Cinematic Camera", docs/CONTROLS.md): a cheat for filming, off at every
 * start and never saved. While it is on, its key (PORT_ACT_CINEMATIC) starts and ends a flight: the picture is drawn
 * from a camera that flies through walls while the player stays where they are, unhurt.
 *
 * The host side (port/platform/cinematic.c) holds the flight: the camera in doubles, stepped once a tick, eased, and
 * the motion between the ticks (PortCinematicMotion), which the renderer draws at any rate (render_interp_flight).
 * A mod's film (docs/MODS.md) is a flight too, that its shots move and not the keys, and that needs no cheat.
 *
 * The game side (game/st_cinematic.c) puts the camera into the game's viewer for the drawing alone, takes it out
 * before the vblank ends, and keeps harm off the player. Safe to include from game code.
 */
#ifndef PORT_CINEMATIC_H
#define PORT_CINEMATIC_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_CINEMATIC_SPEED_MIN 100
#define PORT_CINEMATIC_SPEED_MAX 6000
#define PORT_CINEMATIC_FAST 4 /* the Fly Fast key: times the speed */

/* ---- the cheat (the F1 menu's Cheats section) ---- */
int port_cinematic_enabled(void);
void port_cinematic_set_enabled(int on); /* off ends a flight at the next tick */
int port_cinematic_speed(void);          /* world units a second (4096 a map cell) */
void port_cinematic_set_speed(int units_per_s);
int port_cinematic_move_smoothing(void); /* hundredths of a second, 5..200 */
void port_cinematic_set_move_smoothing(int hundredths);
int port_cinematic_look_smoothing(void);
void port_cinematic_set_look_smoothing(int hundredths);

/* how much a hand holding the camera sways it, percent (0: a machine's) */
int port_cinematic_sway(void);
void port_cinematic_set_sway(int percent);

/* ---- the flight ---- */
int port_cinematic_flying(void);
/* the key: starts a flight at the next tick in play, or ends the one under way; nothing with the cheat off */
void port_cinematic_toggle(void);
/* a save state or quick save was loaded: the camera is the player's again */
void port_cinematic_reset(const char *why);

/* the Zoom In and Zoom Out keys: that many steps closer (+) or wider (-); each flight starts at 1 */
#define PORT_CINEMATIC_ZOOM_MIN 0.5
#define PORT_CINEMATIC_ZOOM_MAX 8.0
void port_cinematic_zoom(int steps);
/* the Land Here key: the flight ends with the player put down where the camera is (cheats.h, port_cheat_land) */
void port_cinematic_land(void);

/* ---- the camera path: marks the camera flies through, one path an area ----
 * Kept in <data>/camera_paths/area_NN.txt (or --cinematic-path's file), so a take can be flown again another day. All of
 * it on the host's side: the keys and the menu. */
#define PORT_CINEMATIC_MARKS 64
#define PORT_CINEMATIC_PATH_MIN_S 1
#define PORT_CINEMATIC_PATH_MAX_S 120
void port_cinematic_add_mark(void);         /* where the flight's camera is now */
void port_cinematic_remove_mark(void);      /* the last one */
void port_cinematic_clear_marks(void);
int port_cinematic_mark_count(void);        /* of the area the player is in */
int port_cinematic_path_seconds(void);      /* from the first mark to the last */
void port_cinematic_set_path_seconds(int seconds);
void port_cinematic_play_path(void);        /* in flight: from the first mark, or stops it where it is */
int port_cinematic_playing(void);           /* the path is flown now: no notice belongs in the picture */

/* ---- a film (game/st_scripts.c): the camera where a mod puts it, the player held where they are and unhurt ---- */
typedef struct {
    double eye[3];     /* world units, y down */
    double yaw, pitch; /* 4096 a turn; the pitch signed, + down */
} PortCinematicPose;
/* The camera goes from where it is to `to` in `seconds`, starting and stopping softly and turning the short way; 0: it is there at
 * once. The first shot of a film goes from the player's own eyes. A flight of the cheat's becomes the film. It begins at the next
 * tick in play, and goes on until port_cinematic_film_end or whatever ends a flight. */
void port_cinematic_shot(const PortCinematicPose *to, double seconds);
void port_cinematic_film_end(void);
int port_cinematic_filming(void); /* also before its first tick */

/* ---- the controls (port/platform/controls.c; platform_none.c) ---- */
typedef struct {
    double forward, right, up;   /* -1 .. 1 */
    double turn, tilt;           /* -1 .. 1: the turn keys and the right stick (+ left, + down) */
    double look_yaw, look_pitch; /* the mouse's movement since the last tick (4096 a turn; + left, + down) */
    int fast;
} PortFlyInput;
void port_controls_take_fly(PortFlyInput *in);

/* ---- the game side ---- */
typedef struct {
    int eye[3];     /* where the player's own camera is, world units, y down */
    int yaw, pitch; /* 4096 a turn; the pitch signed, + down */
    int area;
    const char *busy; /* why no flight can start or go on now; NULL: in play */
} PortCinematicPlayer;

/* the camera at a tick, and how it moves there (units and 4096ths a second) */
typedef struct {
    unsigned int flight; /* a number per flight (and per jump of --cinematic-test); 0: none */
    double eye[3], velocity[3];
    double yaw, pitch, yaw_rate, pitch_rate; /* the yaw not wrapped */
    double zoom, zoom_rate;                  /* times the setting's view; its change a second */
    double seconds;                          /* the length of the tick that ended here */
    int whole_eye[3], whole_yaw, whole_pitch; /* what the game's own drawing got */
} PortCinematicMotion;

/* once a tick in play (the player_update_look hook): takes the key, ends the flight where it must, moves the camera.
 * 1: flying, the game's look gets nothing */
int port_cinematic_tick(const PortCinematicPlayer *player);
/* as the tick's picture is drawn: 1 and the camera while the flight goes on */
int port_cinematic_view(const PortCinematicPlayer *player, PortCinematicMotion *out);

/* game/st_cinematic.c */
int st_cinematic_tick(void);       /* from port_hook_player_update_look; 1: flying */
void st_cinematic_harm_end(void);  /* from port_hook_frame_begin: the tick's game logic is over */
/* around a quick save in the tick's logic (game/st_quicksave.c): the player's own figures back meanwhile */
int st_cinematic_harm_pause(void);
void st_cinematic_harm_resume(int paused);
/* from port_hook_world_draw_pvs: the camera into the viewer. Returns the number of block ids written to ids (the whole
 * area's, at most 512), or -1 when not flying */
int st_cinematic_view_begin(unsigned short *ids);
void st_cinematic_world_drawn(void); /* from port_hook_world_draw, last: the blocks whose models are drawn */
void st_cinematic_restore(void);     /* from port_vblank, first: the player's own view back */

/* ---- options: --cinematic-camera, --cinematic-log, --cinematic-path, --cinematic-path-seconds, --cinematic-sway,
 * --cinematic-test (docs/BUILDING.md) ---- */
int port_cinematic_parse_option(int argc, char **argv, int *i);
const char *port_cinematic_usage(void);

/* ---- the arithmetic (tests) ---- */
/* the share of the way to its target a first-order lag covers in `seconds` with time constant `tau` */
double port_cinematic_lag(double tau, double seconds);
/* one step of the flight: m is moved by `seconds` towards what `in` asks */
typedef struct {
    double target_yaw, target_pitch;
} PortCinematicAim;
void port_cinematic_step(PortCinematicMotion *m, PortCinematicAim *aim, const PortFlyInput *in, double speed,
    double move_tau, double look_tau, double seconds);
/* the camera of a shot from `from` to `to` that is `at` seconds in, of `seconds`, into m with its speeds; `to`'s yaw is within half a turn
 * of `from`'s */
void port_cinematic_shot_at(PortCinematicMotion *m, const PortCinematicPose *from, const PortCinematicPose *to, double at, double seconds);
/* the zoom eased towards `target` */
void port_cinematic_zoom_step(PortCinematicMotion *m, double target, double tau, double seconds);
double port_cinematic_zoom_between(const PortCinematicMotion *a, const PortCinematicMotion *b, double s);
/* a hand's sway `clock` seconds into the flight, added to the view and its speeds */
void port_cinematic_add_sway(PortCinematicMotion *m, int percent, double clock);
/* a place on a path, and its line in the file: "mark X Y Z YAW PITCH ZOOM" */
typedef struct {
    PortCinematicPose pose;
    double zoom;
} PortCinematicMark;
/* 1 a mark, 0 a comment or an empty line, -1 neither, or out of the camera's range */
int port_cinematic_read_mark(const char *line, PortCinematicMark *out);
/* the camera `at` seconds into a path of `count` (1 .. PORT_CINEMATIC_MARKS) marks that takes `seconds`, into m with its
 * speeds: through every mark in a smooth curve at an even pace, starting and stopping softly */
void port_cinematic_path_at(PortCinematicMotion *m, const PortCinematicMark *marks, int count, double at, double seconds);
/* the camera between two ticks of one flight: s 0 at `a`, 1 at `b`, past 1 straight on. Position and view run
 * through both ticks with their own speeds (cubic Hermite), so neither jerks at a tick */
void port_cinematic_between(const PortCinematicMotion *a, const PortCinematicMotion *b, double s, double eye[3],
    double *yaw, double *pitch);

#ifdef __cplusplus
}
#endif

#endif
