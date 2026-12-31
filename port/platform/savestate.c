/*
 * Save states (port/include/port/savestate.h, docs/SAVE_STATES.md): the whole running game in a
 * file, and back.
 *
 * When. Only at the safe point, the end of a simulated vertical blank (port_vblank's last call):
 * the game is inside VSync (or a busy wait), its vblank's work done. The game runs on its own
 * fiber (port/platform/fiber.c); at the safe point it switches to the host's stack, which does the
 * work, and switches back. A load replaces the game's stack too, so the game goes on from the
 * vblank the state was saved at, in whatever program and overlay it was in then.
 *
 * What. Everything the game's run depends on, in this order (sync_all): main RAM, the scratchpad
 * and the mailbox; every image's .data and .bss (ST.EXE, the front-end programs, all 36 overlays);
 * the game's stack; the SDK (the vblank count, events, the card's open files, the CD drive and its
 * stream ring, the heaps, rand, the pads, LIBPRESS/MDEC, LIBSND/LIBSPU); the overlay installed; the
 * GPU (VRAM, the drawing state, the display); the GTE; the SPU (registers, sound RAM, voices,
 * envelopes, reverb); the XA decoder and the streams into the CD input with what they hold; and in
 * the comparison build the input replay. Not in a state: what belongs to the host (the window, the
 * audio device, the log, the options, files, the --card image).
 *
 * Same build only. The stack holds return addresses, and the game's memory holds pointers (into
 * main RAM, to the program's globals and functions, into the stack). So main RAM and the stack are
 * at fixed addresses (memory.c, fiber.c), the program is linked without ASLR (CMakeLists.txt), and
 * a state carries a build id, a hash of the program's code and section layout: a state from another
 * build is refused with a message. Quick saves (port/platform/quicksave.c) are the across-builds
 * kind.
 *
 * The file: port/platform/state_file.h. Written by a thread of its own, so the game waits only for
 * the copy into memory.
 */
#ifndef _WIN32
#define _GNU_SOURCE 1 /* dl_iterate_phdr */
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <pthread.h>
#include <sys/stat.h>
#include <link.h>
#endif

#include <port/disc_release.h>
#include <port/mods.h>
#include <port/asan.h>
#include <port/automap.h>
#include <port/hud_fade.h>
#include <port/status_hud.h>
#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/images.h>
#include <port/platform.h>
#include <port/run_clock.h>
#include <port/savestate.h>
#include <port/scripts.h>
#include <port/seam.h>
#include <port/replay.h>
#include <port/voice_disc.h>
#include <audio.h>

#include "../gte/gte.h"
#include "../gte/libgte.h"
#include "data_dir.h"
#include "fiber.h"
#include "../render/render.h"
#include "../sdk/menu_load.h"
#include "keys.h"
#include "../sdk/intro_skip.h"
#include "quicksave.h"
#include "saves.h"
#include "setup_preview_child.h"
#include "state_file.h"

extern unsigned int port_frame_hook_calls; /* game/st_overlay.c */
extern int port_overlay_area;
extern int port_program_current;

#define MAX_SAVE_AT 64

/* ---- Messages and the on-screen line ------------------------------------------------------- */
static char message[512] = "";
static double message_until; /* host seconds */

void port_state_notify(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    port_log("[state] %s\n", message);
    /* the game's font has no backslash (it drew '?'): the picture's copy of a Windows path uses '/' */
    for (char *c = message; *c; c++) {
        if (*c == '\\') {
            *c = '/';
        }
    }
    message_until = port_run_seconds() + 3.0;
}

void port_state_notify_hold(double seconds) {
    message_until = port_run_seconds() + seconds;
}

const char *port_state_message(void) {
    return message;
}

const char *port_state_osd_text(void) {
    return message[0] != 0 && port_run_seconds() < message_until ? message : NULL;
}

/* ---- Requests ------------------------------------------------------------------------------- */
enum { REQUEST_NONE, REQUEST_SAVE, REQUEST_LOAD };

