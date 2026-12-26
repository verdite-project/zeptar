# The automap

A floor plan of the area the player is in, built from the area's own collision model and map blocks, drawn
over the game as a full map and a corner minimap. It follows KF4 holyland's automap mod (`port/overlay/automap_view.cpp`,
`game/automap.c` there). The plan, the milestones and the owner's decisions are in the automap plan (M0 to M7).

The decomp stays as it is. The map only reads the game's memory, from the host's side at the vblank, and never
writes it.

## Data

These are the facts the map is built on, from the decomp at its pin (`decomp/`, paths relative to it). The numbers
were checked on the retail disc (USA) with `--automap-dump`.

### Areas and blocks

- There are 36 areas: 0-6, 8-15, 17, 18, 20, 21, 23-28, 30, 32, 33, 37, 38, 40, 41 and 44-47.
  - Areas 0, 40 and 41 are the stairwell. All three run area 0's overlay (`FDAT_002.BIN`), so the overlay
    installed (`port_overlay_area`) does not name the area. `area_state.area` does.
  - Areas 44-47 are the shops.
- **Map blocks.** An area is at most 512 map blocks: `MapBlock vis_records[512]` (`include/game/world/vis.h`).
  - Each record is 12 bytes: `part` at 0, `turn` at 3 (bits 0-1), `zone` at 7, `cell_x`/`cell_y`/`cell_z` at
    8-10, `y_offset` at 11.
  - Unused records have cell (255, 0, 0). The areas use 1 to 508 of the 512.
- **Block origin** (`collision_source_positions`, `src/game/world/vis_sources.c:71-80`):
  - x = `cell_x << 12`
  - y = `(cell_y << 12) + ((y_offset - 128) << 7)`
  - z = `cell_z << 12`
- **Units.** A cell is 4096 units, and y grows downward.
- **Size.** Measured across all 36 areas, the blocks span cells x 38-101 and z 45-88. The biggest area (23) is
  about 177,000 by 137,000 units.
- **Where the records come from.** FDAT.T member `area * 10 + 1` (0xF800 bytes) holds the records at offset 0.
  Then come 512 source masks of 64 bytes and 3 × 128 axis masks. `area_load_update` copies the member verbatim
  (`src/game/area/area_load.c:600`).

### The collision model

- **Where it is.** FDAT.T member `world * 10 + 5` is read straight into `area_collision_buffer` (0x9800 bytes,
  `area_load.c:731`).
  - No pointers are fixed up: every offset in it counts from the file's start + 12.
  - The world is the area itself whenever a warp loads an area (`area_request_load(area, area, ...)`).
  - On the disc the members are 12 to 39 KB.
- **The file.** It is an ordinary model file (`world_draw` can draw it: `world_state.draw_collision`).
  - A 12-byte header comes first.
  - Then come the 40-byte `CollisionPart` headers, indexed by `MapBlock.part` (`vis.h:122-137`, the same record
    as `MeshHeader`).
- **A part's faces** come after its four render face lists, in this order (`collision.c:131-135`):

  | List | Bytes each | Count field |
  |---|---|---|
  | FT3 | 20 | `n18` |
  | FT4 | 28 | `n1c` |
  | GT3 | 24 | `n1a` |
  | GT4 | 32 | `n1e` |

  Then come `n_tris` `CollisionTri` (12 bytes) and `n_quads` `CollisionQuad` (16 bytes).
- **A face record:** `push_x`, `push_z`, `u16 flags`, `u16 normal`, `u16 v[3 or 4]`.
  - A vertex is the `SVECTOR` at `part.vertices + v` (v is a byte offset).
  - Its coordinates are relative to the block's origin: about -2048 to 2048 in x and z, and up to -4096 in y
    (up).
  - A quad's triangles are (0, 1, 2) and (1, 3, 2).
- **The turn.** A vertex is turned by `quarter_turn_matrices[turn & 3]` (`src/game/core/tables.c:48-53`), then
  moved to the block's origin:

  | Turn | x' | z' |
  |---|---|---|
  | 0 | x | z |
  | 1 | -z | x |
  | 2 | -x | -z |
  | 3 | z | -x |

### Face flags (`collision_test_triangles`, `src/game/collision/collision.c:205-290`)

Floor, wall and ceiling are decided by the flag bits alone (1, 2 and 4). A face can carry more than one.

| Bit | Meaning | On the map |
|---|---|---|
| 1 | floor | a floor layer |
| 2 | wall | wall spans; a floor with a wall rising from it is drawn as wall |
| 4 | ceiling | ignored |
| 0x10, 0x20 | footstep sounds 1 and 2 (`play_footstep_sound`, `src/game/sound/sound.c:42-55`) | plain floor |
| 0x40 | water surface (`player_update_submersion`, `src/game/player/player_status.c:50-56`) | water |
| 0x80 | fire floor: 150 fire damage (`src/game/player/player_update.c:673-678`) | fire |
| 0x100 | poison floor (`player_update.c:661-665`) | poison |
| 0x200 | acid floor or pool: `STATUS_FLOOR_HIT`, `SOUND_FLOOR_DAMAGE`, wears the boots (`player_update.c:667-750`) | hurt (acid) |
| 0x400 | not a solid floor: its kinds count, it is never stood on (`collision.c:257-260`) | a surface: its kind goes to the floors under it |
| 0x800 | safe patch: clears fire, poison and acid (`collision.c:225-229`) | plain floor |

- **Floor kinds switched off by the story.** `vis_lists.floor_kinds_off` switches kinds off as the story goes on:
  - area 21's acid once the bridge is up (`src/maps/212_sunken_river_area/map.c:45-62`);
  - area 24's fire after its scene (`src/maps/242_molten_cavern/step_creature.c:96-98`);
  - area 27's poison (`src/maps/272_poisonous_cavern/map.c:78-81`).

  The map shows the faces' kinds. Following `floor_kinds_off` is left for later.
- **Death by falling.** It depends on the fall alone, not on a floor kind: `vertical_speed >= 1152` and
  `floor_dist >= 1600` (`player_status.c:41-46`). No layer is a death floor.

### The player and the axes

- **Fields.** In `Viewer viewer` (`include/game/core/data.h`):
  - `position` (+0x248) is the eye, 1600 above the floor (measured: the floor under the player is 1600 below
    `position.vy` in areas 1, 3, 12, 18, 23 and 41);
  - `view_rot.vy` (+0x278) is the heading, 4096 a turn;
  - `block` (+0x178) is the block he stands in (-1 for a moment after a warp).
- **Forward** is (x, z) = (-sin h, cos h).
  - Measured: at heading 3072, walking forward raises x.
  - Turning right lowers the heading (the mouse's right turn, docs/CONTROLS.md).
- **The map's axes.** On the map, screen right is +x and screen up is +z (seen from above: y grows down, away from
  the eye). This is not mirrored: a right turn turns the arrow clockwise.

### Doors, overlays and what the game keeps per area

- **Doors change the geometry.**
  - Door kinds 0 and 1 swap `vis_records[block_a + n].part` with `vis_records[block_b + n].part` (`SWAP_RECORDS`,
    `src/game/object/objects_update.c:43-50`). This happens when they start to open and when they finish
    closing.
  - On the disc the records hold every door open: `objects_load` swaps every door's runs as the area is loaded,
    which shuts it, and `area_restore_snapshot` swaps them back for the doors left open (finished) when an area is
    entered (`src/game/save/save.c:214-265`). (Area 6's cell door, object 11: record 33 holds part 15 on the disc,
    the cell open, and part 44 once loaded, shut.)
  - The live plan is rebuilt when the layout hash of the live records (the parts and turns) changes. It is built
    with the doors the player knows open ("Doors keep the map's shape" below), so a door's swap changes what is
    lit, not the shape.
- **Overlays.**
  - No overlay installs `load_object`.
  - `update_object` is installed only by 272, for a scene, not geometry.
  - Every door, gate, warp and lift is resident code.
- **Overlays that move geometry by script:**
  - 272 swaps the parts of blocks 38 and 330 on story flag 29 (`src/maps/272_poisonous_cavern/map.c:126-131`);
  - 282 opens doors 1-3 in scenes (`src/maps/282_stone_cavern/doors.c:214-270`).
- **What the game keeps per area.**
  - `game_progress.objects_removed`, `objects_unlocked` and `objects_finished` (`[48][8]` bits each) are written
    only by `area_save_snapshot` (`save.c:171-190`), from table B.
  - A browsed area off the disc (M5) applies the finished doors' swaps from them ("Browsing other areas").
- **The kill table.** The Triangle page's per-area kill % divides by a hard-coded
  `u8 total[48]` (`src/game/menu/menu_draw.c:290-338`).
  - Its value is 255 for every area without a total: 0, 30, 40, 41, 44-46, and the unused ids 7, 16, 19, 22, 29,
    31, 34-36 and 39.
  - Area 47 has 0.
  - The others:

  | Area | 1 | 2 | 3 | 4 | 5 | 6 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 17 | 18 | 20 | 21 | 23 | 24 | 25 | 26 | 27 | 28 | 32 | 33 | 37 | 38 |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | Total | 18 | 25 | 21 | 20 | 19 | 20 | 25 | 27 | 29 | 32 | 28 | 24 | 26 | 23 | 19 | 25 | 27 | 13 | 22 | 24 | 23 | 22 | 32 | 24 | 32 | 12 | 11 | 4 |

### Names

The area, world, creature and item names are glyph indices into each STAT.T member's own font, not text. They are
decoded by the names decoder (`port/include/port/names.h`, [NAMES.md](NAMES.md)). The map takes the area's title
through one function, `automap_area_name`: `st_names_area`, or "Area N" when it has no name.

## The plan

The plan builder is `port/automap/automap_plan.c`. It is pure code: it takes the area's records and its collision
file as bytes, from the game's memory or from the disc.

- **The grid.** It covers the area in cells of 256 units, so a block is 16 × 16 cells.
  - The automap plan's 128 would make up to 1400 × 1100 cells in area 23, with ten times the memory and drawing.
  - At 256 a corridor (1536) is 6 cells and a doorway 3 or 4.
- **Floors.** Each floor face is rastered at the cells whose centre it covers. A face too small to cover one gets
  the cell of its centroid.
  - Each cell keeps its floor's height and kind.
  - A cell keeps up to 4 floors one above the other, from the highest: the levels of a multi-level area, a
    ramp over a passage.
  - Floors within 96 of each other are one.
- **Walls.** Wall faces leave wall spans (top and bottom y) in the cells their edges and their area cross. A wall on
  a cell border goes in both cells.
  - A floor is flagged as wall (`PORT_AUTOMAP_WALL`) when a span rises at least 600 above it and starts less
    than 1200 over it.
  - A stair's riser (256) is not a wall.
- **Surfaces.** A surface (0x400) gives its kind to the floors at most 6000 under it.
- **Bridges over hazards** (`amap_cover_hazards`). A hazard floor (lava, water, poison, acid, a deadly floor) whose
  next floor up in its cell is a plain floor at most 2400 over it (`AMAP_COVER_GAP`, the views' level band) is flagged
  `PORT_AUTOMAP_COVERED`: a bridge, a walkway or a platform lies over it. A floor with a wall flag covers too (a
  railing), a hazard over a hazard does not. The layers and their order stay as they were (the fog keeps a bit per
  layer).
  - **The bug it fixes** (owner, 12-06, area 3 PHOENIX CAVE): the wooden bridge over the lava river was not drawn,
    so the river looked uncrossable. The collision has the lava as a fire floor at the banks' own height (262144)
    and the bridge's deck 352 to 565 over it (an arch). The view shows, of the floors of the player's level in a
    cell, the one nearest his height: from a bank that is the lava, never the bridge. The fog's rays also stop on the
    layer nearest their height, the lava.
  - **The view** (`uncovered`, `port/ui/automap_view.cpp`) shows a covered hazard's floor in its place, on the
    minimap and the full map: its colour, its walls and its walked mark. A cell's hazard seen is its bridge seen
    (what is there to see from above; the bridge is within the level band). Where the hazard is exposed it is drawn
    as before.
  - **What it keeps.** The map follows the game's collision as it is: the bridges behind area 3's locked doors are
    in the door's swap parts, so they show once the door is opened, not before (as the doors' own gaps). A walkway
    further over the hazard than 2400 is another level (area 27's walkway 4096 over the poison, area 21's floors
    4096 over the acid): it shows as its own level, as before. The fog's reach, the secret doors and lids and the
    stairs are not changed.
  - **Where they are.** On the retail disc only areas 3, 24 and 27 have covered cells: area 3's five bridges over
    its lava river (two arched ones always there, three flat ones behind locked doors) and the banks' lips along it;
    area 24's stepping stones, the item's pillar and the island's pier in the lava hall; area 27's thresholds at the
    poison's edge. No bridge crosses water.
- **The layout hash.** It is FNV over every record's part and turn, plus the area. A door's swap changes it, and
  the plan is rebuilt.
- **Cost.** Building a plan takes a few milliseconds. With a door shut that the player knows, `area_plan` builds up
  to four (below): 6 ms in area 6, 13 ms in area 23, the biggest, on a door's swap or an area's entry only.
- **Memory.** A plan's memory is 65 bytes a cell: 24 MB for area 23, the biggest, about 1 MB for a typical
  corridor area, 1.7-1.8 MB for each of the stairwell's sections (M7).
- **The 4 floors a cell keeps (M7 check).** The dump logs, per area, the floors a cell had no room for
  (`PortAutomapPlan.dropped`) and the plan's memory. On the retail disc only three areas drop any: area 0 16, area 41
  40 (the stairwell, tall: its spiral stair passes over its lower landings) and area 27 12, the lowest floors of a few
  cells each, out of thousands. The cap stays 4 (a fifth would cost every area a fifth more memory).

