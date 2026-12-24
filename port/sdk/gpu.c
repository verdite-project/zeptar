/*
 * LIBGPU on the M1 reference renderer (port/gpu, TEMPORARY): VRAM transfers,
 * the drawing and display environments, primitives and ordering tables are
 * handed to the software GPU, which draws them into its VRAM as the PS1's GPU
 * would. The environment and primitive helpers fill their records as LIBGPU
 * does.
 */
#include <kf/lib/null.h>
#include <LIBGPU.H>
#include <LIBGTE.H>
#include <MEMORY.H>
#include <port/load_image.h>
#include <port/stubs.h>
#include <port/render_record.h>
#include "../gpu/gpu.h"
#include "menu_load.h"
#ifdef PORT_DRAW_CENSUS /* the comparison build (tools/draw-census) */
#include <port/draw_census.h>
#define CENSUS_VRAM(kind, r) port_census_vram(kind, (r)->x, (r)->y, (r)->w, (r)->h)
#else
#define CENSUS_VRAM(kind, r) ((void)0)
#endif

typedef __typeof__(sizeof(0)) usize; /* size_t, without the host headers */

static struct {
    int x, y, w, h;
    const unsigned short *pixels;
} instead;

void port_load_image_instead(int x, int y, int w, int h, const unsigned short *pixels) {
    instead.x = x;
    instead.y = y;
    instead.w = w;
    instead.h = h;
    instead.pixels = pixels;
}

int LoadImage(RECT *rect, u_long *p) {
    if (instead.pixels != NULL && rect->x == instead.x && rect->y == instead.y && rect->w == instead.w && rect->h == instead.h) {
        p = (u_long *)instead.pixels;
        instead.pixels = NULL;
    }
    CENSUS_VRAM(CENSUS_LOAD, rect);
    render_note_vram_write(R_VRAM_LOAD, rect->x, rect->y, rect->w, rect->h, p, 0, 0);
    if (rect->w > 0 && rect->h > 0) {
        gpu_load_image(rect->x, rect->y, rect->w, rect->h, (const unsigned short *)p);
    }
    render_note_vram_done(rect->x, rect->y, rect->w, rect->h);
    return 0;
}

int StoreImage(RECT *rect, u_long *p) {
    CENSUS_VRAM(CENSUS_STORE, rect);
    render_note_store_image(rect->x, rect->y, rect->w, rect->h, p);
    if (rect->w > 0 && rect->h > 0) {
        gpu_store_image(rect->x, rect->y, rect->w, rect->h, (unsigned short *)p);
    }
    return 0;
}

int MoveImage(RECT *rect, int dx, int dy) {
    CENSUS_VRAM(CENSUS_MOVE, rect);
    render_note_vram_write(R_VRAM_MOVE, dx, dy, rect->w, rect->h, NULL, rect->x, rect->y);
    if (rect->w > 0 && rect->h > 0) {
        gpu_move_image(rect->x, rect->y, rect->w, rect->h, dx, dy);
    }
    render_note_vram_done(dx, dy, rect->w, rect->h);
    return 0;
}

/* LIBGPU's _clr, behind ClearImage and ClearImage2 (Psy-Q 4.2, as in TITLE.EXE at 0x8002267c). The
 * width and height are clipped to 0..1023 and 0..511, so a whole-VRAM clear (1024x512) covers
 * 1023x511; a raw GP0(02h) of 1024x512 would draw nothing, its sizes being 10 and 9 bits. Then:
 * - x and w multiples of 64: E6h (no mask) and E1h, then a fill (02h);
 * - otherwise E3h/E4h (the drawing area opened to all of VRAM), E5h (no offset), E6h, E1h, a TILE
 *   (60h), then the drawing area and offset put back from GP1(10h)'s GPU info. The mask stays off.
 * E1h keeps GPUSTAT's draw mode; ClearImage2 (colour bit 31) also allows drawing to the display. */
