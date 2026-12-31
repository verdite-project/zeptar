/*
 * Frame records (port/render/render.h, port/include/port/render_record.h): a ring of the one being
 * built and the three newest closed ones, which the pictures draw (and, from M2h, interpolate
 * between two of). Also the frame hooks and LIBGPU's observations.
 *
 * Everything the game side calls here runs on the game's stack and does the same work whatever
 * renderer is selected (docs/M2_CORE.md "Hooks"): plain copies into host memory, no allocation
 * after the first record, no library calls, no clock reads. Time is stamped on the host's stack
 * (render_records_stamp, from the platform's vblank).
 */
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/render_hooks.h>
#include "render.h"
#include "vram_store.h"

#define RING 5 /* (M2f: a front-end picture of its own can close beside the one being built) */
#define VRAM_WORDS ((size_t)VRAM_STORE_W * VRAM_STORE_H)

static RFrame *ring[RING];
/* M2e: the saved screen (a copy of the newest record at gfx_store_screen's StoreImage) */
static RFrame *saved;
static r_u32 saved_id;
static const void *saved_ptr; /* where the game stored it (the backdrop loads it back from there) */
static int saved_lost;        /* the records were reset (a save state loaded) since it was saved */
/* M2e: the frame operation of the record being built (R_BASE_*; -1 none yet: nothing cleared the
 * buffer, so it is drawn over the last picture), set by PutDrawEnv and the transfers */
static int pend_base = -1;
static r_u8 pend_rgb[3];
static int pend_rect[4];
static int pend_clip_empty;
/* M2f: the pending R_BASE_VRAM is a ClearImage of the whole buffer (pend_rgb) and nothing put since */
static int pend_cleared;
static unsigned int draw_mode = 0xe1000000u; /* the E1h word of the last PutDrawEnv */
/* the last two distinct drawing areas (the two frame buffers); before the first PutDrawEnv (a run
 * that starts from a save state), the game's own two */
static int areas[2][4] = { { 0, 0, 320, 240 }, { 0, 240, 320, 240 } };
static int area_count = 2;
static r_u32 tex_gen;        /* texture transfers so far */
static r_u32 vram_serial;
/* the 3D drawers' packet ranges in the open record (sorted by address while `ranges_sorted`) */
#define RANGES 4096
static const unsigned char *range_lo[RANGES], *range_hi[RANGES];
static unsigned char range_hands[RANGES];
static int range_count, ranges_sorted = 1;
/* AddPrims: the OT entry ot2 was linked into, and ot2's entries */
static const void *link_ot0, *link_ot2_lo, *link_ot2_hi;
/* port_hook_frame_draw closed a record whose table DrawOTag walks next */
static int walk_pending;
static int walk_reopened;
static int building = -1;   /* the record open between frame_begin and frame_draw, or -1 */
/* M2g: the HUD's records as the open record's tick drew them (render_rec_hud), for the walk's anchors */
#define HUD_RECORD_BYTES 20
#define HUD_RECORDS 64
static unsigned char hud_records[HUD_RECORDS * HUD_RECORD_BYTES];
static int hud_count;
static int latest = -1, previous = -1;
static int before = -1;     /* the one before `previous`: drawn from while the latest one's even time is to come */
static r_u32 closed_count;
static int need_stamp;       /* records closed since the last stamp */
/* the drawing environment and display, as LIBGPU last set them (kept across records) */
static int screen_w = 320, screen_h = 240;
static RProjection proj = { 300.0f, 160.0f, 120.0f };
static int disp_x, disp_y, disp_w, disp_h, disp_rgb24;
static int draw_ofs_x, draw_ofs_y; /* the drawing offset (the buffer drawn into) */
/* the record whose picture LIBGPU's display shows: the latest closed one when PutDispEnv was called (the
 * game flips before it draws the next tick: gfx_end_frame) */
static r_u32 shown_index;
static int shown_valid;
/* M2f: the front-end programs (STR, TITLE, OPTXT, END: every program but ST.EXE). They draw with DrawPrim
 * between a PutDrawEnv and the next, over what transfers put into the frame buffer (a picture, a movie
 * frame, a strip of a logo), and show movies with PutDispEnv alone. Their records are bracketed by
 * LIBGPU (docs/M2_FRONTEND.md): */
extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */
static int vs_scene;         /* a frame of versus mode's fight is being recorded (render_rec_vs_begin) */
static int fe_open;          /* `building` is a front-end record */
static int fe_area[4];       /* its drawing area */
static int fe_captured;      /* its frame buffer (and the textures) copied: at its first DrawPrim */
static int fe_stale;         /* a transfer into its buffer came after the copy (fe_restart) */
static int fe_since_disp;    /* a front-end record was opened or closed since the last PutDispEnv */
static int fe_env[4] = { 0, 0, 320, 240 }; /* the last drawing area put */

void (*render_frame_close_hook)(RFrame *f);
void (*render_frame_open_hook)(void);

/* a slot of the closed records the pictures draw */
static int kept(int i) {
    return i == latest || i == previous || i == before;
}

static RSeam seam_now; /* seamless doors, below: the doorway of the records closed from now on */

static RFrame *frame_new(void) {
    RFrame *f = calloc(1, sizeof *f);

    if (f == NULL || (f->arena = malloc(RENDER_RECORD_BYTES)) == NULL ||
            (f->vram = malloc(VRAM_WORDS * sizeof *f->vram)) == NULL) {
        port_exit(1, "out of memory for the renderer's frame records");
    }
    return f;
}

/* the ring is allocated by the host before the game starts (main.c): an allocation on the game's
 * stack would happen at a different moment in a run that loaded a save state */
void render_records_init(void) {
    int i;

    if (ring[0] != NULL) {
        return;
    }
    for (i = 0; i < RING; i++) {
        ring[i] = frame_new();
    }
    saved = frame_new();
}

static void frame_open(int i) {
    RFrame *f = ring[i];

    building = i;
    f->index = closed_count;
    f->vblank_open = port_vblank_count;
    f->vblank_close = 0;
    f->tick_ns = 0;
    f->late = 0.0;
    f->screen_w = screen_w;
    f->screen_h = screen_h;
    f->proj = proj;
    f->fog.on = 0;
    f->chunk_count = 0;
    f->dropped = 0;
    f->used = 0;
    f->pair_built = 0;
    f->vram_valid = 0;
    f->base_24 = 0;
    f->front_end = (r_u8)(port_program_current >= 0 && port_program_current != 3 && !vs_scene);
    f->versus = (r_u8)vs_scene;
    f->message_dim = 0;
    f->wide_page = 0;
    f->page_words = 0;
    f->entry_fade_dark = -1;
    f->texanim_count = 0;
    f->flight.flight = 0;
    hud_count = 0;
    range_count = 0;
    ranges_sorted = 1;
}

