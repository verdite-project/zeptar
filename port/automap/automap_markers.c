/*
 * The automap's markers (port/automap/automap_markers.h, docs/AUTOMAP.md "Markers"): doors and gates (locked or
 * not, as the game holds them now), warps (labelled with the area they lead to), save points, healing points,
 * message stones, items on the ground, people and, with the creatures cheat, creatures. With the other cheats (M6): what
 * the areas' scripts change and the lock groups (secrets), hidden items and drops (items), the guide's hints (hints) and
 * the table entries' ids (ids).
 *
 * Pure code: the kinds and states below are the decomp's (include/game/world/world_ids.h), copied as numbers.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_guide.h"
#include "automap_markers.h"
#include "automap_plan.h"

/* AreaObject.kind */
#define KIND_DOOR 0
#define KIND_MODEL_DOOR 1
#define KIND_SAVE_POINT 14
#define KIND_GATE 50
#define KIND_ITEM_GATE 51
#define KIND_GROUP_GATE 52
#define KIND_PASSAGE 224 /* OBJECT_KIND_SEQUENCE: entering its cell loads params.b[5] (objects_update) */
#define KIND_MESSAGE 225
#define KIND_HEALING 226
#define KIND_WARP 237
#define KIND_WALK_IN_WARP 239
/* params.door.lock */
#define LOCK_FROM_FRONT 251
#define LOCK_FROM_BACK 252
#define LOCK_UNLOCKED 255
#define LOCK_GROUP_FIRST 0xf0
#define LOCK_GROUP_LAST 0xf3
#define KEY_ITEM_BASE 272
/* a door's state */
#define DOOR_OPENING 1
#define DOOR_OPEN 2
#define DOOR_HELD_OPEN 255
/* GroundItem.state */
#define ITEM_FALLING 1
#define ITEM_RESTING 2
#define ITEM_HIDDEN 4
#define ITEM_SCRIPTED 5
/* Creature.state, flags */
#define CREATURE_WAITING 0
#define CREATURE_ACTIVE 1
#define CREATURE_ACTIVE_NEAR 2
#define CREATURE_DYING 5
#define CREATURE_TALKS 0x2000000u
/* table A's last eight entries (56-63) are the leaves of the doors a passage of the event button swings open as it
 * takes the player through (objects_update, OBJECT_KIND_SEQUENCE: every such entry's animation and creak, the player
 * pushed along its heading, then the area loaded); creatures_load marks them (status.bytes[3]) and creature_spawn
 * lets them appear beside the player as no creature may. Doors, not creatures */
#define SEQUENCE_DOOR_FIRST 56

/* params.door.mode of a gate that objects_load starts in a loop of its animation (states 4; 5-6, timed by the world's
 * tint; 9-10, at random) that objects_update never leaves, and that player_examine and object_try_key never open (they
 * open a gate at rest, state 0, or one waiting, 7) */
#define MODE_LOOP 0xfe
#define MODE_LOOP_TINT 0xfd
#define MODE_LOOP_RANDOM 0xfb

#define TWO_PI 6.2831853f

int amap_object_marked(int kind, int mode) {
    switch (kind) {
    case KIND_GATE:
    case KIND_ITEM_GATE:
        /* (src/game/object/object_load.c and objects_update.c: a lamp's flame, area 1's objects 15-21, is a gate of
         * mode 0xfe that only plays its animation; scenery, not a gate) */
        return mode != MODE_LOOP && mode != MODE_LOOP_TINT && mode != MODE_LOOP_RANDOM;
    case KIND_DOOR:
    case KIND_MODEL_DOOR:
    case KIND_SAVE_POINT:
    case KIND_GROUP_GATE:
    case KIND_PASSAGE:
    case KIND_MESSAGE:
    case KIND_HEALING:
    case KIND_WARP:
    case KIND_WALK_IN_WARP:
        return 1;
    default:
        return 0;
    }
}

/* ---- Secret doors (amap_model_texture_share) ---------------------------------------------------------------------
 * A model file (game/model/mesh.h): a 12-byte header (its part count at 8), then 40-byte part headers (MeshHeader)
 * whose face offset (at 0x10) counts from the file's start + 12, and their face counts FT3, GT3, FT4, GT4 (0x18-0x1e);
 * the faces are FT3 (20 bytes), FT4 (28), GT3 (24), GT4 (32), in that order (model_offset_textures). Every face's
 * first word holds its CLUT (bytes 2-3) and its second its texture page (bytes 6-7). */
#define TEX_PAIRS 4096
#define TEX_TILE 16 /* texels: a face's texture is told by the corner of its texels to this */

typedef void (*FaceTexFn)(void *ctx, unsigned long long key);

