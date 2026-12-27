/*
 * A controller's analog sticks in play (port/platform/sticks.c; docs/CONTROLS.md, "The sticks"), after KF4 Holyland's
 * twin_stick.c and Verdite1's analog.cpp. Two layouts:
 *
 *   Tank        the PS1's layout, analog: the left stick walks and turns, the right stick looks up and down
 *   Twin-Stick  the left stick walks and steps sideways, the right stick turns and looks
 *
 * The speeds are the game's: a full push asks for its top speed (`limit`, whatever weight, ailments and the tick
 * leave of it), less of a push for less. Each call takes the speed the game's own buttons made this tick and returns
 * the one to use: the stick's while it is pushed along that axis, else the buttons'.
 *
 * Arithmetic alone: no SDL, nothing of the game's, no state but the PortStickAxis the caller keeps. Game-side code
 * may include it. The game's thread.
 */
#ifndef PORT_STICKS_H
#define PORT_STICKS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PORT_STICKS_TANK, PORT_STICKS_TWIN } PortStickLayout;

typedef struct {
    PortStickLayout layout;
    int view_speed_percent; /* Twin-Stick: the right stick's top speeds, in percent of the game's */
    int invert_x;           /* Twin-Stick: pushing the right stick left turns right */
    int invert_y;           /* pushing the right stick up looks down */
} PortStickOptions;

/* PortStickOptions.view_speed_percent's range (100: the game's own speeds) */
#define PORT_STICK_VIEW_SPEED_MIN 100
#define PORT_STICK_VIEW_SPEED_MAX 300

/* the sticks' positions, -1 .. 1: + right and down, 0 at rest */
typedef struct {
    float left_x, left_y, right_x, right_y;
} PortSticks;

/* what the view's turn (or look) keeps from one tick to the next; all 0 to start with */
typedef struct {
    float carry; /* the fraction of a unit the last speed left out */
    int speed;   /* the speed last returned */
    int driven;  /* the stick gave it */
} PortStickAxis;

/* this tick's speed along one of the view's axes, in the game's units a tick (4096 a turn) */
typedef struct {
    int speed;       /* as the buttons left it */
    int limit;       /* the game's top speed, 0 or more */
    int accel;       /* how far the game moves the speed a tick */
    int button_held; /* a button of this axis is held */
} PortViewSpeed;

/* the walk's velocity in the game's units a tick, as the game keeps it before it evens out a diagonal */
typedef struct {
    int right, ahead;
} PortWalk;

/* the walk keys held: -1, 0 or 1 each way (two opposite ones: 0) */
typedef struct {
    int right, ahead;
} PortWalkKeys;

/* (port/render/render.c) the player's settings: stick_controls, stick_turn_speed, stick_invert_x, stick_invert_y */
PortStickOptions port_stick_options(void);
/* (port/render/render.c) the setting instant_wasd */
int port_instant_wasd(void);

/* an axis as SDL gives it (-32768 .. 32767) as -1 .. 1 */
float port_stick_position(int sdl_value);
/* the sticks let go: nothing in play answers to them where they are. A real stick hardly ever rests at exactly 0 */
int port_sticks_at_rest(const PortSticks *sticks, const PortStickOptions *options);
/* the sticks for the cinematic camera: 0 in the round deadzone, then evenly 0 .. 1 over the rest of the throw */
PortSticks port_sticks_for_flight(const PortSticks *sticks);

/* the turn's speed: + left, as the game's. Twin-Stick's is the stick's at once, and stops when it is let go; Tank's
 * speeds up and slows down by `accel` a tick, as a held d-pad's */
int port_stick_turn(PortStickAxis *axis, const PortSticks *sticks, const PortStickOptions *options, PortViewSpeed now);
/* the look's speed: + down, as the game's; eased as the turn is */
int port_stick_look(PortStickAxis *axis, const PortSticks *sticks, const PortStickOptions *options, PortViewSpeed now);

/* the walk: `now` as the buttons left it, `limit` the game's top speed. The game evens out a diagonal by scaling
 * each part by its own share, which would bend a part-diagonal push towards the nearer axis; the velocity returned
 * allows for that, so the player goes where the stick points, at the stick's speed */
PortWalk port_stick_walk(const PortSticks *sticks, const PortStickOptions *options, PortWalk now, int limit);
/* Instant WASD: the walk keys as the left stick pushed all the way, whatever the layout: the top speed at once, and a
 * turn round at once. An axis no key is held along stays as the buttons left it */
PortWalk port_keys_walk(PortWalkKeys keys, PortWalk now, int limit);
/* the left stick walks ahead or back now */
int port_stick_walks_ahead(const PortSticks *sticks, const PortStickOptions *options);

#ifdef __cplusplus
}
#endif

#endif
