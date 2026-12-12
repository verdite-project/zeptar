// The F1 menu on Vulkan (menu_gpu.h): Dear ImGui's Vulkan backend on the native renderer's device, drawn into the
// window picture's render pass (port/render/render_vk.h) after the game's picture, in the same command buffer.
// The backend's functions are loaded through the renderer's vkGetInstanceProcAddr (IMGUI_IMPL_VULKAN_NO_PROTOTYPES).
// Host code, main thread.
#include <SDL3/SDL.h>

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_vulkan.h"
#include "imgui.h"

#include "../render/render_vk.h"
#include "menu_gpu.h"

extern "C" void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

namespace menu {
namespace {

RenderVkDevice device;

// The most textures alive at once, each a descriptor set: Dear ImGui's font atlas, and the player menu's pictures
// (port/ui/rml_imgui.h), which RmlUi keeps once drawn: every key cap width, button and plate, the fonts at each size,
// and the window's frame at each size it has had. Past it the backend draws a picture with another one's texels.
constexpr uint32_t max_textures = 1024;

PFN_vkVoidFunction load(const char *name, void *) {
    PFN_vkVoidFunction f = device.get_instance_proc(device.instance, name);
    return f;
}

void check(VkResult r) {
    if (r != VK_SUCCESS) {
        port_log("[menu] Vulkan: VkResult %d\n", (int)r);
    }
}

bool init(SDL_Window *window) {
    if (render_vk_device(&device) != 0) {
        port_log("[menu] no Vulkan device\n");
        return false;
    }
    if (!ImGui_ImplVulkan_LoadFunctions(device.api_version, load)) {
        port_log("[menu] Dear ImGui's Vulkan functions did not load\n");
        return false;
    }
    if (!ImGui_ImplSDL3_InitForVulkan(window)) {
        return false;
    }
    ImGui_ImplVulkan_InitInfo info = {};
    info.ApiVersion = device.api_version;
    info.Instance = device.instance;
    info.PhysicalDevice = device.physical;
    info.Device = device.device;
    info.QueueFamily = device.queue_family;
    info.Queue = device.queue;
    info.DescriptorPoolSize = max_textures; // (its own pool)
    // its vertex buffers rotate once a frame: more of them than command buffers on the GPU at once
    info.MinImageCount = 2;
    info.ImageCount = device.frames_in_flight + 2;
    info.PipelineCache = device.pipeline_cache;
    info.PipelineInfoMain.RenderPass = device.window_pass;
    info.PipelineInfoMain.Subpass = 0;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.CheckVkResultFn = check;
    if (!ImGui_ImplVulkan_Init(&info)) {
        ImGui_ImplSDL3_Shutdown();
        return false;
    }
    return true;
}

void shutdown() {
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
}

void new_frame() {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
}

void render(unsigned int) {
    VkCommandBuffer cmd = render_vk_window_commands();
    if (cmd != VK_NULL_HANDLE) {
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    }
}

bool read_rgba(unsigned int, int w, int h, unsigned char *rgba) {
    int rw = 0, rh = 0;
    if (render_vk_read_window(rgba, w * h * 4, &rw, &rh) != 0) {
        return false;
    }
    return rw == w && rh == h;
}

} // namespace

const MenuGpu menu_gpu_vulkan = {"Vulkan", init, shutdown, new_frame, render, read_rgba};

} // namespace menu
