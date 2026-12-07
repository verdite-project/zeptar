/*
 * LIBCD's streaming: the ring the movie players (STR.EXE, END.EXE) read STR files
 * through. CdRead2(CdlModeStream) starts a real-time read (cd.c); each data sector
 * of the movie arrives here, and its 2016 bytes after the 32-byte StHEADER are put
 * in place in its frame's slot of the ring. A frame whose sectors have all come is
 * ready: StGetNext gives the oldest ready frame's data (contiguous) and header,
 * StFreeRing gives its room back. As on the PS1, a frame that cannot get room in
 * the ring is lost, and so is one whose sectors stop coming before it is whole.
 *
 * The ring is the game's buffer, ring_size sectors of 2048 bytes (StHEADER and
 * data); here each slot is a frame's header followed by its data.
 *
 * The game polls StGetNext in a counted busy loop. On the PS1 the drive goes on
 * meanwhile; here time only passes in VSync, so a poll that finds no frame while
 * the drive is still reading lets one vertical blank pass (as KF_BUSY_WAIT does):
 * frames then come at the drive's rate (cd.c, 150 sectors a second), which is
 * what paces the movies.
 */
#include <kf/lib/null.h>
#include <LIBCD.H>
#include <MEMORY.H>
#include <psyq/cdstream.h>
#include <port/host.h>
#include <port/savestate.h>
#include "sdk.h"
#include "intro_skip.h"

#define SECTOR_BYTES 2048
#define HEADER_BYTES 32 /* sizeof(StHEADER) */
#define DATA_BYTES (SECTOR_BYTES - HEADER_BYTES)
#define STR_ID 0x0160
#define MAX_SLOTS 16
#define MAX_FRAME_SECTORS 64
/* the longest a poll loop waits for a frame (vblanks): about as long as the movie players'
 * 0x800000 polls took on the PS1, after which they give up on the frame */
#define MAX_IDLE_WAITS 600

typedef enum { SLOT_FREE, SLOT_FILLING, SLOT_READY, SLOT_TAKEN } SlotState;

typedef struct {
    SlotState state;
    unsigned int offset; /* bytes into the ring: the header, then the data */
    unsigned int bytes;
    u_long frame;
    unsigned int sectors; /* the frame's sector count */
    unsigned int got; /* sectors arrived */
    unsigned char seen[MAX_FRAME_SECTORS];
    unsigned int order; /* arrival order of the frame's first sector */
} Slot;

int StCdIntrFlag;

static unsigned char *ring;
static unsigned int ring_bytes;
static unsigned int ring_head; /* where the next frame's slot goes */
static Slot slots[MAX_SLOTS];
static unsigned int next_order;
static u_long start_frame, end_frame;
static void (*frame_func)(void);
static void (*end_func)(void);
static unsigned int frames_lost;
static unsigned int idle_waits; /* vblanks waited since the last frame was ready */
static unsigned int frames_ready, last_sectors, vblank_set;

static void slot_free(Slot *s) {
    s->state = SLOT_FREE;
}

void StClearRing(void) {
    int i;

    for (i = 0; i < MAX_SLOTS; i++) {
        slot_free(&slots[i]);
    }
    ring_head = 0;
}

void StSetRing(u_long *ring_addr, u_long ring_size) {
    ring = (unsigned char *)ring_addr;
    ring_bytes = ring_size * SECTOR_BYTES;
    StClearRing();
    frames_lost = 0;
    idle_waits = 0;
    frames_ready = 0;
    vblank_set = port_vblank_count;
    intro_skip_stream_set();
}

void StUnSetRing(void) {
    if (port_options.verbose) {
        port_log("[cd] stream: %u frames in %u vblanks (%u sectors each), %u lost (ring full or incomplete)\n",
            frames_ready, port_vblank_count - vblank_set, last_sectors, frames_lost);
    }
    StClearRing();
    ring = NULL;
    intro_skip_stream_unset();
}

/* mode: 24-bit (1) or 16-bit (0) playback, which on the PS1 decides whether the CD's
 * interrupt waits for the MDEC's transfers (StCdIntrFlag); frames outside
 * start..end are skipped. func1 is called when a frame is ready, func2 at the end frame. */
void StSetStream(u_long mode, u_long start, u_long end, void (*func1)(void), void (*func2)(void)) {
    (void)mode;
    start_frame = start;
    end_frame = end;
    frame_func = func1;
    end_func = func2;
    StCdIntrFlag = 0;
}

void StCdInterrupt(void) {
}

/* whether bytes [off, off + n) of the ring are free of every slot in use */
static int room_free(unsigned int off, unsigned int n) {
    int i;

    for (i = 0; i < MAX_SLOTS; i++) {
        const Slot *s = &slots[i];

        if (s->state != SLOT_FREE && off < s->offset + s->bytes && s->offset < off + n) {
            return 0;
        }
    }
    return 1;
}

