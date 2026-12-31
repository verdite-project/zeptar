/*
 * LIBCD over the game's disc image (port/include/port/disc.h).
 *
 * The PS1's drive answers commands and delivers sectors through interrupts,
 * which LIBCD turns into the sync, ready and read callbacks. Here the drive is
 * stepped on each simulated vertical blank (port_cd_vblank), and when the game
 * waits for it (CdSync, CdReadSync):
 * - a command that completes (SeekL, Pause, Stop, Nop) gives CdlComplete to the sync
 *   callback at the next step;
 * - while reading (ReadN, ReadS), each step reads SECTORS_PER_VBLANK sectors
 *   and gives each to the ready callback (CdlDataReady), which takes it with
 *   CdGetSector. In real-time (CdlModeRT) reads the XA audio sectors go to the
 *   sound hardware, not to the callback: here to the XA decoder (port/movie),
 *   only the filter's file and channel with CdlModeSF;
 * - CdRead copies its sectors at once and reports CdlComplete to the read
 *   callback at the next step;
 * - CdRead2 with CdlModeStream (the movies) reads like ReadS, but the data
 *   sectors go to the stream ring (cd_stream.c) rather than to a callback.
 * A real-time read (XA audio, movies) runs at the drive's own speed, 150 sectors
 * a second at double speed (75 at single), because the sound plays and the
 * movies' frames arrive at that rate; other reads deliver SECTORS_PER_VBLANK.
 * A position is minutes/seconds/sectors in BCD, counted from the start of the
 * disc (150 sectors before the data track's first).
 */
#include <kf/lib/null.h>
#include <LIBCD.H>
#include <MEMORY.H>
#include <port/disc.h>
#include <port/disc_release.h>
#include <port/host.h>
#include <port/movie.h>
#include <port/overlays.h>
#include <port/replay.h>
#include <port/stubs.h>
#include <port/savestate.h>
#include <audio.h>
#include <spu.h>
#include <port/versus.h>
#include "intro_skip.h"
#include "sdk.h"

/* 8 sectors per vblank: faster than the drive's 2.5 (double speed at 60 Hz); loads do not
 * keep the original timing */
#define SECTORS_PER_VBLANK 8
#define RAW_BYTES 2340 /* a sector after its sync pattern: header, subheader, data, EDC/ECC */

#define PROGRAM_VS 5             /* PSX.EXE's index of VS.EXE (game/st_programs.c) */
extern int port_program_current; /* game/st_overlay.c */

static CdlCB sync_callback;
static CdlCB ready_callback;
static CdlCB read_callback;

static u_char drive_mode;
static unsigned int rt_budget; /* with a timing trace: the sectors a real-time read may take this vblank */
static unsigned int fifo_read; /* the bytes of the current sector the CdGetSector calls took */
static unsigned int setloc_lba; /* CdlSetloc's target */
static unsigned int read_lba; /* the next sector to read */
static int reading;
static int sync_pending; /* a CdlComplete owed to the sync callback */
static int read_pending; /* a CdlComplete owed to the read callback */
static int streaming; /* CdRead2(CdlModeStream): data sectors go to the stream ring */
static CdlFILTER filter; /* CdlSetfilter: the XA file and channel CdlModeSF plays */
/* real-time reads: the time earned towards the next sector (audio_cd_vblank_sectors: in the SPU's
 * clock, which on the PS1 the drive shares) */
static audio_u64 rt_credit;

static u_char sector[RAW_BYTES];

static int from_bcd(u_char b) {
    return (b >> 4) * 10 + (b & 15);
}

static u_char to_bcd(int v) {
    return (u_char)(((v / 10) << 4) | (v % 10));
}

static unsigned int loc_to_lba(const CdlLOC *loc) {
    int sectors = (from_bcd(loc->minute) * 60 + from_bcd(loc->second)) * 75 + from_bcd(loc->sector);

    return sectors >= 150 ? (unsigned int)(sectors - 150) : 0;
}

static void lba_to_loc(unsigned int lba, CdlLOC *loc) {
    unsigned int sectors = lba + 150;

    loc->minute = to_bcd((int)(sectors / (60 * 75)));
    loc->second = to_bcd((int)(sectors / 75 % 60));
    loc->sector = to_bcd((int)(sectors % 75));
    loc->track = 0;
}

