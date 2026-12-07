/*
 * The Vulkan backend's window picture (vk_internal.h, render_vk.h): the window's swapchain, or offscreen (headless,
 * the tests) one image of the asked size, and the frames drawn into it. Host code, main thread.
 *
 * A frame: frame_begin acquires a swapchain image (the swapchain made again first when the window's size or vsync
 * changed, or it went out of date), the picture, the oracle's picture and the menu are drawn into it through
 * vkw_pass_begin, and frame_end moves it to the presentation layout, submits (signalling the image's own semaphore)
 * and presents it.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "vk_internal.h"

#define MAX_IMAGES 8

static struct {
    struct SDL_Window *window;   /* NULL: offscreen */
    VkFormat format;
    VkColorSpaceKHR color_space;
    VkRenderPass pass;
    /* the swapchain */
    VkSwapchainKHR swapchain;
    VkdImage images[MAX_IMAGES];
    VkFramebuffer framebuffers[MAX_IMAGES];
    VkSemaphore drawn[MAX_IMAGES]; /* signalled by the frame's last submission, waited on by its present */
    uint32_t count;
    int w, h, vsync;
    int stale;                   /* out of date or suboptimal: made again at the next frame */
    int readable;                /* its images can be copied from (render_vk_read_window) */
    /* offscreen */
    VkdImage offscreen;
    VkFramebuffer offscreen_fb;
    /* the frame */
    int in_frame;
    int current;                 /* the image drawn into (-1: none this frame) */
} w;

static VkdImage *current_image(void) {
    if (!w.in_frame || w.current < 0) {
        return NULL;
    }
    return w.window != NULL ? &w.images[w.current] : &w.offscreen;
}

/* unorm: the game's colours are not linear (verdite1's choice too) */
static int choose_format(void) {
    static const VkFormat wanted[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM };
    VkSurfaceFormatKHR formats[64];
    uint32_t n = 64, i, k;

    if (vkGetPhysicalDeviceSurfaceFormatsKHR(vkd.physical, vkd.surface, &n, formats) < 0 || n == 0) {
        fprintf(stderr, "[vulkan] the window surface has no formats\n");
        return -1;
    }
    for (k = 0; k < sizeof wanted / sizeof wanted[0]; k++) {
        for (i = 0; i < n; i++) {
            if (formats[i].format == wanted[k] && formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                w.format = formats[i].format;
                w.color_space = formats[i].colorSpace;
                return 0;
            }
        }
    }
    fprintf(stderr, "[vulkan] the window surface offers no 8-bit unorm format\n");
    return -1;
}

/* vsync: FIFO (always there); else mailbox or immediate where offered */
static VkPresentModeKHR present_mode(int vsync) {
    VkPresentModeKHR modes[16];
    uint32_t n = 16, i;

    if (vsync || vkGetPhysicalDeviceSurfacePresentModesKHR(vkd.physical, vkd.surface, &n, modes) < 0) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    for (i = 0; i < n; i++) {
        if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) {
            return modes[i];
        }
    }
    for (i = 0; i < n; i++) {
        if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) {
            return modes[i];
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

static void release_images(void) {
    uint32_t i;

    for (i = 0; i < w.count; i++) {
        if (w.framebuffers[i] != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(vkd.device, w.framebuffers[i], NULL);
        }
        if (w.drawn[i] != VK_NULL_HANDLE) {
            vkDestroySemaphore(vkd.device, w.drawn[i], NULL);
        }
        vkd_image_destroy(&w.images[i]);
        w.framebuffers[i] = VK_NULL_HANDLE;
        w.drawn[i] = VK_NULL_HANDLE;
    }
    w.count = 0;
}

static int get_images(int iw, int ih) {
    VkImage images[MAX_IMAGES];
    VkSemaphoreCreateInfo sem;
    uint32_t n = MAX_IMAGES, i;

    if (vkd_check(vkGetSwapchainImagesKHR(vkd.device, w.swapchain, &n, images), "vkGetSwapchainImagesKHR") != 0) {
        return -1;
    }
    memset(&sem, 0, sizeof sem);
    sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (i = 0; i < n; i++) {
        w.count = i + 1;
        if (vkd_image_wrap(&w.images[i], images[i], w.format, iw, ih) != 0) {
            return -1;
        }
        w.framebuffers[i] = vkd_framebuffer(w.pass, &w.images[i], NULL);
        if (w.framebuffers[i] == VK_NULL_HANDLE ||
                vkd_check(vkCreateSemaphore(vkd.device, &sem, NULL, &w.drawn[i]), "semaphore") != 0) {
            return -1;
        }
    }
    return 0;
}

/* the swapchain for a window of iw x ih pixels; 0: made */
static int make_swapchain(int iw, int ih, int vsync) {
    VkSurfaceCapabilitiesKHR caps;
    VkSwapchainCreateInfoKHR info;
    VkSwapchainKHR made = VK_NULL_HANDLE;

    vkd_finish();
    if (vkd_check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vkd.physical, vkd.surface, &caps), "surface") != 0) {
        return -1;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = vkd.surface;
    info.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && info.minImageCount > caps.maxImageCount) {
        info.minImageCount = caps.maxImageCount;
    }
    if (info.minImageCount > MAX_IMAGES) {
        info.minImageCount = MAX_IMAGES;
    }
    info.imageFormat = w.format;
    info.imageColorSpace = w.color_space;
    if (caps.currentExtent.width != UINT32_MAX) {
        info.imageExtent = caps.currentExtent;
    } else {
        info.imageExtent.width = (uint32_t)iw < caps.minImageExtent.width ? caps.minImageExtent.width
                                 : (uint32_t)iw > caps.maxImageExtent.width ? caps.maxImageExtent.width : (uint32_t)iw;
        info.imageExtent.height = (uint32_t)ih < caps.minImageExtent.height ? caps.minImageExtent.height
                                  : (uint32_t)ih > caps.maxImageExtent.height ? caps.maxImageExtent.height : (uint32_t)ih;
    }
    if (info.imageExtent.width == 0 || info.imageExtent.height == 0) {
        return -1; /* (minimised) */
    }
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    w.readable = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    if (w.readable) {
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT; /* (--ui-shot with a window) */
    }
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
                            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                            : caps.currentTransform;
    info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                              ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                              : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = present_mode(vsync);
    info.clipped = VK_TRUE;
    info.oldSwapchain = w.swapchain;
    if (vkd_check(vkCreateSwapchainKHR(vkd.device, &info, NULL, &made), "vkCreateSwapchainKHR") != 0) {
        return -1;
    }
    vkDeviceWaitIdle(vkd.device);
    release_images();
    if (w.swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(vkd.device, w.swapchain, NULL);
    }
    w.swapchain = made;
    w.w = (int)info.imageExtent.width;
    w.h = (int)info.imageExtent.height;
    w.vsync = vsync;
    w.stale = 0;
    return get_images(w.w, w.h);
}