static unsigned int le16(const unsigned char *p) {
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

/* each face's texture to fn: its texture page, CLUT and the corner of its texels (u, v at bytes 0, 4, 8: the lowest,
 * to TEX_TILE); the faces, or -1 when it is not a model file */
static int model_faces(const unsigned char *m, unsigned int size, const unsigned char *only, FaceTexFn fn, void *ctx) {
    static const unsigned int bytes[4] = { 20, 28, 24, 32 };
    unsigned int parts, p, faces = 0;

    if (m == NULL || size < 12) {
        return -1;
    }
    parts = le16(m + 8) | le16(m + 10) << 16;
    if (parts == 0 || parts > 4096 || 12u + parts * 40u > size) {
        return -1;
    }
    for (p = 0; p < parts; p++) {
        const unsigned char *h = m + 12 + p * 40;
        unsigned int at = 12u + (le16(h + 0x10) | le16(h + 0x12) << 16);
        unsigned int count[4] = { le16(h + 0x18), le16(h + 0x1c), le16(h + 0x1a), le16(h + 0x1e) }, k, f;

        if (only != NULL && (p >= 256 || !only[p])) {
            continue; /* (a part not asked for) */
        }
        for (k = 0; k < 4; k++) {
            if (at > size || count[k] * bytes[k] > size - at) {
                return -1;
            }
            for (f = 0; f < count[k]; f++, at += bytes[k]) {
                const unsigned char *q = m + at;
                unsigned int u = q[0] < q[4] ? q[0] : q[4], v = q[1] < q[5] ? q[1] : q[5];

                u = u < q[8] ? u : q[8];
                v = v < q[9] ? v : q[9];
                fn(ctx, (unsigned long long)le16(q + 6) << 32 | (unsigned long long)le16(q + 2) << 16 |
                            (u / TEX_TILE) << 8 | v / TEX_TILE);
                faces++;
            }
        }
    }
    return (int)faces;
}

typedef struct {
    unsigned long long key[TEX_PAIRS];
    int n;
} TexSet;

static int tex_find(const TexSet *s, unsigned long long key) {
    int i;

    for (i = 0; i < s->n; i++) {
        if (s->key[i] == key) {
            return i;
        }
    }
    return -1;
}

static void tex_add(void *ctx, unsigned long long key) {
    TexSet *s = ctx;

    if (s->n < TEX_PAIRS && tex_find(s, key) < 0) {
        s->key[s->n++] = key;
    }
}

typedef struct {
    const TexSet *world;
    int shared;
} TexShare;

static void tex_share(void *ctx, unsigned long long key) {
    TexShare *s = ctx;

    s->shared += tex_find(s->world, key) >= 0;
}

int amap_model_texture_share(const unsigned char *model, unsigned int model_size, const unsigned char *world,
    unsigned int world_size, const unsigned char *world_parts) {
    static TexSet set;
    TexShare share;
    int faces;

    set.n = 0;
    if (model_faces(world, world_size, world_parts, tex_add, &set) <= 0) {
        return -1;
    }
    share.world = &set;
    share.shared = 0;
    faces = model_faces(model, model_size, NULL, tex_share, &share);
    return faces <= 0 ? -1 : share.shared * 1000 / faces;
}

int amap_model_extent(const unsigned char *m, unsigned int size, int out[6]) {
    unsigned int parts, p, n = 0;

    if (m == NULL || size < 12) {
        return -1;
    }
    parts = le16(m + 8) | le16(m + 10) << 16;
    if (parts == 0 || parts > 4096 || 12u + parts * 40u > size) {
        return -1;
    }
    out[0] = out[1] = out[2] = 0x7fffffff;
    out[3] = out[4] = out[5] = -0x7fffffff;
    for (p = 0; p < parts; p++) {
        const unsigned char *h = m + 12 + p * 40;
        unsigned int at = 12u + (le16(h + 0) | le16(h + 2) << 16), count = le16(h + 4) | le16(h + 6) << 16, v, k;

        if (at > size || count > (size - at) / 8) {
            return -1;
        }
        for (v = 0; v < count; v++, n++) {
            for (k = 0; k < 3; k++) {
                int c = (short)le16(m + at + v * 8 + k * 2);

                out[k] = c < out[k] ? c : out[k];
                out[3 + k] = c > out[3 + k] ? c : out[3 + k];
            }
        }
    }
    return n > 0 ? 0 : -1;
}

static const char *name_or(const char *(*get)(int), int id, const char *fallback, char *buf, size_t size) {
    const char *s = get != NULL ? get(id) : NULL;

    if (s != NULL && s[0] != 0) {
        return s;
    }
    snprintf(buf, size, fallback, id);
    return buf;
}

/* whether the ground item an item gate hides (its link) is still there to take */
static int item_there(const PortAutomapThing *things, int n, int item) {
    int k;

    for (k = 0; k < n; k++) {
        if (things[k].source == PORT_AUTOMAP_THING_ITEM && things[k].index == item) {
            return things[k].state == ITEM_RESTING || things[k].state == ITEM_FALLING ||
                   things[k].state == ITEM_HIDDEN || things[k].state == ITEM_SCRIPTED;
        }
    }
    return 0;
}

/* ---- Kind 50: a mechanism, never a way through -------------------------------------------------------------------
 * The game's kind 50 (OBJECT_KIND_GATE) only plays its model's opening animation: objects_update swaps map blocks for
 * kinds 0 and 1 alone, and the player is held off an object by its type's body radius whatever its state
 * (object_find_in_reach, collision_query), so an open kind 50 lets no one through that a shut one stops. Examining it
 * starts the animation (player_examine: state 0 to 1), or it starts by itself near the player (modes 249, 250) or by
 * the area's script (0xf8). So the map calls every one a mechanism (the census lists each, docs/AUTOMAP.md "Mechanisms",
 * and the owner's tally in the dump): how it is worked is the second line */
#define GATE_MODE_BY_SCRIPT 0xf8
#define GATE_MODE_AUTO 249
#define GATE_MODE_AUTO_STAY_OPEN 250
#define GATE_MODE_STAY_OPEN 252

static const char *gate_name(const PortAutomapThing *t) {
    (void)t;
    return "Mechanism";
}

static const char *gate_noun(const PortAutomapThing *t) {
    (void)t;
    return "mechanism";
}

/* how a mechanism is worked, from params.door.mode (objects_load, objects_update) and its use radius */
static const char *gate_how(const PortAutomapThing *t) {
    switch (t->mode) {
    case GATE_MODE_AUTO:
        return "Moves when you come near";
    case GATE_MODE_AUTO_STAY_OPEN:
        return "Moves when you come near (once)";
    case GATE_MODE_BY_SCRIPT:
        return "Moved by a scripted event";
    default:
        if (t->no_use) {
            return "Out of reach: worked from elsewhere";
        }
        return t->mode == GATE_MODE_STAY_OPEN ? "Examine to open; stays open"
                                              : "Examine to open; shuts when you leave";
    }
}

static int group_members(const PortAutomapThing *things, int n, int group);
static void add_line(PortAutomapMarker *m, const char *line);

/* a door's, gate's, chest's or switch's marker and label. An item gate (kind 51, OBJECT_KIND_ITEM_GATE) is a chest:
 * opening it shows the ground item it hides (objects_update: ground_item_set_hidden), so a chest; empty once open with
 * its item taken. Without the items or hints cheat a locked chest does not name its key (what opens a chest tells
 * what is in it: docs/AUTOMAP.md "Hidden items"). A group gate (kind 52) is a switch: examining it opens it and,
 * examined again, shuts it (player_examine: state 0 to 1, held open to 3 unless mode 252), and as it opens or shuts
 * it opens or shuts every door and gate whose lock is its group (objects_update); it can be locked with a key as a door
 * (object_try_key takes kind 52: area 21's two, key 276, whose use the area's script answers) */
static void door(const PortAutomapThing *t, const PortAutomapThing *things, int n, const AmapNames *names, int cheats,
    PortAutomapMarker *m) {
    int is_door = t->kind == KIND_DOOR || t->kind == KIND_MODEL_DOOR, chest = t->kind == KIND_ITEM_GATE;
    int sw = t->kind == KIND_GROUP_GATE;
    const char *what = is_door ? "Door" : chest ? "Chest" : sw ? "Switch" : gate_name(t);
    const char *noun = is_door ? "door" : chest ? "chest" : sw ? "switch" : gate_noun(t);
    int open = t->state == DOOR_OPENING || t->state == DOOR_OPEN || t->state == DOOR_HELD_OPEN;
    char buf[64];

    m->kind = t->lock == LOCK_UNLOCKED ? PORT_AUTOMAP_MARK_DOOR : PORT_AUTOMAP_MARK_LOCKED_DOOR;
    if (t->kind == KIND_GATE) {
        m->kind = PORT_AUTOMAP_MARK_MECHANISM; /* (a mechanism, not a way through: above) */
    }
    /* it spans across the way it faces: facing (x, z) = (-sin h, cos h), so along (cos h, sin h) */
    m->angle = (float)t->yaw * (TWO_PI / 4096.0f);
    /* a door is drawn as a line across its way; a gate as an icon at its place (gates stand in alcoves and side
     * openings, often 512 past their block, and do not swap the blocks: their span is not known) */
    m->length = is_door ? AMAP_DOOR_WIDTH : 0.0f;
    if (open) {
        m->flags |= PORT_AUTOMAP_MARK_DONE;
    }
    if (t->lock == LOCK_UNLOCKED) {
        snprintf(m->text, sizeof m->text, "%s", what);
    } else if (t->lock == LOCK_FROM_FRONT || t->lock == LOCK_FROM_BACK) {
        snprintf(m->text, sizeof m->text, "Locked %s\nOpens from the %s side only", noun,
            t->lock == LOCK_FROM_FRONT ? "front" : "back");
    } else if (t->lock >= LOCK_GROUP_FIRST && t->lock <= LOCK_GROUP_LAST) {
        snprintf(m->text, sizeof m->text, "Locked %s\nOpened from elsewhere", noun);
    } else if (t->lock >= 0xfe || t->lock + KEY_ITEM_BASE > 313) {
        snprintf(m->text, sizeof m->text, "Locked %s\nNo key opens it", noun);
    } else if (chest && !(cheats & (AMAP_CHEAT_ITEMS | AMAP_CHEAT_HINTS))) {
        snprintf(m->text, sizeof m->text, "Locked %s\nNeeds a key", noun);
    } else {
        snprintf(m->text, sizeof m->text, t->kind == KIND_GATE ? "Locked %s\nNeeds %s" : "Locked %s\nKey: %s", noun,
            name_or(names->item, t->lock + KEY_ITEM_BASE, "Item %d", buf, sizeof buf));
    }
    if (sw && t->link != LOCK_UNLOCKED && group_members(things, n, t->link) > 0) {
        add_line(m, "Also opens and shuts other doors");
    } else if (!sw && !is_door && !chest && !(t->lock >= LOCK_GROUP_FIRST && t->lock <= LOCK_GROUP_LAST)) {
        add_line(m, gate_how(t)); /* (not one a switch works: the switch is how) */
    }
    if (open) {
        add_line(m, sw ? "On" : chest && t->link >= 0 && !item_there(things, n, t->link) ? "Empty" : "Open");
    }
}

static void add_line(PortAutomapMarker *m, const char *line);

/* a door of table A (SEQUENCE_DOOR_FIRST): drawn as a door, labelled with the passage of the event button it opens
 * (the nearest within a block and a half of it) */
static void sequence_door(const PortAutomapThing *t, const PortAutomapThing *things, int n, int here,
    const AmapNames *names, PortAutomapMarker *m) {
    const PortAutomapThing *way = NULL;
    double best = 6144.0 * 6144.0;
    char buf[64], line[96];
    int k;

    for (k = 0; k < n; k++) {
        const PortAutomapThing *p = &things[k];
        double dx, dz;

        if (p->source != PORT_AUTOMAP_THING_OBJECT || p->kind != KIND_PASSAGE || !p->arg) {
            continue;
        }
        dx = (double)p->x - t->x;
        dz = (double)p->z - t->z;
        if (dx * dx + dz * dz < best) {
            best = dx * dx + dz * dz;
            way = p;
        }
    }
    m->kind = PORT_AUTOMAP_MARK_DOOR;
    m->angle = (float)t->yaw * (TWO_PI / 4096.0f);
    m->length = AMAP_DOOR_WIDTH;
    snprintf(m->text, sizeof m->text, "Door");
    if (way != NULL) {
        m->way = (int)(way - things);
    }
    if (way != NULL && way->lock != here) {
        m->area = way->lock;
        snprintf(line, sizeof line, "To %s", name_or(names->area, way->lock, "Area %d", buf, sizeof buf));
        add_line(m, line);
    } else if (way != NULL) {
        add_line(m, "To another part of this area");
    }
    add_line(m, "Examine to open and go through");
}

/* "line" added to a label on a line of its own */
static void add_line(PortAutomapMarker *m, const char *line) {
    size_t at = strlen(m->text);

    if (line == NULL || line[0] == 0 || at + 2 >= sizeof m->text) {
        return;
    }
    snprintf(m->text + at, sizeof m->text - at, "%s%s", at > 0 ? "\n" : "", line);
}

/* ---- What the areas' scripts do (the secrets cheat) ------------------------------------------------------------
 * From the survey of every overlay in the decomp (src/maps/NNN_x: area NNN / 10), told only as what the code does:
 * the objects an area's script opens, unlocks, hides or starts (an object a script takes out or puts in later is
 * found from the game's memory instead: PortAutomapThing.absent), and the map blocks a script swaps. */
enum { BY_SCRIPT_OPENS, BY_SCRIPT_UNLOCKS, BY_SCRIPT_HIDES, BY_SCRIPT_STARTS, BY_SCRIPT_WATCHES };
static const struct {
    unsigned char area, index, what;
} by_script[] = {
    { 9, 5, BY_SCRIPT_HIDES }, { 9, 6, BY_SCRIPT_HIDES }, { 9, 7, BY_SCRIPT_HIDES }, { 9, 8, BY_SCRIPT_HIDES },
    { 15, 5, BY_SCRIPT_HIDES }, { 15, 6, BY_SCRIPT_HIDES }, { 15, 7, BY_SCRIPT_HIDES }, { 15, 8, BY_SCRIPT_HIDES },
    { 15, 9, BY_SCRIPT_HIDES },
    { 24, 2, BY_SCRIPT_UNLOCKS }, { 24, 3, BY_SCRIPT_OPENS },
    { 26, 0, BY_SCRIPT_STARTS },
    { 27, 16, BY_SCRIPT_OPENS }, { 27, 19, BY_SCRIPT_OPENS }, /* (27's #15: the key slot's, key_slots) */
    { 28, 1, BY_SCRIPT_OPENS }, { 28, 2, BY_SCRIPT_OPENS }, { 28, 3, BY_SCRIPT_OPENS }, { 28, 26, BY_SCRIPT_OPENS },
    { 30, 1, BY_SCRIPT_HIDES }, { 30, 2, BY_SCRIPT_HIDES }, { 30, 3, BY_SCRIPT_HIDES }, { 30, 4, BY_SCRIPT_HIDES },
    { 30, 5, BY_SCRIPT_HIDES }, { 30, 6, BY_SCRIPT_HIDES },
    /* the ones whose working a script answers (it reads their state: 062 map.c:63-84, 092 map.c:156-186, 202 map.c:22-111,
     * 212 map.c:82-158, 242 map.c:111-114) */
    { 6, 1, BY_SCRIPT_WATCHES }, { 6, 20, BY_SCRIPT_WATCHES }, { 9, 14, BY_SCRIPT_WATCHES }, { 9, 17, BY_SCRIPT_WATCHES },
    { 20, 33, BY_SCRIPT_WATCHES }, { 21, 2, BY_SCRIPT_WATCHES }, { 21, 3, BY_SCRIPT_WATCHES },
    { 21, 46, BY_SCRIPT_WATCHES }, { 24, 4, BY_SCRIPT_WATCHES },
};
static const char *const by_script_text[] = {
    "Opened by a scripted event (no key)",
    "Unlocked by a scripted event (no key)",
    "Hidden or shown by a scripted event",
    "Inactive until a scripted event starts it",
    "Starts a scripted event when used",
};
/* the map blocks a script swaps (272: records 38 and 330, src/maps/272_poisonous_cavern/map.c) */
static const struct {
    unsigned char area;
    unsigned short block;
} script_blocks[] = {
    { 27, 38 },
};

/* ---- Key slots (automap_markers.h) -------------------------------------------------------------------------------
 * Every overlay's item hook surveyed (the AreaHook after map_restore_progress in src/maps/NNN_x/header.c). The ones
 * that take an item at a thing in reach, put it in (a hidden ground item slides out: map_slide_ground_item) and set a
 * story flag are key slots:
 *   272 map_use_item_on_creature: item 303 at table A entry 48 (a slot in the wall, kind none): map_step_creature
 *       slides table C item 29 out, opens object 15 (map_open_object: the crystal coffin, radius 0, so never examined;
 *       mode 0xff: no other way opens it), entry 49 is freed; flag 14 (map_restore_progress)
 *   152 map_use_item_on_object: item 304 at object 4: map_update_events slides item 11 out, puts out objects 5-9 and
 *       changes the caverns' lights; flag 15
 *   172 map_use_item_on_object: item 298 at object 12: item 28 slides down, the creatures fade in again; flag 26
 *   262 map_use_item_on_object: item 297 at object 22 / 23: item 28 / 29 slides out and the things hidden with it
 *       drop (map_redrop_ground_item); event_flags2 bits 10 / 11
 * Not key slots: 102's (item 299 given to a person, entry 49, who leaves), 012's and 242's (the SACRED FEATHER sends
 * a creature away), 182's (item 305 anywhere: a warp) */
static const AmapKeySlot key_slots[] = {
    { 27, PORT_AUTOMAP_THING_CREATURE, 48, 303, 0, 14, 29, 15, AMAP_SLOT_OPENS },
    { 15, PORT_AUTOMAP_THING_OBJECT, 4, 304, 0, 15, 11, -1, AMAP_SLOT_CHANGES },
    { 17, PORT_AUTOMAP_THING_OBJECT, 12, 298, 0, 26, 28, -1, AMAP_SLOT_CHANGES },
    { 26, PORT_AUTOMAP_THING_OBJECT, 22, 297, 1, 10, 28, -1, AMAP_SLOT_GIVES },
    { 26, PORT_AUTOMAP_THING_OBJECT, 23, 297, 1, 11, 29, -1, AMAP_SLOT_GIVES },
};
#define KEY_SLOTS ((int)(sizeof key_slots / sizeof key_slots[0]))
#define SLOT_GROUP 0x100 /* a key slot's link on the map (PortAutomapMarker.group): SLOT_GROUP + its index */

int amap_key_slots(const AmapKeySlot **list) {
    *list = key_slots;
    return KEY_SLOTS;
}

int amap_key_slot(int area, int source, int index) {
    int i;

    for (i = 0; i < KEY_SLOTS; i++) {
        if (key_slots[i].area == area && key_slots[i].source == source && key_slots[i].index == index) {
            return i;
        }
    }
    return -1;
}

int amap_key_slot_flag(int area, int source, int index, int *word, int *bit) {
    int i = amap_key_slot(area, source, index);

    if (i >= 0) {
        *word = key_slots[i].flag_word;
        *bit = key_slots[i].flag_bit;
    }
    return i;
}

/* the key slot that opens object `index` of area `area`, -1 none */
static int slot_opening(int area, int index) {
    int i;

    for (i = 0; i < KEY_SLOTS; i++) {
        if (key_slots[i].area == area && key_slots[i].does == AMAP_SLOT_OPENS && key_slots[i].opens == index) {
            return i;
        }
    }
    return -1;
}

/* whether ground item `index` of area `area` is a key slot's own (the item shown once put in): not one to find */
static int slot_item(int area, int index) {
    int i;

    for (i = 0; i < KEY_SLOTS; i++) {
        if (key_slots[i].area == area && key_slots[i].shows == index) {
            return 1;
        }
    }
    return 0;
}

/* whether the key slot `slot` of the things has had its item put in, -1 when it is not among them */
static int slot_done(const PortAutomapThing *things, int n, int slot) {
    int k;

    for (k = 0; k < n; k++) {
        if (things[k].slot == slot + 1) {
            return things[k].slot_done != 0;
        }
    }
    return -1;
}

/* a key slot's marker: "Key slot", the item it takes (the game's own name, as a locked door's key), and once used
 * that it is in; the secrets cheat: what it works, linked to what it opens */
static void key_slot(const PortAutomapThing *t, const AmapNames *names, int cheats, PortAutomapMarker *m) {
    const AmapKeySlot *s = &key_slots[t->slot - 1];
    char buf[64], line[96];
    const char *item = name_or(names->item, s->item, "Item %d", buf, sizeof buf);

    m->kind = PORT_AUTOMAP_MARK_KEY_SLOT;
    m->angle = (float)t->yaw * (TWO_PI / 4096.0f);
    if (t->slot_done) {
        m->flags |= PORT_AUTOMAP_MARK_DONE;
        snprintf(m->text, sizeof m->text, "Key slot\n%s placed", item);
    } else {
        snprintf(m->text, sizeof m->text, "Key slot\nNeeds %s", item);
    }
    if (cheats & AMAP_CHEAT_SECRETS) {
        if (s->does == AMAP_SLOT_OPENS) {
            m->group = SLOT_GROUP + (t->slot - 1);
            m->flags |= PORT_AUTOMAP_MARK_OPENER;
            add_line(m, "Opens a mechanism (linked)");
        } else {
            snprintf(line, sizeof line, "%s", s->does == AMAP_SLOT_GIVES ? "Its cutscene reveals items"
                                                                         : "Its cutscene changes the area");
            add_line(m, line);
        }
    }
}

static const char *script_line(int area, int index) {
    size_t i;

    for (i = 0; i < sizeof by_script / sizeof by_script[0]; i++) {
        if (by_script[i].area == area && by_script[i].index == index) {
            return by_script_text[by_script[i].what];
        }
    }
    return NULL;
}

/* ---- Items not lying plainly on the ground (docs/AUTOMAP.md "Hidden items") ------------------------------------
 * The owner's rule: without the items cheat the map shows only what the player can see lying there and pick up. The
 * data says most of it: a ground item hidden (state 4: not drawn) or moved by an overlay (state 5: drawn, but
 * ground_item_find_in_reach takes states 1 and 2 only), one of an item type with no pick-up reach (ItemType.pickup_radius
 * 0: never offered), and one a shut item gate (a chest, params.b[4]) hides. What the data does not say is in the
 * overlays' code alone: the items a person hands over in a scene and the ones an overlay keeps out of reach (its restore
 * hook hides or moves them, so a browsed area, read off the disc, would show them resting). Transcribed from the survey
 * of every overlay's table C references (src/maps/NNN_x), as by_script and key_slots are:
 *   022 hand_over_item.c: item 5 (or 6, once 5 is collected) rides creature 48's hand and is picked up for the player
 *   092 offer_item.c: item 5 (restore hides it) is put before the player and picked up for him
 *   112 step_creature.c: item 7 (restore hides it) is handed over by the creature of type 5
 *   212 map.c, slide_ground_item.c: items 28 and 29 (restore hides them) are carried by objects 46 and 2 (state 5)
 *   262 map_hand_over_item: item 5 rides creature 48's hand; restore hides 7-10 until a key slot's scene drops them
 *       again as a creature's drop (map_redrop_ground_item)
 *   272 restore: items 10 and 11 (state 5) lie in the crystal coffin until the key slot's scene (flag 14), whose
 *       map_hand_over_item hands one over; then the other loads as any item. Item 28 (state 4, then 5) is the
 *       take-equipment scene's
 *   282 doors.c: item 2 (restore hides it) drops out of object 26 as it opens (map_open_object_drop_item) */
enum { HELD_SCENE, HELD_SCRIPT, HELD_INSIDE };
static const struct {
    unsigned char area, item, why;
    signed char until_slot;   /* an ordinary item once this key slot (key_slots) has its item, -1 never */
    signed char until_object; /* HELD_INSIDE: the object it is in; an ordinary item once that stands open */
} held_items[] = {
    { 2, 5, HELD_SCENE, -1, -1 }, { 2, 6, HELD_SCENE, -1, -1 },
    { 9, 5, HELD_SCENE, -1, -1 },
    { 11, 7, HELD_SCENE, -1, -1 },
    { 21, 28, HELD_SCRIPT, -1, -1 }, { 21, 29, HELD_SCRIPT, -1, -1 },
    { 26, 5, HELD_SCENE, -1, -1 }, { 26, 7, HELD_SCRIPT, -1, -1 }, { 26, 8, HELD_SCRIPT, -1, -1 },
    { 26, 9, HELD_SCRIPT, -1, -1 }, { 26, 10, HELD_SCRIPT, -1, -1 },
    { 27, 10, HELD_SCENE, 0, -1 }, { 27, 11, HELD_SCENE, 0, -1 }, { 27, 28, HELD_SCRIPT, -1, -1 },
    { 28, 2, HELD_INSIDE, -1, 26 },
};

static int thing_open(int state) {
    return state == DOOR_OPENING || state == DOOR_OPEN || state == DOOR_HELD_OPEN;
}

/* the object `index` of the things: it, or NULL */
static const PortAutomapThing *object_at(const PortAutomapThing *things, int n, int index) {
    int k;

    for (k = 0; k < n; k++) {
        if (things[k].source == PORT_AUTOMAP_THING_OBJECT && things[k].index == index) {
            return &things[k];
        }
    }
    return NULL;
}

int amap_item_held(int area, int item) {
    size_t i;

    for (i = 0; i < sizeof held_items / sizeof held_items[0]; i++) {
        if (held_items[i].area == area && held_items[i].item == item) {
            return (int)i;
        }
    }
    return -1;
}

/* why ground item `t` (of area `here`, among the things) is not one lying plainly there to pick up, or NULL */
int amap_object_lid(const PortAutomapThing *t) {
    int high, wide;

    if (t->source != PORT_AUTOMAP_THING_OBJECT || (t->kind != KIND_DOOR && t->kind != KIND_MODEL_DOOR) ||
        !t->has_extent) {
        return 0;
    }
    high = t->extent[4] - t->extent[1];
    wide = t->extent[3] - t->extent[0] > t->extent[5] - t->extent[2] ? t->extent[3] - t->extent[0]
                                                                       : t->extent[5] - t->extent[2];
    if (high > AMAP_LID_HIGH || wide < 2 * high) {
        return 0; /* (it stands: a door in a doorway) */
    }
    /* opened by examining it: not by itself near the player (249, 250), the area's script (0xf8), a lock group (area
     * 3's six floor plates, groups 0xf0-0xf3) or nothing (use radius 0) */
    return t->mode != 249 && t->mode != 250 && t->mode != 0xf8 && t->use_radius > 0 &&
           !(t->lock >= LOCK_GROUP_FIRST && t->lock <= LOCK_GROUP_LAST);
}

int amap_object_secret_door(const PortAutomapThing *t) {
    if (t->source != PORT_AUTOMAP_THING_OBJECT || (t->kind != KIND_DOOR && t->kind != KIND_MODEL_DOOR) ||
        t->wall_share < AMAP_SECRET_WALL_SHARE || amap_object_lid(t)) {
        return 0;
    }
    /* opened by examining it, as a lid (amap_object_lid) */
    return t->mode != 249 && t->mode != 250 && t->mode != 0xf8 && t->use_radius > 0 &&
           !(t->lock >= LOCK_GROUP_FIRST && t->lock <= LOCK_GROUP_LAST);
}

/* a shut secret lid the item lies under: within the lid's reach across (its model's farthest corner from its origin)
 * and from 512 over its origin to 2048 under it (area 4's CUNES, item 4, lies 768 under grave 19); NULL none */
static const PortAutomapThing *lid_over(const PortAutomapThing *t, const PortAutomapThing *things, int n) {
    int k;

    for (k = 0; k < n; k++) {
        const PortAutomapThing *o = &things[k];
        float dx, dz, r = 0.0f;
        int c, dy;

        if (!amap_object_lid(o) || thing_open(o->state)) {
            continue;
        }
        for (c = 0; c < 6; c++) {
            if (c != 1 && c != 4) {
                r = (float)abs(o->extent[c]) > r ? (float)abs(o->extent[c]) : r;
            }
        }
        dx = (float)(t->x - o->x);
        dz = (float)(t->z - o->z);
        dy = t->y - o->y;
        if (dx * dx + dz * dz <= r * r && dy >= -512 && dy <= 2048) {
            return o;
        }
    }
    return NULL;
}

static const char *item_hidden(const PortAutomapThing *t, const PortAutomapThing *things, int n, int here) {
    int k, h;

    if (lid_over(t, things, n) != NULL) {
        return "Under a lid until opened";
    }
    if (t->index < 32) {
        for (k = 0; k < n; k++) { /* (in a chest: an item gate's, while it is shut) */
            if (things[k].source == PORT_AUTOMAP_THING_OBJECT && things[k].kind == KIND_ITEM_GATE &&
                things[k].link == t->index && !thing_open(things[k].state)) {
                return "Inside a chest";
            }
        }
        h = amap_item_held(here, t->index);
        if (h >= 0) {
            const PortAutomapThing *o = held_items[h].until_object >= 0
                                            ? object_at(things, n, held_items[h].until_object) : NULL;
            int freed = (held_items[h].until_slot >= 0 && slot_done(things, n, held_items[h].until_slot) > 0) ||
                        (o != NULL && thing_open(o->state));

            if (!freed) {
                return held_items[h].why == HELD_SCENE    ? "Given in a cutscene, not picked up here"
                       : held_items[h].why == HELD_INSIDE ? "Inside something a scripted event opens"
                                                          : "Given by a scripted event, not picked up here";
            }
        }
    }
    if (t->state == ITEM_HIDDEN) {
        return "Hidden: not picked up here";
    }
    if (t->state == ITEM_SCRIPTED) {
        return "Moved by a scripted event: cannot be picked up";
    }
    if (t->no_pickup) {
        return "Cannot be picked up";
    }
    return NULL;
}

/* params.door.mode of a door or gate that opens without the player: by itself near him (objects_update, state 0:
 * DOOR_MODE_AUTO, DOOR_MODE_AUTO_STAY_OPEN) or by the area's script (0xf8: objects_load's state 11, the script's 12) */
#define MODE_AUTO 249
#define MODE_AUTO_STAY_OPEN 250
#define MODE_BY_SCRIPT 0xf8

int amap_object_area_trigger(const PortAutomapThing *t, int area) {
    return t->source == PORT_AUTOMAP_THING_OBJECT && t->kind == KIND_PASSAGE && t->lock == area && !t->arg;
}

int amap_object_fixed(const PortAutomapThing *t, const PortAutomapThing *things, int n, int area) {
    int k;

    if (t->source != PORT_AUTOMAP_THING_OBJECT || !t->no_use || t->slot != 0 ||
        (t->kind != KIND_DOOR && t->kind != KIND_MODEL_DOOR && t->kind != KIND_GATE && t->kind != KIND_ITEM_GATE)) {
        return 0;
    }
    if (t->mode == MODE_AUTO || t->mode == MODE_AUTO_STAY_OPEN || t->mode == MODE_BY_SCRIPT ||
        script_line(area, t->index) != NULL || slot_opening(area, t->index) >= 0) {
        return 0;
    }
    for (k = 0; k < n; k++) { /* (a group gate opens and shuts the doors and gates of its group: objects_update) */
        if (things[k].source == PORT_AUTOMAP_THING_OBJECT && things[k].kind == KIND_GROUP_GATE &&
            things[k].link == t->lock) {
            return 0;
        }
    }
    return 1;
}

int amap_markers_secrets(int area, const unsigned char *records, int cheats, PortAutomapMarker *out, int max) {
    size_t i;
    int count = 0;

    if (!(cheats & AMAP_CHEAT_SECRETS) || records == NULL) {
        return 0;
    }
    for (i = 0; i < sizeof script_blocks / sizeof script_blocks[0] && count < max; i++) {
        const unsigned char *r = records + script_blocks[i].block * 12;
        PortAutomapMarker *m;

        if (script_blocks[i].area != area || r[8] == 255) {
            continue;
        }
        m = &out[count++];
        memset(m, 0, sizeof *m);
        m->kind = PORT_AUTOMAP_MARK_SECRET;
        m->flags = PORT_AUTOMAP_MARK_CHEAT;
        m->area = m->group = m->way = m->source = m->index = m->thing = -1;
        /* the block's middle (collision_source_positions: cell << 12, y from cell_y and y_offset) */
        m->x = (float)((r[8] << 12) + 2048);
        m->y = (float)((r[9] << 12) + (r[11] - 128) * 128);
        m->z = (float)((r[10] << 12) + 2048);
        snprintf(m->text, sizeof m->text, "The map changes here\nA scripted event swaps this section");
        if (cheats & AMAP_CHEAT_IDS) {
            char line[48];

            snprintf(line, sizeof line, "(block #%d in area %d)", script_blocks[i].block, area);
            add_line(m, line);
        }
    }
    return count;
}

/* a lock group's doors and gates as a group gate opens them (objects_update: kinds 0 and 50, the lock its group) */
static int group_members(const PortAutomapThing *things, int n, int group) {
    int i, k = 0;

    for (i = 0; i < n; i++) {
        k += things[i].source == PORT_AUTOMAP_THING_OBJECT && (things[i].kind == KIND_DOOR || things[i].kind == KIND_GATE) &&
             things[i].lock == group;
    }
    return k;
}

int amap_markers_build(const PortAutomapThing *things, int n, int here, const AmapNames *names, int cheats,
    PortAutomapMarker *out, int max) {
    int i, count = 0;

    for (i = 0; i < n && count < max; i++) {
        const PortAutomapThing *t = &things[i];
        PortAutomapMarker *m = &out[count];
        const char *hint = names->hint != NULL ? names->hint(here, t->source, t->index) : NULL;
        /* the hints cheat shows what the guide has a hint for, even where only a cheat would */
        int guided = hint != NULL && (cheats & AMAP_CHEAT_HINTS);
        int note = names->note != NULL ? names->note(here, t->source, t->index) : AMAP_NOTE_NONE;
        char buf[64];

        memset(m, 0, sizeof *m);
        m->x = (float)t->x;
        m->y = (float)t->y;
        m->z = (float)t->z;
        m->thing = i;
        m->area = -1;
        m->group = -1;
        m->way = -1;
        m->source = t->source;
        m->index = t->index;
        if (t->slot > 0 && t->slot <= KEY_SLOTS && key_slots[t->slot - 1].area == here &&
            (t->source == PORT_AUTOMAP_THING_OBJECT || t->source == PORT_AUTOMAP_THING_CREATURE)) {
            /* a key slot (key_slots): a creature (area 27's #48, no kind of its own) or an object of kind none */
            key_slot(t, names, cheats, m);
        } else switch (t->source) {
        case PORT_AUTOMAP_THING_OBJECT:
            if (!amap_object_marked(t->kind, t->mode) || note == AMAP_NOTE_SCENERY) {
                continue; /* (scenery: the owner's notes say so where the data cannot, area 6's falling body) */
            }
            if (amap_object_fixed(t, things, n, here)) {
                continue; /* (a prop nothing works: area 28's carts on their rails, type 200, were "Locked gate") */
            }
            if (slot_opening(here, t->index) >= 0) {
                /* what a key slot opens (area 27's crystal coffin, a gate of the game's no examine opens): a
                 * mechanism, open once the slot has its item or the game holds it open */
                int s = slot_opening(here, t->index), done = slot_done(things, n, s);

                m->kind = PORT_AUTOMAP_MARK_MECHANISM;
                m->angle = (float)t->yaw * (TWO_PI / 4096.0f);
                if (done > 0 || t->state == DOOR_OPENING || t->state == DOOR_OPEN || t->state == DOOR_HELD_OPEN) {
                    m->flags |= PORT_AUTOMAP_MARK_DONE;
                    snprintf(m->text, sizeof m->text, "Mechanism\nOpen");
                } else {
                    snprintf(m->text, sizeof m->text, "Mechanism\nOpened by the key slot nearby");
                }
                if (cheats & AMAP_CHEAT_SECRETS) {
                    m->group = SLOT_GROUP + s;
                    add_line(m, "Opened by its key slot (linked)");
                }
                break;
            }
            switch (t->kind) {
            case KIND_DOOR:
            case KIND_MODEL_DOOR:
            case KIND_GATE:
            case KIND_ITEM_GATE:
            case KIND_GROUP_GATE:
                door(t, things, n, names, cheats, m);
                if (note == AMAP_NOTE_HIDDEN) {
                    /* the owner's notes: nothing shows it is a gate or switch until it is opened (area 6's #6, a
                     * stretch of wall that works #7, a corpse that falls); before that only with the secrets cheat,
                     * faint */
                    if (!(m->flags & PORT_AUTOMAP_MARK_DONE)) {
                        if (!(cheats & AMAP_CHEAT_SECRETS) && !guided) {
                            continue;
                        }
                        m->flags |= PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_CHEAT | PORT_AUTOMAP_MARK_HIDDEN;
                        add_line(m, "Hidden until opened");
                    }
                } else if ((note == AMAP_NOTE_SECRET_DOOR && (t->kind == KIND_DOOR || t->kind == KIND_MODEL_DOOR)) ||
                    amap_object_secret_door(t)) {
                    /* a secret door (amap_object_secret_door, or the owner's notes): a wall to the eye until it is
                     * found (opened, or its doorway walked through); before that only with the secrets cheat, faint */
                    if (!(m->flags & PORT_AUTOMAP_MARK_DONE) && !t->found) {
                        if (!(cheats & AMAP_CHEAT_SECRETS) && !guided) {
                            continue;
                        }
                        m->flags |= PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_CHEAT | PORT_AUTOMAP_MARK_HIDDEN;
                        snprintf(m->text, sizeof m->text, "Secret door\nLooks like a wall; not found yet");
                    } else if (cheats & AMAP_CHEAT_SECRETS) {
                        add_line(m, "Secret door (looks like a wall)");
                    }
                } else if (amap_object_lid(t)) {
                    /* a secret lid (a grave's slab): it lies flat, no door to the eye. Before it is opened only with
                     * the secrets cheat, faint; open, a lid */
                    if (!thing_open(t->state)) {
                        if (!(cheats & AMAP_CHEAT_SECRETS) && !guided) {
                            continue;
                        }
                        m->flags |= PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_CHEAT | PORT_AUTOMAP_MARK_HIDDEN;
                        snprintf(m->text, sizeof m->text, "Secret lid\nCovers something; not opened yet");
                    } else {
                        snprintf(m->text, sizeof m->text, "Lid\nOpen");
                    }
                }
                break;
            case KIND_WARP:
            case KIND_WALK_IN_WARP:
                m->kind = PORT_AUTOMAP_MARK_EXIT;
                m->area = t->lock;
                snprintf(m->text, sizeof m->text, "To %s\n%s",
                    name_or(names->area, t->lock, "Area %d", buf, sizeof buf),
                    t->kind == KIND_WARP ? "Exit (examine)" : "Exit (walk in)");
                break;
            case KIND_PASSAGE:
                /* its cell (position >> 12) is where it takes the player: the marker in its middle */
                m->kind = PORT_AUTOMAP_MARK_EXIT;
                m->area = t->lock;
                m->x = (float)((t->x >> 12) * 4096 + 2048);
                m->z = (float)((t->z >> 12) * 4096 + 2048);
                if (t->lock == here && t->arg) {
                    /* (the area loaded again: a lift or passage to another part of it) */
                    snprintf(m->text, sizeof m->text, "Passage within this area\n(examine)");
                    break;
                }
                if (amap_object_area_trigger(t, here)) {
                    /* the area loaded again from a cell with no event button: beside a door of the event button (the
                     * cell its sequence may leave the player in), nothing there to see or use: no marker, cheats or
                     * not (the owner, 12-07: under the secrets cheat it only cluttered the doors) */
                    continue;
                }
                snprintf(m->text, sizeof m->text, "To %s\n%s",
                    name_or(names->area, t->lock, "Area %d", buf, sizeof buf),
                    t->arg ? "Passage (examine)" : "Passage");
                break;
            case KIND_SAVE_POINT:
                m->kind = PORT_AUTOMAP_MARK_SAVE;
                snprintf(m->text, sizeof m->text, "Save point");
                break;
            case KIND_HEALING:
                m->kind = PORT_AUTOMAP_MARK_HEALING;
                snprintf(m->text, sizeof m->text, "Healing point\nRestores all HP");
                break;
            case KIND_MESSAGE:
                m->kind = PORT_AUTOMAP_MARK_MESSAGE;
                snprintf(m->text, sizeof m->text, "Message stone\nRead from the front");
                break;
            default:
                continue;
            }
            /* taken out by the area's script for now: only with the secrets cheat, faint */
            if (t->absent) {
                if (!(cheats & AMAP_CHEAT_SECRETS) && !guided) {
                    continue;
                }
                m->flags |= PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_CHEAT;
                add_line(m, "Not here now: a scripted event removes it or adds it later");
            }
            if (cheats & AMAP_CHEAT_SECRETS) {
                add_line(m, script_line(here, t->index));
                if (m->kind == PORT_AUTOMAP_MARK_DOOR || m->kind == PORT_AUTOMAP_MARK_LOCKED_DOOR ||
                    m->kind == PORT_AUTOMAP_MARK_MECHANISM) {
                    if (t->kind == KIND_GROUP_GATE && t->link >= LOCK_GROUP_FIRST && t->link <= LOCK_GROUP_LAST) {
                        int k = group_members(things, n, t->link);

                        m->group = t->link;
                        m->flags |= PORT_AUTOMAP_MARK_OPENER;
                        snprintf(buf, sizeof buf, "Works %d door%s and mechanism%s (linked)", k, k == 1 ? "" : "s",
                            k == 1 ? "" : "s");
                        add_line(m, buf);
                    } else if ((t->kind == KIND_DOOR || t->kind == KIND_GATE) && t->lock >= LOCK_GROUP_FIRST &&
                               t->lock <= LOCK_GROUP_LAST) {
                        m->group = t->lock;
                        add_line(m, "A switch works it (linked)");
                    }
                }
            }
            if (t->kind == KIND_ITEM_GATE && (cheats & AMAP_CHEAT_ITEMS) && t->link >= 0) {
                int k;

                for (k = 0; k < n; k++) {
                    if (things[k].source == PORT_AUTOMAP_THING_ITEM && things[k].index == t->link) {
                        char line[96];

                        snprintf(line, sizeof line, "Contains %s",
                            name_or(names->item, things[k].kind, "Item %d", buf, sizeof buf));
                        add_line(m, line);
                        break;
                    }
                }
                if (k == n && !(m->flags & PORT_AUTOMAP_MARK_DONE)) {
                    add_line(m, "Empty"); /* (shut, with no item in it: open ones say so themselves) */
                }
            }
            break;
        case PORT_AUTOMAP_THING_ITEM: {
            const char *why;

            if (t->index < 32 && slot_item(here, t->index)) {
                continue; /* (the item a key slot shows once it is put in: its own marker says so) */
            }
            if (t->state != ITEM_RESTING && t->state != ITEM_FALLING && t->state != ITEM_SCRIPTED &&
                t->state != ITEM_HIDDEN) {
                continue;
            }
            /* only what lies plainly on the ground shows without the items cheat (docs/AUTOMAP.md "Hidden items") */
            why = item_hidden(t, things, n, here);
            if (why != NULL) {
                if (!(cheats & AMAP_CHEAT_ITEMS) && !guided) {
                    continue;
                }
                m->flags |= PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_CHEAT;
            }
            m->kind = PORT_AUTOMAP_MARK_ITEM;
            snprintf(m->text, sizeof m->text, "%s", name_or(names->item, t->kind, "Item %d", buf, sizeof buf));
            add_line(m, why);
            break;
        }
        case PORT_AUTOMAP_THING_CREATURE: {
            if (t->index >= SEQUENCE_DOOR_FIRST) {
                sequence_door(t, things, n, here, names, m);
                break;
            }
            {
            int talks = (t->flags & CREATURE_TALKS) != 0;
            int there = t->state == CREATURE_ACTIVE || t->state == CREATURE_ACTIVE_NEAR || t->state == CREATURE_DYING;
            int waiting = t->state == CREATURE_WAITING;
            int cheat = (cheats & AMAP_CHEAT_CREATURES) || guided;
            const char *name;

            /* there now: people always, creatures with the cheat; waiting to spawn: with the cheat, faint */
            if (!(there && (talks || cheat)) && !(waiting && cheat)) {
                continue;
            }
            m->kind = talks ? PORT_AUTOMAP_MARK_PERSON : PORT_AUTOMAP_MARK_ENEMY;
            if (!talks || waiting) {
                m->flags |= PORT_AUTOMAP_MARK_CHEAT;
            }
            if (waiting) {
                m->flags |= PORT_AUTOMAP_MARK_FAINT;
            }
            if (talks) {
                name = t->kind != 0xffff ? name_or(names->creature, t->kind, "Person", buf, sizeof buf) : "Person";
                snprintf(m->text, sizeof m->text, "%s\n%s", name, waiting ? "Not here now" : "Someone to talk to");
            } else {
                /* the name once the creature book has it (the plan's N2), or with the creatures cheat anyway */
                name = (t->known || (cheats & AMAP_CHEAT_CREATURES)) && t->kind != 0xffff
                           ? name_or(names->creature, t->kind, "Creature", buf, sizeof buf)
                           : "Creature";
                if (waiting) {
                    snprintf(m->text, sizeof m->text, "%s\nNot here now; may appear later", name);
                } else {
                    snprintf(m->text, sizeof m->text, "%s\nHP %d / %d", name, t->hp, t->max_hp);
                }
                if (!t->known) {
                    add_line(m, "Not in your creature book yet");
                }
                if (cheats & AMAP_CHEAT_ITEMS) {
                    int d;

                    for (d = 0; d < 3; d++) {
                        if (t->drops[d] != 0xffff && t->drop_chances[d] > 0) {
                            char line[96];

                            snprintf(line, sizeof line, "May drop %s (%d%%)",
                                name_or(names->item, t->drops[d], "Item %d", buf, sizeof buf), t->drop_chances[d]);
                            add_line(m, line);
                        }
                    }
                }
            }
            }
            break;
        }
        default:
            continue;
        }
        if (hint != NULL) {
            m->flags |= PORT_AUTOMAP_MARK_HINT;
            if (cheats & AMAP_CHEAT_HINTS) {
                add_line(m, hint);
            }
        }
        if (cheats & AMAP_CHEAT_IDS) {
            char line[48];

            snprintf(line, sizeof line, "(%s #%d in area %d)",
                t->source == PORT_AUTOMAP_THING_OBJECT ? "object" : t->source == PORT_AUTOMAP_THING_ITEM ? "item"
                                                                                                          : "creature",
                t->index, here);
            add_line(m, line);
        }
        count++;
    }
    return count;
}

int amap_markers_shown(PortAutomapMarker *list, int n, const PortAutomapThing *things, int cheats) {
    int i, count = 0;

    for (i = 0; i < n; i++) {
        const PortAutomapMarker *m = &list[i];
        const PortAutomapThing *t = m->thing >= 0 ? &things[m->thing] : NULL;
        int works = m->kind == PORT_AUTOMAP_MARK_MECHANISM || m->kind == PORT_AUTOMAP_MARK_KEY_SLOT ||
                    (t != NULL && t->source == PORT_AUTOMAP_THING_OBJECT && t->kind == KIND_GROUP_GATE);
        int shown = m->kind == PORT_AUTOMAP_MARK_ITEM ? (cheats & AMAP_CHEAT_ITEMS) != 0
                    : works ? (cheats & AMAP_CHEAT_MECHANISMS) || ((cheats & AMAP_CHEAT_SECRETS) && m->group >= 0)
                            : 1;

        if (shown || ((cheats & AMAP_CHEAT_HINTS) && (m->flags & PORT_AUTOMAP_MARK_HINT))) {
            if (count != i) {
                list[count] = *m;
            }
            count++;
        }
    }
    return count;
}

int amap_markers_hazards(const PortAutomapPlan *plan, int reveal, PortAutomapMarker *out, int max) {
    long cells, c;
    int count = 0, n, k;

    if (plan == NULL || plan->layers == NULL) {
        return 0;
    }
    cells = (long)plan->width * plan->height;
    for (c = 0; c < cells; c++) {
        for (n = 0; n < PORT_AUTOMAP_LAYERS && plan->layers[c * PORT_AUTOMAP_LAYERS + n].y != PORT_AUTOMAP_NO_Y; n++) {
            const PortAutomapLayer *l = &plan->layers[c * PORT_AUTOMAP_LAYERS + n];
            int block = l->block;
            double sx = 0.0, sz = 0.0, best = 1e30;
            long m, cnt = 0, pick = -1;
            int pick_n = 0;

            if (l->kind != PORT_AUTOMAP_DEATH || !(reveal || (plan->seen[c] >> n & 1))) {
                continue;
            }
            for (k = 0; k < count; k++) {
                if (out[k].index == block) {
                    break; /* (this block's marker is made) */
                }
            }
            if (k < count || count >= max) {
                continue;
            }
            /* the block's deadly floors seen: their middle, then the one nearest it */
            for (m = c; m < cells; m++) {
                int q;

                for (q = 0; q < PORT_AUTOMAP_LAYERS && plan->layers[m * PORT_AUTOMAP_LAYERS + q].y != PORT_AUTOMAP_NO_Y; q++) {
                    const PortAutomapLayer *o = &plan->layers[m * PORT_AUTOMAP_LAYERS + q];

                    if (o->kind == PORT_AUTOMAP_DEATH && o->block == block && (reveal || (plan->seen[m] >> q & 1))) {
                        sx += (double)(m % plan->width);
                        sz += (double)(m / plan->width);
                        cnt++;
                    }
                }
            }
            sx /= (double)cnt;
            sz /= (double)cnt;
            for (m = c; m < cells; m++) {
                int q;

                for (q = 0; q < PORT_AUTOMAP_LAYERS && plan->layers[m * PORT_AUTOMAP_LAYERS + q].y != PORT_AUTOMAP_NO_Y; q++) {
                    const PortAutomapLayer *o = &plan->layers[m * PORT_AUTOMAP_LAYERS + q];
                    double dx = (double)(m % plan->width) - sx, dz = (double)(m / plan->width) - sz;

                    if (o->kind == PORT_AUTOMAP_DEATH && o->block == block && (reveal || (plan->seen[m] >> q & 1)) &&
                        dx * dx + dz * dz < best) {
                        best = dx * dx + dz * dz;
                        pick = m;
                        pick_n = q;
                    }
                }
            }
            {
                PortAutomapMarker *h = &out[count++];

                memset(h, 0, sizeof *h);
                h->kind = PORT_AUTOMAP_MARK_HAZARD;
                h->area = h->group = h->way = h->thing = -1;
                h->source = -1;
                h->index = block; /* (the map block: one marker each) */
                h->x = plan->x0 + ((float)(pick % plan->width) + 0.5f) * PORT_AUTOMAP_CELL;
                h->z = plan->z0 + ((float)(pick / plan->width) + 0.5f) * PORT_AUTOMAP_CELL;
                h->y = (float)plan->layers[pick * PORT_AUTOMAP_LAYERS + pick_n].y;
                snprintf(h->text, sizeof h->text, "Deadly drop\nInstant death: spikes below");
            }
        }
    }
    return count;
}

/* the layer of a cell nearest under (or a little over) y, -1 none */
static int floor_near(const PortAutomapPlan *p, long cell, int y, int *dist) {
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n, best = -1, best_d = 0x7fffffff;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        int d = l[n].y - y; /* positive: the floor is under it */

        d = d < -600 ? (-600 - d) * 4 + 600 : d < 0 ? -d : d; /* (floors over it count less) */
        if (d < best_d) {
            best_d = d;
            best = n;
        }
    }
    *dist = best_d;
    return best;
}

