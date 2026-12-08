/*
 * Quick saves and the teleport, the host's side (port/include/port/quicksave.h,
 * docs/SAVE_STATES.md): the requests from the keys and the command line, the files, the messages.
 * The game's side is game/st_quicksave.c.
 *
 * Files: <data>/quicksaves/quick<N>.stquick (the PC header below, then the StSaveData image), and
 * beside it quick<N>.ststate, the exact save state taken at the end of the same vblank.
 */
#include "quicksave.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include <port/automap.h>
#include <port/host.h>
#include <port/overlays.h>
#include <port/quicksave.h>
#include <port/savestate.h>

#include "data_dir.h"
#include "state_file.h"
#include "../sdk/menu_load.h"

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

#define QUICK_MAGIC "STQUICK"
#define QUICK_VERSION 1
#define IMAGE_MAX 0x4000
#define KEY_PATIENCE 2.0 /* seconds a key's request waits for the game */
#define MAX_AT 16

uint64_t port_build_id(void); /* port/platform/savestate.c */
int port_state_boot_into_game(void);

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t header_size;
    uint32_t image_size;
    uint32_t vblank;       /* its exact state's StateHeader.vblank (the count after this vblank) */
    int64_t time;
    uint64_t build_id;     /* the build that wrote it (for information: any build loads it) */
    PortQuickInfo info;
} QuickHeader;

typedef struct {
    int kind;              /* PORT_QUICK_ */
    int slot;              /* -1: path */
    char path[1024];
    int area, place;       /* a teleport */
    int exact;             /* a teleport to `to`, not to an arrival point */
    PortTeleportPlace to;
    int patient;           /* the command line's: waits as long as it takes */
    double since;
    int refused_logged;
    int checked;           /* port_quick_vblank has looked at it once */
    int booted;            /* the machine was reset into ST.EXE for it */
} Request;

static Request active;     /* kind PORT_QUICK_NONE: none */
static PortQuickInfo asked;
static int asked_known;

typedef struct {
    unsigned int vblank;
    Request request;
} AtRequest;

static AtRequest at[MAX_AT]; /* the command line's, in order */
static int at_count, at_next;
static int image_only;      /* --quick-image-only */
static uint8_t image_buf[IMAGE_MAX];

static const char *const kind_names[] = { "", "Quick save", "Quick load", "Teleport" };

static double host_seconds(void) {
#ifdef _WIN32
    return (double)GetTickCount64() / 1000.0;
#else
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}

static void quick_path(char *out, size_t size, const Request *r, int create) {
    if (r->slot < 0) {
        snprintf(out, size, "%s", r->path);
    } else {
        char folder[900];

        port_data_folder(folder, sizeof(folder), "quicksaves", create);
        snprintf(out, size, "%s/quick%d.stquick", folder, r->slot);
    }
}

/* the exact state beside a quick save: <file without .stquick>.ststate */
static void exact_path(char *out, size_t size, const char *quick) {
    size_t n = strlen(quick);

    if (n > 8 && strcmp(quick + n - 8, ".stquick") == 0) {
        snprintf(out, size, "%.*s.ststate", (int)(n - 8), quick);
    } else {
        snprintf(out, size, "%s.ststate", quick);
    }
}

static void describe(char *out, size_t size, const Request *r) {
    if (r->slot >= 0) {
        snprintf(out, size, "slot %d", r->slot);
    } else {
        snprintf(out, size, "%s", r->path);
    }
}

static void start(int kind, int slot, const char *path) {
    memset(&active, 0, sizeof(active));
    active.kind = kind;
    active.slot = slot;
    if (path != NULL) {
        snprintf(active.path, sizeof(active.path), "%s", path);
    }
    active.since = host_seconds();
}

void port_quick_request_save(int slot) {
    start(PORT_QUICK_SAVE, slot, NULL);
}

void port_quick_request_load(int slot) {
    start(PORT_QUICK_LOAD, slot, NULL);
}

/* ---- The teleport's target (F9, F10) -------------------------------------------------------- */
static int target_area = -1, target_place;

static int area_index(int area) {
    int i;

    for (i = 0; i < port_overlay_count; i++) {
        if (port_overlays[i].area == area) {
            return i;
        }
    }
    return 0;
}

static void describe_place(char *out, size_t size, int area, int place) {
    PortTeleportPlace p;
    int n = st_teleport_place(area, place, &p);

    if (place < 0 || place >= n) {
        snprintf(out, size, "area %d (no arrival point)", area);
    } else if (p.from_area >= 0) {
        snprintf(out, size, "area %d, point %d of %d (the way in from area %d)", area, place + 1, n, p.from_area);
    } else if (p.from_area == -1) {
        snprintf(out, size, "area %d, point %d of %d (the start)", area, place + 1, n);
    } else {
        snprintf(out, size, "area %d, point %d of %d (by an exit)", area, place + 1, n);
    }
}

