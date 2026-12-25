#version 450
#extension GL_GOOGLE_include_directive : require
// The scene's fragment shader: render_gl.c's scene_fs, its uniforms push constants (scene.glsl), the same code.
#include "scene.glsl"

#define u_ps1 pc.mode.x
#define u_filter pc.mode.y
#define u_aniso pc.mode.z
#define u_pass pc.mode.w
#define u_soft pc.proj.w
#define u_fog pc.fog
#define u_fog_rgb pc.fog_rgb.xyz
#define u_view pc.look.x
#define u_deband pc.look.y
#define u_fog_radial pc.look.z
#define u_cut pc.look.w

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec3 v_uvq;
layout(location = 2) in float v_z;
layout(location = 3) in vec3 v_pos;
layout(location = 4) flat in uvec4 v_info;
layout(location = 5) flat in uvec4 v_uvrect;
layout(set = 0, binding = 0) uniform usampler2D u_vram;
// a seamless door (vk_backend.c, SeamBlock): the push constants have no room left for it
layout(std140, set = 0, binding = 3) uniform Seam {
    vec4 u_cut_out, u_cut_across, u_cut_up;
    vec4 u_cut_size; // the doorway's half width, its height
};
layout(location = 0) out vec4 o_color;
/* `half_y`: 0 the PlayStation's memory; from 512 on the banks of the mods' textures (vram_store.h, vram_added) */
uint vram(int x, int y, int half_y) { return texelFetch(u_vram, ivec2(x & 1023, (y & 511) + half_y), 0).r; }
/* the raw 16-bit texel at integer texture coordinates (page-relative, wrapping at 256) */
uint texel(ivec2 t) {
    uint tpage = v_info.x, clut = v_info.y;
    int bx = int(tpage & 15u) * 64, by = int((tpage >> 4) & 1u) * 256;
    int depth = int((tpage >> 7) & 3u);
    int cx = int(clut & 63u) * 16, cy = int((clut >> 6) & 511u);
    int page_half = int((tpage >> 11) & 1u) * (512 + int((tpage >> 12) & 7u) * 512), clut_half = int(clut >> 15) * 512;
    /* smooth texture animation: a scrolling page's rows (first: bits 0-7, page-relative; count: bits 8-15) wrap */
    if (v_info.w != 0u) {
        int y0 = int(v_info.w & 255u), h = int(v_info.w >> 8), r = t.y - y0;
        t.y = y0 + r - h * int(floor(float(r) / float(h)));
    }
    t &= 255;
    if (depth == 0) {
        uint w = vram(bx + (t.x >> 2), by + t.y, page_half);
        return vram(cx + int((w >> uint((t.x & 3) * 4)) & 15u), cy, clut_half);
    } else if (depth == 1) {
        uint w = vram(bx + (t.x >> 1), by + t.y, page_half);
        return vram(cx + int((w >> uint((t.x & 1) * 8)) & 255u), cy, clut_half);
    }
    return vram(bx + t.x, by + t.y, page_half);
}
vec3 rgb15(uint c) { return vec3(float(c & 31u), float((c >> 5) & 31u), float((c >> 10) & 31u)) / 31.0; }
/* lighting (texture_deband): sharp or nearest texels with the shading taken apart from the detail. Each of
 * the four taps around uv is split into its 3x3 neighbourhood's mean (the slow shading: a shadow painted
 * into the texture) and its difference from it (the detail). The detail keeps the crisp weights ws, the
 * shading takes bilinear's wl, so a painted gradient ramps smoothly across each texel instead of standing
 * in 15-bit terraces, while every texel keeps its own contrast. 16 lookups; false (the plain filter) when a
 * transparent texel is in the 4x4 */
bool deband(ivec2 i, vec2 f, vec2 fs, ivec2 lo, ivec2 hi, out vec3 rgb) {
    vec3 t[16];
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            uint u = texel(clamp(i + ivec2(x - 1, y - 1), lo, hi));
            if (u == 0u) return false;
            t[y * 4 + x] = rgb15(u);
        }
    }
    vec3 m[4];
    for (int k = 0; k < 4; k++) {
        int a = k & 1, b = k >> 1;
        vec3 s = vec3(0.0);
        for (int y = 0; y < 3; y++)
            for (int x = 0; x < 3; x++) s += t[(b + y) * 4 + a + x];
        m[k] = s / 9.0;
    }
    vec4 wl = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
    vec4 ws = vec4((1.0 - fs.x) * (1.0 - fs.y), fs.x * (1.0 - fs.y), (1.0 - fs.x) * fs.y, fs.x * fs.y);
    rgb = vec3(0.0);
    for (int k = 0; k < 4; k++) rgb += ws[k] * (t[((k >> 1) + 1) * 4 + (k & 1) + 1] - m[k]) + wl[k] * m[k];
    rgb = clamp(rgb, 0.0, 1.0);
    return true;
}
/* a filtered sample at uv (texel units): .rgb the colour, .a the share of opaque taps (texel 0 is
 * transparent: the caller discards under 0.5); c: the texel under uv (its STP bit, from a tap when it is
 * transparent). The taps stay inside the texel rectangle the primitive's corners span: a face never
 * blends in its neighbour on the texture page (seams along tile edges). tpp: texels per pixel along u
 * and v (sharp bilinear) */
