/*
 * The native renderer (M2): settings, options, presentation, native frame dumps and the in-game
 * comparison with the oracle. Host code; docs/M2_CORE.md.
 *
 * --renderer native (the default) shows this one, and the oracle then never walks an ordering table
 * (a path that is not native yet is simply missing: the census names it). --renderer oracle shows the
 * M1 reference renderer: the tests and the state comparison ask for it by name; the plan's M2i deletes
 * it. Without a GL context (headless where there is no GL 3.3) the native renderer cannot start, and the
 * oracle is shown instead (render_platform_ready). --render-compare DIR keeps the
 * oracle on screen and draws the native picture beside it at 1x in the PS1 look, compares the two
 * per picture and writes the numbers (and the pictures over the limit) into DIR.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <port/cheats.h>
#include <port/automap.h>
#include <port/control_schemes.h>
#include <port/controls.h>
#include <port/gameplay.h>
#include <port/item_categories.h>
#include <port/merged_equip.h>
#include <port/quick_interactions.h>
#include <port/hud_fade.h>
#include <port/status_hud.h>
#include <port/stats.h>
#include <port/ui_text.h>
#include <port/versus.h>
#include <port/host.h>
#include <port/platform.h>
#include <port/presets.h>
#include <port/savestate.h>
#include <port/screen_pictures.h>
#include "../gpu/gpu.h"
#include <port/enemy_tracking.h>
#include "render.h"
#include "../gte/gte.h"
#include "render_png.h"
#include "../platform/osd.h"
#include "../platform/data_dir.h"
#include "../platform/save_slots.h"
#include "audio.h"
#ifdef PORT_DRAW_CENSUS
#include <port/draw_census.h>
#endif

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */
#define VERSUS_PROGRAM 5

#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_dir(path) mkdir(path, 0777)
#endif

/* texture sharpness (docs/M2_TEXTURES.md): the 3D's defaults */
#define FILTER_3D_DEFAULT RF_SHARP
#define FILTER_3D_DEFAULT_NAME "sharp"
#define TEXTURE_AA_DEFAULT 4
#define TEXTURE_AA_DEFAULT_NAME "4"
/* lighting (docs/M2_LIGHTING.md): the defaults (the menu's and the settings file's) */
#define SMOOTH_SHADING_DEFAULT 1
#define SMOOTH_SHADING_DEFAULT_NAME "1"
#define TEXTURE_DEBAND_DEFAULT 1
#define TEXTURE_DEBAND_DEFAULT_NAME "1"
#define FOG_RADIAL_DEFAULT 0
#define FOG_RADIAL_DEFAULT_NAME "planar"
#define DARKNESS_DEFAULT 0
#define DARKNESS_DEFAULT_NAME "0"
#define SSAO_DEFAULT 0
#define SSAO_DEFAULT_NAME "0"
#define VIGNETTE_DEFAULT 0
#define VIGNETTE_DEFAULT_NAME "0"
#define FILM_GRAIN_DEFAULT 0
#define FILM_GRAIN_DEFAULT_NAME "0"
#define SHIELD_SIZE_DEFAULT 100
/* the CRT filter's custom values (with crt = custom) */
#define CRT_SCANLINES_DEFAULT 60
#define CRT_SCANLINES_DEFAULT_NAME "60"
#define CRT_MASK_DEFAULT 30
#define CRT_MASK_DEFAULT_NAME "30"
#define CRT_CURVATURE_DEFAULT 25
#define CRT_CURVATURE_DEFAULT_NAME "25"
#define CRT_GLOW_DEFAULT 20
#define CRT_GLOW_DEFAULT_NAME "20"
#define SHIELD_SIZE_DEFAULT_NAME "100"
/* the settings file's format (settings_version; docs/M2_FEATURES.md, "The settings file"): 1 (no key) the files
 * builds before 2026-12-06 wrote, whose template said renderer = oracle while the oracle was the default; 2 the
 * native renderer the default, a renderer = oracle line meant; 3 (2026-12-26) game_speed 100 is 15 ticks a second, until
 * then 20 */
#define SETTINGS_VERSION 3
#define SETTINGS_VERSION_NAME "3"
/* the settings file's version as read (0: no file read), and the renderer it chose (after the migration; the
 * command line not counted): settings_write keeps that renderer when it moves an older file to the current format */
static int settings_file_version;
static RenderMode settings_file_mode = RENDER_NATIVE;
/* the first-start setup (docs/PRESETS.md): the version the player went through (setup_version, 0: not yet), the
 * preset last picked there (preset: shown only), the player menu's Cheats section shown (cheats_shown: five clicks on
 * its ZEPTAR name); --preset NAME (applied once, over the file), --first-start (the setup shown even in a test) */
static int setup_version;
static int preset_picked = -1;
static int cheats_shown;
static int preset_wanted = -1;
static int first_start_forced;

RenderSettings render_settings = {
    RENDER_NATIVE, /* mode: the native renderer (the oracle by name: --renderer oracle) */
    0,             /* scale: the output's size */
    0,             /* ps1_look */
    FILTER_3D_DEFAULT, /* filter_3d */
    RENDER_DEBUG_NONE,
    R_PATH_ALL,    /* draw_only */
    NULL, 1, 0.03, /* compare_dir, compare_every, compare_limit */
    NULL,          /* settings_path */
    1.0f,          /* draw_distance: retail */
    4,             /* msaa: 4x */
    1,             /* supersample: off */
    0.0f,          /* aspect: the window's when wider than 4:3 */
    0, 0,          /* window_w, window_h: maximized (headless 640x480) */
    0,             /* fullscreen */
    1,             /* interpolate: in-between pictures (M2h) */
    1,             /* vsync */
    0,             /* frame_cap: none */
    0,             /* display_hz: headless, one picture per frame shown */
    0,             /* slow_picture_ms: tests */
    0,             /* realtime: headless, simulated time */
    100,           /* volume (Master) */
    100, 100, 100, /* music_volume, sfx_volume, video_volume */
    0,             /* mute_footsteps: heard */
    0,             /* show_fps */
    100,           /* ui_scale: percent */
    TEXTURE_AA_DEFAULT, /* texture_aa */
    SHIELD_SIZE_DEFAULT, /* shield_size */
    0,             /* shield_ghost: opaque */
    SMOOTH_SHADING_DEFAULT, /* smooth_shading */
    TEXTURE_DEBAND_DEFAULT, /* texture_deband */
    FOG_RADIAL_DEFAULT, /* fog_radial */
    DARKNESS_DEFAULT, /* darkness */
    SSAO_DEFAULT, /* ssao */
    VIGNETTE_DEFAULT, /* vignette */
    FILM_GRAIN_DEFAULT, /* film_grain */
    FOV_DEFAULT,   /* fov */
    1,             /* auto_key: on */
    -1,            /* fast_menu_loads: 1 with a window, 0 headless (render_options_done) */
    -1,            /* quick_interactions: 1 with a window, 0 headless (render_options_done) */
    0,             /* seamless_doors: off (the Modern preset turns it on) */
    0,             /* run_button: off (in every preset) */
    80,            /* walk_speed: with run_button */
    PORT_VERSUS_CPU_NORMAL, /* versus_opponent */
    PORT_VERSUS_TIME, { 100, 100 }, 0, 0, /* versus_time, versus_damage, versus_2d, versus_balance: the game's */
    0,             /* geometry_fixes: off (the Modern preset turns it on) */
    1,             /* skip_area_blackout: on */
    1,             /* status_display: on */
    PORT_HUD_FADE_OFF, /* hud_fade: always shown */
    -1,            /* game_speed: 100 with a window, the PS1's limit headless (render_options_done) */
    0,             /* enemy_tracking: off (the Modern preset turns it on) */
    0,             /* shot_leading: off (in every preset) */
    0,             /* instant_wasd: off, the game's own walking */
    RENDER_GPU_UNSET, /* gpu: vulkan with a window, gl headless (render_options_done) */
    1,             /* potions_first: on */
    0,             /* item_categories: off */
    0,             /* merged_equipment: off */
    RENDER_CRT_OFF, /* crt: off */
    CRT_SCANLINES_DEFAULT, /* crt_scanlines */
    CRT_MASK_DEFAULT, /* crt_mask */
    RCRT_MASK_APERTURE, /* crt_mask_kind */
    CRT_CURVATURE_DEFAULT, /* crt_curvature */
    CRT_GLOW_DEFAULT, /* crt_glow */
    PAD_GLYPHS_AUTO, /* pad_glyphs: the controller's own look */
    PORT_LAYOUT_MODERN, /* controller_layout */
    0,             /* japanese_controls: off, on either disc */
    PORT_STICKS_TWIN, /* stick_controls: the Modern layout's */
    PORT_STICK_VIEW_SPEED_MIN, /* stick_turn_speed: the game's own */
    0,             /* stick_invert_x: off */
    0,             /* stick_invert_y: off */
};

/* the CRT filter's names: crt's (RENDER_CRT_*) and crt_mask's kind (RCRT_MASK_*) */
static const char *const crt_names[] = { "off", "subtle", "strong", "custom" };
static const char *const crt_mask_names[] = { "aperture", "slot", "shadow" };

static int name_index(const char *value, const char *const *names, int n, int *out) {
    int i;

    for (i = 0; i < n; i++) {
        if (strcmp(value, names[i]) == 0) {
            *out = i;
            return 0;
        }
    }
    return -1;
}

static const char *const hud_fade_names[PORT_HUD_FADE_COUNT] = { "off", "dim", "hide" };
static const char *const pad_glyphs_names[] = { "auto", "playstation", "xbox", "switch" };
static const char *const enemy_tracking_names[] = { "off", "auto" };
static const char *const stick_controls_names[] = { "tank", "twin" }; /* PORT_STICKS_* */

static const RenderBackend *backend;
/* M2h: the per-picture log (--picture-log FILE) and the in-between pictures' dumps (--dump-pictures DIR, of
 * the pictures presented between vblanks --dump-pictures-at A:B) */
static const char *picture_log_path;
static FILE *picture_log;
static const char *dump_pictures_dir;
static unsigned int dump_pictures_from, dump_pictures_to = ~0u;
static unsigned long pictures_presented, pictures_interpolated, pictures_snapped, pictures_texanim;
static RDrawList list;
static RDrawOut out;
static unsigned char *pixels, *pixels2, *heat; /* read-backs (grown to the targets: pixels_cap bytes each) */
static size_t pixels_cap;
#define PIXELS_MAX ((int)pixels_cap)
static struct {
    unsigned int pictures, over, skipped, written;
    unsigned int fe_pictures, fe_over; /* front-end programs' pictures (M2f) */
    double worst;
    unsigned int worst_frame;
    unsigned long fx_pixels, fx_pictures; /* --render-compare-effects */
    FILE *log;
} cmp;
/* --render-compare-look modern: native drawn in the modern look (else the PS1 look); --render-compare-scale N: at
 * N times the oracle's size, box-filtered down to it; --render-compare-all 1: every compared picture written
 * (tools/fx-compare) */
static int compare_modern, compare_scale = 1, compare_all, compare_effects;
static unsigned int compare_from; /* --render-compare-from V: pictures before vblank V are not compared */

/* ---- options ------------------------------------------------------------------------------------ */

static const struct {
    const char *name;
    int path;
} path_names[] = {
    { "world", R_PATH_WORLD }, { "model", R_PATH_MODEL }, { "effect", R_PATH_EFFECT }, { "2d", R_PATH_2D },
    { "frontend", R_PATH_FRONTEND }, { "other", R_PATH_OTHER }, { "debug", R_PATH_DEBUG }, { "test", R_PATH_TEST },
};

/* "world,model" -> a mask; "all", "none" */
static int parse_paths(const char *s, unsigned int *mask) {
    unsigned int m = 0;

    while (*s) {
        size_t n = strcspn(s, ","), k;
        int found = 0;

        if (n == 3 && strncmp(s, "all", 3) == 0) {
            m = R_PATH_ALL;
            found = 1;
        } else if (n == 4 && strncmp(s, "none", 4) == 0) {
            found = 1;
        }
        for (k = 0; k < sizeof path_names / sizeof path_names[0] && !found; k++) {
            if (strlen(path_names[k].name) == n && strncmp(s, path_names[k].name, n) == 0) {
                m |= R_PATH_BIT(path_names[k].path);
                found = 1;
            }
        }
        if (!found) {
            return -1;
        }
        s += n;
        if (*s == ',') {
            s++;
        }
    }
    *mask = m;
    return 0;
}

/* "0" .. "100" into *out; -1: not one */
static int percent(const char *value, int *out) {
    char *end;
    long n = strtol(value, &end, 10);

    if (strcmp(value, "off") == 0) {
        *out = 0;
        return 0;
    }
    if (end == value || *end != 0 || n < 0 || n > 100) {
        return -1;
    }
    *out = (int)n;
    return 0;
}

/* "0" / "1" (also "off" / "on") into *out; -1: neither */
static int on_off(const char *value, int *out) {
    if (strcmp(value, "0") == 0 || strcmp(value, "off") == 0) {
        *out = 0;
    } else if (strcmp(value, "1") == 0 || strcmp(value, "on") == 0) {
        *out = 1;
    } else {
        return -1;
    }
    return 0;
}

static int set_option(const char *key, const char *value) {
    if (strcmp(key, "renderer") == 0) {
        if (strcmp(value, "oracle") == 0) {
            render_settings.mode = RENDER_ORACLE;
        } else if (strcmp(value, "native") == 0) {
            render_settings.mode = RENDER_NATIVE;
        } else {
            return -1;
        }
    } else if (strcmp(key, "scale") == 0) {
        long n = strtol(value, NULL, 10);

        if (n < 0 || n > 16) { /* (16 with supersample 4: 15360 lines, about the most a graphics card draws) */
            return -1;
        }
        render_settings.scale = (int)n;
    } else if (strcmp(key, "ps1_look") == 0) {
        render_settings.ps1_look = atoi(value) != 0;
    } else if (strcmp(key, "filter") == 0) {
        int f = strcmp(value, "bilinear") == 0 ? RF_BILINEAR : strcmp(value, "nearest") == 0 ? RF_NEAREST
            : strcmp(value, "3point") == 0 || strcmp(value, "3-point") == 0 ? RF_3POINT
            : strcmp(value, "bicubic") == 0 || strcmp(value, "cubic") == 0 ? RF_BICUBIC
            : strcmp(value, "sharp") == 0 || strcmp(value, "sharp-bilinear") == 0 ? RF_SHARP : -1;

        if (f < 0) {
            return -1;
        }
        render_settings.filter_3d = f;
    } else if (strcmp(key, "draw_distance") == 0) {
        double d = atof(value);

        if (!(d >= 1.0 && d <= 16.0)) {
            return -1;
        }
        render_settings.draw_distance = (float)d; /* modern: the fog's far distance and the world's range */
    } else if (strcmp(key, "debug") == 0) {
        render_settings.debug = strcmp(value, "vram") == 0 ? RENDER_DEBUG_VRAM
            : strcmp(value, "lighting") == 0 ? RENDER_DEBUG_LIGHTING
            : strcmp(value, "albedo") == 0 ? RENDER_DEBUG_ALBEDO
            : strcmp(value, "occlusion") == 0 ? RENDER_DEBUG_OCCLUSION : RENDER_DEBUG_NONE;
    } else if (strcmp(key, "msaa") == 0) {
        int n = strcmp(value, "off") == 0 ? 0 : atoi(value);

        if (n != 0 && n != 1 && n != 2 && n != 4 && n != 8) {
            return -1;
        }
        render_settings.msaa = n;
    } else if (strcmp(key, "supersample") == 0) {
        int n = strcmp(value, "off") == 0 ? 1 : atoi(value);

        if (n < 1 || n > 4) {
            return -1;
        }
        render_settings.supersample = n;
    } else if (strcmp(key, "aspect") == 0) {
        double a = -1.0, w = 0.0, h = 0.0;

        if (strcmp(value, "auto") == 0) {
            a = 0.0;
        } else if (sscanf(value, "%lf:%lf", &w, &h) == 2 && w > 0.0 && h > 0.0) {
            a = w / h;
        } else if (sscanf(value, "%lf", &w) == 1) {
            a = w;
        }
        if (a != 0.0 && !(a >= 4.0 / 3.0 - 0.001 && a <= 32.0 / 9.0 + 0.001)) {
            return -1; /* (auto, or 4:3 .. 32:9) */
        }
        render_settings.aspect = (float)a;
    } else if (strcmp(key, "window") == 0) {
        int w = 0, h = 0;

        if (strcmp(value, "maximized") != 0 && (sscanf(value, "%dx%d", &w, &h) != 2 || w < 64 || h < 48 || w > 16384 || h > 16384)) {
            return -1;
        }
        render_settings.window_w = w;
        render_settings.window_h = h;
    } else if (strcmp(key, "fullscreen") == 0) {
        render_settings.fullscreen = atoi(value) != 0;
    } else if (strcmp(key, "interpolate") == 0) {
        render_settings.interpolate = atoi(value) != 0;
    } else if (strcmp(key, "vsync") == 0) {
        render_settings.vsync = atoi(value) != 0;
    } else if (strcmp(key, "frame_cap") == 0) {
        int n = strcmp(value, "off") == 0 ? 0 : atoi(value);

        if (n < 0 || (n > 0 && n < 20) || n > 1000) {
            return -1; /* (0: none, else 20..1000 pictures a second) */
        }
        render_settings.frame_cap = n;
    } else if (strcmp(key, "display_hz") == 0) {
        int n = atoi(value);

        if (n < 0 || n > 2000) {
            return -1;
        }
        render_settings.display_hz = n;
    } else if (strcmp(key, "volume") == 0) {
        int n = atoi(value);

        if (n < 0 || n > 100 || (n == 0 && strcmp(value, "0") != 0)) {
            return -1;
        }
        render_settings.volume = n;
        audio_set_volume(n);
    } else if (strcmp(key, "music_volume") == 0 || strcmp(key, "sfx_volume") == 0 ||
               strcmp(key, "video_volume") == 0) {
        int n = atoi(value);

        if (n < 0 || n > 100 || (n == 0 && strcmp(value, "0") != 0)) {
            return -1;
        }
        if (key[0] == 'm') {
            render_settings.music_volume = n;
            audio_set_channel_volume(AUDIO_MUSIC, n);
        } else if (key[0] == 's') {
            render_settings.sfx_volume = n;
            audio_set_channel_volume(AUDIO_SFX, n);
        } else {
            render_settings.video_volume = n;
            audio_set_channel_volume(AUDIO_VIDEO, n);
        }
    } else if (strcmp(key, "show_fps") == 0) {
        render_settings.show_fps = atoi(value) != 0;
    } else if (strcmp(key, "menu_language") == 0) {
        return port_menu_language_set(value);
    } else if (strcmp(key, "ui_scale") == 0) {
        int n = atoi(value);

        if (n < 50 || n > 300) {
            return -1;
        }
        render_settings.ui_scale = n;
    } else if (strcmp(key, "texture_aa") == 0) {
        int n = strcmp(value, "off") == 0 ? 1 : atoi(value);

        if (n != 1 && n != 2 && n != 4 && n != 8 && n != 16) {
            return -1; /* (1: off; 2, 4, 8, 16 samples at most) */
        }
        render_settings.texture_aa = n;
    } else if (strcmp(key, "shield_ghost") == 0) {
        return on_off(value, &render_settings.shield_ghost);
    } else if (strcmp(key, "shield_size") == 0) {
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || n > 100) {
            return -1;
        }
        render_settings.shield_size = n < 60 ? 60 : (int)n; /* (60 is the lowest: a value below it is raised to it) */
    } else if (strcmp(key, "smooth_shading") == 0) {
        return on_off(value, &render_settings.smooth_shading);
    } else if (strcmp(key, "texture_deband") == 0) {
        return on_off(value, &render_settings.texture_deband);
    } else if (strcmp(key, "fog_shape") == 0) {
        if (strcmp(value, "planar") == 0) {
            render_settings.fog_radial = 0;
        } else if (strcmp(value, "radial") == 0) {
            render_settings.fog_radial = 1;
        } else {
            return -1;
        }
    } else if (strcmp(key, "darkness") == 0) {
        return percent(value, &render_settings.darkness);
    } else if (strcmp(key, "ssao") == 0) {
        return percent(value, &render_settings.ssao);
    } else if (strcmp(key, "vignette") == 0) {
        return percent(value, &render_settings.vignette);
    } else if (strcmp(key, "film_grain") == 0) {
        return percent(value, &render_settings.film_grain);
    } else if (strcmp(key, "crt") == 0) {
        if (strcmp(value, "0") == 0) {
            value = "off";
        } else if (strcmp(value, "1") == 0 || strcmp(value, "on") == 0) {
            value = "subtle";
        }
        return name_index(value, crt_names, 4, &render_settings.crt);
    } else if (strcmp(key, "crt_scanlines") == 0) {
        return percent(value, &render_settings.crt_scanlines);
    } else if (strcmp(key, "crt_mask") == 0) {
        return percent(value, &render_settings.crt_mask);
    } else if (strcmp(key, "crt_mask_kind") == 0) {
        return name_index(value, crt_mask_names, 3, &render_settings.crt_mask_kind);
    } else if (strcmp(key, "crt_curvature") == 0) {
        return percent(value, &render_settings.crt_curvature);
    } else if (strcmp(key, "crt_glow") == 0) {
        return percent(value, &render_settings.crt_glow);
    } else if (strcmp(key, "fov") == 0) {
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || *end != 0 || n < FOV_MIN || n > FOV_MAX) {
            return -1;
        }
        render_settings.fov = (int)n;
    } else if (strcmp(key, "seamless_doors") == 0) {
        return on_off(value, &render_settings.seamless_doors);
    } else if (strcmp(key, "geometry_fixes") == 0) {
        return on_off(value, &render_settings.geometry_fixes);
    } else if (strcmp(key, "run_button") == 0) {
        return on_off(value, &render_settings.run_button);
    } else if (strcmp(key, "walk_speed") == 0) {
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || *end != 0 || n < 50 || n > 100) {
            return -1;
        }
        render_settings.walk_speed = (int)n;
    } else if (strcmp(key, "versus_opponent") == 0) {
        if (value[0] < '0' || value[0] >= '0' + PORT_VERSUS_OPPONENTS || value[1] != 0) {
            return -1;
        }
        render_settings.versus_opponent = value[0] - '0';
    } else if (strcmp(key, "versus_time") == 0 || strcmp(key, "versus_damage_1p") == 0 ||
               strcmp(key, "versus_damage_2p") == 0) {
        char *end;
        long n = strtol(value, &end, 10);
        int time = strcmp(key, "versus_time") == 0;

        if (end == value || *end != 0 || n > (time ? 99 : 400) || (n < 10 && !(time && n == 0))) {
            return -1;
        }
        if (time) {
            render_settings.versus_time = (int)n;
        } else {
            render_settings.versus_damage[key[14] == '2'] = (int)n;
        }
    } else if (strcmp(key, "versus_2d") == 0) {
        return on_off(value, &render_settings.versus_2d);
    } else if (strcmp(key, "versus_balance") == 0) {
        return on_off(value, &render_settings.versus_balance);
    } else if (strcmp(key, "skip_area_blackout") == 0) {
        return on_off(value, &render_settings.skip_area_blackout);
    } else if (strcmp(key, "potions_first") == 0) {
        return on_off(value, &render_settings.potions_first);
    } else if (strcmp(key, "item_categories") == 0) {
        return on_off(value, &render_settings.item_categories);
    } else if (strcmp(key, "merged_equipment") == 0) {
        return on_off(value, &render_settings.merged_equipment);
    } else if (strcmp(key, "pad_glyphs") == 0) {
        /* ("game": an older version's word for the game's own PlayStation buttons) */
        return name_index(strcmp(value, "game") == 0 ? "playstation" : value, pad_glyphs_names,
                          (int)(sizeof pad_glyphs_names / sizeof pad_glyphs_names[0]), &render_settings.pad_glyphs);
    } else if (strcmp(key, "controller_layout") == 0) {
        /* (the buttons follow in port/platform/controls.c; a modern layout turns twin sticks on, Original leaves
         * them as they are) */
        int layout = port_layout_of(value);

        if (layout < 0) {
            return -1;
        }
        render_settings.controller_layout = layout;
        if (port_layout_word_twin_sticks(value)) {
            render_settings.stick_controls = PORT_STICKS_TWIN;
        }
        return 0;
    } else if (strcmp(key, "japanese_controls") == 0) {
        return on_off(value, &render_settings.japanese_controls);
    } else if (strcmp(key, "stick_controls") == 0) {
        return name_index(value, stick_controls_names, 2, &render_settings.stick_controls);
    } else if (strcmp(key, "stick_turn_speed") == 0) {
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || *end != 0 || n < PORT_STICK_VIEW_SPEED_MIN || n > PORT_STICK_VIEW_SPEED_MAX) {
            return -1;
        }
        render_settings.stick_turn_speed = (int)n;
    } else if (strcmp(key, "stick_invert_x") == 0) {
        return on_off(value, &render_settings.stick_invert_x);
    } else if (strcmp(key, "stick_invert_y") == 0) {
        return on_off(value, &render_settings.stick_invert_y);
    } else if (strcmp(key, "hud_fade") == 0) {
        return name_index(value, hud_fade_names, PORT_HUD_FADE_COUNT, &render_settings.hud_fade);
    } else if (strcmp(key, "status_display") == 0) {
        return on_off(value, &render_settings.status_display);
    } else if (strcmp(key, "auto_key") == 0) {
        return on_off(value, &render_settings.auto_key);
    } else if (strcmp(key, "mute_footsteps") == 0) {
        return on_off(value, &render_settings.mute_footsteps);
    } else if (strcmp(key, "fast_menu_loads") == 0) {
        return on_off(value, &render_settings.fast_menu_loads);
    } else if (strcmp(key, "quick_interactions") == 0) {
        return on_off(value, &render_settings.quick_interactions);
    } else if (strcmp(key, "enemy_tracking") == 0) {
        return name_index(value, enemy_tracking_names, 2, &render_settings.enemy_tracking);
    } else if (strcmp(key, "shot_leading") == 0) {
        return on_off(value, &render_settings.shot_leading);
    } else if (strcmp(key, "instant_wasd") == 0) {
        return on_off(value, &render_settings.instant_wasd);
    } else if (strcmp(key, "game_speed") == 0) {
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || *end != 0 || n < PORT_GAME_SPEED_MIN || n > PORT_GAME_SPEED_MAX) {
            return -1;
        }
        render_settings.game_speed = (int)n;
    } else if (strcmp(key, "current_slot") == 0) {
        /* the save slot F2 / F4 save and load in (port/platform/save_slots.c): 1..PORT_SAVE_SLOT_MAX */
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || *end != 0 || n < 1 || n > PORT_SAVE_SLOT_MAX) {
            return -1;
        }
        port_save_slot_set((int)n);
    } else if (strcmp(key, "setup_version") == 0) {
        char *end;
        long n = strtol(value, &end, 10);

        if (end == value || *end != 0 || n < 0) {
            return -1;
        }
        setup_version = (int)n;
    } else if (strcmp(key, "preset") == 0) {
        if (strcmp(value, "none") != 0 && port_preset_of(value) < 0 && !port_preset_retired(value)) {
            return -1;
        }
        preset_picked = port_preset_of(value);
    } else if (strcmp(key, "cheats_shown") == 0) {
        return on_off(value, &cheats_shown);
    } else if (strcmp(key, "gpu") == 0) {
        if (strcmp(value, "gl") == 0) {
            render_settings.gpu = RENDER_GPU_GL;
        } else if (strcmp(value, "vulkan") == 0) {
            render_settings.gpu = RENDER_GPU_VULKAN;
        } else {
            return -1;
        }
    } else {
        if (port_stats_set_option(key, value) == 0) {
            return 0; /* (stats_*: port/stats/stats_options.c) */
        }
        return port_automap_set_option(key, value) == 0 ? 0 : -1; /* (automap_*: port/automap/automap.c) */
    }
    return 0;
}