### Doors keep the map's shape

**The bug** (owner, 12-08, area 6 FORGOTTEN REGION, no cheats): when a cell's door shut, the room behind it went
dark, its walls took another shape, and part of it looked unexplored. A door's swap does not only fill its doorway:
it changes its room's collision. Area 6's cell doors (objects 8, 9, 11, 21, 22, 23) swap their room's own block
(object 11: record 33 at cell 65, 61) with a block parked out of the way (record 119 at 65, 59). Open, record 33
holds part 15: the doorway, a passage 4 cells deep, and the cell reaching into the next block south. Shut, it holds
part 44: no doorway, walls across the cell's top, the cell smaller. So the plan, built from the live records, had
another room each time. The floors part 15 reaches into the next block (record 34) were kept under record 33 open and
under record 34 shut, and the fog keeps a bit per block (below): what was seen with the door open was not seen with it
shut. And with no floor in the doorway the lit level stopped there, so the room was drawn greyed.

**Now** (`area_plan`, `port/automap/automap.c`):
- **The plan is built with the doors the player knows open**, whichever way they stand
  (`st_automap_door_records`, `game/st_automap.c`: a door's runs as on the disc). A room keeps its shape.
  - A door he knows: one open now, or whose doorway he has seen open (the fog has a floor of its open part that is
    not there now). A door he does not know is built as it stands, as before: a secret door not found shows its wall,
    and a door never opened its gap.
- **A shut door's doorway is marked** (`amap_plan_doors`, `PortAutomapPlan.shut`: a bit per layer the live records
  have no floor at, within 96). There:
  - the fog's rays stop (`amap_fog_reveal`), so nothing behind a shut door is seen;
  - the lit level stops (`slice_grow`, `port/ui/automap_view.cpp`): the room behind a shut door is drawn as another
    level's, greyed, with its own walls (the owner's call: greyed when shut, lit when open, the same shape);
  - a door's span sees no floor (`amap_door_span`), so a shut door's marker is as before.
- **The fog keeps what was seen.** The fog saved with the doors shut has some floors under other blocks (or another
  bit) than the plan built open. `amap_plan_doors` lists them (`PortAutomapPlan.alt`, from a plan of the records with
  every door shut) and `amap_fog_apply` takes either bit. Why a list and not another rule for a merged floor's block:
  the plan built open keeps every floor's block as the live plan had it with the door open (and every floor of an
  area with no door as before), so the fog saved that way keeps all of it, and the list (262 floors in area 6) covers
  the fog saved with the doors shut. A rule such as "the block whose own 16 x 16 holds the cell" would have moved the
  floors of every overlap in every area and lost what was seen there.
- **Where it shows.** The live plan and browsed areas (`disc_plan`: the doors as the player left them). The dump
  (`--automap-dump`) builds each area off the disc as before: its records hold every door open.
- **Logged** with each plan: `doors: N shut, K of them known (drawn open), D doorway floors shut, A floors under
  other blocks shut; shape H` (H: the plan's floors, kinds, walls and wall spans; the same whichever way a known door
  stands). Area 6 from the owner's save: 10 shut, 10 known, 929 doorway floors shut, 262 under other blocks; 829 once
  object 11 is open; the same shape. A new game there: 10 shut, none known, the plan as before.

### When the map may read the game

The poll runs on the host's stack at the end of each vblank (`port/platform/savestate.c` `host_vblank`). The game is
then parked in `port_vblank`.

It reads only when all of these hold (`game/st_automap.c`):
- ST.EXE runs;
- the area's frame hook ran in the last 6 vblanks (it never runs while an area loads, `game/st_overlay.c`);
- `area_state.loading` is 0;
- `request_area` is unset (0xff) or the area itself.

While a scene or a menu holds the main loop, or the death screen is up, the hook does not run, and the map keeps
what it had.

**Area 4 (SOLITARY REGION) never mapped in headless runs** (M2). The gate was not the cause. No warp leads to area 4,
so `--teleport 4` used the teleport's fallback points: the positions of area 4's own doors. A door stands on its
block's edge with an offset of 2560, past the block, over a cell with no map block. A new character teleported
there fell about 14,000 units, died after 54 main-loop frames and sat in the game's NEW GAME / LOAD GAME screen,
where the frame hook never runs. So the map was never ready. The owner's own quick save in area 4 mapped all along.
The teleport now puts a fallback point 768 units in front of its object, facing it, and back inside the object's
own block when its cell has none (`game/st_teleport.c`, docs/SAVE_STATES.md "The teleport"). Points 1, 2 and 4-6 of
area 4 now land on a floor and map. At point 3 a creature kills a new character within seconds (the game, not the
map). Test: `automap_area4`.

## The view

The view is `port/ui/automap_view.cpp`, ported from holyland's `port/overlay/automap_view.cpp` (credited in its
header). It draws with Dear ImGui inside the F1 menu's frame (`port/ui/menu.cpp`), under the menu's windows, over
either renderer and at the window's resolution.

- **Off by default.** With `automap = 0` nothing is read, built or drawn, and the map key does nothing.
- **The minimap** shows the map around the player in a corner of the window, in play only: not in menus, scenes,
  shops or the front end (`port_automap_player`, `in_play`). The top corners sit under the game's HP and MP gauges,
  and it moves aside for the game's status icons ("The minimap and the status icons" below). The area's name is
  drawn over it with its world's ("The area's name over the minimap"). Its range is in the
  game's blocks (4096 units, 16 m) from its centre to its edge.
- **The full map** opens on the map action (M by default, rebindable in Key Bindings, a controller button too).
  It opens only in play. While it is open:
  - it holds the input, as the F1 menu does: the game sees no keys, buttons or mouse;
  - with `automap_pause` (default on) the game holds still. Headless runs and runs taking pictures never pause;
  - Back closes it: the map key, Escape, Backspace on the player's own area, the controller's B, or what Back is bound to;
  - the quick save, quick load and teleport keys (F2, F4, F9, F10, as bound) close it, then do what they do;
  - F1 closes it and opens the menu.