vec4 sample_tex(vec2 uv, int filt, vec2 tpp, out uint c) {
    ivec2 lo = ivec2(v_uvrect.xy), hi = max(ivec2(v_uvrect.zw), lo);
    if (v_info.w != 0u) { lo.y = -4096; hi.y = 4096; } /* (a scrolling page: its rows wrap in texel()) */
    if (filt == 0) {
        /* the PS1 rounds the coordinate interpolated at the pixel's corner (+0.5); modern nearest takes
         * the texel under the pixel, so 1:1 sprites stay crisp at any scale, inside the primitive's
         * texel rectangle (perspective can overshoot it by a hair) */
        ivec2 t = ivec2(floor(uv + (u_ps1 != 0 ? 0.5 : 1.0 / 512.0)));
        if (u_ps1 == 0) t = clamp(t, lo, hi);
        c = texel(t);
        if (u_deband != 0 && u_ps1 == 0 && c != 0u) {
            /* lighting: the texel under uv for the detail, the shading ramped (deband) */
            vec2 q = uv - 0.5, g = q - floor(q);
            vec3 d;
            if (deband(ivec2(floor(q)), g, step(0.5, g), lo, hi, d)) return vec4(d, 1.0);
        }
        return vec4(rgb15(c), c != 0u ? 1.0 : 0.0);
    }
    vec2 p = uv - 0.5;
    ivec2 i = ivec2(floor(p));
    vec2 f = p - floor(p);
    ivec2 i0 = clamp(i, lo, hi), i1 = clamp(i + 1, lo, hi);
    vec3 rgb;
    float sum;
    uint stp_any;
    if (filt == 4) {
        /* bicubic (Catmull-Rom): sixteen CLUT lookups; sharper than bilinear across a magnified texel's
         * gradient, without visible texel squares; transparent texels weighed out, clamped to [0, 1] */
        vec4 wx = vec4(f.x * (-0.5 + f.x * (1.0 - 0.5 * f.x)), 1.0 + f.x * f.x * (-2.5 + 1.5 * f.x),
                       f.x * (0.5 + f.x * (2.0 - 1.5 * f.x)), f.x * f.x * (-0.5 + 0.5 * f.x));
        vec4 wy = vec4(f.y * (-0.5 + f.y * (1.0 - 0.5 * f.y)), 1.0 + f.y * f.y * (-2.5 + 1.5 * f.y),
                       f.y * (0.5 + f.y * (2.0 - 1.5 * f.y)), f.y * f.y * (-0.5 + 0.5 * f.y));
        rgb = vec3(0.0);
        sum = 0.0;
        stp_any = 0u;
        for (int y = 0; y < 4; y++) {
            for (int x = 0; x < 4; x++) {
                uint t = texel(clamp(i + ivec2(x - 1, y - 1), lo, hi));
                float a = t != 0u ? wx[x] * wy[y] : 0.0;
                rgb += rgb15(t) * a;
                sum += a;
                if (x == 1 || x == 2) if (y == 1 || y == 2) stp_any |= t;
            }
        }
        rgb = clamp(rgb, vec3(0.0), vec3(max(sum, 0.0)));
    } else if (filt == 2) {
        /* M2g: the N64's three-point filter: the triangle of the texel square the sample falls in
         * (three CLUT lookups), transparent texels weighed out as with bilinear */
        uint ta, tb = texel(ivec2(i1.x, i0.y)), tc = texel(ivec2(i0.x, i1.y));
        vec3 w;
        if (f.x + f.y < 1.0) {
            ta = texel(i0);
            w = vec3(1.0 - f.x - f.y, f.x, f.y);
        } else {
            ta = texel(i1);
            w = vec3(f.x + f.y - 1.0, 1.0 - f.y, 1.0 - f.x);
        }
        vec3 a = vec3(ta != 0u, tb != 0u, tc != 0u) * w;
        sum = a.x + a.y + a.z;
        rgb = rgb15(ta) * a.x + rgb15(tb) * a.y + rgb15(tc) * a.z;
        stp_any = ta | tb | tc;
    } else {
        /* bilinear on the indexed data: four CLUT lookups, transparent texels weighed out. Sharp
         * bilinear (3): each texel a flat square, blended with its neighbour only across the last
         * pixel of its edge (the weights steepened by the pixels a texel covers), so magnified texels
         * stay crisp without nearest's stair-steps; plain bilinear where a texel is a pixel or less. u_soft
         * widens the blend to that share of a texel (0: one pixel, the crispest; 1: bilinear) */
        uint t00 = texel(i0), t10 = texel(ivec2(i1.x, i0.y)), t01 = texel(ivec2(i0.x, i1.y)), t11 = texel(i1);
        if (filt == 3) {
            vec2 fs = clamp((f - 0.5) / clamp(max(tpp, vec2(u_soft)), vec2(1.0 / 4096.0), vec2(1.0)) + 0.5, 0.0, 1.0);
            vec3 d;
            /* lighting: the detail with the crisp weights, the shading ramped (deband) */
            if (u_deband != 0 && deband(i, f, fs, lo, hi, d)) {
                c = texel(clamp(ivec2(floor(uv)), lo, hi));
                return vec4(d, 1.0);
            }
            f = fs;
        }
        vec4 w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
        vec4 a = vec4(t00 != 0u, t10 != 0u, t01 != 0u, t11 != 0u) * w;
        sum = a.x + a.y + a.z + a.w;
        rgb = rgb15(t00) * a.x + rgb15(t10) * a.y + rgb15(t01) * a.z + rgb15(t11) * a.w;
        stp_any = t00 | t10 | t01 | t11;
    }
    c = texel(clamp(ivec2(floor(uv)), lo, hi));
    if (c == 0u) c = stp_any & 0x8000u; /* (its STP from a neighbour) */
    return vec4(sum > 0.0 ? rgb / sum : vec3(0.0), sum);
}
const float dither[16] = float[16](-4.0, 0.0, -3.0, 1.0, 2.0, -2.0, 3.0, -1.0,
                                   -3.0, 1.0, -4.0, 0.0, 3.0, -1.0, 2.0, -2.0);
