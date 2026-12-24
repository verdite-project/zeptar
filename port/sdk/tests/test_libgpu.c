/*
 * LIBGPU's VRAM clears (port/sdk/gpu.c: ClearImage, ClearImage2) on the reference
 * renderer (port/gpu, TEMPORARY; this test goes with it), against Psy-Q 4.2's _clr
 * as the retail programs carry it (TITLE.EXE 0x8002267c): the rectangle is clipped
 * to 1023x511, a fill (GP0(02h)) when x and w are multiples of 64, otherwise a TILE
 * with the drawing area opened and the offset off, then put back.
 *
 * The case that matters: TITLE.EXE and STR.EXE clear all of VRAM with a 1024x512
 * ClearImage when they start. Passed to GP0(02h) as it is, that size is 0x0 (10 and
 * 9 bits), so nothing was cleared and a title reached after ST.EXE (a game over)
 * drew the textures ST left in VRAM as "PUSH START"'s transparent margin.
 *
 * Host code: LIBGPU's RECT and the two calls are declared here as the port's
 * LIBGPU.H has them (four shorts; u_char colours).
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/load_image.h>
#include <port/memory.h>

#include "../../gpu/gpu.h"

typedef struct {
    short x, y, w, h;
} RECT;
int ClearImage(RECT *rect, unsigned char r, unsigned char g, unsigned char b);
int ClearImage2(RECT *rect, unsigned char r, unsigned char g, unsigned char b);
int LoadImage(RECT *rect, unsigned long *p);
unsigned short GetTPage(int tp, int abr, int x, int y);

/* what the renderer takes from the rest of the port */
PortOptions port_options;
unsigned char *port_main_ram;
/* the program's data as port/platform/memory.c gives it (here: the whole test program) */
#ifdef _WIN32
/* (no windows.h here: its RECT is not LIBGPU's) the PE header: e_lfanew, then SizeOfImage */
extern const unsigned char __ImageBase[];
void port_image_data_range(size_t *lo, size_t *hi) {
    uint32_t pe, size;

    memcpy(&pe, __ImageBase + 0x3c, 4);
    memcpy(&size, __ImageBase + pe + 24 + 56, 4);
    *lo = (size_t)__ImageBase;
    *hi = *lo + size;
}
#else
extern char __executable_start[];
extern char _end[];
void port_image_data_range(size_t *lo, size_t *hi) {
    *lo = (size_t)__executable_start;
    *hi = (size_t)_end;
}
#endif
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

/* port/render's side of LIBGPU (port/include/port/render_record.h): the oracle draws */
int render_oracle_draws(void) {
    return 1;
}
void render_note_draw_env(int clip_x, int clip_y, int clip_w, int clip_h, int ofs_x, int ofs_y, unsigned int e1,
    int isbg, int r, int g, int b) {
}
void render_note_add_prims(const void *ot, const void *p0, const void *p1) {
}
void render_rec_ot(const void *start, const void *stack_here) {
}
void render_rec_draw_prim(const void *p) {
}
void render_note_vram_write(int kind, int x, int y, int w, int h, const void *src, int sx, int sy) {
}
void render_note_store_image(int x, int y, int w, int h, const void *dst) {
}
void render_note_vram_done(int x, int y, int w, int h) {
}
void render_note_display(int x, int y, int w, int h, int rgb24) {
}

static int failures;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);                                   \
            fprintf(stderr, __VA_ARGS__);                                                          \
            fprintf(stderr, "\n");                                                                 \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

#define PX(x, y) gpu_vram[(y) * GPU_VRAM_W + (x)]
#define NOISE(x, y) ((uint16_t)(((x) * 7919u + (y) * 104729u) | 1u))

/* VRAM full of non-zero "noise" (what ST.EXE leaves), and a game's double-buffer drawing state:
 * the area (0,240)..(319,479), the offset (0,240), the mask bit set */
static void reset(void) {
    unsigned int env[] = {
        0xe3000000 | 0 | 240 << 10,
        0xe4000000 | 319 | 479 << 10,
        0xe5000000 | 0 | 240 << 11,
        0xe1000200, /* dither */
        0xe2000000,
        0xe6000001, /* set the mask bit */
    };

    gpu_reset();
    for (int y = 0; y < GPU_VRAM_H; y++) {
        for (int x = 0; x < GPU_VRAM_W; x++) {
            PX(x, y) = NOISE(x, y);
        }
    }
    gpu_gp0(env, 6);
}

static int count_value(int x0, int y0, int x1, int y1, uint16_t v) {
    int n = 0;

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            n += PX(x, y) == v;
        }
    }
    return n;
}

static int count_untouched(int x0, int y0, int x1, int y1) {
    int n = 0;

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            n += PX(x, y) == NOISE(x, y);
        }
    }
    return n;
}

static void check_state_restored(const char *what) {
    CHECK(gpu_info(3) == (0u | 240u << 10), "%s: drawing area top-left %05x", what, gpu_info(3));
    CHECK(gpu_info(4) == (319u | 479u << 10), "%s: drawing area bottom-right %05x", what, gpu_info(4));
    CHECK(gpu_info(5) == (0u | 240u << 11), "%s: offset %06x", what, gpu_info(5));
    CHECK((gpu_status_mode() & 0x7ff) == 0x200, "%s: draw mode %03x", what, gpu_status_mode());
}

