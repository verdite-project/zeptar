/*
 * Inside the Vulkan backend (port/render/vk/, docs/VULKAN.md): what its three parts share. Host code, main thread.
 *
 *   vk_device.c   the instance, the GPU and its queue, the Vulkan functions, memory, images, render passes, and the
 *                 command buffers: one recording at a time, submitted when a picture is shown or read back
 *   vk_window.c   the window picture: the swapchain (or an offscreen image), its frames, the F1 menu's handles
 *   vk_backend.c  render_backend_vk: the targets, the pipelines and every RenderBackend call
 *
 * Everything is drawn in render passes that load and store their attachments and keep each image in one layout
 * from start to end (attachment optimal); vkd_image_layout moves an image between that and the layouts sampling and
 * copying need, outside any pass. One pass is open at a time: vkd_pass_begin ends the open one when another is
 * asked for, and the command buffer's submission ends it too.
 */
#ifndef PORT_RENDER_VK_INTERNAL_H
#define PORT_RENDER_VK_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "../render_vk.h"

/* the Vulkan functions this backend calls, loaded through SDL's vkGetInstanceProcAddr (vk_device.c) */
#define VKD_GLOBAL_FUNCTIONS(X)                                                                    \
    X(vkCreateInstance)                                                                            \
    X(vkEnumerateInstanceExtensionProperties)                                                      \
    X(vkEnumerateInstanceLayerProperties)                                                          \
    X(vkEnumerateInstanceVersion)
#define VKD_INSTANCE_FUNCTIONS(X)                                                                  \
    X(vkDestroyInstance)                                                                           \
    X(vkEnumeratePhysicalDevices)                                                                  \
    X(vkEnumerateDeviceExtensionProperties)                                                        \
    X(vkGetPhysicalDeviceProperties)                                                               \
    X(vkGetPhysicalDeviceQueueFamilyProperties)                                                    \
    X(vkGetPhysicalDeviceMemoryProperties)                                                         \
    X(vkGetPhysicalDeviceFormatProperties)                                                         \
    X(vkGetPhysicalDeviceImageFormatProperties)                                                    \
    X(vkGetPhysicalDeviceSurfaceSupportKHR)                                                        \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)                                                   \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR)                                                        \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)                                                   \
    X(vkDestroySurfaceKHR)                                                                         \
    X(vkCreateDevice)                                                                              \
    X(vkGetDeviceProcAddr)
