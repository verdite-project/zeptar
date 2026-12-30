# M2d: the native models

Everything the game draws as a model is drawn by the native renderer: creatures and their
shadows, NPCs, area objects (doors, chests, levers, props), items on the ground and the
first-person hands (weapon and shield). This file is the guide to what was built, how it matches
retail, and what the next phase (M2e: 2D, menus, frame ops, draw distance) can take from it. The
core is [M2_CORE.md](M2_CORE.md), the world [M2_WORLD.md](M2_WORLD.md), the design
[M2_RENDERER_PLAN.md](M2_RENDERER_PLAN.md) section 2.2.

**Status:** `--renderer native` shows the world, the models and the OSD; effects, 2D, menus and
the HUD stayed black until M2e ([M2_2D.md](M2_2D.md)). The PS1 look matches the oracle's model primitives on every schedule
and in every area of the tour (section 6). The oracle was still the default then (native since 2026-12-06). The plan's M2d row
also lists effects and placements: they are recorded by these hooks but their drawing and
verification moved to a later phase (section 4, section 9).

## 1. Files

| File | What |
| --- | --- |
| `decomp/src/game/model/model_draw.c`, `mesh.c`, `mesh_nccs.c`, `mesh_div.c` | Five `KF_PORT_HOOK` sites (decomp branch `acranon/port-hooks-models`) |
| `port/include/port/render_model.h` | **Game-safe.** The `R_EMIT_MODEL` payload `RModelPart` (reuses `RWorldVec` and the four face records of `render_world.h`: the same format) |
| `game/render/st_render_model.c` | The hooks (game side: the owner, then one chunk per part from the scratchpad and the GTE) |
| `game/render/st_render_mesh.h` | Copy helpers both game-side hook files share (sizes of the normal and face blocks, GTE matrix reads) |
| `port/render/render_mesh.{h,c}` | The 3D helpers the world and model emitters share (moved out of `render_world.c`): exact GTE NCCS/NCDS/DPCS and tints, RTPS with the UNR divide, NCLIP, the GPU's wrap and oversize drop, the RCpoly subdivision, and the modern camera-space emit |
| `port/render/render_model.c` | The emitter: the PS1-look replay of the three part drawers and the modern path |
| `port/render/render.c` | `ST_RENDER_STATS=1`: `render_build` time, primitives and record size per picture |

## 2. Hook sites (decomp)

All one line, retail-empty:

- `model_draw.c` `player_draw_equipment_model`: `KF_PORT_HOOK(player_draw_equipment_model, slot)`
  after its early return: the parts that follow are the hands (slot 0 weapon, 1 shield; model
  `slot + 32`; layer `R_LAYER_HANDS`, the OT is `ot2`).
- `model_draw.c` `model_draw`: `KF_PORT_HOOK(model_draw, model, pos, anim, view, part)`: the parts
  that follow belong to this owner.
- `mesh.c` `mesh_draw_part`, `mesh_nccs.c` `mesh_draw_part_nccs`, `mesh_div.c`
  `mesh_div_draw_part`: `KF_PORT_HOOK(<drawer>, part, flags)` after the face loops: record the part.

Retail images stay byte-identical: 43 images built, hashes identical to `acranon/port-hooks-world`
(ST.EXE and FDAT_012 off as before), the format check and `kf check` (data-match 159/159) clean.

**The owner** comes from the address of `model_draw`'s `pos` (the plan's identity scheme):
`vis_table_a.entries` is a creature, `vis_table_b.entries` an area object, `vis_table_c.entries`
an item, `effects.slots` an effect, `placement_objects.objects` a placement (both `R_PATH_EFFECT`).
A position on the stack is a shadow: with an `anim` inside `vis_table_b` it is an object's shadow
(slot `0x100 + object`), otherwise the shadow of the creature drawn just before (its slot).
Identity `R_ID(kind, slot, model, part)`. Placements can draw the same model and part twice in one
tick (two chunks with one identity): M2h must pair them by order, or the hook adds a sequence.

## 3. The record

One `R_EMIT_MODEL` chunk per part (per node of a skeletal model), in the order the drawers ran. A skeletal model's
parts follow its `R_EMIT_SKELETON` chunk and name their joint in it (`joint`; [M2_HIGHFPS.md](M2_HIGHFPS.md) section 12).
See `render_model.h`. Each holds what the drawer was given:

- the drawer (`R_MODEL_NCDS` / `_NCCS` / `_DIV`), its flags, `MESH_MODE` (tints, semi, no depth
  cue), the NCDS input colour, the owner's layer and path;
- the GTE state the drawer used: rotation and translation (model space to camera space), the light
  and colour matrices, back and far colour, H and the offset; the depth-cue range;
- `ot_base` (the scratchpad's `ot` minus the frame's OT: `ot_cur`, or `ot2_cur` for the hands),
  `near_z`/`far_z` (the OT cut) and `clut_base`;
- the model-space vertices (posed, for vertex-animated models), the transformed vertices as the
  face loops read them (`MeshVertex`: sx, sy, z, p), the normals and the face records, copied every
  tick (the game edits UVs and CLUTs in place).

`camera` is set when `model_draw` had no view matrix (effects drawn in camera space).

