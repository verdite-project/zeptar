/*
 * The memory card (LIBAPI's card calls and the BIOS file calls on "bu00:").
 *
 * Each slot holds a card when it has an image file: slot 1 (port 0, "bu00:",
 * channel 0x00) from --card FILE, slot 2 (port 1, "bu10:", channel 0x10) from
 * --card2 FILE (port/platform/main.c: with a window card1.mcd and card2.mcd in
 * the data folder by default). An empty slot answers every card access with a
 * time-out event, and the file calls on it fail.
 *
 * A card's contents are its FILE, a raw 128 KiB image as PCSX-Redux keeps its
 * .mcd files. The image is read at the first call on its slot (a missing file
 * becomes a freshly formatted card) and every change is written back to FILE
 * at once. The layout is the PS1's:
 * - 16 blocks of 8 KiB, each 64 frames of 128 bytes. Block 0 is the directory,
 *   blocks 1-15 hold the files' data;
 * - block 0, frame 0: the header, "MC" and zeros; frames 1-15: one directory
 *   frame per data block (DIR_*); frames 16-35: the broken-frame list (none
 *   broken: frame number FFFFFFFFh); frame 63: the write-test frame, a copy of
 *   the header. The last byte of the header and of each directory and broken-
 *   frame entry is the XOR of its other 127 bytes;
 * - a directory frame: u32 state, u32 file size in bytes (in a file's first
 *   block), u16 the next block of the file minus 1 (FFFFh: none), the name
 *   (at most 20 characters, zero-terminated), all little-endian.
 * A file of n blocks takes the n lowest free blocks, linked in that order.
 *
 * The card calls finish at once, with their events delivered before they
 * return (their timing is not modelled).
 */
#include <kf/lib/null.h>
/* before psyq/kernel.h, whose `format` macro (the BIOS call) would rename port_log's attribute */
#include <port/host.h>
#include <psyq/kernel.h>
#include <port/replay.h>
#include <port/stubs.h>
#include <port/savestate.h>

void port_event_deliver(unsigned long desc, long spec);

#define CARD_SIZE 0x20000
#define BLOCK_SIZE 0x2000
#define FRAME_SIZE 128
#define BLOCKS 16
#define NAME_MAX_LEN 20

/* a directory frame's state (its low byte; the other three are zero) */
#define DIR_FIRST 0x51 /* a file's first block */
#define DIR_MIDDLE 0x52
#define DIR_LAST 0x53
#define DIR_FREE 0xa0 /* never used, or formatted */
/* DIR_DELETED_FIRST/MIDDLE/LAST 0xa1-0xa3: a deleted file's blocks, free again but still readable */
#define DIR_DELETED 0xa0 /* (state & 0xf0) == 0xa0: the block is free */
#define NEXT_NONE 0xffff

#define DIR_OFF_STATE 0x00
#define DIR_OFF_SIZE 0x04
#define DIR_OFF_NEXT 0x08
#define DIR_OFF_NAME 0x0a

#define FD_BASE 2 /* 0 and 1 are the BIOS's tty */
#define MAX_FILES 4
#define SLOTS 2

typedef struct {
    unsigned char image[CARD_SIZE];
    int slot;  /* 0 or 1: the port, and port_options.card_paths' index */
    int state; /* 0: not read yet; 1: the card is in the slot; -1: there is none */
    /* the "directory unread" flag: set when the card is inserted (here, when the image is read), cleared by any
     * write to it, _card_clear's included. While it is set _card_info reports EvSpNEW. */
    int new_dir;
} Card;

static Card cards[SLOTS] = {{.slot = 0}, {.slot = 1}};

typedef struct {
    int open;
    Card *card;
    int head; /* the first block (1-15) */
    unsigned int size; /* bytes */
    unsigned int pos;
} CardFile;

static CardFile card_files[MAX_FILES];

/* The automap's card sidecars (port/include/port/automap.h, docs/AUTOMAP.md "Where the fog is kept"): which
 * card and file's save data (StSaveData, 7560 bytes after the 0x200-byte CardHeader: card_load_game, card_save_game) was
 * last read or written. Only noted here, on the game's stack (a few stores, no call); the automap's poll takes it
 * on the host's stack once the file is closed. Host bookkeeping, not in a state. */
