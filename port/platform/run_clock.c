/* The host's clock, or a fuzz run's simulated one (port/include/port/run_clock.h). */
#include <port/run_clock.h>

#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define SIMULATED_TIME 1000000000 /* where the simulated clock starts: seconds since 1970 */

static int simulated;
static uint64_t simulated_vblanks;

double port_run_seconds(void) {
    if (simulated) {
        return (double)simulated_vblanks / 60.0;
    }
#ifdef _WIN32
    return (double)GetTickCount64() / 1000.0;
#else
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}

int64_t port_run_time(void) {
    return simulated ? SIMULATED_TIME + (int64_t)(simulated_vblanks / 60) : (int64_t)time(NULL);
}

void port_run_clock_simulate(uint64_t vblanks) {
    simulated = 1;
    simulated_vblanks = vblanks;
}

int port_run_clock_simulated(void) {
    return simulated;
}
