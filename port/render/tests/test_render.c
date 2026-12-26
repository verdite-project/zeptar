/*
 * The native renderer's core tests (port/render; docs/M2_CORE.md "Comparison").
 *
 * Without GL: the VRAM store's dirty tiles, tick factors at uneven tick intervals (nothing assumes
 * 20 Hz), frame records and pairing by identity, and the depth/order rules; M2h's interpolation
 * (test_interp.inc: records at 20, 30, 60 Hz and uneven intervals, the snap rules, repeated identities).
 *
 * On a GPU backend (argv[2]: gl, the default, on a hidden GL context; vulkan, offscreen; else exit 77, ctest's
 * "skipped"): synthetic records drawn through the whole native path (records -> emitter -> ordering -> backend) at
 * 1x in the PS1 look, against the same primitives drawn by the M1 oracle into VRAM, per case ("path"), with the
 * comparison's tolerance: at most 1% of pixels more than one 5-bit step off, coverage differences along edges aside.
 * Pictures of a failing case go to argv[1] (oracle, native, heat map). Modern-only checks: MSAA, widescreen,
 * texture filters, decals over the wall they lie on (decal-zfight), and the lighting look pass.
 *
 * gl-vs-vulkan: the whole suite on both backends, each picture read back from one against the other's (docs/VULKAN.md
 * "Validation"). With ST_VK_VALIDATION=1 the validation layers' errors fail the Vulkan runs.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/render_hooks.h>
#include <port/status_hud.h>
#include <port/status_row.h>

#include "../../gpu/gpu.h"
#include "../render.h"
#include "../render_mesh.h"
#include "../render_png.h"
#include "../../gte/gte.h"
#ifdef ST_HAVE_GL
#include <SDL3/SDL.h>
#endif
#ifdef ST_HAVE_VULKAN
#include "../render_vk.h"
#endif

/* what the renderer takes from the rest of the port */
PortOptions port_options;
unsigned char *port_main_ram;
unsigned int port_vblank_count;
int port_program_current = 3; /* (game/st_overlay.c: ST.EXE; render_frame.c brackets the front end's records otherwise) */
/* the program's data as port/platform/memory.c gives it (gpu_link.c; here: the whole test program) */
#ifdef _WIN32
#include <windows.h>
void port_image_data_range(size_t *lo, size_t *hi) {
    HMODULE self = GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt =
        (const IMAGE_NT_HEADERS *)((const char *)self + ((const IMAGE_DOS_HEADER *)self)->e_lfanew);

    *lo = (size_t)self;
    *hi = *lo + nt->OptionalHeader.SizeOfImage;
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
int port_stats_covers_figures(void) {
    return 0;
}
_Noreturn void port_exit(int code, const char *why) {
    fprintf(stderr, "exit %d: %s\n", code, why);
    exit(code);
}
int render_oracle_draws(void) {
    return 1;
}

static int failures;
static const char *out_dir = ".";

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);                                   \
            fprintf(stderr, __VA_ARGS__);                                                          \
            fprintf(stderr, "\n");                                                                 \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* ---- without GL ---------------------------------------------------------------------------------- */

static void test_dirty_tiles(void) {
    VramRect r[64];
    int n;

    (void)vram_store_take_dirty(r, 64);
    vram_store_touch(70, 40, 10, 10); /* inside tile (1, 1) */
    n = vram_store_take_dirty(r, 64);
    CHECK(n == 1 && r[0].x == 64 && r[0].y == 32 && r[0].w == 64 && r[0].h == 32, "one tile: %d (%d,%d %dx%d)", n,
        r[0].x, r[0].y, r[0].w, r[0].h);
    CHECK(vram_store_take_dirty(r, 64) == 0, "the map is cleared");
    vram_store_touch(1020, 500, 8, 20); /* wraps both ways: four corners */
    n = vram_store_take_dirty(r, 64);
    CHECK(n == 4, "a wrapping rectangle marks the four corners: %d", n);
    vram_store_touch(0, 0, 128, 64); /* two tiles wide, two rows: merged into one rectangle */
    n = vram_store_take_dirty(r, 64);
    CHECK(n == 1 && r[0].w == 128 && r[0].h == 64, "runs merge vertically: %d %dx%d", n, r[0].w, r[0].h);
    vram_store_touch_all();
    n = vram_store_take_dirty(r, 64);
    CHECK(n == 1 && r[0].w == 1024 && r[0].h == 512, "all: %d %dx%d", n, r[0].w, r[0].h);
    vram_store_touch_all();
    n = vram_store_take_dirty(r, 1);
    CHECK(n == 1 && r[0].w == 1024 && r[0].h == 512, "one rectangle at most: %d %dx%d", n, r[0].w, r[0].h);
    {
        unsigned short px[4] = { 1, 2, 3, 0x8004 }, back[4];

        vram_store_load(1022, 511, 2, 2, px, 0, 0, NULL, 0); /* the second row wraps to y 0 */
        vram_store_read(1022, 511, 2, 2, back);
        CHECK(memcmp(px, back, sizeof px) == 0 && vram_store[1022] == 3 && vram_store[1023] == 0x8004,
            "load/read wrap");
        vram_store_load(1022, 511, 2, 2, px, 0x8000, 1, NULL, 0); /* the mask check keeps 0x8004 */
        CHECK(vram_store[1023] == 0x8004 && vram_store[1022] == 0x8003, "mask: %04x %04x", vram_store[1023],
            vram_store[1022]);
    }
}

static void test_tick_factor(void) {
    const uint64_t ms = 1000000ull, gap = 250 * ms;

    /* 20 Hz ticks: halfway through the next interval */
    CHECK(fabsf(render_tick_factor(100 * ms, 150 * ms, 175 * ms, gap) - 0.5f) < 1e-4f, "20 Hz half");
    /* 30 Hz and 60 Hz ticks: the factor follows the records' own interval */
    CHECK(fabsf(render_tick_factor(100 * ms, 133 * ms, 149500000ull, gap) - 0.5f) < 1e-3f, "30 Hz half");
    CHECK(fabsf(render_tick_factor(1000 * ms, 1016 * ms, 1020 * ms, gap) - 0.25f) < 1e-3f, "60 Hz quarter");
    /* an uneven pair (a 12 Hz tick after a slow frame) */
    CHECK(fabsf(render_tick_factor(0 + 1, 83 * ms + 1, 124500000ull + 1, gap) - 0.5f) < 1e-3f, "12 Hz half");
    CHECK(render_tick_factor(100 * ms, 150 * ms, 150 * ms, gap) == 0.0f, "at the tick: the previous record");
    CHECK(render_tick_factor(100 * ms, 150 * ms, 900 * ms, gap) == 1.0f, "late: clamped to the latest");
    CHECK(render_tick_factor(100 * ms, 600 * ms, 610 * ms, gap) == 1.0f, "a hitch over the gap: snap");
    CHECK(render_tick_factor(0, 150 * ms, 160 * ms, gap) == 1.0f, "no previous: the latest");
}

static RPrim quad_prim(int x0, int y0, int x1, int y1, int r, int g, int b) {
    RPrim p;
    int i;

    memset(&p, 0, sizeof p);
    p.flags = R_PRIM_QUAD;
    p.space = R_SPACE_SCREEN;
    p.layer = R_LAYER_2D;
    p.path = 0xff;
    for (i = 0; i < 4; i++) {
        p.v[i].x = (float)(i & 1 ? x1 : x0);
        p.v[i].y = (float)(i & 2 ? y1 : y0);
        p.v[i].r = (r_u8)r;
        p.v[i].g = (r_u8)g;
        p.v[i].b = (r_u8)b;
    }
    return p;
}

static void test_records(void) {
    RPrim p = quad_prim(0, 0, 10, 10, 1, 2, 3);
    const RFrame *f, *g;
    const RChunk *c;

    render_records_init();
    CHECK(render_latest() == NULL, "no record yet");
    render_rec_prim(R_ID(R_KIND_TEST, 1, 0, 0), &p); /* no record open: dropped */
    port_vblank_count = 10;
    port_hook_frame_begin();
    render_rec_prim(R_ID(R_KIND_TEST, 1, 0, 0), &p);
    p.v[0].r = 9;
    render_rec_prim(R_ID(R_KIND_TEST, 2, 0, 0), &p);
    port_vblank_count = 12;
    port_hook_frame_draw();
    f = render_latest();
    CHECK(f != NULL && f->chunk_count == 2 && f->vblank_open == 10 && f->vblank_close == 12, "first record");
    CHECK(render_previous() == NULL, "no previous record yet");
    render_records_stamp(5000);
    CHECK(f->tick_ns == 5000, "stamped: %llu", (unsigned long long)f->tick_ns);
    render_records_stamp(6000);
    CHECK(f->tick_ns == 5000, "stamped once");
    port_hook_frame_begin();
    render_rec_prim(R_ID(R_KIND_TEST, 2, 0, 0), &p);
    port_hook_frame_draw();
    g = render_latest();
    CHECK(g != f && render_previous() == f && g->chunk_count == 1 && g->index == 1, "second record");
    c = render_find_pair(f, R_EMIT_PRIM, R_ID(R_KIND_TEST, 2, 0, 0));
    CHECK(c != NULL && ((const RPrim *)render_chunk_payload(c))->v[0].r == 9, "paired by identity");
    CHECK(render_find_pair(f, R_EMIT_PRIM, R_ID(R_KIND_TEST, 3, 0, 0)) == NULL, "no such identity");
    CHECK(render_find_pair(f, R_EMIT_PRIM, 0) == NULL, "identity 0 never pairs");
    /* the ring keeps the two newest closed records while the third is built */
    port_hook_frame_begin();
    CHECK(render_latest() == g && render_previous() == f, "building leaves the closed records alone");
    port_hook_frame_draw();
    CHECK(render_previous() == g, "rotated");
    render_records_reset();
    CHECK(render_latest() == NULL && render_previous() == NULL, "reset");
}

/* M2g, the picture's shape in widescreen (render_record_pillar; docs/M2_FEATURES.md "Pillarboxed records"): a menu over
 * the saved screen (R_BASE_SNAPSHOT) takes the saved screen's shape (the owner's 2026-12-05 report: the pause menu shrank
 * the world behind it to 4:3); the 4:3 pictures stay pillarboxed */
static void test_record_shape(void) {
    RPrim p = quad_prim(0, 0, 320, 240, 32, 32, 32);
    RFrame *play, *menu;

    render_records_init();
    CHECK(render_record_pillar(NULL, 0, 0) == 1, "shape: no record, 4:3");
    port_hook_frame_begin(); /* a tick of play: the world */
    memset(render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), 64), 0, 64);
    port_hook_frame_draw();
    play = (RFrame *)render_latest();
    play->screen_w = 320;
    CHECK(render_record_pillar(play, 1, -1) == 0, "shape: play is widescreen");
    port_hook_frame_begin(); /* a menu: 2D only */
    render_rec_prim(R_ID(R_KIND_TEST, 1, 0, 0), &p);
    port_hook_frame_draw();
    menu = (RFrame *)render_latest();
    menu->screen_w = 320;
    menu->base = R_BASE_SNAPSHOT;
    CHECK(render_record_pillar(menu, 1, 0) == 0, "shape: a menu over a saved picture of play is widescreen");
    CHECK(render_record_pillar(menu, 0, 1) == 1, "shape: a menu over a 4:3 saved screen is pillarboxed");
    CHECK(render_record_pillar(menu, 0, -1) == 1, "shape: a menu over the game's own copy (a state loaded in it) is 4:3");
    menu->screen_w = 640;
    CHECK(render_record_pillar(menu, 0, 0) == 1, "shape: a 640-wide menu page is pillarboxed");
    menu->screen_w = 320;
    menu->base = R_BASE_KEEP;
    CHECK(render_record_pillar(menu, 0, 1) == 0 && render_record_pillar(menu, 1, 0) == 1,
        "shape: drawn over the last picture: the last picture's shape");
    CHECK(render_record_pillar(menu, -1, 0) == 1, "shape: over nothing: 4:3");
    menu->base = R_BASE_CLEAR;
    CHECK(render_record_pillar(menu, 0, 0) == 1, "shape: a cleared picture without the world (a card screen) is 4:3");
    menu->base = R_BASE_VRAM;
    CHECK(render_record_pillar(menu, 0, 0) == 1, "shape: a picture from VRAM (the loading picture) is 4:3");
    play->front_end = 1;
    CHECK(render_record_pillar(play, 0, 0) == 1, "shape: the front end is 4:3");
    render_records_reset();
}

/* the message dim (docs/M2_2D.md): a record of an inscription's card (render_rec_message_dim) gets talk_draw_overlay's
 * hold, a subtractive 16 over the screen, as the first of its R_LAYER_2D items, in modern with message_dim on only */
static int message_dim_case(int flag, int option, int ps1_look, RDrawList *l) {
    /* a scene item (a flat quad at OT entry 5), then two 2D items (flat quads: the card, the HUD) */
    static const r_u32 quad[5] = { 0x28404040u, 0x00100010u, 0x00100020u, 0x00200010u, 0x00200020u };
    static const r_u8 layers[3] = { R_LAYER_SCENE, R_LAYER_2D, R_LAYER_2D };
    const r_u32 size = (r_u32)sizeof(R2DHeader) + 3u * ((r_u32)sizeof(R2DItem) + (r_u32)sizeof quad);
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    const RFrame *f;
    const RChunk *c;
    unsigned char *base;
    int i;

    render_records_init();
    port_hook_frame_begin();
    render_rec_message_dim(flag);
    base = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 0, 0, 0), size);
    if (base == NULL) {
        return -1;
    }
    ((R2DHeader *)(void *)base)->count = 3;
    ((R2DHeader *)(void *)base)->words = (size - (r_u32)sizeof(R2DHeader)) / 4u;
    for (i = 0; i < 3; i++) {
        R2DItem *it = (R2DItem *)(void *)(base + sizeof(R2DHeader) + (size_t)i * (sizeof(R2DItem) + sizeof quad));

        memset(it, 0, sizeof *it);
        it->nwords = 5;
        it->layer = layers[i];
        it->mode = 0xe1000000u;
        it->ot_key = i == 0 ? 5 : 0;
        memcpy(it + 1, quad, sizeof quad);
    }
    port_hook_frame_draw();
    f = render_latest();
    c = f != NULL && f->chunk_count > 0 ? (const RChunk *)(const void *)(f->arena + f->offsets[0]) : NULL;
    if (c == NULL) {
        return -1;
    }
    memset(&s, 0, sizeof s);
    s.message_dim = option;
    s.ps1_look = ps1_look;
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = f;
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    memset(l, 0, sizeof *l);
    l->path_mask = R_PATH_ALL;
    render_2d_draw(&ctx, c, NULL, l);
    return l->count;
}

/* a hi-res page (640 wide) in a picture of few columns: the picture gets as many as its 4:3 part needs, and that part stays
 * 4:3 on the screen */
static void test_hires_columns(void) {
    const double wide = 427.0 / 320.0;

    CHECK(render_finer_columns(320, 1.0, 320) == 1, "columns: a 320-wide screen needs no more");
    CHECK(render_finer_columns(320, 1.0, 640) == 2, "columns: 640 in a 4:3 picture of 240 lines");
    CHECK(render_finer_columns(427, wide, 640) == 2, "columns: 640 in a 16:9 picture of 240 lines");
    CHECK(render_finer_columns(1920, wide, 640) == 1, "columns: enough at 1080 lines");
    CHECK(render_column_part(427, 240, (float)wide) == 1, "columns: as wide as the rows are high");
    CHECK(render_column_part(854, 240, (float)wide) == 2, "columns: half as wide, so the 4:3 part has 640");
    CHECK(render_column_part(1920, 1080, (float)wide) == 1, "columns: 1080 lines, as wide as high");
}

static void test_message_dim(void) {
    RDrawList l;
    const RPrim *p;
    unsigned long before = render_2d_message_dims();
    int n, k;

    n = message_dim_case(1, 1, 0, &l);
    CHECK(n == 4, "modern, an inscription's card: the dim added (%d primitives)", n);
    if (n == 4) {
        p = &l.prims[0];
        CHECK(p->layer == R_LAYER_2D && (p->flags & R_PRIM_SEMI) && (p->flags & R_PRIM_QUAD) &&
                  !(p->flags & R_PRIM_TEXTURED) && p->abr == 2,
            "the dim: a flat semi-transparent quad, subtractive (layer %d, flags 0x%x, abr %d)", p->layer, p->flags,
            p->abr);
        for (k = 0; k < 4; k++) {
            CHECK(p->v[k].r == 16 && p->v[k].g == 16 && p->v[k].b == 16, "the dim's colour: 16 (corner %d)", k);
        }
        CHECK(p->v[0].x == 0.0f && p->v[0].y == 0.0f && p->v[3].x == 320.0f && p->v[3].y == 240.0f,
            "the dim covers the screen");
        CHECK(l.prims[1].layer == R_LAYER_2D && l.prims[2].layer == R_LAYER_2D && l.prims[3].layer == R_LAYER_SCENE &&
                  !(l.prims[1].flags & R_PRIM_SEMI),
            "the dim comes before the card and the rest of the 2D");
    }
    CHECK(render_2d_message_dims() == before + 1, "counted once");
    free(l.prims);
    free(l.seq);
    n = message_dim_case(1, 0, 0, &l);
    CHECK(n == 3, "message_dim 0: the PS1's (no dim, %d primitives)", n);
    free(l.prims);
    free(l.seq);
    n = message_dim_case(1, 1, 1, &l);
    CHECK(n == 3, "the PS1 look: the PS1's (no dim, %d primitives)", n);
    free(l.prims);
    free(l.seq);
    n = message_dim_case(0, 1, 0, &l);
    CHECK(n == 3, "no inscription: no dim (%d primitives)", n);
    free(l.prims);
    free(l.seq);
    CHECK(render_2d_message_dims() == before + 1, "counted only when added");
    render_records_reset();
}

/* no blackout between areas (docs/GAMEPLAY.md): a record whose tick drew area_draw_entry_fade's black quad of level
 * `drawn` (render_rec_entry_fade_dark) holds that packet at the head of OT entry 0, then the title-like rest of the
 * 2D (a flat quad); with skip_area_blackout on, in modern, the packet of exactly that level is left out, nothing
 * else */
static int blackout_case(int drawn, int packet_level, int option, int ps1_look, RDrawList *l) {
    const r_u32 lv = (r_u32)packet_level;
    /* quad_add_at_depth(0, 0, 320, 240, 0, 224, 15, 15, 1, getTPage(0, 2, 896, 256), getClut(560, 496), lv, lv, lv,
     * 0): uv2's and uv3's pads hold garbage, as retail's packet buffer does */
    const r_u32 fade[9] = { 0x2e000000u | lv << 16 | lv << 8 | lv, 0, 0x7c23e000u, 320u, 0x005ee00fu, 240u << 16,
        0x005bef00u, 240u << 16 | 320u, 0x1234ef0fu };
    static const r_u32 quad[5] = { 0x28404040u, 0x00100010u, 0x00100020u, 0x00200010u, 0x00200020u };
    const r_u32 size = (r_u32)sizeof(R2DHeader) + 2u * (r_u32)sizeof(R2DItem) + (r_u32)sizeof fade + (r_u32)sizeof quad;
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    const RFrame *f;
    const RChunk *c;
    unsigned char *base;
    R2DItem *it;

    render_records_init();
    port_hook_frame_begin();
    render_rec_entry_fade_dark(drawn);
    base = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 0, 0, 0), size);
    if (base == NULL) {
        return -1;
    }
    ((R2DHeader *)(void *)base)->count = 2;
    ((R2DHeader *)(void *)base)->words = (size - (r_u32)sizeof(R2DHeader)) / 4u;
    it = (R2DItem *)(void *)(base + sizeof(R2DHeader));
    memset(it, 0, sizeof *it);
    it->nwords = 9;
    it->layer = R_LAYER_2D;
    it->mode = 0xe1000000u;
    memcpy(it + 1, fade, sizeof fade);
    it = (R2DItem *)(void *)((unsigned char *)(it + 1) + sizeof fade);
    memset(it, 0, sizeof *it);
    it->nwords = 5;
    it->layer = R_LAYER_2D;
    it->mode = 0xe1000000u;
    memcpy(it + 1, quad, sizeof quad);
    port_hook_frame_draw();
    f = render_latest();
    c = f != NULL && f->chunk_count > 0 ? (const RChunk *)(const void *)(f->arena + f->offsets[0]) : NULL;
    if (c == NULL) {
        return -1;
    }
    memset(&s, 0, sizeof s);
    s.skip_area_blackout = option;
    s.ps1_look = ps1_look;
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = f;
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    memset(l, 0, sizeof *l);
    l->path_mask = R_PATH_ALL;
    render_2d_draw(&ctx, c, NULL, l);
    free(l->prims);
    free(l->seq);
    return l->count;
}

