/*
 * The native renderer's OpenGL 3.3 core / OpenGL ES 3.0 backend (port/render/render_backend.h).
 * Host code, on the platform's context (port/platform/platform_sdl.c); functions are loaded
 * through SDL.
 *
 * - VRAM: one 1024x512 R16UI texture, the VRAM store's mirror, updated by dirty rectangles.
 * - The indexed-texture shader: 4-bit and 8-bit texels looked up through their CLUT at sample time,
 *   15-bit direct; texel 0x0000 transparent; modulation (texel * colour) >> 7 unless raw;
 *   semi-transparency by the texel's STP bit (docs/M2_RENDERER_PLAN.md 2.5's table); nearest or
 *   bilinear filtering on the indexed data.
 * - Projection: R_SPACE_VIEW vertices are projected as the GTE does (sx = ofs + H * x / z), in
 *   float, with perspective-correct interpolation and a depth buffer; the PS1 look snaps to the
 *   logical pixel grid and interpolates affinely (uv * w trick, as GLES 3.0 has no noperspective).
 * - Targets: two offscreen render targets (the picture and the comparison's 1x picture), RGBA8
 *   colour plus a 24-bit depth renderbuffer; presentation scales target 0 into the window (or the
 *   headless framebuffer), letterboxed to the picture's shape, with the OSD overlay.
 * - Lighting (docs/M2_LIGHTING.md): the look pass: the 3D at 10 bits a channel (look_begin), ambient
 *   occlusion from its depth multiplied into the scene before the hands (look_scene), and one full-screen pass
 *   (the darkness curve, vignette, grain, dither) into the picture before the 2D (look_resolve).
 * - M2g (docs/M2_FEATURES.md): widescreen (u_wide: Hor+ 3D, anchored 2D; `view` draws a pillarboxed
 *   record into its 4:3 box), one shared multisampled target for the 3D (ms_begin / ms_resolve, resolved
 *   before the 2D), the 3-point filter, sharp bilinear pictures, the supersampled picture box-filtered at
 *   present.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "render_backend.h"

typedef unsigned int GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef char GLchar;
typedef unsigned char GLubyte, GLboolean;
typedef ptrdiff_t GLsizeiptr, GLintptr;
#ifdef _WIN32
#define GLCALL __stdcall
#else
#define GLCALL
#endif

#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_TRIANGLES 0x0004
#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_LEQUAL 0x0203
#define GL_GEQUAL 0x0206
#define GL_LESS 0x0201
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_FLOAT 0x1406
#define GL_RGBA 0x1908
#define GL_RED_INTEGER 0x8D94
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_RGBA8 0x8058
#define GL_R16UI 0x8234
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_ARRAY_BUFFER 0x8892
#define GL_STREAM_DRAW 0x88E0
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_FRAMEBUFFER 0x8D40
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_RENDERBUFFER 0x8D41
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_MAX_SAMPLES 0x8D57
#define GL_RGB10_A2 0x8059
#define GL_UNSIGNED_INT_2_10_10_10_REV 0x8368
#define GL_DEPTH_COMPONENT 0x1902
#define GL_UNSIGNED_INT 0x1405
#define GL_R8 0x8229
#define GL_RED 0x1903
#define GL_SRC_COLOR 0x0300
#define GL_DST_COLOR 0x0306

#define GL_FUNCTIONS(X)                                                                            \
    X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h))                                    \
    X(void, ClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a))                              \
    X(void, ClearDepthf, (GLfloat d))                                                              \
    X(void, Clear, (GLbitfield mask))                                                              \
    X(void, Enable, (GLenum cap))                                                                  \
    X(void, Disable, (GLenum cap))                                                                 \
    X(void, DepthFunc, (GLenum func))                                                              \
    X(void, DepthMask, (GLboolean flag))                                                           \
    X(void, BlendFunc, (GLenum s, GLenum d))                                                       \
    X(void, BlendEquation, (GLenum mode))                                                          \
    X(void, GetIntegerv, (GLenum pname, GLint * data))                                             \
    X(void, GenTextures, (GLsizei n, GLuint * textures))                                           \
    X(void, DeleteTextures, (GLsizei n, const GLuint *textures))                                   \
    X(void, BindTexture, (GLenum target, GLuint texture))                                          \
    X(void, ActiveTexture, (GLenum unit))                                                          \
    X(void, TexParameteri, (GLenum target, GLenum pname, GLint param))                             \
    X(void, PixelStorei, (GLenum pname, GLint param))                                              \
    X(void, TexImage2D, (GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, \
                            GLenum format, GLenum type, const void *data))                         \
    X(void, TexSubImage2D, (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,    \
                               GLenum format, GLenum type, const void *data))                      \
    X(void, ReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *data)) \
    X(GLuint, CreateShader, (GLenum type))                                                         \
    X(void, DeleteShader, (GLuint shader))                                                         \
    X(void, ShaderSource, (GLuint shader, GLsizei count, const GLchar *const *source, const GLint *length)) \
    X(void, CompileShader, (GLuint shader))                                                        \
    X(void, GetShaderiv, (GLuint shader, GLenum pname, GLint * params))                            \
    X(void, GetShaderInfoLog, (GLuint shader, GLsizei size, GLsizei * length, GLchar * log))       \
    X(GLuint, CreateProgram, (void))                                                               \
    X(void, AttachShader, (GLuint program, GLuint shader))                                         \
    X(void, LinkProgram, (GLuint program))                                                         \
    X(void, GetProgramiv, (GLuint program, GLenum pname, GLint * params))                          \
    X(void, GetProgramInfoLog, (GLuint program, GLsizei size, GLsizei * length, GLchar * log))     \
    X(void, UseProgram, (GLuint program))                                                          \
    X(GLint, GetUniformLocation, (GLuint program, const GLchar *name))                             \
    X(void, Uniform1i, (GLint location, GLint value))                                              \
    X(void, Uniform1f, (GLint location, GLfloat a))                                                \
    X(void, Uniform2f, (GLint location, GLfloat a, GLfloat b))                                     \
    X(void, Uniform2i, (GLint location, GLint a, GLint b))                                         \
    X(void, Uniform3f, (GLint location, GLfloat a, GLfloat b, GLfloat c))                              X(void, Uniform4f, (GLint location, GLfloat a, GLfloat b, GLfloat c, GLfloat d))               \
    X(void, GenVertexArrays, (GLsizei n, GLuint * arrays))                                         \
    X(void, BindVertexArray, (GLuint array))                                                       \
    X(void, GenBuffers, (GLsizei n, GLuint * buffers))                                             \
    X(void, BindBuffer, (GLenum target, GLuint buffer))                                            \
    X(void, BufferData, (GLenum target, GLsizeiptr size, const void *data, GLenum usage))          \
    X(void, EnableVertexAttribArray, (GLuint index))                                               \
    X(void, VertexAttribPointer, (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, \
                                     const void *pointer))                                         \
    X(void, VertexAttribIPointer, (GLuint index, GLint size, GLenum type, GLsizei stride, const void *pointer)) \
    X(void, DrawArrays, (GLenum mode, GLint first, GLsizei count))                                 \
    X(void, GenFramebuffers, (GLsizei n, GLuint * framebuffers))                                   \
    X(void, BindFramebuffer, (GLenum target, GLuint framebuffer))                                  \
    X(void, FramebufferTexture2D, (GLenum target, GLenum attachment, GLenum textarget, GLuint texture, \
                                      GLint level))                                                \
    X(GLenum, CheckFramebufferStatus, (GLenum target))                                             \
    X(void, GenRenderbuffers, (GLsizei n, GLuint * renderbuffers))                                 \
    X(void, BindRenderbuffer, (GLenum target, GLuint renderbuffer))                                \
    X(void, RenderbufferStorage, (GLenum target, GLenum internal, GLsizei w, GLsizei h))           \
    X(void, FramebufferRenderbuffer, (GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb))   \
    X(void, Finish, (void))                                                                            X(void, Scissor, (GLint x, GLint y, GLsizei w, GLsizei h))                                     \
    X(void, RenderbufferStorageMultisample, (GLenum target, GLsizei samples, GLenum internal, GLsizei w, \
                                                GLsizei h))                                        \
    X(void, BlitFramebuffer, (GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, \
                                 GLint dy1, GLbitfield mask, GLenum filter))

#define DECLARE(ret, name, args) static ret(GLCALL *gl##name) args;
GL_FUNCTIONS(DECLARE)
#undef DECLARE

/* ---- shaders ---------------------------------------------------------------------------------- */