/* the next (step 1) or previous (-1) arrival point over every area's in turn; 0: the first */
void port_teleport_cycle(int step) {
    char text[256];
    int tries;

    if (!st_teleport_ready()) {
        port_state_notify("Teleport: the places are known once the game has run (F10 starts it)");
        return;
    }
    if (target_area < 0 || step == 0) {
        target_area = port_overlays[0].area;
        target_place = -1;
        step = 1;
    }
    for (tries = 0; tries < 4 * 48 * 24; tries++) {
        int n = st_teleport_place(target_area, 0, NULL);
        int i;

        target_place += step;
        if (target_place >= 0 && target_place < n) {
            break;
        }
        i = (area_index(target_area) + (step < 0 ? port_overlay_count - 1 : 1)) % port_overlay_count;
        target_area = port_overlays[i].area;
        target_place = step < 0 ? st_teleport_place(target_area, 0, NULL) : -1;
    }
    describe_place(text, sizeof(text), target_area, target_place);
    port_state_notify("Teleport to %s: F10", text);
}

/* ---- The F1 menu's teleport (port/ui/menu.cpp) ---- */
void port_teleport_select(int area, int place) {
    target_area = area;
    target_place = place;
}

void port_teleport_describe(int area, int place, char *out, int size) {
    describe_place(out, (size_t)size, area, place);
}

void port_quick_slot_file(int slot, char *out, int size) {
    Request r;

    memset(&r, 0, sizeof r);
    r.slot = slot;
    quick_path(out, (size_t)size, &r, 0);
}

void port_teleport_go(void) {
    if (target_area < 0 && !st_teleport_ready()) {
        /* no place to pick yet (the front end of a fresh start): into the game, a new game */
        if (port_state_boot_into_game()) {
            port_state_notify("Teleport: the game started; pick a place with F9");
        }
        return;
    }
    if (target_area < 0) {
        port_teleport_cycle(0);
        if (target_area < 0) {
            return;
        }
    }
    start(PORT_QUICK_TELEPORT, -1, NULL);
    active.area = target_area;
    active.place = target_place;
}

int port_teleport_exact(int area, const int position[3], int heading) {
    PortTeleportPlace p;
    int i, known = 0;

    for (i = 0; i < port_overlay_count; i++) {
        known |= port_overlays[i].area == area;
    }
    if (!known) {
        port_state_notify("Teleport: there is no area %d", area);
        return 0;
    }
    for (i = 0; i < 3; i++) {
        if (position[i] < 0 || position[i] >= 256 << 12) {
            port_state_notify("Teleport: %d is outside the world (0..%d)", position[i], (256 << 12) - 1);
            return 0;
        }
    }
    /* as st_quick_frame fills viewer.warp_return: the cell, then the rest (player_warp adds them back) */
    memset(&p, 0, sizeof p);
    p.area = (unsigned char)area;
    p.x = (unsigned char)(position[0] >> 12);
    p.y = (unsigned char)(position[1] >> 12);
    p.z = (unsigned char)(position[2] >> 12);
    p.dx = (short)(position[0] & 0xfff);
    p.dy = (short)(position[1] & 0xfff);
    p.dz = (short)(position[2] & 0xfff);
    p.yaw = (unsigned short)(heading & 0xfff);
    p.from_area = -3;
    start(PORT_QUICK_TELEPORT, -1, NULL);
    active.area = area;
    active.place = -1;
    active.exact = 1;
    active.to = p;
    return 1;
}

/* ---- The game's side ------------------------------------------------------------------------- */
int port_quick_wanted(void) {
    return active.kind;
}

static void refuse_now(const char *why) {
    if (active.patient) {
        if (!active.refused_logged) {
            port_log("[quick] waiting: %s\n", why);
            active.refused_logged = 1;
        }
        return;
    }
    if (host_seconds() - active.since > KEY_PATIENCE) {
        port_state_notify("%s: %s", kind_names[active.kind], why);
        active.kind = PORT_QUICK_NONE;
    }
}

static void fail_now(const char *why) {
    port_state_notify("%s: %s", kind_names[active.kind], why);
    active.kind = PORT_QUICK_NONE;
}

int port_quick_vblank_end;

