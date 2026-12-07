#version 450
#extension GL_GOOGLE_include_directive : require
// The occlusion blurred and multiplied into the 3D (blend DST_COLOR, ZERO): render_gl.c's ao_apply_fs, the same
// code in GL's rows.
// GL's window coordinates count rows from the bottom; Vulkan's from the top. This pass works in GL's, as render_gl.c's
// does, so its noise, blur and pattern land on the same pixels: pixel_gl() is the fragment's pixel in GL's rows, and
// fetch_gl reads a texture (top row first) at a pixel given in GL's rows.
#include "quad.glsl"

#define u_ao pc.a       // near, far, strength, target h
#define u_max pc.i.xy   // the last pixel of the target

layout(location = 0) in vec2 v_uv;
layout(set = 0, binding = 1) uniform sampler2D u_depth_tex;
layout(set = 0, binding = 2) uniform sampler2D u_ao_tex;
layout(location = 0) out vec4 o_color;
int target_h() { return int(u_ao.w); }
ivec2 pixel_gl() { return ivec2(int(gl_FragCoord.x), target_h() - 1 - int(gl_FragCoord.y)); }
vec4 fetch_gl(sampler2D t, ivec2 p, int lod) { return texelFetch(t, ivec2(p.x, target_h() - 1 - p.y), lod); }
float lin(float d) { return 2.0 * u_ao.y * u_ao.x / ((u_ao.y + u_ao.x) - (d * 2.0 - 1.0) * (u_ao.y - u_ao.x)); }
void main() {
    ivec2 p = pixel_gl();
    float d0 = fetch_gl(u_depth_tex, p, 0).r;
    if (d0 >= 1.0) { o_color = vec4(1.0); return; }
    float z0 = lin(d0), sum = 0.0, wsum = 0.0;
    for (int j = -2; j < 2; j++) {
        for (int i = -2; i < 2; i++) {
            ivec2 q = clamp(p + ivec2(i, j), ivec2(0), u_max);
            float w = abs(lin(fetch_gl(u_depth_tex, q, 0).r) - z0) < 0.05 * z0 ? 1.0 : 0.0;
            sum += fetch_gl(u_ao_tex, q, 0).r * w;
            wsum += w;
        }
    }
    float ao = wsum > 0.0 ? sum / wsum : 1.0;
    o_color = vec4(vec3(mix(1.0, ao, u_ao.z)), 1.0);
}