static const char *scene_vs =
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec2 a_uv;\n"
    "layout(location = 2) in vec4 a_color;\n"
    "layout(location = 3) in uvec4 a_info; /* tpage, clut, flags */\n"
    "layout(location = 4) in uvec4 a_uvrect; /* the primitive's texel rectangle: u0, v0, u1, v1 */\n"
    "uniform vec2 u_screen;   /* the logical screen */\n"
    "uniform vec3 u_proj;     /* H, ofs_x, ofs_y */\n"
    "uniform vec2 u_depth;    /* near, far (camera-space z) */\n"
    "uniform int u_ps1;\n"
    "uniform float u_wide;    /* M2g: the picture's width over a 4:3 one's (Hor+: the 3D widens; 1: 4:3) */\n"
    "/* a PS1 pixel is sampled at its corner, GL's at its centre: geometry moves by half a pixel. A\n"
    " * little less, so that edges never pass exactly through a centre: the PS1 keeps top and left\n"
    " * edges' pixels, and the picture is drawn upside down in GL's window space, where top and\n"
    " * bottom swap in the tie rule */\n"
    "const float PIX = 0.5 - 1.0 / 256.0;\n"
    "out vec4 v_color;\n"
    "out vec3 v_uvq;\n"
    "out float v_z;   /* camera z (R_SPACE_VIEW): the depth cue's input */\n"
    "out vec3 v_pos;  /* lighting: the camera-space position (R_SPACE_VIEW): the radial depth cue */\n"
    "flat out uvec4 v_info;\n"
    "flat out uvec4 v_uvrect;\n"
    "void main() {\n"
    "    uint flags = a_info.z;\n"
    "    v_z = a_pos.z;\n"
    "    v_pos = a_pos;\n"
    "    vec4 clip;\n"
    "    if ((flags & 1u) != 0u) {\n"
    "        /* the GTE's projection: sx = ofs + H * x / z, in homogeneous form (w = z) so the GPU\n"
    "         * clips at the near plane and interpolates with perspective */\n"
    "        float z = a_pos.z;\n"
    "        float n = u_depth.x, f = u_depth.y;\n"
    "        if (u_ps1 != 0) {\n"
    "            /* the PS1 look: projected on the CPU's grid (whole logical pixels), affine */\n"
    "            float zz = max(z, n);\n"
    "            vec2 s = floor(u_proj.yz + u_proj.x * a_pos.xy / zz) + PIX;\n"
    "            clip = vec4(s.x / u_screen.x * 2.0 - 1.0, 1.0 - s.y / u_screen.y * 2.0, 0.0, 1.0);\n"
    "            clip *= zz;\n"
    "            clip.z = ((f + n) * zz - 2.0 * f * n) / (f - n);\n"
    "        } else {\n"
    "            vec2 s = u_proj.yz * z + u_proj.x * a_pos.xy + PIX * z;\n"
    "            clip = vec4(s.x / u_screen.x * 2.0 - z, z - s.y / u_screen.y * 2.0,\n"
    "                ((f + n) * z - 2.0 * f * n) / (f - n), z);\n"
    "        }\n"
    "        clip.x /= u_wide; /* Hor+: the same H, a wider view */\n"
    "    } else {\n"
    "        /* logical pixels; +0.5: a PS1 pixel is sampled at its corner, GL's at its centre */\n"
    "        vec2 s = a_pos.xy + PIX;\n"
    "        clip = vec4(s.x / u_screen.x * 2.0 - 1.0, 1.0 - s.y / u_screen.y * 2.0, 0.0, 1.0);\n"
    "        /* widescreen: the 4:3 screen sits in the middle (with the 3D), or at an edge, or across */\n"
    "        uint anchor = (flags >> 10) & 3u;\n"
    "        if (anchor == 0u) clip.x /= u_wide;\n"
    "        else if (anchor == 1u) clip.x = (clip.x + 1.0) / u_wide - 1.0;\n"
    "        else if (anchor == 2u) clip.x = (clip.x - 1.0) / u_wide + 1.0;\n"
    "    }\n"
    "    gl_Position = clip;\n"
    "    /* affine in the PS1 look: interpolate (uv * w, w), divide per fragment */\n"
    "    float q = u_ps1 != 0 ? clip.w : 1.0;\n"
    "    v_uvq = vec3(a_uv * q, q);\n"
    "    v_color = a_color * q;\n"
    "    v_info = a_info;\n"
    "    v_uvrect = a_uvrect;\n"
    "}\n";

