/*
 * The game's speed as whole vblanks (docs/GAMEPLAY.md, "Game speed"), from a tick rate R (port/host.h, port_tick_rate:
 * the ticks in 1200 vblanks). A tick is 1200 / R vblanks: 4 at Game Speed 100, three (the PS1's VSync(3)) at 133, a
 * whole number at few others. Ticks can come at a vblank alone, so the fraction is carried: tick k comes at vblank
 * floor(k * 1200 / R) after the first, exact however long it runs (whole numbers, in R-ths of a vblank). What is carried
 * is how long after the tick's vblank its even time lies (0 .. under one vblank): the pictures between the ticks are
 * placed by the even times (docs/M2_HIGHFPS.md).
 *
 * No state but this file's: port/sdk/etc.c drives it, st_tick_clock_test tests it alone.
 */
#ifndef PORT_SDK_TICK_CLOCK_H
#define PORT_SDK_TICK_CLOCK_H

/* held to PORT_TICK_RATE_SLOWEST .. PORT_GAME_SPEED_MAX's rate (port/host.h). A new rate starts with nothing carried */
void tick_clock_set_rate(int ticks_per_1200_vblanks);
/* nothing carried: a program starts, a state is loaded, a menu's frame, a tick that came late */
void tick_clock_reset(void);
/* the next tick: how many vblanks after the last one (2 .. 5; to 16 in slow motion), `last` the vblank the last wait returned at. Nothing is
 * carried over from a wait that was not a tick's */
int tick_clock_next(unsigned int last);
/* what that gave last: the other area's game of a seamless door ticks with the player's, and has no clock of its own */
int tick_clock_last(void);
/* that tick's wait returned at vblank `now` (`late`: past the vblank it was due) */
void tick_clock_arrived(unsigned int now, int late);
/* how long after vblank `now` the even time of the tick that came at it lies, in vblanks (0 .. under 1); 0 when no tick
 * came at `now` */
double tick_clock_fraction(unsigned int now);

/* a menu cursor's blink, a step a tick while the menu draws every vblank: 1 when a step `elapsed` vblanks after the
 * last one is due (and takes it), 0 when it is too soon */
int tick_clock_blink_due(unsigned int elapsed);
void tick_clock_blink_reset(void);

#endif