static int request;
static int request_slot; /* -1: request_path */
static char request_path[1024];
/* a quick save's state (F2, F4: port/platform/quicksave.c): saved with the quick save's stamp and no message of its
 * own; loaded with "Loaded: <request_name>", and a file that cannot be loaded hands back to the quick save */
static int request_quick;
static int64_t request_stamp;
static char request_name[1100];

typedef struct {
    unsigned int vblank;
    int slot;
    const char *path;
} SavePoint;

static SavePoint save_at[MAX_SAVE_AT]; /* --save-state-at, sorted */
static int save_at_count, save_at_next;
static int load_pending, load_at_vblank, load_slot = -1;
static unsigned int load_vblank;
static const char *load_path;

void port_state_request_save(int slot) {
    request = REQUEST_SAVE;
    request_slot = slot;
    request_quick = 0;
}

void port_state_request_load(int slot) {
    request = REQUEST_LOAD;
    request_slot = slot;
    request_quick = 0;
}

void port_state_request_save_file(const char *path) {
    snprintf(request_path, sizeof(request_path), "%s", path);
    request = REQUEST_SAVE;
    request_slot = -1;
    request_quick = 0;
}

void port_state_request_load_file(const char *path) {
    snprintf(request_path, sizeof(request_path), "%s", path);
    request = REQUEST_LOAD;
    request_slot = -1;
    request_quick = 0;
}

void port_state_request_quick_save(const char *path, int64_t stamp) {
    port_state_request_save_file(path);
    request_quick = 1;
    request_stamp = stamp;
}

void port_state_request_quick_load(const char *path, const char *name) {
    port_state_request_load_file(path);
    request_quick = 1;
    snprintf(request_name, sizeof(request_name), "%s", name);
}

static void slot_path(char *out, size_t size, int slot, int create) {
    char folder[900];

    port_data_folder(folder, sizeof(folder), "states", create);
    snprintf(out, size, "%s/slot%d.ststate", folder, slot);
}

int port_state_pending(void) {
    return request != REQUEST_NONE;
}

void port_state_slot_file(int slot, char *out, int size) {
    slot_path(out, (size_t)size, slot, 0);
}

static void describe(char *out, size_t size, int slot, const char *path) {
    if (slot >= 0) {
        snprintf(out, size, "slot %d", slot);
    } else {
        snprintf(out, size, "%s", path);
    }
}

/* ---- The build id: a hash of the program's code and of where its sections are ------------------ */
#ifdef _WIN32
static uint64_t compute_build_id(void) {
    unsigned char *image = (unsigned char *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)image;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(image + dos->e_lfanew);
    IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
    uint64_t hash = STATE_HASH_SEED;
    uintptr_t base = (uintptr_t)image;
    int i;

    hash = state_hash(hash, &base, sizeof(base));
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
        hash = state_hash(hash, section->Name, sizeof(section->Name));
        hash = state_hash(hash, &section->VirtualAddress, sizeof(section->VirtualAddress));
        hash = state_hash(hash, &section->Misc.VirtualSize, sizeof(section->Misc.VirtualSize));
        if (section->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            hash = state_hash(hash, image + section->VirtualAddress, section->Misc.VirtualSize);
        }
    }
    return hash;
}
#else
static int hash_program(struct dl_phdr_info *info, size_t size, void *data) {
    uint64_t *hash = data;
    int i;

    (void)size;
    /* the first object listed is the program itself */
    *hash = state_hash(*hash, &info->dlpi_addr, sizeof(info->dlpi_addr));
    for (i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];

        *hash = state_hash(*hash, ph, sizeof(*ph));
        if (ph->p_type == PT_LOAD && (ph->p_flags & PF_X) && !(ph->p_flags & PF_W)) {
            *hash = state_hash(*hash, (const void *)(info->dlpi_addr + ph->p_vaddr), ph->p_memsz);
        }
    }
    return 1;
}

static uint64_t compute_build_id(void) {
    uint64_t hash = STATE_HASH_SEED;

    dl_iterate_phdr(hash_program, &hash);
    return hash;
}
#endif

