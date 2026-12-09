/*
 * The automap (docs/AUTOMAP.md): a floor plan of the area the player is in, built from the area's own
 * collision model and map blocks, drawn over the game by Dear ImGui as a full map and a corner minimap.
 * Off by default. In the design of KF4 holyland's automap mod (port/include/port/automap.h there).
 *
 * Parts:
 * - game/st_automap.c (game side, in st_sdk, outside the image markers): copies what the map needs out of the
 *   game's memory (the map blocks, the collision file, the player) into a PortAutomapGame, and reads other
 *   areas' members off the disc. It never writes game memory.
 * - port/automap/automap_plan.c: the floor plan builder (pure code).
 * - port/automap/automap.c (host): the per-vblank poll, the command line, the plan and the dump.
 *
 * Everything runs on the host's stack at the vblank (port/platform/savestate.c host_vblank): nothing runs on
 * the game's fiber, so the state comparison and the save states never see the map.
 *
 * Safe to include from game-side code: no host headers, no `long` in what game code uses.
 */
#ifndef PORT_AUTOMAP_H
#define PORT_AUTOMAP_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- The plan (port/automap/automap_plan.c) ------------------------------------------------------------ */
#define PORT_AUTOMAP_CELL 256.0f /* world units a cell of the plan: a block (4096) is 16 x 16 cells (an area
                                    spans up to 1400 x 1100 cells at 128: too much to keep and draw) */
#define PORT_AUTOMAP_LAYERS 4    /* floors one above the other in a cell, at most */
#define PORT_AUTOMAP_SOLIDS 4    /* wall spans a cell keeps */
#define PORT_AUTOMAP_NO_Y 0x7FFFFFFF

/* what a layer is (the collision faces' floor kinds: docs/AUTOMAP.md "Data") */
enum {
    PORT_AUTOMAP_NONE,
    PORT_AUTOMAP_FLOOR,
    PORT_AUTOMAP_WATER,  /* 0x40: a water surface over it */
    PORT_AUTOMAP_POISON, /* 0x100 */
    PORT_AUTOMAP_FIRE,   /* 0x80 */
    PORT_AUTOMAP_HURT,   /* 0x200: acid */
    PORT_AUTOMAP_DEATH,  /* a floor an area's script kills on (area 6's spike pit, automap_plan.c deadly_blocks) */
};
#define PORT_AUTOMAP_WALL 1   /* layer flag: a wall rises from this floor here */
#define PORT_AUTOMAP_WALKED 2 /* layer flag: the player has stood here (M3) */
#define PORT_AUTOMAP_FAR 4    /* layer flag: not drawn */
#define PORT_AUTOMAP_COVERED 8 /* layer flag: a hazard with a floor just over it (a bridge: automap_plan.c amap_cover_hazards) */

typedef struct {
    int y;                /* the floor's height (y grows downward); PORT_AUTOMAP_NO_Y: no layer */
    unsigned char kind;   /* PORT_AUTOMAP_FLOOR ... */
    unsigned char flags;
    unsigned short block; /* the map block (vis_records index) the floor belongs to */
} PortAutomapLayer;

/* a floor of the plan whose fog bit is also kept under another block (amap_plan_doors): the block the floor belongs to
 * while the doors are shut, where the fog saved before the plan was built with the doors open has it */
typedef struct {
    unsigned int cell;    /* the plan's cell */
    unsigned char layer;  /* its layer there */
    unsigned char rank;   /* the floor's rank among that block's in the cell (its fog bit) */
    unsigned short block; /* that block */
} PortAutomapAlt;

