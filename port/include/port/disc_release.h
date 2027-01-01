/*
 * The releases of Shadow Tower zeptar plays (port/platform/disc_release.c; docs/DISCS.md). The game always runs our
 * build of the North American program, whatever the disc; a disc brings its data: maps, pictures, words, voices.
 * What a release's data needs of the program is a row of the table there, so a new release is a new row.
 * Safe to include from game code. Main thread.
 */
#ifndef PORT_DISC_RELEASE_H
#define PORT_DISC_RELEASE_H

#include <port/disc.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PORT_LANGUAGE_ENGLISH, PORT_LANGUAGE_JAPANESE } PortLanguage;

/* The XA voices' lengths in the disc's own ST.EXE (the game's xa_stream_lengths): 48 files of 6 channels */
#define PORT_VOICE_FILES 48
#define PORT_VOICE_CHANNELS 6

typedef struct {
    const char *boot;   /* the program its SYSTEM.CNF boots: "SLUS_008.63" */
    const char *serial; /* as its label prints it: "SLUS-00863" */
    const char *region; /* "North America" */
    PortLanguage language;
    /* where its ST.EXE has the voices' lengths, in bytes from the file's start, and their FNV-1a 32; 0: they are the
     * program's own */
    unsigned int voice_lengths_at;
    unsigned int voice_lengths_hash;
    /* where its ST.EXE has Rurufon's palette and picture from the memory card (port/card_icon.h) */
    unsigned int card_palette_at, card_picture_at;
    /* it has the North American publisher's movies: AGETEC.STR, DEMO.STR, the staff roll's pages (STAFF.MIC) */
    int has_publisher_movies;
} PortDiscRelease;

/* The known releases in the table's order; NULL past the end. The first is North America's */
const PortDiscRelease *port_disc_release_at(int index);
/* The release that boots `boot`; NULL when it is none of the table's */
const PortDiscRelease *port_disc_release_by_boot(const char *boot);

/* The program SYSTEM.CNF's text boots ("SLUS_008.63"), into `out`; 0 when it names one */
int port_disc_boot_program(const char *system_cnf, unsigned int size, char *out, unsigned int out_size);
/* The same of a disc's files: 0, -1 without a SYSTEM.CNF, -2 when it names no program */
int port_disc_boot_program_read(const PortDiscFiles *files, char *out, unsigned int out_size);

/* Looks which release the open disc is, once it is opened: 0, or -1 when it is none of the table's */
int port_disc_release_read(void);
/* The open disc's release; North America's before port_disc_release_read, and for a disc it does not know */
const PortDiscRelease *port_disc_release(void);
/* ... from now on `release`, one of the table's (port_disc_release_read; the tests) */
void port_disc_release_use(const PortDiscRelease *release);
/* FNV-1a 32 */
unsigned int port_disc_hash(const unsigned char *bytes, unsigned int size);
/* A number of the open disc's release for what is kept of a running game, which only the same disc can go on with
 * (save states); 0 with North America's */
unsigned int port_disc_release_mark(void);

/* The voices' lengths of `release`, read from its disc's files, in the XA's sectors: 1 when the disc has its own and
 * they are the known ones, 0 when the program's hold (`out` is left alone) */
int port_disc_voice_lengths(const PortDiscFiles *files, const PortDiscRelease *release,
    unsigned int out[PORT_VOICE_FILES][PORT_VOICE_CHANNELS]);

#ifdef __cplusplus
}
#endif

#endif
