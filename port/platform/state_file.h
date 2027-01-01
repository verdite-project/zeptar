/*
 * The save state file (port/platform/state_file.c), shared by the program and tools/state_tool.c.
 * Host code.
 *
 * A file is a StateHeader, then the body in blocks of up to 4 MiB, each a pair of u32 (the block's
 * size, its packed size) and the block, packed in LZ4's block format, or stored as it is when that
 * is no smaller. The body is a run of sections, each a 16-byte name (zero padded), a u64 size and
 * that many bytes (port/platform/savestate.c, sync_all).
 */
#ifndef PORT_STATE_FILE_H
#define PORT_STATE_FILE_H

#include <stddef.h>
#include <stdint.h>

#define STATE_MAGIC "STSTATE"
#define STATE_VERSION 2
#define STATE_SECTION_NAME 16

typedef struct {
    char magic[8];         /* "STSTATE\0" */
    uint32_t version;      /* STATE_VERSION */
    uint32_t header_size;  /* sizeof(StateHeader) */
    uint64_t build_id;     /* port/platform/savestate.c: a hash of the program's code */
    int64_t time;          /* when it was written, seconds since 1970 */
    uint32_t vblank;       /* the vblank it was taken at (port_vblank_count) */
    uint32_t frames;       /* main-loop frames so far (port_frame_hook_calls) */
    int32_t program;       /* PSX.EXE's program index running (0 STR .. 3 ST .. 5 VS) */
    int32_t area;          /* the area whose overlay is installed, or -1 */
    uint64_t mods;         /* port_mods_fingerprint ^ port_disc_release_mark ^ port_voice_disc_mark: what the game may have read */
    uint64_t body_size;
    uint64_t body_hash;    /* state_hash of the body, unpacked */
} StateHeader;

uint64_t state_hash(uint64_t hash, const void *data, size_t size);
#define STATE_HASH_SEED 0xCBF29CE484222325ull

/* reads only the header: 1 when it is a save state's (any version) */
int state_read_header(const char *path, StateHeader *header);
/* Writes header and body to path (through path.part, replaced at the end, so the old file stays
 * if anything fails); sets header->body_size/body_hash. mods: what the mods keep (mods_part.h), NULL nothing. 1 when
 * written. */
int state_write_file(const char *path, StateHeader *header, const uint8_t *body, size_t size, const char *mods);
/* Reads and unpacks a whole state (any build: the caller checks the build id). NULL, or why it
 * cannot be read; *body is malloc'd. */
const char *state_read_file(const char *path, StateHeader *header, uint8_t **body);

#endif