typedef struct {
    int area;               /* the area (-1: none) */
    float x0, z0;           /* the corner of cell (0, 0): cell (i, j) covers x0 + i * CELL ... */
    int width, height;      /* cells */
    PortAutomapLayer *layers; /* width * height * PORT_AUTOMAP_LAYERS, the layers of each cell from the highest */
    int *solid_top, *solid_bottom; /* width * height * PORT_AUTOMAP_SOLIDS: wall spans (NO_Y: no more) */
    unsigned char *seen;    /* width * height: a bit per layer seen (the fog of war: automap_fog.c) */
    unsigned int version;   /* changes whenever any of it does */
    unsigned int layout;    /* amap_layout_hash of the records it was built from */
    int blocks;             /* valid map blocks */
    int min_y, max_y;       /* the floors' heights */
    int dropped;            /* floors not kept: a cell already held PORT_AUTOMAP_LAYERS higher ones (the budget; logged) */
    /* the doors (docs/AUTOMAP.md "Doors keep the map's shape"): the plan is built with every door open, so a room
     * keeps its shape whichever way its door stands. shut: width * height, a bit per layer that is not there now (a
     * shut door's doorway: the fog's rays and the lit level stop there, a door's span sees no floor); NULL none. alt:
     * the floors kept under another block while the doors are shut (amap_fog_apply reads either) */
    unsigned char *shut;
    PortAutomapAlt *alt;
    int alt_count;
} PortAutomapPlan;

/* ---- What the game's side reads (game/st_automap.c) ------------------------------------------------------ */
typedef struct {
    int ready;                    /* in play in ST.EXE, the area settled (no load pending) */
    int area;                     /* area_state.area */
    const unsigned char *records; /* vis_records (512 x 12 bytes) */
    const unsigned char *collision; /* the area's collision file (area_collision_buffer) */
    unsigned int collision_size;
    int position[3];              /* viewer.position: the eye (y grows downward) */
    int heading;                  /* viewer.view_rot.vy, 4096 a turn */
    int block;                    /* viewer.block */
    int program;                  /* port_program_current (always set: 3 is ST.EXE) */
    int entering;                 /* area_draw_entry_fade runs: the blackout, then the area's title card (fade.c) */
} PortAutomapGame;

/* (game side, host stack) what the map needs now; ready 0 when not in play or the area is not settled */
void st_automap_read(PortAutomapGame *out);

/* ---- The markers' sources (game/st_automap.c, read only) ----------------------------------------------------- */
/* An entry of the game's tables, as the markers need it: table B's objects (doors, gates, warps, passages, save and
 * healing points, message stones), table C's ground items, table A's creatures (docs/AUTOMAP.md "Markers"). */
