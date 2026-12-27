# Geometry fixes

| Setting | Command line | F1 menu | Default |
| --- | --- | --- | --- |
| `geometry_fixes` (settings.ini) | `--geometry-fixes 0\|1` | Graphics, "Geometry Fixes" | 0; the Modern preset turns it on |

Some of the game's models lack a face where it was not thought to be seen: the renderer draws no back faces, so there one
sees through them. With this on those faces are there, in the texture next to them. Elsewhere a corner is out of line with
the ones it should meet: it is drawn where it belongs; or a face has its texture's corners in the wrong order, stretching
it: they are put in order. Mostly it is the picture only. The one exception is a stair whose steps are evened out: what one
walks on there is moved with the picture. Native renderer, not the PS1 look (which has the game as it was, walking
included).

`game/render/st_render_fix.c` has the list: the part (of an area's level, or of a type of object), and faces between
vertices the part already has, vertices moved, or texture corners. They are put into the copy of the part the renderer is
given (`st_render_world.c`, `st_render_model.c`); the models in the game's memory are not touched. A fix can be for one
block's copy of a part alone (the renderer keeps a mesh of its own for it). Where it moves a floor, the block's collision
is moved too: the block is given a copy of its collision part, with those vertices moved, in a part slot the area leaves
empty (255 down), the copy's vertices past the collision file's end in its buffer. Whether a block has its copy is in its
own record, so turning the setting off, a load or a quick load leaves nothing behind (`st_render_fix_floors`, once a frame). A
door swaps its two blocks' parts (its shut and open make): a copy's slot that went over to the other block is given
back as the fix's part there, and the renderer draws a slot as its fix's part. The automap reads a slot in a door's run as
its fix's part too, to tell the door open from shut (`map_records`, game/st_automap.c).

| Where | What |
| --- | --- |
| Solitary Region (4), the two graves that open (object type 28: 12, 19) | No underside. Under 12 is the way down, whose room is also reached from the Cursed Region (door 35) |
| Solitary Region (4), the altar (parts 15, 16) | The underside of the top where it stands out over the box, and the upper edge of the sunk front panel |
| Sunken River Area (21), the ceiling over the two stairs (parts 50, 53) | Its ridge's corners lay off the grid, past the halls' at the foot: they are put on it |
| False Eye Area (2), the stairs down (blocks 36, 37, 38; parts 8, 8, 9) | Twelve step fronts 256 high between floors only eleven apart: the top step was level with the room, its front standing out of the floor, and the collision had the upper pieces a step lower than drawn (one sank into each step, and two steps were one where they meet the lower piece). Evened out to twelve steps of 234.67, picture and collision, the handrail running down with them |
| False Eye Area (2), the skirting beside the steps of both stairs (parts 8, 9, 21) | On the left, the triangle beside each step had its texture stretched across it (the corners in another order than the right's): mirrored from the right |
| Lingering Curse Layer (14), the walkways' railings (parts 10, 11, 42, 53) | Some sides took a column too few of the bars' texture (a pixel off the other side and the next panel), and some stopped short of its bottom rows, the rail along the walkway's edge: laid on as the others |
| False Eye Area (2), the other stairs down (block 134, part 21; the hall before them, block 136, parts 22 and 27) | Drawn in even steps, but the collision had each step a step lower and its edges 256 further on, and a step down in the hall where none is drawn: one sank into the steps, and two were one where part 21 meets part 9. The collision put where the steps are drawn |
