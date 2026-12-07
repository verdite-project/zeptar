#version 450
#extension GL_GOOGLE_include_directive : require
// The scene's vertex shader: render_gl.c's scene_vs, in Vulkan's clip space (y down, depth 0..1).
#include "scene.glsl"

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
layout(location = 3) in uvec4 a_info;   // tpage, clut, flags
layout(location = 4) in uvec4 a_uvrect; // the primitive's texel rectangle: u0, v0, u1, v1

// a PS1 pixel is sampled at its corner, the GPU's at its centre: geometry moves by half a pixel, a little less, so
// that edges never pass exactly through a centre (render_gl.c)
const float PIX = 0.5 - 1.0 / 256.0;

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec3 v_uvq;
layout(location = 2) out float v_z;  // camera z (R_SPACE_VIEW): the depth cue's input
layout(location = 3) out vec3 v_pos; // the camera-space position (R_SPACE_VIEW): the radial depth cue
layout(location = 4) flat out uvec4 v_info;
layout(location = 5) flat out uvec4 v_uvrect;

void main() {
    uint flags = a_info.z;
    vec2 screen = pc.screen.xy;
    float wide = pc.screen.z;
    v_z = a_pos.z;
    v_pos = a_pos;
    // GL's clip space first (y up, depth -1..1), exactly as render_gl.c; turned into Vulkan's at the end
    vec4 clip;
    if ((flags & 1u) != 0u) {
        // the GTE's projection: sx = ofs + H * x / z, in homogeneous form (w = z)
        float z = a_pos.z;
        float n = pc.depth.x, f = pc.depth.y;
        if (pc.mode.x != 0) {
            // the PS1 look: projected on the CPU's grid (whole logical pixels), affine
            float zz = max(z, n);
            vec2 s = floor(pc.proj.yz + pc.proj.x * a_pos.xy / zz) + PIX;
            clip = vec4(s.x / screen.x * 2.0 - 1.0, 1.0 - s.y / screen.y * 2.0, 0.0, 1.0);
            clip *= zz;
            clip.z = ((f + n) * zz - 2.0 * f * n) / (f - n);
        } else {
            vec2 s = pc.proj.yz * z + pc.proj.x * a_pos.xy + PIX * z;
            clip = vec4(s.x / screen.x * 2.0 - z, z - s.y / screen.y * 2.0, ((f + n) * z - 2.0 * f * n) / (f - n), z);
        }
        clip.x /= wide; // Hor+: the same H, a wider view
    } else {
        // logical pixels
        vec2 s = a_pos.xy + PIX;
        clip = vec4(s.x / screen.x * 2.0 - 1.0, 1.0 - s.y / screen.y * 2.0, 0.0, 1.0);
        // widescreen: the 4:3 screen sits in the middle (with the 3D), or at an edge, or across
        uint anchor = (flags >> 10) & 3u;
        if (anchor == 0u) clip.x /= wide;
        else if (anchor == 1u) clip.x = (clip.x + 1.0) / wide - 1.0;
        else if (anchor == 2u) clip.x = (clip.x - 1.0) / wide + 1.0;
    }
    // Vulkan's: y down; depth (z + w) / 2, so the stored depth is GL's window depth (0.5 * ndc + 0.5)
    gl_Position = vec4(clip.x, -clip.y, (clip.z + clip.w) * 0.5, clip.w);
    // affine in the PS1 look: interpolate (uv * w, w), divide per fragment
    float q = pc.mode.x != 0 ? clip.w : 1.0;
    v_uvq = vec3(a_uv * q, q);
    v_color = a_color * q;
    v_info = a_info;
    v_uvrect = a_uvrect;
}
