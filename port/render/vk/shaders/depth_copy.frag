#version 450
// The 3D's depth into a colour target (R32F) the occlusion passes read: Vulkan 1.1 cannot resolve depth, and GL's
// render_gl.c blits it (one sample). MS: from a multisampled depth, its first sample.
layout(location = 0) in vec2 v_uv;
#ifdef MS
layout(set = 0, binding = 1) uniform sampler2DMS u_depth;
#else
layout(set = 0, binding = 1) uniform sampler2D u_depth;
#endif
layout(location = 0) out float o_depth;

void main() {
    o_depth = texelFetch(u_depth, ivec2(gl_FragCoord.xy), 0).r;
}
