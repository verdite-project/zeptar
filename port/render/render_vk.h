/*
 * The native renderer's Vulkan 1.1 backend (port/render/vk/, docs/VULKAN.md): render_backend_vk, the same
 * RenderBackend as the GL one (render_backend.h), and the window it draws into. The platform layer opens it in
 * place of a GL context when the settings say gpu = vulkan (port/platform/display_vk.c); the F1 menu draws into
 * its window pass (port/ui/menu_vk.cpp). Host code, on the main thread.
 *
 * Environment: ST_VK_VALIDATION=1 turns the validation layers on (their errors are printed as "[vulkan] error:
 * ..." and counted); ST_VK_DEVICE=<part of a name> picks a GPU by name (llvmpipe, say).
 */
#ifndef PORT_RENDER_VK_H
#define PORT_RENDER_VK_H

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#include "render_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SDL_Window;

extern const RenderBackend render_backend_vk;

/* Opens the device for `window` (made with SDL_WINDOW_VULKAN: its swapchain; w, h unused), or with window NULL for
 * an offscreen window picture of w x h (headless, the tests). Then start render_backend_vk on it (render_init, or
 * its init directly). 0: open */
int render_vk_open(struct SDL_Window *window, int w, int h);
/* after render_backend_vk.shutdown and the menu's own shutdown */
void render_vk_close(void);
/* the validation layers' errors so far (0 without the layers) */
int render_vk_validation_errors(void);

/* One picture into the window. frame_begin takes the next window image (the swapchain is made again when the
 * window's size in pixels, w x h, or vsync changed); 0: drawing, -1: no picture this time (minimised, the
 * swapchain out of date): call frame_end all the same. Between them: render_present (the native picture,
 * render_backend_vk.present), render_vk_show_rgba (the oracle's), the F1 menu. frame_end shows the picture */
int render_vk_frame_begin(int w, int h, int vsync);
void render_vk_frame_end(void);
/* the window picture's size in pixels (the swapchain's, or the offscreen picture's) */
void render_vk_window_size(int *w, int *h);
/* the M1 oracle's display area (RGBA8 rows, top row first) drawn 4:3 into the window picture, letterboxed */
void render_vk_show_rgba(const unsigned char *rgba, int w, int h);
/* this frame's window picture as drawn so far, as RGBA8 rows, top row first, into out (at most max_bytes); between
 * frame_begin and frame_end (the F1 menu's --ui-shot, after it has drawn). Waits for the GPU. -1: not readable (a
 * swapchain whose images cannot be copied from), or out too small. 0: read */
int render_vk_read_window(unsigned char *out, int max_bytes, int *w, int *h);

/* ---- the F1 menu's (port/ui/menu_vk.cpp: Dear ImGui's Vulkan backend) ---- */

typedef struct {
    uint32_t api_version;            /* VK_API_VERSION_1_1 */
    PFN_vkGetInstanceProcAddr get_instance_proc;
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkRenderPass window_pass;        /* the window picture's render pass (one colour attachment, one sample) */
    VkPipelineCache pipeline_cache;
    uint32_t frames_in_flight;       /* command buffers that may be on the GPU at once */
} RenderVkDevice;

/* the open device's handles; 0: open */
int render_vk_device(RenderVkDevice *out);
/* the command buffer recording, with the window picture's render pass open (opened if it was not), for drawing
 * over the picture; VK_NULL_HANDLE between frames or when frame_begin gave no picture */
VkCommandBuffer render_vk_window_commands(void);

#ifdef __cplusplus
}
#endif

#endif
