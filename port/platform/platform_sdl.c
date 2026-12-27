/*
 * The platform layer on SDL3 (port/include/port/platform.h): the window and
 * its GPU (display.h: OpenGL or Vulkan), or with --headless a hidden window
 * drawing offscreen; the event pump; pad 1 from the keyboard and pads 1 and 2
 * from gamepads; showing frames and pacing the simulated vblanks to real time.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>
/* the program's main is its own (port/platform/main.c): SDL_main.h only for SDL_SetMainReady */
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <port/cinematic.h>
#include <port/controls.h>
#include <port/mods.h>
#include <port/fuzz.h>
#include <port/host.h>
#include <port/menu.h>
#include <port/platform.h>
#include <port/problem_report.h>
#include <port/savestate.h>
#include <port/update_notice.h>

#include "../gpu/gpu.h"
#include "display.h"
#include "window_icon.h"
#include "saves.h"
#include "../render/render.h"
#include "../sdk/menu_load.h"
#include "audio.h"

/* The PS1's NTSC vblank: 263 lines of 3,413 clocks at 53.693175 MHz, 59.826 Hz. It is the simulated
 * vblank the SPU renders 737.24 samples for (port/audio/audio.h, AUDIO_VBLANK_NUM/DEN), so paced at
 * this rate the sound reaches the device at 44,100 Hz; paced at 59.94 Hz it came 0.19% fast and the
 * device's queue filled until a vblank's sound was dropped (a click every 8 s). */
#define VBLANK_NS RENDER_VBLANK_NS /* rounded */
/* the time of the nth vblank since the pacing started: n * 1e9 * 263 * 3413 / 53693175 ns, exact to
 * the microsecond (no overflow for 90 hours) */
static Uint64 vblank_time_ns(unsigned int n) {
    return (Uint64)n * (263ull * 3413 * 1000000) / 53693175ull * 1000ull;
}

static int headless;
static int sdl_up;
static SDL_Window *window;
static const Display *display; /* the window's GPU (set while it is open) */
static int picture_ready;       /* a display is open: pictures can be drawn */
static SDL_Gamepad *gamepads[2];
extern int port_program_current; /* game/st_overlay.c: PSX.EXE's program running (5: VS.EXE) */
static unsigned int last_shown = ~0u;
static Uint64 pace_start;
static unsigned int pace_vblanks;
static int fast_forward;
#define FAST_FORWARD_SPEED 5 /* times real time, at most */
static Uint64 fast_start;         /* fast forward's own clock: when it started, and the vblanks paced since */
static unsigned int fast_paced;
static Uint64 clock_ahead;  /* how far the pictures' clock (the records' stamps, picture_ns) is ahead of real time: it
                             * runs with the game's vblanks, so fast forward moves it on (pace_fast) */
static Uint64 fast_no_wait;  /* until then a picture does not wait for the game to catch up: it could not (fast_picture_due) */
static Uint64 fast_picture; /* when fast forward's next picture is due; 0: at once */
static Uint64 fast_period;  /* the time between its pictures */
static struct {
    unsigned long vblanks, pictures;
    Uint64 ns, last_ns;
} fast_stats; /* for the exit line */
static int applied_w, applied_h; /* the window size setting last applied (a resize by hand is kept until it changes) */
static int applied_gpu;            /* the gpu setting the open display was chosen for (a change opens the other) */
static Uint64 picture_ns;          /* the time of the picture being shown: real, or simulated headless */
static unsigned int render_shown = ~0u; /* the frames-shown count the native renderer last saw */
/* M2h, the display loop (docs/M2_HIGHFPS.md): the frame cap's last slot; its numbers for the
 * exit line, with how late the game's vblanks started (pace() found the due time passed: the picture before ran
 * past it) */
static Uint64 cap_slot;
static struct {
    unsigned long vblanks, pictures, late_vblanks, behind;
    Uint64 first_ns, last_ns, behind_ns, behind_max_ns;
    Uint64 vblank_first_ns, vblank_last_ns; /* the first and the last vblank through it (the game's own pace) */
} loop_stats;
/* --frame-log (docs/M2_HIGHFPS.md): one line per picture of the display loop; the times it splits a vblank into */
static FILE *frame_log;
static Uint64 frame_log_t0;
static Uint64 slice_from;   /* the pacing let the game go on (pace() returned): the game's slice starts */
static Uint64 vblank_entry; /* platform_vblank entered: the slice ended */
static Uint64 events_ns;    /* the event pump's and the F1 menu's share of this vblank */
/* headless --realtime --display-hz N: a simulated vsync, a picture's swap waits for the next of N refreshes a second */
static Uint64 sim_refresh_origin;
static void frame_log_open(void);
static int high_rate(void);

/* LIBPAD's bits */
enum {
    PAD_SELECT = 1 << 0,
    PAD_L3 = 1 << 1,
    PAD_R3 = 1 << 2,
    PAD_START = 1 << 3,
    PAD_UP = 1 << 4,
    PAD_RIGHT = 1 << 5,
    PAD_DOWN = 1 << 6,
    PAD_LEFT = 1 << 7,
    PAD_L2 = 1 << 8,
    PAD_R2 = 1 << 9,
    PAD_L1 = 1 << 10,
    PAD_R1 = 1 << 11,
    PAD_TRIANGLE = 1 << 12,
    PAD_CIRCLE = 1 << 13,
    PAD_CROSS = 1 << 14,
    PAD_SQUARE = 1 << 15,
};

