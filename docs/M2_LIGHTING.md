# Lighting and shadows (after texture sharpness)

Why Shadow Tower's shadows looked layered at high resolution, where its shadows and darkness come from, what
was changed, and the new options for the creepy factor. The features this builds on are
[M2_TEXTURES.md](M2_TEXTURES.md) (the texture filters), [M2_FEATURES.md](M2_FEATURES.md) (MSAA, settings) and
the world emitter [M2_WORLD.md](M2_WORLD.md).

**Status:** presentation only, like every M2g feature. The PS1 look is pixel for pixel the build before (with
every lighting option turned up: 0 pixels differ in areas 0, 3 and 12). Modern with `smooth_shading = 0`,
`texture_deband = 0`, `dither = 0` (and the other options at 0) is pixel for pixel the build before (2560x1440 /
1920x1080, filter sharp: 0 pixels differ). The state comparison matches with the options on. No decomp change.

## 1. Where the shadows and the darkness come from

Found with two new debug views (`debug = lighting`: the light and the depth cue alone on grey textures;
`debug = albedo`: the textures alone, unlit), in the owner's area 4 pillar room (from the owner's quick save)
and areas 2, 6, 8, 10 and 12:

| Source | What it does | In the owner's picture |
| --- | --- | --- |
| **Shadows painted into the textures** | The dark bands at the foot of walls and pillars, in room corners and under ledges are texels of the floor and wall textures themselves | **Yes: the layering.** |
| Per-face directional light | `world_draw`'s NCCS/NCCT with the area's light matrix (`lighting.c`: 64 environments on a grid, blended as you walk). FT faces have one normal: flat brightness per face; GT faces one per corner | The pillars' flat facets (distinct brightness steps round a round pillar) |
| The depth cue | The darkness around the player: colours fade to the far colour (black or near black) between `depth_cue_near` and `_far` of camera z (`lighting_load_gte`). Per pixel in modern since M2c | Not in area 4 (its range is far); strong in areas 0, 10, 12 |
| Shadow models | The blob shadows under creatures and objects (`R_KIND_SHADOW`, drawn as models) | Not in the owner's scenes |

There is no player light: the "light radius" is the depth cue.

## 2. Why it looks layered (plain words)

- The floor and wall textures are 15-bit: each colour channel has 32 levels. The shadow painted at a pillar's
  foot lives in the darkest few: the owner's floor uses levels 3 to 8 of 31 (measured: 8-bit values 25, 33, 41,
  49...). One level up from 3 or 4 is a 25-33% jump in brightness, and the three channels round separately, so
  neighbouring dark texels also shift in hue.
