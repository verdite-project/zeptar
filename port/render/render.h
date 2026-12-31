/*
 * The native renderer (M2), host side: settings and options, the frame records' ring, the
 * record -> draw pipeline, presentation, and the comparison harness. docs/M2_CORE.md is the guide;
 * port/include/port/render_record.h is what game-side hooks call.
 */
#ifndef PORT_RENDER_H
#define PORT_RENDER_H

#include <stddef.h>
#include <stdint.h>

#include <port/cinematic.h>
#include <port/render_record.h>
#include "render_backend.h"

/* ---- settings ------------------------------------------------------------------------------- */

typedef enum {
    RENDER_ORACLE = 0, /* the M1 reference renderer is shown (--renderer oracle: tests, comparisons) */
    RENDER_NATIVE = 1, /* the native renderer is shown (the default); the oracle never walks an OT */
} RenderMode;

/* the graphics API the window and the native renderer use (port/platform/display.h) */
enum {
    RENDER_GPU_UNSET = -1, /* not given: Vulkan with a window, GL headless (render_options_done) */
    RENDER_GPU_GL = 0,     /* OpenGL 3.3 core, or GLES 3.0 */
    RENDER_GPU_VULKAN = 1, /* Vulkan 1.1 (docs/VULKAN.md); GL when it does not start */
};

enum {
    RENDER_DEBUG_NONE = 0,
    RENDER_DEBUG_VRAM, /* the VRAM store, 15-bit, over the picture */
    RENDER_DEBUG_LIGHTING, /* lighting: the 3D's light and depth cue alone, on a mid-grey texture (modern) */
    RENDER_DEBUG_ALBEDO,   /* lighting: the 3D's textures alone, unlit, no depth cue (modern) */
    RENDER_DEBUG_OCCLUSION, /* lighting: the ambient occlusion alone (modern, ssao on) */
};