/* the keyboard and the mouse: port/platform/controls.c (docs/CONTROLS.md) */

static const struct {
    SDL_GamepadButton button;
    unsigned int pad;
} gamepad_map[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS }, { SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE },
    { SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE }, { SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE },
    { SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT }, { SDL_GAMEPAD_BUTTON_START, PAD_START },
    { SDL_GAMEPAD_BUTTON_LEFT_STICK, PAD_L3 }, { SDL_GAMEPAD_BUTTON_RIGHT_STICK, PAD_R3 },
    { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1 }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1 },
    { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT },
};

static const char *window_title(void) {
    if (render_settings.mode != RENDER_NATIVE) {
        return "Shadow Tower (M1 reference renderer)";
    }
    return display == &display_gl || display == NULL ? "Shadow Tower (native renderer)"
                                                      : "Shadow Tower (native renderer, Vulkan)";
}

/* The window and its GPU: the settings' gpu, else GL (hidden: headless, drawing offscreen; maximized: opened so,
 * its size the one it is restored to). 0: open */
static int open_display(int hidden, int maximized) {
    static const Display *const displays[] = {
        &display_gl,
#ifdef ST_HAVE_VULKAN
        &display_vulkan,
#endif
    };
    DisplayWindow want;
    size_t i, wanted = 0;

    for (i = 0; i < sizeof displays / sizeof displays[0]; i++) {
        if (strcmp(displays[i]->name, render_settings.gpu == RENDER_GPU_VULKAN ? "vulkan" : "gl") == 0) {
            wanted = i;
        }
    }
    if (render_settings.gpu == RENDER_GPU_VULKAN && wanted == 0) {
        port_log("[platform] gpu = vulkan: this build has no Vulkan (OpenGL instead)\n");
    }
    want.w = render_settings.window_w > 0 ? render_settings.window_w : 1280;
    want.h = render_settings.window_h > 0 ? render_settings.window_h : 720;
    want.flags = hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE;
    if (!hidden && render_settings.fullscreen) {
        want.flags |= SDL_WINDOW_FULLSCREEN;
    }
    if (!hidden && maximized) {
        want.flags |= SDL_WINDOW_MAXIMIZED;
    }
    want.headless = hidden;
    /* (the offscreen picture: --window's size, else 640x480) */
    want.picture_w = render_settings.window_w > 0 ? render_settings.window_w : 640;
    want.picture_h = render_settings.window_h > 0 ? render_settings.window_h : 480;
    applied_gpu = render_settings.gpu; /* (a fallback to GL is not tried again at each picture) */
    /* the wanted GPU, then GL */
    for (i = 0; i < 2; i++) {
        const Display *d = i == 0 ? displays[wanted] : &display_gl;

        if (i == 1 && d == displays[wanted]) {
            break;
        }
        display = d;
        want.title = window_title();
        window = d->open(&want);
        if (window != NULL) {
            if (!hidden && port_window_icon_set(window) != 0) {
                port_log("[platform] the window has no icon of its own\n");
            }
            return 0;
        }
        port_log("[platform] the window on %s did not open (%s)%s\n", d->name, SDL_GetError(),
            i == 0 && d != &display_gl ? ": OpenGL instead" : "");
        display = NULL;
    }
    return -1;
}

int platform_init(int flags) {
    headless = (flags & PLATFORM_HEADLESS) != 0;
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_APP_NAME, "Shadow Tower");
    SDL_SetHint(SDL_HINT_APP_ID, "zeptar"); /* (as the launcher's: a desktop finds the entry and its icon by it) */
    if (headless) {
        /* no display needed: the system's video driver when there is one (a hidden window),
         * else SDL's offscreen driver; no audio, no gamepads */
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
            if (!SDL_Init(SDL_INIT_VIDEO)) {
                port_log("[platform] headless without SDL video (%s): no GL\n", SDL_GetError());
                return 0;
            }
        }
        sdl_up = 1;
        if (open_display(1, 0) == 0) {
            picture_ready = 1;
        } else {
            port_log("[platform] headless without a GPU (%s): frames are dumped from VRAM only\n", SDL_GetError());
        }
        pace_start = SDL_GetTicksNS(); /* (--realtime: paced like a window) */
        frame_log_open();
        return 0;
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        port_log("[platform] SDL_Init: %s\n", SDL_GetError());
        return -1;
    }
    sdl_up = 1;
    if (open_display(0, render_settings.window_w == 0) != 0) {
        port_log("[platform] no OpenGL 3.3 or GLES 3.0 context: %s\n", SDL_GetError());
        return -1;
    }
    picture_ready = 1;
    applied_w = render_settings.window_w;
    applied_h = render_settings.window_h;
    port_controls_set_window(window); /* (the mouse is held in it while playing) */
    /* M2h: vsync (the default: one picture per display refresh) or not (the frame cap, or as many as it draws) */
    display->vsync(render_settings.vsync);
    pace_start = SDL_GetTicksNS();
    frame_log_open();
    return 0;
}

static void frame_log_open(void) {
    if (port_options.frame_log == NULL || frame_log != NULL) {
        return;
    }
    frame_log = fopen(port_options.frame_log, "w");
    if (frame_log == NULL) {
        port_log("[platform] cannot write %s\n", port_options.frame_log);
        return;
    }
    frame_log_t0 = SDL_GetTicksNS();
    fprintf(frame_log, "# vblank pic start_ms slice_ms events_ms present_ms finish_ms vsync_ms ahead_ms focus "
                       "(docs/M2_HIGHFPS.md)\n");
}

