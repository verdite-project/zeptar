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

#include <port/controls.h>
#include <port/host.h>
#include <port/menu.h>
#include <port/platform.h>

#include "../gpu/gpu.h"
#include "display.h"
#include "keys.h"
#include "../render/render.h"
#include "audio.h"

/* The PS1's NTSC vblank: 263 lines of 3,413 clocks at 53.693175 MHz, 59.826 Hz. It is the simulated
 * vblank the SPU renders 737.24 samples for (port/audio/audio.h, AUDIO_VBLANK_NUM/DEN), so paced at
 * this rate the sound reaches the device at 44,100 Hz; paced at 59.94 Hz it came 0.19% fast and the
 * device's queue filled until a vblank's sound was dropped (a click every 8 s). */
#define VBLANK_NS 16717572ull /* rounded */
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
static unsigned int last_shown = ~0u;
static Uint64 pace_start;
static unsigned int pace_vblanks;
static int fast_forward;
static unsigned int fast_forward_vblanks; /* the vblanks since Tab went down (pace() restarts pace_vblanks) */
static int applied_w, applied_h; /* the window size setting last applied (a resize by hand is kept until it changes) */
static int applied_gpu;            /* the gpu setting the open display was chosen for (a change opens the other) */
static Uint64 picture_ns;          /* the time of the picture being shown: real, or simulated headless */
static unsigned int render_shown = ~0u; /* the frames-shown count the native renderer last saw */
/* M2h, the display loop (docs/M2_HIGHFPS.md): how long a picture takes from its start until the next could start
 * (with vsync the swap's wait: the display's refresh), a running mean; and its numbers for the exit line */
static Uint64 picture_cost_ns = 4000000;
static Uint64 last_picture_start;
static struct {
    unsigned long vblanks, pictures, dropped, late_vblanks;
    Uint64 first_ns, last_ns;
} loop_stats;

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

/* The window and its GPU: the settings' gpu, else GL (hidden: headless, drawing offscreen). 0: open */
static int open_display(int hidden) {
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
        if (open_display(1) == 0) {
            picture_ready = 1;
        } else {
            port_log("[platform] headless without a GPU (%s): frames are dumped from VRAM only\n", SDL_GetError());
        }
        pace_start = SDL_GetTicksNS(); /* (--realtime: paced like a window) */
        return 0;
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        port_log("[platform] SDL_Init: %s\n", SDL_GetError());
        return -1;
    }
    sdl_up = 1;
    if (open_display(0) != 0) {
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
    return 0;
}

int platform_headless(void) {
    return headless;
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
        }
    }
}

/* the save states' and quick saves' keys (port/platform/keys.c, docs/SAVE_STATES.md) */
static void state_key(SDL_Scancode key, int shift) {
    switch (key) {
    case SDL_SCANCODE_F2: port_key(PORT_KEY_F2, shift); break;
    case SDL_SCANCODE_F4: port_key(PORT_KEY_F4, shift); break;
    case SDL_SCANCODE_F5: port_key(PORT_KEY_F5, shift); break;
    case SDL_SCANCODE_F6: port_key(PORT_KEY_F6, shift); break;
    case SDL_SCANCODE_F7: port_key(PORT_KEY_F7, shift); break;
    case SDL_SCANCODE_F9: port_key(PORT_KEY_F9, shift); break;
    case SDL_SCANCODE_F10: port_key(PORT_KEY_F10, shift); break;
    default: break;
    }
}