static const char *scene_fs =
    "in vec4 v_color;\n"
    "in vec3 v_uvq;\n"
    "in float v_z;\n"
    "in vec3 v_pos;\n"
    "flat in uvec4 v_info;\n"
    "flat in uvec4 v_uvrect;\n"
    "uniform usampler2D u_vram;\n"
    "uniform vec4 u_fog;     /* near z, far z, on, tint (0 none, 1 A, 2 B) */\n"
    "uniform vec3 u_fog_rgb; /* the far colour, 0..255 */\n"
    "uniform int u_ps1;\n"
    "uniform int u_filter;  /* 0 nearest, 1 bilinear, 2 three-point, 3 sharp bilinear, 4 bicubic */\n"
    "uniform int u_aniso;   /* texture AA: the most samples over a pixel's footprint (1: off) */\n"
    "uniform float u_soft;  /* sharp bilinear's blend, in texels (0: one pixel; 1: bilinear) */\n"
    "uniform int u_pass;    /* 0 all, 1 texels without STP only, 2 STP texels only */\n"
    "uniform float u_target_h;\n"
    "uniform int u_view;    /* lighting debug: 1 light and depth cue only, 2 textures only */\n"
    "uniform int u_deband;  /* lighting: filters sharp and nearest blend dark low-contrast texel steps smoothly */\n"
    "uniform int u_fog_radial; /* lighting: the depth cue from the distance to the eye, not camera z */\n"
    "out vec4 o_color;\n"
    "uint vram(int x, int y) { return texelFetch(u_vram, ivec2(x & 1023, y & 511), 0).r; }\n"
    "/* the raw 16-bit texel at integer texture coordinates (page-relative, wrapping at 256) */\n"
    "uint texel(ivec2 t) {\n"
    "    uint tpage = v_info.x, clut = v_info.y;\n"
    "    int bx = int(tpage & 15u) * 64, by = int((tpage >> 4) & 1u) * 256;\n"
    "    int depth = int((tpage >> 7) & 3u);\n"
    "    int cx = int(clut & 63u) * 16, cy = int((clut >> 6) & 511u);\n"
    "    /* smooth texture animation: a scrolling page's rows (first: bits 0-7, page-relative; count: bits 8-15) wrap */\n"
    "    if (v_info.w != 0u) {\n"
    "        int y0 = int(v_info.w & 255u), h = int(v_info.w >> 8), r = t.y - y0;\n"
    "        t.y = y0 + r - h * int(floor(float(r) / float(h)));\n"
    "    }\n"
    "    t &= 255;\n"
    "    if (depth == 0) {\n"
    "        uint w = vram(bx + (t.x >> 2), by + t.y);\n"
    "        return vram(cx + int((w >> uint((t.x & 3) * 4)) & 15u), cy);\n"
    "    } else if (depth == 1) {\n"
    "        uint w = vram(bx + (t.x >> 1), by + t.y);\n"
    "        return vram(cx + int((w >> uint((t.x & 1) * 8)) & 255u), cy);\n"
    "    }\n"
    "    return vram(bx + t.x, by + t.y);\n"
    "}\n"
    "vec3 rgb15(uint c) { return vec3(float(c & 31u), float((c >> 5) & 31u), float((c >> 10) & 31u)) / 31.0; }\n"
    "/* lighting (texture_deband): sharp or nearest texels with the shading taken apart from the detail. Each of\n"
    " * the four taps around uv is split into its 3x3 neighbourhood's mean (the slow shading: a shadow painted\n"
    " * into the texture) and its difference from it (the detail). The detail keeps the crisp weights ws, the\n"
    " * shading takes bilinear's wl, so a painted gradient ramps smoothly across each texel instead of standing\n"
    " * in 15-bit terraces, while every texel keeps its own contrast. 16 lookups; false (the plain filter) when a\n"
    " * transparent texel is in the 4x4 */\n"
    "bool deband(ivec2 i, vec2 f, vec2 fs, ivec2 lo, ivec2 hi, out vec3 rgb) {\n"
    "    vec3 t[16];\n"
    "    for (int y = 0; y < 4; y++) {\n"
    "        for (int x = 0; x < 4; x++) {\n"
    "            uint u = texel(clamp(i + ivec2(x - 1, y - 1), lo, hi));\n"
    "            if (u == 0u) return false;\n"
    "            t[y * 4 + x] = rgb15(u);\n"
    "        }\n"
    "    }\n"
    "    vec3 m[4];\n"
    "    for (int k = 0; k < 4; k++) {\n"
    "        int a = k & 1, b = k >> 1;\n"
    "        vec3 s = vec3(0.0);\n"
    "        for (int y = 0; y < 3; y++)\n"
    "            for (int x = 0; x < 3; x++) s += t[(b + y) * 4 + a + x];\n"
    "        m[k] = s / 9.0;\n"
    "    }\n"
    "    vec4 wl = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);\n"
    "    vec4 ws = vec4((1.0 - fs.x) * (1.0 - fs.y), fs.x * (1.0 - fs.y), (1.0 - fs.x) * fs.y, fs.x * fs.y);\n"
    "    rgb = vec3(0.0);\n"
    "    for (int k = 0; k < 4; k++) rgb += ws[k] * (t[((k >> 1) + 1) * 4 + (k & 1) + 1] - m[k]) + wl[k] * m[k];\n"
    "    rgb = clamp(rgb, 0.0, 1.0);\n"
    "    return true;\n"
    "}\n"
    "/* a filtered sample at uv (texel units): .rgb the colour, .a the share of opaque taps (texel 0 is\n"
    " * transparent: the caller discards under 0.5); c: the texel under uv (its STP bit, from a tap when it is\n"
    " * transparent). The taps stay inside the texel rectangle the primitive's corners span: a face never\n"
    " * blends in its neighbour on the texture page (seams along tile edges). tpp: texels per pixel along u\n"
    " * and v (sharp bilinear) */\n"
    "vec4 sample_tex(vec2 uv, int filt, vec2 tpp, out uint c) {\n"
    "    ivec2 lo = ivec2(v_uvrect.xy), hi = max(ivec2(v_uvrect.zw), lo);\n"
    "    if (v_info.w != 0u) { lo.y = -4096; hi.y = 4096; } /* (a scrolling page: its rows wrap in texel()) */\n"
    "    if (filt == 0) {\n"
    "        /* the PS1 rounds the coordinate interpolated at the pixel's corner (+0.5); modern nearest takes\n"
    "         * the texel under the pixel, so 1:1 sprites stay crisp at any scale, inside the primitive's\n"
    "         * texel rectangle (perspective can overshoot it by a hair) */\n"
    "        ivec2 t = ivec2(floor(uv + (u_ps1 != 0 ? 0.5 : 1.0 / 512.0)));\n"
    "        if (u_ps1 == 0) t = clamp(t, lo, hi);\n"
    "        c = texel(t);\n"
    "        if (u_deband != 0 && u_ps1 == 0 && c != 0u) {\n"
    "            /* lighting: the texel under uv for the detail, the shading ramped (deband) */\n"
    "            vec2 q = uv - 0.5, g = q - floor(q);\n"
    "            vec3 d;\n"
    "            if (deband(ivec2(floor(q)), g, step(0.5, g), lo, hi, d)) return vec4(d, 1.0);\n"
    "        }\n"
    "        return vec4(rgb15(c), c != 0u ? 1.0 : 0.0);\n"
    "    }\n"
    "    vec2 p = uv - 0.5;\n"
    "    ivec2 i = ivec2(floor(p));\n"
    "    vec2 f = p - floor(p);\n"
    "    ivec2 i0 = clamp(i, lo, hi), i1 = clamp(i + 1, lo, hi);\n"
    "    vec3 rgb;\n"
    "    float sum;\n"
    "    uint stp_any;\n"
    "    if (filt == 4) {\n"
    "        /* bicubic (Catmull-Rom): sixteen CLUT lookups; sharper than bilinear across a magnified texel's\n"
    "         * gradient, without visible texel squares; transparent texels weighed out, clamped to [0, 1] */\n"
    "        vec4 wx = vec4(f.x * (-0.5 + f.x * (1.0 - 0.5 * f.x)), 1.0 + f.x * f.x * (-2.5 + 1.5 * f.x),\n"
    "                       f.x * (0.5 + f.x * (2.0 - 1.5 * f.x)), f.x * f.x * (-0.5 + 0.5 * f.x));\n"
    "        vec4 wy = vec4(f.y * (-0.5 + f.y * (1.0 - 0.5 * f.y)), 1.0 + f.y * f.y * (-2.5 + 1.5 * f.y),\n"
    "                       f.y * (0.5 + f.y * (2.0 - 1.5 * f.y)), f.y * f.y * (-0.5 + 0.5 * f.y));\n"
    "        rgb = vec3(0.0);\n"
    "        sum = 0.0;\n"
    "        stp_any = 0u;\n"
    "        for (int y = 0; y < 4; y++) {\n"
    "            for (int x = 0; x < 4; x++) {\n"
    "                uint t = texel(clamp(i + ivec2(x - 1, y - 1), lo, hi));\n"
    "                float a = t != 0u ? wx[x] * wy[y] : 0.0;\n"
    "                rgb += rgb15(t) * a;\n"
    "                sum += a;\n"
    "                if (x == 1 || x == 2) if (y == 1 || y == 2) stp_any |= t;\n"
    "            }\n"
    "        }\n"
    "        rgb = clamp(rgb, vec3(0.0), vec3(max(sum, 0.0)));\n"
    "    } else if (filt == 2) {\n"
    "        /* M2g: the N64's three-point filter: the triangle of the texel square the sample falls in\n"
    "         * (three CLUT lookups), transparent texels weighed out as with bilinear */\n"
    "        uint ta, tb = texel(ivec2(i1.x, i0.y)), tc = texel(ivec2(i0.x, i1.y));\n"
    "        vec3 w;\n"
    "        if (f.x + f.y < 1.0) {\n"
    "            ta = texel(i0);\n"
    "            w = vec3(1.0 - f.x - f.y, f.x, f.y);\n"
    "        } else {\n"
    "            ta = texel(i1);\n"
    "            w = vec3(f.x + f.y - 1.0, 1.0 - f.y, 1.0 - f.x);\n"
    "        }\n"
    "        vec3 a = vec3(ta != 0u, tb != 0u, tc != 0u) * w;\n"
    "        sum = a.x + a.y + a.z;\n"
    "        rgb = rgb15(ta) * a.x + rgb15(tb) * a.y + rgb15(tc) * a.z;\n"
    "        stp_any = ta | tb | tc;\n"
    "    } else {\n"
    "        /* bilinear on the indexed data: four CLUT lookups, transparent texels weighed out. Sharp\n"
    "         * bilinear (3): each texel a flat square, blended with its neighbour only across the last\n"
    "         * pixel of its edge (the weights steepened by the pixels a texel covers), so magnified texels\n"
    "         * stay crisp without nearest's stair-steps; plain bilinear where a texel is a pixel or less. u_soft\n"
    "         * widens the blend to that share of a texel (0: one pixel, the crispest; 1: bilinear) */\n"
    "        uint t00 = texel(i0), t10 = texel(ivec2(i1.x, i0.y)), t01 = texel(ivec2(i0.x, i1.y)), t11 = texel(i1);\n"
    "        if (filt == 3) {\n"
    "            vec2 fs = clamp((f - 0.5) / clamp(max(tpp, vec2(u_soft)), vec2(1.0 / 4096.0), vec2(1.0)) + 0.5, 0.0, 1.0);\n"
    "            vec3 d;\n"
    "            /* lighting: the detail with the crisp weights, the shading ramped (deband) */\n"
    "            if (u_deband != 0 && deband(i, f, fs, lo, hi, d)) {\n"
    "                c = texel(clamp(ivec2(floor(uv)), lo, hi));\n"
    "                return vec4(d, 1.0);\n"
    "            }\n"
    "            f = fs;\n"
    "        }\n"
    "        vec4 w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);\n"
    "        vec4 a = vec4(t00 != 0u, t10 != 0u, t01 != 0u, t11 != 0u) * w;\n"
    "        sum = a.x + a.y + a.z + a.w;\n"
    "        rgb = rgb15(t00) * a.x + rgb15(t10) * a.y + rgb15(t01) * a.z + rgb15(t11) * a.w;\n"
    "        stp_any = t00 | t10 | t01 | t11;\n"
    "    }\n"
    "    c = texel(clamp(ivec2(floor(uv)), lo, hi));\n"
    "    if (c == 0u) c = stp_any & 0x8000u; /* (its STP from a neighbour) */\n"
    "    return vec4(sum > 0.0 ? rgb / sum : vec3(0.0), sum);\n"
    "}\n"
    "const float dither[16] = float[16](-4.0, 0.0, -3.0, 1.0, 2.0, -2.0, 3.0, -1.0,\n"
    "                                   -3.0, 1.0, -4.0, 0.0, 3.0, -1.0, 2.0, -2.0);\n"
    "void main() {\n"
    "    uint flags = v_info.z;\n"
    "    bool textured = (flags & 2u) != 0u, raw = (flags & 4u) != 0u, semi = (flags & 8u) != 0u;\n"
    "    int abr = int((flags >> 4) & 3u);\n"
    "    /* the texture coordinate and its change a pixel across and down: taken first, in uniform control\n"
    "     * flow (before any discard), for sharp bilinear and texture AA */\n"
    "    vec2 uv0 = v_uvq.xy / v_uvq.z;\n"
    "    vec2 ddx = dFdx(uv0), ddy = dFdy(uv0);\n"
    "    vec3 colour = v_color.rgb / v_uvq.z;\n"
    "    if (u_view == 2 && (flags & 128u) != 0u) colour = vec3(128.0 / 255.0);\n"
    "    if ((flags & 128u) != 0u && u_fog.z != 0.0 && u_view != 2) {\n"
    "        /* retail's depth cue per pixel (RFog): p = (z - near) / (far - near), not capped above;\n"
    "         * c + p * (far colour - c), clamped; then the near drawers' tint */\n"
    "        float dz = u_fog_radial != 0 && (flags & 1u) != 0u ? length(v_pos) : v_z;\n"
    "        float p = u_fog.y != u_fog.x ? max((dz - u_fog.x) / (u_fog.y - u_fog.x), 0.0) : 0.0;\n"
    "        vec3 c = clamp(colour * 255.0 + p * (u_fog_rgb - colour * 255.0), 0.0, 255.0);\n"
    "        if (u_fog.w == 1.0) { c.b = min(c.b, 85.0); c.r = c.b * 3.0; c.g = c.b * 2.0; }\n"
    "        else if (u_fog.w == 2.0) { c.r = min(c.r, 85.0); c.b = c.r * 3.0; c.g = c.r * 3.0; }\n"
    "        colour = c / 255.0;\n"
    "    }\n"
    "    vec3 rgb = colour;\n"
    "    bool stp = true;\n"
    "    if (textured) {\n"
    "        uint c;\n"
    "        /* 2D primitives carry their own filter (RGV_NEAREST / RGV_BILINEAR); the PS1 look: nearest */\n"
    "        bool flat_2d = (flags & 768u) != 0u;\n"
    "        int filt = (flags & 256u) != 0u ? 0 : (flags & 512u) != 0u ? 1 : u_filter;\n"
    "        if (u_ps1 != 0) filt = 0;\n"
    "        float lx = length(ddx), ly = length(ddy);\n"
    "        vec4 s;\n"
    "        if (!flat_2d && filt != 0 && u_aniso > 1 && max(lx, ly) > 1.0) {\n"
    "            /* texture AA: the pixel's footprint on the texture (the parallelogram of the coordinates'\n"
    "             * change across and down) covers more than a texel: up to u_aniso filtered samples spread\n"
    "             * over it, more along its long axis (anisotropic), so distant and oblique faces average\n"
    "             * their texels instead of shimmering; their coverage averaged as one tap's */\n"
    "            vec2 major = lx >= ly ? ddx : ddy, minor = lx >= ly ? ddy : ddx;\n"
    "            int na = min(int(ceil(max(lx, ly))), u_aniso);\n"
    "            int nb = min(int(ceil(min(lx, ly))), max(u_aniso / na, 1));\n"
    "            vec4 acc = vec4(0.0);\n"
    "            uint stp_any = 0u;\n"
    "            for (int j = 0; j < nb; j++) {\n"
    "                for (int k = 0; k < na; k++) {\n"
    "                    uint ck;\n"
    "                    vec2 o = major * ((float(k) + 0.5) / float(na) - 0.5) + minor * ((float(j) + 0.5) / float(nb) - 0.5);\n"
    "                    vec4 sk = sample_tex(uv0 + o, filt == 2 ? 2 : 1, vec2(1.0), ck);\n"
    "                    acc += vec4(sk.rgb * sk.a, sk.a);\n"
    "                    stp_any |= ck;\n"
    "                }\n"
    "            }\n"
    "            s = vec4(acc.a > 0.0 ? acc.rgb / acc.a : vec3(0.0), acc.a / float(na * nb));\n"
    "            c = texel(clamp(ivec2(floor(uv0)), ivec2(v_uvrect.xy), max(ivec2(v_uvrect.zw), ivec2(v_uvrect.xy))));\n"
    "            if (c == 0u) c = stp_any & 0x8000u;\n"
    "        } else {\n"
    "            s = sample_tex(uv0, filt, vec2(length(vec2(ddx.x, ddy.x)), length(vec2(ddx.y, ddy.y))), c);\n"
    "        }\n"
    "        if (s.a < 0.5) discard;\n"
    "        rgb = s.rgb;\n"
    "        stp = (c & 0x8000u) != 0u;\n"
    "    }\n"
    "    if (u_view == 1 && (flags & 128u) != 0u) rgb = vec3(0.5);\n"
    "    vec3 tex = rgb;\n"
    "    if (textured && !raw) rgb = min(tex * colour * (255.0 / 128.0), vec3(1.0));\n"
    "    if (u_pass == 1 && stp && semi) discard;\n"
    "    if (u_pass == 2 && !stp) discard;\n"
    "    float alpha = 1.0;\n"
    "    if ((flags & 4096u) != 0u) alpha = 0.65; /* a ghost (the transparent shield): 65% opaque whatever STP says */\n"
    "    else if (semi && stp) {\n"
    "        if (abr == 0) alpha = 0.5;\n"
    "        else if (abr == 1 || abr == 3) alpha = 0.0;\n"
    "    }\n"
    "    if (u_ps1 != 0) {\n"
    "        /* the GPU's integer arithmetic: (texel5 * colour8) >> 4, plus the 4x4 dither on Gouraud\n"
    "         * and texture-blended primitives, >> 3 to 15-bit; mode 3's F / 4 on the 5-bit value */\n"
    "        vec3 t5 = floor(tex * 31.0 + 0.5), c8;\n"
    "        if (textured && !raw) c8 = floor(t5 * floor(colour * 255.0 + 0.5) / 16.0);\n"
    "        else if (textured) c8 = t5 * 8.0;\n"
    "        else c8 = floor(colour * 255.0 + 0.5);\n"
    "        if ((flags & 64u) != 0u) {\n"
    "            ivec2 px = ivec2(int(gl_FragCoord.x), int(u_target_h) - 1 - int(gl_FragCoord.y));\n"
    "            c8 += dither[(px.y & 3) * 4 + (px.x & 3)];\n"
    "        }\n"
    "        vec3 v = clamp(floor(max(c8, 0.0) / 8.0), 0.0, 31.0);\n"
    "        if (semi && stp && abr == 3) v = floor(v / 4.0);\n"
    "        rgb = v / 31.0;\n"
    "    } else if (semi && stp && abr == 3) {\n"
    "        rgb *= 0.25;\n"
    "    }\n"
    "    o_color = vec4(rgb, alpha);\n"
    "}\n";

