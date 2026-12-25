# Mods

A mod is a folder in `mods` in the data folder (beside `settings.ini`; `--mods DIR` names another folder, `--mods none`
turns mods off). It changes the game as it starts; the disc image itself is never written to.

```
mods/
  maid/
    mod.json
    files/CHR1/M17.T/0005.delta
    files/CHR1/M17.T/0006.bin
```

Folders whose name starts with `.` or `_` are passed over.

A mod to share is one file, `maid.stmod`: a zip of its folder, which Verdot's Make Mod writes. To install one, drop it on
the game's window or put it in `mods`; the next start checks it, unpacks it and moves the file to `mods/.installed`. An
update takes the place of the mod of the same folder name; the one before is kept as `mods/.old-maid` until the next
update. A package that is damaged, for another game, or has a file that would leave its folder is not installed, and the
log says why.

Mods listed on [verdite.org](https://verdite.org/mods/zeptar/) install from their page: Install there opens Zeptar's
launcher ([LAUNCHER.md](LAUNCHER.md), Mods from verdite.org). To list one: https://verdite.org/mods/add/.

## mod.json

| Key | Meaning |
| --- | --- |
| `game` | `"zeptar"`, always. A mod that says another game, or none, is left out |
| `name`, `version`, `author`, `description` | shown to the player |
| `script` | the whole mod's script, in its folder: `scripts/main.gd` ([Scripts](#scripts)) |
| `needs` | folder names of mods that must be on too; they are applied first |
| `after` | folder names of mods applied first when they are on |

Mods are applied in the order of their folder names, except where `needs` and `after` say otherwise. When two mods
change the same file, the one applied later is used, and the log says so.

A mod is on until the player turns it off. One with code in it is off until the player turns it on. The choices are kept in
`mods.json` in the data folder and take effect at the next start.

### Settings and keys

```json
"settings": [
  {"key": "loud", "label": "Loud", "help": "...", "type": "toggle", "default": 1},
  {"key": "size", "label": "Size", "type": "choice", "choices": ["Small", "Large"], "default": 0},
  {"key": "speed", "label": "Speed", "type": "number", "min": 1, "max": 8, "step": 1, "default": 2}
],
"keys": [{"key": "open", "label": "Open the Journal", "default": "B, Pad y"}]
```

- **settings** are on the Mods page under the mod's name while it is on, and change at once. A toggle is 0 or 1, a choice its
  place in the list from 0, a number a whole one in its range. What the player changed is in `mods.json`, up to 64 a mod.
- **keys** are on Key Bindings under Mods, and kept in `settings.ini` as `mod.<mod>.<key>`, also while the mod is off. The
  default is written as there: up to two keys or mouse buttons and two controller buttons. 16 for all mods together. A press
  counts in play only; one that is also another action's does both.
- A `key` is letters, digits, `_` and `-`. An entry that cannot be used is left out, and the log says why.
- Scripts have `setting("speed")`, `set_setting`, `key_held("open")`, `key_bound("open")` and, for the whole mod's,
  `on_key_pressed(key)`. Native code has `setting`, `set_setting`, `key`, `key_held`, `key_bound` and `ZT_EVENT_KEY_PRESSED`.

## Files

Most of the game's data is in archives on the disc (`\ST\CHR1\M17.T`), each a list of numbered members.
`files/CHR1/M17.T/0005.bin` replaces member 5. The number after the last member adds one. The checksum the game expects at
the end of a member is worked out when the mod is applied.

A `.bin` is the whole member. **A member made by editing the game's own still has the game's data in it, so share it as a
`.delta`**, which holds only the differences and takes the rest from the player's disc:

```
zeptar --disc DISC --mod-changes CHR1/M17.T:5:model.bin:0005.delta
```

A `.delta` works only on the disc it was made from. It always applies to the disc's own member, not to another mod's.

## Areas and shared lists

`maps/017.json` changes what is in area 17: its creatures, objects and items, where they stand and what they are.
`shared.json` changes the lists every area shares. Only what differs is written, so several mods can change one area; where
two change the same field, the later mod's is used.

```json
{"format": 1, "area": 17,
 "changed": {"creatures": {"48": {"position": [312320, 262144, 257600], "facing": 3072}}},
 "removed": {"items": [3]},
 "added": {"creatures": [{"copy_of": 48, "position": [311800, 262144, 255000]}]}}
```

- The lists are `blocks`, `creature_types`, `creatures`, `objects` and `items` in an area, and `object_types` and
  `item_types` in `shared.json`. Their fields are in `port/area_file/area_file.cpp`, named as in the decompiled source.
- `position` is in the game's units: 4096 a cell, y downward, a floor 1600 under the player's eyes. The block a thing
  belongs to is worked out from it. A creature must stand on a part of the map.
- `facing` is in 4096ths of a turn.
- A new one is a copy of one in the same area as the disc has it (which may itself be removed), with the fields given
  changed. Without `copy_of` it is a plain one, and says at least its `type` (an item its `item`) and `position`. Beside
  the disc's there is room in an area for 192 creatures, 784 objects and 176 items lying about.
- `"id": "guard"` gives an added creature, object or item a name of its own (any text), by which scripts find it
  (`game.object("my-mod/gate")`) and saves remember what became of it: that it is dead, open, unlocked or taken away. Without one
  they go by its place among those the mod adds there: a later version of the mod should then add new ones after the old.
- What cannot be done is left out, with the reason in the log and on the Mods page.

The game has rules of its own that still hold: a creature appears only when the player is over 4096 units from its place,
and only while the player is in the part of the map it lives in. The disc's rule that only so many are in play at once does not
hold for added ones. Killed ones count as kills. A thing whose `params` name another of the
area's by number (a gate that hides an item) can name one of the disc's. And an item of equipment (numbered under 266, or a copy of
one) that the disc put somewhere or a creature drops is not there once the player has had one like it; one a mod puts somewhere
lies there until it is picked up.

`modding/examples/new_places` is a mod with a gate that opens when three things have been taken.

### New items

A mod's own items have names, not numbers. All the mods that are on may have 3776 together. `modding/examples/new_items`
is a mod with three of them.

```json
{"format": 1,
 "new": {"item_types": {
   "moon_blade": {"copy_of": 3, "weight": 5, "name": "Moon Blade", "description": "Forged under a new moon."},
   "sun_blade": {"copy_of": "moon_blade", "name": "Sun Blade", "behaviour": "scripts/sun.gd"},
   "quiet_band": {"copy_of": 196, "name": "Quiet Band", "spells": [0, 3]}}}}
```

- `copy_of` is an item of the disc, one named before it, or another mod's (`"other-mod/moon_blade"`; say in `mod.json` that the
  mod `needs` it). The new one is like it in all that is not said: its fields, texts, pictures, model and what it does when used.
