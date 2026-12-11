/*
 * The native renderer's GPU backend interface (port/render). Host code.
 *
 * The renderer core (records, ordering, batching) is API-neutral: it hands the backend one vertex
 * array per picture, cut into batches that differ only in fixed-function state (blend, depth,
 * pass). Two backends implement it: OpenGL 3.3 core / OpenGL ES 3.0 (render_gl.c, the default) and Vulkan 1.1
 * (port/render/vk/, render_vk.h, docs/VULKAN.md); the settings' gpu picks one (port/platform/display.h).
 */
#ifndef PORT_RENDER_BACKEND_H
#define PORT_RENDER_BACKEND_H

#include <port/render_record.h>
#include "vram_store.h"

/* render targets: 0 the picture, 1 the comparison's, 2.. the saved screens' (render.c) */
#define RENDER_TARGETS 6

/* one vertex as the GPU sees it: 36 bytes */
typedef struct {
    float x, y, z;
    float u, v;
    r_u8 r, g, b, a;
    r_u16 tpage, clut;
    r_u16 flags; /* RGV_* */
    r_u16 pad;
    r_u8 uv_min[2], uv_max[2]; /* the primitive's texel rectangle (its corners' UVs): filtering stays inside */
} RGpuVertex;

/* RGpuVertex.flags */
enum {
    RGV_VIEW = 1 << 0,       /* R_SPACE_VIEW: project with RUniforms.proj */
    RGV_TEXTURED = 1 << 1,
    RGV_RAW = 1 << 2,
    RGV_SEMI = 1 << 3,
    RGV_ABR_SHIFT = 4,       /* bits 4-5: the semi-transparency mode */
    RGV_DITHER = 1 << 6,     /* gouraud or texture-blended: the PS1 dithers it (PS1 look) */
    RGV_FOG = 1 << 7,        /* R_PRIM_FOG: the depth cue and tint per pixel (RUniforms.fog; modern) */
    RGV_NEAREST = 1 << 8,    /* R_PRIM_2D: nearest whatever RUniforms.filter says (the 2D filter) */
    RGV_BILINEAR = 1 << 9,   /* R_PRIM_2D: bilinear */
    RGV_ANCHOR_SHIFT = 10,   /* bits 10-11, R_SPACE_SCREEN in a widescreen picture (M2g): 0 centred with the
                                3D, 1 the left edge, 2 the right edge, 3 stretched across the width */
    RGV_GHOST = 1 << 12,     /* R_PRIM_GHOST: 65% opaque whatever STP says (the shader's alpha; modern) */
};

/* fixed-function state of a batch */
enum {
    RB_BLEND_OFF = 0,        /* opaque */
    RB_BLEND_HALF,           /* mode 0, B/2 + F/2: SRC_ALPHA, ONE_MINUS_SRC_ALPHA (alpha 0.5 where STP) */
    RB_BLEND_ADD,            /* modes 1 and 3, B + F (F/4): ONE, ONE_MINUS_SRC_ALPHA (alpha 0 where STP) */
    RB_BLEND_SUB,            /* mode 2's STP part, B - F: REVERSE_SUBTRACT, ONE, ONE */
};
enum {
    RB_PASS_ALL = 0,         /* every fragment (STP decides the alpha) */
    RB_PASS_OPAQUE_TEXELS,   /* only texels without STP (mode 2, first pass) */
    RB_PASS_SEMI_TEXELS,     /* only STP texels, or untextured (mode 2, second pass) */
};

typedef struct {
    int first, count;        /* vertices (triangles: count is a multiple of 3) */
    r_u8 blend;              /* RB_BLEND_* */
    r_u8 depth_test, depth_write;
    r_u8 pass;               /* RB_PASS_* */
} RBatch;

/* texture filtering in the indexed-texture shader */
enum {
    RF_NEAREST = 0,
    RF_BILINEAR = 1,
    RF_3POINT = 2,           /* M2g: the N64's three-tap filter (3D) */
    RF_SHARP = 3,            /* sharp bilinear: pictures shown from VRAM (M2g: integer-scaled texels, blended
                                only at their edges) and the 3D (texture sharpness: each texel flat, blended
                                with its neighbour across the last pixel of its edge) */
    RF_BICUBIC = 4,          /* texture sharpness: Catmull-Rom (3D) */
};

/* lighting (docs/M2_LIGHTING.md): the look pass. When `on`, the 3D layers are drawn into a 10-bit-a-channel
 * target (multisampled or not), ambient occlusion is applied to the scene before the hands, and the resolved 3D
 * goes through one full-screen pass (the darkness curve, the vignette, the grain, the dither) into the picture
 * before the 2D */
typedef struct {
    int on;
    int dither;               /* triangular noise of one 8-bit step before the picture's 8 bits */
    float darkness;           /* 0..1: the toe curve's strength */
    float ssao;               /* 0..1: ambient occlusion's strength (0: no occlusion pass) */
    float vignette;           /* 0..1 */
    float grain;              /* 0..1 */
    unsigned int seed;        /* the grain's frame (the picture's number) */
} RLook;

