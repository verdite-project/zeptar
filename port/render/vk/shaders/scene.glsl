// The scene's push constants (vk_backend.c, VkScenePush): the GL backend's uniforms (render_gl.c), packed.
layout(push_constant) uniform Scene {
    vec4 screen;    // the logical screen w, h; wide (Hor+: the picture's width over a 4:3 one's); the target's h
    vec4 proj;      // H, ofs_x, ofs_y; soft (sharp bilinear's blend, in texels)
    vec4 depth;     // near, far (camera-space z of R_SPACE_VIEW)
    vec4 fog;       // near z, far z, on, tint (0 none, 1 A, 2 B)
    vec4 fog_rgb;   // the far colour, 0..255
    ivec4 mode;     // ps1 look, filter (RF_*), texture AA's most samples (1: off), pass (RB_PASS_*)
    ivec4 look;     // view (lighting debug), deband, radial depth cue
} pc;