/* TITLE.EXE's and STR.EXE's clear_vram: { 0, 0, 1024, 512 } clears 1023x511 (a TILE: 1023 is not a
 * multiple of 64); the last column and row keep what they held */
static void test_clear_all(void) {
    RECT all = { 0, 0, 1024, 512 };

    reset();
    ClearImage(&all, 0, 0, 0);
    CHECK(count_value(0, 0, 1023, 511, 0) == 1023 * 511, "1024x512 clear: %d of 1023x511 pixels cleared",
        count_value(0, 0, 1023, 511, 0));
    CHECK(count_untouched(1023, 0, 1024, 512) == 512, "the last column is left as it was");
    CHECK(count_untouched(0, 511, 1024, 512) == 1024, "the last row is left as it was");
    CHECK(all.w == 1024 && all.h == 512, "the caller's RECT is not changed");
    check_state_restored("ClearImage");
    /* the PUSH START quad's page (640, 0), 117x22 texels: all transparent now */
    CHECK(count_value(640, 0, 640 + 117, 22, 0) == 117 * 22, "TITLE's PUSH START page is cleared");

    reset();
    ClearImage2(&all, 0, 0, 0);
    CHECK(count_value(0, 0, 1023, 511, 0) == 1023 * 511, "ClearImage2: %d of 1023x511 pixels cleared",
        count_value(0, 0, 1023, 511, 0));
}

/* x and w multiples of 64: a fill (02h), exact, outside the drawing area and with no offset */
static void test_clear_aligned(void) {
    RECT r = { 64, 10, 128, 20 };

    reset();
    ClearImage(&r, 255, 0, 0);
    CHECK(count_value(64, 10, 192, 30, 0x001f) == 128 * 20, "aligned clear: %d of 128x20",
        count_value(64, 10, 192, 30, 0x001f));
    CHECK(count_untouched(0, 0, 1024, 512) == 1024 * 512 - 128 * 20, "aligned clear: nothing else drawn");
    check_state_restored("aligned ClearImage");
}

/* otherwise a TILE of the exact size (a fill would round x and w to 16), not moved by the offset nor
 * clipped by the drawing area, the mask bit not set */
static void test_clear_unaligned(void) {
    RECT r = { 5, 3, 10, 4 };

    reset();
    ClearImage(&r, 0, 0, 255);
    CHECK(count_value(5, 3, 15, 7, 0x7c00) == 40, "unaligned clear: %d of 10x4", count_value(5, 3, 15, 7, 0x7c00));
    CHECK(count_untouched(0, 0, 1024, 512) == 1024 * 512 - 40, "unaligned clear: nothing else drawn");
    check_state_restored("unaligned ClearImage");
}

/* ClearImage2 (colour bit 31) also allows drawing to the display area (E1h bit 10) */
static void test_clear2_dfe(void) {
    RECT r = { 0, 0, 64, 8 };

    reset();
    ClearImage2(&r, 0, 0, 0);
    CHECK((gpu_status_mode() & 0x400) != 0, "ClearImage2 sets E1h's drawing-to-display bit");
    reset();
    ClearImage(&r, 0, 0, 0);
    CHECK((gpu_status_mode() & 0x400) == 0, "ClearImage leaves it");
}

/* a picture in place of the next one loaded to its place, and of no other */
static void test_load_instead(void) {
    static const unsigned short own[4] = { 0x8001, 0x8002, 0x8003, 0x8004 }; /* (the mask bit: reset has it set) */
    static unsigned short games[4] = { 0x8009, 0x8009, 0x8009, 0x8009 };
    RECT there = { 320, 0, 2, 2 }, elsewhere = { 320, 8, 2, 2 };

    reset();
    port_load_image_instead(320, 0, 2, 2, own);
    LoadImage(&elsewhere, (unsigned long *)games);
    CHECK(count_value(320, 8, 322, 10, 0x8009) == 4, "another place gets the program's picture");
    LoadImage(&there, (unsigned long *)games);
    CHECK(count_value(320, 0, 322, 2, 0x8009) == 0 && count_value(321, 1, 322, 2, 0x8004) == 1, "its place gets the port's");
    LoadImage(&there, (unsigned long *)games);
    CHECK(count_value(320, 0, 322, 2, 0x8009) == 4, "once");
}

/* a page past the bottom of VRAM is the one at its top, as the PS1's GPU has it: bit 11 is the renderers' own
 * (VRAM_ADDED_PAGE), and VS.EXE's LOAD DATA and SAVE DATA are drawn from there */
static void test_tpage_wraps(void) {
    CHECK(GetTPage(0, 1, 896, 512) == GetTPage(0, 1, 896, 0), "y 512 is y 0's page");
    CHECK(GetTPage(2, 3, 960, 256) == (2 << 7 | 3 << 5 | 1 << 4 | 15), "a page inside VRAM");
}

int main(void) {
    port_main_ram = calloc(1, PORT_MAIN_RAM_BYTES);
    test_clear_all();
    test_clear_aligned();
    test_clear_unaligned();
    test_clear2_dfe();
    test_load_instead();
    test_tpage_wraps();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("st_libgpu_test: all passed\n");
    return 0;
}
