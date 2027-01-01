/*
 * Quick saves and the teleport, the host's side (port/include/port/quicksave.h,
 * docs/SAVE_STATES.md): the requests from the keys and the command line, the files, the messages.
 * The game's side is game/st_quicksave.c.
 *
 * Files: the current save slot's ring of three, <data>/saves/slotNN/quick/q0..q2.stquick (the PC header below, then
 * the StSaveData image; port/platform/save_slots.c), each with q<N>.ststate beside it, the exact save state taken at
 * the end of the same vblank (and q<N>.stamap, the automap's fog). F2 writes into a member that holds no quick save
 * (none, or one that does not read), else into the oldest; F4 loads the newest. Nothing is renamed: each F2 writes
 * one member's files, as before. Old and new are told apart by the header's stamp (time, then vblank).
 *
 * F2 writes both; F4 loads the state when it is the one taken with this quick save by this build, else the quick
 * save's image. The pair is tied by a stamp in both headers: the state's StateHeader.time is the quick save's
 * QuickHeader.time (set from it, not from the clock: port_state_request_quick_save), and its vblank is the quick
 * save's. A state is used only when its build, time and vblank are the quick save's: a state left from an earlier
 * F2 (an older build's, or this build's when the newer state could not be written) never loads in place of the
 * quick save beside it. Two F2s match only if made by the same build in the same second at the same vblank count.
 */
#include "quicksave.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include <port/disc_release.h>
#include <port/mods.h>
#include <port/automap.h>
#include <port/host.h>
#include <port/scripts.h>
#include <port/areas.h>
#include <port/names.h>
#include <port/overlays.h>
#include <port/quicksave.h>
#include <port/run_clock.h>
#include <port/savestate.h>
#include <port/voice_disc.h>

#include "data_dir.h"
#include "save_file.h"
#include "save_slots.h"
#include "saves.h"
#include "state_file.h"
#include "../sdk/menu_load.h"

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

#define IMAGE_MAX SAVE_FILE_IMAGE_MAX
#define KEY_PATIENCE 2.0 /* seconds a key's request waits for the game */
#define MAX_AT 16
#define RING 3 /* the quick saves kept per save slot */

uint64_t port_build_id(void); /* port/platform/savestate.c */
int port_state_boot_into_game(void);

/* (save_file.h's header: time and vblank are the pair's stamp, the exact state beside it has the same) */
typedef SaveFileHeader QuickHeader;

typedef struct {
    int kind;              /* PORT_QUICK_ */
    int ring;              /* a save slot's ring (F2, F4): path is set once the member is chosen */
    int slot;              /* that ring's slot (0 the current one); it becomes the current one when it is done */
    char path[1024];       /* the quick save's file ("" a ring's member not chosen yet) */
    int area, place;       /* a teleport */
    char area_name[104];   /* the area's, "my-mod/sunken_hall", until the mods are in; "" none */
    int exact;             /* a teleport to `to`, not to an arrival point */
    PortTeleportPlace to;
    int for_report;        /* the problem report's: the image and its map only, its messages in the log alone */
    int patient;           /* the command line's: waits as long as it takes */
    double since;
    int refused_logged;
    int checked;           /* port_quick_vblank has looked at it once */
    int booted;            /* the machine was reset into ST.EXE for it */
    int no_exact;          /* (a load) the exact state is not used: the image is loaded */
    char fallback[64];     /* (a load) why the exact state was not used, for the message ("" none to tell) */
} Request;

static Request active;     /* kind PORT_QUICK_NONE: none */
static Request handed;     /* the load last handed to the save states (port_quick_exact_failed takes it back) */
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

static const char *const kind_names[] = { "", "Save", "Load", "Teleport" };

/* a message about the active request: on the screen, or for a report's in the log alone */
static void tell(const char *format, ...) __attribute__((__format__(__printf__, 1, 2)));
static void tell(const char *format, ...) {
    char text[1200];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (active.for_report) {
        port_log("[quick] (for a report) %s\n", text);
    } else {
        port_state_notify("%s", text);
    }
}

