/*
 * The host's clock for what has an effect on the run: how long a key's request waits, a save's time. The real one, but
 * in a fuzz run (port/include/port/fuzz.h) a simulated one that goes on by a vblank a vblank, so that a run repeats
 * exactly however fast the computer is. Host code.
 */
#ifndef PORT_RUN_CLOCK_H
#define PORT_RUN_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

double port_run_seconds(void); /* goes up steadily, from any start */
int64_t port_run_time(void);   /* time(NULL): seconds since 1970 */

/* from now on simulated, `vblanks` (60 a second) after its start */
void port_run_clock_simulate(uint64_t vblanks);
int port_run_clock_simulated(void);

#ifdef __cplusplus
}
#endif

#endif
