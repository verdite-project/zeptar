/* The host buffers that stand in for the PS1's fixed memory (port/include/port/memory.h). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <malloc.h>
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include <port/asan.h>
#include <port/host.h>
#include <port/memory.h>
#include <port/savestate.h>

/* Where the arena's 16 MiB block goes when it can: a fixed address, so that the pointers into main
 * RAM the game keeps in its globals mean the same in the next run of the same program, which save
 * states need (port/platform/savestate.c). Far from where the system puts anything by itself. */
#if PORT_ASAN
/* ASan's shadow memory on x86-64 Linux covers 0x00008fff7000..0x10007fff7fff: the ASan build puts the
 * arena (and the game's stack, port/platform/fiber.c) at 0x5000'xxxx'xxxx instead, clear of the shadow
 * and of ASan's allocator (0x6000'0000'0000), with the same pointer bits 32..47 rule (not 1, 2 or 3). */
#define ARENA_FIXED ((uintptr_t)0x500000000000ull)
#else
#define ARENA_FIXED ((uintptr_t)0x100000000000ull)
#endif
static int arena_fixed;
#if PORT_ASAN
static unsigned char *port_asan_arena_window; /* the whole 16 MiB block */
#endif

unsigned char *port_main_ram;
_Alignas(64) unsigned char port_scratchpad[PORT_SCRATCHPAD_BYTES];
unsigned char port_mailbox[16];
/* read where retail reads through a NULL pointer (kf/lib/abi.h, KF_NULL_READ) */
const unsigned char port_null_page[64];

/* The PS1's first bytes of RAM: the kernel's copy of its exception vector's code (lui k0,0; addiu k0,k0,0xc80; jr k0;
 * nop), the first word overwritten with 3 by the BIOS's CD-ROM delays (no$psx's documentation of the BIOS memory map).
 * VS.EXE reads 8 of them as the rotation of some attacks' effects (KF_LOW_READ, port/override/kf/lib/abi.h). */
const void *port_low_read(size_t address) {
    static const unsigned char low[64] = { 0x03, 0x00, 0x00, 0x00, 0x80, 0x0c, 0x5a, 0x27, 0x08, 0x00, 0x40, 0x03 };
    static _Alignas(16) unsigned char at[32];

    memset(at, 0, sizeof at);
    if (address < sizeof low - sizeof at) {
        memcpy(at, low + address, sizeof at);
    }
    return at;
}
/* where retail forms a record's address past its table's end and never reads through it (kf/lib/abi.h,
 * KF_PAST_END_ADDRESS): nothing may read it; an ASan build poisons it (port_asan_init) */
_Alignas(64) unsigned char port_unread_record[64];
/* where the game stores to an element outside its table (kf/lib/abi.h, KF_UNCHECKED_STORE): nothing uses it */
_Alignas(64) unsigned char port_unused_store[64];

#ifndef _WIN32
extern char __data_start[];
extern char _end[];
#endif

void port_image_data_range(size_t *lo, size_t *hi) {
#ifdef _WIN32
    HMODULE self = GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt =
        (const IMAGE_NT_HEADERS *)((const char *)self + ((const IMAGE_DOS_HEADER *)self)->e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    size_t a = (size_t)-1, b = 0;
    int i;

    /* the writable sections that are mapped (.data with .bss, .tls, ...), not the discardable DWARF */
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if ((s->Characteristics & IMAGE_SCN_MEM_WRITE) && !(s->Characteristics & IMAGE_SCN_MEM_DISCARDABLE)) {
            size_t start = (size_t)self + s->VirtualAddress;
            size_t end = start + (s->Misc.VirtualSize > s->SizeOfRawData ? s->Misc.VirtualSize : s->SizeOfRawData);

            a = start < a ? start : a;
            b = end > b ? end : b;
        }
    }
    if (b == 0) {
        a = (size_t)self;
        b = a + nt->OptionalHeader.SizeOfImage;
    }
    *lo = a;
    *hi = b;
#else
    *lo = (size_t)__data_start;
    *hi = (size_t)_end;
#endif
}