static void frame_close(void) {
    RFrame *f = ring[building];

    f->vblank_close = port_vblank_count;
    f->screen_w = screen_w; /* the environment the picture was drawn in */
    f->screen_h = screen_h;
    f->disp_x = disp_x;
    f->disp_y = disp_y;
    f->disp_w = disp_w;
    f->disp_h = disp_h;
    f->disp_rgb24 = disp_rgb24;
    f->draw_ofs_x = draw_ofs_x; /* gfx_flip put the environment of the buffer this tick is drawn into */
    f->draw_ofs_y = draw_ofs_y;
    f->base = pend_base < 0 ? R_BASE_KEEP : pend_base;
    f->base_rgb[0] = pend_rgb[0];
    f->base_rgb[1] = pend_rgb[1];
    f->base_rgb[2] = pend_rgb[2];
    f->base_rect[0] = pend_rect[0];
    f->base_rect[1] = pend_rect[1];
    f->base_rect[2] = pend_rect[2];
    f->base_rect[3] = pend_rect[3];
    f->clip_empty = (r_u8)pend_clip_empty;
    f->saved_id = saved_id;
    f->tex_gen = tex_gen;
    f->seam = seam_now;
    f->mouse_yaw = f->mouse_pitch = 0;
    if (render_frame_close_hook != NULL) {
        render_frame_close_hook(f); /* (the PC controls: the mouse turn of the tick) */
    }
    pend_base = -1;
    pend_clip_empty = 0;
    pend_cleared = 0;
    before = previous;
    previous = latest;
    latest = building;
    building = -1;
    closed_count++;
    need_stamp = 1;
}

/* ---- M2f: the front end's records ------------------------------------------------------------- */

static void fe_leave(void);

/* a front-end program is running (not ST.EXE; -1: none yet, a test program). A record the last program
 * left open is dropped when the next one starts (each program sets up its own display) */
static int front_end(void) {
    static int program = -1;

    if (port_program_current != program) {
        program = port_program_current;
        fe_leave();
        fe_since_disp = 0;
        vs_scene = 0;
    }
    return port_program_current >= 0 && port_program_current != 3 && !vs_scene;
}

/* a slot that is not one of the kept records nor the one being built */
static int free_slot(void) {
    int i;

    for (i = 0; i < RING; i++) {
        if (!kept(i) && i != building) {
            break;
        }
    }
    return i;
}

/* ST.EXE starts: a front-end record left open is dropped (ST.EXE opens its own at gfx_begin_frame, or at
 * PutDispEnv for the loading picture) */
static void fe_leave(void) {
    if (fe_open) {
        fe_open = 0;
        building = -1;
        pend_base = -1;
        pend_clip_empty = 0;
    }
}

/* a front-end record's picture: VRAM as the transfers and clears left it (its frame buffer, before any of
 * its DrawPrim primitives: the oracle draws them into it in the comparison; and the textures they use) */
static void fe_copy_vram(RFrame *f) {
    memcpy(f->vram, vram_store, VRAM_WORDS * sizeof *f->vram);
    f->vram_valid = 1;
    f->vram_serial = ++vram_serial;
}

/* a transfer into the open record's buffer after it was copied (only as a program changes what it shows:
 * the clear of VRAM as it ends, a movie decoded into the buffer the last logo frame was drawn in): the
 * buffer is shown as VRAM has it now, without what was drawn before (the transfer came over it) */
static void fe_restart(void) {
    if (fe_stale) {
        RFrame *f = ring[building];

        f->chunk_count = 0;
        f->used = 0;
        f->dropped = 0;
        fe_captured = 0;
        fe_stale = 0;
    }
}

static void fe_capture(void) {
    fe_restart();
    if (!fe_captured) {
        fe_copy_vram(ring[building]);
        fe_captured = 1;
    }
}

/* the record being built closed with the VRAM rectangle (x, y, w, h) as its base, 24-bit when rgb24 */
static void fe_close_as(int x, int y, int w, int h, int rgb24) {
    RFrame *f = ring[building];

    pend_base = R_BASE_VRAM;
    pend_rect[0] = x;
    pend_rect[1] = y;
    pend_rect[2] = w;
    pend_rect[3] = h;
    pend_clip_empty = 0;
    frame_close();
    f->base_24 = (r_u8)(rgb24 != 0);
    f->screen_w = w;
    f->screen_h = h;
}

static void fe_open_record(int x, int y, int w, int h) {
    fe_leave();
    frame_open(free_slot());
    fe_open = 1;
    fe_captured = 0;
    fe_stale = 0;
    fe_area[0] = x;
    fe_area[1] = y;
    fe_area[2] = w;
    fe_area[3] = h;
    fe_since_disp = 1;
}

static void fe_close_record(int x, int y, int w, int h, int rgb24) {
    fe_capture();
    fe_close_as(x, y, w, h, rgb24);
    fe_open = 0;
    fe_since_disp = 1;
}

/* what the display shows now (a movie frame the MDEC output put into VRAM, a buffer a transfer changed
 * while it was shown): a record of its own, built and closed at once beside the open one, if any */
static void fe_display_record(void) {
    int keep = building, w = disp_w, h = disp_h;

    if (w <= 0 || h <= 0) {
        return;
    }
    frame_open(free_slot());
    fe_copy_vram(ring[building]);
    fe_close_as(disp_x, disp_y, w, h, disp_rgb24);
    building = keep;
    shown_index = ring[latest]->index; /* (it is on display) */
    shown_valid = 1;
}

/* PutDrawEnv in a front-end program: the last picture is complete (closed), the next begins */
static void fe_draw_env(int clip_x, int clip_y, int clip_w, int clip_h) {
    if (clip_w <= 0 || clip_h <= 0) {
        return;
    }
    if (fe_open) {
        fe_close_record(fe_area[0], fe_area[1], fe_area[2], fe_area[3], 0);
    }
    fe_open_record(clip_x, clip_y, clip_w, clip_h);
}

/* PutDispEnv in a front-end program. The display shows: the open record's buffer (END's staff roll shows
 * the buffer it drew, then puts the next drawing environment): closed now; or the record the last
 * PutDrawEnv closed (the title, the logos, OPTXT: they put the next drawing environment first); or else
 * (a movie frame the MDEC output put into VRAM, a buffer shown without drawing) a picture of its own */