#define SAVE_DATA_AT 0x200
#define SAVE_DATA_SIZE 7560
static Card *save_event_card;
static int save_event_head;  /* the file's first block (0: none) */
static int save_event_wrote; /* the data was written (a save; the game reads frames back to check them) */

/* firstfile's search, which nextfile continues */
static char search_pattern[NAME_MAX_LEN + 1];
static int search_slot; /* the card searched */
static int search_next; /* the next block to look at */

/* no card is given in either slot: the card calls are stubs (logged once with -v) */
static int no_cards(void) {
    return port_options.card_paths[0] == NULL && port_options.card_paths[1] == NULL;
}

static unsigned char *dir_frame(Card *c, int block) {
    return &c->image[block * FRAME_SIZE];
}

static unsigned int get32(const unsigned char *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

static void put32(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16), p[3] = (unsigned char)(v >> 24);
}

/* the XOR of a frame's first 127 bytes into its last */
static void frame_checksum(unsigned char *frame) {
    unsigned char x = 0;
    int i;

    for (i = 0; i < FRAME_SIZE - 1; i++) {
        x ^= frame[i];
    }
    frame[FRAME_SIZE - 1] = x;
}

/* writes bytes [offset, offset + size) of the image back to the card's file */
static int card_flush(Card *c, unsigned int offset, unsigned int size) {
    return port_card_file_write(c->slot, offset, &c->image[offset], size);
}

static int card_flush_frame(Card *c, int block) {
    return card_flush(c, (unsigned int)(block * FRAME_SIZE), FRAME_SIZE);
}

static void card_format_image(Card *c) {
    unsigned char *f;
    int i;

    memset(c->image, 0, BLOCK_SIZE); /* the data blocks keep what they held, as on the PS1 */
    c->image[0] = 'M';
    c->image[1] = 'C';
    frame_checksum(c->image);
    for (i = 1; i < BLOCKS; i++) {
        f = dir_frame(c, i);
        f[DIR_OFF_STATE] = DIR_FREE;
        f[DIR_OFF_NEXT] = f[DIR_OFF_NEXT + 1] = 0xff;
        frame_checksum(f);
    }
    for (i = 16; i < 36; i++) {
        f = dir_frame(c, i);
        put32(f, 0xffffffff);
        f[DIR_OFF_NEXT] = f[DIR_OFF_NEXT + 1] = 0xff;
        frame_checksum(f);
    }
    memcpy(dir_frame(c, 63), c->image, FRAME_SIZE);
}

static int card_formatted(Card *c) {
    return c->image[0] == 'M' && c->image[1] == 'C';
}

/* The card in `slot` (0 or 1), or NULL when the slot is empty: the first call on a slot reads (or creates) its
 * image file */
static Card *card_in(int slot) {
    Card *c;
    const char *path;
    int r;

    if (slot < 0 || slot >= SLOTS) {
        return NULL;
    }
    c = &cards[slot];
    if (c->state == 0) {
        c->state = -1;
        path = port_options.card_paths[slot];
        if (path == NULL) {
            return NULL;
        }
        r = port_card_file_read(slot, c->image, CARD_SIZE);
        if (r == 0) {
            memset(c->image, 0, CARD_SIZE);
            card_format_image(c);
            if (card_flush(c, 0, CARD_SIZE) != 0) {
                return NULL;
            }
            port_log("[card] %s: created a formatted card\n", path);
        } else if (r < 0) {
            port_log("[card] slot %d stays empty\n", slot + 1);
            return NULL;
        }
        c->state = 1;
        c->new_dir = 1;
    }
    return c->state == 1 ? c : NULL;
}

/* the card of a channel (_card_info and the others: port << 4), or NULL */
static Card *card_of_chan(long chan) {
    return chan == 0x00 ? card_in(0) : chan == 0x10 ? card_in(1) : NULL;
}

