/*
 * The window's GPU (port/platform/platform_sdl.c): the window and what draws into it, the native renderer and the F1
 * menu on top. One Display per graphics API; the settings' `gpu` picks one, and the platform falls back to GL when
 * it does not open. Host code, main thread.
 *
 *   display_gl      port/platform/display_gl.c: an OpenGL 3.3 core or GLES 3.0 context (present_gl.c shows the
 *                   oracle's picture); render_backend_gl
 *   display_vulkan  port/platform/display_vk.c: a Vulkan 1.1 device and swapchain (port/render/render_vk.h);
 *                   render_backend_vk. Only with ST_HAVE_VULKAN
 */
#ifndef PORT_DISPLAY_H
#define PORT_DISPLAY_H

#include <stdint.h>

#include <SDL3/SDL.h>

typedef struct {
    const char *title;
    int w, h;                       /* the window's size */
    SDL_WindowFlags flags;          /* resizable, fullscreen, hidden: the API's own flag is added */
    int headless;                   /* drawing into an offscreen picture of picture_w x picture_h, not the window */
    int picture_w, picture_h;
} DisplayWindow;

typedef struct {
    const char *name;               /* the `gpu` setting's value: gl, vulkan */
    /* the window with the GPU, the native renderer (render_init) and the F1 menu (menu_init) on it; NULL: this GPU
     * is not here (nothing is left open) */
    SDL_Window *(*open)(const DisplayWindow *want);
    /* vsync on (one picture per display refresh) or off */
    void (*vsync)(int on);
    /* one picture: the native renderer's (render_present) or the oracle's, the F1 menu over it, then shown (the
     * window) or kept (headless); now_ns: the picture's time */
    void (*show)(SDL_Window *window, uint64_t now_ns);
    /* the menu, the renderer and the GPU go; the window stays (the platform destroys it) */
    void (*close)(void);
} Display;

extern const Display display_gl;
#ifdef ST_HAVE_VULKAN
extern const Display display_vulkan;
#endif

#endif
