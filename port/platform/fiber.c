/*
 * The game's fiber (port/include/port/savestate.h). The game (port_programs_run and everything it
 * calls) runs on a stack of its own at a fixed address; the host's main stack runs the save
 * states. At a safe point the game switches to the host (port_fiber_to_host) and the host switches
 * back (port_fiber_to_game), both on the program's one thread.
 *
 * A switch is a few instructions of our own (port_fiber_swap): it pushes the registers the host's
 * ABI keeps across a call, leaves the stack pointer behind, and pops the other side's. So the game,
 * while the host runs, is its stack and one pointer into it, which a save state copies and puts
 * back. The stack is at a fixed address so that a pointer into it (a return address's frame, a
 * local's address the game keeps, the reference renderer's OT walk) means the same in the next run
 * of the same program; the whole stack is kept, not only the part in use, because the game reads
 * locals it never set (docs/ARCHITECTURE.md, player_update_walk) and those must read the same.
 *
 * The switch code and the Windows TEB handling are holyland's (port/platform/fiber.c, MIT, by the
 * same authors), cut down to one fiber.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include <port/asan.h>
#include <port/host.h>
#include <port/savestate.h>
#if PORT_ASAN
#include <sanitizer/common_interface_defs.h>
#endif

#include "fiber.h"

/* the game's stack: 4 MiB at a fixed address, with an uncommitted gap below it */
#define GAME_STACK_SIZE 0x400000u
#define GAME_STACK_GAP 0x10000u
#if PORT_ASAN
#define GAME_STACK_REGION ((uintptr_t)0x500100000000ull) /* clear of ASan's shadow (port/platform/memory.c) */
#else
#define GAME_STACK_REGION ((uintptr_t)0x100100000000ull)
#endif

static void *host_sp;  /* the host's stack pointer while the game runs */
static void *game_sp;  /* the game's while the host runs */
static unsigned char *region; /* the gap, then the stack */
static int region_fixed;
static void (*game_entry)(void);

void port_fiber_swap(void **save_sp, void *load_sp);
void port_fiber_trampoline(void);
void port_fiber_start(void);

/* ---- The switch ------------------------------------------------------------------------------
 * Windows x64 keeps rbx, rbp, rdi, rsi, r12..r15 and xmm6..xmm15 across a call, and a thread's
 * stack bounds in its TEB (gs:0x08 StackBase, gs:0x10 StackLimit, gs:0x1478 DeallocationStack),
 * which exception dispatch checks frames against: each side carries its own. System V keeps rbx,
 * rbp, r12..r15. Both keep MXCSR's and the x87 control word's modes. A new fiber's stack is laid
 * out as if it had switched away, with the trampoline as its return address. On Windows the
 * trampoline has unwind data that ends the stack walk at the zero above it (it starts at the
 * stack's top 16 bytes, left zero) and a handler that does what the frame at the bottom of a
 * thread's stack does (and BaseFiberStart's for a fiber of CreateFiber): an exception nothing
 * handled goes to the unhandled-exception filter, the crash report (port/platform/host.c).
 * Without them a crash on the game's stack ended the process with no report. */
