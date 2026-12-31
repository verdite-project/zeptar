/*
 * LIBETC: VSync and the callback system. There are no interrupts: each VSync
 * is one simulated vertical blank, and the work the PS1 did in its interrupt
 * handlers (root counter events, CD-ROM callbacks, the controllers) runs at
 * that point (port_vblank). Headless it runs as fast as it can; with a window
 * the platform layer waits for real time at each one (port/platform).
 */
#include <LIBETC.H>
#include <LIBSND.H>
#include <audio.h>
#include <port/controls.h>
#include <port/cinematic.h>
#include <port/host.h>
#include <port/savestate.h>
#include <port/seam.h>
#include <port/overlays.h>
#include <port/platform.h>
#include <port/quick_interactions.h>
#include <port/replay.h>
#include <port/versus.h>
#include "sdk.h"
#include "intro_skip.h"
#include "tick_clock.h"

void st_quick_vblank(void); /* game/st_quicksave.c */

void port_vblank(void) {
    st_cinematic_restore(); /* the picture is drawn: the player's own view back, before anything reads it */
    port_state_vblank(); /* tools/frame-compare (comparison build) */
    port_vblank_count++;
    port_input_vblank(port_vblank_count); /* the comparison's --poke writes */
    /* the sound of the vblank that ended, then LIBSND's tick (its VSyncCallback) */
    if (port_seam_ahead()) {
        audio_vblank_beside(port_seam_live()); /* (the other area of a seamless door) */
    } else {
        audio_vblank();
    }
    port_snd_vblank();
    /* the game's handler, then the controller interrupt; each can miss a vblank on the PS1
     * (the timing trace's H 0 and J 0), not always together (README.md, "Timing replay") */
    port_events_vblank();
    if (port_timing_pad_runs() > 0) {
        port_pad_vblank();
    }
    port_cd_vblank();
    if (port_options.frames > 0 && port_frame_hook_calls >= (unsigned int)port_options.frames) {
        port_log("[port] reached %u main-loop frames\n", port_frame_hook_calls);
        port_exit(0, "frame limit reached");
    }
    if (port_options.max_vblanks > 0 && port_vblank_count >= (unsigned int)port_options.max_vblanks) {
        port_log("[port] %u main-loop frames ran before the vblank limit\n", port_frame_hook_calls);
        port_exit(2, "vblank limit reached before the frame limit");
    }
    /* On the host's stack (port/platform/savestate.c): the sound to the device, events, the
     * picture, with a window real time (headless: at once), then a save state's work if one is
     * asked for: the vblank's own work is done, so this is a save state's safe point. */
    if (!port_seam_ahead()) {
        st_quick_vblank(); /* a quick save asked for in a menu (game/st_quicksave.c) */
    }
    port_state_safe_point();
}

/* KF_BUSY_WAIT (port/override/kf/lib/abi.h): a pass of a loop that polls what the vblank
 * handler or the controller interrupt sets (the card screens' "press a button"): the PS1's
 * interrupts ran meanwhile, so one vertical blank passes (the timing trace's next vblank) */
void port_busy_wait(void) {
    port_vblank();
}

void port_hook_creature_model_wait(const void *file) {
    if (file == NULL) {
        port_busy_wait();
    }
}

/* VSync(0) waits for the next vertical blank, VSync(n > 1) for the n-th since
 * the last VSync; VSync(-1) gives the vertical blanks so far, VSync(1) the
 * horizontal ones since the last (none here). */
static unsigned int vsync_last; /* the vblank the last wait returned at */
/* menu frames (port_menu_frame) */
static int menu_frame;            /* the frame being drawn is a menu's: its wait is one vblank */
static int blink_kept = -1;       /* the cursor blink's phase as last let through (-1: none yet) */
static unsigned int blink_vblank; /* the vblank it was let through at */

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

static int game_speed = PORT_GAME_SPEED_PS1, slow_motion = 100; /* percent */

static int tick_rate_now(void) {
    int rate = port_tick_rate(game_speed) * slow_motion / 100;

    return rate < PORT_TICK_RATE_SLOWEST ? PORT_TICK_RATE_SLOWEST : rate;
}

void port_set_game_speed(int percent) {
    game_speed = percent;
    tick_clock_set_rate(tick_rate_now());
}

void port_set_slow_motion(int percent) {
    slow_motion = percent;
    tick_clock_set_rate(tick_rate_now());
}

int port_slow_tick_vblanks(void) {
    int rate = tick_rate_now(), longest = (PORT_TICK_RATE_VBLANKS + rate - 1) / rate;
    int usual = PORT_TICK_RATE_VBLANKS / port_tick_rate(PORT_GAME_SPEED_MIN);

    return longest > usual ? longest - usual : 0;
}

double port_tick_fraction(void) {
    return tick_clock_fraction(port_vblank_count);
}