- A name is small letters, digits and `_`, beginning with a letter. It can be written wherever an item's number can: an item in
  `maps/017.json` (`"item": "moon_blade"`), a creature's `drop_items`, `changed`, `names`, and in scripts
  (`game.give("my-mod/moon_blade")`, `game.item_number`, `game.item_key`).
- The numbers are given at each start, from 320 on, in the order of the mods. The log says which. Saves hold the names: an item
  is there again whatever mods were added since, and one whose mod is off is kept in the save until the mod is on again.
- Its own model and pictures are files in `items/moon_blade/`, each of which may be missing (the item it is like has one):

| File | Is |
| --- | --- |
| `model.bin`, `model.tim` | the model on the ground and its picture (Models, below) |
| `held.bin`, `held.tim` | the mesh in the hand |
| `icon.tim` | in the bag: 56 by 28 pixels (all of these are 16-bit, 0 see-through) |
| `icon_wide.tim` | on the equipment information page: 292 by 124 |
| `icon_small.tim` | in the use and shop lists: 24 by 24 |
| `icon_large.tim` | on the equip page: 128 by 128 |
| `slot.tim` | worn, on the equipment information page: as the disc's of that kind (`COM/EQUIP.T`) |

- An area has room for 16 kinds of the disc's items; new ones with a model do not count, up to 224 different pictures, and where a
  mod changes a map the disc's do not either while there is room.

### New kinds of creature

They have names too, and any area can have them: up to 48 in one area, beside its own 16. `modding/examples/new_creatures` is a
mod with three.

```json
{"format": 1,
 "new": {"creature_types": {
   "pale_spider": {"copy_of": 0, "from_area": 1, "name": "Pale Spider", "max_hp": 40},
   "brood_mother": {"copy_of": "pale_spider", "max_hp": 400, "behaviour": "scripts/mother.gd"}}}}
```

and in `maps/000.json`:

```json
{"format": 1, "area": 0,
 "added": {"creatures": [{"type": "pale_spider", "id": "first_spider", "position": [275500, 270332, 258048], "spawn_chance": 100}]}}
```

- `copy_of` is a kind's number in the area `from_area`, or a new one named before it, or another mod's
  (`"other-mod/pale_spider"`). It has that one's model, textures, sounds and what it can do.
- The name stands wherever a creature's `type` can. A disc's creature can be made one: `"changed": {"creatures": {"5": {"type":
  "pale_spider"}}}`.
- `name` is what scripts read (`creature.name`). The creature book goes by the field `kind`, and shows the one it is a copy of, unless
  the new kind has a page of its own (A page in the creature book, below).
- Its own files are in `creatures/pale_spider/`, each of which may be missing: `model.bin`, `model.tim` (Models, below) and
  `sounds.bin` (a sound bank as the disc's, the third of a creature's five members).
- In scripts `creature.id` is `"my-mod/first_spider"`, `creature.type_key` `"my-mod/pale_spider"`, and
  `game.spawn("my-mod/first_spider")` brings one into play, also one that is dead.
  `game.spawn("my-mod/first_spider", player.position + player.forward() * 4.0)` brings it there, facing the player: a creature that calls
  for help. It then may walk through all of the area; the next time it comes where it belongs.
  `modding/examples/restless` has what the player kills rise once more behind them.
- One whose `spawn_chance` is 100 stands there as the player comes into the area, near the entrance too. Any other comes, as the disc's do,
  only while the player is 4 metres away or more.
- Some areas have rules of their own for their creatures (in area 17 none is seen until an item is used), which hold for new
  ones as well; and some kinds have an order that is code of the area they are from, which does nothing elsewhere.
- Sounds: the game has room for those of four kinds at a time, so more kinds near each other load them again and again.

#### A page in the creature book

```json
"pale_spider": {"copy_of": 0, "from_area": 1, "name": "Pale Spider", "max_hp": 40,
                "book": {"text": "IT LEFT THE DARK SO LONG\nAGO THAT IT HAS FORGOTTEN\nTHE COLOUR OF ITS KIN.", "weight_kg": 4}}
```

- A kind with a `"book"`, even an empty one, has a page after the disc's 151 once the player has seen one. The kind it is a copy of is then
  not marked as seen. There is room for 256 such kinds. A save keeps the pages by name.
- What it does not say is its like's: `text` (6 lines of 25 letters, in the menus' letters), `type` (`demon king`, `demon`, `bug`, `gel`,
  `plant`, `battle demon`, `earth elemental`, `fire elemental`, `undead`, `water elemental`, `beast`, `shadow`, `high demon`,
  `unknown`), `hp` (or else its `max_hp`), `soul_points`, `height_mm`, `weight_kg`, `weapon_attack`, `magic_attack`, `weapon_defense`,
  `magic_defense`, `abilities` (three at most of `laugh`, `scream`, `hurl rock`, `mp drain`, `warp`, `curse`, `darkness`, `drain`) and
  `attributes` (14 numbers up to 99, as the page lists them). They are what the book says; they change nothing about the creature.
- `creatures/pale_spider/book.png` is its picture, best a square one. A kind that is a copy of a new one has that one's page and picture.
- In scripts `game.has_met("my-mod/pale_spider")`, and with a number the same of the disc's.

### Free numbers and names

Kinds of creature and items could be added before they had names, at a number that is free. That still works. Saves hold these
numbers: keep them once a mod is out.

```json
{"format": 1,
 "changed": {"item_types": {"70": {"copy_of": 3, "weight": 5}}},
 "names": {"items": {"70": "Moon Blade"}, "descriptions": {"284": "Heals a little."}, "creatures": {"140": "Marsh Imp"}}}
```

- `copy_of` in a record of `item_types`, `object_types` or `creature_types` makes it a copy of another as the disc has it, with
  the fields given changed.
