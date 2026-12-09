#version 450
#extension GL_GOOGLE_include_directive : require
// The look pass, the resolved 10-bit 3D into the 8-bit picture: render_gl.c's look_fs, the same code in GL's rows.
// GL's window coordinates count rows from the bottom; Vulkan's from the top. This pass works in GL's, as render_gl.c's
// does, so its noise, blur and pattern land on the same pixels: pixel_gl() is the fragment's pixel in GL's rows, and
// fetch_gl reads a texture (top row first) at a pixel given in GL's rows.
#include "quad.glsl"

#define u_look pc.a    // darkness, vignette, grain, dither (0..1)
#define u_vp pc.b      // the viewport: x, y (GL's: from the bottom), w, h
#define u_seed pc.i.x  // the grain's frame
#define u_show pc.i.y  // debug occlusion: the occlusion alone

layout(location = 0) in vec2 v_uv;
layout(set = 0, binding = 1) uniform sampler2D u_image;
layout(set = 0, binding = 2) uniform sampler2D u_ao_tex;
layout(location = 0) out vec4 o_color;
int target_h() { return pc.i.z; }
ivec2 pixel_gl() { return ivec2(int(gl_FragCoord.x), target_h() - 1 - int(gl_FragCoord.y)); }
vec4 fetch_gl(sampler2D t, ivec2 p, int lod) { return texelFetch(t, ivec2(p.x, target_h() - 1 - p.y), lod); }
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
uint hash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
void main() {
    ivec2 p = pixel_gl();
    vec2 frag = vec2(gl_FragCoord.x, float(target_h()) - gl_FragCoord.y); /* (GL's gl_FragCoord) */
    vec3 c = fetch_gl(u_image, p, 0).rgb;
    if (u_show != 0) { o_color = vec4(vec3(fetch_gl(u_ao_tex, p, 0).r), 1.0); return; }
    if (u_look.x > 0.0) c *= (1.0 - u_look.x) + u_look.x * c * 1.25 / (c + 0.25);
    if (u_look.y > 0.0) {
        float a = u_vp.z / u_vp.w;
        vec2 d = ((frag - u_vp.xy) / u_vp.zw - 0.5) * vec2(a, 1.0) / (0.5 * length(vec2(a, 1.0)));
        c *= 1.0 - u_look.y * 0.85 * smoothstep(0.25, 1.0, length(d));
    }
    if (u_look.z > 0.0) {
        // grain cells scale with the picture's height (one pixel at the 240-row native picture), so the grain looks the same at any resolution
        ivec2 g = ivec2(floor(vec2(p) / max(u_vp.w / 240.0, 1.0)));
        uint h = hash(uint(g.x) * 1973u + uint(g.y) * 9277u + uint(u_seed) * 26699u);
        float n = float(h & 0xffffu) / 65535.0 + float(h >> 16) / 65535.0 - 1.0;
        c = c * (1.0 + n * 0.7 * u_look.z) + n * 0.024 * u_look.z;
    }
    if (u_look.w > 0.0 && max(c.r, max(c.g, c.b)) > 0.0)
        c += (ign(frag) - ign(frag + vec2(29.0, 71.0))) / 255.0;
    o_color = vec4(clamp(c, 0.0, 1.0), 1.0);
}