static void fe_display(void) {
    const RFrame *l = latest >= 0 ? ring[latest] : NULL;

    if (fe_open && fe_area[0] == disp_x && fe_area[1] == disp_y) {
        fe_close_record(disp_x, disp_y, disp_w, disp_h, disp_rgb24);
    } else if (!fe_since_disp || l == NULL || l->base != R_BASE_VRAM || l->base_rect[0] != disp_x ||
               l->base_rect[1] != disp_y || l->base_24 != (disp_rgb24 != 0)) {
        fe_display_record();
    }
    fe_since_disp = 0;
}

/* a transfer done (LIBGPU): one into the buffer on display changes the picture shown (a front-end program
 * clearing VRAM as it ends, a movie's size change) */
void render_note_vram_done(int x, int y, int w, int h) {
    int dw = disp_rgb24 ? disp_w * 3 / 2 : disp_w;

    if (ring[0] == NULL || !front_end() || latest < 0 || w <= 0 || h <= 0) {
        return;
    }
    if (fe_open && fe_captured && x < fe_area[0] + fe_area[2] && fe_area[0] < x + w && y < fe_area[1] + fe_area[3] &&
            fe_area[1] < y + h) {
        fe_stale = 1; /* (fe_restart) */
    }
    if (x < disp_x + dw && disp_x < x + w && y < disp_y + disp_h && disp_y < y + h) {
        fe_display_record();
    }
}

void render_rec_draw_prim(const void *pv) {
    const r_u32 *p = (const r_u32 *)pv;
    int len = (int)(p[0] >> 24), nw = len < R2D_ITEM_WORDS ? len : R2D_ITEM_WORDS;

    if (ring[0] == NULL || len == 0) {
        return;
    }
    if (!fe_open) {
        /* (a DrawPrim with no drawing environment put since the last picture: a record of its own) */
        fe_open_record(fe_env[0], fe_env[1], fe_env[2], fe_env[3]);
    }
    fe_capture();
    draw_mode = render_2d_rec_prim(p + 1, nw, draw_mode);
}

void port_hook_frame_begin(void) {
    int i;

    if (render_frame_open_hook != NULL) {
        render_frame_open_hook();
    }
    if (ring[0] == NULL) {
        return; /* (a test program without records) */
    }
    fe_leave();
    for (i = 0; i < RING; i++) {
        if (!kept(i)) {
            break;
        }
    }
    walk_pending = 0;
    frame_open(i);
}

void port_hook_frame_draw(void) {
    if (building < 0) {
        return;
    }
    if (pend_base == R_BASE_VRAM && pend_cleared) {
        /* M2f: the tick's buffer was cleared (a whole-buffer ClearImage) and drawn: a clear, not the VRAM
         * rectangle (which, in the comparison, holds what the oracle drew there two ticks ago) */
        pend_base = R_BASE_CLEAR;
    }
    frame_close();
    walk_pending = 1; /* DrawOTag adds the table's 2D next (render_rec_ot) */
}

/* a frame of versus mode's fight: as gfx_begin_frame's and gfx_draw_ot's hooks, but the program is a front-end one, so
 * its display and drawing environments are the frame's own only until its table is walked (vs_scene) */
void render_rec_vs_begin(void) {
    if (ring[0] == NULL) {
        return;
    }
    (void)front_end(); /* (a program that has just started) */
    fe_leave();
    vs_scene = 1;
    walk_pending = 0;
    pend_base = -1;
    pend_clip_empty = 0;
    pend_cleared = 0;
    frame_open(free_slot());
}

void render_rec_vs_end(const void *ot) {
    if (building < 0) {
        return;
    }
    link_ot0 = ot;
    link_ot2_lo = link_ot2_hi = NULL;
    frame_close();
    walk_pending = 1;
}

/* ---- M2e: the ordering-table walk's record, the 3D packet ranges ------------------------------- */

int render_walk_open(int *own) {
    int i;

    *own = 0;
    if (ring[0] == NULL) {
        return 0;
    }
    fe_leave();
    if (walk_pending && latest >= 0 && building < 0) {
        /* gfx_draw_ot: the record port_hook_frame_draw closed just before (nothing has drawn it yet:
         * the host draws only at a vblank) */
        walk_pending = 0;
        walk_reopened = 1;
        building = latest;
        ring[latest]->pair_built = 0;
        return 1;
    }
    walk_pending = 0;
    if (building >= 0) {
        return 1; /* (a table drawn inside an open record: its 2D joins it) */
    }
    for (i = 0; i < RING; i++) {
        if (!kept(i)) {
            break;
        }
    }
    frame_open(i);
    *own = 1;
    return 1;
}

void render_walk_close(int own) {
    if (walk_reopened) {
        walk_reopened = 0;
        building = -1;
    } else if (own && building >= 0) {
        frame_close();
    }
    vs_scene = 0;
    range_count = 0;
}

void render_rec_3d_begin(const void *cursor, int hands) {
    if (building < 0 || range_count >= RANGES) {
        return;
    }
    if (range_count > 0 && (const unsigned char *)cursor < range_lo[range_count - 1]) {
        ranges_sorted = 0;
    }
    range_lo[range_count] = range_hi[range_count] = (const unsigned char *)cursor;
    range_hands[range_count] = (unsigned char)(hands != 0);
    range_count++;
}

void render_rec_3d_end(const void *cursor) {
    if (building < 0 || range_count == 0) {
        return;
    }
    if ((const unsigned char *)cursor > range_hi[range_count - 1]) {
        range_hi[range_count - 1] = (const unsigned char *)cursor;
    }
}

void render_rec_hud(const void *records, int count) {
    if (building < 0 || records == NULL || count <= 0) {
        return;
    }
    hud_count = count < HUD_RECORDS ? count : HUD_RECORDS;
    memcpy(hud_records, records, (size_t)hud_count * HUD_RECORD_BYTES);
}

void render_rec_wide_page(void) {
    if (building >= 0) {
        ring[building]->wide_page = 1;
    }
}

void render_rec_page_words(void) {
    if (building >= 0) {
        ring[building]->page_words = 1;
    }
}

void render_rec_message_dim(int on) {
    if (building >= 0) {
        ring[building]->message_dim = (r_u8)(on != 0);
    }
}

void render_rec_flight(const void *motion) {
    if (building >= 0) {
        memcpy(&ring[building]->flight, motion, sizeof ring[building]->flight);
    }
}

void render_rec_entry_fade_dark(int level) {
    if (building >= 0) {
        ring[building]->entry_fade_dark = (short)(level >= 0 && level < 256 ? level : -1);
    }
}

