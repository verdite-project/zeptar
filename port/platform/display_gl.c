/*
 * The window on OpenGL (display.h): an OpenGL 3.3 core context, else GLES 3.0, with the oracle's picture
 * (present_gl.c), the native renderer's GL backend and the F1 menu on it. Headless, a hidden window's context drawing
 * into an offscreen framebuffer. Host code, main thread.
 */
#include <port/menu.h>

#include "../render/render.h"
#include "display.h"
#include "present_gl.h"

static SDL_GLContext context;
static int headless;

static void drop(SDL_Window *window) {
    if (context != NULL) {
        SDL_GL_DestroyContext(context);
        context = NULL;
    }
    SDL_DestroyWindow(window);
}

static SDL_Window *gl_open(const DisplayWindow *want) {
    static const struct {
        int es, major, minor;
    } tries[] = { { 0, 3, 3 }, { 1, 3, 0 } };
    size_t i;

    headless = want->headless;
    for (i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        SDL_Window *window;

        SDL_GL_ResetAttributes();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, tries[i].major);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, tries[i].minor);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
            tries[i].es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        window = SDL_CreateWindow(want->title, want->w, want->h, want->flags | SDL_WINDOW_OPENGL);
        if (window == NULL) {
            continue;
        }
        context = SDL_GL_CreateContext(window);
        if (context == NULL || !SDL_GL_MakeCurrent(window, context) || present_gl_init(tries[i].es) != 0) {
            drop(window);
            continue;
        }
        if (headless && present_gl_offscreen(want->picture_w, want->picture_h) != 0) {
            drop(window);
            return NULL;
        }
        /* the native renderer on the same context (port/render; it is drawn with --renderer native and beside the
         * oracle with --render-compare) */
        (void)render_init(&render_backend_gl, tries[i].es);
        /* the F1 menu (port/ui/menu.cpp) on the same context; headless only for --ui-open / --ui-shot */
        (void)menu_init(window, tries[i].es ? MENU_GPU_GLES : MENU_GPU_GL, headless);
        return window;
    }
    return NULL;
}

static void gl_vsync(int on) {
    (void)SDL_GL_SetSwapInterval(on ? 1 : 0); /* (a driver without the control keeps its own) */
}

static void gl_show(SDL_Window *window, uint64_t now_ns) {
    int w = 0, h = 0;
    unsigned int fbo = 0;

    if (headless) {
        fbo = present_gl_target(&w, &h);
    } else if (!SDL_GetWindowSizeInPixels(window, &w, &h)) {
        return;
    }
    if (render_settings.mode == RENDER_NATIVE) {
        render_present(fbo, w, h, now_ns);
    } else {
        present_gl_draw(w, h);
    }
    menu_draw(fbo, w, h); /* the F1 menu over the picture, at the window's resolution */
    if (!headless) {
        SDL_GL_SwapWindow(window);
    }
}

static void gl_close(void) {
    menu_shutdown();
    render_shutdown();
    if (context != NULL) {
        SDL_GL_DestroyContext(context);
        context = NULL;
    }
}

const Display display_gl = { "gl", gl_open, gl_vsync, gl_show, gl_close };