static void card_events(long spec) {
    port_event_deliver(SwCARD, spec);
    port_event_deliver(HwCARD, spec);
}

static void no_card(void) {
    card_events(EvSpTIMOUT);
}

/* The card a "buP0:" device names (P the port, 0 or 1), or NULL when the slot is empty. The BIOS names the device
 * "bu", then the port and the multitap slot. */
static Card *card_of_device(const char *path) {
    if (path == NULL || path[0] != 'b' || path[1] != 'u' || (path[2] != '0' && path[2] != '1') || path[3] != '0'
        || path[4] != ':') {
        return NULL;
    }
    return card_in(path[2] - '0');
}

/* The file name in a "buP0:NAME" path when it is for a formatted card (*card), else NULL. */
static const char *card_file_name(const char *path, Card **card) {
    Card *c = card_of_device(path);

    if (c == NULL || !card_formatted(c)) {
        return NULL;
    }
    *card = c;
    return path + 5;
}

static unsigned int dir_state(Card *c, int block) {
    return get32(dir_frame(c, block) + DIR_OFF_STATE);
}

static int dir_next(Card *c, int block) {
    const unsigned char *f = dir_frame(c, block);
    unsigned int next = f[DIR_OFF_NEXT] | f[DIR_OFF_NEXT + 1] << 8;

    return next == NEXT_NONE || next >= BLOCKS - 1 ? -1 : (int)next + 1;
}

/* a directory name against a name the game gives: exact, up to NAME_MAX_LEN characters */
static int name_equal(const unsigned char *dir_name, const char *name) {
    int i;

    for (i = 0; i < NAME_MAX_LEN; i++) {
        if (dir_name[i] != (unsigned char)name[i]) {
            return 0;
        }
        if (name[i] == '\0') {
            return 1;
        }
    }
    return name[i] == '\0';
}

/* The BIOS's wildcards: '?' takes any one character, '*' takes the rest of the name. */
static int name_match(const unsigned char *dir_name, const char *pattern) {
    int i;

    for (i = 0; i < NAME_MAX_LEN; i++) {
        if (pattern[i] == '*') {
            return 1;
        }
        if (pattern[i] == '\0') {
            return dir_name[i] == '\0';
        }
        if (pattern[i] == '?' ? dir_name[i] == '\0' : dir_name[i] != (unsigned char)pattern[i]) {
            return 0;
        }
    }
    return 1;
}

/* the first block of the file `name`, or -1 */
static int find_file(Card *c, const char *name) {
    int b;

    for (b = 1; b < BLOCKS; b++) {
        if (dir_state(c, b) == DIR_FIRST && name_equal(dir_frame(c, b) + DIR_OFF_NAME, name)) {
            return b;
        }
    }
    return -1;
}

/* the image offset of byte `pos` of the file starting at block `head`, or -1 past its chain */
static int file_offset(Card *c, int head, unsigned int pos) {
    int b = head;
    unsigned int n;

    for (n = pos / BLOCK_SIZE; n > 0 && b > 0; n--) {
        b = dir_next(c, b);
    }
    return b > 0 ? (int)(b * BLOCK_SIZE + pos % BLOCK_SIZE) : -1;
}

static CardFile *file_of(long fd) {
    long i = fd - FD_BASE;

    return i >= 0 && i < MAX_FILES && card_files[i].open ? &card_files[i] : NULL;
}

/* creates `name` with `blocks` blocks in the lowest free ones; 0, or -1 when it exists, there is
 * no room or the name is too long */
