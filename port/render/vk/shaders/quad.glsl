// The full-screen passes' push constants (vk_backend.c, VkQuadPush): the rectangle drawn (Vulkan clip space:
// x0, y0 the top left, x1, y1 the bottom right; v_uv 0,0 at the top left), and each pass's own values.
layout(push_constant) uniform Quad {
    vec4 rect;
    vec4 a;
    vec4 b;
    vec4 c;
    ivec4 i;
} pc;