uint64_t port_build_id(void) {
    static uint64_t id;

    if (id == 0) {
        id = compute_build_id();
    }
    return id;
}

/* why there can be no state at all in this run (NULL: there can) */
static const char *unavailable(void) {
    if (!port_memory_fixed()) {
        return "save states are off: main RAM is not at its fixed address";
    }
    if (!port_fiber_fixed()) {
        return "save states are off: the game's stack is not at its fixed address";
    }
#ifdef PORT_STATE_COMPARE
    if (port_options.timing != NULL) {
        return "save states are off with the timing replay (--timing)";
    }
#endif
    return NULL;
}

/* why a state cannot be taken now (NULL: it can); the request waits */
static const char *busy(void) {
    return port_card_state_busy();
}

/* ---- The state in memory ------------------------------------------------------------------- */
typedef struct {
    PortStateIo io;
    uint8_t *data;
    size_t size;     /* saving: bytes so far; loading: the whole state */
    size_t capacity;
    size_t at;       /* loading: the next byte */
    size_t section_at; /* the open section's size field */
} StateBuffer;

/* A state crosses the globals' redzones, poisoned heap space and the game stack's frames in an ASan
 * build: it is copied without checking, and the shadow is rebuilt after a load (port_asan_resync). */
#if PORT_ASAN
#define STATE_COPY port_asan_copy
#else
#define STATE_COPY memcpy
#endif

static void buffer_bytes(PortStateIo *io, void *data, port_state_size size) {
    StateBuffer *b = (StateBuffer *)io;

    if (io->loading) {
        if (size > b->size - b->at) {
            port_exit(1, "the save state ends early");
        }
        STATE_COPY(data, b->data + b->at, size);
        b->at += size;
        return;
    }
    if (size > b->capacity - b->size) {
        size_t capacity = b->capacity ? b->capacity : 0x2000000;

        while (size > capacity - b->size) {
            capacity *= 2;
        }
        b->data = realloc(b->data, capacity);
        if (b->data == NULL) {
            port_exit(1, "out of memory for a save state");
        }
        b->capacity = capacity;
    }
    STATE_COPY(b->data + b->size, data, size);
    b->size += size;
}

/* A section: its name and size before its bytes, checked on loading, so a state that does not line
 * up stops at the part that went wrong (and tools/state_tool.c can name the parts that differ). */
static void section_begin(StateBuffer *b, const char *name) {
    char tag[STATE_SECTION_NAME];
    uint64_t size = 0;

    memset(tag, 0, sizeof(tag));
    snprintf(tag, sizeof(tag), "%s", name);
    if (b->io.loading) {
        char got[STATE_SECTION_NAME];

        buffer_bytes(&b->io, got, sizeof(got));
        if (memcmp(got, tag, sizeof(tag)) != 0) {
            port_log("[state] part \"%.16s\" where \"%s\" was expected\n", got, name);
            port_exit(1, "the save state is out of step");
        }
        buffer_bytes(&b->io, &size, sizeof(size));
        b->section_at = b->at + (size_t)size; /* where it must end */
        return;
    }
    buffer_bytes(&b->io, tag, sizeof(tag));
    b->section_at = b->size;
    buffer_bytes(&b->io, &size, sizeof(size));
}

static void section_end(StateBuffer *b, const char *name) {
    if (b->io.loading) {
        if (b->at != b->section_at) {
            port_log("[state] part \"%s\" is %lld bytes off\n", name, (long long)b->at - (long long)b->section_at);
            port_exit(1, "the save state is out of step");
        }
        return;
    }
    {
        uint64_t size = b->size - b->section_at - sizeof(uint64_t);

        memcpy(b->data + b->section_at, &size, sizeof(size));
    }
}

#define PART(b, name, call)    \
    do {                       \
        section_begin(b, name); \
        call;                  \
        section_end(b, name);  \
    } while (0)