typedef struct {
    RenderMode mode;
    int scale;            /* internal resolution: 0 the output's size, N: N x 240 (4:3) */
    int ps1_look;         /* the PS1-look switch (docs/M2_RENDERER_PLAN.md 3): 1x, snapped, affine, OT order,
                             15-bit with dither, nearest */
    int filter_3d;        /* RF_*: sharp by default */
    int debug;            /* RENDER_DEBUG_* */
    unsigned int draw_only; /* R_PATH_BIT mask of the paths drawn (both renderers in compare mode) */
    const char *compare_dir; /* --render-compare: oracle vs native at 1x PS1 look, per picture */
    int compare_every;
    double compare_limit; /* the share of pixels allowed over one 5-bit step (default 0.03) */
    const char *settings_path; /* --render-settings FILE: the settings file (default: the data folder's
                                  settings.ini in a session with a window; "none": no file) */
    float draw_distance;  /* scales the depth cue's far term (1: retail; the M2e option plugs in here) */
    /* M2g, picture features (docs/M2_FEATURES.md); the PS1 look turns every one of them off */
    int msaa;             /* samples of the 3D's multisampled target (0 or 1: off; 2, 4, 8), resolved before the 2D */
    int supersample;      /* the picture is drawn at N times the output and box-filtered down (1: off) */
    float aspect;         /* the picture's shape: 0 the window's when wider than 4:3 (Hor+), else this ratio
                             (4/3: no widescreen) */
    int window_w, window_h; /* the window's first size, 0: maximized (headless: the offscreen picture's size, 0: 640x480) */
    int fullscreen;       /* start in (desktop) fullscreen */
    /* M2h, high frame rate (docs/M2_HIGHFPS.md); the PS1 look turns interpolation off (20 fps) */
    int interpolate;      /* in-between pictures interpolated over the game's ticks (1, default) or the newest
                             tick shown as it is (0) */
    int vsync;            /* with a window: wait for the display's refresh at each picture (1, default) */
    int frame_cap;        /* pictures a second at most (0: none: the display's rate with vsync, else uncapped) */
    int display_hz;       /* headless (tests): pictures at this fixed simulated display rate (0: one per frame
                             shown, as before) */
    int slow_picture_ms;  /* tests (--slow-picture): every picture takes this much longer, as on a slow GPU */
    int realtime;         /* headless (timing harness): paced at real time like a window, pictures capped by
                             frame_cap (no vsync offscreen), each finished on the GPU */
    /* the F1 menu's own keys (port/ui/menu.cpp, docs/F1_MENU.md), kept in the same settings file */
    int volume;           /* Master: the sound's volume at the device, 0..100 (100, default); --dump-audio is not
                             changed */
    int music_volume;     /* the sliders under it (port/audio's AUDIO_MUSIC, AUDIO_SFX, AUDIO_VIDEO), 0..100 (100, */
    int sfx_volume;       /* default): the XA music; the SPU's voices; the movies' sound and the spoken lines. */
    int video_volume;     /* Applied in the mix, so --dump-audio has them (docs/AUDIO.md "Volume") */
    int mute_footsteps;   /* the player's own footsteps are not heard (0, default; game/st_footsteps.c; the SPU runs
                             them as ever, left out of the output only) */
    int show_fps;         /* a pictures-a-second counter in the window's top right corner (0, default) */
    int ui_scale;         /* the F1 menu's size in percent, over the display's scaling (100, default) */
    /* texture sharpness (docs/M2_TEXTURES.md); the PS1 look turns it off */
    int texture_aa;       /* the 3D's textures: at most N filtered samples over a pixel's footprint where it
                             covers more than a texel (distant and oblique faces; 1: off) */
    int shield_size;      /* the shield in the first-person view, in percent of its size (100: the PS1's; native, modern) */
    int shield_ghost;     /* the first-person shield drawn see-through, 65% opaque and unlit (0, default; native, modern) */
    /* lighting (docs/M2_LIGHTING.md); the PS1 look turns every one of them off */
    int smooth_shading;   /* the world's flat-lit faces lit per corner from their neighbours' normals where the
                             surface is curved (faceted pillars, caves); creases over 50 degrees stay sharp */
    int texture_deband;   /* filters sharp and nearest: dark, low-contrast texel steps (the shadows painted into
                             the 15-bit textures) blended smoothly; detail and edges stay crisp */
    int fog_radial;       /* the depth cue by the distance from the eye (a sphere of light) instead of camera z */
    int darkness;         /* 0..100: deeper shadows (a toe curve: black stays black, mids and highlights kept) */
    int ssao;             /* 0..100: ambient occlusion on the world (corners, pillar bases); 0: off */
    int vignette;         /* 0..100: darker picture corners */
    int film_grain;       /* 0..100: animated grain */
    int fov;              /* horizontal field of view in degrees, measured at 4:3 (FOV_MIN..FOV_MAX);
                             FOV_DEFAULT keeps the original projection exactly */
    /* gameplay (docs/GAMEPLAY.md); not part of the PS1 look */
    int auto_key;         /* examining a door locked with a key in the bag unlocks it as the item menu would (1,
                             default; game/st_auto_key.c); 0: retail's (use the key from the menu) */
    int fast_menu_loads;  /* a pause-menu page's load is hidden and not paced to real time (1 with a window, 0
                             headless, as retail, unless given; -1 until the options are read; port/sdk/menu_load.c);
                             the game runs every vblank either way */
    int quick_interactions; /* picking up, talking, reading and warping keep the player waiting less, a person says all
                             their lines in one talk, and a line can be skipped (port/quick_interactions.h; 1 with a
                             window, 0 headless; -1 until the options are read) */
    int seamless_doors;   /* a door to another area opens onto it, seen and walked into (docs/SEAMLESS.md; 0,
                             default: the Modern preset turns it on) */
    int run_button;       /* a button to run, as in King's Field II and III (game/st_run.c, docs/GAMEPLAY.md; 0,
                             default, and in every preset) */
    int walk_speed;       /* with run_button: the walk's speed in percent of the game's, 50..100 (80, default); the run goes by it */
    int versus_opponent;  /* versus mode: who player 1 fights, PORT_VERSUS_* (port/versus.h, docs/VERSUS.md; chosen on
                             its setup page; the computer at its normal level, default) */
    int versus_time;      /* versus mode's rounds in seconds (30; 0: no limit) */
    int versus_damage[2]; /* the damage each player's fighter does, percent (100) */
    int versus_2d;        /* 1: a 2D fighting game's controls (game/units/vs/vs_2d.c; 0, default: the game's) */
    int versus_balance;   /* 1: the creatures' hit points and damage evened out (game/units/vs/vs_balance.c; 0, default) */
    int geometry_fixes;   /* native, modern: faces the models lack are added, textures and a stairway mended
                             (docs/GEOMETRY_FIXES.md; 0, default: the Modern preset turns it on) */
    int skip_area_blackout; /* native, modern: the world shows through the 2 seconds of black the area entry fade
                             draws before an area's title (1, default; display only); 0 or the PS1 look: retail's */
    int status_display;   /* native, modern: the game's status icons (ailments right, timed effects left) in a row under
                             the HP gauge, darkening clockwise as the time passes (1, default; display only;
                             render_status_row.c); 0 or the PS1 look: retail's places */
    int hud_fade;         /* native, modern: the HUD fades when idle, PORT_HUD_FADE_* (port/hud_fade.h; 0 off, default;
                             display only); 0 or the PS1 look: always shown */
    int game_speed;       /* the game's speed in percent (100, default: 15 ticks a second; 133: the PS1's 20):
                             PORT_GAME_SPEED_MIN .. MAX */
    int enemy_tracking;   /* 1: enemies follow and turn faster against a player who turns faster than the pad
                             (port/enemy_tracking.h; 0, default: the Modern preset turns it on) */
    int shot_leading;     /* 1: enemies aim shots ahead of a moving player (port/enemy_tracking.h; 0, default) */
    int instant_wasd;     /* the walk keys at full speed at once (port/sticks.h, port_keys_walk) */
    int gpu;              /* RENDER_GPU_*: read once, when the window opens */
    int potions_first;    /* the item use page lists the healing and magic potions first (1, default; gameplay;
                             game/st_use_item.c); 0: retail's item id order */
    int item_categories;  /* the item use page opens on categories (port/item_categories.h; 0, default) */
    int merged_equipment; /* EQUIP and EQUIP INFO are one screen (port/merged_equip.h; 0, default) */
    /* the CRT filter (docs/M2_FEATURES.md, "CRT filter"): native, the PS1 look too; the whole game picture (the HUD
     * included) through a tube as it is presented, the F1 menu and the OSD over it untouched */
    int crt;              /* RENDER_CRT_*: off (default), subtle, strong, or custom (the crt_* values below) */
    int crt_scanlines;    /* custom: 0..100, the gaps between the game's lines */
    int crt_mask;         /* custom: 0..100, the phosphor mask's strength */
    int crt_mask_kind;    /* custom: RCRT_MASK_* (aperture grille, slot mask, shadow mask) */
    int crt_curvature;    /* custom: 0..100, the tube's curve */
    int crt_glow;         /* custom: 0..100, bright parts bleeding around */
    int pad_glyphs;       /* the controller's button pictures in the prompts (port/ui/pad_glyphs.h): PAD_GLYPHS_* */
    int controller_layout; /* PORT_LAYOUT_* (port/include/port/control_schemes.h): Modern (default), Modern (Triggers) or Original */
    int japanese_controls; /* Circle confirms and Cross goes back (port_japanese_swaps, port/control_schemes.h) */
    /* the controller's analog sticks in play (port/include/port/sticks.h) */
    int stick_controls;   /* PORT_STICKS_*: tank or twin (a modern layout sets twin) */
    int stick_turn_speed; /* twin: the right stick's top speeds, percent of the game's */
    int stick_invert_x;   /* twin: the right stick's left and right swapped */
    int stick_invert_y;   /* the right stick's up and down swapped */
} RenderSettings;

enum { RENDER_CRT_OFF, RENDER_CRT_SUBTLE, RENDER_CRT_STRONG, RENDER_CRT_CUSTOM };

