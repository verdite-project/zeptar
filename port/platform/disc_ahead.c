/*
 * The disc image read ahead (docs/ARCHITECTURE.md, LIBCD): a thread of its own reads the whole image once from the
 * start of the run, through its own handle, and drops what it reads: the system then has the image in its file cache,
 * and the game's reads, which its thread waits for, no longer wait for the disk (a hard disk's 10 to 15 ms a seek, or
 * seconds when it has gone to sleep). The game's own read path is not touched: it leaves the same bytes below the
 * game's frames every run (docs/SAVE_STATES.md), whether the thread was there first or not.
 *
 * And the tests' hard disk (--slow-disc) and the reads' times (--disc-log), hung on port_disc_watch.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include <port/disc.h>
#include <port/host.h>

#include "disc_ahead.h"

#define CHUNK_SECTORS 446 /* about 1 MB */

static int wanted = -1; /* --disc-ahead; -1: with a window */
static struct {
    SDL_Thread *thread;
    SDL_AtomicInt quit;
    char path[1024];
    unsigned int sector_bytes, sectors;
} ahead;

/* ---- --slow-disc, --disc-log ------------------------------------------------------------------------------------- */
/* A read of what is not in memory yet costs the time a hard disk takes: SEEK ms when the head is elsewhere, then
 * at least a read-ahead block at MB_S. What was read once costs nothing again, as with the system's file cache. The
 * first read after IDLE_S seconds without one costs SPINUP ms more. */
#define SLOW_AHEAD 56 /* the sectors a miss brings in: about 128 KB */

static struct {
    int on, log;
    double seek_ms, mb_s, spinup_ms, idle_s;
    SDL_Mutex *disk;      /* one request at a time */
    SDL_AtomicInt queued; /* the game waits for the disk: it goes before the thread's next chunk */
    unsigned char *have;  /* a byte per sector: in memory */
    unsigned int head;    /* the sector after the last one the disk read */
    Uint64 last_disk;     /* when it last read, ns */
    /* this vblank's reads of the game */
    unsigned int vblank, reads;
    Uint64 from;
    double spent, total, worst;
} slow = { .seek_ms = 12, .mb_s = 100, .idle_s = 60 };

static void disk_read(unsigned int lba, unsigned int n) {
    double ms = 0;
    unsigned int sectors = port_disc_sectors();

    if (slow.have[lba]) {
        return;
    }
    SDL_LockMutex(slow.disk);
    if (slow.last_disk != 0 && (double)(SDL_GetTicksNS() - slow.last_disk) > slow.idle_s * 1e9) {
        ms += slow.spinup_ms;
    }
    if (lba != slow.head) {
        ms += slow.seek_ms;
    }
    n = n < SLOW_AHEAD ? SLOW_AHEAD : n;
    n = n > sectors - lba ? sectors - lba : n;
    ms += (double)n * 2352 / (slow.mb_s * 1e3);
    SDL_DelayPrecise((Uint64)(ms * 1e6));
    memset(slow.have + lba, 1, n);
    slow.head = lba + n;
    slow.last_disk = SDL_GetTicksNS();
    SDL_UnlockMutex(slow.disk);
}

static void vblank_done(void) {
    if (slow.spent >= 4.0) {
        port_log("[disc] vblank %u: the game waited %.1f ms for %u reads\n", slow.vblank, slow.spent, slow.reads);
    }
    slow.total += slow.spent;
    slow.worst = slow.spent > slow.worst ? slow.spent : slow.worst;
    slow.spent = 0;
    slow.reads = 0;
}

static void report(void) {
    vblank_done();
    port_log("[disc] the game waited %.1f ms for its reads in all, %.1f ms in the worst vblank\n", slow.total, slow.worst);
}

static void read_starts(unsigned int lba) {
    if (slow.vblank != port_vblank_count) {
        vblank_done();
        slow.vblank = port_vblank_count;
    }
    slow.from = SDL_GetTicksNS();
    if (slow.on) {
        SDL_SetAtomicInt(&slow.queued, 1);
        disk_read(lba, 1);
        SDL_SetAtomicInt(&slow.queued, 0);
    }
}