/* the HUD's records as 2D items, two flat quads at (16, 16). case_faded: the
 * HUD's fade (RDrawCtx.hud_faded); case_pads: what is left of each of the first two primitives drawn */
static float case_faded;
static int case_pads[2];

static int status_case(int hud_a, int hud_b, int option, int ps1_look) {
    static const r_u32 quad[5] = { 0x28404040u, 0x00100010u, 0x00100020u, 0x00200010u, 0x00200020u };
    const int huds[2] = { hud_a, hud_b };
    const r_u32 size = (r_u32)sizeof(R2DHeader) + 2u * ((r_u32)sizeof(R2DItem) + (r_u32)sizeof quad);
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    RDrawList l;
    const RFrame *f;
    const RChunk *c;
    unsigned char *base, *at;
    int k;

    render_records_init();
    port_hook_frame_begin();
    base = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 0, 0, 0), size);
    if (base == NULL) {
        return -1;
    }
    ((R2DHeader *)(void *)base)->count = 2;
    ((R2DHeader *)(void *)base)->words = (size - (r_u32)sizeof(R2DHeader)) / 4u;
    at = base + sizeof(R2DHeader);
    for (k = 0; k < 2; k++) {
        R2DItem *it = (R2DItem *)(void *)at;

        memset(it, 0, sizeof *it);
        it->nwords = 5;
        it->layer = R_LAYER_2D;
        it->mode = 0xe1000000u;
        it->hud = (r_u8)huds[k];
        memcpy(it + 1, quad, sizeof quad);
        at += sizeof *it + sizeof quad;
    }
    port_hook_frame_draw();
    f = render_latest();
    c = f != NULL && f->chunk_count > 0 ? (const RChunk *)(const void *)(f->arena + f->offsets[0]) : NULL;
    if (c == NULL) {
        return -1;
    }
    memset(&s, 0, sizeof s);
    s.status_display = option;
    s.ps1_look = ps1_look;
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = f;
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    ctx.hud_faded = case_faded;
    memset(&l, 0, sizeof l);
    l.path_mask = R_PATH_ALL;
    render_2d_draw(&ctx, c, NULL, &l);
    for (k = 0; k < 2; k++) {
        case_pads[k] = k < l.count ? l.prims[k].pad : -1;
    }
    free(l.prims);
    free(l.seq);
    return l.count;
}

static void test_hud_fade_records(void) {
    int n;

    n = status_case(4 + 1, 12 + 1, 0, 0);
    CHECK(n == 2, "every record drawn (%d primitives)", n);
    /* the HUD's fade when idle (port/include/port/hud_fade.h) */
    CHECK(case_pads[0] == 0 && case_pads[1] == 0, "no fade: whole");
    case_faded = 0.75f;
    n = status_case(1, 32 + 1, 0, 0);
    CHECK(n == 2 && case_pads[0] == 64 && case_pads[1] == 0,
        "faded to a quarter: the gauge (%d of 255), not a damage number (%d)", case_pads[0], case_pads[1]);
    case_faded = 1.0f;
    n = status_case(4 + 1, 27 + 1, 0, 0);
    CHECK(n == 1 && case_pads[0] == 0, "all faded: the poison icon left out, the quick item row whole (%d primitives)", n);
    n = status_case(4 + 1, 1, 0, 1);
    CHECK(n == 2 && case_pads[0] == 0, "the PS1 look: nothing fades (%d primitives)", n);
    case_faded = 0.0f;
    render_records_reset();
}

/* the status row (render_status_row.c): three icons as the game draws them (sprites, 24 x 24 and 16 x 16 texels), a
 * timed effect's before the ailments' in the walk, and the HP label; `left` of the first ailment's time */
#define ROW_POISON 4
#define ROW_CURSE 12
#define ROW_LABEL 13
#define ROW_TIMED 41
#define ROW_HALF_OFF (0.5f - 1.0f / 256.0f) /* (the vertex shaders' PIX, taken off so that corners are on pixels) */
static float case_pixels; /* RDrawCtx.pixels */
static int row_case(int option, int ps1_look, float left, RDrawList *l) {
    static const struct {
        int record, x, y, size;
        r_u32 tpage, uv;
    } icons[] = { { ROW_TIMED, 283, 40, 24, 0x11e, 24 }, { ROW_POISON, 291, 144, 16, 0x19, 0x7fe2f000u },
        { ROW_CURSE, 291, 208, 16, 0x19, 0x7fe2f040u }, { ROW_LABEL, 13, 16, 16, 0x19, 0x7fe2a070u } };
    enum { COUNT = sizeof icons / sizeof icons[0], WORDS = 4 };
    const r_u32 size = (r_u32)(sizeof(R2DHeader) + COUNT * (sizeof(R2DItem) + WORDS * sizeof(r_u32)));
    float share[PORT_STATUS_RECORDS];
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    const RFrame *f;
    const RChunk *c;
    unsigned char *at;
    int k;

    render_records_init();
    port_hook_frame_begin();
    at = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 0, 0, 0), size);
    if (at == NULL) {
        return -1;
    }
    ((R2DHeader *)(void *)at)->count = COUNT;
    ((R2DHeader *)(void *)at)->words = (size - (r_u32)sizeof(R2DHeader)) / 4u;
    at += sizeof(R2DHeader);
    for (k = 0; k < COUNT; k++) {
        const r_u32 w[WORDS] = { 0x66606060u, (r_u32)icons[k].y << 16 | (r_u32)icons[k].x, icons[k].uv,
            (r_u32)icons[k].size << 16 | (r_u32)icons[k].size };
        R2DItem *it = (R2DItem *)(void *)at;

        memset(it, 0, sizeof *it);
        it->nwords = WORDS;
        it->layer = R_LAYER_2D;
        it->mode = 0xe1000000u | icons[k].tpage;
        it->anchor = R_ANCHOR_RIGHT;
        it->hud = (r_u8)(icons[k].record + 1);
        memcpy(it + 1, w, sizeof w);
        at += sizeof *it + sizeof w;
    }
    port_hook_frame_draw();
    f = render_latest();
    c = f != NULL && f->chunk_count > 0 ? (const RChunk *)(const void *)(f->arena + f->offsets[0]) : NULL;
    if (c == NULL) {
        return -1;
    }
    for (k = 0; k < PORT_STATUS_RECORDS; k++) {
        share[k] = -1.0f;
    }
    share[ROW_POISON] = left;
    memset(&s, 0, sizeof s);
    s.status_display = option;
    s.ps1_look = ps1_look;
    ctx.cur = f;
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    ctx.status_left = share;
    ctx.pixels = case_pixels;
    ctx.hud_faded = case_faded;
    memset(l, 0, sizeof *l);
    l->path_mask = R_PATH_ALL;
    render_2d_draw(&ctx, c, NULL, l);
    return l->count;
}

static void row_free(RDrawList *l) {
    free(l->prims);
    free(l->seq);
}

/* the light (red) of the row's first icon at (x, y) from its middle, logical pixels; -1 none, -2 drawn twice */
static int row_light(const RDrawList *l, float x, float y) {
    float px = 13.0f - ROW_HALF_OFF + 8.0f + x, py = 38.0f - ROW_HALF_OFF + 8.0f + y;
    int k, e, light = -1;

    for (k = 0; k < l->count; k++) {
        const RPrim *p = &l->prims[k];
        float w[3], area;

        if (p->flags & R_PRIM_QUAD) {
            continue; /* (the HP label) */
        }
        for (e = 0; e < 3; e++) {
            const RVertex *a = &p->v[(e + 1) % 3], *b = &p->v[(e + 2) % 3];

            w[e] = (b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x);
        }
        area = w[0] + w[1] + w[2];
        if (area != 0.0f && w[0] / area > 0.0f && w[1] / area > 0.0f && w[2] / area > 0.0f) {
            float r = (w[0] * p->v[0].r + w[1] * p->v[1].r + w[2] * p->v[2].r) / area;

            light = light == -1 ? (int)(r + 0.5f) : -2;
        }
    }
    return light;
}

/* the first icon with `passed` of its time gone: at 100 turns round it, dark before the hand and bright after it */
static void check_clock(float passed) {
    RDrawList l;
    int k;

    row_case(1, 0, 1.0f - passed, &l);
    for (k = 0; k < 100; k++) {
        float turn = ((float)k + 0.37f) / 100.0f, x = sinf(turn * 6.2831853f) * 6.1f, y = -cosf(turn * 6.2831853f) * 6.1f;
        int light = row_light(&l, x, y), want = turn < passed ? 27 : 96;

        if (fabsf(turn - passed) < 0.01f) {
            continue; /* (the hand itself) */
        }
        CHECK(light == want, "%.2f passed: at %.2f of a turn %d, not %d", (double)passed, (double)turn, light, want);
    }
    row_free(&l);
}

/* the pictures in VRAM: the timed effect's (tpage 0x11e, 15-bit), a square of one colour, a speck on it, a figure of 8 x 8
 * with a hole in it; the ailments' (tpage 0x19, 4-bit), full squares of 16 x 16 */
static void row_picture(void) {
    int x, y;

    for (y = 0; y < 24; y++) {
        for (x = 0; x < 24; x++) {
            int figure = x >= 8 && x < 16 && y >= 8 && y < 16, hole = x == 12 && y == 12;

            vram_store[(256 + y) * VRAM_STORE_W + 896 + 24 + x] =
                (figure && !hole) || (x == 20 && y == 5) ? 0xffff : 0x98a5;
        }
    }
    for (y = 0; y < 16; y++) {
        for (x = 0; x < 20; x++) {
            vram_store[(496 + y) * VRAM_STORE_W + 576 + x] = 0x1111;
        }
    }
    vram_store[(0x7fe2 >> 6) * VRAM_STORE_W + (0x7fe2 & 63) * 16 + 1] = 0xffff;
}

/* at `pixels` a logical pixel every corner that is a texel's lies on a whole pixel of the screen, every texel of the
 * ailments `side` wide and of the timed effect `timed`; both pictures in cells of one size */
static void check_grid(float pixels, float side, float timed) {
    RDrawList l;
    int k, c;

    case_pixels = pixels;
    row_case(1, 0, 1.0f, &l);
    for (k = 0; k < l.count - 1; k++) {
        const RPrim *p = &l.prims[k];

        for (c = 0; c < 3; c++) {
            float x = (p->v[c].x + ROW_HALF_OFF) * pixels, y = (p->v[c].y + ROW_HALF_OFF) * pixels;

            CHECK(fabsf(x - roundf(x)) < 0.01f && fabsf(y - roundf(y)) < 0.01f, "%.2f: a corner at %.3f, %.3f",
                (double)pixels, (double)x, (double)y);
        }
        CHECK(fabsf((p->v[1].x - p->v[0].x) * pixels - (p->v[1].u - p->v[0].u) * (p->tpage == 0x11e ? timed : side)) < 0.01f,
            "%.2f: texels %.0f and %.0f wide", (double)pixels, (double)side, (double)timed);
    }
    row_free(&l);
    case_pixels = 0.0f;
}

static void test_status_row(void) {
    RDrawList l;
    int n, k;

    row_picture();
    n = row_case(1, 0, -1.0f, &l);
    CHECK(n == 2 * (8 + 16 + 16) + 1, "a run a line of each figure, two triangles each, and the HP label (%d)", n);
    if (n == 81) {
        CHECK(l.prims[16].v[0].x == 13.0f - ROW_HALF_OFF && l.prims[16].v[0].y == 38.0f - ROW_HALF_OFF,
            "poison first, under the HP gauge");
        CHECK(l.prims[48].v[0].x == 31.0f - ROW_HALF_OFF && l.prims[48].v[0].y == 38.0f - ROW_HALF_OFF, "the curse beside it");
        CHECK(!(l.prims[16].flags & R_PRIM_SEMI) && !(l.prims[0].flags & R_PRIM_SEMI), "opaque");
        CHECK(l.prims[0].v[0].u == 32.0f && l.prims[0].v[1].u == 40.0f, "the timed effect last, only its figure");
        CHECK(fabsf((l.prims[0].v[0].x + l.prims[0].v[1].x) * 0.5f - 57.0f) <= 1.0f, "in its cell's middle, to a pixel");
        CHECK(l.prims[0].anchor == R_ANCHOR_LEFT && l.prims[16].anchor == R_ANCHOR_LEFT, "at the picture's left edge");
        CHECK(l.prims[80].v[0].x == 13.0f && l.prims[80].v[0].y == 16.0f, "the HP label where it was");
    }
    row_free(&l);

    check_grid(2.0f, 2.0f, 1.0f);
    check_grid(3.0f, 3.0f, 2.0f);
    check_grid(4.5f, 4.0f, 3.0f);
    check_grid(6.0f, 6.0f, 4.0f);
    check_grid(9.0f, 9.0f, 6.0f);
    check_grid(1000.0f / 240.0f, 4.0f, 3.0f);
    for (k = 0; k <= 20; k++) {
        check_clock((float)k / 20.0f);
    }

    case_faded = 0.5f;
    row_case(1, 0, 1.0f, &l);
    for (k = 0; k < l.count - 1; k++) {
        CHECK(l.prims[k].pad >= 127 && l.prims[k].pad <= 128, "the HUD half faded: every piece of the icons alike (%d)", l.prims[k].pad);
    }
    case_faded = 0.0f;
    row_free(&l);

    n = row_case(0, 0, 0.5f, &l);
    CHECK(n == 4 && l.prims[1].v[0].x == 291.0f && l.prims[1].v[0].y == 144.0f, "status_display 0: the PS1's places");
    row_free(&l);
    n = row_case(1, 1, 0.5f, &l);
    CHECK(n == 4 && l.prims[1].v[0].x == 291.0f && l.prims[1].v[0].y == 144.0f, "the PS1 look: the PS1's places");
    row_free(&l);
    CHECK(port_status_row_bottom(6) == 54 && port_status_row_bottom(7) == 72, "the seventh icon starts a second line");
    render_records_reset();
}

static void test_area_blackout(void) {
    RDrawList l;
    unsigned long unmatched0, unmatched, skipped0 = render_2d_blackout_skips(&unmatched0), skipped;
    int n;

    n = blackout_case(120, 120, 1, 0, &l);
    CHECK(n == 1, "skip_area_blackout on, the tick's black quad: left out (%d primitives)", n);
    n = blackout_case(120, 120, 1, 1, &l);
    CHECK(n == 2, "the PS1 look: the PS1's black screen (%d primitives)", n);
    skipped = render_2d_blackout_skips(&unmatched);
    CHECK(skipped == skipped0 + 1 && unmatched == unmatched0, "counted (%lu left out, %lu unmatched)",
        skipped - skipped0, unmatched - unmatched0);
    n = blackout_case(120, 120, 0, 0, &l);
    CHECK(n == 2, "skip_area_blackout 0: the PS1's black screen (%d primitives)", n);
    n = blackout_case(-1, 120, 1, 0, &l);
    CHECK(n == 2, "a tick that drew no black quad: the same packet is drawn (a fade channel; %d primitives)", n);
    n = blackout_case(118, 120, 1, 0, &l);
    CHECK(n == 2, "another level than the tick's: drawn (%d primitives)", n);
    render_2d_blackout_skips(&unmatched);
    CHECK(unmatched == unmatched0 + 1, "and counted as unmatched");
    render_records_reset();
}

/* M2h: the HUD's gauges (records 0 and 1) are drawn between the ticks: a gauge item's x lerps from the previous
 * tick's packet to the latest's; other HUD items, t = 1 and no interpolation draw the latest tick's */
static const RChunk *gauge_record(int hud, int right) {
    /* POLY_FT4: colour, (x0, y0), uv0 clut, (x1, y0), uv1 tpage, (x0, y1), uv2, (x1, y1), uv3 */
    r_u32 w[9] = { 0x2c606060u, 0, 0, 0, 0, 0, 0, 0, 0 };
    const r_u32 size = (r_u32)sizeof(R2DHeader) + (r_u32)sizeof(R2DItem) + (r_u32)sizeof w;
    const RFrame *f;
    unsigned char *base;
    R2DItem *it;

    w[1] = (16u << 16) | 10u;
    w[3] = (16u << 16) | (r_u32)right;
    w[5] = (24u << 16) | 10u;
    w[7] = (24u << 16) | (r_u32)right;
    port_hook_frame_begin();
    base = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 0, 0, 0), size);
    if (base == NULL) {
        return NULL;
    }
    ((R2DHeader *)(void *)base)->count = 1;
    ((R2DHeader *)(void *)base)->words = (size - (r_u32)sizeof(R2DHeader)) / 4u;
    it = (R2DItem *)(void *)(base + sizeof(R2DHeader));
    memset(it, 0, sizeof *it);
    it->nwords = 9;
    it->layer = R_LAYER_2D;
    it->hud = (r_u8)hud;
    it->mode = 0xe1000000u;
    memcpy(it + 1, w, sizeof w);
    port_hook_frame_draw();
    f = render_latest();
    return f != NULL && f->chunk_count > 0 ? (const RChunk *)(const void *)(f->arena + f->offsets[0]) : NULL;
}

/* the right edge of the gauge drawn from a record of width 40 then one of width 80, at t (-1: no interpolation) */
static float gauge_right(int hud, float t) {
    static RInterp ip;
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    RDrawList l;
    const RChunk *was, *now;
    float x = -1.0f;

    render_records_init();
    was = gauge_record(hud, 50);
    now = gauge_record(hud, 90);
    if (was == NULL || now == NULL) {
        render_records_reset();
        return -1.0f;
    }
    memset(&s, 0, sizeof s);
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = render_latest();
    ctx.prev = render_previous();
    ctx.t = t < 0.0f ? 1.0f : t;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    ctx.ip = t < 0.0f ? NULL : &ip;
    memset(&l, 0, sizeof l);
    l.path_mask = R_PATH_ALL;
    render_2d_draw(&ctx, now, was, &l);
    if (l.count == 1 && l.prims[0].v[0].x == 10.0f && l.prims[0].v[2].x == 10.0f) {
        x = l.prims[0].v[1].x == l.prims[0].v[3].x ? l.prims[0].v[1].x : -1.0f;
    }
    free(l.prims);
    free(l.seq);
    render_records_reset();
    return x;
}

static void test_hud_gauges(void) {
    float x;

    x = gauge_right(1, 0.25f);
    CHECK(x == 60.0f, "the weapon gauge a quarter of the way: right edge 60 (%g)", (double)x);
    x = gauge_right(2, 0.5f);
    CHECK(x == 70.0f, "the magic gauge half way: right edge 70 (%g)", (double)x);
    x = gauge_right(1, 1.0f);
    CHECK(x == 90.0f, "t = 1: the latest tick's (%g)", (double)x);
    x = gauge_right(1, -1.0f);
    CHECK(x == 90.0f, "no interpolation: the latest tick's (%g)", (double)x);
    x = gauge_right(14, 0.5f);
    CHECK(x == 90.0f, "another HUD record (an HP digit): the latest tick's (%g)", (double)x);
    x = gauge_right(0, 0.5f);
    CHECK(x == 90.0f, "not a HUD record: the latest tick's (%g)", (double)x);
}

/* M2g, the walk's match of the HUD's records (render_2d.c hud_match): the damage numbers, whose four records (32-35)
 * the game rewrites and draws once per number, so the hook's copy holds the last number only. The rows are made as
 * world_render_frame and hud_set_number make them; every digit of every row must get the records' anchor, whatever
 * the last number is (the owner's 2026-12 report: at 16:9 "165" with "67" above it came apart) */
#define HUD_TEST_PACKETS 24

static void hud_test_record(unsigned char *r, int flags, int u, int v, int w, int h, int x, int y) {
    memset(r, 0, 20);
    r[0] = (unsigned char)flags;
    r[1] = 1;
    r[2] = (unsigned char)u;
    r[3] = (unsigned char)v;
    r[4] = (unsigned char)w;
    r[5] = (unsigned char)h;
    r[6] = (unsigned char)x;
    r[7] = (unsigned char)(x >> 8);
    r[8] = (unsigned char)y;
    r[10] = r[12] = 255; /* HUD_SPRITE_SIZE: a sprite */
    r[14] = 0xe2;
    r[15] = 0x7f;
}

static r_u32 hud_test_packets[HUD_TEST_PACKETS][5];
static int hud_test_count;