- **Its controls.** The wheel zooms at the cursor and a drag moves the map; a right click fits the area again.
  PgUp and PgDn (or Shift+wheel, or the controller's LB and RB) show the level above or below, and Home goes back
  to the player's own area at his level. A click on a way out shows the area it leads to and Backspace goes back
  ("Browsing other areas"); Tab (not Back here) shows the Tower view ("The Tower view").
- **Levels.** A level is the floor the player can walk to from where he stands without climbing more than 400 units
  per cell. It is found by filling outwards from the player's cell (`slice_of`). Floors of other levels are drawn
  dimmed underneath, lower ones darker. Floors more than 1800 over the player count as above his head.
  - Stepping stops at the last level that way: PgUp past the top shows the top, and the subtitle says "the top"
    ("the bottom"), or "yours is the top level" when the player stands on it (M7; before, it showed the same scrap
    again and again).
  - In the stairwell (areas 0, 40 and 41) the levels are its landings (below).
- **The level shown on stairs.** The player's own level is drawn lit, the rest dimmed. It is the fill above, and
  it may go no further than 2400 over or under his height (`SLICE_BAND`). A stair's steps are 512 high (three
  cells deep), more than the fill's 400. So on a stair, the fill stopped at the tread under his feet and only that
  was lit (the owner's picture: the area 0 start, mid-stair). Now, on a stair or a ramp, the lit level is the whole
  stair plus the floors at its top and bottom:
  - `amap_stair_span` (`port/automap/automap_plan.c`) finds the stair. It takes the floors connected to his that
    slope: each has a floor 2 cells or nearer that differs from it by more than 64 and at most 640 (a step). They
    are followed while each is within 640 of the one before, and at most 4096 over or under him (the stairwell's
    stair winds on through every height). Only seen floors count, unless the reveal cheat is on. A slope that rises
    less than 1024 is no stair (a lone step in a floor).
  - Down a step his height lags behind the floor, so his own floor is the one within a step of his height.
  - `lit_of` (`port/ui/automap_view.cpp`) then grows the lit level from all of the stair, by the same fill, within
    2400 of the stair's top and bottom. That lights the floors at either end as they show lit while standing there.
  - On a flat floor (no slope within 2 cells) the lit level is the same as before. So is a ramp the fill already
    climbed (it rises less than 400 a cell): area 18's long ramp shows the same before and after.
  - It applies to the minimap and to the full map at the player's own level. PgUp and PgDn levels are found as
    before.
- **The title** is the area's own name, from the game's text (`st_names_area`, [NAMES.md](NAMES.md)), on a line under
  its world's as the Tower view groups it (`automap_area_world`: "FIRE WORLD" / "BURNING CAVERN"; the stairwell, VOID
  and the shops have none, so their name alone; with two lines the map's area starts a line lower), or "Area N" when
  it has none. The shops (44 to 47) show the title only: "No map in shops". The stairwell (areas 0, 40 and 41) has a
  map since M7 (below).
- **Cheats** (M6): six settings, all off by default, in place of an online guide: see "The cheats" below.
- **Markers and hover labels** (M4): see "Markers" below.
- **The ways' names** on the full map are kept clear of each other, of the other markers' icons and of the player's
  arrow: each is tried beside its way on the right, the left, above and below, then a line lower or higher, and
  takes the first place that is clear (else, as in M4, the first that clears the other names).
- **Walked floor** is drawn in a brown-orange, warm against the slate floor around it: the way the player came ("The
  trail": all of it, only the last steps, or none).

### The look

The map is drawn as a part of the game (the owner's call: it "doesn't look anything like in-game styling"). The kit is
`port/ui/map_style.cpp`: the game's window, font and lenses, the F1 menu's key pictures, and the markers' icons. Nothing
off the disc is kept in the repository: the window and the font are read from the player's disc at run time
(`game_art.h`, `st_names_font_glyph`), and the rest is drawn in code.

- **The window.** The full map and the Tower view sit in the game's own window over the whole picture. Behind it and in
  it the picture is darkened, so the game's gauges do not show through the text (`automap_full_opacity` sets how much).
- **The text** is the game's font: the world an orange heading over a thin rule, the area pale under it, DEPTH quieter.
  The font has capitals only. Whole sentences (the hover label's lines, the legend's note, the Tower view's line) are in
  Cabin, as the F1 menu's are.
- **Sizes** (`sizes_for`): a pixel of the text is a whole number of the screen's pixels, or a half between two (1 at 600
  lines, 1.5 at 720, 2 at 1080, 4 at 2160). The titles and the window's border are whole.
- **The keys** are a bar along the bottom: key caps with the keys as bound now, or the controller's buttons in the F1
  menu's button look once a controller was used last.
- **Floors** are slate, a step darker the lower they are, with faint joints every 8 cells. **Walls** are the window
  border's steel, lit on the top and left and dark on the bottom and right. **Another level** is greyed and darkened, but
  never as dark as the window behind it.
- **Water, fire, poison and acid** have their own colours and their own flecks (waves, sparks, bubbles, streaks), so none
  is told by its colour alone. The flecks and joints show once a cell is large enough on the screen.
- **The markers** are pixel drawings with a dark outline, each kind with its own shape, in two sizes (the small one is
  the minimap's). A faint one (may appear, hidden) or a used one is the outline of the same drawing; one on another
  level is darker. In a picture over 1080 lines they grow with it; how near the mouse must be is unchanged.
- **The player** is the creature book's orange-gold arrow, one side lit and one in shade, drawn last.
- **The minimap** uses the same colours and the small icons.
- **Cost.** The bevels, edges, joints and flecks are worked out once, when the plan's cache is rebuilt
  (`build_strips`: one pass over what is drawn, about 3 ms in the largest area with all of it revealed), and only placed
  each frame. The icons and the font are one texture.

### The minimap and the status icons

Retail draws its status icons from fixed records of `hud_sprites` (decomp `src/game/core/main.c`), turned on by
`hud_update` (`src/game/ui/hud.c`) and drawn by `world_render_frame` (`src/game/world/world_frame.c`) while
`game_settings.show_status` is set and the area is not a shop (`area < AREA_SHOP_BUY`). On the 320 x 240 screen:

| What | Records | Where (x, y), size | Timer (`viewer.timers`) |
| --- | --- | --- | --- |
| HP, MP: labels, digits, gauges and their frames | 0-3, 13-24 | y 16 .. 42 across the top (x 13 .. 125, 195 .. 307) | |
| Poison (yellow at level 2, red at 3), paralysis, darkness (red at level 2), slow, curse | 4, 7, 9, 11, 12 | x 291, y 144, 160, 176, 192, 208; 16 x 16 | 0, 1, 2, 3, 4 |
| Timed item effects, left column | 37-40 | x 13, y 40, 64, 88, 112; 24 x 24 | 5, 12, 7, 8 |
| Timed item effects, right column; the durability warning under them | 41-43; 44 | x 283, y 40, 64, 88; 112; 24 x 24 | 9, 10, 11; none |
| Damage numbers | 32-35 | x 10 .. 42, y 144 + 16 * slot (5 slots), 8 x 16 digits | 60 frames |
| Quick item row (choosing a quick item only) | 26-30 | x 27 .. 283, y 192; 24 x 24 | |

Every icon has its own place: none moves up when another is off, and they never stack. Records 5, 6, 8 and 10 (more
poison, paralysis and darkness icons to the left) are never turned on. A timer counts in game ticks:
`player_step_status_timer` (`src/game/player/player_status.c`) climbs the level to the peak a tick at a time, clears
the peak and falls back to 0, so a timer lasts `2 * peak - level` more ticks while the peak is set, then `level`.
The port's widescreen keeps each record at its distance from its edge (`port/render/render_2d.c` `hud_anchor`: the
gauges, the ailments and both timer columns at the picture's left or right edge, the quick item row centred), so
measured inward from an edge the HUD is the same at every aspect ratio.

**The layout** (`port/automap/status_hud.c`): the minimap sits in its corner, with the area's name and its world's
drawn over it (below). The top corners start under the gauges' frames (y 42 + 4), the top left one under the status
row too (below) while it shows. The minimap moves inward along its edge just far enough to clear every icon the game
draws on its side at its height, with 4 logical pixels between: the ailments and timed effects at the screen's edges
(the switch off, the PS1 look, the oracle) and the damage numbers. Both moves take about a sixth of a second and are
undone only after 4 seconds with nothing needing them, so damage numbers in a fight or an effect ending and starting
again do not make it bounce. It is never moved for icons that are off. While the quick item row would be under it, it
fades out; it also fades with the HUD (`hud_fade`, [ON_SCREEN.md](ON_SCREEN.md)). Everything is stepped once a vblank
from the game's state, so headless pictures are the same every run.

**The status row** (`status_display`, default on; `port/render/render_status_row.c`): with the native renderer in its
modern look, the game's status icons stand side by side close under the HP gauge, from its left end (x 13, y 38) to the
right, in their records' order (the ailments, then the timed effects, the durability warning last), closing up when one
ends. Every icon has a cell of the same size, 16 with 2 between; the seventh starts a second line, as six are the
gauge's length.

- **The game's own HUD, moved.** The icons are the primitives the game drew this tick, matched to their records in the
  2D walk (`render_2d.c` `status_icon`), with their texture and tint. So they fade with the HUD, go with
  it when it is hidden, and pass through the CRT filter; no overlay draws them. The game draws them as ever.
- **No background.** The timed effects' pictures are painted on a dark square of one colour. The row finds the colour
  most of a picture's edge has and leaves out its texels (a step of 31 a channel either way) from the edge inward, and
  lone specks among them; the same colour inside the figure stays. All the icons are drawn opaque (the
  game blends them), so that a dark part is dark in a bright place too. A mod's picture in the
  added textures' memory is drawn whole.
- **Pixel perfect, and all of a size** (`row_grid`). The ailments' pictures are 16 x 16 texels, the timed effects' 24 x 24,
  so in cells of one size a texel of the second is two thirds of one of the first. Each is a whole number of the screen's
  pixels, the nearest to that, so no texel is wider than its neighbour:

  | Lines | HUD pixel | Ailment texel, picture | Timed effect texel, picture |
  | --- | --- | --- | --- |
  | 720 | 3 | 3, 48 | 2, 48 |
  | 1080 | 4.5 | 4, 64 | 3, 72 |
  | 1440 | 6 | 6, 96 | 4, 96 |
  | 2160 | 9 | 9, 144 | 6, 144 |

  Each figure (what the picture shows without its background) is in the middle of its cell. With `supersample` it is the
  finished picture's pixels that count. Under 480 lines a timed effect's texels cannot be whole.
- **The clock.** The part of an effect's time that has passed is dark on the icon itself, clockwise from the top, as a
  clock's hand would go round. The icon is cut along the hand, not at its texels, so the edge is a straight line at any
  resolution. An effect with no timer (the durability warning) stays bright.
- **How much is left** is the share of the whole time the timer lasts (`port_status_left`), read from game memory alone,
  so a state load, a quick load or an area change keeps it: every timer starts with the level 0 and a peak
  (`item_use.c`, `player_damage.c`; a hit again or a refresh sets the level 20 and the same peak) and lasts `2 * peak`
  ticks. While the peak is set it is the peak itself; once it clears (the second half) it is the peak the timer starts
  with (`game/st_status_hud.c` `timer_start_peak`): the item's constant (the torch: 3000 or 18000 by its flag), or for
  poison, paralysis, darkness and slow the game's own clamp by the status recovery and the status time scale
  (`player_damage.c` `limits:`), as the player's stats are now.

Off, the PS1 look or the oracle: the game's icons in the game's places, all bright.

The minimap's border is a game window's frame lines, out of VRAM (`port/ui/stats_view.cpp` `stats_look_border`: of the
outer tiles only their outer quarter, as every texel of the tiles is the window's half-transparent body, which would
wash the map over). It is drawn over the map on an opaque backing, and the map is clipped to its inner edge, so nothing
of the map shows under it; the minimap's opacity fades both together; the full map has the game's window ("The look").

`--status-test [VBLANK:]NAME[,...]` puts statuses on once in play, as the game's own code does (tests and pictures
only): `poison`, `poison2`, `poison3`, `paralysis`, `paralysis2`, `dark`, `dark2`, `slow`, `curse`, `t5`, `t5long`
(the long torch), `t7` .. `t12`, `durability`, or the groups `ailments`, `timed`, `all`; each timer at the peak the
game starts it with (`timer_start_peak`). `--status-log N` prints the timers every N vblanks: ticks left, of how many,
the share and the seconds.

### The area's name over the minimap

The owner's request (12-07): the area's name above the minimap, in the game's own font, not too large but readable.

- **What and where.** The player's area's title as the map has it (`PortAutomapPlayer.title`: `automap_area_name`,
  so `st_names_area` off the disc, [NAMES.md](NAMES.md); nothing hand-written), drawn over the minimap, inside its frame
  (the owner's call, 12-08): its world's (`PortAutomapPlayer.world`, `automap_area_world`) in the top left corner
  and the area's in the bottom right one ("FIRE WORLD" / the map / "BURNING CAVERN"), each line's ink `AMAP_LABEL_GAP` (1.5
  logical pixels, rounded to whole screen pixels) in from the frame's inside on both its sides, so the four margins
  are even (the font's capitals' ink lies from texel row 3 to 11 of their 12-texel cells and each letter's advance
  ends in a texel of air: `AMAP_LABEL_INK_TOP`, `_BOTTOM`, `_RIGHT`, measured off the disc's font; the lines are
  placed by the ink, not the cells). Measured: 6 pixels each side at 720 lines, 10 at 1440, 14-15 at 2160 (where the
  frame's lines end mid-pixel), both at one size (the smaller of the two fits) within the frame's inside
  width less that gap each side. The stairwell, VOID and the shops are in no world: their name in the top left corner,
  nothing at the bottom. The name
  takes no room of its own: the minimap's place (`status_hud.c`) is the same with it on or off, and it moves and fades
  with the minimap.
- **The font.** The game's menu font (STAT.T member 0, the glyphs its pages draw the area names with: the Triangle page,
  the card screen), read out of the disc at run time, as the extended stats draw it (`stats_look_font`,
  `port/ui/stats_view.cpp`), in the font's own colour, with a black outline of the same glyphs (the 8 neighbours at
  half a texel, at 60 %, and a drop shadow) so it reads over any background. The area's title card is a picture
  (`area_draw_entry_fade`, VRAM 960,256), not glyphs, so it is not reused.
- **Its size** (`port/automap/automap_label.c`, pure code): at most 0.3 of the game's own text size (3.6 logical
  pixels high: 11 pixels at 720 lines, 32 at 2160; 0.6, then 0.48, then 0.24, until the owner's calls of 12-08) and as large as
  fits the inside of the minimap's frame less the gap each side. Under 1 screen pixel a texel (0.9 at 720 lines) the
  glyphs are drawn smaller than the font's own pixels, with the linear filter.
  Sizes are made whole screen pixels a texel where that is within a fifth (drawn with nearest sampling, crisp as the
  game's text); others are drawn with the linear filter.
- **Long names.** The whole name while it fits at 0.25 of the game's size or more (at the default size every name on
  the disc does: WATERY LABYRINTH AREA, the longest, fits at 0.42); else the name without its last word when that only says
  what kind of place it is (AREA, REGION, CAVERN, CAVE, DOMAIN, LAYER); else the longer of the two that fits at 0.2
  (2.4 logical pixels); else the short form cut a letter at a time and ended with a `.` (the smallest minimap, 10 %).
  The unit test exercises these rules at fixed limits (0.6, 0.5, 0.4) and checks the view's own separately.
- **When.** Only while the minimap shows (in play, the automap and the minimap on, an area with a map; not in menus,
  scenes, shops or the full map). Hidden while the area's entry runs (`PortAutomapPlayer.entering`:
  `area_state.loading` or `area_state.entry_fade_start` set, from the load through the blackout and the game's own
  title card, `src/game/gfx/fade.c`), then faded in over a fifth of a second. It follows the minimap in the PS1 look
  and the oracle too. Display only: it reads the game's memory and writes nothing.
- **The switch:** `automap_minimap_area_name` (default 1), the Area Name row (F1 > Interface > Minimap), `--automap-area-name 0|1`.
- **The log:** `[automap] minimap name: "SHOWN" for "TITLE" (whole|short|cut), T px a texel, W of B px wide (B: the
  frame's inside), at X,Y in WxH; world "WORLD" at X,Y` (the world's line, "" none) whenever any of it changes (the tests read it).

### The stairwell (M7)

The owner's call in M7: the stairwell gets a full map like any area (plan, fog, markers, ways out), where M3 to M6
showed its title only. `area_has_map` (`port/automap/automap.c`) now leaves out only the shops.

- **Three sections, one overlay.** Areas 0, 40 and 41 all run area 0's overlay; the map reads `area_state.area`, so
  each gets its own plan, fog and markers. Each has 6 or 7 doors of table A into world areas (and passages within its
  area, the secrets cheat only); no way joins the three to each other (`decomp/src/maps/README.md`).
- **Its tabs.** So a section's full map shows a tab per section, the pause menu's lens (orange for the one shown), under the title ("Stairwell: Top, Middle, Bottom": areas
  0, 40 and 41, the shaft's sections from the top, as their doors' heights stack them); a click shows that section's
  map as a browsed area (`open_section`; the player's own: home). Its ways out are clickable as any area's, and the
  Tower view opens each section. `--automap-browse` uses a tab for a step naming another section when the map shown
  has no way into it ("area N by the stairwell's tab").
- **Its levels are its landings.** The stairwell is one tall shaft (floors from y 258048 to 302080): a spiral stair up its
  wall passes landings and bridges at the heights of its doors. A slice grown along the stair runs through every
  height, so `slice_of` alone made scraps (a few cells of stair) of most levels. In the stairwell, PgUp and PgDn step
  through its landings instead (`landings`): the heights where 48 or more seen floor cells lie flat (their four
  neighbours within 64), the stair's own steps (a few cells each) left out. Area 0 has 7, 4096 apart; each shows its
  landing lit and the rest dimmed.
- **Memory**: 1.7-1.8 MB a section; the 4-floor cap drops 16 floors in area 0 and 40 in area 41 (above).

### Depth (EXPERIMENTAL)

**Experimental:** the numbers are an inference from the stairwell's geometry and the doors its sections share, not
anything the game says; the stacking of the three sections is the uncertain part (see below).

The owner's request (12-08): under the full map's title, how deep the area lies in the tower, `DEPTH N` counted in
the stairwell's landings from its top one (DEPTH 0, where a new game starts). Nothing in the game numbers them; it is
inferred from the disc (`automap_area_depth`, `port/automap/automap.c`):

- **Landings.** Each stairwell section's big flat floors lie from y 265216 down in steps of exactly 4096 (a block),
  and its doors to the worlds stand on them.
- **Stacking the sections.** Areas 40 and 41 both have a door to 10 IMPURE POOL AREA, at 40's landing 4 and 41's
  landing 0: one landing, so 41 starts at 40's 4. The Earth World's doors stand at 0's landing 8 (11, 27) and 40's
  landing 0 (15): 40 starts at 0's 8. So the shaft runs DEPTH 0 to 17: area 0 holds 0-8, 40 holds 8-12, 41 holds 12-17,
  meeting at the landings they share. Each section ends at its last door to a world: 40's lowest landing (its landing
  9, y 302080, with the door to area 39, which has no data on the disc) would stack at 17 beside 41's lowest, but it
  is left out (standing there shows 12, 40's last).
- **An area's depth** is its stairwell door's: Human World 2-6 (4 and 5 at 2, 1 at 5, 6 at 5-6: two doors), Earth 8,
  Fire 10, Water 12, Illusion 13, Monster 14, Death 16-17 (25, 26, 23 at 16; 14 at 17), VOID 17. An area with no door
  of its own takes the one it is entered by (5 by 4, 12 by 27, 26 and 23 by 25, ...), or its world's (8, 13, 18, 24,
  28, 32, 37, 38: reached by lifts and passages, each in a world of one depth).
- **The stairwell** shows the player's own landing (the nearest to the floor under him, within his section's range);
  a browsed section its range (Top "DEPTH 0-8", Middle "DEPTH 8-12", Bottom "DEPTH 12-17"). The shops have none.
- **A range's end** shows `?` until its last floor has been discovered, by what the map has seen (its fog; all with
  the reveal cheat): a stairwell section's last landing among its seen landings ("DEPTH 8-?" until Middle's landing
  12 is seen), area 6's anything of it seen (as "Not explored yet" says) (`depth_end_seen`,
  `port/ui/automap_view.cpp`).