/* the GTE's registers, and the hooks LIBGPU's ResetGraph sets (the OT link RCpoly* stores) */
void port_gte_state(PortStateIo *io) {
    PORT_STATE(io, stgte);
    PORT_STATE(io, stgte_prim_addr);
    PORT_STATE(io, stgte_project_hook);
}

static void image_state(PortStateIo *io, PortImage *image) {
    port_state_bytes(io, image->data_begin, (size_t)(image->data_end - image->data_begin));
    port_state_bytes(io, image->bss_begin, (size_t)(image->bss_end - image->bss_begin));
}

static void sync_all(StateBuffer *b) {
    PortStateIo *io = &b->io;
    int i;

    PART(b, "memory", port_memory_state(io));
    for (i = 0; i < port_image_count; i++) {
        char name[STATE_SECTION_NAME + 8];

        snprintf(name, sizeof(name), "img %s", port_images[i].name);
        PART(b, name, image_state(io, &port_images[i]));
    }
    PART(b, "stack", port_fiber_state(io));
    PART(b, "etc", port_etc_state(io));
    PART(b, "api", port_api_state(io));
    PART(b, "card", port_card_state(io));
    PART(b, "cd", port_cd_state(io));
    PART(b, "heap", port_heap_state(io));
    PART(b, "libc", port_libc_state(io));
    PART(b, "pad", port_pad_state(io));
    PART(b, "press", port_press_state(io));
    PART(b, "snd", port_snd_state(io));
    PART(b, "overlay", port_overlay_state(io));
    PART(b, "gpu", port_gpu_state(io));
    PART(b, "gte", port_gte_state(io));
    PART(b, "spu", port_spu_state(io));
    PART(b, "xa", port_xa_state(io));
    PART(b, "audio", port_audio_state(io));
    PART(b, "amap", port_automap_state(io)); /* the automap's fog: host data, not the game's (automap.c) */
#ifdef PORT_STATE_COMPARE
    PART(b, "input", port_input_state(io));
    PART(b, "timing", port_timing_state(io));
#endif
#if PORT_ASAN
    PART(b, "asan", port_block_heap_asan_state(io));
#endif
    PART(b, "end", (void)0);
#if PORT_ASAN
    if (io->loading) {
        port_asan_resync(); /* the shadow of what was loaded */
    }
#endif
}

/* ---- Writing in the background ------------------------------------------------------------
 * A save takes the state in memory at the safe point (the game waits for that alone), then a
 * thread of its own writes it (packing ~16 MB takes some tens of ms, more than a vblank). One write
 * at a time: the next save, a load and the program's exit first wait for the one under way. */
typedef struct {
    char path[1024];
    char name[1100];
    uint8_t *body;
    size_t size;
    char *mods; /* what the mods' scripts keep, NULL nothing */
    StateHeader header;
    int ok;
    int done;
} Write;

static Write *writing;
#ifdef _WIN32
static HANDLE writer;
static DWORD WINAPI writer_main(LPVOID arg) {
    Write *w = arg;

    w->ok = state_write_file(w->path, &w->header, w->body, w->size, w->mods);
    __atomic_store_n(&w->done, 1, __ATOMIC_RELEASE);
    return 0;
}
#else
static pthread_t writer;
static void *writer_main(void *arg) {
    Write *w = arg;

    w->ok = state_write_file(w->path, &w->header, w->body, w->size, w->mods);
    __atomic_store_n(&w->done, 1, __ATOMIC_RELEASE);
    return NULL;
}
#endif

/* Ends the write under way, if any. until_written 0: only when it is through already. */
static void finish_write(int until_written) {
    Write *w = writing;

    if (w == NULL || (!until_written && !__atomic_load_n(&w->done, __ATOMIC_ACQUIRE))) {
        return;
    }
    writing = NULL;
#ifdef _WIN32
    WaitForSingleObject(writer, INFINITE);
    CloseHandle(writer);
#else
    pthread_join(writer, NULL);
#endif
    if (w->ok) {
        port_log("[state] wrote %s (%.1f MB in memory, hash %016llx)\n", w->path, (double)w->size / 1048576.0,
            (unsigned long long)w->header.body_hash);
    } else {
        port_state_notify("Cannot write the state to %s", w->path);
    }
    free(w->body);
    free(w->mods);
    free(w);
}