static int write_now(const void *image, int size, const PortQuickInfo *info) {
    char path[1024], exact[1100], name[1100];
    QuickHeader h;
    FILE *f;
    int ok;

    describe(name, sizeof(name), &active);
    quick_path(path, sizeof(path), &active, 1);
    memset(&h, 0, sizeof(h));
    memcpy(h.magic, QUICK_MAGIC, 8);
    h.version = QUICK_VERSION;
    h.header_size = sizeof(h);
    h.image_size = (uint32_t)size;
    /* port_vblank counts this vblank before its safe point saves (from st_quick_vblank: counted) */
    h.vblank = port_vblank_count + (port_quick_vblank_end ? 0 : 1);
    h.time = (int64_t)time(NULL);
    h.build_id = port_build_id();
    h.info = *info;
    f = fopen(path, "wb");
    ok = f != NULL && fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(image, 1, (size_t)size, f) == (size_t)size;
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    active.kind = PORT_QUICK_NONE;
    if (!ok) {
        port_state_notify("Quick save: cannot write %s", path);
        return 0;
    }
    /* and the exact state beside it, at the end of this vblank */
    exact_path(exact, sizeof(exact), path);
    port_state_request_save_file(exact);
    port_automap_quick_saved(path); /* the fog beside it: quickN.stamap (port/automap/automap.c) */
    port_state_notify("Quick saved: %s (area %d)", name, info->area);
    return 1;
}

static int read_quick(const char *path, QuickHeader *h, uint8_t *image, size_t max) {
    FILE *f = fopen(path, "rb");
    int ok;

    if (f == NULL) {
        return 0;
    }
    ok = fread(h, sizeof(*h), 1, f) == 1 && memcmp(h->magic, QUICK_MAGIC, 8) == 0 && h->version == QUICK_VERSION &&
         h->header_size == sizeof(*h) && h->image_size <= max &&
         (image == NULL || fread(image, 1, h->image_size, f) == h->image_size);
    fclose(f);
    return ok;
}

static int load_exact_now(void) {
    char path[1024], exact[1100], name[1100];
    QuickHeader h;
    StateHeader s;

    if (image_only) {
        return 0;
    }
    quick_path(path, sizeof(path), &active, 0);
    exact_path(exact, sizeof(exact), path);
    describe(name, sizeof(name), &active);
    if (!read_quick(path, &h, NULL, IMAGE_MAX) || !state_read_header(exact, &s) || s.version != STATE_VERSION ||
        s.build_id != port_build_id() || s.vblank != h.vblank) {
        return 0;
    }
    port_log("[quick] %s: this build's exact state is beside it: loading %s\n", name, exact);
    port_automap_quick_loaded(path); /* (the state's own fog, if it has one, comes after it) */
    port_state_request_load_file(exact);
    active.kind = PORT_QUICK_NONE;
    return 1;
}

static const void *read_now(int size, PortQuickInfo *info) {
    char path[1024], name[1100];
    QuickHeader h;

    quick_path(path, sizeof(path), &active, 0);
    describe(name, sizeof(name), &active);
    if (!read_quick(path, &h, image_buf, sizeof(image_buf))) {
        port_state_notify("Quick load: there is no quick save in %s", name);
        active.kind = PORT_QUICK_NONE;
        return NULL;
    }
    if ((int)h.image_size != size) {
        port_state_notify("Quick load: %s is not a save image of this game's size", name);
        active.kind = PORT_QUICK_NONE;
        return NULL;
    }
    *info = h.info;
    port_automap_quick_loaded(path); /* the fog beside it, if there is one */
    asked = h.info;
    asked_known = 1;
    port_log("[quick] %s: loading the save image (area %d at %d %d %d, written by build %016llx)\n", name, h.info.area,
        h.info.position[0], h.info.position[1], h.info.position[2], (unsigned long long)h.build_id);
    return image_buf;
}

void port_quick_teleport_target(int *area, int *place) {
    *area = active.area;
    *place = active.place;
}

int port_quick_teleport_exact(PortTeleportPlace *out) {
    if (!active.exact) {
        return 0;
    }
    *out = active.to;
    return 1;
}

static void done_now(const PortQuickInfo *now) {
    char name[1100];

    if (active.kind == PORT_QUICK_LOAD) {
        menu_load_reset(); /* the image's own load ended any menu load in progress */
    }
    if (active.kind == PORT_QUICK_NONE) {
        return; /* a save state taken during the load or warp was loaded: no request of this run */
    }
    describe(name, sizeof(name), &active);
    if (active.kind == PORT_QUICK_TELEPORT) {
        port_state_notify("Teleported: area %d at %d %d %d", now->area, now->position[0], now->position[1],
            now->position[2]);
    } else if (asked_known && (asked.area != now->area || asked.position[0] != now->position[0] ||
                                  asked.position[1] != now->position[1] || asked.position[2] != now->position[2])) {
        port_state_notify("Quick loaded: %s, but at area %d %d %d %d, not area %d %d %d %d", name, now->area,
            now->position[0], now->position[1], now->position[2], asked.area, asked.position[0], asked.position[1],
            asked.position[2]);
    } else {
        port_state_notify("Quick loaded: %s (area %d, HP %d/%d)", name, now->area, now->hp, now->max_hp);
    }
    asked_known = 0;
    active.kind = PORT_QUICK_NONE;
}

