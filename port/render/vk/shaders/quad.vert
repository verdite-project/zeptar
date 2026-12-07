#version 450
#extension GL_GOOGLE_include_directive : require
// A rectangle as a 4-vertex triangle strip: render_gl.c's quad_vs.
#include "quad.glsl"

layout(location = 0) out vec2 v_uv;

void main() {
    vec2 p = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    v_uv = p; // (0,0) at the top left: an image's first row
    gl_Position = vec4(mix(pc.rect.xy, pc.rect.zw, p), 0.0, 1.0);
}
