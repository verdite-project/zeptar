/*
 * The window on Vulkan (display.h): a Vulkan 1.1 device and the window's swapchain (port/render/render_vk.h), the
 * native renderer's Vulkan backend and the F1 menu on it, and the oracle's picture through the same window picture.
 * Headless, a hidden window (for the menu's input side) and an offscreen window picture. Host code, main thread.
 */
#include <port/host.h>
#include <port/menu.h>

#include "../gpu/gpu.h"
#include "../render/render.h"
#include "../render/render_vk.h"
#include "display.h"
#include "osd.h"

static int headless;
static int vsync = 1;
static int device_open;

static SDL_Window *vk_open(const DisplayWindow *want) {
    SDL_Window *window;

    headless = want->headless;
    /* headless: no swapchain, so no Vulkan window (SDL's offscreen video driver may have no Vulkan) */
    window = SDL_CreateWindow(want->title, want->w, want->h, want->flags | (headless ? 0 : SDL_WINDOW_VULKAN));
    if (window == NULL) {
        return NULL;
    }
    if (render_vk_open(headless ? NULL : window, want->picture_w, want->picture_h) != 0) {
        SDL_DestroyWindow(window);
        return NULL;
    }
    device_open = 1;
    if (render_init(&render_backend_vk, 0) != 0) {
        render_vk_close();
        device_open = 0;
        SDL_DestroyWindow(window);
        return NULL;
    }
    (void)menu_init(window, MENU_GPU_VULKAN, headless);
    return window;
}

static void vk_vsync(int on) {
    vsync = on != 0; /* (the swapchain is made again at the next picture) */
}

/* the oracle's display area, 4:3, letterboxed (as present_gl_draw) */
static void show_oracle(void) {
    static unsigned char rgba[GPU_VRAM_W * GPU_VRAM_H * 4];
    int w = 0, h = 0;

    if (!gpu_display_rgba(rgba, &w, &h)) {
        return; /* (no display set: the picture stays black) */
    }
    port_osd_draw(rgba, w, h); /* a save state's message (port/platform/osd.c) */
    render_vk_show_rgba(rgba, w, h);
}

static void vk_show(SDL_Window *window, uint64_t now_ns) {
    int w = 0, h = 0;

    if (headless) {
        render_vk_window_size(&w, &h);
    } else if (!SDL_GetWindowSizeInPixels(window, &w, &h)) {
        return;
    }
    if (render_vk_frame_begin(w, h, vsync) == 0) {
        if (render_settings.mode == RENDER_NATIVE) {
            render_present(0, w, h, now_ns);
        } else {
            show_oracle();
        }
        menu_draw(0, w, h); /* the F1 menu over the picture (a --ui-shot reads the window picture here) */
    }
    render_vk_frame_end();
}

static void vk_close(void) {
    int errors;

    render_finish(); /* (the GPU done with the last picture: the menu's buffers and pipelines are in it) */
    menu_shutdown();
    render_shutdown();
    if (!device_open) {
        return;
    }
    render_vk_close();
    device_open = 0;
    errors = render_vk_validation_errors();
    if (errors > 0) {
        port_log("[vulkan] %d validation error(s) in this run\n", errors);
    }
}

const Display display_vulkan = { "vulkan", vk_open, vk_vsync, vk_show, vk_close };
