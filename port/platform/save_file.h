/* port/platform/save_file.c: the save files (quick saves, manual saves) and their thumbnails. Host code. */
#ifndef PORT_SAVE_FILE_H
#define PORT_SAVE_FILE_H

#include <stddef.h>
#include <stdint.h>

#include <port/quicksave.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SAVE_FILE_MAGIC "STQUICK"
#define SAVE_FILE_VERSION 2 /* 1: the header without kind (every version 1 file is a quick save) */
#define SAVE_FILE_IMAGE_MAX 0x4000

enum { SAVE_KIND_QUICK = 0, SAVE_KIND_MANUAL = 1 };

/* The PC header in front of the StSaveData image of a quick save (.stquick) and of a manual save (.stsave). A version
 * 1 header ends before `kind` (its header_size says so). */
typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t header_size;
    uint32_t image_size;
    uint32_t vblank;   /* (a quick save) its exact state's StateHeader.vblank (the count after this vblank) */
    int64_t time;      /* when it was written (time(NULL)); with vblank a quick save's stamp */
    uint64_t build_id; /* the build that wrote it (for information: any build loads it) */
    PortQuickInfo info;
    uint32_t kind;     /* SAVE_KIND_ */
    uint32_t image_hash; /* of the image, as the card's file list has a sum of each save (0: not kept, a file from before) */
    uint32_t reserved[2];
} SaveFileHeader;

/* the header (version 1 or 2: a version 1 one comes back as kind quick) and, with image, the image (at most max
 * bytes); 1 when it reads, 0 also when the image is not the one that was written (its hash): the game takes a save's
 * item ids, area and places as they are */
int save_file_read(const char *path, SaveFileHeader *h, void *image, size_t max);
/* a new header of this kind and build for an image of `size` bytes (time now, vblank 0) */
void save_file_header(SaveFileHeader *h, int kind, int size, const PortQuickInfo *info, uint64_t build_id);
/* the header (with the image's hash) and image, then what the mods keep (mods_part.h; NULL: nothing), into path
 * (through path.part, then renamed); 1 when written */
int save_file_write(const char *path, const SaveFileHeader *h, const void *image, const char *mods);
/* <path without its .stquick or .stsave>.<ext> (ext without the dot: "ststate", "stamap", "stthumb") */
void save_file_sidecar(char *out, size_t size, const char *path, const char *ext);

/* What a save's image says about itself (StSaveData's fields, retail's layout) */
typedef struct {
    int area;             /* loaded_ids[0] */
    int play_seconds;
    int hp, mp;
    int sp_total, kills, items;
    int cleared;          /* the game was finished in it (or before it) */
    int plus;             /* which New Game+ it is, 0 none */
} SaveFileFacts;
void save_file_facts(const void *image, size_t size, SaveFileFacts *out);

/* ---- Thumbnails (.stthumb): a 16-byte header (magic "STTHUMB", width, height as 16-bit numbers, then 4 bytes 0),
 * then width x height RGBA8 pixels, rows top first ---- */
#define THUMB_W 256
#define THUMB_H 144
/* the last picture presented in play, into the thumbnail kept (port/render/render.c's render_thumbnail); 1 when
 * taken (a picture that is all but black is not kept: the thumbnail is then none) */
int save_thumb_capture(void);
/* the kept thumbnail written to path (none kept: an old file there removed); 1 when written */
int save_thumb_write(const char *path);
/* the kept thumbnail's pixels (rows top first; until the next capture) and size; NULL: none is kept */
const unsigned char *save_thumb_kept(int *w, int *h);
/* the kept thumbnail let go of (it was a save's) */
void save_thumb_forget(void);
/* a thumbnail file's pixels (malloc'd, rows top first) and size; NULL when it does not read */
unsigned char *save_thumb_read(const char *path, int *w, int *h);

#ifdef __cplusplus
}
#endif

#endif