/* The game calls these from its frame hook: each runs on the host's stack (port_fiber_call_host),
 * so the files and messages leave nothing on the game's. */
typedef struct {
    int kind;
    const char *why;
    const void *image;
    int size;
    const PortQuickInfo *info;
    PortQuickInfo *out;
    const void *pointer;
    int result;
} HostCall;

enum { CALL_REFUSE, CALL_FAIL, CALL_WRITE, CALL_LOAD_EXACT, CALL_READ, CALL_DONE };

static void host_call(void *arg) {
    HostCall *c = arg;

    switch (c->kind) {
    case CALL_REFUSE:
        refuse_now(c->why);
        break;
    case CALL_FAIL:
        fail_now(c->why);
        break;
    case CALL_WRITE:
        c->result = write_now(c->image, c->size, c->info);
        break;
    case CALL_LOAD_EXACT:
        c->result = load_exact_now();
        break;
    case CALL_READ:
        c->pointer = read_now(c->size, c->out);
        break;
    case CALL_DONE:
        done_now(c->info);
        break;
    }
}

static HostCall *call(HostCall *c) {
    port_fiber_call_host(host_call, c);
    return c;
}

void port_quick_refuse(const char *why) {
    HostCall c = { CALL_REFUSE, why, NULL, 0, NULL, NULL, NULL, 0 };

    call(&c);
}

void port_quick_fail(const char *why) {
    HostCall c = { CALL_FAIL, why, NULL, 0, NULL, NULL, NULL, 0 };

    call(&c);
}

int port_quick_write(const void *image, int size, const PortQuickInfo *info) {
    HostCall c = { CALL_WRITE, NULL, image, size, info, NULL, NULL, 0 };

    return call(&c)->result;
}

int port_quick_load_exact(void) {
    HostCall c = { CALL_LOAD_EXACT, NULL, NULL, 0, NULL, NULL, NULL, 0 };

    return call(&c)->result;
}

const void *port_quick_read(int size, PortQuickInfo *info) {
    HostCall c = { CALL_READ, NULL, NULL, size, NULL, info, NULL, 0 };

    return call(&c)->pointer;
}

void port_quick_done(const PortQuickInfo *now) {
    HostCall c = { CALL_DONE, NULL, NULL, 0, now, NULL, NULL, 0 };

    call(&c);
}

/* ---- Each vblank, and the command line ------------------------------------------------------- */
void port_quick_forget(void) {
    active.kind = PORT_QUICK_NONE;
    asked_known = 0;
}

/* in play: ST.EXE runs and the area's frame hook ran in the last few vblanks (not a menu's or the
 * card screen's own loop, not an area load) */
#define PLAY_VBLANKS 8

static int in_play(void) {
    return port_program_current == 3 && port_vblank_count - port_frame_hook_vblank <= PLAY_VBLANKS;
}

void port_quick_vblank(void) {
    if (active.kind == PORT_QUICK_NONE && at_next < at_count && at[at_next].vblank <= port_vblank_count) {
        active = at[at_next++].request;
        active.since = host_seconds();
    }
    if (active.kind != PORT_QUICK_NONE && !active.checked) {
        active.checked = 1;
        switch (active.kind) {
        case PORT_QUICK_LOAD:
            /* this build's exact state beside it: loaded here, wherever the game is */
            if (load_exact_now()) {
                return;
            }
            /* the image outside play: from the machine's boot state straight into ST.EXE, then
             * loaded at the first frame in play (the image is a save: it needs the game running) */
            if (!in_play() && !active.booted) {
                if (!port_state_boot_into_game()) {
                    active.kind = PORT_QUICK_NONE;
                    return;
                }
                active.booted = active.patient = 1;
                active.checked = 0;
            }
            break;
        case PORT_QUICK_SAVE:
            if (port_program_current != 3) {
                fail_now("only in the game (the front end has no save data yet)");
                return;
            }
            break; /* the frame hook in play, else the game's vblank (a menu: game/st_quicksave.c) */
        case PORT_QUICK_TELEPORT:
            /* the command line's from the front end: into ST.EXE first */
            if (port_program_current != 3 && !active.booted) {
                if (!port_state_boot_into_game()) {
                    active.kind = PORT_QUICK_NONE;
                    return;
                }
                active.booted = active.patient = 1;
                active.checked = 0;
            }
            break;
        }
    }
    if (active.kind != PORT_QUICK_NONE && !active.patient && host_seconds() - active.since > KEY_PATIENCE + 1.0) {
        /* (the game never took it: a scene, an area load that went on) */
        port_state_notify("%s: not now, try again in play", kind_names[active.kind]);
        active.kind = PORT_QUICK_NONE;
    }
}