int amap_markers_place(PortAutomapMarker *list, int n, const PortAutomapPlan *plan, int reveal) {
    unsigned char room[PORT_AUTOMAP_THINGS], *seen_of = n > PORT_AUTOMAP_THINGS ? malloc((size_t)n) : room;
    int i, k, kept = 0;

    if (seen_of == NULL) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        PortAutomapMarker *m = &list[i];
        float cx = m->x, cz = m->z;
        int ci, cj, di, dj, seen = reveal, best_d = 0x7fffffff, floor_y = PORT_AUTOMAP_NO_Y;
        /* a door: its floor is one of its sides', beyond the gap of its doorway (amap_door_span): within 4 cells */
        int reach = m->length > 0.0f ? 4 : 2;

        seen_of[i] = 0;
        if (plan == NULL || plan->layers == NULL) {
            seen_of[i] = (unsigned char)(reveal != 0);
            continue;
        }
        ci = (int)floorf((cx - plan->x0) / PORT_AUTOMAP_CELL);
        cj = (int)floorf((cz - plan->z0) / PORT_AUTOMAP_CELL);
        /* its floor: the nearest within 2 cells, a cell farther counting as 256 more */
        for (dj = -reach; dj <= reach; dj++) {
            for (di = -reach; di <= reach; di++) {
                int i2 = ci + di, j2 = cj + dj, d, k;
                long cell;

                if (i2 < 0 || j2 < 0 || i2 >= plan->width || j2 >= plan->height) {
                    continue;
                }
                cell = (long)j2 * plan->width + i2;
                k = floor_near(plan, cell, (int)m->y, &d);
                if (k < 0) {
                    continue;
                }
                d += (abs(di) + abs(dj)) * (reach > 2 ? 64 : 256);
                if (d < best_d && d < 4000) {
                    best_d = d;
                    floor_y = plan->layers[cell * PORT_AUTOMAP_LAYERS + k].y;
                }
                if (!seen && d < 2400 && (plan->seen[cell] & (1u << k))) {
                    seen = 1;
                }
            }
        }
        if (floor_y != PORT_AUTOMAP_NO_Y) {
            m->y = (float)floor_y;
        }
        seen_of[i] = (unsigned char)(seen != 0);
    }
    /* a passage opened by a door of table A stands on the door (amap_markers_fit): it is found with the door. Its own
     * look reaches only 2 cells, and the door's floors are its two sides, beyond the 3-4 cell gap of its doorway, the
     * far side not seen before the player goes through: the door showed and its way out did not (area 0's door to
     * area 4, the owner's report 12-07) */
    for (i = 0; i < n; i++) {
        if (list[i].way < 0 || list[i].source != PORT_AUTOMAP_THING_CREATURE || !seen_of[i]) {
            continue;
        }
        for (k = 0; k < n; k++) {
            if (list[k].thing == list[i].way && list[k].source == PORT_AUTOMAP_THING_OBJECT && !seen_of[k]) {
                seen_of[k] = 1;
                list[k].y = list[i].y;
            }
        }
    }
    for (i = 0; i < n; i++) {
        if (seen_of[i]) {
            list[kept++] = list[i];
        }
    }
    if (seen_of != room) {
        free(seen_of);
    }
    return kept;
}