/* a full-screen quad: the picture into the window, the overlay, the VRAM view */
static const char *quad_vs =
    "uniform vec4 u_rect; /* x0, y0, x1, y1 in clip space */\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    vec2 p = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));\n"
    "    v_uv = p; /* (0,0) at the top left: an image's first row */\n"
    "    gl_Position = vec4(mix(u_rect.xy, u_rect.zw, p), 0.0, 1.0);\n"
    "}\n";

static const char *quad_fs =
    "in vec2 v_uv;\n"
    "uniform sampler2D u_image;\n"
    "uniform int u_flip;  /* the image's rows are bottom-up (a render target) */\n"
    "uniform int u_box;   /* M2g: > 1, each pixel averages u_box x u_box texels (supersampling) */\n"
    "uniform ivec2 u_origin; /* the viewport's origin in the framebuffer (u_box) */\n"
    "out vec4 o_color;\n"
    "void main() {\n"
    "    if (u_box > 1) {\n"
    "        /* both bottom-up: the target's rows and gl_FragCoord */\n"
    "        ivec2 at = (ivec2(gl_FragCoord.xy) - u_origin) * u_box;\n"
    "        vec4 sum = vec4(0.0);\n"
    "        for (int j = 0; j < u_box; j++)\n"
    "            for (int i = 0; i < u_box; i++) sum += texelFetch(u_image, at + ivec2(i, j), 0);\n"
    "        o_color = sum / float(u_box * u_box);\n"
    "    } else {\n"
    "        o_color = texture(u_image, u_flip != 0 ? vec2(v_uv.x, 1.0 - v_uv.y) : v_uv);\n"
    "    }\n"
    "}\n";

static const char *vram_fs =
    "in vec2 v_uv;\n"
    "uniform usampler2D u_vram;\n"
    "uniform vec4 u_src;  /* the VRAM rectangle shown: x (halfwords), y, w (pixels), h */\n"
    "uniform int u_mode;  /* bit 0: 24-bit (the movies: 3 bytes a pixel from x's byte); bit 1: bilinear;\n"
    "                        bit 2 (M2g): sharp bilinear */\n"
    "uniform vec2 u_scale; /* output pixels per rectangle pixel (sharp bilinear) */\n"
    "out vec4 o_color;\n"
    "uint hw(int x, int y) { return texelFetch(u_vram, ivec2(x & 1023, y & 511), 0).r; }\n"
    "/* the colour of pixel p of the rectangle (clamped to it) */\n"
    "vec3 pixel(ivec2 p) {\n"
    "    p = clamp(p, ivec2(0), ivec2(u_src.zw) - 1);\n"
    "    int x = int(u_src.x), y = int(u_src.y) + p.y;\n"
    "    if ((u_mode & 1) != 0) {\n"
    "        int b = x * 2 + p.x * 3;\n"
    "        uint w = hw(b >> 1, y) | (hw((b >> 1) + 1, y) << 16);\n"
    "        w >>= uint((b & 1) * 8);\n"
    "        return vec3(float(w & 255u), float((w >> 8) & 255u), float((w >> 16) & 255u)) / 255.0;\n"
    "    }\n"
    "    uint c = hw(x + p.x, y);\n"
    "    return vec3(float(c & 31u), float((c >> 5) & 31u), float((c >> 10) & 31u)) / 31.0;\n"
    "}\n"
    "void main() {\n"
    "    vec2 at = v_uv * u_src.zw;\n"
    "    if ((u_mode & 4) != 0) {\n"
    "        /* sharp bilinear: each texel an integer-scaled block, blended only across its edge's output\n"
    "         * pixels (no shimmer at non-integer scales, no blur) */\n"
    "        vec2 k = max(floor(u_scale), vec2(1.0));\n"
    "        vec2 t = floor(at), d = at - t - 0.5;\n"
    "        vec2 r = 0.5 - 0.5 / k;\n"
    "        at = t + (d - clamp(d, -r, r)) * k + 0.5;\n"
    "    }\n"
    "    if ((u_mode & 6) != 0) {\n"
    "        vec2 q = at - 0.5, f = fract(q);\n"
    "        ivec2 p = ivec2(floor(q));\n"
    "        vec3 top = mix(pixel(p), pixel(p + ivec2(1, 0)), f.x);\n"
    "        vec3 bottom = mix(pixel(p + ivec2(0, 1)), pixel(p + ivec2(1, 1)), f.x);\n"
    "        o_color = vec4(mix(top, bottom, f.y), 1.0);\n"
    "    } else {\n"
    "        o_color = vec4(pixel(ivec2(min(floor(at), u_src.zw - 1.0))), 1.0);\n"
    "    }\n"
    "}\n";

/* lighting (docs/M2_LIGHTING.md): ambient occlusion from the 3D's depth, camera space rebuilt from the GTE's
 * projection. Twelve taps over a disc of u_ao.z GTE units around the pixel, turned by a 4x4 pattern (the apply
 * pass's 4x4 blur removes it); a tap occludes by how far it rises over the pixel's plane, fading with distance */