static void finish_at_exit(void) {
    finish_write(1);
}

void port_state_flush(void) {
    finish_write(1);
}

static void start_write(Write *w) {
    static int hooked;
    int started;

    if (!hooked) {
        hooked = 1;
        atexit(finish_at_exit);
    }
#ifdef _WIN32
    writer = CreateThread(NULL, 0, writer_main, w, 0, NULL);
    started = writer != NULL;
#else
    started = pthread_create(&writer, NULL, writer_main, w) == 0;
#endif
    if (!started) {
        w->ok = state_write_file(w->path, &w->header, w->body, w->size, w->mods);
        if (!w->ok) {
            port_state_notify("Cannot write the state to %s", w->path);
        }
        free(w->body);
        free(w->mods);
        free(w);
        return;
    }
    writing = w;
}

/* ---- Saving and loading, on the host's stack ------------------------------------------------ */
/* 1 when done (or given up), 0 when it has to wait for a later vblank. quick: a quick save's state (F2), with its
 * stamp as the time and no message when it is saved (the quick save says "Saved") */
static int save(int slot, const char *file, int quick, int64_t stamp) {
    char name[1100];
    const char *why = unavailable();
    StateBuffer b;
    Write *w;

    describe(name, sizeof(name), slot, file);
    if (why != NULL) {
        port_state_notify("Cannot save: %s", why);
        return 1;
    }
    why = busy();
    if (why != NULL) {
        port_state_notify("Cannot save now: %s (memory card in use)", why);
        return 1;
    }
    finish_write(1);
    memset(&b, 0, sizeof(b));
    b.io.bytes = buffer_bytes;
    sync_all(&b);
    w = calloc(1, sizeof(*w));
    if (w == NULL) {
        free(b.data);
        port_state_notify("Cannot save: out of memory");
        return 1;
    }
    if (file != NULL) {
        snprintf(w->path, sizeof(w->path), "%s", file);
    } else {
        slot_path(w->path, sizeof(w->path), slot, 1);
    }
    snprintf(w->name, sizeof(w->name), "%s", name);
    memcpy(w->header.magic, STATE_MAGIC, 8);
    w->header.version = STATE_VERSION;
    w->header.header_size = sizeof(StateHeader);
    w->header.build_id = port_build_id();
    w->header.mods = port_mods_fingerprint() ^ port_disc_release_mark() ^ port_voice_disc_mark();
    w->header.time = quick ? stamp : port_run_time();
    w->header.vblank = port_vblank_count;
    w->header.frames = port_frame_hook_calls;
    w->header.program = port_program_current;
    w->header.area = port_overlay_area;
    w->body = b.data;
    w->size = b.size;
    w->mods = port_scripts_save();
    start_write(w);
    if (quick) {
        port_log("[state] the quick save's state: %s\n", name);
    } else {
        port_state_notify("State saved: %s", name);
    }
    return 1;
}

/* 1 when loaded. quick_name: a quick save's state (F4), "Loaded: quick_name"; a file that cannot be loaded (missing,
 * damaged, another build's) goes back to the quick save (port_quick_exact_failed) */