/* ---- the F1 menu's side (port/ui/menu.cpp) -------------------------------------------------------- */

/* the keys set_option knows (the general part of the settings file): settings_write adds a changed key the file
 * lacks, render_get_option formats each */
static const char *const option_names[] = {
    "renderer", "ps1_look", "window", "fullscreen", "aspect", "scale", "msaa", "supersample", "filter",
    "draw_distance", "debug", "interpolate", "vsync", "frame_cap",
    "display_hz", "volume", "music_volume", "sfx_volume", "video_volume", "mute_footsteps", "show_fps", "ui_scale", "menu_language", "texture_aa", "shield_size", "shield_ghost",
    "smooth_shading", "texture_deband", "fog_shape", "darkness", "ssao", "vignette", "film_grain",
    "crt", "crt_scanlines", "crt_mask", "crt_mask_kind", "crt_curvature", "crt_glow",
    "fov", "auto_key", "fast_menu_loads", "quick_interactions", "seamless_doors", "geometry_fixes", "run_button", "walk_speed", "skip_area_blackout", "status_display", "hud_fade", "game_speed", "gpu",
    "potions_first", "item_categories", "merged_equipment",
    /* the controller's button pictures (port/ui/pad_glyphs.h) */
    "pad_glyphs",
    /* the controller's layout (port/include/port/control_schemes.h) and its sticks (port/include/port/sticks.h) */
    "controller_layout", "japanese_controls", "stick_controls", "stick_turn_speed", "stick_invert_x", "stick_invert_y",
    /* the walk keys (port/include/port/sticks.h, port_keys_walk) */
    "instant_wasd",
    /* what makes up for a fast turn (port/include/port/enemy_tracking.h) */
    "enemy_tracking", "shot_leading",
    /* the save slot (port/platform/save_slots.c keeps it; not in the template: written only while it differs from
     * the default, settings_write) */
    "current_slot",
    /* versus mode's opponent (its setup page keeps it, port/platform/versus.c; not in the template either) */
    "versus_opponent", "versus_time", "versus_damage_1p", "versus_damage_2p", "versus_2d",
    "versus_balance",
    /* the automap's (port/automap/automap.c keeps them) */
    "automap", "automap_minimap", "automap_minimap_corner", "automap_minimap_size", "automap_minimap_zoom",
    "automap_minimap_opacity", "automap_full_opacity", "automap_pause",
    "automap_cheat_reveal", "automap_cheat_items", "automap_cheat_mechanisms", "automap_cheat_creatures", "automap_cheat_secrets",
    "automap_cheat_hints", "automap_cheat_ids", "automap_trail",
    /* the extended stats' (port/stats/stats_options.c keeps them) */
    "stats_overlay", "stats_special", "stats_spoilers",
    "fix_weapon_element", "fix_focus_speed",
    /* the first-start setup's and the player menu's (docs/PRESETS.md) */
    "setup_version", "preset", "cheats_shown",
};
static int print_settings; /* --print-settings 1 (render_settings_print) */
#define OPTION_COUNT ((int)(sizeof option_names / sizeof option_names[0]))
static unsigned char option_changed[OPTION_COUNT];

int render_option_count(void) {
    return OPTION_COUNT;
}

const char *render_option_name(int index) {
    return option_names[index];
}

static int option_index(const char *key) {
    int i;

    for (i = 0; i < OPTION_COUNT; i++) {
        if (strcmp(option_names[i], key) == 0) {
            return i;
        }
    }
    return -1;
}

/* the game's speed (port/sdk/etc.c); the PS1 look leaves it alone: it is gameplay, not the picture */
static void apply_game_speed(void) {
    port_set_game_speed(render_settings.game_speed);
}

/* passes the field of view to the GTE; the oracle and the PS1 look always use the original, and so do the other
 * programs: versus mode's camera frames its fight for it */
static void apply_fov(void) {
    int original = render_settings.mode != RENDER_NATIVE || render_settings.ps1_look ||
        (port_program_current >= 0 && port_program_current != 3);

    stgte_h_scale = render_fov_scale(original ? FOV_DEFAULT : render_settings.fov);
}

void render_program_changed(void) {
    apply_fov();
}

int render_set_option(const char *key, const char *value) {
    int i = option_index(key);

    if (i < 0 || set_option(key, value) != 0) {
        return -1;
    }
    option_changed[i] = 1;
    if (strcmp(key, "controller_layout") == 0 || strcmp(key, "stick_controls") == 0) {
        /* (written together: a file with the sticks alone is from before the layouts, read_settings) */
        option_changed[option_index("controller_layout")] = option_changed[option_index("stick_controls")] = 1;
    }
    apply_fov();
    apply_game_speed();
    return 0;
}

/* (game/st_quick_interactions.c) */
int port_quick_interactions(void) {
    return render_settings.quick_interactions > 0;
}

/* the potions' place on the item use page (game/st_use_item.c) */
int port_potions_first_enabled(void) {
    return render_settings.potions_first;
}

/* the item use page by categories (game/st_item_categories.c) */
int port_item_categories_enabled(void) {
    return render_settings.item_categories;
}

/* EQUIP and EQUIP INFO as one screen (game/st_merged_equip.c) */
int port_merged_equipment_enabled(void) {
    return render_settings.merged_equipment && render_settings.mode == RENDER_NATIVE; /* (its words are that picture's) */
}

int port_menu_loads_hidden(void) {
    return render_settings.fast_menu_loads > 0;
}

/* the controller's sticks (game/st_controls.c): how the game plays, not the PS1 look's business */
PortStickOptions port_stick_options(void) {
    PortStickOptions options;

    options.layout = (PortStickLayout)render_settings.stick_controls;
    options.view_speed_percent = render_settings.stick_turn_speed;
    options.invert_x = render_settings.stick_invert_x;
    options.invert_y = render_settings.stick_invert_y;
    return options;
}

/* the walk keys at full speed at once (game/st_controls.c) */
int port_instant_wasd(void) {
    return render_settings.instant_wasd;
}

/* Enemy Tracking and Shot Leading (game/st_tracking.c): how the game plays, not the PS1 look's business */
int port_enemy_tracking(void) {
    return render_settings.enemy_tracking;
}

int port_shot_leading(void) {
    return render_settings.shot_leading;
}

/* the HUD's fade when idle, where it applies (port/platform/hud_fade.c) */
int port_hud_fade_mode(void) {
    return render_settings.mode == RENDER_NATIVE && !render_settings.ps1_look ? render_settings.hud_fade : PORT_HUD_FADE_OFF;
}

/* the auto key's switch (game/st_auto_key.c); the PS1 look leaves it alone: it is gameplay, not the picture */
int port_auto_key_enabled(void) {
    return render_settings.auto_key;
}

/* the Run Button (game/st_run.c) */
int port_run_button(void) {
    return render_settings.run_button;
}

int port_walk_speed(void) {
    return render_settings.walk_speed;
}

/* Mute Footsteps (game/st_footsteps.c): the sound only, not the PS1 look's business */
int port_mute_footsteps_enabled(void) {
    return render_settings.mute_footsteps;
}

static const char *filter_name(int f) {
    return f == RF_NEAREST ? "nearest" : f == RF_3POINT ? "3point" : f == RF_SHARP ? "sharp" : f == RF_BICUBIC ? "bicubic" : "bilinear";
}

int render_get_option(const char *key, char *out, int size) {
    const RenderSettings *s = &render_settings;

    if (strcmp(key, "renderer") == 0) {
        snprintf(out, (size_t)size, "%s", s->mode == RENDER_NATIVE ? "native" : "oracle");
    } else if (strcmp(key, "ps1_look") == 0) {
        snprintf(out, (size_t)size, "%d", s->ps1_look);
    } else if (strcmp(key, "window") == 0) {
        if (s->window_w > 0) {
            snprintf(out, (size_t)size, "%dx%d", s->window_w, s->window_h);
        } else {
            snprintf(out, (size_t)size, "maximized");
        }
    } else if (strcmp(key, "fullscreen") == 0) {
        snprintf(out, (size_t)size, "%d", s->fullscreen);
    } else if (strcmp(key, "aspect") == 0) {
        static const struct {
            int w, h;
        } ratios[] = { { 4, 3 }, { 16, 10 }, { 16, 9 }, { 21, 9 }, { 32, 9 } };
        size_t k;

        snprintf(out, (size_t)size, "%.4g", (double)s->aspect);
        if (s->aspect <= 0.0f) {
            snprintf(out, (size_t)size, "auto");
        }
        for (k = 0; k < sizeof ratios / sizeof ratios[0]; k++) {
            if (fabs((double)s->aspect - (double)ratios[k].w / ratios[k].h) < 0.002) {
                snprintf(out, (size_t)size, "%d:%d", ratios[k].w, ratios[k].h);
            }
        }
    } else if (strcmp(key, "scale") == 0) {
        snprintf(out, (size_t)size, "%d", s->scale);
    } else if (strcmp(key, "msaa") == 0) {
        snprintf(out, (size_t)size, "%d", s->msaa);
    } else if (strcmp(key, "supersample") == 0) {
        snprintf(out, (size_t)size, "%d", s->supersample);
    } else if (strcmp(key, "filter") == 0) {
        snprintf(out, (size_t)size, "%s", filter_name(s->filter_3d));
    } else if (strcmp(key, "draw_distance") == 0) {
        snprintf(out, (size_t)size, "%g", (double)s->draw_distance);
    } else if (strcmp(key, "debug") == 0) {
        snprintf(out, (size_t)size, "%s", s->debug == RENDER_DEBUG_VRAM ? "vram" : s->debug == RENDER_DEBUG_LIGHTING ?
            "lighting" : s->debug == RENDER_DEBUG_ALBEDO ? "albedo" : s->debug == RENDER_DEBUG_OCCLUSION ? "occlusion"
            : "none");
    } else if (strcmp(key, "interpolate") == 0) {
        snprintf(out, (size_t)size, "%d", s->interpolate);
    } else if (strcmp(key, "vsync") == 0) {
        snprintf(out, (size_t)size, "%d", s->vsync);
    } else if (strcmp(key, "frame_cap") == 0) {
        snprintf(out, (size_t)size, "%d", s->frame_cap);
    } else if (strcmp(key, "display_hz") == 0) {
        snprintf(out, (size_t)size, "%d", s->display_hz);
    } else if (strcmp(key, "volume") == 0) {
        snprintf(out, (size_t)size, "%d", s->volume);
    } else if (strcmp(key, "music_volume") == 0) {
        snprintf(out, (size_t)size, "%d", s->music_volume);
    } else if (strcmp(key, "sfx_volume") == 0) {
        snprintf(out, (size_t)size, "%d", s->sfx_volume);
    } else if (strcmp(key, "video_volume") == 0) {
        snprintf(out, (size_t)size, "%d", s->video_volume);
    } else if (strcmp(key, "show_fps") == 0) {
        snprintf(out, (size_t)size, "%d", s->show_fps);
    } else if (strcmp(key, "menu_language") == 0) {
        snprintf(out, (size_t)size, "%s", port_menu_language_setting());
    } else if (strcmp(key, "ui_scale") == 0) {
        snprintf(out, (size_t)size, "%d", s->ui_scale);
    } else if (strcmp(key, "texture_aa") == 0) {
        snprintf(out, (size_t)size, "%d", s->texture_aa);
    } else if (strcmp(key, "shield_ghost") == 0) {
        snprintf(out, (size_t)size, "%d", s->shield_ghost);
    } else if (strcmp(key, "shield_size") == 0) {
        snprintf(out, (size_t)size, "%d", s->shield_size);
    } else if (strcmp(key, "smooth_shading") == 0) {
        snprintf(out, (size_t)size, "%d", s->smooth_shading);
    } else if (strcmp(key, "texture_deband") == 0) {
        snprintf(out, (size_t)size, "%d", s->texture_deband);
    } else if (strcmp(key, "fog_shape") == 0) {
        snprintf(out, (size_t)size, "%s", s->fog_radial ? "radial" : "planar");
    } else if (strcmp(key, "darkness") == 0) {
        snprintf(out, (size_t)size, "%d", s->darkness);
    } else if (strcmp(key, "ssao") == 0) {
        snprintf(out, (size_t)size, "%d", s->ssao);
    } else if (strcmp(key, "vignette") == 0) {
        snprintf(out, (size_t)size, "%d", s->vignette);
    } else if (strcmp(key, "film_grain") == 0) {
        snprintf(out, (size_t)size, "%d", s->film_grain);
    } else if (strcmp(key, "crt") == 0) {
        snprintf(out, (size_t)size, "%s", crt_names[s->crt & 3]);
    } else if (strcmp(key, "crt_scanlines") == 0) {
        snprintf(out, (size_t)size, "%d", s->crt_scanlines);
    } else if (strcmp(key, "crt_mask") == 0) {
        snprintf(out, (size_t)size, "%d", s->crt_mask);
    } else if (strcmp(key, "crt_mask_kind") == 0) {
        snprintf(out, (size_t)size, "%s", crt_mask_names[s->crt_mask_kind >= 0 && s->crt_mask_kind < 3 ? s->crt_mask_kind : 0]);
    } else if (strcmp(key, "crt_curvature") == 0) {
        snprintf(out, (size_t)size, "%d", s->crt_curvature);
    } else if (strcmp(key, "crt_glow") == 0) {
        snprintf(out, (size_t)size, "%d", s->crt_glow);
    } else if (strcmp(key, "fov") == 0) {
        snprintf(out, (size_t)size, "%d", s->fov);
    } else if (strcmp(key, "seamless_doors") == 0) {
        snprintf(out, (size_t)size, "%d", s->seamless_doors);
    } else if (strcmp(key, "geometry_fixes") == 0) {
        snprintf(out, (size_t)size, "%d", s->geometry_fixes);
    } else if (strcmp(key, "run_button") == 0) {
        snprintf(out, (size_t)size, "%d", s->run_button);
    } else if (strcmp(key, "walk_speed") == 0) {
        snprintf(out, (size_t)size, "%d", s->walk_speed);
    } else if (strcmp(key, "versus_opponent") == 0) {
        snprintf(out, (size_t)size, "%d", s->versus_opponent);
    } else if (strcmp(key, "versus_time") == 0) {
        snprintf(out, (size_t)size, "%d", s->versus_time);
    } else if (strcmp(key, "versus_damage_1p") == 0 || strcmp(key, "versus_damage_2p") == 0) {
        snprintf(out, (size_t)size, "%d", s->versus_damage[key[14] == '2']);
    } else if (strcmp(key, "versus_2d") == 0) {
        snprintf(out, (size_t)size, "%d", s->versus_2d);
    } else if (strcmp(key, "versus_balance") == 0) {
        snprintf(out, (size_t)size, "%d", s->versus_balance);
    } else if (strcmp(key, "skip_area_blackout") == 0) {
        snprintf(out, (size_t)size, "%d", s->skip_area_blackout);
    } else if (strcmp(key, "potions_first") == 0) {
        snprintf(out, (size_t)size, "%d", s->potions_first);
    } else if (strcmp(key, "item_categories") == 0) {
        snprintf(out, (size_t)size, "%d", s->item_categories);
    } else if (strcmp(key, "merged_equipment") == 0) {
        snprintf(out, (size_t)size, "%d", s->merged_equipment);
    } else if (strcmp(key, "pad_glyphs") == 0) {
        snprintf(out, (size_t)size, "%s", pad_glyphs_names[s->pad_glyphs]);
    } else if (strcmp(key, "controller_layout") == 0) {
        snprintf(out, (size_t)size, "%s", port_layout_id(s->controller_layout));
    } else if (strcmp(key, "japanese_controls") == 0) {
        snprintf(out, (size_t)size, "%d", s->japanese_controls);
    } else if (strcmp(key, "stick_controls") == 0) {
        snprintf(out, (size_t)size, "%s", stick_controls_names[s->stick_controls]);
    } else if (strcmp(key, "stick_turn_speed") == 0) {
        snprintf(out, (size_t)size, "%d", s->stick_turn_speed);
    } else if (strcmp(key, "stick_invert_x") == 0) {
        snprintf(out, (size_t)size, "%d", s->stick_invert_x);
    } else if (strcmp(key, "stick_invert_y") == 0) {
        snprintf(out, (size_t)size, "%d", s->stick_invert_y);
    } else if (strcmp(key, "hud_fade") == 0) {
        snprintf(out, (size_t)size, "%s", hud_fade_names[s->hud_fade]);
    } else if (strcmp(key, "status_display") == 0) {
        snprintf(out, (size_t)size, "%d", s->status_display);
    } else if (strcmp(key, "current_slot") == 0) {
        snprintf(out, (size_t)size, "%d", port_save_slot());
    } else if (strcmp(key, "auto_key") == 0) {
        snprintf(out, (size_t)size, "%d", s->auto_key);
    } else if (strcmp(key, "mute_footsteps") == 0) {
        snprintf(out, (size_t)size, "%d", s->mute_footsteps);
    } else if (strcmp(key, "fast_menu_loads") == 0) {
        snprintf(out, (size_t)size, "%d", s->fast_menu_loads);
    } else if (strcmp(key, "quick_interactions") == 0) {
        snprintf(out, (size_t)size, "%d", s->quick_interactions);
    } else if (strcmp(key, "game_speed") == 0) {
        snprintf(out, (size_t)size, "%d", s->game_speed);
    } else if (strcmp(key, "enemy_tracking") == 0) {
        snprintf(out, (size_t)size, "%s", enemy_tracking_names[s->enemy_tracking]);
    } else if (strcmp(key, "shot_leading") == 0) {
        snprintf(out, (size_t)size, "%d", s->shot_leading);
    } else if (strcmp(key, "instant_wasd") == 0) {
        snprintf(out, (size_t)size, "%d", s->instant_wasd);
    } else if (strcmp(key, "gpu") == 0) {
        snprintf(out, (size_t)size, "%s", s->gpu == RENDER_GPU_VULKAN ? "vulkan" : "gl");
    } else if (strcmp(key, "setup_version") == 0) {
        snprintf(out, (size_t)size, "%d", setup_version);
    } else if (strcmp(key, "preset") == 0) {
        snprintf(out, (size_t)size, "%s", port_preset_id(preset_picked));
    } else if (strcmp(key, "cheats_shown") == 0) {
        snprintf(out, (size_t)size, "%d", cheats_shown);
    } else if (port_stats_get_option(key, out, size) == 0) {
        /* (a stats_* key) */
    } else if (port_automap_get_option(key, out, size) == 0) {
        /* (an automap_* key) */
    } else {
        if (size > 0) {
            out[0] = 0;
        }
        return -1;
    }
    return 0;
}

