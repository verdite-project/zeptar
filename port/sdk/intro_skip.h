/*
 * The movies' skip (intro_skip.c): a new START, CROSS (Confirm) or CIRCLE (Back) press while STR.EXE runs ends the
 * movie playing (AGETEC.STR, OPEN.STR) or passes the FromSoftware logo at once, and is START for the opening text
 * (OPTXT.EXE) and the ending (END.EXE). Host code with no
 * dependencies, so it is tested on its own (port/sdk/tests/test_intro_skip.c). Main thread.
 */
#ifndef PORT_INTRO_SKIP_H
#define PORT_INTRO_SKIP_H

/* the buttons that skip, active high in LIBPAD's bit order: START (bit 3), CIRCLE (bit 13) and
 * CROSS (bit 14) */
#define INTRO_SKIP_BUTTONS ((1u << 3) | (1u << 13) | (1u << 14))

/* a program starts (PSX.EXE's index: 0 is STR.EXE); a skip not yet taken is dropped, and the skip buttons held are
 * kept from it until released */
void intro_skip_program(int program);
/* one vblank's pad 1 buttons (active high) from the player; gives those the game sees, without a
 * skip press until it is released */
unsigned int intro_skip_buttons(unsigned int held);
/* StSetRing and StUnSetRing: a movie's stream starts or stops */
void intro_skip_stream_set(void);
/* ... the latter nonzero when a skip ended it, in the middle of its picture */
int intro_skip_stream_unset(void);
/* the disc has not the movie that comes next: another plays in its place, and ends with its first picture */
void intro_skip_absent_movie(void);
/* StGetNext hands out a frame: nonzero (once per skip) when it is to be the movie's last */
int intro_skip_take_stream_end(void);
/* VSync: nonzero while a skip between movies is passing (the wait returns at once) */
int intro_skip_fast_forward(void);

#endif