int port_versus_menu_frame(void) {
    if (port_options.input != NULL) {
        return 0; /* (a replay of the PS1's) */
    }
    menu_frame = 1;
    return 1;
}

/* VS.EXE's fight (round_draw_frame): it waits with VSync(0), and the PS1 took two vblanks to draw a frame, as measured on
 * the console. The next VSync(0) takes them, and says so: the game moves its fighters by what it says (frames_per_draw),
 * and its effects, sparks, sky, flames and camera by the frame */
#define FIGHT_VBLANKS 2
#define VBLANK_HBLANKS 256 /* round_draw_frame's divisor; VSync(0) gives the horizontal blanks since the last wait */
static int fight_frame;

void port_versus_fight_frame(void) {
    fight_frame = 1;
}

void port_menu_frame(void) {
    int phase = st_menu_blink_phase();

    menu_frame = 1;
    /* each menu loop advances the blink once a frame after drawing it; seen at the next frame's draw, a step taken
     * sooner than a tick after the last one let through is taken back (a move that sets it to 0 is kept) */
    if (blink_kept >= 0 && phase == (blink_kept + 1) % 32) {
        if (!tick_clock_blink_due(port_vblank_count - blink_vblank)) {
            st_menu_set_blink_phase(blink_kept);
            return;
        }
    } else {
        tick_clock_blink_reset();
    }
    blink_kept = phase;
    blink_vblank = port_vblank_count;
}

static unsigned int target; /* VSync's (not on its stack: port_etc_shift moves it) */

int VSync(int mode) {
    unsigned int before = vsync_last;
    int fight = 0;

    port_frontend_vsync(mode); /* the comparison's front-end frames (tools/state-compare) */
    if (mode < 0) {
        return (int)port_vblank_count;
    }
    if (mode == 1) {
        return 0;
    }
    if (intro_skip_fast_forward()) {
        return 0; /* the boot logo being skipped: no time passes (intro_skip.c) */
    }
    /* With a timing trace, the vblank the PS1's wait returned at; otherwise the PS1's rule: the
     * mode-th vblank after the last wait's, and at least the next one. */
    if (port_timing_main('V', NULL, mode) == NULL) {
        int wait = mode, tick = 0, late;

        if (mode == 0 && fight_frame) {
            wait = FIGHT_VBLANKS;
            fight = 1;
        }
        fight_frame = 0;
        if (mode == PORT_TICK_VBLANKS_RETAIL && port_program_current == 3) { /* (ST.EXE's frame wait, gfx_flip's) */
            if (port_seam_ahead()) { /* (a seamless door's other area: as long a tick as the player's, whose clock it is;
                                      * the player's from here on if he has just walked into it) */
                tick = port_seam_crossing();
                wait = tick_clock_last();
            } else if (!menu_frame && st_quick_interactions_tick() && slow_motion == 100) {
                wait = 1; /* (a transition the player waits for: the ticks after it are counted anew) */
                tick_clock_reset();
            } else {
                tick = !menu_frame;
                wait = menu_frame ? 1 : tick_clock_next(vsync_last); /* (the game's speed) */
                menu_frame = 0;
            }
        }
        if (mode == PORT_TICK_VBLANKS_RETAIL && port_program_current == 5 && menu_frame) { /* (VS.EXE's menus) */
            wait = 1;
            menu_frame = 0;
        }
        target = vsync_last + (unsigned int)wait;
        late = (int)(target - port_vblank_count) < 1;
        if (late) {
            target = port_vblank_count + 1;
        }
        while (port_vblank_count != target) {
            port_vblank();
        }
        if (tick && !port_seam_ahead()) { /* (ahead: he has left this area meanwhile) */
            tick_clock_arrived(target, late);
        }
    }
    vsync_last = port_vblank_count;
    /* (the work ended somewhere in the last of the vblanks) */
    return fight ? (int)(vsync_last - before) * VBLANK_HBLANKS - VBLANK_HBLANKS / 2 : 0;
}

int ResetCallback(void) {
    return 0;
}

int StopCallback(void) {
    return 0;
}

/* (port/platform/seam.c) this game's clock moved by d vblanks, to the other's */
void port_etc_shift(int d) {
    port_vblank_count += (unsigned int)d;
    vsync_last += (unsigned int)d;
    target += (unsigned int)d;
    blink_vblank += (unsigned int)d;
}

/* save states (port/include/port/savestate.h): the simulated time */
void port_etc_state(PortStateIo *io) {
    PORT_STATE(io, port_vblank_count);
    PORT_STATE(io, vsync_last);
    PORT_STATE(io, target);
    PORT_STATE(io, blink_kept);
    PORT_STATE(io, blink_vblank);
    if (io->loading && !port_state_swapping) {
        tick_clock_reset(); /* (the fraction of a vblank is not in a state) */
        tick_clock_blink_reset();
    }
}
