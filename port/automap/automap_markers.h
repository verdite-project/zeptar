/*
 * The automap's markers (port/automap/automap_markers.c, docs/AUTOMAP.md "Markers").
 *
 * Pure code, like the plan builder and the fog: no game headers, no host library but the C library. The game's side
 * copies its tables' entries out (st_automap_read_things); this turns them into markers with hover labels, and
 * places them on the plan (their floor, and whether the player has seen it).
 */
#ifndef PORT_AUTOMAP_MARKERS_H
#define PORT_AUTOMAP_MARKERS_H

#include <port/automap.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the game's names (port/include/port/names.h; the unit test its own): NULL or "" when it has none */
typedef struct {
    const char *(*area)(int area);
    const char *(*item)(int item);
    const char *(*creature)(int kind);
    /* the guide's hint for a table entry (amap_guide_hint; NULL: no guide) */
    const char *(*hint)(int area, int source, int index);
    /* the owner's note for a table entry (amap_guide_note: AMAP_NOTE_*, 0 none; NULL: no notes) */
    int (*note)(int area, int source, int index);
} AmapNames;

/* the cheats a build shows (port_automap's flags; amap_cheats makes them) */
#define AMAP_CHEAT_ITEMS 1     /* hidden items, what an item gate hides, what creatures may drop */
#define AMAP_CHEAT_CREATURES 2 /* creatures there now and waiting to spawn (faint), named */
#define AMAP_CHEAT_SECRETS 4   /* what the areas' scripts change, objects they took out (faint), lock groups */
#define AMAP_CHEAT_HINTS 8     /* the guide's hints (and what they are for, cheat or not) */
#define AMAP_CHEAT_IDS 16      /* "(object #N in area A)": the guide's key */

#define AMAP_DOOR_WIDTH 1536.0f /* a door's width on the map: a corridor's (with no doorway measured) */
#define AMAP_DOOR_MIN 768.0f    /* the width of a doorway measured on the plan: at least, at most */
#define AMAP_DOOR_MAX 3072.0f

/* ---- Key slots (docs/AUTOMAP.md "Key slots") ---------------------------------------------------------------------
 * A thing in the wall the player uses an item at (the pause menu's Use): the area's overlay checks the item and what
 * stands in reach (map_use_item_on_creature / _on_object, src/maps/NNN_x/map.c), then its scene puts the item in the
 * slot (a hidden ground item of its own slides out), opens or changes what the slot works, and sets a story flag.
 * The link is in the overlays' code alone (no table, field or flag of the data names it), so it is transcribed here
 * from the decomp, as the scripts' survey is (by_script) */
enum {
    AMAP_SLOT_OPENS,   /* opens `opens`, an object of table B (area 27's crystal coffin) */
    AMAP_SLOT_CHANGES, /* its scene changes the area (lights, things put out or in) */
    AMAP_SLOT_GIVES,   /* its scene brings out things to take */
};
typedef struct {
    unsigned char area, source, index; /* the slot: an entry of table A or B (PORT_AUTOMAP_THING_CREATURE, _OBJECT) */
    unsigned short item;               /* the item it takes */
    unsigned char flag_word, flag_bit; /* the story flag its scene sets: game_progress.event_flags (0) or event_flags2 (1) */
    signed char shows;                 /* the ground item (table C) that shows the item put in, -1 none */
    signed char opens;                 /* AMAP_SLOT_OPENS: the object it opens, else -1 */
    unsigned char does;                /* AMAP_SLOT_* */
} AmapKeySlot;
/* the table: its count, the list in *list */
int amap_key_slots(const AmapKeySlot **list);
/* the key slot an entry of area `area` is (its index in the table), -1 none */
int amap_key_slot(int area, int source, int index);

/* whether object `t` of area `area` (among the area's `n` things) is a door or gate (kinds 0, 1, 50, 51) nothing in
 * the game works: its type record's use radius is 0 (object_find_usable never finds it, so neither examining it nor
 * using an item on it reaches it), it does not open by itself (modes 249, 250) or by the area's script (mode 0xf8, the
 * scripts' survey), no key slot opens it and no group gate has its lock for a group. A prop: no marker. Area 28's
 * carts on their rails (objects 89, 90, 99, 111, type 200: its params all zero, so "lock 0", the FIERY KEY) */
int amap_object_fixed(const PortAutomapThing *t, const PortAutomapThing *things, int n, int area);

/* nonzero for a trigger within its area: a passage (kind 224) that loads the area it is in, with no event button.
 * It stands in a cell beside a door of the event button (area 5's #10 and #11) with nothing to see or use: no
 * marker, cheats or not (docs/AUTOMAP.md "Triggers within an area") */
int amap_object_area_trigger(const PortAutomapThing *t, int area);

/* whether ground item `item` (table C, 0-31) of `area` is one an overlay holds out of the player's reach: handed over
 * in a scene, hidden or moved by its script, or inside an object it opens (docs/AUTOMAP.md "Hidden items"; the table
 * is transcribed from the overlays' survey): its index in the table, -1 none */
int amap_item_held(int area, int item);

