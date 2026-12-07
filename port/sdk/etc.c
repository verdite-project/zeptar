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
#include <port/host.h>
#include <port/savestate.h>
#include <port/overlays.h>
#include <port/platform.h>
#include <port/replay.h>
#include "sdk.h"
#include "intro_skip.h"

void st_quick_vblank(void); /* game/st_quicksave.c */

void port_vblank(void) {
    port_state_vblank(); /* tools/frame-compare (comparison build) */
    port_vblank_count++;
    port_input_vblank(port_vblank_count); /* the comparison's --poke writes */
    /* the sound of the vblank that ended, then LIBSND's tick (its VSyncCallback) */
    audio_vblank();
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
    st_quick_vblank(); /* a quick save asked for in a menu (game/st_quicksave.c) */
    port_state_safe_point();
}

/* KF_BUSY_WAIT (port/override/kf/lib/abi.h): a pass of a loop that polls what the vblank
 * handler or the controller interrupt sets (the card screens' "press a button"): the PS1's
 * interrupts ran meanwhile, so one vertical blank passes (the timing trace's next vblank) */
void port_busy_wait(void) {
    port_vblank();
}

/* VSync(0) waits for the next vertical blank, VSync(n > 1) for the n-th since
 * the last VSync; VSync(-1) gives the vertical blanks so far, VSync(1) the
 * horizontal ones since the last (none here). */
static unsigned int vsync_last; /* the vblank the last wait returned at */
static int tick_vblanks = PORT_TICK_VBLANKS_RETAIL;
/* menu frames (port_menu_frame) */
static int menu_frame;            /* the frame being drawn is a menu's: its wait is one vblank */
static int blink_kept = -1;       /* the cursor blink's phase as last let through (-1: none yet) */
static unsigned int blink_vblank; /* the vblank it was let through at */

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

void port_set_tick_vblanks(int vblanks) {
    tick_vblanks = vblanks < 2 ? 2 : vblanks > 5 ? 5 : vblanks;
}

void port_menu_frame(void) {
    int phase = st_menu_blink_phase();

    menu_frame = 1;
    /* each menu loop advances the blink once a frame after drawing it; seen at the next frame's draw, a step taken
     * sooner than a tick after the last one let through is taken back (a move that sets it to 0 is kept) */
    if (blink_kept >= 0 && phase == (blink_kept + 1) % 32 && port_vblank_count - blink_vblank < (unsigned int)tick_vblanks) {
        st_menu_set_blink_phase(blink_kept);
        return;
    }
    blink_kept = phase;
    blink_vblank = port_vblank_count;
}

int VSync(int mode) {
    unsigned int target;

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
        int wait = mode;

        if (mode == PORT_TICK_VBLANKS_RETAIL && port_program_current == 3) {
            wait = menu_frame ? 1 : tick_vblanks; /* (ST.EXE's frame wait, gfx_flip's: the tick rate) */
            menu_frame = 0;
        }
        target = vsync_last + (unsigned int)wait;
        if ((int)(target - port_vblank_count) < 1) {
            target = port_vblank_count + 1;
        }
        while (port_vblank_count != target) {
            port_vblank();
        }
    }
    vsync_last = port_vblank_count;
    return 0;
}

int ResetCallback(void) {
    return 0;
}

int StopCallback(void) {
    return 0;
}

/* save states (port/include/port/savestate.h): the simulated time */
void port_etc_state(PortStateIo *io) {
    PORT_STATE(io, port_vblank_count);
    PORT_STATE(io, vsync_last);
    PORT_STATE(io, blink_kept);
    PORT_STATE(io, blink_vblank);
}