#define WINDOW 0x1000000u /* an OT link holds 24 bits of an address */

/* whether [a, a + n) and [b, b + m) meet in their low 24 bits */
static int low24_overlap(uintptr_t a, uintptr_t n, uintptr_t b, uintptr_t m) {
    if (n >= WINDOW || m >= WINDOW) {
        return 1;
    }
    a &= WINDOW - 1;
    b &= WINDOW - 1;
    /* each range may wrap past the window's end: compare on a doubled window */
    return (a < b + m && b < a + n) || (a + WINDOW < b + m && b < a + WINDOW + n) ||
           (b + WINDOW < a + n && a < b + WINDOW + m);
}

void port_memory_init(void) {
    /* Aligned to its size: the low bits of an address in it are its offset, as on the PS1. And
     * placed where its low 24 bits are not those of the program's image, so that an ordering-table
     * link (24 bits of an address, port/gpu/gpu_link.c) names one place only: four slots of a
     * 16 MiB block, the first that does not meet the image. */
    size_t image_lo, image_hi;
    unsigned char *block;
    int slot;

    port_image_data_range(&image_lo, &image_hi);
#ifdef _WIN32
    block = VirtualAlloc((void *)ARENA_FIXED, WINDOW, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    arena_fixed = block != NULL;
    if (block == NULL) {
        block = _aligned_malloc(WINDOW, PORT_MAIN_RAM_BYTES);
    }
#else
    block = mmap((void *)ARENA_FIXED, WINDOW, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (block == MAP_FAILED) {
        block = NULL;
    } else if ((uintptr_t)block != ARENA_FIXED) {
        munmap(block, WINDOW);
        block = NULL;
    }
    arena_fixed = block != NULL;
    if (block == NULL && posix_memalign((void **)&block, PORT_MAIN_RAM_BYTES, WINDOW) != 0) {
        block = NULL;
    }
#endif
    if (!arena_fixed) {
        port_log("[port] main RAM is not at its fixed address: no save states\n");
    }
    if (block == NULL) {
        port_exit(1, "no memory for the main-RAM arena");
    }
    port_main_ram = block;
    for (slot = 0; slot < (int)(WINDOW / PORT_MAIN_RAM_BYTES); slot++) {
        unsigned char *p = block + (size_t)slot * PORT_MAIN_RAM_BYTES;

        if (!low24_overlap((uintptr_t)p, PORT_MAIN_RAM_BYTES, image_lo, image_hi - image_lo)) {
            port_main_ram = p;
            break;
        }
    }
    memset(port_main_ram, 0, PORT_MAIN_RAM_BYTES);
#if PORT_ASAN
    port_asan_arena_window = block;
    port_asan_arena_reset();
#endif
}

#if PORT_ASAN
/* The arena poisoned but the overlay area: the game's heaps over it unpoison what they hand out
 * (port/sdk/heap.c). Main RAM below the overlay area (the PS1's kernel and ST.EXE's own image), above
 * the heap (its stack) and the rest of the 16 MiB block are never the game's to touch. */
#define OVERLAY_AREA_OFFSET 0x10000 /* game/units/st/rdata_bss_bounds.c */
#define FDAT_AREA_SIZE 0x43e0
void port_asan_arena_reset(void) {
    if (port_asan_arena_window == NULL) {
        return;
    }
    port_asan_poison(port_asan_arena_window, WINDOW);
    /* the disc reads whole sectors: up to the heap, which main() starts at the next 2 KB past it */
    port_asan_unpoison(port_main_ram + OVERLAY_AREA_OFFSET, (FDAT_AREA_SIZE + 2047) & ~2047);
}
#endif

int port_memory_fixed(void) {
    return arena_fixed;
}

/* save states (port/include/port/savestate.h) */
void port_memory_state(PortStateIo *io) {
    /* (an ASan build copies around the shadow and puts it back after a load: port_asan_resync) */
    port_state_bytes(io, port_main_ram, PORT_MAIN_RAM_BYTES);
    PORT_STATE(io, port_scratchpad);
    PORT_STATE(io, port_mailbox);
}