int platform_headless(void) {
    return headless;
}

int platform_speed(void) {
    return fast_forward ? FAST_FORWARD_SPEED : 1;
}

static void gamepad_added(SDL_JoystickID id) {
    int i;

    for (i = 0; i < 2; i++) {
        if (gamepads[i] == NULL) {
            gamepads[i] = SDL_OpenGamepad(id);
            if (gamepads[i] != NULL) {
                port_log("[platform] pad %d: %s\n", i + 1, SDL_GetGamepadName(gamepads[i]));
            }
            return;
        }
    }
}

static void gamepad_removed(SDL_JoystickID id) {
    int i;

    for (i = 0; i < 2; i++) {
        if (gamepads[i] != NULL && SDL_GetGamepadID(gamepads[i]) == id) {
            SDL_CloseGamepad(gamepads[i]);
            gamepads[i] = NULL;
            if (i == 0) {
                port_controls_pad_gone();
            }
        }
    }
}

void platform_toggle_fullscreen(void) {
    if (window == NULL || headless) {
        return;
    }
    render_settings.fullscreen = !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN);
    SDL_SetWindowFullscreen(window, render_settings.fullscreen);
}

/* a controller's event the game's pad 1 takes: the first controller's (or --kbm-events', which names none) */
static int other_pad(const SDL_Event *e) {
    SDL_JoystickID id = e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION ? e->gaxis.which : e->gbutton.which;

    if (e->type != SDL_EVENT_GAMEPAD_AXIS_MOTION && e->type != SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
            e->type != SDL_EVENT_GAMEPAD_BUTTON_UP) {
        return 0;
    }
    return id != 0 && (gamepads[0] == NULL || SDL_GetGamepadID(gamepads[0]) != id);
}

void platform_pump(void) {
    SDL_Event e;

    if (!sdl_up || (headless && !port_controls_synthetic())) {
        return;
    }
    port_controls_vblank(); /* (--kbm-events: the synthetic events due now, into SDL's queue) */
    port_controls_set_blocked(menu_holds_input()); /* (the F1 menu has the input: the mouse goes free) */
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data != NULL && port_mods_is_package(e.drop.data)) {
            port_state_notify("%s", port_mods_take_package(e.drop.data));
            continue;
        }
        if (other_pad(&e) && port_controls_listen_second(&e)) {
            continue; /* (a button for versus mode's player 2, pressed on the second controller) */
        }
        if (port_controls_listening() && !other_pad(&e) && port_controls_event(&e)) {
            continue; /* (the Controls tab is rebinding: the press is the controls', not the menu's) */
        }
        if (menu_event(&e)) {
            /* the F1 menu's (port/ui/menu.cpp): F1, L3 + R3, and every input while it is open. A release still
             * reaches the controls: a key pressed before a menu opened and let go in it (Enter on the pause menu's
             * LOAD DATA, let go on the Load screen) is up again for the game, not held (swallowed) until its next
             * release, which ate its next press. So does a trigger's movement */
            if (!other_pad(&e)) {
                port_controls_event_taken(&e);
            }
            continue;
        }
        if (!other_pad(&e) && port_controls_event(&e)) {
            continue; /* (the controls' own: a rebinding press, the click that takes the mouse back) */
        }
        if (headless && e.type != SDL_EVENT_QUIT) {
            continue; /* (but for the F1 menu's Quit to Desktop, and Ctrl+C) */
        }
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (port_fuzz_running()) {
                break; /* (a random player's Quit to Desktop: play goes on) */
            }
            port_exit(0, "the window was closed, or Quit to Desktop");
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat && e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)) {
                platform_toggle_fullscreen(); /* (always; the Full Screen key is port/platform/controls.c's) */
            }
#ifndef ZEPTAR_RELEASE
            if (!e.key.repeat && e.key.scancode == SDL_SCANCODE_F12) {
                /* F12: the oracle and the native renderer, back and forth (not saved to settings.ini). For debugging:
                 * a developer's build only, a release (ZEPTAR_VERSION) has no F12 */
                render_set_option("renderer", render_settings.mode == RENDER_NATIVE ? "oracle" : "native");
                platform_apply_settings();
                port_log("[render] F12: the %s renderer\n", render_settings.mode == RENDER_NATIVE ? "native" : "oracle");
            }
#endif
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            gamepad_added(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            gamepad_removed(e.gdevice.which);
            break;
        default:
            break;
        }
    }
    fast_forward = port_controls_fast_forward() && !menu_holds_input();
    if (!fast_forward) {
        fast_paced = 0;
        fast_picture = 0; /* (a tap shows its first vblank's picture at once) */
        fast_stats.last_ns = 0;
    }
}

/* ---- the analog sticks (port/include/port/sticks.h, docs/CONTROLS.md "The sticks") ---- */

#define STICK_DPAD_THROW 16000  /* the left stick pushed this far is the d-pad, out of play */
#define STICK_DPAD_LATELY 6     /* vblanks a press may take to reach the game's tick (two ticks) */

static unsigned int stick_dpad;        /* what the left stick pressed last, and when */
static unsigned int stick_dpad_vblank;