#ifdef _WIN32
EXCEPTION_DISPOSITION port_fiber_seh(EXCEPTION_RECORD *record, void *frame, CONTEXT *context, void *dispatch);
EXCEPTION_DISPOSITION port_fiber_seh(EXCEPTION_RECORD *record, void *frame, CONTEXT *context, void *dispatch) {
    EXCEPTION_POINTERS pointers;

    (void)frame;
    (void)dispatch;
    if (record->ExceptionFlags & (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND)) {
        return ExceptionContinueSearch;
    }
    pointers.ExceptionRecord = record;
    pointers.ContextRecord = context;
    UnhandledExceptionFilter(&pointers);
    return ExceptionContinueSearch;
}
#endif
#ifdef _WIN32
#define SWAP_FRAME_SIZE 264 /* the xmm block (168), the TEB's three, eight registers, the return */
__asm__(".pushsection .text\n"
        ".globl port_fiber_swap\n"
        ".def port_fiber_swap; .scl 2; .type 32; .endef\n"
        ".p2align 4\n"
        "port_fiber_swap:\n"
        "    pushq %rbp\n"
        "    pushq %rbx\n"
        "    pushq %rdi\n"
        "    pushq %rsi\n"
        "    pushq %r12\n"
        "    pushq %r13\n"
        "    pushq %r14\n"
        "    pushq %r15\n"
        "    pushq %gs:0x08\n"
        "    pushq %gs:0x10\n"
        "    pushq %gs:0x1478\n"
        "    subq $168, %rsp\n"
        "    movdqu %xmm6, 0(%rsp)\n"
        "    movdqu %xmm7, 16(%rsp)\n"
        "    movdqu %xmm8, 32(%rsp)\n"
        "    movdqu %xmm9, 48(%rsp)\n"
        "    movdqu %xmm10, 64(%rsp)\n"
        "    movdqu %xmm11, 80(%rsp)\n"
        "    movdqu %xmm12, 96(%rsp)\n"
        "    movdqu %xmm13, 112(%rsp)\n"
        "    movdqu %xmm14, 128(%rsp)\n"
        "    movdqu %xmm15, 144(%rsp)\n"
        "    stmxcsr 160(%rsp)\n"
        "    fnstcw 164(%rsp)\n"
        "    movq %rsp, (%rcx)\n"
        "    movq %rdx, %rsp\n"
        "    ldmxcsr 160(%rsp)\n"
        "    fldcw 164(%rsp)\n"
        "    movdqu 0(%rsp), %xmm6\n"
        "    movdqu 16(%rsp), %xmm7\n"
        "    movdqu 32(%rsp), %xmm8\n"
        "    movdqu 48(%rsp), %xmm9\n"
        "    movdqu 64(%rsp), %xmm10\n"
        "    movdqu 80(%rsp), %xmm11\n"
        "    movdqu 96(%rsp), %xmm12\n"
        "    movdqu 112(%rsp), %xmm13\n"
        "    movdqu 128(%rsp), %xmm14\n"
        "    movdqu 144(%rsp), %xmm15\n"
        "    addq $168, %rsp\n"
        "    popq %gs:0x1478\n"
        "    popq %gs:0x10\n"
        "    popq %gs:0x08\n"
        "    popq %r15\n"
        "    popq %r14\n"
        "    popq %r13\n"
        "    popq %r12\n"
        "    popq %rsi\n"
        "    popq %rdi\n"
        "    popq %rbx\n"
        "    popq %rbp\n"
        "    ret\n"
        ".globl port_fiber_trampoline\n"
        ".def port_fiber_trampoline; .scl 2; .type 32; .endef\n"
        ".p2align 4\n"
        "port_fiber_trampoline:\n"
        "    .seh_proc port_fiber_trampoline\n"
        "    .seh_handler port_fiber_seh, @except\n"
        "    subq $48, %rsp\n"
        "    .seh_stackalloc 48\n"
        "    .seh_endprologue\n"
        "    call port_fiber_start\n"
        "    ud2\n"
        "    .seh_endproc\n"
        ".popsection\n");
#else
#define SWAP_FRAME_SIZE 64 /* MXCSR and the control word (8), six registers, the return */
__asm__(".pushsection .text\n"
        ".globl port_fiber_swap\n"
        ".type port_fiber_swap, @function\n"
        ".p2align 4\n"
        "port_fiber_swap:\n"
        "    pushq %rbp\n"
        "    pushq %rbx\n"
        "    pushq %r12\n"
        "    pushq %r13\n"
        "    pushq %r14\n"
        "    pushq %r15\n"
        "    subq $8, %rsp\n"
        "    stmxcsr (%rsp)\n"
        "    fnstcw 4(%rsp)\n"
        "    movq %rsp, (%rdi)\n"
        "    movq %rsi, %rsp\n"
        "    ldmxcsr (%rsp)\n"
        "    fldcw 4(%rsp)\n"
        "    addq $8, %rsp\n"
        "    popq %r15\n"
        "    popq %r14\n"
        "    popq %r13\n"
        "    popq %r12\n"
        "    popq %rbx\n"
        "    popq %rbp\n"
        "    ret\n"
        ".size port_fiber_swap, .-port_fiber_swap\n"
        ".globl port_fiber_trampoline\n"
        ".type port_fiber_trampoline, @function\n"
        ".p2align 4\n"
        "port_fiber_trampoline:\n"
        "    andq $-16, %rsp\n"
        "    call port_fiber_start\n"
        "    ud2\n"
        ".size port_fiber_trampoline, .-port_fiber_trampoline\n"
        ".popsection\n"); /* (the compiler marks the stack non-executable for the whole object: .note.GNU-stack) */
#endif

static unsigned char *stack_bottom(void);

#if PORT_ASAN
/* ASan follows the switches (sanitizer/common_interface_defs.h): each side announces the stack it
 * switches to and, once back, finishes the switch; the game's side learns the host's stack there. */
static const void *host_stack_bottom;
static size_t host_stack_size;
#define ASAN_TO_GAME(fake) __sanitizer_start_switch_fiber(&(fake), stack_bottom(), GAME_STACK_SIZE)
#define ASAN_TO_HOST(fake) __sanitizer_start_switch_fiber(&(fake), host_stack_bottom, host_stack_size)
#define ASAN_BACK_ON_HOST(fake) __sanitizer_finish_switch_fiber((fake), NULL, NULL)
#define ASAN_BACK_ON_GAME(fake) __sanitizer_finish_switch_fiber((fake), &host_stack_bottom, &host_stack_size)
#else
#define ASAN_TO_GAME(fake) ((void)0)
#define ASAN_TO_HOST(fake) ((void)0)
#define ASAN_BACK_ON_HOST(fake) ((void)0)
#define ASAN_BACK_ON_GAME(fake) ((void)0)
#endif