enum { PORT_AUTOMAP_THING_OBJECT, PORT_AUTOMAP_THING_ITEM, PORT_AUTOMAP_THING_CREATURE };
typedef struct {
    unsigned char source;   /* PORT_AUTOMAP_THING_* */
    unsigned char index;    /* its entry in its table */
    unsigned short kind;    /* an object's AreaObject.kind; an item's id; a creature's CreatureType.kind (0xffff none) */
    int x, y, z;            /* its position (y grows downward) */
    int yaw;                /* rotation.vy, 4096 a turn */
    int state;              /* AreaObject.state, GroundItem.state, Creature.state */
    int lock;               /* a door or gate: params.door.lock; a warp: params.b[0], a passage (224) params.b[5]: the
                               area it leads to */
    int arg;                /* a passage: 1 when it is started with the event button (a lift), 0 walked into */
    unsigned int flags;     /* a creature's flags (CREATURE_FLAG_TALKS 0x2000000) */
    int hp, max_hp;         /* a creature's */
    int known;              /* a creature: its kind is in the creature book (game_progress.creature_kind_bits[0]) */
    int link;               /* a group gate: the lock group it opens (params.b[3]); an item gate: the ground item (table C
                               entry) it hides until it opens (params.b[4]); else -1 */
    int absent;             /* an object: the area's script has taken it out for now (its entry's kind NONE, its type's
                               kind still a marked one); a creature: waiting to spawn (CREATURE_STATE_WAITING) */
    unsigned short drops[3]; /* a creature: the items it may drop, not collected yet (0xffff none) */
    unsigned char drop_chances[3]; /* their percent chances */
    int mode;               /* a door or gate: params.door.mode (how it opens; a gate's 0xfe, 0xfd, 0xfb: scenery) */
    int type;               /* an object: its AreaObjectType index (the model it is drawn with) */
    int radius;             /* an object: its type record's body radius (collision_query) */
    int no_use;             /* an object: its type record's use radius is 0, so object_find_usable never finds it: the
                               player can neither examine it nor use an item (a key) on it (amap_object_fixed) */
    int use_radius;         /* an object: its type record's use radius (AreaObjectType.use_radius; 0: no_use) */
    int swing;              /* a door or gate: params.door.swing_step (its animation's speed; 0: it never moves) */
    int type_flags;         /* an object: its type record's flags (8: used only from its front, object_find_usable) */
    int no_pickup;          /* an item: its type's pick-up reach is 0 (ItemType.pickup_radius), so
                               ground_item_find_in_reach never offers it: not one the player can pick up */
    int found;              /* a door: the player has been through its doorway (the fog's walked marks; the host sets it:
                               a secret door shows once found) */
    int slot;               /* a key slot (amap_key_slots, port/automap/automap_markers.c): its index + 1; 0 none */
    int slot_done;          /* a key slot: its item has been put in (the story flag its scene sets) */
    int has_extent;         /* an object of kind 0 or 1: its model's extent is known (a common type, off MO.T) */
    int extent[6];          /* then its model's vertex extent (amap_model_extent): min x, y, z, max x, y, z */
    int wall_share;         /* a door (kind 0 or 1): the share per mille of its model's faces in the area's walls'
                               textures (st_automap_door_wall_share; a secret door at AMAP_SECRET_WALL_SHARE); -1 not
                               known. (memset 0 elsewhere: tests set it) */
} PortAutomapThing;
#define PORT_AUTOMAP_THINGS (240 + 64 + 64)
/* (game side, host stack) the tables' live entries into out (at most max): their count. Call only when
 * st_automap_read found the game ready */
int st_automap_read_things(PortAutomapThing *out, int max);
/* (port/automap/automap_markers.c, pure; both sides) whether the map marks a table B object of this kind (its type
 * record's) and params.door.mode: doors, gates, save and healing points, message stones, warps and passages, but not a
 * gate the game only animates (objects_load starts a gate of mode 0xfe, 0xfd or 0xfb in a loop player_examine never
 * opens: a lamp's flame) */
int amap_object_marked(int kind, int mode);
/* (port/automap/automap_markers.c, pure; both sides) whether an entry of table A or B (PORT_AUTOMAP_THING_CREATURE,
 * _OBJECT) of `area` is a key slot (an item put in it works something: amap_key_slots): its index in the table, and
 * the story flag its scene sets in *word (0 game_progress.event_flags, 1 event_flags2) and *bit; -1 none */
int amap_key_slot_flag(int area, int source, int index, int *word, int *bit);
/* (game side) the marked objects of `area` off the disc (FDAT.T member area * 10 + 3), as at a first visit; their
 * count, or -1 */
int st_automap_disc_things(int area, PortAutomapThing *out, int max);
/* (game side; the dump's census) the objects of `area` off the disc the map does not mark: their kind, mode, and type
 * (in arg); their count, or -1 */
int st_automap_disc_unmarked(int area, PortAutomapThing *out, int max);
/* ---- Another area, off the disc, as the player would find it on entering it (the map browser and the Tower view,
 * M5; game/st_automap.c, read only) ---------------------------------------------------------------------------- */
typedef struct {
    int visited;                 /* game_progress.areas_visited bit 0 */
    int kills;                   /* game_progress.area_kills: the Triangle page's kill count */
    unsigned int removed[8], unlocked[8], finished[8]; /* game_progress.objects_*: as the player left it */
    unsigned int items_gone;     /* game_progress.ground_items_gone */
} PortAutomapAreaState;
/* (game side) what the game keeps of `area` (game_progress); 0, or -1 when ST.EXE does not run */
int st_automap_area_state(int area, PortAutomapAreaState *out);
/* (game side) the map blocks of `area` (FDAT.T member area * 10 + 1, into buf, at most max bytes) with the doors'
 * part swaps as the game makes them on entering it: every door's (objects_load), then again the ones the player left
 * open (area_restore_snapshot). The member's size, or -1 */