/* a record's SPRT, as hud_draw_sprite makes it */
static void hud_test_draw(const unsigned char *r) {
    r_u32 *p = hud_test_packets[hud_test_count++];

    p[0] = 4u << 24;
    p[1] = 0x66606060u;
    p[2] = (r_u32)(r[6] | r[7] << 8) | (r_u32)(r[8] | r[9] << 8) << 16;
    p[3] = (r_u32)r[2] | (r_u32)r[3] << 8 | (r_u32)(r[14] | r[15] << 8) << 16;
    p[4] = (r_u32)r[4] | (r_u32)r[5] << 16;
}

/* the packets linked in a table and walked with `recs` as the tick's copy; the 2D chunk, or NULL */
static const RChunk *hud_test_walk(const unsigned char *recs) {
    const RFrame *f;
    int i, here = 0;

    for (i = 0; i < hud_test_count; i++) {
        r_u32 link = i + 1 < hud_test_count ? (r_u32)((size_t)hud_test_packets[i + 1] & 0xffffff) : 0xffffffu;

        hud_test_packets[i][0] = 4u << 24 | link;
    }
    render_records_init();
    port_hook_frame_begin();
    render_rec_hud(recs, 46);
    port_hook_frame_draw();
    render_rec_ot(hud_test_packets[0], &here);
    f = render_latest();
    return f != NULL && f->chunk_count > 0 ? (const RChunk *)(const void *)(f->arena + f->offsets[0]) : NULL;
}

static const R2DItem *hud_test_item(const RChunk *c, int k) {
    const unsigned char *base = (const unsigned char *)render_chunk_payload(c);
    const R2DHeader *h = (const R2DHeader *)(const void *)base;
    const unsigned char *at = base + sizeof *h;

    if (k >= (int)h->count) {
        return NULL;
    }
    while (k-- > 0) {
        at += sizeof(R2DItem) + (size_t)((const R2DItem *)(const void *)at)->nwords * 4u;
    }
    return (const R2DItem *)(const void *)at;
}

/* the damage numbers `values`, the first in the bottom row: how many digits were drawn, and how many of them
 * matched their record and took its anchor */
static int damage_case(const int *values, int n, int *anchored) {
    static unsigned char recs[46 * 20];
    int want[HUD_TEST_PACKETS], row, k;
    const RChunk *c;

    memset(recs, 0, sizeof recs);
    for (k = 0; k < 4; k++) {
        hud_test_record(recs + (32 + k) * 20, 1, 96, 176, 8, 16, 10 + 8 * k, 144);
    }
    recs[36 * 20] = 0xff;
    hud_test_count = 0;
    for (row = 0; row < n; row++) {
        int div = 1000, shown = 0;

        for (k = 0; k < 4; k++, div /= 10) {
            unsigned char *r = recs + (32 + k) * 20;

            shown |= values[row] / div > 0 || k == 3;
            r[0] = (unsigned char)shown;
            r[2] = (unsigned char)(96 + values[row] / div % 10 * 8);
            r[8] = (unsigned char)(144 + 16 * (4 - row));
            if (shown) {
                want[hud_test_count] = 32 + k + 1;
                hud_test_draw(r);
            }
        }
    }
    *anchored = 0;
    c = hud_test_walk(recs);
    for (k = 0; c != NULL && k < hud_test_count; k++) {
        const R2DItem *it = hud_test_item(c, k);

        *anchored += it != NULL && it->anchor == R_ANCHOR_LEFT && it->hud == want[k];
    }
    return hud_test_count;
}

static void test_hud_damage(void) {
    static const int cases[][5] = {
        { 165, -1 }, { 165, 67, -1 }, { 165, 167, -1 }, { 67, 165, -1 }, { 9999, 1, -1 }, { 0, 9999, -1 },
        { 12, 345, 6789, 0, 58 },
    };
    unsigned char recs[46 * 20];
    const RChunk *c;
    const R2DItem *it;
    size_t i;
    int n, drawn, anchored;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        for (n = 0; n < 5 && cases[i][n] >= 0; n++) {
        }
        drawn = damage_case(cases[i], n, &anchored);
        CHECK(drawn > 0 && anchored == drawn, "damage numbers %d, %d, ... (%d shown): %d of %d digits at the left edge",
            cases[i][0], cases[i][1], n, anchored, drawn);
    }
    /* what only looks like one stays the centred screen's: beside the columns, between the rows, no digit; and an HP
     * digit's record still matches its own glyph alone */
    memset(recs, 0, sizeof recs);
    hud_test_record(recs + 14 * 20, 1, 96 + 16, 240, 16, 16, 61, 16);
    hud_test_record(recs + 32 * 20, 1, 96, 176, 8, 16, 10, 144);
    hud_test_count = 0;
    hud_test_draw(recs + 14 * 20);
    hud_test_draw(recs + 32 * 20);
    for (i = 2; i < 6; i++) {
        hud_test_draw(i == 5 ? recs + 14 * 20 : recs + 32 * 20);
    }
    hud_test_packets[2][2] += 4;
    hud_test_packets[3][2] += 8u << 16;
    hud_test_packets[4][3] += 80;
    hud_test_packets[5][3] += 16;
    c = hud_test_walk(recs);
    for (n = 0; n < hud_test_count; n++) {
        it = c != NULL ? hud_test_item(c, n) : NULL;
        CHECK(it != NULL && it->anchor == (n < 2 ? R_ANCHOR_LEFT : R_ANCHOR_AUTO), "HUD match %d: anchor %d", n,
            it != NULL ? it->anchor : -1);
    }
    render_records_reset();
}

#include "test_interp.inc"

/* the H the GTE uses for the game's 300 at a field of view */
static unsigned fov_h(int fov) {
    stgte_h_scale = render_fov_scale(fov);
    return stgte_scaled_h(300);
}

static void test_fov(void) {
    double h60 = 160.0 / tan(30.0 * 3.14159265358979323846 / 180.0);

    CHECK(render_fov_scale(FOV_DEFAULT) == 1.0 && fov_h(FOV_DEFAULT) == 300, "fov: 56 keeps H at 300");
    CHECK(fabs((double)fov_h(60) - h60) <= 0.5, "fov: 60 degrees sets H (%u, %.3f)", fov_h(60), h60);
    CHECK(fov_h(FOV_MIN) > 300, "fov: %d narrows the view (%u)", FOV_MIN, fov_h(FOV_MIN));
    CHECK(fov_h(90) < 200, "fov: 90 widens it (%u)", fov_h(90));
    {
        /* Hor+: 90 at 4:3 is about 106 at 16:9 */
        double hfov = 2.0 * atan(4.0 / 3.0 * 160.0 / (double)fov_h(90)) * 180.0 / 3.14159265358979323846;

        CHECK(fabs(hfov - 106.26) < 0.2, "fov: 90 at 16:9 is about 106 (%.2f)", hfov);
    }
    stgte_h_scale = 1.0;
}

/* a backend that logs its draws (the H each was given, its first batch's first vertex) and depth clears */
static char hands_log[16][24];
static int hands_log_n;

static void hands_log_draw(const RGpuVertex *v, int nverts, const RBatch *batches, int nbatches, const RUniforms *u) {
    (void)v;
    (void)nverts;
    (void)nbatches;
    if (hands_log_n < 16) {
        snprintf(hands_log[hands_log_n++], sizeof hands_log[0], "draw %d h%g", batches->first, (double)u->proj.h);
    }
}

static void hands_log_clear_depth(void) {
    if (hands_log_n < 16) {
        snprintf(hands_log[hands_log_n++], sizeof hands_log[0], "clear");
    }
}

/* the hands keep the game's own H while `fov` scales the scene's (their model is open past the original view) */
static void test_hands_fov(void) {
    static const char *const want[] = { "draw 0 h200", "clear", "draw 6 h300", "draw 9 h200" };
    RenderBackend b;
    RGpuVertex verts[12];
    RBatch batches[4];
    RDrawOut out;
    RUniforms u;
    int i, ok;

    memset(&b, 0, sizeof b);
    b.draw = hands_log_draw;
    b.clear_depth = hands_log_clear_depth;
    memset(verts, 0, sizeof verts);
    memset(&out, 0, sizeof out);
    for (i = 0; i < 4; i++) {
        memset(&batches[i], 0, sizeof batches[i]);
        batches[i].first = i * 3; /* scene, under the hands, hands, 2D: one batch each */
        batches[i].count = 3;
    }
    out.verts = verts;
    out.nverts = 12;
    out.batches = batches;
    out.nbatches = 4;
    out.layer_first[R_LAYER_SCENE] = 0;
    out.layer_first[R_LAYER_UNDER_HANDS] = 1;
    out.layer_first[R_LAYER_HANDS] = 2;
    out.layer_first[R_LAYER_2D] = 3;
    out.layer_first[R_LAYER_COUNT] = 4;
    memset(&u, 0, sizeof u);
    u.proj.h = 200.0f; /* a wide fov */
    u.hands_h = 300.0f;
    hands_log_n = 0;
    render_draw_out(&b, &out, &u);
    ok = hands_log_n == 4;
    for (i = 0; ok && i < 4; i++) {
        ok = strcmp(hands_log[i], want[i]) == 0;
    }
    CHECK(ok, "hands fov: the scene at the fov's H, depth cleared, the hands at the game's, the 2D after (%d calls: "
          "%s / %s / %s / %s)", hands_log_n, hands_log[0], hands_log[1], hands_log[2], hands_log[3]);

    u.hands_h = 0.0f; /* not set: the hands follow proj.h */
    hands_log_n = 0;
    render_draw_out(&b, &out, &u);
    CHECK(hands_log_n == 4 && strcmp(hands_log[2], "draw 6 h200") == 0, "hands fov: no hands_h draws them at proj.h (%s)",
        hands_log[2]);
}

static void test_order(void) {
    RDrawList l;
    int order[16], first[R_LAYER_COUNT + 1], opaque_end[R_LAYER_COUNT], n, i;
    /* scene: two opaque, three semi (keys 5, 9, 5); 2D: two at key 0 */
    static const struct {
        int layer, semi, key;
    } in[] = {
        { R_LAYER_SCENE, 0, 7 }, { R_LAYER_2D, 0, 0 }, { R_LAYER_SCENE, 1, 5 }, { R_LAYER_SCENE, 1, 9 },
        { R_LAYER_SCENE, 0, 2 }, { R_LAYER_SCENE, 1, 5 }, { R_LAYER_2D, 0, 0 },
    };
    static const int modern[] = { 0, 4, 3, 5, 2, 6, 1 }; /* opaque in insertion order; semi 9, then 5s last-first */
    static const int ps1[] = { 3, 0, 5, 2, 4, 6, 1 };    /* all by OT: 9, 7, 5 (last first), 5, 2; 2D last first */

    memset(&l, 0, sizeof l);
    l.path_mask = R_PATH_ALL;
    for (i = 0; i < (int)(sizeof in / sizeof in[0]); i++) {
        RPrim *p = render_list_add(&l, R_PATH_TEST);

        p->layer = (r_u8)in[i].layer;
        p->flags = in[i].semi ? R_PRIM_SEMI : 0;
        p->ot_key = in[i].key;
    }
    n = render_order(&l, 0, order, first, opaque_end);
    CHECK(n == 7 && memcmp(order, modern, sizeof modern) == 0, "modern order: %d %d %d %d %d %d %d", order[0], order[1],
        order[2], order[3], order[4], order[5], order[6]);
    CHECK(opaque_end[R_LAYER_SCENE] == 2 && first[R_LAYER_2D] == 5, "depth-written part, layer starts");
    n = render_order(&l, 1, order, first, opaque_end);
    CHECK(n == 7 && memcmp(order, ps1, sizeof ps1) == 0, "PS1 order: %d %d %d %d %d %d %d", order[0], order[1],
        order[2], order[3], order[4], order[5], order[6]);
    CHECK(opaque_end[R_LAYER_SCENE] == 0, "the PS1 look writes no depth");
    /* modern: the opaque faces outside the ambient occlusion (R_PRIM_NO_AO: ground items) after the other opaque
     * ones (the occlusion is worked out between them), each kept in insertion order; the semi-transparent ones
     * are not moved */
    l.prims[0].flags |= R_PRIM_NO_AO;
    l.prims[3].flags |= R_PRIM_NO_AO;
    {
        static const int no_ao_last[] = { 4, 0, 3, 5, 2, 6, 1 };

        n = render_order(&l, 0, order, first, opaque_end);
        CHECK(n == 7 && memcmp(order, no_ao_last, sizeof no_ao_last) == 0,
            "modern order, the opaque R_PRIM_NO_AO faces last: %d %d %d %d %d %d %d", order[0], order[1], order[2],
            order[3], order[4], order[5], order[6]);
        CHECK(opaque_end[R_LAYER_SCENE] == 2, "modern order, R_PRIM_NO_AO: the depth-written part as before");
    }
    l.path_mask = R_PATH_BIT(R_PATH_WORLD);
    CHECK(render_list_add(&l, R_PATH_TEST) == NULL, "--draw-only drops other paths");
    free(l.prims);
    free(l.seq);
}

/* ---- with GL: native vs the oracle ----------------------------------------------------------------- */
#ifdef ST_HAVE_GL

/* the backend the GPU tests draw with (gpu_suite) */
static const RenderBackend *be;

/* textures: a 4-bit page at x 512, an 8-bit page at x 576, a 15-bit page at x 640; CLUTs at y 500 */
#define TP4 (8 | (0 << 7))
#define TP8 (9 | (1 << 7))
#define TP15 (10 | (2 << 7))
#define CLUT4 ((0 >> 4) | (500 << 6))
#define CLUT8 ((256 >> 4) | (501 << 6))

static void setup_textures(void) {
    int x, y;

    memset(vram_store, 0, sizeof vram_store);
    /* CLUTs: entry 0 transparent, odd entries with the STP bit */
    for (x = 0; x < 16; x++) {
        vram_store[500 * 1024 + x] = x == 0 ? 0 : (unsigned short)((x * 2) | ((31 - x * 2) << 5) | ((x * 37 & 31) << 10) | (x & 1 ? 0x8000 : 0));
    }
    for (x = 0; x < 256; x++) {
        vram_store[501 * 1024 + 256 + x] =
            x == 0 ? 0 : (unsigned short)((x & 31) | (((x >> 3) & 31) << 5) | (((255 - x) >> 3) << 10) | (x % 3 == 0 ? 0x8000 : 0));
    }
    for (y = 0; y < 256; y++) {
        for (x = 0; x < 64; x++) {
            int u = x * 4;
            unsigned short w = 0;
            int k;

            for (k = 0; k < 4; k++) {
                int idx = (((u + k) >> 3) + (y >> 3)) & 15; /* 8x8 checks of all 16 entries */

                w |= (unsigned short)(idx << (k * 4));
            }
            vram_store[y * 1024 + 512 + x] = w;
            vram_store[y * 1024 + 576 + x] =
                (unsigned short)(((x * 2 + y) & 255) | ((((x * 2 + 1) ^ y) & 255) << 8));
            vram_store[y * 1024 + 640 + x] =
                (unsigned short)((x & 31) | ((y & 31) << 5) | (((x + y) >> 2 & 31) << 10) | ((x ^ y) & 16 ? 0x8000 : 0));
        }
    }
    vram_store_touch_all();
}

static unsigned int vxy(float x, float y) {
    return ((unsigned int)(unsigned short)(short)floorf(y) << 16) | (unsigned short)(short)floorf(x);
}

static unsigned int rgb(const RVertex *v) {
    return (unsigned int)v->r | (unsigned int)v->g << 8 | (unsigned int)v->b << 16;
}

/* the screen position the oracle gets: the GTE's projection, truncated as RTPS stores it */
static void project(const RPrim *p, int i, float *x, float *y) {
    if (p->space == R_SPACE_VIEW) {
        *x = floorf(160.0f + 300.0f * p->v[i].x / p->v[i].z);
        *y = floorf(120.0f + 300.0f * p->v[i].y / p->v[i].z);
    } else {
        *x = p->v[i].x;
        *y = p->v[i].y;
    }
}

/* one primitive as the GP0 words the game's packet would hold (E1h first: the page, ABR, dither) */
static void oracle_draw(const RPrim *p) {
    unsigned int w[16];
    int n = 0, i, nv = (p->flags & R_PRIM_QUAD) ? 4 : 3;
    int textured = (p->flags & R_PRIM_TEXTURED) != 0, gouraud = (p->flags & R_PRIM_GOURAUD) != 0;
    unsigned int op = 0x20 | (gouraud ? 0x10 : 0) | (nv == 4 ? 0x08 : 0) | (textured ? 0x04 : 0) |
                      ((p->flags & R_PRIM_SEMI) ? 0x02 : 0) | ((p->flags & R_PRIM_RAW) ? 0x01 : 0);
    unsigned int e1 = 0xe1000000u | 0x200u | (p->tpage & 0x19f) | ((unsigned int)(p->abr & 3) << 5);

    gpu_gp0(&e1, 1);
    for (i = 0; i < nv; i++) {
        float x, y;

        project(p, i, &x, &y);
        if (i == 0 || gouraud) {
            w[n++] = (i == 0 ? op << 24 : 0) | rgb(&p->v[i]);
        }
        w[n++] = vxy(x, y);
        if (textured) {
            unsigned int uv = (unsigned int)p->v[i].u | (unsigned int)p->v[i].v << 8;

            if (i == 0) {
                uv |= (unsigned int)p->clut << 16;
            } else if (i == 1) {
                uv |= (unsigned int)((p->tpage & 0x19f) | ((p->abr & 3) << 5)) << 16;
            }
            w[n++] = uv;
        }
    }
    gpu_gp0(w, n);
}

typedef struct {
    const char *name;
    RPrim prims[8];
    int count;
    int oracle_order[8]; /* the PS1's drawing order (indices into prims) */
} Case;

static RPrim textured(RPrim p, int tpage, int clut, int u0, int v0, int u1, int v1) {
    int i;

    p.flags |= R_PRIM_TEXTURED;
    p.tpage = (r_u16)tpage;
    p.clut = (r_u16)clut;
    for (i = 0; i < 4; i++) {
        p.v[i].u = (float)(i & 1 ? u1 : u0);
        p.v[i].v = (float)(i & 2 ? v1 : v0);
    }
    return p;
}

static RPrim gouraud(RPrim p) {
    p.flags |= R_PRIM_GOURAUD;
    p.v[1].r = 255;
    p.v[1].g = 40;
    p.v[2].g = 220;
    p.v[2].b = 30;
    p.v[3].b = 250;
    p.v[3].r = 10;
    return p;
}

static RPrim semi(RPrim p, int abr) {
    p.flags |= R_PRIM_SEMI;
    p.abr = (r_u8)abr;
    return p;
}

static RPrim tri(RPrim p) {
    p.flags &= (r_u16)~R_PRIM_QUAD;
    p.v[2].x = p.v[0].x + 5;
    return p;
}

/* a background for the blending cases, the same in both renderers */
static RPrim backdrop(void) {
    RPrim b = quad_prim(0, 0, 320, 240, 200, 60, 120);

    b.v[1].r = 20;
    b.v[2].g = 250;
    b.v[3].b = 10;
    b.flags |= R_PRIM_GOURAUD;
    return b;
}

static RPrim view_quad(void) {
    /* a camera-space quad leaning away: corners at z 400..1600 */
    RPrim p = quad_prim(0, 0, 1, 1, 128, 128, 128);
    static const float pos[4][3] = { { -300, -200, 400 }, { 300, -200, 400 }, { -700, 300, 1600 }, { 700, 300, 1600 } };
    int i;

    p.space = R_SPACE_VIEW;
    p.layer = R_LAYER_SCENE;
    for (i = 0; i < 4; i++) {
        p.v[i].x = pos[i][0];
        p.v[i].y = pos[i][1];
        p.v[i].z = pos[i][2];
    }
    return p;
}

