/*
 * Is it the disc the game plays (port/platform/disc_check.c): the image opened with the game's own reader
 * (port/disc.h), its SYSTEM.CNF read and its BOOT line's program looked up in the releases the port plays
 * (port/disc_release.h), and the game's data archive (ST\COM\FDAT.T) found on it. The launcher asks through
 * `zeptar --check-disc PATH` (docs/LAUNCHER.md). Host code.
 *
 * And the disc remembered for the next start: the one --check-disc last accepted, kept in disc.txt in the data
 * folder (port/platform/data_dir.h), which the game plays when it is given no --disc or ST_DISC.
 */
#ifndef PORT_DISC_CHECK_H
#define PORT_DISC_CHECK_H

#include <stddef.h>

#include <port/disc_release.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0 when `path` is the disc the game plays; else -1 and why, in a sentence for the player, in `why`. Opens the image
 * as the game does (port_disc_open), so the check leaves it open: call it before the game opens its own. */
int port_disc_check(const char *path, char *why, size_t why_size);

/* The first half of that, for any image the player gives: 0 when the file at `path` is there and of a kind to open */
int port_disc_check_file(const char *path, char *why, size_t why_size);
/* The sentence for an image at `path` that port_disc_image_open refused */
const char *port_disc_unreadable(const char *path);
/* The release a disc with these files is; NULL, and why, when it is none that is played */
const PortDiscRelease *port_disc_check_release(const PortDiscFiles *files, char *why, size_t why_size);

/* The remembered disc (disc.txt), into `out`; 0 when there is one */
int port_disc_remembered(char *out, size_t size);
/* `path` remembered for the next start; 0 when written */
int port_disc_remember(const char *path);
/* The same of the file `name` in the data folder, a path in it: what else is remembered (port/voice_disc.h) */
int port_disc_path_remembered(const char *name, char *out, size_t size);
/* ... `path` NULL: the file removed */
int port_disc_path_remember(const char *name, const char *path);

#ifdef __cplusplus
}
#endif

#endif