const char *render_settings_file(void) {
    const char *p = render_settings.settings_path;

    return p != NULL && strcmp(p, "none") != 0 ? p : NULL;
}

int render_settings_found(void) {
    return settings_file_version > 0;
}

int render_setup_due(void) {
    return first_start_forced || setup_version < PORT_SETUP_VERSION;
}

int render_setup_forced(void) {
    return first_start_forced;
}

/* M2g: the command line's settings, applied after the settings file (the command line wins) */
#define CMDLINE_MAX 32
static struct {
    const char *key, *value;
} cmdline[CMDLINE_MAX];
static int cmdline_n;

/* the options that are settings: --option -> its settings file key */
static const struct {
    const char *option, *key;
} option_keys[] = {
    { "--renderer", "renderer" }, { "--render-scale", "scale" }, { "--render-filter", "filter" },
    { "--render-debug", "debug" }, { "--draw-distance", "draw_distance" }, { "--msaa", "msaa" },
    { "--supersample", "supersample" }, { "--aspect", "aspect" }, { "--window", "window" },
    { "--interpolate", "interpolate" }, { "--vsync", "vsync" }, { "--frame-cap", "frame_cap" },
    { "--display-hz", "display_hz" },
    { "--texture-aa", "texture_aa" }, { "--shield-size", "shield_size" }, { "--shield-ghost", "shield_ghost" },
    { "--smooth-shading", "smooth_shading" }, { "--texture-deband", "texture_deband" },
    { "--fog-shape", "fog_shape" }, { "--darkness", "darkness" }, { "--ssao", "ssao" }, { "--vignette", "vignette" },
    { "--film-grain", "film_grain" }, { "--fov", "fov" },
    { "--crt", "crt" }, { "--crt-scanlines", "crt_scanlines" }, { "--crt-mask", "crt_mask" },
    { "--crt-mask-kind", "crt_mask_kind" }, { "--crt-curvature", "crt_curvature" }, { "--crt-glow", "crt_glow" },
    { "--automap-trail", "automap_trail" },
    { "--auto-key", "auto_key" }, { "--fast-menu-loads", "fast_menu_loads" },
    { "--quick-interactions", "quick_interactions" },
    { "--skip-area-blackout", "skip_area_blackout" }, { "--seamless-doors", "seamless_doors" },
    { "--geometry-fixes", "geometry_fixes" },
    { "--run-button", "run_button" }, { "--walk-speed", "walk_speed" },
    { "--versus-opponent", "versus_opponent" }, { "--versus-time", "versus_time" },
    { "--versus-damage-1p", "versus_damage_1p" }, { "--versus-damage-2p", "versus_damage_2p" },
    { "--versus-2d", "versus_2d" }, { "--versus-balance", "versus_balance" },
    { "--game-speed", "game_speed" },
    { "--instant-wasd", "instant_wasd" },
    { "--enemy-tracking", "enemy_tracking" }, { "--shot-leading", "shot_leading" },
    { "--status-display", "status_display" },
    { "--hud-fade", "hud_fade" },
    { "--potions-first", "potions_first" }, { "--item-categories", "item_categories" },
    { "--merged-equipment", "merged_equipment" },
    { "--pad-glyphs", "pad_glyphs" },
    { "--controller-layout", "controller_layout" }, { "--japanese-controls", "japanese_controls" },
    { "--stick-controls", "stick_controls" }, { "--stick-turn-speed", "stick_turn_speed" },
    { "--stick-invert-x", "stick_invert_x" }, { "--stick-invert-y", "stick_invert_y" },
    { "--gpu", "gpu" },
    { "--volume", "volume" }, { "--music-volume", "music_volume" }, { "--sfx-volume", "sfx_volume" },
    { "--video-volume", "video_volume" }, { "--mute-footsteps", "mute_footsteps" },
};

static void cmdline_set(const char *key, const char *value) {
    if (cmdline_n < CMDLINE_MAX) {
        cmdline[cmdline_n].key = key;
        cmdline[cmdline_n].value = value;
        cmdline_n++;
    }
}

int render_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];
    const char *next = *i + 1 < argc ? argv[*i + 1] : NULL;
    size_t k;

    if (strcmp(arg, "--ps1-look") == 0) {
        render_settings.ps1_look = 1;
        cmdline_set("ps1_look", "1");
        return 1;
    }
    if (strcmp(arg, "--fullscreen") == 0) {
        cmdline_set("fullscreen", "1");
        return 1;
    }
    if (strcmp(arg, "--automap") == 0) {
        cmdline_set("automap", "1"); /* (docs/AUTOMAP.md: a setting, so the command line wins over the file) */
        return 1;
    }
    if (strcmp(arg, "--automap-cheats") == 0) {
        /* every cheat (settings: the command line wins over the file) */
        for (k = 0; port_automap_cheat_key((int)k) != NULL; k++) {
            cmdline_set(port_automap_cheat_key((int)k), "1");
        }
        return 1;
    }
    if (strcmp(arg, "--first-start") == 0) {
        first_start_forced = 1; /* (the setup at the start of play, whatever the file says, tests included) */
        return 1;
    }
    if (strcmp(arg, "--realtime") == 0) {
        render_settings.realtime = 1; /* (the headless timing harness; not a settings key) */
        return 1;
    }
    if (next == NULL) {
        return 0;
    }
    if (strcmp(arg, "--slow-picture") == 0) {
        render_settings.slow_picture_ms = atoi(next); /* (tests; not a settings key) */
        (*i)++;
        return 1;
    }
    for (k = 0; k < sizeof option_keys / sizeof option_keys[0]; k++) {
        if (strcmp(arg, option_keys[k].option) == 0) {
            break;
        }
    }
    if (strcmp(arg, "--preset") == 0) {
        preset_wanted = port_preset_of(next);
        if (preset_wanted < 0) {
            fprintf(stderr, "--preset wants original, balanced or modern, not %s\n", next);
            exit(1);
        }
        (*i)++;
        return 1;
    }
    if (strcmp(arg, "--automap-cheat") == 0) {
        char list[128], *name;

        snprintf(list, sizeof list, "%s", next);
        for (name = strtok(list, ","); name != NULL; name = strtok(NULL, ",")) {
            int c;

            for (c = 0; port_automap_cheat_name(c) != NULL && strcmp(port_automap_cheat_name(c), name) != 0; c++) {
            }
            if (port_automap_cheat_name(c) == NULL) {
                fprintf(stderr, "--automap-cheat wants reveal, items, mechanisms, creatures, secrets, hints or ids[,...], not %s\n",
                    name);
                exit(1);
            }
            cmdline_set(port_automap_cheat_key(c), "1");
        }
        (*i)++;
        return 1;
    }
    if (k < sizeof option_keys / sizeof option_keys[0]) {
        if (set_option(option_keys[k].key, next) != 0) {
            fprintf(stderr, "[render] %s %s: not a choice\n", arg, next);
            exit(1);
        }
        cmdline_set(option_keys[k].key, next);
    } else if (strcmp(arg, "--render-compare") == 0) {
        render_settings.compare_dir = next;
    } else if (strcmp(arg, "--render-compare-every") == 0) {
        render_settings.compare_every = atoi(next);
    } else if (strcmp(arg, "--render-compare-limit") == 0) {
        render_settings.compare_limit = atof(next);
    } else if (strcmp(arg, "--render-compare-look") == 0) {
        if (strcmp(next, "modern") != 0 && strcmp(next, "ps1") != 0) {
            fprintf(stderr, "[render] --render-compare-look %s: ps1 or modern\n", next);
            exit(1);
        }
        compare_modern = strcmp(next, "modern") == 0;
    } else if (strcmp(arg, "--render-compare-scale") == 0) {
        compare_scale = atoi(next);
        compare_scale = compare_scale < 1 ? 1 : compare_scale > 4 ? 4 : compare_scale;
    } else if (strcmp(arg, "--render-compare-all") == 0) {
        compare_all = atoi(next) != 0;
    } else if (strcmp(arg, "--render-compare-effects") == 0) {
        compare_effects = atoi(next) != 0;
    } else if (strcmp(arg, "--render-compare-from") == 0) {
        compare_from = (unsigned int)strtoul(next, NULL, 0);
    } else if (strcmp(arg, "--draw-only") == 0) {
        if (parse_paths(next, &render_settings.draw_only) != 0) {
            fprintf(stderr, "[render] --draw-only %s: paths are world, model, effect, 2d, frontend, other, all, none\n",
                next);
            exit(1);
        }
    } else if (strcmp(arg, "--render-settings") == 0) {
        render_settings.settings_path = next;
    } else if (strcmp(arg, "--print-settings") == 0) {
        print_settings = atoi(next) != 0;
    } else if (strcmp(arg, "--picture-log") == 0) {
        picture_log_path = next;
    } else if (strcmp(arg, "--dump-pictures") == 0) {
        dump_pictures_dir = next;
    } else if (strcmp(arg, "--dump-pictures-at") == 0) {
        if (sscanf(next, "%u:%u", &dump_pictures_from, &dump_pictures_to) != 2) {
            fprintf(stderr, "[render] --dump-pictures-at A:B (vblanks)\n");
            exit(1);
        }
    } else {
        return 0;
    }
    (*i)++;
    return 1;
}

const char *render_usage(void) {
    return "the renderer (docs/M2_CORE.md):\n"
           "  --renderer native|oracle  what is shown (default native; oracle: the M1 reference renderer, for\n"
           "                    the tests and comparisons, and shown when the native renderer cannot start)\n"
           "  --gpu gl|vulkan   the graphics API of the window and the native renderer (default vulkan, headless\n"
           "                    gl; vulkan: Vulkan 1.1, docs/VULKAN.md; GL when it does not start)\n"
           "  --render-scale N  native internal resolution N x 240 (default 0: the window's size)\n"
           "  --preset original|balanced|modern  apply a preset (docs/PRESETS.md) over the settings file, once,\n"
           "                    and save it there as the first-start setup's cards do (no setup then)\n"
           "  --first-start     show the first-start setup at the start of play (also headless or under a test's\n"
           "                    input: the tests of the setup)\n"
           "  --ps1-look        native: the PS1's picture (1x, snapped, affine, OT order, 15-bit, dither)\n"
           "  --render-filter nearest|bilinear|3point|sharp|bicubic  native: 3D texture filtering (default\n"
           "                    " FILTER_3D_DEFAULT_NAME "; sharp: crisp texels with smooth edges; bicubic: Catmull-Rom)\n"
           "  --shield-size N   native, modern: the first-person shield's size, 60..100 percent (default " SHIELD_SIZE_DEFAULT_NAME ")\n"
           "  --shield-ghost 0|1  native, modern: the first-person shield see-through, 65% opaque (default 0)\n"
           "  --texture-aa N    native: 3D textures averaged over a pixel's footprint where it covers several\n"
           "                    texels (distant, oblique faces): 1 (off), 2, 4, 8, 16 samples (default " TEXTURE_AA_DEFAULT_NAME ")\n"
           "  --run-button 0|1  a button to run (Left Shift, the left stick's click), as in King's Field II and III: it\n"
           "                    drains the gauges and lowers the defense (default 0; either renderer; docs/GAMEPLAY.md)\n"
           "  --walk-speed 50..100  with --run-button 1: the walk's speed in percent of the game's (default 80); running goes by it\n"
           "  --auto-key 0|1    examining a door locked with a key you carry unlocks it, as the item menu's use\n"
           "                    of the key would (default 1; 0: the PS1's; either renderer; docs/GAMEPLAY.md)\n"
           "  --fast-menu-loads 0|1  pause-menu pages (arrange items, creature book, equip info) switch at once:\n"
           "                    the load's pictures are hidden and its vblanks not paced (default 1 with a\n"
           "                    window, 0 headless; either renderer; docs/GAMEPLAY.md)\n"
           "  --quick-interactions 0|1  faster item pickup, dialogue, sign and warp animations; dialogue\n"
           "                    plays through without talking again; Examine or Cancel skips a line\n"
           "                    (default 1 with a window, 0 headless; docs/GAMEPLAY.md)\n"
           "  --skip-area-blackout 0|1  native: the world shows through the 2 seconds of black before an area's\n"
           "                    title (default 1; display only; 0 or the PS1 look: the PS1's black; docs/GAMEPLAY.md)\n"
           "  --status-display 0|1  native: the status icons as timers by the minimap (icon, bar, seconds left;\n"
           "                    default 1; display only; 0 or the PS1 look: the PS1's icons; docs/AUTOMAP.md)\n"
           "  --game-speed 80..200  the game's speed in percent: walking, enemies, timers (default 100, a typical speed on\n"
           "                    the PS1; 133 is its limit, and the default with --headless; docs/GAMEPLAY.md)\n"
           "  --instant-wasd 0|1  the walk keys at full speed at once (default 0; docs/CONTROLS.md)\n"
           "  --draw-distance N native, modern: extend the view N times (1..16; default 1: retail's fog and\n"
           "                    the map's range cut; creatures and objects keep retail's)\n"
           "  --render-debug vram|lighting|albedo|occlusion  native: show the VRAM store; or the 3D's light and\n"
           "                    depth cue alone on gray textures (lighting), its textures alone, unlit (albedo), or\n"
           "                    the ambient occlusion alone (occlusion, with --ssao)\n"
           "  --smooth-shading 0|1  native, modern: curved flat-lit world faces lit per corner (default " SMOOTH_SHADING_DEFAULT_NAME ")\n"
           "  --texture-deband 0|1  native, modern, filters sharp/nearest: dark texel steps smoothed (default " TEXTURE_DEBAND_DEFAULT_NAME ")\n"
           "  --fog-shape planar|radial  native, modern: the depth cue by camera z (retail) or by distance\n"
           "                    from the eye (default " FOG_RADIAL_DEFAULT_NAME ")\n"
           "  --darkness N      native, modern: deeper shadows, 0..100 (default " DARKNESS_DEFAULT_NAME ")\n"
           "  --ssao N          native, modern: ambient occlusion on the world, 0 (off)..100 (default " SSAO_DEFAULT_NAME ")\n"
           "  --vignette N, --film-grain N  native, modern: 0 (off)..100 (default " VIGNETTE_DEFAULT_NAME ", " FILM_GRAIN_DEFAULT_NAME ")\n"
           "  --crt off|subtle|strong|custom  native: the CRT filter over the game's picture (default off)\n"
           "  --crt-scanlines N, --crt-mask N, --crt-curvature N, --crt-glow N  with --crt custom: 0..100\n"
           "                    (default " CRT_SCANLINES_DEFAULT_NAME ", " CRT_MASK_DEFAULT_NAME ", " CRT_CURVATURE_DEFAULT_NAME ", " CRT_GLOW_DEFAULT_NAME ")\n"
           "  --crt-mask-kind aperture|slot|shadow  with --crt custom: the phosphor mask (default aperture)\n"
           "  --fov N           native, modern: horizontal field of view in degrees, measured at 4:3, 40..110\n"
           "                    (default 56, the PS1's)\n"
           "  --msaa N          native: multisampling of the 3D, 0 (off), 2, 4 (default) or 8\n"
           "  --supersample N   native: draw at N times the window and filter down (1..4; default 1: off)\n"
           "  --aspect A        native: the picture's shape: auto (default: the window's, Hor+, when wider\n"
           "                    than 4:3), 4:3, 16:9, 16:10, 21:9, ... (menus and movies stay 4:3)\n"
           "  --window WxH      the window's size, or maximized (the default; headless: the offscreen picture, 640x480)\n"
           "  --fullscreen      start fullscreen (F11 / Alt+Enter toggles)\n"
           "  --interpolate 0|1 native: in-between pictures over the game's ticks (default 1; the PS1 look: off)\n"
           "  --vsync 0|1       native, with a window: one picture per display refresh (default 1)\n"
           "  --frame-cap N     native: at most N pictures a second (default 0: none; with --vsync 0, uncapped)\n"
           "  --display-hz N    headless: pictures at a simulated N Hz display (tests; default 0: one per frame)\n"
           "  --realtime        headless: paced at real time, pictures capped by --frame-cap (timing harness)\n"
           "  --slow-picture MS  tests: every picture of the display loop takes MS longer, as on a slow GPU\n"
           "  --picture-log FILE  native: one line per picture (times, the factor, the camera, a creature)\n"
           "  --dump-pictures DIR, --dump-pictures-at A:B  native: every picture presented in vblanks A..B\n"
           "  --volume N, --music-volume N, --sfx-volume N, --video-volume N  the sound's volume, 0..100 percent\n"
           "                    (default 100): Master, and under it the music, the sound effects, and the movies'\n"
           "                    sound with the spoken lines (docs/AUDIO.md \"Volume\"); --dump-audio has all but Master\n"
           "  --mute-footsteps 0|1  your own footsteps not heard (default 0; creatures' steps stay; docs/AUDIO.md)\n"
           "  --render-settings FILE|none  the settings file (default: settings.ini in the data folder,\n"
           "                    read with a window; written with the defaults when missing): key = value\n"
           "                    lines of the options above (docs/M2_FEATURES.md); the command line wins\n"
           "  --print-settings 1  print every settings key's value as read (tests)\n"
           "  --render-compare DIR  show the oracle, draw native at 1x PS1 look beside it, compare\n"
           "                    each picture (DIR/compare.txt, PNGs of pictures over the limit)\n"
           "  --render-compare-every N, --render-compare-limit F  every Nth picture; the share of\n"
           "                    pixels allowed off by more than a 5-bit step (default 0.03)\n"
           "  --render-compare-look ps1|modern  native's look in the comparison (default ps1; modern: as\n"
           "                    played, 4:3); --render-compare-scale N: drawn at N x the oracle's size and\n"
           "                    filtered down (1..4, default 1); --render-compare-all 1: write every\n"
           "                    compared picture pair and index.txt (picture, vblank; tools/fx-compare);\n"
           "                    --render-compare-from V: only the pictures from vblank V;\n"
           "                    --render-compare-effects 1: count the pixels the effects change in native\n"
           "  --draw-only PATHS world,model,effect,2d,frontend,other,all,none: draw only these paths\n"
           "                    (the oracle too in --render-compare, in the comparison build)\n";
}