/* render_settings.pad_glyphs; the settings file's words: auto, playstation, xbox, switch */
enum { PAD_GLYPHS_AUTO, PAD_GLYPHS_PLAYSTATION, PAD_GLYPHS_XBOX, PAD_GLYPHS_SWITCH };

extern RenderSettings render_settings;

/* The game projects with H = 300 on a 320-pixel-wide screen: 2 atan(160 / 300), about 56.1 degrees. */
#define FOV_MIN 40
#define FOV_MAX 110
#define FOV_DEFAULT 56
/* the GTE's H scale (stgte_h_scale) for a field of view; exactly 1.0 for FOV_DEFAULT */
double render_fov_scale(int fov);

/* main.c: --renderer, --render-scale, --ps1-look, --render-debug, --render-compare, --draw-only, ...
 * 1: taken (advances *i) */
int render_parse_option(int argc, char **argv, int *i);
const char *render_usage(void);
/* after the options: reads the settings file, checks combinations; 0: fine */
int render_options_done(void);
/* after platform_init: the native renderer chosen but not started (no GL 3.3 / GLES 3.0 context: headless on a
 * machine without one, ST_SDL3=OFF) shows the oracle instead, so that the run still draws; logged */
void render_platform_ready(void);

/* The F1 menu (port/ui/menu.cpp): a settings key set as the settings file sets it, and remembered as changed for
 * render_settings_save; 0: taken, -1: not a key or not one of its values */
int render_set_option(const char *key, const char *value);
/* the settings' names: 0 <= index < render_option_count() */
int render_option_count(void);
const char *render_option_name(int index);
/* the key's current value as the settings file writes it; 0: a key */
int render_get_option(const char *key, char *out, int size);
/* writes the keys render_set_option changed into the settings file, keeping its other lines (comments, the keys
 * not changed, the order) and its layout (the general keys, then each [section]: render.c, settings_write); 0:
 * written or nothing to write, -1: no settings file (headless without --render-settings, or none) or it cannot be
 * written */
int render_settings_save(void);
/* the whole settings file rewritten with the [controls] section written afresh (port_controls_save); 0, or -1 */
int render_settings_write_controls(void);
/* --print-settings 1: prints every general key's value and the [controls] section (after port_controls_init) */
void render_settings_print(void);
/* the settings file's path, or NULL when there is none */
const char *render_settings_file(void);
/* a settings file was there to read at the start (the first-start setup offers Current Settings) */
int render_settings_found(void);
/* the first-start setup is due: the file's setup_version is below PORT_SETUP_VERSION (port/include/port/presets.h),
 * or --first-start asked for it; --first-start alone (render_setup_forced) shows it in a test too */
int render_setup_due(void);
int render_setup_forced(void);

/* ---- frame records --------------------------------------------------------------------------- */

/* a chunk's header in a record's arena; the payload follows, 8-byte aligned */
typedef struct {
    RId id;
    r_u32 size;           /* payload bytes */
    r_u16 emitter;        /* RenderEmitterId */
    r_u16 path;           /* R_PATH_* of the emitter */
    r_u32 seq;            /* insertion order in the record */
    r_u32 pad;
} RChunk;

#define RENDER_RECORD_BYTES (4u << 20)
#define RENDER_RECORD_CHUNKS 65536

/* M2e: what a record's picture starts from (the frame operations, docs/M2_2D.md) */
enum {
    R_BASE_CLEAR = 0, /* PutDrawEnv cleared the buffer (isbg): base_rgb */
    R_BASE_KEEP,      /* nothing cleared it: drawn over the last picture (the loading screen's darken, the
                         loading screen's own empty ticks, the post-menu frame) */
    R_BASE_VRAM,      /* a transfer put a picture into the frame buffer (the "Now Loading" picture): the VRAM
                         rectangle base_rect is shown */
    R_BASE_SNAPSHOT,  /* the saved screen was loaded back into the frame buffer (the menus' backdrop): the
                         picture of the record saved by gfx_store_screen (saved_id) */
};

/* smooth texture animation (render_texanim.c): one of the game's texture animation slots (texanim_update) active
 * in the record's tick, as it was after that tick's update */
typedef struct {
    r_u8 type, period, countdown, step; /* the decomp's StTexAnim */
    short phase;
    short dst[4], src[4];   /* x (halfwords), y, w (halfwords), h */
} RTexAnim;
#define R_TEXANIM_MAX 4

/* ---- seamless doors (docs/SEAMLESS.md) ----------------------------------------------------------
 * A doorway joins two areas at a plane. The picture's own record (`here`) is drawn up to it and the scene kept of
 * the other area (`there`) beyond it, each through its own camera (the same eye, carried over by the door's turn),
 * and each pixel decided by where its ray passes: through the doorway or not. One side of it: */
typedef struct {
    int area, leaf;           /* the area, its door's leaf (a creature slot: drawn whole, on either side) */
    int axis[2];              /* the way out, x and z: a unit axis */
    int at[3];                /* the middle of the plane, on the floor */
    int height;
    int cut;                  /* the areas are seen to change this far past the plane */
} RSeamSide;
typedef struct {
    int on;
    r_u32 scene;              /* the other area's scene (render_seam_scene's number) */
    r_u32 own_before;         /* the tick the player came through in: this area's scene at the tick before (else 0) */
    r_u32 guests[4];          /* the other area's effects (by slot) that came through: drawn whole, on this side too */
    RSeamSide here, there;
} RSeam;