int st_automap_disc_records(int area, unsigned char *buf, int max);
/* the records with every door's swap run (kinds 0 and 1: params.door block_a, block_b, n_blocks) put the way it
 * stands open (open 1: as the disc has them) or shut (open 0: as objects_load leaves them); the rest, and the doors
 * whose block_a is set in except (512 bytes, or NULL), as in `now`. 0, or -1 when the area's records are not on the
 * disc (out is then a copy of now) */
int st_automap_door_records(int area, const unsigned char *now, unsigned char *out, int open,
    const unsigned char *except);
/* the door whose swap run holds record `block` (either of its two runs): its block_a, or -1 none */
int st_automap_door_run_of(int area, int block);
/* (game side) the marked objects of `area` as the player would find them (removed ones left out, doors unlocked and
 * open as he left them) and its ground items (ones he has picked up left out); their count, or -1 */
int st_automap_browse_things(int area, PortAutomapThing *out, int max);
/* (game side) FDAT.T member `member` into buf (at most max bytes): its size, or -1 (once ST.EXE's archive table is
 * filled: st_fdat_ready) */
int st_fdat_read_member(int member, unsigned char *buf, int max);
int st_fdat_ready(void);
/* (game side) MO.T member `member` (the object models: type * 3) into buf: its size, or -1 */
int st_mo_read_member(int member, unsigned char *buf, int max);
/* (game side, off the disc, kept) the share per mille of door object `index`'s model faces in a texture the wall right
 * around it wears (the world parts of the map blocks within a cell of it, less its own swap runs); -1 not known */
int st_automap_door_wall_share(int area, int index);
/* (port/automap/automap_markers.c, pure; both sides) the extent of a model's vertices (a model file, as
 * amap_model_texture_share reads; each part's own vertices in its own space): min x, y, z, then max x, y, z (y grows
 * downward). 0, or -1 when it is not a model file or has no vertex */
int amap_model_extent(const unsigned char *model, unsigned int model_size, int out[6]);
/* (game side, off the disc) the extent of object type `type`'s model (amap_model_extent): 0, or -1 */
int st_automap_model_extent(int type, int out[6]);
/* (port/automap/automap_markers.c, pure; both sides) the share, per mille, of a model's faces (a model file: a 12-byte
 * header, its part count at 8, then 40-byte part headers; game/model/mesh.h) whose texture (texture page, CLUT and the
 * corner of its texels to 16) faces of the world model's parts world_parts (256 flags; NULL all) also wear; -1 when
 * either is not a model file or those parts have no face */
int amap_model_texture_share(const unsigned char *model, unsigned int model_size, const unsigned char *world,
    unsigned int world_size, const unsigned char *world_parts);

/* ---- Settings (settings.ini through render_set_option, the F1 menu's Map tab; port/automap/automap.c) ---- */
typedef struct {
    int enabled;        /* automap: the mod, off by default */
    int minimap;        /* automap_minimap: the corner minimap in play */
    int minimap_corner; /* automap_minimap_corner: 0 top right, 1 bottom right, 2 top left, 3 bottom left */
    int minimap_size;   /* automap_minimap_size: its side, percent of the picture's height (10 to 45) */
    int minimap_zoom;   /* automap_minimap_zoom: blocks (4096 units) from its centre to its edge (1 to 8) */
    int opacity;        /* automap_minimap_opacity: percent (20 to 100) */
    int minimap_name;   /* automap_minimap_area_name: the area's name and its world's over the minimap (1) */
    int full_opacity;   /* automap_full_opacity: the full map's background, percent (40 to 100) */
    int pause;          /* automap_pause: the game holds still while the full map is open (as the F1 menu) */
    int fog_reach;      /* automap_fog_reach: blocks (4096 units) around the player the fog clears (1 to 6) */
    /* the cheats (automap_cheat_*, the Map tab, --automap-cheats / --automap-cheat NAME; all off by default): the
     * whole map; hidden items and what creatures drop; creatures (waiting ones too, named); the areas' secrets (what
     * their scripts open, hide and move, lock groups); the guide's hand-written hints; the table entry ids on hover */
    int reveal, items, creatures, secrets, hints, ids;
    int trail;          /* automap_trail: the walked trail drawn (PORT_AUTOMAP_TRAIL_*; full by default) */
    int trail_steps;    /* automap_trail_steps: the Recent trail's length in steps of 2048 units (10 to 400, 60) */
} PortAutomapSettings;
enum { PORT_AUTOMAP_TRAIL_OFF, PORT_AUTOMAP_TRAIL_RECENT, PORT_AUTOMAP_TRAIL_FULL };
extern PortAutomapSettings port_automap;