/* the settings file written when there is none (a session with a window): every key, at its default */
static const char settings_template[] =
    "# Shadow Tower PC: the renderer's settings (docs/M2_FEATURES.md). key = value; '#' starts a comment.\n"
    "# The command line's options (--msaa 8, --aspect 4:3, ...) win over this file.\n"
    "\n"
    "# the file's format, written by the game (leave it as it is)\n"
    "settings_version = " SETTINGS_VERSION_NAME "\n"
    "# native (the PC renderer) or oracle (the M1 reference renderer, kept for comparisons)\n"
    "renderer = native\n"
    "# the graphics API: vulkan (Vulkan 1.1; OpenGL when it does not start) or gl (OpenGL 3.3 / GLES 3.0); the F1\n"
    "# menu switches it live\n"
    "gpu = vulkan\n"
    "# the PS1's own picture: 320x240, wobble, dither, 20 fps, 4:3; turns every feature below off\n"
    "ps1_look = 0\n"
    "# the window at start: maximized, or its size (1280x720); and fullscreen at start (F11 or Alt+Enter toggles)\n"
    "window = maximized\n"
    "fullscreen = 0\n"
    "# the picture's shape: auto (the window's when wider than 4:3: widescreen, Hor+), or 4:3, 16:9, 21:9...\n"
    "aspect = auto\n"
    "# internal resolution: 0 the window's, N: N x 240 (sharp PS1 pixels at N times)\n"
    "scale = 0\n"
    "# multisampling of the 3D: 0 (off), 2, 4, 8\n"
    "msaa = 4\n"
    "# draw at N times the window and filter down: 1 (off) .. 4\n"
    "supersample = 1\n"
    "# the 3D's texture filtering: nearest|bilinear|3point|sharp|bicubic (sharp: crisp texels, smooth edges)\n"
    "filter = " FILTER_3D_DEFAULT_NAME "\n"
    "# 1 (retail's fog and map range) .. 16: the fog and the map's range extend N times\n"
    "draw_distance = 1\n"
    "# horizontal field of view in degrees, measured at 4:3 (wider screens see more at the sides),\n"
    "# 40 .. 110; 56 is the PS1's\n"
    "fov = 56\n"
    "# 3D textures averaged over a pixel's footprint on distant and oblique faces (no shimmer):\n"
    "# 1 (off), 2, 4, 8, 16 samples at most\n"
    "texture_aa = " TEXTURE_AA_DEFAULT_NAME "\n"
    "# the shield in the first-person view, 60 .. 100 percent of its size (modern only; 100 is the PS1's)\n"
    "shield_size = " SHIELD_SIZE_DEFAULT_NAME "\n"
    "# the first-person shield drawn see-through, 65% opaque (modern only): 0, 1\n"
    "shield_ghost = 0\n"
    "# lighting (docs/M2_LIGHTING.md), modern only:\n"
    "# curved flat-lit world faces (faceted pillars, caves) lit smoothly per corner: 0, 1\n"
    "smooth_shading = " SMOOTH_SHADING_DEFAULT_NAME "\n"
    "# filters sharp and nearest: the dark steps of the shadows painted into the textures smoothed: 0, 1\n"
    "texture_deband = " TEXTURE_DEBAND_DEFAULT_NAME "\n"
    "# the darkness around the player by camera depth (planar: the PS1's) or by distance from the eye (radial)\n"
    "fog_shape = " FOG_RADIAL_DEFAULT_NAME "\n"
    "# deeper shadows: 0 (the PS1's) .. 100; black is not crushed, mids and highlights kept\n"
    "darkness = " DARKNESS_DEFAULT_NAME "\n"
    "# ambient occlusion on the world (corners, pillar bases): 0 (off) .. 100\n"
    "ssao = " SSAO_DEFAULT_NAME "\n"
    "# darker picture corners, and animated film grain: 0 (off) .. 100\n"
    "vignette = " VIGNETTE_DEFAULT_NAME "\n"
    "film_grain = " FILM_GRAIN_DEFAULT_NAME "\n"
    "# the CRT filter over the game's picture (the HUD too; not the menus): off, subtle, strong, or custom (the\n"
    "# crt_* values below: scanlines, mask strength, curvature, glow 0..100; mask kind aperture, slot, shadow).\n"
    "# The PS1 look too\n"
    "crt = off\n"
    "crt_scanlines = " CRT_SCANLINES_DEFAULT_NAME "\n"
    "crt_mask = " CRT_MASK_DEFAULT_NAME "\n"
    "crt_mask_kind = aperture\n"
    "crt_curvature = " CRT_CURVATURE_DEFAULT_NAME "\n"
    "crt_glow = " CRT_GLOW_DEFAULT_NAME "\n"
    "# none, vram (the VRAM store over the picture), lighting (light alone), albedo (textures alone),\n"
    "# occlusion (the ambient occlusion alone)\n"
    "debug = none\n"
    "# high frame rate: pictures between the game's ticks, interpolated (1), or the ticks as they are (0)\n"
    "interpolate = 1\n"
    "# one picture per display refresh (1), or as many as the frame cap allows (0)\n"
    "vsync = 1\n"
    "# at most N pictures a second (0: no cap)\n"
    "frame_cap = 0\n"
    "# gameplay (docs/GAMEPLAY.md): no black screen for 2 seconds before an area's title, the world shows (1;\n"
    "# the native renderer, display only); 0: the PS1's blackout. The PS1 look restores the PS1's\n"
    "skip_area_blackout = 1\n"
    "# a door to another area opens onto that area, seen through the doorway and walked into, with no black\n"
    "# screen (1; the native renderer); 0 (default): the PS1's doors. The PS1 look restores the PS1's\n"
    "seamless_doors = 0\n"
    "# a button to run (1; the key is `run` in [controls]): faster, but it empties the weapon and magic gauges, keeps you from\n"
    "# attacking and lowers your defense; 0 (default): the PS1's, no running\n"
    "run_button = 0\n"
    "# with run_button: the speed you walk at, in percent of the game's, 50..100; running is 1.68 times it\n"
    "walk_speed = 80\n"
    "# faces the game's models lack, so that one sees through them, stretched textures and an uneven stairway mended\n"
    "# (1; the native renderer); 0 (default): as on the disc. The PS1 look restores the PS1's\n"
    "geometry_fixes = 0\n"
    "# the status icons (ailments, timed effects) as a list by the minimap: icon, a bar of the time left, seconds\n"
    "# (1; the native renderer, display only); 0: the PS1's icons. The PS1 look restores the PS1's\n"
    "status_display = 1\n"
    "# the HUD (HP, MP, the gauges, status icons or timers, the minimap) after a few quiet seconds: off (always shown),\n"
    "# dim or hide; it comes back when something happens (the native renderer, display only). Not in the PS1 look\n"
    "hud_fade = off\n"
    "# gameplay (docs/GAMEPLAY.md): examining a door locked with a key you carry unlocks it, as using the key from\n"
    "# the item menu would (1); 0: use the key from the menu, as on the PS1\n"
    "auto_key = 1\n"
    "# gameplay: the item use page lists the healing and magic potions first (1); 0: in the\n"
    "# PS1's order\n"
    "potions_first = 1\n"
    "# the item use menu groups items by category (1); 0: one list, as on the PS1\n"
    "item_categories = 0\n"
    "# EQUIP and EQUIP INFO are one screen: the figure, every slot by name, and a list to choose from (1);\n"
    "# 0: two screens, as on the PS1\n"
    "merged_equipment = 0\n"
    "# gameplay (docs/GAMEPLAY.md): pause-menu pages (arrange items, creature book, equip info) switch at once:\n"
    "# the load's pictures are hidden and its vblanks not paced (1); 0: the loading picture and the wait, as on the\n"
    "# PS1. The game runs every vblank either way\n"
    "fast_menu_loads = 1\n"
    "# gameplay (docs/GAMEPLAY.md): faster item pickup, dialogue, sign and warp animations; dialogue plays\n"
    "# through without talking again; Examine or Cancel skips a line (1); 0: as on the PS1\n"
    "quick_interactions = 1\n"
    "# the extended stats (docs/STATS.md): panels beside the item screens with the figures the game keeps from you\n"
    "# (1; 0: none); the hidden effects box; how much they tell (0: the item's own figures and the compare, 1:\n"
    "# + hidden effects and formulas, 2: + creatures' weaknesses before you meet them)\n"
    "stats_overlay = 1\n"
    "stats_special = 1\n"
    "stats_spoilers = 1\n"
    "# the game's speed in percent (walking, turning, enemies, timers; not the music), 80 to 200. 100 is a typical\n"
    "# speed on the PS1, which slowed down in heavy scenes; 133 is the most it ever ran at\n"
    "game_speed = 100\n"
    "# the sound's volume in percent (Master), over the three below\n"
    "volume = 100\n"
    "# the music's volume in percent (the title's, the opening text's)\n"
    "music_volume = 100\n"
    "# the sound effects' volume in percent\n"
    "sfx_volume = 100\n"
    "# the volume of the movies' sound and the spoken lines, in percent\n"
    "video_volume = 100\n"
    "# your own footsteps not heard (1); creatures' steps and every other sound stay. 0: heard, as on the PS1\n"
    "mute_footsteps = 0\n"
    "# the F1 menu: a pictures-a-second counter (show_fps), its size in percent (ui_scale)\n"
    "show_fps = 0\n"
    "ui_scale = 100\n"
    "# the language of Zeptar's menus and messages: auto (the disc's), en or ja\n"
    "menu_language = auto\n"
    "# the controller's button pictures in the prompts (the F1 menu, the save screens, the setup, the hint, the\n"
    "# automap): auto (the controller in use: a PlayStation's, a Switch's, any other the Xbox's; the keys while the\n"
    "# keyboard or mouse is in use), or always playstation (the game's own buttons), xbox or switch (drawn in the\n"
    "# game's style)\n"
    "pad_glyphs = auto\n"
    "# the walk keys (W A S D) reach full speed at once (1); 0: they speed up and slow down as the game's walking does\n"
    "instant_wasd = 0\n"
    "# gameplay (docs/GAMEPLAY.md): enemies keep up with a player who turns faster than the PS1's pad: auto (they follow\n"
    "# you as they turn, and turn faster, while you turn with a mouse or with a stick over 100) or off\n"
    "enemy_tracking = off\n"
    "# gameplay: enemies aim their shots ahead of you as you move (1); 0: at where you stand, as on the PS1\n"
    "shot_leading = 0\n"
    "# the controller's buttons (docs/CONTROLS.md): souls (the menu's Modern: the hands on the bumpers, magic on the\n"
    "# triggers), souls_triggers (Modern (Triggers): the other way round) or classic (Original: the PS1's own\n"
    "# buttons). A change puts that layout's buttons into [controls]; the first two turn twin sticks on\n"
    "controller_layout = souls\n"
    "# the Japanese release's buttons (docs/CONTROLS.md): Circle confirms and examines, Cross goes back and has the quick\n"
    "# items (1); 0: the other way round, as in the North American release\n"
    "japanese_controls = 0\n"
    "# a controller's sticks in play (docs/CONTROLS.md), both analog: tank (the left stick walks and turns, the right\n"
    "# looks up and down) or twin (the left walks and steps sideways, the right turns and looks); twin's turn and\n"
    "# look speed in percent of the game's (100 .. 300); the right stick's left / right and up / down swapped (1)\n"
    "stick_controls = twin\n"
    "stick_turn_speed = 100\n"
    "stick_invert_x = 0\n"
    "stick_invert_y = 0\n"
    "# the automap (docs/AUTOMAP.md): on (1) or off; the corner minimap, its corner (0 top right, 1 bottom right,\n"
    "# 2 top left, 3 bottom left), size (percent of the picture's height), zoom (blocks from its centre to its edge)\n"
    "# and opacity; the full map's opacity; the game holds still while the full map is open (1)\n"
    "automap = 0\n"
    "automap_minimap = 1\n"
    "automap_minimap_corner = 1\n"
    "automap_minimap_size = 24\n"
    "automap_minimap_zoom = 3\n"
    "automap_minimap_opacity = 85\n"
    "automap_full_opacity = 92\n"
    "automap_pause = 1\n"
    "# the trail your walking leaves on the automap: full (all of it), recent (only the last 60 steps,\n"
    "# half a block each, about 2 a second of walking, fading behind you), off\n"
    "automap_trail = full\n"
    "# the automap's cheats, in place of an online guide (all 0: off): the whole map through the fog; items on\n"
    "# the ground, hidden ones too, and what creatures may drop; mechanisms, switches and key slots; the creatures,\n"
    "# waiting ones too, named; what the areas' scripts change; the\n"
    "# guide's hand-written hints; the table entries' ids on hover (to write a hint: docs/AUTOMAP.md)\n"
    "automap_cheat_reveal = 0\n"
    "automap_cheat_items = 0\n"
    "automap_cheat_mechanisms = 0\n"
    "automap_cheat_creatures = 0\n"
    "automap_cheat_secrets = 0\n"
    "automap_cheat_hints = 0\n"
    "automap_cheat_ids = 0\n"
    "# the first-start setup (docs/PRESETS.md): the version you went through (0: not yet, so it shows at the next\n"
    "# start), and the preset you picked there (none, original, balanced, modern: shown in F1, it sets nothing)\n"
    "setup_version = 0\n"
    "preset = none\n"
    "# the F1 menu shows its Cheats section (five clicks on the ZEPTAR name show or hide it)\n"
    "cheats_shown = 0\n";

/* ---- the settings file's one writer ----------------------------------------------------------------- *
 * The file's layout: the general keys first (the renderer's, the menu's: no section), then each [section]
 * ([controls]: port/platform/controls.c). Both savers (render_settings_save, port_controls_save) rewrite the whole
 * file through settings_write, which keeps that layout: a changed key's line replaced where it is (its comment
 * after the value kept), a changed key the file lacks added at the end of the general part with the template's
 * comment above it, the other lines, comments and unknown keys as they are. A general key found inside [controls]
 * (the files earlier builds wrote: the renderer appended its new keys after the controls section) moves back to
 * the general part, so such a file heals at its next save. */

typedef struct {
    char **v;
    int n, cap;
} Lines;

static void lines_add(Lines *l, const char *s) {
    size_t n = strlen(s) + 1;

    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->v = realloc(l->v, sizeof *l->v * (size_t)l->cap);
    }
    l->v[l->n] = malloc(n);
    memcpy(l->v[l->n++], s, n);
}

static void lines_set(Lines *l, int i, const char *s) {
    size_t n = strlen(s) + 1;

    free(l->v[i]);
    l->v[i] = malloc(n);
    memcpy(l->v[i], s, n);
}

static void lines_free(Lines *l) {
    int i;

    for (i = 0; i < l->n; i++) {
        free(l->v[i]);
    }
    free(l->v);
    memset(l, 0, sizeof *l);
}

/* the key of a "key = value" line (not a comment, not a section) into key; 1 when it is one */
static int line_key(const char *line, char key[64]) {
    int n = 0;

    return line[0] != '#' && sscanf(line, " %63[a-z_0-9] =%n", key, &n) == 1 && n > 0;
}

/* the section a "[name]" line opens: 'c' [controls], 'r' [render] (read as the general part), 'o' another; 0:
 * not a section line */
static int line_section(const char *line) {
    while (*line == ' ' || *line == '\t') {
        line++;
    }
    if (*line != '[') {
        return 0;
    }
    return strncmp(line, "[controls]", 10) == 0 ? 'c' : strncmp(line, "[render]", 8) == 0 ? 'r' : 'o';
}

static int blank_line(const char *line) {
    while (*line == ' ' || *line == '\t' || *line == '\r' || *line == '\n') {
        line++;
    }
    return *line == 0;
}

/* line (a "key = ..." line) with value, its comment after the value kept */
static void value_line(const char *line, const char *key, const char *value, char *out, size_t size) {
    const char *eq = strchr(line, '=');
    const char *comment = eq != NULL ? strchr(eq, '#') : NULL;

    snprintf(out, size, "%s = %s%s%s", key, value, comment != NULL ? "  " : "", comment != NULL ? comment : "\n");
}

/* line (a "key = ..." line of a changed key) with the key's current value, its comment after the value kept */
static void changed_line(const char *line, const char *key, char *out, size_t size) {
    char value[128];

    render_get_option(key, value, sizeof value);
    value_line(line, key, value, out, size);
}

/* s inserted into l before line at */
static void lines_insert(Lines *l, int at, const char *s) {
    int i;

    lines_add(l, s);
    for (i = l->n - 1; i > at; i--) {
        char *t = l->v[i];

        l->v[i] = l->v[i - 1];
        l->v[i - 1] = t;
    }
}

/* the comments of the keys the template leaves out (a new file lists them only once a player changes them) */
static const struct {
    const char *key, *comment;
} untemplated_comments[] = {
    { "current_slot", "# the save slot played (saves/slotNN in the data folder: F2 / F4's quick saves), 1 ..;\n"
                      "# --save-slot N chooses it, and the next session starts in it\n" },
    { "versus_opponent", "# versus mode's opponent (chosen on its setup page): 0 a second player, 1 the computer at its easy\n"
                         "# level, 2 normal, 3 hard\n" },
    { "versus_time", "# versus mode: a round's seconds, 10..99 (the PS1's: 30); 0: no limit\n" },
    { "versus_damage_1p", "# versus mode: the damage player 1's fighter does, 10..400 percent\n" },
    { "versus_damage_2p", "# versus mode: the damage player 2's or the computer's fighter does, 10..400 percent\n" },
    { "versus_2d", "# versus mode: 1: a 2D fighting game's controls, 0: the game's\n" },
    { "versus_balance", "# versus mode: 1: the creatures' hit points and damage evened out, 0: the game's\n" },
};

/* keys earlier builds wrote that mean nothing now: read without a word, and left out (with the comment right above
 * them) when the file is written */
static const char *const retired_keys[] = {
    "save_slot", /* the F6 slot of the quick saves (0..9), until 2026-12-12: the save slots replaced it */
    "stats_side", "stats_scale", /* the stats panels' place and size, until 2026-12-25: they are pages of the screen now */
    /* until 2026-12-26, one behaviour for everyone now (docs/F1_MENU.md, "Settings that went") */
    "filter_2d", "filter_picture", "sharpness", "dither", "draw_to_fog", "message_dim", /* the picture */
    "extrapolate_camera", "smooth_texture_anim",
    "menu_pause", "two_handed_note", "versus_prompts", "stats_compare", "fix_magic_attack_display",
    "automap_minimap_area_name", "automap_fog_reach", "automap_trail_steps",
    "mouse_lead", "menu_mouse", /* ([controls]) */
};

