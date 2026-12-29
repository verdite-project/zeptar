/* port/platform/disc_ahead.c: the disc image read into the system's file cache on a thread, and the tests' hard disk.
 * Host code. */
#ifndef PORT_DISC_AHEAD_H
#define PORT_DISC_AHEAD_H

/* --disc-ahead, --disc-log, --slow-disc: 1 when argv[*i] was one */
int port_disc_ahead_parse_option(int argc, char **argv, int *i);
const char *port_disc_ahead_usage(void);
/* once the image is open and the options are read */
void port_disc_ahead_start(int headless);

#endif