/* the rank amap_markers_pick gives a marker: lower wins */
static int pick_rank(int kind) {
    switch (kind) {
    case PORT_AUTOMAP_MARK_EXIT:
        return 0;
    case PORT_AUTOMAP_MARK_PERSON:
    case PORT_AUTOMAP_MARK_ENEMY:
    case PORT_AUTOMAP_MARK_HAZARD:
        return 1; /* (drawn over the rest) */
    case PORT_AUTOMAP_MARK_DOOR:
    case PORT_AUTOMAP_MARK_LOCKED_DOOR:
        return 3; /* (drawn under the rest) */
    default:
        return 2;
    }
}

int amap_markers_pick(const PortAutomapMarker *list, const float *d2, int n, float reach2) {
    int i, best = -1, best_rank = 4;
    float best_d = 0.0f;

    for (i = 0; i < n; i++) {
        int rank = pick_rank(list[i].kind);

        if (d2[i] >= reach2) {
            continue;
        }
        if (best < 0 || rank < best_rank || (rank == best_rank && d2[i] < best_d)) {
            best = i;
            best_rank = rank;
            best_d = d2[i];
        }
    }
    return best;
}

/* a passage's floor: the one nearest its cell's middle (cx, cz) within the cell (4096 square; entering any of it
 * takes the player, objects_update), nearest height y; 0 and (x, y, z), or -1 when its cell has no floor */
