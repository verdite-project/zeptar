# Texture sharpness (after M2h)

The 3D textures at high resolution: why they read as blurry, the filters added to the indexed-texture
shader, the texture AA for minified faces, and the new defaults. The features this builds on are
[M2_FEATURES.md](M2_FEATURES.md) (MSAA, supersampling, the settings plumbing) and the core
[M2_CORE.md](M2_CORE.md).

**Status:** presentation only, like every M2g feature. The PS1 look is unchanged (nearest, no texture
AA: pixel for pixel the build before). `filter = bilinear` with `texture_aa = 1` is pixel for pixel the
old default (checked on six scenes at 2560x1440 with 4x MSAA: 0 pixels differ). No decomp change.

## 1. Why the textures read as blurry

The owner's playtest (a 4K-class window, 4x MSAA, bilinear 3D): "Really sharpened everything up ... The
textures look very blurry now compared to everything else."

- **Magnification, not the pipeline.** Shadow Tower's textures are small (a wall is typically 32-64
  texels across a face that covers most of a 240-line screen). At 1440p a texel covers about 6 pixels,
  at 4K about 9. Bilinear spreads every texel edge over that whole span, so each texel becomes a soft
  gradient. Everything else on screen is sharp at the output resolution: the polygon edges (MSAA), the
  HUD and text (nearest 2D). The contrast is what reads as blur.
- **Not supersampling or the resolve:** the picture is drawn at the window's size (`scale 0`,
  `supersample 1` by default) and the MSAA resolve is a same-size `glBlitFramebuffer`; neither scales.
- **Not fog or dither:** modern mode has no dither; the depth cue is per pixel and only changes colour.
- **Not the fetch:** bilinear on the indexed data is a correct 4-tap filter at texel centres
  (`uv - 0.5`), clamped to the face's texel rectangle. The 3-point filter is as soft.
- **Minification is the other half.** The CLUT is decoded in the shader from the 16-bit VRAM texture,
  so there are no mipmaps and no hardware anisotropic filtering. Where a pixel covers several texels
  (oblique floors and walls near the vanishing point, distant faces with an extended draw distance)
  a 4-tap filter picks a few texels out of many: grain while still, shimmer in motion. At retail's
  draw distance the fog hides most of it; at `draw_distance` 2+ it shows.

## 2. What was added

All in `scene_fs` (`port/render/render_gl.c`), in one function `sample_tex(uv, filter, tpp, out c)`
that every filter goes through (returns the colour and the share of opaque taps; the caller discards
under 0.5, as before). The texture coordinate's derivatives are taken at the top of `main`, before
any discard (uniform control flow).

| `filter` | What | Taps (CLUT lookups) |
| --- | --- | --- |
| `nearest` | unchanged | 1 |
| `bilinear` | unchanged (the old default) | 4 |
| `3point` | unchanged (M2g) | 3 |
| `bicubic` (new, the default until 2026-12-19) | Catmull-Rom on the indexed data: steeper gradients across a magnified texel than bilinear, no visible texel squares; transparent texels weighed out, the result clamped (no ringing below 0 / above 1), the taps inside the face's texel rectangle | 16 |
| `sharp` (new, **the default** since 2026-12-19) | sharp bilinear (texel-edge antialiasing): each texel a flat square, blended with its neighbour only across the last pixel of its edge (the bilinear weights steepened by the pixels a texel covers, per axis, from the derivatives); plain bilinear where a texel is a pixel or less. `sharpness` widens the blend | 4 |

`sharp` blends two texels across one pixel, the crispest it can (`RUniforms.soft` 0; the setting `sharpness` went on
2026-12-26; `soft` 1 is exactly bilinear, checked in `st_render_test`).

`texture_aa` (1, 2, 4, 8, 16; default 4): where the pixel's footprint on the texture (the
parallelogram of `dFdx(uv)`, `dFdy(uv)`) is longer than a texel, up to N bilinear samples are spread
over it: `ceil(long axis)` along the long axis (capped at N), and along the short axis as many as fit
in N. That is anisotropic filtering in the shader: an oblique floor gets its samples along the
direction it recedes; a distant isotropic face gets a small grid (a mip level's average without
storing one). Each sample is bilinear (3-point stays 3-point); bicubic and sharp hand over to it
there (they only differ from bilinear when magnified). Where the footprint is a texel or less
(almost everything at 1440p and up) it does nothing and costs one comparison. 2D primitives
(`RGV_NEAREST` / `RGV_BILINEAR`) and nearest never get it.