/* the decomp's StTexAnim (include/game/gfx/gfx.h), 24 bytes */
typedef struct {
    r_u8 type, period, countdown, step;
    short area, phase;
    short dst[4], src[4];
} TexAnimSlot;
typedef char tex_anim_slot_size[sizeof(TexAnimSlot) == 24 ? 1 : -1];

void render_rec_texanim(const void *slots, int count, int area) {
    RFrame *f;
    int i;

    if (building < 0 || slots == NULL) {
        return;
    }
    f = ring[building];
    f->texanim_count = 0;
    for (i = 0; i < count && f->texanim_count < R_TEXANIM_MAX; i++) {
        TexAnimSlot s;
        RTexAnim *a;

        memcpy(&s, (const unsigned char *)slots + (size_t)i * sizeof s, sizeof s);
        /* texanim_update runs a slot of the area, or of every area (255); a free slot is type 255 */
        if (s.type == 255 || (s.area != area && s.area != 255)) {
            continue;
        }
        a = &f->texanim[f->texanim_count++];
        a->type = s.type;
        a->period = s.period;
        a->countdown = s.countdown;
        a->step = s.step;
        a->phase = s.phase;
        memcpy(a->dst, s.dst, sizeof a->dst);
        memcpy(a->src, s.src, sizeof a->src);
    }
}

const unsigned char *render_walk_hud(int *count) {
    *count = building >= 0 ? hud_count : 0;
    return hud_records;
}