typedef struct {
    r_u32 index;          /* records closed before this one (0, 1, ...) */
    r_u32 vblank_open, vblank_close; /* the simulated vblanks it was opened and closed in */
    uint64_t tick_ns;     /* its even time: the host time of the vblank that closed it, and `late` (0 until stamped) */
    double late;          /* how long after that vblank its even time lies, in vblanks (port_tick_fraction): 0 .. under 1,
                             0 at the game speeds whose ticks are whole vblanks */
    int screen_w, screen_h;
    RProjection proj;
    RFog fog;             /* the depth cue of R_PRIM_FOG primitives (render_rec_fog) */
    int disp_x, disp_y, disp_w, disp_h, disp_rgb24; /* the display area when it closed */
    int draw_ofs_x, draw_ofs_y; /* the drawing offset when it closed: the PS1 adds it to every vertex and wraps
                                   the sum to 11 bits (the PS1 look reproduces that for its screen-space faces) */
    /* M2e: the frame operation (R_BASE_*), and the drawing area was empty (the post-menu frame: nothing
     * is drawn) */
    int base;
    r_u8 base_rgb[3];
    r_u8 clip_empty;
    int base_rect[4];     /* R_BASE_VRAM: x, y, w, h (x in halfwords, w in pixels) */
    r_u8 base_24;         /* M2f: R_BASE_VRAM is a 24-bit display (the movies) */
    r_u8 front_end;       /* M2g: a front-end program's record (its pictures are 4:3: pillarboxed) */
    r_u8 wide_page;       /* a 640-wide page laid out for the whole widescreen picture (render_rec_wide_page) */
    r_u8 page_words;      /* the port's words are on this page (render_rec_page_words) */
    r_u8 versus;          /* a frame of versus mode's fight (render_rec_vs_begin) */
    r_u8 message_dim;     /* the tick shows an inscription's text (render_rec_message_dim): modern dims behind it */
    short entry_fade_dark; /* the level of the area entry fade's black quad the tick drew (render_rec_entry_fade_dark),
                              -1: none; skip_area_blackout leaves it out */
    r_u32 saved_id;       /* R_BASE_SNAPSHOT: the saved screen's number (render_saved) */
    /* M2e: VRAM as it was when the record closed, when a texture transfer came after it (the next
     * area's textures loading under the last picture): its pictures are drawn with this copy */
    unsigned short *vram; /* VRAM_STORE_W * VRAM_STORE_H, allocated with the ring */
    int vram_valid;
    r_u32 vram_serial;    /* a new number per copy (the backend uploads a copy once) */
    r_u32 tex_gen;        /* texture transfers before it closed */
    r_u32 chunk_count;
    r_u32 dropped;        /* chunks that did not fit */
    r_u32 used;           /* arena bytes */
    r_u32 offsets[RENDER_RECORD_CHUNKS]; /* each chunk's header */
    unsigned char *arena;
    /* pairing (host side, built when first asked): open addressing over (emitter, id); M2h: each chunk's next
     * chunk of the same identity and its rank among them (repeated identities pair in order) */
    r_u32 *pair_slots;
    r_u32 pair_cap;
    int pair_built;
    r_u32 *pair_next;
    r_u16 *pair_rank;
    /* the PC controls (port/include/port/controls.h): the mouse's turn the game had taken when this record's
     * camera was captured (yaw and pitch units, 4096 a turn, counted from the start); the mouse lead reads them */
    int mouse_yaw, mouse_pitch;
    /* smooth texture animation: the texture animation slots active in the tick (render_rec_texanim) */
    RTexAnim texanim[R_TEXANIM_MAX];
    int texanim_count;
    /* the cinematic camera (render_rec_flight): flight.flight 0 when the tick is the player's own view */
    PortCinematicMotion flight;
    /* seamless doors: the doorway its picture shows (render_seam_show) */
    RSeam seam;
} RFrame;

/* (render.c sets it) called as a record closes: fills its mouse fields */
extern void (*render_frame_close_hook)(RFrame *f);
/* called as the game opens a record (gfx_begin_frame) */
extern void (*render_frame_open_hook)(void);

static inline const RChunk *render_chunk(const RFrame *f, r_u32 i) {
    return (const RChunk *)(const void *)(f->arena + f->offsets[i]);
}
static inline const void *render_chunk_payload(const RChunk *c) {
    return (const void *)(c + 1);
}

/* allocates the ring (host, before the game starts; whatever renderer is selected) */
void render_records_init(void);
/* the newest closed record and the one before (NULL when there is none) */
const RFrame *render_latest(void);
const RFrame *render_previous(void);
/* the two records a picture at `now_ns` between the ticks lies between (*prev NULL: none): the two newest, or, while the
 * newest one's even time is still to come (RFrame.late), the two before it */
void render_records_at(uint64_t now_ns, const RFrame **cur, const RFrame **prev);
/* the record LIBGPU's display shows (the comparison draws it): the latest closed when PutDispEnv was last
 * called, if still in the ring, else the latest */
const RFrame *render_displayed(void);
/* A record on its own, for the first-start setup's preview (port/ui/setup_preview.h): the scene of f (no creatures,
 * hands or 2D) and its VRAM packed into malloc'd bytes, to be sent to another process of this same program, and a
 * record made of such bytes (NULL: not one, or out of memory) */
void *render_record_pack(const RFrame *f, size_t *size);
RFrame *render_record_unpack(const void *data, size_t size);
void render_record_free(RFrame *f);
/* M2e: the saved screen (gfx_store_screen's StoreImage of the picture): a copy of the record that was
 * the newest then (with its VRAM), NULL before the first. Its number is RFrame.saved_id of the
 * records whose base is R_BASE_SNAPSHOT. */
const RFrame *render_saved(r_u32 *id);
/* M2e, the ordering-table walk (render_2d.c, from render_rec_ot): the record to add the walk's 2D
 * chunk to (the one port_hook_frame_draw just closed, else a new one: 1 and *own set), then
 * render_walk_close. 0: no records (a test program). */
int render_walk_open(int *own);
void render_walk_close(int own);
/* which 3D drawer wrote the packet at `p` (render_rec_3d_begin/_end): 0 none (2D), 1 the scene, 2 the
 * hands; and the OT AddPrims linked ot2 into (render_note_add_prims) */
int render_3d_owner(const void *p);
/* M2g: the HUD records the open record's tick drew (render_rec_hud: *count of 20 bytes; 0: none) */
const unsigned char *render_walk_hud(int *count);
/* the open record is a frame of versus mode's fight */
int render_walk_versus(void);
void render_ot_links(const void **ot0, const void **ot2_lo, const void **ot2_hi);
/* the E1h word PutDrawEnv last set (the draw mode the walk starts from) */
unsigned int render_draw_mode(void);