static const char *ao_fs =
    "in vec2 v_uv;\n"
    "uniform sampler2D u_depth_tex;\n"
    "uniform vec4 u_cam;  /* H, ofs_x, ofs_y, wide */\n"
    "uniform vec4 u_geo;  /* the logical screen w, h; the target w, h */\n"
    "uniform vec3 u_ao;   /* near, far, radius (GTE units) */\n"
    "out vec4 o_color;\n"
    "vec3 view_at(ivec2 p) {\n"
    "    float d = texelFetch(u_depth_tex, p, 0).r;\n"
    "    float n = u_ao.x, f = u_ao.y;\n"
    "    float z = 2.0 * f * n / ((f + n) - (d * 2.0 - 1.0) * (f - n));\n"
    "    vec2 ndc = (vec2(p) + 0.5) / u_geo.zw * 2.0 - 1.0;\n"
    "    float sx = (ndc.x * u_cam.w + 1.0) * 0.5 * u_geo.x, sy = (1.0 - ndc.y) * 0.5 * u_geo.y;\n"
    "    return vec3((sx - u_cam.y) * z / u_cam.x, (sy - u_cam.z) * z / u_cam.x, z);\n"
    "}\n"
    "const int bayer[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);\n"
    "void main() {\n"
    "    ivec2 p = ivec2(gl_FragCoord.xy), hi = ivec2(u_geo.zw) - 1;\n"
    "    if (texelFetch(u_depth_tex, p, 0).r >= 1.0) { o_color = vec4(1.0); return; }\n"
    "    vec3 P = view_at(p);\n"
    "    vec3 l = view_at(max(p - ivec2(1, 0), ivec2(0))), r = view_at(min(p + ivec2(1, 0), hi));\n"
    "    vec3 b = view_at(max(p - ivec2(0, 1), ivec2(0))), t = view_at(min(p + ivec2(0, 1), hi));\n"
    "    vec3 dx = abs(r.z - P.z) < abs(P.z - l.z) ? r - P : P - l;\n"
    "    vec3 dy = abs(t.z - P.z) < abs(P.z - b.z) ? t - P : P - b;\n"
    "    vec3 N = normalize(cross(dx, dy));\n"
    "    if (dot(N, P) > 0.0) N = -N;\n"
    "    float R = u_ao.z;\n"
    "    float rpx = R * u_cam.x / P.z * (u_geo.w / u_geo.y);\n"
    "    if (rpx < 2.0) { o_color = vec4(1.0); return; }\n"
    "    rpx = min(rpx, u_geo.w * 0.2);\n"
    "    int k = bayer[(p.y & 3) * 4 + (p.x & 3)];\n"
    "    float a0 = float(k) / 16.0 * 6.2831853, jit = fract(float(k) * 0.618034);\n"
    "    float occ = 0.0;\n"
    "    for (int i = 0; i < 12; i++) {\n"
    "        float s = (float(i) + jit) / 12.0;\n"
    "        float a = a0 + float(i) * 2.3999632;\n"
    "        vec2 o = vec2(cos(a), sin(a)) * rpx * (0.1 + 0.9 * s);\n"
    "        vec3 v = view_at(clamp(p + ivec2(floor(o + 0.5)), ivec2(0), hi)) - P;\n"
    "        float vv = dot(v, v);\n"
    "        float h = dot(v, N) * inversesqrt(vv + 1.0);\n"
    "        occ += max(h - 0.1, 0.0) * max(0.0, 1.0 - vv / (R * R));\n"
    "    }\n"
    "    o_color = vec4(vec3(clamp(1.0 - occ / 12.0 * 3.0, 0.0, 1.0)), 1.0);\n"
    "}\n";

/* the occlusion blurred over 4x4 pixels of about the same depth, at the chosen strength, multiplied into the
 * 3D target (blend DST_COLOR, ZERO) */
static const char *ao_apply_fs =
    "in vec2 v_uv;\n"
    "uniform sampler2D u_depth_tex;\n"
    "uniform sampler2D u_ao_tex;\n"
    "uniform vec4 u_ao;   /* near, far, strength, target h */\n"
    "uniform ivec2 u_max; /* the last pixel of the target */\n"
    "out vec4 o_color;\n"
    "float lin(float d) { return 2.0 * u_ao.y * u_ao.x / ((u_ao.y + u_ao.x) - (d * 2.0 - 1.0) * (u_ao.y - u_ao.x)); }\n"
    "void main() {\n"
    "    ivec2 p = ivec2(gl_FragCoord.xy);\n"
    "    float d0 = texelFetch(u_depth_tex, p, 0).r;\n"
    "    if (d0 >= 1.0) { o_color = vec4(1.0); return; }\n"
    "    float z0 = lin(d0), sum = 0.0, wsum = 0.0;\n"
    "    for (int j = -2; j < 2; j++) {\n"
    "        for (int i = -2; i < 2; i++) {\n"
    "            ivec2 q = clamp(p + ivec2(i, j), ivec2(0), u_max);\n"
    "            float w = abs(lin(texelFetch(u_depth_tex, q, 0).r) - z0) < 0.05 * z0 ? 1.0 : 0.0;\n"
    "            sum += texelFetch(u_ao_tex, q, 0).r * w;\n"
    "            wsum += w;\n"
    "        }\n"
    "    }\n"
    "    float ao = wsum > 0.0 ? sum / wsum : 1.0;\n"
    "    o_color = vec4(vec3(mix(1.0, ao, u_ao.z)), 1.0);\n"
    "}\n";

/* the look pass: the resolved 10-bit 3D into the 8-bit picture: the darkness curve (a toe: c * ((1 - s) + s *
 * c * 1.25 / (c + 0.25)); its slope at black stays 1 - s, so nothing is crushed, and mids and highlights move
 * little), the vignette, monochrome grain, and a triangular dither of one 8-bit step (pure black kept) */
static const char *look_fs =
    "in vec2 v_uv;\n"
    "uniform sampler2D u_image;\n"
    "uniform vec4 u_look; /* darkness, vignette, grain, dither (0..1) */\n"
    "uniform vec4 u_vp;   /* the viewport: x, y, w, h */\n"
    "uniform int u_seed;  /* the grain's frame */\n"
    "uniform int u_show;  /* debug occlusion: the occlusion alone */\n"
    "uniform sampler2D u_ao_tex;\n"
    "out vec4 o_color;\n"
    "float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }\n"
    "uint hash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }\n"
    "void main() {\n"
    "    ivec2 p = ivec2(gl_FragCoord.xy);\n"
    "    vec3 c = texelFetch(u_image, p, 0).rgb;\n"
    "    if (u_show != 0) { o_color = vec4(vec3(texelFetch(u_ao_tex, p, 0).r), 1.0); return; }\n"
    "    if (u_look.x > 0.0) c *= (1.0 - u_look.x) + u_look.x * c * 1.25 / (c + 0.25);\n"
    "    if (u_look.y > 0.0) {\n"
    "        float a = u_vp.z / u_vp.w;\n"
    "        vec2 d = ((gl_FragCoord.xy - u_vp.xy) / u_vp.zw - 0.5) * vec2(a, 1.0) / (0.5 * length(vec2(a, 1.0)));\n"
    "        c *= 1.0 - u_look.y * 0.85 * smoothstep(0.25, 1.0, length(d));\n"
    "    }\n"
    "    if (u_look.z > 0.0) {\n"
    "        ivec2 g = ivec2(floor(vec2(p) / max(u_vp.w / 240.0, 1.0)));\n" /* grain cells scale with the height */
    "        uint h = hash(uint(g.x) * 1973u + uint(g.y) * 9277u + uint(u_seed) * 26699u);\n"
    "        float n = float(h & 0xffffu) / 65535.0 + float(h >> 16) / 65535.0 - 1.0;\n"
    "        c = c * (1.0 + n * 0.7 * u_look.z) + n * 0.024 * u_look.z;\n"
    "    }\n"
    "    if (u_look.w > 0.0 && max(c.r, max(c.g, c.b)) > 0.0)\n"
    "        c += (ign(gl_FragCoord.xy) - ign(gl_FragCoord.xy + vec2(29.0, 71.0))) / 255.0;\n"
    "    o_color = vec4(clamp(c, 0.0, 1.0), 1.0);\n"
    "}\n";

/* ---- state ------------------------------------------------------------------------------------- */

typedef struct {
    GLuint fbo, color, depth;
    int w, h;
} Target;

static int ready;
static GLuint scene_prog, quad_prog, vram_prog;
static GLuint vao, vbo, empty_vao;
static GLuint vram_tex, overlay_tex;
static int overlay_w, overlay_h;
static Target targets[RENDER_TARGETS];
static int bound = -1;
/* M2g: the columns of the bound target drawn into (a pillarboxed picture's 4:3 box; w 0: all) */
static int view_x, view_w;
/* M2g: the multisampled target the 3D is drawn into (one, shared by every target: it is used between
 * ms_begin and ms_resolve only), at least as big as the targets it served */
static struct {
    GLuint fbo, color, depth;
    int w, h, samples;
    int on;               /* between ms_begin and ms_resolve */
    int broken;           /* allocation failed once: not tried again */
} ms;
/* lighting: the look pass's 10-bit 3D target (multisampled or not; shared like ms), its resolved colour and
 * depth, and the occlusion */