int render_3d_owner(const void *pv) {
    const unsigned char *p = pv;
    int lo = 0, hi = range_count - 1, i;

    if (!ranges_sorted) {
        for (i = 0; i < range_count; i++) {
            if (p >= range_lo[i] && p < range_hi[i]) {
                return range_hands[i] ? 2 : 1;
            }
        }
        return 0;
    }
    /* the last range starting at or below p */
    while (lo <= hi) {
        int mid = (lo + hi) / 2;

        if (range_lo[mid] <= p) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    for (i = hi; i >= 0 && i >= hi - 2; i--) { /* (empty ranges share a start) */
        if (p >= range_lo[i] && p < range_hi[i]) {
            return range_hands[i] ? 2 : 1;
        }
    }
    return 0;
}

void render_note_add_prims(const void *ot, const void *p0, const void *p1) {
    link_ot0 = ot;
    link_ot2_hi = p0;
    link_ot2_lo = p1;
}

void render_ot_links(const void **ot0, const void **ot2_lo, const void **ot2_hi) {
    *ot0 = link_ot0;
    *ot2_lo = link_ot2_lo;
    *ot2_hi = link_ot2_hi;
}

int render_walk_versus(void) {
    return building >= 0 && ring[building]->versus;
}

unsigned int render_draw_mode(void) {
    return draw_mode;
}

void *render_rec_alloc(RenderEmitterId emitter, RId id, r_u32 size) {
    RFrame *f;
    RChunk *c;
    r_u32 need;

    if (building < 0 || (unsigned)emitter >= R_EMIT_COUNT) {
        return NULL;
    }
    f = ring[building];
    need = (r_u32)sizeof(RChunk) + ((size + 7u) & ~7u);
    if (f->chunk_count >= RENDER_RECORD_CHUNKS || f->used + need > RENDER_RECORD_BYTES) {
        f->dropped++;
        return NULL;
    }
    c = (RChunk *)(void *)(f->arena + f->used);
    c->id = id;
    c->size = size;
    c->emitter = (r_u16)emitter;
    c->path = (r_u16)render_emitters[emitter].path;
    c->seq = f->chunk_count;
    c->pad = 0;
    f->pair_built = 0; /* (the 2D walk adds to a closed record: its pairing is built again when asked) */
    f->offsets[f->chunk_count++] = f->used;
    f->used += need;
    return c + 1;
}

void render_rec_prim(RId id, const RPrim *p) {
    RPrim *d = render_rec_alloc(R_EMIT_PRIM, id, (r_u32)sizeof *p);

    if (d != NULL) {
        *d = *p;
    }
}

void render_rec_screen(int w, int h) {
    screen_w = w;
    screen_h = h;
    if (building >= 0) {
        ring[building]->screen_w = w;
        ring[building]->screen_h = h;
    }
}

void render_rec_projection(const RProjection *p) {
    proj = *p;
    if (building >= 0) {
        ring[building]->proj = *p;
    }
}

double render_fov_scale(int fov) {
    if (fov == FOV_DEFAULT) {
        return 1.0; /* the original H, not exactly 56 degrees */
    }
    return 160.0 / tan((double)fov * (3.14159265358979323846 / 360.0)) / 300.0; /* the H for fov, over 300 */
}

void render_rec_fog(const RFog *f) {
    if (building >= 0) {
        ring[building]->fog = *f;
    }
}

r_u32 render_rec_seq(void) {
    return building >= 0 ? ring[building]->chunk_count : 0;
}

/* LIBGPU's PutDrawEnv: the logical screen is the drawing area's size (320x240, or 640x240 on the
 * four high-resolution menu pages) */
void render_note_draw_env(int clip_x, int clip_y, int clip_w, int clip_h, int ofs_x, int ofs_y, unsigned int e1,
    int isbg, int r, int g, int b) {
    draw_ofs_x = ofs_x;
    draw_ofs_y = ofs_y;
    draw_mode = e1;
    if (ring[0] != NULL && front_end()) {
        if (clip_w > 0 && clip_h > 0) {
            screen_w = clip_w;
            screen_h = clip_h;
        }
        if (clip_w > 0 && clip_h > 0) {
            fe_env[0] = clip_x;
            fe_env[1] = clip_y;
            fe_env[2] = clip_w;
            fe_env[3] = clip_h;
        }
        fe_draw_env(clip_x, clip_y, clip_w, clip_h);
        return;
    }
    fe_leave();
    if (clip_w > 0 && clip_h > 0) {
        int k = area_count > 0 && areas[0][0] == clip_x && areas[0][1] == clip_y && areas[0][2] == clip_w &&
                areas[0][3] == clip_h;

        screen_w = clip_w;
        screen_h = clip_h;
        if (!k) {
            /* the two frame buffers, the newest first */
            areas[1][0] = areas[0][0];
            areas[1][1] = areas[0][1];
            areas[1][2] = areas[0][2];
            areas[1][3] = areas[0][3];
            areas[0][0] = clip_x;
            areas[0][1] = clip_y;
            areas[0][2] = clip_w;
            areas[0][3] = clip_h;
        }
        if (isbg) {
            pend_cleared = 0;
            pend_base = R_BASE_CLEAR;
            pend_rgb[0] = (r_u8)r;
            pend_rgb[1] = (r_u8)g;
            pend_rgb[2] = (r_u8)b;
        }
    } else {
        pend_clip_empty = 1; /* nothing is drawn (the post-menu frame) */
    }
}

/* the share of drawing area `a` the rectangle covers, in 1/256 */
static int area_cover(const int a[4], int x, int y, int w, int h) {
    int x0 = x > a[0] ? x : a[0], y0 = y > a[1] ? y : a[1];
    int x1 = x + w < a[0] + a[2] ? x + w : a[0] + a[2], y1 = y + h < a[1] + a[3] ? y + h : a[1] + a[3];
    long in = x1 > x0 && y1 > y0 ? (long)(x1 - x0) * (y1 - y0) : 0;

    return (int)(in * 256 / ((long)a[2] * a[3]));
}

static long area_overlap(const int a[4], int x, int y, int w, int h) {
    int x0 = x > a[0] ? x : a[0], y0 = y > a[1] ? y : a[1];
    int x1 = x + w < a[0] + a[2] ? x + w : a[0] + a[2], y1 = y + h < a[1] + a[3] ? y + h : a[1] + a[3];

    return x1 > x0 && y1 > y0 ? (long)(x1 - x0) * (y1 - y0) : 0;
}

/* the frame buffer (one of the two drawing areas) the rectangle mostly covers, or -1 */
static int frame_buffer_at(int x, int y, int w, int h) {
    int i;

    for (i = 0; i < area_count; i++) {
        if (area_cover(areas[i], x, y, w, h) >= 128) {
            return i;
        }
    }
    return -1;
}

/* a closed record that has not seen a texture transfer since it closed keeps a copy of VRAM as it
 * was: its pictures are drawn with it (the next area's textures loading under the last picture) */
static void keep_vram(RFrame *f) {
    if (f != NULL && !f->vram_valid && f->tex_gen == tex_gen) {
        memcpy(f->vram, vram_store, VRAM_WORDS * sizeof *f->vram);
        f->vram_valid = 1;
        f->vram_serial = ++vram_serial;
    }
}

void render_note_vram_write(int kind, int x, int y, int w, int h, const void *src, int sx, int sy) {
    long area = (long)w * h, in = 0;
    int fb, i;

    if (ring[0] == NULL || w <= 0 || h <= 0) {
        return;
    }
    for (i = 0; i < area_count; i++) {
        in += area_overlap(areas[i], x, y, w, h);
    }
    if (in < area) {
        /* textures (anything outside the frame buffers) */
        keep_vram(latest >= 0 ? ring[latest] : NULL);
        keep_vram(previous >= 0 ? ring[previous] : NULL);
        tex_gen++;
    }
    if (front_end()) {
        return; /* (the front end's records copy VRAM themselves: fe_capture) */
    }
    fe_leave();
    pend_cleared = 0; /* (any transfer after a clear makes it a picture again) */
    fb = frame_buffer_at(x, y, w, h);
    if (fb < 0) {
        return;
    }
    if (kind == R_VRAM_LOAD && saved_ptr != NULL && src == saved_ptr) {
        pend_base = R_BASE_SNAPSHOT; /* the saved screen back into the buffer: the menus' backdrop */
        pend_rect[0] = areas[fb][0]; /* (M2f: with no saved screen of ours, a state loaded in a menu, the */
        pend_rect[1] = areas[fb][1]; /* buffer the game loaded it into is shown) */
        pend_rect[2] = areas[fb][2];
        pend_rect[3] = areas[fb][3];
        return;
    }
    if (kind == R_VRAM_MOVE && frame_buffer_at(sx, sy, w, h) >= 0 && pend_base != R_BASE_VRAM) {
        /* the shown picture copied into the buffer (the frame kept after a menu closes) */
        pend_base = R_BASE_KEEP;
        return;
    }
    if (kind == R_VRAM_CLEAR && x <= areas[fb][0] && y <= areas[fb][1] && x + w >= areas[fb][0] + areas[fb][2] &&
            y + h >= areas[fb][1] + areas[fb][3]) {
        /* M2f: the whole buffer cleared: a tick that closes with it (port_hook_frame_draw) is drawn over a
         * clear (the game-over window's ClearImage between gfx_flip and gfx_draw_ot) */
        pend_cleared = 1;
        pend_rgb[0] = (r_u8)sx;
        pend_rgb[1] = (r_u8)(sx >> 8);
        pend_rgb[2] = (r_u8)(sx >> 16);
    }
    pend_base = R_BASE_VRAM; /* a picture in the frame buffer: the "Now Loading" picture */
    pend_rect[0] = areas[fb][0];
    pend_rect[1] = areas[fb][1];
    pend_rect[2] = areas[fb][2];
    pend_rect[3] = areas[fb][3];
}

void render_note_store_image(int x, int y, int w, int h, const void *dst) {
    const RFrame *f = latest >= 0 ? ring[latest] : NULL;

    if (ring[0] == NULL || front_end() || frame_buffer_at(x, y, w, h) < 0) {
        return;
    }
    /* gfx_store_screen: the newest picture (drawn into the buffer it stores) is the saved screen */
    saved_ptr = dst;
    saved_id++;
    saved_lost = 0;
    if (f != NULL) {
        unsigned char *arena = saved->arena;
        unsigned short *vram = saved->vram;
        r_u32 *slots = saved->pair_slots, cap = saved->pair_cap;

        memcpy(saved, f, offsetof(RFrame, offsets));
        memcpy(saved->offsets, f->offsets, f->chunk_count * sizeof f->offsets[0]);
        memcpy(arena, f->arena, f->used);
        memcpy(vram, f->vram_valid ? f->vram : vram_store, VRAM_WORDS * sizeof *vram);
        saved->seam = f->seam;
        saved->arena = arena;
        saved->vram = vram;
        saved->vram_valid = 1;
        saved->vram_serial = ++vram_serial;
        saved->pair_slots = slots;
        saved->pair_cap = cap;
        saved->pair_built = 0;
    } else {
        saved->chunk_count = 0;
        saved->used = 0;
        saved->base = R_BASE_CLEAR;
        saved->base_rgb[0] = saved->base_rgb[1] = saved->base_rgb[2] = 0;
        saved->clip_empty = 0;
        saved->vram_valid = 0;
    }
}

const RFrame *render_saved(r_u32 *id) {
    *id = saved_id;
    return saved_id != 0 && !saved_lost ? saved : NULL;
}

void render_note_display(int x, int y, int w, int h, int rgb24) {
    disp_x = x;
    disp_y = y;
    disp_w = w;
    disp_h = h;
    disp_rgb24 = rgb24;
    if (ring[0] != NULL && front_end()) {
        fe_display();
        if (latest >= 0) {
            shown_index = ring[latest]->index;
            shown_valid = 1;
        }
        return;
    }
    fe_leave();
    if (ring[0] != NULL && building < 0 && pend_base == R_BASE_VRAM) {
        /* a picture placed in the frame buffer and shown with no tick drawn (the loading screen as
         * ST.EXE starts): a record of its own, so that the picture shown is it */
        int i;

        for (i = 0; i < RING; i++) {
            if (!kept(i)) {
                break;
            }
        }
        walk_pending = 0;
        frame_open(i);
        frame_close();
    }
    if (latest >= 0 && ring[latest]->base == R_BASE_VRAM) {
        /* a picture placed in the frame buffer is what the display shows: the display's rectangle (the
         * drawing areas may still be the 640-wide menu pages' when the 320-wide loading picture goes
         * in, or the other way round) */
        RFrame *f = ring[latest];

        if (building >= 0 && pend_base == R_BASE_VRAM) {
            f->vram_valid = 0; /* the frame buffer changed since it closed: shown as it is now */
        }
        if (f->chunk_count == 0) {
            f->base_rect[0] = x;
            f->base_rect[1] = y;
        }
        if (f->chunk_count == 0 || f->base_rect[2] != w || f->base_rect[3] != h) {
            f->base_rect[2] = w;
            f->base_rect[3] = h;
            f->screen_w = w;
            f->screen_h = h;
        }
    }
    if (latest >= 0) {
        shown_index = ring[latest]->index;
        shown_valid = 1;
    }
}

/* ---- host side -------------------------------------------------------------------------------- */

const RFrame *render_latest(void) {
    return latest >= 0 ? ring[latest] : NULL;
}

const RFrame *render_previous(void) {
    return previous >= 0 ? ring[previous] : NULL;
}

void render_records_at(uint64_t now_ns, const RFrame **cur, const RFrame **prev) {
    int c = latest, p = previous;

    if (c >= 0 && p >= 0 && ring[c]->late > 0.0 && now_ns < ring[c]->tick_ns) {
        c = previous;
        p = before;
    }
    *cur = c >= 0 ? ring[c] : NULL;
    *prev = p >= 0 ? ring[p] : NULL;
}

const RFrame *render_displayed(void) {
    if (shown_valid) {
        if (latest >= 0 && ring[latest]->index == shown_index) {
            return ring[latest];
        }
        if (previous >= 0 && ring[previous]->index == shown_index) {
            return ring[previous];
        }
    }
    return render_latest();
}

r_u32 render_records_closed(void) {
    return closed_count;
}

void render_records_reset(void) {
    latest = previous = before = -1;
    building = -1;
    walk_pending = walk_reopened = 0;
    fe_open = fe_captured = fe_since_disp = 0;
    vs_scene = 0;
    saved_lost = saved_id != 0; /* (a state loaded in a menu: its saved screen is not ours; black) */
    pend_base = -1;
    pend_clip_empty = 0;
    pend_cleared = 0;
    range_count = 0;
    shown_valid = 0;
    need_stamp = 0;
}

/* ---- A record kept on its own (render.h): the setup's preview ---------------------------------------------------- */
typedef struct {
    char magic[8];
    r_u32 frame_size, chunk_size; /* sizeof RFrame and RChunk: both ends are the same program */
    r_u32 chunk_count, used;
} RecordFileHead;
static const char record_magic[8] = "ZRECRD1";

/* the game's still scene: no creatures and their shadows, no hands, nothing 2D (the HUD, names, fades) */
static int scene_chunk(const RChunk *c) {
    int kind = R_ID_KIND(c->id);

    return (c->emitter == R_EMIT_WORLD || c->emitter == R_EMIT_MODEL) && kind != R_KIND_CREATURE &&
           kind != R_KIND_SHADOW && kind != R_KIND_HANDS;
}

void *render_record_pack(const RFrame *f, size_t *size) {
    RecordFileHead head;
    size_t fixed = offsetof(RFrame, offsets), vram = VRAM_WORDS * sizeof *f->vram;
    unsigned char *out, *arena;
    r_u32 i, *offsets;

    memcpy(head.magic, record_magic, sizeof head.magic);
    head.frame_size = (r_u32)sizeof(RFrame);
    head.chunk_size = (r_u32)sizeof(RChunk);
    head.chunk_count = head.used = 0;
    for (i = 0; i < f->chunk_count; i++) {
        const RChunk *c = render_chunk(f, i);

        if (scene_chunk(c)) {
            head.chunk_count++;
            head.used += (r_u32)sizeof *c + ((c->size + 7u) & ~7u);
        }
    }
    *size = sizeof head + fixed + head.chunk_count * sizeof *offsets + head.used + vram;
    out = calloc(1, *size);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, &head, sizeof head);
    memcpy(out + sizeof head, f, fixed);
    arena = out + sizeof head + fixed + head.chunk_count * sizeof *offsets;
    head.chunk_count = head.used = 0;
    for (i = 0; i < f->chunk_count; i++) {
        const RChunk *c = render_chunk(f, i);

        if (scene_chunk(c)) {
            RChunk kept = *c;

            kept.seq = head.chunk_count;
            memcpy(out + sizeof head + fixed + head.chunk_count++ * sizeof *offsets, &head.used, sizeof head.used);
            memcpy(arena + head.used, &kept, sizeof kept);
            memcpy(arena + head.used + sizeof kept, c + 1, c->size);
            head.used += (r_u32)sizeof *c + ((c->size + 7u) & ~7u);
        }
    }
    memcpy(arena + head.used, f->vram_valid ? f->vram : vram_store, vram);
    return out;
}