static int retired_key(const char *key) {
    size_t u;

    for (u = 0; u < sizeof retired_keys / sizeof retired_keys[0]; u++) {
        if (strcmp(retired_keys[u], key) == 0) {
            return 1;
        }
    }
    return 0;
}

/* the comment lines right above key's line in the settings template, added to l */
static void add_template_comment(Lines *l, const char *key) {
    const char *t = settings_template, *block = NULL;
    char line[512], k[64];
    size_t u;

    for (u = 0; u < sizeof untemplated_comments / sizeof untemplated_comments[0]; u++) {
        if (strcmp(untemplated_comments[u].key, key) == 0) {
            const char *c = untemplated_comments[u].comment;

            while (*c != 0) {
                const char *e = strchr(c, '\n');

                snprintf(line, sizeof line, "%.*s", (int)(e - c + 1), c);
                lines_add(l, line);
                c = e + 1;
            }
            return;
        }
    }

    while (*t != 0) {
        const char *nl = strchr(t, '\n');
        size_t n = nl != NULL ? (size_t)(nl - t + 1) : strlen(t);

        snprintf(line, sizeof line, "%.*s", (int)n, t);
        if (line[0] == '#') {
            block = block != NULL ? block : t;
        } else if (line_key(line, k) && strcmp(k, key) == 0) {
            while (block != NULL && block < t) {
                const char *e = strchr(block, '\n');

                snprintf(line, sizeof line, "%.*s", (int)(e - block + 1), block);
                lines_add(l, line);
                block = e + 1;
            }
            return;
        } else {
            block = NULL;
        }
        t += n;
    }
}

/* line i of l (a key the template leaves out) and its untemplated comment right above it marked "\002": not
 * written (settings_write) */
static void drop_untemplated(Lines *l, int i) {
    char key[64];
    size_t u;

    line_key(l->v[i], key);
    lines_set(l, i, "\002");
    for (u = 0; u < sizeof untemplated_comments / sizeof untemplated_comments[0]; u++) {
        const char *c = untemplated_comments[u].comment, *e;
        int lines = 0, j;

        if (strcmp(untemplated_comments[u].key, key) != 0) {
            continue;
        }
        for (e = c; *e != 0; e++) {
            lines += *e == '\n';
        }
        if (i < lines) {
            return;
        }
        for (j = 0; j < lines; j++, c = strchr(c, '\n') + 1) {
            if (strncmp(l->v[i - lines + j], c, (size_t)(strchr(c, '\n') - c + 1)) != 0) {
                return; /* (another comment: kept) */
            }
        }
        for (j = i - lines; j < i; j++) {
            lines_set(l, j, "\002");
        }
    }
}

/* the whole file rewritten in its layout; with_controls: the [controls] section written afresh from the controls'
 * state (port_controls_save), else kept as the file has it */
static int settings_write(int with_controls) {
    const char *path = render_settings_file();
    Lines general = { 0 }, tail = { 0 }, moved = { 0 };
    char line[1024], key[64], out[1200], tmp[1100];
    int region = 0, i, j, has_controls = 0, any_out = 0, blanks = 0;
    FILE *f;

    if (path == NULL) {
        return -1;
    }
    /* the file's lines: the general part, the sections after it ("\001controls" where [controls] is written
     * afresh), the general keys found in [controls] */
    if ((f = fopen(path, "r")) != NULL) {
        while (fgets(line, sizeof line, f)) {
            int s = line_section(line);

            if (s != 0) {
                region = s;
                if (s == 'c' && with_controls) {
                    if (!has_controls) {
                        lines_add(&tail, "\001controls"); /* (a second [controls] joins the first) */
                    }
                    has_controls = 1;
                } else {
                    lines_add(&tail, line);
                }
                continue;
            }
            if (region == 0) {
                lines_add(&general, line);
            } else if (region == 'c') {
                if (line_key(line, key) && retired_key(key)) {
                    /* (out, with its comment, which would otherwise stay behind in the section) */
                    while (!with_controls && tail.n > 0 && tail.v[tail.n - 1][0] == '#') {
                        free(tail.v[--tail.n]);
                    }
                } else if (line_key(line, key) && !port_controls_is_key(key)) {
                    lines_add(&moved, line);
                } else if (!with_controls) {
                    lines_add(&tail, line);
                }
            } else {
                lines_add(&tail, line);
            }
        }
        fclose(f);
    }
    if (with_controls && !has_controls) {
        lines_add(&tail, "\001controls");
    }
    /* the general part without its blank end, then the moved keys: over the same key's line (a moved key was
     * written later, and the loader takes the last), else at its end */
    while (general.n > 0 && blank_line(general.v[general.n - 1])) {
        free(general.v[--general.n]);
    }
    for (i = 0; i < moved.n; i++) {
        char k2[64];
        int at = -1;

        line_key(moved.v[i], key);
        for (j = 0; j < general.n; j++) {
            if (line_key(general.v[j], k2) && strcmp(k2, key) == 0) {
                at = j;
            }
        }
        if (at >= 0) {
            lines_set(&general, at, moved.v[i]);
        } else {
            add_template_comment(&general, key);
            lines_add(&general, moved.v[i]);
        }
    }
    /* the changed keys: every line of theirs in the general part (and a [render] section) takes the new value;
     * a changed key the file lacks goes at the general part's end, under its template comment. A file older than
     * settings_version 2 (the migration, read_settings) also has its renderer lines rewritten: with the renderer
     * it was read as (a template's renderer = oracle becomes native), so that the line says what is read once the
     * file is current */
    {
        unsigned char present[OPTION_COUNT];
        Lines *parts[2] = { &general, &tail };
        int p, version = 1, version_at = -1, first_key = -1;

        for (j = 0; j < general.n; j++) {
            if (line_key(general.v[j], key)) {
                if (strcmp(key, "settings_version") == 0) {
                    const char *eq = strchr(general.v[j], '=');

                    version = eq != NULL ? atoi(eq + 1) : 1;
                    version_at = j;
                } else if (first_key < 0) {
                    first_key = j;
                }
            }
        }
        memset(present, 0, sizeof present);
        for (p = 0; p < 2; p++) {
            int r = 0;

            for (j = 0; j < parts[p]->n; j++) {
                int s = line_section(parts[p]->v[j]), k;

                if (s != 0 || parts[p]->v[j][0] == '\001') {
                    r = parts[p]->v[j][0] == '\001' ? 'c' : s;
                    continue;
                }
                if ((p == 0 || r == 'r') && line_key(parts[p]->v[j], key) && retired_key(key)) {
                    int c, shared = strcmp(key, "menu_pause") == 0;

                    /* (out, with its comment: the '#' lines right above it, but menu_pause's, which was show_fps's and
                     * ui_scale's too) */
                    for (c = j - 1; !shared && c >= 0 && parts[p]->v[c][0] == '#'; c--) {
                        lines_set(parts[p], c, "\002");
                    }
                    lines_set(parts[p], j, "\002");
                    continue;
                }
                if ((p == 0 || r == 'r') && line_key(parts[p]->v[j], key) && (k = option_index(key)) >= 0) {
                    present[k] = 1;
                    if (option_changed[k] && strcmp(key, "current_slot") == 0 &&
                            port_save_slot() == PORT_SAVE_SLOT_DEFAULT) {
                        drop_untemplated(parts[p], j); /* (back at its default: out of the file, as before) */
                    } else if (option_changed[k]) {
                        changed_line(parts[p]->v[j], key, out, sizeof out);
                        lines_set(parts[p], j, out);
                    } else if (version < SETTINGS_VERSION && strcmp(key, "renderer") == 0) {
                        value_line(parts[p]->v[j], key, settings_file_mode == RENDER_NATIVE ? "native" : "oracle",
                            out, sizeof out);
                        lines_set(parts[p], j, out);
                    }
                }
            }
        }
        for (i = 0; i < OPTION_COUNT; i++) {
            /* (the slot is not in the template: at its default it stays out, as a new file has it) */
            if (option_changed[i] && !present[i] &&
                    !(strcmp(option_names[i], "current_slot") == 0 && port_save_slot() == PORT_SAVE_SLOT_DEFAULT)) {
                add_template_comment(&general, option_names[i]);
                snprintf(line, sizeof line, "%s = \n", option_names[i]);
                changed_line(line, option_names[i], out, sizeof out);
                lines_add(&general, out);
            }
        }
        /* the format's version: its line set, else added above the first key (and its comment) */
        if (version_at >= 0) {
            value_line(general.v[version_at], "settings_version", SETTINGS_VERSION_NAME, out, sizeof out);
            lines_set(&general, version_at, out);
        } else {
            Lines head = { 0 };

            add_template_comment(&head, "settings_version");
            lines_add(&head, "settings_version = " SETTINGS_VERSION_NAME "\n");
            if (first_key < 0) {
                first_key = general.n;
            }
            while (first_key > 0 && general.v[first_key - 1][0] == '#') {
                first_key--; /* (above the first key's comment) */
            }
            for (i = head.n - 1; i >= 0; i--) {
                lines_insert(&general, first_key, head.v[i]);
            }
            lines_free(&head);
        }
    }
    /* written beside, then over the file: one blank line before each section, none at the end */
    snprintf(tmp, sizeof tmp, "%s.part", path);
    if ((f = fopen(tmp, "w")) == NULL) {
        lines_free(&general), lines_free(&tail), lines_free(&moved);
        port_log("[settings] cannot write %s\n", tmp);
        return -1;
    }
    for (i = 0; i < general.n + tail.n; i++) {
        const char *l = i < general.n ? general.v[i] : tail.v[i - general.n];

        if (l[0] == '\002') {
            continue; /* (dropped: drop_untemplated) */
        }
        if (blank_line(l)) {
            blanks++;
            continue;
        }
        if (line_section(l) != 0 || l[0] == '\001') {
            blanks = any_out ? 1 : 0;
        }
        for (; blanks > 0; blanks--) {
            fputc('\n', f);
        }
        if (l[0] == '\001') {
            port_controls_write_section(f);
        } else {
            fputs(l, f);
            if (l[strlen(l) - 1] != '\n') {
                fputc('\n', f);
            }
        }
        any_out = 1;
    }
    lines_free(&general), lines_free(&tail), lines_free(&moved);
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    remove(path); /* (Windows' rename does not replace) */
    if (rename(tmp, path) != 0) {
        port_log("[settings] cannot replace %s\n", path);
        return -1;
    }
    return 0;
}

int render_settings_save(void) {
    int i, any = 0;

    for (i = 0; i < OPTION_COUNT; i++) {
        any |= option_changed[i];
    }
    if (!any) {
        return 0;
    }
    return settings_write(0);
}

int render_settings_write_controls(void) {
    return settings_write(1);
}

/* --print-settings 1: every general key's value and the [controls] section as the file would have them (tests) */

void render_settings_print(void) {
    char value[128];
    int i;

    if (!print_settings) {
        return;
    }
    for (i = 0; i < OPTION_COUNT; i++) {
        render_get_option(option_names[i], value, sizeof value);
        printf("[settings] %s = %s\n", option_names[i], value);
    }
    port_controls_write_section(stdout);
    fflush(stdout);
}

/* Until settings_version 3 game_speed was in percent of the PS1's limit, 60 .. 150, and 100 the default that every file
 * was written with: that one becomes today's 100. Any other was chosen, and goes on at the speed it was */
#define SPEED_FROM_LIMIT_VERSION 3
static void read_game_speed(const char *path, const char *value, int version) {
    char today[16];
    char *end;
    long old = strtol(value, &end, 10);

    if (version < SPEED_FROM_LIMIT_VERSION && *end == 0 && old >= 60 && old <= 150) {
        snprintf(today, sizeof today, "%ld", old == 100 ? 100L : (old * 4 + 1) / 3);
        value = today;
        option_changed[option_index("game_speed")] = 1; /* (the next save writes it) */
    }
    if (set_option("game_speed", value) != 0) {
        port_log("[render] %s: ignoring game_speed = %s\n", path, value);
    }
}

/* the file's keys into render_settings. The migration (settings_version): a file without the key (or an older
 * one) was written by a build whose template said renderer = oracle while the oracle was the default, so its
 * renderer = oracle is not a choice: it is read as unset (native). renderer = native, and every other key, read
 * as they are */
static void read_settings(const char *path, int write_missing) {
    FILE *f = fopen(path, "r");
    char line[256], renderer[16] = "", sticks[16] = "", speed[16] = "";
    int section = 0; /* line_section's: 0 or 'r' (the general part), 'c' [controls], 'o' another */
    int version = 1, file_has_layout = 0;

    if (f == NULL) {
        if (write_missing && (f = fopen(path, "w")) != NULL) {
            fputs(settings_template, f);
            fclose(f);
            port_log("[render] wrote the default settings to %s\n", path);
        }
        settings_file_version = 0;
        return; /* (no file: the defaults) */
    }
    while (fgets(line, sizeof line, f)) {
        char key[64], value[128];
        const char *p = line;

        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '[') {
            /* a section: the general keys are before any (or in [render]); [controls] is
             * port/platform/controls.c's, but a key there the controls do not know is a general key that an earlier
             * build's save appended after the section (settings_write moves it back) */
            section = line_section(p);
            continue;
        }
        if (section == 'c' && sscanf(line, " %63[a-z_0-9] =", key) == 1 && port_controls_is_key(key)) {
            continue;
        }
        if (section == 'o' || line[0] == '#' || sscanf(line, " %63[a-z_0-9] = %127[^ \t\r\n#]", key, value) != 2) {
            continue;
        }
        if (strcmp(key, "settings_version") == 0) {
            version = atoi(value);
            continue;
        }
        if (retired_key(key)) {
            continue; /* (settings_write leaves it out) */
        }
        if (strcmp(key, "renderer") == 0) {
            snprintf(renderer, sizeof renderer, "%.*s", (int)sizeof renderer - 1, value); /* (applied below, once the version is known) */
            continue;
        }
        if (strcmp(key, "game_speed") == 0) {
            snprintf(speed, sizeof speed, "%.*s", (int)sizeof speed - 1, value); /* (by the version, below) */
            continue;
        }
        if (strcmp(key, "stick_controls") == 0) {
            snprintf(sticks, sizeof sticks, "%.*s", (int)sizeof sticks - 1, value); /* (after the layout, below) */
            continue;
        }
        if (set_option(key, value) != 0) {
            port_log("[render] %s: ignoring %s = %s\n", path, key, value);
        } else if (strcmp(key, "controller_layout") == 0) {
            file_has_layout = 1;
            if (strcmp(value, port_layout_id(render_settings.controller_layout)) != 0) {
                option_changed[option_index(key)] = 1; /* (an older name: the next save writes today's) */
            }
        }
    }
    fclose(f);
    /* (a file without controller_layout is from before the layouts: its stick_controls is the old template's) */
    if (sticks[0] != 0 && file_has_layout && set_option("stick_controls", sticks) != 0) {
        port_log("[render] %s: ignoring stick_controls = %s\n", path, sticks);
    }
    settings_file_version = version;
    if (speed[0] != 0) {
        read_game_speed(path, speed, version);
    }
    if (renderer[0] != 0) {
        if (version < 2 && strcmp(renderer, "oracle") == 0) {
            port_log("[render] %s: renderer = oracle read as the default, native (the file is older than "
                     "settings_version 2, whose template wrote it; choose the oracle again to keep it)\n", path);
        } else if (set_option("renderer", renderer) != 0) {
            port_log("[render] %s: ignoring renderer = %s\n", path, renderer);
        }
    }
    settings_file_mode = render_settings.mode;
}

static void compare_report(void);
static void pictures_report(void);

/* a record closes: its tick's even time, and the mouse's turn in its tick (the rendered camera's lead,
 * docs/CONTROLS.md) */
static void close_hook(RFrame *f) {
    f->late = port_tick_fraction();
    port_controls_camera_turn(&f->mouse_yaw, &f->mouse_pitch);
}

/* a picture starts: the tick's game logic is over */
static void frame_open_hook(void) {
    st_cinematic_harm_end(); /* (nothing unless the cinematic camera flies) */
    st_quick_items_frame_open();
}

int render_options_done(void) {
    int i;

    if (render_settings.game_speed < 0) { /* (a test, a comparison: the PS1's tick, three vblanks) */
        render_settings.game_speed = port_options.headless ? PORT_GAME_SPEED_PS1 : PORT_GAME_SPEED_DEFAULT;
    }

    /* the settings file, then the command line over it. A session with a window reads (and creates) the data
     * folder's settings.ini; a headless run (the tests) only the file --render-settings names */
    if (render_settings.settings_path != NULL && strcmp(render_settings.settings_path, "none") != 0) {
        read_settings(render_settings.settings_path, 0);
    } else if (render_settings.settings_path == NULL && !port_options.headless) {
        static char path[1024];

        port_data_folder(path, sizeof path - 16, NULL, 1);
        strcat(path, "/settings.ini");
        render_settings.settings_path = path;
        read_settings(path, 1);
        /* an older file moves to the current format now (settings_version and its renderer line: the migration,
         * read_settings), so that what it says is what is read. Only the data folder's file: a file the
         * command line names (the tests' fixtures) is only read */
        if (settings_file_version > 0 && settings_file_version < SETTINGS_VERSION && settings_write(0) == 0) {
            port_log("[render] %s: moved to settings_version %d\n", path, SETTINGS_VERSION);
        }
    }
    /* --preset: its values over the file's, kept as the setup's cards keep them (written into the file, when there
     * is one), before the command line's options, which still win */
    if (preset_wanted >= 0) {
        char version[16];

        for (i = 0; i < port_preset_key_count(); i++) {
            render_set_option(port_preset_key(i), port_preset_value(preset_wanted, i));
        }
        snprintf(version, sizeof version, "%d", PORT_SETUP_VERSION);
        render_set_option("setup_version", version);
        render_set_option("preset", port_preset_id(preset_wanted));
        port_log("[render] preset %s applied\n", port_preset_id(preset_wanted));
        if (render_settings_file() != NULL && settings_write(0) != 0) {
            port_log("[render] preset %s: %s cannot be written\n", port_preset_id(preset_wanted),
                render_settings_file());
        }
    }
    for (i = 0; i < cmdline_n; i++) {
        set_option(cmdline[i].key, cmdline[i].value);
    }
    if (render_settings.compare_every < 1) {
        render_settings.compare_every = 1;
    }
    if (render_settings.compare_dir != NULL) {
        render_settings.mode = RENDER_ORACLE; /* the oracle is shown; native is drawn beside it */
        make_dir(render_settings.compare_dir);
        atexit(compare_report);
        if (render_settings.draw_only != R_PATH_ALL) {
#ifdef PORT_DRAW_CENSUS
            port_census_track();
#else
            port_log("[render] --draw-only: the oracle's side needs the comparison build (ST_STATE_COMPARE); "
                     "it draws every path\n");
#endif
        }
    }
    if (render_settings.gpu == RENDER_GPU_UNSET) {
        render_settings.gpu = port_options.headless ? RENDER_GPU_GL : RENDER_GPU_VULKAN;
    }
    if (render_settings.fast_menu_loads < 0) {
        render_settings.fast_menu_loads = port_options.headless ? 0 : 1;
    }
    if (render_settings.quick_interactions < 0) {
        render_settings.quick_interactions = port_options.headless ? 0 : 1;
    }
    if (port_options.input != NULL || port_options.timing != NULL) {
        render_settings.fast_menu_loads = 0; /* a replay of retail: retail's loading screens */
        render_settings.quick_interactions = 0;
    }
    apply_fov();
    apply_game_speed();
    render_records_init();
    render_frame_close_hook = close_hook;
    render_frame_open_hook = frame_open_hook;
    return 0;
}

void render_platform_ready(void) {
    if (render_settings.mode == RENDER_NATIVE && backend == NULL) {
        port_log("[render] the native renderer did not start (no GL context): the oracle is shown instead\n");
        render_settings.mode = RENDER_ORACLE;
        apply_fov();
    }
}

int render_oracle_draws(void) {
    return render_settings.mode == RENDER_ORACLE;
}

#ifdef PORT_DRAW_CENSUS
static int oracle_filter(const void *prim, int from_drawprim) {
    return (render_settings.draw_only & R_PATH_BIT(port_census_prim_path(prim, from_drawprim))) != 0;
}
#endif

/* ---- drawing ----------------------------------------------------------------------------------- */

/* the read-back buffers hold a w x h picture (M2g: 4K, supersampled); 0: they do */
static r_u32 seam_vram; /* seamless doors: the kept scene whose textures the backend has */

