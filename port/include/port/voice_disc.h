/*
 * The voice disc (port/platform/voice_disc.c; docs/DISCS.md, "Undub"): a disc of another
 * release whose spoken voices are heard in place of the open disc's, while its words, pictures and everything else stay.
 * Its voices' files (\ST\XA0, \ST\XA1) are added to the open disc (port_disc_add), and the game is given their
 * lengths. Optional: with none, the open disc's own voices are heard. Safe to include
 * from game code. Main thread.
 */
#ifndef PORT_VOICE_DISC_H
#define PORT_VOICE_DISC_H

#include <port/disc_release.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opens the voice disc at `path` and has its voices heard from now on. After port_disc_release_read, before the mods and
 * the game read the disc. 0 on success; else -1 and why, in a sentence for the player, and the disc's own are heard */
int port_voice_disc_open(const char *path, char *why, unsigned int why_size);
/* None any more */
void port_voice_disc_close(void);
/* The voice disc's release; NULL: there is none */
const PortDiscRelease *port_voice_disc_release(void);

/* The lengths of the voices heard, in the XA's sectors: 1 with them in `out`, 0 when the program's hold */
int port_voice_lengths(unsigned int out[PORT_VOICE_FILES][PORT_VOICE_CHANNELS]);
/* A number for what is kept of a running game (as port_disc_release_mark): which voices it has; 0 without a voice disc */
unsigned int port_voice_disc_mark(void);

/* The voice disc remembered for the next start (voice_disc.txt beside disc.txt, port/disc_check.h), into `out`: 0 when
 * there is one */
int port_voice_disc_remembered(char *out, unsigned int size);
/* `path` remembered, NULL: none any more; 0 when done */
int port_voice_disc_remember(const char *path);

#ifdef __cplusplus
}
#endif

#endif