### Not done: a texture upscaler (xBRZ / ScaleFX / HQx)

Considered and left out:

- **Pre-scaling at decode** needs a decoded-texture cache, which this renderer deliberately does not
  have: textures are read through their CLUT at sample time from the VRAM mirror, so CLUT animation,
  movies and VRAM writes never need invalidation. A cache keyed by (texture page, CLUT, depth) with
  dirty tracking against VRAM writes, plus a 4x atlas, is a new subsystem.
- **In the shader** an xBR-class filter reads a 4x4 to 5x5 neighbourhood with colour-distance rules
  per output pixel; on indexed data that is 16-25 CLUT lookups (32-50 VRAM fetches) per sample before
  any blending, and it does not combine with texture AA.
- **The content does not suit it.** These filters find edges between flat colour areas (pixel art).
  Shadow Tower's textures are digitised, noisy 15-bit photographs and paintings (stone, wood, moss,
  skin); there are few clean edges for the rules to follow, and the usual result is an oil-paint
  smear. (An offline HQ4x preview was not run: a downloaded third-party package; the reasoning above
  stands without it.)

If a future pass wants one, the decoded cache is the place to start, not the shader.

## 3. Side by side

Headless, silent, the same scenes and frames with each option (2560x1440, 16:9, 4x MSAA). Sheets (not in
git) under `out/tex/sheets/` in the worktree, each with the whole picture and a 2x zoomed crop (yellow
box) per option: bilinear (the old default), bicubic, bicubic + texture AA 4 (the new default), sharp
(100), sharp 50, sharp + texture AA 4, 3point, nearest.

| Sheet | Scene |
| --- | --- |
| `1_near_wall.png` | area 30:1, the carved face door filling the screen |
| `2_corridor_oblique.png` | area 21:1, a mossy corridor: the near wall at about 8x, the walls and floor receding |
| `3_corridor40_oblique.png` | area 40:1, a long corridor, the far end's oblique walls |
| `4_creature.png` | area 44:1, the snake lady close up (a model), skulls and pots |
| `5_distant.png` | area 18:1 with draw distance 4: a sand floor at a grazing angle to the horizon |
| `6_room_distant.png` | area 3:1 with draw distance 4: tiled floor and a far doorway |

What they show:

- **bilinear**: every texel a 6-9 pixel gradient; carved detail and moss read as fog.
- **bicubic**: clearly crisper detail in the same smooth, modern style (the carving's rims and the
  moss's dots resolve), no squares. A modest gain: there is no more information in a 64-texel texture.
- **sharp**: the crispest, the texels as the artists drew them, with clean antialiased edges (unlike
  nearest's stair-steps at non-integer scales). It reads as a deliberate pixel-art look; on near walls
  at 4K the squares are 9 pixels.
- **sharp 50**: soft-edged squares; in between.
- **texture AA**: on the grazing floors (`5_distant`, `6_room`) the grain near the horizon averages out;
  without it sharp is grainiest there (it is per axis, and the floor is magnified across and minified
  along). Elsewhere identical.

## 4. The default, and why

**`filter = bicubic`, `texture_aa = 4`.**

- The request was sharp textures *without losing the modern look*. Bicubic is the only option that is
  sharper everywhere and keeps the smooth, filtered style; sharp is crisper but changes the style to
  pixel art, which some players want and some do not: it is one setting away.
- Texture AA 4 fixes the grain on grazing and distant faces for nearly nothing (it only runs where a
  pixel covers more than a texel); 8 and 16 differ little at 1440p and up.
- The owner decided on 2026-12-19: `filter = sharp` is the default, and the presets' value. The old look is `filter = bilinear`, `texture_aa = 1`.

## 5. Settings (for the F1 menu)

Every key goes through `set_option` (`port/render/render.c`), the settings file and the command line, as
M2g's ([M2_FEATURES.md](M2_FEATURES.md) section 6):

| Key | Option | Values | Default | Menu hint |
| --- | --- | --- | --- | --- |
| `filter` | `--render-filter` | `nearest`, `bilinear`, `3point`, `sharp` (alias `sharp-bilinear`), `bicubic` (alias `cubic`) | `sharp` | a list; "sharp: crisp texels with smooth edges; bicubic: sharper than bilinear, smooth" |
| `texture_aa` | `--texture-aa` | 1 (or `off`), 2, 4, 8, 16 | 4 | a list: off, 2, 4, 8, 16 |

- The PS1 look ignores both (nearest, no AA).
- The settings file written for a new player has both new keys, commented by the template; an old file
  without them gets the defaults.
- The native settings line at start now reads `... filter sharp,
  texture aa 4, draw distance 1; ...`.
- Changing them at run time: they are read per picture (`draw_prims` -> `RUniforms.filter / aniso /
  soft`), so a menu can call `set_option` and the next picture uses them; nothing is cached.

## 6. Checked

See the PR for the numbers of the run that went with it. Summary of what is checked:

- `st_render_test` `test_texture_filters`: a facing quad magnified 8x: nearest has 3 changes along a row,
  bilinear 24, sharp 6 (its edges a pixel wide), bicubic steeper than bilinear; sharp with the softest
  blend is bilinear byte for byte. Minified 8x: the brightness variance falls from 12,243 to 2,627 with
  texture AA 16.
- ctest `render_native_dump_texture` (sharp, texture AA 16 in area 30) and
  `render_native_texture_defaults` (the defaults' line); `render_settings_file` reads `texture_aa`
  from the file.
- ctest on every preset; the state comparison with both renderers (the renderer never changes the game);
  the native-vs-oracle comparison in the PS1 look (0 over, as before: the PS1 look's code path is the
  same values); the PS1 look's picture identical to the build before.

## 7. Performance

Headless, silent, windows-clang release, RTX 5080, `ST_RENDER_STATS=1` (`out/tex/perf.sh`), 3840x2160 16:9,
4x MSAA, 600 frames (666 pictures). "Picture" is `render_present` to the GPU's `glFinish`. Two scenes: area
12's arrival (near rock walls, magnified) and area 3 with draw distance 4 (a large floor to the far wall,
much of it minified). The GPU was shared with other work during the runs: the first round (below) ran
with it mostly free; two later rounds ran while something else held it at 97% and are 3-4x slower
across the board (bilinear 2.6-3.2 ms, bicubic 3.2-3.6 ms in area 12), so differences under about 0.2
ms are noise. Picture mean, ms:

| Setting | Area 12 | Area 3, draw distance 4 |
| --- | ---: | ---: |
| nearest | 0.59 | 0.77 |
| bilinear (old default) | 0.67 | 0.92 |
| 3point | 0.63 | 1.00 |
| sharp | 0.71 | 1.33 |
| bicubic | 0.94 | 1.50 |
| bilinear, texture AA 2 / 4 / 8 / 16 | 0.67 / 0.71 / 0.97 / 0.68 | 0.91 / 0.90 / 0.88 / 0.96 |
| sharp, texture AA 4 | 0.92 | 1.05 |
| **bicubic, texture AA 4 (new default)** | **0.91** | **1.17** |
| bicubic, texture AA 16 | 0.83 | 1.22 |

(M2g measured 0.53 ms for bilinear in area 12 on a free GPU.)

Everything stays under 1.5 ms a picture at 4K with 4x MSAA: room for 240 Hz several times over.
Bicubic's 16 lookups cost about 0.25-0.6 ms a 4K picture over bilinear where the screen is full of
textured faces; texture AA costs little (only minified pixels pay; with bicubic it even saves time
there, as its samples are bilinear). On an iGPU bicubic is the one to drop first: `filter = bilinear`
or `sharp` (4 lookups) with `texture_aa = 4`.

## 8. For the next agent

- The F1 menu: the three keys of section 5. `set_option` validates; the next picture uses them.
- If the owner prefers sharp: change `FILTER_3D_DEFAULT` / `_NAME` in `render.c` (and the
  `render_native_texture_defaults` regex in `CMakeLists.txt`); `SHARPNESS_DEFAULT` likewise.
- Shimmer was judged from stills; motion at a grazing angle (texture AA 4 vs 16) is for the playtest.
- An upscaler would start from a decoded-texture cache (section 2), not the shader.
