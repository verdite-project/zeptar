/*
 * LIBPAD: port 1 holds a digital controller (the keyboard and the first gamepad,
 * port/platform; nothing pressed when headless) and port 2 is empty, but in versus
 * mode (VS.EXE) it holds player 2's controller: the keyboard's player 2 keys and the
 * second gamepad. PadInitDirect's buffers are the game's; they are written on each
 * vertical blank, as the PS1's controller interrupt did. InitPAD, StartPAD and
 * StopPAD are the BIOS's calls for the same buffers (VS.EXE).
 */
#include <kf/lib/null.h>
#include <LIBPAD.H>
#include <psyq/kernel.h>
#include <port/host.h>
#include <port/platform.h>
#include <port/replay.h>
#include <port/stubs.h>
#include <port/savestate.h>
#include <port/seam.h>
#include <port/title.h>
#include "sdk.h"
#include "intro_skip.h"

static unsigned char *pad_buffers[2];

#define PROGRAM_VS 5             /* PSX.EXE's index of VS.EXE (game/st_programs.c) */
extern int port_program_current; /* game/st_overlay.c */
static int pad_running;
static int pad_exchanges; /* controller exchanges since PadStartCom */
static unsigned int last_poll; /* port_pad_vblank: the vblank of the last exchange */
static int polls; /* PadGetState: polls since PadStartCom with no exchange yet */

void PadInitDirect(unsigned char *pad1, unsigned char *pad2) {
    /* timing replay: OpenBIOS's _bu_init, called just before, takes about 150 vblanks */
    port_timing_main('K', "PadInitDirect", 0);
    pad_buffers[0] = pad1;
    pad_buffers[1] = pad2;
}

void PadStartCom(void) {
    pad_running = 1;
    pad_exchanges = 0;
}

void PadStopCom(void) {
    pad_running = 0;
}

long InitPAD(char *buf1, long len1, char *buf2, long len2) {
    (void)len1, (void)len2;
    PadInitDirect((unsigned char *)buf1, (unsigned char *)buf2);
    return 1;
}

long StartPAD(void) {
    PadStartCom();
    return 1;
}

void StopPAD(void) {
    PadStopCom();
}

void port_pad_vblank(void) {
    if (!pad_running) {
        return;
    }
    pad_exchanges++;
    if (pad_buffers[0] != NULL) {
        /* buttons, active low: what --input replays (the comparison), else the keyboard and
         * gamepad (port/platform). The controller interrupt stores
         * the exchange it started the last time it ran, then starts the next one: what it writes
         * was read a run ago. After a vblank where it did not run (the timing trace's J 0,
         * port_vblank skips it) the buttons are those read at the vblank after its last run,
         * not the newer ones (s_combat frame 318). */
        unsigned int held = port_seam_ahead() ? 0 /* (the other area of a seamless door has no player) */
                            : port_options.input != NULL
                                ? port_input_buttons(last_poll != 0 ? last_poll + 1 : port_vblank_count)
                                : st_title_buttons(intro_skip_buttons(platform_pad_buttons(0)));

        last_poll = port_vblank_count;

        pad_buffers[0][0] = 0x00; /* status: read */
        pad_buffers[0][1] = 0x41; /* a digital pad, one halfword of buttons */
        pad_buffers[0][2] = (unsigned char)~held;
        pad_buffers[0][3] = (unsigned char)(~held >> 8);
    }
    if (pad_buffers[1] != NULL) {
        if (port_program_current == PROGRAM_VS && port_options.input == NULL) {
            /* versus mode: player 2's controller, from player 2's keys and the second gamepad */
            unsigned int held2 = platform_pad_buttons(1);

            pad_buffers[1][0] = 0x00;
            pad_buffers[1][1] = 0x41;
            pad_buffers[1][2] = (unsigned char)~held2;
            pad_buffers[1][3] = (unsigned char)(~held2 >> 8);
        } else {
            pad_buffers[1][0] = 0xff; /* status: nothing connected */
        }
    }
}

/* Port 1's pad is found by the first exchange after PadStartCom; until then LIBPAD reports it
 * disconnected (the front-end programs' pad_init polls it at once, PCSX-Redux's TITLE.EXE run sees
 * 0). A digital pad, which takes no actuator commands, then stays at PadStateFindCTP1 (PCSX-Redux
 * reports 2), where a DualShock would go on to PadStateStable. */
int PadGetState(int port) {
    if (port != 0x00 || !pad_running) {
        return PadStateDiscon;
    }
    if (pad_exchanges == 0) {
        /* The front-end programs' pad_wait_stable gives up after 61 polls, before any exchange;
         * ST.EXE's spins on VSync(-1) until the vblank interrupt has run the exchange. A caller
         * still polling after 61 is waiting for that interrupt: let the vblank pass (KF_BUSY_WAIT). */
        if (++polls > 61) {
            polls = 0;
            port_busy_wait();
        }
        if (pad_exchanges == 0) {
            return PadStateDiscon;
        }
    }
    polls = 0;
    return PadStateFindCTP1;
}

int PadInfoAct(int port, int actno, int term) {
    (void)port, (void)actno, (void)term;
    PORT_STUB();
    return 0;
}

void PadSetAct(int port, unsigned char *table, int len) {
    (void)port, (void)table, (void)len;
    PORT_STUB();
}

int PadSetActAlign(int port, unsigned char *table) {
    (void)port, (void)table;
    PORT_STUB();
    return 1;
}

/* save states (port/include/port/savestate.h): LIBPAD's and LIBETC's pad state (the buttons held
 * now are the host's: the keyboard and gamepads) */
void port_pad_etc_state(PortStateIo *io);

void port_pad_state(PortStateIo *io) {
    PORT_STATE(io, pad_buffers);
    PORT_STATE(io, pad_running);
    PORT_STATE(io, pad_exchanges);
    PORT_STATE(io, last_poll);
    PORT_STATE(io, polls);
    port_pad_etc_state(io);
}