/* LIBCD's CD_initvol, which CdInit runs (retail STR.EXE 0x80014f08): it makes the CD audio audible
 * through the SPU. If the SPU's current main volume (0x1b8/0x1ba) reads 0 the main volume becomes
 * 0x3fff; the CD input volume becomes 0x3fff and SPUCNT 0xc001 (SPU on, unmuted, CD audio on); the
 * drive's own audio matrix is set straight through (left->left and right->right 0x80), which the
 * port's drive always is. STR.EXE never initialises the sound otherwise: without this the boot
 * movies are silent. PCSX-Redux with Sony's BIOS and with OpenBIOS both have these SPU values while
 * STR.EXE runs. */
static void cd_initvol(void) {
    if (spu_read(SPU_CURVOLL) == 0 && spu_read(SPU_CURVOLR) == 0) {
        spu_write(SPU_MVOLL, 0x3fff);
        spu_write(SPU_MVOLR, 0x3fff);
    }
    spu_write(SPU_CDVOLL, 0x3fff);
    spu_write(SPU_CDVOLR, 0x3fff);
    spu_write(SPU_CNT, 0xc001);
}

/* a main-thread LIBCD call returns: with a timing trace, at its recorded vblank */
static int returned(const char *name, int result) {
    port_timing_main('E', name, 0);
    return result;
}

int CdInit(void) {
    port_timing_main('C', "CdInit", 0);
    sync_callback = ready_callback = read_callback = NULL;
    reading = sync_pending = read_pending = streaming = 0;
    drive_mode = 0;
    rt_credit = 0;
    cd_initvol();
    return returned("CdInit", 1);
}

int CdSetDebug(int level) {
    (void)level;
    return 0;
}

static int command(u_char com, u_char *param, u_char *result) {
    if (port_options.verbose > 1) {
        port_log("[cd] command 0x%02x param %02x %02x %02x mode 0x%02x lba %u\n", com,
            param ? param[0] : 0, param ? param[1] : 0, param ? param[2] : 0, drive_mode, read_lba);
    }
    switch (com) {
    case CdlSetloc:
        if (param != NULL) {
            setloc_lba = loc_to_lba((CdlLOC *)param);
        }
        break;
    case CdlSeekL:
        if (param != NULL) {
            setloc_lba = loc_to_lba((CdlLOC *)param);
        }
        reading = 0;
        read_lba = setloc_lba;
        sync_pending = 1;
        break;
    case CdlReadN:
    case CdlReadS:
        if (param != NULL) {
            setloc_lba = loc_to_lba((CdlLOC *)param);
        }
        read_lba = setloc_lba;
        reading = 1;
        streaming = 0;
        port_xa_reset();
        /* the drive's acknowledge completes the command: LIBCD calls the sync callback
         * (the PS1 trace has an S after every CdControlF(CdlReadN)) */
        sync_pending = 1;
        break;
    case CdlPause:
    case CdlStop:
        reading = 0;
        if (port_program_current == PROGRAM_VS) {
            setloc_lba = read_lba; /* (its music after the pause menu: a read without a CdlSetloc goes on from here) */
        }
        sync_pending = 1;
        break;
    case CdlNop:
        /* the drive's status: its answer completes the command, like any other's. VS.EXE's request ring ends a
         * read with one from its ready callback, and finishes the request in the sync callback it brings */
        sync_pending = 1;
        break;
    case CdlSetmode:
        if (param != NULL) {
            drive_mode = param[0];
        }
        break;
    case CdlSetfilter:
        if (param != NULL) {
            filter = *(CdlFILTER *)param;
        }
        break;
    case CdlGetlocL:
        if (result != NULL) {
            memcpy(result, sector, 8); /* the current sector's header and subheader */
        }
        break;
    default:
        port_log("[cd] command 0x%02x not handled\n", com);
        PORT_STUB();
        break;
    }
    return 1;
}

int CdControl(u_char com, u_char *param, u_char *result) {
    port_timing_main('C', "CdControl", com);
    return returned("CdControl", command(com, param, result));
}

int CdControlF(u_char com, u_char *param) {
    port_timing_main('C', "CdControlF", com);
    return returned("CdControlF", command(com, param, NULL));
}