/* (port/render/render.c's set_option / render_get_option) an automap_* key: 0 set (or written into out), -1 not a
 * value it takes, 1 not an automap key */
int port_automap_set_option(const char *key, const char *value);
int port_automap_get_option(const char *key, char *out, int size);
/* the cheats, in order: their names (--automap-cheat NAME) and settings keys (automap_cheat_NAME); NULL past the last */
const char *port_automap_cheat_name(int i);
const char *port_automap_cheat_key(int i);

/* ---- The full map ------------------------------------------------------------------------------------------ */
int port_automap_full_open(void);
/* opens only with the automap on, in play, in an area that has a map; closing always works */
void port_automap_set_full_open(int open);

/* ---- The trail (docs/AUTOMAP.md "The trail") ---------------------------------------------------------------- */
/* a cell of the Recent trail on the live plan: its cell, the layers of it walked (a bit each), how fresh (1 the
 * newest .. 0 the trail's end) */
typedef struct {
    int cell;
    unsigned char layers;
    float strength;
} PortAutomapTrailCell;
/* the Recent trail on the live plan (port_automap_plan), the newest first (a cell can come twice, the fresher first);
 * their count (0 unless automap_trail is recent) */
int port_automap_trail(const PortAutomapTrailCell **list);
/* the trail in the log (an --automap-shot picture's): the mode, the Recent trail's cells, the points kept, the cells
 * walked in the player's area, the odometer */
void port_automap_trail_log(void);

/* ---- The player (the last poll) ---------------------------------------------------------------------------- */
typedef struct {
    float x, y, z;      /* y: the floor under him (the eye + 1600) */
    float heading;      /* radians; forward is (x, z) = (-sin, cos) */
    int area;           /* -1: none yet */
    int in_play;        /* the last poll found him in play (no menu) */
    int has_map;        /* the area is mapped (the stairwell's 0, 40, 41 and the shops 44-47: a title only) */
    char title[96];     /* the area's name (automap_area_name) */
    char world[32];     /* its world's name (automap_area_world), "" none (the stairwell, VOID, the shops) */
    int entering;       /* the area's entry runs: its blackout and title card (area_state.entry_fade_start set) */
} PortAutomapPlayer;
void port_automap_player(PortAutomapPlayer *out);

/* the area's name for the map's title: the game's own (st_names_area, port/include/port/names.h), else "Area N" */
const char *automap_area_name(int area);
/* the world an area is in, as the Tower view groups it (amap_tower_groups, the game's Triangle page): the game's own
 * name ("FIRE WORLD", st_names_world); NULL for the areas in none (the stairwell 0, 40, 41, VOID, the shops) */
const char *automap_area_world(int area);
/* EXPERIMENTAL (inferred, not the game's): how deep an area lies in the tower, in the stairwell's landings from its top one (DEPTH 0, where a new game
 * starts): an area by the depth of the stairwell's door it is entered by (or its world's, reached past another area of
 * it), *lo .. *hi when it has doors at two (docs/AUTOMAP.md "Depth"). A stairwell section (0, 40, 41): the landing at
 * floor height y (the floor under the player; NAN: the section's whole range). 0 when none (the shops) */