Sizes: a whole area 0 record (world and models) is about 31 KiB; with an NPC close up it peaked
at 91 KiB. The ring holds 4 MiB a tick (section 8).

## 4. The emitter

`render_model_draw` (`port/render/render_model.c`) draws each part two ways. Effects and placements
(`R_PATH_EFFECT`) were recorded but skipped (`ST_RENDER_EFFECT_MODELS` 0); M2e turned them on (the
glows of s_combat match in the all-path comparison, [M2_2D.md](M2_2D.md)); camera-space parts take
the PS1-look replay in both looks, without depth in modern.

### PS1 look (`--ps1-look`, and `--render-compare`)

A replay of the three part drawers in integer arithmetic on the vertices as the face loops read
them, emitting screen-space primitives in the drawers' order with their OT keys:

- NCLIP culls: FT3/GT3 `opz > 0`; FT4/GT4 `opz > 0 || opz2 < 0` in `mesh_div`, `opz > 0` alone in
  the other two (retail's own difference, kept);
- the OT key: triangles `((z0 + z1 + z2) >> 5) / 3 + depth_bias`, quads `(sum of 4) >> 7 +
  depth_bias`; dropped unless `near_z < key < far_z`; then `ot_base + key`;
- light: NCDS drawer (depth-cued with the far colour, then tinted): FT uses the mean `p`, GT3
  `(2 p0 + p1 + p2) >> 2`, GT4 corners 0-2 that value and corner 3 `p0`. NCCS drawer: lit, no depth
  cue, no tint. DIV drawer: GT3 `p` = mean of three, GT4 corner 3 the same mean; tinted and cued
  unless `MESH_MODE & 0x10`;
- `mesh_div`: RCpoly subdivision by `opz` (> 16384: 1 level, > 0x8000: 2, > 0x10000: 3, also for
  FT4), `clut_base` added to split faces only, split FT faces flat (corner 0's colour);
- the GPU's 11-bit wrap with the drawing offset and the oversize-triangle drop (`ps_emit`).

### Modern (default)

Each part's faces once, in camera space (`R_SPACE_VIEW`): `TR + RT * v / 4096` in double from the
model-space vertices. The GPU projects them with perspective-correct texturing and the depth
buffer (no wobble, no snapping, no subdivision, no near/far OT cut). Back faces are culled in 3D
(`m_det`; a quad stays if either half faces the camera). The light is retail's integer NCCS per
face (FT) or corner (GT); the depth cue and the tints are applied per pixel (`R_PRIM_FOG`) to every
part but the effects' (below), as for the world, so a creature fogs exactly like the floor it stands on and no longer steps
between drawers with distance. Semi-transparent faces are sorted by an OT key from camera z.
Faces retail would split get `clut_base` (the plan's decision 5: some models swap palettes on
large faces). Shadows (`R_KIND_SHADOW`) lie on the floor: they are pulled toward the eye along the
view ray by `4 + z/512` units, so the picture does not move and the depth test keeps them over the
floor. Decals get the same pull (below). The hands are their own layer: depth cleared, then drawn
over the scene, as `ot2` at OT 0 was.

**Decals (decal-zfight, 2026-12-05).** Some area objects are flat pictures laid on a wall or floor:
area 4's red painted writing (object model 477, six quads in one plane, semi-transparent) sits in
the plane of the wall behind it. Retail needs no depth for it: the OT key of a world face is its
farthest corner (`z_max >> 5`), a model face's its mean depth, so a part lying in a wall's plane
always lands in a nearer OT slot and is drawn after the wall. With the depth buffer the two fight:
the object's pose comes from the GTE's 12-bit matrices (`rt`, `tr`), and measured against the wall
face in camera space the writing wobbled between 0.3 units behind and 0.9 in front of it as the
view pitched (the wall itself is exact). Whenever it was behind, the wall won and the writing
vanished for a picture (15 of 349 pictures in the owner's spot, more often while the view moved).
The fix is at the model emitter (`render_model.c`, `part_is_decal`): an area object's or ground
item's part whose model-space vertices all lie in one plane (within a unit) is a decal and is pulled
toward the eye like a shadow, `4 + z/512` units (10 at 3,300): several times the pose's wobble,
growing with distance as the depth buffer's step does, and far less than a wall's thickness, so no
decal shows through a wall (a flat part 60 units behind a wall stays hidden: `st_render_test`).
Solid parts (doors, chests) and creatures are not decals: only something flat can lie in a surface.
The PS1 look is not affected (it replays the OT).

The sweep (the 36-area tour's arrival points with the tour's input, every 30th picture; camera-space
faces of the world and of every model part compared for coplanar overlap within 3 units):

- model parts lying in a world face: only area 4's writing (fixed) and area 2's door (model 402),
  whose edge faces touch the door frame 1 unit inside it; the door looks the same in modern and in
  the oracle (no visible face is involved);
- flat parts the rule now pulls: models 285 (areas 2, 23), 370 (6), 395 (44), 404 (20), 411 (18,
  20, 24), 427 (37), 475 (3, 6), 476 (12), 477 (4). Pictures of the tour in areas 2, 3, 6, 12,
  18, 20, 23, 24, 37 and 44 (960x720, 4x MSAA, every 5th) are identical before and after the change
  but for one pixel in area 20: nothing pulled shows through anything;
- world faces in one plane: area 37's blocks carry each of some triangles twice (the same three
  vertices, one with `depth_bias` -10/-20): both semi-transparent, so modern draws them in the OT's
  order like retail (depth tested, not written): no fight.

`tools/zspots/zspot_test.py` replays the owner's spot (a quick save kept outside git, the view
pitching down by `look` lines) and fails a picture where the writing's red pixels drop under a
quarter of those three pictures before and after: before the fix 15 pictures fail, after it none.

**Doors (door-zfight, 2026-12-05).** A closed wooden door (model 131; the doors are creatures, slots
of `vis_table_a`) stands in its doorway with its front in the plane of the doorway's own world faces:
the door block's frame and, where the door is closed, the block's own picture of the closed door. The
owner saw the door's frame replaced by a slightly offset copy (the block's faces) at a corridor's end
and at the stairwell's door to the Solitary Region. Retail has the same flip: the world's OT key is a
face's farthest corner, the model's its mean depth, and both land in the same few OT slots (119-121
at 3,800), so the PS1 look and the oracle draw the doorway's faces over the door's frame in some views
and the door in others, as the view turns (`pictures/` of the bug folder). Modern had it too, through
the GTE pose's wobble: in a turn on the spot the door lay from 2.5 units in front of its doorway to
1.1 behind it, and the doorway won the depth test in those pictures (the frame's right stile and top
went missing for a picture). A whole door is not flat, so the decal rule did not take it.

