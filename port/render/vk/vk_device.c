/*
 * The Vulkan backend's device (vk_internal.h): the instance (Vulkan 1.1, the validation layers when asked for), the
 * GPU and its graphics queue, the functions, images and their layouts, render passes, and the command buffers.
 * Host code, main thread.
 *
 * Commands are recorded into one command buffer at a time, from a ring of VKD_SLOTS: a slot's buffer is begun when
 * something is first recorded and submitted when a picture is shown, read back or finished. A slot is reused only
 * after its fence says the GPU is done with it, so its scratch memory (vertices, uploads, read-backs) and its
 * descriptor sets stay valid until then.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include "vk_internal.h"

#define VKD_DEFINE(name) PFN_##name name;
VKD_GLOBAL_FUNCTIONS(VKD_DEFINE)
VKD_INSTANCE_FUNCTIONS(VKD_DEFINE)
VKD_DEVICE_FUNCTIONS(VKD_DEFINE)
VKD_SWAPCHAIN_FUNCTIONS(VKD_DEFINE)
#undef VKD_DEFINE

VkdDevice vkd;

#define VKD_SLOTS 2
#define SCRATCH_CHUNKS 8
#define SCRATCH_MIN_BYTES ((size_t)4 << 20)
#define DESCRIPTOR_POOLS 16
#define SETS_PER_POOL 256
#define RENDER_PASSES 16

typedef struct {
    VkBuffer buffer;
    VkDeviceMemory memory;
    unsigned char *data;
    size_t size, used;
} ScratchChunk;

typedef struct {
    VkCommandBuffer cmd;
    VkFence fence;
    VkSemaphore acquire;      /* the window image's acquire semaphore of the frame recorded here */
    ScratchChunk scratch[SCRATCH_CHUNKS];
    int nscratch;
    VkDescriptorPool pools[DESCRIPTOR_POOLS];
    int npools, pool;         /* pools made, the one allocated from */
} Slot;

static struct {
    VkDebugUtilsMessengerEXT messenger;
    PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger;
    int errors;
    int loaded_library;       /* SDL_Vulkan_LoadLibrary was ours (offscreen) */
    VkCommandPool pool;
    Slot slots[VKD_SLOTS];
    int next;                 /* the slot begun next */
    int recording;            /* slots[next] is recording */
    int acquire_pending;      /* the recording slot's acquire semaphore is to be waited on */
    int lost;                 /* a submission failed: nothing more is recorded */
    struct {
        VkFormat color, depth;
        int samples;
        VkRenderPass pass;
    } passes[RENDER_PASSES];
    int npasses;
    struct {
        VkRenderPass pass;
        VkFramebuffer framebuffer;
        int w, h;
    } open;
} d;

int vkd_check(VkResult r, const char *what) {
    if (r == VK_SUCCESS) {
        return 0;
    }
    fprintf(stderr, "[vulkan] %s: VkResult %d\n", what, (int)r);
    return -1;
}

int vkd_validation_errors(void) {
    return d.errors;
}

/* ---- the instance ------------------------------------------------------------------------------------------- */

/* ST_VK_VALIDATION=1: the validation layers */
static int validation_wanted(void) {
    const char *v = getenv("ST_VK_VALIDATION");

    return v != NULL && strcmp(v, "0") != 0;
}

/* (on the driver's thread, possibly: the count is only read on the main thread after the GPU is idle) */
static VKAPI_ATTR VkBool32 VKAPI_CALL on_validation(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT types, const VkDebugUtilsMessengerCallbackDataEXT *data, void *user) {
    int error = severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;

    (void)types;
    (void)user;
    if (severity < VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        return VK_FALSE;
    }
    if (error) {
        d.errors++;
    }
    fprintf(stderr, "[vulkan] %s: %s\n", error ? "error" : "warning",
        data != NULL && data->pMessage != NULL ? data->pMessage : "");
    return VK_FALSE;
}