static int build_cases(Case *c) {
    int n = 0, i, k;

    memset(c, 0, sizeof(Case) * 24);
#define ADD(nm) (c[n].name = (nm), &c[n++])
    {
        Case *k1 = ADD("flat");
        k1->prims[k1->count++] = quad_prim(10, 12, 150, 100, 250, 30, 90);
        k1->prims[k1->count++] = tri(quad_prim(100, 80, 300, 230, 20, 200, 60));
    }
    {
        Case *k1 = ADD("gouraud");
        k1->prims[k1->count++] = gouraud(quad_prim(5, 5, 315, 235, 100, 100, 100));
        k1->prims[k1->count++] = tri(gouraud(quad_prim(40, 30, 200, 200, 0, 0, 0)));
    }
    {
        Case *k1 = ADD("tex4");
        k1->prims[k1->count++] = textured(quad_prim(8, 8, 136, 136, 128, 128, 128), TP4, CLUT4, 0, 0, 128, 128);
        k1->prims[k1->count++] = textured(quad_prim(150, 20, 310, 200, 200, 90, 128), TP4, CLUT4, 16, 8, 96, 98);
    }
    {
        Case *k1 = ADD("tex8_gouraud");
        k1->prims[k1->count++] = gouraud(textured(quad_prim(20, 10, 300, 230, 128, 128, 128), TP8, CLUT8, 0, 0, 120, 200));
    }
    {
        Case *k1 = ADD("tex15_raw");
        RPrim p = textured(quad_prim(30, 20, 94, 84, 30, 30, 30), TP15, 0, 0, 0, 64, 64);

        p.flags |= R_PRIM_RAW;
        k1->prims[k1->count++] = p;
        k1->prims[k1->count++] = textured(quad_prim(120, 40, 312, 232, 90, 160, 255), TP15, 0, 0, 0, 64, 64);
    }
    for (k = 0; k < 4; k++) {
        static const char *names[4] = { "semi0_flat", "semi1_flat", "semi2_flat", "semi3_flat" };
        Case *k1 = ADD(names[k]);

        k1->prims[k1->count++] = backdrop();
        k1->prims[k1->count++] = semi(quad_prim(40, 40, 280, 200, 120, 160, 200), k);
    }
    for (k = 0; k < 4; k++) {
        static const char *names[4] = { "semi0_tex", "semi1_tex", "semi2_tex", "semi3_tex" };
        Case *k1 = ADD(names[k]);

        k1->prims[k1->count++] = backdrop();
        k1->prims[k1->count++] = semi(textured(quad_prim(20, 20, 148, 148, 128, 128, 128), TP4, CLUT4, 0, 0, 128, 128), k);
        k1->prims[k1->count++] = semi(textured(quad_prim(160, 30, 288, 222, 128, 128, 128), TP15, 0, 0, 0, 64, 96), k);
    }
    {
        Case *k1 = ADD("view_projected");
        k1->prims[k1->count++] = view_quad();
        k1->prims[k1->count++] = textured(view_quad(), TP4, CLUT4, 0, 0, 255, 255);
        k1->prims[1].v[0].x -= 200; /* (a second, textured one beside it) */
        k1->prims[1].v[2].x -= 200;
        k1->prims[0].ot_key = 1; /* (the grey one farther: drawn first) */
        k1->count = 2;
    }
    {
        /* the OT: scene-layer semi quads with keys 3, 8, 3 (non-immediate): the PS1 draws key 8 first,
         * then the two at key 3, the one added last first */
        Case *k1 = ADD("ot_order");
        RPrim a = semi(quad_prim(20, 20, 200, 160, 250, 20, 20), 1), b = semi(quad_prim(80, 60, 260, 200, 20, 250, 20), 0),
              d = semi(quad_prim(140, 100, 300, 230, 20, 20, 250), 3);

        a.layer = b.layer = d.layer = R_LAYER_SCENE;
        a.ot_key = 3;
        b.ot_key = 8;
        d.ot_key = 3;
        k1->prims[k1->count++] = backdrop();
        k1->prims[0].layer = R_LAYER_SCENE;
        k1->prims[0].ot_key = 100;
        k1->prims[k1->count++] = a;
        k1->prims[k1->count++] = b;
        k1->prims[k1->count++] = d;
        k1->oracle_order[0] = 0;
        k1->oracle_order[1] = 2;
        k1->oracle_order[2] = 3;
        k1->oracle_order[3] = 1;
    }
#undef ADD
    for (i = 0; i < n; i++) {
        if (strcmp(c[i].name, "ot_order") != 0) {
            for (k = 0; k < c[i].count; k++) {
                c[i].oracle_order[k] = k;
                c[i].prims[k].flags |= (c[i].prims[k].layer == R_LAYER_2D) ? R_PRIM_IMMEDIATE : 0;
            }
        }
    }
    return n;
}

static unsigned char native_px[320 * 240 * 4], oracle_px[320 * 240 * 4], heat_px[320 * 240 * 4];

static void run_case(const Case *c) {
    static RDrawList list;
    static RDrawOut out;
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    RUniforms u;
    RCompareStats st;
    static const float black[3] = { 0, 0, 0 };
    VramRect rects[64];
    int i, w, h, x, y, nr;

    /* the oracle: drawing area (0,0)-(319,239), no offset, cleared to black */
    {
        unsigned int env[4] = { 0xe3000000u, 0xe4000000u | 319u | (239u << 10), 0xe5000000u, 0xe6000000u };

        gpu_gp0(env, 4);
    }
    gpu_fill(0, 0, 320, 240, 0);
    for (i = 0; i < c->count; i++) {
        oracle_draw(&c->prims[c->oracle_order[i]]);
    }
    for (y = 0; y < 240; y++) {
        for (x = 0; x < 320; x++) {
            unsigned short v = vram_store[y * 1024 + x];
            unsigned char *o = &oracle_px[(y * 320 + x) * 4];

            o[0] = (unsigned char)(((v & 31) << 3) | ((v & 31) >> 2));
            o[1] = (unsigned char)((((v >> 5) & 31) << 3) | (((v >> 5) & 31) >> 2));
            o[2] = (unsigned char)((((v >> 10) & 31) << 3) | (((v >> 10) & 31) >> 2));
            o[3] = 255;
        }
    }
    /* native: the primitives as one tick's record, then the whole pipeline */
    port_hook_frame_begin();
    for (i = 0; i < c->count; i++) {
        render_rec_prim(R_ID(R_KIND_TEST, i + 1, 0, 0), &c->prims[i]);
    }
    port_hook_frame_draw();
    nr = vram_store_take_dirty(rects, 64);
    be->upload_vram(vram_store, rects, nr);
    memset(&s, 0, sizeof s);
    s.ps1_look = 1;
    s.draw_only = R_PATH_ALL;
    ctx.cur = render_latest();
    ctx.prev = NULL;
    ctx.t = 1.0f;
    ctx.wide = 1.0f;
    ctx.settings = &s;
    list.path_mask = R_PATH_ALL;
    render_build(&ctx, &list, &out);
    CHECK(be->begin(1, 320, 240, black) == 0, "%s: target", c->name);
    memset(&u, 0, sizeof u);
    u.screen_w = 320;
    u.screen_h = 240;
    u.proj.h = 300;
    u.proj.ofs_x = 160;
    u.proj.ofs_y = 120;
    u.ps1_look = 1;
    u.filter = RF_NEAREST;
    u.near_z = 16;
    u.far_z = 1048576;
    render_draw_out(be, &out, &u);
    CHECK(be->read_rgba(1, native_px, sizeof native_px, &w, &h) == 0 && w == 320 && h == 240,
        "%s: read back", c->name);
    render_compare_rgba(oracle_px, native_px, 320, 240, &st, heat_px);
    printf("%-16s same %6ld near %6ld off %5ld (edge %5ld) off_share %.4f\n", c->name, st.same, st.one_step, st.off,
        st.off_edge, st.off_share);
    {
        /* at most 0.1% off away from edges, 1% off in all, 97% within one 5-bit step (coverage is
         * exact where no edge is diagonal: the edge rule and the half-pixel bias match the PS1's) */
        int bad = st.off_share > 0.001 || (double)st.off / (double)st.total > 0.01 ||
                  (double)(st.same + st.one_step) / (double)st.total < 0.97;
        char path[512];

        if (!bad && getenv("ST_RENDER_TEST_PNG") == NULL) {
            return; /* (ST_RENDER_TEST_PNG=1: the pictures of every case) */
        }
        CHECK(!bad, "%s: native differs from the oracle (off_share %.4f)", c->name, st.off_share);
        snprintf(path, sizeof path, "%s/%s_oracle.png", out_dir, c->name);
        render_write_png(path, oracle_px, 320, 240);
        snprintf(path, sizeof path, "%s/%s_native.png", out_dir, c->name);
        render_write_png(path, native_px, 320, 240);
        snprintf(path, sizeof path, "%s/%s_heat.png", out_dir, c->name);
        render_write_png(path, heat_px, 320, 240);
    }
}

/* ---- M2g: picture features (MSAA, widescreen anchors) ----------------------------------------------- */

static unsigned char feat_px[1708 * 960 * 4]; /* (the fill test's 16:9 at 4x) */
/* texture sharpness: draw_modern's 3D filter, texture AA and sharp bilinear's blend */
static int feat_filter = RF_NEAREST, feat_aniso = 1;
static float feat_soft;
/* lighting: draw_modern's look pass (test_look) */
static RLook feat_look;
/* the pictures read back now differ between GL and Vulkan by design (compare_captures) */
static int capture_loose;
/* the target draw_modern draws into and reads back: 1 (the comparison's), or 0 (the picture: test_crt presents it) */
static int feat_slot = 1;

/* the primitives as one record, built in modern (not the PS1 look), drawn into target 1 at w x h with the
 * 3D `wide` times as wide as 4:3 and `samples` MSAA, read back into feat_px */
static int draw_modern_at(const RPrim *prims, int n, int w, int h, float wide, int samples) {
    static RDrawList list;
    static RDrawOut out;
    static const float black[3] = { 0, 0, 0 };
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    RUniforms u;
    int i, rw, rh;

    port_hook_frame_begin();
    for (i = 0; i < n; i++) {
        render_rec_prim(R_ID(R_KIND_TEST, i + 1, 0, 0), &prims[i]);
    }
    port_hook_frame_draw();
    memset(&s, 0, sizeof s);
    s.draw_only = R_PATH_ALL;
    s.filter_3d = feat_filter;
    s.filter_2d = RF_NEAREST;
    ctx.cur = render_latest();
    ctx.prev = NULL;
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = wide;
    list.path_mask = R_PATH_ALL;
    render_build(&ctx, &list, &out);
    if (be->begin(feat_slot, w, h, black) != 0) {
        return -1;
    }
    memset(&u, 0, sizeof u);
    u.screen_w = 320;
    u.screen_h = 240;
    u.proj.h = 300;
    u.proj.ofs_x = 160;
    u.proj.ofs_y = 120;
    u.filter = feat_filter;
    u.aniso = feat_aniso;
    u.soft = feat_soft;
    u.near_z = 16;
    u.far_z = 1048576;
    u.wide = wide;
    u.look = feat_look;
    render_draw_out_ms(be, &out, &u, samples, black, NULL, NULL, NULL);
    if (be->read_rgba(feat_slot, feat_px, sizeof feat_px, &rw, &rh) != 0 || rw != w || rh != h) {
        return -1;
    }
    return 0;
}

static int draw_modern(const RPrim *prims, int n, int w, float wide, int samples) {
    return draw_modern_at(prims, n, w, 240, wide, samples);
}

static const unsigned char *feat_at(int w, int x, int y) {
    return &feat_px[((size_t)y * (size_t)w + (size_t)x) * 4];
}

static void test_msaa(void) {
    /* a white scene-layer triangle with long diagonal edges: with 4x MSAA its edge pixels are partly
     * covered (grey), without none are; a 2D quad drawn after the resolve stays hard-edged */
    RPrim p[2];
    int pass, x, y, grey[2] = { 0, 0 }, grey2d[2] = { 0, 0 };

    p[0] = tri(quad_prim(10, 10, 300, 230, 255, 255, 255));
    p[0].v[2].x = 30;
    p[0].v[1].y = 40;
    p[0].layer = R_LAYER_SCENE;
    p[1] = quad_prim(200, 150, 260, 200, 255, 255, 255);
    p[1].v[1].x = 262.5f; /* (a slanted 2D edge) */
    for (pass = 0; pass < 2; pass++) {
        CHECK(draw_modern(p, 2, 320, 1.0f, pass ? 4 : 0) == 0, "msaa %d: drawn and read back", pass ? 4 : 0);
        for (y = 0; y < 240; y++) {
            for (x = 0; x < 320; x++) {
                const unsigned char *c = feat_at(320, x, y);

                if (c[0] > 8 && c[0] < 247) {
                    if (x >= 200 && x < 264 && y >= 150 && y < 200) {
                        grey2d[pass]++;
                    } else {
                        grey[pass]++;
                    }
                }
            }
        }
    }
    printf("msaa: edge pixels partly covered: off %d, 4x %d (2D after the resolve: %d, %d)\n", grey[0], grey[1], grey2d[0],
        grey2d[1]);
    CHECK(grey[0] == 0, "msaa off: no partly covered pixels (%d)", grey[0]);
    CHECK(grey[1] > 200, "msaa 4x: the 3D's edges are smoothed (%d)", grey[1]);
    CHECK(grey2d[1] == 0, "msaa 4x: the 2D is drawn after the resolve, not multisampled (%d)", grey2d[1]);
}