/* an axis of the gamepad at `port`, or of --kbm-events' `axis` lines for pad 1 */
static int pad_axis(int port, SDL_GamepadAxis axis) {
    int synthetic = port == 0 ? port_controls_synthetic_axis(axis) : 0;

    return synthetic != 0 || gamepads[port] == NULL ? synthetic : SDL_GetGamepadAxis(gamepads[port], axis);
}

/* the left stick as the d-pad. Pad 1's is the game's analog one in play, and one still pushed as play stops presses
 * nothing until it is let go: a menu opened while walking does not move its cursor */
static unsigned int left_stick_dpad(int port) {
    static int wait_release;
    int x = pad_axis(port, SDL_GAMEPAD_AXIS_LEFTX), y = pad_axis(port, SDL_GAMEPAD_AXIS_LEFTY);
    unsigned int bits = (x < -STICK_DPAD_THROW ? PAD_LEFT : x > STICK_DPAD_THROW ? PAD_RIGHT : 0u) |
                        (y < -STICK_DPAD_THROW ? PAD_UP : y > STICK_DPAD_THROW ? PAD_DOWN : 0u);

    if (port != 0) {
        return bits;
    }
    if (port_controls_in_play() && port_controls_owns_buttons()) {
        wait_release = bits != 0;
        return 0;
    }
    wait_release = wait_release && bits != 0;
    if (wait_release || bits == 0) {
        return 0;
    }
    stick_dpad = bits;
    stick_dpad_vblank = port_vblank_count;
    return bits;
}

/* the first controller for the cinematic camera: left x, y and right x, y, -1 .. 1 (the game's own dead zone), and the
 * d-pad (+ right, + down) */
void platform_fly_sticks(float stick[4], int *dpad_x, int *dpad_y) {
    static const SDL_GamepadAxis axes[4] = { SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX,
        SDL_GAMEPAD_AXIS_RIGHTY };
    SDL_Gamepad *g = gamepads[0];
    int i;

    for (i = 0; i < 4; i++) {
        stick[i] = port_stick_position(pad_axis(0, axes[i]));
    }
    *dpad_x = *dpad_y = 0;
    if (g != NULL && !headless) {
        *dpad_x = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) - SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        *dpad_y = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN) - SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP);
    }
}

PortSticks platform_pad_sticks(void) {
    static int wait_release;
    PortSticks sticks = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (!sdl_up || menu_holds_input() || !port_controls_owns_buttons()) {
        return sticks;
    }
    sticks.left_x = port_stick_position(pad_axis(0, SDL_GAMEPAD_AXIS_LEFTX));
    sticks.left_y = port_stick_position(pad_axis(0, SDL_GAMEPAD_AXIS_LEFTY));
    sticks.right_x = port_stick_position(pad_axis(0, SDL_GAMEPAD_AXIS_RIGHTX));
    sticks.right_y = port_stick_position(pad_axis(0, SDL_GAMEPAD_AXIS_RIGHTY));
    /* the sticks are the cinematic camera's while it flies, and one still pushed as it lands does not walk the player
     * on until both are let go (the buttons' rule too: port_controls_flight_pad) */
    if (port_cinematic_flying()) {
        wait_release = 1;
    } else if (sticks.left_x == 0.0f && sticks.left_y == 0.0f && sticks.right_x == 0.0f && sticks.right_y == 0.0f) {
        wait_release = 0;
    }
    if (wait_release) {
        static const PortSticks rest;

        return rest;
    }
    return sticks;
}

unsigned int platform_stick_dpad_lately(void) {
    return stick_dpad != 0 && port_vblank_count - stick_dpad_vblank <= STICK_DPAD_LATELY ? stick_dpad : 0;
}

unsigned int platform_pad_buttons(int port) {
    unsigned int held = 0;
    size_t i;

    if (!sdl_up || port < 0 || port > 1) {
        return 0;
    }
    if (port == 0 && port_program_current == 5) {
        /* versus mode (VS.EXE): the keyboard, the mouse and the first controller, and its left stick as the d-pad */
        return menu_pad_filter(port_controls_versus_buttons(0) | port_controls_stick_bits(left_stick_dpad(0)));
    }
    if (port == 1 && port_program_current == 5) {
        held = port_controls_versus_buttons(1); /* (player 2's keys, then the second controller) */
        if (!headless && gamepads[1] != NULL) {
            SDL_Gamepad *g = gamepads[1];
            int b;

            for (b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) {
                held |= port_controls_versus_pad2(b, SDL_GetGamepadButton(g, (SDL_GamepadButton)b));
            }
            for (b = 0; b < 2; b++) {
                held |= port_controls_versus_trigger2(b,
                    SDL_GetGamepadAxis(g, b ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000);
            }
        }
        return menu_pad_filter(held | (headless ? 0 : left_stick_dpad(1)));
    }
    if (port == 0) {
        /* the keyboard, the mouse and the first controller's buttons, all through the bindings (nothing headless without
         * --kbm-events), and its left stick as the menus' d-pad */
        held = port_controls_pad_buttons() | port_controls_stick_bits(left_stick_dpad(0));
        held = port_controls_button_page(port_controls_flight_pad(held)); /* (the game's BUTTON entry opens Key Bindings: controls.h) */
        held = port_controls_stats_page(held);
        return menu_pad_filter(held); /* nothing while the F1 menu is open */
    }
    if (headless) {
        return 0;
    }
    held |= left_stick_dpad(port);
    if (gamepads[port] != NULL) {
        SDL_Gamepad *g = gamepads[port];
        const int dead = 16000; /* (the triggers') */

        for (i = 0; i < sizeof gamepad_map / sizeof gamepad_map[0]; i++) {
            if (SDL_GetGamepadButton(g, gamepad_map[i].button)) {
                held |= gamepad_map[i].pad;
            }
        }
        if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > dead) {
            held |= PAD_L2;
        }
        if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > dead) {
            held |= PAD_R2;
        }
    }
    return menu_pad_filter(held);
}