- Free items: 70, 267, 271, 281, 282, 283, 289, 306 to 309 (BLANK in the menus).
- `"from_area": 1` beside it in `creature_types` takes a kind of creature from another area, with its model, textures, sounds and
  what it can do. The disc's 16 numbers are meant; those without a model in the editor are free.
- `names` is in `shared.json`: `items` by number (28 letters), `descriptions` of items from 268 on (`\n` begins a line of 40),
  `creatures` by their `kind` (24), `areas` by number for the map and the menus (24; the title shown on entering is a picture).
  The game's fonts have capitals, digits and `'()`; the menus' small one has `.,?!+-*/#&:;<>"[]=~` as well.

### Magic

```json
{"format": 1,
 "changed": {"magic": {"3": {"mp_cost": 12, "element_damage": [0, 30, 0, 0, 0, 0]}}, "item_types": {"196": {"spells": [0, 3]}}},
 "names": {"magic": {"3": "Ice Needles"}}}
```

- `magic` in `shared.json` has the magic points a spell takes and its damage: three kinds as a weapon's (slash, smash, pierce) and
  six elements (fire, cold, poison, acid, holy, dark). 0 to 17 are the player's; those with a name are 0, 1, 3, 4 and so on to 16.
  44 to 47 are the shots of bows, and from 48 on the magic creatures attack with.
- `spells` of a ring (items 196 to 231) is the magic it lets the player choose.
- How a spell flies is in the game's code. A script can do more when it is cast or hits (`ZeptarMagicBehavior`).

### New magic

The player's magic of a mod's own, by name as items are. All the mods that are on may have 256 together.
`modding/examples/new_magic` is a mod with three and a ring that gives them.

```json
{"format": 1,
 "new": {
   "magic": {
     "frost": {"copy_of": 1, "mp_cost": 6, "tint": "#4090ff", "name": "Frost", "description": "Cold as the deep.",
               "behaviour": "scripts/frost.gd"},
     "rime": {"copy_of": "frost", "mp_cost": 1, "name": "Rime"}},
   "item_types": {
     "ring_of_frost": {"copy_of": 196, "name": "Ring of Frost", "spells": [0, "frost", "rime"]}}}}
```

- `copy_of` is one of the player's that has a name in the game (0, 1, 3, 4 and so on to 16), one named before it, or another
  mod's. The new one flies and strikes as that does; its cost, damage, texts, pictures, model and sounds can be its own.
- `"glow": false` leaves out the light the game draws around what flies.
- `tint` gives its pictures shades of one colour, by how light each dot was.
- `spells` of a ring takes numbers and names, 12 at most; a ring of the disc's can be given new ones under `changed`.
- Its own files are in `magic/frost/`, each of which may be missing (the magic it is like has one). They are as the disc's:

| File | Is |
| --- | --- |
| `shot.bin`, `shot.tim` | what flies, a model of the mod's own with its picture (Models, below); the glow and what comes of a hit stay |
| `model.bin`, `model.tim` | all its models as the disc's file has them, and their pictures (at the places in video memory a hand's magic has; one file, one after another) |
| `sounds.bin` | its sounds |
| `words.tim` | its picture on the equip page: 256 by 50, 16 colours |
| `icon.tim` | its square on the equipment information page: 48 by 24, 16-bit |

- In scripts: `game.magic_number("my-mod/frost")`, `game.magic_key`, `game.magic_name`, `player.right_magic`, `player.left_magic`.
- Saves hold the name of the magic in each hand. Without the mod the hand is empty; it is back when the mod is on again.

How it flies can be a mod's own too. Its script is told of each shot that leaves the hand, and of each frame it flies:

```gdscript
extends ZeptarMagicBehavior

func on_shot(shot: ZeptarShot) -> void:
	shot.velocity *= 0.5
	shot.size = 2.0
	shot.split(shot.velocity.rotated(Vector3.UP, 0.3))  # another one like it

func on_flight(shot: ZeptarShot, seconds: float) -> void:
	shot.velocity = shot.velocity.rotated(Vector3.UP, seconds)
```

- A shot has `position`, `velocity` (metres a second, 40 at most), `size` (1 as its model is made; how wide it strikes goes with it),
  `seconds_left`, `is_flying()`, `split()` and `end()`. The game finds what it strikes, and does to it what the magic does.
- `on_magic_shot(shot)` of a mod's own script is told of every shot of the player's, the disc's magic and bows too.
- Some of the disc's magics steer their shots themselves (they hunt or fall): a script and they both pull then. `copy_of` 0 flies straight on.
- `modding/examples/wild_magic` has one that hunts, an arrow with a model of its own, one that bursts into six and one that whirls. How it works: `game/st_shots.h`.

Magic can also be only seen: `game.show_magic("my-mod/frost", place, direction)` lets one go at a place. It strikes walls and hurts nobody. One of
the player's hands must hold that magic, as the game has only the models of those two loaded; it answers false otherwise.

### An area's own events

What happens in the disc's areas (a scene, a door that opens later, a creature that waits) is code of their own. A mod switches
parts of it off in `maps/017.json`, and its scripts can do something else instead:

```json
{"format": 1, "area": 17, "events_off": ["arrival", "frame"]}
```

| Part | Runs |
| --- | --- |
| `arrival` | once on entering: sets the area up as the story has it |
| `frame` | every frame: the scenes, and what moves by itself |
| `examine` | when the player examines something |
| `items` | when an item is picked up or used there |
| `objects` | for kinds of object only this area has |
| `death` | when the player dies there |
| `creatures` | rules of its own for creatures; without them they do as in any area |

Doors, shops and warps that all areas have are not among them. Some scenes are needed to go on with the story: try what comes after.

### The map

An area's map is up to 512 blocks, each 4096 units wide and deep. A mod can take out, move, turn and add them, in the disc's areas too:

```json
{"format": 1, "area": 17,
 "removed": {"blocks": [134]},
 "changed": {"blocks": {"120": {"turn": 3}}},
 "added": {"blocks": [{"copy_of": 46, "position": [319488, 262144, 253952], "turn": 3},
                      {"copy_of": 12, "from_area": 10, "position": [319488, 262144, 249856]}]},
 "pieces": [{"files": "pieces/hall", "position": [319488, 262144, 196608]}]}
```

- `position` is the middle of the block's floor. It goes to the nearest whole cell (4096 units), its height to steps of 128. `turn` is in quarters.
- A new block is a copy of one of the area's, or, with `from_area`, of another of the disc's areas. Its shape and pictures come with
  it from the player's own disc.