/* the chunk of `f` with this emitter and identity (NULL: none, or id 0) */
const RChunk *render_find_pair(const RFrame *f, int emitter, RId id);
/* M2h: the same, the nth chunk with that identity (a placement drawn twice in a tick: they pair in order) */
const RChunk *render_find_pair_nth(const RFrame *f, int emitter, RId id, int nth);
/* M2h: how many chunks of `f` before chunk i have its emitter and identity (0: the first) */
int render_chunk_rank(const RFrame *f, r_u32 i);
/* forget every record (a save state was loaded, the program changed): the next picture snaps */
void render_records_reset(void);
/* a vblank of the simulated 59.826 Hz clock in nanoseconds, rounded */
#define RENDER_VBLANK_NS 16717572ull
/* (host, every vblank) stamps the records closed since the last call with their even time: `now_ns`, this vblank's
 * time, and the record's `late` */
void render_records_stamp(uint64_t now_ns);
/* ---- seamless doors (docs/SEAMLESS.md, port/platform/seam.c) ----
 * Two games run, the player's area's and the other's, each with its records and its recording's state: one is "this",
 * the other is kept beside it. */
/* the doorway of the records closed from now on (NULL: none), and the scenes it shows (RSeam's) */
void render_seam_show(const RSeamSide *here, const RSeamSide *there);
void render_seam_scenes(r_u32 scene, r_u32 own_before);
void render_seam_guests(const r_u32 *slots); /* RSeam.guests (NULL: none), from render_seam_scenes on */
/* keeps the latest record and VRAM as a scene: its number (0: there is none) */
r_u32 render_seam_keep(void);
/* a scene by its number (NULL: dropped; the last few are kept) */
const struct RFrameTag *render_seam_scene_(r_u32 scene);
#define render_seam_scene(n) ((const RFrame *)(const void *)render_seam_scene_(n))
/* the other game starts as a copy of this one, and is now this one */
void render_records_fork(void);
/* the two change places */
void render_records_swap(void);
/* what this one is recording kept (0), and put back (1: a tick taken back) */
void render_records_backup(int back);
/* before this one's VRAM goes: its last records keep a copy */
void render_records_hold(void);
/* the last pictures shown were the other's: they are this one's last records now */
void render_records_take(void);
/* whether the renderer can draw a doorway now (native, not the PS1 look, a backend that can) */
int render_seam_ready(void);
/* records closed so far */
r_u32 render_records_closed(void);

/* Interpolation factor between two records (render_records_at) for a picture at `now_ns`,
 * from their own timestamps: 0 shows the previous tick, 1 the latest. Never assumes a tick rate:
 * t = (now - latest) / (latest - previous), clamped to 0..1; 1 when there is no previous record,
 * when the interval is not positive or longer than `max_gap_ns` (a hitch, a load: snap). */
float render_tick_factor(uint64_t prev_ns, uint64_t latest_ns, uint64_t now_ns, uint64_t max_gap_ns);

/* ---- record -> draw ------------------------------------------------------------------------- */

/* ---- M2h: interpolation (render_interp.c; docs/M2_HIGHFPS.md) ------------------------------------ */

/* a camera: a world point p is at r (p - eye) + t in camera space (GTE units). r is the view rotation
 * (1.0 = unit; world_state.view_matrix / 4096), q[k] r times the k-th quarter turn of a map block (the
 * record's view_quarter_turns / 4096). The tick's own camera keeps the record's values exactly (scaled by
 * a power of two, so its pictures are bit-identical to drawing from the integers). */
typedef struct {
    int valid;
    int exact;            /* the record's own camera, not interpolated */
    double eye[3];
    double r[3][3];
    double t[3];
    double q[4][3][3];
} RCamera;

/* a pose: model space -> some space (camera or world), m the rotation with its scale (1.0 = unit) */
typedef struct {
    double m[3][3];
    double t[3];
} RPose;

/* the snap rules (docs/M2_RENDERER_PLAN.md 3.2, KF1's thresholds) */
#define R_SNAP_CAMERA_DIST 4000.0 /* the eye moved more than this in a tick: a warp, a cut */
#define R_SNAP_CAMERA_TURN 0.7071 /* cos of the half angle of a quarter turn: turned more than 90 degrees */
#define R_SNAP_PART_DIST 3000.0   /* a part moved more than this: a new occupant of the slot, a warp */
#define R_TICK_GAP_NS 300000000ull /* ticks further apart than this are not interpolated (a hitch, a load) */

/* how a picture between two ticks is drawn */
typedef struct {
    float t;              /* the factor between the records (0: the previous tick, 1: the latest) */
    float tcam;           /* the camera's factor (t, or 1 + t when extrapolated) */
    int on;               /* the picture interpolates (the cameras pair, no snap, t < 1 or extrapolated) */
    int snap;             /* the camera jumped between the ticks: the latest tick is drawn as it is */
    RCamera cur, prev;    /* the ticks' cameras (valid: the record draws the world) */
    RCamera view;         /* the picture's camera (cur when not interpolating) */
} RInterp;

/* the PS1 look between the ticks (render_world.c, render_model.c; docs/M2_HIGHFPS.md section 10): the pictures whose
 * world and model parts were replayed through the picture's camera, and the check made once a record (the replay
 * through the tick's own camera against what the record holds: `differ` 0 means the in-between pictures use the
 * PS1's own arithmetic) */
typedef struct {
    unsigned long world, parts;      /* worlds and parts drawn through an in-between camera */
    unsigned long checked, differ;   /* records checked (world, parts), and those that differed */
    unsigned long parts_checked, parts_differ;
} RPs1Interp;
extern RPs1Interp render_ps1_interp;

/* the camera a record's world chunk holds (0: none) */
int render_camera_of(const RFrame *f, RCamera *c);
/* seamless doors: a camera of the seam's `here` as `there` has it; and whether the player went through the doorway
 * between the two records (then `prev` is of the other area: its camera is carried over, its things are not paired) */
