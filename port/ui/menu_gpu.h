// The F1 menu's drawing (port/ui/menu.cpp): Dear ImGui's SDL3 platform backend with one of its renderer backends,
// the one for the GPU the window has. menu.cpp builds the frame; a MenuGpu starts the backends, draws the frame over
// the picture, and reads the picture back for --ui-shot. Host code, main thread.
//
//   menu_gpu_gl, menu_gpu_gles  port/ui/menu_gl.cpp: OpenGL 3.3 core or GLES 3.0, into a framebuffer
//   menu_gpu_vulkan             port/ui/menu_vk.cpp: Vulkan, into the native renderer's window picture
//                               (port/render/render_vk.h)
#ifndef PORT_UI_MENU_GPU_H
#define PORT_UI_MENU_GPU_H

struct SDL_Window;

namespace menu {

struct MenuGpu {
    const char *name;
    // both backends on the window, after ImGui::CreateContext; false: not started (nothing to shut down)
    bool (*init)(SDL_Window *window);
    void (*shutdown)();
    // before ImGui::NewFrame
    void (*new_frame)();
    // ImGui::GetDrawData() over the picture in framebuffer fbo (GL; 0: the window) or the window picture (Vulkan)
    void (*render)(unsigned int fbo);
    // the picture just drawn (w x h) as RGBA8 rows, top row first, into rgba (w * h * 4 bytes); false: not read
    bool (*read_rgba)(unsigned int fbo, int w, int h, unsigned char *rgba);
};

extern const MenuGpu menu_gpu_gl;
extern const MenuGpu menu_gpu_gles;
extern const MenuGpu menu_gpu_vulkan; // (only with ST_HAVE_VULKAN)

} // namespace menu

#endif