static int ensure_pixels(int w, int h) {
    size_t need = (size_t)w * (size_t)h * 4;

    if (need <= pixels_cap) {
        return 0;
    }
    need = need < (size_t)640 * 480 * 4 ? (size_t)640 * 480 * 4 : need;
    free(pixels);
    free(pixels2);
    free(heat);
    pixels = malloc(need);
    pixels2 = malloc(need);
    heat = malloc(need);
    if (pixels == NULL || pixels2 == NULL || heat == NULL) {
        free(pixels);
        free(pixels2);
        free(heat);
        pixels = pixels2 = heat = NULL;
        pixels_cap = 0;
        return -1;
    }
    pixels_cap = need;
    return 0;
}

static r_u32 gpu_vram_serial; /* 0: the live store (use_vram) */
static int reported_at_exit;

int render_init(const RenderBackend *b, int es) {
    if (b == NULL || b->init(es) != 0) {
        port_log("[render] the native renderer's %s backend did not start\n", b != NULL ? b->name : "(no)");
        backend = NULL;
        return -1;
    }
    backend = b;
    if (b->prepare != NULL) {
        /* (as the automap's fog: a headless run keeps files only in a data folder of its own) */
        const char *own = getenv("ST_DATA_DIR");
        int kept = !port_options.headless || (own != NULL && own[0] != 0);
        char path[1100];

        port_data_folder(path, sizeof path - 32, NULL, kept);
        strcat(path, "/vulkan-pipelines.bin");
        b->prepare(render_settings.msaa, kept ? path : NULL);
    }
    seam_vram = 0; /* (a new backend has no scene's textures) */
    if (ensure_pixels(640, 480) != 0) {
        return -1;
    }
    if (render_settings.mode == RENDER_NATIVE) {
        static const char *filters[] = { "nearest", "bilinear", "3point", "sharp", "bicubic", "?", "?", "?" };
        char aspect[32];

        if (render_settings.aspect > 0.0f) {
            snprintf(aspect, sizeof aspect, "%.3f", render_settings.aspect);
        } else {
            snprintf(aspect, sizeof aspect, "auto");
        }
        port_log("[render] native: %s; msaa %d, supersample %d, aspect %s, scale %d, filter %s, "
                 "texture aa %d, draw distance %g; interpolate %d, vsync %d, frame cap %d%s\n",
            render_settings.ps1_look ? "PS1 look (the features below off)" : "modern", render_settings.msaa,
            render_settings.supersample, aspect, render_settings.scale, filters[render_settings.filter_3d & 7],
            render_settings.texture_aa, (double)render_settings.draw_distance, render_settings.interpolate,
            render_settings.vsync, render_settings.frame_cap,
            render_settings.settings_path != NULL ? "" : " (no settings file)");
        if (!render_settings.ps1_look) {
            port_log("[render] lighting: smooth shading %d, texture deband %d, fog %s, darkness %d, ssao %d, "
                     "vignette %d, film grain %d\n",
                render_settings.smooth_shading, render_settings.texture_deband,
                render_settings.fog_radial ? "radial" : "planar", render_settings.darkness, render_settings.ssao,
                render_settings.vignette, render_settings.film_grain);
        }
        if (render_settings.crt != RENDER_CRT_OFF) {
            port_log("[render] crt filter: %s (custom: scanlines %d, mask %d %s, curvature %d, glow %d)\n",
                crt_names[render_settings.crt & 3], render_settings.crt_scanlines, render_settings.crt_mask,
                crt_mask_names[render_settings.crt_mask_kind % 3], render_settings.crt_curvature, render_settings.crt_glow);
        }
    }
    vram_store_touch_all();
    gpu_vram_serial = 0; /* (a new backend starts from the live store: a record's copy is uploaded again) */
    if (!reported_at_exit) {
        atexit(pictures_report); /* (once: the backend may start again, the F1 menu's Graphics API) */
        reported_at_exit = 1;
    }
#ifdef PORT_DRAW_CENSUS
    if (render_settings.compare_dir != NULL && render_settings.draw_only != R_PATH_ALL) {
        gpu_prim_filter = oracle_filter;
    }
#endif
    return 0;
}

void render_shutdown(void) {
    if (backend != NULL) {
        backend->shutdown();
    }
    backend = NULL;
}

int render_ready(void) {
    return backend != NULL;
}

/* the pictures go between the ticks (not headless with one picture per frame shown, whose pictures are the ticks
 * themselves; not the comparison's) */
static int between_ticks(const RenderSettings *s) {
    return s->mode == RENDER_NATIVE && s->interpolate && (!platform_headless() || s->display_hz > 0 || s->realtime);
}

/* the records a picture at now_ns is drawn from: between the ticks those around its time, else the newest at once */
static void picture_records(uint64_t now_ns, const RFrame **cur, const RFrame **prev) {
    if (between_ticks(&render_settings)) {
        render_records_at(now_ns, cur, prev);
    } else {
        *cur = render_latest();
        *prev = render_previous();
    }
}

/* smooth texture animation (render_texanim.c): what the picture being drawn moves */
static RTexAnimPicture pic_texanim;
static int pic_texanim_on;

/* smooth texture animation: the scrolling pages of a picture (where the camera interpolates): seamless in every
 * picture, moved between the ticks */
static void texanim_picture(const RenderSettings *s, const RFrame *cur, const RFrame *prev, uint64_t now_ns) {
    pic_texanim_on = 0;
    if (!s->interpolate || cur == NULL ||
            (platform_headless() && s->display_hz <= 0 && !s->realtime)) {
        return;
    }
    pic_texanim_on = render_texanim_setup(cur, prev, prev != NULL ?
                         render_tick_factor(prev->tick_ns, cur->tick_ns, now_ns, R_TICK_GAP_NS) : 1.0f,
                         &pic_texanim) > 0;
    if (pic_texanim_on && s->ps1_look) {
        render_texanim_whole(&pic_texanim); /* (whole texels, the PS1's seam) */
    }
}

/* the VRAM on the GPU: the live store (its changes uploaded by dirty tiles), or a closed record's copy
 * (RFrame.vram: the textures as they were when it was drawn), uploaded whole once */
static void use_vram(const RFrame *f) {
    VramRect rects[64];
    int n;

    if (f != NULL && f->vram_valid) {
        if (gpu_vram_serial != f->vram_serial) {
            VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };

            backend->upload_vram(f->vram, &all, 1);
            gpu_vram_serial = f->vram_serial;
        }
        return;
    }
    n = vram_store_take_dirty(rects, 64);
    if (gpu_vram_serial != 0) {
        VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };

        backend->upload_vram(vram_store, &all, 1);
        gpu_vram_serial = 0;
    } else if (n > 0) {
        backend->upload_vram(vram_store, rects, n);
    }
}

/* ST_RENDER_STATS=1 (environment): the CPU time render_build takes per picture (every emitter, the
 * ordering, the vertices), reported at exit with the primitive count and the record's size.A measurement aid (docs/M2_CORE.md
 * "Performance"); it changes nothing else. */
static struct {
    int on;
    long pictures;
    double total_ms, max_ms;
    double prims;
    double rec_bytes, rec_max;
    /* M2g: the whole picture (build, GL submit, present) until the GPU is done (glFinish), per picture */
    long frames;
    double frame_ms, frame_max;
    int frame_w, frame_h;
} build_stats = { -1, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0, 0.0, 0.0, 0, 0 };

static void stats_report(void);