void render_record_free(RFrame *f) {
    if (f != NULL) {
        free(f->arena);
        free(f->vram);
        free(f->pair_slots);
        free(f->pair_next);
        free(f->pair_rank);
        free(f);
    }
}

RFrame *render_record_unpack(const void *data, size_t size) {
    const unsigned char *p = data;
    size_t fixed = offsetof(RFrame, offsets), vram = VRAM_WORDS * sizeof(unsigned short);
    RecordFileHead head;
    RFrame *f;
    r_u32 i;

    if (size < sizeof head) {
        return NULL;
    }
    memcpy(&head, p, sizeof head);
    if (memcmp(head.magic, record_magic, sizeof head.magic) != 0 || head.frame_size != sizeof(RFrame) ||
            head.chunk_size != sizeof(RChunk) || head.chunk_count > RENDER_RECORD_CHUNKS ||
            head.used > RENDER_RECORD_BYTES ||
            size != sizeof head + fixed + head.chunk_count * sizeof(r_u32) + head.used + vram) {
        return NULL;
    }
    f = calloc(1, sizeof *f);
    if (f == NULL) {
        return NULL;
    }
    p += sizeof head;
    memcpy(f, p, fixed);
    f->vram = NULL; /* (the packed pointer is the other program's) */
    p += fixed;
    memcpy(f->offsets, p, head.chunk_count * sizeof(r_u32));
    p += head.chunk_count * sizeof(r_u32);
    f->arena = malloc(head.used ? head.used : 1);
    f->vram = malloc(vram);
    if (f->arena == NULL || f->vram == NULL) {
        render_record_free(f);
        return NULL;
    }
    memcpy(f->arena, p, head.used);
    memcpy(f->vram, p + head.used, vram);
    f->chunk_count = head.chunk_count;
    f->used = head.used;
    for (i = 0; i < f->chunk_count; i++) {
        if (f->offsets[i] % 8 != 0 || f->offsets[i] > f->used || f->used - f->offsets[i] < sizeof(RChunk) ||
                render_chunk(f, i)->size > f->used - f->offsets[i] - sizeof(RChunk) ||
                render_chunk(f, i)->emitter >= R_EMIT_COUNT) {
            render_record_free(f);
            return NULL;
        }
    }
    /* a picture of its own: drawn from a clear, nothing moving, its own textures */
    f->base = R_BASE_CLEAR;
    f->clip_empty = 0;
    f->front_end = 0;
    f->message_dim = 0;
    f->wide_page = 0;
    f->page_words = 0;
    f->entry_fade_dark = -1;
    f->dropped = 0;
    f->vram_valid = 1;
    f->vram_serial = ++vram_serial;
    return f;
}