static int create_file(Card *c, const char *name, int blocks) {
    int free_blocks[BLOCKS];
    int n = 0;
    int b, i, len;
    unsigned char *f;

    for (len = 0; name[len] != '\0'; len++) {
        if (len == NAME_MAX_LEN) {
            return -1;
        }
    }
    if (len == 0 || find_file(c, name) >= 0) {
        return -1;
    }
    for (b = 1; b < BLOCKS && n < blocks; b++) {
        if ((dir_state(c, b) & 0xf0) == DIR_DELETED) {
            free_blocks[n++] = b;
        }
    }
    if (n < blocks) {
        return -1;
    }
    for (i = 0; i < blocks; i++) {
        f = dir_frame(c, free_blocks[i]);
        memset(f, 0, FRAME_SIZE);
        put32(f + DIR_OFF_STATE, i == 0 ? DIR_FIRST : i == blocks - 1 ? DIR_LAST : DIR_MIDDLE);
        if (i == 0) {
            put32(f + DIR_OFF_SIZE, (unsigned int)blocks * BLOCK_SIZE);
            memcpy(f + DIR_OFF_NAME, name, (unsigned int)len);
        }
        if (i == blocks - 1) {
            f[DIR_OFF_NEXT] = f[DIR_OFF_NEXT + 1] = 0xff;
        } else {
            f[DIR_OFF_NEXT] = (unsigned char)(free_blocks[i + 1] - 1);
        }
        frame_checksum(f);
        if (card_flush_frame(c, free_blocks[i]) != 0) {
            return -1;
        }
    }
    c->new_dir = 0;
    return 0;
}

void InitCARD(long pad_enable) {
    (void)pad_enable;
    PORT_STUB();
}

long StartCARD(void) {
    PORT_STUB();
    return 1;
}

void _bu_init(void) {
    port_timing_main('K', "_bu_init", 0);
    PORT_STUB();
}

/*
 * _card_info: is there a card in `chan`? The game waits for the SwCARD event
 * (card_probe, decomp src/game/save/card.c:250-270): EvSpIOE is status 0 (a
 * card), EvSpNEW status 1 (a card not seen before), EvSpTIMOUT and EvSpERROR
 * retry and then status 2 (none).
 *
 * The PS1 reports EvSpNEW while the card's "directory unread" flag is set: from
 * insertion (here: from the image's first read) until the first write to the
 * card. This port does the same. It suits the game: the first probe of each
 * card screen is card_probe(port, 1) (card_screen.c:49; VS card.c:966), which
 * takes EvSpNEW as status 1 and then calls _card_clear, whose write clears the
 * flag, and _card_load, whose EvSpIOE leaves status 0. Every later probe
 * (card_check_inserted, card.c:310-314, which reads status 1 as "card
 * switched") then sees EvSpIOE, as on the PS1.
 */
static long _card_info_card(long chan) {
    Card *c;

    if (no_cards()) {
        PORT_STUB();
        no_card();
        return 1;
    }
    if ((c = card_of_chan(chan)) == NULL) {
        no_card();
        return 1;
    }
    card_events(c->new_dir ? EvSpNEW : EvSpIOE);
    return 1;
}

/*
 * _card_load: reads the card's directory into the BIOS. EvSpIOE on a formatted
 * card; EvSpNEW when it is not formatted, which card_probe (card.c:292-296)
 * makes status 3 and card_screen.c:50 offers to format.
 */
static long _card_load_card(long chan) {
    Card *c;

    if (no_cards()) {
        PORT_STUB();
        no_card();
        return 1;
    }
    if ((c = card_of_chan(chan)) == NULL) {
        no_card();
        return 1;
    }
    card_events(card_formatted(c) ? EvSpIOE : EvSpNEW);
    return 1;
}

/*
 * _card_clear: writes the card's frame 63 (0x3f) to clear its "directory
 * unread" flag; the game waits for HwCARD EvSpIOE (card.c:273-278). The BIOS
 * writes the frame zero-filled (psx-spx). (PCSX-Redux's OpenBIOS writes a buffer that
 * also holds 0x02 at byte 0x60 and 0xff at 0x68; nothing reads the frame.)
 */
static long _card_clear_card(long chan) {
    Card *c;

    if (no_cards()) {
        PORT_STUB();
        no_card();
        return 1;
    }
    if ((c = card_of_chan(chan)) == NULL) {
        no_card();
        return 1;
    }
    memset(dir_frame(c, 63), 0, FRAME_SIZE);
    if (card_flush_frame(c, 63) != 0) {
        card_events(EvSpERROR);
        return 1;
    }
    c->new_dir = 0;
    card_events(EvSpIOE);
    return 1;
}