int platform_pad_connected(int port) {
    if (port == 0) {
        return 1;
    }
    return port == 1 && gamepads[1] != NULL;
}

/* The gpu setting changed (the F1 menu's Graphics API): the window opens again on the other GPU, before a picture
 * (never inside one: the menu changes the setting while it draws). The menu, the renderer and the GPU close; the new
 * window takes the old one's place and size, then the old one goes (one window is always open). The game's state,
 * the records and VRAM are the host's and stay; the renderer uploads VRAM again. */
static void switch_display(void) {
    SDL_Window *old = window;
    const Display *was = display;
    int x = 0, y = 0, w = 0, h = 0;
    SDL_WindowFlags flags = SDL_GetWindowFlags(old);
    const char *wanted = render_settings.gpu == RENDER_GPU_VULKAN ? "vulkan" : "gl";

    applied_gpu = render_settings.gpu;
#ifndef ST_HAVE_VULKAN
    wanted = "gl"; /* (open_display's fallback: this build has no Vulkan) */
#endif
    if (strcmp(display->name, wanted) == 0) {
        port_log("[platform] gpu: the window is already on %s\n", display->name);
        return; /* (the API drawing already: a build without Vulkan, or OpenGL after Vulkan did not start) */
    }
    if (!SDL_GetWindowPosition(old, &x, &y) || !SDL_GetWindowSize(old, &w, &h)) {
        x = y = SDL_WINDOWPOS_UNDEFINED;
        w = h = 0;
    }
    port_log("[platform] gpu = %s: the window opens again\n", wanted);
    display->close();
    picture_ready = 0;
    if (open_display(headless, 0) != 0) {
        port_exit(1, "the window did not open again on any GPU");
    }
    SDL_DestroyWindow(old);
    picture_ready = 1;
    port_log("[platform] the window is on %s (was %s)\n", display->name, was->name);
    if (headless) {
        return;
    }
    if (!(flags & SDL_WINDOW_FULLSCREEN) && w > 0 && h > 0) {
        (void)SDL_SetWindowSize(window, w, h); /* (a size set by hand is kept) */
        (void)SDL_SetWindowPosition(window, x, y);
    }
    if (flags & SDL_WINDOW_MAXIMIZED) {
        (void)SDL_MaximizeWindow(window);
    }
    (void)SDL_RaiseWindow(window);
    port_controls_set_window(window);
    display->vsync(render_settings.vsync);
}

void platform_present(void) {
    if (!picture_ready) {
        return;
    }
    if (render_settings.gpu != applied_gpu) {
        switch_display();
    }
    display->show(window, picture_ns); /* (the picture, the F1 menu over it, shown) */
}

/* the pacing starts again at `now`: no time is owed (fast forward, a hidden menu load, the F1 menu closed) */
static void pace_restart(Uint64 now) {
    pace_start = now;
    pace_vblanks = 0;
    slice_from = now;
}

/* fast forward: whether this vblank gets a picture. One per refresh of the display (or per frame_cap period), on an even
 * clock: more would wait for the display's swap and hold the game back, fewer look choppy */
static int fast_picture_due(void) {
    Uint64 now = SDL_GetTicksNS();

    fast_stats.vblanks++;
    if (fast_stats.last_ns != 0) {
        fast_stats.ns += now - fast_stats.last_ns;
    }
    fast_stats.last_ns = now;
    if (fast_picture == 0) {
        const SDL_DisplayMode *mode = window != NULL ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : NULL;
        double hz = mode != NULL && mode->refresh_rate > 0.0f ? (double)mode->refresh_rate : 60.0;

        if (render_settings.frame_cap > 0 && render_settings.frame_cap < hz) {
            hz = render_settings.frame_cap;
        }
        fast_period = (Uint64)(1e9 / hz);
        fast_picture = now;
    }
    if (now < fast_picture) {
        return 0;
    }
    if (fast_paced != 0 && now >= fast_no_wait &&
            now > fast_start + vblank_time_ns(fast_paced + 1) / FAST_FORWARD_SPEED) {
        if (now < fast_picture + fast_period) {
            return 0; /* (the last swap's wait put the game behind: it catches up first, for a refresh at most) */
        }
        fast_no_wait = now + 1000000000ull; /* (it did not: a machine too slow for the speed. Waiting each time would
                                             * lose every other picture, so it is tried once a second) */
    }
    fast_picture += fast_period;
    if (fast_picture <= now) {
        fast_picture = now + fast_period; /* (more than a period behind: the clock starts again) */
    }
    fast_stats.pictures++;
    return 1;
}