void render_seam_camera(const RSeam *s, const RCamera *in, RCamera *out);
int render_seam_crossed(const RFrame *cur, const RFrame *prev);
/* the picture's interpolation from the two records' cameras: snaps by the rules above */
void render_interp_setup(RInterp *ip, const RFrame *cur, const RFrame *prev, float t, float tcam);
/* the camera between a (s = 0) and b (s = 1), extrapolated past b for s > 1: the eye and translation
 * lerped, the rotation slerped; the quarter turns are b's turned with it */
void render_camera_lerp(const RCamera *a, const RCamera *b, double s, RCamera *out);
/* the PC controls' mouse lead (docs/CONTROLS.md): the camera turned by `yaw` and `pitch` (the game's units, 4096 a
 * turn, as view_rot.vy and .vx count them): the yaw about the world's vertical through the eye, the pitch about
 * the camera's own horizontal */
void render_camera_turn(RCamera *c, double yaw, double pitch);
/* the mouse lead on a picture's camera: ip->view turned by `yaw` and `pitch` (render_camera_turn), also at the
 * tick itself (t = 1: a picture a whole tick after the latest record, which waits for the next): the picture then
 * draws through the turned view (ip->on). Nothing on a snap, without a camera, or with no turn (the tick stays
 * exact). Without it a picture at t = 1 showed the game's camera, behind the mouse by up to a tick of its
 * movement, and the next picture turned forward again: a picture lagging back, seen with a frame cap */
void render_interp_lead(RInterp *ip, double yaw, double pitch);
/* the cinematic camera's flight (port/include/port/cinematic.h), after render_interp_setup: the picture's camera from
 * the flight's own positions and speeds at the two ticks; a cut where the flight ends */
void render_interp_flight(RInterp *ip, const RFrame *cur, const RFrame *prev);
/* a pose between two (s 0..1): translation lerped, rotation slerped with its column scales lerped
 * (elementwise when the matrix is not a rotation times a scale) */
void render_pose_lerp(const RPose *a, const RPose *b, double s, RPose *out);
/* camera space <-> world space through a camera */
void render_pose_to_world(const RCamera *c, const RPose *in, RPose *out);
void render_pose_to_camera(const RCamera *c, const RPose *in, RPose *out);
/* a rotation's unit quaternion (w, x, y, z; w >= 0): the picture log */
void render_rotation_quat(const double m[3][3], double q[4]);
/* the cosine of half the angle between two rotations (1: the same, 0: half a turn) */
double render_rotation_cos_half(const double a[3][3], const double b[3][3]);

/* what emitters see while they turn a chunk into primitives */
typedef struct {
    const RFrame *cur, *prev; /* prev may be NULL */
    float t;                  /* render_tick_factor (1: the latest tick as it is) */
    const RenderSettings *settings;
    float wide;               /* M2g: the picture's width over a 4:3 one's (Hor+: the world draws the blocks the
                                 wider view sees); 1: 4:3 */
    const RInterp *ip;        /* M2h: the picture's interpolation (NULL: none: the comparison, the saved screen,
                                 interpolation off) */
    float hud_faded;          /* the HUD's fade when idle (port/hud_fade.h): 0 all of it seen, 1 none */
    float pixels;             /* pixels of the finished picture a logical pixel (4.5 at 1080 lines); 0: not known */
    const float *status_left; /* by hud_sprites record: the share of a status's time left (port_status_left), -1 none; NULL: none */
    int seam_leaf;            /* seamless doors: the leaf's creature slot, not cut at the doorway (0: none) */
    const r_u32 *seam_guests; /* (a kept scene) RSeam.guests */
    const void *seam_cut;     /* a seamless door's plane (RSeamCut) in the picture's camera; NULL: none */
    int seam_crossed;         /* the last tick was the other area's: he has just come through a seamless door */
    int seam_scene;           /* the record is a kept scene: its 3D scene alone, no hands, no 2D, and without the
                               * guests (1), or they alone (R_SEAM_SHOTS) */
    int no_hud, no_hands;     /* the Hide HUD and Hide Hands cheats (port/cheats.h) */
#define R_SEAM_SHOTS 2
} RDrawCtx;

/* M2h: a model part's pose for a picture (render_model.c): camera space as it is drawn, and world space
 * (*world_ok 0: a camera-space part, or no camera); 0: not a 3D model part */
int render_model_pose(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RPose *cam, RPose *world,
    int *world_ok);

/* a skeletal model between the ticks (render_skeleton.c; port/render_skeleton.h): poses the joints of an
 * R_EMIT_SKELETON chunk for the picture (`prev`: the same owner's of the tick before, NULL: none) */
void render_skeleton_pose(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev);
/* the place of the part at `joint` (RModelPart.joint) of the skeleton posed last, if that is `owner`'s (its chunk's id),
 * in the picture's camera space and in the world (the hands: in camera space). `drawn`: the pose the part was recorded
 * with. 0: no such joint, the part is on its own */
int render_skeleton_part(const RDrawCtx *ctx, RId owner, int joint, const RPose *drawn, RPose *cam, RPose *world);

/* the primitives of one picture, before ordering */
typedef struct {
    RPrim *prims;
    r_u32 *seq;               /* the order they were added in */
    int count, cap;
    unsigned int path_mask;   /* only these paths are kept (draw_only) */
    int dropped;
    unsigned int build;       /* counts render_build's pictures (an emitter's per-picture cache: render_model.c) */
} RDrawList;

/* a slot for one more primitive of `path` (NULL when the path is filtered out or the list is
 * full); the caller fills every field but path */
RPrim *render_list_add(RDrawList *l, int path);

typedef struct {
    const char *name;
    int path;                 /* R_PATH_* */
    /* turns one chunk of ctx->cur into primitives; `prev` is the same identity's chunk in
     * ctx->prev (NULL: none, or not paired) */
    void (*draw)(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out);
} RenderEmitter;