static int passage_floor(const PortAutomapPlan *p, float cx, float cz, int y, float *x, int *fy, float *z) {
    float best = 1e30f;
    int i, j, found = -1;

    for (j = 0; j < 16; j++) {
        for (i = 0; i < 16; i++) {
            float px = cx - 2048.0f + ((float)i + 0.5f) * PORT_AUTOMAP_CELL;
            float pz = cz - 2048.0f + ((float)j + 0.5f) * PORT_AUTOMAP_CELL;
            long c = amap_plan_cell(p, px, pz);
            const PortAutomapLayer *l;
            int n;

            if (c < 0) {
                continue;
            }
            l = &p->layers[c * PORT_AUTOMAP_LAYERS];
            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                float d = sqrtf((px - cx) * (px - cx) + (pz - cz) * (pz - cz)) + (float)abs(l[n].y - y);

                if (d < best) {
                    best = d;
                    *x = px;
                    *z = pz;
                    *fy = l[n].y;
                    found = 0;
                }
            }
        }
    }
    return found;
}

/* whether amap_markers_place finds the marker a floor it can be seen by: within 2 cells, near its height */
static int has_floor(const PortAutomapPlan *p, float x, float y, float z) {
    long c0 = amap_plan_cell(p, x, z);
    int di, dj;

    if (c0 < 0) {
        return 0;
    }
    for (dj = -2; dj <= 2; dj++) {
        for (di = -2; di <= 2; di++) {
            long i2 = c0 % p->width + di, j2 = c0 / p->width + dj;
            int d;

            if (i2 >= 0 && j2 >= 0 && i2 < p->width && j2 < p->height &&
                floor_near(p, j2 * p->width + i2, (int)y, &d) >= 0 && d + (abs(di) + abs(dj)) * 256 < 2400) {
                return 1;
            }
        }
    }
    return 0;
}

