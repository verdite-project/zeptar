/*
 * The boot movies' skip, a port convenience: STR.EXE's first run plays AGETEC.STR (which START
 * cannot skip on the PS1), shows the FromSoftware logo (no input read at all) and plays OPEN.STR
 * (START ends it). Here a new START or CROSS press while STR.EXE runs skips the piece on screen:
 *
 * - in a movie, the next frame StGetNext hands out says it is the stream's last (its frameCount
 *   past any end frame), so the game's own end-of-movie path stops the movie, its sound and the
 *   drive, as when the stream runs out;
 * - between movies (the logo), VSync returns at once until the next movie starts, so the logo's
 *   256 frames pass with no time passing and nothing shown.
 *
 * The press that skips is kept from the game until it is released, so it does not also end the
 * movie after the logo or press a button on the title screen. The decomp is not changed: this
 * lives in the SDK's pad, stream and VSync (pad.c, cd_stream.c, etc.c). With --input (the
 * comparison's replays) pad.c does not call it, so the replays see retail's behaviour.
 *
 * Main thread (the game's, in VSync's vblank work and its SDK calls).
 */
#include "intro_skip.h"

#define PROGRAM_STR 0 /* PSX.EXE's index of STR.EXE */

static int watching; /* STR.EXE is running */
static int streaming; /* a movie's stream ring is set */
static int pending; /* a skip was asked for and has not taken effect */
static unsigned int held_before; /* the skip buttons held at the last vblank */
static unsigned int masked; /* skip buttons kept from the game until released */

void intro_skip_program(int program) {
    watching = program == PROGRAM_STR;
    pending = 0;
}

unsigned int intro_skip_buttons(unsigned int held) {
    unsigned int skip_held = held & INTRO_SKIP_BUTTONS;
    unsigned int pressed = skip_held & ~held_before;

    held_before = skip_held;
    masked &= skip_held;
    if (watching && pressed != 0) {
        pending = 1;
        masked |= pressed;
    }
    return held & ~masked;
}

void intro_skip_stream_set(void) {
    streaming = 1;
    pending = 0; /* a press between movies has skipped up to this one */
}

void intro_skip_stream_unset(void) {
    streaming = 0;
    pending = 0; /* a press the movie's last frames did not take is not carried to the logo */
}

int intro_skip_take_stream_end(void) {
    if (!watching || !streaming || !pending) {
        return 0;
    }
    pending = 0;
    return 1;
}

int intro_skip_fast_forward(void) {
    return watching && !streaming && pending;
}