static void quick_path(char *out, size_t size, const Request *r) {
    snprintf(out, size, "%s", r->path);
}

/* the exact state beside a quick save: <file without .stquick>.ststate */
static void exact_path(char *out, size_t size, const char *quick) {
    save_file_sidecar(out, size, quick, "ststate");
}

/* the slot of a ring's request */
static int slot_of(const Request *r) {
    return r->slot != 0 ? r->slot : port_save_slot();
}

/* the name a message gives the save: "" for the current slot's ring (nothing to name: "Saved"), another slot's name,
 * else its file */
static void describe(char *out, size_t size, const Request *r) {
    if (r->ring && slot_of(r) != port_save_slot()) {
        port_save_slot_name(r->slot, out, size);
    } else {
        snprintf(out, size, "%s", r->ring ? "" : r->path);
    }
}

/* a ring's save written or loaded: its slot is the one played now */
static void slot_done(const Request *r) {
    if (r->ring) {
        port_save_slot_make_current(slot_of(r));
        port_save_slot_played(); /* (slot.ini: last_played) */
    }
}

/* "what" or "what: name" */
static void notify_named(const char *what, const char *name) {
    if (name[0] == 0) {
        port_state_notify("%s", what);
    } else {
        port_state_notify("%s: %s", what, name);
    }
}

/* a load found nothing to load */
static void notify_nothing(const Request *r) {
    if (r->ring) {
        port_state_notify("Load: no quick save yet");
    } else {
        port_state_notify("Load: nothing saved in %s", r->path);
    }
}

static void start(int kind, int ring, const char *path) {
    memset(&active, 0, sizeof(active));
    active.kind = kind;
    active.ring = ring;
    if (path != NULL) {
        snprintf(active.path, sizeof(active.path), "%s", path);
    }
    active.since = port_run_seconds();
}

void port_quick_request_save(void) {
    start(PORT_QUICK_SAVE, 1, NULL);
}

void port_quick_request_load(void) {
    start(PORT_QUICK_LOAD, 1, NULL);
}

void port_quick_request_save_in(int slot) {
    start(PORT_QUICK_SAVE, 1, NULL);
    active.slot = slot;
}

void port_quick_request_load_from(int slot, const char *path) {
    start(PORT_QUICK_LOAD, 1, path);
    active.slot = slot;
}

void port_quick_request_report_save(const char *path) {
    start(PORT_QUICK_SAVE, 0, path);
    active.for_report = 1;
}

int port_quick_report_save_waits(void) {
    return active.kind == PORT_QUICK_SAVE && active.for_report;
}

void port_quick_report_save_cancel(void) {
    if (port_quick_report_save_waits()) {
        active.kind = PORT_QUICK_NONE;
    }
}

/* ---- The teleport's target (F9, F10) -------------------------------------------------------- */
static int target_area = -1, target_place;