int CdControlB(u_char com, u_char *param, u_char *result) {
    int ok;

    port_timing_main('C', "CdControlB", com);
    ok = command(com, param, result);

    /* blocking: the command has completed by the time it returns */
    sync_pending = 0;
    return returned("CdControlB", ok);
}

CdlCB CdSyncCallback(CdlCB func) {
    CdlCB old = sync_callback;

    sync_callback = func;
    return old;
}

CdlCB CdReadyCallback(CdlCB func) {
    CdlCB old = ready_callback;

    ready_callback = func;
    return old;
}

CdlCB CdReadCallback(CdlCB func) {
    CdlCB old = read_callback;

    read_callback = func;
    return old;
}

/* With a timing trace (port/sdk/timing.c) a callback waits for its recorded vblank. */
/* Returns 1 when it called the sync callback. */
static int deliver_sync(void) {
    if (sync_pending) {
        if (sync_callback != NULL) {
            u_char result[8] = { 0x02 };

            if (!port_timing_callback_due('S')) {
                return 0;
            }
            sync_pending = 0;
            port_timing_callback_enter();
            sync_callback(CdlComplete, result);
            port_timing_callback_leave();
            return 1;
        }
        sync_pending = 0;
    }
    return 0;
}

static void deliver_read(void) {
    if (read_pending) {
        if (read_callback != NULL) {
            u_char result[8] = { 0x02 };

            if (!port_timing_callback_due('D')) {
                return;
            }
            read_pending = 0;
            port_timing_callback_enter();
            read_callback(CdlComplete, result);
            port_timing_callback_leave();
        } else {
            read_pending = 0;
        }
    }
}

/* reads one sector into the buffer and gives it to the ready callback */
static void deliver_sector(void) {
    u_char result[8] = { 0x22 };

    if (port_disc_read_raw(read_lba, sector) != 0) {
        reading = 0;
        if (ready_callback != NULL) {
            port_timing_callback_enter();
            ready_callback(CdlDiskError, result);
            port_timing_callback_leave();
        }
        return;
    }
    read_lba++;
    read_lba = port_versus_music_wrap(read_lba);
    /* real-time reads send audio sectors (submode bit 2) to the sound hardware; with
     * CdlModeSF only the filter's file and channel */
    if ((drive_mode & CdlModeRT) && (sector[6] & 0x04)) {
        if (!(drive_mode & CdlModeSF) || (sector[4] == filter.file && sector[5] == filter.chan)) {
            port_xa_sector(sector);
        }
        return;
    }
    /* a stream (CdRead2): the data sectors go to the ring, the header after the subheader */
    if (streaming) {
        port_cd_stream_sector(sector + 12);
        return;
    }
    fifo_read = 0;
    if (ready_callback != NULL) {
        port_timing_callback_enter();
        ready_callback(CdlDataReady, result);
        port_timing_callback_leave();
    }
}

/* the next sector's data-ready callback is due (with a timing trace: its recorded vblank) */
static int sector_due(void) {
    unsigned char sub[RAW_BYTES];

    if (!reading) {
        return 0;
    }
    if (ready_callback == NULL) {
        return 1;
    }
    /* an audio sector of a real-time read raises no callback */
    if ((drive_mode & CdlModeRT) && port_disc_read_raw(read_lba, sub) == 0 && (sub[6] & 0x04)) {
        return 1;
    }
    /* a data sector of a real-time read goes to the XA player's ready callback (ST.EXE's
     * xa_ready_callback, the trace's X), any other read's to the request ring's (R) */
    return port_timing_callback_due((drive_mode & CdlModeRT) ? 'X' : 'R');
}

/* every callback that is due now (timing replay; port/sdk/timing.c) */
void port_cd_deliver_due(void) {
    /* a sync callback that issues the next command (CdControlF in the callback, the trace's c)
     * gets that command's acknowledge in the same vblank when the trace has it there: the
     * PS1's drive answers in milliseconds (s_combat, ST clock 2587: S, c CdControlF 6, S) */
    while (deliver_sync()) {
    }
    deliver_read();
    while ((!(drive_mode & CdlModeRT) || rt_budget > 0) && sector_due()) {
        if (drive_mode & CdlModeRT) {
            rt_budget--;
        }
        deliver_sector();
        deliver_sync();
    }
}

