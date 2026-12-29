# The Vulkan backend

A second GPU backend for the native renderer, on Vulkan 1.1, beside the OpenGL 3.3 / GLES 3.0 one. It draws the same
pictures: the renderer core (records, ordering, batching) is shared, and only `RenderBackend`
(`port/render/render_backend.h`) is implemented again. Vulkan is the default with a window, OpenGL where it does not
start and headless (the tests).

## 1. Use

| Setting | Values |
| --- | --- |
| `gpu` (settings file), `--gpu` | `vulkan` (the default with a window) or `gl` (headless the default). Read when the window opens. The F1 menu's Display tab has it as *Graphics API*: a change there switches at once (below) |

When Vulkan does not start (no loader, no Vulkan 1.1 driver, no surface, only a CPU driver, a backend error), the window
opens on OpenGL instead and the log says why. The setting stays `vulkan`, and the next start tries it again. A settings
file written while `gl` was the default says `gpu = gl` and keeps OpenGL.

**Switching while playing.** A change of `gpu` in the F1 menu (or `--ui-set N:gpu=...`) opens the window again on the
other API before the next picture (`switch_display` in `platform_sdl.c`, never inside a picture: the menu changes the
setting while it draws). The open display closes (the menu, the renderer, the device or context), a new window opens
on the other one at the old one's place and size, then the old window goes. The game, its records and VRAM are the
host's and carry on; the renderer uploads VRAM again and the menu stays open on its tab. A fallback (Vulkan did not
start: OpenGL) is not retried until the setting changes again. Before the Vulkan menu goes, the GPU finishes the last
picture (`render_finish`): its buffers and pipelines are in it. `vulkan_gpu_switch` (ctest) switches four times, with
the menu open and under the oracle, with the validation layer on. The window title ends in *Vulkan* when the Vulkan backend is drawing.

Both renderers work on it: the native one draws through `render_backend_vk`; the oracle's picture is shown through the
same window picture (`render_vk_show_rgba`). The F1 menu uses Dear ImGui's Vulkan backend. Headless runs draw into an
offscreen picture, as on GL.

Environment:

| Variable | Does |
| --- | --- |
| `ST_VK_VALIDATION=1` | turns the Khronos validation layer on; its errors are printed as `[vulkan] error: ...` and counted (the tests fail on any) |
| `ST_VK_DEVICE=<text>` | picks the GPU whose name contains the text (`llvmpipe`: Mesa's CPU driver). Default: discrete, then integrated, virtual, CPU (with a window a CPU driver only when named here) |

## 2. Building

`ST_VULKAN` (on by default) builds the backend, in a build with SDL3, with Vulkan's headers (the `VulkanHeaders` package,
or CMake's `FindVulkan`) and glslang (`glslangValidator`). What is not installed `cmake/vulkan.cmake` fetches on Windows,
pinned and checked against its SHA-256, as `cmake/sdl3.cmake` does SDL3. On Linux the backend is then left out, with a
status line, and the program is GL only: F1's *Graphics API* is greyed out with the reason, and OpenGL draws whatever
`gpu` says. `ST_REQUIRE_VULKAN`, which CI and the packages set, stops the configuration instead: the Windows previews
up to 2026-12-19 had no Vulkan and nothing but that status line said so. Nothing more is linked: the Vulkan loader is opened at run time through
SDL (`SDL_Vulkan_GetVkGetInstanceProcAddr`).

The shaders (`port/render/vk/shaders/`) are compiled to SPIR-V for Vulkan 1.1 at build time and built into the
program as headers (`<build>/gen/vk_shaders/`). The CRT filter's code (`crt.glsl`) is the one exception to "the GL
backend's shaders, moved": both backends build that one file ([M2_FEATURES.md](M2_FEATURES.md) section 12).

Fedora: `vulkan-headers vulkan-loader-devel glslang vulkan-validation-layers`. Ubuntu: `libvulkan-dev glslang-tools
vulkan-validationlayers` (and `mesa-vulkan-drivers` for lavapipe).

## 3. Design

```
port/render/render_vk.h    the interface: render_backend_vk, the window picture (open, frames, read back), the
                           menu's device handles
port/render/vk/
  vk_internal.h            what the three parts share
  vk_device.c              the instance, the GPU and its queue, the functions (an X-macro list loaded through
                           SDL's vkGetInstanceProcAddr), images, render passes, the command buffers
  vk_window.c              the swapchain (or the offscreen picture), its frames, read-back
  vk_backend.c             render_backend_vk: the targets, the pipelines and every RenderBackend call
  shaders/                 GLSL 4.50 for glslang
port/platform/display.h    the window's GPU: display_gl (display_gl.c), display_vulkan (display_vk.c)
port/ui/menu_gpu.h         the F1 menu's drawing: menu_gl.cpp, menu_vk.cpp
```

The platform layer (`platform_sdl.c`) has no Vulkan code of its own: it picks a `Display` by the `gpu` setting and
calls it. The F1 menu picks a `MenuGpu` the same way.

**Same pictures as GL.** The shaders are the GL backend's, with the uniforms moved to push constants. Two things keep
the pixels where GL puts them:

- *Depth.* The scene's vertex shader converts GL's clip space to Vulkan's
  (`gl_Position = vec4(x, -y, (z + w) / 2, w)`), so the stored depth equals GL's window depth and the decals' biases
  and the occlusion's depth reads mean the same. The depth buffer is 24-bit (`X8_D24`) where the GPU has it, else
  32-bit float (RADV).
- *Rows.* Vulkan's images are top row first and GL's bottom row first. The pictures are stored top-down (no flips on
  read-back), and the lighting shaders whose noise and blur depend on the row (ambient occlusion, the look pass)
  compute it in GL's row order, so their patterns match GL's pixel for pixel.

The push constants are full (Vulkan guarantees 128 bytes, 112 are taken): a seamless door's plane ([SEAMLESS.md](SEAMLESS.md)) goes in a
small uniform block, binding 3, in the scratch memory.

**Simple synchronisation.** Every render pass loads and stores its attachments and keeps each image in one layout from
start to end; one function (`vkd_image_layout`) moves an image between that and the layouts sampling and copying need,
with a full barrier. One command buffer records at a time and is submitted when a picture is shown or read back; two
are in flight, each with its fence, its host-visible scratch memory (vertices, uploads, read-backs) and its descriptor
pools. The load is small (a few dozen draws a picture), so this costs nothing measurable.

**Pipelines** are made when first used, per program, render pass, samples, blend and depth state, through one
pipeline cache. **Vulkan 1.1 cannot resolve depth**, so the occlusion pass reads a copy of the depth made by a small
shader (one sample of each pixel, as GL's depth blit). The occlusion's distances are one image of several mip levels:
`vkd_image_create_levels` gives a `VkdImage` per level (its own view and layout, drawn into and moved alone) and one
view of every level for the pass that reads them all.

### Pipelines made ahead

A pipeline the driver has not cached takes up to 200 ms to make (RTX 5080), and until 12-29 each was made by the first
picture that needed it: the pause menu's first opening stopped the game for one, a seamless door for two. Now
`vk_prepare` lists every one the game can ask for (each destination's scene in all blend and depth states, and the
passes' own) right after the start, and up to four low-priority threads make them while the movies and the title play.
A picture that comes to one first makes it itself, or waits for the thread that has it in hand. A change of MSAA lists
the new ones the same way.

The result is kept in the data folder as `vulkan-pipelines.bin` (`vk_cache.c`), under a header with the GPU, the driver
and a hash: a damaged file, or another GPU's or driver's, is not given to the driver. It can be deleted at any time.
Headless runs keep it only with `ST_DATA_DIR` set.

The log's last line counts them. `not foreseen` must be 0: a picture asked for one the list lacks (a new pass or blend:
add it to `vk_prepare`), and the Vulkan tests fail on it. `ST_VK_COLD=N` changes the shader modules' header words by
the number N (0: another every run), so that the driver has none of them cached, as on a player's first run.

## 4. Validation

| Test | What it checks |
| --- | --- |
| `st_render_test_vulkan_gpu` | the whole renderer suite (`port/render/tests/test_render.c`) on the default GPU with the validation layer: the synthetic cases against the oracle, MSAA, widescreen fills, the texture filters, decals, ground embedding, the lighting look pass |
| `st_render_test_vulkan_llvmpipe` | the same on Mesa's CPU driver |
| `st_render_test_gl_vs_vulkan` | the suite on both backends in one run; every picture read back from Vulkan against GL's |
| `vulkan_render_compare_all`, `vulkan_play_features`, `vulkan_oracle`, `vulkan_menu_shot` | with the disc: play compared with the oracle, the features at 16:9 and 240 Hz, the oracle's picture, the menu's pictures; the validation layer on |

GL against Vulkan: 61 pictures, most identical, none past 0.5% of pixels more than 2 of 255 apart. What may differ:
the depth buffer's precision, rounding, and the ambient occlusion under MSAA. The occlusion reads one sample of each
pixel's depth; GL's rows run bottom-up and Vulkan's top-down, so that sample lies near the bottom of the pixel in one
and near the top in the other, and along horizontal edges it can be the other surface's. Those pictures are held to
10%. The `fills` test allows 8 of its 1.2 million pixels to land on the other side of a texel edge (llvmpipe's Vulkan
interpolation over the fill's very large triangles).
