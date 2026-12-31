/*
 * The game's disc image (port/platform/disc.c): a raw .bin (2352-byte
 * sectors, mode 2), the .bin a .cue names, or a 2048-byte .iso. Safe to
 * include from game code.
 */
#ifndef PORT_DISC_H
#define PORT_DISC_H

#ifdef __cplusplus
extern "C" {
#endif

/* opens the image; 0 on success */
int port_disc_open(const char *path);
/* reads sector `lba` (counted from the start of the data track, no 150 lead-in):
 * the 2340 bytes after the sync pattern (header, subheader, data, EDC/ECC), as a
 * mode 2 sector holds them. 0 on success. */
int port_disc_read_raw(unsigned int lba, unsigned char out[2340]);
/* A sector no disc has, the last a CD's clock can name (99:59.74): a data sector of zeros */
#define PORT_DISC_EMPTY_SECTOR 449849u
/* finds a file by its ISO 9660 path ("\ST\COM\FDAT.T;1"): its first sector and size; 0 on success */
int port_disc_find(const char *path, unsigned int *lba, unsigned int *size);

/* The files of a disc: port_disc_find and port_disc_read_raw, or another image's */
typedef struct {
    int (*find)(const char *path, unsigned int *lba, unsigned int *size); /* 0 on success */
    int (*read_raw)(unsigned int lba, unsigned char out[2340]);          /* 0 on success */
} PortDiscFiles;

/* How many sectors the image has (0: none is open) */
unsigned int port_disc_sectors(void);
/* The first sector after the image and what is added to it (port_disc_add) */
unsigned int port_disc_end(void);

/* the image file that is open ("" : none) and its bytes a sector */
const char *port_disc_image(unsigned int *sector_bytes);

/* Called round every read of the image file (port/platform/disc_ahead.c: --disc-log, --slow-disc). NULL: nothing */
typedef struct {
    void (*starts)(unsigned int lba);
    void (*done)(void);
} PortDiscWatch;
void port_disc_watch(const PortDiscWatch *watch);

/* What changes a data sector of the image as it is read (port/platform/disc_fixes.c): its 2048 bytes. NULL: nothing */
typedef void (*PortDiscCorrect)(unsigned int lba, unsigned char data[2048]);
void port_disc_correct(PortDiscCorrect correct);

/* What is put over the disc (port/mods/disc_files.cpp): asked before the image is. NULL: nothing. */
typedef struct {
    /* the file at `path` (as port_disc_find has it) is elsewhere: 1 with its first sector and size, 0: the image's */
    int (*find)(const char *path, unsigned int *lba, unsigned int *size);
    /* sector `lba`, one past the image's last: 1 with *data its 2048 bytes, or *data NULL and *disc_lba the image's
     * sector that is there; 0: there is none */
    int (*sector)(unsigned int lba, const unsigned char **data, unsigned int *disc_lba);
} PortDiscOver;
void port_disc_put_over(const PortDiscOver *over);

/* Another disc's files in place of the image's (port/platform/voice_disc.c), their sectors right after its last. Asked
 * after what is put over the disc. NULL: nothing */
typedef struct {
    unsigned int sectors;
    /* the file at `path` is one of these: 1 with its size and its first sector, from the start of these; 0: it is not */
    int (*find)(const char *path, unsigned int *lba, unsigned int *size);
    /* as port_disc_read_raw, from the start of these */
    int (*read_raw)(unsigned int lba, unsigned char out[2340]);
} PortDiscAddition;
void port_disc_add(const PortDiscAddition *addition);

#ifdef __cplusplus
}
#endif

#endif