/*
 * open: an existing file by its exact name, or with O_CREAT a new one of
 * (mode >> 16) blocks (the BIOS fails it when the name exists or the card has
 * no room). Any open file can be read and written, whatever the mode: the game
 * reads through O_WRONLY (card_load_game).
 */
static long psx_open_card(char *name, unsigned long mode) {
    const char *file;
    Card *c;
    int i, head, blocks;

    if (no_cards()) {
        PORT_STUB();
        return -1;
    }
    file = card_file_name(name, &c);
    if (file == NULL) {
        return -1;
    }
    i = 0;
    while (i < MAX_FILES && card_files[i].open) {
        i++;
    }
    if (i == MAX_FILES) {
        return -1;
    }
    if (mode & O_CREAT) {
        blocks = (int)((mode >> 16) & 0xffff);
        if (blocks == 0) {
            blocks = 1;
        }
        if (create_file(c, file, blocks) != 0) {
            return -1;
        }
    }
    head = find_file(c, file);
    if (head < 0) {
        return -1;
    }
    card_files[i].open = 1;
    card_files[i].card = c;
    card_files[i].head = head;
    card_files[i].size = get32(dir_frame(c, head) + DIR_OFF_SIZE);
    card_files[i].pos = 0;
    return FD_BASE + i;
}

static long psx_close_card(long fd) {
    CardFile *cf;

    if (no_cards()) {
        PORT_STUB();
        return -1;
    }
    cf = file_of(fd);
    if (cf == NULL) {
        return -1;
    }
    cf->open = 0;
    return fd;
}

/* read and write: whole 128-byte frames at a frame-aligned position, as the BIOS requires on the
 * card; they stop at the end of the file and return the bytes moved */
static long card_transfer(long fd, void *buf, long n, int writing) {
    CardFile *cf = file_of(fd);
    unsigned char *p = buf;
    long done = 0;
    int offset;
    Card *c;

    if (cf == NULL || n < 0 || n % FRAME_SIZE != 0 || cf->pos % FRAME_SIZE != 0) {
        return -1;
    }
    c = cf->card;
    while (done < n && cf->pos < cf->size) {
        offset = file_offset(c, cf->head, cf->pos);
        if (offset < 0) {
            return -1;
        }
        if (cf->pos + FRAME_SIZE > SAVE_DATA_AT && cf->pos < SAVE_DATA_AT + SAVE_DATA_SIZE) {
            int same = save_event_card == c && save_event_head == cf->head;

            save_event_wrote = same ? save_event_wrote | writing : writing;
            save_event_card = c;
            save_event_head = cf->head;
        }
        if (writing) {
            memcpy(&c->image[offset], p + done, FRAME_SIZE);
            c->new_dir = 0;
            if (card_flush(c, (unsigned int)offset, FRAME_SIZE) != 0) {
                return -1;
            }
        } else {
            memcpy(p + done, &c->image[offset], FRAME_SIZE);
        }
        done += FRAME_SIZE;
        cf->pos += FRAME_SIZE;
    }
    return done;
}

static long psx_read_card(long fd, void *buf, long n) {
    if (no_cards()) {
        PORT_STUB();
        return -1;
    }
    return card_transfer(fd, buf, n, 0);
}

static long psx_write_card(long fd, void *buf, long n) {
    if (no_cards()) {
        PORT_STUB();
        return -1;
    }
    return card_transfer(fd, buf, n, 1);
}

/* SEEK_SET (0) and SEEK_CUR (1); the BIOS has no SEEK_END */
static long psx_lseek_card(long fd, long offset, long whence) {
    CardFile *cf;
    long pos;

    if (no_cards()) {
        PORT_STUB();
        return -1;
    }
    cf = file_of(fd);
    if (cf == NULL || (whence != 0 && whence != 1)) {
        return -1;
    }
    pos = whence == 0 ? offset : (long)cf->pos + offset;
    if (pos < 0 || (unsigned long)pos > cf->size) {
        return -1;
    }
    cf->pos = (unsigned int)pos;
    return pos;
}