static void clear_image(const RECT *rect, u_long color) {
    u_long code[9];
    int n = 0;
    int w = rect->w < 0 ? 0 : rect->w > 1023 ? 1023 : rect->w;
    int h = rect->h < 0 ? 0 : rect->h > 511 ? 511 : rect->h;
    u_long xy = ((u_long)(u_short)rect->y << 16) | (u_short)rect->x;
    u_long wh = ((u_long)(u_short)h << 16) | (u_short)w;
    u_long mode = 0xe1000000 | gpu_status_mode() | (color >> 31) << 10;

    if ((rect->x & 0x3f) == 0 && (w & 0x3f) == 0) {
        code[n++] = 0xe6000000;
        code[n++] = mode;
        code[n++] = 0x02000000 | (color & 0xffffff);
        code[n++] = xy;
        code[n++] = wh;
        gpu_gp0((const unsigned int *)code, n);
        return;
    }
    {
        u_long restore[3] = {
            0xe3000000 | gpu_info(3),
            0xe4000000 | gpu_info(4),
            0xe5000000 | gpu_info(5),
        };

        code[n++] = 0xe3000000;
        code[n++] = 0xe4ffffff;
        code[n++] = 0xe5000000;
        code[n++] = 0xe6000000;
        code[n++] = mode;
        code[n++] = 0x60000000 | (color & 0xffffff);
        code[n++] = xy;
        code[n++] = wh;
        gpu_gp0((const unsigned int *)code, n);
        gpu_gp0((const unsigned int *)restore, 3);
    }
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    CENSUS_VRAM(CENSUS_CLEAR, rect);
    render_note_vram_write(R_VRAM_CLEAR, rect->x, rect->y, rect->w, rect->h, NULL, r | g << 8 | b << 16, 0);
    clear_image(rect, (u_long)r | (u_long)g << 8 | (u_long)b << 16);
    render_note_vram_done(rect->x, rect->y, rect->w, rect->h);
    return 0;
}

/* The immediate transfers the front-end programs use (STR, TITLE, OPTXT, END): on the PS1 they skip
 * LIBGPU's command queue; with no queue here they are the queued calls. */
int LoadImage2(RECT *rect, u_long *p) {
    return LoadImage(rect, p);
}

int StoreImage2(RECT *rect, u_long *p) {
    return StoreImage(rect, p);
}

int ClearImage2(RECT *rect, u_char r, u_char g, u_char b) {
    CENSUS_VRAM(CENSUS_CLEAR2, rect);
    render_note_vram_write(R_VRAM_CLEAR, rect->x, rect->y, rect->w, rect->h, NULL, r | g << 8 | b << 16, 0);
    clear_image(rect, 0x80000000u | (u_long)r | (u_long)g << 8 | (u_long)b << 16);
    render_note_vram_done(rect->x, rect->y, rect->w, rect->h);
    return 0;
}

/* The ordering-table link of a primitive, as setaddr() stores it: the low 24 bits of its address.
 * LIBGTE's RCpoly* link the primitives they write through this (port/gte, stgte_prim_addr). */
static uint32_t gpu_prim_link(const void *prim) {
    return (uint32_t)(usize)prim & 0xffffffu;
}

/* the GPU's state (not VRAM) back to power-on: the display is blanked until SetDispMask(1) */
int ResetGraph(int mode) {
    if (mode != 1) {
        gpu_reset();
    }
    stgte_prim_addr = gpu_prim_link;
    return 0;
}

int SetGraphDebug(int level) {
    (void)level;
    return 0;
}

void SetDispMask(int mask) {
    gpu_set_display_enabled(mask != 0);
}

int DrawSync(int mode) {
    (void)mode;
    return 0;
}

/* Drawing is synchronous: the table is drawn before DrawOTag returns, where the PS1's GPU
 * drew it while the CPU went on. The game waits with DrawSync before it touches the packets
 * again, so nothing it can see differs. */
void DrawOTag(u_long *p) {
    volatile char here = 0;

    /* the native renderer's record of the table's 2D (whatever renderer is shown: it runs on the game's
     * stack and must do the same work either way) */
    render_rec_ot(p, (const void *)&here);
    if (render_oracle_draws()) {
        gpu_draw_otag(p);
    } else if (gpu_census_walk_hook) {
        gpu_census_otag(p); /* --renderer native: the census still counts what was built (nothing drawn) */
    }
}