/* the floor nearest (x, z) within FIT_REACH cells and FIT_CLIMB of height y: 0 and its place, or -1 */
#define FIT_REACH 16
#define FIT_CLIMB 3072
static int nearest_floor(const PortAutomapPlan *p, float x, int y, float z, float *ox, int *oy, float *oz) {
    float best = 1e30f;
    int di, dj, found = -1;

    for (dj = -FIT_REACH; dj <= FIT_REACH; dj++) {
        for (di = -FIT_REACH; di <= FIT_REACH; di++) {
            float px = x + (float)di * PORT_AUTOMAP_CELL, pz = z + (float)dj * PORT_AUTOMAP_CELL;
            long c = amap_plan_cell(p, px, pz);
            const PortAutomapLayer *l;
            int n;

            if (c < 0) {
                continue;
            }
            l = &p->layers[c * PORT_AUTOMAP_LAYERS];
            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                float d = sqrtf((float)(di * di + dj * dj)) * PORT_AUTOMAP_CELL + 0.5f * (float)abs(l[n].y - y);

                if (abs(l[n].y - y) <= FIT_CLIMB && d < best) {
                    best = d;
                    *ox = px;
                    *oz = pz;
                    *oy = l[n].y;
                    found = 0;
                }
            }
        }
    }
    return found;
}

