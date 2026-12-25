/*
 * The ASan builds' view of the game's own allocators (port/include/port/asan.h, docs/SANITIZERS.md).
 * Compiled like the game, in the *-asan presets only.
 *
 * The block heap (decomp src/game/core/heap.c and memory.c: heap_init, heap_alloc, heap_free, ...) keeps
 * the area's model files in the static model_heap: 16-byte headers (StBlock) between the blocks' data, a
 * free block's data unused, the used blocks moved down by heap_compact. The ASan link wraps every one of
 * its functions (-Wl,--wrap, CMakeLists.txt) so that, while the heap's own code runs, the whole heap is
 * open to it, and afterwards the shadow follows the headers again: each header (and the end header)
 * poisoned, a free block's data poisoned, a used, loading or releasable block's data open. A game read
 * or write of a header (an overrun off a block's end, a stale pointer into a moved or freed block) is
 * then an ASan report. The heap's code calls itself across its two units: only the outermost call opens
 * and closes it.
 *
 * Before game_loop's heap_init, model_heap is scratch for game_load_common_data (FDAT member 480): it is
 * open until then, and again when ST.EXE's image is reset for a new run.
 *
 * The scratchpad: the game lays several records over it (ScratchPad, the menus', the stats', the
 * collision's). The port's buffer is larger than the PS1's 1 KB (64-bit records): what lies past the
 * largest of them is poisoned.
 */
#include <kf/lib/types.h>
#include <game/core/data.h>
#include <game/core/memory.h>
#include <game/core/scratch.h>
#include <game/menu/menu.h>
#include <game/player/stats.h>
#include <game/world/vis.h>
#include <port/asan.h>
#include <port/memory.h>
#include <port/savestate.h>

#if PORT_ASAN

typedef __typeof__(sizeof(0)) usize;

/* the heap heap_init made (model_heap) and how deep the heap's own code is */
static struct {
    StBlock *heap;
    int size;
    int depth;
} bh;

#define BH_END ((u8 *)bh.heap + bh.size)

PORT_ASAN_ALLOCATOR void port_block_heap_asan_resync(void) {
    u8 *p;

    if (bh.heap == NULL) {
        return;
    }
    port_asan_unpoison(bh.heap, bh.size);
    if (bh.depth > 0) {
        return; /* the heap's code is running (a state taken in heap_wait_loading's wait) */
    }
    for (p = (u8 *)bh.heap; p + sizeof(StBlock) <= BH_END;) {
        StBlock *b = (StBlock *)p;

        if (b->state == ST_BLOCK_END) {
            port_asan_poison(p, sizeof(StBlock));
            return;
        }
        if (b->size < 0 || p + sizeof(StBlock) + (usize)b->size > BH_END) {
            return; /* broken by an overrun (reported where it happened): left open from here */
        }
        port_asan_poison(p, sizeof(StBlock));
        if (b->state == ST_BLOCK_FREE) {
            port_asan_poison(p + sizeof(StBlock), b->size);
        }
        p += sizeof(StBlock) + b->size;
    }
}

static void enter(void) {
    if (bh.depth++ == 0 && bh.heap != NULL) {
        port_asan_unpoison(bh.heap, bh.size);
    }
}

static void leave(void) {
    if (--bh.depth == 0) {
        port_block_heap_asan_resync();
    }
}

void port_block_heap_asan_image_reset(const char *image) {
    if (image[0] == 's' && image[1] == 't' && image[2] == 0) {
        bh.heap = NULL;
        bh.size = 0;
        bh.depth = 0;
        port_asan_unpoison(model_heap, 0x56400); /* units/st/bss_heap_arena.c's extent */
    }
}

void port_block_heap_asan_state(struct PortStateIo *io) {
    PORT_STATE(io, bh);
    if (io->loading && bh.heap == NULL) {
        port_asan_unpoison(model_heap, 0x56400); /* a state from before heap_init (the machine's boot state) */
    }
}