void port_cd_vblank(void) {
    int i;

    if (port_timing_active()) {
        /* a real-time read keeps the drive's own rate here too: the XA player's position (its
         * ready callback reads it) is where the PS1's drive was */
        if (reading && (drive_mode & CdlModeRT)) {
            rt_budget = audio_cd_vblank_sectors(&rt_credit, drive_mode & CdlModeSpeed);
        } else {
            rt_budget = 0;
        }
        port_cd_deliver_due();
        return;
    }
    deliver_sync();
    deliver_read();
    if (reading && (drive_mode & CdlModeRT)) {
        /* real time: the drive's own rate (150 sectors a second at double speed) */
        unsigned int n = audio_cd_vblank_sectors(&rt_credit, drive_mode & CdlModeSpeed);

        while (n-- > 0 && reading) {
            deliver_sector();
            deliver_sync();
        }
        return;
    }
    rt_credit = 0;
    for (i = 0; i < SECTORS_PER_VBLANK && reading; i++) {
        deliver_sector();
        /* a callback may have issued a command */
        deliver_sync();
    }
}

/* the drive is reading a stream (cd_stream.c: a frame is still to come) */
int port_cd_streaming(void) {
    return reading && streaming;
}

/* CdRead2: starts a real-time read at the CdlSetloc position; with CdlModeStream into the
 * stream ring (cd_stream.c) */
int CdRead2(long mode) {
    drive_mode = (u_char)mode;
    read_lba = setloc_lba;
    reading = 1;
    streaming = (mode & CdlModeStream) != 0;
    rt_credit = 0;
    port_xa_reset();
    return 1;
}

int CdSync(int mode, u_char *result) {
    const PortTimingEvent *e = port_timing_main('Q', NULL, 0);

    if (e != NULL) {
        if (result != NULL) {
            result[0] = 0x02;
        }
        return e->a;
    }
    if (mode == 0) {
        deliver_sync();
    }
    if (result != NULL) {
        result[0] = 0x02;
    }
    return sync_pending ? 0 : CdlComplete;
}

/*
 * `size` words of the current sector's data: with CdlModeSize1 the 2340 bytes after the sync
 * pattern (header and subheader first), otherwise the 2048 data bytes. LIBCD's CdGetSector
 * (CD_getsector) sets the "want data" bit and runs a DMA from the drive's data FIFO, which
 * goes on where the last read stopped and holds no more than the sector: each call takes the
 * next bytes (PCSX-Redux 6d083a39 the same). The game's request ring reads every sector as 3,
 * 512 and 70 words, the header and subheader, the data, then EDC/ECC: whole sectors, the mode
 * CdRead leaves the drive in (CdlModeSize1).
 */
int CdGetSector(void *madr, int size) {
    unsigned int base = (drive_mode & CdlModeSize1) ? 0 : 12;
    unsigned int span = (drive_mode & CdlModeSize1) ? RAW_BYTES : 2048;
    unsigned int bytes = (unsigned int)size * 4;

    if (fifo_read > span) {
        fifo_read = span;
    }
    if (bytes > span - fifo_read) {
        bytes = span - fifo_read;
    }
    memcpy(madr, sector + base + fifo_read, bytes);
    if (base + fifo_read == 12) {
        port_overlay_copied(madr, bytes); /* an overlay's data: from its first data byte */
    }
    fifo_read += bytes;
    return 1;
}

static int read_now(int sectors, u_long *buf, int mode) {
    unsigned int size = (mode & CdlModeSize1) ? 2340 : 2048;
    unsigned int skip = (mode & CdlModeSize1) ? 0 : 12;
    u_char *dst = (u_char *)buf;
    int i;

    /* LIBCD's CdRead reads whole sectors to check their headers: it sets the drive's mode with
     * CdlModeSize1 added and leaves it so (the request ring's reads rely on it) */
    drive_mode = (u_char)(mode | CdlModeSize1);
    read_lba = setloc_lba;
    for (i = 0; i < sectors; i++) {
        if (port_disc_read_raw(read_lba++, sector) != 0) {
            return 0;
        }
        memcpy(dst, sector + skip, size);
        port_overlay_copied(dst, size);
        dst += size;
    }
    setloc_lba = read_lba;
    read_pending = 1;
    return 1;
}

