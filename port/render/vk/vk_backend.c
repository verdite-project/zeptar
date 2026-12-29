/*
 * render_backend_vk: the native renderer's Vulkan 1.1 backend (render_backend.h, docs/VULKAN.md), call for call what
 * render_gl.c does, with the same shaders (port/render/vk/shaders: GL's, their uniforms push constants). Host code,
 * main thread.
 *
 * - VRAM: one R16_UINT image, 1024 wide: the VRAM store's mirror, updated by dirty rectangles, and under it vram_added.
 * - Targets: RENDER_TARGETS of RGBA8 colour and depth, top row first (GL's are bottom-up; nothing here is flipped).
 *   Depth is 24-bit where the GPU has it (GL's), else 32-bit float; its values are GL's window depth.
 * - The 3D's multisampled target (ms_*) and the lighting look pass's 10-bit target (look_*), shared by the targets.
 *   Vulkan 1.1 cannot resolve depth: the occlusion reads a copy of it (depth_copy.frag, one sample), as GL's blit.
 * - Where it draws: `dest`, as GL's bound framebuffer: the bound target, the MSAA target or the look target. Each call
 *   first moves the images it reads into the sampled layout, then opens the destination's pass (vk_device.c), then
 *   draws, so no layout change falls inside a pass.
 * - Pipelines, one per program, render pass, blend and depth state, are made ahead on threads of their own from the
 *   start (vk_prepare, docs/VULKAN.md "Pipelines made ahead"): one the driver has not cached takes up to 200 ms.
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <port/host.h>

#include "vk_internal.h"

#include "ao_apply_frag.h"
#include "ao_blur_frag.h"
#include "ao_depth_frag.h"
#include "ao_down_frag.h"
#include "ao_frag.h"
#include "crt_frag.h"
#include "depth_copy_frag.h"
#include "depth_copy_ms_frag.h"
#include "image_frag.h"
#include "look_frag.h"
#include "quad_vert.h"
#include "scene_frag.h"
#include "scene_vert.h"
#include "vram_frag.h"

/* the shaders' push constants (scene.glsl, quad.glsl) */
typedef struct {
    float screen[4], proj[4], depth[4], fog[4], fog_rgb[4];
    int32_t mode[4], look[4];
} ScenePush;
/* RSeamCut as scene.frag's uniform block (binding 3), bound for the scene alone */
typedef struct {
    float out[4], across[4], up[4], size[4];
} SeamBlock;
typedef struct {
    float rect[4], a[4], b[4], c[4];
    int32_t i[4];
} QuadPush;

enum {
    P_SCENE,
    P_IMAGE,
    P_VRAM,
    P_AO_DEPTH,
    P_AO_DOWN,
    P_AO,
    P_AO_BLUR,
    P_AO_APPLY,
    P_LOOK,
    P_DEPTH_COPY,
    P_DEPTH_COPY_MS,
    P_CRT,
    P_COUNT
};

static const struct {
    const uint32_t *vs, *fs;
    size_t vs_size, fs_size;
} program_code[P_COUNT] = {
    [P_SCENE] = { scene_vert, scene_frag, sizeof scene_vert, sizeof scene_frag },
    [P_IMAGE] = { quad_vert, image_frag, sizeof quad_vert, sizeof image_frag },
    [P_VRAM] = { quad_vert, vram_frag, sizeof quad_vert, sizeof vram_frag },
    [P_AO_DEPTH] = { quad_vert, ao_depth_frag, sizeof quad_vert, sizeof ao_depth_frag },
    [P_AO_DOWN] = { quad_vert, ao_down_frag, sizeof quad_vert, sizeof ao_down_frag },
    [P_AO] = { quad_vert, ao_frag, sizeof quad_vert, sizeof ao_frag },
    [P_AO_BLUR] = { quad_vert, ao_blur_frag, sizeof quad_vert, sizeof ao_blur_frag },
    [P_AO_APPLY] = { quad_vert, ao_apply_frag, sizeof quad_vert, sizeof ao_apply_frag },
    [P_LOOK] = { quad_vert, look_frag, sizeof quad_vert, sizeof look_frag },
    [P_DEPTH_COPY] = { quad_vert, depth_copy_frag, sizeof quad_vert, sizeof depth_copy_frag },
    [P_DEPTH_COPY_MS] = { quad_vert, depth_copy_ms_frag, sizeof quad_vert, sizeof depth_copy_ms_frag },
    [P_CRT] = { quad_vert, crt_frag, sizeof quad_vert, sizeof crt_frag },
};
#undef SPIRV

/* blending: RB_BLEND_* and two of the passes' own */
enum { BLEND_MULTIPLY = RB_BLEND_SUB + 1 /* the occlusion: DST_COLOR, ZERO */, BLEND_COUNT };
#define BLEND_ALPHA RB_BLEND_HALF /* (the overlay: SRC_ALPHA, ONE_MINUS_SRC_ALPHA) */

#define MAX_PIPELINES 256

enum { DEST_NONE, DEST_TARGET, DEST_MS, DEST_LOOK };

typedef struct {
    VkdImage color, depth;
    VkFramebuffer fb;
} Target;

static int ready;
static VkDescriptorSetLayout set_layout;
static VkPipelineLayout pipeline_layout;
static VkShaderModule modules[P_COUNT][2];
static VkSampler nearest, linear;
static VkdImage vram, dummy, oracle;
static VkdImage overlays[RENDER_OVERLAYS];
static VkdImage scene_vram; /* seamless doors: the kept scene's VRAM */
static Target targets[RENDER_TARGETS];
static int bound = -1;
static int dest = DEST_NONE;
static int view_x, view_w;
static struct {
    VkdImage color, depth;
    VkFramebuffer fb;
    int samples;
    int on, broken;
} ms;
static struct {
    VkdImage color, depth;  /* the 3D at 10 bits (multisampled or not) */
    VkFramebuffer fb;
    VkdImage rtex;          /* its colour resolved */
    VkdImage dcopy;         /* its depth, one sample, as R32F (the occlusion's input) */
    VkFramebuffer dfb;
    VkdImage z[RENDER_AO_LEVELS]; /* the distances (RGBA8: ao_depth.frag), a mip level each, each in its corner */
    VkdImage zall;          /* (every level, for ao.frag) */
    VkFramebuffer zfb[RENDER_AO_LEVELS];
    VkdImage atex;          /* the occlusion and its distances (RGBA8: ao.frag), in its corner at 1/render_ao_div */
    VkFramebuffer afb;
    VkdImage btex;          /* that blurred along its rows (ao_blur.frag) */
    VkFramebuffer bfb;
    int samples;
    int on, broken;
} lk;
static struct {
    VkRenderPass pass;
    int samples;
    unsigned char program, blend, test, write;
    VkPipeline pipeline; /* (read by the main thread once the state is PIPE_MADE) */
    SDL_AtomicInt state; /* PIPE_* */
} pipes[MAX_PIPELINES];
static int npipes; /* grows on the main thread alone, under maker.lock */

/* the pipelines made ahead: a thread takes the first that is wanted */
enum { PIPE_WANTED, PIPE_MAKING, PIPE_MADE };
#define MAKERS_MAX 4
static struct {
    SDL_Mutex *lock;
    SDL_Condition *more, *made; /* wanted ones were added (or quit); one was made */
    SDL_Thread *threads[MAKERS_MAX];
    int count, quit, making;
    int unsaved;            /* made since the cache was written */
    char cache_file[1100];  /* "" : not kept */
    int waits;              /* pictures' waits for a pipeline, for the log */
    double wait_ms, wait_max_ms;
    int ahead;              /* made by the threads */
    int unforeseen;         /* asked for by a picture without having been wanted ahead (the tests: 0) */
} maker;

/* ---- pipelines ------------------------------------------------------------------------------------------------ */

static void blend_state(int blend, VkPipelineColorBlendAttachmentState *a) {
    memset(a, 0, sizeof *a);
    a->colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                        VK_COLOR_COMPONENT_A_BIT;
    a->colorBlendOp = VK_BLEND_OP_ADD;
    switch (blend) {
    case RB_BLEND_HALF: /* mode 0, B/2 + F/2 (and the overlay) */
        a->srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        a->dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case RB_BLEND_ADD: /* modes 1 and 3, B + F */
        a->srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        a->dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case RB_BLEND_SUB: /* mode 2's STP part, B - F */
        a->srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        a->dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        a->colorBlendOp = VK_BLEND_OP_REVERSE_SUBTRACT;
        break;
    case BLEND_MULTIPLY:
        a->srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        a->dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        break;
    default:
        return; /* RB_BLEND_OFF */
    }
    a->blendEnable = VK_TRUE;
    /* GL's glBlendFunc and glBlendEquation: the alpha as the colour */
    a->srcAlphaBlendFactor = a->srcColorBlendFactor;
    a->dstAlphaBlendFactor = a->dstColorBlendFactor;
    a->alphaBlendOp = a->colorBlendOp;
}