/* 1 when the card is formatted, else 0 (card_format, card.c:3653) */
static long psx_format_card(char *fs) {
    Card *c;
    int i;

    if (no_cards()) {
        PORT_STUB();
        return 0;
    }
    if ((c = card_of_device(fs)) == NULL) {
        return 0;
    }
    for (i = 0; i < MAX_FILES; i++) {
        if (card_files[i].card == c) {
            memset(&card_files[i], 0, sizeof(card_files[i]));
        }
    }
    card_format_image(c);
    c->new_dir = 0;
    return card_flush(c, 0, BLOCK_SIZE) == 0 ? 1 : 0;
}

long psx_cd(char *path) {
    (void)path;
    PORT_STUB();
    return 0;
}

/* fills `dir` from the first file matching the search at or after block search_next */
static struct DIRENTRY *search(struct DIRENTRY *dir) {
    Card *c = card_in(search_slot);
    const unsigned char *f;
    int b, i;

    for (b = c != NULL ? search_next : BLOCKS; b < BLOCKS; b++) {
        f = dir_frame(c, b);
        if (dir_state(c, b) != DIR_FIRST || !name_match(f + DIR_OFF_NAME, search_pattern)) {
            continue;
        }
        search_next = b + 1;
        memset(dir, 0, sizeof(*dir));
        for (i = 0; i < NAME_MAX_LEN && f[DIR_OFF_NAME + i] != '\0'; i++) {
            dir->name[i] = (char)f[DIR_OFF_NAME + i];
        }
        dir->attr = (int)(dir_state(c, b) & 0xf0);
        dir->size = (int)get32(f + DIR_OFF_SIZE);
        dir->next = NULL;
        dir->head = b;
        return dir;
    }
    search_next = BLOCKS;
    return NULL;
}

/* firstfile("bu00:PATTERN"): the first file matching PATTERN, NULL when none does */
static struct DIRENTRY *psx_firstfile_card(char *name, struct DIRENTRY *dir) {
    const char *pattern;
    Card *c;
    int i;

    if (no_cards()) {
        PORT_STUB();
        return NULL;
    }
    search_next = BLOCKS;
    pattern = card_file_name(name, &c);
    if (pattern == NULL) {
        return NULL;
    }
    search_slot = c->slot;
    for (i = 0; i < NAME_MAX_LEN && pattern[i] != '\0'; i++) {
        search_pattern[i] = pattern[i];
    }
    search_pattern[i] = '\0';
    search_next = 1;
    return search(dir);
}

static struct DIRENTRY *psx_nextfile_card(struct DIRENTRY *dir) {
    if (no_cards()) {
        PORT_STUB();
        return NULL;
    }
    return search(dir);
}

/* delete: marks the file's blocks deleted (0xa1-0xa3), free for new files; 1 done, 0 failed */
long psx_delete(char *name) {
    const char *file;
    unsigned char *f;
    Card *c;
    int b, n;

    if (no_cards()) {
        PORT_STUB();
        return 0;
    }
    file = card_file_name(name, &c);
    if (file == NULL || (b = find_file(c, file)) < 0) {
        return 0;
    }
    for (n = 0; b > 0 && n < BLOCKS - 1; n++) {
        f = dir_frame(c, b);
        f[DIR_OFF_STATE] = (unsigned char)(DIR_DELETED | (f[DIR_OFF_STATE] & 0x0f));
        frame_checksum(f);
        if (card_flush_frame(c, b) != 0) {
            return 0;
        }
        b = dir_state(c, b) == 0xa3 ? -1 : dir_next(c, b);
    }
    c->new_dir = 0;
    return 1;
}

/*
 * The timing replay (port/sdk/timing.c): each call the game makes, and its return, meets the PS1's
 * (the trace's C <function> 0 and E <function>; the card answers over the serial port, which
 * takes vblanks).
 */

long _card_info(long chan) {
    long result;

    port_timing_main('C', "_card_info", 0);
    result = _card_info_card(chan);
    port_timing_main('E', "_card_info", 0);
    return result;
}

long _card_load(long chan) {
    long result;

    port_timing_main('C', "_card_load", 0);
    result = _card_load_card(chan);
    port_timing_main('E', "_card_load", 0);
    return result;
}