- What sits under the title (the stairwell's tabs, the map) moves down by the line.

### Settings

The keys follow the renderer's pattern: `port_automap_set_option` and `port_automap_get_option` behind `set_option`
and `render_get_option` (`port/render/render.c`). They are in `settings.ini` and F1 > Interface (Map and Minimap), and the
command line wins over the file.

| Key | Values | Default | Meaning |
| --- | --- | --- | --- |
| `automap` | 0, 1 | 0 | the automap at all (`--automap` sets it to 1) |
| `automap_pause` | 0, 1 | 1 | the game holds still while the full map is open |
| `automap_full_opacity` | 40..100 | 92 | the full map's background |
| `automap_minimap` | 0, 1 | 1 | the corner minimap in play |
| `automap_minimap_corner` | 0..3 | 1 | 0 top right, 1 bottom right (nothing of the HUD there, so it sits right in the corner), 2 top left, 3 bottom left |
| `automap_minimap_size` | 10..45 | 24 | its side, in percent of the picture's height |
| `automap_minimap_zoom` | 1..8 | 3 | blocks from its centre to its edge |
| `automap_minimap_opacity` | 20..100 | 85 | the minimap's opacity |
| `automap_minimap_area_name` | 0, 1 | 1 | the area's name and its world's over the minimap, in the game's font ("The area's name over the minimap"); `--automap-area-name 0\|1` |
| `status_display` | 0, 1 | 1 | the status icons in a row under the HP gauge darkening clockwise as the time passes, in place of the game's places (native, modern; display only; `--status-display 0\|1`) |
| `automap_fog_reach` | 1..6 | 3 | how far around the player the fog clears, in blocks (4096 units, 16 m), across and as far up or down ("The fog of war"); `--automap-fog-reach N` |
| `automap_trail` | `off`, `recent`, `full` (or 0, 1, 2) | `full` | the trail the player's walking leaves ("The trail"); `--automap-trail MODE` |
| `automap_trail_steps` | 10..400 | 60 | the Recent trail's length in steps of 2048 units (about 2 a second of walking); `--automap-trail-steps N` |
| `automap_cheat_reveal` | 0, 1 | 0 | the cheats ("The cheats"): the whole map |
| `automap_cheat_items` | 0, 1 | 0 | items on the ground, hidden items, what an item gate hides, what creatures may drop |
| `automap_cheat_mechanisms` | 0, 1 | 0 | mechanisms, switches and key slots |
| `automap_cheat_creatures` | 0, 1 | 0 | the creatures, waiting ones too, named |
| `automap_cheat_secrets` | 0, 1 | 0 | what the areas' scripts change, lock groups |
| `automap_cheat_hints` | 0, 1 | 0 | the guide's hand-written hints |
| `automap_cheat_ids` | 0, 1 | 0 | each marker's table entry on hover |

The map action is `map` in `[controls]` ([CONTROLS.md](CONTROLS.md)). A controller button bound to any action there
(`map = M, Pad y`) opens it too.

## Markers

Icons on the full map and the minimap for what is in the area now, as the game holds it, with a label for the marker
under the mouse on the full map (holyland's `draw_icon`, `draw_markers`, `pick_marker` and `draw_hover`, ported in
`port/ui/automap_view.cpp`). A legend lists the kinds the area has, in a column on the right
(0.30 of the window's height wide; a longer line wraps within it, so none runs off the window).

**Which marker the mouse picks** (hover and click, `amap_markers_pick`): of the markers within reach of the mouse (a
door anywhere along its line), a way out first, then in reverse draw order (people, creatures and hazards, then the
other point markers, doors last), the nearest of a rank. A way out often stands on its door (the stairwell's ways, a
passage opened by a door of table A) and is drawn over it: before the owner's report of 12-07 the nearest won, and a
door's line is nearer than the way out's icon anywhere off its middle, so the way out was hard to click.

**What only a cheat shows.** Items, mechanisms, switches and key slots gave away too much (the owner, 12-20), so the map
has them only with the `items` and the `mechanisms` cheat ("The cheats"). `amap_markers_shown` takes them out of the list
`amap_markers_build` makes; the disc's census and audits read the whole list. With the `hints` cheat one that has a hint
shows, and with the `secrets` cheat a switch, key slot or mechanism that it links. Doors, chests, ways out, save and healing
points, message stones, people and deadly drops show as before.

**Where they come from.** At each poll in play the game's side copies the live entries of its three tables
(`st_automap_read_things`, `game/st_automap.c`, read only). `port/automap/automap_markers.c` (pure code) makes the
markers and their labels, then places them on the plan.

| Marker | From | Label |
|---|---|---|
| door (an orange bar across its way; two stubs while it stands open) | table B kinds 0 and 1, `params.door.lock` 255 | "Door", "Open" while it stands open (state 1, 2 or 255) |
| locked door (a red bar with a pale lock plate) | the same, any other lock | "Locked door" and "Key: <item lock + 272>", "Opens from the front / back side only" (251 / 252), "Opened from elsewhere" (the group locks 0xf0-0xf3), "No key opens it" (254) |
| mechanism (a cog, hollow once open) | kind 50, but not the modes that only animate (below) | "Mechanism" (since the gate tally: it was "Gate"), how it is worked: "Examine to open; stays open" (mode 252), "Examine to open; shuts when you leave" (other modes), "Moves when you come near" (249; ", once": 250), "Moved by a scripted event" (0xf8), "Out of reach: worked from elsewhere" (use radius 0); locked: "Locked mechanism", "Needs <item>" or the lock's line as a door's; "Open" while open |
| switch (a chest, hollow once worked; red when locked) | kind 52 (OBJECT_KIND_GROUP_GATE) | "Switch" (it was "Gate"), "Also opens and shuts other doors" when a door or mechanism here has its group as its lock, "On" once worked; locked with a key: "Locked switch", "Key: <item>" (area 21's two: it was "Gate") |
| chest (the switch's icon) | kind 51 (OBJECT_KIND_ITEM_GATE: opening it shows the ground item it hides) | "Chest", "Open", "Empty" once open with its item taken; "Locked chest", "Needs a key" (the key's name only with the `items` or `hints` cheat: what opens a chest tells what is in it); "Contains <item>" with the `items` cheat, or "Empty" for a shut one with nothing in it |
| door of table A (a line) | creature table A's entries 56-63 (below) | "Door", "To <area>", "Examine to open and go through" |
| way out (a white diamond) | warps 237 (the event button) and 239 (walked into): `params.b[0]`; passages 224 (`objects_update`: entering the object's cell loads `params.b[5]`) | "To <the world's name> - <the area's name>" (`st_names_world`, `st_names_area`; the area's alone when it is in no world), how it is used; on the full map the name is written beside it, on two lines ("To FIRE WORLD" / "BURNING CAVERN", the second lined up after the "To "). A passage to its own area: "Passage within this area" |
| save point (a cyan crystal) | kind 14 | "Save point" |
| healing point (a green cross) | kind 226 | "Healing point" |
| message stone (a grey tablet) | kind 225 | "Message stone" |
| item (a gold pouch; only its outline when hidden) | table C, lying plainly on the ground (falling or resting, one the player can pick up: "Hidden items" below) | its name (`st_names_item`); the rest (in a chest, hidden, moved by a script, handed over in a scene) faint, with the `items` cheat only, and why |
| person (a pink bust) | table A, `CREATURE_FLAG_TALKS`, there now (active or dying) | the creature's name (`st_names_creature`), "Someone to talk to" |
| creature (a red horned skull) | table A, there now: with the `creatures` cheat only | its name (since M6 with the cheat even before its kind is in the creature book, `game_progress.creature_kind_bits[0]`: then "Not in your creature book yet"); its HP |
| creature, may appear (the skull's outline) | table A, waiting to spawn (state 0): with the `creatures` cheat only, at its home (`creature_return_home`: its home record's cell and offset) | its name, "Not here now; may appear later" |
| the map changes here (a purple broken wall) | a map block an area's script swaps (area 27's block 38): with the `secrets` cheat only | "The map changes here", "A scripted event swaps this section" |
| deadly drop (a yellow warning triangle) | a block whose floors the plan gives the deadly kind (area 6's block 68, below), once any of them is seen: one marker a block, at its seen deadly cell nearest their middle; on another level dimmed less than other markers | "Deadly drop", "Instant death: spikes below"; the hatched cells themselves label too |
| secret door (a door, faint) | a door in the walls' look (below, "Secret doors") or one the owner's notes name, not found: with the `secrets` cheat only | "Secret door", "Looks like a wall; not found yet"; once found or open, an ordinary door |
| secret lid (a door, faint) | a door that lies flat over something (below, "Secret lids"), shut: with the `secrets` cheat only | "Secret lid", "Covers something; not opened yet"; once open, "Lid / Open" |
| key slot (a red keyhole plate, hollow once used) | a key slot (below): table A or B entries of `amap_key_slots` | "Key slot", "Needs <item>" (the game's item name, as a locked door's key); "<item> placed" once its story flag is set; the `secrets` cheat: what it works, linked to what it opens |
| mechanism, a key slot's | what a key slot opens (area 27's crystal coffin, object 15) | "Mechanism", "Opened by the key slot nearby"; "Open" once the slot has its item (or the game holds it open) |

- **The object's kind** is its type record's (`vis_table_b.types[type].kind`), as `player_examine` reads it.
  `objects_load` leaves the entry's own kind at NONE for the kinds it hands to the area's `load_object` hook, a
  healing point among them.
- **Gates that only animate are scenery (M7).** `objects_load` starts a gate (kinds 50, 51) of `params.door.mode`
  0xfe, 0xfd or 0xfb in a loop of its animation (states 4; 5-6, timed by the world's tint; 9-10, at random) that
  `objects_update` never leaves and `player_examine` / `object_try_key` never open (they open a gate at rest, state 0,
  or waiting, 7). The lamps' flames are such gates (area 1's objects 15-21: type 29, mode 0xfe, each on a pillar,
  type 6, kind NONE), and so are area 4's bodies wrapped like mummies in a row of alcoves, that twitch now and then
  (objects 0-10: type 32, modes 0xfe and 0xfd): no marker (`amap_object_marked`, both the live and the disc readers),
  not even under the secrets cheat, since nothing in the game opens or uses them. 219 objects over 16 areas
  (the census below). Mode 0xf8 (state 11, opened by an area's script: state 12) is a gate.
- **Kind 50 is a mechanism, never a way through (the gate tally).** Every object the player examines to play its
  opening animation is kind 50 (`player_examine`: state 0 to 1, `objects_update` plays it), or it starts by itself
  near the player (modes 249, 250) or by the area's script (0xf8). It never opens a way: `objects_update` swaps map
  blocks for kinds 0 and 1 alone, and the player is held off an object by its type's body radius whatever its state
  (`object_find_in_reach`, `collision_query`), so an open kind 50 lets no one through that a shut one stops (most have
  radius 0 and stop no one). So the map calls every one a "Mechanism" (the wheel icon) and says how it is worked, from
  its mode and use radius; the type numbers (the models) are not named, so nothing more is told by type. The tally of
  every one on the disc, with what each area's script does with it, is the owner's (`GATES.md`, local). Kinds that are
  split: 51 chests, 52 switches (below), the modes that only animate (scenery), the ones of use radius 0 nothing opens
  (props, below).
- **Switches (the gate tally).** A kind 52 (`OBJECT_KIND_GROUP_GATE`) is examined to switch it: shut to open
  (state 0 to 1) and, examined again, back (held open to closing, unless mode 252), and as it opens or shuts it opens or
  shuts every door and kind 50 whose lock is its group (`params.b[3]`, `objects_update`): area 3's four open its doors,
  area 6's #6 its #7, area 21's two its #3 (the area's script then raises the bridge). `object_try_key` takes kind 52
  too: area 21's two are locked with key 276 (the area's `item_used` hook runs its scene), labelled "Locked switch /
  Key: <item>" (they were "Gate" with no lock). Area 20's #33 and area 32's #3 open nothing of a group; area 20's
  script reads #33 (`src/maps/202_burning_cavern/map.c`).
- **Props nothing works (M7).** A door or gate (kinds 0, 1, 50, 51) whose type record's use radius
  (`AreaObjectType.use_radius`) is 0 is never found by `object_find_usable` (`src/game/object/object.c`), the only
  search both `player_examine` (`src/game/item/item.c`) and a key's Use (`item_use`, keys 272-280,
  `src/game/item/item_use.c`) make: the player can neither examine it nor use a key on it (`objects_try_key`, which
  offers a key to every entry, is never called). Unless it opens by itself (modes 249, 250), by the area's script (mode
  0xf8, or the scripts' survey: `by_script`), by a key slot (`key_slots`) or with a group gate's group (its lock), nothing
  in the game opens it: a prop, no marker, not even under the cheats (`amap_object_fixed`, both readers;
  `PortAutomapThing.no_use`). All of them have mode 0 and lock 0 (area 28's all-zero parameters), and lock 0 read as
  key 272, the FIERY KEY:
  - area 28's four carts on the rails (objects 89, 90, 99, 111: type 200, radius 1500, use radius 0, swing step 0, its
    model not animated) were "Locked gate / Key: FIERY KEY". The cart is solid (`object_find_in_reach` reads its radius,
    whatever its state), never moves (nothing writes a kind 50's position, and its swing step 0 would leave an opening
    at frame 0 for ever), and area 28's script (`src/maps/282_stone_cavern`) reads only object 26 and creatures 19 and
    48-50;
  - area 6's hanging lamps (objects 10, 26-33, type 114) and area 44's five (objects 1, 12-15, types 137, 139), which
    M7 first took for mechanisms the FIERY KEY works (below).

  The census lists each as "a prop nothing works": 18 over areas 6, 28 and 44 on the retail disc.
- **Raised mechanisms (M7, folded in by the gate tally).** M7 called a plain gate raised off every floor a
  "Mechanism" (area 6's hanging lamps and area 44's five, which are props: above). Since every kind 50 is a mechanism
  the raised test (`raised`, `mechanism` in `amap_markers_fit`) is gone; the label is the same raised or not.
- **Key slots (M7).** Some things are opened or worked by an item the player uses (the pause menu's Use) at a slot in
  the wall, not by a key in a lock. Area 27's crystal coffin (object 15, kind 50, type 167, mode 0xff, radius 0:
  `player_examine` never finds it, and nothing but the area's script opens it) was a "Gate". The slot is table A's
  entry 48 (a creature with no kind of its own, "Creature / HP 100" under the creatures cheat): the overlay's
  `map_use_item_on_creature` takes item 303 (the SPIRIT KEY) when entry 48 is in reach, then `map_step_creature`
  slides table C item 29 (the key, hidden until then) into the slot, opens object 15 (`map_open_object`) and sets
  story flag 14 (`src/maps/272_poisonous_cavern/map.c`; `map_restore_progress` holds the coffin open after). The link
  is in the overlays' code only: no table, field or flag of the data names it. So the slots are a table transcribed
  from the decomp's survey of every overlay's item hook (`key_slots`, `port/automap/automap_markers.c`), as the
  scripts' survey is:
  - area 27: creature #48, item 303, opens object #15, shows item #29 (flag 14);
  - area 15: object #4, item 304, shows item #11, puts out objects 5-9 and changes the caverns' lights (flag 15);
  - area 17: object #12, item 298, shows item #28, the creatures fade in again (flag 26);
  - area 26: objects #22 and #23, item 297, show items #28 / #29 and drop what was hidden with them (`event_flags2`
    bits 10 / 11).

  Not slots: area 10's item 299 is given to a person (entry 49, who leaves), areas 1's and 24's SACRED FEATHER sends a
  creature away, area 18's item 305 works anywhere (a warp). The slot is marked whatever its kind (objects of kind
  none or 254, the creature), live (`st_automap_read_things`) and off the disc (`st_automap_disc_things`: the creature
  from the creatures chunk at its home block); whether its item is in is the story flag, read live, for a browsed
  area too. The ground item that shows the item put in is never an item marker (it is the key itself, hidden until
  used, and the game's pick-up skips scripted items), and what a slot opens is a mechanism, not a gate.
- **Doors of table A (M7).** Creature table A's last eight entries (56-63) are the leaves of the doors a passage of the
  event button swings open: pressing the button in the passage's cell plays every such entry's animation and creak
  and pushes the player along its heading, then loads the passage's area (`objects_update`, OBJECT_KIND_SEQUENCE);
  `creatures_load` marks them (`status.bytes[3]`) and `creature_spawn` lets them appear beside the player as no
  creature may. So they are doors (area 4's creature 58, "Creature / HP 100" under the creatures cheat, is the door
  to HIDDEN REGION): a door marker fitted to its doorway, "Door / To AREA / Examine to open and go
  through", and the passage's way out is put on the door (one door with its way: the browser's link and the way's
  label kept). Off the disc they come from the creatures chunk at their home block. 60 such doors over 30 areas,
  each at a passage of the event button out of its area.
