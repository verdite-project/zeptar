/*
 * One disc image file (port/platform/disc_image.c): a raw .bin (2352-byte sectors, mode 2), the .bin a .cue names, or
 * a 2048-byte .iso, and the files its ISO 9660 folders name. The game's disc (port/disc.h) is one, the voice disc
 * (port/voice_disc.h) another. No state of its own.
 */
#ifndef PORT_DISC_IMAGE_H
#define PORT_DISC_IMAGE_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    FILE *file;                /* NULL: none is open */
    unsigned int sector_bytes; /* 2352 or 2048 */
    unsigned int sectors;
    char path[1024];           /* of the file read: the .bin when a .cue was given */
} PortDiscImage;

/* Opens the image at `path` in `image` (closing what it had); 0 on success, else none is open */
int port_disc_image_open(PortDiscImage *image, const char *path);
void port_disc_image_close(PortDiscImage *image);

/* Reads sector `lba` (from the start of the data track, no 150 lead-in): the 2340 bytes after the sync pattern
 * (header, subheader, data, EDC/ECC). An .iso has only the data: the rest is made up around it. 0 on success */
int port_disc_image_read(PortDiscImage *image, unsigned int lba, unsigned char out[2340]);
/* A data sector's 2340 bytes with nothing in it: a form 1 header and subheader */
void port_disc_empty_data_sector(unsigned char out[2340]);

/* A disc's sectors, as its folders are read from: `read` gives sector `lba` for `disc`, 0 on success */
typedef struct {
    int (*read)(void *disc, unsigned int lba, unsigned char out[2340]);
    void *disc;
} PortDiscSectors;
/* A file or a folder by its ISO 9660 path ("\ST\COM\FDAT.T;1"): its first sector and size; 0 on success */
int port_iso_find(const PortDiscSectors *sectors, const char *path, unsigned int *lba, unsigned int *size);
/* The sectors from the first file's in the folder at `path` to the last one's; 0 on success, -1 with no files there */
int port_iso_folder_extent(const PortDiscSectors *sectors, const char *path, unsigned int *first, unsigned int *end);

#ifdef __cplusplus
}
#endif

#endif