/* ---- seamless doors (docs/SEAMLESS.md) ------------------------------------------------------------ */

#define SCENES 5 /* the kept records' (latest, previous, before), the next one's, and one more as he walks through */
static RFrame *other_ring[RING]; /* the other area's game's records */
static RFrame *scenes[SCENES];
static r_u32 scene_number[SCENES];
static r_u32 scene_count;

/* the recording's whole state but the ring (and what the saved screen holds: no menu opens behind a door) */
#define RECORDING(X)                                                                                                   \
    X(pend_base) X(pend_rgb) X(pend_rect) X(pend_clip_empty) X(pend_cleared) X(draw_mode) X(areas) X(area_count)      \
    X(tex_gen) X(range_lo) X(range_hi) X(range_hands) X(range_count) X(ranges_sorted) X(link_ot0) X(link_ot2_lo)      \
    X(link_ot2_hi) X(walk_pending) X(walk_reopened) X(building) X(hud_records) X(hud_count) X(latest) X(previous) X(before) \
    X(closed_count) X(need_stamp) X(screen_w) X(screen_h) X(proj) X(disp_x) X(disp_y) X(disp_w) X(disp_h)             \
    X(disp_rgb24) X(draw_ofs_x) X(draw_ofs_y) X(shown_index) X(shown_valid) X(saved_id) X(saved_ptr) X(saved_lost)    \
    X(seam_now)
typedef struct {
#define X(v) __typeof__(v) v;
    RECORDING(X)
#undef X
} Recording;
static Recording other_recording, backup_recording;
static RFrame *backup_frame;

static void recording_keep(Recording *r) {
#define X(v) memcpy(&r->v, &v, sizeof v);
    RECORDING(X)
#undef X
}

static void recording_put(const Recording *r) {
#define X(v) memcpy(&v, &r->v, sizeof v);
    RECORDING(X)
#undef X
}

/* to holds what from holds */
static void frame_copy(RFrame *to, const RFrame *from) {
    unsigned char *arena = to->arena;
    unsigned short *vram = to->vram;
    r_u32 *slots = to->pair_slots, *next = to->pair_next, cap = to->pair_cap;
    r_u16 *rank = to->pair_rank;

    memcpy(to, from, offsetof(RFrame, offsets));
    memcpy(to->offsets, from->offsets, from->chunk_count * sizeof from->offsets[0]);
    memcpy(arena, from->arena, from->used);
    to->mouse_yaw = from->mouse_yaw;
    to->mouse_pitch = from->mouse_pitch;
    to->texanim_count = from->texanim_count;
    memcpy(to->texanim, from->texanim, sizeof to->texanim);
    to->seam = from->seam;
    to->flight = from->flight;
    to->arena = arena;
    to->vram = vram;
    to->pair_slots = slots;
    to->pair_next = next;
    to->pair_rank = rank;
    to->pair_cap = cap;
    to->pair_built = 0;
    if (from->vram_valid) {
        memcpy(to->vram, from->vram, VRAM_WORDS * sizeof *to->vram);
    }
}

void render_records_swap(void) {
    Recording mine;
    int i;

    if (ring[0] == NULL) {
        return;
    }
    recording_keep(&mine);
    recording_put(&other_recording);
    other_recording = mine;
    for (i = 0; i < RING; i++) {
        RFrame *f = ring[i];

        ring[i] = other_ring[i];
        other_ring[i] = f;
    }
}

void render_records_fork(void) {
    int i;

    if (ring[0] == NULL) {
        return;
    }
    if (other_ring[0] == NULL) {
        for (i = 0; i < RING; i++) {
            other_ring[i] = frame_new();
        }
        backup_frame = frame_new();
    }
    if (building >= 0) {
        frame_copy(other_ring[building], ring[building]);
    }
    recording_keep(&other_recording);
    render_records_swap();
    latest = previous = before = -1;
}

void render_records_backup(int back) {
    if (ring[0] == NULL) {
        return;
    }
    if (back) {
        recording_put(&backup_recording);
        latest = previous = before = -1;
        if (building >= 0) {
            frame_copy(ring[building], backup_frame);
        }
    } else {
        recording_keep(&backup_recording);
        if (building >= 0) {
            frame_copy(backup_frame, ring[building]);
        }
    }
}

void render_records_hold(void) {
    if (ring[0] != NULL) {
        keep_vram(latest >= 0 ? ring[latest] : NULL);
        keep_vram(previous >= 0 ? ring[previous] : NULL);
    }
}

void render_records_take(void) {
    const Recording *o = &other_recording;

    if (ring[0] == NULL) {
        return;
    }
    latest = previous = before = -1;
    if (o->latest >= 0) {
        latest = free_slot();
        frame_copy(ring[latest], other_ring[o->latest]);
    }
    if (o->previous >= 0) {
        previous = free_slot();
        frame_copy(ring[previous], other_ring[o->previous]);
    }
    if (o->before >= 0) {
        before = free_slot();
        frame_copy(ring[before], other_ring[o->before]);
    }
    closed_count = o->closed_count;
    need_stamp = o->need_stamp;
    shown_valid = 0;
    if (building >= 0) {
        ring[building]->index = closed_count;
    }
}