int automap_area_depth(int area, float y, int *lo, int *hi);

/* ---- The markers (port/automap/automap_markers.c, docs/AUTOMAP.md "Markers") ------------------------------- */
enum {
    PORT_AUTOMAP_MARK_DOOR,        /* a door or gate the player can open */
    PORT_AUTOMAP_MARK_LOCKED_DOOR, /* locked: a key, one side only, or opened from elsewhere */
    PORT_AUTOMAP_MARK_EXIT,        /* a warp or a passage into another area (labelled with its name) */
    PORT_AUTOMAP_MARK_SAVE,        /* a save point */
    PORT_AUTOMAP_MARK_HEALING,     /* a healing point */
    PORT_AUTOMAP_MARK_MESSAGE,     /* a message stone */
    PORT_AUTOMAP_MARK_ITEM,        /* an item on the ground */
    PORT_AUTOMAP_MARK_PERSON,      /* someone to talk to */
    PORT_AUTOMAP_MARK_ENEMY,       /* a creature (the creatures cheat only) */
    PORT_AUTOMAP_MARK_SECRET,      /* a part of the map an area's script changes (the secrets cheat only) */
    PORT_AUTOMAP_MARK_HAZARD,      /* a deadly floor (the plan's PORT_AUTOMAP_DEATH: area 6's spike pit), once seen */
    PORT_AUTOMAP_MARK_KEY_SLOT,    /* a key slot: an item put in it works something (amap_key_slots) */
    PORT_AUTOMAP_MARK_MECHANISM,   /* a kind 50 (it moves, never a way through) or what a key slot opens (area 27's coffin) */
    PORT_AUTOMAP_MARK_KINDS
};
#define PORT_AUTOMAP_MARK_DONE 1  /* a door standing open */
#define PORT_AUTOMAP_MARK_CHEAT 4 /* shown only because of a cheat */
#define PORT_AUTOMAP_MARK_FAINT 8 /* not there to see: an item hidden until its gate opens (the items cheat), a creature
                                     waiting to spawn (the creatures cheat), an object a script has taken out (secrets) */
#define PORT_AUTOMAP_MARK_HINT 32 /* the guide has a hand-written hint for it (port/automap/automap_guide.c) */
#define PORT_AUTOMAP_MARK_OPENER 64 /* a group gate: it opens the doors and gates of its group (secrets: linked) */
#define PORT_AUTOMAP_MARK_THROUGH 128 /* a door: the plan has a floor through its doorway (it stands open) */
#define PORT_AUTOMAP_MARK_HIDDEN 256  /* a secret door not found yet: shown only with the secrets cheat */

typedef struct {
    int kind;    /* PORT_AUTOMAP_MARK_* */
    int flags;
    float x, y, z; /* where (y: the floor under it once placed on the plan) */
    float angle; /* a door: the way it spans, radians (0 along +x, toward +z) */
    float length; /* a door: its width */
    int area;    /* an exit: the area it leads to */
    int thing;   /* the index of its PortAutomapThing (tests) */
    int source, index; /* the table entry it is (PORT_AUTOMAP_THING_*, its index): the guide's key; -1 none */
    int group;   /* a group gate: the lock group it opens; a door or gate of a lock group: its group; else -1 */
    int way;     /* a door of table A (a passage's of the event button): its passage's PortAutomapThing; else -1 */
    char text[320]; /* the hover label: what it is, then a line each for more */
} PortAutomapMarker;
/* the player's area's markers, the ones seen (all with the reveal cheat); their count */
int port_automap_markers(const PortAutomapMarker **list);

#define PORT_AUTOMAP_MARK_BROWSE 16 /* a way into an area the full map can show (port_automap_browse): clicked, it does */