/* the markers of `n` things of area `here` into out (at most max): their count. Creatures only with the creatures
 * cheat (people, who talk, always while they are there); items hidden until their gate opens only with the items
 * cheat; objects a script took out only with the secrets cheat (cheats: AMAP_CHEAT_*) */
int amap_markers_build(const PortAutomapThing *things, int n, int here, const AmapNames *names, int cheats,
    PortAutomapMarker *out, int max);

/* the secrets cheat's markers that are not table entries: the map blocks an area's script swaps (records: the area's
 * 512 map blocks); their count */
int amap_markers_secrets(int area, const unsigned char *records, int cheats, PortAutomapMarker *out, int max);

/* the deadly floors' markers (the plan's PORT_AUTOMAP_DEATH layers, area 6's spike pit): one for each map block that
 * has them, at the middle of the ones seen (all with reveal), on one of them; a block none of whose deadly floors is
 * seen has none. Added after amap_markers_place (they are placed already); their count */
int amap_markers_hazards(const PortAutomapPlan *plan, int reveal, PortAutomapMarker *out, int max);

/* the markers (made by amap_markers_build from `things`) fitted to the plan before they are placed: a door across the
 * doorway it stands in (amap_door_span: its middle, its floor, its width), rather than across its facing (some door
 * models face along their way; a shut door's doorway is a gap with no floor, its place in it); a passage at the floor
 * of its cell nearest the cell's middle when the middle has none. The doors turned from their facing */
int amap_markers_fit(PortAutomapMarker *list, int n, const PortAutomapThing *things, const PortAutomapPlan *plan);

/* places the markers on the plan: each gets the floor under it (y), and is kept only when the player has seen
 * a floor near it (or with reveal); the list is compacted, its new count returned */
int amap_markers_place(PortAutomapMarker *list, int n, const PortAutomapPlan *plan, int reveal);

/* whether a table B object is a secret lid: a door (kind 0 or 1) whose model lies flat on the floor instead of
 * standing in a doorway (at most AMAP_LID_HIGH high, twice as wide as high: area 4's grave slabs, type 28), opened by
 * examining it (not by itself, the area's script or a lock group). The map keeps it secret until it is open (the
 * secrets cheat shows it, faint) and an item under it hidden while it is shut (docs/AUTOMAP.md "Secret lids") */
#define AMAP_LID_HIGH 1300
int amap_object_lid(const PortAutomapThing *t);

/* whether a table B object is a secret door by the rule: a door (kind 0 or 1, not a lid) opened by examining it (as a
 * lid: not by itself, the area's script or a lock group) whose model wears the area's walls' textures,
 * AMAP_SECRET_WALL_SHARE per mille of its faces or more (PortAutomapThing.wall_share: the world's parts less every
 * door's swap runs). A kind 1 door has no model while shut (objects_update: visibility 2), so its shut look is its
 * run's part of the wall; a kind 0 door's look is its model. On the retail disc: areas 4 (#11, #42), 5 (#15-#17),
 * 6 (#15, #16), 11 (#0-#2), 26 (#2, #9, #10) and 27 (#2, #14); the next door down (area 1's #0) is at 637. The owner's
 * notes (AMAP_NOTE_SECRET_DOOR) can name more. The map keeps one a wall until found (docs/AUTOMAP.md "Secret doors") */
#define AMAP_SECRET_WALL_SHARE 700
int amap_object_secret_door(const PortAutomapThing *t);

/* a shut secret lid's footprint kept off the plan (docs/AUTOMAP.md "Secret lids"): area 4's two graves have their
 * slab and headstone in the cave's own map block under the lid (a floor 140 over the cave's, walled, and one 1120
 * over), where the cave's other graves have none, so the plan drew two small walled shapes that gave them away.
 * Within the model's footprint (its x and z extent turned by its yaw, libgte's RotMatrixY), the floors more than
 * AMAP_LID_OVER over the lid's height are put down at its height, and they and the floor at its height have no wall:
 * a plain cave floor (seen where the slab was: the fog saw its top). While shut and the secrets cheat (or a hint
 * with the hints cheat, as its marker) is off. amap_lids_uncover puts back what the last call changed (the height
 * and the wall bit only: the walked bit is the fog's); then amap_lids_cover changes them again */
#define AMAP_LID_OVER 64
typedef struct {
    long layer;         /* cell * PORT_AUTOMAP_LAYERS + n */
    int y;              /* its height before */
    unsigned char wall; /* its PORT_AUTOMAP_WALL bit before */
} AmapLidCover;
int amap_lids_cover(PortAutomapPlan *plan, const PortAutomapThing *things, int n, int here, const AmapNames *names,
    int cheats, AmapLidCover *undo, int max);
void amap_lids_uncover(PortAutomapPlan *plan, const AmapLidCover *undo, int count);

/* the marker the mouse picks (hover and click on the full map): of those within reach (d2: each one's squared
 * distance from the mouse, in pixels, a door's from its line; reach2: the reach squared), a way out first (it is drawn
 * on its door and is the one to click), then in reverse draw order: people, creatures and hazards, the other point
 * markers, doors last; the nearest of a rank. Its index, -1 none */
int amap_markers_pick(const PortAutomapMarker *list, const float *d2, int n, float reach2);

#ifdef __cplusplus
}
#endif

#endif