static int load(int slot, const char *file, const char *quick_name) {
    char path[1024];
    char name[1100];
    const char *why = unavailable();
    StateHeader header;
    StateBuffer b;
    uint8_t *body;

    describe(name, sizeof(name), slot, file);
    if (why != NULL) {
        if (quick_name != NULL) {
            port_quick_exact_failed("states are off");
            return 0;
        }
        port_state_notify("Cannot load: %s", why);
        return 0;
    }
    why = busy();
    if (why != NULL) {
        port_state_notify("Cannot load now: %s (memory card in use)", why);
        return 0;
    }
    finish_write(1); /* (it may be this very file) */
    if (file != NULL) {
        snprintf(path, sizeof(path), "%s", file);
    } else {
        slot_path(path, sizeof(path), slot, 0);
    }
    why = state_read_file(path, &header, &body);
    if (why != NULL && quick_name != NULL) {
        port_log("[state] cannot load %s: %s\n", path, why);
        port_quick_exact_failed(strcmp(why, "there is no such file") == 0 ? "no state" : "state damaged");
        return 0;
    }
    if (why != NULL) {
        port_state_notify("Cannot load %s: %s", name, why);
        return 0;
    }
    if (header.build_id != port_build_id() && quick_name != NULL) {
        free(body);
        port_quick_exact_failed("state from another build");
        return 0;
    }
    if (header.build_id != port_build_id()) {
        free(body);
        port_state_notify("Cannot load %s: it was saved by another build", name);
        return 0;
    }
    if (header.mods != (port_mods_fingerprint() ^ port_disc_release_mark() ^ port_voice_disc_mark())) {
        free(body);
        if (quick_name != NULL) {
            port_quick_exact_failed("state with other mods");
        } else {
            port_state_notify("Cannot load %s: it was saved with other mods on, or another disc", name);
        }
        return 0;
    }
    memset(&b, 0, sizeof(b));
    b.io.bytes = buffer_bytes;
    b.io.loading = 1;
    b.data = body;
    b.size = (size_t)header.body_size;
    sync_all(&b);
    free(body);
    if (b.at != b.size) {
        port_exit(1, "the save state has more than this program reads");
    }
    /* the save points before the state's vblank have passed */
    while (save_at_next < save_at_count && save_at[save_at_next].vblank <= port_vblank_count) {
        save_at_next++;
    }
    if (quick_name == NULL) {
        port_scripts_game_loaded(path);
    } else {
        port_quick_exact_loaded(); /* (before port_quick_forget: the request it was handed is still known) */
    }
    port_quick_forget();
    port_saves_state_loaded(); /* (a load chosen on the Load screen is done; any other closes the screen) */
    if (quick_name != NULL && quick_name[0] == 0) {
        port_state_notify("Loaded"); /* (the current slot's quick save: nothing to name) */
    } else if (quick_name != NULL) {
        port_state_notify("Loaded: %s", quick_name);
    } else {
        port_state_notify("State loaded: %s", name);
    }
    render_program_changed();
    render_records_reset(); /* the native renderer's records are not in a state: the next picture snaps */
    port_cinematic_reset("a state was loaded");
    port_cheat_set_world_frozen(0);
    port_controls_state_loaded(); /* (nothing held, no mouse movement waiting: docs/CONTROLS.md) */
    port_seam_loaded(); /* (the scene behind an open door is not in a state) */
    menu_load_reset(); /* the host's menu-load flag is not in a state: no load is in progress (port/sdk/menu_load.c) */
    /* the boot movies' skip follows the state's program, not the one the load was made in: a state loaded during
     * STR.EXE would otherwise keep it on, and it keeps every new START and CROSS press (interact) from the game */
    intro_skip_program(port_program_current);
    platform_present(); /* the state's picture at once */
    return 1;
}

/* the work a safe point found (on the host's stack) */
static void service(void) {
    finish_write(0);
    if (load_pending && load_at_vblank && load_vblank <= port_vblank_count) {
        load_pending = 0;
        if (!load(load_slot, load_path, NULL)) {
            port_exit(1, "--load-state failed");
        }
    }
    if (request == REQUEST_LOAD) {
        request = REQUEST_NONE;
        load(request_slot, request_slot < 0 ? request_path : NULL, request_quick ? request_name : NULL);
    } else if (request == REQUEST_SAVE) {
        if (save(request_slot, request_slot < 0 ? request_path : NULL, request_quick, request_stamp)) {
            request = REQUEST_NONE;
        }
    }
    while (save_at_next < save_at_count && save_at[save_at_next].vblank <= port_vblank_count) {
        if (!save(save_at[save_at_next].slot, save_at[save_at_next].path, 0, 0)) {
            break;
        }
        save_at_next++;
    }
}