- **Triggers within an area (M7).** A passage that loads the area it is in, with no event button, has nothing to see:
  area 5's objects 10 and 11 stand in the cells beside its two doors of the event button to SOLITARY
  REGION. No marker, cheats or not: they were faint "A trigger within this area" markers under the secrets cheat until
  12-07, when the owner found them only clutter beside the doors. One of the event button within its area stays "A
  passage within this area".
- **The spike pit (M7).** Area 6's spikes (objects 24 and 25, type 123) are gates of mode 0xfb that only animate:
  nothing in them hurts. What kills is the area's script: `map_update_events` calls `player_kill` while the player's
  block (`viewer.block`, the record of the floor under him) is 68 (`src/maps/062_forgotten_region/map.c`), the only
  `player_kill` in any overlay; the fall alone is not deadly there (9216 deep, where a fall kills at 1152 a frame,
  about 14800 down: `player_status.c`, `player_motion.c`). So the plan gives that block's floors the deadly kind
  (`deadly_blocks`, `amap_plan_build`: 256 cells), drawn as a hatched chasm. Since M7 it also has a hazard marker
  ("Deadly drop", `amap_markers_hazards`), shown once any of its cells is seen, from another level too, and the
  mouse over its hatched cells labels it. No other overlay kills the player by script; the census lists every scenery
  gate and gate with its type record for checking.
- **The owner's notes (M7).** What only playing shows: a small table keyed by area, table and entry
  (`amap_guide_notes`, `port/automap/automap_guide.c`) that overrides what the map makes of an entry, whatever the
  cheats. `AMAP_NOTE_SCENERY`: no marker (area 6's object #14, a body that falls over when examined, was a "Gate");
  `AMAP_NOTE_SECRET_DOOR`: a secret door (below); `AMAP_NOTE_HIDDEN`: a gate or switch with nothing to show it is
  one, no marker until it is first opened (the secrets cheat: faint, "Hidden until opened"; one
  left open for good stays open, so its marker stays). Area 6's #6 (a switch that looks like a stretch of wall and
  leads to no room) and #7 (the gate it works, lock group 240: a corpse that falls) are the first (12-07). To add one, add a line before the end marker, as
  `{6, AMAP_OBJECT, 14, AMAP_NOTE_SCENERY, "a body that falls over when examined"}` (the why is for the reader and
  the census), and run `st_automap_test` (it checks the table) and the dump (the census lists each entry).
- **Secret doors (M7, the rule since 12-06).** The game has no mark for one: no flag, kind, mode, lock or type field
  sets a secret door apart. What makes one is its look, and the decomp says what the look is:
  - a door of kind 0 draws its model all the time, so its look is its model;
  - a door of kind 1 (`OBJECT_KIND_MODEL_DOOR`) draws nothing while shut (`objects_update`: visibility 2 once its model
    is loaded; `world_draw_objects` skips it). What the player sees there is its swap run's part of the world model,
    the wall. Opening swaps the run (`SWAP_RECORDS`: the wall goes) and draws the model for the animation: a slab of
    that wall swinging, sliding or falling through the floor (area 5's #17, mode 0xfc, stays open: "opens for good").

  So a secret door is a door whose model wears the walls' textures. `st_automap_door_wall_share` (off the disc, kept
  per area and entry) measures it: the share of the model's faces (`MO.T` member type * 3) whose texture (texture
  page, CLUT and 16-texel tile) the area's world model (`FDAT.T` member area * 10 + 4) wears on its parts, less the
  parts of every door's two swap runs (`params.door` block_a, block_b, n_blocks: the record's bytes 18-22). Those runs
  hold the doorways, shut and open, and a kind 1 door's shut part has its own look, so counting them would match any
  door's model to itself (area 25's five kind 1 doors are 98% of the whole world's textures and 0% of the rest). The
  rule (`amap_object_secret_door`): a door of kind 0 or 1, not a lid, opened by examining it (as a lid: not by itself,
  249 and 250, not the area's script, 0xf8, not a lock group's switch, a use radius), at `AMAP_SECRET_WALL_SHARE`
  (700 per mille) or more. On the retail disc (the census, all 108 doors):

  | Area | Doors | Kind, type, mode | Share |
  |---|---|---|---|
  | 4 SOLITARY REGION | #11 (the alcove the owner faced, 12-06), #42 (the cave's north wall) | 1, 16, 0xff (opens, shuts when he is away) | 100% |
  | 5 HIDDEN REGION | #15, #16, #17 (the falling wall the owner found, 12-06) | 1, 58, 0xfc (falls through the floor, stays open) | 77.6% |
  | 6 FORGOTTEN REGION | #15, #16 | 1, 122, 0xff | 87.5% |
  | 11 ROTTING CAVERN | #0, #1 (the owner's, M7), #2 | 0, 12, 0 | 92.8% |
  | 26 UNDEAD LAYER | #2, #9, #10 | 0, 141, 0xff / 0 | 100% |
  | 27 POISONOUS CAVERN | #2, #14 | 1, 22, 0 | 87.5% |

  The next door down is area 1's #0 at 63.7% (then area 2's seven type 146 doors at 62.2%); area 21's #4 (80%, a lock
  group's) and area 28's #3 (80%, the script's) are in the walls' look but not opened by examining them. The census
  lists every door at 50% or more with its share and what the map makes of it. The owner's notes
  (`AMAP_NOTE_SECRET_DOOR`) can still name one the rule misses. The map:
  - shows no marker for one not found, even with `reveal`; with the `secrets` cheat a faint door, "Secret door /
    Looks like a wall; not found yet";
  - shows an ordinary door once found: it stands open (state 1, 2 or 255; a door left open for good is 255 again when
    the area is entered, `area_restore_snapshot`), or the fog has the player's walked marks
    - within 512 of it where the plan, the door shut, has no floor (its doorway, a gap: `amap_fog_walked_near`), or
    - on both sides of its slab within 1536 of its middle, each more than 256 past the slab's half thickness
      (`amap_fog_walked_across`). The slab's line is its model's wide axis turned by its yaw, not the plan's fit:
      a kind 1 door's shut part keeps the floor under its wall (area 4's #11), so the plan has no gap there, and
      with a floor at its place the fit takes the narrow floor run, which for a door in a corridor's side wall runs
      along the corridor (walking past would find it).

    The walked marks are the fog's, so they keep with it (`.stamap`, the save state's `amap`): no new file or version.
    With `secrets` its label then adds "Secret door (looks like a wall)";
  - gives nothing away on the plan: a shut door's blocks have the wall.
