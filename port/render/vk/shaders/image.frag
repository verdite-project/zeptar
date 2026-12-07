#version 450
#extension GL_GOOGLE_include_directive : require
// An image over the rectangle: render_gl.c's quad_fs. Every image here is top row first (render targets too), so
// nothing is flipped. pc.i.x > 1 (supersampling): each pixel averages i.x x i.x texels from the viewport's origin
// (pc.i.y, pc.i.z) on
#include "quad.glsl"

layout(location = 0) in vec2 v_uv;
layout(set = 0, binding = 1) uniform sampler2D u_image;
layout(location = 0) out vec4 o_color;

void main() {
    int box = pc.i.x;
    if (box > 1) {
        ivec2 at = (ivec2(gl_FragCoord.xy) - pc.i.yz) * box;
        vec4 sum = vec4(0.0);
        for (int j = 0; j < box; j++)
            for (int i = 0; i < box; i++) sum += texelFetch(u_image, at + ivec2(i, j), 0);
        o_color = sum / float(box * box);
    } else {
        o_color = texture(u_image, v_uv);
    }
}