#define VKD_DEVICE_FUNCTIONS(X)                                                                    \
    X(vkDestroyDevice)                                                                             \
    X(vkGetDeviceQueue)                                                                            \
    X(vkDeviceWaitIdle)                                                                            \
    X(vkQueueSubmit)                                                                               \
    X(vkQueueWaitIdle)                                                                             \
    X(vkCreateCommandPool)                                                                         \
    X(vkDestroyCommandPool)                                                                        \
    X(vkAllocateCommandBuffers)                                                                    \
    X(vkFreeCommandBuffers)                                                                        \
    X(vkBeginCommandBuffer)                                                                        \
    X(vkEndCommandBuffer)                                                                          \
    X(vkResetCommandBuffer)                                                                        \
    X(vkCreateFence)                                                                               \
    X(vkDestroyFence)                                                                              \
    X(vkWaitForFences)                                                                             \
    X(vkResetFences)                                                                               \
    X(vkCreateSemaphore)                                                                           \
    X(vkDestroySemaphore)                                                                          \
    X(vkAllocateMemory)                                                                            \
    X(vkFreeMemory)                                                                                \
    X(vkMapMemory)                                                                                 \
    X(vkUnmapMemory)                                                                               \
    X(vkCreateBuffer)                                                                              \
    X(vkDestroyBuffer)                                                                             \
    X(vkGetBufferMemoryRequirements)                                                               \
    X(vkBindBufferMemory)                                                                          \
    X(vkCreateImage)                                                                               \
    X(vkDestroyImage)                                                                              \
    X(vkGetImageMemoryRequirements)                                                                \
    X(vkBindImageMemory)                                                                           \
    X(vkCreateImageView)                                                                           \
    X(vkDestroyImageView)                                                                          \
    X(vkCreateSampler)                                                                             \
    X(vkDestroySampler)                                                                            \
    X(vkCreateRenderPass)                                                                          \
    X(vkDestroyRenderPass)                                                                         \
    X(vkCreateFramebuffer)                                                                         \
    X(vkDestroyFramebuffer)                                                                        \
    X(vkCreateShaderModule)                                                                        \
    X(vkDestroyShaderModule)                                                                       \
    X(vkCreatePipelineLayout)                                                                      \
    X(vkDestroyPipelineLayout)                                                                     \
    X(vkCreateGraphicsPipelines)                                                                   \
    X(vkDestroyPipeline)                                                                           \
    X(vkCreatePipelineCache)                                                                       \
    X(vkDestroyPipelineCache)                                                                      \
    X(vkMergePipelineCaches)                                                                       \
    X(vkGetPipelineCacheData)                                                                      \
    X(vkCreateDescriptorSetLayout)                                                                 \
    X(vkDestroyDescriptorSetLayout)                                                                \
    X(vkCreateDescriptorPool)                                                                      \
    X(vkDestroyDescriptorPool)                                                                     \
    X(vkResetDescriptorPool)                                                                       \
    X(vkAllocateDescriptorSets)                                                                    \
    X(vkUpdateDescriptorSets)                                                                      \
    X(vkCmdBeginRenderPass)                                                                        \
    X(vkCmdEndRenderPass)                                                                          \
    X(vkCmdBindPipeline)                                                                           \
    X(vkCmdBindDescriptorSets)                                                                     \
    X(vkCmdBindVertexBuffers)                                                                      \
    X(vkCmdPushConstants)                                                                          \
    X(vkCmdSetViewport)                                                                            \
    X(vkCmdSetScissor)                                                                             \
    X(vkCmdDraw)                                                                                   \
    X(vkCmdClearAttachments)                                                                       \
    X(vkCmdPipelineBarrier)                                                                        \
    X(vkCmdCopyBufferToImage)                                                                      \
    X(vkCmdCopyImageToBuffer)                                                                      \
    X(vkCmdCopyImage)                                                                              \
    X(vkCmdResolveImage)
/* only with a window (VK_KHR_swapchain) */
#define VKD_SWAPCHAIN_FUNCTIONS(X)                                                                 \
    X(vkCreateSwapchainKHR)                                                                        \
    X(vkDestroySwapchainKHR)                                                                       \
    X(vkGetSwapchainImagesKHR)                                                                     \
    X(vkAcquireNextImageKHR)                                                                       \
    X(vkQueuePresentKHR)

#define VKD_DECLARE(name) extern PFN_##name name;
VKD_GLOBAL_FUNCTIONS(VKD_DECLARE)
VKD_INSTANCE_FUNCTIONS(VKD_DECLARE)
VKD_DEVICE_FUNCTIONS(VKD_DECLARE)
VKD_SWAPCHAIN_FUNCTIONS(VKD_DECLARE)
#undef VKD_DECLARE

/* ---- the device (vk_device.c) ---- */

typedef struct {
    PFN_vkGetInstanceProcAddr get_instance_proc;
    VkInstance instance;
    VkSurfaceKHR surface;          /* the window's (VK_NULL_HANDLE offscreen) */
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties memory;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkPipelineCache pipeline_cache;
    VkFormat depth_format;         /* X8_D24 where the GPU has it (GL's 24 bits), else D32_SFLOAT */
    int max_samples;               /* the most MSAA samples the targets and the look pass may have (1: none) */
} VkdDevice;

extern VkdDevice vkd;

/* window: NULL for offscreen. 0: open */
int vkd_open(struct SDL_Window *window);
void vkd_close(void);
int vkd_validation_errors(void);
/* a VkResult that is not VK_SUCCESS: logged with what was being done; returns -1 (0 for VK_SUCCESS) */
int vkd_check(VkResult r, const char *what);

/* an image and its one view; `layout` is the layout it is in when the recorded commands so far have run. An image of
 * several mip levels is one VkdImage per level (vkd_image_create_levels): each views and moves its own level */
typedef struct {
    VkImage image;
    VkImageView view;
    VkDeviceMemory memory;         /* VK_NULL_HANDLE: not ours (a swapchain's image, or another level's) */
    VkFormat format;
    VkImageAspectFlags aspect;
    VkImageLayout layout;
    int w, h, samples;
    int level;                     /* the mip level it views and moves */
    int levels;                    /* the levels its view holds from `level` (0: one) */
} VkdImage;