/* The front end's primitives (STR, TITLE, OPTXT, END). The native renderer records each (whatever renderer
 * is shown, as DrawOTag's walk) before the oracle draws it. */
void DrawPrim(void *p) {
    render_rec_draw_prim(p);
    if (render_oracle_draws()) {
        gpu_draw_prim(p);
    } else {
        gpu_census_prim(p); /* the draw census counts it all the same (--renderer native) */
    }
}

/* GP0(E2h)'s window from a RECT (0 for none) */
static u_long texture_window(const RECT *tw) {
    return ((u_long)(((-tw->w) & 0xff) >> 3)) | ((u_long)(((-tw->h) & 0xff) >> 3) << 5) |
           ((u_long)((tw->x >> 3) & 0x1f) << 10) | ((u_long)((tw->y >> 3) & 0x1f) << 15);
}

/* The drawing area, offset, mode and texture window, then the background clear when isbg:
 * a fill (GP0(02h)) when the area's x and width are multiples of 64, else a TILE, which the
 * offset moves and so is placed back by it (LIBGPU's SetDrawEnv). */
DRAWENV *PutDrawEnv(DRAWENV *env) {
    u_long code[8];
    int n = 0;
    int x0 = env->clip.x, y0 = env->clip.y;
    int x1 = env->clip.x + env->clip.w - 1, y1 = env->clip.y + env->clip.h - 1;

    x0 = x0 < 0 ? 0 : x0 > 1023 ? 1023 : x0;
    y0 = y0 < 0 ? 0 : y0 > 511 ? 511 : y0;
    x1 = x1 < 0 ? 0 : x1 > 1023 ? 1023 : x1;
    y1 = y1 < 0 ? 0 : y1 > 511 ? 511 : y1;
    code[n++] = 0xe3000000 | (u_long)x0 | (u_long)y0 << 10;
    code[n++] = 0xe4000000 | (u_long)x1 | (u_long)y1 << 10;
    code[n++] = 0xe5000000 | ((u_long)env->ofs[0] & 0x7ff) | ((u_long)env->ofs[1] & 0x7ff) << 11;
    code[n++] = 0xe1000000 | (env->dtd ? 0x200 : 0) | (env->dfe ? 0x400 : 0) | (env->tpage & 0x9ff);
    code[n++] = 0xe2000000 | (env->tw.w || env->tw.h ? texture_window(&env->tw) : 0);
    if (env->isbg) {
        int w = env->clip.w < 0 ? 0 : env->clip.w > 1023 ? 1023 : env->clip.w;
        int h = env->clip.h < 0 ? 0 : env->clip.h > 511 ? 511 : env->clip.h;
        u_long rgb = (u_long)env->r0 | (u_long)env->g0 << 8 | (u_long)env->b0 << 16;

        if ((env->clip.x & 0x3f) == 0 && (w & 0x3f) == 0) {
            code[n++] = 0x02000000 | rgb;
            code[n++] = ((u_long)(u_short)env->clip.y << 16) | (u_short)env->clip.x;
        } else {
            code[n++] = 0x60000000 | rgb;
            code[n++] = ((u_long)(u_short)(env->clip.y - env->ofs[1]) << 16) | (u_short)(env->clip.x - env->ofs[0]);
        }
        code[n++] = ((u_long)(u_short)h << 16) | (u_short)w;
    }
    /* (noted before the clear lands in VRAM: the front end's record of the last picture is closed first) */
    render_note_draw_env(env->clip.x, env->clip.y, env->clip.w, env->clip.h, env->ofs[0], env->ofs[1], (unsigned int)code[3],
        env->isbg, env->r0, env->g0, env->b0);
    gpu_gp0((const unsigned int *)code, n);
    return env;
}

/* The display area. disp.w is the width on screen in pixels in either depth: in 24-bit mode the
 * game converts it itself (STR.EXE and END.EXE: SetDefDispEnv(..., 480, 240), the 320 pixels' 480
 * halfwords of VRAM, then disp.w * 2 / 3), while disp.x stays in halfwords. Each call shows a new
 * frame (counted, and dumped with --dump-frames). */