long _card_clear(long chan) {
    long result;

    port_timing_main('C', "_card_clear", 0);
    result = _card_clear_card(chan);
    port_timing_main('E', "_card_clear", 0);
    return result;
}

long psx_open(char *name, unsigned long mode) {
    long result;

    port_timing_main('C', "open", 0);
    result = psx_open_card(name, mode);
    port_timing_main('E', "open", 0);
    return result;
}

long psx_close(long fd) {
    long result;

    port_timing_main('C', "close", 0);
    result = psx_close_card(fd);
    port_timing_main('E', "close", 0);
    return result;
}

long psx_read(long fd, void *buf, long n) {
    long result;

    port_timing_main('C', "read", 0);
    result = psx_read_card(fd, buf, n);
    port_timing_main('E', "read", 0);
    return result;
}

long psx_write(long fd, void *buf, long n) {
    long result;

    port_timing_main('C', "write", 0);
    result = psx_write_card(fd, buf, n);
    port_timing_main('E', "write", 0);
    return result;
}

long psx_lseek(long fd, long offset, long whence) {
    long result;

    port_timing_main('C', "lseek", 0);
    result = psx_lseek_card(fd, offset, whence);
    port_timing_main('E', "lseek", 0);
    return result;
}

long psx_format(char *fs) {
    long result;

    port_timing_main('C', "format", 0);
    result = psx_format_card(fs);
    port_timing_main('E', "format", 0);
    return result;
}

struct DIRENTRY *psx_firstfile(char *name, struct DIRENTRY *dir) {
    struct DIRENTRY *result;

    port_timing_main('C', "firstfile", 0);
    result = psx_firstfile_card(name, dir);
    port_timing_main('E', "firstfile", 0);
    return result;
}

struct DIRENTRY *psx_nextfile(struct DIRENTRY *dir) {
    struct DIRENTRY *result;

    port_timing_main('C', "nextfile", 0);
    result = psx_nextfile_card(dir);
    port_timing_main('E', "nextfile", 0);
    return result;
}

/* save states (port/include/port/savestate.h). The cards' contents (the copies of their image files),
 * whether it was read and its "new" flag belong to the file, not to a moment of play: a load does
 * not take the card back to what it held when the state was saved, nor do the user's saves on it
 * go into a state. So a state is not taken while a card file is open (the game is reading or
 * writing a save); the directory search is kept. */
void port_card_state(PortStateIo *io) {
    PORT_STATE(io, search_pattern);
    PORT_STATE(io, search_slot);
    PORT_STATE(io, search_next);
}

const char *port_card_state_busy(void) {
    int i;

    for (i = 0; i < MAX_FILES; i++) {
        if (card_files[i].open) {
            return "the memory card is in use";
        }
    }
    return NULL;
}

/* (the automap's poll, host stack) a save's data read or written since the last call, once no card file is
 * open: 1 and its 7560 bytes in data (*wrote: written), else 0. Only Shadow Tower's own saves
 * (BASLUS-00863FS_ST...) */
int port_card_take_save_event(int *wrote, unsigned char *data) {
    Card *c = save_event_card;
    int head = save_event_head, i;

    if (head == 0 || c == NULL || port_card_state_busy() != NULL) {
        return 0;
    }
    save_event_head = 0;
    save_event_card = NULL;
    *wrote = save_event_wrote;
    save_event_wrote = 0;
    if (dir_state(c, head) != DIR_FIRST || !name_match(dir_frame(c, head) + DIR_OFF_NAME, "BASLUS-00863FS_ST*") ||
        get32(dir_frame(c, head) + DIR_OFF_SIZE) < SAVE_DATA_AT + SAVE_DATA_SIZE) {
        return 0;
    }
    for (i = 0; i < SAVE_DATA_SIZE; i++) {
        int offset = file_offset(c, head, (unsigned int)(SAVE_DATA_AT + i));

        if (offset < 0) {
            return 0;
        }
        data[i] = c->image[offset];
    }
    return 1;
}