static int area_index(int area) {
    int i;

    for (i = 0; i < port_areas_count(); i++) {
        if (port_areas_at(i) == area) {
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
        port_state_notify("Teleport: start the game first");
        return;
    }
    if (target_area < 0 || step == 0) {
        target_area = port_areas_at(0);
        target_place = -1;
        step = 1;
    }
    for (tries = 0; tries < 4 * PORT_AREAS_ROOM * 24; tries++) {
        int n = st_teleport_place(target_area, 0, NULL);
        int i;

        target_place += step;
        if (target_place >= 0 && target_place < n) {
            break;
        }
        i = (area_index(target_area) + (step < 0 ? port_areas_count() - 1 : 1)) % port_areas_count();
        target_area = port_areas_at(i);
        target_place = step < 0 ? st_teleport_place(target_area, 0, NULL) : -1;
    }
    describe_place(text, sizeof(text), target_area, target_place);
    port_log("[quick] teleport target: %s\n", text);
    port_state_notify("Teleport to area %d, point %d of %d", target_area, target_place + 1,
        st_teleport_place(target_area, 0, NULL));
}

/* ---- The F1 menu's teleport (port/ui/menu.cpp) ---- */
void port_teleport_select(int area, int place) {
    target_area = area;
    target_place = place;
}

void port_teleport_describe(int area, int place, char *out, int size) {
    describe_place(out, (size_t)size, area, place);
}

void port_teleport_go(void) {
    if (target_area < 0 && !st_teleport_ready()) {
        /* no place to pick yet (the front end of a fresh start): into the game, a new game */
        if (port_state_boot_into_game()) {
            port_state_notify("Teleport: choose a place first");
        }
        return;
    }
    if (target_area < 0) {
        port_teleport_cycle(0);
        if (target_area < 0) {
            return;
        }
    }
    start(PORT_QUICK_TELEPORT, 0, NULL);
    active.area = target_area;
    active.place = target_place;
}

/* fills `out` with an exact position's teleport; 0 with a message when it is outside the world. Whether there is such an
 * area is known once the mods are in, after the command line is read */
static int exact_target(int area, const int position[3], int heading, Request *out) {
    PortTeleportPlace p;
    int i;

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
    out->area = area;
    out->place = -1;
    out->exact = 1;
    out->to = p;
    return 1;
}

int port_teleport_exact(int area, const int position[3], int heading) {
    Request target = { 0 };

    if (!port_areas_has(area)) {
        port_state_notify("Teleport: there is no area %d", area);
        return 0;
    }
    if (!exact_target(area, position, heading, &target)) {
        return 0;
    }
    start(PORT_QUICK_TELEPORT, 0, NULL);
    active.area = target.area;
    active.place = target.place;
    active.exact = target.exact;
    active.to = target.to;
    return 1;
}

/* ---- The game's side ------------------------------------------------------------------------- */
int port_quick_wanted(void) {
    return active.kind;
}

static void refuse_now(const char *why) {
    if (port_quick_taking) {
        return;
    }
    if (active.patient) {
        if (!active.refused_logged) {
            port_log("[quick] waiting: %s\n", why);
            active.refused_logged = 1;
        }
        return;
    }
    if (port_run_seconds() - active.since > KEY_PATIENCE) {
        tell("%s: %s", kind_names[active.kind], why);
        active.kind = PORT_QUICK_NONE;
    }
}

static void fail_now(const char *why) {
    tell("%s: %s", kind_names[active.kind], why);
    active.kind = PORT_QUICK_NONE;
}

int port_quick_vblank_end;
int port_quick_taking;

static int read_quick(const char *path, QuickHeader *h, uint8_t *image, size_t max) {
    return save_file_read(path, h, image, max);
}

/* ---- The ring: a save slot's last three quick saves --------------------------------------------------- */
static void ring_member(int slot, char *out, size_t size, int i, int create) {
    char folder[900];

    port_save_slot_folder_of(slot, folder, sizeof folder, "quick", create);
    snprintf(out, size, "%s/q%d.stquick", folder, i);
}

/* a written after b (the stamp: time, then the vblank, which goes up within a run) */
static int newer(const QuickHeader *a, const QuickHeader *b) {
    return a->time > b->time || (a->time == b->time && a->vblank > b->vblank);
}

/* the member F4 loads, the newest quick save that reads (-1: none), or with for_save the one F2 writes: the first
 * that holds none that reads, else the oldest */
static int ring_pick(int slot, int for_save) {
    QuickHeader h, best;
    int i, pick = -1;

    memset(&best, 0, sizeof best);
    for (i = 0; i < RING; i++) {
        char path[1024];

        ring_member(slot, path, sizeof path, i, 0);
        if (!read_quick(path, &h, NULL, IMAGE_MAX)) {
            if (for_save) {
                return i;
            }
            continue;
        }
        if (pick < 0 || (for_save ? newer(&best, &h) : newer(&h, &best))) {
            pick = i;
            best = h;
        }
    }
    return pick;
}

int port_quick_newest(char *out, int size) {
    int i = ring_pick(port_save_slot(), 0);

    if (i < 0) {
        return 0;
    }
    ring_member(port_save_slot(), out, (size_t)size, i, 0);
    return 1;
}

/* a ring load's member chosen (the newest): 0 with a message when the slot has none */
static int ring_resolve_load(Request *r) {
    int i;

    if (!r->ring || r->path[0] != 0) {
        return 1;
    }
    i = ring_pick(slot_of(r), 0);
    if (i < 0) {
        notify_nothing(r);
        return 0;
    }
    ring_member(slot_of(r), r->path, sizeof r->path, i, 0);
    port_log("[quick] slot %d: the newest quick save is q%d\n", slot_of(r), i);
    return 1;
}

/* a quick save asked for in another slot than the current one: only into a slot with no saves (looked at again here:
 * the menu's answer may be old) */
static int slot_free(int slot) {
    static PortSaveEntry one;

    return slot == port_save_slot() || port_saves_list(slot, 1, 1, &one, 1) == 0;
}

static int write_now(const void *image, int size, const PortQuickInfo *info) {
    char path[1024], exact[1100], name[1100], thumb[1100];
    QuickHeader h;
    char *mods;
    int ok;

    describe(name, sizeof(name), &active);
    if (active.ring && !slot_free(slot_of(&active))) {
        port_log("[quick] slot %d holds another playthrough's saves: nothing written\n", active.slot);
        port_state_notify("Save: %s holds another playthrough", name);
        active.kind = PORT_QUICK_NONE;
        return 0;
    }
    if (active.ring) {
        int i = ring_pick(slot_of(&active), 1);

        ring_member(slot_of(&active), active.path, sizeof active.path, i, 1);
        port_log("[quick] slot %d: F2 writes q%d\n", slot_of(&active), i);
    }
    quick_path(path, sizeof(path), &active);
    save_file_header(&h, SAVE_KIND_QUICK, size, info, port_build_id());
    /* port_vblank counts this vblank before its safe point saves (from st_quick_vblank: counted) */
    h.vblank = port_vblank_count + (port_quick_vblank_end ? 0 : 1);
    if (!active.for_report) {
        save_thumb_capture(); /* (the last picture presented: this play frame's) */
    }
    mods = port_scripts_save();
    ok = save_file_write(path, &h, image, mods);
    free(mods);
    active.kind = PORT_QUICK_NONE;
    if (!ok) {
        tell("Save: cannot write %s", path);
        return 0;
    }
    if (active.for_report) {
        port_automap_quick_saved(path);
        port_log("[quick] saved for a report (area %d)\n", info->area);
        return 1;
    }
    /* and the exact state beside it, at the end of this vblank, with this file's stamp */
    exact_path(exact, sizeof(exact), path);
    port_state_request_quick_save(exact, h.time);
    port_automap_quick_saved(path); /* the fog beside it: qN.stamap (port/automap/automap.c) */
    save_file_sidecar(thumb, sizeof thumb, path, "stthumb");
    save_thumb_write(thumb); /* and its picture: qN.stthumb */
    port_log("[quick] saved: %s (area %d)\n", path, info->area);
    notify_named("Saved", name);
    slot_done(&active);
    return 1;
}

/* the image is loaded instead of the exact state, because of `why` ("" none to tell) */
static int no_exact(const char *why) {
    active.no_exact = 1;
    snprintf(active.fallback, sizeof(active.fallback), "%s", why);
    if (why[0] != 0) {
        port_log("[quick] the exact state is not used: %s\n", why);
    }
    return 0;
}

int port_quick_exact_check(const char *quick, char *why, int size) {
    char exact[1100];
    QuickHeader h;
    StateHeader s;
    const char *reason = NULL;

    exact_path(exact, sizeof(exact), quick);
    if (!read_quick(quick, &h, NULL, IMAGE_MAX)) {
        reason = ""; /* (no quick save: its load says so) */
    } else {
        port_state_flush(); /* (a state still being written is complete first) */
        if (!state_read_header(exact, &s)) {
            FILE *f = fopen(exact, "rb");

            reason = f == NULL ? "no state" : "state damaged";
            if (f != NULL) {
                fclose(f);
            }
        } else if (s.version != STATE_VERSION || s.header_size != sizeof(s) || s.build_id != port_build_id()) {
            reason = "state from another build";
        } else if (s.mods != (port_mods_fingerprint() ^ port_disc_release_mark() ^ port_voice_disc_mark())) {
            reason = "state with other mods";
        } else if (s.time != h.time || s.vblank != h.vblank) {
            /* not this quick save's: an earlier F2's left beside it (or a later one's, its quick save not written) */
            reason = s.time < h.time || (s.time == h.time && s.vblank < h.vblank) ? "state from an earlier save"
                                                                                : "state does not match";
        }
    }
    if (why != NULL && size > 0) {
        snprintf(why, (size_t)size, "%s", reason != NULL ? reason : "");
    }
    return reason == NULL;
}

int port_quick_image_only(void) {
    return image_only;
}

static int load_exact_now(void) {
    char path[1024], exact[1100], name[1100], why[64];

    if (active.no_exact) {
        return 0;
    }
    if (image_only) {
        return no_exact("");
    }
    quick_path(path, sizeof(path), &active);
    exact_path(exact, sizeof(exact), path);
    describe(name, sizeof(name), &active);
    if (!port_quick_exact_check(path, why, sizeof why)) {
        return no_exact(why);
    }
    port_log("[quick] %s: this build's exact state is beside it: loading %s\n", path, exact);
    port_scripts_game_loaded(path);
    port_automap_quick_loaded(path); /* (the state's own fog, if it has one, comes after it) */
    port_state_request_quick_load(exact, name);
    handed = active;
    active.kind = PORT_QUICK_NONE;
    return 1;
}

void port_quick_exact_loaded(void) {
    if (handed.kind == PORT_QUICK_LOAD) {
        slot_done(&handed);
    }
    handed.kind = PORT_QUICK_NONE;
}

void port_quick_exact_failed(const char *why) {
    port_saves_exact_failed(why); /* (a load from the Load screen: it loads the image itself) */
    if (handed.kind != PORT_QUICK_LOAD) {
        return;
    }
    active = handed;
    handed.kind = PORT_QUICK_NONE;
    active.checked = 0; /* port_quick_vblank takes it again, with the image */
    active.since = port_run_seconds();
    no_exact(why);
}

static const void *read_now(int size, PortQuickInfo *info) {
    char path[1024], name[1100];
    QuickHeader h;

    quick_path(path, sizeof(path), &active);
    describe(name, sizeof(name), &active);
    if (!read_quick(path, &h, image_buf, sizeof(image_buf))) {
        notify_nothing(&active);
        active.kind = PORT_QUICK_NONE;
        return NULL;
    }
    if ((int)h.image_size != size) {
        port_state_notify("Load: %s is not a valid save (wrong size)", path);
        active.kind = PORT_QUICK_NONE;
        return NULL;
    }
    *info = h.info;
    port_scripts_game_loaded(path);
    port_automap_quick_loaded(path); /* the fog beside it, if there is one */
    asked = h.info;
    asked_known = 1;
    port_log("[quick] %s: loading the save image (area %d at %d %d %d, written by build %016llx)\n", path, h.info.area,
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
        const char *place = st_names_area(now->area);

        port_log("[quick] Teleported: area %d at %d %d %d\n", now->area, now->position[0], now->position[1],
            now->position[2]);
        if (place != NULL && place[0] != 0) {
            port_state_notify("Teleported: %s", place);
        } else {
            port_state_notify("Teleported: area %d", now->area);
        }
    } else if (asked_known && (asked.area != now->area || asked.position[0] != now->position[0] ||
                                  asked.position[1] != now->position[1] || asked.position[2] != now->position[2])) {
        port_log("[quick] loaded at area %d %d %d %d, not area %d %d %d %d\n", now->area, now->position[0],
            now->position[1], now->position[2], asked.area, asked.position[0], asked.position[1], asked.position[2]);
        port_state_notify("Loaded quick save%s%s, but at another place", name[0] ? ": " : "", name);
    } else {
        port_log("[quick] loaded: %s (area %d, HP %d/%d)\n", active.path, now->area, now->hp, now->max_hp);
        if (active.fallback[0] != 0) {
            port_state_notify("Loaded quick save%s%s (%s)", name[0] ? ": " : "", name, active.fallback);
        } else {
            port_state_notify("Loaded quick save%s%s", name[0] ? ": " : "", name);
        }
    }
    if (active.kind == PORT_QUICK_LOAD) {
        slot_done(&active);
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
    port_quick_taking = 0;
    active.kind = PORT_QUICK_NONE;
    handed.kind = PORT_QUICK_NONE;
    asked_known = 0;
}

/* in play: ST.EXE runs and the area's frame hook ran in the last few vblanks (not a menu's or the
 * card screen's own loop, not an area load) */
#define PLAY_VBLANKS 8

static int in_play(void) {
    return port_program_current == 3 && port_vblank_count - port_frame_hook_vblank <= PLAY_VBLANKS + (unsigned int)port_slow_tick_vblanks();
}

void port_quick_vblank(void) {
    if (active.kind == PORT_QUICK_NONE && at_next < at_count && at[at_next].vblank <= port_vblank_count) {
        active = at[at_next++].request;
        active.since = port_run_seconds();
    }
    if (active.kind != PORT_QUICK_NONE && !active.checked) {
        active.checked = 1;
        switch (active.kind) {
        case PORT_QUICK_LOAD: {
            char path[1024];
            QuickHeader h;

            /* the slot's newest (F4); none: the game is left as it is (not reset into a new one) */
            if (!ring_resolve_load(&active)) {
                active.kind = PORT_QUICK_NONE;
                return;
            }
            /* this build's exact state beside it: loaded here, wherever the game is */
            if (load_exact_now()) {
                return;
            }
            quick_path(path, sizeof(path), &active);
            if (!read_quick(path, &h, NULL, IMAGE_MAX)) {
                /* nothing to load: the game is left as it is (not reset into a new one) */
                notify_nothing(&active);
                active.kind = PORT_QUICK_NONE;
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
        }
        case PORT_QUICK_SAVE:
            if (port_program_current != 3) {
                fail_now("only during play");
                return;
            }
            break; /* the frame hook in play, else the game's vblank (a menu: game/st_quicksave.c) */
        case PORT_QUICK_TELEPORT:
            if (active.area_name[0] != 0) {
                active.area = port_area_number(active.area_name);
                active.to.area = (unsigned char)active.area;
            }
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
    if (active.kind != PORT_QUICK_NONE && !active.patient && !port_quick_taking &&
        port_run_seconds() - active.since > KEY_PATIENCE + 1.0) {
        /* (the game never took it: a scene, an area load that went on) */
        tell("%s: not now, try again in play", kind_names[active.kind]);
        active.kind = PORT_QUICK_NONE;
    }
}

/* FILE, or "" the current save slot's ring (as F2 / F4) */
static void parse_target(const char *text, Request *r) {
    r->ring = *text == 0;
    snprintf(r->path, sizeof(r->path), "%s", text);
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

/* VBLANK (REST "": the ring), VBLANK:REST, or REST alone unless required: the vblank (0 without) and REST (a drive
 * letter is not a vblank) */
static const char *split_vblank(const char *text, unsigned int *vblank, int required) {
    char *end;
    unsigned long v = strtoul(text, &end, 10);

    if (text[0] >= '0' && text[0] <= '9' && (*end == ':' || *end == 0)) {
        *vblank = (unsigned int)v;
        return *end == ':' ? end + 1 : end;
    }
    if (required) {
        fprintf(stderr, "wants VBLANK or VBLANK:FILE, not %s\n", text);
        exit(1);
    }
    *vblank = 0;
    return text;
}

/* `text` with an area's name in it, "300:my-mod/hall:1": the name (made "" when there is none), and in `numbers` the same
 * with 0 in its place. 0: it is too long */
static int take_area_name(const char *text, char *name, char *numbers, size_t numbers_size) {
    const size_t name_size = sizeof((Request *)0)->area_name;
    const char *slash = strchr(text, '/');
    const char *start = slash, *end;

    name[0] = 0;
    if (slash == NULL) {
        return (size_t)snprintf(numbers, numbers_size, "%s", text) < numbers_size;
    }
    while (start > text && start[-1] != ':') {
        start--;
    }
    end = strchr(slash, ':') != NULL ? strchr(slash, ':') : slash + strlen(slash);
    return (size_t)snprintf(name, name_size, "%.*s", (int)(end - start), start) < name_size &&
           (size_t)snprintf(numbers, numbers_size, "%.*s0%s", (int)(start - text), text, end) < numbers_size;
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
        char name[sizeof((Request *)0)->area_name] = "";
        char numbers[64];
        unsigned int n[3] = { 0, 0, 0 };
        int count;
        AtRequest *a;
        int place;

        if (!take_area_name(text, name, numbers, sizeof(numbers))) {
            fprintf(stderr, "--teleport: %s is too long\n", text);
            exit(1);
        }
        count = sscanf(numbers, "%u:%u:%u", &n[0], &n[1], &n[2]);
        if (count < 1) {
            fprintf(stderr, "--teleport wants [VBLANK:]AREA[:PLACE], not %s\n", text);
            exit(1);
        }
        if ((count == 3 ? n[1] : n[0]) >= PORT_AREAS_ROOM) {
            fprintf(stderr, "--teleport: there is no area %u (VBLANK:AREA:PLACE with a vblank)\n",
                count == 3 ? n[1] : n[0]);
            exit(1);
        }
        a = add_at(PORT_QUICK_TELEPORT, count == 3 ? n[0] : 0);
        a->request.area = (int)(count == 3 ? n[1] : n[0]);
        place = (int)(count == 3 ? n[2] : count == 2 ? n[1] : 1);
        a->request.place = place > 0 ? place - 1 : 0;
        snprintf(a->request.area_name, sizeof(a->request.area_name), "%s", name);
        return 1;
    }
    if (strcmp(arg, "--teleport-to") == 0) {
        const char *text = argv[++*i];
        Request *request = &add_at(PORT_QUICK_TELEPORT, 0)->request;
        char numbers[128];
        int area, position[3], heading, end = 0;

        if (!take_area_name(text, request->area_name, numbers, sizeof(numbers)) ||
            sscanf(numbers, "%d:%d:%d:%d:%d%n", &area, &position[0], &position[1], &position[2], &heading, &end) != 5 ||
            numbers[end] != '\0' || !exact_target(area, position, heading, request)) {
            fprintf(stderr, "--teleport-to wants AREA:X:Y:Z:HEADING, not %s\n", text);
            exit(1);
        }
        return 1;
    }
    return 0;
}

const char *port_quick_usage(void) {
    return "quick saves (docs/SAVE_STATES.md; F2 saves, F4 loads, in the current save slot):\n"
           "  --quick-save-at VBLANK[:FILE]  a quick save (and the exact state beside it) once in play at or after\n"
           "                    that vblank, as F2: into the save slot's ring, or FILE\n"
           "  --quick-load VBLANK|[VBLANK:]FILE  a quick load once in play, as F4: the save slot's newest, or FILE\n"
           "                    (the exact state beside it if this build made it with this quick save, else the\n"
           "                    save image)\n"
           "  --quick-image-only  quick loads load the save image even when the exact state would do\n"
           "  --teleport [VBLANK:]AREA[:PLACE]  warp to arrival point PLACE (from 1) of AREA once in play\n"
           "                    (AREA here and below: a number, or a mod's by name, my-mod/sunken_hall)\n"
           "                    (F9/Shift+F9 pick one, F10 goes)\n"
           "  --teleport-to AREA:X:Y:Z:HEADING  warp to that place once in play (4096 a cell, y down; 4096 a turn)\n";
}