/* SLOT or FILE */
static void parse_target(const char *text, Request *r) {
    char *end;
    long value = strtol(text, &end, 10);

    if (*text != 0 && *end == 0 && value >= 0 && value < PORT_QUICK_SLOTS) {
        r->slot = (int)value;
    } else {
        r->slot = -1;
        snprintf(r->path, sizeof(r->path), "%s", text);
    }
}

static AtRequest *add_at(int kind, unsigned int vblank) {
    AtRequest *a;

    if (at_count == MAX_AT) {
        fprintf(stderr, "at most %d quick save, quick load and teleport requests\n", MAX_AT);
        exit(1);
    }
    a = &at[at_count++];
    memset(a, 0, sizeof(*a));
    a->vblank = vblank;
    a->request.kind = kind;
    a->request.patient = 1;
    return a;
}

/* [VBLANK:]REST: the vblank (0 without) and REST (a drive letter is not a vblank) */
static const char *split_vblank(const char *text, unsigned int *vblank, int required) {
    char *end;
    unsigned long v = strtoul(text, &end, 10);

    if (text[0] >= '0' && text[0] <= '9' && *end == ':') {
        *vblank = (unsigned int)v;
        return end + 1;
    }
    if (required) {
        fprintf(stderr, "wants VBLANK:..., not %s\n", text);
        exit(1);
    }
    *vblank = 0;
    return text;
}

int port_quick_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    if (strcmp(arg, "--quick-image-only") == 0) {
        image_only = 1;
        return 1;
    }
    if (*i + 1 >= argc) {
        return 0;
    }
    if (strcmp(arg, "--quick-save-at") == 0) {
        unsigned int v;
        const char *rest = split_vblank(argv[++*i], &v, 1);

        parse_target(rest, &add_at(PORT_QUICK_SAVE, v)->request);
        return 1;
    }
    if (strcmp(arg, "--quick-load") == 0) {
        unsigned int v;
        const char *rest = split_vblank(argv[++*i], &v, 0);

        parse_target(rest, &add_at(PORT_QUICK_LOAD, v)->request);
        return 1;
    }
    if (strcmp(arg, "--teleport") == 0) {
        /* [VBLANK:]AREA[:PLACE]: a vblank only with three numbers; PLACE counts from 1 */
        const char *text = argv[++*i];
        unsigned int n[3] = { 0, 0, 0 };
        int count = sscanf(text, "%u:%u:%u", &n[0], &n[1], &n[2]);
        AtRequest *a;
        int place;

        if (count < 1) {
            fprintf(stderr, "--teleport wants [VBLANK:]AREA[:PLACE], not %s\n", text);
            exit(1);
        }
        if ((count == 3 ? n[1] : n[0]) >= 48) {
            fprintf(stderr, "--teleport: there is no area %u (0..47; VBLANK:AREA:PLACE with a vblank)\n",
                count == 3 ? n[1] : n[0]);
            exit(1);
        }
        a = add_at(PORT_QUICK_TELEPORT, count == 3 ? n[0] : 0);
        a->request.area = (int)(count == 3 ? n[1] : n[0]);
        place = (int)(count == 3 ? n[2] : count == 2 ? n[1] : 1);
        a->request.place = place > 0 ? place - 1 : 0;
        a->request.slot = -1;
        return 1;
    }
    return 0;
}

const char *port_quick_usage(void) {
    return "quick saves (docs/SAVE_STATES.md; F2 save, F4 load, in the slot F6 picks):\n"
           "  --quick-save-at VBLANK:SLOT|FILE  a quick save once in play at or after that vblank\n"
           "  --quick-load [VBLANK:]SLOT|FILE   a quick load once in play (this build's exact state beside\n"
           "                    it if there is one, else the save image)\n"
           "  --quick-image-only  quick loads load the save image even when the exact state would do\n"
           "  --teleport [VBLANK:]AREA[:PLACE]  warp to arrival point PLACE (from 1) of AREA once in play\n"
           "                    (F9/Shift+F9 pick one, F10 goes)\n";
}