static VkPipeline make_pipeline(int program, VkRenderPass pass, int samples, int blend, int test, int write) {
    static const VkDynamicState dynamic[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    /* RGpuVertex: 36 bytes */
    static const VkVertexInputBindingDescription binding = { 0, sizeof(RGpuVertex), VK_VERTEX_INPUT_RATE_VERTEX };
    static const VkVertexInputAttributeDescription attrs[5] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(RGpuVertex, x) },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(RGpuVertex, u) },
        { 2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(RGpuVertex, r) },
        { 3, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(RGpuVertex, tpage) },
        { 4, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(RGpuVertex, uv_min) },
    };
    VkPipelineShaderStageCreateInfo stages[2];
    VkPipelineVertexInputStateCreateInfo input;
    VkPipelineInputAssemblyStateCreateInfo assembly;
    VkPipelineViewportStateCreateInfo viewport;
    VkPipelineRasterizationStateCreateInfo raster;
    VkPipelineMultisampleStateCreateInfo multisample;
    VkPipelineDepthStencilStateCreateInfo depth;
    VkPipelineColorBlendAttachmentState attachment;
    VkPipelineColorBlendStateCreateInfo colour;
    VkPipelineDynamicStateCreateInfo dyn;
    VkGraphicsPipelineCreateInfo info;
    VkPipeline p = VK_NULL_HANDLE;
    int i, scene = program == P_SCENE;

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[i].module = modules[program][i];
        stages[i].pName = "main";
    }
    memset(&input, 0, sizeof input);
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    if (scene) {
        input.vertexBindingDescriptionCount = 1;
        input.pVertexBindingDescriptions = &binding;
        input.vertexAttributeDescriptionCount = 5;
        input.pVertexAttributeDescriptions = attrs;
    }
    memset(&assembly, 0, sizeof assembly);
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = scene ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    memset(&viewport, 0, sizeof viewport);
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    memset(&raster, 0, sizeof raster);
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    memset(&multisample, 0, sizeof multisample);
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = (VkSampleCountFlagBits)samples;
    memset(&depth, 0, sizeof depth);
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = test ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = write ? VK_TRUE : VK_FALSE; /* (as GL: no write without the test) */
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    blend_state(blend, &attachment);
    memset(&colour, 0, sizeof colour);
    colour.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colour.attachmentCount = 1;
    colour.pAttachments = &attachment;
    memset(&dyn, 0, sizeof dyn);
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynamic;
    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &colour;
    info.pDynamicState = &dyn;
    info.layout = pipeline_layout;
    info.renderPass = pass;
    if (vkd_check(vkCreateGraphicsPipelines(vkd.device, vkd.pipeline_cache, 1, &info, NULL, &p), "pipeline") != 0) {
        return VK_NULL_HANDLE;
    }
    return p;
}

static VkPipeline pipe_make(int i) {
    return make_pipeline(pipes[i].program, pipes[i].pass, pipes[i].samples, pipes[i].blend, pipes[i].test, pipes[i].write);
}

/* the place of a pipeline in pipes, added as wanted when it is not there; -1: no room. Main thread */
static int pipe_find(int program, VkRenderPass pass, int samples, int blend, int test, int write) {
    int i;

    for (i = 0; i < npipes; i++) {
        if (pipes[i].pass == pass && pipes[i].samples == samples && pipes[i].program == program &&
                pipes[i].blend == blend && pipes[i].test == test && pipes[i].write == write) {
            return i;
        }
    }
    if (npipes == MAX_PIPELINES) {
        fprintf(stderr, "[vulkan] too many pipelines\n");
        return -1;
    }
    SDL_LockMutex(maker.lock);
    pipes[i].pass = pass;
    pipes[i].samples = samples;
    pipes[i].program = (unsigned char)program;
    pipes[i].blend = (unsigned char)blend;
    pipes[i].test = (unsigned char)test;
    pipes[i].write = (unsigned char)write;
    pipes[i].pipeline = VK_NULL_HANDLE;
    SDL_SetAtomicInt(&pipes[i].state, PIPE_WANTED);
    npipes++;
    SDL_UnlockMutex(maker.lock);
    return i;
}

/* a picture needs pipes[i] now: made here unless a thread has it in hand */
static void pipe_wait(int i) {
    Uint64 from = SDL_GetTicksNS();
    double ms;

    SDL_LockMutex(maker.lock);
    if (SDL_GetAtomicInt(&pipes[i].state) == PIPE_WANTED) {
        SDL_SetAtomicInt(&pipes[i].state, PIPE_MAKING);
        SDL_UnlockMutex(maker.lock);
        pipes[i].pipeline = pipe_make(i);
        SDL_LockMutex(maker.lock);
        SDL_SetAtomicInt(&pipes[i].state, PIPE_MADE);
        maker.unsaved++;
    }
    while (SDL_GetAtomicInt(&pipes[i].state) != PIPE_MADE) {
        SDL_WaitCondition(maker.made, maker.lock);
    }
    SDL_UnlockMutex(maker.lock);
    ms = (double)(SDL_GetTicksNS() - from) / 1e6;
    maker.waits++;
    maker.wait_ms += ms;
    maker.wait_max_ms = ms > maker.wait_max_ms ? ms : maker.wait_max_ms;
    if (ms >= 8.0) {
        fprintf(stderr, "[vulkan] vblank %u: a picture waited %.0f ms for a pipeline (program %d samples %d blend %d "
                        "depth %d%d)\n", port_vblank_count, ms, pipes[i].program, pipes[i].samples, pipes[i].blend,
            pipes[i].test, pipes[i].write);
    }
}

/* the pipeline of the program for the open render pass; VK_NULL_HANDLE: none */
static VkPipeline pipeline(int program, int samples, int blend, int test, int write) {
    VkRenderPass pass = vkd_pass_open();
    int known = npipes;
    int i = pass == VK_NULL_HANDLE ? -1 : pipe_find(program, pass, samples, blend, test, write);

    if (npipes > known && maker.count > 0) {
        maker.unforeseen++;
        fprintf(stderr, "[vulkan] not foreseen: program %d samples %d blend %d depth %d%d\n", program, samples, blend, test,
            write);
    }

    if (i < 0) {
        return VK_NULL_HANDLE;
    }
    if (SDL_GetAtomicInt(&pipes[i].state) != PIPE_MADE) {
        pipe_wait(i);
    }
    return pipes[i].pipeline;
}

/* ---- pipelines made ahead ------------------------------------------------------------------------------------- */

static int SDLCALL maker_main(void *arg) {
    (void)arg;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    SDL_LockMutex(maker.lock);
    while (!maker.quit) {
        int i;

        for (i = 0; i < npipes && SDL_GetAtomicInt(&pipes[i].state) != PIPE_WANTED; i++) {
        }
        if (i < npipes) {
            VkPipeline p;

            SDL_SetAtomicInt(&pipes[i].state, PIPE_MAKING);
            maker.making++;
            SDL_UnlockMutex(maker.lock);
            p = pipe_make(i);
            SDL_LockMutex(maker.lock);
            pipes[i].pipeline = p;
            SDL_SetAtomicInt(&pipes[i].state, PIPE_MADE);
            maker.making--;
            maker.ahead++;
            maker.unsaved++;
            SDL_BroadcastCondition(maker.made);
        } else if (maker.unsaved > 0 && maker.making == 0 && maker.cache_file[0] != 0) {
            /* all made: kept now, not at the end, which a game that is killed never sees */
            maker.unsaved = 0;
            maker.making++; /* (one thread writes at a time) */
            SDL_UnlockMutex(maker.lock);
            vkd_cache_save(maker.cache_file);
            SDL_LockMutex(maker.lock);
            maker.making--;
        } else {
            SDL_WaitCondition(maker.more, maker.lock);
        }
    }
    SDL_UnlockMutex(maker.lock);
    return 0;
}

/* everything drawn into a pass with a depth buffer: the pictures, and the scene in every blend and depth state */
static void want_drawing(VkFormat colour, int samples) {
    static const unsigned char depth[3][2] = { { 1, 1 }, { 1, 0 }, { 0, 0 } };
    VkRenderPass pass = vkd_render_pass(colour, vkd.depth_format, samples);
    int i, blend;

    if (pass == VK_NULL_HANDLE) {
        return;
    }
    samples = samples > 1 ? samples : 1;
    for (i = 0; i < 3; i++) {
        for (blend = RB_BLEND_OFF; blend <= RB_BLEND_SUB; blend++) {
            pipe_find(P_SCENE, pass, samples, blend, depth[i][0], depth[i][1]);
        }
    }
    pipe_find(P_IMAGE, pass, samples, RB_BLEND_OFF, 0, 0);
    pipe_find(P_IMAGE, pass, samples, BLEND_ALPHA, 0, 0);
    pipe_find(P_VRAM, pass, samples, RB_BLEND_OFF, 0, 0);
}

