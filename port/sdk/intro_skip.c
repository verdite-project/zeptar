/*
 * The movies' skip, a port convenience (Confirm, Back and START alike): STR.EXE's first run plays AGETEC.STR (which START
 * cannot skip on the PS1), shows the FromSoftware logo (no input read at all) and plays OPEN.STR
 * (START ends it). Here a new START, CROSS or CIRCLE press while STR.EXE runs skips the piece on screen:
 *
 * - in a movie, the next frame StGetNext hands out says it is the stream's last (its frameCount
 *   past any end frame), so the game's own end-of-movie path stops the movie, its sound and the
 *   drive, as when the stream runs out. Run out, the movie has faded to black; skipped, its picture is
 *   cleared (cd_stream.c, StUnSetRing), as the logo shows its buffer once, 24-bit pixels as 15-bit ones;
 * - between movies (the logo), VSync returns at once until the next movie starts, so the logo's
 *   256 frames pass with no time passing and nothing shown.
 *
 * OPTXT.EXE's opening text and END.EXE's ending movies end on START alone: a new press of any of the three is given
 * to them as START for a few vblanks, until the movie stops, so that no frame of theirs misses it.
 *
 * The press that skips is kept from the game until it is released, so it does not also end the
 * movie after the logo or press a button on the title screen; nor does one held as any program starts. The decomp is not changed: this
 * lives in the SDK's pad, stream and VSync (pad.c, cd_stream.c, etc.c). With --input (the
 * comparison's replays) pad.c does not call it, so the replays see retail's behaviour.
 *
 * Main thread (the game's, in VSync's vblank work and its SDK calls).
 */
#include "intro_skip.h"

#define PROGRAM_STR 0 /* PSX.EXE's index of STR.EXE */
#define PROGRAM_OPTXT 2
#define PROGRAM_END 4
#define START (1u << 3)
#define START_VBLANKS 8 /* the movies read the pad once a frame, 4 vblanks at 15 a second */

static int watching; /* STR.EXE is running */
static int start_only; /* OPTXT.EXE or END.EXE is */
static int start_left; /* vblanks START is still given for a press there */
static int streaming; /* a movie's stream ring is set */
static int pending; /* a skip was asked for and has not taken effect */
static int absent; /* the next movie is not on the disc (intro_skip_absent_movie) */
static int cut; /* a skip ended the movie whose ring is set */
static unsigned int held_before; /* the skip buttons held at the last vblank */
static unsigned int masked; /* skip buttons kept from the game until released */

void intro_skip_program(int program) {
    watching = program == PROGRAM_STR;
    start_only = program == PROGRAM_OPTXT || program == PROGRAM_END;
    pending = 0;
    absent = 0;
    cut = 0;
    start_left = 0;
    masked |= held_before; /* (the press that ended the program before does nothing in this one) */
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
    if (start_only && pressed != 0) {
        start_left = START_VBLANKS;
        masked |= pressed;
    }
    if (start_left > 0) {
        start_left--;
        return (held & ~masked) | START;
    }
    return held & ~masked;
}

void intro_skip_stream_set(void) {
    streaming = 1;
    cut = 0;
    pending = absent; /* a press between movies has skipped up to this one */
    absent = 0;
}

void intro_skip_absent_movie(void) {
    absent = 1;
}

int intro_skip_stream_unset(void) {
    int was_cut = cut;

    streaming = 0;
    cut = 0;
    pending = 0; /* a press the movie's last frames did not take is not carried to the logo */
    start_left = 0;
    return was_cut;
}

int intro_skip_take_stream_end(void) {
    if (!watching || !streaming || !pending) {
        return 0;
    }
    pending = 0;
    cut = 1;
    return 1;
}

int intro_skip_fast_forward(void) {
    return watching && !streaming && pending;
}