/* the drive as a read of the game's own leaves it (read_now, then its CdlPause), for one done without the drive. Without
 * it VS.EXE's request ring read in the mode of the fight's music, whose sectors come without their headers: its data was
 * misplaced, its checksum never right, and it read again for ever (no item pictures, and no way out of item select) */
void port_cd_read_done(void) {
    drive_mode = CdlModeSpeed | CdlModeSize1;
    reading = 0;
}

int CdRead(int sectors, u_long *buf, int mode) {
    port_timing_main('C', "CdRead", sectors);
    return returned("CdRead", read_now(sectors, buf, mode));
}

int CdReadSync(int mode, u_char *result) {
    const PortTimingEvent *e = port_timing_main('P', NULL, 0);

    if (e != NULL) {
        if (result != NULL) {
            result[0] = 0x02;
        }
        return e->a;
    }
    (void)mode;
    if (result != NULL) {
        result[0] = 0x02;
    }
    deliver_read();
    return 0;
}

/* The files of the program's release that another has not (docs/DISCS.md), as the game goes on without them: a boot
 * movie is passed over, and the staff roll's pages are an empty file */
static int find_absent(const char *name, unsigned int *lba, unsigned int *size) {
    if (port_disc_release()->has_publisher_movies) {
        return -1;
    }
    if (__builtin_strcmp(name, "\\ST\\STR\\AGETEC.STR;1") == 0) {
        intro_skip_absent_movie();
        return port_disc_find("\\ST\\STR\\OPEN.STR;1", lba, size);
    }
    if (__builtin_strcmp(name, "\\ST\\STR\\STAFF.MIC;1") == 0) {
        *lba = PORT_DISC_EMPTY_SECTOR;
        *size = 2048;
        return 0;
    }
    return -1;
}

/* the file's position and size from the disc's ISO 9660 directory */
static CdlFILE *search_file(CdlFILE *fp, char *name) {
    unsigned int lba;
    unsigned int size;
    const char *base = name;
    const char *p;
    int i;

    if (port_disc_find(name, &lba, &size) != 0 && find_absent(name, &lba, &size) != 0) {
        port_log("[cd] CdSearchFile: %s not found\n", name);
        return NULL;
    }
    lba_to_loc(lba, &fp->pos);
    fp->size = size;
    for (p = name; *p != '\0'; p++) {
        if (*p == '\\') {
            base = p + 1;
        }
    }
    /* LIBCD copies the whole zero-padded 16-byte entry from its directory cache: no bytes of an
       earlier, longer name stay behind (STR.EXE reuses one CdlFILE for AGETEC, OPEN and DEMO) */
    for (i = 0; i < 16; i++) {
        fp->name[i] = '\0';
    }
    for (i = 0; i < 15 && base[i] != '\0'; i++) {
        fp->name[i] = base[i];
    }
    return fp;
}

CdlFILE *CdSearchFile(CdlFILE *fp, char *name) {
    CdlFILE *found;

    port_timing_main('C', "CdSearchFile", 0);
    found = search_file(fp, name);
    returned("CdSearchFile", 0);
    return found;
}

/* save states (port/include/port/savestate.h): the drive (the disc image's file is the host's)
 * and the stream ring (cd_stream.c) */
void port_cd_stream_state(PortStateIo *io);

void port_cd_state(PortStateIo *io) {
    PORT_STATE(io, sync_callback);
    PORT_STATE(io, ready_callback);
    PORT_STATE(io, read_callback);
    PORT_STATE(io, drive_mode);
    PORT_STATE(io, setloc_lba);
    PORT_STATE(io, read_lba);
    PORT_STATE(io, reading);
    PORT_STATE(io, sync_pending);
    PORT_STATE(io, read_pending);
    PORT_STATE(io, streaming);
    PORT_STATE(io, filter);
    PORT_STATE(io, rt_credit);
    PORT_STATE(io, sector);
    PORT_STATE(io, fifo_read);
    PORT_STATE(io, rt_budget);
    port_cd_stream_state(io);
}