/* the vblank at fast forward's speed */
static void pace_fast(Uint64 now) {
    Uint64 stamp = pace_start + vblank_time_ns(pace_vblanks); /* this vblank's (platform_vblank) */
    Uint64 due, passed;

    if (fast_paced == 0) {
        fast_start = now;
    }
    due = fast_start + vblank_time_ns(++fast_paced) / FAST_FORWARD_SPEED;
    if (due > now) {
        SDL_DelayPrecise(due - now);
    } else if (now > due + 3 * VBLANK_NS) {
        fast_paced = 0; /* (slower than that: no burst to catch up. A picture's wait for the display is caught up) */
    }
    pace_restart(SDL_GetTicksNS());
    /* the next vblank's stamp is a whole vblank on, however little real time passed: the pictures between two ticks are
     * placed by the ticks' distance, and with fast ticks (10 ms) followed by normal ones (50 ms) in real time the
     * first pictures after fast forward ran to the latest tick at once and stood there until the next (a stutter) */
    passed = pace_start > stamp ? pace_start - stamp : 0;
    if (passed < VBLANK_NS) {
        clock_ahead += VBLANK_NS - passed;
    }
}

/* the simulated vblank at real time: 59.826 a second, with a window (fast forward held:
 * FAST_FORWARD_SPEED times that); a run more than a few frames behind starts counting again rather than racing */
static void pace(void) {
    Uint64 now = SDL_GetTicksNS();
    Uint64 due;

    if (fast_forward) {
        pace_fast(now);
        return;
    }
    pace_vblanks++;
    due = pace_start + vblank_time_ns(pace_vblanks);
    if (now > due + 6 * VBLANK_NS) {
        pace_restart(now);
        return;
    }
    if (due > now) {
        SDL_DelayPrecise(due - now);
    } else if (high_rate()) {
        loop_stats.behind++; /* (the display loop's last picture ran past the due time) */
        loop_stats.behind_ns += now - due;
        if (now - due > loop_stats.behind_max_ns) {
            loop_stats.behind_max_ns = now - due;
        }
    }
    slice_from = SDL_GetTicksNS();
}

/* a new frame shown: native --dump-frames, --render-compare (on the host's stack, after the first picture of
 * the vblank) */
static void frame_shown(unsigned int shown) {
    if (picture_ready && shown != render_shown) {
        if (render_shown != ~0u || shown > 0) {
            render_frame_shown(shown - 1);
        }
        render_shown = shown;
    }
}

/* M2h: pictures between the game's ticks are interpolated: native, interpolation on (the PS1 look too: it is the
 * picture, the frame rate is the player's; docs/M2_HIGHFPS.md section 10) */
static int high_rate(void) {
    return picture_ready && render_settings.mode == RENDER_NATIVE && render_settings.interpolate;
}

/* A whole vblank behind at `now` (a picture takes longer than a vblank: a slow GPU, a busy computer): this vblank gets
 * no picture, so the game catches up. Until 12-19 every vblank drew one: below 60 pictures a second the game ran in
 * slow motion and its sound starved (scratchy, jumping). A game that cannot keep up at all still shows 10 a second. */
#define PICTURE_GAP_MAX_NS 100000000ull
static Uint64 last_picture_ns; /* when the last picture started */

static int skip_picture(Uint64 now) {
    return now > pace_start + vblank_time_ns(pace_vblanks + 1) && now - last_picture_ns < PICTURE_GAP_MAX_NS;
}

/* --slow-picture (tests): a slow GPU */
static void slow_picture(void) {
    if (render_settings.slow_picture_ms > 0) {
        SDL_DelayPrecise((Uint64)render_settings.slow_picture_ms * 1000000ull);
    }
}

/* M2h, the display loop: while the host waits for the next simulated vblank, a picture per display refresh (vsync),
 * or per frame_cap period, or as many as it draws, each at its real time (the renderer interpolates from the
 * records' timestamps). The first picture of a vblank is always drawn, and a later one whenever it can start
 * before the next vblank is due, even when it ends after it: the game's vblank then runs up to one picture late
 * (with vsync less than a refresh; its records keep the due time, and pace() catches up as the pacing's clock is
 * absolute), and the display gets a picture at every refresh. Dropping the picture that would end after the
 * vblank instead left a refresh without one whenever the game's slice and the next picture did not fit before the
 * refresh after the vblank: 59.826 Hz against a 240 Hz display drifts through that phase every 1.4 s, and a
 * focused fullscreen window (the swap waits for the real refresh) showed 240 and 180 fps by turns. */