static struct {
    GLuint fbo, color, depth;
    GLuint rfbo, rtex;    /* the resolved colour (RGB10_A2) */
    GLuint dfbo, dtex;    /* the resolved depth (a texture, for the occlusion) */
    GLuint afbo, atex;    /* the occlusion (R8) */
    int w, h, samples;
    int on;
    int broken;
} lk;
static GLuint ao_prog, ao_apply_prog, look_prog;
static struct {
    GLint rect, depth, cam, geo, ao;
} ua;
static struct {
    GLint rect, depth, ao, ao_tex, max;
} uap;
static struct {
    GLint rect, image, look, vp, seed, show, ao_tex;
} ul;
static GLint max_samples;
static struct {
    GLint screen, proj, depth, ps1, vram, filter, aniso, soft, pass, target_h, fog, fog_rgb, wide, view, deband, fog_radial;
} us;
static GLint uq_rect, uq_image, uq_flip, uq_box, uq_origin, uv_rect, uv_vram, uv_src, uv_mode, uv_scale;

static GLuint compile(GLenum type, const char *header, const char *src) {
    const char *parts[2] = { header, src };
    GLuint s = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(s, 2, parts, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];

        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "[render] GL shader: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link(const char *header, const char *vs_src, const char *fs_src) {
    GLuint vs = compile(GL_VERTEX_SHADER, header, vs_src), fs = compile(GL_FRAGMENT_SHADER, header, fs_src), p;
    GLint ok = 0;

    if (vs == 0 || fs == 0) {
        return 0;
    }
    p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!ok) {
        char log[2048];

        glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "[render] GL program: %s\n", log);
        return 0;
    }
    return p;
}

static void tex_params(GLenum filter) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static int gl_init(int es) {
    const char *header = es ? "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                              "precision highp usampler2D;\nprecision highp sampler2D;\n"
                            : "#version 330 core\n";

#define LOAD(ret, name, args)                                                                      \
    gl##name = (ret(GLCALL *) args)SDL_GL_GetProcAddress("gl" #name);                              \
    if (gl##name == NULL) {                                                                        \
        fprintf(stderr, "[render] GL: no gl" #name "\n");                                          \
        return -1;                                                                                 \
    }
    GL_FUNCTIONS(LOAD)
#undef LOAD

    scene_prog = link(header, scene_vs, scene_fs);
    quad_prog = link(header, quad_vs, quad_fs);
    vram_prog = link(header, quad_vs, vram_fs);
    if (scene_prog == 0 || quad_prog == 0 || vram_prog == 0) {
        return -1;
    }
    /* lighting: without these the look pass is off (the picture as before) */
    ao_prog = link(header, quad_vs, ao_fs);
    ao_apply_prog = link(header, quad_vs, ao_apply_fs);
    look_prog = link(header, quad_vs, look_fs);
    if (ao_prog == 0 || ao_apply_prog == 0 || look_prog == 0) {
        fprintf(stderr, "[render] GL: the lighting passes did not build: dither, darkness, occlusion off\n");
        lk.broken = 1;
    } else {
        ua.rect = glGetUniformLocation(ao_prog, "u_rect");
        ua.depth = glGetUniformLocation(ao_prog, "u_depth_tex");
        ua.cam = glGetUniformLocation(ao_prog, "u_cam");
        ua.geo = glGetUniformLocation(ao_prog, "u_geo");
        ua.ao = glGetUniformLocation(ao_prog, "u_ao");
        uap.rect = glGetUniformLocation(ao_apply_prog, "u_rect");
        uap.depth = glGetUniformLocation(ao_apply_prog, "u_depth_tex");
        uap.ao_tex = glGetUniformLocation(ao_apply_prog, "u_ao_tex");
        uap.ao = glGetUniformLocation(ao_apply_prog, "u_ao");
        uap.max = glGetUniformLocation(ao_apply_prog, "u_max");
        ul.rect = glGetUniformLocation(look_prog, "u_rect");
        ul.image = glGetUniformLocation(look_prog, "u_image");
        ul.look = glGetUniformLocation(look_prog, "u_look");
        ul.vp = glGetUniformLocation(look_prog, "u_vp");
        ul.seed = glGetUniformLocation(look_prog, "u_seed");
        ul.show = glGetUniformLocation(look_prog, "u_show");
        ul.ao_tex = glGetUniformLocation(look_prog, "u_ao_tex");
    }
    us.screen = glGetUniformLocation(scene_prog, "u_screen");
    us.proj = glGetUniformLocation(scene_prog, "u_proj");
    us.depth = glGetUniformLocation(scene_prog, "u_depth");
    us.ps1 = glGetUniformLocation(scene_prog, "u_ps1");
    us.vram = glGetUniformLocation(scene_prog, "u_vram");
    us.filter = glGetUniformLocation(scene_prog, "u_filter");
    us.aniso = glGetUniformLocation(scene_prog, "u_aniso");
    us.soft = glGetUniformLocation(scene_prog, "u_soft");
    us.pass = glGetUniformLocation(scene_prog, "u_pass");
    us.target_h = glGetUniformLocation(scene_prog, "u_target_h");
    us.fog = glGetUniformLocation(scene_prog, "u_fog");
    us.fog_rgb = glGetUniformLocation(scene_prog, "u_fog_rgb");
    us.wide = glGetUniformLocation(scene_prog, "u_wide");
    us.view = glGetUniformLocation(scene_prog, "u_view");
    us.deband = glGetUniformLocation(scene_prog, "u_deband");
    us.fog_radial = glGetUniformLocation(scene_prog, "u_fog_radial");
    uq_rect = glGetUniformLocation(quad_prog, "u_rect");
    uq_image = glGetUniformLocation(quad_prog, "u_image");
    uq_flip = glGetUniformLocation(quad_prog, "u_flip");
    uq_box = glGetUniformLocation(quad_prog, "u_box");
    uq_origin = glGetUniformLocation(quad_prog, "u_origin");
    uv_rect = glGetUniformLocation(vram_prog, "u_rect");
    uv_vram = glGetUniformLocation(vram_prog, "u_vram");
    uv_src = glGetUniformLocation(vram_prog, "u_src");
    uv_mode = glGetUniformLocation(vram_prog, "u_mode");
    uv_scale = glGetUniformLocation(vram_prog, "u_scale");
    max_samples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &max_samples);

    /* the VRAM mirror (unit 1, so unit 0 stays free for the platform's own present) */
    glGenTextures(1, &vram_tex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, vram_tex);
    tex_params(GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, VRAM_STORE_W, VRAM_STORE_H, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, vram_store);
    glActiveTexture(GL_TEXTURE0);

    glGenTextures(1, &overlay_tex);
    glBindTexture(GL_TEXTURE_2D, overlay_tex);
    tex_params(GL_NEAREST);

    glGenVertexArrays(1, &vao);
    glGenVertexArrays(1, &empty_vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(RGpuVertex), (const void *)offsetof(RGpuVertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(RGpuVertex), (const void *)offsetof(RGpuVertex, u));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(RGpuVertex), (const void *)offsetof(RGpuVertex, r));
    glEnableVertexAttribArray(3);
    glVertexAttribIPointer(3, 4, GL_UNSIGNED_SHORT, sizeof(RGpuVertex), (const void *)offsetof(RGpuVertex, tpage));
    glEnableVertexAttribArray(4);
    glVertexAttribIPointer(4, 4, GL_UNSIGNED_BYTE, sizeof(RGpuVertex), (const void *)offsetof(RGpuVertex, uv_min));
    glBindVertexArray(0);
    ready = 1;
    return 0;
}

/* The objects are forgotten, not deleted: the context goes with them right after (display_gl.c), and a later gl_init
 * on a new context (the F1 menu's Graphics API switched back) makes every one again. */
static void gl_shutdown(void) {
    ready = 0;
    memset(targets, 0, sizeof targets);
    memset(&ms, 0, sizeof ms);
    memset(&lk, 0, sizeof lk);
    overlay_w = overlay_h = 0;
    bound = -1;
    view_x = view_w = 0;
}

static void gl_upload_vram(const unsigned short *vram, const VramRect *rects, int n) {
    int i;

    if (!ready || n <= 0) {
        return;
    }
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, vram_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, VRAM_STORE_W);
    for (i = 0; i < n; i++) {
        const VramRect *r = &rects[i];

        glTexSubImage2D(GL_TEXTURE_2D, 0, r->x, r->y, r->w, r->h, GL_RED_INTEGER, GL_UNSIGNED_SHORT,
            vram + (size_t)r->y * VRAM_STORE_W + (size_t)r->x);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glActiveTexture(GL_TEXTURE0);
}

static int target_alloc(Target *t, int w, int h) {
    if (t->fbo != 0 && t->w == w && t->h == h) {
        return 0;
    }
    if (t->fbo == 0) {
        glGenFramebuffers(1, &t->fbo);
        glGenTextures(1, &t->color);
        glGenRenderbuffers(1, &t->depth);
    }
    glBindTexture(GL_TEXTURE_2D, t->color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    tex_params(GL_LINEAR);
    glBindRenderbuffer(GL_RENDERBUFFER, t->depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t->depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "[render] GL: render target %dx%d incomplete\n", w, h);
        return -1;
    }
    t->w = w;
    t->h = h;
    return 0;
}