int amap_markers_fit(PortAutomapMarker *list, int n, const PortAutomapThing *things, const PortAutomapPlan *plan) {
    int i, turned = 0;

    if (plan == NULL || plan->layers == NULL) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        PortAutomapMarker *m = &list[i];
        const PortAutomapThing *t = &things[m->thing];
        AmapDoorSpan span;
        float x, z;
        int y;

        if (m->source == PORT_AUTOMAP_THING_CREATURE && m->length > 0.0f) {
            /* a door of table A: across its doorway as the objects' doors (or off the floor, at the nearest) */
            if (amap_door_span(plan, (float)t->x, t->y, (float)t->z, t->yaw, &span) == 0) {
                m->x = span.x;
                m->y = (float)span.y;
                m->z = span.z;
                m->angle = span.angle;
                m->length = span.length < AMAP_DOOR_MIN ? AMAP_DOOR_MIN : span.length > AMAP_DOOR_MAX ? AMAP_DOOR_MAX
                                                                                                      : span.length;
                turned += span.turned;
            } else if (!has_floor(plan, m->x, m->y, m->z) &&
                       nearest_floor(plan, m->x, (int)m->y, m->z, &x, &y, &z) == 0) {
                m->x = x;
                m->y = (float)y;
                m->z = z;
            }
            continue;
        }
        if (m->source != PORT_AUTOMAP_THING_OBJECT) {
            continue;
        }
        if (t->kind == KIND_PASSAGE && !has_floor(plan, m->x, m->y, m->z) &&
            passage_floor(plan, m->x, m->z, t->y, &x, &y, &z) == 0) {
            /* (its marker is at its cell's middle: often in the rock beside the passage that runs through it) */
            m->x = x;
            m->y = (float)y;
            m->z = z;
        } else if (m->length > 0.0f && amap_door_span(plan, (float)t->x, t->y, (float)t->z, t->yaw, &span) == 0) {
            m->x = span.x;
            m->y = (float)span.y;
            m->z = span.z;
            m->angle = span.angle;
            m->length = span.length < AMAP_DOOR_MIN ? AMAP_DOOR_MIN : span.length > AMAP_DOOR_MAX ? AMAP_DOOR_MAX
                                                                                                  : span.length;
            turned += span.turned;
            if (!span.shut) {
                m->flags |= PORT_AUTOMAP_MARK_THROUGH;
            }
            continue;
        }
        /* any other object off the floors it is reached from (a warp in the rock at a passage's end, a gate set in
         * its wall, a door with no doorway found): at the nearest floor, 16 cells (a block) away at most */
        if (!has_floor(plan, m->x, m->y, m->z) && nearest_floor(plan, m->x, (int)m->y, m->z, &x, &y, &z) == 0) {
            m->x = x;
            m->y = (float)y;
            m->z = z;
        }
    }
    /* a passage opened by a door of table A: its way out on the door (one door with its way, not two markers) */
    for (i = 0; i < n; i++) {
        int k;

        if (list[i].way < 0) {
            continue;
        }
        for (k = 0; k < n; k++) {
            if (list[k].thing == list[i].way && list[k].source == PORT_AUTOMAP_THING_OBJECT) {
                list[k].x = list[i].x;
                list[k].y = list[i].y;
                list[k].z = list[i].z;
            }
        }
    }
    return turned;
}