static double stats_now_ms(void) {
    struct timespec ts;

#ifdef _WIN32
    timespec_get(&ts, TIME_UTC);
#else
    clock_gettime(CLOCK_MONOTONIC, &ts); /* POSIX: timespec_get is C11 and the port builds as C99 */
#endif
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

/* per picture target (0 the picture, 1 the comparison's): the record it holds (a record drawn over
 * the last picture, R_BASE_KEEP, is drawn once) and its saved screen (two targets each, 2 + 2 * slot
 * + snap, so that a saved screen of a menu over the saved screen can be drawn from the last one) */
static struct {
    int valid;
    r_u32 shows;
    int w, h;
    r_u32 snap_id;
    int snap;
    int snap_w, snap_h;   /* the size the saved screen was drawn at */
    float snap_wide;      /* M2g: and its 3D's width over a 4:3 picture's (1: 4:3) */
    r_u32 shape_id;       /* M2g: the saved screen whose shape `shape` holds (saved_shape) */
    int shape;
    int pillar;           /* M2g: the picture it holds is pillarboxed (a record drawn over it keeps that) */
} slots[2];

static void stats_init(void) {
    if (build_stats.on < 0) {
        const char *e = getenv("ST_RENDER_STATS");

        build_stats.on = e != NULL && *e != '\0' && *e != '0';
        if (build_stats.on) {
            atexit(stats_report);
        }
    }
}

static void build_timed(const RDrawCtx *ctx, const RFrame *cur) {
    stats_init();
    if (build_stats.on < 0) {
        const char *e = getenv("ST_RENDER_STATS");

        build_stats.on = e != NULL && *e != '\0' && *e != '0';
        if (build_stats.on) {
            atexit(stats_report);
        }
    }
    if (build_stats.on) {
        double t0 = stats_now_ms(), ms;

        render_build(ctx, &list, &out);
        ms = stats_now_ms() - t0;
        build_stats.pictures++;
        build_stats.total_ms += ms;
        build_stats.max_ms = ms > build_stats.max_ms ? ms : build_stats.max_ms;
        build_stats.prims += list.count;
        if (cur != NULL) {
            build_stats.rec_bytes += cur->used;
            build_stats.rec_max = cur->used > build_stats.rec_max ? cur->used : build_stats.rec_max;
        }
    } else {
        render_build(ctx, &list, &out);
    }
}

/* M2g: how a record is drawn into its target: the 3D's width over a 4:3 picture's (Hor+; 1: 4:3), the 4:3
 * box of a pillarboxed record (box_w 0: none), the MSAA samples (0: none) */
typedef struct {
    float wide;
    int box_x, box_w;
    int msaa;
    float pixels;      /* RDrawCtx.pixels */
} RView;

/* M2h: the last picture's interpolation (the picture log reads it) */
static RInterp pic_interp;
static RDrawCtx pic_ctx;
static int pic_ctx_valid;

/* ---- seamless doors (docs/SEAMLESS.md) ---- */

static RDrawList seam_list;
static RDrawOut seam_out, seam_shots;

int render_seam_ready(void) {
    return backend != NULL && backend->scene_vram != NULL && render_settings.mode == RENDER_NATIVE && !render_settings.ps1_look;
}

/* the doorway in the camera space of `c`, a camera in `side`'s area; its scene is cut as the eye stands */
static void seam_cut(const RSeamSide *side, const RCamera *c, RSeamCut *cut) {
    double out[3] = { side->axis[0], 0.0, side->axis[1] }, across[3] = { -side->axis[1], 0.0, side->axis[0] };
    double down[3] = { 0.0, 1.0, 0.0 };
    const double *from[3] = { out, across, down };
    float *to[3] = { cut->out, cut->across, cut->up };
    int i, j, k;

    /* camera = r (world - eye) + t: axis . (world - at) = (r axis) . (camera - t) + axis . (eye - at) */
    for (k = 0; k < 3; k++) {
        double w = 0.0;

        for (i = 0; i < 3; i++) {
            double v = 0.0;

            for (j = 0; j < 3; j++) {
                v += c->r[i][j] * from[k][j];
            }
            to[k][i] = (float)v;
            w += v * c->t[i] - from[k][i] * (c->eye[i] - side->at[i]);
        }
        to[k][3] = (float)(k == 0 ? w - side->cut : w);
    }
    cut->cut = cut->out[3] >= 0.0f ? R_SEAM_NEAR : R_SEAM_FAR;
    cut->half = 1024.0f;
    cut->top = (float)side->height;
}

/* the record's primitives into the bound target (ms_clear: the multisampled 3D starts from this colour, else
 * from the target's picture) */
static void draw_view(const RenderSettings *s, const RFrame *cur, const RFrame *prev, uint64_t now_ns, const RView *v,
    const float *ms_clear) {
    RDrawCtx ctx;
    RUniforms u;
    RSeamCut cut;
    float wide = v->box_w > 0 ? 1.0f : v->wide;

    ctx.cur = cur;
    ctx.prev = prev;
    ctx.t = cur != NULL && prev != NULL ? render_tick_factor(prev->tick_ns, cur->tick_ns, now_ns, R_TICK_GAP_NS) : 1.0f;
    ctx.settings = s;
    ctx.no_hud = port_cheat_hud_hidden();
    ctx.no_hands = port_cheat_hands_hidden();
    ctx.wide = wide;
    ctx.ip = NULL;
    ctx.hud_faded = s->ps1_look ? 0.0f : 1.0f - port_hud_fade_alpha();
    ctx.status_left = port_status_left;
    ctx.pixels = v->pixels;
    ctx.seam_leaf = cur != NULL && cur->seam.on ? cur->seam.here.leaf : 0;
    ctx.seam_scene = 0;
    ctx.seam_crossed = cur != NULL && prev != NULL && render_seam_crossed(cur, prev);
    ctx.seam_guests = NULL;
    ctx.seam_cut = NULL;
    /* M2h: a picture between the ticks (not in the comparison or a saved screen: prev is NULL; not headless with one
     * picture per frame shown, whose pictures are the ticks themselves, as before). In the PS1 look too: the world
     * and the models are then replayed through the picture's camera in the PS1's arithmetic (render_world.c,
     * render_model.c: whole pixels, the same wobble as the tick pictures; docs/M2_HIGHFPS.md section 10) */
    if (s->interpolate && cur != NULL && prev != NULL &&
            (!platform_headless() || s->display_hz > 0 || s->realtime)) {
        render_interp_setup(&pic_interp, cur, prev, ctx.t, ctx.t);
        if (pic_interp.on || (!pic_interp.snap && pic_interp.view.valid && pic_interp.prev.valid)) {
            /* the PC controls' mouse lead (docs/CONTROLS.md, "Mouse look"): the mouse's turn shows at once. The
             * interpolated camera holds the mouse's turn of the two records lerped by t; it is swapped for the
             * whole turn so far (taken by the game or not). The keyboard's and pad's turns stay interpolated. Also
             * at t = 1 (the next record is late: a frame cap's slot past the vblank, a hitch), where the camera is
             * the latest tick's: dropping the lead there drew one picture turned back by the mouse's waiting
             * movement (the ghost picture of 12-13, render_interp_lead) */
            double yaw, pitch;

            if (port_controls_lead(&yaw, &pitch)) {
                double t = (double)ctx.t;

                yaw -= prev->mouse_yaw + t * (double)(cur->mouse_yaw - prev->mouse_yaw);
                pitch -= prev->mouse_pitch + t * (double)(cur->mouse_pitch - prev->mouse_pitch);
                render_interp_lead(&pic_interp, yaw, pitch);
            }
        }
        render_interp_flight(&pic_interp, cur, prev);
        ctx.ip = &pic_interp;
        if (render_seam_crossed(cur, prev)) {
            /* the last tick was the other area's: this one's things are paired with its scene behind the door then */
            ctx.prev = render_seam_scene(cur->seam.own_before);
            memset(&pic_interp.prev, 0, sizeof pic_interp.prev);
            if (ctx.prev != NULL) {
                render_camera_of(ctx.prev, &pic_interp.prev);
            }
        }
        pic_ctx = ctx;
        pic_ctx_valid = 1;
    } else {
        ctx.t = 1.0f;
    }
    list.path_mask = s->draw_only;
    if (cur != NULL && cur->seam.on && render_seam_ready() && !s->ps1_look && render_seam_scene(cur->seam.scene) != NULL) {
        RCamera cam;

        if (ctx.ip != NULL && ctx.ip->view.valid) {
            cam = ctx.ip->view;
        } else {
            render_camera_of(cur, &cam);
        }
        if (cam.valid) {
            seam_cut(&cur->seam.here, &cam, &cut);
            ctx.seam_cut = &cut;
        }
    }
    build_timed(&ctx, cur);
    if (pic_texanim_on) {
        render_texanim_verts(&pic_texanim, out.verts, out.nverts); /* (smooth texture animation: the scrolling pages) */
    }
    memset(&u, 0, sizeof u);
    u.screen_w = cur != NULL ? (float)cur->screen_w : 320.0f;
    u.screen_h = cur != NULL ? (float)cur->screen_h : 240.0f;
    if (cur != NULL) {
        u.proj = cur->proj;
        u.proj.h = (float)stgte_scaled_h((uint16_t)cur->proj.h); /* the field of view */
        u.hands_h = (float)cur->proj.h;                          /* the hands keep the original view */
    } else {
        u.proj.h = 300.0f;
        u.hands_h = 300.0f;
        u.proj.ofs_x = 160.0f;
        u.proj.ofs_y = 120.0f;
    }
    u.ps1_look = s->ps1_look;
    u.filter = s->ps1_look ? RF_NEAREST : s->filter_3d;
    u.aniso = s->ps1_look ? 1 : s->texture_aa;
    u.soft = 0.0f; /* (texels blend across one pixel: the crispest) */
    u.near_z = 16.0f;
    u.far_z = 1048576.0f;
    u.wide = wide;
    u.view = s->debug == RENDER_DEBUG_LIGHTING ? 1 : s->debug == RENDER_DEBUG_ALBEDO ? 2
        : s->debug == RENDER_DEBUG_OCCLUSION ? 3 : 0;
    if (!s->ps1_look) {
        /* lighting (docs/M2_LIGHTING.md): the look pass on pictures of the world drawn from scratch (not one drawn
         * over the last picture, which already went through it) */
        RCamera cam;

        u.deband = s->texture_deband;
        u.fog_radial = s->fog_radial;
        u.look.dither = 1;
        u.look.darkness = (float)s->darkness / 100.0f;
        u.look.ssao = (float)s->ssao / 100.0f;
        u.look.vignette = (float)s->vignette / 100.0f;
        u.look.grain = (float)s->film_grain / 100.0f;
        u.look.seed = (unsigned int)pictures_presented;
        u.look.on = cur != NULL && cur->base != R_BASE_KEEP && render_camera_of(cur, &cam);
    }
    if (cur != NULL && cur->fog.on) {
        u.fog = cur->fog;
        if (!s->ps1_look) {
            u.fog.far_z = u.fog.near_z + (u.fog.far_z - u.fog.near_z) * s->draw_distance;
        }
    }
    if (cur != NULL && cur->seam.on && render_seam_ready() && !s->ps1_look && u.view == 0) {
        const RFrame *scene = render_seam_scene(cur->seam.scene), *before = NULL;
        RInterp ip;
        RCamera cam;
        RDrawCtx sc = ctx;
        RUniforms su = u;
        int shots;

        if (ctx.ip != NULL && ctx.ip->view.valid) {
            cam = ctx.ip->view;
        } else {
            render_camera_of(cur, &cam);
        }
        if (scene != NULL && cam.valid) {
            seam_cut(&cur->seam.here, &cam, &u.seam);
            memset(&ip, 0, sizeof ip);
            /* its things move from where they were in the last tick's scene, as this area's do */
            if (ctx.ip != NULL && ctx.ip->on && prev != NULL && prev->seam.on && prev->seam.scene != cur->seam.scene &&
                    !render_seam_crossed(cur, prev)) {
                before = render_seam_scene(prev->seam.scene);
            }
            ip.t = ip.tcam = before != NULL ? ctx.t : 1.0f;
            ip.on = 1;
            render_camera_of(scene, &ip.cur);
            if (before != NULL) {
                render_camera_of(before, &ip.prev);
            }
            render_seam_camera(&cur->seam, &cam, &ip.view);
            sc.cur = scene;
            sc.prev = before;
            sc.t = ip.t;
            sc.ip = &ip;
            sc.seam_leaf = cur->seam.there.leaf;
            sc.seam_scene = 1;
            sc.seam_guests = cur->seam.guests;
            seam_cut(&cur->seam.there, &ip.view, &su.seam);
            su.seam.scene = 1;
            su.seam.top = u.seam.top = su.seam.top < u.seam.top ? su.seam.top : u.seam.top;
            su.seam.cut = u.seam.cut == R_SEAM_NEAR ? R_SEAM_FAR : R_SEAM_NEAR; /* (one eye: never both the same) */
            sc.seam_cut = &su.seam;
            seam_list.path_mask = s->draw_only;
            render_build(&sc, &seam_list, &seam_out);
            shots = (sc.seam_guests[0] | sc.seam_guests[1] | sc.seam_guests[2] | sc.seam_guests[3]) != 0;
            if (shots) {
                sc.seam_scene = R_SEAM_SHOTS;
                render_build(&sc, &seam_list, &seam_shots);
            }
            su.fog = scene->fog;
            su.fog.far_z = su.fog.near_z + (su.fog.far_z - su.fog.near_z) * s->draw_distance;
            if (seam_vram != scene->vram_serial) {
                backend->scene_vram(scene->vram);
                seam_vram = scene->vram_serial;
            }
            render_draw_out_ms(backend, &out, &u, v->msaa, ms_clear, &seam_out, shots ? &seam_shots : NULL, &su);
            return;
        }
    }
    render_draw_out_ms(backend, &out, &u, v->msaa, ms_clear, NULL, NULL, NULL);
}

/* the cinematic camera's zoom at this picture: 1 in the player's own view */
static double picture_zoom(const RenderSettings *s, const RFrame *cur, const RFrame *prev, uint64_t now_ns) {
    float t;

    if (cur == NULL || cur->flight.flight == 0) {
        return 1.0;
    }
    if (!s->interpolate || prev == NULL || prev->flight.flight != cur->flight.flight ||
            (platform_headless() && s->display_hz == 0 && !s->realtime)) {
        return cur->flight.zoom;
    }
    t = render_tick_factor(prev->tick_ns, cur->tick_ns, now_ns, R_TICK_GAP_NS);
    return port_cinematic_zoom_between(&prev->flight, &cur->flight, (double)t);
}

/* the zoom goes with the field of view, wherever the GTE's H is asked for (stgte_scaled_h) */
static void draw_prims(const RenderSettings *s, const RFrame *cur, const RFrame *prev, uint64_t now_ns, const RView *v,
    const float *ms_clear) {
    double fov = stgte_h_scale;

    stgte_h_scale = fov * picture_zoom(s, cur, prev, now_ns);
    draw_view(s, cur, prev, now_ns, v, ms_clear);
    stgte_h_scale = fov;
}

/* the filter flags of a picture shown from VRAM (sharp bilinear; the PS1 look: nearest) */
static int picture_flags(const RenderSettings *s) {
    return s->ps1_look ? 0 : R_VRAM_RECT_SHARP;
}

/* record `cur` into `target` at w x h, from its frame operation's base: cleared, over the last
 * picture (target `keep_from`'s, or the target's own when it is `target`), the VRAM rectangle, or the
 * saved screen (target `snap_from`). M2g: a pillarboxed record is drawn into the 4:3 box (v->box_w) between
 * black bars */
static int draw_record(int target, int w, int h, const RenderSettings *s, const RFrame *cur, const RFrame *prev,
    uint64_t now_ns, int keep_from, int snap_from, const RView *v) {
    static const float black[3] = { 0.0f, 0.0f, 0.0f };
    float rgb[3] = { 0.0f, 0.0f, 0.0f };
    int base = cur != NULL ? cur->base : R_BASE_CLEAR, keep = base == R_BASE_KEEP && keep_from == target;

    use_vram(cur);
    texanim_picture(s, cur, prev, now_ns);
    if (base == R_BASE_CLEAR && cur != NULL) {
        rgb[0] = (float)cur->base_rgb[0] / 255.0f;
        rgb[1] = (float)cur->base_rgb[1] / 255.0f;
        rgb[2] = (float)cur->base_rgb[2] / 255.0f;
    }
    if (backend->begin(target, w, h, keep ? NULL : v->box_w > 0 ? black : rgb) != 0) {
        return -1;
    }
    if (v->box_w > 0) {
        backend->view(v->box_x, v->box_w, keep ? NULL : rgb);
    }
    if (base == R_BASE_KEEP && keep_from != target && keep_from >= 0) {
        backend->blit(keep_from);
    } else if (base == R_BASE_VRAM) {
        backend->vram_rect(cur->base_rect[0], cur->base_rect[1], cur->base_rect[2], cur->base_rect[3],
            (cur->base_24 ? R_VRAM_RECT_24 : 0) | picture_flags(s));
    } else if (base == R_BASE_SNAPSHOT && snap_from >= 0) {
        backend->blit(snap_from);
    } else if (base == R_BASE_SNAPSHOT) {
        /* M2f: no saved screen of ours (a state was loaded in a menu: the records are not in it): the saved
         * screen as the game loaded it into the frame buffer, from the state's RAM (the PS1's 320x240) */
        backend->vram_rect(cur->base_rect[0], cur->base_rect[1], cur->base_rect[2], cur->base_rect[3], picture_flags(s));
    }
    if (cur == NULL || !cur->clip_empty) {
        /* (the multisampled 3D of a cleared, unboxed picture starts from the clear colour: no copy) */
        draw_prims(s, cur, prev, now_ns, v, base == R_BASE_CLEAR && v->box_w == 0 ? rgb : NULL);
    }
    if (v->box_w > 0) {
        backend->view(0, 0, NULL);
    }
    return 0;
}

/* the saved screen's shape in slot `slot` (render_record_pillar: 1 pillarboxed, 0 wide; -1: no saved screen of
 * ours), fixed when it is first asked for: the shape of the picture the game saved (a picture of play: wide; a
 * menu page: 4:3; a menu over an earlier saved screen: that one's) */
static int saved_shape(int slot) {
    r_u32 id;
    const RFrame *f = render_saved(&id);

    if (f == NULL) {
        return -1;
    }
    if (slots[slot].shape_id != id) {
        int earlier = slots[slot].shape_id != 0 ? slots[slot].shape : -1;

        slots[slot].shape = render_record_pillar(f, slots[slot].valid ? slots[slot].pillar : -1, earlier);
        slots[slot].shape_id = id;
    }
    return slots[slot].shape;
}

/* RDrawCtx.pixels of a picture drawn h lines high (supersampled ones are filtered down after) */
static float picture_pixels(const RenderSettings *s, int h) {
    int ss = s->ps1_look || s->supersample < 1 ? 1 : s->supersample;

    return (float)h / (240.0f * (float)ss);
}

/* the saved screen as slot `slot` draws it (built once per saved screen, at w x h: the 4:3 box of the
 * pillarboxed menus, or the whole widescreen picture `wide` (M2g: a saved picture of play, Hor+)): the target
 * that holds it, or -1 */
static int saved_screen(int slot, int w, int h, const RenderSettings *s, int msaa, float wide) {
    r_u32 id;
    const RFrame *f = render_saved(&id);
    int old = 2 + slot * 2 + slots[slot].snap, next = 2 + slot * 2 + (1 - slots[slot].snap);
    RView v;

    if (f == NULL) {
        return -1;
    }
    if (slots[slot].snap_id == id && slots[slot].snap_w == w && slots[slot].snap_h == h && slots[slot].snap_wide == wide) {
        return old;
    }
    /* the newest picture when the game saved it, drawn as it was then (its VRAM copy), at the shape it had */
    v.wide = wide;
    v.box_x = 0;
    v.box_w = 0;
    v.msaa = msaa;
    v.pixels = picture_pixels(s, h);
    if (draw_record(next, w, h, s, f, NULL, 0, slot, slots[slot].snap_id != 0 ? old : -1, &v) != 0) {
        return -1;
    }
    slots[slot].snap = 1 - slots[slot].snap;
    slots[slot].snap_id = id;
    slots[slot].snap_w = w;
    slots[slot].snap_h = h;
    slots[slot].snap_wide = wide;
    return next;
}

/* the setup's Lighting page (render.h) */
static const RFrame *preview;
static int lighting_bypass;

int render_view_has_world(void) {
    RCamera cam;

    return render_settings.mode == RENDER_NATIVE && render_camera_of(render_latest(), &cam);
}

void render_preview_show(const RFrame *f) {
    static int valid, pillar;
    static r_u32 shows;

    if (f != NULL && preview == NULL) {
        valid = slots[0].valid;
        pillar = slots[0].pillar;
        shows = slots[0].shows;
    } else if (f == NULL && preview != NULL) {
        slots[0].valid = valid; /* (as if the game's picture had been there all along) */
        slots[0].pillar = pillar;
        slots[0].shows = shows;
    }
    preview = f;
}

void render_lighting_bypass(int on) {
    lighting_bypass = on;
}

/* a record (the newest, or `which`) into target `slot` (0 the picture, 1 the comparison's) at w x h, `wide`
 * times as wide as a 4:3 picture of that height (M2g: Hor+; 1: 4:3) */
static int draw_picture(int slot, int w, int h, int ps1_look, unsigned int draw_only, uint64_t now_ns, const RFrame *which,
    float wide) {
    RenderSettings s = render_settings;
    const RFrame *cur = which, *prev = NULL;
    int snap = -1, pillar, saved = -1;
    RView v;

    if (which == NULL) {
        picture_records(now_ns, &cur, &prev);
    }
    s.ps1_look = ps1_look;
    s.draw_only = draw_only;
    if (lighting_bypass) {
        s.ssao = s.darkness = s.fog_radial = s.smooth_shading = s.vignette = s.film_grain = 0;
    }
    if (cur != NULL && cur->base == R_BASE_KEEP && slots[slot].valid && slots[slot].shows == cur->index &&
            slots[slot].w == w && slots[slot].h == h) {
        return 0; /* drawn over the last picture once: the target holds it */
    }
    v.wide = ps1_look || wide < 1.0f ? 1.0f : wide;
    v.msaa = !ps1_look && s.msaa > 1 ? s.msaa : 0;
    v.pixels = picture_pixels(&s, h);
    v.box_w = 0;
    v.box_x = 0;
    if (cur != NULL && cur->base == R_BASE_SNAPSHOT) {
        saved = saved_shape(slot);
    }
    pillar = v.wide > 1.0f && render_record_pillar(cur, slots[slot].valid ? slots[slot].pillar : -1, saved);
    if (pillar) {
        v.box_w = (h * 4 * render_column_part(w, h, v.wide) + 1) / 3;
        if (v.box_w < w) {
            v.box_x = (w - v.box_w) / 2;
        } else {
            v.box_w = 0;
        }
    }
    if (cur != NULL && cur->base == R_BASE_SNAPSHOT) {
        /* M2g: a menu over a saved picture of play is widescreen: the saved screen at the whole picture's size,
         * Hor+ (the world beside the 4:3 view, as in play), the menu's panels centred over it; over a 4:3 saved
         * screen the menu is pillarboxed and the saved screen drawn at the box's size */
        snap = saved_screen(slot, v.box_w > 0 ? v.box_w : w, h, &s, v.msaa, v.box_w > 0 ? 1.0f : v.wide);
    }
    if (draw_record(slot, w, h, &s, cur, prev, now_ns, slot, snap, &v) != 0) {
        return -1;
    }
    slots[slot].valid = cur != NULL;
    slots[slot].shows = cur != NULL ? cur->index : 0;
    slots[slot].w = w;
    slots[slot].h = h;
    slots[slot].pillar = pillar;
    if (slot == 0 && s.debug == RENDER_DEBUG_VRAM) {
        backend->vram_view();
    }
    return 0;
}

/* ---- what the port draws over the game's picture (docs/ON_SCREEN.md): the messages, the mods' texts and pictures, and the
 * HUD picture (render_set_hud). Laid over a copy of the picture, which goes through the CRT filter with it: the picture
 * itself stays the game's, which may draw its next frame over it or save it behind a menu */
#define LAYERED (RENDER_TARGETS - 1) /* the copy's target */
#define OSD_W 320
#define OSD_H 240
#define OSD_ROWS_MOST 1080 /* of the mods' pictures: above, they have a half, a third... of the picture's rows */
enum { LAYER_PICTURES, LAYER_TEXTS, LAYER_HUD }; /* (RENDER_OVERLAYS) */

static const RHudPicture *(*hud_picture)(double aspect);

void render_set_hud(const RHudPicture *(*draw)(double aspect)) {
    hud_picture = draw;
}

/* The mods' pictures for a 4:3 part of w x h, kept until one of them changes; NULL when there is no memory for them */
static const unsigned char *mod_pictures(int w, int h) {
    static unsigned char *kept;
    static int kept_w, kept_h;
    static unsigned int kept_change;
    size_t bytes = (size_t)w * (size_t)h * 4;

    if (kept == NULL || w != kept_w || h != kept_h) {
        free(kept);
        kept = malloc(bytes);
        if (kept == NULL) {
            return NULL;
        }
        kept_w = w;
        kept_h = h;
        kept_change = port_screen_pictures_change() - 1;
    }
    if (kept_change != port_screen_pictures_change()) {
        memset(kept, 0, bytes);
        port_screen_pictures_draw(kept, w, h);
        kept_change = port_screen_pictures_change();
    }
    return kept;
}

/* the messages and the mods' texts at 320 x 240 (port/platform/osd.c draws into RGB rows) */
static const unsigned char *osd_texts(void) {
    static unsigned char rgba[OSD_W * OSD_H * 4];
    int i;

    memset(rgba, 1, sizeof rgba); /* a colour the OSD never draws */
    port_osd_draw_texts(rgba, OSD_W, OSD_H);
    for (i = 0; i < OSD_W * OSD_H; i++) {
        unsigned char *p = &rgba[i * 4];

        p[3] = p[0] == 1 && p[1] == 1 && p[2] == 1 ? 0 : 255;
    }
    return rgba;
}

/* a layer of `columns` over the middle of a target of w, each `column` wide: on whole pixels where a column is (nearly)
 * whole, as the game's own picture begins there */
static void lay_layer(int layer, const unsigned char *rgba, int columns, int rows, int w, float column) {
    float whole = floorf(column + 0.5f), x;

    if (whole >= 1.0f && fabsf(column - whole) < 0.02f) {
        column = whole;
        x = floorf(((float)w - (float)columns * column) * 0.5f);
    } else {
        x = ((float)w - (float)columns * column) * 0.5f;
    }
    backend->overlay(layer, rgba, columns, rows, x, (float)columns * column);
}

/* over the bound target's middle, `width` columns of its w */
static void lay_osd(int w, int h, float width) {
    if (!port_osd_wanted()) {
        return;
    }
    if (port_osd_has_pictures()) {
        int less = (h + OSD_ROWS_MOST - 1) / OSD_ROWS_MOST, pw = (int)(width + 0.5f) / less, ph = h / less;
        const unsigned char *pictures = pw > 0 && ph > 0 ? mod_pictures(pw, ph) : NULL;

        if (pictures != NULL) {
            lay_layer(LAYER_PICTURES, pictures, pw, ph, w, width / (float)pw);
        }
    }
    lay_layer(LAYER_TEXTS, osd_texts(), OSD_W, OSD_H, w, width / (float)OSD_W);
}

/* the target to present for a picture `hor` times as wide as 4:3: the game's, or the copy with the layers over it */
static int lay_over(const RHudPicture *hud, double hor) {
    int w = slots[0].w, h = slots[0].h;
    float width;

    if (hud == NULL && !port_osd_wanted()) {
        return 0;
    }
    if (hud != NULL) {
        w *= render_finer_columns(w, hor, hud->screen_w);
    }
    if (backend->begin(LAYERED, w, h, NULL) != 0) {
        return 0;
    }
    backend->blit(0);
    width = (float)((double)w / hor);
    lay_osd(w, h, width);
    if (hud != NULL) {
        lay_layer(LAYER_HUD, hud->rgba, hud->w, hud->h, w, width / (float)hud->screen_w);
    }
    return LAYERED;
}

static double shown_aspect = 4.0 / 3.0; /* the last picture's (render_page_columns) */

/* M2g: the picture's shape for a window of target_w x target_h: the setting's ratio, or (auto) the
 * window's when wider than 4:3, up to 32:9; the PS1 look: 4:3 */
static double picture_aspect(int target_w, int target_h) {
    double a;

    if (render_settings.ps1_look) {
        return 4.0 / 3.0;
    }
    a = render_settings.aspect > 0.0f ? (double)render_settings.aspect : (double)target_w / (double)target_h;
    return a < 4.0 / 3.0 ? 4.0 / 3.0 : a > 32.0 / 9.0 ? 32.0 / 9.0 : a;
}

int render_page_columns(void) {
    double aspect = render_settings.mode == RENDER_NATIVE && !render_settings.ps1_look ? shown_aspect : 4.0 / 3.0;

    return (int)(640.0 * aspect * 3.0 / 4.0) & ~1;
}

void render_window_picture(int win_w, int win_h, double *left, double *top, double *width, double *height) {
    double a = win_w > 0 && win_h > 0 ? picture_aspect(win_w, win_h) : 4.0 / 3.0;

    /* the picture fitted into the window, centred (render_present, render_map_point) */
    if ((double)win_w > (double)win_h * a) {
        *height = win_h;
        *width = (double)win_h * a;
    } else {
        *width = win_w;
        *height = (double)win_w / a;
    }
    *left = ((double)win_w - *width) / 2.0;
    *top = ((double)win_h - *height) / 2.0;
}

void render_window_to_screen(int win_w, int win_h, double x, double y, int screen_w, int screen_h, double *sx,
    double *sy) {
    render_map_point(win_w > 0 && win_h > 0 ? picture_aspect(win_w, win_h) : 4.0 / 3.0, win_w, win_h, x, y, screen_w,
        screen_h, sx, sy);
}

/* M2h: the picture log's tagged part: the first part of the creature in the lowest slot, and its pose */
static int log_tag(double world[3], double screen[2], int *slot) {
    const RFrame *cur = pic_ctx.cur;
    const RChunk *best = NULL;
    RPose cam, w;
    double h;
    int ok = 0;
    r_u32 i;

    for (i = 0; i < cur->chunk_count; i++) {
        const RChunk *c = render_chunk(cur, i);

        if (c->emitter == R_EMIT_MODEL && R_ID_KIND(c->id) == R_KIND_CREATURE && R_ID_PART(c->id) == 0 &&
                render_chunk_rank(cur, i) == 0 && (best == NULL || R_ID_SLOT(c->id) < R_ID_SLOT(best->id))) {
            best = c;
        }
    }
    if (best == NULL ||
            !render_model_pose(&pic_ctx, best, render_find_pair(pic_ctx.prev, best->emitter, best->id), &cam, &w, &ok) ||
            !ok) {
        return 0;
    }
    *slot = R_ID_SLOT(best->id);
    world[0] = w.t[0];
    world[1] = w.t[1];
    world[2] = w.t[2];
    h = stgte_scaled_h((uint16_t)cur->proj.h); /* the field of view, as drawn */
    screen[0] = cam.t[2] > 1.0 ? cur->proj.ofs_x + h * cam.t[0] / cam.t[2] : 0.0;
    screen[1] = cam.t[2] > 1.0 ? cur->proj.ofs_y + h * cam.t[1] / cam.t[2] : 0.0;
    return 1;
}

static void log_picture(uint64_t now_ns, double start_ms, double ms) {
    const RInterp *ip = &pic_interp;
    double tw[3] = { 0, 0, 0 }, ts[2] = { 0, 0 }, yaw = 0.0, q[4] = { 1, 0, 0, 0 };
    int slot = -1, tag;
    const RFrame *cur = render_latest();

    if (picture_log == NULL) {
        picture_log = fopen(picture_log_path, "w");
        if (picture_log == NULL) {
            port_log("[render] cannot write %s\n", picture_log_path);
            picture_log_path = NULL;
            return;
        }
        fprintf(picture_log, "# vblank picture_ns wall_ms cost_ms record t tcam on snap eye_x eye_y eye_z yaw_deg "
                             "tag_slot tag_x tag_y tag_z tag_sx tag_sy qw qx qy qz tex_rows (docs/M2_HIGHFPS.md)\n");
    }
    if (!pic_ctx_valid && cur != NULL) {
        /* not interpolated (interpolation off): the latest tick as it is */
        static RenderSettings set;

        set = render_settings;
        memset(&pic_ctx, 0, sizeof pic_ctx);
        pic_ctx.cur = cur;
        pic_ctx.t = 1.0f;
        pic_ctx.settings = &set;
        pic_ctx.wide = 1.0f;
        render_interp_setup(&pic_interp, cur, NULL, 1.0f, 1.0f);
        pic_ctx.ip = &pic_interp;
        pic_ctx_valid = pic_interp.cur.valid;
    }
    if (!pic_ctx_valid) {
        fprintf(picture_log, "%u %llu %.4f %.4f %u 1 1 0 0 - - - - - - - - - - - - - - -\n", port_vblank_count,
            (unsigned long long)now_ns, start_ms, ms, cur != NULL ? cur->index : 0);
        return;
    }
    if (ip->view.valid) {
        yaw = atan2(ip->view.r[2][0], ip->view.r[2][2]) * 180.0 / 3.14159265358979;
        render_rotation_quat(ip->view.r, q);
    }
    tag = log_tag(tw, ts, &slot);
    fprintf(picture_log, "%u %llu %.4f %.4f %u %.5f %.5f %d %d %.2f %.2f %.2f %.4f", port_vblank_count,
        (unsigned long long)now_ns, start_ms, ms, pic_ctx.cur->index, (double)ip->t, (double)ip->tcam, ip->on, ip->snap,
        ip->view.eye[0], ip->view.eye[1], ip->view.eye[2], yaw);
    if (tag) {
        fprintf(picture_log, " %d %.2f %.2f %.2f %.3f %.3f", slot, tw[0], tw[1], tw[2], ts[0], ts[1]);
    } else {
        fprintf(picture_log, " - - - - - -");
    }
    fprintf(picture_log, " %.7f %.7f %.7f %.7f", q[0], q[1], q[2], q[3]);
    /* smooth texture animation: the first scrolling page's rows ('-': none moves) */
    if (pic_texanim_on && pic_texanim.scroll_count > 0) {
        fprintf(picture_log, " %.4f\n", (double)pic_texanim.scroll[0].rows);
    } else {
        fprintf(picture_log, " -\n");
    }
}

/* M2h: pictures presented so far (the platform's pacing reads it) */
unsigned long render_pictures_presented(void) {
    return pictures_presented;
}

void render_finish(void) {
    if (backend != NULL) {
        backend->finish();
    }
}

int render_thumbnail(unsigned char *out, int max_w, int max_h, int *out_w, int *out_h) {
    int w = 0, h = 0, tw, th, x, y;
    double aspect = 4.0 / 3.0;
    const unsigned char *src;

    if (max_w <= 0 || max_h <= 0) {
        return -1;
    }
    if (backend != NULL && render_settings.mode == RENDER_NATIVE && pictures_presented > 0) {
        /* target 0 as last presented: the game's picture alone (the menus and the OSD are drawn into the window) */
        if (ensure_pixels(slots[0].w, slots[0].h) != 0 || backend->read_rgba(0, pixels, PIXELS_MAX, &w, &h) != 0) {
            return -1;
        }
        src = pixels;
        if (!render_settings.ps1_look && h > 0 && (double)w / (double)h < 2.0) {
            aspect = (double)w / (double)h; /* (its own shape: wider than 4:3 with a wide aspect; a hi-res screen's
                                             * 640 columns at a small scale stay 4:3) */
        }
    } else {
        if (ensure_pixels(1024, 512) != 0 || !gpu_display_rgba(pixels2, &w, &h)) {
            return -1;
        }
        src = pixels2;
    }
    if (w <= 0 || h <= 0) {
        return -1;
    }
    tw = max_w;
    th = (int)((double)max_w / aspect + 0.5);
    if (th > max_h) {
        th = max_h;
        tw = (int)((double)max_h * aspect + 0.5);
    }
    tw = tw < 1 ? 1 : tw;
    th = th < 1 ? 1 : th;
    /* a box filter: each pixel the mean of the source pixels under it */
    for (y = 0; y < th; y++) {
        int y0 = y * h / th, y1 = (y + 1) * h / th;

        y1 = y1 > y0 ? y1 : y0 + 1;
        for (x = 0; x < tw; x++) {
            int x0 = x * w / tw, x1 = (x + 1) * w / tw, sx, sy, c;
            unsigned int sum[3] = { 0, 0, 0 }, n;
            unsigned char *o = out + ((size_t)y * (size_t)tw + (size_t)x) * 4;

            x1 = x1 > x0 ? x1 : x0 + 1;
            for (sy = y0; sy < y1; sy++) {
                const unsigned char *p = src + ((size_t)sy * (size_t)w + (size_t)x0) * 4;

                for (sx = x0; sx < x1; sx++, p += 4) {
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                }
            }
            n = (unsigned int)((x1 - x0) * (y1 - y0));
            for (c = 0; c < 3; c++) {
                o[c] = (unsigned char)(sum[c] / n);
            }
            o[3] = 255;
        }
    }
    *out_w = tw;
    *out_h = th;
    return 0;
}

/* the CRT filter's values for a picture of vh window rows, the game's screen sw x sh drawn `hor` times as wide as 4:3
 * (render_backend.h's RCrt; docs/M2_FEATURES.md, "CRT filter"). Subtle: fine lines and an aperture grille, flat.
 * Strong: deep lines, a slot mask, a curved tube with dark corners. Custom: the crt_* settings */
static void crt_values(const RenderSettings *s, int vh, int sw, int sh, double hor, RCrt *c) {
    memset(c, 0, sizeof *c);
    if (s->crt == RENDER_CRT_OFF) {
        return;
    }
    c->on = 1;
    /* the beams follow the game's lines (240; an interlaced 480-line screen draws two a beam), its columns widened
     * with a wide picture */
    c->lines = (float)(sh > 300 ? sh / 2 : sh > 0 ? sh : 240);
    c->cols = (float)((sw > 0 ? sw : 320) * (hor > 1.0 ? hor : 1.0));
    c->mask_px = vh >= 1800 ? 2 : 1; /* (a 4K picture: the stripes two pixels wide, or they vanish at 100% scaling) */
    switch (s->crt) {
    case RENDER_CRT_SUBTLE:
        c->scanlines = 0.45f;
        c->mask = 0.20f;
        c->mask_kind = RCRT_MASK_APERTURE;
        c->glow = 0.12f;
        c->vignette = 0.20f;
        c->soft = 0.30f;
        break;
    case RENDER_CRT_STRONG:
        c->scanlines = 0.85f;
        c->mask = 0.45f;
        c->mask_kind = RCRT_MASK_SLOT;
        c->curvature = 0.5f;
        c->glow = 0.25f;
        c->vignette = 0.40f;
        c->soft = 0.45f;
        break;
    default:
        c->scanlines = (float)s->crt_scanlines / 100.0f;
        c->mask = (float)s->crt_mask / 100.0f;
        c->mask_kind = s->crt_mask_kind;
        c->curvature = (float)s->crt_curvature / 100.0f;
        c->glow = (float)s->crt_glow / 100.0f;
        c->vignette = 0.15f + 0.4f * c->curvature;
        c->soft = 0.40f;
        break;
    }
}

void render_present(unsigned int fbo, int target_w, int target_h, uint64_t now_ns) {
    int vw, vh, w, h, ss;
    const RHudPicture *hud;
    const RFrame *cur = preview, *prev;
    RCrt crt;
    double a, hor, t0 = 0.0;

    if (backend == NULL || target_w <= 0 || target_h <= 0) {
        return;
    }
    if (cur == NULL) {
        picture_records(now_ns, &cur, &prev);
    }
    stats_init();
    pic_ctx_valid = 0;
    if (build_stats.on > 0 || picture_log_path != NULL) {
        backend->finish();
        t0 = stats_now_ms();
    }
    /* the picture: 4:3, or (M2g) wider, Hor+, fitted into the window */
    a = shown_aspect = picture_aspect(target_w, target_h);
    if ((double)target_w > (double)target_h * a + 0.5) {
        vh = target_h;
        vw = (int)((double)target_h * a + 0.5);
    } else {
        vw = target_w;
        vh = (int)((double)target_w / a + 0.5);
    }
    ss = render_settings.ps1_look || render_settings.supersample < 1 ? 1 : render_settings.supersample;
    if (render_settings.ps1_look) {
        w = cur != NULL ? cur->screen_w : 320;
        h = cur != NULL ? cur->screen_h : 240;
    } else if (render_settings.scale > 0) {
        h = render_settings.scale * 240 * ss;
        w = (int)((double)h * a + 0.5);
    } else {
        w = vw * ss;
        h = vh * ss;
    }
    if (!render_settings.ps1_look && render_settings.scale <= 0 && cur != NULL && cur->front_end &&
            port_program_current == VERSUS_PROGRAM) {
        /* versus mode's menus: drawn at an even multiple of the screen (640 columns are two to a 320 one) below the
         * window's rows, so that every pixel of the menu is the same size, and brought up to the window as a picture:
         * the edges of its pixels are blended over about one of the window's, and nothing else is */
        int n = (vh - 1) / 480 * 2;

        h = (n < 2 ? 2 : n) * 240;
        w = (int)((double)h * a / 2.0 + 0.5) * 2; /* (even: the 4:3 middle starts on a whole pixel) */
    }
    hor = (double)w / ((double)h * 4.0 / 3.0);
    if (!render_settings.ps1_look && cur != NULL) {
        w *= render_finer_columns(w, hor, cur->screen_w);
    }
    if (render_settings.ps1_look) {
        hor = 1.0;
    }
    hud = hud_picture != NULL ? hud_picture(hor * 4.0 / 3.0) : NULL; /* (first: it may hide figures of the game's) */
    if (draw_picture(0, w, h, render_settings.ps1_look, render_settings.draw_only, now_ns, preview, (float)hor) != 0) {
        return;
    }
    crt_values(&render_settings, vh, cur != NULL ? cur->screen_w : 320, cur != NULL ? cur->screen_h : 240,
        hor, &crt);
    backend->present(lay_over(hud, hor), fbo, target_w, target_h, (target_w - vw) / 2, (target_h - vh) / 2, vw, vh,
        render_settings.ps1_look, &crt);
    pictures_presented++;
    pictures_texanim += pic_texanim_on && pic_texanim.moving > 0;
    if (pic_ctx_valid) {
        pictures_interpolated += pic_interp.on;
        pictures_snapped += pic_interp.snap;
    }
    if (dump_pictures_dir != NULL && port_vblank_count >= dump_pictures_from && port_vblank_count <= dump_pictures_to) {
        /* M2h: every picture presented in the window, at its internal resolution (target 0, resolved), named by
         * its vblank and its time (microseconds) */
        char path[1024];
        int pw, ph;
        static int made;

        if (!made) {
            made = 1;
            make_dir(dump_pictures_dir);
        }
        if (ensure_pixels(slots[0].w, slots[0].h) == 0 && backend->read_rgba(0, pixels, PIXELS_MAX, &pw, &ph) == 0) {
            snprintf(path, sizeof path, "%s/pic_%06u_%012llu.png", dump_pictures_dir, port_vblank_count,
                (unsigned long long)(now_ns / 1000ull));
            if (render_write_png(path, pixels, pw, ph) != 0) {
                port_log("[render] cannot write %s\n", path);
            }
        }
    }
    if (picture_log_path != NULL) {
        backend->finish();
        log_picture(now_ns, t0, stats_now_ms() - t0);
    }
    if (build_stats.on > 0) {
        double ms;

        backend->finish();
        ms = stats_now_ms() - t0;
        build_stats.frames++;
        build_stats.frame_ms += ms;
        build_stats.frame_max = ms > build_stats.frame_max ? ms : build_stats.frame_max;
        build_stats.frame_w = w;
        build_stats.frame_h = h;
    }
}

/* ---- native frame dumps and the comparison ------------------------------------------------------ */

/* native drawn for the comparison at the oracle's size (at compare_scale times it, box-filtered down) into buf */
static int compare_native(int ow, int oh, unsigned int draw_only, unsigned char *buf, int *nw, int *nh) {
    int q = compare_scale;

    if (draw_picture(1, ow * q, oh * q, !compare_modern, draw_only, 0, render_displayed(), 1.0f) != 0 ||
            backend->read_rgba(1, buf, PIXELS_MAX, nw, nh) != 0) {
        return -1;
    }
    if (q > 1 && *nw == ow * q && *nh == oh * q) {
        /* in place (each output pixel lies before the block it reads) */
        int x, y, dx, dy, c;

        for (y = 0; y < oh; y++) {
            for (x = 0; x < ow; x++) {
                unsigned int sum[4] = { 0, 0, 0, 0 };

                for (dy = 0; dy < q; dy++) {
                    for (dx = 0; dx < q; dx++) {
                        const unsigned char *p = buf + (((size_t)(y * q + dy) * (size_t)*nw) + (size_t)(x * q + dx)) * 4;

                        for (c = 0; c < 4; c++) {
                            sum[c] += p[c];
                        }
                    }
                }
                for (c = 0; c < 4; c++) {
                    buf[((size_t)y * (size_t)ow + (size_t)x) * 4 + (size_t)c] = (unsigned char)(sum[c] / (unsigned int)(q * q));
                }
            }
        }
        *nw = ow;
        *nh = oh;
    }
    return 0;
}

static void compare_picture(unsigned int n) {
    int ow, oh, nw = 0, nh = 0, fe;
    RCompareStats s;
    char path[1024];

    /* (M2e: the pictures the oracle was given no primitive for, the loading screen's, are frame
     * operations native draws too: compared like the rest) */
    /* (the read-backs first grown to hold any display area at the scale: growing them drops what they hold) */
    if ((compare_scale > 1 && ensure_pixels(1024 * compare_scale, 512 * compare_scale) != 0) || !render_latest() ||
            !gpu_display_rgba(pixels2, &ow, &oh)) {
        cmp.skipped++;
        return;
    }
    /* --render-compare-effects: native drawn first without the effect path (into heat), then with it: the pixels the
     * effects and placements change in native (more than 24 in a channel), logged and counted */
    if (compare_effects && (render_settings.draw_only & R_PATH_BIT(R_PATH_EFFECT))) {
        if (compare_native(ow, oh, render_settings.draw_only & ~R_PATH_BIT(R_PATH_EFFECT), heat, &nw, &nh) != 0) {
            cmp.skipped++;
            return;
        }
    }
    if (compare_native(ow, oh, render_settings.draw_only, pixels, &nw, &nh) != 0) {
        cmp.skipped++;
        return;
    }
    if (compare_effects && (render_settings.draw_only & R_PATH_BIT(R_PATH_EFFECT))) {
        long fx = 0, i;

        for (i = 0; i < (long)nw * nh; i++) {
            int c, d = 0;

            for (c = 0; c < 3; c++) {
                int e = abs((int)pixels[i * 4 + c] - (int)heat[i * 4 + c]);

                d = e > d ? e : d;
            }
            fx += d > 24;
        }
        cmp.fx_pixels += (unsigned long)fx;
        cmp.fx_pictures += fx > 0;
        port_log("[render] compare: picture %u vblank %u native effect pixels %ld\n", n, port_vblank_count, fx);
    }
    render_compare_rgba(pixels2, pixels, nw, nh, &s, heat);
    /* (M2f: the front-end programs' pictures are native too: counted with the rest, and also apart) */
    fe = port_program_current != 3;
    if (fe) {
        cmp.fe_pictures++;
        cmp.fe_over += s.off_share > render_settings.compare_limit;
    }
    cmp.pictures++;
    if (s.off_share > cmp.worst) {
        cmp.worst = s.off_share;
        cmp.worst_frame = n;
    }
    if (cmp.log == NULL) {
        snprintf(path, sizeof path, "%s/compare.txt", render_settings.compare_dir);
        cmp.log = fopen(path, "w");
        if (cmp.log != NULL) {
            fprintf(cmp.log, "# frame w h same near off off_edge off_share frontend (oracle vs native, 1x PS1 look; "
                             "frontend 1: a front-end program's picture)\n");
        }
    }
    if (cmp.log != NULL) {
        fprintf(cmp.log, "%u %d %d %ld %ld %ld %ld %.5f %d\n", n, nw, nh, s.same, s.one_step, s.off, s.off_edge, s.off_share,
            fe);
    }
    if (compare_all) {
        static FILE *index;

        if (index == NULL) {
            snprintf(path, sizeof path, "%s/index.txt", render_settings.compare_dir);
            index = fopen(path, "w");
        }
        if (index != NULL) {
            fprintf(index, "%u %u\n", n, port_vblank_count); /* the picture's number and its vblank */
            fflush(index);
        }
        snprintf(path, sizeof path, "%s/frame_%06u_oracle.png", render_settings.compare_dir, n);
        render_write_png(path, pixels2, nw, nh);
        snprintf(path, sizeof path, "%s/frame_%06u_native.png", render_settings.compare_dir, n);
        render_write_png(path, pixels, nw, nh);
    }
    if (s.off_share > render_settings.compare_limit) {
        cmp.over++;
        if (!compare_all && cmp.written < 50) {
            cmp.written++;
            snprintf(path, sizeof path, "%s/frame_%06u_oracle.png", render_settings.compare_dir, n);
            render_write_png(path, pixels2, nw, nh);
            snprintf(path, sizeof path, "%s/frame_%06u_native.png", render_settings.compare_dir, n);
            render_write_png(path, pixels, nw, nh);
            snprintf(path, sizeof path, "%s/frame_%06u_heat.png", render_settings.compare_dir, n);
            render_write_png(path, heat, nw, nh);
        }
    }
}

static void compare_report(void) {
    if (render_settings.compare_dir == NULL) {
        return;
    }
    if (cmp.log != NULL) {
        fclose(cmp.log);
        cmp.log = NULL;
    }
    port_log("[render] compare: %u pictures, %u over the limit (%.3f), %u skipped; worst %.5f at frame %u; "
             "front end: %u pictures, %u over\n",
        cmp.pictures, cmp.over, render_settings.compare_limit, cmp.skipped, cmp.worst, cmp.worst_frame, cmp.fe_pictures,
        cmp.fe_over);
    if (compare_effects) {
        port_log("[render] compare: native effect pixels %lu in %lu pictures\n", cmp.fx_pixels, cmp.fx_pictures);
    }
}

static void stats_report(void) {
    if (build_stats.on > 0 && build_stats.pictures > 0) {
        port_log("[render] build: %ld pictures, %.4f ms mean, %.3f ms max, %.0f primitives mean; record %.1f KiB mean, %.1f KiB max\n",
            build_stats.pictures, build_stats.total_ms / (double)build_stats.pictures, build_stats.max_ms,
            build_stats.prims / (double)build_stats.pictures, build_stats.rec_bytes / (double)build_stats.pictures / 1024.0,
            build_stats.rec_max / 1024.0);
        build_stats.pictures = 0;
    }
    if (build_stats.on > 0 && build_stats.frames > 0) {
        port_log("[render] present: %ld pictures at %dx%d (msaa %d, supersample %d), %.3f ms mean, %.3f ms max to the GPU's "
                 "finish\n",
            build_stats.frames, build_stats.frame_w, build_stats.frame_h, render_settings.ps1_look ? 0 : render_settings.msaa,
            render_settings.ps1_look ? 1 : render_settings.supersample, build_stats.frame_ms / (double)build_stats.frames,
            build_stats.frame_max);
        build_stats.frames = 0;
    }
}

/* M2h: how many pictures were presented and interpolated (at exit) */
static void pictures_report(void) {
    if (render_settings.mode == RENDER_NATIVE && pictures_presented > 0) {
        port_log("[render] pictures: %lu presented, %lu interpolated, %lu snapped (interpolate %d%s)\n",
            pictures_presented, pictures_interpolated, pictures_snapped,
            render_settings.interpolate, render_settings.ps1_look ? ", the PS1 look" : "");
        if (render_settings.ps1_look && render_settings.interpolate) {
            port_log("[render] PS1 look between the ticks: %lu worlds and %lu parts replayed through the picture's "
                     "camera; checked %lu records (%lu differ) and %lu parts (%lu differ)\n",
                render_ps1_interp.world, render_ps1_interp.parts, render_ps1_interp.checked, render_ps1_interp.differ,
                render_ps1_interp.parts_checked, render_ps1_interp.parts_differ);
        }
        if (render_2d_message_dims() > 0) {
            port_log("[render] message dim: %lu pictures\n", render_2d_message_dims());
        }
        if (pictures_texanim > 0) {
            port_log("[render] smooth texture animation: %lu pictures\n", pictures_texanim);
        }
        {
            unsigned long unmatched, skipped = render_2d_blackout_skips(&unmatched);

            if (skipped > 0 || unmatched > 0) {
                port_log("[render] area blackout: %lu pictures without it, %lu unmatched\n", skipped, unmatched);
            }
        }
    }
}

void render_report(void) {
    compare_report();
    stats_report();
    pictures_report();
}

void render_frame_shown(unsigned int n) {
    char path[1024];
    int w, h;

    if (backend == NULL) {
        return;
    }
    if (render_settings.compare_dir != NULL && n % (unsigned int)render_settings.compare_every == 0 &&
            port_vblank_count >= compare_from) {
        compare_picture(n);
    } else if (render_settings.compare_dir != NULL) {
        /* the pictures between the compared ones are drawn too (not read back): a picture drawn over
         * the last one (R_BASE_KEEP: the loading screen, the menus) needs the one before it */
        int ow, oh;

        if (render_latest() && gpu_display_rgba(pixels2, &ow, &oh)) {
            draw_picture(1, ow, oh, 1, render_settings.draw_only, 0, render_displayed(), 1.0f);
        }
    }
    if (render_settings.mode == RENDER_NATIVE && port_options.dump_frames != NULL) {
        int every = port_options.dump_every > 0 ? port_options.dump_every : 1;

        if (n % (unsigned int)every != 0) {
            return;
        }
        {
            static int made;

            if (!made) {
                made = 1;
                make_dir(port_options.dump_frames); /* when missing; an error shows at the first write */
            }
        }
        /* the native picture at its internal resolution (target 0, as last presented; resolved) */
        if (ensure_pixels(slots[0].w, slots[0].h) == 0 && backend->read_rgba(0, pixels, PIXELS_MAX, &w, &h) == 0) {
            snprintf(path, sizeof path, "%s/frame_%06u.png", port_options.dump_frames, n);
            if (render_write_png(path, pixels, w, h) != 0) {
                port_log("[render] cannot write %s\n", path);
            }
        }
    }
}