DISPENV *PutDispEnv(DISPENV *env) {
    gpu_set_display(env->disp.x, env->disp.y, env->disp.w, env->disp.h, env->isinter, env->isrgb24);
    render_note_display(env->disp.x, env->disp.y, env->disp.w, env->disp.h, env->isrgb24);
    gpu_frame_shown();
    menu_load_display(); /* a hidden menu load ends at its screen's second flip (menu_load.c) */
    return env;
}

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h) {
    env->clip.x = (short)x;
    env->clip.y = (short)y;
    env->clip.w = (short)w;
    env->clip.h = (short)h;
    env->ofs[0] = (short)x;
    env->ofs[1] = (short)y;
    env->tw.x = env->tw.y = env->tw.w = env->tw.h = 0;
    env->tpage = 10; /* GetTPage(0, 0, 640, 0) */
    env->dtd = 1;
    env->dfe = h < 289 ? 1 : 0;
    env->isbg = 0;
    env->r0 = env->g0 = env->b0 = 0;
    return env;
}

DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int w, int h) {
    env->disp.x = (short)x;
    env->disp.y = (short)y;
    env->disp.w = (short)w;
    env->disp.h = (short)h;
    env->screen.x = env->screen.y = env->screen.w = env->screen.h = 0;
    env->isinter = 0;
    env->isrgb24 = 0;
    env->pad0 = env->pad1 = 0;
    return env;
}

/* GP0 0xe1 (draw mode) and 0xe2 (texture window) */
void SetDrawMode(DR_MODE *p, int dfe, int dtd, int tpage, RECT *tw) {
    u_long window = tw != NULL ? texture_window(tw) : 0;

    setlen(p, 2);
    p->code[0] = 0xe1000000 | (dtd ? 0x200 : 0) | (dfe ? 0x400 : 0) | (tpage & 0x9ff);
    p->code[1] = 0xe2000000 | window;
}

void SetDrawTPage(DR_TPAGE *p, int dfe, int dtd, int tpage) {
    setlen(p, 1);
    p->code[0] = 0xe1000000 | (dtd ? 0x200 : 0) | (dfe ? 0x400 : 0) | (tpage & 0x9ff);
}

void SetPolyF4(POLY_F4 *p) {
    setPolyF4(p);
}

void SetPolyFT4(POLY_FT4 *p) {
    setPolyFT4(p);
}

void SetPolyFT3(POLY_FT3 *p) {
    setPolyFT3(p);
}

void SetPolyG3(POLY_G3 *p) {
    setPolyG3(p);
}

void SetPolyG4(POLY_G4 *p) {
    setPolyG4(p);
}

/* MoveImage that has finished when it returns (LIBGPU's, VS.EXE): the port's copy is done at once anyway */
int MoveImage2(RECT *rect, int x, int y) {
    return MoveImage(rect, x, y);
}

int FntPrint(const char *fmt, ...) {
    (void)fmt;
    return 0;
}

u_long *FntFlush(int id) {
    (void)id;
    return NULL;
}

void SetSemiTrans(void *p, int abe) {
    setSemiTrans(p, abe);
}

u_short GetClut(int x, int y) {
    return (u_short)getClut(x, y);
}

u_short GetTPage(int tp, int abr, int x, int y) {
    /* (a y from 512 on, as VS.EXE's card screen has for the pictures that run over the bottom of VRAM, sets bit 11 on the
     * PS1 too, whose GPU ignores it: 1 MB of VRAM wraps. Here it is VRAM_ADDED_PAGE, the mods' textures) */
    return (u_short)(getTPage(tp, abr, x, y) & 0x1ff);
}

void AddPrim(void *ot, void *p) {
    addPrim(ot, p);
}

void AddPrims(void *ot, void *p0, void *p1) {
    render_note_add_prims(ot, p0, p1);
    addPrims(ot, p0, p1);
}

/* links ot[n - 1] .. ot[0] back to front, ot[0] ends the list (24-bit links, as the PS1's) */
u_long *ClearOTagR(u_long *ot, int n) {
    int i;

    for (i = n - 1; i > 0; i--) {
        setaddr(&ot[i], &ot[i - 1]);
        setlen(&ot[i], 0);
    }
    if (n > 0) {
        termPrim(&ot[0]);
        setlen(&ot[0], 0);
    }
    return ot;
}