- `pieces` are maps of the mod's own: a folder in the mod with the four files of one, as a new area has ("New areas"), put with its middle
  at `position`. Verdot makes them from glTF files.
- The game works out what is walked on and seen from where a block now is. Where there would be more than 271 points to walk on round one
  place, a block is left out, with a line in the log; where more than 250 blocks would be seen, the furthest are not.
- An area has room for 256 shapes, 512 KB drawn and 128 KB walked on. The pictures lie in the port's own memory and take none of the area's.
- What stood on a block that is gone gets the nearest block under it. A creature with none is taken away.
- Of several mods that change one area's blocks, all the changes are made.
- An area of the mod's own needs no map files: without them it is empty, and all of its map can be such blocks and pieces.

`modding/examples/new_rooms` is a door in a wall of area 17 and a room behind it.

### Light

`lighting` in the file of any area, the disc's or a mod's own, says how much there is of the light it has:

```json
{"format": 1, "area": 17,
 "lighting": {"light_percent": [60, 80, 200], "sight_percent": 60, "places": [
    {"position": [312000, 262144, 256900], "reach": 1500, "fade": 2500, "light_percent": [400, 100, 40]}]}}
```

- `light_percent` is the red, green and blue, 0 to 400 each; `sight_percent` how far one sees before the dark, 25 to 400.
- `places` have a light of their own, 256 at most: all of it while the player is within `reach`, and less over `fade` beyond (as far as
  `reach` without it). A place changes only what it says, and where two meet the later one counts more. The whole view is lit by where the
  player is, so a place is a room or a stretch of a passage, not a lamp seen from afar.
- Where several mods light one area, the last mod's is used.

### New areas

A mod adds areas by name, 152 of them for all the mods that are on together. Each has a folder; Verdot makes the files in it from a
glTF file (its `docs/zeptar/new-areas.md`):

```
areas/sunken_hall/area.json
                  blocks.bin  drawn.bin  walked.bin  pictures.bin    the map
                  title.bin                                          the picture shown as the player comes in
                  sounds.bin  music.bin                              in place of the disc's
```

```json
{"format": 1,
 "new_area": {"name": "SUNKEN HALL", "light": "cave", "sounds": 17, "music": 17,
              "start": {"position": [262144, 262144, 262144], "heading": 0}},
 "added": {"items": [{"id": "key", "item": 266, "position": [262144, 262144, 264192]}]}}
```

- Its name in scripts, in `--teleport-to` and for other mods is `my-mod/sunken_hall`: `game.enter("my-mod/sunken_hall")` brings the
  player to its `start`, `game.warp("my-mod/sunken_hall", place, heading)` anywhere in it. A name is of small letters, digits and `_`.
- `name` is what players see, up to 24 capitals, digits, spaces and ' ( ). Without it, it is the folder's.
- The game gives it a number at every start, which is another when other mods are on: `game.area_number(name)` and
  `game.area_key(number)`. Saves keep the name, with what was taken, opened, killed and seen of the map there. A save made in an
  area that is not there any more goes on at the last save point.
- The four files of the map go together. They are checked before the game sees them; an area whose map is damaged is left out. Without
  any, its map is what "The map" above puts there.
- `light` is `tower`, `cave` or `fire`; `sounds` and `music` are the areas of the disc they are taken from.
- `light_percent` and `sight_percent` may stand here too; `lighting` ("Light", above) has them and more.
- The picture shown as the player comes in is 256 by 256 pixels, 16 colours, added to the scene. Verdot makes it from `title_file`.
- `start` is where the player's feet are on coming in.
- Such an area begins with nothing in it: fill it with `added` as above. Creatures are of the mod's own kinds ("New kinds of
  creature").
- The other files the game wants (lists, code, sounds) come from the player's own disc or are made empty. What happens in the
  area is for the mod's scripts.
- The program has room for 512 KB of the drawn model and 128 KB of the one walked on.
- `modding/examples/new_areas` is a mod with one, and warps there and back.

#### Ways between areas

An object that is a warp (of kinds 1 to 3, entered with the event button, or any whose object kind's `kind` is 237, or 239, which
takes who walks in) says where it leads:

```json
"added": {"objects": [
  {"type": 1, "id": "way_in", "position": [254000, 265728, 258048],
   "leads_to": {"area": "sunken_hall", "position": [262144, 262144, 262144], "heading": 1024}}]}
```

- `area` is one of the mod's own by its name, another mod's as `other-mod/hall`, or a number of the disc's.
- `position` is where the feet come to stand; without it, it is the `start` of an area that has one. The game keeps it in steps of 128
  units, and `heading` in quarter turns (0, 1024, 2048, 3072).
- The disc's own warps can be led elsewhere the same way, in `changed`.

An area can also have one of the numbers the disc has none for: 7, 16, 19, 22, 29, 31, 34, 35, 36 and 39. Then it is `maps/007.json`
with `"area": 7`, its name is in `"names": {"areas": {"7": "SUNKEN HALL"}}`, and its files are the members `0070` (title), `0071`, `0074`,
`0075` and `0076` of `files/COM/FDAT.T`. Two mods with the same number are in each other's way, so use a name for a new one.

### The beginning of the game

`new_game.json` says where a new game begins, and as whom. All of it may be left out but `format`; what is not said is as in the
game. `modding/examples/new_beginning` is an example. Where several mods have one, the last mod's is used.

```json
{"format": 1,
 "area": "sunken_hall", "position": [316720, 262144, 256900], "heading": 1156,
 "attributes": {"strength": 40, "particle": 80},
 "items": {"moon_blade": 1, "268": 2, "266": 20},
 "worn": ["moon_blade", 196], "magic": ["frost"],
 "flags": [14]}
```

- An area of the mod's that has a `start` needs no `position`. Verdot's Begin Here writes the place under the editor's view.
- `attributes` are without what is worn: strength, speed, defense, balance, slash, smash, pierce, spirit, focus, harmony, purity,
  particle, melting and soul, 50 each in the game. The most HP and MP follow from them.
- With `items` or `worn` the player has those alone, not the game's short sword. Each of `worn` is put where its kind goes; the
  second weapon or shield is the one in reserve. `magic` is the right hand's, then the left's: the ring there should give it.
