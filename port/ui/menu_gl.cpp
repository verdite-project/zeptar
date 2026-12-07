// The F1 menu on OpenGL (menu_gpu.h): Dear ImGui's OpenGL 3 backend on the window's context, 3.3 core or GLES 3.0.
// Host code, main thread.
#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>

#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_opengl3_loader.h"
#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"

#include "menu_gpu.h"

extern "C" void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

namespace menu {
namespace {

typedef void(APIENTRYP BindFramebufferProc)(GLenum target, GLuint framebuffer);
BindFramebufferProc bind_framebuffer;

bool start(SDL_Window *window, const char *glsl_version) {
    // the GL functions from SDL (the context may be GLES 3.0): before ImGui_ImplOpenGL3_Init, which then does not
    // load its own
    if (imgl3wInit2((GL3WGetProcAddressProc)SDL_GL_GetProcAddress) != 0) {
        port_log("[menu] no GL functions\n");
        return false;
    }
    bind_framebuffer = (BindFramebufferProc)SDL_GL_GetProcAddress("glBindFramebuffer");
    if (bind_framebuffer == nullptr) {
        port_log("[menu] no glBindFramebuffer\n");
        return false;
    }
    if (!ImGui_ImplSDL3_InitForOpenGL(window, SDL_GL_GetCurrentContext())) {
        return false;
    }
    if (!ImGui_ImplOpenGL3_Init(glsl_version)) {
        ImGui_ImplSDL3_Shutdown();
        return false;
    }
    return true;
}

bool init_gl(SDL_Window *window) {
    return start(window, "#version 330 core");
}

bool init_gles(SDL_Window *window) {
    return start(window, "#version 300 es");
}

void shutdown() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
}

void new_frame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
}

void render(unsigned int fbo) {
    bind_framebuffer(0x8D40 /* GL_FRAMEBUFFER */, fbo);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

bool read_rgba(unsigned int fbo, int w, int h, unsigned char *rgba) {
    unsigned char *row = (unsigned char *)std::malloc((size_t)w * 4);
    if (row == nullptr) {
        return false;
    }
    bind_framebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    for (int y = 0; y < h / 2; y++) { // (GL's rows are bottom up)
        unsigned char *a = rgba + (size_t)y * w * 4, *b = rgba + (size_t)(h - 1 - y) * w * 4;
        std::memcpy(row, a, (size_t)w * 4);
        std::memcpy(a, b, (size_t)w * 4);
        std::memcpy(b, row, (size_t)w * 4);
    }
    std::free(row);
    return true;
}

} // namespace

const MenuGpu menu_gpu_gl = {"GL 3.3", init_gl, shutdown, new_frame, render, read_rgba};
const MenuGpu menu_gpu_gles = {"GLES 3.0", init_gles, shutdown, new_frame, render, read_rgba};

} // namespace menu