- **Secret lids.** Area 4's graveyard cave has two graves, objects #12 and #19 (type 28, a gravestone slab lying
  flat: its model 1236 high and 2560 across, mode 0xfc, lock 255, use radius 3072). They are doors to the game (kind
  0), so the map drew them as doors, and the item under #19 (item #4, CUNES) as lying there: both give away what the
  player has to find by examining the grave (opening #19 raises a skeleton, creature 32 of table A, once its frame
  passes 2560: `src/maps/042_solitary_region/map.c`). The rule is general, read off the model, not a list:
  `amap_object_lid` takes a door (kind 0 or 1) whose model lies flat (`st_automap_model_extent`, the vertices of
  its `MO.T` member: at most `AMAP_LID_HIGH` 1300 high, at least twice as wide as high) that opens when examined (a
  mode other than 0xf8-0xfa (opens by the script or by itself), a use radius, not in lock groups 0xf0-0xf3 (a
  group's switch opens it)). Such a door:
  - shut: no marker without the `secrets` cheat (or the guide); with it a faint door, "Secret lid / Covers
    something; not opened yet";
  - open (state 1, 2 or 255): "Lid / Open";
  - hides the items under it (within its model's reach across, from 512 above to 2048 below its origin), while
    shut: shown only with the `items` cheat, "Under a lid until opened" (Hidden items, below);
  - keeps its footprint off the plan while shut (`amap_lids_cover`). The two graves' slab and headstone are in the
    cave's own map block under the lid (blocks 67 and 70): a floor 140 over the cave's, walled in its middle, and
    one 1120 over, two cells deep at the far end of the model. The cave's other graves are objects with no
    collision there. So the plan drew two small walled shapes, and only those two, which gave them away. Within
    the model's footprint (its x and z extent turned by its yaw, libgte's RotMatrixY), the floors more than 64 over
    the lid's height are put down at its height, and they and the floor at its height lose their walls: a plain
    cave floor, seen where the slab was seen. The secrets cheat (or the lid's hint with the hints cheat) shows the
    footprint, and so does opening the lid. The changes are undone and redone at each marker update (the height
    and wall bit only: the walked bit is the fog's), and the view redraws only when they differ. Browsed areas get
    the same.

  On the retail disc it is area 4's #12 and #19 only. The other flat doors are left out by the rule: area 3's #8-#13
  (types 86 and 198, lock groups 240-243: a switch opens them), area 8's #9 (type 78, mode 0xf9: opens by itself),
  area 27's #19 (type 205) and area 28's #3 (type 36, both mode 0xf8). The census lists each lid ("area NN: door
  object #N (type T, mode 0xMM) lies flat (its model H high, W across): a secret lid").
- **A gate's span is not known.** Gates stand in alcoves and side openings, often 512 past their block, and do not
  swap the map blocks, so they are an icon at their place.
- **A door is drawn across its doorway (M7).** A door's yaw is its model's, and some models face along their way
  (area 1's objects 7 and 9; 15 doors over 10 areas): a line across the facing (along (cos h, sin h)) ran along their
  corridor and read as no door. And a door's y is its model's origin, as much as a floor's height off its way (area
  1's object 5: 640 under the corridor it closes), so the fog never showed it. The door is now fitted to the plan
  (`amap_door_span`, `amap_markers_fit`): a shut door's blocks have no floor in its doorway, so on the plan it is a gap
  of 3-4 cells between the floors of its two sides, its place in the gap. The way through is the axis (of the facing's
  line and across it) with a floor on both sides nearest; the door spans across it, in the gap's middle, as wide as the
  narrower side's floor (the passage, not the room: 768-3072), on the floor of the side nearer its height, and is
  placed within 4 cells (its sides are beyond the gap). An open door spans the narrower floor run through its place.
  A door with no doorway found (area 8's object 9, area 27's object 19) keeps its facing, 1536 long.
- **Markers off every floor (M7).** A passage's marker is its cell's middle, often in the rock beside the passage
  that runs through the cell: it goes to the floor of its cell nearest the middle. Any other object with no floor in
  reach (a warp past a corridor's end, a gate set in its wall) goes to the nearest floor within a block (3072 up or
  down). Area 1's way to the Shadow Tower (object 31, the event button at the end of the T hallway's door) was never
  shown before.
- **The live state.** A door's lock and state are the game's own (`object_try_key`, the examine code and
  `area_restore_snapshot` set the lock to 255 and the state to 255), so a door unlocked or opened turns into an
  unlocked or open door at once. An item picked up and a creature killed leave the map.
- **The fog.** A marker is placed on the floor under it (the nearest within 2 cells, under it or a little over; a
  door within 4), and shown only once the player has seen a floor that near it. The `reveal` cheat shows them all.
  - A passage opened by a door of table A (the stairwell's ways out) stands on its door and shows with it. Its own
    look reaches 2 cells, and the door stands in its doorway's gap of 3-4 cells, with the floor on the far side not
    seen before the player has been through: so the door showed and its way out did not (area 0's door to area 4,
    the owner's report of 12-07; the census, with every floor seen, could not catch it).
- **The census (M7).** The dump (`--automap-dump`, the `automap_dump` test) audits each area off the disc on its plan
  with every floor seen: each door fitted to its doorway (the ones turned from their facing and the ones with no
  doorway listed), every marker shown (a door never shown fails the run; a gate, way out or stone listed), the gates
  that only animate listed, and the other kinds not marked counted. On the retail disc every marker is shown but
  area 20's two passages 99 and 100 (no floor within a block of their cell) (the stairwell's ways, areas 0,
  40 and 41, are all shown since they sit on their doors of table A). It also logs every door of table A with its
  passage (one with none would be listed), every gate locked with a key (a gate or a mechanism), each area's secret
  doors (the rule and the notes) and the doors near the rule, and the entries the notes make scenery. Not marked: kind
  236 (sound sources), 254 (areas 26, 27: examined, state 0 to 1), 2, 3, 5 (area
  20), 7 (area 37).
- **Levels.** A marker on another level than the one shown is drawn faint (its cell, or one beside it, does not show
  the slice at its height).
- **Doors redraw the map.** A door that opens or shuts swaps its map blocks' parts. The layout hash changes, and the
  plan is built again (since M1), the fog with it, and the door's marker follows its state; a door the player knows
  keeps its room's shape ("Doors keep the map's shape"). Every plan's version comes
  from one count (`amap_plan_changed`, the builder's and the fog's): before M7 the fog bumped a plan's version by one
  and a plan built again took the builder's own next number, so the new plan could take a version the view had
  already drawn for the old one and the view kept its cells: an opened door's way still drawn as the old wall.
- **The shops** (44-47) have no map and no markers: the title only. The stairwell has both since M7.
- The markers are host memory, outside the save states, made again at each poll: nothing is kept.

**Tests' handles.** `--automap-markers-log` writes every marker (its kind, table entry, kind, yaw, place and label)
whenever the area's census or any label or flag changes (a door's, with " [the plan: a floor through its doorway]"
when the plan has a floor at its place: it stands open); `--automap-hover X,Z|KIND[:N]` puts the full map's mouse
on a world point or on
the N-th marker of a kind, and logs the label shown.

## Hidden items

Since 12-20 the map shows no item at all without the `items` cheat ("Markers", above). What follows tells the ones lying
plainly on the ground from the hidden ones, which the cheat shows faint: an item the player can see there and pick up is
plain. With the `items` cheat (or the `hints` cheat for an item with a hint) every one shows as before,
faint, with a line saying why it was left out. `item_hidden` (`port/automap/automap_markers.c`) leaves out:

- an item in a shut chest: the ground item a kind 51 hides (`params.b[4]`) while the chest is not open, whatever its
  state ("Inside a chest"). Live the game hides it itself (`objects_update`: `ground_item_set_hidden`), but a browsed
  area, read off the disc, has it resting; once the chest stands open it lies there;
- an item hidden (state 4, not drawn: "Hidden") or moved by an overlay (state 5: drawn, but `ground_item_find_in_reach`
  takes states 1 and 2 only: "Moved by a scripted event");
- an item of a type with no pick-up reach (`ItemType.pickup_radius` 0: `PortAutomapThing.no_pickup`); none on the
  retail disc;
- an item an overlay holds, which the data does not say: the overlays' code alone hands it over in a scene or keeps
  it out of reach (their restore hooks hide or move it, so a browse would show it resting). Transcribed from the survey
  of every overlay's table C references (`held_items`, as `by_script` and `key_slots` are; `amap_item_held`): area 2's
  items 5 and 6, 9's 5, 11's 7 and 26's 5 (a person hands them over), 27's 10 and 11 (in the crystal coffin: the key
  slot's scene hands one over; once its flag is set the other lies there), 21's 28 and 29, 26's 7-10, 27's 28 (the
  scripts' own), and 28's 2 (inside object 26: it drops out as that opens);
- an item under a shut secret lid (above): area 4's item 4, under grave #19 ("Under a lid until opened").

A chest itself shows once seen (the fog), and "Locked chest / Needs a key" names no key without the `items` or
`hints` cheat. A creature's drops not dropped yet show only with the `items` cheat, as before; a drop on the ground is an
ordinary item. The census lists, for every area as a browse finds it, each item only the cheat shows and why, and its
count ("area NN items: N on the ground, M more with the items cheat"): 43 over 18 areas on the retail disc, a new game.

## The cheats

Six settings (`automap_cheat_*`, F1 > Cheats, or the developers' menu's Interface tab, `settings.ini`), all off by default, meant to
stand in for an online guide as KF4 holyland's do. `--automap-cheats` turns all six on for a run and
`--automap-cheat NAME[,...]` some; both are settings, so the command line wins over the file (`port/render/render.c`
takes them). The map only reads the game: no cheat changes what the game does.

| Cheat | Shows |
|---|---|
| `reveal` | the whole map of every area, explored or not, with every marker; the Tower view names every area and opens any (M3-M5) |
| `items` | the items on the ground; the ones not lying plainly there ("Hidden items": faint, and why); on a chest, "Contains <item>" (`params.b[4]`, its table C entry) and a locked one's key; on a creature, "May drop <item> (N%)" for each of its three drops not collected yet (`creature_roll_drops`, `item_is_uncollected`) |
| `mechanisms` | mechanisms, switches and key slots, used ones too |
| `creatures` | the creatures there now, named even before the creature book has them; the ones waiting to spawn as faint rings at their home |
| `secrets` | what the areas' scripts change (below), what a key slot works (linked by a dashed line to what it opens), and the lock groups: a group gate (kind 52) is linked on the map by a dashed line to each door and gate of its group (kinds 0 and 50 whose lock is its `params.b[3]`, as `objects_update` opens them), and its label says how many it opens |
| `hints` | the guide's hand-written hints ("The guide: hints"): a small blue "?" on the marker and the hint in its label. A creature or hidden item with a hint is shown with this cheat alone |
| `ids` | each marker's table entry at the end of its label: "(object #N in area A)", "(item #N ...)", "(creature #N ...)", "(block #N ...)": what a hint is written for |

**What the areas' scripts change** (the `secrets` cheat). From a survey of every overlay in the decomp
(`src/maps/NNN_*`, area NNN / 10), told only as what the code does, never how to make it happen:

- an object an overlay takes out for now or puts in later (its entry's kind set to NONE: area 17's #6, 30's #9,
  33's #3, 41's #21) is found from the game's memory (`PortAutomapThing.absent`), not a table: without the cheat it is
  not shown (before M6 it was, from its type), with it it is faint, "Not here now: a scripted event removes it or adds it
  puts it here later";
- the objects a script opens, unlocks, hides or starts get a line: area 24's #2 (unlocks), 24's #3, 27's #16 and
  #19, 28's #1, #2, #3 and #26 (opens), 26's #0 (starts), 9's #5-#8, 15's #5-#9 and 30's #1-#6 (hides or shows). The
  table is `by_script` in `port/automap/automap_markers.c`;
- the map blocks a script swaps: area 27's block 38 (`src/maps/272_poisonous_cavern/map.c:126-130`), a marker of its
  own (`amap_markers_secrets`).

Area 20's script, which takes objects out by their type when a switch turns, and area 10's, which changes four
objects' types, are not in the table: the first is found as taken out when it happens, the second is not a lock.

**The cheats off show nothing extra**: the markers and labels are those of M4 and M5 (the `automap_hover`,
`automap_shot_*` and `automap_browse` tests run without them and see the same counts).

## The guide: hints

Hand-written hover hints for puzzles, locks and secrets, as KF4 holyland's `game/automap_guide.c` and KF3's
`Automap.Guide.cs` have them: the owner writes them as he finds things out, and nothing in the guide comes from a
walkthrough (the project's rule: no game content beyond what the owner writes). The table grows as the owner plays:
the first (12-07) are in areas 6 and 24. The hints are spoilers: they show only with the `hints` cheat.

A hint is keyed by the area and the table entry: an object (table B: doors, gates, ways out, save and healing points,
message stones), a ground item (table C: the area's own are 0-31, the same on every visit; drops, 32-63, change) or a
creature (table A). The entry's index is its place in the area's file, so it is the same on every visit.

**To add a hint:**

1. turn on the `ids` and `hints` cheats (the developers' menu's Interface tab, or `--automap-cheat ids,hints`);
2. open the full map (M) and point at the door, item or creature: its label ends "(object #N in area A)" (or
   "item #N", "creature #N");
3. add a line to the `hints` table in `port/automap/automap_guide.c`:

   ```c
   { 27, AMAP_OBJECT, 16, "What to do here" },   /* AMAP_ITEM, AMAP_CREATURE for the other tables */
   ```

   and build. A `\n` in the text starts a new line in the label.

To try hints without building, write them in a text file, one per line, and run with `--automap-hints FILE`:

```
# AREA object|item|creature INDEX text ("\n" breaks the line)
27 object 16 What to do here
```

The file's hints add to the table's (the table's win for the same entry). `tools/automap/test_hints.txt` is the
`automap_hover_hint` test's file: a test fixture, not a hint for players.

## Browsing other areas

On the full map a way out can be clicked to show the area it leads to, and its ways in turn (M5, after holyland's
map browser: `port_automap_browse`, `browse_buttons`, `browse_way`). The browsed areas are a history: Back
(Backspace, or the button in the top right corner, a lens with its key) shows the one before, the last one the player's own; Home (the
key or the button) the player's own at once. Closing the map, or the player going into another area, goes home too.
A way back into the player's own area is home.

**What a browsed area shows** (`port/automap/automap.c` `browse_build`, read only):
- **The plan**, built off the disc by the same builder: the map blocks (FDAT.T member `area * 10 + 1`) and the
  collision model (`area * 10 + 5`). The doors' part swaps are made as the game makes them on entering the area
  (`st_automap_disc_records`, `game/st_automap.c`): `objects_load` swaps every door's blocks, then
  `area_restore_snapshot` swaps back those of the doors the player left open (`game_progress.objects_finished`;
  the door's record has `block_a`, `block_b` and `n_blocks` at bytes 18-22).
- **The fog** the player has of it (`amap_fog_apply`): a browsed area shows only what he has seen of it. One he has
  not been to shows its title and "Not explored yet". The `reveal` cheat shows all of it.
- **The markers** (`st_automap_browse_things`): its objects off the disc (member `area * 10 + 3`) as
  `game_progress` keeps them since the player left (`area_save_snapshot`): removed ones left out, doors and gates
  unlocked (`objects_unlocked`) or standing open (`objects_finished`); and its 32 ground items, as
  `ground_items_load` puts them (the first 28 only while not collected, `vis_table_c.collected_bits`) less the ones
  gone when he left (`ground_items_gone`). Drops (entries 32-63) and creatures are not shown on a browsed area. The
  fog and the `items` cheat apply as on the player's own area.
- **Where it is shown from:** its ways back to the area it was reached from that the player has seen; else the
  seen floor nearest its way back; else the way back, its first way out, the middle of its plan. The level shown
  first is that place's. The player's arrow is not drawn on a browsed area.
- **The shops** show their title only, as the player's own map does. The stairwell's sections are mapped (M7); its
  tabs browse between them.
- A way into an area of the game (not area 39, which has no data) is clickable (`PORT_AUTOMAP_MARK_BROWSE`), on the
  player's own map and on browsed ones.

`game_progress` holds an area's objects as the player last left it. The area he is in is shown live, not browsed.

## The Tower view

Tab on the full map (or `--automap-shot tower@VBLANK`) shows every area at once (M5, new for Shadow Tower). Each area is a
row on the pause menu's lens: blue, orange for the player's own area (with his arrow) and the one under the mouse, grey
for one not visited. The worlds are in two rows of four; in a small picture (800x600), where the text would not be
readable so, in two columns of four:

- **Grouped by world** as the game's Triangle page lists them (`menu_area_info_run`'s list, `src/game/menu/options.c`):
  HUMAN WORLD (4, 5, 1, 6), EARTH (11, 27, 12, 28, 15, 33), FIRE (3, 20, 24, 18), WATER (10, 21, 32, 37),
  ILLUSION (9, 8, 13, 38), MONSTER (2, 17) and DEATH (25, 26, 14, 23), in its order; then a group of the areas the
  page leaves out, named after area 0: the stairwell (0, 40, 41), VOID (30) and the four shops. The table is
  `amap_tower_groups` (`port/automap/automap_tower.c`); the names are the game's (`st_names_world`,
  `st_names_area`). The stairwell's three sections share one name, so their numbers are added: "SHADOW TOWER (40)".
- **Not visited yet** (`game_progress.areas_visited`, bit 0): an area's name is "???" and a world with none of its
  areas visited is "UNKNOWN WORLD", as on the game's page (`MSG_AREA_UNKNOWN`, `MSG_WORLD_UNKNOWN`). The `reveal`
  cheat names them all. A "???" area cannot be opened.
- **Explored**: the share of the area's open floor cells (a floor not flagged wall) the player has seen
  (`amap_explored`): the live plan for the area he is in, else its plan off the disc under the fog, counted again
  only when that area's fog changes. "-" for one not visited, nothing for the shops (no map). The stairwell's
  sections have theirs since M7, and open on a click.
- **Kills**: the game's own number from its Triangle page, `game_progress.area_kills[area] * 100 / total[area]`,
  rounded down as it draws it, with its own totals (`menu_area_info_draw`'s `u8 total[48]`, "The kill table"
  above, copied in `automap_tower.c`). Only for the 28 areas the page lists.
- **How they connect**: the ways out of every area off the disc (its exit markers, read once), drawn as curves
  between the rows. The ways between the worlds' areas are drawn faint once either end has been visited (all with
  `reveal`); the many ways to the stairwell and the shops only for the area under the mouse. The area under the mouse
  is lit, and the areas it leads to have an orange line under them; the line at the bottom names them ("???" for ones not visited).
- **A click** on an area opens its map in the browser (shown from its way into the player's area, if it has one).
  Back from it returns to the Tower view. In the Tower view, Tab or Backspace goes back to the map.

## The fog of war

The map shows only what the player has seen (`port/automap/automap_fog.c`, after holyland's `game/automap.c`
`reveal`). A new game starts with nothing seen.

- **Revealing.** At each poll in play, when the player is in another cell than at the last reveal, or 20 vblanks
  after it:
  - 720 rays go out from his cell along the floor, out to `automap_fog_reach` blocks (3 by default: 12,288 units).
  - **The vertical reach** is the same: a floor more than `automap_fog_reach` blocks over or under the floor he
    stands on is not seen (3 by default: 12,288 up or down). A map block is 4096 across and 4096 high (its record's
    origin is `cell_x << 12`, `cell_y << 12`, `cell_z << 12`), so "N blocks" is one length every way, and one
    setting holds for both.
  - A ray steps from cell to cell while the next floor is within 400 of the one it is on (the view's levels), and
    stops at a floor flagged wall (after seeing it), at a wall span with no floor that rises 600 over its floor and
    starts less than 1200 over it, or where the floor (a ramp, a stair) has climbed or fallen past the vertical
    reach. Walking up or down reveals as he goes.
  - Over a drop it sees the floor below, when that is within the vertical reach, and goes on at most 3 cells.
  - Before the vertical reach (the owner's report of 12-07) the floor below a drop was seen however far down: on a
    new game, on the bridge where the player starts in area 0 (the stairwell), the rays off its edges saw 56 cells of
    the stairwell's floors 23,500 to 26,100 under him at once, a ramp and landings he cannot see from there. Now
    the start shows his bridge and the ramp only (0 over, 1024 under his feet; the `automap_fog` test, step 6).
  - It does not climb to a floor far above, so a closed door (its wall faces) stops it, and it stops at a shut
    door's doorway ("Doors keep the map's shape").
  - The 3 x 3 cells around the player are seen too.
- **Walked.** The floor under the player's feet (within 300 of them) is marked walked.
- **What is kept.** For each area and each of its 512 map blocks, a byte per 256-unit cell of the block's 16 x 16:
  4 bits seen and 4 walked, a bit for each floor of that block over that cell, from the highest (a cell keeps up to 4
  floors). 256 bytes a block, in the block's own frame (its origin `cell_x << 12`, `cell_z << 12`).
  - So the fog is per floor, does not depend on the plan's bounds or cell rules, and a door's part swap keeps it
    (the blocks stay).
  - Floors of other blocks are kept apart by their blocks. Two floors of one block over one cell (versions 1 and 2
    shared a bit there) are in most world areas, up to 5,476 apart (area 18); 100 to 176 such
    pairs in areas 5, 18 and 27 are more than 4096 apart, past the vertical reach of 1 block.
  - The plan's per-layer `seen` bits and `PORT_AUTOMAP_WALKED` flags are made from it whenever a plan is built or
    the fog is replaced (`amap_fog_apply`).
- **Its file form** (`.stamap`, and the save state's `amap` section): `STAMAP\0\0`, the version (3), the area
  count, then per area its number, its packed size and its 128 KB run-length packed. Then the trail ("The trail"):
  the odometer, the point count and the points, oldest first, 8 bytes each (block, cell, area, odometer), only those
  within 400 steps. A new game is 24 bytes. A walk through a room is about 2-4 KB.
  - Version 4 is written when a mod's area with a name was seen: version 3 with those areas' names after the trail, as
    their numbers are others at the next start (`AmapAreaNames`). What is of an area no longer there is let go.
  - Version 2 files (a bit per cell, 32 KB an area) still load: a cell seen (walked) there has every floor of its
    block seen (walked), as they showed before, so an existing player loses nothing. What the old reveal showed
    past the vertical reach stays seen (a file cannot tell it from the rest); new floors follow the new rule.
  - Version 1 files (before the trail) load as version 2, the trail empty (so Recent shows nothing until the player
    walks on; Full shows all their walked cells).
- **The reveal cheat** (`--automap-cheats`) draws everything as seen. It does not change what is kept.

The map only reads the game. The fog is host memory (`malloc`, in `port/automap/automap.c`), outside every image a
save state holds.

### The trail

The walked floor ("Walked" above) is the trail the player leaves. The owner's call: it is optional, in three modes
(`automap_trail`, the Trail row):

| Mode | Shows |
|---|---|
| Full (the default) | every floor ever walked: the walked bits, as before the option |
| Recent | only the last `automap_trail_steps` steps (60 by default), fading to the plain floor toward the trail's end |
| Off | no trail |

- **Only the drawing changes.** Every mode records the same: the walked bits (the full trail) and the trail's points.
  Switching back to Full shows everything walked, in any mode, since the fog began.
- **Steps are distance, not time** (the owner's call). A step is 2048 units (half a block, `AMAP_TRAIL_STEP`). The
  player walks about 63 units a vblank, 3,800 a second, forward or back (measured with `--kbm-log` in area 3), so a
  step is about half a second of walking and 60 steps about 32 seconds. Standing still, a menu, a pause or the
  full map open erase nothing: the oldest cells drop off only as the player walks on.
- **How it is kept** (`port/automap/automap_fog.c`):
  - The fog's odometer adds the move along the floor (x and z) between two polls in play in the same area. A move of
    more than 1024 units at once (a warp, a load, a teleport) is not walked.
  - Each time the player stands in another cell than the last point (the walked rule: the floor within 300 under
    his feet), a point is added: the block, its cell in the block's frame and the odometer. Still in it, the last
    point's odometer follows (it stays the trail's head).
  - The points are a ring of 8192 (64 KB; about 1000 steps walked straight). Their cells are in the blocks' frames,
    like the fog's, so a door's part swap keeps them.
  - The Recent trail is the points within `steps` x 2048 of the odometer, the newest first; a cell's tint is
    1 - (how far back it is) / (steps x 2048), between the floor's colour and its walked colour.
- **Drawn** on the full map and the minimap (`port/ui/automap_view.cpp` `tint_recent`) on the player's own area. A
  browsed area (the map browser) shows the full trail or none: Recent shows none there.
- The trail is in every place the fog is kept (below): a quick save, a save state, a card save's sidecar and
  `live.stamap`. A new game clears it with the fog.

### Where the fog is kept

| When | File | How |
|---|---|---|
| Always (the live fog) | `<data>/automap/live.stamap` | read when the automap first runs, written 5 s after the last change and at exit |
| A quick save (F2) | `qN.stamap` beside `qN.stquick` (the save slot's ring, `saves/slotNN/quick/`) | written with it (`port/platform/quicksave.c` `write_now`); with the automap off an old one there is removed |
| A quick load (F4) | the same | read with the image (`read_now`) or before the exact state (`load_exact_now`; the state's own `amap` then comes after it, the same fog) |
| A save state (F2's beside the quick save, `--save-state-at`) | the state's `amap` section | the fog's file form; empty with the automap off. A state with none leaves the fog as it is |
| A card save | `<data>/automap/card/<hash>.stamap` | the hash is FNV-1a 64 of the 7560-byte save data (`StSaveData`, after the 0x200-byte card header of a `BASLUS-00863FS_ST*` file) |
| A card load (Continue, the pause menu's Load) | the same | found: that fog; not found (a save made without the automap): the fog stays as it is |
| A new game | none | ST.EXE starts (the program changes to 3) and the player is in play with no save loaded since: the fog is cleared |

- **The card, option B** (the owner's choice: no decomp change).
  - `port/sdk/card.c` notes which card and file's save data was last read or written (`card_transfer`: a few stores on
    the game's stack, no call).
  - The poll takes it once no card file is open (`port_card_take_save_event`), hashes the data on the host's
    stack, and writes or reads the sidecar.
  - The game reads frames back to check a save, so a file whose data was written counts as a save.
  - The card screen's list reads only the header, so only `card_load_game` counts as a load.
  - Only while ST.EXE runs.
- **Headless runs** (the tests and the state comparison) keep `live.stamap` and the card sidecars only when
  `ST_DATA_DIR` names a folder of their own. So a test never reads or writes the player's
  `%APPDATA%\zeptar`. A quick save's sidecar always goes beside the quick save.
- **Not done:** pruning old card sidecars (plan section 4.2: past 64 files, those no card holds). They are small
  (about 1-10 KB each).

## Options

| Option | Meaning |
| --- | --- |
| `--automap` | the automap on (the `automap` key) |
| `--automap-cheats` | every cheat on for the run ("The cheats"): the six `automap_cheat_*` keys at 1 |
| `--automap-cheat NAME[,...]` | some of them: `reveal`, `items`, `mechanisms`, `creatures`, `secrets`, `hints`, `ids` |
| `--automap-hints FILE` | more of the guide's hints, from a text file ("The guide: hints") |
| `--automap-markers-log` | every marker and its label in the log whenever the area's markers change ("Markers") |
| `--automap-hover X,Z\|KIND[:N]` | the full map's mouse on a world point, or on the N-th marker of KIND (`door`, `locked`, `exit`, `save`, `healing`, `message`, `item`, `person`, `creature`, `secret`; gates count as doors): its label is drawn and logged (`[automap] hover: ...`, lines split by `\|`) |
| `--automap-fog-reach N` | the `automap_fog_reach` key: blocks around the player the fog clears (1..6) |
| `--automap-area-name 0\|1` | the `automap_minimap_area_name` key: the area's name and its world's over the minimap |
| `--automap-trail MODE` | the `automap_trail` key: `off`, `recent` or `full` ("The trail") |
| `--automap-trail-steps N` | the `automap_trail_steps` key: the Recent trail's steps (10..400) |
| `--automap-shot full@VBLANK\|mini@VBLANK\|tower@VBLANK[,...]` | the full map opened (or the minimap waited for, or the full map opened on the Tower view) once in play from that vblank; the window's picture written 4 pictures later as `DIR/amap_KIND_VBLANK.png`. Headless too; needs `--automap` |
| `--automap-browse STEPS[,...]` | for each full map or Tower picture in turn, its steps, `/` between them: an area's number clicks the way into it on the map shown (in the Tower view, its row), `back` and `home` the buttons, `tower` shows the Tower view, `point:N` puts the Tower view's mouse on area N's row (its line at the bottom logged: `[automap] tower: ...`), `self` builds the player's own area as a browsed one and compares it with the live plan (`[automap] browse self: ...`). Each browse is logged: `[automap] browse: area N (TITLE): plan W x H cells ...` |
| `--automap-shot-dir DIR` | where (the same as `--ui-shot-dir`) |
| `--automap-level N` | the level `--automap-shot`'s full map shows: 0 the player's, n above, -n below |
| `--automap-dump DIR[@VBLANK]` | once in play (and not before VBLANK), every area's plan built from the disc as `DIR/area_NN.png` and `DIR/area_NN.txt`, with its marker census off the disc; then the player's area built from memory, which must match the disc's within 5% and have the player on a floor 1600 under his eye, and its markers from memory, each one the disc has. Exits 1 if anything failed (also a way out with no way back) |

The dump's picture is the top view, with screen up as +z. It shows each cell's highest open floor, lighter the
higher, coloured as follows:

| Colour | Means |
|---|---|
| tan | wall |
| blue | water |
| orange | fire |
| green | poison |
| purple | acid |
| grey-brown | wall spans with no floor |

## Tests

- `st_automap_test` also runs the fog's tests (`port/automap/tests/test_fog.c`) on synthetic plans:
  - the reveal's reach: seen 2.5 blocks away, fog at 3.25 (reach 3);
  - a wall across the floor: the wall seen, nothing behind it (reach 6);
  - a floor 4096 over the player's: the rays go on under it and do not climb to it;
  - the vertical reach (`test_vertical`): floors 8192, 12288 and 20480 under a ledge, seen, seen and fogged at reach
    3, all fogged at a vertical reach of 1; a ramp falling 300 a cell seen down to 3900 under him at a vertical reach
    of 1, fogged from 4200, revealed as he walks down it, the top kept; two floors of one block over one cell, 6000
    apart: only the one seen is kept, after a load too; the same fog as a version 2 file: the same cells, both
    floors seen and walked;
  - the walked mark: once, under the feet only;
  - the file form: read back to the same bytes, and a plan of other bounds made from it shows the same fog;
  - the trail (`test_trail`): the odometer over a walk of 98 cells, a point a cell, the last 2 steps (16 cells)
    newest first and fading, standing still erases nothing, a jump is not walked, walking on drops the oldest while
    the walked bits stay, another area has none; version 2 reads back with its trail, version 1 still reads (no
    trail);
  - bad files (another version, short, not a fog file) leave the fog as it is; FNV-1a 64.
- `automap_fog` (`cmake/automap_fog.cmake`, with the disc, `ST_DATA_DIR` its own) reads the fog's cell counts from
  the log:
  1. a walk in area 3 (`tools/kbm/automap_walk.txt`), then a quick save: `quick.stamap` beside it;
  2. a new game that loads the quick save's image: the fog starts empty, then comes back with the same count;
  3. the walk with a save state at vblank 600, loaded at 1100: the fog as it was at 600;
  4. a card save at area 1's save point on a new card (`tools/kbm/automap_card_save.txt`): one sidecar;
  5. a new game that loads that save from the pause menu (`tools/kbm/automap_card_load.txt`): the same count;
  6. the vertical reach and the way out on its door: a new game in area 0, the full map at the start and after a walk
     forward down the ramp to the corridor's corner (`tools/kbm/automap_start_walk.txt`), the log's `[automap] fog:`
     line (floors seen, how far over and under his feet): at the start none past 12,288 (before, 26,112 under), after
     the walk more seen and the ramp 4096 over him; the door to area 4 seen with its way out (1 door, 1 exit), and the
     mouse 300 units off the door's middle along it picks the way out (`hover: To SOLITARY REGION`).
- `automap_area4`: teleported to area 4, the plan is built and the full map opens.
- `st_automap_test` (`test_doors`, "Doors keep the map's shape"): a door's run whose open part reaches into the next
  block and whose shut part has no doorway. Built open with the shut plan's floors: the doorway marked shut, nothing
  else; the floor in the next block listed under that block; a shut door's span; the fog seen with the door shut
  shows on the plan built open (not without the list); the rays stop at the shut doorway, and what is seen with it
  open is kept.
- `automap_door_shape` (`cmake/automap_door_shape.cmake`; needs a quick save facing area 6's shut cell door, object
  11, with its `.stamap`: `ST_TEST_SHAPE_SAVE`, or `ST_SHAPE_SAVE` in the environment; no save ships): the door is
  opened (E). The two plans have the same shape, fewer doorway floors shut; object 11 shut then "Door / Open" with a
  floor through its doorway; the two minimaps draw the same cells, fewer greyed once open (`[automap] view: ...`,
  logged with each minimap picture); the fog's floors seen do not drop.
- `automap_trail` (`cmake/automap_trail.cmake`): the fog test's walk in area 3 with `automap_trail` off, recent
  (10 steps) and full, the full map and the minimap of each at 1280x720 over the native renderer. Every mode records
  the same walked cells and odometer (the log's `[automap] trail:` line, written as a picture is taken); off and full
  have no Recent cells, recent has some but fewer than were walked; the three modes' pictures all differ.
- `st_automap_test` also runs the markers' tests (`port/automap/tests/test_markers.c`) on synthetic entries, with
  the test's own names: each object kind's marker and label; locks (a key by its name, one without a name, one side
  only, a group, none); a warp and a passage named by their area, an area without a name, a passage to its own area;
  items (one without a name, a hidden one only with the items cheat, one picked up); creatures only with the
  creatures cheat, named only once in the creature book, not while waiting or gone; a person without cheats; the
  placing: only markers near a seen floor, each on its own floor, all with the reveal cheat; a door of table A seen
  shows its passage's way out (a passage no door opens keeps its own look); the pick: a way out over its door, a
  person over an item, an item over a door, none out of reach.
- `automap_hover` (native, 1280x720): area 12 with the reveal cheat; its markers are counted as the disc has them
  and the mouse on its first way out shows "To <the area's own name>" (never "To Area N"). The picture is in
  `test_automap/hover`.
- `automap_hover_creature` (oracle, 800x600): area 12 with every cheat; its 29 creatures are marked (3 there, the
  rest waiting) and the first's label is its name (the creatures cheat names it), "Not here now; may appear later",
  "Not in your creature book yet" (a new game's book is empty) and "(creature #0 in area 12)"; never "Creature".
- `st_automap_test` also runs the cheats' tests (`port/automap/tests/test_markers.c`, M6): with no cheat nothing extra
  (no ids, hints, links or "Hides"), a hinted marker only flagged; each flag shows its own and nothing else: secrets
  link a group gate to the two members of its group (a door and a gate) and give a door of another group its group,
  items show the hidden item and what its gate hides, hints the hint on its entry only and not in another area, ids
  each entry; a creature with a hint is shown with the hints cheat alone, its drop with the items cheat; an object a
  script took out only with secrets, faint; area 28's door #1 "Opened by a scripted event"; area 27's block 38 a
  secret marker in the block's middle, none elsewhere or for an unused record.
- `st_automap_test` also runs the guide's tests (`port/automap/tests/test_guide.c`): the shipped table is well formed
  (areas, tables, entries, none twice, each found); a hints file's hints are found by area, table and entry, with
  `\n` as a break, comments and blank lines skipped and four bad lines (a table that is not one, too short, an area
  or entry out of range) left out and reported; no file: -1; cleared: none.
- `automap_hover_ids` (native, 1280x720, `reveal,ids`): area 12's census as without cheats, and the door's label is
  "Door" and "(object #2 in area 12)". Picture in `test_automap/cheats`.
- `automap_hover_hint` (oracle, 800x600): the ids cheat from a settings file that has the hints cheat off
  (`tools/automap/cheat_settings.ini`), the hints cheat from the command line (it wins), and a hint for area 12's
  object #2 from the test's hints file (`tools/automap/test_hints.txt`, not the shipped table): the door's label is
  "Door", the hint's two lines and its id. Picture in `test_automap/cheats/oracle`.
- `automap_menu_cheats` (native, 1280x960): the Map rows (`map`, now Interface), and the same scrolled to its end (`--ui-shot map:end@V`) with
  the cheat rows, two of them on from the command line.
- `st_automap_test` (`port/automap/tests/test_plan.c`) builds plans from synthetic collision parts. It checks:
  - a room: the floor, the walls on its edges, the open cells;
  - a ramp under each of the four quarter turns: its high end where the turn puts it;
  - two blocks one above the other: two layers, 4096 + 256 apart, each with its block, and the `y_offset` step;
  - a water surface over part of a floor;
  - a stair riser that is not a wall;
  - a bridge over lava (`test_bridge`): the lava under it covered, the lava beside it exposed; a walkway 3000 over it
    and a lava ledge over it cover nothing;
  - the layout hash following a part swap;
  - bad input: no blocks, a part the file does not have, a short file.
- `automap_dump` (with the disc, `cmake/automap_dump.cmake`) teleports to area 12 and dumps every area. It
  checks:
  - all 36 areas have a plan and a picture;
  - each area's floor cells are within 5% of `tools/automap/expected_counts.tsv`;
  - the plan of area 12 built from memory matches the disc's, with the player on its floor;
  - the markers (M4): in every area off the disc, each marked object gives a marker, each way out names an area the
    game has (by its own name; area 40's passage to the missing area 39 is noted, not failed) and each key a door
    wants is an item with a name; area 12's objects from memory are entries the disc has, of the same kinds;
  - the way audit: every way out of an area has a way back from the area it leads to (the shops, left by their
    menu, aside). On the retail disc none is one-way.

  When the builder changes on purpose, look at the pictures, then write the new counts into the file.
- `st_automap_test` also runs the Tower view's tests (`port/automap/tests/test_tower.c`): the groups hold the 36
  areas once each (28 in the worlds, as the Triangle page lists them); the kill percent with the page's totals and
  rounding, and none for the areas it does not list (totals 255 and 0); a world named once one of its areas is
  visited; the explored share of a plan (open floors only, a wall not counted, a cell counted once); the ways between
  areas (once each, not to the area itself, at most the room there is).
- `automap_browse` (native, 1280x720, the reveal cheat): from area 12 the way into POISONOUS CAVERN (27) shows its
  title (the game's name) and its plan off the disc, with its markers; then area 12 built as a browsed area is built
  (`self`) and matches the live plan cell for cell (heights, kinds, walls, blocks: 0 differ) with no seen floor lost;
  then a browse and Back goes home. Pictures in `test_automap/browse`.
- `automap_browse_shop` (oracle, 800x600, no cheat): the shop beside area 12's arrival point (seen) shows its title
  only.
- `automap_tower` (oracle, 800x600, no cheat): the Tower view in area 12 names its neighbours "???" (not visited).
  `automap_tower_cheats` (native, every cheat): they are named, and a click on area 27's row opens its map.
- `automap_stairwell` (native, the reveal cheat, M7): area 0 (teleported) has a plan; its tabs show areas 40 and 41
  (plans off the disc), then area 0 again and its way into SOLITARY REGION (4); a level asked for past the top logs
  "(the top)". `automap_stairwell_tower` (every cheat): the Tower view's row of area 41 opens its map.
- `automap_hazard` (native, every cheat, M7): area 6 has one hazard marker, the mouse on it labels "Deadly drop", and
  object #14 (the owner's notes: scenery) has no marker.
- `st_automap_test` (secret lids, `test_lid`): a flat door that opens when examined is a lid, not one that stands
  up, opens by itself, by the script or by a group's switch; shut it has no marker without the `secrets` cheat, faint
  with it, "Lid / Open" once open; the item under it is shown only with the `items` cheat, "Under a lid", and as an
  ordinary item once the lid is open. `test_lid_cover`: shut, the slab and headstone are put down at the lid's
  height, wall-less, the walked bit kept, a cell outside the model untouched; undone exactly; shown with the
  secrets cheat, once opened, or when it is no lid; turned a quarter, its footprint turns too. `automap_dump` checks
  the census: area 4's #12 and #19 are the disc's only
  lids, and its item 4 is hidden under one.
- `st_automap_test` (the stair under the player, `test_stair`): mid-stair, the stair is found with the 2 cells of
  flat floor at each end and no further, wall cells included. It is still found while his height lags a step
  behind. There is no stair on either flat floor, on a lone step, or unseen (except with `all`). A long stair is
  followed 4096 up and down.
- `automap_secret_door` (oracle, reveal and ids, M7): area 11's secret doors (#0-#2) have no marker;
  `automap_secret_door_cheat` (with secrets): #1 is a faint "Secret door / Looks like a wall; not found yet".
- `st_automap_test` (M7): the notes (scenery skipped even with cheats; a secret door hidden, faint with secrets, a
  door once found or open; the shipped table well formed, with area 6's #14), the hazard markers
  (`test_hazards`), the fog's walked-through-a-gap test (`amap_fog_walked_near`), and the props (`test_props`: a
  gate of use radius 0 has no marker even with every cheat; one in reach, one that opens by itself or by the script,
  area 28's #26 and a group's member stay marked).
- `st_automap_test` (the gate tally): every kind 50 is a mechanism, its line by mode (`test_scenery_gates`,
  `test_mechanism`); a locked switch names its key and an unworked one with no group says nothing of others
  (`test_switch`); the hidden items (`test_hidden_items`): a chest's item resting off the disc not shown until the
  chest opens, a scripted one and one of no pick-up reach only with the cheat, the held items' table, area 27's coffin
  items until the key slot has its item, area 28's item 2 until object 26 opens; a locked chest's key only with the
  `items` or `hints` cheat (`test_chest`).
- `automap_dump` also checks (the gate tally): area 28's #47 a mechanism, area 6's #7 a locked one, area 3's #4 a
  switch and area 21's #2 a locked switch; areas 12, 27 and 28's item counts with and without the cheat, and five of
  the items only the cheat shows (area 27's coffin items, a chest's, area 28's item 2, area 21's held key).
- `automap_shot_native` and `automap_shot_oracle` take the full map and the minimap in area 12, at 1280x720 over
  the native renderer and at 800x600 over the oracle (the oracle's full map one level up, `--automap-level 1`).
- `automap_off`: without `--automap` no plan is built and the map never opens.
- `st_automap_test` also runs the area name's tests (`port/automap/tests/test_label.c`): with the font's widths (6
  texels a character), the sizes at 720 and 2160 lines, whole pixels where they fit and never under the least, the
  long names shortened (WATERY LABYRINTH AREA, LINGERING CURSE LAYER), cut on the smallest minimap with no space
  before the `.`, nothing without room.
- `automap_area_name` (native, 1280x720, the minimap in the bottom right corner, every status on): area 32's WATERY
  LABYRINTH AREA shows as WATERY LABYRINTH at 1.76 pixels a texel, 169 of the minimap's 173 pixels, under the status
  timers. `automap_area_name_4k`: the same at 3840x2160, 5 pixels a texel. `automap_area_name_entry`: no name in
  area 12 at vblank 330 (the title card shows), QUAKING CAVERN at 2 pixels a texel by vblank 700.
  `automap_area_name_off`: `--automap-area-name 0` draws none.
- `automap_keys` (events in `tools/kbm/automap_events.txt`, settings in `tools/kbm/automap_settings.ini`):
  - M opens the full map, and W held while it is open does not move the player;
  - PgDn and Escape go to the map: Escape closes it;
  - the controller's Y, bound to the map in the settings file, opens it, and B closes it;
  - F9 closes it.
- `state_automap` and `state_automap_keys`: save state round trips. The first run has the map open (its pictures,
  every cheat, the key events); the second loads its first state without the map and reaches the same second
  state. The map and its keys change nothing in the game.
- `menu_settings` also writes `automap`, `automap_minimap_corner`, `automap_fog_reach`, `automap_cheat_ids`,
  `automap_cheat_secrets`, `automap_trail` and `automap_trail_steps` as the F1 menu does.
- `state_automap` and the other state round trips compare states with `st_state_tool same`, which leaves out the
  `amap` section (a run with the map and one without hold the same game).
- The state comparison with PCSX-Redux (`tools/state-compare`, every schedule, `--port-only`) runs with
  `--automap --automap-cheats` and pictures of both views, with either renderer. It must match as without them.