static void test_widescreen(void) {
    /* 16:9 at 240 lines: 427 wide, the 3D 4/3 times as wide. A left-anchored, a right-anchored, a centred
     * and a full-width (stretched) 2D item, and a camera-space quad on the view axis */
    RPrim p[5];
    const int w = 427;
    const float wide = 427.0f / 320.0f;
    const unsigned char *c;

    p[0] = quad_prim(0, 10, 10, 20, 255, 0, 0);
    p[0].anchor = R_ANCHOR_LEFT;
    p[1] = quad_prim(310, 10, 320, 20, 0, 255, 0);
    p[1].anchor = R_ANCHOR_RIGHT;
    p[2] = quad_prim(150, 30, 170, 40, 0, 0, 255);
    p[3] = quad_prim(0, 220, 320, 240, 255, 255, 0); /* automatic: covers the screen's width, stretched */
    p[4] = quad_prim(0, 0, 1, 1, 255, 0, 255);
    {
        static const float pos[4][3] = { { -40, -40, 1000 }, { 40, -40, 1000 }, { -40, 40, 1000 }, { 40, 40, 1000 } };
        int i;

        p[4].space = R_SPACE_VIEW;
        p[4].layer = R_LAYER_SCENE;
        for (i = 0; i < 4; i++) {
            p[4].v[i].x = pos[i][0];
            p[4].v[i].y = pos[i][1];
            p[4].v[i].z = pos[i][2];
        }
    }
    CHECK(draw_modern(p, 5, w, wide, 0) == 0, "widescreen: drawn and read back");
    c = feat_at(w, 2, 15);
    CHECK(c[0] > 200 && c[1] < 50, "widescreen: a left-anchored item at the left edge (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, w - 3, 15);
    CHECK(c[1] > 200 && c[0] < 50, "widescreen: a right-anchored item at the right edge (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, 50, 15);
    CHECK(c[0] < 50 && c[1] < 50, "widescreen: nothing stretched the anchored items (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, w / 2, 35);
    CHECK(c[2] > 200 && c[0] < 50, "widescreen: a centred item in the middle (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, 160 + 2, 35); /* (where it sat in 4:3: now left of it, outside its 20 * 1 columns) */
    CHECK(c[2] < 50, "widescreen: the centred item moved with the 3D (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, 1, 230);
    CHECK(c[0] > 200 && c[1] > 200, "widescreen: a full-width item reaches the left edge (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, w - 2, 230);
    CHECK(c[0] > 200 && c[1] > 200, "widescreen: and the right edge (%d,%d,%d)", c[0], c[1], c[2]);
    /* the camera-space quad: 24 logical pixels wide at the centre (H 300, z 1000), the same width in pixels
     * at 427 (Hor+: the height sets the scale) */
    c = feat_at(w, w / 2, 120);
    CHECK(c[0] > 200 && c[2] > 200, "widescreen: the view axis at the picture's centre (%d,%d,%d)", c[0], c[1], c[2]);
    c = feat_at(w, w / 2 + 14, 120);
    CHECK(c[0] < 50, "widescreen: Hor+ keeps the 3D's scale (%d,%d,%d)", c[0], c[1], c[2]);
}

/* the primitives render_build extends past the screen's left or top edge, in modern or the PS1 look (bit i:
 * primitive i) */
static unsigned fill_flags(const RPrim *prims, int n, int ps1_look) {
    static RDrawList list;
    static RDrawOut out;
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    unsigned bits = 0;
    int i, k;

    port_hook_frame_begin();
    for (i = 0; i < n; i++) {
        render_rec_prim(R_ID(R_KIND_TEST, i + 1, 0, 0), &prims[i]);
    }
    port_hook_frame_draw();
    memset(&s, 0, sizeof s);
    s.draw_only = R_PATH_ALL;
    s.ps1_look = ps1_look;
    ctx.cur = render_latest();
    ctx.prev = NULL;
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    list.path_mask = R_PATH_ALL;
    render_build(&ctx, &list, &out);
    /* (told apart by their colour) */
    for (k = 0; k < out.nverts; k++) {
        const RGpuVertex *v = &out.verts[k];

        for (i = 0; i < n; i++) {
            if (v->r == prims[i].v[0].r && v->g == prims[i].v[0].g && v->b == prims[i].v[0].b &&
                    (v->x < 0.0f || v->y < 0.0f)) {
                bits |= 1u << i;
            }
        }
    }
    return bits;
}

static void test_fills(void) {
    /* the owner's black screen between areas (2026-12-05): retail's fades are 0,0 .. 320,240 quads; the
     * half-pixel offset of the 2D moved them half a logical pixel right and down, so at 2560x1440 4 columns
     * at the left and 3 rows at the top showed the world. In modern a primitive spanning the screen's width
     * or height is a fill and covers the picture's edges; other 2D is unchanged; the PS1 look is as it
     * was. Drawn at 4x (1280x960, 4:3) and 16:9 (1707x960); then a textured full-screen quad samples
     * inside the screen exactly as a smaller one does */
    RPrim p[4];
    static const int sizes[2] = { 1280, 1707 };
    int pass, w, h = 960, x, y, bad;
    const unsigned char *c;

    p[0] = quad_prim(0, 0, 320, 240, 255, 255, 255);  /* a full-screen fade */
    p[1] = quad_prim(0, 0, 320, 10, 255, 0, 0);       /* a band across the top */
    p[2] = quad_prim(0, 0, 10, 240, 0, 255, 0);       /* a band down the left side */
    p[3] = quad_prim(100, 100, 110, 110, 0, 0, 255);  /* a sprite: keeps the offset */
    CHECK(fill_flags(p, 4, 0) == 7u, "fills: modern flags the screen-spanning primitives only (%x)", fill_flags(p, 4, 0));
    CHECK(fill_flags(p, 4, 1) == 0u, "fills: the PS1 look flags none (%x)", fill_flags(p, 4, 1));
    for (pass = 0; pass < 2; pass++) {
        w = sizes[pass];
        CHECK(draw_modern_at(p, 1, w, h, (float)w * 3.0f / (4.0f * (float)h), 0) == 0, "fills %d: drawn", w);
        bad = 0;
        for (y = 0; y < h; y++) {
            for (x = 0; x < w; x++) {
                c = feat_at(w, x, y);
                bad += c[0] < 250 || c[1] < 250 || c[2] < 250;
            }
        }
        CHECK(bad == 0, "fills %dx%d: the full-screen quad covers every pixel (%d not)", w, h, bad);
        CHECK(draw_modern_at(p + 1, 2, w, h, (float)w * 3.0f / (4.0f * (float)h), 0) == 0, "fills %d: drawn", w);
        c = feat_at(w, 0, 0);
        CHECK(c[0] > 200 || c[1] > 200, "fills %d: the bands reach the top-left corner (%d,%d,%d)", w, c[0], c[1], c[2]);
        /* (a band only the screen's height, not its width, stays with the 4:3 screen in the middle: its
         * left edge is the 4:3 screen's, without the offset) */
        c = feat_at(w, (w - 1280 + 1) / 2, h / 2);
        CHECK(c[1] > 200 && c[0] < 50, "fills %d: the side band reaches the 4:3 screen's left edge (%d,%d,%d)", w, c[0],
            c[1], c[2]);
        c = feat_at(w, w - 1, 0);
        CHECK(c[0] > 200 && c[1] < 50, "fills %d: the top band reaches the top-right corner (%d,%d,%d)", w, c[0], c[1], c[2]);
        c = feat_at(w, (w - 1280 + 1) / 2, h - 1);
        CHECK(c[1] > 200, "fills %d: the side band reaches the bottom (%d,%d,%d)", w, c[0], c[1], c[2]);
    }
    /* a textured full-screen quad (4-bit checks, 8 texels each, one texel a logical pixel) against the
     * same texture on a quad one pixel short of each edge (not a fill): every pixel inside matches */
    {
        RPrim t[2];
        static unsigned char ref[1280 * 960 * 4];

        t[0] = textured(quad_prim(1, 1, 319, 239, 128, 128, 128), TP4, CLUT4, 0, 1, 0, 239);
        t[0].v[0].u = t[0].v[2].u = 0.75f; /* (u = 0.75 x: three texels every four logical pixels) */
        t[0].v[1].u = t[0].v[3].u = 239.25f;
        CHECK(draw_modern_at(t, 1, 1280, 960, 1.0f, 0) == 0, "fills: textured reference drawn");
        memcpy(ref, feat_px, sizeof ref);
        t[1] = textured(quad_prim(0, 0, 320, 240, 128, 128, 128), TP4, CLUT4, 0, 0, 240, 240);
        CHECK(fill_flags(t + 1, 1, 0) == 1u, "fills: the textured full-screen quad is extended");
        CHECK(draw_modern_at(t + 1, 1, 1280, 960, 1.0f, 0) == 0, "fills: textured full-screen drawn");
        bad = 0;
        for (y = 8; y < 952; y++) {
            for (x = 8; x < 1272; x++) {
                bad += memcmp(&ref[((size_t)y * 1280 + (size_t)x) * 4], feat_at(1280, x, y), 4) != 0;
            }
        }
        /* (a few pixels may land on the other side of a texel edge: the fill's triangles are far bigger, and a
         * rasteriser's interpolation over them, llvmpipe's Vulkan one, can be a few hundredths of a texel off) */
        CHECK(bad <= 8, "fills: the textured fill samples inside the screen as before (%d pixels differ)", bad);
        c = feat_at(1280, 0, 0);
        CHECK(c[3] != 0 || c[0] != 0 || c[1] != 0 || c[2] != 0, "fills: and covers the top-left pixel (%d,%d,%d)", c[0],
            c[1], c[2]);
    }
    /* the sprite at 4x 4:3: 100.5 .. 110.5 logical pixels (the offset kept), columns 402 .. 441 */
    CHECK(draw_modern_at(p + 3, 1, 1280, 960, 1.0f, 0) == 0, "fills: sprite drawn");
    c = feat_at(1280, 401, 420);
    CHECK(c[2] < 50, "fills: the sprite keeps the half-pixel offset (column 401: %d)", c[2]);
    c = feat_at(1280, 402, 420);
    CHECK(c[2] > 200, "fills: the sprite starts at column 402 (%d)", c[2]);
}

/* a letter of a font page: 8 x 8 texels of one colour, its neighbours in the page of another */
static void test_glyph_edges(void) {
    /* at 939 lines a row and a column of pixels fall within the shader's 1/512 texel nudge of logical 85 and 45: a
     * letter ending there took the neighbour's first texels, a line along its edge (1080, 1440: none) */
    enum { W = 1669, H = 939 };
    static const float across[2][2] = { { 8, 16 }, { 16, 8 } }; /* (as drawn, and mirrored: mirror_fix has moved it) */
    int k, x, y;

    for (k = 0; k < 2; k++) {
        RPrim p = textured(quad_prim(37, 77, 45, 85, 128, 128, 128), TP4, CLUT4, 8, 8, 16, 16);
        unsigned char ink[3];
        int drawn = 0, stray = 0;

        p.flags |= R_PRIM_2D;
        p.v[0].u = p.v[2].u = across[k][0];
        p.v[1].u = p.v[3].u = across[k][1];
        CHECK(draw_modern_at(&p, 1, W, H, (float)W * 3.0f / (4.0f * (float)H), 0) == 0, "glyph edges: drawn");
        /* (the 4:3 screen in the middle: the letter's middle at logical 41, 81) */
        memcpy(ink, feat_at(W, (W - H * 4 / 3) / 2 + 41 * H / 240 + 2, 81 * H / 240 + 2), 3);
        for (y = 76 * H / 240; y < 87 * H / 240; y++) {
            for (x = (W - H * 4 / 3) / 2 + 36 * H / 240; x < (W - H * 4 / 3) / 2 + 47 * H / 240; x++) {
                const unsigned char *c = feat_at(W, x, y);

                if (c[0] + c[1] + c[2] != 0) {
                    drawn++;
                    stray += memcmp(c, ink, 3) != 0;
                }
            }
        }
        CHECK(drawn > 900 && stray == 0, "glyph edges %d: %d of %d pixels are the neighbour's", k, stray, drawn);
    }
}

/* ---- texture sharpness: sharp bilinear, bicubic, texture AA (docs/M2_TEXTURES.md) ---------------------- */

/* a camera-space quad facing the eye at z 300 (H 300: one unit a pixel), x0..x1 by y0..y1, with the 4-bit
 * checks (8 x 8 texels each) over u 0..u1, v 0..v1 */
static RPrim facing_quad(float x0, float y0, float x1, float y1, int u1, int v1) {
    RPrim p = textured(quad_prim(0, 0, 1, 1, 128, 128, 128), TP4, CLUT4, 0, 0, u1, v1);
    int i;

    p.space = R_SPACE_VIEW;
    p.layer = R_LAYER_SCENE;
    for (i = 0; i < 4; i++) {
        p.v[i].x = i & 1 ? x1 : x0;
        p.v[i].y = i & 2 ? y1 : y0;
        p.v[i].z = 300;
    }
    return p;
}

/* row y of the feature picture (320 wide) as brightness: the number of changes from pixel to pixel, the largest */
static void row_stats(int y, int x0, int x1, int *changes, int *max_step) {
    int x, last = -1;

    *changes = 0;
    *max_step = 0;
    for (x = x0; x < x1; x++) {
        const unsigned char *c = feat_at(320, x, y);
        int l = c[0] + c[1] + c[2];

        if (last >= 0 && l != last) {
            int d = l > last ? l - last : last - l;

            (*changes)++;
            *max_step = d > *max_step ? d : *max_step;
        }
        last = l;
    }
}

static void draw_filtered(const RPrim *p, int filter, int aniso, float soft) {
    feat_filter = filter;
    feat_aniso = aniso;
    feat_soft = soft;
    CHECK(draw_modern(p, 1, 320, 1.0f, 0) == 0, "texture filters: drawn and read back");
    feat_filter = RF_NEAREST;
    feat_aniso = 1;
    feat_soft = 0.0f;
}

static void test_texture_filters(void) {
    /* magnified 8x: u 0..30 over 240 pixels, the checks' edges every 64 pixels */
    RPrim mag = facing_quad(-120, -80, 120, 80, 30, 20);
    /* minified 8x: u, v 0..255 over 32 pixels, each pixel's footprint a whole check */
    RPrim mini = facing_quad(-16, -16, 16, 16, 255, 255);
    static unsigned char bilinear_row[320 * 4];
    int nc, ns, bc, bs, sc, ss, cc, cs, sc0, ss0;
    int pass, x, y;
    double var[2];

    {
        VramRect r;

        r.x = 0;
        r.y = 0;
        r.w = 1024;
        r.h = 512;

        be->upload_vram(vram_store, &r, 1);
    }
    draw_filtered(&mag, RF_NEAREST, 1, 0.0f);
    row_stats(120, 50, 270, &nc, &ns);
    draw_filtered(&mag, RF_BILINEAR, 1, 0.0f);
    row_stats(120, 50, 270, &bc, &bs);
    memcpy(bilinear_row, feat_at(320, 0, 120), sizeof bilinear_row);
    draw_filtered(&mag, RF_SHARP, 1, 0.0f);
    row_stats(120, 50, 270, &sc, &ss);
    draw_filtered(&mag, RF_BICUBIC, 1, 0.0f);
    row_stats(120, 50, 270, &cc, &cs);
    draw_filtered(&mag, RF_SHARP, 1, 1.0f);
    row_stats(120, 50, 270, &sc0, &ss0);
    printf("texture filters (8x): changes / largest step: nearest %d/%d, bilinear %d/%d, sharp %d/%d, bicubic %d/%d, "
           "sharp soft 1 %d/%d\n", nc, ns, bc, bs, sc, ss, cc, cs, sc0, ss0);
    CHECK(nc > 0 && nc <= 8, "texture filters: nearest has hard edges (%d changes)", nc);
    CHECK(bc >= nc * 4, "texture filters: bilinear ramps across the texels (%d changes)", bc);
    CHECK(sc <= nc * 3 && sc < bc / 2, "texture filters: sharp blends only across a pixel at the edges (%d, bilinear %d)", sc, bc);
    CHECK(cs > bs, "texture filters: bicubic is steeper than bilinear (step %d, bilinear %d)", cs, bs);
    CHECK(memcmp(bilinear_row, feat_at(320, 0, 120), sizeof bilinear_row) == 0,
        "texture filters: sharp with the softest blend is bilinear");
    /* minified: the pixels pick single checks without texture AA (aliasing); with it they average theirs */
    for (pass = 0; pass < 2; pass++) {
        double sum = 0, sum2 = 0;
        int n = 0;

        draw_filtered(&mini, RF_BILINEAR, pass ? 16 : 1, 0.0f);
        for (y = 112; y < 128; y++) {
            for (x = 152; x < 168; x++) {
                const unsigned char *c = feat_at(320, x, y);
                double l = c[0] + c[1] + c[2];

                sum += l;
                sum2 += l * l;
                n++;
            }
        }
        var[pass] = sum2 / n - (sum / n) * (sum / n);
    }
    printf("texture filters (1/8x): brightness variance %.0f without texture AA, %.0f with 16\n", var[0], var[1]);
    CHECK(var[1] < var[0] * 0.5, "texture filters: texture AA averages a minified texture (%.0f, off %.0f)", var[1], var[0]);
}

/* decal-zfight and door-zfight (docs/M2_MODELS.md section 4): a wall (a world block) and an area object in front of
 * the camera, drawn through the world and model emitters in modern. The object is a flat quad ("decal", like area
 * 4's painted writing) or a box's front, `behind` units behind the wall's plane: the GTE pose's wobble puts a decal
 * a unit or so behind the wall it lies on, and a closed door a unit behind its doorway's faces. A flat part is
 * pulled toward the eye and drawn; a solid part's face lying in the wall (within 3 units) is pulled and drawn too,
 * the rest of a solid part keeps its depth; a part well behind the wall stays hidden. decal-embed: `ot_base` is the
 * object's OT depth bias (area 27's writing has -5, 160 units of camera z, and lies 120 units inside the wall it
 * shows on): a flat part embedded behind the wall by less than its bias is drawn over the wall, as retail's OT draws
 * it. Returns the pixels the object changed in the picture (0: hidden). */
static unsigned char decal_base[320 * 240 * 4];

static void decal_quad_ft4(RWorldFT4 *f, int tpage, int clut, int code) {
    memset(f, 0, sizeof *f);
    f->uv0_clut = (r_u32)clut << 16 | 0;            /* u0, v0 = 0, 0 */
    f->uv1_tpage = (r_u32)tpage << 16 | 63;         /* u1, v1 = 63, 0 */
    f->uv2 = (r_u16)(63 << 8);                      /* u2, v2 = 0, 63 */
    f->uv3 = (r_u16)(63 << 8 | 63);
    f->code = (r_u8)code;
    f->i0 = 0;
    f->i1 = 8;
    f->i2 = 16;
    f->i3 = 24;
}

static int decal_scene(int object, int flat, int behind, int ot_base) {
    static RDrawList list;
    static RDrawOut out;
    static const float black[3] = { 0, 0, 0 };
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    RUniforms u;
    RWorldView *w;
    RWorldBlock *b;
    RWorldMesh *me;
    RWorldVec *v;
    RModelPart *m;
    size_t wsize;
    int i, k, rw, rh, changed = 0;

    port_hook_frame_begin();
    /* the world: the eye at the origin looking down +z, one block whose mesh is a wall at z 3000 facing the eye */
    wsize = sizeof *w + sizeof *b + sizeof *me + 4 * sizeof(RWorldVec) + sizeof(RWorldVec) + sizeof(RWorldFT4);
    w = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), (r_u32)wsize);
    memset(w, 0, wsize);
    for (i = 0; i < 3; i++) {
        w->view_m[i][i] = 4096;
        w->bk[i] = 4096; /* (light: 128 * 1.0, neutral) */
        w->rgb[i] = 128;
        for (k = 0; k < 4; k++) {
            w->quarter[k][i][i] = 4096; /* (the block has turn 0: only quarter[0] is used) */
        }
    }
    w->h = 300;
    w->ofx = 160 << 16;
    w->ofy = 120 << 16;
    w->depth_cue_near = 1;
    w->depth_cue_far = 1 << 20;
    w->n_blocks = 1;
    w->n_meshes = 1;
    w->blocks = sizeof *w;
    w->pvs = w->meshes = (r_u32)(sizeof *w + sizeof *b);
    w->size = (r_u32)wsize;
    b = (RWorldBlock *)(void *)((unsigned char *)w + w->blocks);
    b->id = 1;
    me = (RWorldMesh *)(void *)((unsigned char *)w + w->meshes);
    me->n_vertices = 4;
    me->n_normals = 1;
    me->n_ft4 = 1;
    me->vertices = (r_u32)(w->meshes + sizeof *me);
    me->normals = me->vertices + 4 * sizeof(RWorldVec);
    me->faces = me->normals + sizeof(RWorldVec);
    v = (RWorldVec *)(void *)((unsigned char *)w + me->vertices);
    for (k = 0; k < 4; k++) {
        /* (corners 0 1 / 2 3, the PS1's quad order, x growing with corner 0 to 1: this winding faces the eye) */
        v[k].x = (short)(k & 1 ? 800 : -800);
        v[k].y = (short)(k & 2 ? 600 : -600);
        v[k].z = 3000;
    }
    v[4].z = -4096; /* the normal */
    decal_quad_ft4((RWorldFT4 *)(void *)((unsigned char *)w + me->faces), TP15, 0, 0);
    if (object) {
        /* the object: a quad 800 x 400 (flat) or the same quad with its back corners 200 deeper (a box's side,
         * not flat), its front `behind` units behind the wall, a semi-transparent 4-bit texture like the writing */
        size_t msize = sizeof *m + 8 * sizeof(RWorldVec) + 8 * sizeof(RModelVertex) + sizeof(RWorldVec) + sizeof(RWorldFT4);

        m = render_rec_alloc(R_EMIT_MODEL, R_ID(R_KIND_OBJECT, 5, 477, 0), (r_u32)msize);
        memset(m, 0, msize);
        m->drawer = R_MODEL_NCCS;
        m->layer = R_LAYER_SCENE;
        m->path = R_PATH_MODEL;
        m->model = 477;
        m->rgb[0] = m->rgb[1] = m->rgb[2] = 128;
        m->h = 300;
        m->ofx = 160 << 16;
        m->ofy = 120 << 16;
        m->far_z = 0x7fff;
        m->ot_base = ot_base;
        for (i = 0; i < 3; i++) {
            m->rt[i][i] = 4096;
            m->bk[i] = 4096;
        }
        m->tr[2] = 3000 + behind;
        m->n_vertices = flat ? 4 : 8;
        m->n_normals = 1;
        m->n_ft4 = 1;
        m->vertices = sizeof *m;
        m->screen = m->vertices + 8 * sizeof(RWorldVec);
        m->normals = m->screen + 8 * sizeof(RModelVertex);
        m->faces = m->normals + sizeof(RWorldVec);
        m->size = (r_u32)msize;
        v = (RWorldVec *)(void *)((unsigned char *)m + m->vertices);
        for (k = 0; k < 8; k++) {
            v[k].x = (short)(k & 1 ? 400 : -400);
            v[k].y = (short)(k & 2 ? 200 : -200);
            v[k].z = (short)(k < 4 ? 0 : 200);
        }
        v = (RWorldVec *)(void *)((unsigned char *)m + m->normals);
        v->z = -4096;
        decal_quad_ft4((RWorldFT4 *)(void *)((unsigned char *)m + m->faces), TP4, CLUT4, 2);
    }
    port_hook_frame_draw();
    memset(&s, 0, sizeof s);
    s.mode = RENDER_NATIVE;
    s.draw_only = R_PATH_ALL;
    s.filter_3d = RF_NEAREST;
    s.filter_2d = RF_NEAREST;
    s.draw_distance = 1.0f;
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = render_latest();
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    list.path_mask = R_PATH_ALL;
    render_build(&ctx, &list, &out);
    if (be->begin(1, 320, 240, black) != 0) {
        return -1;
    }
    memset(&u, 0, sizeof u);
    u.screen_w = 320;
    u.screen_h = 240;
    u.proj.h = 300;
    u.proj.ofs_x = 160;
    u.proj.ofs_y = 120;
    u.filter = RF_NEAREST;
    u.aniso = 1;
    u.near_z = 16;
    u.far_z = 1048576;
    u.wide = 1.0f;
    render_draw_out_ms(be, &out, &u, 4, black, NULL, NULL, NULL);
    if (be->read_rgba(1, feat_px, sizeof feat_px, &rw, &rh) != 0 || rw != 320 || rh != 240) {
        return -1;
    }
    if (!object) {
        memcpy(decal_base, feat_px, sizeof decal_base);
        return 0;
    }
    for (i = 0; i < 320 * 240; i++) {
        changed += memcmp(&feat_px[i * 4], &decal_base[i * 4], 3) != 0;
    }
    return changed;
}

static void test_decal_depth(void) {
    int wall, lit, flat_behind, flat_front, box_flush, box_behind, flat_far, embed, embed_deep, embed_nobias, embed_solid, i;
    VramRect r;

    r.x = 0;
    r.y = 0;
    r.w = 1024;
    r.h = 512;
    be->upload_vram(vram_store, &r, 1);
    CHECK(decal_scene(0, 0, 0, 0) == 0, "decal: the wall alone drawn and read back");
    for (wall = 0, i = 0; i < 320 * 240; i++) {
        wall += decal_base[i * 4] + decal_base[i * 4 + 1] + decal_base[i * 4 + 2] > 0;
    }
    flat_front = decal_scene(1, 1, -2, 0); /* (in front of the wall: drawn with or without the pull) */
    flat_behind = decal_scene(1, 1, 1, 0); /* a decal a unit behind its wall, as the GTE's pose puts area 4's writing */
    box_flush = decal_scene(1, 0, 1, 0);   /* a solid object's face a unit behind: in the wall, as a door in its doorway */
    box_behind = decal_scene(1, 0, 8, 0);  /* a solid object 8 units behind: hidden, as a solid in a wall is */
    flat_far = decal_scene(1, 1, 60, 0);   /* a flat object 60 units behind the wall: still hidden (no show-through) */
    lit = flat_front;
    printf("decal: wall %d pixels; the object changes %d in front, %d a unit behind (flat), %d a unit behind (solid), "
           "%d 8 behind (solid), %d 60 behind (flat)\n", wall, flat_front, flat_behind, box_flush, box_behind, flat_far);
    CHECK(wall > 100 * 100, "decal: the wall is drawn (%d pixels)", wall);
    CHECK(lit > 1000, "decal: an object in front of the wall is drawn (%d pixels)", lit);
    CHECK(flat_behind >= lit * 9 / 10, "decal: a flat part a unit behind its wall is drawn over it (%d of %d pixels)",
        flat_behind, lit);
    CHECK(box_flush >= lit * 9 / 10, "decal: a solid part's face a unit behind its wall is drawn over it (%d of %d pixels)",
        box_flush, lit);
    CHECK(box_behind == 0, "decal: a solid part behind the wall stays hidden (%d pixels)", box_behind);
    CHECK(flat_far == 0, "decal: a flat part well behind the wall stays hidden (%d pixels)", flat_far);

    /* decal-embed: the game's OT bias of -5 slots (160 units of camera z), as area 27's writing 120 units inside its
     * wall; the object is 4% smaller on the screen there (3,120 against 2,998) */
    embed = decal_scene(1, 1, 120, -5);
    embed_deep = decal_scene(1, 1, 200, -5); /* deeper than the bias: hidden, as retail's OT would put it */
    embed_nobias = decal_scene(1, 1, 120, 0); /* no bias: the game does not lift it, hidden */
    embed_solid = decal_scene(1, 0, 120, -5); /* a solid part with the bias: only decals move, hidden */
    printf("decal-embed: 120 behind with bias -5: %d (flat), %d (solid); 200 behind %d; 120 behind without bias %d\n", embed,
        embed_solid, embed_deep, embed_nobias);
    CHECK(embed >= lit * 8 / 10, "decal-embed: a decal 120 units inside its wall with OT bias -5 is drawn over it (%d of %d pixels)",
        embed, lit);
    CHECK(embed_deep == 0, "decal-embed: a decal deeper than its OT bias stays hidden (%d pixels)", embed_deep);
    CHECK(embed_nobias == 0, "decal-embed: a decal inside its wall with no OT bias stays hidden (%d pixels)", embed_nobias);
    CHECK(embed_solid == 0, "decal-embed: a solid part with an OT bias stays hidden (%d pixels)", embed_solid);
}

/* a seamless door (docs/SEAMLESS.md): a doorway 600 wide in the plane z = 1000, from 400 over its floor (y 200) to 64
 * under it; this side a red wall at z 2000, the other a wall at z 4000 textured from the kept scene's VRAM alone (green,
 * what the picture's own VRAM is not), and a blue leaf half come in over both */
static RPrim seam_wall(float z, int r, int g, int b) {
    RPrim p = quad_prim(-4000, -4000, 4000, 4000, r, g, b);
    int i;

    p.space = R_SPACE_VIEW;
    p.layer = R_LAYER_SCENE;
    for (i = 0; i < 4; i++) {
        p.v[i].z = z;
    }
    return p;
}

static void seam_build(const RPrim *p, int n, const RenderSettings *s, RDrawOut *out) {
    static RDrawList list;
    RDrawCtx ctx = { 0 };
    int i;

    port_hook_frame_begin();
    for (i = 0; i < n; i++) {
        render_rec_prim(R_ID(R_KIND_TEST, i + 1, 0, 0), &p[i]);
    }
    port_hook_frame_draw();
    ctx.cur = render_latest();
    ctx.t = 1.0f;
    ctx.settings = s;
    ctx.wide = 1.0f;
    list.path_mask = R_PATH_ALL;
    render_build(&ctx, &list, out);
}

static void test_seam(void) {
    static RDrawOut near_out, far_out;
    static unsigned short words[VRAM_STORE_W * VRAM_STORE_H];
    static const float black[3] = { 0, 0, 0 };
    static const struct {
        int x, y, rgb[3];
        const char *what;
    } at[] = {
        { 160, 120, { 0, 255, 0 }, "the other side through the doorway" },
        { 74, 64, { 0, 255, 0 }, "its corner" },
        { 246, 194, { 0, 255, 0 }, "the opposite corner" },
        { 64, 120, { 255, 0, 0 }, "this side beside it" },
        { 256, 120, { 255, 0, 0 }, "this side on the other hand" },
        { 160, 54, { 255, 0, 0 }, "this side over it" },
        { 160, 206, { 255, 0, 0 }, "this side under it" },
        { 115, 120, { 0, 127, 128 }, "the leaf half there over the other side" },
    };
    RPrim p[2], far_wall; /* (far: a macro on Windows) */
    RenderSettings s;
    RUniforms u, bu;
    int i, k, rw, rh, samples;

    CHECK(be->scene_vram != NULL, "seam: the backend draws doorways");
    if (be->scene_vram == NULL) {
        return;
    }
    for (i = 0; i < VRAM_STORE_W * VRAM_STORE_H; i++) {
        words[i] = 0x03e0;
    }
    be->scene_vram(words);
    memset(&s, 0, sizeof s);
    s.draw_only = R_PATH_ALL;
    far_wall = textured(seam_wall(4000.0f, 128, 128, 128), 2 << 7, 0, 0, 0, 255, 255);
    p[0] = seam_wall(2000.0f, 255, 0, 0);
    p[1] = seam_wall(500.0f, 0, 0, 255);
    p[1].flags |= R_PRIM_WHOLE;
    p[1].pad = 128;
    for (i = 0; i < 4; i++) {
        p[1].v[i].x = i & 1 ? -60.0f : -90.0f;
        p[1].v[i].y = i & 2 ? 50.0f : -50.0f;
    }
    memset(&u, 0, sizeof u);
    u.screen_w = 320;
    u.screen_h = 240;
    u.proj.h = 300;
    u.proj.ofs_x = 160;
    u.proj.ofs_y = 120;
    u.aniso = 1;
    u.near_z = 16;
    u.far_z = 1048576;
    u.wide = 1.0f;
    u.seam.cut = R_SEAM_NEAR;
    u.seam.out[2] = 1.0f;
    u.seam.out[3] = 1000.0f;
    u.seam.across[0] = 1.0f;
    u.seam.up[1] = 1.0f;
    u.seam.up[3] = 200.0f;
    u.seam.half = 300.0f;
    u.seam.top = 400.0f;
    bu = u;
    bu.seam.cut = R_SEAM_FAR;
    bu.seam.scene = 1;
    bu.seam.out[2] = -1.0f; /* (out of the other room, towards the eye) */
    bu.seam.out[3] = -1000.0f;
    seam_build(&far_wall, 1, &s, &far_out);
    seam_build(p, 2, &s, &near_out);
    for (samples = 0; samples <= 4; samples += 4) {
        CHECK(be->begin(feat_slot, 320, 240, black) == 0, "seam: begun");
        render_draw_out_ms(be, &near_out, &u, samples, black, &far_out, NULL, &bu);
        CHECK(be->read_rgba(feat_slot, feat_px, sizeof feat_px, &rw, &rh) == 0 && rw == 320 && rh == 240, "seam: read back");
        for (i = 0; i < (int)(sizeof at / sizeof at[0]); i++) {
            const unsigned char *c = feat_at(320, at[i].x, at[i].y);
            int off = 0;

            for (k = 0; k < 3; k++) {
                off |= c[k] < at[i].rgb[k] - 4 || c[k] > at[i].rgb[k] + 4;
            }
            CHECK(!off, "seam (%d samples): %s (%d,%d,%d)", samples, at[i].what, c[0], c[1], c[2]);
        }
    }
}

/* ground-embed (docs/M2_MODELS.md section 4, cune-underfloor): a floor 600 units under the eye from z 1000 to
 * `floor_far`, and a part of `kind` (a ground item, area object or creature) whose top face (800 x 800, its other
 * corners 40 deeper: a solid part) lies `sunk` units under the floor, centred at z 2000; `ot_base` its OT bias.
 * Retail draws the floor first when the floor's key (its farthest corner) is above the part's (its mean depth):
 * then the part shows whole, as the Cune area 12's creature dropped 56 to 74 units under its floor face does.
 * Returns the pixels the part changed in the picture (0: hidden); -2 when the floor itself was not drawn.
 * `post`: the part also holds a second piece, a post 600 units tall standing beside it with its foot in the floor
 * (floor-plates: area 5's plates and the vase beside them are one area object part). */
static unsigned char ground_base[320 * 240 * 4];
static int ground_part_z = 2000; /* (cune-under-ground) the part's centre, camera z */

static int ground_scene_post(int kind, int sunk, int floor_far, int ot_base, int post) {
    static RDrawList list;
    static RDrawOut out;
    static const float black[3] = { 0, 0, 0 };
    RenderSettings s;
    RDrawCtx ctx = { 0 };
    RUniforms u;
    RWorldView *w;
    RWorldBlock *b;
    RWorldMesh *me;
    RWorldVec *v;
    RModelPart *m;
    size_t wsize;
    int i, k, rw, rh, changed = 0, floor = 0, nv = post ? 12 : 8;

    port_hook_frame_begin();
    wsize = sizeof *w + sizeof *b + sizeof *me + 4 * sizeof(RWorldVec) + sizeof(RWorldVec) + sizeof(RWorldFT4);
    w = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), (r_u32)wsize);
    memset(w, 0, wsize);
    for (i = 0; i < 3; i++) {
        w->view_m[i][i] = 4096;
        w->bk[i] = 4096;
        w->rgb[i] = 128;
        for (k = 0; k < 4; k++) {
            w->quarter[k][i][i] = 4096;
        }
    }
    w->h = 300;
    w->ofx = 160 << 16;
    w->ofy = 120 << 16;
    w->depth_cue_near = 1;
    w->depth_cue_far = 1 << 20;
    w->n_blocks = 1;
    w->n_meshes = 1;
    w->blocks = sizeof *w;
    w->pvs = w->meshes = (r_u32)(sizeof *w + sizeof *b);
    w->size = (r_u32)wsize;
    b = (RWorldBlock *)(void *)((unsigned char *)w + w->blocks);
    b->id = 1;
    me = (RWorldMesh *)(void *)((unsigned char *)w + w->meshes);
    me->n_vertices = 4;
    me->n_normals = 1;
    me->n_ft4 = 1;
    me->vertices = (r_u32)(w->meshes + sizeof *me);
    me->normals = me->vertices + 4 * sizeof(RWorldVec);
    me->faces = me->normals + sizeof(RWorldVec);
    v = (RWorldVec *)(void *)((unsigned char *)w + me->vertices);
    for (k = 0; k < 4; k++) {
        /* (corners 0 1 far, 2 3 near: the wall's screen order laid down, so it faces the eye above it; y grows down) */
        v[k].x = (short)(k & 1 ? 800 : -800);
        v[k].y = 600;
        v[k].z = (short)(k & 2 ? 1000 : floor_far);
    }
    v[4].y = -4096; /* the normal: up */
    decal_quad_ft4((RWorldFT4 *)(void *)((unsigned char *)w + me->faces), TP15, 0, 0);
    if (kind != R_KIND_NONE) {
        size_t msize = sizeof *m + (size_t)nv * (sizeof(RWorldVec) + sizeof(RModelVertex)) + sizeof(RWorldVec) +
                       (size_t)(1 + post) * sizeof(RWorldFT4);

        m = render_rec_alloc(R_EMIT_MODEL, R_ID(kind, 3, 663, 0), (r_u32)msize);
        memset(m, 0, msize);
        m->drawer = R_MODEL_NCCS;
        m->layer = R_LAYER_SCENE;
        m->path = R_PATH_MODEL;
        m->model = 663;
        m->rgb[0] = m->rgb[1] = m->rgb[2] = 128;
        m->h = 300;
        m->ofx = 160 << 16;
        m->ofy = 120 << 16;
        m->far_z = 0x7fff;
        m->ot_base = ot_base;
        for (i = 0; i < 3; i++) {
            m->rt[i][i] = 4096;
            m->bk[i] = 4096;
        }
        m->tr[1] = 600 + sunk;
        m->tr[2] = ground_part_z;
        m->n_vertices = nv;
        m->n_normals = 1;
        m->n_ft4 = 1 + post;
        m->vertices = sizeof *m;
        m->screen = m->vertices + (r_u32)nv * sizeof(RWorldVec);
        m->normals = m->screen + (r_u32)nv * sizeof(RModelVertex);
        m->faces = m->normals + sizeof(RWorldVec);
        m->size = (r_u32)msize;
        v = (RWorldVec *)(void *)((unsigned char *)m + m->vertices);
        for (k = 0; k < 8; k++) {
            v[k].x = (short)(k & 1 ? 400 : -400);
            v[k].y = (short)(k < 4 ? 0 : 40);
            v[k].z = (short)(k & 2 ? -400 : 400);
        }
        /* the post: a second piece of the part, 600 units tall beside the first with its foot in the floor; its
         * face turned away from the eye (not drawn: only the first piece's pixels are counted) */
        for (k = 0; post && k < 4; k++) {
            v[8 + k].x = (short)(k & 1 ? 600 : 700);
            v[8 + k].y = (short)(k & 2 ? 0 : -600);
            v[8 + k].z = 0;
        }
        v = (RWorldVec *)(void *)((unsigned char *)m + m->normals);
        v->y = -4096;
        decal_quad_ft4((RWorldFT4 *)(void *)((unsigned char *)m + m->faces), TP4, CLUT4, 0);
        if (post) {
            RWorldFT4 *f = (RWorldFT4 *)(void *)((unsigned char *)m + m->faces) + 1;

            decal_quad_ft4(f, TP4, CLUT4, 0);
            f->i0 = 64;
            f->i1 = 72;
            f->i2 = 80;
            f->i3 = 88;
        }
    }
    port_hook_frame_draw();
    memset(&s, 0, sizeof s);
    s.mode = RENDER_NATIVE;
    s.draw_only = R_PATH_ALL;
    s.filter_3d = RF_NEAREST;
    s.filter_2d = RF_NEAREST;
    s.draw_distance = 1.0f;
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = render_latest();
    ctx.t = 1.0f;
    ctx.settings = &s;
    ctx.wide = 1.0f;
    list.path_mask = R_PATH_ALL;
    render_build(&ctx, &list, &out);
    if (be->begin(1, 320, 240, black) != 0) {
        return -1;
    }
    memset(&u, 0, sizeof u);
    u.screen_w = 320;
    u.screen_h = 240;
    u.proj.h = 300;
    u.proj.ofs_x = 160;
    u.proj.ofs_y = 120;
    u.filter = RF_NEAREST;
    u.aniso = 1;
    u.near_z = 16;
    u.far_z = 1048576;
    u.wide = 1.0f;
    render_draw_out_ms(be, &out, &u, 4, black, NULL, NULL, NULL);
    if (be->read_rgba(1, feat_px, sizeof feat_px, &rw, &rh) != 0 || rw != 320 || rh != 240) {
        return -1;
    }
    if (kind == R_KIND_NONE) {
        memcpy(ground_base, feat_px, sizeof ground_base);
        for (i = 0; i < 320 * 240; i++) {
            floor += feat_px[i * 4] + feat_px[i * 4 + 1] + feat_px[i * 4 + 2] > 0;
        }
        return floor > 0 ? 0 : -2;
    }
    for (i = 0; i < 320 * 240; i++) {
        changed += memcmp(&feat_px[i * 4], &ground_base[i * 4], 3) != 0;
    }
    return changed;
}

static int ground_scene(int kind, int sunk, int floor_far, int ot_base) {
    return ground_scene_post(kind, sunk, floor_far, ot_base, 0);
}

static void test_ground_embed(void) {
    int above, item, object, deep, floor_last, creature, wall_floor, post_above, post_item, post_deep;
    int item_300, object_300, free_300, item_floor_last, ledge_item, ledge_creature;

    CHECK(ground_scene(R_KIND_NONE, 0, 5000, 0) == 0, "ground-embed: the floor alone drawn and read back");
    above = ground_scene(R_KIND_ITEM, -2, 5000, 0);       /* (lying on the floor: drawn with or without the fix) */
    item = ground_scene(R_KIND_ITEM, 60, 5000, 0);        /* a ground item 60 under its floor face: the Cune */
    object = ground_scene(R_KIND_OBJECT, 120, 5000, 0);   /* an area object 120 under: area 12's bones */
    creature = ground_scene(R_KIND_CREATURE, 60, 5000, 0); /* creatures are not ground items: their depth stands */
    /* cune-under-ground: a ground item under a floor face that lies over it (straight up from it) is drawn up to
     * 512 units under, the item's own collision body: area 32's Cune, 230 to 300 under its floor face, where
     * retail's OT draws the floor last. Farther off (centred at z 3500) to keep the deeper parts on the screen; `free`:
     * the item 300 under with no floor (the pixels it can show) */
    ground_part_z = 3500;
    ground_scene(R_KIND_NONE, 0, 1000, 0);
    free_300 = ground_scene(R_KIND_ITEM, 300, 1000, 0);
    CHECK(ground_scene(R_KIND_NONE, 0, 5000, 0) == 0, "ground-embed: the floor alone drawn and read back (far part)");
    item_300 = ground_scene(R_KIND_ITEM, 300, 5000, 0);
    object_300 = ground_scene(R_KIND_OBJECT, 300, 5000, 0); /* area objects keep the 256 limit */
    deep = ground_scene(R_KIND_ITEM, 700, 5000, 0);       /* 700 under: an item on the floor of a room below */
    ground_part_z = 2000;
    CHECK(ground_scene(R_KIND_NONE, 0, 5000, 0) == 0, "ground-embed: the floor alone drawn and read back");
    /* the floor ends at z 2600 (key 81) and the item has OT bias +20 (key 82): retail draws the floor over it */
    CHECK(ground_scene(R_KIND_NONE, 0, 2600, 0) == 0, "ground-embed: the short floor alone drawn and read back");
    floor_last = ground_scene(R_KIND_OBJECT, 60, 2600, 20);   /* (an area object: the OT rule) */
    item_floor_last = ground_scene(R_KIND_ITEM, 60, 2600, 20); /* a ground item: the floor lies over it, drawn */
    /* a ledge: the item lies 120 under the floor's plane but beyond its far edge (centred at z 3200; the floor ends at
     * 2600), on a lower floor, seen past the edge: the floor hides its near half as it would hide anything there
     * (no floor face lies over the item): the same pixels as a creature there, which no rule moves */
    ground_part_z = 3200;
    ledge_item = ground_scene(R_KIND_ITEM, 120, 2600, 0);
    ledge_creature = ground_scene(R_KIND_CREATURE, 120, 2600, 0);
    ground_part_z = 2000;
    wall_floor = ground_scene(R_KIND_ITEM, 60, 2600, 0);  /* the same short floor, no bias (key 62): drawn */
    /* floor-plates: the part also holds a post 600 tall standing beside it, its foot in the floor; each piece is
     * judged on its own (the post alone failed "lies on the floor" for the whole part: the sunk piece stayed hidden) */
    CHECK(ground_scene(R_KIND_NONE, 0, 5000, 0) == 0, "ground-embed: the floor alone drawn and read back again");
    post_above = ground_scene_post(R_KIND_OBJECT, -2, 5000, 0, 1);
    post_item = ground_scene_post(R_KIND_OBJECT, 60, 5000, 0, 1);
    post_deep = ground_scene_post(R_KIND_OBJECT, 300, 5000, 0, 1);
    printf("ground-embed: the part changes %d on the floor, %d 60 under (item), %d 120 under (object), %d 300 under, "
           "%d 60 under (creature), %d under a floor retail draws last, %d under the short floor\n",
        above, item, object, deep, creature, floor_last, wall_floor);
    CHECK(above > 1000, "ground-embed: a part on the floor is drawn (%d pixels)", above);
    CHECK(item >= above * 8 / 10, "ground-embed: a ground item 60 units under its floor is drawn over it (%d of %d pixels)",
        item, above);
    CHECK(object >= above * 7 / 10, "ground-embed: an area object 120 units under its floor is drawn over it (%d of %d)",
        object, above);
    printf("ground-embed: %d 300 under (item; %d with no floor), %d 300 under (object), %d 700 under (item), %d item under a floor retail "
           "draws last, past a ledge %d (item) %d (creature)\n", item_300, free_300, object_300, deep, item_floor_last,
        ledge_item, ledge_creature);
    CHECK(free_300 > 1000 && item_300 >= free_300 * 9 / 10,
        "cune-under-ground: a ground item 300 units under the floor over it is drawn (%d of %d)", item_300, free_300);
    CHECK(object_300 == 0, "ground-embed: an area object 300 units under the floor stays hidden (%d pixels)", object_300);
    CHECK(deep == 0, "ground-embed: a ground item 700 units under the floor stays hidden (%d pixels)", deep);
    CHECK(item_floor_last >= above * 8 / 10,
        "cune-under-ground: a ground item under the floor over it is drawn though retail's OT draws the floor last (%d of %d)",
        item_floor_last, above);
    CHECK(ledge_creature > 0 && ledge_item == ledge_creature,
        "cune-under-ground: an item past a ledge's edge is hidden by the ledge as a creature is (%d, %d pixels)", ledge_item,
        ledge_creature);
    CHECK(creature == 0, "ground-embed: a creature under the floor stays hidden (%d pixels)", creature);
    CHECK(floor_last == 0, "ground-embed: an area object retail's OT draws the floor over stays hidden (%d pixels)",
        floor_last);
    CHECK(wall_floor >= above * 8 / 10, "ground-embed: under the short floor with a lower key it is drawn (%d of %d)",
        wall_floor, above);
    printf("ground-embed: with a post beside it the part changes %d on the floor, %d 60 under, %d 300 under\n", post_above,
        post_item, post_deep);
    CHECK(post_above >= above * 9 / 10, "ground-embed: with a post the part on the floor is drawn (%d of %d)", post_above, above);
    CHECK(post_item >= above * 8 / 10, "ground-embed: a piece 60 under its floor beside a tall piece is drawn over it (%d of %d)",
        post_item, above);
    CHECK(post_deep == 0, "ground-embed: with a post a piece 300 under the floor stays hidden (%d pixels)", post_deep);
}


/* ---- lighting: the look pass (docs/M2_LIGHTING.md) ------------------------------------------------------------ */

/* an untextured camera-space rectangle at depth z, facing the eye */
static RPrim view_rect(float x0, float y0, float x1, float y1, float z, int grey) {
    RPrim p = quad_prim(0, 0, 1, 1, grey, grey, grey);
    int i;

    p.space = R_SPACE_VIEW;
    p.layer = R_LAYER_SCENE;
    for (i = 0; i < 4; i++) {
        p.v[i].x = i & 1 ? x1 : x0;
        p.v[i].y = i & 2 ? y1 : y0;
        p.v[i].z = z;
    }
    return p;
}

/* the mean brightness (r + g + b) of the feature picture (320 wide) over x0..x1-1, y0..y1-1 */
static double mean_at(int x0, int y0, int x1, int y1) {
    double sum = 0.0;
    int x, y;

    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            const unsigned char *c = feat_at(320, x, y);

            sum += c[0] + c[1] + c[2];
        }
    }
    return sum / (double)((x1 - x0) * (y1 - y0));
}