/* the 3D's: into the look pass's target and into the plain multisampled one */
static void want_3d(int samples) {
    samples = samples < 2 || vkd.max_samples < 2 ? 1 : samples > vkd.max_samples ? vkd.max_samples : samples;
    want_drawing(VK_FORMAT_A2B10G10R10_UNORM_PACK32, samples);
    pipe_find(P_AO_APPLY, vkd_render_pass(VK_FORMAT_A2B10G10R10_UNORM_PACK32, vkd.depth_format, samples), samples,
        BLEND_MULTIPLY, 0, 0);
    pipe_find(samples > 1 ? P_DEPTH_COPY_MS : P_DEPTH_COPY,
        vkd_render_pass(VK_FORMAT_R32_SFLOAT, VK_FORMAT_UNDEFINED, 1), 1, RB_BLEND_OFF, 0, 0);
    if (samples > 1) {
        want_drawing(VK_FORMAT_R8G8B8A8_UNORM, samples);
    }
}

/* the samples may have changed since (the F1 menu): what the first picture does not make itself, the threads do */
static void want_3d_again(int samples) {
    if (maker.count > 0) {
        want_3d(samples);
        SDL_BroadcastCondition(maker.more);
    }
}

static void vk_prepare(int samples, const char *cache_file) {
    static const unsigned char small[] = { P_AO_DEPTH, P_AO_DOWN, P_AO, P_AO_BLUR };
    VkRenderPass target, plain, window = vkw_render_pass();
    size_t kept = 0;
    int i, n = SDL_GetNumLogicalCPUCores() - 2;

    if (!ready || maker.count > 0) {
        return;
    }
    snprintf(maker.cache_file, sizeof maker.cache_file, "%s", cache_file != NULL ? cache_file : "");
    if (maker.cache_file[0] != 0) {
        kept = vkd_cache_load(maker.cache_file);
    }
    /* in the order the game comes to them: the window and the movies, the world, the menus */
    target = vkd_render_pass(VK_FORMAT_R8G8B8A8_UNORM, vkd.depth_format, 1);
    plain = vkd_render_pass(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_UNDEFINED, 1);
    pipe_find(P_IMAGE, window, 1, RB_BLEND_OFF, 0, 0);
    pipe_find(P_VRAM, target, 1, RB_BLEND_OFF, 0, 0);
    pipe_find(P_LOOK, target, 1, RB_BLEND_OFF, 0, 0);
    want_drawing(VK_FORMAT_R8G8B8A8_UNORM, 1);
    want_3d(samples);
    pipe_find(P_CRT, window, 1, RB_BLEND_OFF, 0, 0);
    for (i = 0; i < (int)sizeof small; i++) {
        pipe_find(small[i], plain, 1, RB_BLEND_OFF, 0, 0);
    }
    n = n < 1 ? 1 : n > MAKERS_MAX ? MAKERS_MAX : n;
    for (i = 0; i < n; i++) {
        SDL_Thread *t = SDL_CreateThread(maker_main, "vulkan pipelines", NULL);

        if (t != NULL) {
            maker.threads[maker.count++] = t;
        }
    }
    fprintf(stderr, "[vulkan] %d pipelines to make ahead on %d threads, %u KB kept from an earlier run\n", npipes,
        maker.count, (unsigned int)(kept / 1024));
}

static void makers_stop(void) {
    int i;

    if (maker.lock == NULL) {
        return;
    }
    SDL_LockMutex(maker.lock);
    maker.quit = 1;
    SDL_BroadcastCondition(maker.more);
    SDL_UnlockMutex(maker.lock);
    for (i = 0; i < maker.count; i++) {
        SDL_WaitThread(maker.threads[i], NULL);
    }
    if (maker.unsaved > 0 && maker.cache_file[0] != 0) {
        vkd_cache_save(maker.cache_file);
    }
    if (npipes > 0) {
        fprintf(stderr, "[vulkan] pipelines: %d, %d made ahead, %d not foreseen; pictures waited for %d (%.0f ms in all, %.0f at "
                        "most)\n",
            npipes, maker.ahead, maker.unforeseen, maker.waits, maker.wait_ms, maker.wait_max_ms);
    }
    SDL_DestroyCondition(maker.more);
    SDL_DestroyCondition(maker.made);
    SDL_DestroyMutex(maker.lock);
    memset(&maker, 0, sizeof maker);
}

/* ---- drawing helpers ------------------------------------------------------------------------------------------ */

/* binds the images (NULL: the dummy) the shaders read at bindings 1 and 2, the VRAM `v` at binding 0 and, unless NULL,
 * the scene's uniform block at binding 3. Every image must already be in the sampled layout (sampled()) */
