/*
 * The platform layer without SDL3 (-DST_SDL3=OFF): headless only. No window,
 * no GL, no pad but the comparison's replay; frames can still be dumped from
 * VRAM (--dump-frames, port/gpu).
 */
#include <port/host.h>
#include <port/platform.h>

#include "disc_ahead.h"
#include "../gpu/gpu.h"

int platform_init(int flags) {
    if (!(flags & PLATFORM_HEADLESS)) {
        port_log("[platform] built without SDL3 (ST_SDL3=OFF): headless only, run with --headless\n");
        return -1;
    }
    return 0;
}

void platform_pump(void) {
}

void platform_present(void) {
}

void platform_shutdown(void) {
    if (port_options.verbose) {
        gpu_report();
    }
}

int platform_headless(void) {
    return 1;
}

int platform_speed(void) {
    return 1;
}

unsigned int platform_pad_buttons(int port) {
    (void)port;
    return 0;
}

PortSticks platform_pad_sticks(void) {
    PortSticks rest = { 0.0f, 0.0f, 0.0f, 0.0f };

    return rest;
}

unsigned int platform_stick_dpad_lately(void) {
    return 0;
}

int platform_pad_connected(int port) {
    return port == 0;
}

void platform_vblank(void) {
}

void platform_apply_settings(void) {
}

/* the random player (port/include/port/fuzz.h) plays through SDL's events: none */
#include <port/fuzz.h>

int port_fuzz_parse_option(int argc, char **argv, int *i) {
    (void)argc;
    (void)argv;
    (void)i;
    return 0;
}

const char *port_fuzz_usage(void) {
    return "";
}

void port_fuzz_start(void) {
}

/* the F1 menu (port/include/port/menu.h) needs a window: without SDL3 there is none */
#include <port/menu.h>

int menu_parse_option(int argc, char **argv, int *i) {
    (void)argc;
    (void)argv;
    (void)i;
    return 0;
}

const char *menu_usage(void) {
    return "";
}

/* the problem report (port/include/port/problem_report.h) is the F1 menu's: none */
int port_report_parse_option(int argc, char **argv, int *i) {
    (void)argc;
    (void)argv;
    (void)i;
    return 0;
}

const char *port_report_usage(void) {
    return "";
}

/* the load and save screens (port/platform/saves.h) are the menu's: none, so the game's card screens run */
int menu_saves_open(int screen) {
    (void)screen;
    return 0;
}

void menu_saves_close(void) {
}

/* the PC controls without SDL3 (port/include/port/controls.h): no keyboard or mouse; mouse look only from an
 * --input script's `look` lines */
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/replay.h>
#include <string.h>

void port_controls_init(void) {
}

int port_controls_add_action(const char *id, const char *label, const char *binds) {
    (void)id, (void)label, (void)binds;
    return -1;
}

int port_controls_take_presses(int action) {
    (void)action;
    return 0;
}

int port_controls_action_held(int action) {
    (void)action;
    return 0;
}

const char *port_controls_first_bound(int action) {
    (void)action;
    return "";
}

int port_controls_is_key(const char *key) {
    (void)key;
    return 0;
}

void port_controls_write_section(void *f) {
    (void)f;
}

int port_controls_parse_option(int argc, char **argv, int *i) {
    (void)argc, (void)argv, (void)i;
    return 0;
}

const char *port_controls_usage(void) {
    return "";
}

void port_controls_state_loaded(void) {
}

void port_controls_take_look(int *yaw, int *pitch) {
    *yaw = *pitch = 0;
    if (port_options.input != 0) {
        port_input_take_look(port_vblank_count, yaw, pitch);
    }
}

/* (the cinematic camera: cinematic.h) */
int port_controls_take_quick_steps(void) {
    return 0;
}

int port_controls_take_quick_use(void) {
    return 0;
}

int port_controls_run_held(void) {
    return 0;
}

int port_controls_quick_menu_asked(void) {
    return 1; /* (no keys of the port's: the game's buttons are its own) */
}

void port_controls_take_fly(PortFlyInput *in) {
    int yaw = 0, pitch = 0;

    memset(in, 0, sizeof *in);
    if (port_options.input != 0) {
        port_input_take_look(port_vblank_count, &yaw, &pitch);
    }
    in->look_yaw = yaw;
    in->look_pitch = pitch;
}

void port_controls_applied(int yaw, int pitch, int view_yaw, int view_pitch) {
    (void)yaw, (void)pitch, (void)view_yaw, (void)view_pitch;
}

void port_controls_camera_turn(int *yaw, int *pitch) {
    *yaw = *pitch = 0;
}

void port_controls_camera_captured(void) {
}

int port_controls_lead(double *yaw, double *pitch) {
    *yaw = *pitch = 0.0;
    return 0;
}

PortWalkKeys port_controls_walk_keys(void) {
    PortWalkKeys none = { 0, 0 };

    return none;
}

void port_hook_menu_page_flip(void) {
}

void port_hook_menu_load(void) {
}

void port_hook_disc_read(void) {
}

int port_menu_load_running(void) {
    return 0;
}

void port_hook_menu_screen(int screen) {
    (void)screen;
}

int port_controls_circle_confirms(void) {
    return 0;
}

int port_controls_menu_screen(void) {
    return 0;
}

/* versus mode's menus (port/include/port/versus.h): no mouse */
#include <string.h>
#include <port/versus.h>

int port_versus_menu(int width, PortVersusMouse *mouse) {
    (void)width;
    memset(mouse, 0, sizeof *mouse);
    return 0;
}

void port_versus_menu_done(void) {
}

void port_controls_versus_fight(void) {
}

/* port/platform/disc_ahead.c: no threads without SDL */
int port_disc_ahead_parse_option(int argc, char **argv, int *i) {
    (void)argc;
    (void)argv;
    (void)i;
    return 0;
}

const char *port_disc_ahead_usage(void) {
    return "";
}

void port_disc_ahead_start(int headless) {
    (void)headless;
}