void main() {
    uint flags = v_info.z;
    bool textured = (flags & 2u) != 0u, raw = (flags & 4u) != 0u, semi = (flags & 8u) != 0u;
    int abr = int((flags >> 4) & 3u);
    /* the texture coordinate and its change a pixel across and down: taken first, in uniform control
     * flow (before any discard), for sharp bilinear and texture AA */
    vec2 uv0 = v_uvq.xy / v_uvq.z;
    vec2 ddx = dFdx(uv0), ddy = dFdy(uv0);
    if (u_cut != 0 && (flags & 8193u) == 1u) {
        /* where the ray from the eye to this point passes the doorway's plane */
        float past = dot(u_cut_out.xyz, v_pos) - u_cut_out.w, along = dot(u_cut_out.xyz, v_pos);
        bool beyond = u_cut == 1 ? past > 1.0 : past < 1.0, through = false;
        if (beyond) {
            vec3 hit = v_pos * (abs(along) > 1e-6 ? clamp(u_cut_out.w / along, 0.0, 1.0) : 0.0);
            float a = dot(u_cut_across.xyz, hit) - u_cut_across.w, h = dot(u_cut_up.xyz, hit) - u_cut_up.w;
            float more = u_cut == 2 ? 2.0 : 0.0; /* (the near scene, drawn over it, ends exactly there) */
            through = abs(a) < u_cut_size.x + more && h < 64.0 && h > -u_cut_size.y - more;
        }
        if (u_cut == 1 ? through : !through) discard;
    }
    vec3 colour = v_color.rgb / v_uvq.z;
    if (u_view == 2 && (flags & 128u) != 0u) colour = vec3(128.0 / 255.0);
    if ((flags & 128u) != 0u && u_fog.z != 0.0 && u_view != 2) {
        /* retail's depth cue per pixel (RFog): p = (z - near) / (far - near), not capped above;
         * c + p * (far colour - c), clamped; then the near drawers' tint */
        float dz = u_fog_radial != 0 && (flags & 1u) != 0u ? length(v_pos) : v_z;
        float p = u_fog.y != u_fog.x ? max((dz - u_fog.x) / (u_fog.y - u_fog.x), 0.0) : 0.0;
        vec3 c = clamp(colour * 255.0 + p * (u_fog_rgb - colour * 255.0), 0.0, 255.0);
        if (u_fog.w == 1.0) { c.b = min(c.b, 85.0); c.r = c.b * 3.0; c.g = c.b * 2.0; }
        else if (u_fog.w == 2.0) { c.r = min(c.r, 85.0); c.b = c.r * 3.0; c.g = c.r * 3.0; }
        colour = c / 255.0;
    }
    vec3 rgb = colour;
    bool stp = true;
    if (textured) {
        uint c;
        /* 2D primitives carry their own filter (RGV_NEAREST / RGV_BILINEAR); the PS1 look: nearest */
        bool flat_2d = (flags & 768u) != 0u;
        int filt = (flags & 256u) != 0u ? 0 : (flags & 512u) != 0u ? 1 : u_filter;
        if (u_ps1 != 0) filt = 0;
        float lx = length(ddx), ly = length(ddy);
        vec4 s;
        if (!flat_2d && filt != 0 && u_aniso > 1 && max(lx, ly) > 1.0) {
            /* texture AA: the pixel's footprint on the texture (the parallelogram of the coordinates'
             * change across and down) covers more than a texel: up to u_aniso filtered samples spread
             * over it, more along its long axis (anisotropic), so distant and oblique faces average
             * their texels instead of shimmering; their coverage averaged as one tap's */
            vec2 major = lx >= ly ? ddx : ddy, minor = lx >= ly ? ddy : ddx;
            int na = min(int(ceil(max(lx, ly))), u_aniso);
            int nb = clamp(int(ceil(min(lx, ly))), 1, max(u_aniso / na, 1)); /* (0: the same all along a row) */
            vec4 acc = vec4(0.0);
            uint stp_any = 0u;
            for (int j = 0; j < nb; j++) {
                for (int k = 0; k < na; k++) {
                    uint ck;
                    vec2 o = major * ((float(k) + 0.5) / float(na) - 0.5) + minor * ((float(j) + 0.5) / float(nb) - 0.5);
                    vec4 sk = sample_tex(uv0 + o, filt == 2 ? 2 : 1, vec2(1.0), ck);
                    acc += vec4(sk.rgb * sk.a, sk.a);
                    stp_any |= ck;
                }
            }
            s = vec4(acc.a > 0.0 ? acc.rgb / acc.a : vec3(0.0), acc.a / float(na * nb));
            c = texel(clamp(ivec2(floor(uv0)), ivec2(v_uvrect.xy), max(ivec2(v_uvrect.zw), ivec2(v_uvrect.xy))));
            if (c == 0u) c = stp_any & 0x8000u;
        } else {
            s = sample_tex(uv0, filt, vec2(length(vec2(ddx.x, ddy.x)), length(vec2(ddx.y, ddy.y))), c);
        }
        if (s.a < 0.5) discard;
        rgb = s.rgb;
        stp = (c & 0x8000u) != 0u;
    }
    if (u_view == 1 && (flags & 128u) != 0u) rgb = vec3(0.5);
    vec3 tex = rgb;
    if (textured && !raw) rgb = min(tex * colour * (255.0 / 128.0), vec3(1.0));
    if (u_pass == 1 && stp && semi) discard;
    if (u_pass == 2 && !stp) discard;
    float alpha = 1.0;
    if ((flags & 4096u) != 0u) alpha = 0.65; // a ghost (the transparent shield): 65% opaque whatever STP says
    else if (semi && stp) {
        if (abr == 0) alpha = 0.5;
        else if (abr == 1 || abr == 3) alpha = 0.0;
    }
    if (u_ps1 != 0) {
        /* the GPU's integer arithmetic: (texel5 * colour8) >> 4, plus the 4x4 dither on Gouraud
         * and texture-blended primitives, >> 3 to 15-bit; mode 3's F / 4 on the 5-bit value */
        vec3 t5 = floor(tex * 31.0 + 0.5), c8;
        if (textured && !raw) c8 = floor(t5 * floor(colour * 255.0 + 0.5) / 16.0);
        else if (textured) c8 = t5 * 8.0;
        else c8 = floor(colour * 255.0 + 0.5);
        if ((flags & 64u) != 0u) {
            ivec2 px = ivec2(int(gl_FragCoord.x), int(gl_FragCoord.y)); /* (Vulkan's rows count from the top, as the PS1's) */
            c8 += dither[(px.y & 3) * 4 + (px.x & 3)];
        }
        vec3 v = clamp(floor(max(c8, 0.0) / 8.0), 0.0, 31.0);
        if (semi && stp && abr == 3) v = floor(v / 4.0);
        rgb = v / 31.0;
    } else if (semi && stp && abr == 3) {
        rgb *= 0.25;
    }
    if ((flags & 8192u) != 0u && v_color.a > 0.0) alpha = v_color.a / v_uvq.z; /* a door's leaf coming in (RModelPart.fade) */
    if ((flags & 16384u) != 0u) { /* the HUD fading (RDrawCtx.hud_faded): its light times what is left of it (ONE, 1 - a) */
        float left = v_color.a / v_uvq.z;
        rgb *= semi && stp && abr == 0 ? 0.5 * left : left;
        alpha *= left;
    }
    o_color = vec4(rgb, alpha);
}