static unsigned char look_base[320 * 240 * 4];

/* the largest difference of a channel from look_base, and the pixels that differ at all */
static int look_diff(int *changed) {
    int i, worst = 0;

    *changed = 0;
    for (i = 0; i < 320 * 240 * 4; i++) {
        int d = feat_px[i] > look_base[i] ? feat_px[i] - look_base[i] : look_base[i] - feat_px[i];

        worst = d > worst ? d : worst;
        *changed += d > 0;
    }
    return worst;
}

static void test_look(void) {
    /* a far wall (z 2000) with a panel 400 units in front of it (inside the occlusion's 1000-unit radius) over its
     * middle, on screen x 122..198, y 92..148: occlusion darkens the wall around the panel */
    RPrim p[2];
    int samples, worst, changed;
    double ring, corner, ring_off;

    p[0] = view_rect(-2400, -1800, 2400, 1800, 2000, 128);
    p[1] = view_rect(-200, -150, 200, 150, 1600, 128);
    for (samples = 0; samples <= 4; samples += 4) {
        memset(&feat_look, 0, sizeof feat_look);
        CHECK(draw_modern(p, 2, 320, 1.0f, samples) == 0, "look: the plain picture drawn (msaa %d)", samples);
        memcpy(look_base, feat_px, sizeof look_base);
        /* the look pass with nothing on: the 10-bit target changes nothing */
        feat_look.on = 1;
        CHECK(draw_modern(p, 2, 320, 1.0f, samples) == 0, "look: drawn (msaa %d)", samples);
        worst = look_diff(&changed);
        CHECK(worst <= 1, "look, nothing on (msaa %d): the picture as without it (off by up to %d)", samples, worst);
        /* the dither: one 8-bit step at most, somewhere */
        feat_look.dither = 1;
        CHECK(draw_modern(p, 2, 320, 1.0f, samples) == 0, "look: dither drawn");
        worst = look_diff(&changed);
        CHECK(worst <= 2 && changed > 1000, "look, dither (msaa %d): within a step (%d), here and there (%d)", samples,
            worst, changed);
        feat_look.dither = 0;
        /* ambient occlusion: the wall darker close around the panel than in the corner */
        feat_look.ssao = 1.0f;
        capture_loose = samples > 1; /* (the occlusion reads one sample of the depth: see compare_captures) */
        CHECK(draw_modern(p, 2, 320, 1.0f, samples) == 0, "look: occlusion drawn");
        capture_loose = 0;
        ring = mean_at(108, 96, 120, 144);
        corner = mean_at(10, 10, 40, 40);
        printf("look (msaa %d): occlusion: the wall %.0f beside the panel, %.0f in the corner\n", samples, ring, corner);
        CHECK(ring < corner * 0.9, "look, occlusion (msaa %d): the wall beside the panel darkened (%.0f of %.0f)",
            samples, ring, corner);
        CHECK(fabs(mean_at(150, 110, 170, 130) - mean_at(10, 10, 40, 40)) < corner * 0.15,
            "look, occlusion (msaa %d): the panel's middle stays about as bright", samples);
        /* the panel a ground item instead (R_PRIM_NO_AO; also the item a pick-up holds): it casts no occlusion,
         * the wall beside it as bright as with the occlusion off (the helmet's dark halo on the floor) */
        p[1].flags |= R_PRIM_NO_AO;
        feat_look.ssao = 0.0f;
        CHECK(draw_modern(p, 2, 320, 1.0f, samples) == 0, "look: an item, no occlusion, drawn");
        ring_off = mean_at(108, 96, 120, 144);
        feat_look.ssao = 1.0f;
        capture_loose = samples > 1;
        CHECK(draw_modern(p, 2, 320, 1.0f, samples) == 0, "look: an item, occlusion drawn");
        capture_loose = 0;
        ring = mean_at(108, 96, 120, 144);
        printf("look (msaa %d): occlusion, the panel an item: the wall %.0f beside it (%.0f without occlusion)\n",
            samples, ring, ring_off);
        CHECK(fabs(ring - ring_off) <= ring_off * 0.02 + 1.0,
            "look, occlusion (msaa %d): an item casts none: the wall beside it %.0f, without occlusion %.0f", samples,
            ring, ring_off);
        CHECK(fabs(mean_at(150, 110, 170, 130) - mean_at(10, 10, 40, 40)) < corner * 0.15,
            "look, occlusion (msaa %d): the item's middle stays about as bright", samples);
        p[1].flags &= ~R_PRIM_NO_AO;
        feat_look.ssao = 0.0f;
    }
    /* darkness: mid-grey deeper, black kept */
    feat_look.on = 1;
    feat_look.darkness = 1.0f;
    CHECK(draw_modern(p, 2, 320, 1.0f, 0) == 0, "look: darkness drawn");
    CHECK(mean_at(10, 10, 40, 40) < 0.9 * 3 * 128, "look, darkness: the grey wall deeper (%.0f)", mean_at(10, 10, 40, 40));
    feat_look.darkness = 0.0f;
    /* vignette: the corner darker than the middle */
    feat_look.vignette = 1.0f;
    CHECK(draw_modern(p, 2, 320, 1.0f, 0) == 0, "look: vignette drawn");
    CHECK(mean_at(0, 0, 10, 10) < 0.7 * mean_at(150, 110, 170, 130), "look, vignette: the corner darker (%.0f, %.0f)",
        mean_at(0, 0, 10, 10), mean_at(150, 110, 170, 130));
    memset(&feat_look, 0, sizeof feat_look);
}

