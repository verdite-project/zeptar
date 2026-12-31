/*
 * The native renderer's frame records (M2, port/render; docs/M2_CORE.md is the guide).
 *
 * The game's drawers keep running unchanged; at hook points (KF_PORT_HOOK in the decomp, or
 * LIBGPU) the port copies what they were given into a per-tick FRAME RECORD. The record is plain
 * data owned by the host: the game never reads it, it is never in a save state, and the renderer
 * draws from it as many times as it likes (in-between pictures, comparisons).
 *
 * A record is a list of CHUNKS. Each chunk belongs to one EMITTER (an entry of RenderEmitterId:
 * the code that knows how to turn that chunk into drawable primitives), carries a stable IDENTITY
 * (RId: what in the game it is, for pairing the same thing across two ticks) and an
 * emitter-defined payload. Later phases add emitters (world blocks, model parts, 2D items, frame
 * ops); this file and port/render/render_emitters.c are where they are listed.
 *
 * Safe to include from game-side code: no host headers, no `long` (game code is compiled with
 * long as int on Linux).
 */
#ifndef PORT_RENDER_RECORD_H
#define PORT_RENDER_RECORD_H

#ifdef __cplusplus
extern "C" {
#endif

/* 64 bits whatever `long` is: the game's units are compiled with -Dlong=int on Linux */
typedef unsigned int r_u64 __attribute__((mode(DI)));
typedef unsigned int r_u32;
typedef unsigned short r_u16;
typedef unsigned char r_u8;

/* ---- identity --------------------------------------------------------------------------------
 * What a chunk is in the game, stable from one tick to the next while it is the same thing:
 * kind (below), slot (the owner's index in its table), model (the model slot drawn) and part
 * (part or node index, or a face group). Two chunks of consecutive records with the same emitter
 * and the same RId are the same thing, moved (docs/M2_RENDERER_PLAN.md 2.2 "Identity"). 0: none
 * (never paired). */
typedef r_u64 RId;
enum {
    R_KIND_NONE = 0,
    R_KIND_TEST,       /* synthetic records (tests) */
    R_KIND_DEBUG,      /* the renderer's own debug items */
    R_KIND_WORLD,      /* M2c: map blocks (slot: block index) */
    R_KIND_CREATURE,   /* M2d: vis_table_a.entries, 64 slots */
    R_KIND_SHADOW,     /* M2d: a creature's shadow (slot: the creature's) */
    R_KIND_OBJECT,     /* M2d: AreaObjects, 240 */
    R_KIND_ITEM,       /* M2d: ground items */
    R_KIND_EFFECT,     /* M2d: effects.slots, 128 */
    R_KIND_PLACEMENT,  /* M2d: placement objects */
    R_KIND_HANDS,      /* M2d: the first-person weapon (slot 0) and shield (slot 1) */
    R_KIND_UI,         /* M2e: 2D items (slot: the helper, part: its sequence in the tick) */
    R_KIND_FRAME,      /* M2e: frame ops */
    R_KIND_FRONTEND,   /* M2f: DrawPrim items, movie frames */
    R_KIND_COUNT
};
#define R_ID(kind, slot, model, part)                                                              \
    ((RId)(kind) << 56 | (RId)((slot) & 0xffff) << 32 | (RId)((model) & 0xffff) << 16 | (RId)((part) & 0xffff))
#define R_ID_KIND(id) ((int)((id) >> 56))
#define R_ID_SLOT(id) ((int)(((id) >> 32) & 0xffff))
#define R_ID_MODEL(id) ((int)(((id) >> 16) & 0xffff))
#define R_ID_PART(id) ((int)((id) & 0xffff))

/* ---- draw paths --------------------------------------------------------------------------------
 * The classes of the census (tools/draw-census) and of the plan's phases. --draw-only filters by
 * path in both renderers, so a path can be compared alone (docs/M2_CORE.md "Comparison"). */
enum {
    R_PATH_WORLD = 0,  /* M2c */
    R_PATH_MODEL,      /* M2d: creatures, shadows, objects, items, hands */
    R_PATH_EFFECT,     /* M2d: effects and placements */
    R_PATH_2D,         /* M2e: text, HUD, windows, menus, fades */
    R_PATH_FRONTEND,   /* M2f: STR/TITLE/OPTXT/END DrawPrim, movies */
    R_PATH_OTHER,      /* the oracle's primitives no class claims (census "static", unattributed) */
    R_PATH_DEBUG,      /* the renderer's own (never in the oracle) */
    R_PATH_TEST,       /* synthetic records */
    R_PATH_COUNT
};
#define R_PATH_BIT(p) (1u << (p))
#define R_PATH_ALL 0xffffffffu

/* ---- emitters ----------------------------------------------------------------------------------
 * One per kind of chunk payload. The table that maps each to its code is
 * port/render/render_emitters.c; a phase adds its enum value here and its row there. */
typedef enum {
    R_EMIT_PRIM = 0,   /* M2b: one ready primitive (RPrim below): tests, debug, and any phase whose
                          items need no per-picture work */
    R_EMIT_WORLD,      /* M2c: the map blocks of one tick (port/render_world.h; port/render/render_world.c) */
    R_EMIT_MODEL,      /* M2d: one model part (port/render_model.h; port/render/render_model.c) */
    R_EMIT_2D,         /* M2e: the 2D primitives of one ordering-table walk (port/render/render_2d.c) */
    R_EMIT_POINTS,     /* small squares in the world (port/render_points.h; port/render/render_points.c) */
    R_EMIT_SKELETON,   /* a skeletal model's joints, before its parts (port/render_skeleton.h) */
    R_EMIT_COUNT
} RenderEmitterId;

/* ---- primitives --------------------------------------------------------------------------------
 * What emitters produce for drawing (and what an R_EMIT_PRIM chunk holds): a triangle or a quad
 * (vertices 0,1,2 and 1,2,3, the PS1's order), in one of two spaces:
 *  - R_SPACE_SCREEN: x, y in the drawing environment's logical pixels (320x240, or 640x240 on the
 *    high-resolution menu pages: the record's screen_w/h), z unused;
 *  - R_SPACE_VIEW: camera space in GTE units (x right, y down, z forward, the GTE's own axes after
 *    the rotation and translation), projected by the GPU as the GTE does: sx = ofs_x + H * x / z
 *    (the record's RProjection). Vertices behind the near plane are clipped, not dropped.
 * Colours are the PS1's: 0x80 is 1.0 for textured (modulated) primitives, so (texel * c) >> 7. */
enum {
    R_SPACE_SCREEN = 0,
    R_SPACE_VIEW = 1,
};
/* layers, drawn in this order (docs/M2_RENDERER_PLAN.md 2.5) */
enum {
    R_LAYER_SCENE = 0, /* world, models, effects: opaque faces with depth, then semi faces in OT order */
    R_LAYER_UNDER_HANDS, /* 2D the PS1 draws after the scene but before the hands (an OT entry above 0), no depth */
    R_LAYER_HANDS,     /* the first-person models: depth cleared first, same rules */
    R_LAYER_2D,        /* 2D, in the PS1's order, no depth */
    R_LAYER_OVERLAY,   /* the renderer's own (debug views); the OSD is drawn after everything */
    R_LAYER_COUNT
};
/* flags */
enum {
    R_PRIM_QUAD = 1 << 0,       /* 4 vertices, else 3 */
    R_PRIM_TEXTURED = 1 << 1,   /* sampled from VRAM through tpage/clut */
    R_PRIM_RAW = 1 << 2,        /* textured without modulation (the PS1's "raw texture" bit) */
    R_PRIM_GOURAUD = 1 << 3,    /* per-vertex colour (else vertex 0's): also decides PS1 dithering */
    R_PRIM_SEMI = 1 << 4,       /* semi-transparent: abr is the mode; textured: only where STP is set */
    R_PRIM_IMMEDIATE = 1 << 5,  /* drawn in call order (DrawPrim), not the OT's reverse insertion */
    R_PRIM_NO_DEPTH = 1 << 6,   /* (scene layers) neither test nor write depth */
    R_PRIM_FOG = 1 << 7,        /* (R_SPACE_VIEW, modern) the record's depth cue (RFog) per pixel from the
                                   camera z, then its tint: the colours are the lit ones, before the cue */
    R_PRIM_NO_DITHER = 1 << 8,  /* the PS1 look does not dither it (E1h's dither bit off, or a rectangle) */
    R_PRIM_2D = 1 << 9,         /* sampled nearest, not with the 3D filter */
    R_PRIM_GHOST = 1 << 10,     /* (modern) semi-transparent whatever the texel's STP bit, unlit (the first-person shield) */
    R_PRIM_WHOLE = 1 << 12,     /* (modern) a seamless door's plane does not cut it (its leaf) */
    R_PRIM_NO_AO = 1 << 11,     /* (modern, scene layer) drawn after the ambient occlusion: neither casts nor takes it
                                   (ground items, also while a pick-up holds one) */
    R_PRIM_BACK = 1 << 13,      /* (scene layer) what the PS1 has at the back of the OT (versus mode's arena, the flames
                                   behind it, the shadows on its floor): drawn before the rest in the OT's order, no depth */
};

/* M2g: where a screen-space primitive sits in a picture wider than 4:3 (Hor+: the 3D widens, the 4:3
 * screen sits in its middle). AUTO: centred with the 3D, or stretched to the whole width when it covers
 * the screen's (fades, tints, flashes); LEFT/RIGHT: kept at that edge of the wide picture (the HUD's
 * records, docs/M2_RENDERER_PLAN.md 2.7); CENTRE: centred, never stretched; STRETCH: across the width */
enum {
    R_ANCHOR_AUTO = 0,
    R_ANCHOR_LEFT,
    R_ANCHOR_RIGHT,
    R_ANCHOR_CENTRE,
    R_ANCHOR_STRETCH,
};

typedef struct {
    float x, y, z;
    float u, v;            /* texel coordinates within the page, 0..255 */
    r_u8 r, g, b, a;       /* a unused (0) */
} RVertex;

typedef struct {
    r_u16 flags;           /* R_PRIM_* */
    r_u8 space;            /* R_SPACE_* */
    r_u8 layer;            /* R_LAYER_* */
    r_u8 abr;              /* semi-transparency mode 0..3 (B/2+F/2, B+F, B-F, B+F/4) */
    r_u8 path;             /* R_PATH_* (set by the pipeline from the chunk's emitter if 0xff) */
    r_u16 tpage;           /* the PS1 texpage halfword: bits 0-3 x/64, 4 y/256, 7-8 depth (0 4-bit,
                              1 8-bit, 2 15-bit); bits 5-6 (its ABR) are not used, abr is */
    r_u16 clut;            /* the PS1 CLUT halfword: x/16 in bits 0-5, y in bits 6-14 */
    r_u8 anchor;           /* M2g, R_SPACE_SCREEN in a widescreen picture: R_ANCHOR_* (0: automatic) */
    r_u8 pad;              /* (R_PRIM_WHOLE) RModelPart.fade; (R_PRIM_2D) what is left of the HUD as
                              it fades, 1..254 of 255, 0 all of it (render_2d.c) */
    int ot_key;            /* the game's OT index: higher is drawn first (farther) */
    RVertex v[4];
} RPrim;

/* the GTE's projection for R_SPACE_VIEW (per record: the game sets it with SetGeomScreen /
 * SetGeomOffset; the world hooks fill it) */
typedef struct {
    float h;               /* projection plane distance (300 in play) */
    float ofs_x, ofs_y;    /* the screen centre in logical pixels (160,120) */
} RProjection;

/* the depth cue of R_PRIM_FOG primitives (per record; the world hook fills it from the drawers'
 * inputs). Retail's formula (src/game/world/world_draw_near.c, world_project_parts, then the GTE's
 * DPCS): p = (z - near) * 4096 / (far - near), at least 0 and not capped above, and the colour is
 * c + p * (far_rgb - c) / 4096, each channel clamped to 0..255; then the tint (the near drawers'
 * world_*_tint_a/b). docs/M2_WORLD.md */
typedef struct {
    int on;                /* 0: no depth cue this record */
    float near_z, far_z;   /* camera z where p is 0 and 4096 (near == far: p is 0) */
    float rgb[3];          /* the far colour, 0..255 */
    int tint;              /* 0 none, 1 MESH_TINT_A (r = 3b, g = 2b, b <= 85), 2 MESH_TINT_B (b = g = 3r, r <= 85) */
} RFog;

/* ---- recording (callable from game-side hooks) -----------------------------------------------
 * Between port_hook_frame_begin and port_hook_frame_draw (the decomp's gfx_begin_frame and
 * gfx_draw_ot) a record is open. render_rec_alloc appends a chunk and returns its payload
 * (8-byte aligned, uninitialised), or NULL when no record is open or the record is full (the
 * chunk is dropped and counted). Hooks must do the same work whatever renderer is selected (they
 * run on the game's stack; see docs/M2_CORE.md "Hooks"), so they always record. */
void *render_rec_alloc(RenderEmitterId emitter, RId id, r_u32 size);
/* an R_EMIT_PRIM chunk holding a copy of *p (path 0xff: from the emitter) */
void render_rec_prim(RId id, const RPrim *p);
/* the record's view: logical screen size and projection (default 320x240, H 300 at 160,120) */
void render_rec_screen(int w, int h);
void render_rec_projection(const RProjection *p);
/* the record's depth cue (RFog; off at frame_begin) */
void render_rec_fog(const RFog *f);
/* a monotonically increasing number per chunk in the open record (insertion order) */
r_u32 render_rec_seq(void);

/* M2e: the 3D drawers' packets. The packets the world and model drawers write lie between the packet
 * cursor at their entry hook and the drawer's cursor after its faces (the scratchpad's prim); the
 * ordering-table walk (render_rec_ot) skips them (they are recorded as world and model chunks) and
 * records every other primitive as 2D. `hands`: the first-person models (linked into the OT through
 * ot2). Reset when a record opens. */
void render_rec_3d_begin(const void *cursor, int hands);
void render_rec_3d_end(const void *cursor);
/* M2g: the HUD's sprite records as the tick drew them (hud_sprites: `count` records of 20 bytes, the
 * decomp's StHudSprite). The ordering-table walk matches the HUD's primitives against them and anchors
 * them to the left or right edge of a widescreen picture. Called by the world hook every tick. */
void render_rec_hud(const void *records, int count);
/* Versus mode's fight (VS.EXE, game/units/vs/vs_render.c): its frames are records as ST.EXE's are, from the first of
 * these to the walk of the table `ot` (its entry 0) after the second */
void render_rec_vs_begin(void);
void render_rec_vs_end(const void *ot);
/* The message dim (docs/M2_2D.md "The message dim"): the tick shows an inscription's text (talk_show_message:
 * talk_overlay_mode 2, the card fading in, shown or fading out). Retail keeps the screen dimmed behind a spoken
 * line's card (mode 0) but not behind an inscription's; the native renderer adds the same dim in
 * modern. Called by the world hook every tick (0 at frame_begin). */
void render_rec_message_dim(int on);
/* the open record is a 640-wide page laid out for the whole widescreen picture, not the 4:3 box */
void render_rec_wide_page(void);
/* the open record is a page with the port's words on it (port/page_words.h) */
void render_rec_page_words(void);
/* the 640-wide screen's columns the whole picture shows, the 640 in its middle: 640 in a 4:3 picture, 852 in a 16:9 one.
 * As the last picture was shown, so a page that asks each frame follows the window */
int render_page_columns(void);
/* The area entry's blackout (docs/GAMEPLAY.md "No blackout between areas"): the level (0..238) of the black quad
 * area_draw_entry_fade drew this tick, -1 for none. The native renderer leaves that quad out when
 * render_settings.skip_area_blackout is on. Called by the world hook every tick (-1 at frame_begin). */
void render_rec_entry_fade_dark(int level);
/* Smooth texture animation (docs/M2_HIGHFPS.md section 9): the game's texture animation slots after this tick's
 * texanim_update (world_state.texanim: `count` slots of 24 bytes, the decomp's StTexAnim) and the area; the slots
 * active in it are kept in the record, and the native renderer moves the scrolling pages and turns the colour cycles
 * between the ticks. Called by the world hook every tick. */
void render_rec_texanim(const void *slots, int count, int area);

/* The cinematic camera (port/include/port/cinematic.h): the open record's picture is seen from a flight, with the
 * camera as finely as the flight keeps it. Its pictures have no 2D and no hands. Off at frame_begin. */
void render_rec_flight(const void *motion /* PortCinematicMotion */);

/* LIBGPU's observations (port/sdk/gpu.c). The drawing environment (PutDrawEnv: its area, offset,
 * the E1h word it sets and the background clear) and the display area: */
void render_note_draw_env(int clip_x, int clip_y, int clip_w, int clip_h, int ofs_x, int ofs_y, unsigned int e1,
    int isbg, int r, int g, int b);
void render_note_display(int x, int y, int w, int h, int rgb24);
/* AddPrims(ot, p0, p1): gfx_draw_ot links ot2 (p1 .. p0) into the frame's OT entry `ot` */
void render_note_add_prims(const void *ot, const void *p0, const void *p1);
/* DrawOTag(start), before the oracle draws it: the table is walked and its 2D primitives recorded,
 * into the record port_hook_frame_draw just closed, or (a table drawn outside gfx_draw_ot: the
 * loading screen's and fade_screen_to_black's darken) into a record of its own, drawn over the last
 * picture. `stack_here`: an address in the caller's frame (tables can live on the stack). */
void render_rec_ot(const void *start, const void *stack_here);
/* M2f: DrawPrim(p), before the oracle draws it: the front-end programs' primitives (STR, TITLE, OPTXT,
 * END; ST.EXE never calls it), each recorded as 2D into the front end's record (docs/M2_FRONTEND.md) */
void render_rec_draw_prim(const void *p);
/* VRAM transfers (before they happen): kind R_VRAM_LOAD (src: the data), R_VRAM_MOVE (from sx, sy),
 * R_VRAM_CLEAR (sx: the colour, 0xBBGGRR); and StoreImage of a rectangle into `dst`. These make the frame operations (a
 * picture placed in the frame buffer, the saved screen behind the menus) and keep each closed
 * record's textures as they were when it was drawn (docs/M2_2D.md). */
enum { R_VRAM_LOAD = 0, R_VRAM_MOVE, R_VRAM_CLEAR };
void render_note_vram_write(int kind, int x, int y, int w, int h, const void *src, int sx, int sy);
void render_note_store_image(int x, int y, int w, int h, const void *dst);
/* M2f: a transfer into (x, y, w, h) is done (in a front-end program, one into the buffer on display changes
 * the picture shown) */
void render_note_vram_done(int x, int y, int w, int h);

/* the selected renderer, for LIBGPU: whether the oracle should walk ordering tables and draw
 * DrawPrim primitives (oracle and compare modes) */
int render_oracle_draws(void);

#ifdef __cplusplus
}
#endif

#endif