typedef struct {
    float screen_w, screen_h; /* the logical screen (320x240 or 640x240) */
    RProjection proj;
    float hands_h;            /* the H R_LAYER_HANDS is drawn with: the game's own, not scaled by `fov` (the hands
                                 model is open past the original view); 0: proj.h */
    int ps1_look;             /* snap to the logical pixel grid, affine texturing, 15-bit colour, dither */
    int filter;               /* RF_* for textured faces */
    int aniso;                /* texture AA: the most filtered samples over a 3D pixel's footprint (0, 1: off) */
    float soft;               /* RF_SHARP's blend across a texel's edge, in texels: 0 one pixel (crispest) .. 1
                                 (bilinear) */
    float near_z, far_z;      /* the depth range of R_SPACE_VIEW (GTE units) */
    RFog fog;                 /* R_PRIM_FOG's depth cue (far_z already scaled by the draw distance) */
    float wide;               /* M2g: the picture's width over a 4:3 one's (Hor+); 0 or 1: 4:3 */
    int view;                 /* lighting: RENDER_DEBUG_LIGHTING (1: light and depth cue only) / ALBEDO (2: textures
                                 only); 0: the picture */
    /* lighting (docs/M2_LIGHTING.md); all off in the PS1 look */
    int deband;               /* filters sharp and nearest: dark low-contrast texel steps blended smoothly */
    int fog_radial;           /* R_PRIM_FOG's depth cue from the distance to the eye instead of camera z */
    RLook look;               /* the 3D's look pass (render_draw_out_ms) */
} RUniforms;

/* RenderBackend.vram_rect's flags (M2f) */
enum { R_VRAM_RECT_24 = 1, R_VRAM_RECT_BILINEAR = 2, R_VRAM_RECT_SHARP = 4 /* M2g: sharp bilinear */ };

typedef struct RenderBackend {
    const char *name;
    /* on the current context (es: OpenGL ES 3.0); 0: ready */
    int (*init)(int es);
    void (*shutdown)(void);
    /* copies these rectangles of the VRAM store into the GPU's mirror */
    void (*upload_vram)(const unsigned short *vram, const VramRect *rects, int n);
    /* binds render target `slot` (0: the picture, 1: the comparison's 1x target; 2..RENDER_TARGETS-1: the
     * saved screens'), sized w x h (reallocated, and cleared, when it changes), cleared to rgb (NULL:
     * the colour is kept, the picture is drawn over the last one) and depth; 0: ready */
    int (*begin)(int slot, int w, int h, const float clear_rgb[3]);
    /* M2e frame operations, into the bound target: target `src`'s picture over the whole target
     * (scaled when the sizes differ), and the VRAM rectangle (x, y, w, h) as 15-bit colour over it
     * (a picture the game put into the frame buffer); M2f: `flags` R_VRAM_RECT_24 (a 24-bit display, the movies:
     * x in halfwords, w in pixels of 3 bytes) and R_VRAM_RECT_BILINEAR (filtered when scaled; else nearest) */
    void (*blit)(int src);
    void (*vram_rect)(int x, int y, int w, int h, int flags);
    void (*clear_depth)(void);
    /* M2g: drawing into the bound target from now on goes to its columns x .. x + w - 1 (the 4:3 box of a
     * pillarboxed picture), cleared to rgb first unless NULL; w <= 0: the whole target again */
    void (*view)(int x, int w, const float clear_rgb[3]);
    /* M2g: the 3D into a multisampled target with `samples` samples (shared, at least the bound target's
     * size): its colour starts as clear_rgb, or (NULL) as the bound target's picture; depth cleared.
     * ms_resolve resolves it into the bound target, which is bound again. 0: begun (-1: not available, the
     * caller draws into the target itself) */
    int (*ms_begin)(int samples, const float clear_rgb[3]);
    void (*ms_resolve)(void);
    /* lighting: as ms_begin, but into the look pass's 10-bit target (samples 0 or 1: not multisampled); 0: begun
     * (-1: not available, the caller draws as before). look_scene: the scene is drawn (ambient occlusion, before
     * the 2D under the hands and the hands). look_resolve: resolves it and draws it through the look pass into the
     * bound target */
    int (*look_begin)(int samples, const float clear_rgb[3]);
    void (*look_scene)(const RUniforms *u);
    void (*look_resolve)(const RUniforms *u);
    void (*draw)(const RGpuVertex *v, int nverts, const RBatch *batches, int nbatches, const RUniforms *u);
    /* the whole VRAM as 15-bit colour over the target (the --render-debug vram view) */
    void (*vram_view)(void);
    /* target `slot` as RGBA8 rows, top row first, into out (at most max_bytes); 0: done */
    int (*read_rgba)(int slot, unsigned char *out, int max_bytes, int *w, int *h);
    /* draws target slot 0 into framebuffer `fbo` (0: the window) at (x, y, w, h) of a target
     * full_w x full_h (cleared black first), filtered (nearest when `nearest`; M2g: a box filter when the
     * target is an integer multiple of w x h, supersampling), then the overlay (RGBA8, top row first, its
     * alpha blended) over the rectangle's middle ow_x .. ow_x + ow_w - 1 (its 4:3 part) when not NULL */
    void (*present)(unsigned int fbo, int full_w, int full_h, int x, int y, int w, int h, int nearest,
        const unsigned char *overlay, int overlay_w, int overlay_h, int ov_x, int ov_w);
    /* M2g: waits until the GPU has done everything asked (ST_RENDER_STATS' picture times) */
    void (*finish)(void);
} RenderBackend;

extern const RenderBackend render_backend_gl;

#endif
