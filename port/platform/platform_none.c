/*
 * The platform layer without SDL3 (-DST_SDL3=OFF): headless only. No window,
 * no GL, no pad but the comparison's replay; frames can still be dumped from
 * VRAM (--dump-frames, port/gpu).
 */
#include <port/host.h>
#include <port/platform.h>

#include "../gpu/gpu.h"
#include "../sdk/menu_load.h"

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

unsigned int platform_pad_buttons(int port) {
    (void)port;
    return 0;
}

int platform_pad_connected(int port) {
    return port == 0;
}

void platform_vblank(void) {
}

void platform_apply_settings(void) {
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

/* the PC controls without SDL3 (port/include/port/controls.h): no keyboard or mouse; mouse look only from an
 * --input script's `look` lines */
#include <port/controls.h>
#include <port/replay.h>

void port_controls_init(void) {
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

void port_hook_menu_page_flip(void) {
}

void port_hook_menu_load(void) {
}

void port_hook_menu_screen(int screen) {
    (void)screen;
    menu_load_screen();
}
