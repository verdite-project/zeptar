/*
 * Quick saves and the teleport (port/platform/quicksave.c, game/st_quicksave.c,
 * docs/SAVE_STATES.md).
 *
 * A quick save is the game's own save image, the StSaveData that save_pack_data fills for the
 * memory card (it holds the area, the player's position and heading, HP and MP, the stats, the
 * items and equipment, the world's flags), with a small PC header. Loading puts it back with
 * save_unpack_data and then does what the pause menu's "Load data" does after a card load (stop
 * the sounds, reload the equipment, load the area blocking), so the game goes on from it in play.
 * Any build can read one: StSaveData is retail's layout (a card file's bytes).
 *
 * F2 and F4 work on the current save slot's ring of three quick saves (saves/slotNN/quick/q0..q2: F2 writes into an
 * empty member or the oldest, F4 loads the newest; port/platform/save_slots.c).
 *
 * A quick save (F2) also takes an exact save state beside it (q<N>.ststate), at the end of
 * the same vblank, with the quick save's stamp; a quick load (F4) uses that when this build made it
 * with this very quick save, so everything comes back as it was (the creatures where they stood).
 * After an update, or with the state missing, damaged or left from an earlier save, the image is
 * loaded instead, and the message says why.
 *
 * Requests are taken at the start of the area's frame hook (game/st_overlay.c), in play only: not
 * in a menu, not while an area loads, not during the front-end programs. A key's request that the
 * game has not taken within two seconds is dropped with a message; the command line's wait.
 *
 * The teleport moves the player to an arrival point of an area through the game's own warp
 * (player_warp), as a door does. The arrival points are the targets of the area files' warp objects
 * (kinds 237 and 239), read from FDAT.T (game/st_teleport.c).
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_QUICKSAVE_H
#define PORT_QUICKSAVE_H

#ifdef __cplusplus
extern "C" {
#endif

/* a teleport's target (StWarp's fields) and the area its warp is in (-1: the area's start; -2: by one of its own
 * objects; -3: an exact position pasted in the F1 menu) */
typedef struct {
    unsigned char area, x, y, z;
    short dx, dy, dz;
    unsigned short yaw;
    int from_area;
} PortTeleportPlace;

/* what a quick save says about itself (the file's PC header), for messages and the checks */
typedef struct {
    int area;          /* area_state.loaded_area */
    int position[3];   /* viewer.position (4096 a cell) */
    int rotation[3];   /* viewer.view_rot: y the heading (4096 a turn) */
    int hp, max_hp, mp, max_mp;
    unsigned int play_seconds;
} PortQuickInfo;

/* Requests (the keys, the F1 menu): F2 into the current save slot's ring, F4 its newest */
void port_quick_request_save(void);
void port_quick_request_load(void);
/* The F1 menu's General (port/ui/general_rows.cpp), in a slot it names: Quick Save into that slot's ring (only the
 * current slot, or one with no saves in it: another playthrough's ring is never written), Quick Load of that slot's
 * newest (path NULL) or of one member of its ring. The slot becomes the current one once the save is written or the
 * load is done, as on the Save and Load screens */
void port_quick_request_save_in(int slot);
void port_quick_request_load_from(int slot, const char *path);
/* The problem report's (port/report/problem_report.cpp): the quick save where the player is into the file `path`, its map
 * beside it, with no exact state, no slot touched and nothing said on the screen. Taken as F2's is; given up after as
 * long as a key's */
void port_quick_request_report_save(const char *path);
/* 1 while that request waits for the game */
int port_quick_report_save_waits(void);
/* that request dropped, if it still waits */
void port_quick_report_save_cancel(void);
/* F9/Shift+F9: the next or previous teleport target (shown on screen); F10: go there */
void port_teleport_cycle(int step);
void port_teleport_go(void);
/* the F1 menu: the teleport's target set directly (area, arrival point from 0; port_teleport_go goes there), a
 * target's description ("area 13, point 2 of 5 (the way in from area 12)"), and the file F4 would load now (the
 * current save slot's newest quick save; 0 when it has none) */
void port_teleport_select(int area, int place);
void port_teleport_describe(int area, int place, char *out, int size);
int port_quick_newest(char *out, int size);
/* the F1 menu's pasted place: a teleport to an exact position (viewer.position, 4096 a cell) and heading (4096 a
 * turn) in `area`, through the same warp; 0 with a message when it cannot be a target */
int port_teleport_exact(int area, const int position[3], int heading);

/* ---- The game's side calls these (game/st_quicksave.c) ---------------------------------------- */
#define PORT_QUICK_NONE 0
#define PORT_QUICK_SAVE 1
#define PORT_QUICK_LOAD 2
#define PORT_QUICK_TELEPORT 3

/* what is asked for now */
int port_quick_wanted(void);
/* the game cannot do it now: why (a key's request waits a little, then is dropped) */
void port_quick_refuse(const char *why);
/* the request cannot be done at all (no such arrival point): dropped with a message */
void port_quick_fail(const char *why);
/* writes the image and its info into the ring's member or the file (and asks for the exact state
 * beside it); 1 when written */
int port_quick_write(const void *image, int size, const PortQuickInfo *info);
/* 1 while game/st_quicksave.c's st_quick_vblank runs (at the end of a vblank already counted) */
extern int port_quick_vblank_end;
/* 1 while st_quick_frame carries out a quick load or a teleport: its area load runs vblanks with no frame hook, on a
 * slow computer for longer than a request waits, and the request must not be given up meanwhile */
extern int port_quick_taking;
/* (a load) 1 when the exact state beside the quick save is this build's: the load is handed to the
 * save states and the game does nothing; 0: the game loads the image */
int port_quick_load_exact(void);
/* the requested image (`size` bytes, the host's buffer) and its info, or NULL with a message */
const void *port_quick_read(int size, PortQuickInfo *info);
/* the load or teleport is done: where the game put the player, checked against what was asked */
void port_quick_done(const PortQuickInfo *now);
/* (a teleport) the target: area and arrival point (an index into st_teleport_place's list) */
void port_quick_teleport_target(int *area, int *place);
/* (a teleport) 1 and the target when it is an exact position (port_teleport_exact), not an arrival point */
int port_quick_teleport_exact(PortTeleportPlace *out);

/* game/st_teleport.c: the arrival points of `area` (the game must be running ST.EXE). Returns how
 * many there are; with place in range, fills the target (StWarp's fields) and the area its warp is
 * in (-1: the area's start). */
int st_teleport_place(int area, int place, PortTeleportPlace *out);
/* 1 when ST.EXE runs and its archives are open (st_teleport_place can read) */
int st_teleport_ready(void);

/* game/st_quicksave.c, for the problem report's "Where in the game" (port/report/problem_report.cpp): where the player
 * is now, as a quick save says it; 0 when not in the game or while an area loads */
int st_quick_where(PortQuickInfo *info);

#ifdef __cplusplus
}
#endif

#endif
