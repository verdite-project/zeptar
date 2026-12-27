# Seamless doors

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `seamless_doors` (settings.ini) | `--seamless-doors 0\|1` | Gameplay, "Seamless Doors" | 0; the Modern preset turns it on |

A door to another area opens onto that area: it is seen through the doorway, and the player walks in, with no
black screen and no jump, and can look or walk back. All 62 such doors (31 pairs). The teleport stones (kind 237)
and the walk-in falls (239) stay as they are: they are not doors.

It needs the native renderer's modern look, on OpenGL or Vulkan (`RenderBackend.scene_vram`); elsewhere (PS1 look, the
oracle) the game's own doors run untouched.

## What the game has

A door between areas is a sequence object (table B, kind 224) and a leaf (table A, 56..63). Behind the leaf there is
a dead end. The object names the cell of the other area that matches its own, and the quarter turns between the two,
so every pair's place is known exactly. The areas are never put on one map (several would overlap): each doorway
joins two of them by itself.

`game/st_seam_doors.inc` has, for each side, the point the two areas are joined at: the middle of the shut leaf, as it
stands in the running game. So a door is in one place whichever side it is opened from, each area is seen up to its
own side of the leaf, and nothing of the other shows before the leaf moves. A pair's two leaves turn the same way in
all but three: there each side's opens away from the player (3/0, 3/1) or towards him (27/13), and the one side's (3/0,
3/1, 28/4) is turned half round, so that a door always opens one way. At 23/1 and 15/1 the area has the leaf 256 and 1024
short of the doorway's frame: there the areas are joined at the frame, as everywhere, and the leaf is moved into it.
(`leaf_place`; with the setting off the leaves are where the disc has them.) Five pairs (10/9, 10/11, 21/1,
21/5, 37/4 and their other sides) have the shut leaf at the two ends of a frame 256 deep that both areas have: they are
joined at its end, so that the frame is there once, and the open leaf is in one place. (The one copy is painted black;
`seam_drop`, render_pipeline.c, leaves out what lies wholly behind the plane.) Where one side has no frame of its
own (28/4, 28/7; and 1/31 gives way to 0/4's) the areas are seen to change at its near end, so that the other side's is
whole (`cut`). The doorways in area 1 have a floor seen 512 lower at the door than it is walked on,
which is sloped while the door is open.

### The frames

Three doorways (1/3, 1/31, 4/35) have a frame of another kind, one part of their area's model (1: part 29, 4: part 43):
1792 x 2816 where all others are 2048 x 3072, so the leaf stands through it, with a ring of ten faces from it to the
cave's edge. One corner of that edge, at (-974, -50), is inside the usual opening: a gap beside 0/4's frame, which 1/31
gives way to. `game/st_seam_frame.c` changes the part in the loaded model: the frame is made as large as all others, the
corner is put on its corner, and the ring fills what is left up to the cave, with the frame's texture at the frame's own
scale. 1/3's leaf, which the area has 128 lower than its doorway and than the other side's, is raised (`SeamDoor.lift`).
With the setting off all of it is as on the disc.

## How

Two whole games run while a door is open: the player's, and the other area's, with nobody in it.

1. **The other game** (`port/platform/seam.c`). As the leaf starts to turn, the running game is copied in memory; the
   copy goes through the door and loads the area (25 to 40 ms). What a tick of play can change is about 7 MB
   (`port/platform/savestate.c`, `sync_live`): main RAM, the game's own data, the stack in use, VRAM, sound RAM.
2. **Both live.** For each tick of the player's game the other is put in its place, runs a tick of its own and is put
   back: 3 to 5 ms on a slow machine. It has no pads, and the player's stand-in does nothing but be where he is.
   Creatures there see him and fight him (below), but the door's dead end is closed to them: nothing follows through.
3. **The doorway** (`port/render`). Both scenes are drawn with the picture's camera, the other one's carried over by
   the door (`render_seam_camera`), each moving between its own ticks. The fragment shader decides by where a pixel's
   ray passes the plane: the near scene loses what lies beyond the doorway, the far one keeps only that (`RSeamCut`).
   The leaf is never cut.
4. **Walking through** (`game/st_seam.c`). As the player passes the plane the two games change places; nothing is
   loaded. What is his goes with him: the viewer, the inventory, the progress, the things dropped (`Common`). If he
   changed what he holds meanwhile, its models are read.
5. **Sound.** Both areas are heard as loud as ever. As he walks through, what sounds in the area he leaves goes on there
   (its next 5 vblanks are made at once, `audio_beside_lead`).
6. **The leaf.** Each area has its own, of its own make, light and fog. Shut, the one of the side the
   player is on is seen; open, that of the area it opens into (`SeamDoor.pulled`), where it stands then, from either
   side. So for a player on the other side the one gives way to the other as the leaf opens, and comes back as it shuts
   (`leaf_change`, `RModelPart.fade`), done at `LEAF_CHANGED`, about when he can go through; walking through changes
   nothing. The other area's picture is a tick old when it is drawn, so its leaf is moved a tick ahead (`next_frame`).
   Both games draw theirs all the time, and the one that is not to be seen is left out of the picture (`R_LEAF_UNSEEN`):
   the game reads a creature's model and textures as it comes into sight and lights it up out of the dark for 32 ticks,
   which showed on the leaf (`leaf_ready`).
   It also lets go of all creatures' models as the player comes into another zone of the area (a few steps past the
   door, the doorway is in none): the open leaf's are kept (`__wrap_creatures_update`), or it was gone for a tick.
   (A door gone through while the light still changes, as after a torch is lit, left the next area dark in the original,
   with the torch burning: here the area chooses its light afresh, `go_through`.)