static int gl_begin(int slot, int w, int h, const float clear_rgb[3]) {
    Target *t;

    int fresh;

    if (!ready || slot < 0 || slot >= RENDER_TARGETS || w <= 0 || h <= 0) {
        return -1;
    }
    t = &targets[slot];
    fresh = t->fbo == 0 || t->w != w || t->h != h;
    if (target_alloc(t, w, h) != 0) {
        return -1;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    bound = slot;
    ms.on = 0;
    view_x = 0;
    view_w = 0;
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(1);
    glClearDepthf(1.0f);
    if (clear_rgb != NULL || fresh) {
        glClearColor(clear_rgb != NULL ? clear_rgb[0] : 0.0f, clear_rgb != NULL ? clear_rgb[1] : 0.0f,
            clear_rgb != NULL ? clear_rgb[2] : 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else {
        glClear(GL_DEPTH_BUFFER_BIT);
    }
    return 0;
}

static void gl_clear_depth(void) {
    glDepthMask(1);
    glClear(GL_DEPTH_BUFFER_BIT);
}

/* the viewport and scissor of the view (the bound target's height, columns view_x .. + view_w) */
static void apply_view(void) {
    const Target *t = &targets[bound];

    if (view_w > 0) {
        glViewport(view_x, 0, view_w, t->h);
        glScissor(view_x, 0, view_w, t->h);
        glEnable(GL_SCISSOR_TEST);
    } else {
        glViewport(0, 0, t->w, t->h);
        glDisable(GL_SCISSOR_TEST);
    }
}

static void gl_view(int x, int w, const float clear_rgb[3]) {
    if (!ready || bound < 0) {
        return;
    }
    if (w > 0 && (x < 0 || x + w > targets[bound].w)) {
        x = 0;
        w = targets[bound].w;
    }
    view_x = w > 0 ? x : 0;
    view_w = w > 0 ? w : 0;
    apply_view();
    if (clear_rgb != NULL) {
        glClearColor(clear_rgb[0], clear_rgb[1], clear_rgb[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
}

static void quad(GLuint tex, int flip, float x0, float y0, float x1, float y1);

static int gl_ms_begin(int samples, const float clear_rgb[3]) {
    const Target *t;

    if (!ready || bound < 0 || ms.broken || samples < 2 || max_samples < 2) {
        return -1;
    }
    t = &targets[bound];
    samples = samples > max_samples ? max_samples : samples;
    if (ms.fbo == 0 || ms.w < t->w || ms.h < t->h || ms.samples != samples) {
        int w = ms.w > t->w ? ms.w : t->w, h = ms.h > t->h ? ms.h : t->h;

        if (ms.fbo == 0) {
            glGenFramebuffers(1, &ms.fbo);
            glGenRenderbuffers(1, &ms.color);
            glGenRenderbuffers(1, &ms.depth);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, ms.color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
        glBindRenderbuffer(GL_RENDERBUFFER, ms.depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, ms.fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, ms.color);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, ms.depth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            fprintf(stderr, "[render] GL: %dx MSAA target %dx%d incomplete: MSAA off\n", samples, w, h);
            ms.broken = 1;
            glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
            apply_view();
            return -1;
        }
        ms.w = w;
        ms.h = h;
        ms.samples = samples;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, ms.fbo);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, t->w, t->h);
    glDepthMask(1);
    glClearDepthf(1.0f);
    if (clear_rgb != NULL) {
        glClearColor(clear_rgb[0], clear_rgb[1], clear_rgb[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else {
        /* the picture so far (its base: the last picture, a VRAM rectangle, the saved screen) */
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glBindTexture(GL_TEXTURE_2D, t->color);
        tex_params(GL_NEAREST);
        quad(t->color, 1, -1.0f, 1.0f, 1.0f, -1.0f);
    }
    ms.on = 1;
    apply_view();
    return 0;
}

static void gl_ms_resolve(void) {
    const Target *t;

    if (!ready || bound < 0 || !ms.on) {
        return;
    }
    t = &targets[bound];
    ms.on = 0;
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, ms.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t->fbo);
    glBlitFramebuffer(0, 0, t->w, t->h, 0, 0, t->w, t->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    apply_view();
}

/* ---- lighting: the look pass (docs/M2_LIGHTING.md) ----------------------------------------------- */

static void tex_storage(GLuint tex, GLint internal, int w, int h, GLenum format, GLenum type) {
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, type, NULL);
    tex_params(GL_NEAREST);
}

static int fbo_with(GLuint *fbo, GLenum attachment, GLuint tex) {
    if (*fbo == 0) {
        glGenFramebuffers(1, fbo);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, tex, 0);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE ? 0 : -1;
}

/* one full-target quad with the bound program (u_rect at `rect`) */
static void look_quad(GLint rect) {
    glUniform4f(rect, -1.0f, 1.0f, 1.0f, -1.0f);
    glBindVertexArray(empty_vao);
    glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
    glBindVertexArray(0);
}

static int gl_look_begin(int samples, const float clear_rgb[3]) {
    const Target *t;

    if (!ready || bound < 0 || lk.broken) {
        return -1;
    }
    t = &targets[bound];
    samples = samples < 2 || max_samples < 2 ? 0 : samples > max_samples ? max_samples : samples;
    if (lk.fbo == 0 || lk.w < t->w || lk.h < t->h || lk.samples != samples) {
        int w = lk.w > t->w ? lk.w : t->w, h = lk.h > t->h ? lk.h : t->h, bad = 0;

        if (lk.fbo == 0) {
            glGenFramebuffers(1, &lk.fbo);
            glGenRenderbuffers(1, &lk.color);
            glGenRenderbuffers(1, &lk.depth);
            glGenTextures(1, &lk.rtex);
            glGenTextures(1, &lk.dtex);
            glGenTextures(1, &lk.atex);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, lk.color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGB10_A2, w, h);
        glBindRenderbuffer(GL_RENDERBUFFER, lk.depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, lk.fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, lk.color);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, lk.depth);
        bad |= glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE;
        tex_storage(lk.rtex, GL_RGB10_A2, w, h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV);
        tex_storage(lk.dtex, GL_DEPTH_COMPONENT24, w, h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT);
        tex_storage(lk.atex, GL_R8, w, h, GL_RED, GL_UNSIGNED_BYTE);
        bad |= fbo_with(&lk.rfbo, GL_COLOR_ATTACHMENT0, lk.rtex) != 0;
        bad |= fbo_with(&lk.dfbo, GL_DEPTH_ATTACHMENT, lk.dtex) != 0;
        bad |= fbo_with(&lk.afbo, GL_COLOR_ATTACHMENT0, lk.atex) != 0;
        if (bad) {
            fprintf(stderr, "[render] GL: the lighting target %dx%d (%d samples) incomplete: dither, darkness, "
                            "occlusion off\n", w, h, samples);
            lk.broken = 1;
            glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
            apply_view();
            return -1;
        }
        lk.w = w;
        lk.h = h;
        lk.samples = samples;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, lk.fbo);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, t->w, t->h);
    glDepthMask(1);
    glClearDepthf(1.0f);
    if (clear_rgb != NULL) {
        glClearColor(clear_rgb[0], clear_rgb[1], clear_rgb[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else {
        /* the picture so far (its base), as ms_begin */
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glBindTexture(GL_TEXTURE_2D, t->color);
        tex_params(GL_NEAREST);
        quad(t->color, 1, -1.0f, 1.0f, 1.0f, -1.0f);
    }
    lk.on = 1;
    apply_view();
    return 0;
}

static void gl_look_scene(const RUniforms *u) {
    const Target *t;

    if (!ready || bound < 0 || !lk.on || u->look.ssao <= 0.0f) {
        return;
    }
    t = &targets[bound];
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    /* the scene's depth, resolved (one sample) into a texture */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, lk.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, lk.dfbo);
    glBlitFramebuffer(0, 0, t->w, t->h, 0, 0, t->w, t->h, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    /* the occlusion */
    glBindFramebuffer(GL_FRAMEBUFFER, lk.afbo);
    glViewport(0, 0, t->w, t->h);
    glUseProgram(ao_prog);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, lk.dtex);
    glUniform1i(ua.depth, 2);
    glUniform4f(ua.cam, u->proj.h, u->proj.ofs_x, u->proj.ofs_y, u->wide > 1.0f ? u->wide : 1.0f);
    glUniform4f(ua.geo, u->screen_w, u->screen_h, (float)t->w, (float)t->h);
    glUniform3f(ua.ao, u->near_z, u->far_z, 1000.0f);
    look_quad(ua.rect);
    /* blurred and multiplied into the scene */
    glBindFramebuffer(GL_FRAMEBUFFER, lk.fbo);
    apply_view();
    glUseProgram(ao_apply_prog);
    glActiveTexture(GL_TEXTURE0 + 3);
    glBindTexture(GL_TEXTURE_2D, lk.atex);
    glUniform1i(uap.depth, 2);
    glUniform1i(uap.ao_tex, 3);
    glUniform4f(uap.ao, u->near_z, u->far_z, u->look.ssao, (float)t->h);
    glUniform2i(uap.max, t->w - 1, t->h - 1);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_DST_COLOR, GL_ZERO);
    look_quad(uap.rect);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
}

static void gl_look_resolve(const RUniforms *u) {
    const Target *t;
    GLint vp[4];

    if (!ready || bound < 0 || !lk.on) {
        return;
    }
    t = &targets[bound];
    lk.on = 0;
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, lk.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, lk.rfbo);
    glBlitFramebuffer(0, 0, t->w, t->h, 0, 0, t->w, t->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    apply_view();
    glGetIntegerv(0x0BA2 /* GL_VIEWPORT */, vp);
    glUseProgram(look_prog);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, lk.rtex);
    glUniform1i(ul.image, 2);
    glUniform4f(ul.look, u->look.darkness, u->look.vignette, u->look.grain, u->look.dither ? 1.0f : 0.0f);
    glUniform4f(ul.vp, (float)vp[0], (float)vp[1], (float)vp[2], (float)vp[3]);
    glUniform1i(ul.seed, (GLint)(u->look.seed & 0x7fffffffu));
    glActiveTexture(GL_TEXTURE0 + 3);
    glBindTexture(GL_TEXTURE_2D, lk.atex);
    glUniform1i(ul.ao_tex, 3);
    glUniform1i(ul.show, u->view == 3 && u->look.ssao > 0.0f);
    look_quad(ul.rect);
    glActiveTexture(GL_TEXTURE0);
}

static void set_blend(int blend) {
    switch (blend) {
    case RB_BLEND_OFF:
        glDisable(GL_BLEND);
        break;
    case RB_BLEND_HALF:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        break;
    case RB_BLEND_ADD:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        break;
    case RB_BLEND_SUB:
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
        glBlendFunc(GL_ONE, GL_ONE);
        break;
    }
}

static void gl_draw(const RGpuVertex *v, int nverts, const RBatch *batches, int nbatches, const RUniforms *u) {
    int i, last_blend = -1, last_test = -1, last_write = -1, last_pass = -1;

    if (!ready || bound < 0 || nverts <= 0 || nbatches <= 0) {
        return;
    }
    glUseProgram(scene_prog);
    glUniform2f(us.screen, u->screen_w, u->screen_h);
    glUniform3f(us.proj, u->proj.h, u->proj.ofs_x, u->proj.ofs_y);
    glUniform2f(us.depth, u->near_z, u->far_z);
    glUniform1i(us.ps1, u->ps1_look);
    glUniform1i(us.filter, u->filter);
    glUniform1i(us.aniso, u->ps1_look || u->aniso < 1 ? 1 : u->aniso);
    glUniform1f(us.soft, u->soft < 0.0f ? 0.0f : u->soft > 1.0f ? 1.0f : u->soft);
    glUniform1f(us.target_h, (float)targets[bound].h);
    glUniform4f(us.fog, u->fog.near_z, u->fog.far_z, u->fog.on ? 1.0f : 0.0f, (float)u->fog.tint);
    glUniform3f(us.fog_rgb, u->fog.rgb[0], u->fog.rgb[1], u->fog.rgb[2]);
    glUniform1f(us.wide, u->wide > 1.0f ? u->wide : 1.0f);
    glUniform1i(us.view, u->ps1_look ? 0 : u->view);
    glUniform1i(us.deband, u->ps1_look ? 0 : u->deband);
    glUniform1i(us.fog_radial, u->ps1_look ? 0 : u->fog_radial);
    glUniform1i(us.vram, 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, vram_tex);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nverts * (GLsizeiptr)sizeof *v, NULL, GL_STREAM_DRAW); /* orphan */
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nverts * (GLsizeiptr)sizeof *v, v, GL_STREAM_DRAW);
    glDepthFunc(GL_LEQUAL);
    for (i = 0; i < nbatches; i++) {
        const RBatch *b = &batches[i];

        if (b->blend != last_blend) {
            set_blend(b->blend);
            last_blend = b->blend;
        }
        if (b->depth_test != last_test) {
            if (b->depth_test) {
                glEnable(GL_DEPTH_TEST);
            } else {
                glDisable(GL_DEPTH_TEST);
            }
            last_test = b->depth_test;
        }
        if (b->depth_write != last_write) {
            glDepthMask(b->depth_write ? 1 : 0);
            last_write = b->depth_write;
        }
        if (b->pass != last_pass) {
            glUniform1i(us.pass, b->pass);
            last_pass = b->pass;
        }
        glDrawArrays(GL_TRIANGLES, b->first, b->count);
    }
    glDisable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(1);
    glBindVertexArray(0);
}

static void gl_vram_view(void) {
    if (!ready || bound < 0) {
        return;
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(vram_prog);
    glUniform4f(uv_rect, -1.0f, 1.0f, 1.0f, -1.0f);
    glUniform4f(uv_src, 0.0f, 0.0f, 1024.0f, 512.0f);
    glUniform1i(uv_mode, 0);
    glUniform1i(uv_vram, 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, vram_tex);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(empty_vao);
    glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
    glBindVertexArray(0);
}

static int gl_read_rgba(int slot, unsigned char *out, int max_bytes, int *w, int *h) {
    Target *t;
    int y, row;

    if (!ready || slot < 0 || slot >= RENDER_TARGETS || targets[slot].fbo == 0) {
        return -1;
    }
    t = &targets[slot];
    /* (the targets always hold the resolved picture: MSAA is resolved before the 2D, ms_resolve) */
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    bound = slot;
    ms.on = 0;
    view_w = 0;
    glDisable(GL_SCISSOR_TEST);
    if (t->w * t->h * 4 > max_bytes) {
        return -1;
    }
    *w = t->w;
    *h = t->h;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, t->w, t->h, GL_RGBA, GL_UNSIGNED_BYTE, out);
    /* GL's rows are bottom-up */
    row = t->w * 4;
    for (y = 0; y < t->h / 2; y++) {
        unsigned char *a = out + (size_t)y * (size_t)row, *b = out + (size_t)(t->h - 1 - y) * (size_t)row;
        int i;

        for (i = 0; i < row; i++) {
            unsigned char c = a[i];

            a[i] = b[i];
            b[i] = c;
        }
    }
    return 0;
}

static void quad(GLuint tex, int flip, float x0, float y0, float x1, float y1) {
    glUseProgram(quad_prog);
    glUniform4f(uq_rect, x0, y0, x1, y1);
    glUniform1i(uq_image, 0);
    glUniform1i(uq_flip, flip);
    glUniform1i(uq_box, 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBindVertexArray(empty_vao);
    glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
    glBindVertexArray(0);
}

static void gl_blit(int src) {
    if (!ready || bound < 0 || src < 0 || src >= RENDER_TARGETS || src == bound || targets[src].fbo == 0) {
        return;
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindTexture(GL_TEXTURE_2D, targets[src].color);
    tex_params(targets[src].w == targets[bound].w && targets[src].h == targets[bound].h ? GL_NEAREST : GL_LINEAR);
    quad(targets[src].color, 1, -1.0f, 1.0f, 1.0f, -1.0f);
}

static void gl_vram_rect(int x, int y, int w, int h, int flags) {
    if (!ready || bound < 0 || w <= 0 || h <= 0) {
        return;
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(vram_prog);
    glUniform4f(uv_rect, -1.0f, 1.0f, 1.0f, -1.0f);
    glUniform4f(uv_src, (float)x, (float)y, (float)w, (float)h);
    glUniform1i(uv_mode, flags & (R_VRAM_RECT_24 | R_VRAM_RECT_BILINEAR | R_VRAM_RECT_SHARP));
    glUniform2f(uv_scale, (float)(view_w > 0 ? view_w : targets[bound].w) / (float)w, (float)targets[bound].h / (float)h);
    glUniform1i(uv_vram, 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, vram_tex);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(empty_vao);
    glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
    glBindVertexArray(0);
}

static void gl_present(unsigned int fbo, int full_w, int full_h, int x, int y, int w, int h, int nearest,
    const unsigned char *overlay, int ow, int oh, int ov_x, int ov_w) {
    const Target *t = &targets[0];
    int box = 1;

    if (!ready || t->fbo == 0) {
        return;
    }
    /* supersampling: a target an integer multiple of the rectangle is box-filtered down */
    if (w > 0 && h > 0 && t->w % w == 0 && t->h % h == 0 && t->w / w == t->h / h && t->w / w > 1 && t->w / w <= 4) {
        box = t->w / w;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    bound = -1;
    ms.on = 0;
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, full_w, full_h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(x, full_h - y - h, w, h);
    glBindTexture(GL_TEXTURE_2D, t->color);
    tex_params(nearest ? GL_NEAREST : GL_LINEAR);
    if (box > 1) {
        glUseProgram(quad_prog);
        glUniform1i(uq_box, box);
        glUniform2i(uq_origin, x, full_h - y - h);
        glUniform4f(uq_rect, -1.0f, 1.0f, 1.0f, -1.0f);
        glUniform1i(uq_image, 0);
        glUniform1i(uq_flip, 1);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(empty_vao);
        glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
        glBindVertexArray(0);
        glUniform1i(uq_box, 1);
    } else {
        quad(t->color, 1, -1.0f, 1.0f, 1.0f, -1.0f);
    }
    if (overlay != NULL && ow > 0 && oh > 0) {
        if (ov_w > 0 && ov_x >= 0 && ov_x + ov_w <= w) {
            glViewport(x + ov_x, full_h - y - h, ov_w, h); /* (the OSD's 4:3 line in the middle) */
        }
        glBindTexture(GL_TEXTURE_2D, overlay_tex);
        if (ow != overlay_w || oh != overlay_h) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ow, oh, 0, GL_RGBA, GL_UNSIGNED_BYTE, overlay);
            overlay_w = ow;
            overlay_h = oh;
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ow, oh, GL_RGBA, GL_UNSIGNED_BYTE, overlay);
        }
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        quad(overlay_tex, 0, -1.0f, 1.0f, 1.0f, -1.0f);
        glDisable(GL_BLEND);
    }
    glViewport(0, 0, full_w, full_h);
}

static void gl_finish(void) {
    if (ready) {
        glFinish();
    }
}

const RenderBackend render_backend_gl = {
    "gl",
    gl_init,
    gl_shutdown,
    gl_upload_vram,
    gl_begin,
    gl_blit,
    gl_vram_rect,
    gl_clear_depth,
    gl_view,
    gl_ms_begin,
    gl_ms_resolve,
    gl_look_begin,
    gl_look_scene,
    gl_look_resolve,
    gl_draw,
    gl_vram_view,
    gl_read_rgba,
    gl_present,
    gl_finish,
};
