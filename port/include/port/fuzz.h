/*
 * The random player (port/platform/fuzz.c, docs/FUZZING.md): --fuzz SEED plays the game headless with keys, the mouse
 * and a controller, and now and then does what the menus and cheats can (a teleport, a setting, a quick save), to find
 * what makes it crash or hang. The seed decides everything, and each thing done is written to a file first, so a run
 * repeats exactly: from the seed, or from the file (--fuzz-replay).
 *
 * The file is --kbm-events' (docs/CONTROLS.md) with one more line, `<tick> do WHAT ARGUMENTS`. A tick is one reading of
 * the events: a vblank, or a picture of a menu that holds the game. It never goes back, unlike the vblank count, which a
 * loaded save state sets. Host code.
 */
#ifndef PORT_FUZZ_H
#define PORT_FUZZ_H

#ifdef __cplusplus
extern "C" {
#endif

/* a run of --fuzz or --fuzz-replay */
int port_fuzz_running(void);
/* before the events of this tick are read: the ticks counted, the checks, and --fuzz's next presses */
void port_fuzz_tick(void);
unsigned int port_fuzz_ticks(void);
/* does a `do` line's: "teleport 4 2". 0, or -1 when it cannot be read */
int port_fuzz_do(const char *what);

/* --fuzz SEED, --fuzz-ticks N, --fuzz-file FILE, --fuzz-replay FILE, --fuzz-requests PERCENT, --fuzz-hang SECONDS */
int port_fuzz_parse_option(int argc, char **argv, int *i);
const char *port_fuzz_usage(void);
/* once the options are read, before the controls start; exits when a file cannot be used */
void port_fuzz_start(void);

#ifdef __cplusplus
}
#endif

#endif