PORT_ASAN_ALLOCATOR int port_block_heap_asan_describe(const void *addr, char *out, port_asan_size size) {
    static const char *const states[] = { "free", "releasable", "used", "loading" };
    const u8 *a = addr;
    u8 *p;

    if (bh.heap == NULL || a < (u8 *)bh.heap || a >= BH_END) {
        return 0;
    }
    for (p = (u8 *)bh.heap; p + sizeof(StBlock) <= BH_END;) {
        StBlock b;

        port_asan_copy(&b, p, sizeof(b));
        if (b.state == ST_BLOCK_END || b.size < 0) {
            break;
        }
        if (a < p + sizeof(StBlock) + (usize)b.size) {
            if (a < p + sizeof(StBlock)) {
                __builtin_snprintf(out, size, "%p is in the block heap (model_heap): the header of a %s block of %d "
                    "bytes at %p (slot %u, tag %u)", addr, b.state < 4 ? states[b.state] : "?", (int)b.size,
                    (void *)(p + sizeof(StBlock)), b.slot, b.tag);
            } else {
                __builtin_snprintf(out, size, "%p is in the block heap (model_heap): offset %d of a %s block of %d "
                    "bytes at %p (slot %u, tag %u)", addr, (int)(a - p - sizeof(StBlock)),
                    b.state < 4 ? states[b.state] : "?", (int)b.size, (void *)(p + sizeof(StBlock)), b.slot, b.tag);
            }
            return 1;
        }
        p += sizeof(StBlock) + b.size;
    }
    __builtin_snprintf(out, size, "%p is in the block heap (model_heap): its end header or past a broken header", addr);
    return 1;
}

/* ---- The wrappers (-Wl,--wrap=heap_...) ---------------------------------------------------------- */
#define WRAP_VOID(name, params, args)                                                                   \
    void __real_##name params;                                                                          \
    void __wrap_##name params;                                                                          \
    void __wrap_##name params {                                                                         \
        enter();                                                                                        \
        __real_##name args;                                                                             \
        leave();                                                                                        \
    }
#define WRAP(type, name, params, args)                                                                  \
    type __real_##name params;                                                                          \
    type __wrap_##name params;                                                                          \
    type __wrap_##name params {                                                                         \
        type result;                                                                                    \
        enter();                                                                                        \
        result = __real_##name args;                                                                    \
        leave();                                                                                        \
        return result;                                                                                  \
    }

void __real_heap_init(StBlock *heap, int size);
void __wrap_heap_init(StBlock *heap, int size);
void __wrap_heap_init(StBlock *heap, int size) {
    if (bh.heap != NULL) {
        port_asan_unpoison(bh.heap, bh.size);
    }
    bh.heap = heap;
    bh.size = size;
    enter();
    __real_heap_init(heap, size);
    leave();
}

WRAP(void *, heap_alloc, (StBlock * heap, int size, struct StAnimFile **owner), (heap, size, owner))
WRAP_VOID(heap_free, (void *data), (data))
WRAP_VOID(heap_compact, (StBlock * heap), (heap))
WRAP(StBlock *, heap_find_free, (StBlock * heap, u32 size), (heap, size))
WRAP_VOID(heap_block_release, (StBlock * block), (block))
WRAP_VOID(heap_merge_free, (StBlock * block), (block))
WRAP_VOID(heap_wait_loading, (StBlock * heap), (heap))
WRAP_VOID(heap_set_state, (void *data, u8 state), (data, state))
WRAP(u8, heap_get_state, (void *data), (data))
WRAP_VOID(heap_set_tag, (void *data, u8 value), (data, value))
WRAP(u8, heap_get_tag, (void *data), (data))
WRAP_VOID(heap_set_slot, (void *data, u16 value), (data, value))
WRAP(u16, heap_get_slot, (void *data), (data))

/* ---- The scratchpad ------------------------------------------------------------------------------ */
#define MAX2(a, b) ((a) > (b) ? (a) : (b))

void port_scratch_asan_init(void) {
    usize used = MAX2(MAX2(MAX2(sizeof(ScratchPad), sizeof(MenuScratch)), MAX2(sizeof(MenuCardScratch),
        sizeof(MenuAttrScratch))), MAX2(sizeof(StatsScratch), sizeof(CollisionScratch)));

    used = (used + 7) & ~(usize)7;
    if (used < PORT_SCRATCHPAD_BYTES) {
        port_asan_poison(port_scratchpad + used, PORT_SCRATCHPAD_BYTES - used);
    }
}

#endif /* PORT_ASAN */