/* ---- A shut secret lid's footprint (amap_lids_cover) --------------------------------------------------------- */
void amap_lids_uncover(PortAutomapPlan *p, const AmapLidCover *undo, int count) {
    int k;

    if (p == NULL || p->layers == NULL) {
        return;
    }
    for (k = 0; k < count; k++) {
        PortAutomapLayer *l = &p->layers[undo[k].layer];

        l->y = undo[k].y;
        l->flags = (unsigned char)((l->flags & ~PORT_AUTOMAP_WALL) | undo[k].wall);
    }
}

int amap_lids_cover(PortAutomapPlan *p, const PortAutomapThing *things, int n, int here, const AmapNames *names,
    int cheats, AmapLidCover *undo, int max) {
    int count = 0, i;

    if (p == NULL || p->layers == NULL || p->width <= 0) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        const PortAutomapThing *t = &things[i];
        float a, c, s, x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
        int corner, ci0, ci1, cj0, cj1, ci, cj;

        if (!amap_object_lid(t) || thing_open(t->state) || (cheats & AMAP_CHEAT_SECRETS) ||
            ((cheats & AMAP_CHEAT_HINTS) && names != NULL && names->hint != NULL &&
                names->hint(here, t->source, t->index) != NULL)) {
            continue;
        }
        a = (float)t->yaw * (TWO_PI / 4096.0f);
        c = cosf(a);
        s = sinf(a);
        for (corner = 0; corner < 4; corner++) { /* (the turned box's bounds, for the cells to try) */
            float mx = (float)t->extent[corner & 1 ? 3 : 0], mz = (float)t->extent[corner & 2 ? 5 : 2];
            float wx = (float)t->x + c * mx + s * mz, wz = (float)t->z - s * mx + c * mz;

            x0 = wx < x0 ? wx : x0;
            x1 = wx > x1 ? wx : x1;
            z0 = wz < z0 ? wz : z0;
            z1 = wz > z1 ? wz : z1;
        }
        ci0 = (int)floorf((x0 - p->x0) / PORT_AUTOMAP_CELL);
        ci1 = (int)floorf((x1 - p->x0) / PORT_AUTOMAP_CELL);
        cj0 = (int)floorf((z0 - p->z0) / PORT_AUTOMAP_CELL);
        cj1 = (int)floorf((z1 - p->z0) / PORT_AUTOMAP_CELL);
        for (cj = cj0 < 0 ? 0 : cj0; cj <= cj1 && cj < p->height; cj++) {
            for (ci = ci0 < 0 ? 0 : ci0; ci <= ci1 && ci < p->width; ci++) {
                /* the cell's middle, back in the model's frame: inside its x and z extent */
                float dx = p->x0 + ((float)ci + 0.5f) * PORT_AUTOMAP_CELL - (float)t->x;
                float dz = p->z0 + ((float)cj + 0.5f) * PORT_AUTOMAP_CELL - (float)t->z;
                float mx = c * dx - s * dz, mz = s * dx + c * dz;
                long cell = (long)cj * p->width + ci;
                int m;

                if (mx < (float)t->extent[0] || mx > (float)t->extent[3] || mz < (float)t->extent[2] ||
                    mz > (float)t->extent[5]) {
                    continue;
                }
                for (m = 0; m < PORT_AUTOMAP_LAYERS && p->layers[cell * PORT_AUTOMAP_LAYERS + m].y != PORT_AUTOMAP_NO_Y;
                     m++) {
                    PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS + m];
                    int over = t->y - l->y > AMAP_LID_OVER; /* (over the lid: its slab, its headstone) */

                    if ((over || abs(l->y - t->y) <= AMAP_LID_OVER) && (over || (l->flags & PORT_AUTOMAP_WALL)) &&
                        count < max) {
                        undo[count].layer = cell * PORT_AUTOMAP_LAYERS + m;
                        undo[count].y = l->y;
                        undo[count].wall = l->flags & PORT_AUTOMAP_WALL;
                        count++;
                        l->y = over ? t->y : l->y;
                        l->flags &= (unsigned char)~PORT_AUTOMAP_WALL;
                    }
                }
            }
        }
    }
    return count;
}