void platform_pump(void) {
    SDL_Event e;

    if (!sdl_up || (headless && !port_controls_synthetic())) {
        return;
    }
    port_controls_vblank(); /* (--kbm-events: the synthetic events due now, into SDL's queue) */
    port_controls_set_blocked(menu_holds_input()); /* (the F1 menu has the input: the mouse goes free) */
    while (SDL_PollEvent(&e)) {
        if (port_controls_listening() && port_controls_event(&e)) {
            continue; /* (the Controls tab is rebinding: the press is the controls', not the menu's) */
        }
        if (menu_event(&e)) {
            continue; /* the F1 menu's (port/ui/menu.cpp): F1, L3 + R3, and every input while it is open */
        }
        if (port_controls_event(&e)) {
            continue; /* (the controls' own: a rebinding press, the click that takes the mouse back) */
        }
        if (headless) {
            continue;
        }
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            port_exit(0, "the window was closed");
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat && (e.key.scancode == SDL_SCANCODE_F11 ||
                                     (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                render_settings.fullscreen = !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN);
                SDL_SetWindowFullscreen(window, render_settings.fullscreen);
            }
            if (!e.key.repeat) {
                state_key(e.key.scancode, (e.key.mod & SDL_KMOD_SHIFT) != 0);
            }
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
    fast_forward = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB] && !menu_holds_input();
    if (!fast_forward) {
        fast_forward_vblanks = 0; /* (a tap shows its first vblank's picture at once) */
    }
}