static void display_loop(unsigned int shown) {
    Uint64 due = pace_start + vblank_time_ns(pace_vblanks + 1);
    Uint64 cap_ns = render_settings.frame_cap > 0 ? 1000000000ull / (Uint64)render_settings.frame_cap : 0;
    int n = 0;

    loop_stats.vblanks++;
    loop_stats.vblank_last_ns = SDL_GetTicksNS();
    if (loop_stats.vblank_first_ns == 0) {
        loop_stats.vblank_first_ns = loop_stats.vblank_last_ns;
    }
    for (;;) {
        Uint64 now = SDL_GetTicksNS(), start = now, slot = now, end, presented, finished;

        if (cap_ns != 0 && cap_slot != 0) {
            /* the frame cap's next slot, on an even clock (from the last slot, not the last start: the game's slices
             * would push every later slot back), started again when more than a period behind */
            slot = cap_slot + cap_ns;
            if (slot + cap_ns <= now) {
                slot = now;
            }
            start = slot > now ? slot : now;
        }
        if (start >= due && (n > 0 || slot > now)) {
            /* the next picture is the next vblank's: after this one's pictures, or (a frame cap slower than the
             * vblanks, 30..59) none in this vblank at all. Until 12-13 a vblank's first picture was always drawn,
             * waiting for its slot: at a cap of 30 the game's vblanks ran at 30 a second, the game at half speed and
             * its sound starved (scratchy, lagging) */
            break;
        }
        if (n == 0 && now > due) {
            loop_stats.late_vblanks++;
            if (skip_picture(now)) {
                break;
            }
        }
        if (start > now) {
            SDL_DelayPrecise(start - now);
            now = SDL_GetTicksNS();
            start = now;
            if (start >= due) {
                /* the wait for the cap's slot overran the vblank (SDL_DelayPrecise wakes a little late): the picture
                 * is the next vblank's first (its slot is kept). Drawn here its time was past the next tick's, which
                 * the game had not run yet: t = 1, the latest tick held, a picture out of step with its neighbours */
                break;
            }
        }
        picture_ns = start + clock_ahead;
        port_controls_sample_mouse(); /* (the mouse's movement so far: the camera's lead) */
        platform_present();
        presented = SDL_GetTicksNS();
        /* wait for the GPU (and with vsync the swap's refresh): the next picture's time is then the display's */
        render_finish();
        slow_picture();
        finished = end = SDL_GetTicksNS();
        if (headless && render_settings.display_hz > 0) {
            /* --realtime --display-hz N: the swap's wait for the next refresh of a simulated N Hz display */
            Uint64 hz = (Uint64)render_settings.display_hz, k;

            if (sim_refresh_origin == 0) {
                sim_refresh_origin = end;
            }
            k = ((end - sim_refresh_origin) * hz + 999999999ull) / 1000000000ull;
            if (sim_refresh_origin + k * 1000000000ull / hz > end) {
                SDL_DelayPrecise(sim_refresh_origin + k * 1000000000ull / hz - end);
            }
            end = SDL_GetTicksNS();
        }
        if (frame_log != NULL) {
            int focus = window == NULL || headless ? -1 : (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;

            fprintf(frame_log, "%u %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %d\n", port_vblank_count, n,
                (double)(start - frame_log_t0) / 1e6,
                n == 0 && slice_from != 0 && vblank_entry > slice_from ? (double)(vblank_entry - slice_from) / 1e6 : 0.0,
                n == 0 ? (double)events_ns / 1e6 : 0.0, (double)(presented - start) / 1e6,
                (double)(finished - presented) / 1e6, (double)(end - finished) / 1e6,
                ((double)due - (double)start) / 1e6, focus);
        }
        cap_slot = slot;
        loop_stats.pictures++;
        if (loop_stats.first_ns == 0) {
            loop_stats.first_ns = start;
        }
        loop_stats.last_ns = last_picture_ns = start;
        if (n++ == 0) {
            frame_shown(shown);
        }
    }
}

/* The F1 menu holds the game still (menu_paused): pictures, with the menu, until it closes or a request in it
 * (a save state, a quick save, a teleport) needs the game. The game's vblank is not counted meanwhile, so its
 * ticks and its state never see the pause; the pacing starts again afterwards, and the sound device waits. */
static void menu_pause_loop(void) {
    unsigned int pictures = 0;

    audio_device_pause(1);
    while (menu_paused()) {
        Uint64 start = SDL_GetTicksNS();

        platform_pump();
        picture_ns = start + clock_ahead;
        platform_present();
        render_finish();
        if (headless) {
            /* (--menu-pause-headless, a test: the synthetic events' clock goes on, and a pause that never ends is
             * a failure, not a hang) */
            port_controls_paused_picture();
            if (++pictures > 20000 && !port_fuzz_running()) {
                port_log("[platform] the menu's pause never ended (20000 pictures, vblank %u)\n", port_vblank_count);
                port_exit(3, "the menu's pause never ended");
            }
            continue;
        }
        if (!render_settings.vsync || render_settings.mode != RENDER_NATIVE) {
            /* (no vsync to wait on: about 120 pictures a second, or the frame cap's) */
            Uint64 period = render_settings.frame_cap > 0 ? 1000000000ull / (Uint64)render_settings.frame_cap
                                                          : 8333333ull;
            Uint64 spent = SDL_GetTicksNS() - start;

            if (spent < period) {
                SDL_DelayPrecise(period - spent);
            }
        }
    }
    audio_device_pause(0);
    pace_restart(SDL_GetTicksNS());
    cap_slot = 0;
}

/* The settings changed (port/ui/menu.cpp): the window, vsync and the title follow at once; the renderer's own
 * settings are read at each picture */
void platform_apply_settings(void) {
    if (!sdl_up || headless || window == NULL) {
        return;
    }
    display->vsync(render_settings.vsync);
    SDL_SetWindowTitle(window, window_title());
    if (render_settings.fullscreen != ((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0)) {
        SDL_SetWindowFullscreen(window, render_settings.fullscreen);
    }
    if (render_settings.window_w != applied_w || render_settings.window_h != applied_h) {
        applied_w = render_settings.window_w;
        applied_h = render_settings.window_h;
        if (render_settings.fullscreen) {
            SDL_SetWindowFullscreen(window, false); /* (a size chosen: shown as a window) */
            render_settings.fullscreen = 0;
        }
        if (applied_w == 0) {
            SDL_MaximizeWindow(window);
        } else {
            SDL_RestoreWindow(window); /* (a maximized window takes no size) */
            SDL_SetWindowSize(window, applied_w, applied_h);
        }
    }
}

void platform_vblank(void) {
    unsigned int shown;

    if (!sdl_up) {
        return;
    }
    vblank_entry = SDL_GetTicksNS();
    platform_pump();
    menu_vblank(); /* the F1 menu's --ui-open / --ui-shot / --ui-set due */
    port_report_vblank(); /* a --report-at due (port/include/port/problem_report.h) */
    port_update_vblank(); /* Update's quit, the update notice's line (port/include/port/update_notice.h) */
    events_ns = SDL_GetTicksNS() - vblank_entry;
    if (menu_paused()) {
        menu_pause_loop();
    }
    menu_load_set_enabled(render_settings.fast_menu_loads);
    shown = gpu_frames_shown();
    if (headless && !render_settings.realtime) {
        /* the native renderer's clock: each frame record is stamped with the time of the vblank that closed it
         * (headless: simulated time, so runs repeat exactly) */
        picture_ns = vblank_time_ns(port_vblank_count);
        render_records_stamp(picture_ns);
        if (menu_load_hiding(port_vblank_count)) {
            /* a pause-menu page's load (port/sdk/menu_load.c): no picture, though the game runs this vblank as
             * on the PS1; the next picture shown is the page's first */
            return;
        }
        if (picture_ready && render_settings.mode == RENDER_NATIVE && render_settings.display_hz > 0) {
            /* M2h: a simulated display at display_hz: a picture at each of its refreshes until the next vblank
             * (deterministic: a one-picture glitch reproduces; with interpolation off or the PS1 look the same
             * picture repeats, as a real display shows 20 fps) */
            Uint64 hz = (Uint64)render_settings.display_hz, end = vblank_time_ns(port_vblank_count + 1);
            Uint64 k = (picture_ns * hz + 999999999ull) / 1000000000ull;
            int n = 0;

            for (; k * 1000000000ull / hz < end; k++) {
                picture_ns = k * 1000000000ull / hz;
                platform_present();
                if (n++ == 0) {
                    frame_shown(shown);
                }
            }
            return;
        }
        if (shown != last_shown || port_saves_screen() != 0) {
            /* (a new frame; or the Load or Save screen over the game's still picture: its own pictures) */
            last_shown = shown;
            platform_present();
        }
        frame_shown(shown);
        return;
    }
    /* with a window (or --realtime): a record is stamped with the time its vblank was due (the pacing's even
     * clock: a slice's own running time does not shake the interpolation), the pictures with real time */
    render_records_stamp(pace_start + vblank_time_ns(pace_vblanks) + clock_ahead);
    if (menu_load_hiding(port_vblank_count)) {
        /* a pause-menu page's load (port/sdk/menu_load.c): no picture and no wait, though the game runs this
         * vblank as on the PS1; the next picture shown is the page's first */
        pace_restart(SDL_GetTicksNS());
        return;
    }
    if (high_rate() && !fast_forward) {
        display_loop(shown);
    } else {
        Uint64 now = SDL_GetTicksNS();

        picture_ns = now + clock_ahead;
        if (fast_forward ? fast_picture_due() : !skip_picture(now)) {
            last_picture_ns = now;
            platform_present();
            if (headless) {
                render_finish();
            }
            slow_picture();
        }
        frame_shown(shown);
    }
    pace();
}

void platform_shutdown(void) {
    int i;

    if (port_options.verbose) {
        gpu_report();
    }
    if (loop_stats.pictures > 1 && loop_stats.last_ns > loop_stats.first_ns) {
        port_log("[platform] display loop: %lu pictures in %lu vblanks (%.1f a second; the vblanks %.2f a second), "
                 "%lu vblanks behind, %lu started late (mean %.2f ms, max %.2f)\n",
            loop_stats.pictures, loop_stats.vblanks,
            (double)(loop_stats.pictures - 1) * 1e9 / (double)(loop_stats.last_ns - loop_stats.first_ns),
            loop_stats.vblank_last_ns > loop_stats.vblank_first_ns
                ? (double)(loop_stats.vblanks - 1) * 1e9 / (double)(loop_stats.vblank_last_ns - loop_stats.vblank_first_ns)
                : 0.0,
            loop_stats.late_vblanks, loop_stats.behind,
            loop_stats.behind ? (double)loop_stats.behind_ns / 1e6 / (double)loop_stats.behind : 0.0,
            (double)loop_stats.behind_max_ns / 1e6);
    }
    if (fast_stats.ns > 0) {
        port_log("[platform] fast forward: %.2fx, %.1f pictures a second\n",
            (double)vblank_time_ns((unsigned int)fast_stats.vblanks) / (double)fast_stats.ns,
            (double)fast_stats.pictures * 1e9 / (double)fast_stats.ns);
    }
    if (frame_log != NULL) {
        fclose(frame_log);
        frame_log = NULL;
    }
    if (display != NULL) {
        display->close(); /* (the menu, the renderer, the GPU) */
        display = NULL;
        picture_ready = 0;
    }
    if (!sdl_up) {
        return;
    }
    for (i = 0; i < 2; i++) {
        if (gamepads[i] != NULL) {
            SDL_CloseGamepad(gamepads[i]);
            gamepads[i] = NULL;
        }
    }
    if (window != NULL) {
        SDL_DestroyWindow(window);
        window = NULL;
    }
    SDL_Quit();
    sdl_up = 0;
}