The fix extends the rule from flat parts to faces (`render_model.c`, `face_on_surface`): a face of a
creature, area object or ground item that lies in an opaque world face of the picture (facing the
same way within 6 degrees, every corner within 3 units of its plane, their boxes overlapping) is
pulled toward the eye like a decal (`4 + z/512` units along the view ray: the picture does not move).
The world is drawn before the models (`world_render_frame`), so its faces are in the draw list when
the parts come; the list's opaque world faces are gathered once a picture (`RDrawList.build`) and each
part tests only those near its box. Only faces lying in a world face move, into the open space in
front of that face; the part's other faces keep their depth, so nothing shows through a wall: the
`st_render_test` case now has a solid part whose front lies a unit behind the wall (drawn, as a door
in its doorway) and the same part 8 units behind (hidden), with the flat cases as before. The PS1 look
replays the OT and is unchanged (the owner's spots in the PS1 look: every picture identical).

The sweep (the 36-area tour's 57 arrival points and both owner spots, the player turning on the spot,
every 4th picture; and a scan of the stairwell, areas 0, 1, 40 and 41, from its six arrival points and
the owner's spot by the Solitary Region's door, three full turns at three pitches, every 2nd picture;
camera-space faces of the world and of every model part compared for coplanar overlap within 3 units):

- before the fix, model faces from 3 units in front of to 3 behind a world face: the doors at the
  owner's spots (model 131: from 3.5 in front to 2.9 behind its doorway in the stairwell, 3.0 to 1.3 at
  the corridor's end), area 2's door (402, edge faces 1 unit inside the frame), areas 24 (303, up to
  1.0 behind), 26 (392, 0.6), 27 (264, 0.7), 25 (415), 30 (308), 33 (322), 37 (131), 3 (454) and the
  shops' 410 (areas 44 and 46, up to 1.6); the stairwell's arrival points showed no other door in a
  world face (area 41's model 45 lies 12 units in front of its wall);
- after it, no model face lies behind a world face within the band anywhere (each is pulled at least
  4 units in front); the dumped pictures (every 40th of each tour leg, every 10th of each scan, 960x540)
  are the same before and after within 24 levels but for the owner's two doors, where the frame's
  stile and top come back in the turning views (`pictures/` of the bug folder): nothing pulled shows
  through anything.

`zspot_test.py` has the two doors (cover test, section 7): with the owner's view turning a little both
passed before and after (the door was in front there); turning on the spot, before the fix the corridor's
door lost to its doorway in 2 of 319 pictures and the stairwell's in 5 of 224, after it in none.

**Decals set into their wall (decal-embed, 2026-12-05).** Area 27's red writing (object model 477, the
picture of area 4's writing, a flat decal) was missing altogether in the owner's quick save, at every
angle; models alone (`--draw-only model`) showed it, and so did the oracle. It is not in its wall's plane:
the wall steps out under the upper wall by about 128 units, and the writing lies in the upper wall's plane,
120 units behind the face of the lower part, where it shows (camera space: wall faces 167 and 184 of the
picture at plane distance 1,484, the writing's 14 corners all 119.9 to 120.4 units behind it). Retail draws it
there by the object's OT depth bias: its area record's `depth_bias` is -5, so `world_draw_objects` sets
`sp->ot` 5 slots nearer (`ot_base` -5 in the record: 160 units of camera z, 32 a slot), and the wall's key
(its farthest corner) always comes before the writing's (its mean depth less 160). The depth buffer knows no
OT: the plain decal pull (4 + z/512, 7 units there) left it 113 units behind the wall, which won. Area 12's
writing (model 476) had the same trouble in part: its first glyphs were cut off behind the uneven rock face
in front of them (the tour's arrival point 12:1, the player turning).

The fix (`render_model.c`, `decal_embed_depth`): a decal (a flat area object or ground item part) with a
negative `ot_base` that lies behind an opaque world face of the picture, parallel to it (within about 6
degrees), seen through it (its corners' view rays meet the face's plane inside the face's box) and no deeper
than its bias (each corner's camera z behind the face's plane along its view ray, at most 32 units a slot),
is pulled toward the eye by that depth on top of the usual 4 + z/512: it lands just in front of the face, as a
decal lying in it would, and the picture does not move. Only decals the game itself lifts move, only out of a
face they are set into and by no more than the game's own lift; a decal behind a face it does not run parallel
to (a corner, a pillar's side), a deeper one, an unbiased one and a solid part stay hidden (`st_render_test`).
Shadows keep the plain pull (their -4/-5 slots lift them over the floor they lie on). The PS1 look replays the
OT and is unchanged.

The sweep (the tour's 65 arrival points, the player turning on the spot, every 4th picture at 960x540,
before and after): every picture the same but area 12's writing, which is now whole, as in the oracle
(`pictures/area12_*.png` in the bug folder). `zspot_test.py`'s `walltext_area27` (the owner's view
pitching down) fails before the fix (the writing missing in 167 of 349 pictures) and passes after it.

**Ground items and decorations sunk into the floor (ground-embed, 2026-12-06).** In the owner's quick
save in area 12 a Cune (money a creature dropped; ground item model 663, 175 vertices) was missing in modern
at every angle; models alone, the oracle and the PS1 look show it on the floor. A second save in area 12 had a
bone pile (object models 440 and 441) mostly gone under the floor. They lie under the floor face they rest
on: the Cune wholly, 56 to 74 units under faces 88 and 89 of the picture (their normals 1.00 with the world's
up); the bone pile up to 147 under, the rest above. The game places ground items by its collision floor
(`ground_items_update`'s fall stops on `next_floor_dist`), not by the faces drawn. Retail shows them whole by
the OT alone, with no bias (`ot_base` 0): the floor's key is its farthest corner (72 for the Cune's faces), a
model face's its mean depth (60 to 63 for the Cune; 69 to 87 for the bone pile against the floor's 100), so
the whole part comes after the floor. The depth buffer has no OT and the floor won.

The fix (`render_model.c`, `ground_embed_depth`): a part of a ground item or area object seen through a
floor face (an opaque world face of the picture, facing the eye, within 60 degrees of level: its normal
against the world's up in camera space, from the picture's camera; a corner counts when its view ray meets the
face's plane inside the face, before the corner) is pulled toward the eye by its deepest such corner's camera
z behind the face, on top of the usual 4 + z/512, when
- retail draws the whole part after that face: the face's OT key is above every face key of the part (the
  keys the drawers give: the face's farthest corner, the part's faces' mean depth plus their biases), and
- the part lies on the floor: every corner within 256 units of the face's plane, above or below (half the
  512-unit body a falling item has in the collision test). Not an item on the floor of a room below, and
  not a pillar, a tablet or a hanging sheet standing on the floor with its foot in it (area 0's object 410,
  2,450 units tall with a corner 46 under the floor, and the shop tablets of areas 11 and 32 keep their
  depth).

Every other world face in front of the part (a wall, a pillar's side, a floor retail draws after the part)
keeps hiding what it hid: the pull stops a unit short of the nearest corner it hides. So nothing shows
through a wall, and nothing retail's own order hides is shown. Creatures keep their depth. The PS1 look
replays the OT and is unchanged.

The sweep (the tour's 65 arrival points, the player turning on the spot, every 8th picture at 960x540,
before and after): every picture the same but area 25's arrival point, where a ground item (model 708, a
blade lying half in the floor) is now whole. Two items of area 3 (points 3:5 and 3:6, item models 663 and
699) lie 84 to 256 units under the floor across the lava; their keys (297 to 327) are above the floor's (283),
so retail hides them (the oracle does not show them) and they stay hidden. `zspot_test.py`'s `cune_area12` and `skeleton_area12` (the owner's
two saves, the view pitching down) fail before the fix (1.2% and 26% of the models' pixels shown) and pass
after it (at least 94% and 85%).

**A plate beside a vase: each piece of a part on its own (floor-plates, 2026-12-06).** In the owner's quick
save in area 5 two plates lie on the floor beside a vase and a skeleton. Their rims showed but the inner
discs were cut off by the floor in modern; the oracle and the PS1 look show them whole. The plates and the
vase are one area object part (model 310, 67 vertices: two plates, each about 750 units across and 80 deep, and
the vase, 557 units tall); the skeleton is another (model 311, 266 vertices, in many separate bones). The
plates' discs dip up to 36 units under the floor faces (faces 119, 120 and 143 of the picture), and retail's
OT draws them over the floor (floor face 143's key is 114, faces 119 and 120's 65; the near plate's faces'
keys are at most 59, the far plate's 75). But the rule judged the part as a whole: with the vase in it not
every corner was within 256 units of the floor's plane (557 units), and the part's highest face key (75, the
far plate's) was above the key of the small floor faces 119 and 120 (65) the near plate's edge dips under,
so those faces counted as covering faces and the pull stopped short of them (4 units).

The fix (`render_model.c`, `part_pieces`): a part's vertices are split into pieces, the vertices its faces
join (a union of each face's corners), and `ground_embed_depth` judges each piece on its own: its own
corners, its own faces' keys, its own pull. A vertex no face uses is in no piece (it is not drawn). A part of
one piece is judged as before; a pulled piece no longer pulls the rest of its part, and the rest keeps its
depth. Now the near plate is pulled by 21 units (its faces' keys, 59, are under 65), the far plate by 36,
and the vase is not pulled. The door-zfight test is still skipped for a part with a pulled piece, as it was
for a pulled part.

The sweep (the tour's 65 arrival points, the player turning on the spot, every 8th picture at 960x540,
before and after): 58 points have every picture the same. In the other seven (3:3, 4:1 to 4:5, 12:1) a
handful of pictures differ by 8 to 74 pixels, all at a bone pile or skeleton (separate bones in one part):
each bone now has its own pull, so where bones cross or meet the floor a few pixels change (in the owner's
skeleton save of area 12, 298 pixels where the ribs cross the spine; its zspot still passes, and the Cune
and wall-writing saves give the same picture before and after). `zspot_test.py`'s `plates_area5` (the owner's save, the view pitching down) fails
before the fix (88.7% of the models' pixels shown, in all 349 pictures under 95%) and passes after it (at
least 98.1%); every other spot still passes (`cune_area12` at least 94.2%, `skeleton_area12` 85.4%).

**A Cune under the floor face right over it (cune-under-ground, 2026-12-07).** In the owner's quick save in area 32
(Water World, the Watery Labyrinth) a Cune (item model 663) lay on the floor in front of the player, and modern
showed only the floor. Unlike area 12's Cune, the oracle and the PS1 look hide it too. It rests 230 to 300 units
under a sloping floor face (about 1,000 units across, 20 degrees from level: its normal 0.94 with the world's up),
the floor of the spot it lies on (the eye is 1,584 units above the face's plane, the player's eye height). The
face's OT key, its farthest corner (camera z 1,744), is 54; the Cune's faces' mean depths are up to 60 (z 1,920),
so retail draws the floor last and the floor covers it; the ground-embed rule above follows retail's keys and
its 256-unit limit (the deepest corner is 296 under), so modern kept it hidden as well. Retail's own picture is
the artefact here: an item the player can walk to and pick up but never sees.

The fix (`render_model.c`, `ground_embed_depth`): the game rests a ground item on its collision floor
(`ground_items_update`: the fall stops where the floor is 512 units under the top of the item's body), so a drawn
floor face lying over the item within that body is not one it could have landed on: it is the drawn floor of the
spot the item lies on. A piece of a ground item is now also pulled in front of a floor face (level within 60
degrees, as above) when a corner of the piece lies straight under the face (moved along the world's up onto the
face's plane, inside the face) and every corner is within 512 units of the face's plane, whatever the OT keys
say. Everything else stands: a floor the item lies past (a ledge's top face hiding an item on the lower floor
beyond its edge: no corner is under it) keeps hiding what it hid, so does every other face in front (the pull
stops a unit short of it), an item 512 or more under stays hidden, and area objects (pillars, tablets, bones)
and creatures keep their rules. The PS1 look replays the OT and still hides it, as the PS1 does.

The sweep (the tour's 65 arrival points, the player turning on the spot and, a second leg, the view pitched down
first; every 8th picture at 960x540, logging each item piece the new test pulls): the new test pulled something in
four places only (areas 4:3, 9:1, 18:2, 20:1), each by 0.1 to 20 units (an item's corner just under the floor), and
the dumped pictures there are the same before and after. The items of area 3 that lie under the floor across the
lava (3:5, 3:6, models 663 and 699) are not under a floor face within 512 units (the faces hiding them lie 625 to
6,200 units from them): they stay hidden, as in the oracle. `zspot_test.py`'s `cune_area32` (the owner's save, the
view pitching down) fails before the fix (7.0% of the models' pixels shown) and passes after it (at least 94.8%;
the spot's colour tolerance is 12, as the full picture's look pass lifts the Cune by about 2 levels a channel
there); every other spot still passes.

Camera-space parts (`camera` set: effects with no view matrix) always use the PS1-look replay; they
only appear when effects are drawn.

**Effects (effect-bias, effect-floor, effect-glow, effect-inside, effect-near, effect-size, 2026-12-09).**
Rules for effect parts (`R_KIND_EFFECT`, the scene, not camera space), found with `tools/fx-compare`
([FX_COMPARE.md](FX_COMPARE.md)), which casts every creature spell and player magic and compares the
effect's pixels in modern with the oracle's:

- *effect-bias.* Fatalis saw the Berserker's flame (effect 89; also the Jinn Lord's 85 and effect
  151) start as fire under the floor around the caster's circle: shown by the oracle, missing in
  modern until it rose above the floor. The update scales the flame by `rcos((32 - life) << 6)`, so
  it starts pointing down into the floor. Retail draws every effect at `ot_cur - 7`
  (`world_draw_effects_placements`): seven OT slots, 224 units of camera z, in front of where its
  depth puts it, so the floor (keyed by its farthest corner) is drawn first and the flame over it.
  Modern pulls each effect face toward the eye by that much, as a uniform scale toward the eye
  about the face's mean z (the picture does not move). Placements (`ot_cur - 20`) are left as
  they were: none showed a difference.
- *effect-floor.* 224 units only let the top of the flame through: the flame reaches hundreds of
  units under the floor tile it stands on, whose key (its farthest corner) is still behind the
  flame's faces, so retail draws the whole cup over it. Each effect face is also pulled in front
  of the level world faces (within 60 degrees of up) it overlaps on the screen with a corner under
  their plane, that reach behind its nearest corner (the floor it stands in; a floor wholly in
  front of it, sorted late only by a depth bias, is one retail cuts into pieces with their own
  keys) and whose OT key is above the face's (drawn before it on the PS1); never up to a wall or
  other non-level face covering one of its corners (the pull stops a unit short), so an effect does
  not show through a wall. A floor retail draws after the face neither pulls nor stops it, and a
  part the eye is inside (effect-inside) is not pulled. The `fx_berserker_flame` ctest counts the
  flame's pixels in the frames of its rise: 3 before, 954 with effect-bias alone, 1,420 with
  effect-floor too (it asks for 1,000).
- *effect-glow.* Effects are only ever drawn by `mesh_draw_part_nccs` (their draw flags have
  neither 0x80 nor 0x40): lit, no depth cue, no tint. Modern applied the per-pixel fog to them
  like any part, so ICE SABRE's blue shards came out brown-grey and the glows of UNHOLY SPIRITS
  and other spells faded into the fog. The fog is now off for NCCS effect parts.
- *effect-inside.* The Hallow Mage's and the Necron's clouds grow around the player. Retail's GTE
  still projects the faces beside and behind the eye, so the cloud tints the whole view; modern
  culled the back faces and the view inside the cloud was clear. When the eye is inside an effect
  part's camera-space box, its faces are drawn on both sides, so the far wall of the cloud is seen
  from within.
- *effect-near* and *effect-size.* Many areas keep ambient haze about the player: large additive
  billboards (area 13's, model 118, about 1,300 units across). Retail drops an effect face whose
  OT depth is `near_z` (11) or less, a mean z under about 380, and the PS1's GPU skips a triangle
  1024 or more pixels wide or 512 or more high on its 320x240 screen, so the haze shows only at a
  distance and never fills the view. Modern drew every billboard, at the lens too, and the view of
  area 13 (and of areas 3, 5, 10, 12, 24, 25, 32, 37 at times) washed out to yellow or white.
  Effect faces now keep both cuts: the near one on the face's camera z as retail computes the key,
  the size one on the face's recorded screen corners (a quad loses only the half the GPU skips).

## 5. Draw distance

Models stay at retail's distances: the game decides which creatures, objects and items it draws
(`vis_table_*` and its own range checks) and the hook records what it drew. The modern fog follows
`draw_distance` like the world (the far distance scales), so models fade with the floor. Drawing
models past retail's range is M2e's draw-distance option (section 9).

## 6. Comparison (PS1 look 1x, models only)

`--render-compare DIR --draw-only model` in the comparison build, the native models against the
oracle's model primitives (the census: hands, creatures, objects, items). Exact = identical pixels;
within one step = also those one 5-bit step off; over 3% = pictures with more than 3% of pixels off
away from edges.

| Run | Pictures | Over 3% | Exact | Within one step | The pictures over |
| --- | ---: | ---: | ---: | ---: | --- |
| s_idle | 598 | 1 | 99.93% | 99.95% | the loading picture |
| s_move_x | 281 | 1 | 99.85% | 99.90% | loading |
| s_main | 436 | 1 | 99.91% | 99.93% | loading |
| s_walk | 538 | 1 | 99.93% | 99.95% | loading |
| s_area | 720 | 1 | 99.80% | 99.89% | loading |
| s_area5 | 639 | 1 | 99.89% | 99.93% | loading |
| s_combat | 761 | 1 | 99.79% | 99.88% | loading |
| s_items | 1005 | 1 | 99.84% | 99.91% | loading |
| s_equip_info | 301 | 1 | 99.92% | 99.95% | loading |
| s_tablet | 1116 | 2 | 99.93% | 99.95% | loading; a warp's arrival |
| s_menus | 8615 | 5 | 99.94% | 99.97% | the loading picture, once per area load (5) |
| s_card | 310 | 1 | 99.61% | 99.82% | loading |
| s_death | 614 | 144 | 89.48% | 92.40% | loading; the title after the game over (front end, M2f) |
| s_soak | 2008 | 144 | 96.69% | 97.63% | loading; the title after the game over (front end, M2f) |
| tour, 35 areas | 15679 | 38 | 99.83% | 99.89% | per area: loading; areas 44-46 the arrival picture (VRAM already changed) |
| tour, area 47 | 448 | 275 | 69.39% | 69.73% | the arrival point is a shop: a saved picture (M2e) |

Away from frame operations every picture is under 3% off. The remaining differences are one 5-bit
step of colour (mode-0 blending and dithering) or primitive edges.

The tour runs each area's first arrival point (`--teleport A:1`) with the tour's input (walk, turn,
attack with both hands, look, idle) and `--draw-only model`: `out/m2d/tour_cmp.sh`. Most arrival
points show only the hands and a door; the creatures, NPCs and items are covered by the schedules
(s_combat: a slime close up and the bottle it drops; s_items: items on the ground) and the scenes
below.

State compares: every schedule (14), s_end and the front end MATCH with `--renderer native` and
with the oracle, on Windows and Linux (the hooks change nothing in game state; s_card's card image
keeps its known 2-byte OpenBIOS difference).

Scripts used (not in git): `out/m2d/cmp.sh`, `out/m2d/tour_cmp.sh`, `out/m2d/state_all.sh`,
`out/m2d/scene.sh` (a teleport or quick load dumped in modern, PS1 look and oracle).

### Scenes

Dumps are in `out/m2d` (not in git): each in `_modern` (640x480), `_ps1` (PS1 look) and `_oracle`:

| Scene | Where | Frame |
| --- | --- | --- |
| a creature close up (red slime, then dying, semi-transparent, with the bottle it drops) | `dump_s_combat_*` | 680, 760 |
| an item on the ground (bottle) | `dump_s_items_*` | 760 |
| an NPC: the snake lady's shop (area 44) | `scenes/a44_npc_*` | 100 |
| an NPC: the caged shopkeeper (area 45) | `scenes/a45_npc_*` | 100 |
| a creature at mid distance (area 13's ghost) | `scenes/a13_creature_*` | 125 |
| the hands, a weapon swing | `scenes/a00_hands_*` | 310 |

Quick saves for these (`--quick-load FILE`, made by this build) are in `E:\code\st-builds\m2d-scenes`:
`creature_area13`, `item_s_combat`, `npc_area5_tablet` (in front of the tablet that warps to the
snake lady; a shop itself cannot be quick saved: the player is busy talking).

### Why areas 04 and 13 were black in M2c's dumps

Not a dump or teleport bug. Area 13: the ghost at the first arrival point kills the new character
(HP 0 at about frame 150), and the game over goes to the title menu (from about 175), front end and
black in native until M2f. Area 4: the fallback arrival point is over a drop; the player falls (the
area banner over black at 100), dies, and the title shows from 125. Both are in
[SAVE_STATES.md](SAVE_STATES.md).

## 7. Tests

- `render_compare_model` (comparison build): area 0 from `--skip-frontend`, 600 frames, models
  only (the hands, the doors): 598 pictures, at most one over (loading).
- `render_compare_model_walk`: area 0's first arrival point with the tour's walk/turn/attack input,
  world and models together (the weapon swing, the stairwell): 448 pictures, at most one over.
- `render_compare_model_npc`: area 44's arrival (the snake lady's shop), models only, 300 frames:
  298 pictures, 99.73% exact; two over, both frame ops (loading, and the shop entry at 181, drawn
  with the VRAM the shop has already loaded; from 182 on the pictures are exact).
- `st_render_test` (no disc, GL): a wall block and an area object through the world and model
  emitters in modern with 4x MSAA: a flat object a unit behind the wall's plane is drawn over it
  (decal-zfight), so is a solid one whose front lies a unit behind it (door-zfight); a solid one 8
  units behind and a flat one 60 units behind stay hidden; with an OT bias of -5 a flat object 120 units
  behind is drawn (decal-embed), one 200 behind, one without the bias and a solid one stay hidden.
  ground-embed: a floor 600 units under the eye and a part on it: a ground item 60 units under the floor
  and an area object 120 under are drawn over it; an area object 300 under, a creature 60 under, and an
  area object whose OT key is above the floor's (retail draws the floor last) stay hidden. floor-plates: the same part with a
  second piece in it, a post 600 units tall beside it with its foot in the floor: the part 60 units under
  the floor is still drawn over it (0 pixels before the fix), one 300 under still hidden. cune-under-ground: a
  ground item 300 units under the floor over it is drawn (as with no floor), so is one under a floor retail's OT
  draws last (0 pixels before the fix for both); an area object 300 under, an item 700 under, and an area object
  retail draws under the floor stay hidden; an item 120 under the floor's plane but past its far edge (a ledge)
  shows exactly the pixels a creature there does.
- Local, not in ctest (the quick saves are a player's): `tools/zspots/zspot_test.py --exe
  out/windows-clang-compare/zeptar.exe --disc ... --saves <folder holding zfight-decal-1205/ and
  zfight-door-1205/, walltext-invisible-1205/, cune-underfloor-1206/, plates-zfight-1206/ and
  cune-under-ground-1207/>` (section 4): area 4's writing, and the two doors, each
  with the owner's view turning a little (`door_look.txt`) and with the player turning on the spot
  (`door_turn.txt`), area 27's writing set into its wall (`walltext_area27`, which must also be seen
  in half the pictures), and area 12's Cune and bone pile sunk into the floor (`cune_area12`,
  `skeleton_area12`, from `cune-underfloor-1206/`: at least 60% of the models' pixels shown in every
  picture), area 5's plates beside a vase (`plates_area5`, from `plates-zfight-1206/`: at least 95%), and
  area 32's Cune under the floor right over it (`cune_area32`, from `cune-under-ground-1207/`: at least 60%).

## 8. Performance

Headless and silent, windows-clang release, RTX 5080, `ST_RENDER_STATS=1` (two runs each, the
second shown; the first agreed within 4%):

| Run | Renderer | Wall time | `render_build` mean / max | Primitives a picture | Record mean / max |
| --- | --- | ---: | ---: | ---: | ---: |
| `--start st`, 2,000 frames (2,031 pictures, area 0: world, hands, doors) | oracle | 3.17 s | | | |
| | native modern 640x480 | 1.66 s | 0.024 / 0.107 ms | 498 | 31.1 / 31.6 KiB |
| | native modern 960x720 | 1.67 s | 0.024 / 0.074 ms | 498 | 31.1 / 31.6 KiB |
| | native PS1 look | 1.70 s | 0.039 / 0.123 ms | 301 | 31.1 / 31.6 KiB |
| `--teleport 45:1`, 600 frames (701 pictures, the caged shopkeeper, an NPC close up) | oracle | 1.63 s | | | |
| | native modern | 0.94 s | 0.034 / 0.164 ms | 664 | 42.3 / 91.1 KiB |
| | native PS1 look | 0.95 s | 0.059 / 0.212 ms | 491 | 42.3 / 91.1 KiB |

M2c's world-only run was 1.65 s modern and 1.68 s in the PS1 look: the models add almost nothing.
`render_build` stays far under the 1 ms budget (the PS1 look costs more: the integer replay with
subdivision). The record stays under 100 KiB a tick (the ring holds 4 MiB). The two paths emit
different primitives (modern keeps the faces retail's near cut dropped and splits nothing; the PS1
look subdivides as retail did), so their counts differ.

## 9. For M2e (2D, menus, frame ops, draw distance)

What the model phase leaves for M2e, and where to start:

- **2D order against the hands.** The hands are `ot2`, linked into the frame's OT at entry 0, and
  native draws them as `R_LAYER_HANDS` (depth cleared, then drawn over the scene). The HUD, text,
  windows and fades also go into OT 0 or are DrawPrim'd after the OT: give them `R_LAYER_2D` (after
  the hands, no depth). Check what retail adds to OT 0 *before* `ot2` is linked: a primitive added
  earlier to the same entry is drawn after it (the OT draws the last added first), so a 2D item
  added before the link draws over the hands, one added after it under them. The pipeline sorts a
  layer by `ot_key` then insertion, so put any 2D item that retail draws under the hands in
  `R_LAYER_SCENE` with `ot_key` 0, or add a layer.
- **Frame ops are what remain in every comparison.** In every model run the only pictures over 3%
  are frame operations, not models: the "Now Loading" picture (34 frames after every teleport,
  images moved into both display buffers, `--render-compare` skips most of it via
  `gpu_prims_given`); the arrival picture of a warp (areas 44-46 and s_tablet: the record is drawn
  with VRAM already holding the next area: hold the last picture or snapshot the texture pages);
  the title after a game over (s_death, s_soak: front end, M2f); and area 47's arrival point, a
  shop whose picture is a saved screen (`LoadImage` of 320x240 into the draw buffer every tick, no
  3D drawn). The pause and equipment menus (s_items, s_equip_info) show a saved picture of the
  world: M2c's world-only numbers there were 80% and 91% exact because of it (M2_WORLD.md section
  6); M2e's saved-screen op fixes both. Once the loading picture is a native frame op, drop
  `--render-compare`'s skip and expect 0 over on the idle schedules.
- **Effects** (`R_PATH_EFFECT`: `effects.slots` and `placement_objects.objects`) are already
  recorded by the model hooks and skipped by the emitter (`ST_RENDER_EFFECT_MODELS` in
  `render_model.c`). Build with `-DST_RENDER_EFFECT_MODELS=1` to see them drawn as models,
  unverified. To finish them (the effects phase): compare with `--draw-only effect`; parts with
  `camera` set (`model_draw` with no view matrix: the face loops got camera-space x/y as screen
  coordinates) always take the PS1-look replay and need a modern path; check the semi modes and
  additive effects against `abr`; placements can record the same `(kind, slot, model, part)` twice
  in a tick, so pair by order or add a sequence number to the identity before M2h.
- **Draw distance.** The option is `RenderSettings.draw_distance` (settings key `draw_distance`,
  1..16), which already scales the modern fog's far distance for the world and the models alike.
  The world record carries the PVS before the wedge and range cut (M2_WORLD.md section 5): to draw
  blocks past retail's range, record their meshes and translations in `st_render_world.c` (the hook
  copies only the blocks drawn) and emit them in modern only. Models: keep retail's set. Which
  creatures, objects and items are drawn is decided by game code (`vis_table_*`, the AI's range
  checks); drawing more would mean changing game logic or recording poses the game never computed,
  and a creature popping in at retail's range is hidden by the fog. If the owner wants models
  farther, record the off-range objects' static poses from the hook without touching game state,
  and check s_soak and the tour still MATCH.
- **Helpers.** `port/render/render_mesh.{h,c}` has the exact GTE colour arithmetic, RTPS, NCLIP,
  RCpoly and the screen- and camera-space emits (`ps_emit`, `m_emit`). 2D helpers that use `RotTransPers`
  (3D-positioned 2D, e.g. damage numbers or the lock-on marker, if any) can use `ps_rtp` for the
  PS1 look and an `R_SPACE_VIEW` primitive with `R_PRIM_NO_DEPTH` in modern.
- **Census.** Add `"2d"` to `NATIVE` in `tools/draw-census/census.py` when the 2D sites are native;
  the gate is zero oracle draws on the native census run.
- **Measure** with `ST_RENDER_STATS=1` (section 8): `render_build` time, primitives and record size
  per picture at exit.
