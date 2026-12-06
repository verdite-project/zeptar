#version 450
#extension GL_GOOGLE_include_directive : require
// Ambient occlusion from the 3D's depth: render_gl.c's ao_fs, the same code in GL's rows.
// GL's window coordinates count rows from the bottom; Vulkan's from the top. This pass works in GL's, as render_gl.c's
// does, so its noise, blur and pattern land on the same pixels: pixel_gl() is the fragment's pixel in GL's rows, and
// fetch_gl reads a texture (top row first) at a pixel given in GL's rows.
#include "quad.glsl"

#define u_cam pc.a // H, ofs_x, ofs_y, wide
#define u_geo pc.b // the logical screen w, h; the target w, h
#define u_ao pc.c  // near, far, radius (GTE units)

layout(location = 0) in vec2 v_uv;
layout(set = 0, binding = 1) uniform sampler2D u_depth_tex; // the scene's depth (vk_backend.c's copy, R32F)
layout(location = 0) out vec4 o_color;
int target_h() { return int(u_geo.w); }
ivec2 pixel_gl() { return ivec2(int(gl_FragCoord.x), target_h() - 1 - int(gl_FragCoord.y)); }
vec4 fetch_gl(sampler2D t, ivec2 p, int lod) { return texelFetch(t, ivec2(p.x, target_h() - 1 - p.y), lod); }
vec3 view_at(ivec2 p) {
    float d = fetch_gl(u_depth_tex, p, 0).r;
    float n = u_ao.x, f = u_ao.y;
    float z = 2.0 * f * n / ((f + n) - (d * 2.0 - 1.0) * (f - n));
    vec2 ndc = (vec2(p) + 0.5) / u_geo.zw * 2.0 - 1.0;
    float sx = (ndc.x * u_cam.w + 1.0) * 0.5 * u_geo.x, sy = (1.0 - ndc.y) * 0.5 * u_geo.y;
    return vec3((sx - u_cam.y) * z / u_cam.x, (sy - u_cam.z) * z / u_cam.x, z);
}
const int bayer[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
void main() {
    ivec2 p = pixel_gl(), hi = ivec2(u_geo.zw) - 1;
    if (fetch_gl(u_depth_tex, p, 0).r >= 1.0) { o_color = vec4(1.0); return; }
    vec3 P = view_at(p);
    vec3 l = view_at(max(p - ivec2(1, 0), ivec2(0))), r = view_at(min(p + ivec2(1, 0), hi));
    vec3 b = view_at(max(p - ivec2(0, 1), ivec2(0))), t = view_at(min(p + ivec2(0, 1), hi));
    vec3 dx = abs(r.z - P.z) < abs(P.z - l.z) ? r - P : P - l;
    vec3 dy = abs(t.z - P.z) < abs(P.z - b.z) ? t - P : P - b;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, P) > 0.0) N = -N;
    float R = u_ao.z;
    float rpx = R * u_cam.x / P.z * (u_geo.w / u_geo.y);
    if (rpx < 2.0) { o_color = vec4(1.0); return; }
    rpx = min(rpx, u_geo.w * 0.2);
    int k = bayer[(p.y & 3) * 4 + (p.x & 3)];
    float a0 = float(k) / 16.0 * 6.2831853, jit = fract(float(k) * 0.618034);
    float occ = 0.0;
    for (int i = 0; i < 12; i++) {
        float s = (float(i) + jit) / 12.0;
        float a = a0 + float(i) * 2.3999632;
        vec2 o = vec2(cos(a), sin(a)) * rpx * (0.1 + 0.9 * s);
        vec3 v = view_at(clamp(p + ivec2(floor(o + 0.5)), ivec2(0), hi)) - P;
        float vv = dot(v, v);
        float h = dot(v, N) * inversesqrt(vv + 1.0);
        occ += max(h - 0.1, 0.0) * max(0.0, 1.0 - vv / (R * R));
    }
    o_color = vec4(vec3(clamp(1.0 - occ / 12.0 * 3.0, 0.0, 1.0)), 1.0);
}