/* the emitters' draw functions, one file each (render_world.c: R_EMIT_WORLD, M2c) */
void render_world_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out);
/* render_model.c: R_EMIT_MODEL, M2d */
void render_model_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out);
/* render_2d.c: R_EMIT_2D, M2e */
/* an R_EMIT_2D chunk: an R2DHeader, then `count` items, each an R2DItem followed by its nwords words */
typedef struct {
    r_u8 nwords;           /* the packet's words after its tag */
    r_u8 layer;            /* R_LAYER_* */
    r_u8 front_end;        /* M2f: a front-end program's DrawPrim (R_PATH_FRONTEND) */
    r_u8 anchor;           /* M2g: R_ANCHOR_* in a widescreen picture (the HUD's records: an edge) */
    r_u8 hud;              /* the HUD record it draws, plus 1 (0: none); the gauges are interpolated by it */
    r_u8 pad[3];
    r_u32 mode;            /* the E1h draw mode in force before it */
    int ot_key;            /* its OT entry (0 for ot2 and tables of one entry) */
} R2DItem;                 /* followed by nwords words */

typedef struct {
    r_u32 count;
    r_u32 words;           /* the payload's size in words after this header */
} R2DHeader;

void render_points_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out);
/* render_skeleton.c: R_EMIT_SKELETON: no primitives, the joints posed for the parts that follow */
void render_skeleton_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out);
void render_2d_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out);
/* render_status_row.c: the status icon out->prims[from..] (one textured quad, HUD record `record`) moved to its place in
 * the status row, without its background, the part of its time that has passed dark, clockwise from the top. shown: the
 * records in the row (bit i: record i), which fill it in their order; left: by record, the share of its time left (-1,
 * or NULL: no timer, all bright); pixels: RDrawCtx.pixels, on whose grid the icons' texels are kept */
void render_status_row_place(RDrawList *out, int from, unsigned long long shown, int record, const float *left, float pixels);
/* the message dims render_2d_draw has added (docs/M2_2D.md "The message dim"; the exit report) */
unsigned long render_2d_message_dims(void);
/* the area entry fade's black quads render_2d_draw has left out (skip_area_blackout, docs/GAMEPLAY.md), and the
 * pictures whose record named one the walk did not hold (*unmatched; the exit report) */
unsigned long render_2d_blackout_skips(unsigned long *unmatched);
/* M2f: one DrawPrim packet's words (after its tag; at most R2D_ITEM_WORDS) as a front-end R_EMIT_2D chunk of the
 * open record, drawn with E1h draw mode `mode`; returns the draw mode after it */
#define R2D_ITEM_WORDS 16
r_u32 render_2d_rec_prim(const r_u32 *w, int nw, r_u32 mode);

/* render_emitters.c: indexed by RenderEmitterId */
extern const RenderEmitter render_emitters[R_EMIT_COUNT];

/* The draw pipeline (render_pipeline.c): every chunk of ctx->cur through its emitter, then the
 * depth and order rules (docs/M2_RENDERER_PLAN.md 2.5), into vertices and batches. */
typedef struct {
    RGpuVertex *verts;
    int nverts, cap_verts;
    RBatch *batches;
    int nbatches, cap_batches;
    /* where each layer's batches start (R_LAYER_COUNT + 1 entries): the backend clears depth
     * before R_LAYER_HANDS */
    int layer_first[R_LAYER_COUNT + 1];
    /* the first batch after the scene's opaque faces inside the ambient occlusion (all but R_PRIM_NO_AO, ordered
     * first): it is worked out from the depth they leave and applied before the rest is drawn (render_draw_out_ms) */
    int ao_end;
} RDrawOut;

void render_build(const RDrawCtx *ctx, RDrawList *list, RDrawOut *out);
/* the ordering alone, for tests: fills `order` with indices into list->prims in drawing order
 * and returns how many; opaque_end gets, per layer, where the depth-written part ends */
int render_order(const RDrawList *list, int ps1_look, int *order, int *layer_first, int *opaque_end);
void render_draw_out(const RenderBackend *b, const RDrawOut *out, const RUniforms *u);
/* M2g: the same with the 3D layers (scene, under the hands, hands) drawn multisampled (`samples` > 1) and
 * resolved before the 2D; the multisampled colour starts as clear_rgb, or (NULL) as the target's picture */
/* (beyond, shots, bu: a seamless door's other side, drawn first, and its shots, drawn after the scene; NULL: none) */
void render_draw_out_ms(const RenderBackend *b, const RDrawOut *out, const RUniforms *u, int samples,
    const float clear_rgb[3], const RDrawOut *beyond, const RDrawOut *shots, const RUniforms *bu);

/* ---- smooth texture animation (render_texanim.c; docs/M2_HIGHFPS.md section 9) ------------------------------- */

/* what a picture between two ticks moves: the scrolling pages (texanim types 1..5: the rows of a VRAM rectangle
 * rolled down by `step` rows per update), sampled `rows` further down, wrapping inside the rectangle */
typedef struct {
    int scroll_count;
    int moving;               /* of them, how many move (rows != 0) */
    struct {
        int x, y, w, h;       /* the VRAM rectangle (x and w in halfwords) */
        float rows;
    } scroll[R_TEXANIM_MAX];
    int whole;                /* the PS1 look: rows in whole texels, the faces not stretched (render_texanim_whole) */
} RTexAnimPicture;
/* the picture at factor t (render_tick_factor) between `prev` and `cur` (NULL: none): every scrolling page of cur,
 * listed; one that continues prev's slot (one tick on: its countdown or phase stepped as texanim_update steps them)
 * is placed where its steady motion is at the picture's time, spread over the slot's period (rows; `moving` counts
 * them). The others (no prev, a slot started, stopped or jumped) keep rows 0: the latest tick as it is. Returns
 * scroll_count */
int render_texanim_setup(const RFrame *cur, const RFrame *prev, float t, RTexAnimPicture *out);
/* the picture's vertices: a textured primitive whose texel rectangle lies inside a scrolling page gets its u and v
 * stretched by size / (size - 1) from the page's corner (the tiles' 0 .. size - 1 coordinates meet seamlessly), its
 * v moved by the page's rows and RGpuVertex.pad set to the page's rows (page-relative first row | rows << 8), so
 * the shader wraps its taps inside the page */