int vkw_open(struct SDL_Window *window, int iw, int ih) {
    memset(&w, 0, sizeof w);
    w.window = window;
    w.current = -1;
    if (window != NULL) {
        if (choose_format() != 0) {
            return -1;
        }
        w.pass = vkd_render_pass(w.format, VK_FORMAT_UNDEFINED, 1);
        return w.pass != VK_NULL_HANDLE ? 0 : -1;
    }
    w.format = VK_FORMAT_R8G8B8A8_UNORM;
    w.pass = vkd_render_pass(w.format, VK_FORMAT_UNDEFINED, 1);
    if (w.pass == VK_NULL_HANDLE || vkd_image_create(&w.offscreen, w.format, iw > 0 ? iw : 640, ih > 0 ? ih : 480, 1,
                                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0) {
        return -1;
    }
    w.offscreen_fb = vkd_framebuffer(w.pass, &w.offscreen, NULL);
    w.w = w.offscreen.w;
    w.h = w.offscreen.h;
    return w.offscreen_fb != VK_NULL_HANDLE ? 0 : -1;
}

void vkw_close(void) {
    if (vkd.device == VK_NULL_HANDLE) {
        return;
    }
    vkd_finish();
    vkDeviceWaitIdle(vkd.device);
    release_images();
    if (w.swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(vkd.device, w.swapchain, NULL);
    }
    if (w.offscreen_fb != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(vkd.device, w.offscreen_fb, NULL);
    }
    vkd_image_destroy(&w.offscreen);
    memset(&w, 0, sizeof w);
}

VkRenderPass vkw_render_pass(void) {
    return w.pass;
}

void vkw_size(int *iw, int *ih) {
    *iw = w.w;
    *ih = w.h;
}

int vkw_pass_begin(void) {
    VkdImage *im = current_image();

    if (im == NULL) {
        return -1;
    }
    return vkd_pass_begin(w.pass, w.window != NULL ? w.framebuffers[w.current] : w.offscreen_fb, im, NULL, w.w, w.h);
}

/* ---- render_vk.h ---------------------------------------------------------------------------------------------- */

int render_vk_frame_begin(int iw, int ih, int vsync) {
    VkSemaphore sem;
    uint32_t index = 0;
    VkResult r;

    w.in_frame = 1;
    w.current = -1;
    if (vkd.device == VK_NULL_HANDLE) {
        return -1;
    }
    if (w.window == NULL) {
        w.current = 0;
        return 0;
    }
    if (iw <= 0 || ih <= 0) {
        return -1; /* (minimised) */
    }
    if ((w.swapchain == VK_NULL_HANDLE || w.stale || iw != w.w || ih != w.h || (vsync != 0) != w.vsync) &&
            make_swapchain(iw, ih, vsync != 0) != 0) {
        w.stale = 1;
        return -1;
    }
    sem = vkd_acquire_semaphore();
    if (sem == VK_NULL_HANDLE) {
        return -1;
    }
    r = vkAcquireNextImageKHR(vkd.device, w.swapchain, UINT64_MAX, sem, VK_NULL_HANDLE, &index);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) || index >= w.count) {
        if (r != VK_ERROR_OUT_OF_DATE_KHR) {
            (void)vkd_check(r, "vkAcquireNextImageKHR");
        }
        w.stale = 1;
        return -1;
    }
    vkd_acquired();
    w.stale = r == VK_SUBOPTIMAL_KHR;
    w.current = (int)index;
    w.images[index].layout = VK_IMAGE_LAYOUT_UNDEFINED; /* (last frame's contents are not kept) */
    return 0;
}