/* the host's work at the end of each vblank */
static void host_vblank(void) {
    /* a hidden pause-menu load's vblank (platform_vblank does not pace it): its sound is kept for real time */
    audio_device_vblank(menu_load_hiding(port_vblank_count), platform_speed());
    port_automap_vblank(); /* the automap's poll: reads the game, before the picture (port/automap/automap.c) */
    port_hud_fade_vblank(); /* the HUD's fade when idle (port/platform/hud_fade.c) */
    port_status_hud_vblank(); /* the status icons' poll, the minimap's place (port/automap/status_hud.c) */
    platform_vblank();
    port_keys_vblank(); /* --press (port/platform/keys.c) */
    port_quick_vblank(); /* quick saves: move a request on (port/platform/quicksave.c) */
    port_setup_preview_vblank(); /* (only the setup's hidden run: port/platform/setup_preview_child.c) */
    service();
    port_seam_service(); /* a seamless door: the other area's tick (port/platform/seam.c) */
}

/* The end of each vblank: the host's work runs on the host's stack, so that what the libraries
 * (SDL, the GL driver, the C library) leave on the stack is not on the game's, and a state can be
 * taken or put back there. */
void port_state_safe_point(void) {
    int here = 0; /* only its address: where this frame is */

    if (!port_fiber_on_game(&here)) {
        host_vblank(); /* (not on the game's fiber: cannot be, but keep the vblank's work) */
        return;
    }
    port_fiber_to_host();
}

/* ---- The two games of a seamless door (port/platform/seam.c), kept in memory, at a safe point on the host's stack ----
 * What the one in play changes: not the other programs' images, the memory card, the MDEC or the automap (which
 * follows the player). */

static void sync_live(StateBuffer *b) {
    PortStateIo *io = &b->io;
    int i;

    port_state_swapping = 1;
    port_memory_state(io);
    for (i = 0; i < port_image_count; i++) {
        if (strncmp(port_images[i].name, "prg_", 4) != 0) {
            image_state(io, &port_images[i]);
        }
    }
    port_fiber_live_state(io);
    port_etc_state(io);
    port_api_state(io);
    port_cd_state(io);
    port_heap_state(io);
    port_libc_state(io);
    port_pad_state(io);
    port_snd_state(io);
    port_overlay_state(io);
    port_gpu_state(io);
    port_gte_state(io);
    port_spu_state(io);
    port_xa_state(io);
    port_audio_state(io);
#if PORT_ASAN
    port_block_heap_asan_state(io);
    if (io->loading) {
        port_asan_resync();
    }
#endif
    port_state_swapping = 0;
}

static StateBuffer live[2];

int port_state_live_ready(void) {
    return unavailable() == NULL && busy() == NULL;
}

void port_state_live_keep(int which) {
    live[which].io.bytes = buffer_bytes;
    live[which].io.loading = 0;
    live[which].size = 0;
    sync_live(&live[which]);
}

void port_state_live_play(int which) {
    live[which].io.loading = 1;
    live[which].at = 0;
    sync_live(&live[which]);
}

/* The machine as it boots (the game's fiber not yet started, every image as built), kept in memory:
 * a quick load or a teleport asked for outside play (the front end, a menu, an area load) puts it
 * back and starts ST.EXE at once, and the request is then taken at the first frame in play. */
static StateBuffer boot;

int port_state_boot_into_game(void) {
    const char *why = unavailable();

    if (why == NULL) {
        why = busy();
    }
    if (why != NULL || boot.data == NULL) {
        port_state_notify("Cannot start the game: %s", why != NULL ? why : "no boot state");
        return 0;
    }
    finish_write(1);
    boot.io.loading = 1;
    boot.at = 0;
    sync_all(&boot);
    port_seam_loaded();
    port_options.start_program = "st"; /* port_programs_run: straight to ST.EXE, as after OPTXT */
    port_options.skip_frontend = 0;
    port_log("[state] the machine reset to its boot state: on to ST.EXE\n");
    return 1;
}

