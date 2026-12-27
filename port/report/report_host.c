/* What the problem report and the update notice read of the port's C side (port/include/port/problem_report.h,
 * port/include/port/update_notice.h), and their vblank. Host code, main thread. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include <port/host.h>
#include <port/problem_report.h>
#include <port/savestate.h>
#include <port/update_notice.h>
#include <port/update_offer.h>

#include "../render/render.h"
#include "../render/render_png.h"
#ifdef ST_HAVE_VULKAN
#include "../render/vk/vk_internal.h"
#endif

extern unsigned int port_frame_hook_calls; /* port/include/port/overlays.h */

#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02

int port_report_no_open(void) {
    const char *no_open = getenv("ZEPTAR_REPORT_NO_OPEN");

    return port_options.headless || (no_open != NULL && no_open[0] == '1');
}

const char *port_report_settings_file(void) {
    const char *path = render_settings.settings_path;

    return path != NULL && strcmp(path, "none") != 0 ? path : NULL;
}

void port_report_gpu(char *out, int size) {
#ifdef ST_HAVE_VULKAN
    if (vkd.device != VK_NULL_HANDLE) {
        snprintf(out, (size_t)size, "Vulkan: %s (Vulkan %u.%u.%u, driver %08x, vendor %04x, device %04x)",
            vkd.props.deviceName, VK_API_VERSION_MAJOR(vkd.props.apiVersion),
            VK_API_VERSION_MINOR(vkd.props.apiVersion), VK_API_VERSION_PATCH(vkd.props.apiVersion),
            vkd.props.driverVersion, vkd.props.vendorID, vkd.props.deviceID);
        return;
    }
#endif
    if (SDL_GL_GetCurrentContext() != NULL) {
        typedef const unsigned char *(*GetString)(unsigned int);
        GetString get = (GetString)SDL_GL_GetProcAddress("glGetString");
        const unsigned char *version = get != NULL ? get(GL_VERSION) : NULL;
        const unsigned char *renderer = get != NULL ? get(GL_RENDERER) : NULL;

        snprintf(out, (size_t)size, "OpenGL %s (%s)", version != NULL ? (const char *)version : "?",
            renderer != NULL ? (const char *)renderer : "?");
        return;
    }
    snprintf(out, (size_t)size, "none open (no window, or the renderer did not start)");
}

#define PICTURE_W 960
#define PICTURE_H 540

int port_report_picture(const char *path) {
    unsigned char *rgba = malloc((size_t)PICTURE_W * PICTURE_H * 4);
    int w, h, result = -1;

    if (rgba != NULL && render_thumbnail(rgba, PICTURE_W, PICTURE_H, &w, &h) == 0) {
        result = render_write_png(path, rgba, w, h);
    }
    free(rgba);
    return result;
}

const char *port_report_disc(void) {
    return port_options.disc != NULL ? port_options.disc : "";
}

unsigned int port_report_vblanks(void) {
    return port_vblank_count;
}

int port_report_headless(void) {
    return port_options.headless;
}

/* the update notice's line on the screen: once a run, a few seconds into play, unless the title offered the update */
#define UPDATE_LINE_AFTER_FRAMES 120

void port_update_vblank(void) {
    static int line_shown;

    port_update_offer_vblank();
    if (port_update_quit_wanted()) {
        port_exit(0, "Update was chosen: the launcher updates");
    }
    if (!line_shown && port_frame_hook_calls >= UPDATE_LINE_AFTER_FRAMES) {
        const char *newer = port_update_newer();

        line_shown = 1;
        if (newer[0] != 0 && !port_update_offer_made()) {
            port_state_notify("Zeptar %s is out: F1 > General", newer);
        }
    }
}
