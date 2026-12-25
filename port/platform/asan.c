/*
 * The sanitizer builds' host side (port/include/port/asan.h, docs/SANITIZERS.md): ASan's and UBSan's
 * default options, uninstrumented copies, the port's own reports and the description of an address in
 * the PS1's memory that ASan's reports get. Compiled in the *-asan presets only.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sanitizer/asan_interface.h>
#include <sanitizer/common_interface_defs.h>

#include <port/asan.h>
#include <port/host.h>
#include <port/memory.h>

/*
 * The defaults; ASAN_OPTIONS and UBSAN_OPTIONS add to them and win.
 * - detect_leaks=0: the port keeps its host allocations to the end (images, states), and LSan cannot
 *   run under the game's fiber anyway.
 * - detect_stack_use_after_return=0 (and -fsanitize-address-use-after-return=never): a fake stack lives
 *   in ASan's heap, not on the game's fixed stack, so a save state could not carry its frames.
 * - halt_on_error=1 (with -fsanitize-recover=address): a test fails at its first finding; the tour
 *   (tools/sanitizers/tour.py) sets halt_on_error=0 to collect every finding of a run.
 * - Two definitions of one global (detect_odr_violation): on Windows only of different sizes. The decomp's
 *   tentative definitions, merged as retail's COMMON symbols were, are registered once per file there (VS.EXE has
 *   many); on Linux ASan sees that they are one.
 * - UBSan: print_stacktrace=1, and every check it reports halts, as ASan's do (halt_on_error=1).
 */
const char *__asan_default_options(void);
const char *__asan_default_options(void) {
    return "detect_leaks=0:detect_stack_use_after_return=0:halt_on_error=1:abort_on_error=0:"
           "allocator_may_return_null=1:strict_string_checks=0:"
#ifdef _WIN32
           "detect_odr_violation=1:"
#else
           "detect_odr_violation=2:"
#endif
           "check_initialization_order=1:print_suppressions=0";
}
const char *__ubsan_default_options(void);
const char *__ubsan_default_options(void) {
#ifdef ST_UBSAN_SUPPRESSIONS
    return "print_stacktrace=1:halt_on_error=1:report_error_type=1:suppressions=\"" ST_UBSAN_SUPPRESSIONS "\"";
#else
    return "print_stacktrace=1:halt_on_error=1:report_error_type=1";
#endif
}

__attribute__((no_sanitize("address"), no_builtin("memcpy", "memmove")))
void port_asan_copy(void *dst, const void *src, port_asan_size size) {
    unsigned char *d = dst;
    const unsigned char *s = src;

    if (d == s || size == 0) {
        return;
    }
    if (d < s || d >= s + size) {
        /* forwards, a word at a time where both line up */
        if ((((uintptr_t)d ^ (uintptr_t)s) & 7) == 0) {
            while (size && ((uintptr_t)d & 7)) {
                *d++ = *s++;
                size--;
            }
            while (size >= 8) {
                *(volatile uint64_t *)d = *(const volatile uint64_t *)s;
                d += 8;
                s += 8;
                size -= 8;
            }
        }
        while (size--) {
            *(volatile unsigned char *)d++ = *s++;
        }
    } else {
        d += size;
        s += size;
        while (size--) {
            *(volatile unsigned char *)--d = *--s;
        }
    }
}

__attribute__((no_sanitize("address"), no_builtin("memset")))
void port_asan_fill(void *dst, int value, port_asan_size size) {
    unsigned char *d = dst;
    uint64_t word = 0x0101010101010101ull * (unsigned char)value;

    while (size && ((uintptr_t)d & 7)) {
        *(volatile unsigned char *)d++ = (unsigned char)value;
        size--;
    }
    while (size >= 8) {
        *(volatile uint64_t *)d = word;
        d += 8;
        size -= 8;
    }
    while (size--) {
        *(volatile unsigned char *)d++ = (unsigned char)value;
    }
}

static int halt_on_error(void) {
    const char *options = getenv("ASAN_OPTIONS");

    return options == NULL || strstr(options, "halt_on_error=0") == NULL;
}

void port_asan_symbolize(void *pc, char *out, port_asan_size size) {
    if (pc == NULL) {
        snprintf(out, size, "(unknown)");
        return;
    }
    __sanitizer_symbolize_pc(pc, "%p in %f %S", out, size);
}

void port_asan_report(const char *kind, const void *addr, const char *format, ...) {
    char text[1024];
    char where[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    fprintf(stderr, "=================================================================\n");
    fprintf(stderr, "==ERROR: AddressSanitizer (port): %s on address %p\n%s\n", kind, addr, text);
    if (port_heap_asan_describe(addr, where, sizeof(where)) ||
        port_block_heap_asan_describe(addr, where, sizeof(where))) {
        fprintf(stderr, "%s\n", where);
    }
    __sanitizer_print_stack_trace();
    fprintf(stderr, "SUMMARY: AddressSanitizer (port): %s\n", kind);
    fflush(stderr);
    if (halt_on_error()) {
        port_exit(1, "AddressSanitizer (port) finding");
    }
}

/* ASan's report gets a line naming the address in the PS1's terms, when the port knows it */
static void describe_report(const char *report) {
    void *addr = __asan_get_report_address();
    char where[512];
    unsigned char *a = addr;

    (void)report;
    if (addr == NULL) {
        return;
    }
    if (port_heap_asan_describe(addr, where, sizeof(where)) ||
        port_block_heap_asan_describe(addr, where, sizeof(where))) {
        fprintf(stderr, "[port] %s\n", where);
    } else if (port_main_ram != NULL && a >= port_main_ram && a < port_main_ram + PORT_MAIN_RAM_BYTES) {
        fprintf(stderr, "[port] %p is main RAM offset 0x%06zx, outside any allocation\n", addr,
            (size_t)(a - port_main_ram));
    } else if (a >= port_unread_record && a < port_unread_record + sizeof(port_unread_record)) {
        fprintf(stderr, "[port] %p is port_unread_record: a read through a KF_PAST_END_ADDRESS record, which "
            "retail never reads (kf/lib/abi.h)\n", addr);
    } else if (a >= port_scratchpad && a < port_scratchpad + PORT_SCRATCHPAD_BYTES) {
        fprintf(stderr, "[port] %p is scratchpad offset 0x%04zx, past every scratch layout\n", addr,
            (size_t)(a - port_scratchpad));
    }
}

void port_asan_resync(void) {
    port_asan_arena_reset();
    port_heap_asan_resync();
    port_block_heap_asan_resync();
}


void port_asan_init(void) {
    __asan_set_error_report_callback(describe_report);
    port_scratch_asan_init();
    port_asan_poison(port_unread_record, sizeof(port_unread_record));
}