- At 1440p a texel covers about 6-9 pixels. With `filter = sharp` (the owner's setting) or nearest, every texel
  is a flat square, so a gradient the artist painted becomes terraces of squares that follow the texel grid:
  "stepped, stair-cased bands".
- On the PS1 the same texels were drawn at 320x240 with the GPU's 4x4 dither on every lit textured face, which
  broke the steps up; the modern picture has no dither and nothing else hides them.
- Round pillars are faceted, and each FT facet gets one flat light value: distinct brightness steps around the
  pillar, sharp at 4K.
- Smooth gradients (the depth cue's fade to black) are quantised to the 8-bit picture: in the darkest range only
  a handful of levels exist, which shows as faint bands.

The light and fog arithmetic is not the culprit: the depth cue is already per pixel in float (M2c), the vertex
colours are interpolated in float, and the 8-bit vertex colour (128 = 1.0) is finer than a 15-bit texel step.

## 3. What was changed (modern only)

| Key | What | Default |
| --- | --- | --- |
| `texture_deband` | Filters sharp and nearest: each of the four taps around a sample is split into its 3x3 neighbourhood's mean (the slow shading the artist painted) and its difference from it (the detail). The detail keeps the crisp weights, the shading takes bilinear's, so a painted shadow ramps smoothly across each texel instead of standing in terraces, while every texel keeps its own contrast. 16 lookups; the plain filter where a transparent texel is near. Bicubic and bilinear already ramp | 1 |
| `smooth_shading` | The world's FT faces lit per corner: each corner takes the average normal of the FT faces meeting at its position (same mesh) within 50 degrees of the face's own, lit with the same integer NCCS, drawn Gouraud. Floors and flat walls are unchanged (coplanar normals); boxes, steps and door frames keep their edges; round pillars and cave walls lose their facets | 1 |
| `dither` | The 3D is drawn into a 10-bit-a-channel target (RGB10_A2, multisampled when MSAA is on: the same blending and clamping as 8 bits) and dithered once to the 8-bit picture (triangular, interleaved-gradient noise, one 8-bit step; pure black stays black). No bands in dark gradients | 1 |
| `ssao` | Ambient occlusion on the scene (world, creatures, objects; not the hands or the 2D): 12 taps over a 1000-unit disc from the depth buffer, rebuilt into camera space with the GTE projection, a 4x4 depth-aware blur, multiplied into the scene before the hands. Corners, pillar and wall bases, contact shadows under creatures | 0 (recommended 50) |
| `darkness` | A toe curve in the look pass: `c * ((1 - s) + s * c * 1.25 / (c + 0.25))`. Deeper shadows; the slope at black stays `1 - s` (nothing crushed), mids and highlights move little | 0 (recommended 25) |
| `fog_shape` | `planar`: the PS1's depth cue by camera z. `radial`: by the distance from the eye, a sphere of light around the player (darker towards the screen's edges and corners, also in widescreen) | planar |
| `vignette` | Darker picture corners (up to 85% at 100) | 0 |
| `film_grain` | Monochrome grain (100 is twice the strength it once had), animated per picture, its cells growing with the picture's height (one pixel per native row, 240) so it looks the same at any resolution, stronger in mid tones, black nearly untouched | 0 |

Debug views (`debug`): `lighting`, `albedo`, `occlusion` (with `ssao` > 0).

### The look pass

`render_draw_out_ms` (render_pipeline.c): when any of `dither`, `darkness`, `ssao`, `vignette`, `film_grain` is
on, on a record with the world that is not drawn over the last picture (`R_BASE_KEEP`), the 3D goes through
`look_begin` (the 10-bit target, from the picture's base), the scene layer, `look_scene` (ambient occlusion),
the 2D under the hands and the hands, then `look_resolve` (resolve, and one full-screen pass into the picture:
darkness, vignette, grain, dither). The 2D is drawn after, untouched. Menus over the saved screen do not apply it
again (the saved picture already went through it). If the target or the shaders cannot be made, the pass turns
itself off with one log line and the picture is drawn as before.

### Not done

- Per-pixel versions of the light: the world light is directional (a light matrix per area environment), so
  per-pixel normals would add nothing but the smoothed normals above; there is no point light to make per pixel.
- Separating the painted shadows from the textures entirely (a shading layer) would need hand work per texture.
- Smooth shading of models (creatures are mostly GT already).

## 4. Settings (the F1 menu)

Every key goes through `set_option` / `render_get_option` (render.c), the settings file and the command line.
The F1 menu has a "Lighting and Shadows" block in `graphics_rows` (port/ui/menu.cpp).

| Key | Option | Values | Default | Menu row |
| --- | --- | --- | --- | --- |
| `smooth_shading` | `--smooth-shading` | 0, 1 (or off, on) | 1 | toggle "Smooth Shading" |
| `texture_deband` | `--texture-deband` | 0, 1 | 1 | toggle "Smooth Painted Shadows" |
| `dither` | `--dither` | 0, 1 | 1 | toggle "Dither" |
| `ssao` | `--ssao` | 0 .. 100 (or off) | 0 | slider "Ambient Occlusion" |
| `darkness` | `--darkness` | 0 .. 100 | 0 | slider "Deeper Shadows" |
| `fog_shape` | `--fog-shape` | planar, radial | planar | choice "Darkness Shape" |
| `vignette` | `--vignette` | 0 .. 100 | 0 | slider "Vignette" |
| `film_grain` | `--film-grain` | 0 .. 100 | 0 | slider "Film Grain" |

The PS1 look ignores all of them. They are read per picture: a change shows on the next picture. At start the
native renderer logs `[render] lighting: smooth shading 1, texture deband 1, dither 1, fog planar, darkness 0,
ssao 0, vignette 0, film grain 0`.

**Recommended set** for the creepy factor, keeping the atmosphere: the defaults plus `ssao = 50` and
`darkness = 25`. `fog_shape = radial` and a light `vignette` (20-30) are a matter of taste; film grain reads as
a filter, not the game.

## 5. Checked

- ctest on windows-clang, windows-clang-compare, linux-clang, linux-gcc, linux-clang-compare; new tests
  `render_native_dump_lighting` (every option on, area 12, 4x MSAA), `render_native_lighting_defaults` (the
  defaults' line) and `state_area0_lighting` (the save-state round trip with every option on).
- The state comparison: every schedule, s_end, with the oracle, native, and native with every option on.
- The native-vs-oracle comparison in the PS1 look with every option asked for: 0 pictures over the limit.
- The PS1 look identical to the build before with every option on; modern with the options off identical too.

## 6. Performance

3840x2160, 4x MSAA, filter sharp, RTX 5080, headless (`ST_RENDER_STATS=1`: present to the GPU's finish, mean of
600 frames, two runs each):

| Setting | Area 12 (cave) | Area 4 (the owner's save) |
| --- | --- | --- |
| Everything off (the build before) | 3.7 ms | 3.5 ms |
| `smooth_shading` alone | 3.5 ms | |
| `dither` alone (the 10-bit target and the look pass) | 3.5 ms | |
| `texture_deband` alone | 6.3 ms | |
| The defaults (smooth shading, deband, dither) | 6.4 ms | 5.9 ms |
| The defaults + `ssao = 50` | 10.5 ms | 9.6 ms |
| Everything on (ssao 100, darkness 50, radial, vignette 50, grain 50) | 10.5 ms | 9.6 ms |

The deband's 16 lookups are the defaults' only real cost (+2.6 ms at 4K); the ambient occlusion adds about
4 ms (a depth resolve, 12 taps and a 16-tap blur over 8.3 million pixels). Every setting stays well inside a
60 Hz picture (16.7 ms) at 4K.

## 7. For the next agent

- The owner decides the defaults: the recommended set is one step away (`ssao`, `darkness`).
- Tuning lives in `render_gl.c`: the occlusion radius (`glUniform3f(ua.ao, ..., 1000.0f)`), its scale
  (`occ / 12.0 * 3.0`), the deband's 3x3 mean, the crease angle `SMOOTH_COS` in render_world.c.
- An iGPU: `ssao` costs a depth resolve and two full-screen passes; drop it first.