static int bind_set(const VkdImage *v, const VkdImage *a, VkSampler sa, const VkdImage *b, VkSampler sb,
    const VkDescriptorBufferInfo *seam) {
    VkDescriptorSet set = vkd_descriptor_set(set_layout);
    VkDescriptorImageInfo img[3];
    VkWriteDescriptorSet write[4];
    int i;

    if (set == VK_NULL_HANDLE) {
        return -1;
    }
    img[0].sampler = nearest;
    img[0].imageView = v->view;
    img[1].sampler = sa;
    img[1].imageView = a != NULL ? a->view : dummy.view;
    img[2].sampler = sb;
    img[2].imageView = b != NULL ? b->view : dummy.view;
    memset(write, 0, sizeof write);
    for (i = 0; i < 3; i++) {
        img[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write[i].dstSet = set;
        write[i].dstBinding = (uint32_t)i;
        write[i].descriptorCount = 1;
        write[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write[i].pImageInfo = &img[i];
    }
    if (seam != NULL) {
        write[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write[3].dstSet = set;
        write[3].dstBinding = 3;
        write[3].descriptorCount = 1;
        write[3].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write[3].pBufferInfo = seam;
    }
    vkUpdateDescriptorSets(vkd.device, seam != NULL ? 4 : 3, write, 0, NULL);
    vkCmdBindDescriptorSets(vkd_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &set, 0, NULL);
    return 0;
}

static int bind_images(const VkdImage *a, VkSampler sa, const VkdImage *b, VkSampler sb) {
    return bind_set(&vram, a, sa, b, sb, NULL);
}

/* the image into the layout the shaders read it in (before the pass that reads it is opened) */
static void sampled(VkdImage *im) {
    vkd_image_layout(im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

static void set_rect(int x, int y, int w, int h) {
    VkViewport vp;
    VkRect2D sc;

    vp.x = (float)x;
    vp.y = (float)y;
    vp.width = (float)w;
    vp.height = (float)h;
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    /* the scissor: the viewport inside the attachment (a scissor may not start left of or above it) */
    sc.offset.x = x > 0 ? x : 0;
    sc.offset.y = y > 0 ? y : 0;
    sc.extent.width = (uint32_t)(x + w > sc.offset.x ? x + w - sc.offset.x : 0);
    sc.extent.height = (uint32_t)(y + h > sc.offset.y ? y + h - sc.offset.y : 0);
    vkCmdSetViewport(vkd_cmd(), 0, 1, &vp);
    vkCmdSetScissor(vkd_cmd(), 0, 1, &sc);
}

/* the view: the bound target's columns view_x .. + view_w (w 0: all of it), as GL's apply_view */
static void set_view_rect(void) {
    const Target *t = &targets[bound];

    if (view_w > 0) {
        set_rect(view_x, 0, view_w, t->color.h);
    } else {
        set_rect(0, 0, t->color.w, t->color.h);
    }
}

/* clears the open pass's attachments over (x, y, w, h): the colour to rgb unless NULL, the depth to 1 when `depth` */
static void clear_rect(int x, int y, int w, int h, const float rgb[3], int depth) {
    VkClearAttachment c[2];
    VkClearRect r;
    uint32_t n = 0;

    memset(c, 0, sizeof c);
    if (rgb != NULL) {
        c[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        c[n].clearValue.color.float32[0] = rgb[0];
        c[n].clearValue.color.float32[1] = rgb[1];
        c[n].clearValue.color.float32[2] = rgb[2];
        c[n].clearValue.color.float32[3] = 1.0f;
        n++;
    }
    if (depth) {
        c[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        c[n].clearValue.depthStencil.depth = 1.0f;
        n++;
    }
    if (n == 0 || w <= 0 || h <= 0) {
        return;
    }
    memset(&r, 0, sizeof r);
    r.rect.offset.x = x;
    r.rect.offset.y = y;
    r.rect.extent.width = (uint32_t)w;
    r.rect.extent.height = (uint32_t)h;
    r.layerCount = 1;
    vkCmdClearAttachments(vkd_cmd(), n, c, 1, &r);
}

static void clear_view(const float rgb[3], int depth) {
    const Target *t = &targets[bound];

    if (view_w > 0) {
        clear_rect(view_x, 0, view_w, t->color.h, rgb, depth);
    } else {
        clear_rect(0, 0, t->color.w, t->color.h, rgb, depth);
    }
}

/* opens the pass of where drawing goes (dest), drawing into the bound target's size; 0: open */
static int open_dest(void) {
    const Target *t;

    if (bound < 0) {
        return -1;
    }
    t = &targets[bound];
    switch (dest) {
    case DEST_TARGET:
        return vkd_pass_begin(vkd_render_pass(t->color.format, t->depth.format, 1), t->fb, &targets[bound].color,
            &targets[bound].depth, t->color.w, t->color.h);
    case DEST_MS:
        return vkd_pass_begin(vkd_render_pass(ms.color.format, ms.depth.format, ms.samples), ms.fb, &ms.color,
            &ms.depth, t->color.w, t->color.h);
    case DEST_LOOK:
        return vkd_pass_begin(vkd_render_pass(lk.color.format, lk.depth.format, lk.samples), lk.fb, &lk.color,
            &lk.depth, t->color.w, t->color.h);
    default:
        return -1;
    }
}

static int dest_samples(void) {
    return dest == DEST_MS ? ms.samples : dest == DEST_LOOK ? lk.samples : 1;
}

/* a full-screen pass: the program over the viewport set, its push constants */
static void draw_quad(int program, int samples, int blend, const QuadPush *push) {
    VkPipeline p = pipeline(program, samples, blend, 0, 0);

    if (p == VK_NULL_HANDLE) {
        return;
    }
    vkCmdBindPipeline(vkd_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdPushConstants(vkd_cmd(), pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
        sizeof *push, push);
    vkCmdDraw(vkd_cmd(), 4, 1, 0, 0);
}

static void quad_push(QuadPush *q) {
    memset(q, 0, sizeof *q);
    q->rect[0] = -1.0f;
    q->rect[1] = -1.0f;
    q->rect[2] = 1.0f;
    q->rect[3] = 1.0f;
}

/* the image over the viewport set (the open pass), filtered by `sampler` */
static void draw_image(VkdImage *im, VkSampler sampler, int samples, int blend) {
    QuadPush q;

    quad_push(&q);
    q.i[0] = 1;
    if (bind_images(im, sampler, NULL, nearest) == 0) {
        draw_quad(P_IMAGE, samples, blend, &q);
    }
}

/* copies RGBA8 rows (top row first) into the image, made again when its size differs */
static int upload_rgba(VkdImage *im, const unsigned char *rgba, int w, int h) {
    VkBuffer buffer;
    VkDeviceSize offset;
    VkBufferImageCopy region;
    void *px;

    if (im->image == VK_NULL_HANDLE || im->w != w || im->h != h) {
        if (im->image != VK_NULL_HANDLE) {
            vkd_finish(); /* (the old one may still be read) */
            vkd_image_destroy(im);
        }
        if (vkd_image_create(im, VK_FORMAT_R8G8B8A8_UNORM, w, h, 1,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0) {
            return -1;
        }
    }
    px = vkd_scratch((size_t)w * (size_t)h * 4, 16, &buffer, &offset);
    if (px == NULL) {
        return -1;
    }
    memcpy(px, rgba, (size_t)w * (size_t)h * 4);
    vkd_image_layout(im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    memset(&region, 0, sizeof region);
    region.bufferOffset = offset;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = (uint32_t)w;
    region.imageExtent.height = (uint32_t)h;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(vkd_cmd(), buffer, im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    return 0;
}

/* ---- init ----------------------------------------------------------------------------------------------------- */

static int make_layouts(void) {
    VkDescriptorSetLayoutBinding b[4];
    VkDescriptorSetLayoutCreateInfo set;
    VkPushConstantRange push = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ScenePush) };
    VkPipelineLayoutCreateInfo layout;
    int i;

    memset(b, 0, sizeof b);
    for (i = 0; i < 4; i++) {
        b[i].binding = (uint32_t)i;
        b[i].descriptorType = i < 3 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    memset(&set, 0, sizeof set);
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.bindingCount = 4;
    set.pBindings = b;
    if (vkd_check(vkCreateDescriptorSetLayout(vkd.device, &set, NULL, &set_layout), "descriptor set layout") != 0) {
        return -1;
    }
    memset(&layout, 0, sizeof layout);
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &set_layout;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    return vkd_check(vkCreatePipelineLayout(vkd.device, &layout, NULL, &pipeline_layout), "pipeline layout");
}

static int make_modules(void) {
    int p, s;

    for (p = 0; p < P_COUNT; p++) {
        for (s = 0; s < 2; s++) {
            VkShaderModuleCreateInfo info;

            memset(&info, 0, sizeof info);
            info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            info.codeSize = s == 0 ? program_code[p].vs_size : program_code[p].fs_size;
            info.pCode = s == 0 ? program_code[p].vs : program_code[p].fs;
            uint32_t *cold = NULL;

            if (getenv("ST_VK_COLD") != NULL) {
                /* (tests, docs/VULKAN.md) modules the driver has not cached, as on a player's first run: the generator
                 * word and the id bound changed by the number given, 0: another every run */
                cold = malloc(info.codeSize);
                memcpy(cold, info.pCode, info.codeSize);
                cold[2] = (uint32_t)strtoul(getenv("ST_VK_COLD"), NULL, 10);
                cold[2] = cold[2] != 0 ? cold[2] : (uint32_t)(SDL_GetPerformanceCounter() / 1000);
                cold[3] += 1 + cold[2] % 997;
                info.pCode = cold;
            }
            if (vkd_check(vkCreateShaderModule(vkd.device, &info, NULL, &modules[p][s]), "shader module") != 0) {
                return -1;
            }
            free(cold);
        }
    }
    return 0;
}

static int make_sampler(VkFilter filter, VkSampler *out) {
    VkSamplerCreateInfo info;

    memset(&info, 0, sizeof info);
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = filter;
    info.minFilter = filter;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.maxLod = 0.0f;
    return vkd_check(vkCreateSampler(vkd.device, &info, NULL, out), "sampler");
}

static void vk_shutdown(void);
static void upload_words(VkdImage *im, const unsigned short *v, const VramRect *rects, int n, int down);

static int vk_init(int es) {
    static const unsigned char black[4] = { 0, 0, 0, 255 };
    VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };
    const int rows = VRAM_STORE_H + (vram_added != NULL ? VRAM_ADDED_H : 0);
    int bank;

    (void)es;
    if (vkd.device == VK_NULL_HANDLE) {
        fprintf(stderr, "[vulkan] the backend starts after render_vk_open\n");
        return -1;
    }
    maker.lock = SDL_CreateMutex();
    maker.more = SDL_CreateCondition();
    maker.made = SDL_CreateCondition();
    if (maker.lock == NULL || maker.more == NULL || maker.made == NULL || make_layouts() != 0 || make_modules() != 0 || make_sampler(VK_FILTER_NEAREST, &nearest) != 0 ||
            make_sampler(VK_FILTER_LINEAR, &linear) != 0 ||
            vkd_image_create(&vram, VK_FORMAT_R16_UINT, VRAM_STORE_W, rows, 1,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0 ||
            vkd_image_create(&scene_vram, VK_FORMAT_R16_UINT, VRAM_STORE_W, rows, 1,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0 ||
            upload_rgba(&dummy, black, 1, 1) != 0) {
        vk_shutdown();
        return -1;
    }
    ready = 1;
    upload_words(&vram, vram_store, &all, 1, 0);
    for (bank = 0; vram_added != NULL && bank < VRAM_ADDED_BANKS; bank++) {
        const unsigned short *words = vram_added + (size_t)bank * VRAM_STORE_W * VRAM_STORE_H;

        upload_words(&vram, words, &all, 1, VRAM_STORE_H * (1 + bank));
        upload_words(&scene_vram, words, &all, 1, VRAM_STORE_H * (1 + bank));
    }
    sampled(&dummy);
    vkd_finish();
    return 0;
}

static void target_release(Target *t) {
    if (t->fb != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(vkd.device, t->fb, NULL);
    }
    vkd_image_destroy(&t->color);
    vkd_image_destroy(&t->depth);
    memset(t, 0, sizeof *t);
}

static void release_fb(VkFramebuffer *fb) {
    if (*fb != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(vkd.device, *fb, NULL);
        *fb = VK_NULL_HANDLE;
    }
}

static void ms_release(void) {
    release_fb(&ms.fb);
    vkd_image_destroy(&ms.color);
    vkd_image_destroy(&ms.depth);
}

static void look_release(void) {
    int i;

    release_fb(&lk.fb);
    release_fb(&lk.dfb);
    release_fb(&lk.afb);
    release_fb(&lk.bfb);
    for (i = 0; i < RENDER_AO_LEVELS; i++) {
        release_fb(&lk.zfb[i]);
    }
    vkd_image_destroy(&lk.color);
    vkd_image_destroy(&lk.depth);
    vkd_image_destroy(&lk.rtex);
    vkd_image_destroy(&lk.dcopy);
    vkd_image_destroy(&lk.atex);
    vkd_image_destroy(&lk.btex);
    /* the levels' views before the image (level 0's) */
    vkd_image_destroy(&lk.zall);
    for (i = RENDER_AO_LEVELS - 1; i >= 0; i--) {
        vkd_image_destroy(&lk.z[i]);
    }
}

static void vk_shutdown(void) {
    int i;

    if (vkd.device == VK_NULL_HANDLE) {
        return;
    }
    makers_stop();
    vkd_finish();
    vkDeviceWaitIdle(vkd.device);
    for (i = 0; i < npipes; i++) {
        vkDestroyPipeline(vkd.device, pipes[i].pipeline, NULL);
    }
    npipes = 0;
    for (i = 0; i < RENDER_TARGETS; i++) {
        target_release(&targets[i]);
    }
    ms_release();
    look_release();
    memset(&ms, 0, sizeof ms);
    memset(&lk, 0, sizeof lk);
    vkd_image_destroy(&vram);
    vkd_image_destroy(&scene_vram);
    vkd_image_destroy(&dummy);
    for (i = 0; i < RENDER_OVERLAYS; i++) {
        vkd_image_destroy(&overlays[i]);
    }
    vkd_image_destroy(&oracle);
    for (i = 0; i < P_COUNT; i++) {
        if (modules[i][0] != VK_NULL_HANDLE) {
            vkDestroyShaderModule(vkd.device, modules[i][0], NULL);
        }
        if (modules[i][1] != VK_NULL_HANDLE) {
            vkDestroyShaderModule(vkd.device, modules[i][1], NULL);
        }
    }
    memset(modules, 0, sizeof modules);
    if (nearest != VK_NULL_HANDLE) {
        vkDestroySampler(vkd.device, nearest, NULL);
    }
    if (linear != VK_NULL_HANDLE) {
        vkDestroySampler(vkd.device, linear, NULL);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(vkd.device, pipeline_layout, NULL);
    }
    if (set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(vkd.device, set_layout, NULL);
    }
    nearest = linear = VK_NULL_HANDLE;
    pipeline_layout = VK_NULL_HANDLE;
    set_layout = VK_NULL_HANDLE;
    bound = -1;
    dest = DEST_NONE;
    ready = 0;
}

/* ---- the VRAM ------------------------------------------------------------------------------------------------- */

/* `down`: rows from the image's top to the half `v` is */
static void upload_words(VkdImage *im, const unsigned short *v, const VramRect *rects, int n, int down) {
    VkBufferImageCopy regions[64];
    size_t bytes = 0;
    int i, k = 0;
    VkBuffer buffer;
    VkDeviceSize offset;
    unsigned char *px;

    if (!ready || n <= 0) {
        return;
    }
    for (i = 0; i < n; i++) {
        bytes += (size_t)rects[i].w * (size_t)rects[i].h * 2 + 16;
    }
    px = vkd_scratch(bytes, 16, &buffer, &offset);
    if (px == NULL) {
        return;
    }
    vkd_image_layout(im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkd_pass_end(); /* (an image already there needs no change of layout, which would have ended it) */
    bytes = 0;
    for (i = 0; i < n; i++) {
        const VramRect *r = &rects[i];
        int y;

        if (r->x < 0 || r->y < 0 || r->w <= 0 || r->h <= 0 || r->x + r->w > VRAM_STORE_W || r->y + r->h > VRAM_STORE_H) {
            continue;
        }
        for (y = 0; y < r->h; y++) {
            memcpy(px + bytes + (size_t)y * (size_t)r->w * 2, v + (size_t)(r->y + y) * VRAM_STORE_W + (size_t)r->x,
                (size_t)r->w * 2);
        }
        memset(&regions[k], 0, sizeof regions[k]);
        regions[k].bufferOffset = offset + bytes;
        regions[k].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        regions[k].imageSubresource.layerCount = 1;
        regions[k].imageOffset.x = r->x;
        regions[k].imageOffset.y = r->y + down;
        regions[k].imageExtent.width = (uint32_t)r->w;
        regions[k].imageExtent.height = (uint32_t)r->h;
        regions[k].imageExtent.depth = 1;
        bytes += ((size_t)r->w * (size_t)r->h * 2 + 15) / 16 * 16;
        if (++k == 64) {
            vkCmdCopyBufferToImage(vkd_cmd(), buffer, im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)k,
                regions);
            k = 0;
        }
    }
    if (k > 0) {
        vkCmdCopyBufferToImage(vkd_cmd(), buffer, im->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)k,
            regions);
    }
}

static void vk_upload_vram(const unsigned short *v, const VramRect *rects, int n) {
    upload_words(&vram, v, rects, n, 0);
}

static void vk_scene_vram(const unsigned short *v) {
    VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };

    upload_words(&scene_vram, v, &all, 1, 0);
}

/* ---- targets -------------------------------------------------------------------------------------------------- */

static int target_alloc(Target *t, int w, int h) {
    VkRenderPass pass;

    if (t->color.image != VK_NULL_HANDLE) {
        vkd_finish(); /* (the old one may still be drawn or read) */
        target_release(t);
    }
    pass = vkd_render_pass(VK_FORMAT_R8G8B8A8_UNORM, vkd.depth_format, 1);
    if (vkd_image_create(&t->color, VK_FORMAT_R8G8B8A8_UNORM, w, h, 1,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0 ||
            vkd_image_create(&t->depth, vkd.depth_format, w, h, 1, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0 ||
            (t->fb = vkd_framebuffer(pass, &t->color, &t->depth)) == VK_NULL_HANDLE) {
        fprintf(stderr, "[vulkan] render target %dx%d not made\n", w, h);
        target_release(t);
        return -1;
    }
    return 0;
}

static int vk_begin(int slot, int w, int h, const float clear_rgb[3]) {
    static const float black[3] = { 0.0f, 0.0f, 0.0f };
    Target *t;
    int fresh;

    if (!ready || slot < 0 || slot >= RENDER_TARGETS || w <= 0 || h <= 0) {
        return -1;
    }
    t = &targets[slot];
    fresh = t->color.image == VK_NULL_HANDLE || t->color.w != w || t->color.h != h;
    if (fresh && target_alloc(t, w, h) != 0) {
        return -1;
    }
    bound = slot;
    dest = DEST_TARGET;
    ms.on = 0;
    view_x = 0;
    view_w = 0;
    if (open_dest() != 0) {
        return -1;
    }
    clear_rect(0, 0, w, h, clear_rgb != NULL ? clear_rgb : fresh ? black : NULL, 1);
    return 0;
}

static void vk_clear_depth(void) {
    if (!ready || open_dest() != 0) {
        return;
    }
    clear_view(NULL, 1);
}

static void vk_view(int x, int w, const float clear_rgb[3]) {
    if (!ready || bound < 0) {
        return;
    }
    if (w > 0 && (x < 0 || x + w > targets[bound].color.w)) {
        x = 0;
        w = targets[bound].color.w;
    }
    view_x = w > 0 ? x : 0;
    view_w = w > 0 ? w : 0;
    if (clear_rgb != NULL && open_dest() == 0) {
        clear_view(clear_rgb, 0);
    }
}

static void vk_blit(int src) {
    Target *s;

    if (!ready || bound < 0 || src < 0 || src >= RENDER_TARGETS || src == bound ||
            targets[src].color.image == VK_NULL_HANDLE) {
        return;
    }
    s = &targets[src];
    sampled(&s->color);
    if (open_dest() != 0) {
        return;
    }
    set_view_rect();
    draw_image(&s->color,
        render_blit_exact(s->color.w, s->color.h, targets[bound].color.w, targets[bound].color.h) ? nearest : linear,
        dest_samples(), RB_BLEND_OFF);
}

static void vk_overlay(int layer, const unsigned char *rgba, int w, int h, float x, float width) {
    VkdImage *image;
    float columns;
    QuadPush q;

    if (!ready || bound < 0 || layer < 0 || layer >= RENDER_OVERLAYS || rgba == NULL || w <= 0 || h <= 0) {
        return;
    }
    image = &overlays[layer];
    columns = (float)targets[bound].color.w;
    if (upload_rgba(image, rgba, w, h) != 0) {
        return;
    }
    sampled(image);
    if (open_dest() != 0) {
        return;
    }
    set_view_rect();
    quad_push(&q);
    q.i[0] = 1;
    q.rect[0] = 2.0f * x / columns - 1.0f;
    q.rect[2] = 2.0f * (x + width) / columns - 1.0f;
    if (bind_images(image, nearest, NULL, nearest) == 0) {
        draw_quad(P_IMAGE, dest_samples(), BLEND_ALPHA, &q);
    }
}

static void vk_vram_rect(int x, int y, int w, int h, int flags) {
    QuadPush q;

    if (!ready || bound < 0 || w <= 0 || h <= 0) {
        return;
    }
    sampled(&vram);
    if (open_dest() != 0) {
        return;
    }
    set_view_rect();
    quad_push(&q);
    q.a[0] = (float)x;
    q.a[1] = (float)y;
    q.a[2] = (float)w;
    q.a[3] = (float)h;
    q.b[0] = (float)(view_w > 0 ? view_w : targets[bound].color.w) / (float)w;
    q.b[1] = (float)targets[bound].color.h / (float)h;
    q.i[0] = flags & (R_VRAM_RECT_24 | R_VRAM_RECT_BILINEAR | R_VRAM_RECT_SHARP);
    if (bind_images(NULL, nearest, NULL, nearest) == 0) {
        draw_quad(P_VRAM, dest_samples(), RB_BLEND_OFF, &q);
    }
}

/* the picture so far (the bound target's) as the base of a target the 3D is drawn into (ms_begin, look_begin): its
 * pass is open, drawn over the whole target */
static void draw_base(VkdImage *base) {
    set_rect(0, 0, targets[bound].color.w, targets[bound].color.h);
    draw_image(base, nearest, dest_samples(), RB_BLEND_OFF);
}

/* starts drawing into `to` (DEST_MS or DEST_LOOK): cleared to clear_rgb, or (NULL) the picture so far as its base;
 * its depth cleared. The bound target's colour is read first, outside the pass */
static int begin_3d(int to, const float clear_rgb[3]) {
    const Target *t = &targets[bound];

    if (clear_rgb == NULL) {
        sampled(&targets[bound].color);
    }
    dest = to;
    if (open_dest() != 0) {
        dest = DEST_TARGET;
        return -1;
    }
    clear_rect(0, 0, t->color.w, t->color.h, clear_rgb, 1);
    if (clear_rgb == NULL) {
        draw_base(&targets[bound].color);
    }
    return 0;
}

static int ms_alloc(int w, int h, int samples) {
    VkRenderPass pass = vkd_render_pass(VK_FORMAT_R8G8B8A8_UNORM, vkd.depth_format, samples);

    if (ms.color.image != VK_NULL_HANDLE) {
        vkd_finish();
        ms_release();
    }
    if (vkd_image_create(&ms.color, VK_FORMAT_R8G8B8A8_UNORM, w, h, samples,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0 ||
            vkd_image_create(&ms.depth, vkd.depth_format, w, h, samples, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0 ||
            (ms.fb = vkd_framebuffer(pass, &ms.color, &ms.depth)) == VK_NULL_HANDLE) {
        ms_release();
        return -1;
    }
    ms.samples = samples;
    want_3d_again(samples);
    return 0;
}

static int vk_ms_begin(int samples, const float clear_rgb[3]) {
    const Target *t;

    if (!ready || bound < 0 || ms.broken || samples < 2 || vkd.max_samples < 2) {
        return -1;
    }
    t = &targets[bound];
    samples = samples > vkd.max_samples ? vkd.max_samples : samples;
    if (ms.color.image == VK_NULL_HANDLE || ms.color.w < t->color.w || ms.color.h < t->color.h || ms.samples != samples) {
        int w = ms.color.w > t->color.w ? ms.color.w : t->color.w, h = ms.color.h > t->color.h ? ms.color.h : t->color.h;

        if (ms_alloc(w, h, samples) != 0) {
            fprintf(stderr, "[vulkan] %dx MSAA target %dx%d not made: MSAA off\n", samples, w, h);
            ms.broken = 1;
            return -1;
        }
    }
    if (begin_3d(DEST_MS, clear_rgb) != 0) {
        return -1;
    }
    ms.on = 1;
    return 0;
}

/* the multisampled (or 10-bit) colour resolved into `to`: its first w x h pixels */
static void resolve_into(VkdImage *from, VkdImage *to, int w, int h) {
    VkImageResolve r;
    VkImageCopy c;

    vkd_image_layout(from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    vkd_image_layout(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (from->samples > 1) {
        memset(&r, 0, sizeof r);
        r.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        r.srcSubresource.layerCount = 1;
        r.dstSubresource = r.srcSubresource;
        r.extent.width = (uint32_t)w;
        r.extent.height = (uint32_t)h;
        r.extent.depth = 1;
        vkCmdResolveImage(vkd_cmd(), from->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    } else {
        memset(&c, 0, sizeof c);
        c.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        c.srcSubresource.layerCount = 1;
        c.dstSubresource = c.srcSubresource;
        c.extent.width = (uint32_t)w;
        c.extent.height = (uint32_t)h;
        c.extent.depth = 1;
        vkCmdCopyImage(vkd_cmd(), from->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    }
}

static void vk_ms_resolve(void) {
    if (!ready || bound < 0 || !ms.on) {
        return;
    }
    ms.on = 0;
    resolve_into(&ms.color, &targets[bound].color, targets[bound].color.w, targets[bound].color.h);
    dest = DEST_TARGET;
}

/* ---- lighting: the look pass (docs/M2_LIGHTING.md) ------------------------------------------------------------ */

static int look_alloc(int w, int h, int samples) {
    VkRenderPass pass = vkd_render_pass(VK_FORMAT_A2B10G10R10_UNORM_PACK32, vkd.depth_format, samples);
    VkRenderPass dpass = vkd_render_pass(VK_FORMAT_R32_SFLOAT, VK_FORMAT_UNDEFINED, 1);
    VkRenderPass apass = vkd_render_pass(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_UNDEFINED, 1);
    int i;

    if (lk.color.image != VK_NULL_HANDLE) {
        vkd_finish();
        look_release();
    }
    if (vkd_image_create(&lk.color, VK_FORMAT_A2B10G10R10_UNORM_PACK32, w, h, samples,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0 ||
            vkd_image_create(&lk.depth, vkd.depth_format, w, h, samples,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) != 0 ||
            vkd_image_create(&lk.rtex, VK_FORMAT_A2B10G10R10_UNORM_PACK32, w, h, 1,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0 ||
            vkd_image_create(&lk.dcopy, VK_FORMAT_R32_SFLOAT, w, h, 1,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) != 0 ||
            vkd_image_create(&lk.atex, VK_FORMAT_R8G8B8A8_UNORM, w, h, 1,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) != 0 ||
            vkd_image_create(&lk.btex, VK_FORMAT_R8G8B8A8_UNORM, w, h, 1,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) != 0 ||
            vkd_image_create_levels(lk.z, RENDER_AO_LEVELS, &lk.zall, VK_FORMAT_R8G8B8A8_UNORM, w, h,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) != 0 ||
            (lk.fb = vkd_framebuffer(pass, &lk.color, &lk.depth)) == VK_NULL_HANDLE ||
            (lk.dfb = vkd_framebuffer(dpass, &lk.dcopy, NULL)) == VK_NULL_HANDLE ||
            (lk.afb = vkd_framebuffer(apass, &lk.atex, NULL)) == VK_NULL_HANDLE ||
            (lk.bfb = vkd_framebuffer(apass, &lk.btex, NULL)) == VK_NULL_HANDLE) {
        look_release();
        return -1;
    }
    for (i = 0; i < RENDER_AO_LEVELS; i++) {
        if ((lk.zfb[i] = vkd_framebuffer(apass, &lk.z[i], NULL)) == VK_NULL_HANDLE) {
            look_release();
            return -1;
        }
    }
    lk.samples = samples;
    want_3d_again(samples);
    return 0;
}

static int vk_look_begin(int samples, const float clear_rgb[3]) {
    const Target *t;

    if (!ready || bound < 0 || lk.broken) {
        return -1;
    }
    t = &targets[bound];
    samples = samples < 2 || vkd.max_samples < 2 ? 1 : samples > vkd.max_samples ? vkd.max_samples : samples;
    if (lk.color.image == VK_NULL_HANDLE || lk.color.w < t->color.w || lk.color.h < t->color.h || lk.samples != samples) {
        int w = lk.color.w > t->color.w ? lk.color.w : t->color.w, h = lk.color.h > t->color.h ? lk.color.h : t->color.h;

        if (look_alloc(w, h, samples) != 0) {
            fprintf(stderr, "[vulkan] the lighting target %dx%d (%d samples) not made: dither, darkness, occlusion off\n",
                w, h, samples);
            lk.broken = 1;
            return -1;
        }
    }
    if (begin_3d(DEST_LOOK, clear_rgb) != 0) {
        return -1;
    }
    lk.on = 1;
    return 0;
}

/* a pass drawing into the w x h corner of an RGBA8 image (the occlusion's), its push constants cleared */
static int ao_pass(VkFramebuffer fb, VkdImage *im, int w, int h, QuadPush *q) {
    if (vkd_pass_begin(vkd_render_pass(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_UNDEFINED, 1), fb, im, NULL, w, h) != 0) {
        return -1;
    }
    set_rect(0, 0, w, h);
    quad_push(q);
    return 0;
}

static void vk_look_scene(const RUniforms *u) {
    const Target *t;
    QuadPush q;
    int div, aw, ah, sw, sh, i;

    if (!ready || bound < 0 || !lk.on || u->look.ssao <= 0.0f) {
        return;
    }
    t = &targets[bound];
    /* the scene's depth, one sample, into a colour target */
    sampled(&lk.depth);
    if (vkd_pass_begin(vkd_render_pass(VK_FORMAT_R32_SFLOAT, VK_FORMAT_UNDEFINED, 1), lk.dfb, &lk.dcopy, NULL,
            t->color.w, t->color.h) != 0) {
        return;
    }
    set_rect(0, 0, t->color.w, t->color.h);
    quad_push(&q);
    if (bind_images(&lk.depth, nearest, NULL, nearest) == 0) {
        draw_quad(lk.samples > 1 ? P_DEPTH_COPY_MS : P_DEPTH_COPY, 1, RB_BLEND_OFF, &q);
    }
    /* the distances at 1/div the size */
    div = render_ao_div(t->color.h);
    aw = (t->color.w + div - 1) / div;
    ah = (t->color.h + div - 1) / div;
    sampled(&lk.dcopy);
    if (ao_pass(lk.zfb[0], &lk.z[0], aw, ah, &q) != 0) {
        return;
    }
    q.c[0] = u->near_z;
    q.c[1] = u->far_z;
    q.i[0] = div;
    q.i[1] = t->color.w - 1;
    q.i[2] = t->color.h - 1;
    q.i[3] = ah;
    if (bind_images(&lk.dcopy, nearest, NULL, nearest) == 0) {
        draw_quad(P_AO_DEPTH, 1, RB_BLEND_OFF, &q);
    }
    /* and at each smaller size, from the last */
    sw = aw;
    sh = ah;
    for (i = 1; i < RENDER_AO_LEVELS; i++) {
        int nw = sw / 2 > 1 ? sw / 2 : 1, nh = sh / 2 > 1 ? sh / 2 : 1;

        sampled(&lk.z[i - 1]);
        if (ao_pass(lk.zfb[i], &lk.z[i], nw, nh, &q) != 0) {
            return;
        }
        q.i[0] = sw - 1;
        q.i[1] = sh - 1;
        q.i[2] = nh;
        if (bind_images(&lk.z[i - 1], nearest, NULL, nearest) == 0) {
            draw_quad(P_AO_DOWN, 1, RB_BLEND_OFF, &q);
        }
        sw = nw;
        sh = nh;
    }
    sampled(&lk.z[RENDER_AO_LEVELS - 1]);
    /* the occlusion, every level read through zall (each level is in the sampled layout now) */
    if (ao_pass(lk.afb, &lk.atex, aw, ah, &q) != 0) {
        return;
    }
    q.a[0] = u->proj.h;
    q.a[1] = u->proj.ofs_x;
    q.a[2] = u->proj.ofs_y;
    q.a[3] = u->wide > 1.0f ? u->wide : 1.0f;
    q.b[0] = u->screen_w;
    q.b[1] = u->screen_h;
    q.b[2] = (float)t->color.w;
    q.b[3] = (float)t->color.h;
    q.c[0] = u->near_z;
    q.c[1] = u->far_z;
    q.c[2] = 1000.0f;
    q.i[0] = div;
    q.i[1] = aw;
    q.i[2] = ah;
    q.i[3] = RENDER_AO_LEVELS;
    if (bind_images(&lk.zall, nearest, NULL, nearest) == 0) {
        draw_quad(P_AO, 1, RB_BLEND_OFF, &q);
    }
    /* blurred along its rows */
    sampled(&lk.atex);
    if (ao_pass(lk.bfb, &lk.btex, aw, ah, &q) != 0) {
        return;
    }
    q.i[0] = aw - 1;
    q.i[1] = ah - 1;
    if (bind_images(&lk.atex, nearest, NULL, nearest) == 0) {
        draw_quad(P_AO_BLUR, 1, RB_BLEND_OFF, &q);
    }
    /* down its columns, and multiplied into the scene */
    sampled(&lk.btex);
    if (open_dest() != 0) {
        return;
    }
    set_view_rect();
    quad_push(&q);
    q.a[0] = u->near_z;
    q.a[1] = u->far_z;
    q.a[2] = u->look.ssao;
    q.a[3] = (float)t->color.h;
    q.i[0] = aw - 1;
    q.i[1] = ah - 1;
    q.i[2] = div;
    q.i[3] = ah;
    if (bind_images(&lk.dcopy, nearest, &lk.btex, nearest) == 0) {
        draw_quad(P_AO_APPLY, lk.samples, BLEND_MULTIPLY, &q);
    }
}

static void vk_look_resolve(const RUniforms *u) {
    const Target *t;
    QuadPush q;

    if (!ready || bound < 0 || !lk.on) {
        return;
    }
    t = &targets[bound];
    lk.on = 0;
    resolve_into(&lk.color, &lk.rtex, t->color.w, t->color.h);
    dest = DEST_TARGET;
    sampled(&lk.rtex);
    sampled(&lk.atex);
    if (open_dest() != 0) {
        return;
    }
    set_view_rect();
    quad_push(&q);
    q.a[0] = u->look.darkness;
    q.a[1] = u->look.vignette;
    q.a[2] = u->look.grain;
    q.a[3] = u->look.dither ? 1.0f : 0.0f;
    /* the viewport as GL's glGetIntegerv(GL_VIEWPORT) gives it: from the bottom (the view is the target's height) */
    q.b[0] = (float)(view_w > 0 ? view_x : 0);
    q.b[1] = 0.0f;
    q.b[2] = (float)(view_w > 0 ? view_w : t->color.w);
    q.b[3] = (float)t->color.h;
    q.i[0] = (int32_t)(u->look.seed & 0x7fffffffu);
    q.i[1] = u->view == 3 && u->look.ssao > 0.0f;
    q.i[2] = t->color.h;
    q.i[3] = render_ao_div(t->color.h);
    if (bind_images(&lk.rtex, nearest, &lk.atex, nearest) == 0) {
        draw_quad(P_LOOK, 1, RB_BLEND_OFF, &q);
    }
}

/* ---- the scene ------------------------------------------------------------------------------------------------ */

static void scene_push(const RUniforms *u, ScenePush *p) {
    memset(p, 0, sizeof *p);
    p->screen[0] = u->screen_w;
    p->screen[1] = u->screen_h;
    p->screen[2] = u->wide > 1.0f ? u->wide : 1.0f;
    p->screen[3] = (float)targets[bound].color.h;
    p->proj[0] = u->proj.h;
    p->proj[1] = u->proj.ofs_x;
    p->proj[2] = u->proj.ofs_y;
    p->proj[3] = u->soft < 0.0f ? 0.0f : u->soft > 1.0f ? 1.0f : u->soft;
    p->depth[0] = u->near_z;
    p->depth[1] = u->far_z;
    p->fog[0] = u->fog.near_z;
    p->fog[1] = u->fog.far_z;
    p->fog[2] = u->fog.on ? 1.0f : 0.0f;
    p->fog[3] = (float)u->fog.tint;
    p->fog_rgb[0] = u->fog.rgb[0];
    p->fog_rgb[1] = u->fog.rgb[1];
    p->fog_rgb[2] = u->fog.rgb[2];
    p->mode[0] = u->ps1_look;
    p->mode[1] = u->filter;
    p->mode[2] = u->ps1_look || u->aniso < 1 ? 1 : u->aniso;
    p->look[0] = u->ps1_look ? 0 : u->view;
    p->look[1] = u->ps1_look ? 0 : u->deband;
    p->look[2] = u->ps1_look ? 0 : u->fog_radial;
    p->look[3] = u->ps1_look ? R_SEAM_OFF : u->seam.cut;
}

static int seam_block(const RUniforms *u, VkDescriptorBufferInfo *info) {
    size_t align = (size_t)vkd.props.limits.minUniformBufferOffsetAlignment;
    SeamBlock *s = vkd_scratch(sizeof *s, align > 16 ? align : 16, &info->buffer, &info->offset);

    if (s == NULL) {
        return -1;
    }
    info->range = sizeof *s;
    memset(s, 0, sizeof *s);
    memcpy(s->out, u->seam.out, sizeof s->out);
    memcpy(s->across, u->seam.across, sizeof s->across);
    memcpy(s->up, u->seam.up, sizeof s->up);
    s->size[0] = u->seam.half;
    s->size[1] = u->seam.top;
    return 0;
}

static void vk_draw(const RGpuVertex *v, int nverts, const RBatch *batches, int nbatches, const RUniforms *u) {
    ScenePush push;
    VkBuffer buffer;
    VkDeviceSize offset;
    VkPipeline last = VK_NULL_HANDLE;
    void *dst;
    int i, last_pass = -1, samples = dest_samples();
    VkdImage *words = u->seam.scene ? &scene_vram : &vram;
    VkDescriptorBufferInfo seam;

    if (!ready || bound < 0 || nverts <= 0 || nbatches <= 0) {
        return;
    }
    sampled(words);
    dst = vkd_scratch((size_t)nverts * sizeof *v, 16, &buffer, &offset);
    if (dst == NULL) {
        return;
    }
    memcpy(dst, v, (size_t)nverts * sizeof *v);
    if (seam_block(u, &seam) != 0 || open_dest() != 0 ||
            bind_set(words, NULL, nearest, NULL, nearest, &seam) != 0) {
        return;
    }
    set_view_rect();
    vkCmdBindVertexBuffers(vkd_cmd(), 0, 1, &buffer, &offset);
    scene_push(u, &push);
    vkCmdPushConstants(vkd_cmd(), pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
        sizeof push, &push);
    for (i = 0; i < nbatches; i++) {
        const RBatch *b = &batches[i];
        VkPipeline p;

        if (b->first < 0 || b->count <= 0 || b->first + b->count > nverts) {
            continue;
        }
        p = pipeline(P_SCENE, samples, b->blend, b->depth_test != 0, b->depth_test && b->depth_write);
        if (p == VK_NULL_HANDLE) {
            continue;
        }
        if (p != last) {
            vkCmdBindPipeline(vkd_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, p);
            last = p;
        }
        if (b->pass != last_pass) {
            int32_t pass = b->pass;

            vkCmdPushConstants(vkd_cmd(), pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                offsetof(ScenePush, mode) + 3 * sizeof(int32_t), sizeof pass, &pass);
            last_pass = b->pass;
        }
        vkCmdDraw(vkd_cmd(), (uint32_t)b->count, 1, (uint32_t)b->first, 0);
    }
}

static void vk_vram_view(void) {
    QuadPush q;

    if (!ready || bound < 0) {
        return;
    }
    sampled(&vram);
    if (open_dest() != 0) {
        return;
    }
    set_view_rect();
    quad_push(&q);
    q.a[2] = 1024.0f;
    q.a[3] = 512.0f;
    if (bind_images(NULL, nearest, NULL, nearest) == 0) {
        draw_quad(P_VRAM, dest_samples(), RB_BLEND_OFF, &q);
    }
}

/* ---- read-back and presentation ------------------------------------------------------------------------------- */

static int vk_read_rgba(int slot, unsigned char *out, int max_bytes, int *w, int *h) {
    Target *t;
    VkBufferImageCopy region;
    VkMemoryBarrier host;
    VkBuffer buffer;
    VkDeviceSize offset;
    unsigned char *px;
    size_t bytes;

    if (!ready || slot < 0 || slot >= RENDER_TARGETS || targets[slot].color.image == VK_NULL_HANDLE) {
        return -1;
    }
    t = &targets[slot];
    bound = slot;
    dest = DEST_TARGET;
    ms.on = 0;
    view_w = 0;
    bytes = (size_t)t->color.w * (size_t)t->color.h * 4;
    if (bytes > (size_t)max_bytes) {
        return -1;
    }
    px = vkd_scratch(bytes, 16, &buffer, &offset);
    if (px == NULL) {
        return -1;
    }
    vkd_image_layout(&t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    memset(&region, 0, sizeof region);
    region.bufferOffset = offset;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = (uint32_t)t->color.w;
    region.imageExtent.height = (uint32_t)t->color.h;
    region.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(vkd_cmd(), t->color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
    memset(&host, 0, sizeof host);
    host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(vkd_cmd(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0,
        NULL);
    vkd_finish();
    memcpy(out, px, bytes); /* (top row first already) */
    *w = t->color.w;
    *h = t->color.h;
    return 0;
}

/* the window picture cleared black, its pass open; 0: open */
static int window_begin(void) {
    int ww, wh;

    if (vkw_pass_begin() != 0) {
        return -1;
    }
    vkw_size(&ww, &wh);
    clear_rect(0, 0, ww, wh, (const float[3]) { 0.0f, 0.0f, 0.0f }, 0);
    return 0;
}

static void vk_present(int slot, unsigned int fbo, int full_w, int full_h, int x, int y, int w, int h, int nearest_filter,
    const RCrt *crt) {
    Target *t;
    int box = 1;
    QuadPush q;

    (void)fbo;
    (void)full_w;
    (void)full_h;
    if (!ready || slot < 0 || slot >= RENDER_TARGETS || targets[slot].color.image == VK_NULL_HANDLE) {
        return;
    }
    t = &targets[slot];
    /* supersampling: a target an integer multiple of the rectangle is box-filtered down */
    if (w > 0 && h > 0 && t->color.w % w == 0 && t->color.h % h == 0 && t->color.w / w == t->color.h / h &&
            t->color.w / w > 1 && t->color.w / w <= 4) {
        box = t->color.w / w;
    }
    bound = -1;
    dest = DEST_NONE;
    ms.on = 0;
    sampled(&t->color);
    if (window_begin() != 0) {
        return;
    }
    set_rect(x, y, w, h);
    quad_push(&q);
    if (crt != NULL && crt->on && crt->lines > 0.0f && crt->cols > 0.0f) {
        /* the CRT filter (crt.frag) */
        q.a[0] = crt->scanlines;
        q.a[1] = crt->mask;
        q.a[2] = crt->curvature;
        q.a[3] = crt->glow;
        q.b[0] = (float)crt->mask_kind;
        q.b[1] = crt->vignette;
        q.b[2] = crt->soft;
        q.b[3] = (float)(crt->mask_px > 0 ? crt->mask_px : 1);
        q.c[0] = crt->cols;
        q.c[1] = crt->lines;
        q.c[2] = (float)w;
        q.c[3] = (float)h;
        q.i[0] = x;
        q.i[1] = y;
        if (bind_images(&t->color, linear, NULL, nearest) == 0) {
            draw_quad(P_CRT, 1, RB_BLEND_OFF, &q);
        }
    } else {
        q.i[0] = box;
        q.i[1] = x;
        q.i[2] = y;
        if (bind_images(&t->color, nearest_filter ? nearest : linear, NULL, nearest) == 0) {
            draw_quad(P_IMAGE, 1, RB_BLEND_OFF, &q);
        }
    }
}

void vkb_show_rgba(const unsigned char *rgba, int w, int h) {
    int ww, wh, vw, vh;

    if (!ready) {
        return;
    }
    if (rgba != NULL && w > 0 && h > 0 && upload_rgba(&oracle, rgba, w, h) == 0) {
        sampled(&oracle);
    } else {
        rgba = NULL;
    }
    if (window_begin() != 0 || rgba == NULL) {
        return;
    }
    /* the PS1's picture is 4:3 whatever its resolution (present_gl.c) */
    vkw_size(&ww, &wh);
    if (ww * 3 > wh * 4) {
        vh = wh;
        vw = wh * 4 / 3;
    } else {
        vw = ww;
        vh = ww * 3 / 4;
    }
    set_rect((ww - vw) / 2, (wh - vh) / 2, vw, vh);
    draw_image(&oracle, nearest, 1, RB_BLEND_OFF);
}

static void vk_finish(void) {
    if (ready) {
        vkd_finish();
    }
}

const RenderBackend render_backend_vk = {
    "vulkan",
    vk_init,
    vk_shutdown,
    vk_upload_vram,
    vk_begin,
    vk_blit,
    vk_vram_rect,
    vk_overlay,
    vk_clear_depth,
    vk_view,
    vk_ms_begin,
    vk_ms_resolve,
    vk_look_begin,
    vk_look_scene,
    vk_look_resolve,
    vk_draw,
    vk_vram_view,
    vk_read_rgba,
    vk_present,
    vk_finish,
    vk_scene_vram,
    vk_prepare,
};