static void read_done(void) {
    slow.spent += (double)(SDL_GetTicksNS() - slow.from) / 1e6;
    slow.reads++;
}

int port_disc_ahead_parse_option(int argc, char **argv, int *i) {
    if (strcmp(argv[*i], "--disc-log") == 0) {
        slow.log = 1;
        return 1;
    }
    if (strcmp(argv[*i], "--slow-disc") == 0 && *i + 1 < argc) {
        slow.on = slow.log = 1;
        sscanf(argv[++*i], "%lf,%lf,%lf,%lf", &slow.seek_ms, &slow.mb_s, &slow.spinup_ms, &slow.idle_s);
        return 1;
    }
    if (strcmp(argv[*i], "--disc-ahead") == 0 && *i + 1 < argc) {
        wanted = strcmp(argv[++*i], "0") != 0;
        return 1;
    }
    return 0;
}

const char *port_disc_ahead_usage(void) {
    return "  --disc-ahead 0|1   read the disc image ahead on a thread (default: 1 with a window, 0 headless)\n"
           "  --disc-log         log how long the game waits for its disc reads\n"
           "  --slow-disc SEEK_MS[,MB_S[,SPINUP_MS[,IDLE_S]]]\n"
           "                     tests: the image as on a hard disk (12,100,0,60), nothing of it in memory yet\n";
}

/* ---- the thread -------------------------------------------------------------------------------------------------- */

static int SDLCALL ahead_main(void *arg) {
    size_t chunk = (size_t)CHUNK_SECTORS * ahead.sector_bytes;
    unsigned char *buffer = malloc(chunk);
    FILE *f = fopen(ahead.path, "rb");
    Uint64 from = SDL_GetTicksNS();
    unsigned int lba = 0;

    (void)arg;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    if (f != NULL && buffer != NULL) {
        setvbuf(f, NULL, _IONBF, 0);
        while (lba < ahead.sectors && !SDL_GetAtomicInt(&ahead.quit)) {
            unsigned int n = ahead.sectors - lba < CHUNK_SECTORS ? ahead.sectors - lba : CHUNK_SECTORS;

            if (slow.on) {
                while (SDL_GetAtomicInt(&slow.queued)) {
                    SDL_DelayNS(100000);
                }
                disk_read(lba, n);
            }
            if (fread(buffer, ahead.sector_bytes, n, f) != n) {
                break; /* (the game's own read of it reports what is wrong) */
            }
            lba += n;
        }
    }
    if (f != NULL) {
        fclose(f);
    }
    free(buffer);
    if (!SDL_GetAtomicInt(&ahead.quit)) {
        port_log("[disc] read ahead: %u of %u sectors in %.1f s\n", lba, ahead.sectors,
            (double)(SDL_GetTicksNS() - from) / 1e9);
    }
    return 0;
}

static void ahead_stop(void) {
    SDL_SetAtomicInt(&ahead.quit, 1);
    SDL_WaitThread(ahead.thread, NULL);
}

void port_disc_ahead_start(int headless) {
    static const PortDiscWatch watch = { read_starts, read_done };

    if (slow.log) {
        slow.have = calloc(port_disc_sectors() + 1, 1);
        slow.disk = SDL_CreateMutex();
        slow.on = slow.on && slow.have != NULL && slow.disk != NULL;
        port_disc_watch(&watch);
        atexit(report);
    }
    if (wanted == 0 || (wanted < 0 && headless)) {
        return;
    }
    snprintf(ahead.path, sizeof ahead.path, "%s", port_disc_image(&ahead.sector_bytes));
    ahead.sectors = port_disc_sectors();
    ahead.thread = SDL_CreateThread(ahead_main, "disc ahead", NULL);
    if (ahead.thread != NULL) {
        atexit(ahead_stop);
    }
}