r_u32 render_seam_keep(void) {
    const RFrame *f = latest >= 0 ? ring[latest] : NULL;
    RCamera cam;
    int i;

    if (f == NULL || !render_camera_of(f, &cam)) {
        return 0;
    }
    scene_count++;
    i = (int)(scene_count % SCENES);
    if (scenes[i] == NULL) {
        scenes[i] = frame_new();
    }
    frame_copy(scenes[i], f);
    if (!f->vram_valid) {
        memcpy(scenes[i]->vram, vram_store, VRAM_WORDS * sizeof *scenes[i]->vram);
    }
    scenes[i]->vram_valid = 1;
    scenes[i]->vram_serial = scene_count;
    scene_number[i] = scene_count;
    return scene_count;
}

const struct RFrameTag *render_seam_scene_(r_u32 n) {
    int i = (int)(n % SCENES);

    return n != 0 && scenes[i] != NULL && scene_number[i] == n ? (const void *)scenes[i] : NULL;
}

void render_seam_show(const RSeamSide *here, const RSeamSide *there) {
    memset(&seam_now, 0, sizeof seam_now);
    if (here != NULL) {
        seam_now.on = 1;
        seam_now.here = *here;
        seam_now.there = *there;
    }
}

static r_u32 seam_guests[4];

void render_seam_guests(const r_u32 *slots) {
    int i;

    for (i = 0; i < 4; i++) {
        seam_guests[i] = slots != NULL ? slots[i] : 0;
    }
}

void render_seam_scenes(r_u32 scene, r_u32 own_before) {
    memcpy(seam_now.guests, seam_guests, sizeof seam_now.guests);
    seam_now.scene = scene;
    seam_now.own_before = own_before;
}

void render_records_stamp(uint64_t now_ns) {
    if (!need_stamp) {
        return;
    }
    need_stamp = 0;
    if (latest >= 0 && ring[latest]->tick_ns == 0) {
        now_ns += (uint64_t)(ring[latest]->late * (double)RENDER_VBLANK_NS + 0.5);
        ring[latest]->tick_ns = now_ns ? now_ns : 1;
    }
}

float render_tick_factor(uint64_t prev_ns, uint64_t latest_ns, uint64_t now_ns, uint64_t max_gap_ns) {
    double t;

    if (prev_ns == 0 || latest_ns == 0 || latest_ns <= prev_ns || latest_ns - prev_ns > max_gap_ns) {
        return 1.0f;
    }
    if (now_ns <= latest_ns) {
        return 0.0f;
    }
    t = (double)(now_ns - latest_ns) / (double)(latest_ns - prev_ns);
    return t > 1.0 ? 1.0f : (float)t;
}

static r_u32 pair_hash(int emitter, RId id) {
    uint64_t h = (id ^ ((uint64_t)emitter << 48)) * 0x9e3779b97f4a7c15ull;

    return (r_u32)(h ^ (h >> 32));
}

/* builds the pairing table of `f` (host side, once per record) */
static int pair_build(RFrame *f) {
    r_u32 i, mask, cap = 1024;

    if (f->pair_built) {
        return 1;
    }
    while (cap < f->chunk_count * 2) {
        cap *= 2;
    }
    if (cap > f->pair_cap) {
        free(f->pair_slots);
        f->pair_slots = malloc(cap * sizeof *f->pair_slots);
        if (f->pair_slots == NULL) {
            f->pair_cap = 0;
            return 0;
        }
        f->pair_cap = cap;
    }
    if (f->pair_next == NULL) {
        f->pair_next = malloc(RENDER_RECORD_CHUNKS * sizeof *f->pair_next);
        f->pair_rank = malloc(RENDER_RECORD_CHUNKS * sizeof *f->pair_rank);
        if (f->pair_next == NULL || f->pair_rank == NULL) {
            free(f->pair_next);
            free(f->pair_rank);
            f->pair_next = NULL;
            f->pair_rank = NULL;
            return 0;
        }
    }
    memset(f->pair_slots, 0xff, f->pair_cap * sizeof *f->pair_slots);
    mask = f->pair_cap - 1;
    for (i = 0; i < f->chunk_count; i++) {
        const RChunk *c = render_chunk(f, i);
        r_u32 s;

        f->pair_next[i] = 0xffffffffu;
        f->pair_rank[i] = 0;
        if (c->id == 0) {
            continue;
        }
        for (s = pair_hash(c->emitter, c->id) & mask; f->pair_slots[s] != 0xffffffffu; s = (s + 1) & mask) {
            const RChunk *o = render_chunk(f, f->pair_slots[s]);

            if (o->id == c->id && o->emitter == c->emitter) {
                break;
            }
        }
        if (f->pair_slots[s] == 0xffffffffu) {
            f->pair_slots[s] = i; /* the first with this identity */
        } else {
            /* a repeated identity (M2h): chained after the others, in order */
            r_u32 j = f->pair_slots[s];

            while (f->pair_next[j] != 0xffffffffu) {
                j = f->pair_next[j];
            }
            f->pair_next[j] = i;
            f->pair_rank[i] = (r_u16)(f->pair_rank[j] + 1);
        }
    }
    f->pair_built = 1;
    return 1;
}

const RChunk *render_find_pair_nth(const RFrame *cf, int emitter, RId id, int nth) {
    RFrame *f = (RFrame *)cf;
    r_u32 i, mask;

    if (f == NULL || id == 0 || !pair_build(f)) {
        return NULL;
    }
    mask = f->pair_cap - 1;
    for (i = pair_hash(emitter, id) & mask; f->pair_slots[i] != 0xffffffffu; i = (i + 1) & mask) {
        r_u32 j = f->pair_slots[i];
        const RChunk *c = render_chunk(f, j);

        if (c->id == id && c->emitter == emitter) {
            while (nth-- > 0) {
                j = f->pair_next[j];
                if (j == 0xffffffffu) {
                    return NULL;
                }
            }
            return render_chunk(f, j);
        }
    }
    return NULL;
}

const RChunk *render_find_pair(const RFrame *f, int emitter, RId id) {
    return render_find_pair_nth(f, emitter, id, 0);
}

int render_chunk_rank(const RFrame *cf, r_u32 i) {
    RFrame *f = (RFrame *)cf;

    if (f == NULL || i >= f->chunk_count || !pair_build(f)) {
        return 0;
    }
    return f->pair_rank[i];
}