_Noreturn void port_state_run_game(void (*entry)(void)) {
    port_fiber_create(entry);
    if (unavailable() == NULL) {
        memset(&boot, 0, sizeof(boot));
        boot.io.bytes = buffer_bytes;
        sync_all(&boot);
    }
    if (load_pending && !load_at_vblank) {
        load_pending = 0;
        if (!load(load_slot, load_path, NULL)) {
            port_exit(1, "--load-state failed");
        }
    }
    for (;;) {
        port_fiber_to_game();
        if (!port_fiber_run_host_call()) {
            host_vblank();
        }
    }
}

/* ---- The command line ----------------------------------------------------------------------- */
/* SLOT or FILE: a number 0..9 is a slot */
static void parse_target(const char *text, int *slot, const char **path) {
    char *end;
    long value = strtol(text, &end, 10);

    if (*text != 0 && *end == 0 && value >= 0 && value < PORT_STATE_SLOTS) {
        *slot = (int)value;
        *path = NULL;
    } else {
        *slot = -1;
        *path = text;
    }
}

static int compare_save_points(const void *a, const void *b) {
    const SavePoint *x = a, *y = b;

    return x->vblank < y->vblank ? -1 : x->vblank > y->vblank;
}

int port_state_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    if (strcmp(arg, "--build-id") == 0) {
        printf("%016llx\n", (unsigned long long)port_build_id());
        exit(0);
    }
    if (strcmp(arg, "--save-state-at") == 0 && *i + 1 < argc) {
        /* VBLANK:SLOT|FILE, comma separated (a file name with a comma: give the option again) */
        char *list = strdup(argv[++*i]);
        char *item;

        for (item = strtok(list, ","); item != NULL; item = strtok(NULL, ",")) {
            SavePoint *point = &save_at[save_at_count];
            char *end;

            if (save_at_count == MAX_SAVE_AT) {
                fprintf(stderr, "--save-state-at: at most %d save points\n", MAX_SAVE_AT);
                exit(1);
            }
            point->vblank = (unsigned int)strtoul(item, &end, 10);
            if (end == item || *end != ':' || end[1] == 0) {
                fprintf(stderr, "--save-state-at wants VBLANK:SLOT|FILE, not %s\n", item);
                exit(1);
            }
            parse_target(end + 1, &point->slot, &point->path);
            save_at_count++;
        }
        qsort(save_at, (size_t)save_at_count, sizeof(save_at[0]), compare_save_points);
        return 1;
    }
    if (strcmp(arg, "--load-state") == 0 && *i + 1 < argc) {
        const char *text = argv[++*i];
        char *end;
        unsigned long vblank = strtoul(text, &end, 10);

        /* [VBLANK:]SLOT|FILE (a drive letter is not a vblank: C:\...) */
        if (text[0] >= '0' && text[0] <= '9' && *end == ':') {
            load_at_vblank = 1;
            load_vblank = (unsigned int)vblank;
            text = end + 1;
        }
        parse_target(text, &load_slot, &load_path);
        load_pending = 1;
        return 1;
    }
    return 0;
}

const char *port_state_usage(void) {
    return "save states, exact but only in this build (docs/SAVE_STATES.md; F2 takes one beside its quick save):\n"
           "  --load-state [VBLANK:]SLOT|FILE  load a state at the start (or at that vblank)\n"
           "  --save-state-at VBLANK:SLOT|FILE[,...]  save a state at the end of that vblank\n"
           "  --build-id        print this build's id (a state loads only in its build) and exit\n";
}

/* checked once the host is set up (port/platform/main.c calls port_state_run_game) */
void port_state_check_options(void) {
    const char *why = unavailable();

    if (why != NULL && (save_at_count > 0 || load_pending)) {
        port_log("[state] %s\n", why);
        port_exit(1, "save states are off");
    }
}