static Slot *slot_new(u_long frame, unsigned int sectors) {
    unsigned int bytes = HEADER_BYTES + sectors * DATA_BYTES;
    unsigned int off = ring_head;
    int i;

    if (bytes > ring_bytes) {
        return NULL;
    }
    if (off + bytes > ring_bytes) {
        off = 0; /* a frame's data is contiguous: wrap to the start */
    }
    if (!room_free(off, bytes)) {
        return NULL;
    }
    for (i = 0; i < MAX_SLOTS; i++) {
        Slot *s = &slots[i];

        if (s->state == SLOT_FREE) {
            s->state = SLOT_FILLING;
            s->offset = off;
            s->bytes = bytes;
            s->frame = frame;
            s->sectors = sectors;
            s->got = 0;
            memset(s->seen, 0, sizeof(s->seen));
            s->order = next_order++;
            ring_head = off + bytes;
            return s;
        }
    }
    return NULL;
}

void port_cd_stream_sector(const unsigned char *data) {
    const StHEADER *h = (const StHEADER *)data;
    Slot *slot = NULL;
    int i;

    if (ring == NULL || h->id != STR_ID || h->nSectors == 0 || h->nSectors > MAX_FRAME_SECTORS ||
        h->secCount >= h->nSectors) {
        return;
    }
    if (h->frameCount < start_frame || h->frameCount > end_frame) {
        return;
    }
    for (i = 0; i < MAX_SLOTS; i++) {
        Slot *s = &slots[i];

        if (s->state == SLOT_FILLING) {
            if (s->frame == h->frameCount) {
                slot = s;
            } else {
                /* a newer frame began before this one was whole: it is lost */
                slot_free(s);
                frames_lost++;
            }
        }
    }
    if (slot == NULL && (slot = slot_new(h->frameCount, h->nSectors)) == NULL) {
        frames_lost++;
        return;
    }
    if (slot->seen[h->secCount]) {
        return;
    }
    slot->seen[h->secCount] = 1;
    if (h->secCount == 0 || slot->got == 0) {
        memcpy(ring + slot->offset, data, HEADER_BYTES);
        ((StHEADER *)(ring + slot->offset))->secCount = 0;
    }
    memcpy(ring + slot->offset + HEADER_BYTES + h->secCount * DATA_BYTES, data + HEADER_BYTES,
        DATA_BYTES);
    if (++slot->got == slot->sectors) {
        slot->state = SLOT_READY;
        frames_ready++;
        last_sectors = slot->sectors;
        if (frame_func != NULL) {
            frame_func();
        }
        if (end_func != NULL && slot->frame == end_frame) {
            end_func();
        }
    }
}

/* 0 and the oldest ready frame's data and header; 1 when no frame is ready */
u_long StGetNext(u_long **addr, u_long **header) {
    Slot *best = NULL;
    int i;

    for (i = 0; i < MAX_SLOTS; i++) {
        Slot *s = &slots[i];

        if (s->state == SLOT_READY && (best == NULL || (int)(s->order - best->order) < 0)) {
            best = s;
        }
    }
    if (best == NULL) {
        /* the PS1's drive goes on while the game polls: let a vblank pass while a frame
         * can still come, so the game's poll count does not run down in no time */
        if (ring != NULL && port_cd_streaming() && idle_waits < MAX_IDLE_WAITS) {
            idle_waits++;
            port_busy_wait();
        }
        return 1;
    }
    idle_waits = 0;
    best->state = SLOT_TAKEN;
    *header = (u_long *)(ring + best->offset);
    *addr = (u_long *)(ring + best->offset + HEADER_BYTES);
    if (intro_skip_take_stream_end()) {
        /* a skip (intro_skip.c): the frame says it is past any end frame, so the movie player
         * stops after it, as when the stream runs out */
        ((StHEADER *)*header)->frameCount = 0xffff;
    }
    return 0;
}

u_long StFreeRing(u_long *base) {
    int i;

    for (i = 0; i < MAX_SLOTS; i++) {
        Slot *s = &slots[i];

        if (s->state != SLOT_FREE && (unsigned char *)base == ring + s->offset + HEADER_BYTES) {
            slot_free(s);
            return 0;
        }
    }
    return 1;
}

/* save states (port/include/port/savestate.h): the stream ring (it lies in the game's memory) and
 * its frames */
void port_cd_stream_state(PortStateIo *io) {
    PORT_STATE(io, StCdIntrFlag);
    PORT_STATE(io, ring);
    PORT_STATE(io, ring_bytes);
    PORT_STATE(io, ring_head);
    PORT_STATE(io, slots);
    PORT_STATE(io, next_order);
    PORT_STATE(io, start_frame);
    PORT_STATE(io, end_frame);
    PORT_STATE(io, frame_func);
    PORT_STATE(io, end_func);
    PORT_STATE(io, frames_lost);
    PORT_STATE(io, idle_waits);
    PORT_STATE(io, frames_ready);
    PORT_STATE(io, last_sectors);
    PORT_STATE(io, vblank_set);
}