- `flags` are the story flags that are set (`game.flag`).

### The title

`title.json` says what is seen and heard before the game begins, and what of the game's own around it is left out:

```json
{"format": 1, "picture": "title.png", "music": "music/title.ogg", "loudness": 80, "skip": ["logos", "opening", "ending"]}
```

- `picture`: a PNG of any size, shown as 320 by 240 pixels of 15-bit colour. What is wider or taller than 4:3 is cut off at the edges. The
  words Push Start and the menu are the game's, over its lower half.
- `music`: an `.ogg` or `.wav`, over and over while the title is shown ([Sounds](#sounds-and-music-of-a-mods-own)); `loudness` in percent.
- `skip`: `logos` are the movies before the title, `opening` the text after New Game, `ending` the movie and the names at the end.
- Where several mods have one, the last mod's is used.

`game.play_ending()`, or the step `the_end` in a story, ends the game: the game asks whether to save, then comes its ending, then the title.
`game.return_to_title()` (`"ending": false`) goes to the title at once, and what was not saved is lost.

### A game of its own

A mod can leave nothing of the game's own story: its title (`title.json`), where a new game begins and as whom (`new_game.json`), areas
nobody has seen, with ways between them (`areas/`), people, creatures, items and magic of its own (`shared.json`), what they say, want and
do (`story.json`, or scripts), its music, and an end (`the_end`). `modding/examples/whole_game` is a small one, played through in a few
minutes and without any code: copy it and change it piece by piece.

What still is the game's: its menus and their pictures, the ways the player moves and fights, what armour and weapons there can be (each is
a copy of one of the disc's, with other numbers, looks and scripts), and the shapes of its magic (its colour and its flight can be the mod's).

### Models

Verdot makes the game's models from glTF files (Drawn With, of a kind of item, object or creature, or of a new magic) and writes them to `files`: an
item's are members `model * 2` and the one after of `COM/ITEM.T`, an object's `type * 3` and the second after of `COM/MO.T`, a
creature's `type * 5` and the one after of its area's `CHR1/M17.T`. The game's side of it:

- A number the archive does not have yet is made, with the ones before it empty. A mod's own file is used over a borrowed
  creature's.
- The disc's textures leave no room in the PlayStation's video memory, so the port has as much again for mods. A picture file
  (TIM) of 256 colours whose palette and pixels both say they lie at (0, 512) is given a place there at the start, and its
  model's faces, which count from the picture's corner, are pointed at it (`port/mods/added_textures.hpp`). There is room for
  about 48 pictures of 128 by 128, or 224 of 128 by 32 as most items have, for all the mods that are on together. The same
  picture twice takes one place.
- An item is one mesh of up to 2048 points with a picture of up to 128 by 128 pixels. Free model numbers: 35, 73, 74,
  76, 80, 90 to 92, 98, 115 to 119, 121 to 126.
- An object is the same, and can have poses. Free kinds: 87, 104, 124, 125, 176, 223 to 299.
- What a new magic lets fly is `magic/frost/shot.bin`, a model of one part, and `shot.tim`, its picture (`port/mods/shot_model.hpp`).
  In the glTF file (Drawn With, of a new magic) its front is -Z and its middle is at the origin. About 7 KB. It is drawn as light, as
  the disc's are: black is not seen, and what is behind shines through. It points to where it flies; one like BLAZE, SLAYER,
  BUBBLE SHOWER or UNHOLY SPIRITS spins as those do, one like ICE SABRE rolls.
- A mod's own mesh in the hand is `held/0070.bin` (a model of one part) and `held/0070.tim` (its picture), by the item's number:
  it takes the place of the weapon in the game's model of the hand (`port/mods/held_weapon.hpp`), so the arm, the swing and
  the sounds stay. In the glTF file (Held With) the grip is at the origin, the blade points up, its edge or an axe's head to
  +X, a shield's front to +Z. About 10 KB, some 200 triangles. The four heaviest weapons (hand models 31 to 34) have the
  arms in the same mesh and cannot be changed this way.
- A weapon or shield in the hand is another model, which the game finds by the item's `model`. An item given another `model`
  keeps the one it had (or that of its `copy_of`); `"held_model": 12` takes another (weapons 0 to 34, shields 36 to 54).
- A creature is one mesh with poses the game blends between, and a picture of up to 256 by 128 pixels (`vram_tag_count` 1). All
  the models in view share 3 MB: keep one under 128 KB.
- 1000 units are a metre, a creature stands on its origin and looks along glTF's +Z.
- What it does names its animation by number (0 to 13 in the disc's own). A glTF animation called `3 Walk` is number 3; those
  with no number take the ones left, in order; a missing number stands still.
- An item's `icon` is its number in `COM/ICON.T`: pictures (TIM, 16-bit, 0 see-through) of 56 by 28 pixels at the number, 292
  by 124 at 200 more, 24 by 24 at 400 more and 128 by 128 at 600 more. Verdot makes all four from one file (Menu Picture).
  Free: 79, 88, 120, 129, 130, 138, 139, 142 to 144, 150 to 159, 165, 166, 191 to 193.
- `model_file` and `icon_file` in a record are Verdot's own notes of the files; the game passes over them.

## A story without code

`story.json` in a mod says what happens in the game: who speaks and what the player can answer, what is given, opened or changed,
what a shop has, and what a creature does with its time. There is no code in it, so the mod is on without being asked about.
`modding/examples/new_story` is one with an old smith; in Verdot it is Story, in the Mod tab.

```json
{"format": 1,
 "events": [
   {"when": "creature_used", "creature": "smith", "if": [{"is": "has", "item": "hammer"}], "do": [
      {"do": "say", "text": "My hammer!"}, {"do": "take", "item": "hammer"}, {"do": "mark", "name": "friend"}]},
   {"when": "creature_used", "creature": "smith", "do": [
      {"do": "ask", "text": "I had a hammer.", "choices": [
        {"text": "I will look for it", "do": [{"do": "say", "text": "Look by the stairs."}]},
        {"text": "Find it yourself"}]}]}],
 "steps": {"trade": [{"do": "shop", "shop": "smithy"}]},
 "shops": {"smithy": {"title": "The Old Smith", "sells": [{"item": 284, "price": 5}, {"item": 3, "price": 25, "stock": 1}]}},
 "people": [{"creature": "smith", "does": "stand", "fights": "when_hurt"}]}
```

- Things are the game's by number, or the mod's by name (`"smith"`; another mod's is `"other-mod/smith"`). A creature may be named
  by its `id` or by its kind's name. Places are in the game's units, as in the mod's other files.
- What is wrong with the file is said in the log, and only that part is left out. With `--watch-scripts` it is read again when it changes.

**Events** (`when`). Each may have `area` (only there), `once`, `if` (conditions, which must all hold) and `id` (what a save knows a
`once` by; without one it is the event's place in the list).

| `when` | Fields | |
| --- | --- | --- |
| `game_begun` | | the first moment of a new game |
| `area_entered` | | |
| `came_near` | `position`, `reach` (2000) | the player is so near a place; again after going away |
| `creature_used`, `creature_killed` | `creature` | used: the player faces it and presses the key that opens doors. One lower than the player's eyes is only met looking down, so give the kind of someone who talks a `height` of 1600 or more |
| `object_used` | `object` | |
| `item_used` | `item`, `used_up` (false) | |
| `item_picked_up` | `item` | |
| `put_on` | `item` | worn, or taken in hand; not told at a load |
| `key_pressed` | `key` | one of the mod's `keys` |

Of the events that are about using something or a key, only the first whose conditions hold happens: put what someone says later
under what they say first. Of the others, all happen.

**Steps** (`do`), done one after another. A `creature` or `object` left out is the one the event is about.

| `do` | Fields |
| --- | --- |
| `say` | `text`, `title` (who speaks, or the area) |
| `ask` | `text`, `title`, `choices`: each `text`, `if`, `do` |
| `notice`; `show_text` | `text`; `name`, `text` ("" takes it away), `across` (0.5), `down` (0.15) |
| `picture`; `hud` | `name`, `file` ("" takes it away), `across` (0.5), `down` (0.5), `height` (0.2); `shown` (true): the game's own |
| `give`, `take` | `item`, `count` (1) |
| `mark`; `add` | `name`, `to` (1); `name`, `by` (1): a number of the story's own, kept in the save. `{name}` in a text shows it |
| `flag` | `flag` (the game's own, 0 to 31), `on` |
| `warp` | `area`, `position`, `heading`; without a position, the start of a mod's area |
| `sound`; `wait` | `sound`, `volume` (128); `seconds` |
| `open`, `remove` | `object` |
| `move` | `object`, `position`, `seconds`: the next step waits until it is there |
| `show` | `object`, `shown` |
| `spawn` | `creature`, `position`: where it comes, else where it belongs |
| `face_player`, `kill` | `creature` |
| `walk` | `creature`, `position`, `seconds` (10: it gives up) |
| `hurt`; `hurt_player`; `spend_mp` | `creature`, `by`; `by`; `by` |
| `pace` | `percent` (100): how fast the player walks, 200 at most, until the next `pace` or a load |
| `push` | `ahead`, `up`, metres a second: a dash or, upwards, a leap: 5 up is 0.8 metres high, 7 is 1.4 |
| `heal`; `raise` | `hp`, `mp`; `attribute` (`"strength"`), `by` |
| `equip`; `take_off` | `item`, one the player has |
| `afflict`; `cure` | `ailment`, `seconds` (60), `strength` (1; poison to 3, paralysis and torch to 2); `ailment`: `poison`, `paralysis`, `darkness`, `slowness`, `curse`, or a help: `torch`, `creatures_halted`, `fire_ward`, `poison_ward`, `attack_boost`, `light`, `acid_ward`, `unsealed` (magic in spite of what seals it) |
| `play` | `file`, `loudness` (100, percent), `position`, `reach` (20 metres): a sound of the mod's own; without a position it is heard everywhere |
| `play_music` | `file`, `loudness`, `fade` (2, seconds): the mod's own music until the next `play_music`, over areas and saves; without a file, back to what `music` says |
| `quest`; `journal` | `quest`, `stage`: brings a quest to a stage, once, and says so; nothing: shows what there is to do, and what is done |
| `shop`; `run` | `shop`; `steps`, both by name |
| `if` | `if`, `then`, `else` |
| `stop` | the event ends |

**Conditions** (`is`): `marked` (`name`, `at_least` 1), `has` (`item`, `count`), `wears` (`item`), `flag`, `in_area` (`area`), `alive`
(`creature`), `quest` (`quest`, `stage`: it has come to it; without a stage, it is begun and not over), `setting` (`setting`, `value`), `attribute` (`attribute`, `at_least`), `ailment` (`ailment`, `at_least` 1), `hp_below` (`percent`), `has_mp` (`at_least`), `on_ground`, `chance` (`percent`). Each may
say `"not": true`.

**Shops**: `title`, `text`, `pays_with` (266, cunes; any item), `sells` and `buys`: each `item`, `price`, `stock` (for the whole game; as many as
wanted without it), `if`.

**Quests**: `{"hammer": {"title", "stages"}}`, `stages` a list of `stage` (its name), `text` and `ends` (false). The journal shows the texts
of the stages a quest has come to; `"ends": true` puts it among those done. To open it with a key, give the mod one in `mod.json` and an
event `key_pressed` that does `journal`.

**Music**: a list of `area`, `if`, `file`, `loudness` (100) and `fade` (2): the first whose conditions hold is heard, over and over, and
fades into the next when that is another. `[{"area": "hall", "file": "music/hall.ogg"}]` is music for a mod's area.

**People** do something else than their kind does. Of the entries for one creature, the first whose conditions hold counts.

| Field | |
| --- | --- |
| `area` | only there |
| `does` | `stand` (it looks at the player who is near), `walk` along `path` (a list of places) and round again, `wander` within `reach` (4000), `follow` the player |
| `fights` | `never`, `when_hurt`, `when_near`: from then on it does as its kind does |
| `safe` | true: the player cannot hurt it |

The marks, what has happened once, what was sold and what quests have come to are `save.story` for the mod's scripts, which may read and change them. How it works:
`verdot/addons/verdot/zeptar/api/story_words.gd` has all of the above as tables, and `story.gd` does it, with what the stories of
every game Verdot makes mods for share, in `verdot/addons/verdot/story/`.

## Scripts

A mod's scripts are GDScript, run by Godot's own engine (`libverdot`, beside the program), which is loaded only when a mod
that is on has a `.gd` file or a `story.json`. Each script extends one of the classes in `verdot/addons/verdot/zeptar/api`:

| Given to | Where | Extends |
| --- | --- | --- |
| the whole mod | `script` in `mod.json` | `ZeptarModBehavior` |
| an item | `"behaviour": "scripts/sword.gd"` of an `item_types` record in `shared.json` | `ZeptarItemBehavior` |
| one of the player's magics | the same of a `magic` record in `shared.json` | `ZeptarMagicBehavior` |
| a kind of creature in an area, or one creature | the same of a `creature_types` or `creatures` record in `maps/017.json` | `ZeptarCreatureBehavior` |
| an object | the same of an `objects` record | `ZeptarObjectBehavior` |

```gdscript
extends ZeptarItemBehavior # a sword that heals a tenth of what it takes

func on_hit(hit: ZeptarHit) -> void:
	player.heal(hit.damage / 10)
```

- `game`, `player` and `save` are there in every behaviour. The classes' own comments say what each function does.
- `save` is the mod's own dictionary, kept in the save.
- Scripts share code with `preload("shared.gd")`; one that says `class_name` is refused, as those names are shared by every mod.
- The game waits while a script runs. One that runs for 2 seconds is stopped, and one with 5 errors is off until the next
  start. The log has every error, with its line.
- What a script does itself does not call scripts again (`creature.hurt` calls no `on_hurt`); deaths and creatures coming
  are told at the next frame whoever caused them.
- With `--watch-scripts` a script changed on disk is loaded again while the game runs, `save` kept.
- `--invincible` keeps the player from being hurt, for trying an area out.

A mod's code can do what any program can: turn on only mods from people you trust.

How it works: `port/include/port/scripts.h` is the interface, `port/scripts/` runs Godot on a thread of its own while the
game waits, and `game/st_scripts.c` tells what happens and has the functions scripts call. `tools/scripts_test/run.py`
(the `mods_scripts` test) runs mods that use them.

### How the player moves

```gdscript
func on_loaded() -> void:
	player.pace = 1.3                                      # a third faster than the game has it; 0 to 2

func on_key_pressed(key: String) -> void:
	if key == "leap" and player.on_ground:
		player.push(player.forward() * 4.0 + Vector3.UP * 7.0) # metres a second
```

- `pace` is walking alone, not turning. It is not in a save: set it in `on_loaded`. Weight and ailments slow the player as ever.
- `push` takes the place of what is left of the last one. On the ground it wears off (9 metres a second end after 1.8 metres), in the air it
  does not. Up, 5 is a leap of 0.8 metres and 7 one of 1.4. Walls and roofs stop the player as ever, and who falls far enough dies as ever.
- `modding/examples/light_feet` has a leap and a dash without code. How it works: `port/include/port/player_moves.h`.

### What the player wears, and what ails them

```gdscript
extends ZeptarItemBehavior # of an item of equipment ("behaviour" in shared.json)

func on_put_on() -> void:
	player.pace = 1.5

func on_taken_off() -> void:
	player.pace = 1.0
```

- `on_put_on` and `on_taken_off` are told of an item with a behaviour, worn or in hand; what lies in a reserve is not. After a load
  `on_put_on` is told again, after `on_loaded`. `is_worn` says how it is, for an `on_frame` that does something all the while. What is on and
  off again within one frame is not told. A mod's own script hears of every item in `on_equipped(slot, item, before)`.
- `player.equip(item)` puts on something the player has, by the equip screen's rules, or `player.equip(item, slot)`; `player.take_off(slot)`,
  `player.is_wearing(item)`. `player.hold_magic("my-mod/frost", ZeptarPlayer.Hand.LEFT)` takes any magic there is in a hand with a ring on.
  `player.launch(ZeptarPlayer.Hand.LEFT)` lets go what that hand holds for no MP: a sword that throws fire, an amulet that answers a blow.
- `player.afflict(ZeptarPlayer.Ailment.POISON, 20.0, 2)` for 20 seconds at strength 2, `player.cure`, `player.ailment` (its strength, 0
  none) and `player.ailment_seconds`. The helps are among them: torches, wards, the boost of attacks. The game shows, counts and saves them
  as its own.
- `modding/examples/living_gear` has boots that hurry, a lamp that burns magic, and a sword that will not be put down. How it works:
  `game/st_gear.h`, `game/st_ailments.h`.

### Objects that move

```gdscript
var tree := game.object("my-mod/tree")
await tree.move_to(tree.position + Vector3(0, 3, 0), 2.0)                       # three metres up in two seconds
tree.move_to(place, 5.0, Vector3(0, 180, 0))                                    # turning on the way, in degrees
tree.scale = Vector3(1, 2, 1)
tree.shown = false
```

- `position`, `rotation_degrees`, `scale` (0.01 to 7.9) and `shown` can be read and set, of the disc's objects as well. All hold until the area is
  left: when it is entered again, an object stands where the map has it.
- An object is in the way where it stands, as a round pillar of its kind's width and height. Its turn and scale do not change that, nor does hiding
  it. One raised over the player's head lets them through. It carries nobody.
- The game shows and hides its doors itself.
- `modding/examples/rising_tree` has a dead tree that rises when the player comes near.

### A mod's own HUD and pages

```gdscript
func on_loaded() -> void:
	game.show_hud(false)                                                     # the game's own is gone
	show_picture("frame", "ui/frame.png", Vector2(0.0, 1.0), 0.1)            # at the bottom left, a tenth of the screen high

func on_frame(_seconds: float) -> void:
	show_picture("hp", "ui/hp.png", Vector2(0.0, 1.0), 0.1, float(player.hp) / player.max_hp) # so much of it, from the left
```

A menu of the mod's own holds the game still while it asks for buttons:

```gdscript
show_picture("menu", "ui/menu.png")
var button := "up"
while button not in ["accept", "back", ""]:
	button = await game.next_button()                # "up", "down", "left", "right", "accept", "back"
hide_picture("menu")                                     # it asks no more: the game goes on
```

- A picture is a PNG file of the mod's, see-through where it is. It stays on the screen under its name until `hide_picture`, another picture of
  that name, or a load. The place is as `show_text`'s: 0 is the left or the top edge, 1 the right or the bottom one. Its height is a part
  of the screen's and its own shape gives the width. 64 at a time for all mods together; the first shown is the lowest, the texts are over all.
- They are shown while the player plays, in the middle 4:3 of a wider picture. The game goes on under them.
- `show_hud(false)` hides the game's HUD with its damage numbers, not the port's minimap and extended stats.
- In a story: the steps `picture` (`name`, `file`, `across`, `down`, `height`; without a file it is taken away) and `hud` (`shown`).
- `next_button` gives "" when the player is not in play or another menu asks: end the loop then. The pad's directions and the player's own
  walking buttons are its directions, the button that takes things accepts, the one of the quick items goes back.
- `modding/examples/own_screens` has bars, a page to read and a menu. How it works: `port/include/port/screen_pictures.h`, `mod_menu.h`; the list of them and
  their sizes are Verdot's (`pictures/screen_pictures.hpp`).

### Films

```gdscript
game.film(Vector3(77.0, -62.0, -62.0), Vector3(79.5, -65.0, -64.0))      # there at once, looking at the second place
game.film(Vector3(81.0, -62.0, -62.0), Vector3(79.5, -65.0, -64.0), 4.0) # and over to here in 4 seconds
await game.wait(4.0)
game.end_film()
```

The picture is seen from where the mod puts it. The player stands where they are, unhurt and without the HUD, and creatures and scripts go
on; `show_text` puts words over it. It ends by itself when the player comes to another area, dies or is moved, at a load, and a minute after
its last shot. In a story: the steps `film` (`position`, `looks_at`, `seconds`), then `wait`, then `film_end`. It is a flight of the
cinematic camera (`port/include/port/cinematic.h`), without its cheat and its keys.

### Sounds and music of a mod's own

`game.play_file("my-mod/sounds/bell.ogg")` plays a file of the mod's, by the mod and its place in the mod's folder: `.ogg` (Vorbis) or
`.wav` (PCM of 8, 16 or 24 bits), one or two channels, any rate, up to 64 MB. `game.play_file_at(place, file, reach)` plays it from a
place, louder the nearer the player is; both give a `ZeptarSound`, which can be moved, made quieter and stopped.

`game.play_music(file, loudness, fade)` plays one over and over until `game.stop_music()` or a load, fading over from what was there. An
`.ogg` with the comments `LOOPSTART` and `LOOPLENGTH`, in samples, has a beginning that is not repeated. The tower has no music of the
disc's, so nothing else is heard over it.

The player's Music and Sound Effects volumes are for these too. Up to 32 sounds are heard at once. Without code, a
[story](#a-story-without-code) does the same with `play` and `music`. How it works: `third_party/verdot/sound/file_sounds.hpp` decodes and mixes,
`port/scripts/mod_sounds.cpp` finds the files, and `port/audio` adds it to the output.

### Orders to creatures

`creature.walk_to(place)`, `run_to`, `walk_to_player`, `run_to_player`, `stand`, `attack(which)` and `shoot(which)` begin one action
of its kind's that does it, and give false when its kind has none. Give the order again in `on_choose` until it is done:

```gdscript
extends ZeptarCreatureBehavior # keeps to its gate until it notices the player

func on_choose() -> void:
	if not creature.noticed and creature.position.distance_to(GATE) > 1.0:
		creature.walk_to(GATE)
```

The game's own creatures stand still outside the region of the map they live in; one sent somewhere or moved by a script goes
anywhere. None moves while it is over 28 metres from the player.

### Pages and texts on the screen

- `var taken: int = await game.choose("The Smith", "What will it be?", ["A sword", "Nothing"])` shows a page in the menu's window
  while the game holds still, and gives the choice's place from 0, or -1 when it was closed. Without choices it is a page to read.
  At most 64 choices, and 16 pages waiting. Where there is no menu it gives -1 at once (`port/include/port/mod_pages.h`).
- `show_text("count", "3 left", Vector2(0.5, 0.15))` keeps a line on the picture during play; "" takes it away. At most 32 for all
  mods, 127 bytes each; the letters are the game's menu font, which has capitals, digits and signs (`port/include/port/screen_texts.h`).
- Both are gone when a game is begun or loaded. Native code asks with `ask_page` and `show_text`.

## Native code

For what scripts cannot do, a mod can have a plugin in C or C++ that Zeptar loads at the start:

```json
{"game": "zeptar", "name": "Hello", "plugin": {"linux-x64": "bin/linux-x64/hello.so", "windows-x64": "bin/windows-x64/hello.dll"}}
```

It builds against one header, `modding/include/zeptar_mod.h`, which says what there is. `modding/examples/hello` uses all of it:

- **Events**: what the scripts are told, before they are, and answers can be changed in the same places.
- **`ask`**: every function the scripts' classes have, by its name.
- **`kept` and `keep`**: a text in the player's save.
- **`data_folder`**: a folder for files the mod writes that belong to no save, `mod-data/<mod>` in Zeptar's data folder.
  **`zeptar_version`**: `"0.2.0"`, or `""` for a developer's build.
- **`symbol`**: any function or variable of the game by its name in the decompilation (`viewer`, `vis_table_a`). Their types are in
  `decomp/include`; the game's `long` is 32 bits, so build with `-Dlong=int` on Linux when you include those headers.
- **`hook`**: a function of the game replaced by yours, which may call the one it was. Every one of the game's functions can be,
  those of the areas too (`fdat_172_...`); functions of Zeptar itself cannot. Hooks of several mods on one function chain, each if
  the later calls the original; the log says so.

A mod without a plugin for the player's system still has its other parts used. The game's functions may change with a release of
Zeptar, so build a plugin that uses `symbol` or `hook` again for each. An exact state saved with a plugin loads only until Zeptar is
closed; after that F4 loads the quick save.

How it works: `port/plugins/` loads them (`plugins.cpp`), finds names in a table made from the game's object files
(`cmake/game_names.cmake`) and writes the jumps (`hooks.hpp`).

## Saves

Saves and quick saves work whatever mods are on. The exact state beside a quick save holds data the game had already read,
so it loads only with the same mod files; otherwise F4 loads the quick save.

What scripts keep in `save`, and the items, magic and areas the mods add, are the last part of the save file (`port/platform/mods_part.h`, `port/mods/kept_items.hpp`, `port/mods/new_areas.hpp`), for save points, quick saves and
exact states alike. A save loads the same without the mod, and saving again without it keeps the mod's part. The game's own
memory card screens (`--card`) do not keep it.