/* ---- the CRT filter (render_backend.h's RCrt): target 0 presented into a window picture and read back ---------- */

#define CRT_W 1280
#define CRT_H 960 /* (4 window rows a game line: the scanlines fully drawn) */
static unsigned char crt_base[CRT_W * CRT_H * 4], crt_px[CRT_W * CRT_H * 4], crt_flip[CRT_W * CRT_H * 4];
#ifdef ST_HAVE_VULKAN
static void capture_keep(const unsigned char *px, int w, int h);
#else
static void capture_keep(const unsigned char *px, int w, int h) {
    (void)px;
    (void)w;
    (void)h;
}
#endif

#ifdef _WIN32
#define TGLCALL __stdcall
#else
#define TGLCALL
#endif
/* GL: target `slot` presented into a framebuffer of its own (a texture), read back top row first */
static int gl_present_read(int slot, const RCrt *crt, unsigned char *out) {
    typedef void(TGLCALL * GenF)(int, unsigned int *);
    typedef void(TGLCALL * BindF)(unsigned int, unsigned int);
    typedef void(TGLCALL * TexImageF)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *);
    typedef void(TGLCALL * FbTexF)(unsigned int, unsigned int, unsigned int, unsigned int, int);
    typedef void(TGLCALL * ReadF)(int, int, int, int, unsigned int, unsigned int, void *);
    typedef void(TGLCALL * DelF)(int, const unsigned int *);
    typedef void(TGLCALL * PixF)(unsigned int, int);
    GenF gen_fb = (GenF)SDL_GL_GetProcAddress("glGenFramebuffers"), gen_tex = (GenF)SDL_GL_GetProcAddress("glGenTextures");
    BindF bind_fb = (BindF)SDL_GL_GetProcAddress("glBindFramebuffer"), bind_tex = (BindF)SDL_GL_GetProcAddress("glBindTexture");
    TexImageF tex_image = (TexImageF)SDL_GL_GetProcAddress("glTexImage2D");
    FbTexF fb_tex = (FbTexF)SDL_GL_GetProcAddress("glFramebufferTexture2D");
    ReadF read = (ReadF)SDL_GL_GetProcAddress("glReadPixels");
    DelF del_fb = (DelF)SDL_GL_GetProcAddress("glDeleteFramebuffers"), del_tex = (DelF)SDL_GL_GetProcAddress("glDeleteTextures");
    PixF pixel_store = (PixF)SDL_GL_GetProcAddress("glPixelStorei");
    unsigned int fb = 0, tex = 0;
    int y;

    if (!gen_fb || !gen_tex || !bind_fb || !bind_tex || !tex_image || !fb_tex || !read || !del_fb || !del_tex ||
            !pixel_store) {
        return -1;
    }
    gen_tex(1, &tex);
    bind_tex(0x0DE1 /* GL_TEXTURE_2D */, tex);
    tex_image(0x0DE1, 0, 0x8058 /* GL_RGBA8 */, CRT_W, CRT_H, 0, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, NULL);
    gen_fb(1, &fb);
    bind_fb(0x8D40 /* GL_FRAMEBUFFER */, fb);
    fb_tex(0x8D40, 0x8CE0 /* GL_COLOR_ATTACHMENT0 */, 0x0DE1, tex, 0);
    be->present(slot, fb, CRT_W, CRT_H, 0, 0, CRT_W, CRT_H, 0, crt);
    bind_fb(0x8D40, fb);
    pixel_store(0x0D05 /* GL_PACK_ALIGNMENT */, 1);
    read(0, 0, CRT_W, CRT_H, 0x1908, 0x1401, crt_flip); /* (bottom row first) */
    for (y = 0; y < CRT_H; y++) {
        memcpy(out + (size_t)y * CRT_W * 4, crt_flip + (size_t)(CRT_H - 1 - y) * CRT_W * 4, CRT_W * 4);
    }
    bind_fb(0x8D40, 0);
    del_fb(1, &fb);
    del_tex(1, &tex);
    return 0;
}

/* target `slot` presented over the whole window picture (CRT_W x CRT_H) with `crt` (NULL: as before the filter), read
 * back into out (crt_base or crt_px); 0: read */
static int present_slot_read(int slot, const RCrt *crt, unsigned char *out) {
    int r = -1;

    if (strcmp(be->name, "gl") == 0) {
        r = gl_present_read(slot, crt, out);
    }
#ifdef ST_HAVE_VULKAN
    else {
        int w = 0, h = 0;

        if (render_vk_frame_begin(CRT_W, CRT_H, 0) == 0) {
            be->present(slot, 0, CRT_W, CRT_H, 0, 0, CRT_W, CRT_H, 0, crt);
            r = render_vk_read_window(out, CRT_W * CRT_H * 4, &w, &h) == 0 && w == CRT_W && h == CRT_H ? 0 : -1;
        }
        render_vk_frame_end();
    }
#endif
    if (r == 0) {
        capture_keep(out, CRT_W, CRT_H);
    }
    return r;
}

static int present_read(const RCrt *crt, unsigned char *out) {
    return present_slot_read(0, crt, out);
}

/* the mean of r + g + b over a rectangle of crt_px */
static double crt_mean(int x0, int y0, int x1, int y1) {
    double sum = 0.0;
    int x, y;

    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            const unsigned char *c = &crt_px[((size_t)y * CRT_W + (size_t)x) * 4];

            sum += c[0] + c[1] + c[2];
        }
    }
    return sum / (double)((x1 - x0) * (y1 - y0));
}

/* rows of a column of crt_px from y0 that are darker than both their neighbours (the gaps between beams) */
static int crt_dips(int x, int y0, int n) {
    int y, dips = 0;

    for (y = y0 + 1; y < y0 + n - 1; y++) {
        const unsigned char *a = &crt_px[((size_t)(y - 1) * CRT_W + (size_t)x) * 4];
        const unsigned char *b = &crt_px[((size_t)y * CRT_W + (size_t)x) * 4];
        const unsigned char *c = &crt_px[((size_t)(y + 1) * CRT_W + (size_t)x) * 4];

        dips += b[1] < a[1] && b[1] <= c[1];
    }
    return dips;
}

static void test_crt(void) {
    /* the picture: a dark wall with a bright panel over its middle (screen x 122..198, y 92..148: window x 488..792,
     * y 368..592), drawn into target 0 at the PS1's 320 x 240 */
    RPrim p[2];
    RCrt crt;
    int differ = 0, i, dips;
    double flat, lit;

    p[0] = view_rect(-2400, -1800, 2400, 1800, 2000, 60);
    p[1] = view_rect(-200, -150, 200, 150, 1600, 220);
    memset(&feat_look, 0, sizeof feat_look);
    feat_slot = 0;
    CHECK(draw_modern(p, 2, 320, 1.0f, 0) == 0, "crt: the picture drawn");
    feat_slot = 1;

    /* off: byte for byte the picture presented before the filter */
    CHECK(present_read(NULL, crt_base) == 0, "crt: presented without the filter");
    memset(&crt, 0, sizeof crt);
    crt.cols = 320;
    crt.lines = 240;
    crt.scanlines = 1.0f; /* (values set, but off) */
    CHECK(present_read(&crt, crt_px) == 0, "crt: presented with the filter off");
    CHECK(memcmp(crt_base, crt_px, sizeof crt_px) == 0, "crt, off: the picture byte-identical to the plain present");

    /* subtle (render.c's crt_values): differs; the lines follow the game's 240, not the window's 960: one gap every 4
     * rows down the panel; the brightness about kept */
    crt.on = 1;
    crt.scanlines = 0.45f;
    crt.mask = 0.20f;
    crt.mask_kind = RCRT_MASK_APERTURE;
    crt.glow = 0.12f;
    crt.vignette = 0.20f;
    crt.soft = 0.30f;
    crt.mask_px = 1;
    CHECK(present_read(&crt, crt_px) == 0, "crt: subtle presented");
    for (i = 0; i < CRT_W * CRT_H * 4; i++) {
        differ += crt_px[i] != crt_base[i];
    }
    CHECK(differ > CRT_W * CRT_H, "crt, subtle: the picture changed (%d bytes)", differ);
    dips = crt_dips(640, 400, 160);
    CHECK(dips >= 38 && dips <= 41, "crt, subtle: a gap every game line (%d over 40 lines)", dips);
    lit = crt_mean(600, 440, 680, 520);
    memcpy(crt_px, crt_base, sizeof crt_px);
    flat = crt_mean(600, 440, 680, 520);
    printf("crt: the panel's middle %.0f with the subtle filter, %.0f without\n", lit, flat);
    CHECK(lit > 0.75 * flat && lit < 1.25 * flat, "crt, subtle: the brightness about kept (%.0f of %.0f)", lit, flat);

    /* the lines from the grid: 120 lines draw a gap every 8 rows */
    crt.lines = 120;
    CHECK(present_read(&crt, crt_px) == 0, "crt: 120 lines presented");
    dips = crt_dips(640, 400, 160);
    CHECK(dips >= 19 && dips <= 21, "crt, 120 lines: a gap every 8 rows (%d over 20 lines)", dips);
    crt.lines = 240;

    /* the mask alone: stripes across a flat part, red, green, blue in turn */
    crt.scanlines = 0.0f;
    crt.glow = 0.0f;
    crt.vignette = 0.0f;
    crt.mask = 1.0f;
    CHECK(present_read(&crt, crt_px) == 0, "crt: the mask presented");
    {
        const unsigned char *a = &crt_px[((size_t)480 * CRT_W + 600) * 4];

        CHECK(a[0] > a[1] + 40 && a[4 + 1] > a[4 + 0] + 40 && a[8 + 2] > a[8 + 1] + 40,
            "crt, mask: red, green, blue stripes (%d,%d,%d %d,%d,%d %d,%d,%d)", a[0], a[1], a[2], a[4], a[5], a[6], a[8],
            a[9], a[10]);
    }

    /* strong: a curved tube, black past its corners, the middle lit */
    crt.scanlines = 0.85f;
    crt.mask = 0.45f;
    crt.mask_kind = RCRT_MASK_SLOT;
    crt.curvature = 0.5f;
    crt.glow = 0.25f;
    crt.vignette = 0.40f;
    crt.soft = 0.45f;
    CHECK(present_read(&crt, crt_px) == 0, "crt: strong presented");
    CHECK(crt_mean(0, 0, 4, 4) == 0.0, "crt, strong: the corner past the tube black (%.1f)", crt_mean(0, 0, 4, 4));
    CHECK(crt_mean(600, 440, 680, 520) > 0.6 * flat, "crt, strong: the middle lit (%.0f)", crt_mean(600, 440, 680, 520));
    crt.mask_kind = RCRT_MASK_SHADOW;
    CHECK(present_read(&crt, crt_px) == 0, "crt: the shadow mask presented");
    if (getenv("ST_RENDER_TEST_PNG") != NULL) {
        char path[512];

        snprintf(path, sizeof path, "%s/crt_%s.png", out_dir, be->name);
        render_write_png(path, crt_px, CRT_W, CRT_H);
    }
}

/* the port's layers (render.c, RenderBackend.overlay): over a copy of the picture, which stays as it was; pixel for pixel,
 * also on a copy twice as wide, past the sides too; and through the CRT filter with the picture */
static void test_overlay(void) {
    enum { COPY = RENDER_TARGETS - 1, LW = 8, LH = 240 };
    static unsigned char before[320 * 240 * 4], after[640 * 240 * 4];
    static unsigned char layer[LW * LH * 4];
    static const float black[3] = { 0.0f, 0.0f, 0.0f };
    RPrim p[1];
    RCrt crt;
    int w = 0, h = 0, i, wrong = 0, dips;

    p[0] = view_rect(-2400, -1800, 2400, 1800, 2000, 60);
    memset(&feat_look, 0, sizeof feat_look);
    feat_slot = 0;
    CHECK(draw_modern(p, 1, 320, 1.0f, 0) == 0, "overlay: the picture drawn");
    feat_slot = 1;
    CHECK(be->read_rgba(0, before, sizeof before, &w, &h) == 0 && w == 320 && h == 240, "overlay: the picture read");

    /* columns: opaque white, clear, half black, clear, then green */
    for (i = 0; i < LW * LH; i++) {
        unsigned char *c = &layer[i * 4];
        int x = i % LW;

        c[0] = c[2] = x == 0 ? 255 : 0;
        c[1] = x == 0 || x >= 4 ? 255 : 0;
        c[3] = x == 0 || x >= 4 ? 255 : x == 2 ? 128 : 0;
    }
    CHECK(be->begin(COPY, 640, 240, black) == 0, "overlay: the copy");
    be->blit(0);
    be->overlay(0, layer, LW, LH, 100.0f, 2.0f * LW);
    be->overlay(1, layer, LW, LH, 632.0f, 2.0f * LW);
    CHECK(be->read_rgba(COPY, after, sizeof after, &w, &h) == 0 && w == 640 && h == 240, "overlay: the copy read");
    for (i = 0; i < 640 * 240; i++) {
        const unsigned char *a = &after[i * 4], *b = &before[(i / 640 * 320 + i % 640 / 2) * 4];
        int x = i % 640, column = x >= 632 ? (x - 632) / 2 : x >= 100 && x < 116 ? (x - 100) / 2 : 1;

        if (column == 0) {
            wrong += a[0] != 255 || a[1] != 255 || a[2] != 255;
        } else if (column >= 4) {
            wrong += a[0] != 0 || a[1] != 255 || a[2] != 0;
        } else if (column == 2) {
            wrong += abs(a[0] * 2 - b[0]) > 4;
        } else {
            wrong += memcmp(a, b, 3) != 0;
        }
    }
    CHECK(wrong == 0, "overlay: every pixel its layer's or the picture's (%d wrong)", wrong);
    CHECK(be->read_rgba(0, after, sizeof after, &w, &h) == 0 && memcmp(before, after, sizeof before) == 0,
        "overlay: the picture itself untouched");

    /* a grey layer over everything, filtered: a gap every line of the game */
    memset(layer, 150, sizeof layer);
    for (i = 0; i < LW * LH; i++) {
        layer[i * 4 + 3] = 255;
    }
    CHECK(be->begin(COPY, 320, 240, black) == 0, "overlay: the copy again");
    be->blit(0);
    be->overlay(2, layer, LW, LH, 0.0f, 320.0f);
    memset(&crt, 0, sizeof crt);
    crt.on = 1;
    crt.cols = 320;
    crt.lines = 240;
    crt.scanlines = 0.85f;
    crt.mask_px = 1;
    CHECK(present_slot_read(COPY, &crt, crt_px) == 0, "overlay: presented with the filter");
    dips = crt_dips(640, 400, 160);
    CHECK(dips >= 38 && dips <= 41, "overlay: the filter's lines over the layer (%d over 40 lines)", dips);
}

/* ---- the suite, on a backend ---------------------------------------------------------------------------------- */

static void gpu_suite(void) {
    static Case cases[24];
    VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };
    int i, n;

    setup_textures();
    render_records_init();
    be->upload_vram(vram_store, &all, 1);
    n = build_cases(cases);
    for (i = 0; i < n; i++) {
        setup_textures(); /* (each case's oracle drawing stays inside the frame buffer, but be sure) */
        run_case(&cases[i]);
    }
    test_msaa();
    test_widescreen();
    test_fills();
    test_glyph_edges();
    test_texture_filters();
    test_decal_depth();
    test_seam();
    test_ground_embed();
    test_look();
    test_crt();
    test_overlay();
}