/* ---- The map browser (port/automap/automap.c, docs/AUTOMAP.md "Browsing other areas") ---------------------------
 * On the full map, a way into another area (a PORT_AUTOMAP_MARK_EXIT marker with PORT_AUTOMAP_MARK_BROWSE) can be
 * clicked to show that area's map, read off the disc (st_automap_disc_records, the collision member, the objects
 * and items as the game keeps them), under the fog the player has of it (all of it with the reveal cheat). Browsed
 * areas are a history: back returns to the one before (the last, to the player's own), home to the player's. */
/* shows `area` (from: the area it is reached from, whose ways back it is shown from; -1 none); 1, or 0 when it cannot
 * be read. The player's own area is home. An area without a map (the stairwell, the shops) shows its title only */
int port_automap_browse(int area, int from);
void port_automap_browse_back(void);
void port_automap_browse_home(void);
/* the area browsed now; -1: the player's own is shown */
int port_automap_browsing(void);
/* its plan (NULL: an area without a map) and markers */
const PortAutomapPlan *port_automap_browse_plan(void);
int port_automap_browse_markers(const PortAutomapMarker **list);
/* the browsed area as the full map shows it: x, y, z the point it is shown from (its way back, at its floor), area,
 * title, has_map; in_play 0 */
void port_automap_browse_focus(PortAutomapPlayer *out);
/* (tests: --automap-browse self) the player's own area built as a browsed one is, and compared with the live plan
 * cell for cell; the number of cells that differ (logged), or -1 */
int port_automap_browse_self_test(void);

/* ---- The Tower view (port/automap/automap.c, automap_tower.c; docs/AUTOMAP.md "The Tower view") ------------------
 * Every area grouped by world as the Triangle page lists them, how they connect (the ways out off the disc), how much
 * of each the player has explored (the fog) and the game's own kill percentage. */
#define PORT_AUTOMAP_TOWER_LINKS 12
typedef struct {
    int area;
    int group;          /* amap_tower_groups' index */
    int visited;        /* the game's areas_visited */
    int here;           /* the player is in it */
    int has_map;        /* the stairwell and the shops: a title only */
    int kill_pct;       /* game_progress.area_kills * 100 / the Triangle page's total; -1: the page does not list it */
    int explored_pct;   /* the floor cells seen of its plan's, in percent; -1 no map */
    int seen, floor;    /* those cells */
    int links[PORT_AUTOMAP_TOWER_LINKS]; /* the areas its ways out lead to */
    int link_count;
} PortAutomapTowerArea;
/* the areas (made again as the fog changes; the ways once, off the disc); their count, 0 before ST.EXE runs */
int port_automap_tower(const PortAutomapTowerArea **list);

/* ---- The host's side (port/automap/automap.c) ------------------------------------------------------------ */
/* --automap-markers-log, --automap-hints FILE, --automap-dump DIR[@VBLANK]; 1 when taken (--automap,
 * --automap-cheats and --automap-cheat are settings: port/render/render.c) */
int port_automap_parse_option(int argc, char **argv, int *i);
const char *port_automap_usage(void);
/* each vblank, on the host's stack (host_vblank) */
void port_automap_vblank(void);
/* the player's area's plan; NULL until one is built */
const PortAutomapPlan *port_automap_plan(void);

/* ---- The fog's files (port/automap/automap.c, docs/AUTOMAP.md "Where the fog is kept") ------------------------ */
/* (port/platform/quicksave.c, host stack) a quick save was written to / is loaded from quick_path (.stquick): the
 * fog beside it, <name>.stamap */
void port_automap_quick_saved(const char *quick_path);
void port_automap_quick_loaded(const char *quick_path);
/* (port/platform/savestate.c) the "amap" section: the fog (empty with the automap off) */
struct PortStateIo;
void port_automap_state(struct PortStateIo *io);
/* (port/sdk/card.c, from the poll) a save's data (7560 bytes) read or written on the card since the last call,
 * once its file is closed: 1 (*wrote: it was written), else 0 */
int port_card_take_save_event(int *wrote, unsigned char *data);

#ifdef __cplusplus
}
#endif

#endif
