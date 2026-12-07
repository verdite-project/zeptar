#version 450
#extension GL_GOOGLE_include_directive : require
// A VRAM rectangle as 15-bit (or 24-bit) colour over the rectangle: render_gl.c's vram_fs, the same code.
#include "quad.glsl"

#define u_src pc.a      // the VRAM rectangle shown: x (halfwords), y, w (pixels), h
#define u_scale pc.b.xy // output pixels per rectangle pixel (sharp bilinear)
#define u_mode pc.i.x   // bit 0: 24-bit; bit 1: bilinear; bit 2: sharp bilinear

layout(location = 0) in vec2 v_uv;
layout(set = 0, binding = 0) uniform usampler2D u_vram;
layout(location = 0) out vec4 o_color;
uint hw(int x, int y) { return texelFetch(u_vram, ivec2(x & 1023, y & 511), 0).r; }
/* the colour of pixel p of the rectangle (clamped to it) */
vec3 pixel(ivec2 p) {
    p = clamp(p, ivec2(0), ivec2(u_src.zw) - 1);
    int x = int(u_src.x), y = int(u_src.y) + p.y;
    if ((u_mode & 1) != 0) {
        int b = x * 2 + p.x * 3;
        uint w = hw(b >> 1, y) | (hw((b >> 1) + 1, y) << 16);
        w >>= uint((b & 1) * 8);
        return vec3(float(w & 255u), float((w >> 8) & 255u), float((w >> 16) & 255u)) / 255.0;
    }
    uint c = hw(x + p.x, y);
    return vec3(float(c & 31u), float((c >> 5) & 31u), float((c >> 10) & 31u)) / 31.0;
}
void main() {
    vec2 at = v_uv * u_src.zw;
    if ((u_mode & 4) != 0) {
        /* sharp bilinear: each texel an integer-scaled block, blended only across its edge's output
         * pixels (no shimmer at non-integer scales, no blur) */
        vec2 k = max(floor(u_scale), vec2(1.0));
        vec2 t = floor(at), d = at - t - 0.5;
        vec2 r = 0.5 - 0.5 / k;
        at = t + (d - clamp(d, -r, r)) * k + 0.5;
    }
    if ((u_mode & 6) != 0) {
        vec2 q = at - 0.5, f = fract(q);
        ivec2 p = ivec2(floor(q));
        vec3 top = mix(pixel(p), pixel(p + ivec2(1, 0)), f.x);
        vec3 bottom = mix(pixel(p + ivec2(0, 1)), pixel(p + ivec2(1, 1)), f.x);
        o_color = vec4(mix(top, bottom, f.y), 1.0);
    } else {
        o_color = vec4(pixel(ivec2(min(floor(at), u_src.zw - 1.0))), 1.0);
    }
}