static SDL_Window *gl_window;
static SDL_GLContext gl_context;

static int sdl_video(void) {
    if (SDL_WasInit(SDL_INIT_VIDEO)) {
        return 0;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            fprintf(stderr, "no SDL video (%s): GPU tests skipped\n", SDL_GetError());
            return -1;
        }
    }
    return 0;
}

/* a hidden GL context and the GL backend on it; 0: up, 77: none here, 1: the backend fails */
static int gl_open(void) {
    static const struct {
        int es, major, minor;
    } tries[] = { { 0, 3, 3 }, { 1, 3, 0 } };
    int i, es = 0;

    if (sdl_video() != 0) {
        return 77;
    }
    for (i = 0; i < 2 && gl_context == NULL; i++) {
        SDL_GL_ResetAttributes();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, tries[i].major);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, tries[i].minor);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, tries[i].es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
        gl_window = SDL_CreateWindow("st_render_test", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (gl_window == NULL) {
            continue;
        }
        gl_context = SDL_GL_CreateContext(gl_window);
        if (gl_context == NULL || !SDL_GL_MakeCurrent(gl_window, gl_context)) {
            if (gl_context != NULL) {
                SDL_GL_DestroyContext(gl_context);
            }
            gl_context = NULL;
            SDL_DestroyWindow(gl_window);
            gl_window = NULL;
        } else {
            es = tries[i].es;
        }
    }
    if (gl_context == NULL) {
        fprintf(stderr, "no GL 3.3 / GLES 3.0 context (%s): GL tests skipped\n", SDL_GetError());
        return 77;
    }
    if (render_backend_gl.init(es) != 0) {
        if (getenv("ST_GL_OPTIONAL") != NULL) { /* CI's Windows runner: a GL context without 3.3 */
            fprintf(stderr, "the GL backend does not start (ST_GL_OPTIONAL): GL tests skipped\n");
            return 77;
        }
        CHECK(0, "the GL backend does not start");
        return 1;
    }
    printf("GL backend up (%s)\n", es ? "GLES 3.0" : "GL 3.3 core");
    return 0;
}

static void gl_close(void) {
    render_backend_gl.shutdown();
    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(gl_window);
    gl_context = NULL;
    gl_window = NULL;
}

#ifdef ST_HAVE_VULKAN
/* the Vulkan backend offscreen; 0: up, 77: no Vulkan device here, 1: the backend fails */
static int vk_open(void) {
    if (sdl_video() != 0) {
        return 77;
    }
    if (render_vk_open(NULL, CRT_W, CRT_H) != 0) { /* (the window picture: test_crt presents into it) */
        fprintf(stderr, "no Vulkan 1.1 device: Vulkan tests skipped\n");
        return 77;
    }
    if (render_backend_vk.init(0) != 0) {
        CHECK(0, "the Vulkan backend does not start");
        render_vk_close();
        return 1;
    }
    printf("Vulkan backend up\n");
    return 0;
}

/* closes it; the validation layers' errors (ST_VK_VALIDATION=1) fail the test */
static void vk_close(void) {
    int errors;

    render_backend_vk.shutdown();
    render_vk_close();
    errors = render_vk_validation_errors();
    CHECK(errors == 0, "Vulkan: %d validation error(s)", errors);
}

/* ---- GL against Vulkan: every picture the suite reads back, from both ---------------------------------------- */

#define CAPTURES 256
static struct {
    unsigned char *px;
    int w, h, loose;
} captured[2][CAPTURES];
static int ncaptured[2], capturing;
static const RenderBackend *capture_real;
static RenderBackend capture_backend;

/* a picture read back, kept for compare_captures while the suite runs under capture_suite */
static void capture_keep(const unsigned char *px, int w, int h) {
    int k = ncaptured[capturing];

    if (be == &capture_backend && k < CAPTURES) {
        size_t bytes = (size_t)w * (size_t)h * 4;

        captured[capturing][k].px = malloc(bytes);
        if (captured[capturing][k].px != NULL) {
            memcpy(captured[capturing][k].px, px, bytes);
            captured[capturing][k].w = w;
            captured[capturing][k].h = h;
            captured[capturing][k].loose = capture_loose;
            ncaptured[capturing]++;
        }
    }
}

static int capture_read(int slot, unsigned char *out, int max_bytes, int *w, int *h) {
    int r = capture_real->read_rgba(slot, out, max_bytes, w, h);

    if (r == 0) {
        capture_keep(out, *w, *h);
    }
    return r;
}

/* the suite on `real`, its pictures kept in captured[which] */
static void capture_suite(const RenderBackend *real, int which) {
    capture_real = real;
    capture_backend = *real;
    capture_backend.read_rgba = capture_read;
    capturing = which;
    be = &capture_backend;
    gpu_suite();
}

/* Each picture of the two runs: at most 0.5% of its pixels more than 2 (of 255) off in a channel. The backends share
 * their shaders' code; what may differ is the depth buffer's precision (32-bit float where the GPU lacks 24-bit),
 * the rasteriser's sample positions under MSAA, and rounding.
 * Loose pictures (10%): occlusion under MSAA reads one sample of each pixel's depth. GL's rows run bottom-up and
 * Vulkan's top-down, so that sample lies near the pixel's bottom in one and its top in the other: along horizontal
 * edges the depth is the other surface's, and the occlusion's noise around them differs */
static int compare_captures(void) {
    int i, n = ncaptured[0] < ncaptured[1] ? ncaptured[0] : ncaptured[1], bad = 0;
    double worst_share = 0.0;
    int worst_at = -1, exact = 0;

    CHECK(ncaptured[0] == ncaptured[1] && n > 0, "gl-vs-vulkan: the same pictures read back (%d, %d)", ncaptured[0],
        ncaptured[1]);
    for (i = 0; i < n; i++) {
        const unsigned char *a = captured[0][i].px, *b = captured[1][i].px;
        long px, total = (long)captured[0][i].w * captured[0][i].h, off = 0;
        int most = 0;
        double share;

        if (captured[0][i].w != captured[1][i].w || captured[0][i].h != captured[1][i].h) {
            CHECK(0, "gl-vs-vulkan: picture %d is %dx%d and %dx%d", i, captured[0][i].w, captured[0][i].h,
                captured[1][i].w, captured[1][i].h);
            bad++;
            continue;
        }
        for (px = 0; px < total; px++) {
            int c, d = 0;

            for (c = 0; c < 3; c++) {
                int e = a[px * 4 + c] > b[px * 4 + c] ? a[px * 4 + c] - b[px * 4 + c] : b[px * 4 + c] - a[px * 4 + c];

                d = e > d ? e : d;
            }
            most = d > most ? d : most;
            off += d > 2;
        }
        share = (double)off / (double)total;
        exact += most == 0;
        if (share > worst_share) {
            worst_share = share;
            worst_at = i;
        }
        double limit = captured[0][i].loose ? 0.10 : 0.005;

        if (share > limit || getenv("ST_RENDER_TEST_PNG") != NULL) {
            char path[512];

            printf("gl-vs-vulkan: picture %d (%dx%d%s): %ld pixels off (%.3f%%), most %d\n", i, captured[0][i].w,
                captured[0][i].h, captured[0][i].loose ? ", loose" : "", off, share * 100.0, most);
            snprintf(path, sizeof path, "%s/cross_%03d_gl.png", out_dir, i);
            render_write_png(path, a, captured[0][i].w, captured[0][i].h);
            snprintf(path, sizeof path, "%s/cross_%03d_vulkan.png", out_dir, i);
            render_write_png(path, b, captured[1][i].w, captured[1][i].h);
        }
        if (share > limit) {
            CHECK(0, "gl-vs-vulkan: picture %d differs (%.3f%% of its pixels)", i, share * 100.0);
            bad++;
        }
    }
    printf("gl-vs-vulkan: %d pictures, %d identical, %d over the limit; the most off: picture %d, %.3f%% of its "
           "pixels\n", n, exact, bad, worst_at, worst_share * 100.0);
    for (i = 0; i < CAPTURES; i++) {
        free(captured[0][i].px);
        free(captured[1][i].px);
    }
    return bad;
}
#endif /* ST_HAVE_VULKAN */
#endif /* ST_HAVE_GL */

/* the mouse in menus (render_map_point): a window point in the logical screen's coordinates, 4:3 and wide */
static void test_menu_mouse_map(void) {
    static const struct {
        double aspect;
        int ww, wh;
        double x, y;
        int sw;
        double ex, ey;
    } c[] = {
        { 4.0 / 3.0, 640, 480, 0, 0, 320, 0, 0 },          /* 4:3 window: the corners and the middle */
        { 4.0 / 3.0, 640, 480, 640, 480, 320, 320, 240 },
        { 4.0 / 3.0, 640, 480, 320, 240, 320, 160, 120 },
        { 4.0 / 3.0, 640, 480, 320, 240, 640, 320, 120 },  /* a 640-wide menu page */
        { 16.0 / 9.0, 1280, 720, 160, 0, 320, 0, 0 },      /* 16:9: the 4:3 screen from x 160 to 1120 */
        { 16.0 / 9.0, 1280, 720, 1120, 720, 320, 320, 240 },
        { 16.0 / 9.0, 1280, 720, 640, 360, 320, 160, 120 },
        { 16.0 / 9.0, 1280, 720, 400, 270, 640, 160, 90 },
        { 16.0 / 9.0, 1280, 720, 100, 360, 320, -20, 120 }, /* beside the screen: outside */
        { 4.0 / 3.0, 1280, 720, 160, 0, 320, 0, 0 },       /* 4:3 picture pillarboxed in a 16:9 window: the same */
        { 4.0 / 3.0, 1280, 720, 1120, 720, 320, 320, 240 },
        { 16.0 / 9.0, 800, 600, 100, 75, 320, 0, 0 },      /* a 16:9 picture letterboxed in a 4:3 window */
        { 16.0 / 9.0, 800, 600, 700, 525, 320, 320, 240 },
        { 1.0, 640, 800, 0, 160, 320, 0, 0 },              /* a tall window: 4:3 letterboxed (aspect held to 4:3) */
        { 1.0, 640, 800, 640, 640, 320, 320, 240 },
        { 21.0 / 9.0, 2560, 1080, 1280, 540, 320, 160, 120 }, /* 21:9 */
        { 21.0 / 9.0, 2560, 1080, 560, 0, 320, 0, 0 },
    };
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        double sx, sy;

        render_map_point(c[i].aspect, c[i].ww, c[i].wh, c[i].x, c[i].y, c[i].sw, 240, &sx, &sy);
        CHECK(fabs(sx - c[i].ex) < 1e-6 && fabs(sy - c[i].ey) < 1e-6, "menu mouse map %d: (%g, %g) -> (%g, %g), want (%g, %g)",
            (int)i, c[i].x, c[i].y, sx, sy, c[i].ex, c[i].ey);
    }
}

/* smooth texture animation (render_texanim.c, docs/M2_HIGHFPS.md section 9): the slots of area 3's lava (a page
 * scrolled 4 rows every tick, and a slower one) placed between two ticks; area 24's colour cycle is not; a slot that
 * does not continue the previous tick's is drawn as it is; the vertices of faces inside the page move and wrap;
 * the colour cycle stays in its steps */
static void texanim_slot(RTexAnim *a, int type, int period, int countdown, int step, int phase, int x, int y, int w,
    int h, int sx) {
    memset(a, 0, sizeof *a);
    a->type = (r_u8)type;
    a->period = (r_u8)period;
    a->countdown = (r_u8)countdown;
    a->step = (r_u8)step;
    a->phase = (short)phase;
    a->dst[0] = (short)x;
    a->dst[1] = (short)y;
    a->dst[2] = (short)w;
    a->dst[3] = (short)h;
    a->src[0] = (short)sx;
    a->src[1] = (short)y;
    a->src[2] = (short)w;
    a->src[3] = (short)h;
}

static void test_texanim(void) {
    RFrame *a = calloc(1, sizeof *a), *b = calloc(1, sizeof *b);
    RTexAnimPicture p;
    RGpuVertex v[3];
    int i, n;

    if (a == NULL || b == NULL) {
        CHECK(0, "texanim: out of memory");
        return;
    }
    a->index = 10;
    b->index = 11;
    /* area 3: { 768, 0, 64, 64 } type 2, period 0, step 4 (src 16 halfwords to the right) */
    a->texanim_count = b->texanim_count = 1;
    texanim_slot(&a->texanim[0], 2, 0, 0, 4, 60, 768, 0, 16, 64, 784);
    texanim_slot(&b->texanim[0], 2, 0, 0, 4, 0, 768, 0, 16, 64, 784); /* (60 + 4 wraps to 0) */
    n = render_texanim_setup(b, a, 0.25f, &p);
    CHECK(n == 1 && p.scroll_count == 1 && fabsf(p.scroll[0].rows - 3.0f) < 1e-5f, "page: 4 * (1 - t) rows (%d %g)", n,
        n ? (double)p.scroll[0].rows : 0.0);
    CHECK(p.moving == 1, "page: moving");
    /* the pages that do not move are listed all the same (their tiles meet seamlessly in every picture) */
#define STILL(e) ((e) == 1 && p.scroll_count == 1 && p.scroll[0].rows == 0.0f && p.moving == 0)
    CHECK(STILL(render_texanim_setup(b, a, 1.0f, &p)), "page: at the tick as it is");
    CHECK(STILL(render_texanim_setup(b, NULL, 0.5f, &p)), "page: no previous tick");
    b->texanim[0].phase = 8;
    CHECK(STILL(render_texanim_setup(b, a, 0.5f, &p)), "page: a phase that jumped is drawn as it is");
    b->texanim[0].phase = 0;
    b->index = 12;
    CHECK(STILL(render_texanim_setup(b, a, 0.5f, &p)), "page: records not one tick apart");
#undef STILL
    b->index = 11;
    /* the vertices: a 4-bit face inside the page (tpage 12: x 768), one beside it, one 15-bit face */
    render_texanim_setup(b, a, 0.5f, &p);
    memset(v, 0, sizeof v);
    for (i = 0; i < 3; i++) {
        v[i].flags = RGV_TEXTURED;
        v[i].v = 10.0f;
        v[i].uv_max[0] = 63;
        v[i].uv_max[1] = 63;
    }
    v[0].tpage = 12;
    v[0].u = 63.0f;
    v[1].tpage = 12;
    v[1].uv_min[0] = 64;
    v[1].uv_max[0] = 127; /* (x 784..799: the source, not the page) */
    v[2].tpage = 12 | (2 << 7);
    render_texanim_verts(&p, v, 3);
    /* the tiles' 0..63 stretched to 0..64 (the seam: a tile ends on the next one's first texel), then 2 rows on */
    CHECK(fabsf(v[0].v - (10.0f * 64.0f / 63.0f + 2.0f)) < 1e-4f && fabsf(v[0].u - 64.0f) < 1e-4f &&
        v[0].pad == (0 | (64 << 8)), "page: the face stretches, moves 2 rows and wraps in rows 0..63 (%g %g %04x)",
        (double)v[0].v, (double)v[0].u, v[0].pad);
    CHECK(v[1].v == 10.0f && v[1].pad == 0, "page: a face beside it stays");
    CHECK(v[2].v == 10.0f && v[2].pad == 0, "page: a 15-bit face over the page's halfwords x 768..831 stays");
    /* the PS1 look: whole texels, no stretch (the PS1's seam); t = 0.6 is 1.6 rows: 2 */
    render_texanim_setup(b, a, 0.6f, &p);
    render_texanim_whole(&p);
    CHECK(p.whole && p.scroll[0].rows == 2.0f && p.moving == 1, "PS1 look: the page moves whole texels (%g)",
        (double)p.scroll[0].rows);
    v[0].u = 63.0f;
    v[0].v = 10.0f;
    v[0].pad = 0;
    render_texanim_verts(&p, v, 1);
    CHECK(v[0].u == 63.0f && v[0].v == 12.0f && v[0].pad == (0 | (64 << 8)),
        "PS1 look: the face moves 2 rows, unstretched, and wraps (%g %g %04x)", (double)v[0].u, (double)v[0].v, v[0].pad);
    render_texanim_setup(b, a, 0.9f, &p); /* (0.4 rows: none) */
    render_texanim_whole(&p);
    CHECK(p.scroll[0].rows == 0.0f && p.moving == 0, "PS1 look: under half a texel stays (%g)", (double)p.scroll[0].rows);
    /* area 24's colour cycle (type 49) is left in its steps */
    texanim_slot(&a->texanim[0], 49, 2, 0, 1, 0, 512, 483, 16, 1, 512);
    texanim_slot(&b->texanim[0], 49, 2, 2, 1, 0, 512, 483, 16, 1, 512);
    CHECK(render_texanim_setup(b, a, 0.5f, &p) == 0, "cycle: not moved");
    /* a slower page (area 24's wind-down raises the period): spread over its period. One tick after an update with
     * period 2: a third of a step on at t = 1, so the rows are -4 / 3 */
    texanim_slot(&a->texanim[0], 2, 2, 2, 4, 8, 480, 64, 16, 96, 496);
    texanim_slot(&b->texanim[0], 2, 2, 1, 4, 8, 480, 64, 16, 96, 496);
    n = render_texanim_setup(b, a, 1.0f, &p);
    CHECK(n == 1 && fabsf(p.scroll[0].rows + 4.0f / 3.0f) < 1e-5f, "slow page: a third of a step on (%g)",
        n ? (double)p.scroll[0].rows : 0.0);
    free(a);
    free(b);
}

/* a flat quad whose first half the GPU would leave out as too large: the other half has the face's one colour */
static void test_flat_quad_half(void) {
    static RPrim prims[4];
    static r_u32 seq[4];
    RDrawList list = { prims, seq, 0, 4, ~0u, 0, 0 };
    const int x[4] = { -900, 200, 210, 220 }, y[4] = { 0, 0, 100, 100 };
    const uint8_t uv[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
    const uint8_t colours[2][3] = { { 10, 20, 30 }, { 99, 99, 99 } }; /* (the second is not the face's) */
    PsFace face = { 0 };

    face.out = &list;
    ps_emit(&face, 4, x, y, uv, colours, 0);
    CHECK(list.count == 1 && prims[0].v[0].x == 200.0f, "%d faces, the first from %g", list.count, prims[0].v[0].x);
    CHECK(prims[0].v[2].r == 10 && prims[0].v[2].g == 20 && prims[0].v[2].b == 30, "its colour: %d %d %d", prims[0].v[2].r,
        prims[0].v[2].g, prims[0].v[2].b);
}

int main(int argc, char **argv) {
    const char *mode = argc > 2 ? argv[2] : "gl";
    int gpu = 77;

    if (argc > 1) {
        out_dir = argv[1];
    }
    gpu_reset();
    test_dirty_tiles();
    test_tick_factor();
    test_records();
    test_record_shape();
    test_hires_columns();
    test_menu_mouse_map();
    test_fov();
    test_hands_fov();
    test_order();
    test_flat_quad_half();
    test_message_dim();
    test_area_blackout();
    test_hud_fade_records();
    test_status_row();
    test_hud_gauges();
    test_hud_damage();
    test_interp();
    test_texanim();
#ifdef ST_HAVE_GL
    if (strcmp(mode, "gl") == 0) {
        gpu = gl_open();
        if (gpu == 0) {
            be = &render_backend_gl;
            gpu_suite();
            gl_close();
        }
    }
#ifdef ST_HAVE_VULKAN
    else if (strcmp(mode, "vulkan") == 0) {
        gpu = vk_open();
        if (gpu == 0) {
            be = &render_backend_vk;
            gpu_suite();
            vk_close();
        }
    } else if (strcmp(mode, "gl-vs-vulkan") == 0) {
        gpu = gl_open();
        if (gpu == 0) {
            capture_suite(&render_backend_gl, 0);
            gpu = vk_open();
            if (gpu == 0) {
                capture_suite(&render_backend_vk, 1);
                vk_close();
                compare_captures();
            }
            gl_close();
        }
    }
#endif
    else {
        fprintf(stderr, "st_render_test DIR [gl|vulkan|gl-vs-vulkan]: %s is not a mode (or not built)\n", mode);
        return 1;
    }
    if (SDL_WasInit(SDL_INIT_VIDEO)) {
        SDL_Quit();
    }
#endif
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("render core: ok%s\n", gpu == 77 ? " (GPU tests skipped)" : "");
    return gpu == 77 ? 77 : 0;
}
