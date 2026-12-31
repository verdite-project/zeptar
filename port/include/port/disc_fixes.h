/*
 * What the North American release corrected in the discs' data, made to a disc of another release as it is read
 * (port/platform/disc_fixes.c; docs/DISCS.md): a few bytes each, never words, pictures or sound. A fix is made only
 * where the disc has exactly the bytes it expects, so a disc changed by hand is played as it is. Mods come over it
 * (port/mods). Main thread.
 */
#ifndef PORT_DISC_FIXES_H
#define PORT_DISC_FIXES_H

#include <port/disc_release.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A word (little-endian, as the PS1 reads it) at `offset` of member `member` of an archive (.T) */
typedef struct {
    const char *archive; /* "\\ST\\COM\\FDAT.T" */
    unsigned int member, offset;
    unsigned int was, now;
} PortDiscFix;

/* The fixes of a release, `*count` of them */
const PortDiscFix *port_disc_fixes_of(const PortDiscRelease *release, int *count);

/* Finds the places of the open disc's fixes and has them made from here on; how many (-1: an archive is not there, and
 * none is made) */
int port_disc_fixes_start(void);

#ifdef __cplusplus
}
#endif

#endif