static int has_layer(const char *name) {
    VkLayerProperties layers[64];
    uint32_t n = 64, i;

    if (vkEnumerateInstanceLayerProperties(&n, layers) < 0) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (strcmp(layers[i].layerName, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int has_instance_extension(const char *name) {
    VkExtensionProperties ext[128];
    uint32_t n = 128, i;

    if (vkEnumerateInstanceExtensionProperties(NULL, &n, ext) < 0) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (strcmp(ext[i].extensionName, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int load_global(struct SDL_Window *window) {
    if (window == NULL) {
        if (!SDL_Vulkan_LoadLibrary(NULL)) {
            fprintf(stderr, "[vulkan] no Vulkan loader: %s\n", SDL_GetError());
            return -1;
        }
        d.loaded_library = 1;
    }
    vkd.get_instance_proc = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
    if (vkd.get_instance_proc == NULL) {
        fprintf(stderr, "[vulkan] no vkGetInstanceProcAddr: %s\n", SDL_GetError());
        return -1;
    }
#define LOAD(name) name = (PFN_##name)vkd.get_instance_proc(VK_NULL_HANDLE, #name);
    VKD_GLOBAL_FUNCTIONS(LOAD)
#undef LOAD
    if (vkCreateInstance == NULL || vkEnumerateInstanceExtensionProperties == NULL ||
            vkEnumerateInstanceLayerProperties == NULL) {
        fprintf(stderr, "[vulkan] the loader lacks its global functions\n");
        return -1;
    }
    return 0;
}

static int create_instance(struct SDL_Window *window) {
    const char *extensions[32];
    const char *layers[1];
    uint32_t next = 0, nlayers = 0, version = VK_API_VERSION_1_0;
    VkApplicationInfo app;
    VkInstanceCreateInfo info;
    VkDebugUtilsMessengerCreateInfoEXT messenger;
    int validation = validation_wanted();

    if (vkEnumerateInstanceVersion == NULL || vkEnumerateInstanceVersion(&version) != VK_SUCCESS ||
            version < VK_API_VERSION_1_1) {
        fprintf(stderr, "[vulkan] the loader is older than Vulkan 1.1\n");
        return -1;
    }
    if (window != NULL) {
        Uint32 n = 0, i;
        const char *const *names = SDL_Vulkan_GetInstanceExtensions(&n);

        if (names == NULL || n > 28) {
            fprintf(stderr, "[vulkan] no surface extensions: %s\n", SDL_GetError());
            return -1;
        }
        for (i = 0; i < n; i++) {
            extensions[next++] = names[i];
        }
    } else if (has_instance_extension(VK_KHR_SURFACE_EXTENSION_NAME)) {
        /* offscreen: unused, but Dear ImGui's Vulkan backend (the F1 menu, a headless --ui-shot) looks up the
         * surface's and the swapchain's functions with its own */
        extensions[next++] = VK_KHR_SURFACE_EXTENSION_NAME;
    }
    memset(&info, 0, sizeof info);
    if (has_instance_extension(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions[next++] = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME; /* (MoltenVK) */
        info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    memset(&messenger, 0, sizeof messenger);
    if (validation) {
        if (has_layer("VK_LAYER_KHRONOS_validation") && has_instance_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
            layers[nlayers++] = "VK_LAYER_KHRONOS_validation";
            extensions[next++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
            messenger.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
            messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            messenger.pfnUserCallback = on_validation;
            info.pNext = &messenger; /* (instance creation and destruction reported too) */
        } else {
            fprintf(stderr, "[vulkan] ST_VK_VALIDATION: the validation layers are not installed\n");
        }
    }
    memset(&app, 0, sizeof app);
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Shadow Tower";
    app.apiVersion = VK_API_VERSION_1_1;
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = next;
    info.ppEnabledExtensionNames = extensions;
    info.enabledLayerCount = nlayers;
    info.ppEnabledLayerNames = layers;
    if (vkd_check(vkCreateInstance(&info, NULL, &vkd.instance), "vkCreateInstance") != 0) {
        return -1;
    }
#define LOAD(name) name = (PFN_##name)vkd.get_instance_proc(vkd.instance, #name);
    VKD_INSTANCE_FUNCTIONS(LOAD)
#undef LOAD
    if (vkEnumeratePhysicalDevices == NULL || vkCreateDevice == NULL || vkGetDeviceProcAddr == NULL) {
        fprintf(stderr, "[vulkan] the instance lacks its functions\n");
        return -1;
    }
    if (nlayers > 0) {
        PFN_vkCreateDebugUtilsMessengerEXT create =
            (PFN_vkCreateDebugUtilsMessengerEXT)vkd.get_instance_proc(vkd.instance, "vkCreateDebugUtilsMessengerEXT");

        d.destroy_messenger = (PFN_vkDestroyDebugUtilsMessengerEXT)vkd.get_instance_proc(vkd.instance,
            "vkDestroyDebugUtilsMessengerEXT");
        if (create == NULL || vkd_check(create(vkd.instance, &messenger, NULL, &d.messenger), "debug messenger") != 0) {
            d.messenger = VK_NULL_HANDLE;
        } else {
            fprintf(stderr, "[vulkan] validation layers on\n");
        }
    }
    if (window != NULL && !SDL_Vulkan_CreateSurface(window, vkd.instance, NULL, &vkd.surface)) {
        fprintf(stderr, "[vulkan] no window surface: %s\n", SDL_GetError());
        return -1;
    }
    return 0;
}

/* ---- the GPU -------------------------------------------------------------------------------------------------- */

static int has_device_extension(VkPhysicalDevice pd, const char *name) {
    VkExtensionProperties *ext;
    uint32_t n = 0, i;
    int found = 0;

    if (vkEnumerateDeviceExtensionProperties(pd, NULL, &n, NULL) != VK_SUCCESS || n == 0) {
        return 0;
    }
    ext = malloc(sizeof *ext * n);
    if (ext == NULL) {
        return 0;
    }
    if (vkEnumerateDeviceExtensionProperties(pd, NULL, &n, ext) >= 0) {
        for (i = 0; i < n && !found; i++) {
            found = strcmp(ext[i].extensionName, name) == 0;
        }
    }
    free(ext);
    return found;
}

/* the graphics queue family (that presents to the surface, when there is one); -1: none */
static int graphics_family(VkPhysicalDevice pd) {
    VkQueueFamilyProperties families[32];
    uint32_t n = 32, i;

    vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, families);
    for (i = 0; i < n; i++) {
        VkBool32 presents = VK_TRUE;

        if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
            continue;
        }
        if (vkd.surface != VK_NULL_HANDLE &&
                vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, vkd.surface, &presents) != VK_SUCCESS) {
            presents = VK_FALSE;
        }
        if (presents) {
            return (int)i;
        }
    }
    return -1;
}

static int type_rank(VkPhysicalDeviceType t) {
    switch (t) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 1;
    default: return 0;
    }
}

/* the best Vulkan 1.1 GPU with a graphics queue (ST_VK_DEVICE: the first whose name holds it). With a window a CPU
 * driver (lavapipe) counts only when named: Vulkan is the default, and OpenGL may well be on a GPU there */
static int choose_gpu(void) {
    VkPhysicalDevice gpus[16];
    uint32_t n = 16, i;
    const char *wanted = getenv("ST_VK_DEVICE");
    int best = -1, best_rank = -1, named = wanted != NULL && wanted[0] != 0;

    if (vkEnumeratePhysicalDevices(vkd.instance, &n, gpus) < 0 || n == 0) {
        fprintf(stderr, "[vulkan] no GPU\n");
        return -1;
    }
    for (i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        int rank;

        vkGetPhysicalDeviceProperties(gpus[i], &p);
        if (p.apiVersion < VK_API_VERSION_1_1 || graphics_family(gpus[i]) < 0 ||
                (vkd.surface != VK_NULL_HANDLE && !has_device_extension(gpus[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME))) {
            continue;
        }
        if (named && strstr(p.deviceName, wanted) == NULL) {
            continue;
        }
        if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU && vkd.surface != VK_NULL_HANDLE && !named) {
            fprintf(stderr, "[vulkan] %s runs on the CPU: not used (ST_VK_DEVICE names it to use it)\n", p.deviceName);
            continue;
        }
        rank = type_rank(p.deviceType);
        if (rank > best_rank) {
            best = (int)i;
            best_rank = rank;
        }
    }
    if (best < 0) {
        fprintf(stderr, "[vulkan] no Vulkan 1.1 GPU%s%s\n", named ? " named like " : "", named ? wanted : "");
        return -1;
    }
    vkd.physical = gpus[best];
    vkd.queue_family = (uint32_t)graphics_family(vkd.physical);
    vkGetPhysicalDeviceProperties(vkd.physical, &vkd.props);
    vkGetPhysicalDeviceMemoryProperties(vkd.physical, &vkd.memory);
    return 0;
}

static int format_has(VkFormat f, VkFormatFeatureFlags features) {
    VkFormatProperties p;

    vkGetPhysicalDeviceFormatProperties(vkd.physical, f, &p);
    return (p.optimalTilingFeatures & features) == features;
}

/* the sample counts an image of the format and usage may have */
static VkSampleCountFlags format_samples(VkFormat f, VkImageUsageFlags usage) {
    VkImageFormatProperties p;

    if (vkGetPhysicalDeviceImageFormatProperties(vkd.physical, f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0,
            &p) != VK_SUCCESS) {
        return VK_SAMPLE_COUNT_1_BIT;
    }
    return p.sampleCounts;
}

static void choose_formats(void) {
    const VkPhysicalDeviceLimits *l = &vkd.props.limits;
    VkSampleCountFlags counts;
    int s;

    vkd.depth_format = format_has(VK_FORMAT_X8_D24_UNORM_PACK32,
                           VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)
                           ? VK_FORMAT_X8_D24_UNORM_PACK32
                           : VK_FORMAT_D32_SFLOAT;
    /* the MSAA targets (colour 8 and 10 bits; depth sampled by the occlusion) */
    counts = l->framebufferColorSampleCounts & l->framebufferDepthSampleCounts & l->sampledImageDepthSampleCounts &
             format_samples(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) &
             format_samples(VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) &
             format_samples(vkd.depth_format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    vkd.max_samples = 1;
    for (s = 8; s >= 2; s /= 2) {
        if (counts & (VkSampleCountFlags)s) {
            vkd.max_samples = s;
            break;
        }
    }
}

/* swapchain: with VK_KHR_swapchain (a window's; offscreen too where the GPU has it, for Dear ImGui's backend) */
static int create_device(int swapchain) {
    float priority = 1.0f;
    const char *extensions[1] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceQueueCreateInfo queue;
    VkDeviceCreateInfo info;
    VkPhysicalDeviceFeatures features;
    VkPipelineCacheCreateInfo cache;

    memset(&queue, 0, sizeof queue);
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = vkd.queue_family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    memset(&features, 0, sizeof features); /* (the shaders filter the indexed textures themselves) */
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = swapchain ? 1 : 0;
    info.ppEnabledExtensionNames = extensions;
    info.pEnabledFeatures = &features;
    if (vkd_check(vkCreateDevice(vkd.physical, &info, NULL, &vkd.device), "vkCreateDevice") != 0) {
        return -1;
    }
#define LOAD(name)                                                                                 \
    name = (PFN_##name)vkGetDeviceProcAddr(vkd.device, #name);                                     \
    if (name == NULL) {                                                                            \
        fprintf(stderr, "[vulkan] no " #name "\n");                                                \
        return -1;                                                                                 \
    }
    VKD_DEVICE_FUNCTIONS(LOAD)
    if (swapchain) {
        VKD_SWAPCHAIN_FUNCTIONS(LOAD)
    }
#undef LOAD
    vkGetDeviceQueue(vkd.device, vkd.queue_family, 0, &vkd.queue);
    memset(&cache, 0, sizeof cache);
    cache.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    return vkd_check(vkCreatePipelineCache(vkd.device, &cache, NULL, &vkd.pipeline_cache), "pipeline cache");
}

static int create_slots(void) {
    VkCommandPoolCreateInfo pool;
    VkCommandBufferAllocateInfo alloc;
    VkFenceCreateInfo fence;
    VkSemaphoreCreateInfo sem;
    VkCommandBuffer cmds[VKD_SLOTS];
    int i;

    memset(&pool, 0, sizeof pool);
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = vkd.queue_family;
    if (vkd_check(vkCreateCommandPool(vkd.device, &pool, NULL, &d.pool), "command pool") != 0) {
        return -1;
    }
    memset(&alloc, 0, sizeof alloc);
    alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.commandPool = d.pool;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = VKD_SLOTS;
    if (vkd_check(vkAllocateCommandBuffers(vkd.device, &alloc, cmds), "command buffers") != 0) {
        return -1;
    }
    memset(&fence, 0, sizeof fence);
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    memset(&sem, 0, sizeof sem);
    sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (i = 0; i < VKD_SLOTS; i++) {
        d.slots[i].cmd = cmds[i];
        if (vkd_check(vkCreateFence(vkd.device, &fence, NULL, &d.slots[i].fence), "fence") != 0 ||
                vkd_check(vkCreateSemaphore(vkd.device, &sem, NULL, &d.slots[i].acquire), "semaphore") != 0) {
            return -1;
        }
    }
    return 0;
}

int vkd_open(struct SDL_Window *window) {
    memset(&vkd, 0, sizeof vkd);
    memset(&d, 0, sizeof d);
    if (load_global(window) != 0 || create_instance(window) != 0 || choose_gpu() != 0 ||
            create_device(window != NULL || has_device_extension(vkd.physical, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) != 0 ||
            create_slots() != 0) {
        vkd_close();
        return -1;
    }
    choose_formats();
    fprintf(stderr, "[vulkan] %s (Vulkan %u.%u.%u, driver %08x): depth %s, MSAA up to %dx\n", vkd.props.deviceName,
        VK_API_VERSION_MAJOR(vkd.props.apiVersion), VK_API_VERSION_MINOR(vkd.props.apiVersion),
        VK_API_VERSION_PATCH(vkd.props.apiVersion), vkd.props.driverVersion,
        vkd.depth_format == VK_FORMAT_X8_D24_UNORM_PACK32 ? "24-bit" : "32-bit float", vkd.max_samples);
    return 0;
}

static void slot_release(Slot *s) {
    int i;

    for (i = 0; i < s->nscratch; i++) {
        vkDestroyBuffer(vkd.device, s->scratch[i].buffer, NULL);
        vkFreeMemory(vkd.device, s->scratch[i].memory, NULL);
    }
    s->nscratch = 0;
    for (i = 0; i < s->npools; i++) {
        vkDestroyDescriptorPool(vkd.device, s->pools[i], NULL);
    }
    s->npools = 0;
    if (s->fence != VK_NULL_HANDLE) {
        vkDestroyFence(vkd.device, s->fence, NULL);
    }
    if (s->acquire != VK_NULL_HANDLE) {
        vkDestroySemaphore(vkd.device, s->acquire, NULL);
    }
}

void vkd_close(void) {
    int i;

    if (vkd.device != VK_NULL_HANDLE) {
        if (d.recording) {
            vkd_finish();
        }
        vkDeviceWaitIdle(vkd.device);
        for (i = 0; i < VKD_SLOTS; i++) {
            slot_release(&d.slots[i]);
        }
        if (d.pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(vkd.device, d.pool, NULL);
        }
        for (i = 0; i < d.npasses; i++) {
            vkDestroyRenderPass(vkd.device, d.passes[i].pass, NULL);
        }
        if (vkd.pipeline_cache != VK_NULL_HANDLE) {
            vkDestroyPipelineCache(vkd.device, vkd.pipeline_cache, NULL);
        }
        vkDestroyDevice(vkd.device, NULL);
    }
    if (vkd.surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(vkd.instance, vkd.surface, NULL);
    }
    if (d.messenger != VK_NULL_HANDLE && d.destroy_messenger != NULL) {
        d.destroy_messenger(vkd.instance, d.messenger, NULL);
    }
    if (vkd.instance != VK_NULL_HANDLE) {
        vkDestroyInstance(vkd.instance, NULL);
    }
    if (d.loaded_library) {
        SDL_Vulkan_UnloadLibrary();
    }
    i = d.errors;
    memset(&vkd, 0, sizeof vkd);
    memset(&d, 0, sizeof d);
    d.errors = i; /* (still reported after the close) */
}

/* ---- memory and images ---------------------------------------------------------------------------------------- */

/* a memory type of `bits` with `want` (and `prefer` too, when there is one); -1: none */
static int memory_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags prefer) {
    uint32_t i;
    int found = -1;

    for (i = 0; i < vkd.memory.memoryTypeCount; i++) {
        VkMemoryPropertyFlags f = vkd.memory.memoryTypes[i].propertyFlags;

        if (!(bits & (1u << i)) || (f & want) != want) {
            continue;
        }
        if ((f & prefer) == prefer) {
            return (int)i;
        }
        if (found < 0) {
            found = (int)i;
        }
    }
    return found;
}

static int allocate(const VkMemoryRequirements *req, VkMemoryPropertyFlags want, VkMemoryPropertyFlags prefer,
    VkDeviceMemory *out) {
    VkMemoryAllocateInfo info;
    int type = memory_type(req->memoryTypeBits, want, prefer);

    if (type < 0) {
        fprintf(stderr, "[vulkan] no memory type for %llu bytes\n", (unsigned long long)req->size);
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    info.allocationSize = req->size;
    info.memoryTypeIndex = (uint32_t)type;
    return vkd_check(vkAllocateMemory(vkd.device, &info, NULL, out), "vkAllocateMemory");
}

static VkImageAspectFlags aspect_of(VkFormat f) {
    return f == VK_FORMAT_X8_D24_UNORM_PACK32 || f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D16_UNORM
               ? VK_IMAGE_ASPECT_DEPTH_BIT
               : VK_IMAGE_ASPECT_COLOR_BIT;
}

static int create_view(VkdImage *im) {
    VkImageViewCreateInfo info;

    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = im->image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = im->format;
    info.subresourceRange.aspectMask = im->aspect;
    info.subresourceRange.levelCount = 1;
    info.subresourceRange.layerCount = 1;
    return vkd_check(vkCreateImageView(vkd.device, &info, NULL, &im->view), "vkCreateImageView");
}

int vkd_image_create(VkdImage *im, VkFormat format, int w, int h, int samples, VkImageUsageFlags usage) {
    VkImageCreateInfo info;
    VkMemoryRequirements req;

    memset(im, 0, sizeof *im);
    if (w <= 0 || h <= 0 || (uint32_t)w > vkd.props.limits.maxImageDimension2D ||
            (uint32_t)h > vkd.props.limits.maxImageDimension2D) {
        fprintf(stderr, "[vulkan] an image of %dx%d is beyond the GPU's limit\n", w, h);
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent.width = (uint32_t)w;
    info.extent.height = (uint32_t)h;
    info.extent.depth = 1;
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = (VkSampleCountFlagBits)(samples > 1 ? samples : 1);
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    im->format = format;
    im->aspect = aspect_of(format);
    im->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    im->w = w;
    im->h = h;
    im->samples = samples > 1 ? samples : 1;
    if (vkd_check(vkCreateImage(vkd.device, &info, NULL, &im->image), "vkCreateImage") != 0) {
        im->image = VK_NULL_HANDLE;
        return -1;
    }
    vkGetImageMemoryRequirements(vkd.device, im->image, &req);
    if (allocate(&req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &im->memory) != 0 ||
            vkd_check(vkBindImageMemory(vkd.device, im->image, im->memory, 0), "vkBindImageMemory") != 0 ||
            create_view(im) != 0) {
        vkd_image_destroy(im);
        return -1;
    }
    return 0;
}

int vkd_image_wrap(VkdImage *im, VkImage image, VkFormat format, int w, int h) {
    memset(im, 0, sizeof *im);
    im->image = image;
    im->format = format;
    im->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    im->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    im->w = w;
    im->h = h;
    im->samples = 1;
    if (create_view(im) != 0) {
        memset(im, 0, sizeof *im);
        return -1;
    }
    return 0;
}

void vkd_image_destroy(VkdImage *im) {
    if (im->view != VK_NULL_HANDLE) {
        vkDestroyImageView(vkd.device, im->view, NULL);
    }
    if (im->memory != VK_NULL_HANDLE) { /* (a swapchain's image is its swapchain's) */
        if (im->image != VK_NULL_HANDLE) {
            vkDestroyImage(vkd.device, im->image, NULL);
        }
        vkFreeMemory(vkd.device, im->memory, NULL);
    }
    memset(im, 0, sizeof *im);
}

VkImageLayout vkd_attachment_layout(const VkdImage *im) {
    return im->aspect == VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                                   : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
}

void vkd_image_layout(VkdImage *im, VkImageLayout layout) {
    VkCommandBuffer cmd;
    VkImageMemoryBarrier b;

    if (im->image == VK_NULL_HANDLE || im->layout == layout) {
        return;
    }
    cmd = vkd_cmd();
    if (cmd == VK_NULL_HANDLE) {
        return;
    }
    vkd_pass_end(); /* (no barrier inside a pass) */
    memset(&b, 0, sizeof b);
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    /* the load is small: every earlier access before every later one, whatever the stage */
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = im->layout;
    b.newLayout = layout;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im->image;
    b.subresourceRange.aspectMask = im->aspect;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0,
        NULL, 1, &b);
    im->layout = layout;
}

/* ---- render passes -------------------------------------------------------------------------------------------- */

static VkRenderPass make_render_pass(VkFormat color_format, VkFormat depth_format, int samples) {
    VkAttachmentDescription att[2];
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub;
    VkSubpassDependency dep[2];
    VkRenderPassCreateInfo info;
    VkRenderPass pass = VK_NULL_HANDLE;
    int i, n = depth_format != VK_FORMAT_UNDEFINED ? 2 : 1;

    memset(att, 0, sizeof att);
    for (i = 0; i < n; i++) {
        att[i].format = i == 0 ? color_format : depth_format;
        att[i].samples = (VkSampleCountFlagBits)samples;
        att[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        att[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att[i].initialLayout = i == 0 ? color.layout : depth.layout;
        att[i].finalLayout = att[i].initialLayout;
    }
    memset(&sub, 0, sizeof sub);
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &color;
    sub.pDepthStencilAttachment = n == 2 ? &depth : NULL;
    /* a pass follows and precedes other passes and copies on the same images: everything before it is done before
     * it, and it is done before everything after it */
    memset(dep, 0, sizeof dep);
    dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dep[0].dstSubpass = 0;
    dep[0].srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dep[0].dstStageMask = VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
    dep[0].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    dep[0].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    dep[1].srcSubpass = 0;
    dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[1].srcStageMask = VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
    dep[1].dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dep[1].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    dep[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = (uint32_t)n;
    info.pAttachments = att;
    info.subpassCount = 1;
    info.pSubpasses = &sub;
    info.dependencyCount = 2;
    info.pDependencies = dep;
    if (vkd_check(vkCreateRenderPass(vkd.device, &info, NULL, &pass), "vkCreateRenderPass") != 0) {
        return VK_NULL_HANDLE;
    }
    return pass;
}

VkRenderPass vkd_render_pass(VkFormat color_format, VkFormat depth_format, int samples) {
    int i;

    samples = samples > 1 ? samples : 1;
    for (i = 0; i < d.npasses; i++) {
        if (d.passes[i].color == color_format && d.passes[i].depth == depth_format && d.passes[i].samples == samples) {
            return d.passes[i].pass;
        }
    }
    if (d.npasses == RENDER_PASSES) {
        fprintf(stderr, "[vulkan] too many render pass shapes\n");
        return VK_NULL_HANDLE;
    }
    d.passes[d.npasses].pass = make_render_pass(color_format, depth_format, samples);
    if (d.passes[d.npasses].pass == VK_NULL_HANDLE) {
        return VK_NULL_HANDLE;
    }
    d.passes[d.npasses].color = color_format;
    d.passes[d.npasses].depth = depth_format;
    d.passes[d.npasses].samples = samples;
    return d.passes[d.npasses++].pass;
}

VkFramebuffer vkd_framebuffer(VkRenderPass pass, const VkdImage *color, const VkdImage *depth) {
    VkImageView views[2];
    VkFramebufferCreateInfo info;
    VkFramebuffer fb = VK_NULL_HANDLE;

    if (pass == VK_NULL_HANDLE) {
        return VK_NULL_HANDLE;
    }
    views[0] = color->view;
    views[1] = depth != NULL ? depth->view : VK_NULL_HANDLE;
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    info.renderPass = pass;
    info.attachmentCount = depth != NULL ? 2 : 1;
    info.pAttachments = views;
    info.width = (uint32_t)color->w;
    info.height = (uint32_t)color->h;
    info.layers = 1;
    if (vkd_check(vkCreateFramebuffer(vkd.device, &info, NULL, &fb), "vkCreateFramebuffer") != 0) {
        return VK_NULL_HANDLE;
    }
    return fb;
}

int vkd_pass_begin(VkRenderPass pass, VkFramebuffer framebuffer, VkdImage *color, VkdImage *depth, int w, int h) {
    VkCommandBuffer cmd;
    VkRenderPassBeginInfo info;

    if (pass == VK_NULL_HANDLE || framebuffer == VK_NULL_HANDLE) {
        return -1;
    }
    if (d.open.framebuffer == framebuffer && d.open.w == w && d.open.h == h) {
        return 0;
    }
    vkd_pass_end();
    vkd_image_layout(color, vkd_attachment_layout(color));
    if (depth != NULL) {
        vkd_image_layout(depth, vkd_attachment_layout(depth));
    }
    cmd = vkd_cmd();
    if (cmd == VK_NULL_HANDLE) {
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    info.renderPass = pass;
    info.framebuffer = framebuffer;
    info.renderArea.extent.width = (uint32_t)w;
    info.renderArea.extent.height = (uint32_t)h;
    vkCmdBeginRenderPass(cmd, &info, VK_SUBPASS_CONTENTS_INLINE);
    d.open.pass = pass;
    d.open.framebuffer = framebuffer;
    d.open.w = w;
    d.open.h = h;
    return 0;
}

void vkd_pass_end(void) {
    if (d.open.framebuffer != VK_NULL_HANDLE) {
        vkCmdEndRenderPass(d.slots[d.next].cmd);
        memset(&d.open, 0, sizeof d.open);
    }
}

VkRenderPass vkd_pass_open(void) {
    return d.open.pass;
}

/* ---- command buffers ------------------------------------------------------------------------------------------ */

static int scratch_chunk(Slot *s, size_t size) {
    ScratchChunk *c;
    VkBufferCreateInfo info;
    VkMemoryRequirements req;

    if (s->nscratch == SCRATCH_CHUNKS) {
        return -1;
    }
    c = &s->scratch[s->nscratch];
    memset(c, 0, sizeof *c);
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkd_check(vkCreateBuffer(vkd.device, &info, NULL, &c->buffer), "scratch buffer") != 0) {
        return -1;
    }
    vkGetBufferMemoryRequirements(vkd.device, c->buffer, &req);
    if (allocate(&req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            VK_MEMORY_PROPERTY_HOST_CACHED_BIT, &c->memory) != 0) {
        vkDestroyBuffer(vkd.device, c->buffer, NULL);
        return -1;
    }
    if (vkd_check(vkBindBufferMemory(vkd.device, c->buffer, c->memory, 0), "scratch memory") != 0 ||
            vkd_check(vkMapMemory(vkd.device, c->memory, 0, VK_WHOLE_SIZE, 0, (void **)&c->data), "vkMapMemory") != 0) {
        vkDestroyBuffer(vkd.device, c->buffer, NULL);
        vkFreeMemory(vkd.device, c->memory, NULL);
        return -1;
    }
    c->size = size;
    s->nscratch++;
    return 0;
}

/* a slot begun again: its scratch kept in one chunk as big as all it took last time, its descriptor pools reset */
static void slot_reset(Slot *s) {
    size_t total = 0;
    int i;

    if (s->nscratch > 1) {
        for (i = 0; i < s->nscratch; i++) {
            total += s->scratch[i].size;
            vkDestroyBuffer(vkd.device, s->scratch[i].buffer, NULL);
            vkFreeMemory(vkd.device, s->scratch[i].memory, NULL);
        }
        s->nscratch = 0;
        (void)scratch_chunk(s, total);
    }
    for (i = 0; i < s->nscratch; i++) {
        s->scratch[i].used = 0;
    }
    for (i = 0; i < s->npools; i++) {
        vkResetDescriptorPool(vkd.device, s->pools[i], 0);
    }
    s->pool = 0;
}

VkCommandBuffer vkd_cmd(void) {
    Slot *s = &d.slots[d.next];
    VkCommandBufferBeginInfo begin;

    if (vkd.device == VK_NULL_HANDLE || d.lost) {
        return VK_NULL_HANDLE;
    }
    if (d.recording) {
        return s->cmd;
    }
    if (vkd_check(vkWaitForFences(vkd.device, 1, &s->fence, VK_TRUE, UINT64_MAX), "vkWaitForFences") != 0 ||
            vkd_check(vkResetCommandBuffer(s->cmd, 0), "vkResetCommandBuffer") != 0) {
        d.lost = 1;
        return VK_NULL_HANDLE;
    }
    slot_reset(s);
    memset(&begin, 0, sizeof begin);
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkd_check(vkBeginCommandBuffer(s->cmd, &begin), "vkBeginCommandBuffer") != 0) {
        d.lost = 1;
        return VK_NULL_HANDLE;
    }
    d.recording = 1;
    return s->cmd;
}

void *vkd_scratch(size_t size, size_t align, VkBuffer *buffer, VkDeviceSize *offset) {
    Slot *s;
    ScratchChunk *c;
    size_t at;

    if (vkd_cmd() == VK_NULL_HANDLE || size == 0) {
        return NULL;
    }
    s = &d.slots[d.next];
    c = s->nscratch > 0 ? &s->scratch[s->nscratch - 1] : NULL;
    at = c != NULL ? (c->used + align - 1) / align * align : 0;
    if (c == NULL || at + size > c->size) {
        size_t want = size > SCRATCH_MIN_BYTES ? size : SCRATCH_MIN_BYTES;

        if (c != NULL && want < c->size * 2) {
            want = c->size * 2;
        }
        if (scratch_chunk(s, want) != 0) {
            fprintf(stderr, "[vulkan] no scratch memory for %zu bytes\n", size);
            return NULL;
        }
        c = &s->scratch[s->nscratch - 1];
        at = 0;
    }
    c->used = at + size;
    *buffer = c->buffer;
    *offset = at;
    return c->data + at;
}

static int descriptor_pool(Slot *s) {
    VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SETS_PER_POOL * 3 };
    VkDescriptorPoolCreateInfo info;

    if (s->npools == DESCRIPTOR_POOLS) {
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.maxSets = SETS_PER_POOL;
    info.poolSizeCount = 1;
    info.pPoolSizes = &size;
    if (vkd_check(vkCreateDescriptorPool(vkd.device, &info, NULL, &s->pools[s->npools]), "descriptor pool") != 0) {
        return -1;
    }
    s->npools++;
    return 0;
}

VkDescriptorSet vkd_descriptor_set(VkDescriptorSetLayout layout) {
    Slot *s;
    VkDescriptorSetAllocateInfo info;
    VkDescriptorSet set = VK_NULL_HANDLE;

    if (vkd_cmd() == VK_NULL_HANDLE) {
        return VK_NULL_HANDLE;
    }
    s = &d.slots[d.next];
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout;
    for (;;) {
        VkResult r;

        if (s->pool == s->npools && descriptor_pool(s) != 0) {
            return VK_NULL_HANDLE;
        }
        info.descriptorPool = s->pools[s->pool];
        r = vkAllocateDescriptorSets(vkd.device, &info, &set);
        if (r == VK_SUCCESS) {
            return set;
        }
        if (r != VK_ERROR_OUT_OF_POOL_MEMORY && r != VK_ERROR_FRAGMENTED_POOL) {
            vkd_check(r, "vkAllocateDescriptorSets");
            return VK_NULL_HANDLE;
        }
        s->pool++; /* (full: the next pool) */
    }
}

VkSemaphore vkd_acquire_semaphore(void) {
    if (vkd_cmd() == VK_NULL_HANDLE) {
        return VK_NULL_HANDLE;
    }
    return d.slots[d.next].acquire;
}

void vkd_acquired(void) {
    d.acquire_pending = d.recording;
}

int vkd_submit(VkSemaphore signal) {
    Slot *s;
    VkSubmitInfo info;
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;

    if (!d.recording && signal == VK_NULL_HANDLE && !d.acquire_pending) {
        return 0;
    }
    if (vkd_cmd() == VK_NULL_HANDLE) {
        return -1;
    }
    s = &d.slots[d.next];
    vkd_pass_end();
    if (vkd_check(vkEndCommandBuffer(s->cmd), "vkEndCommandBuffer") != 0 ||
            vkd_check(vkResetFences(vkd.device, 1, &s->fence), "vkResetFences") != 0) {
        d.lost = 1;
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    info.waitSemaphoreCount = d.acquire_pending ? 1 : 0;
    info.pWaitSemaphores = &s->acquire;
    info.pWaitDstStageMask = &wait_stage;
    info.commandBufferCount = 1;
    info.pCommandBuffers = &s->cmd;
    info.signalSemaphoreCount = signal != VK_NULL_HANDLE ? 1 : 0;
    info.pSignalSemaphores = &signal;
    d.recording = 0;
    d.acquire_pending = 0;
    d.next = (d.next + 1) % VKD_SLOTS;
    if (vkd_check(vkQueueSubmit(vkd.queue, 1, &info, s->fence), "vkQueueSubmit") != 0) {
        fprintf(stderr, "[vulkan] the GPU did not take the commands: nothing more is drawn\n");
        d.lost = 1;
        return -1;
    }
    return 0;
}

void vkd_finish(void) {
    if (vkd.device == VK_NULL_HANDLE) {
        return;
    }
    (void)vkd_submit(VK_NULL_HANDLE);
    if (!d.lost) {
        (void)vkd_check(vkQueueWaitIdle(vkd.queue), "vkQueueWaitIdle");
    }
}