7. The leaf shuts when he is 8192 away, as the game's own doors, and the other game is dropped. An area is as it was
   left as long as its door stays open; after that it is loaded again from the progress, as in the game.

The player is never held: the game stops him while the leaf turns (`object_sequence_state`, `player_stop_motion`), here
he walks and looks as he was in the same tick. The leaf is solid until it is half open (16 ticks). One that opens
towards him (`SeamDoor.pulled`) pushes him back as it comes, as the doors inside the areas do (`leaf_push`).

## Fighting through a door

`game/st_seam_fight.c`. Each game knows only its own creatures; what crosses is passed between them once a tick, turned
and moved by the door.

- **The player's swings and steps.** While the player's hands and steps are worked out, and only then, the creatures
  in reach beyond the doorway (a line from him to them has to pass through it) are put in free slots of his own area's
  table A. So the game's own code aims at them, hits them and bumps into them.
- **A hit** is worked out by the game's `creature_take_damage` in the player's game, under the creature's own area: the
  gain, the drop, the wear, the kill (`area_kills`, `creatures_gone` of that area) are as if he stood there, and they
  stay if the door shuts before anyone goes in. The creature's own game is told what it lost and whether it fell.
- **His arrows and spells** go over to the other game once they pass the plane; what they hit comes back as a hit.
- **The creatures' blows** on the stand-in are the player's, if the line passes through the doorway.
- **Their shots** stay in their own game, with the dead end out of the way, are drawn on this side too
  (`RSeam.guests`: after this side's scene, as many are semi-transparent), and this area's walls stop them.

### Why creatures do not walk through

Retail keeps each creature in its part of the area: every map block has a region (`MapBlock.region`), and
`creature_move` stops a creature on a block of another region than its home's. It follows the player anywhere in its
region, through an open door too, and no further. Of the 108 doors inside the areas 70 are such borders. All but one
of the 62 doorways between areas are in region 255, where few creatures live: at 49 of them none can reach the doorway
at all. The others are 6/34, 6/37, 8/18, 8/20, 14/1, 17/0, 21/1, 21/5, 26/12, 26/15, 32/4, 32/9 and 37/4. A creature
also goes back home, as it was, when the player enters another zone (`MapBlock.zone`); killed, it is gone for good.

## The shaft

The Shadow Tower's areas 0, 40 and 41 are one shaft in three pieces, walled by the same ring of 24 blocks at every
height (shape, textures and collision). Nothing in the game joins them, and from one of them the shaft ended in black.
With `seamless_doors` on each is drawn with the others over and under it (`game/st_shaft.c`). It is scenery alone: a fall
is the game's own, deadly after 3.6 blocks, and the next section is 4 blocks down.

- **Where they are.** y 75 of area 0 is y 63 of area 40 (which lies a cell further in z), y 71 of 40 is y 63 of 41 (blocks
  of 4096, down positive). The ring comes out even at whole blocks only, so the lowest floor of one area (72.75, 68.75)
  is 4 blocks over the highest of the next (64.75).
- **The other sections.** Nothing moves in them and all three have the same textures, so their blocks are drawn with this
  area's, read off the disc once (`st_shaft_sections`, game/render/st_render_world.c `section_blocks`). This area's own
  ring past its ends is left out (`st_shaft_trim`). The doors in their walls are not drawn: two blocks deep in the wall,
  none is seen from 4 blocks above or below.
- **This one.** Each block lists the blocks seen from it, and the tower's lists are made for a player on its walkways, at
  the game's own distance. In the shaft the blocks around the eye are added to the list (`st_shaft_visible`).

## Seen as far as the fog

The game draws a block within a straight-line distance measured to its corner; the fog goes by the depth in the picture.
At the picture's edges one sees further than at its middle, and the tower's blocks are large: they came into view before
the fog had covered them. With a seamless door open, and in the shaft, a block is drawn until all of it is past the depth
the fog covers, at every draw distance, 1 included, as everywhere
([M2_2D.md](M2_2D.md) section 4).

## Limits

- What would hold the game there with nobody in it (a speech, a warp) is taken back: the other area then stands still
  until it is walked into, and the speech is heard then.
- Creatures do not walk through (above).
- A save state or quick save made with a door open loads with it shut.

## Tests

- `ctest -R seamless_door` (with the disc): a door opened and walked through three times, on OpenGL and on Vulkan (with the
  validation layer); with the setting off, the game's own door.
- `st_render_test` (`test_seam`), on both backends: the doorway's edges, the kept scene's textures, a leaf half come in.