void port_fiber_start(void) {
#if PORT_ASAN
    void *fake = NULL;

    ASAN_BACK_ON_GAME(fake);
#endif
    game_entry();
    port_exit(1, "the game's entry returned");
}

static unsigned char *stack_top(void) {
    return region + GAME_STACK_GAP + GAME_STACK_SIZE;
}

static unsigned char *stack_bottom(void) {
    return region + GAME_STACK_GAP;
}

static void reserve_region(void) {
    size_t size = GAME_STACK_GAP + GAME_STACK_SIZE;

#ifdef _WIN32
    region = VirtualAlloc((void *)GAME_STACK_REGION, size, MEM_RESERVE, PAGE_READWRITE);
    if (region == NULL) {
        region = VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_READWRITE);
    }
    if (region != NULL && VirtualAlloc(region + GAME_STACK_GAP, GAME_STACK_SIZE, MEM_COMMIT, PAGE_READWRITE) == NULL) {
        port_exit(1, "cannot commit the game's stack");
    }
#else
    region = mmap((void *)GAME_STACK_REGION, size, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (region == MAP_FAILED) {
        region = NULL;
    }
    if (region != NULL) {
        mprotect(region, GAME_STACK_GAP, PROT_NONE); /* the gap: an overflow faults */
    }
#endif
    if (region == NULL) {
        port_exit(1, "cannot reserve the game's stack");
    }
    region_fixed = (uintptr_t)region == GAME_STACK_REGION;
    if (!region_fixed) {
        port_log("[port] the game's stack is not at its fixed address: no save states\n");
    }
}

int port_fiber_fixed(void) {
    if (region == NULL) {
        reserve_region();
    }
    return region_fixed;
}

void port_fiber_create(void (*entry)(void)) {
    uint64_t *frame;
    uint32_t mxcsr;
    uint16_t control;

    if (region == NULL) {
        reserve_region();
    }
    game_entry = entry;
    /* zeroed: a local the game reads before setting it reads the same on every run */
    memset(stack_bottom(), 0, GAME_STACK_SIZE);
    __asm__ volatile("stmxcsr %0" : "=m"(mxcsr));
    __asm__ volatile("fnstcw %0" : "=m"(control));
    frame = (uint64_t *)(stack_top() - 16 - SWAP_FRAME_SIZE);
    memset(frame, 0, SWAP_FRAME_SIZE);
#ifdef _WIN32
    frame[20] = (uint64_t)mxcsr | ((uint64_t)control << 32);     /* at 160 and 164 */
    frame[21] = (uint64_t)(uintptr_t)stack_bottom();              /* DeallocationStack */
    frame[22] = (uint64_t)(uintptr_t)stack_bottom();              /* StackLimit */
    frame[23] = (uint64_t)(uintptr_t)stack_top();                 /* StackBase */
    frame[32] = (uint64_t)(uintptr_t)port_fiber_trampoline;
#else
    frame[0] = (uint64_t)mxcsr | ((uint64_t)control << 32);
    frame[7] = (uint64_t)(uintptr_t)port_fiber_trampoline;
#endif
    game_sp = frame;
}

void port_fiber_to_game(void) {
#if PORT_ASAN
    void *fake = NULL;
#endif
    ASAN_TO_GAME(fake);
    port_fiber_swap(&host_sp, game_sp);
    ASAN_BACK_ON_HOST(fake);
}

void port_fiber_to_host(void) {
#if PORT_ASAN
    void *fake = NULL;
#endif
    ASAN_TO_HOST(fake);
    port_fiber_swap(&game_sp, host_sp);
    ASAN_BACK_ON_GAME(fake);
}

/* Host work the game asks for between vblanks (the quick saves' files and messages, the teleport's
 * disc scan) runs on the host's stack too: the C library's frames would otherwise leave garbage on
 * the game's stack that only this run has, and the game reads some locals it never set. */
static void (*host_call)(void *);
static void *host_arg;

void port_fiber_call_host(void (*fn)(void *), void *arg) {
    int here = 0;

    if (!port_fiber_on_game(&here)) {
        fn(arg);
        return;
    }
    host_call = fn;
    host_arg = arg;
    port_fiber_to_host();
}

int port_fiber_run_host_call(void) {
    void (*fn)(void *) = host_call;

    if (fn == NULL) {
        return 0;
    }
    host_call = NULL;
    fn(host_arg);
    return 1;
}

int port_fiber_on_game(const void *here) {
    return region != NULL && (const unsigned char *)here >= stack_bottom() &&
           (const unsigned char *)here < stack_top();
}

/* The whole stack and where the game left it. Run on the host's stack only. */
void port_fiber_state(PortStateIo *io) {
    PORT_STATE(io, game_sp);
    port_state_bytes(io, stack_bottom(), GAME_STACK_SIZE);
#if PORT_ASAN
    /* the loaded frames are not the ones whose redzones the shadow holds */
    if (io->loading) {
        port_asan_unpoison(stack_bottom(), GAME_STACK_SIZE);
    }
#endif
}
