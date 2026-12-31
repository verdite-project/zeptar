/*
 * What the host gives the PS1 side: logging, the run's options and its end.
 * Safe to include from game code: no host headers, and no `long` (game-side
 * code is compiled with long as int on Linux, the host with its own long).
 */
#ifndef PORT_HOST_H
#define PORT_HOST_H

#ifdef __cplusplus
extern "C" {
#define _Noreturn [[noreturn]]
#endif

/* printf-style; to stderr, one line per call is the caller's business */
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
void port_vlog(const char *format, __builtin_va_list args);
/* port_program_current changed: another program runs (port/render/render.c) */
void render_program_changed(void);

/* ends the run (stub report, then exit) */
__attribute__((noreturn)) void port_exit(int code, const char *why); /* (not _Noreturn: C++ files include this) */
/* logs the call stack */
void port_backtrace(void);
/* logs a crash (where, the call stack, the stubs) before the process ends */
void port_install_crash_handler(void);

typedef struct {
    const char *disc; /* the retail disc image (.bin or .cue) */
    const char *voice_disc; /* another release's, for its voices (port/voice_disc.h), "none", or NULL: the remembered one */
    int frames; /* stop after this many main-loop frames (0: never) */
    int max_vblanks; /* stop with an error after this many vblanks (0: never) */
    int verbose;
    /* tools/state-compare: input replay and state capture (port/include/port/replay.h) */
    const char *input; /* a PCSX-Redux drive script whose presses pad 1 replays */
    int input_sync; /* the script frame of the first main-loop frame */
    const char *input_sync_list; /* one per ST.EXE session, comma-separated (port/platform/input.c) */
    const char *input_st_list; /* the script frames of each session's ST.EXE start, or NULL */
    int input_delay; /* vblanks added to the mapping */
    const char *poke_list; /* --poke: byte writes at script frames (port/platform/input.c), or NULL */
    const char *state_out; /* per-frame state hashes */
    int state_full_from, state_full_to; /* frames whose every value is written too (<state_out>.full) */
    const char *timing; /* a timing trace to replay (port/sdk/timing.c) */
    int timing_log; /* log every replayed event */
    int has_rand_seed;
    unsigned int rand_seed; /* the BIOS rand() seed at start */
    /* --card, --card2: the raw 128 KiB images (PCSX-Redux's .mcd) of the memory cards in slots 1 and 2,
     * created formatted when missing and kept current as the game writes (port/sdk/card.c); NULL: no card */
    const char *card_paths[2];
    /* the front-end programs (game/st_programs.c): the first program to run ("str" by default; "st"
     * as after OPTXT.EXE), the program whose start ends the run (exit 0), or skip them all to ST.EXE
     * as M0 did */
    const char *start_program;
    const char *until_program;
    int skip_frontend;
    /* tools/state-compare: the script frame of each front-end run's first frame, comma-separated;
     * the front-end frames' state output prefix; the movie slices' output prefix */
    const char *input_fe_list;
    const char *fe_state_out;
    const char *movie_dump;
    /* the platform layer (port/platform): no visible window, no pacing (tests, dumps) */
    int headless;
    /* --frame-log: one line per picture of the display loop (phase times, focus; docs/M2_HIGHFPS.md), or NULL */
    const char *frame_log;
    /* the M1 reference renderer (port/gpu, TEMPORARY): a PNG of the display area per frame
     * shown, every dump_every'th (default 1), into this directory */
    const char *dump_frames;
    int dump_every;
    /* tools/frame-compare (comparison build): the whole VRAM at every vram_every'th captured
     * frame, into this directory */
    const char *vram_out;
    int vram_every;
    int vram_at_vblank; /* at the vblank after the frame's capture */
    /* tools/state-compare (comparison build): the whole VRAM at every fe_vram_every'th front-end
     * frame (default 10), into this directory */
    const char *fe_vram_out;
    int fe_vram_every;
    /* the whole VRAM at these script frames (comma-separated), at the vblank's start, into
     * DIR/at_NNNNNN.bin: screens no capture point reaches (a menu page's own loop) */
    const char *vram_frames;
    const char *vram_frames_out;
} PortOptions;

extern PortOptions port_options;

/* The image file of the card in `slot` (0: --card, 1: --card2; port/platform/main.c), for port/sdk/card.c.
 * port_card_file_read reads all `size` bytes: 1 read, 0 there is no such file, -1 it cannot be read or has
 * another size. port_card_file_write writes `size` bytes at `offset` (it creates the file when the write
 * starts at 0): 0 written and flushed, -1 failed. */
int port_card_file_read(int slot, unsigned char *image, unsigned int size);
int port_card_file_write(int slot, unsigned int offset, const unsigned char *data, unsigned int size);

/* one simulated vertical blank: called by VSync (port/sdk/etc.c) */
extern unsigned int port_vblank_count;

/* The game's speed in percent (settings key game_speed, docs/GAMEPLAY.md). ST.EXE's main loop waits VSync(3) a frame
 * (gfx_flip), 20 ticks a second at most, which a PS1 seldom reached: 100 is 15 ticks a second, a typical speed on the
 * console, and 133 (a third more, taken as exactly that) its limit of 20; 80 .. 200 is 12 .. 30 (5 .. 2 vblanks a tick,
 * their fraction carried over: port/sdk/tick_clock.h). The game counts ticks, not time, so this is its speed.
 * port/sdk/etc.c; set by port/render/render.c */
#define PORT_TICK_VBLANKS_RETAIL 3
#define PORT_GAME_SPEED_MIN 80
#define PORT_GAME_SPEED_DEFAULT 100
#define PORT_GAME_SPEED_PS1 133
#define PORT_GAME_SPEED_MAX 200
/* a speed as a tick rate: the ticks in PORT_TICK_RATE_VBLANKS vblanks (20 seconds), a whole number at every percent */
#define PORT_TICK_RATE_VBLANKS 1200
static inline int port_tick_rate(int percent) {
    return percent == PORT_GAME_SPEED_PS1 ? PORT_TICK_RATE_VBLANKS / PORT_TICK_VBLANKS_RETAIL : percent * 3;
}
void port_set_game_speed(int percent);
/* The Slow Motion cheat (port/cheats.h): percent of that speed, 100 (off) or less; the two together never go under
 * PORT_TICK_RATE_SLOWEST, 16 vblanks a tick (100% at its slowest slow motion) */
#define PORT_TICK_RATE_SLOWEST 75
void port_set_slow_motion(int percent);
/* How many vblanks longer a tick may now be than the slowest Game Speed's 5: what tells play by a tick having come "in
 * the last few vblanks" waits this much longer. 0 without slow motion */
int port_slow_tick_vblanks(void);
/* The tick that came at this vblank belongs this much later, in vblanks (0 .. under 1): ticks come at whole vblanks,
 * their even times do not at most speeds. 0 at 80, 100, 133 and 200%, in menus, and where no tick came at this vblank */
double port_tick_fraction(void);
/* A menu frame (docs/CONTROLS.md, "Menu frames"): KF_PORT_HOOK(menu_screen) marks the frame its screen is drawing,
 * and that frame's wait (gfx_flip's VSync(3)) is one vblank, so the menu reads its input and draws 60 times a
 * second, as the pointer moves. The game's speed is unchanged: play never marks a frame. The cursor's blink, which
 * the menu loops advance once a frame, is held to the tick rate. port/sdk/etc.c */
void port_menu_frame(void);

#ifdef __cplusplus
#undef _Noreturn
}
#endif

#endif