void render_vk_frame_end(void) {
    VkdImage *im = current_image();
    VkPresentInfoKHR info;
    uint32_t index;
    VkResult r;

    if (!w.in_frame) {
        return;
    }
    if (im == NULL) {
        w.in_frame = 0;
        (void)vkd_submit(VK_NULL_HANDLE); /* (what was recorded still runs) */
        return;
    }
    if (im->layout == VK_IMAGE_LAYOUT_UNDEFINED && vkw_pass_begin() == 0) {
        /* nothing drew into it: black */
        VkClearAttachment clear;
        VkClearRect rect;

        memset(&clear, 0, sizeof clear);
        clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clear.clearValue.color.float32[3] = 1.0f;
        memset(&rect, 0, sizeof rect);
        rect.rect.extent.width = (uint32_t)w.w;
        rect.rect.extent.height = (uint32_t)w.h;
        rect.layerCount = 1;
        vkCmdClearAttachments(vkd_cmd(), 1, &clear, 1, &rect);
    }
    w.in_frame = 0;
    if (w.window == NULL) {
        (void)vkd_submit(VK_NULL_HANDLE);
        return;
    }
    vkd_image_layout(im, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    index = (uint32_t)w.current;
    w.current = -1;
    if (vkd_submit(w.drawn[index]) != 0) {
        return;
    }
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &w.drawn[index];
    info.swapchainCount = 1;
    info.pSwapchains = &w.swapchain;
    info.pImageIndices = &index;
    r = vkQueuePresentKHR(vkd.queue, &info);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) {
        w.stale = 1;
    } else if (r != VK_SUCCESS) {
        (void)vkd_check(r, "vkQueuePresentKHR");
        w.stale = 1;
    }
}

void render_vk_window_size(int *iw, int *ih) {
    vkw_size(iw, ih);
}

void render_vk_show_rgba(const unsigned char *rgba, int iw, int ih) {
    vkb_show_rgba(rgba, iw, ih);
}

int render_vk_read_window(unsigned char *out, int max_bytes, int *ow, int *oh) {
    VkdImage *im = current_image();
    VkBufferImageCopy region;
    VkMemoryBarrier host;
    VkBuffer buffer;
    VkDeviceSize offset;
    unsigned char *px;
    size_t bytes, i;

    if (im == NULL || (w.window != NULL && !w.readable)) {
        return -1;
    }
    bytes = (size_t)im->w * (size_t)im->h * 4;
    if (bytes > (size_t)max_bytes || im->layout == VK_IMAGE_LAYOUT_UNDEFINED) {
        return -1;
    }
    vkd_image_layout(im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    px = vkd_scratch(bytes, 16, &buffer, &offset);
    if (px == NULL) {
        return -1;
    }
    memset(&region, 0, sizeof region);
    region.bufferOffset = offset;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = (uint32_t)im->w;
    region.imageExtent.height = (uint32_t)im->h;
    region.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(vkd_cmd(), im->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
    memset(&host, 0, sizeof host);
    host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(vkd_cmd(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0,
        NULL);
    vkd_finish(); /* (a window's acquire is waited on by this submission; the frame goes on in the next) */
    memcpy(out, px, bytes);
    if (w.format == VK_FORMAT_B8G8R8A8_UNORM) {
        for (i = 0; i < bytes; i += 4) {
            unsigned char t = out[i];

            out[i] = out[i + 2];
            out[i + 2] = t;
        }
    }
    *ow = im->w;
    *oh = im->h;
    return 0;
}

int render_vk_device(RenderVkDevice *out) {
    if (vkd.device == VK_NULL_HANDLE) {
        return -1;
    }
    memset(out, 0, sizeof *out);
    out->api_version = VK_API_VERSION_1_1;
    out->get_instance_proc = vkd.get_instance_proc;
    out->instance = vkd.instance;
    out->physical = vkd.physical;
    out->device = vkd.device;
    out->queue_family = vkd.queue_family;
    out->queue = vkd.queue;
    out->window_pass = w.pass;
    out->pipeline_cache = vkd.pipeline_cache;
    out->frames_in_flight = 2;
    return 0;
}

VkCommandBuffer render_vk_window_commands(void) {
    return vkw_pass_begin() == 0 ? vkd_cmd() : VK_NULL_HANDLE;
}

int render_vk_open(struct SDL_Window *window, int iw, int ih) {
    if (vkd_open(window) != 0) {
        return -1;
    }
    if (vkw_open(window, iw, ih) != 0) {
        vkd_close();
        return -1;
    }
    return 0;
}

void render_vk_close(void) {
    vkw_close();
    vkd_close();
}

int render_vk_validation_errors(void) {
    return vkd_validation_errors();
}