/* device-local; usage: VK_IMAGE_USAGE_*. 0: made (with layout UNDEFINED) */
int vkd_image_create(VkdImage *im, VkFormat format, int w, int h, int samples, VkImageUsageFlags usage);
/* an image of n mip levels (one sample, colour): level[i] views and moves level i (w >> i, h >> i, at least 1);
 * all views every level, for the shaders that read them (move each level, never `all`). 0: made */
int vkd_image_create_levels(VkdImage *level, int n, VkdImage *all, VkFormat format, int w, int h,
    VkImageUsageFlags usage);
/* a swapchain's image, with a view made here */
int vkd_image_wrap(VkdImage *im, VkImage image, VkFormat format, int w, int h);
void vkd_image_destroy(VkdImage *im);
/* moves the image into `layout` (ending the open render pass when it must): every earlier write to it is done and
 * visible before anything later reads or writes it */
void vkd_image_layout(VkdImage *im, VkImageLayout layout);
/* the layout an image is drawn into: COLOR_ or DEPTH_STENCIL_ATTACHMENT_OPTIMAL by its aspect */
VkImageLayout vkd_attachment_layout(const VkdImage *im);

/* a render pass of one colour attachment and, unless depth_format is VK_FORMAT_UNDEFINED, a depth one, of `samples`
 * samples, loading and storing both in their attachment layouts; made once per shape, destroyed by vkd_close.
 * VK_NULL_HANDLE: not made */
/* (above vkd_render_pass) the pipeline cache kept on disk (vk_cache.c): the file merged into vkd.pipeline_cache, its
 * bytes (0: none, or not this GPU's and driver's); the cache written, 0: done */
size_t vkd_cache_load(const char *path);
int vkd_cache_save(const char *path);
VkRenderPass vkd_render_pass(VkFormat color_format, VkFormat depth_format, int samples);
/* a framebuffer of the colour image and depth image (NULL: none) for the pass; VK_NULL_HANDLE: not made */
VkFramebuffer vkd_framebuffer(VkRenderPass pass, const VkdImage *color, const VkdImage *depth);

/* Opens the render pass on the framebuffer, drawing into its w x h corner: unless it is the one open, the open one
 * ends, the attachments move into their attachment layouts and it begins. 0: open */
int vkd_pass_begin(VkRenderPass pass, VkFramebuffer framebuffer, VkdImage *color, VkdImage *depth, int w, int h);
void vkd_pass_end(void);
/* the open pass's render pass (VK_NULL_HANDLE: none) */
VkRenderPass vkd_pass_open(void);

/* The command buffer recording (one is begun when none is). VK_NULL_HANDLE: the device is lost or not open */
VkCommandBuffer vkd_cmd(void);
/* Host memory the recording commands may read (vertices, uploads) or the GPU may write (read-backs): `size` bytes
 * at an offset aligned to `align`, kept until the commands have run. NULL: no memory */
void *vkd_scratch(size_t size, size_t align, VkBuffer *buffer, VkDeviceSize *offset);
/* a descriptor set of the layout, kept until the commands have run; VK_NULL_HANDLE: none */
VkDescriptorSet vkd_descriptor_set(VkDescriptorSetLayout layout);
/* the semaphore the window's next image is to be acquired with; vkd_acquired: it was (the next submission waits on
 * it) */
VkSemaphore vkd_acquire_semaphore(void);
void vkd_acquired(void);
/* Ends the open pass and the command buffer and submits it (waiting on a pending acquire semaphore, signalling
 * `signal` unless VK_NULL_HANDLE). Nothing recording: an empty submission when there is a semaphore to wait on or
 * signal. 0: submitted */
int vkd_submit(VkSemaphore signal);
/* submits what is recording and waits until the GPU has done everything */
void vkd_finish(void);

/* ---- the window picture (vk_window.c) ---- */

int vkw_open(struct SDL_Window *window, int w, int h);
void vkw_close(void);
/* the window picture's render pass (one sample, no depth), and its pass opened on this frame's image; 0: open */
VkRenderPass vkw_render_pass(void);
int vkw_pass_begin(void);
void vkw_size(int *w, int *h);

/* ---- the backend (vk_backend.c) ---- */

/* the oracle's picture over the window picture (render_vk_show_rgba) */
void vkb_show_rgba(const unsigned char *rgba, int w, int h);

#endif