unsigned int platform_pad_buttons(int port) {
    unsigned int held = 0;
    size_t i;

    if (!sdl_up || port < 0 || port > 1) {
        return 0;
    }
    if (port == 0) {
        held |= port_controls_pad_buttons(); /* the keyboard and the mouse (nothing headless without --kbm-events) */
    }
    if (headless) {
        return held;
    }
    if (gamepads[port] != NULL) {
        SDL_Gamepad *g = gamepads[port];
        int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
        const int dead = 16000;

        for (i = 0; i < sizeof gamepad_map / sizeof gamepad_map[0]; i++) {
            if (SDL_GetGamepadButton(g, gamepad_map[i].button) && !port_controls_pad_reserved(gamepad_map[i].button)) {
                held |= gamepad_map[i].pad;
            }
        }
        if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > dead) {
            held |= PAD_L2;
        }
        if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > dead) {
            held |= PAD_R2;
        }
        /* the left stick as the d-pad (the game is digital) */
        held |= lx < -dead ? PAD_LEFT : lx > dead ? PAD_RIGHT : 0;
        held |= ly < -dead ? PAD_UP : ly > dead ? PAD_DOWN : 0;
    }
    return menu_pad_filter(held); /* nothing while the F1 menu is open */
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
    if (open_display(headless) != 0) {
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

/* the simulated vblank at real time: 59.826 a second, with a window (Tab held: as fast as it
 * goes); a run more than a few frames behind starts counting again rather than racing */
static void pace(void) {
    Uint64 now = SDL_GetTicksNS();
    Uint64 due;

    pace_vblanks++;
    due = pace_start + vblank_time_ns(pace_vblanks);
    if (fast_forward || now > due + 6 * VBLANK_NS) {
        pace_start = now;
        pace_vblanks = 0;
        return;
    }
    if (due > now) {
        SDL_DelayPrecise(due - now);
    }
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

/* M2h: pictures between the game's ticks are interpolated: native, not the PS1 look (20 fps), interpolation on */
static int high_rate(void) {
    return picture_ready && render_settings.mode == RENDER_NATIVE && render_settings.interpolate && !render_settings.ps1_look;
}

/* M2h, the display loop: while the host waits for the next simulated vblank, a picture per display refresh (vsync),
 * or per frame_cap period, or as many as it draws, each at its real time (the renderer interpolates from the
 * records' timestamps). The first picture of a vblank is always drawn; a later one is dropped when it would end
 * after the next vblank is due (a late picture would hold the game back). */
static void display_loop(unsigned int shown) {
    Uint64 due = pace_start + vblank_time_ns(pace_vblanks + 1);
    Uint64 cap_ns = render_settings.frame_cap > 0 ? 1000000000ull / (Uint64)render_settings.frame_cap : 0;
    int n = 0;

    loop_stats.vblanks++;
    for (;;) {
        Uint64 now = SDL_GetTicksNS(), start = now, end;

        if (cap_ns != 0 && last_picture_start != 0 && last_picture_start + cap_ns > start) {
            start = last_picture_start + cap_ns; /* the frame cap's next slot */
        }
        if (n > 0 && start + picture_cost_ns > due) {
            if (start < due) {
                loop_stats.dropped++; /* (there was time to start one, not to finish it) */
            }
            break;
        }
        if (n == 0 && now > due) {
            loop_stats.late_vblanks++; /* the game's slice ran past the vblank: one picture, then on */
        }
        if (start > now) {
            SDL_DelayPrecise(start - now);
            now = SDL_GetTicksNS();
            start = now;
        }
        picture_ns = start;
        port_controls_sample_mouse(); /* (the mouse's movement so far: the camera's lead) */
        platform_present();
        /* wait for the GPU (and with vsync the swap's refresh): the next picture's time is then the display's */
        render_finish();
        end = SDL_GetTicksNS();
        picture_cost_ns = (picture_cost_ns * 7 + (end - start)) / 8;
        last_picture_start = start;
        loop_stats.pictures++;
        if (loop_stats.first_ns == 0) {
            loop_stats.first_ns = start;
        }
        loop_stats.last_ns = start;
        if (n++ == 0) {
            frame_shown(shown);
        }
    }
}

/* The F1 menu holds the game still (menu_paused): pictures, with the menu, until it closes or a request in it
 * (a save state, a quick save, a teleport) needs the game. The game's vblank is not counted meanwhile, so its
 * ticks and its state never see the pause; the pacing starts again afterwards, and the sound device waits. */
static void menu_pause_loop(void) {
    audio_device_pause(1);
    while (menu_paused()) {
        Uint64 start = SDL_GetTicksNS();

        platform_pump();
        picture_ns = start;
        platform_present();
        render_finish();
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
    pace_start = SDL_GetTicksNS();
    pace_vblanks = 0;
    last_picture_start = 0;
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
        SDL_SetWindowSize(window, applied_w, applied_h);
    }
}

void platform_vblank(void) {
    unsigned int shown;

    if (!sdl_up) {
        return;
    }
    platform_pump();
    menu_vblank(); /* the F1 menu's --ui-open / --ui-shot / --ui-set due */
    if (menu_paused()) {
        menu_pause_loop();
    }
    shown = gpu_frames_shown();
    if (headless && !render_settings.realtime) {
        /* the native renderer's clock: each frame record is stamped with the time of the vblank that closed it
         * (headless: simulated time, so runs repeat exactly) */
        picture_ns = vblank_time_ns(port_vblank_count);
        render_records_stamp(picture_ns);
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
        if (shown != last_shown) {
            last_shown = shown;
            platform_present();
        }
        frame_shown(shown);
        return;
    }
    /* with a window (or --realtime): a record is stamped with the time its vblank was due (the pacing's even
     * clock: a slice's own running time does not shake the interpolation), the pictures with real time */
    render_records_stamp(pace_start + vblank_time_ns(pace_vblanks));
    if (high_rate() && !fast_forward) {
        display_loop(shown);
    } else {
        picture_ns = SDL_GetTicksNS();
        if (!fast_forward || (fast_forward_vblanks++ & 7) == 0) {
            /* fast forward: a picture every 8th vblank, so the swap's wait for the display does not
             * hold it back (counted on its own: pace() sets pace_vblanks back to 0 at each fast vblank, so
             * every vblank's picture was shown, held to the display's rate, and Tab barely sped anything up) */
            platform_present();
            if (headless) {
                render_finish();
            }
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
        port_log("[platform] display loop: %lu pictures in %lu vblanks (%.1f a second), %lu dropped late, %lu vblanks "
                 "behind\n",
            loop_stats.pictures, loop_stats.vblanks,
            (double)(loop_stats.pictures - 1) * 1e9 / (double)(loop_stats.last_ns - loop_stats.first_ns),
            loop_stats.dropped, loop_stats.late_vblanks);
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