void render_texanim_verts(const RTexAnimPicture *p, RGpuVertex *v, int n);
/* the PS1 look: each page's rows rounded to whole texels (the UVs stay the GPU's whole numbers: the page moves a
 * texel at a time, each step at its own time), and no stretch (the PS1's seam stays, as on the tick pictures);
 * `moving` counts the pages still moved */
void render_texanim_whole(RTexAnimPicture *p);

/* M2g: a record whose picture is 4:3 in a widescreen picture (1: drawn pillarboxed, into the 4:3 box): the front
 * end's (movies, the title, the logos, the opening text, the ending), a picture shown from VRAM (the loading
 * picture), the high-resolution menu pages, and any other without the world (the memory card screens, the
 * window after a game over). Play (the world, the HUD at the edges) is widescreen. A record drawn over the
 * last picture with no world of its own keeps that picture's shape (`last`: 1 pillarboxed, 0 wide, -1 none).
 * A record over the saved screen (R_BASE_SNAPSHOT: the menus, the shops, the pause screen) takes the saved
 * screen's shape (`saved`, the same values): over a picture of play it is widescreen, the saved screen drawn
 * at the full width and the menu's 4:3 panels centred over it (its full-screen darken stretched). */
int render_record_pillar(const RFrame *f, int last, int saved);
/* how many times as many columns a picture of w, `hor` times as wide as 4:3, needs for its 4:3 part to have the screen's
 * `screen_w`: a hi-res screen's (640 wide: the equip info, versus mode's menus) glyphs lose every other one at a small
 * render scale otherwise. The picture keeps its shape, only its columns are finer */
int render_finer_columns(int w, double hor, int screen_w);
/* a picture's columns to one as wide as a row is high (render_finer_columns), for one `wide` times as wide as 4:3 */
int render_column_part(int w, int h, float wide);
/* the mouse in menus (docs/CONTROLS.md, "Mouse in menus"): point (x, y) of a win_w x win_h window, in the window's
 * own units, in the logical screen's coordinates (screen_w x screen_h): the picture of shape `aspect` (width over
 * height, at least 4:3) is fitted into the window and centred, and the 4:3 screen sits in the picture's middle at
 * its full height, whether the record is pillarboxed or widescreen (the menus' 2D is centred). A point outside the
 * screen maps outside 0 .. screen_w / screen_h */
void render_map_point(double aspect, int win_w, int win_h, double x, double y, int screen_w, int screen_h, double *sx,
    double *sy);

/* ---- presentation (render.c) ----------------------------------------------------------------- */

/* the platform's GPU is ready (a GL context current, or the Vulkan device open): start `backend` on it (es: a GLES
 * 3.0 context); 0: ready */
int render_init(const RenderBackend *backend, int es);
void render_shutdown(void);
int render_ready(void);
/* The setup's Lighting page (port/ui/setup.h). render_view_has_world: the game's newest picture shows the 3D world.
 * render_preview_show: pictures are drawn from that record in place of the game's newest (NULL: the game's again); it
 * is the caller's and must outlive its use. render_lighting_bypass: pictures are drawn with the Lighting page's
 * settings off, the settings themselves unchanged */
int render_view_has_world(void);
void render_preview_show(const RFrame *f);
void render_lighting_bypass(int on);
/* What the port draws over the game's picture as part of it (docs/ON_SCREEN.md): `w` x `h` RGBA8, top row first, straight
 * alpha, over all of the picture's rows, its middle on the picture's. `screen_w` of its columns are as wide as the 4:3
 * screen (320, or 640 over versus mode's menus) */
typedef struct {
    const unsigned char *rgba;
    int w, h, screen_w;
} RHudPicture;
/* who draws it (port/ui/hud_view.h): asked before each picture `aspect` wide a row high; NULL nothing this time, and valid
 * until it is asked again. NULL: nobody */
void render_set_hud(const RHudPicture *(*draw)(double aspect));
/* draws the picture into framebuffer `fbo` (0: the window) of target_w x target_h, with the port's layers over it;
 * now_ns is the picture's time (real, or simulated when headless) */
void render_present(unsigned int fbo, int target_w, int target_h, uint64_t now_ns);
/* render_map_point at the picture shape render_present uses for a window of win_w x win_h (the aspect setting,
 * the PS1 look's 4:3) */
void render_window_to_screen(int win_w, int win_h, double x, double y, int screen_w, int screen_h, double *sx,
    double *sy);
/* the picture's rectangle in a window of win_w x win_h at that shape (the HUD's edges are its edges) */
void render_window_picture(int win_w, int win_h, double *left, double *top, double *width, double *height);
/* M2h: pictures presented so far; waits until the GPU has drawn them (the headless timing harness) */
unsigned long render_pictures_presented(void);
void render_finish(void);
/* the picture last presented, without the menus (native: target 0; the oracle: the display area), box-filtered to
 * fit max_w x max_h at its shape into out (max_w * max_h * 4 bytes, RGBA8, rows top first); its size into out_w,
 * out_h; 0 when taken (the save thumbnails: port/platform/save_file.c) */
int render_thumbnail(unsigned char *out, int max_w, int max_h, int *out_w, int *out_h);
/* a frame was shown (PutDispEnv): native --dump-frames and --render-compare work here; n is the
 * frames-shown count before it */
void render_frame_shown(unsigned int n);
/* the comparison's summary (at exit) */
void render_report(void);

/* render_compare.c: per-pixel comparison of two RGBA8 pictures of the same size at 5-bit
 * precision. A pixel is "off" when a channel differs by more than one 5-bit step; "edge" off
 * pixels are those with a matching pixel within one pixel (coverage differences along edges) */
typedef struct {
    int w, h;
    long total, same, one_step, off, off_edge; /* one_step: at most one 5-bit step off ("near") */
    double off_share;         /* (off - off_edge) / total */
} RCompareStats;
void render_compare_rgba(const unsigned char *a, const unsigned char *b, int w, int h, RCompareStats *s,
    unsigned char *heat /* NULL or w*h*4: black same, blue near, red off, yellow edge */);

#endif
