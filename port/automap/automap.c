/*
 * The automap's host side (port/include/port/automap.h, docs/AUTOMAP.md): the per-vblank poll and the area dump.
 *
 * Runs on the host's stack at the end of each vblank (port/platform/savestate.c host_vblank), never on the
 * game's fiber, and only reads the game's memory (game/st_automap.c): the game runs the same with or without it.
 *
 * With the automap on (port_automap.enabled), each vblank the game's side is read (game/st_automap.c): the player,
 * and the plan rebuilt when the area or its blocks' layout hash changes (a door's part swap). Off, nothing is read.
 *
 * The fog of war (automap_fog.c): revealed and walked at each poll in play, and kept in live.stamap, beside each
 * quick save, in each save state's "amap" section and in a sidecar per card save (named by the save data's hash,
 * seen in port/sdk/card.c). A new game starts empty; loading any of those brings its fog back.
 *
 * The map browser and the Tower view (M5): other areas' plans and markers off the disc, as the player would find
 * them (game/st_automap.c st_automap_disc_records, st_automap_browse_things), under his fog; every area's explored part
 * and the game's own kill percent (automap_tower.c).
 *
 * --automap-dump DIR: once ST.EXE is in play, every area's plan is built from the disc (FDAT.T members
 * area * 10 + 1, the map blocks, and area * 10 + 5, the collision model) and written as DIR/area_NN.png (the top
 * view: screen up is +z, right +x; floors shaded by height, lighter is higher) and DIR/area_NN.txt (its counts);
 * the area the player is in is also built from the game's memory, which must give the same plan, with the
 * player's cell in it. Then the run ends.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/automap.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/names.h>
#include <port/areas.h>

#include <port/savestate.h>
#include <port/status_hud.h>

#include "../platform/data_dir.h"
#include "../render/render_png.h"
#include "automap_fog.h"
#include "automap_guide.h"
#include "automap_markers.h"
#include "automap_plan.h"
#include "automap_tower.h"

#define MEMBER_MAX (256 * 1024)
#define RECORDS_BYTES 0xF800 /* member area * 10 + 1: vis_records, vis_source_masks, vis_axis_masks */
#define EYE_HEIGHT 1600      /* the player's eye over the floor (the teleport's arrival points) */
#define SECRET_CANDIDATE 500 /* the census lists a door with this share (per mille) of its model in the walls' textures */

static char dump_dir_buf[1024];
static const char *dump_dir;
static unsigned int dump_at; /* --automap-dump DIR@VBLANK: not before then */
static PortAutomapPlan live_plan = { .area = -1 };
static PortAutomapPlayer player = { .area = -1 };
static int full_open;
static int tried_area = -1;        /* the plan last built (or tried) */
static unsigned int tried_layout;

PortAutomapSettings port_automap = {
    .minimap = 1, .minimap_corner = 1, .minimap_size = 24, .minimap_zoom = 3, .opacity = 85, .minimap_name = 1, .full_opacity = 92,
    .pause = 1,
    .fog_reach = 3, .trail = PORT_AUTOMAP_TRAIL_FULL, .trail_steps = 60,
};

/* the fog of war (automap_fog.c) and its files */
#define LIVE_DELAY 300     /* vblanks (5 s) after the last change before live.stamap is written */
#define REVEAL_EVERY 20    /* vblanks between reveals while the player stays in one cell (doors opening) */
#define SAVE_DATA_SIZE 7560 /* StSaveData: what a card save's sidecar is named by */
static int fog_apply = 1;          /* the plan's seen bits are to be made again from the fog */
static int live_started;           /* live.stamap read (once, when the automap first runs) */
static int live_dirty;             /* the fog changed since live.stamap was written */
static unsigned int live_changed;  /* the vblank of the last change */
static int last_program = -1;      /* the program the last poll saw */
static int new_game_pending;       /* ST.EXE started and no save was loaded yet: the fog is cleared in play */
static int state_loaded;           /* a save state was loaded: the program it brought back is not a start */
static long reveal_cell = -2;      /* the plan cell of the last reveal */
static unsigned int reveal_vblank;
static int disc_floor_cells[48]; /* the dump: each area's floor cells built from the disc (0: none) */
static unsigned char disc_links[48][48]; /* the dump: [a][b] an area a way out of a leads to */

/* the markers (automap_markers.c): the player's area's, the ones seen */
static PortAutomapThing things[PORT_AUTOMAP_THINGS];
static PortAutomapMarker markers[PORT_AUTOMAP_THINGS];
static int marker_count;
static int marker_area = -1;
static int markers_log;            /* --automap-markers-log: every marker's label in the log when they change */
static char census_last[256];
static unsigned int census_vblank;
static unsigned int labels_last;   /* --automap-markers-log: the labels' and flags' hash last logged */

/* a way out's area as the markers name it: "FIRE WORLD - BURNING CAVERN", the world first as the full map's title has
 * it; the area's name alone when it is in no world */
static const char *marker_area_name(int area) {
    static char name[160];
    const char *s = port_areas_has(area) ? st_names_area(area) : NULL; /* (NULL: "Area N") */
    const char *world = automap_area_world(area);

    if (s == NULL || s[0] == 0 || world == NULL) {
        return s;
    }
    snprintf(name, sizeof name, "%s - %s", world, s);
    return name;
}

static const AmapNames game_names = { marker_area_name, st_names_item, st_names_creature, amap_guide_hint,
    amap_guide_note };

static AmapFog fog;

/* the Recent trail on the live plan (made at each poll with automap_trail = recent) */
static PortAutomapTrailCell trail_cells[AMAP_TRAIL_MAX];
static int trail_n;

static const char *const trail_names[] = { "off", "recent", "full" };

/* the secret doors (amap_object_secret_door, or the owner's notes) the player has found: been through their doorway (the
 * fog's walked marks within SECRET_FOUND of the door where the plan, the door shut, has no floor: its gap, walked while
 * it stood open; kept with the fog), or open now (amap_markers_build) */
#define SECRET_FOUND 512.0f
#define SECRET_ACROSS 1536.0f /* or walked within this of its middle on both sides of its line, */
#define SECRET_SIDE 256.0f    /* each this far off it past the slab's half thickness */
static void secrets_found(PortAutomapThing *list, int n, int area, const unsigned char *records,
    const PortAutomapPlan *plan) {
    int i;

    for (i = 0; i < n; i++) {
        PortAutomapThing *t = &list[i];

        if (t->source == PORT_AUTOMAP_THING_OBJECT && t->kind <= 1 &&
            (amap_guide_note(area, t->source, t->index) == AMAP_NOTE_SECRET_DOOR || amap_object_secret_door(t))) {
            t->found = amap_fog_walked_near(&fog, area, records, plan, (float)t->x, t->y, (float)t->z, SECRET_FOUND);
            if (!t->found && t->has_extent) {
                /* or walked on both sides of its slab (a kind 1 door's shut part keeps the floor under its wall, so
                 * the plan has no gap there). The slab's line: its model's wide axis through the middle of its thin
                 * one, turned by its yaw as the game draws it (libgte's RotMatrixY: model x to world (cos, -sin),
                 * model z to (sin, cos)). (Not the plan's fit: with a floor at its place that takes the narrow floor
                 * run, along the corridor for a door in a corridor's side wall, so walking past would find it) */
                float a = (float)t->yaw * (6.2831853f / 4096.0f), c = cosf(a), s = sinf(a);
                float mx = 0.5f * (float)(t->extent[0] + t->extent[3]), mz = 0.5f * (float)(t->extent[2] + t->extent[5]);
                int thin_x = t->extent[3] - t->extent[0] < t->extent[5] - t->extent[2];
                float half = 0.5f * (float)(thin_x ? t->extent[3] - t->extent[0] : t->extent[5] - t->extent[2]);

                t->found = amap_fog_walked_across(&fog, area, records, (float)t->x + c * mx + s * mz, t->y,
                    (float)t->z - s * mx + c * mz, thin_x ? atan2f(c, s) : atan2f(-s, c), SECRET_ACROSS,
                    half + SECRET_SIDE);
            }
        }
    }
}

/* the cheats the markers show now (AMAP_CHEAT_*) */
static int cheats_now(void) {
    return (port_automap.items ? AMAP_CHEAT_ITEMS : 0) | (port_automap.creatures ? AMAP_CHEAT_CREATURES : 0) |
           (port_automap.secrets ? AMAP_CHEAT_SECRETS : 0) | (port_automap.hints ? AMAP_CHEAT_HINTS : 0) |
           (port_automap.ids ? AMAP_CHEAT_IDS : 0) | (port_automap.mechanisms ? AMAP_CHEAT_MECHANISMS : 0);
}

/* the cheats: their names (--automap-cheat NAME) and settings keys (automap_cheat_NAME), in order */
static const struct {
    const char *name, *key;
    int *flag;
} cheats[] = {
    { "reveal", "automap_cheat_reveal", &port_automap.reveal },
    { "items", "automap_cheat_items", &port_automap.items },
    { "mechanisms", "automap_cheat_mechanisms", &port_automap.mechanisms },
    { "creatures", "automap_cheat_creatures", &port_automap.creatures },
    { "secrets", "automap_cheat_secrets", &port_automap.secrets },
    { "hints", "automap_cheat_hints", &port_automap.hints },
    { "ids", "automap_cheat_ids", &port_automap.ids },
};

const char *port_automap_cheat_name(int i) {
    return i >= 0 && i < (int)(sizeof cheats / sizeof cheats[0]) ? cheats[i].name : NULL;
}

const char *port_automap_cheat_key(int i) {
    return i >= 0 && i < (int)(sizeof cheats / sizeof cheats[0]) ? cheats[i].key : NULL;
}

static void hints_warn(const char *line) {
    port_log("[automap] --automap-hints: not a hint: %s\n", line);
}

int port_automap_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    /* (--automap, --automap-cheats and --automap-cheat are settings: port/render/render.c takes them, so the command
     * line wins over the settings file) */
    if (port_status_hud_parse_option(argc, argv, i)) {
        return 1; /* --status-test, --status-log (port/automap/status_hud.c) */
    }
    if (strcmp(arg, "--automap-markers-log") == 0) {
        markers_log = 1;
        return 1;
    }
    if (*i + 1 >= argc) {
        return 0;
    }
    if (strcmp(arg, "--automap-hints") == 0) {
        int n = amap_guide_load(argv[++*i], hints_warn);

        if (n < 0) {
            fprintf(stderr, "--automap-hints %s: cannot read it\n", argv[*i]);
            exit(1);
        }
        port_log("[automap] %d hints from %s\n", n, argv[*i]);
        return 1;
    }
    if (strcmp(arg, "--automap-dump") == 0) {
        char *at;

        snprintf(dump_dir_buf, sizeof dump_dir_buf, "%s", argv[++*i]);
        at = strrchr(dump_dir_buf, '@');
        if (at != NULL) {
            *at = 0;
            dump_at = (unsigned int)strtoul(at + 1, NULL, 10);
        }
        dump_dir = dump_dir_buf;
        return 1;
    }
    return 0;
}

const char *port_automap_usage(void) {
    return "the automap (docs/AUTOMAP.md):\n"
           "  --automap         the automap on for this run (the settings file's automap = 1)\n"
           "  --automap-cheats  every cheat on (the settings' automap_cheat_* keys): reveal, items, mechanisms, creatures,\n"
           "                    secrets, hints, ids\n"
           "  --automap-fog-reach N  blocks (16 m) around you the fog of war clears, 1..6 (default 3)\n"
           "  --automap-area-name 0|1  the area's name and its world's over the minimap (default 1)\n"
           "  --automap-cheat NAME[,...]  some cheats on: reveal, items, mechanisms, creatures, secrets, hints, ids\n"
           "  --automap-hints FILE  more guide hints from a text file (\"AREA object|item|creature INDEX text\")\n"
           "  --automap-markers-log  every marker's label in the log whenever the markers change (tests)\n"
           "  --automap-dump DIR  once in play, every area's floor plan from the disc as DIR/area_NN.png and\n"
           "                    DIR/area_NN.txt, then exit\n"
           "  --status-test [VBLANK:]NAME[,...]  puts statuses on once in play (tests, pictures): poison[2|3],\n"
           "                    paralysis[2], dark[2], slow, curse, t5[long], t7 .. t12, durability; ailments, timed, all\n"
           "  --status-log N    the status timers' rows (ticks left, of all, the bar) every N vblanks\n";
}

const PortAutomapPlan *port_automap_plan(void) {
    return live_plan.layers != NULL && live_plan.area == player.area ? &live_plan : NULL;
}

/* ---- settings ---------------------------------------------------------------------------------------------- */

static const struct {
    const char *key;
    int *value;
    int min, max;
} keys[] = {
    { "automap", &port_automap.enabled, 0, 1 },
    { "automap_minimap", &port_automap.minimap, 0, 1 },
    { "automap_minimap_corner", &port_automap.minimap_corner, 0, 3 },
    { "automap_minimap_size", &port_automap.minimap_size, 10, 45 },
    { "automap_minimap_zoom", &port_automap.minimap_zoom, 1, 8 },
    { "automap_minimap_opacity", &port_automap.opacity, 20, 100 },
    { "automap_minimap_area_name", &port_automap.minimap_name, 0, 1 },
    { "automap_full_opacity", &port_automap.full_opacity, 40, 100 },
    { "automap_pause", &port_automap.pause, 0, 1 },
    { "automap_fog_reach", &port_automap.fog_reach, 1, 6 },
    { "automap_cheat_reveal", &port_automap.reveal, 0, 1 },
    { "automap_cheat_items", &port_automap.items, 0, 1 },
    { "automap_cheat_mechanisms", &port_automap.mechanisms, 0, 1 },
    { "automap_cheat_creatures", &port_automap.creatures, 0, 1 },
    { "automap_cheat_secrets", &port_automap.secrets, 0, 1 },
    { "automap_cheat_hints", &port_automap.hints, 0, 1 },
    { "automap_cheat_ids", &port_automap.ids, 0, 1 },
    { "automap_trail", &port_automap.trail, 0, 2 }, /* (also off, recent, full: port_automap_set_option) */
    { "automap_trail_steps", &port_automap.trail_steps, 10, AMAP_TRAIL_STEPS_MAX },
};

int port_automap_set_option(const char *key, const char *value) {
    size_t k;

    for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        if (strcmp(key, keys[k].key) == 0) {
            char *end;
            long n = strtol(value, &end, 10);

            if (keys[k].value == &port_automap.trail) {
                int t;

                for (t = 0; t < 3; t++) {
                    if (strcmp(value, trail_names[t]) == 0) {
                        n = t;
                        end = (char *)value + strlen(value);
                    }
                }
            }

            if (end == value || *end != 0 || n < keys[k].min || n > keys[k].max) {
                return -1;
            }
            if (keys[k].value == &port_automap.fog_reach && n != port_automap.fog_reach) {
                reveal_cell = -2; /* (reveal again at the new reach) */
            }
            *keys[k].value = (int)n;
            if (!port_automap.enabled) {
                full_open = 0;
            }
            return 0;
        }
    }
    return 1;
}

int port_automap_get_option(const char *key, char *out, int size) {
    size_t k;

    for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        if (strcmp(key, keys[k].key) == 0) {
            if (keys[k].value == &port_automap.trail) {
                snprintf(out, (size_t)size, "%s", trail_names[port_automap.trail]);
            } else {
                snprintf(out, (size_t)size, "%d", *keys[k].value);
            }
            return 0;
        }
    }
    return 1;
}

/* ---- the full map, the player --------------------------------------------------------------------------------- */

const char *automap_area_name(int area) {
    static char name[32];
    const char *s = st_names_area(area); /* the game's own (port/include/port/names.h, docs/NAMES.md) */

    if (s != NULL && s[0] != 0) {
        return s;
    }
    snprintf(name, sizeof name, "Area %d", area);
    return name;
}

const char *automap_area_world(int area) {
    int group = amap_tower_group_of(area);
    int world = group >= 0 ? amap_tower_groups[group].world : -1;
    const char *s = world >= 0 ? st_names_world(world) : NULL;

    return s != NULL && s[0] != 0 ? s : NULL;
}

int automap_area_depth(int area, float y, int *lo, int *hi) {
    /* the stairwell's sections stacked by their shared doors (10 IMPURE POOL AREA from 40 and 41 on one landing,
     * the Earth World's doors at the foot of 0 and the head of 40): each one's landing 0 is this depth; its landings
     * lie from y 265216, 4096 (a block) apart. Each ends at its last door to a world: 40's lowest landing (its
     * landing 9, a door to area 39, which has no data on the disc) is left out, so the sections meet at the landings
     * they share (0-8, 8-12, 12-17) */
    static const struct {
        int area, first, last;
    } sections[] = { { 0, 0, 8 }, { 40, 8, 12 }, { 41, 12, 17 } };
    /* the depth of each area's stairwell door (or its world's); -1 none. Area 6 has doors at 5 and 6 */
    static const signed char depth[48] = {
        -1, 5, 14, 10, 2, 2, 5, -1, 13, 13, 12, 8, 8, 13, 17, 8,  /* 0-15 */
        -1, 14, 10, -1, 10, 12, -1, 16, 10, 16, 16, 8, 8, -1, 17, -1, /* 16-31 */
        12, 8, -1, -1, -1, 12, 13, -1, -1, -1, -1, -1, -1, -1, -1, -1, /* 32-47 */
    };
    size_t i;

    for (i = 0; i < sizeof sections / sizeof sections[0]; i++) {
        if (sections[i].area == area) {
            if (y != y) { /* (NAN) */
                *lo = sections[i].first;
                *hi = sections[i].last;
            } else {
                int d = sections[i].first + (int)floorf((y - 265216.0f) / 4096.0f + 0.5f);

                d = d < sections[i].first ? sections[i].first : d > sections[i].last ? sections[i].last : d;
                *lo = *hi = d;
            }
            return 1;
        }
    }
    if (area < 0 || area >= 48 || depth[area] < 0) {
        return 0;
    }
    *lo = depth[area];
    *hi = area == 6 ? 6 : depth[area];
    return 1;
}

/* an area's title and world into the player's (or the browsed area's) */
static void set_titles(PortAutomapPlayer *p, int area) {
    const char *world = automap_area_world(area);

    snprintf(p->title, sizeof p->title, "%s", automap_area_name(area));
    snprintf(p->world, sizeof p->world, "%s", world != NULL ? world : "");
}

static int area_has_map(int area) {
    /* the owner's call (changed in M7): the shops (44-47) get a title only; the tower's stairwell (0, 40, 41) is mapped
     * as any area */
    return area >= 0 && !(area >= 44 && area <= 47);
}

int port_automap_full_open(void) {
    return full_open;
}

void port_automap_set_full_open(int open) {
    if (open && (!port_automap.enabled || !player.in_play)) {
        return;
    }
    if (!open) {
        port_automap_browse_home(); /* (closed, the map shows the player's own when it opens again) */
    }
    if (open != full_open) {
        full_open = open;
        port_log("[automap] full map %s (vblank %u)\n", open ? "open" : "closed", port_vblank_count);
    }
}

void port_automap_player(PortAutomapPlayer *out) {
    *out = player;
}

/* ---- the markers ------------------------------------------------------------------------------------------- */

int port_automap_trail(const PortAutomapTrailCell **list) {
    *list = trail_cells;
    return port_automap.trail == PORT_AUTOMAP_TRAIL_RECENT && live_plan.area == player.area ? trail_n : 0;
}

void port_automap_trail_log(void) {
    int recent = 0, k;

    if (port_automap.trail == PORT_AUTOMAP_TRAIL_RECENT) {
        /* a cell can come twice: count it once (a bit a cell: plans are under 1 << 19 cells) */
        static unsigned char counted[1 << 16];
        for (k = 0; k < trail_n; k++) {
            unsigned int c = (unsigned int)trail_cells[k].cell;

            if (!(counted[(c >> 3) & 0xFFFF] & (1u << (c & 7)))) {
                counted[(c >> 3) & 0xFFFF] |= (unsigned char)(1u << (c & 7));
                recent++;
            }
        }
        for (k = 0; k < trail_n; k++) {
            unsigned int c = (unsigned int)trail_cells[k].cell;

            counted[(c >> 3) & 0xFFFF] = 0;
        }
    }
    port_log("[automap] trail: %s, %d steps: %d recent cells, %d points kept, %d cells walked here, odometer %u\n",
        trail_names[port_automap.trail], port_automap.trail_steps, recent, amap_fog_trail_count(&fog, player.area),
        amap_fog_count(&fog, player.area, 1), fog.distance);
    if (live_plan.layers != NULL && live_plan.area == player.area) {
        /* the fog's vertical reach (docs/AUTOMAP.md "The fog of war"): how far over and under his feet it shows */
        int seen = 0, above = 0, below = 0;
        size_t cell, cells = (size_t)live_plan.width * live_plan.height;

        for (cell = 0; cell < cells; cell++) {
            const PortAutomapLayer *l = &live_plan.layers[cell * PORT_AUTOMAP_LAYERS];

            for (int n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                int d = l[n].y - (int)player.y; /* (positive: under his feet) */

                if (live_plan.seen[cell] & (1u << n)) {
                    seen++;
                    above = -d > above ? -d : above;
                    below = d > below ? d : below;
                }
            }
        }
        port_log("[automap] fog: area %d: %d floors seen, from %d over to %d under his feet (reach %d across and up "
                 "or down)\n",
            player.area, seen, above, below, (int)((float)port_automap.fog_reach * AMAP_FOG_REACH_UNIT));
    }
}

int port_automap_markers(const PortAutomapMarker **list) {
    *list = markers;
    return marker_area == player.area ? marker_count : 0;
}

/* a count of each kind of marker: "3 doors (1 locked), 2 exits, ..." */
static void census(char *out, size_t size, const PortAutomapMarker *list, int n) {
    static const char *kinds[PORT_AUTOMAP_MARK_KINDS] = { "doors", "locked", "exits", "save points", "healing points",
        "message stones", "items", "people", "creatures", "secrets", "hazards", "key slots", "mechanisms" };
    int count[PORT_AUTOMAP_MARK_KINDS] = { 0 }, i, k;
    size_t at;

    for (i = 0; i < n; i++) {
        count[list[i].kind]++;
    }
    at = (size_t)snprintf(out, size, "%d doors (%d locked)", count[0] + count[1], count[1]);
    for (k = 2; k < PORT_AUTOMAP_MARK_KINDS && at < size; k++) {
        at += (size_t)snprintf(out + at, size - at, ", %d %s", count[k], kinds[k]);
    }
}

/* one line of a label: "To X / A way out" */
static void label_line(char *out, size_t size, const char *text) {
    size_t i, n = 0;

    for (i = 0; text[i] != 0 && n + 4 < size; i++) {
        if (text[i] == '\n') {
            out[n++] = ' ';
            out[n++] = '/';
            out[n++] = ' ';
        } else {
            out[n++] = text[i];
        }
    }
    out[n] = 0;
}

/* the secret lids' footprints kept off a plan (amap_lids_cover): what the last call changed, and on which plan (a plan
 * built again for another area or layout has none of it to put back) */
#define LID_COVERS 512
typedef struct {
    AmapLidCover undo[LID_COVERS];
    int count, area;
    unsigned int layout;
    const PortAutomapLayer *layers;
} LidCovers;
static LidCovers live_lids, browse_lids;

static void cover_lids(PortAutomapPlan *plan, LidCovers *c, const PortAutomapThing *list, int n, int area) {
    static AmapLidCover before[LID_COVERS];
    int had = c->count, same, k;

    if (plan == NULL || plan->layers == NULL) {
        return;
    }
    if (c->area != plan->area || c->layout != plan->layout || c->layers != plan->layers) {
        had = c->count = 0; /* (a plan built again: nothing of ours in it) */
    }
    memcpy(before, c->undo, sizeof before[0] * (size_t)had);
    amap_lids_uncover(plan, c->undo, c->count);
    c->count = amap_lids_cover(plan, list, n, area, &game_names, cheats_now(), c->undo, LID_COVERS);
    c->area = plan->area;
    c->layout = plan->layout;
    c->layers = plan->layers;
    same = c->count == had;
    for (k = 0; same && k < had; k++) {
        same = before[k].layer == c->undo[k].layer && before[k].y == c->undo[k].y && before[k].wall == c->undo[k].wall;
    }
    if (!same) {
        amap_plan_changed(plan); /* (the view draws it again) */
    }
}

/* the markers from the game's tables, placed on the plan (its floors, the fog) */
static void update_markers(const PortAutomapGame *g) {
    int n = st_automap_read_things(things, PORT_AUTOMAP_THINGS);
    char line[256];

    secrets_found(things, n, g->area, g->records, port_automap_plan());
    if (port_automap_plan() != NULL) {
        cover_lids(&live_plan, &live_lids, things, n, g->area);
    }
    marker_count = amap_markers_build(things, n, g->area, &game_names, cheats_now(), markers, PORT_AUTOMAP_THINGS);
    marker_count = amap_markers_shown(markers, marker_count, things, cheats_now());
    amap_markers_fit(markers, marker_count, things, port_automap_plan());
    marker_count += amap_markers_secrets(g->area, g->records, cheats_now(), markers + marker_count,
        PORT_AUTOMAP_THINGS - marker_count);
    marker_count = amap_markers_place(markers, marker_count, port_automap_plan(), port_automap.reveal);
    marker_count += amap_markers_hazards(port_automap_plan(), port_automap.reveal, markers + marker_count,
        PORT_AUTOMAP_THINGS - marker_count);
    for (int i = 0; i < marker_count; i++) { /* (a way into another area: the full map can show it, M5) */
        if (markers[i].kind == PORT_AUTOMAP_MARK_EXIT && markers[i].area != g->area && markers[i].area >= 0 &&
            port_areas_has(markers[i].area)) {
            markers[i].flags |= PORT_AUTOMAP_MARK_BROWSE;
        }
    }
    if (marker_area != g->area) {
        census_last[0] = 0; /* (a new area: its markers are logged at once) */
    }
    marker_area = g->area;
    census(line, sizeof line, markers, marker_count);
    if (markers_log) { /* (the log for tests: every change of a label or a flag, a door opening, logged too) */
        unsigned int h = 2166136261u;

        for (int i = 0; i < marker_count; i++) {
            const unsigned char *c = (const unsigned char *)markers[i].text;

            h = (h ^ (unsigned int)markers[i].flags) * 16777619u;
            while (*c) {
                h = (h ^ *c++) * 16777619u;
            }
        }
        if (h != labels_last && port_vblank_count - census_vblank >= 30) {
            labels_last = h;
            census_last[0] = 1; /* (not empty, not a census line: logged below) */
            census_last[1] = 0;
        }
    }
    if (strcmp(line, census_last) != 0 && (port_vblank_count - census_vblank >= 30 || census_last[0] == 0)) {
        int i;

        snprintf(census_last, sizeof census_last, "%s", line);
        census_vblank = port_vblank_count;
        port_log("[automap] area %d markers: %s (vblank %u)\n", g->area, line, port_vblank_count);
        for (i = 0; markers_log && i < marker_count; i++) {
            char text[256];

            const PortAutomapThing *t = markers[i].thing >= 0 ? &things[markers[i].thing] : NULL;

            label_line(text, sizeof text, markers[i].text);
            port_log("[automap]   marker %d (%s %d, kind %d, yaw %d) at %.0f %.0f %.0f: %s%s\n", markers[i].kind,
                t == NULL ? "block" : t->source == PORT_AUTOMAP_THING_OBJECT ? "object"
                                    : t->source == PORT_AUTOMAP_THING_ITEM   ? "item"
                                                                             : "creature",
                t != NULL ? t->index : -1, t != NULL ? t->kind : -1, t != NULL ? t->yaw : 0, (double)markers[i].x,
                (double)markers[i].y, (double)markers[i].z, text,
                (markers[i].flags & PORT_AUTOMAP_MARK_THROUGH) ? " [the plan: a floor through its doorway]" : "");
        }
    }
}

/* ---- the dump ------------------------------------------------------------------------------------------- */

/* a floor's grey-brown, lighter the higher (y min_y .. max_y) */
static void floor_rgb(const PortAutomapPlan *p, const PortAutomapLayer *l, unsigned char *px) {
    float t = p->max_y > p->min_y ? (float)(p->max_y - l->y) / (float)(p->max_y - p->min_y) : 1.0f;
    int k = (int)(40.0f + t * 150.0f);

    px[0] = (unsigned char)(k + 20 > 255 ? 255 : k + 20);
    px[1] = (unsigned char)(k + 10);
    px[2] = (unsigned char)k;
    switch (l->kind) {
    case PORT_AUTOMAP_WATER: px[0] = 50; px[1] = 90; px[2] = (unsigned char)(120 + k / 3); break;
    case PORT_AUTOMAP_FIRE: px[0] = (unsigned char)(170 + k / 4); px[1] = 70; px[2] = 20; break;
    case PORT_AUTOMAP_POISON: px[0] = 70; px[1] = (unsigned char)(110 + k / 3); px[2] = 50; break;
    case PORT_AUTOMAP_HURT: px[0] = (unsigned char)(130 + k / 4); px[1] = 60; px[2] = (unsigned char)(120 + k / 4); break;
    default: break;
    }
    if (l->flags & PORT_AUTOMAP_WALL) {
        px[0] = 215;
        px[1] = 200;
        px[2] = 160;
    }
}

static int write_picture(const PortAutomapPlan *p, const char *path, long mark) {
    int scale = p->width < 400 && p->height < 400 ? 2 : 1;
    int w = p->width * scale, h = p->height * scale, i, j, rc;
    unsigned char *rgba = malloc((size_t)w * h * 4);

    if (rgba == NULL) {
        return -1;
    }
    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) {
            /* screen up is +z: the picture's top row is the plan's last */
            long cell = (long)(p->height - 1 - j / scale) * p->width + i / scale;
            const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
            unsigned char *px = rgba + ((size_t)j * w + i) * 4;
            int n;

            px[0] = px[1] = px[2] = 12;
            px[3] = 255;
            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                if (!(l[n].flags & PORT_AUTOMAP_WALL) || n + 1 == PORT_AUTOMAP_LAYERS || l[n + 1].y == PORT_AUTOMAP_NO_Y) {
                    break; /* the highest open floor (a wall only where every floor is one) */
                }
            }
            if (n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y) {
                floor_rgb(p, &l[n], px);
            } else if (p->solid_top[cell * PORT_AUTOMAP_SOLIDS] != PORT_AUTOMAP_NO_Y) {
                px[0] = 120;
                px[1] = 110;
                px[2] = 90;
            }
            if (cell == mark) {
                px[0] = 255;
                px[1] = 40;
                px[2] = 40;
            }
        }
    }
    rc = render_write_png(path, rgba, w, h);
    free(rgba);
    return rc;
}

/* the dump's marker census of an area off the disc: every marked object has a marker, every way out names an area
 * of the game and every key a door wants is an item with a name; its census line into line. 0, or -1 */
static const char *first_text_line(const char *text) {
    static char line[192];
    size_t n = 0;

    while (text[n] != 0 && text[n] != '\n' && n + 1 < sizeof line) {
        line[n] = text[n];
        n++;
    }
    line[n] = 0;
    return line;
}

/* the census's door and gate audit, on the area's plan with every floor seen: each door is put across its doorway
 * (one with no doorway found keeps its facing; one turned from its facing is logged: both listed), and each door must be
 * shown once the floors near it are seen (one never shown fails it: the bug of a door whose y is its model's origin,
 * a floor's height off its way); the gates the game only animates (no marker) and the other kinds not marked are
 * listed */
static int door_audit(int area, const PortAutomapThing *list, PortAutomapMarker *marks, int count,
    PortAutomapPlan *plan) {
    static PortAutomapThing unmarked[PORT_OBJECTS_ROOM];
    static PortAutomapMarker before[PORT_AUTOMAP_THINGS], shown[PORT_AUTOMAP_THINGS];
    int i, k, doors = 0, turned, scenery = 0, others = 0, u, bad = 0, kept, leaves = 0, paired = 0, mechanisms = 0;
    int secrets = 0, candidates = 0;
    char kinds[160];
    size_t at = 0;

    memcpy(before, marks, sizeof marks[0] * (size_t)count);
    turned = amap_markers_fit(marks, count, list, plan);
    for (i = 0; i < count; i++) {
        const PortAutomapThing *t = &list[marks[i].thing];

        if (t->source == PORT_AUTOMAP_THING_OBJECT && t->kind <= 1) {
            /* every door: how much of its model wears the area's walls' textures (st_automap_door_wall_share). At
             * AMAP_SECRET_WALL_SHARE, opened by examining it: a secret door (amap_object_secret_door); a door near
             * that, or in the walls' look but opened otherwise, is listed for checking in play */
            int wall = t->wall_share;
            int noted = amap_guide_note(area, PORT_AUTOMAP_THING_OBJECT, t->index) == AMAP_NOTE_SECRET_DOOR;
            int ruled = amap_object_secret_door(t);

            if (noted || ruled || wall >= SECRET_CANDIDATE) {
                port_log("[automap] area %02d: door object #%d (kind %d, type %d, mode 0x%02x, lock %d): %d.%d%% of its "
                         "model in the walls' textures: %s\n", area, t->index, t->kind, t->type, t->mode, t->lock,
                    wall / 10, wall % 10,
                    ruled ? "a secret door" : noted ? "a secret door (the owner's notes)"
                    : wall >= AMAP_SECRET_WALL_SHARE ? "in the walls' look, but not opened by examining it: not secret"
                                                     : "near the rule, not secret");
            }
            secrets += noted || ruled;
            candidates += !noted && !ruled && wall >= SECRET_CANDIDATE;
            if (amap_object_lid(t)) {
                /* a secret lid (amap_object_lid): no door to the eye until it is opened */
                port_log("[automap] area %02d: door object #%d (type %d, mode 0x%02x) lies flat (its model %d high, %d "
                         "across): a secret lid\n", area, t->index, t->type, t->mode, t->extent[4] - t->extent[1],
                    t->extent[3] - t->extent[0] > t->extent[5] - t->extent[2] ? t->extent[3] - t->extent[0]
                                                                              : t->extent[5] - t->extent[2]);
            }
        }
        if (t->source == PORT_AUTOMAP_THING_OBJECT && t->kind >= 50 && t->kind <= 52) {
            /* every gate marked: its type record, how it opens, the floor across it, and what the map makes of it */
            AmapDoorSpan sp;
            int r = amap_door_span(plan, (float)t->x, t->y, (float)t->z, t->yaw, &sp);
            char key[24];

            snprintf(key, sizeof key, t->lock < 0xf0 ? "key %d" : "lock %d", t->lock < 0xf0 ? t->lock + 272 : t->lock);
            port_log("[automap] area %02d: gate object #%d (type %d, kind %d, mode 0x%02x, %s, radius %d): %s: %s\n",
                area, t->index, t->type, t->kind, t->mode, key, t->radius,
                r != 0 ? "no floor near its height" : sp.shut ? "in a gap between floors" : "on a floor",
                first_text_line(marks[i].text));
            mechanisms += marks[i].kind == PORT_AUTOMAP_MARK_MECHANISM;
            {
                /* the gate table (the owner's tally): every fact of its record, its place and its whole label */
                char label[256];
                size_t q = 0;
                const char *c = marks[i].text;
                const char *an = st_names_area(area);

                for (; *c && q + 4 < sizeof label; c++) {
                    if (*c == '\n') {
                        label[q++] = ' ';
                        label[q++] = '/';
                        label[q++] = ' ';
                    } else {
                        label[q++] = *c;
                    }
                }
                label[q] = 0;
                port_log("[automap] gate table|%02d|%s|%d|%d|%d|0x%02x|%d|%d|%d|%d|%d|0x%02x|%d|%d|%d|%d|%d|%.0f|%.0f|"
                         "%s|%s\n",
                    area, an != NULL ? an : "", t->index, t->type, t->kind, t->mode, t->lock, t->link, t->radius,
                    t->use_radius, t->swing, t->type_flags, t->yaw, t->x, t->y, t->z, t->state, (double)marks[i].x,
                    (double)marks[i].z, r != 0 ? "off" : sp.shut ? "gap" : "floor", label);
            }
        }
        if (marks[i].length <= 0.0f) {
            continue;
        }
        if (t->source == PORT_AUTOMAP_THING_CREATURE) {
            /* a door of table A (entries 56-63): the passage of the event button it opens, its way out on it */
            leaves++;
            if (marks[i].way >= 0) {
                const char *to = strchr(marks[i].text, '\n'); /* (its label's second line: "To ...") */

                paired++;
                port_log("[automap] area %02d: door creature #%d opens passage #%d (%s), its way out on the "
                         "door\n", area,
                    t->index, list[marks[i].way].index, first_text_line(to != NULL ? to + 1 : marks[i].text));
            } else {
                port_log("[automap] area %02d: door creature #%d at %d %d %d opens no passage of the event button\n",
                    area, t->index, t->x, t->y, t->z);
            }
            continue;
        }
        doors++;
        if (marks[i].angle == before[i].angle && marks[i].x == before[i].x && marks[i].z == before[i].z &&
            marks[i].length == before[i].length) {
            port_log("[automap] area %02d: door object #%d at %d %d %d has no doorway on the plan: its facing kept\n",
                area, t->index, t->x, t->y, t->z);
        } else if (fabsf(marks[i].angle - before[i].angle) > 0.7853982f) {
            port_log("[automap] area %02d: door object #%d (yaw %d) is turned across its doorway, %.0f long\n", area,
                t->index, t->yaw, (double)marks[i].length);
        }
    }
    /* every marker shown with the whole area seen */
    memset(plan->seen, 0xff, (size_t)plan->width * (size_t)plan->height);
    memcpy(shown, marks, sizeof marks[0] * (size_t)count);
    kept = amap_markers_place(shown, count, plan, 0);
    for (i = 0, k = 0; i < count; i++) {
        if (k < kept && shown[k].thing == marks[i].thing) {
            k++;
            continue;
        }
        port_log("[automap] area %02d: the marker of %s #%d (%s) is never shown: no floor near it (at %.0f %.0f "
                 "%.0f)%s\n", area, marks[i].source == PORT_AUTOMAP_THING_CREATURE ? "creature" : "object",
            marks[i].index, first_text_line(marks[i].text), (double)marks[i].x, (double)marks[i].y, (double)marks[i].z,
            area_has_map(area) ? "" : " (an area without a map)");
        /* (a door the player cannot find on the map is the bug this census is for: it fails; a gate, a way out or a
         * stone out of every floor's reach is logged) */
        bad |= area_has_map(area) && (list[marks[i].thing].source == PORT_AUTOMAP_THING_CREATURE ||
                                         list[marks[i].thing].kind <= 1);
    }
    memset(plan->seen, 0, (size_t)plan->width * (size_t)plan->height);
    u = st_automap_disc_unmarked(area, unmarked, PORT_OBJECTS_ROOM);
    for (i = 0; i < u; i++) {
        const PortAutomapThing *t = &unmarked[i];

        if (t->kind == 50 || t->kind == 51) {
            port_log("[automap] area %02d: object #%d (type %d, kind %d, mode 0x%02x) only animates: scenery, no "
                     "marker\n", area, t->index, t->arg, t->kind, t->mode);
            scenery++;
        } else {
            int seen = 0;

            for (k = 0; k < i; k++) {
                seen |= unmarked[k].kind == t->kind;
            }
            if (!seen && at + 8 < sizeof kinds) {
                at += (size_t)snprintf(kinds + at, sizeof kinds - at, "%s%d", at ? " " : "", t->kind);
            }
            others++;
        }
    }
    kinds[at] = 0;
    port_log("[automap] area %02d doors: %d, %d turned across their doorway; %d markers shown of %d with the area seen; "
             "%d scenery gates; %d other objects not marked (kinds %s); %d doors of table A, %d with their passage; "
             "%d mechanisms; %d secret doors (%d more doors listed, not secret)\n",
        area, doors, turned, kept, count, scenery, others, at ? kinds : "none", leaves, paired, mechanisms, secrets,
        candidates);
    {
        long c, cells = (long)plan->width * plan->height, deadly = 0;

        for (c = 0; c < cells * PORT_AUTOMAP_LAYERS; c++) {
            deadly += plan->layers[c].y != PORT_AUTOMAP_NO_Y && plan->layers[c].kind == PORT_AUTOMAP_DEATH;
        }
        if (deadly > 0) {
            port_log("[automap] area %02d: %ld floor cells deadly (the area's script kills the player there)\n", area,
                deadly);
        }
    }
    return bad;
}

static int disc_census(int area, char *line, size_t size, PortAutomapPlan *plan) {
    static PortAutomapThing list[PORT_AUTOMAP_THINGS];
    static PortAutomapMarker marks[PORT_AUTOMAP_THINGS];
    int n = st_automap_disc_things(area, list, PORT_AUTOMAP_THINGS), count, i, bad = 0, noted = 0, fixed = 0;

    if (n < 0) {
        snprintf(line, size, "cannot read its objects");
        return -1;
    }
    count = amap_markers_build(list, n, area, &game_names, AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES | AMAP_CHEAT_SECRETS,
        marks, PORT_AUTOMAP_THINGS);
    census(line, size, marks, count);
    for (i = 0; i < n; i++) { /* (scenery by the owner's notes: no marker) */
        if (amap_guide_note(area, list[i].source, list[i].index) == AMAP_NOTE_SCENERY) {
            port_log("[automap] area %02d: object #%d (type %d, kind %d) is scenery by the owner's notes: no marker\n",
                area, list[i].index, list[i].type, list[i].kind);
            noted++;
        } else if (amap_object_area_trigger(&list[i], area)) {
            /* (a trigger within its area: no marker, cheats or not) */
            port_log("[automap] area %02d: object #%d (type %d) loads this area again with no event button: a trigger, "
                     "no marker\n", area, list[i].index, list[i].type);
            noted++;
        } else if (amap_object_fixed(&list[i], list, n, area)) {
            /* (a door or gate nothing works: its type's use radius is 0, and nothing else opens it) */
            char key[24];

            snprintf(key, sizeof key, list[i].lock < 0xf0 ? "key %d" : "lock %d",
                list[i].lock < 0xf0 ? list[i].lock + 272 : list[i].lock);
            port_log("[automap] area %02d: object #%d (type %d, kind %d, mode 0x%02x, %s, radius %d) is a prop nothing "
                     "works: its type's use radius is 0 (no examine, no key) and nothing else opens it: no marker\n",
                area, list[i].index, list[i].type, list[i].kind, list[i].mode, key, list[i].radius);
            noted++;
            fixed++;
        }
    }
    if (count != n - noted) {
        port_log("[automap] area %02d: %d marked objects (%d scenery by the notes or props), %d markers\n", area, n,
            noted, count);
        bad = 1;
    }
    if (fixed > 0) {
        port_log("[automap] area %02d: %d props nothing works (doors or gates of use radius 0)\n", area, fixed);
    }
    bad |= door_audit(area, list, marks, count, plan);
    {
        /* the hidden items (docs/AUTOMAP.md "Hidden items"): the area's ground items as a browse finds them (resting
         * off the disc unless picked up), without the items cheat and with it; each one only the cheat shows, and why */
        static PortAutomapThing seen[PORT_AUTOMAP_THINGS];
        static PortAutomapMarker plain[PORT_AUTOMAP_THINGS], all[PORT_AUTOMAP_THINGS];
        int bn = st_automap_browse_things(area, seen, PORT_AUTOMAP_THINGS), np, na, a, p, held = 0, items = 0;

        if (bn > 0) {
            np = amap_markers_build(seen, bn, area, &game_names, 0, plain, PORT_AUTOMAP_THINGS);
            na = amap_markers_build(seen, bn, area, &game_names, AMAP_CHEAT_ITEMS, all, PORT_AUTOMAP_THINGS);
            for (a = 0; a < na; a++) {
                int shown = 0;

                if (all[a].kind != PORT_AUTOMAP_MARK_ITEM) {
                    continue;
                }
                for (p = 0; p < np; p++) {
                    shown |= plain[p].thing == all[a].thing;
                }
                if (shown) {
                    items++;
                } else {
                    const char *why = strchr(all[a].text, '\n');

                    held++;
                    port_log("[automap] area %02d: item #%d (%s) is not shown without the items cheat: %s\n", area,
                        seen[all[a].thing].index, first_text_line(all[a].text), why != NULL ? why + 1 : "?");
                }
            }
            port_log("[automap] area %02d items: %d on the ground, %d more with the items cheat\n", area, items, held);
        }
    }
    for (i = 0; i < count; i++) {
        const char *name;

        if (marks[i].kind == PORT_AUTOMAP_MARK_EXIT && marks[i].area == area) {
            continue; /* (a passage within the area) */
        }
        if (marks[i].kind == PORT_AUTOMAP_MARK_EXIT && !port_areas_has(marks[i].area)) {
            port_log("[automap] area %02d: a way out to area %d, which the game does not have (labelled \"%s\")\n",
                area, marks[i].area, first_text_line(marks[i].text));
        } else if (marks[i].kind == PORT_AUTOMAP_MARK_EXIT) {
            name = st_names_area(marks[i].area);
            if (name == NULL || name[0] == 0) {
                port_log("[automap] area %02d: a way out to area %d, which has no name\n", area, marks[i].area);
                bad = 1;
            }
        } else if (strstr(marks[i].text, "Key: Item ") != NULL) {
            port_log("[automap] area %02d: a door's key has no name: %s\n", area, marks[i].text);
            bad = 1;
        }
    }
    if (area >= 0 && area < 48) {
        for (i = 0; i < count; i++) {
            if (marks[i].kind == PORT_AUTOMAP_MARK_EXIT && marks[i].area >= 0 && marks[i].area < 48) {
                disc_links[area][marks[i].area] = 1;
            }
        }
    }
    return bad ? -1 : 0;
}

/* ---- An area's plan and its doors (docs/AUTOMAP.md "Doors keep the map's shape") ------------------------------
 * A door's part swap changes its room's collision, not just its doorway: area 6's cell doors swap record 33's part 44
 * (shut: no doorway, the room smaller, walled across) for part 15 (open). Built from the records as they are, the
 * room changed shape with its door, and floors the fog had under one block were under another. So a door the player
 * knows (open now, or its doorway seen open: the fog has a floor of its open part that is not there now) is built
 * open, whichever way it stands; its doorway's floors, while shut, are marked (amap_plan_doors: the fog's rays and
 * the lit level stop there, so the room behind it is drawn greyed, its shape kept). A door he does not know is built
 * as it stands, as before: a secret door shows the wall. The fog saved with doors shut keeps its floors under the
 * blocks they had then (the plan's alt list) */
static char doors_line[160]; /* the last area_plan's doors, for the log */

static void plan_take(PortAutomapPlan *to, PortAutomapPlan *from) {
    amap_plan_free(to);
    *to = *from;
    memset(from, 0, sizeof *from);
    from->area = -1;
}

static int area_plan(PortAutomapPlan *plan, int area, const unsigned char *now, const unsigned char *collision,
    unsigned int size) {
    static unsigned char open_rec[AMAP_RECORDS * AMAP_RECORD_BYTES], use_rec[AMAP_RECORDS * AMAP_RECORD_BYTES];
    static unsigned char shut_rec[AMAP_RECORDS * AMAP_RECORD_BYTES], unknown[AMAP_RECORDS];
    const size_t bytes = AMAP_RECORDS * AMAP_RECORD_BYTES;
    PortAutomapPlan probe = { .area = -1 }, now_plan = { .area = -1 }, shut_plan = { .area = -1 };
    const PortAutomapPlan *shut_of;
    int rc = -1, shut_doors = 0, known = 0, masked = 0;
    long cells, c;

    snprintf(doors_line, sizeof doors_line, "none");
    if (st_automap_door_records(area, now, open_rec, 1, NULL) != 0 || memcmp(open_rec, now, bytes) == 0) {
        /* (no door, or every door open now: the plan as it is) */
        if (amap_plan_build(plan, area, now, collision, size) != 0) {
            return -1;
        }
        memcpy(use_rec, now, bytes);
    } else {
        /* which shut doors he knows: a floor of the plan with every door open, not there now, seen */
        if (amap_plan_build(&probe, area, open_rec, collision, size) != 0 ||
            amap_plan_build(&now_plan, area, now, collision, size) != 0 ||
            amap_plan_doors(&probe, &now_plan, NULL) != 0) {
            goto out;
        }
        amap_fog_apply(&fog, &probe, now);
        memset(unknown, 1, sizeof unknown);
        cells = (long)probe.width * probe.height;
        for (c = 0; probe.shut != NULL && c < cells; c++) {
            const PortAutomapLayer *l = &probe.layers[c * PORT_AUTOMAP_LAYERS];
            int n, a;

            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                if (amap_plan_shut(&probe, c, n) && (probe.seen[c] & (1u << n)) &&
                    (a = st_automap_door_run_of(area, l[n].block)) >= 0) {
                    unknown[a] = 0;
                }
            }
        }
        st_automap_door_records(area, now, use_rec, 1, unknown);
        for (c = 0; c < AMAP_RECORDS; c++) {
            if (open_rec[c * AMAP_RECORD_BYTES] != now[c * AMAP_RECORD_BYTES] &&
                st_automap_door_run_of(area, (int)c) == (int)c) {
                shut_doors++;
                known += !unknown[c];
            }
        }
        if (memcmp(use_rec, now, bytes) == 0) {
            plan_take(plan, &now_plan);
        } else if (memcmp(use_rec, open_rec, bytes) == 0) {
            plan_take(plan, &probe);
        } else if (amap_plan_build(plan, area, use_rec, collision, size) != 0) {
            goto out;
        }
    }
    /* the fog saved with the doors shut: their floors' blocks then */
    st_automap_door_records(area, now, shut_rec, 0, NULL);
    shut_of = NULL;
    if (memcmp(shut_rec, use_rec, bytes) != 0) {
        if (memcmp(shut_rec, now, bytes) == 0 && now_plan.layers != NULL) {
            shut_of = &now_plan;
        } else if (amap_plan_build(&shut_plan, area, shut_rec, collision, size) == 0) {
            shut_of = &shut_plan;
        }
    }
    if (amap_plan_doors(plan, memcmp(use_rec, now, bytes) != 0 && now_plan.layers != NULL ? &now_plan : NULL,
            shut_of) != 0) {
        amap_plan_free(plan);
        goto out;
    }
    plan->layout = amap_layout_hash(area, now); /* (the lids' covers follow the records as they are) */
    cells = (long)plan->width * plan->height;
    for (c = 0; plan->shut != NULL && c < cells; c++) {
        unsigned char b = plan->shut[c];

        for (; b != 0; b &= (unsigned char)(b - 1)) {
            masked++;
        }
    }
    {
        /* the plan's shape (its floors, their kinds and walls, and the wall spans): the same whichever way a known
         * door stands (the test automap_door_shape) */
        unsigned int h = 2166136261u;
        long k;

        for (k = 0; k < cells * PORT_AUTOMAP_LAYERS; k++) {
            const PortAutomapLayer *l = &plan->layers[k];
            unsigned int v[3] = { (unsigned int)l->y, l->kind, l->flags & (unsigned)~PORT_AUTOMAP_WALKED };
            int b;

            for (b = 0; b < 3; b++) {
                h = (h ^ v[b]) * 16777619u;
            }
        }
        for (k = 0; k < cells * PORT_AUTOMAP_SOLIDS; k++) {
            h = (h ^ (unsigned int)plan->solid_top[k]) * 16777619u;
            h = (h ^ (unsigned int)plan->solid_bottom[k]) * 16777619u;
        }
        snprintf(doors_line, sizeof doors_line, "%d shut, %d of them known (drawn open), %d doorway floors shut, "
                 "%d floors under other blocks shut; shape %08x", shut_doors, known, masked, plan->alt_count, h);
    }
    rc = 0;
out:
    amap_plan_free(&probe);
    amap_plan_free(&now_plan);
    amap_plan_free(&shut_plan);
    return rc;
}

static int dump_area(int area, unsigned char *records, unsigned char *collision, const PortAutomapGame *g) {
    PortAutomapPlan plan = { .area = -1 };
    char path[1100], marks[256];
    int size, floor_cells, layers, walls, marks_ok;
    long mark = -1;
    FILE *f;

    size = st_fdat_read_member(area * 10 + 1, records, MEMBER_MAX);
    if (size < RECORDS_BYTES) {
        port_log("[automap] area %d: cannot read its map blocks (%d)\n", area, size);
        return -1;
    }
    size = st_fdat_read_member(area * 10 + 5, collision, MEMBER_MAX);
    if (size <= 0 || amap_plan_build(&plan, area, records, collision, (unsigned int)size) != 0) {
        port_log("[automap] area %d: no plan\n", area);
        return -1;
    }
    if (g->ready && g->area == area) {
        mark = amap_plan_cell(&plan, (float)g->position[0], (float)g->position[2]);
    }
    amap_plan_counts(&plan, &floor_cells, &layers, &walls);
    if (area >= 0 && area < 48) {
        disc_floor_cells[area] = floor_cells;
    }
    marks_ok = disc_census(area, marks, sizeof marks, &plan);
    snprintf(path, sizeof path, "%s/area_%02d.png", dump_dir, area);
    if (write_picture(&plan, path, mark) != 0) {
        port_log("[automap] cannot write %s\n", path);
    }
    snprintf(path, sizeof path, "%s/area_%02d.txt", dump_dir, area);
    if ((f = fopen(path, "w")) != NULL) {
        fprintf(f, "area %d\nblocks %d\ncells %d x %d (x0 %.0f z0 %.0f, %.0f units a cell)\nfloor_cells %d\n"
                   "layers %d\nwall_layers %d\ny %d .. %d\nmarkers %s\n",
            area, plan.blocks, plan.width, plan.height, (double)plan.x0, (double)plan.z0, (double)PORT_AUTOMAP_CELL,
            floor_cells, layers, walls, plan.min_y, plan.max_y, marks);
        fclose(f);
    }
    port_log("[automap] area %02d (%d bytes): %d blocks, %d x %d cells, %d floor cells, %d layers (%d walls), y %d .. %d; "
             "%d floors over the %d a cell keeps; %.1f MB\n", area, size, plan.blocks, plan.width, plan.height,
        floor_cells, layers, walls, plan.min_y, plan.max_y, plan.dropped, PORT_AUTOMAP_LAYERS,
        (double)plan.width * plan.height *
            (double)(sizeof(PortAutomapLayer) * PORT_AUTOMAP_LAYERS + 2 * sizeof(int) * PORT_AUTOMAP_SOLIDS + 1) /
            1048576.0);
    port_log("[automap] area %02d markers off the disc: %s%s\n", area, marks, marks_ok == 0 ? "" : " (FAILED)");
    amap_plan_free(&plan);
    return marks_ok;
}

/* the player's area from memory: its plan, the player's cell in it and the floor under the eye */
static int check_live(const PortAutomapGame *g) {
    long cell;
    int n, best = -1, floor_cells, layers, walls;

    if (amap_plan_build(&live_plan, g->area, g->records, g->collision, g->collision_size) != 0) {
        port_log("[automap] live area %d: no plan\n", g->area);
        return -1;
    }
    amap_plan_counts(&live_plan, &floor_cells, &layers, &walls);
    cell = amap_plan_cell(&live_plan, (float)g->position[0], (float)g->position[2]);
    if (cell >= 0) {
        const PortAutomapLayer *l = &live_plan.layers[cell * PORT_AUTOMAP_LAYERS];
        int foot = g->position[1] + EYE_HEIGHT;

        for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
            if (best < 0 || abs(l[n].y - foot) < abs(l[best].y - foot)) {
                best = n;
            }
        }
    }
    /* the markers from memory: each object marked is one the disc has, the same entry of the same kind (as
     * objects_load makes them; a door's state may differ). An area's script may have removed some since (area 10's
     * four healing points are gone in a new game): fewer is not an error */
    {
        static PortAutomapThing disc[PORT_AUTOMAP_THINGS];
        int n = st_automap_read_things(things, PORT_AUTOMAP_THINGS), objects = 0, k, d;
        int nd = st_automap_disc_things(g->area, disc, PORT_AUTOMAP_THINGS), same = 0;
        char line[256];

        for (k = 0; k < n; k++) {
            if (things[k].source != PORT_AUTOMAP_THING_OBJECT) {
                continue;
            }
            objects++;
            for (d = 0; d < nd; d++) {
                same += disc[d].index == things[k].index && disc[d].kind == things[k].kind;
            }
        }
        k = amap_markers_build(things, n, g->area, &game_names, AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES, markers,
            PORT_AUTOMAP_THINGS);
        census(line, sizeof line, markers, k);
        port_log("[automap] live area %02d markers: %s; %d objects, %d on the disc, %d the same\n", g->area, line,
            objects, nd, same);
        if (same != objects || nd < 0) {
            return -1;
        }
    }
    port_log("[automap] live area %02d: %d blocks, %d floor cells, %d layers; player at %d %d %d (block %d) %s%s",
        g->area, live_plan.blocks, floor_cells, layers, g->position[0], g->position[1], g->position[2], g->block,
        cell >= 0 ? "in the plan" : "OUTSIDE the plan", best >= 0 ? "" : ", no floor under him\n");
    if (best >= 0) {
        const PortAutomapLayer *l = &live_plan.layers[cell * PORT_AUTOMAP_LAYERS + best];

        port_log(", the floor at %d (eye %+d) of block %d\n", l->y, l->y - g->position[1], l->block);
    }
    /* the same plan as the disc's (but for the doors the game has opened: a few cells) */
    if (g->area >= 0 && g->area < 48 && abs(floor_cells - disc_floor_cells[g->area]) * 20 > disc_floor_cells[g->area]) {
        port_log("[automap] live area %02d: %d floor cells, the disc's plan %d\n", g->area, floor_cells,
            disc_floor_cells[g->area]);
        return -1;
    }
    return cell >= 0 && best >= 0 ? 0 : -1;
}

static void run_dump(const PortAutomapGame *g) {
    unsigned char *records = malloc(MEMBER_MAX), *collision = malloc(MEMBER_MAX);
    int i, done = 0, failed = 0;

    if (records == NULL || collision == NULL) {
        port_exit(1, "--automap-dump: out of memory");
    }
    for (i = 0; i < port_areas_count(); i++) {
        if (dump_area(port_areas_at(i), records, collision, g) == 0) {
            done++;
        } else {
            failed++;
        }
    }
    free(records);
    free(collision);
    if (check_live(g) != 0) {
        failed++;
    }
    /* the plan's way audit: every way out of an area has a way back from where it leads (the shops' and a way to
     * the missing area 39 left out); on the retail disc none is one-way */
    {
        int a, b, one_way = 0;

        for (a = 0; a < 48; a++) {
            for (b = 0; b < 48; b++) {
                /* (the shops 44-47 are left by their menu, not a way) */
                if (disc_links[a][b] && !disc_links[b][a] && a != b && b < 44 && port_areas_has(b)) {
                    port_log("[automap] a way from area %d to %d has no way back\n", a, b);
                    one_way++;
                }
            }
        }
        port_log("[automap] ways between areas: %d with no way back\n", one_way);
        failed += one_way;
    }
    port_log("[automap] dump: %d areas written to %s, %d failed\n", done, dump_dir, failed);
    port_exit(failed ? 1 : 0, "--automap-dump done");
}

/* ---- the fog's files ------------------------------------------------------------------------------------------- */
/* (docs/AUTOMAP.md "Where the fog is kept") live.stamap and the card saves' sidecars are in the data folder's
 * automap/; a headless run (the tests) keeps them only when ST_DATA_DIR names a folder of its own, so that tests
 * never touch the player's. A quick save's sidecar is beside the quick save, wherever that is. */

static int files_allowed(void) {
    const char *dir = getenv("ST_DATA_DIR");

    return !port_options.headless || (dir != NULL && dir[0] != 0);
}

static void automap_path(char *out, size_t size, const char *sub, const char *name, int create) {
    char folder[1024];

    port_data_folder(folder, sizeof folder, "automap", create);
    if (sub != NULL) {
        char nested[64];

        snprintf(nested, sizeof nested, "automap/%s", sub);
        port_data_folder(folder, sizeof folder, nested, create);
    }
    snprintf(out, size, "%s/%s", folder, name);
}

/* <file without .stquick or .stsave>.stamap (a quick save's, a manual save's: port/platform/save_file.c) */
static void quick_sidecar(char *out, size_t size, const char *quick_path) {
    size_t n = strlen(quick_path);

    if (n > 8 && strcmp(quick_path + n - 8, ".stquick") == 0) {
        snprintf(out, size, "%.*s.stamap", (int)(n - 8), quick_path);
    } else if (n > 7 && strcmp(quick_path + n - 7, ".stsave") == 0) {
        snprintf(out, size, "%.*s.stamap", (int)(n - 7), quick_path);
    } else {
        snprintf(out, size, "%s.stamap", quick_path);
    }
}

static const AmapAreaNames area_names = { port_area_key, port_area_number };

static int fog_write(const char *path) {
    unsigned char *data;
    size_t size = amap_fog_serialize(&fog, &area_names, &data);
    char tmp[1100];
    FILE *f;
    int ok;

    if (size == 0) {
        return -1;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", path); /* (written whole, then put in place) */
    f = fopen(tmp, "wb");
    ok = f != NULL && fwrite(data, 1, size, f) == size;
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    free(data);
    if (ok) {
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        port_log("[automap] cannot write %s\n", path);
        return -1;
    }
    return 0;
}

/* 0 and the fog replaced, or -1 (no such file, or not a fog file: the fog unchanged) */
static int fog_read(const char *path) {
    FILE *f = fopen(path, "rb");
    unsigned char *data;
    long size;
    int rc = -1;

    if (f == NULL) {
        return -1;
    }
    if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 &&
        (data = malloc((size_t)size)) != NULL) {
        if (fread(data, 1, (size_t)size, f) == (size_t)size) {
            rc = amap_fog_deserialize(&fog, &area_names, data, (size_t)size);
        }
        free(data);
    }
    fclose(f);
    if (rc != 0) {
        port_log("[automap] %s is not a fog file of this version: left as it is\n", path);
    }
    return rc;
}

/* the cells seen in every area (the logs the tests read) */
static int fog_cells(void) {
    int a, n = 0;

    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        n += amap_fog_count(&fog, a, 0);
    }
    return n;
}

static void fog_replaced(const char *why) {
    fog_apply = 1;
    tried_area = -1; /* (the doors the player knows come from the fog: area_plan builds the plan again) */
    live_dirty = 1;
    live_changed = port_vblank_count;
    reveal_cell = -2;
    port_log("[automap] fog: %s (%d cells seen, vblank %u)\n", why, fog_cells(), port_vblank_count);
}

/* live.stamap: written LIVE_DELAY after the last change (now: at once) */
static void live_flush(int now) {
    char path[1100];

    if (!live_dirty || !files_allowed() || (!now && port_vblank_count - live_changed < LIVE_DELAY)) {
        return;
    }
    live_dirty = 0;
    automap_path(path, sizeof path, NULL, "live.stamap", 1);
    fog_write(path);
}

static void live_at_exit(void) {
    live_flush(1);
}

static void live_start(void) {
    char path[1100];

    if (live_started) {
        return;
    }
    live_started = 1;
    atexit(live_at_exit);
    if (!files_allowed()) {
        return;
    }
    automap_path(path, sizeof path, NULL, "live.stamap", 0);
    if (fog_read(path) == 0) {
        fog_replaced("live.stamap read");
        live_dirty = 0;
    }
}

void port_automap_quick_saved(const char *quick_path) {
    char path[1100];

    quick_sidecar(path, sizeof path, quick_path);
    if (!port_automap.enabled) {
        remove(path); /* (the quick save before it in this slot had one: it is not this one's) */
        return;
    }
    if (fog_write(path) == 0) {
        port_log("[automap] fog written beside the quick save: %s (%d cells seen)\n", path, fog_cells());
    }
}

void port_automap_quick_loaded(const char *quick_path) {
    char path[1100];

    if (!port_automap.enabled) {
        return;
    }
    live_start();
    quick_sidecar(path, sizeof path, quick_path);
    if (fog_read(path) == 0) {
        new_game_pending = 0;
        fog_replaced("read beside the quick save");
    } else {
        port_log("[automap] no fog beside the quick save (%s): the fog stays as it is\n", path);
    }
}

/* The save state's "amap" section. Its globals are outside the state's images (st_sdk and the host): what is kept is
 * the fog as its file form, empty with the automap off. A state with none leaves the fog as it is. */
void port_automap_state(PortStateIo *io) {
    unsigned int size = 0;
    unsigned char *data = NULL;

    if (!io->loading && port_automap.enabled) {
        live_start();
        size = (unsigned int)amap_fog_serialize(&fog, &area_names, &data);
        port_log("[automap] fog into the save state (%d cells seen)\n", fog_cells());
    }
    PORT_STATE(io, size);
    if (io->loading && size > 0) {
        data = malloc(size);
        if (data == NULL) {
            port_exit(1, "a save state's automap: out of memory");
        }
    }
    if (size > 0) {
        port_state_bytes(io, data, size);
    }
    if (io->loading) {
        state_loaded = 1;
        new_game_pending = 0;
        if (size > 0 && port_automap.enabled) {
            live_start();
            if (amap_fog_deserialize(&fog, &area_names, data, size) == 0) {
                fog_replaced("from the save state");
            }
        }
        tried_area = -1; /* (the game's memory is another: the plan is built again) */
    }
    free(data);
}

/* the program changes and the card's saves (port/sdk/card.c) */
static void fog_session(const PortAutomapGame *g) {
    unsigned char data[SAVE_DATA_SIZE];
    int wrote;

    live_start();
    if (state_loaded) {
        state_loaded = 0;
        last_program = g->program;
    } else if (g->program != last_program) {
        last_program = g->program;
        if (g->program == 3) {
            new_game_pending = 1; /* (a card save loaded before play cancels it) */
        }
    }
    if (port_card_take_save_event(&wrote, data) && g->program == 3) {
        char name[64], path[1100];

        snprintf(name, sizeof name, "%016llx.stamap", amap_fog_hash(data, sizeof data));
        if (wrote) {
            if (files_allowed()) {
                automap_path(path, sizeof path, "card", name, 1);
                if (fog_write(path) == 0) {
                    port_log("[automap] card save: fog written to %s (%d cells seen)\n", path, fog_cells());
                }
            }
        } else {
            automap_path(path, sizeof path, "card", name, 0);
            if (files_allowed() && fog_read(path) == 0) {
                new_game_pending = 0;
                fog_replaced("a card save loaded: its fog");
            } else {
                new_game_pending = 0;
                port_log("[automap] card save loaded: no fog for it (%s), the fog stays as it is\n", name);
            }
        }
    }
}

/* ---- the map browser (docs/AUTOMAP.md "Browsing other areas") -------------------------------------------------- */
/* After holyland's game/automap.c map browser: a history of the areas shown, each built off the disc as the player
 * would find it (st_automap_disc_records: the doors' part swaps as the game makes them on entering it; the objects and
 * items as game_progress keeps them), under the fog the player has of it. Read only, on the host's stack. */
#define BROWSE_HISTORY 16
typedef struct {
    int area, from;
} BrowseStop;
static BrowseStop browse_history[BROWSE_HISTORY];
static int browse_depth;
static int browse_area = -1;           /* the area built in browse_plan_, -1 none */
static PortAutomapPlan browse_plan_ = { .area = -1 };
static unsigned char *browse_records;  /* its map blocks (the fog is made from them) */
static unsigned char *disc_records, *disc_collision; /* scratch for plans off the disc */
static PortAutomapThing browse_list[PORT_AUTOMAP_THINGS];
static PortAutomapMarker browse_marks[PORT_AUTOMAP_THINGS], browse_placed[PORT_AUTOMAP_THINGS];
static int browse_mark_count;
static PortAutomapPlayer browse_focus_ = { .area = -1 };

static int disc_buffers(void) {
    if (browse_records == NULL) {
        browse_records = malloc(MEMBER_MAX);
        disc_records = malloc(MEMBER_MAX);
        disc_collision = malloc(MEMBER_MAX);
    }
    return browse_records != NULL && disc_records != NULL && disc_collision != NULL ? 0 : -1;
}

/* an area's plan off the disc, its doors as the player would find them, under the player's fog; 0, or -1 */
static int disc_plan(int area, PortAutomapPlan *plan, unsigned char *records) {
    int size;

    if (disc_buffers() != 0 || st_automap_disc_records(area, records, MEMBER_MAX) < RECORDS_BYTES) {
        return -1;
    }
    size = st_fdat_read_member(area * 10 + 5, disc_collision, MEMBER_MAX);
    if (size <= 0 || area_plan(plan, area, records, disc_collision, (unsigned int)size) != 0) {
        return -1;
    }
    amap_fog_apply(&fog, plan, records);
    return 0;
}

/* the floor of the plan at (x, z) nearest height y (the highest with y NO_Y); NO_Y none */
static int floor_at(const PortAutomapPlan *p, float x, float z, int y) {
    long cell = amap_plan_cell(p, x, z);
    int n, best = PORT_AUTOMAP_NO_Y;

    if (cell < 0) {
        return PORT_AUTOMAP_NO_Y;
    }
    for (n = 0; n < PORT_AUTOMAP_LAYERS && p->layers[cell * PORT_AUTOMAP_LAYERS + n].y != PORT_AUTOMAP_NO_Y; n++) {
        int ly = p->layers[cell * PORT_AUTOMAP_LAYERS + n].y;

        if (best == PORT_AUTOMAP_NO_Y || (y != PORT_AUTOMAP_NO_Y && abs(ly - y) < abs(best - y))) {
            best = ly;
        }
    }
    return best;
}

static int browse_build(const BrowseStop *s) {
    int n, count, placed, i, ways = 0, seen, floor;
    float fx = 0.0f, fy = 0.0f, fz = 0.0f;

    if (!st_fdat_ready()) {
        return 0;
    }
    browse_area = -1;
    browse_mark_count = 0;
    amap_plan_free(&browse_plan_);
    memset(&browse_focus_, 0, sizeof browse_focus_);
    browse_focus_.area = s->area;
    browse_focus_.has_map = area_has_map(s->area);
    set_titles(&browse_focus_, s->area);
    if (!browse_focus_.has_map) {
        browse_area = s->area; /* (the stairwell and the shops: the title only) */
        port_log("[automap] browse: area %d (%s): no map, the title only (vblank %u)\n", s->area, browse_focus_.title,
            port_vblank_count);
        return 1;
    }
    if (disc_buffers() != 0 || disc_plan(s->area, &browse_plan_, browse_records) != 0) {
        port_log("[automap] browse: area %d cannot be read\n", s->area);
        return 0;
    }
    n = st_automap_browse_things(s->area, browse_list, PORT_AUTOMAP_THINGS);
    secrets_found(browse_list, n < 0 ? 0 : n, s->area, browse_records, &browse_plan_);
    browse_lids.count = 0; /* (a plan just built) */
    cover_lids(&browse_plan_, &browse_lids, browse_list, n < 0 ? 0 : n, s->area);
    count = amap_markers_build(browse_list, n < 0 ? 0 : n, s->area, &game_names, cheats_now(), browse_marks,
        PORT_AUTOMAP_THINGS);
    count = amap_markers_shown(browse_marks, count, browse_list, cheats_now());
    amap_markers_fit(browse_marks, count, browse_list, &browse_plan_);
    count += amap_markers_secrets(s->area, browse_records, cheats_now(), browse_marks + count,
        PORT_AUTOMAP_THINGS - count);
    /* the markers the player has seen (all with the reveal cheat); a way into another area can be clicked */
    memcpy(browse_placed, browse_marks, sizeof browse_marks[0] * (size_t)count);
    browse_mark_count = amap_markers_place(browse_marks, count, &browse_plan_, port_automap.reveal);
    browse_mark_count += amap_markers_hazards(&browse_plan_, port_automap.reveal, browse_marks + browse_mark_count,
        PORT_AUTOMAP_THINGS - browse_mark_count);
    for (i = 0; i < browse_mark_count; i++) {
        PortAutomapMarker *m = &browse_marks[i];

        if (m->kind == PORT_AUTOMAP_MARK_EXIT && m->area != s->area && port_areas_has(m->area)) {
            m->flags |= PORT_AUTOMAP_MARK_BROWSE;
        }
    }
    /* the point it is shown from (the level the full map shows first): its ways back to where it was reached from
     * that the player has seen, on their floors; else the seen floor nearest its way back (or any seen floor); else
     * its way back, its first way out, the middle of the plan */
    placed = amap_markers_place(browse_placed, count, &browse_plan_, 1);
    for (i = 0; i < browse_mark_count; i++) {
        if (browse_marks[i].kind == PORT_AUTOMAP_MARK_EXIT && browse_marks[i].area == s->from) {
            fx += browse_marks[i].x;
            fy += browse_marks[i].y;
            fz += browse_marks[i].z;
            ways++;
        }
    }
    if (ways == 0) {
        float bx = 0.0f, bz = 0.0f, best = -1.0f;
        int back = 0;
        long c, cells = (long)browse_plan_.width * browse_plan_.height;

        for (i = 0; i < placed && !back; i++) {
            if (browse_placed[i].kind == PORT_AUTOMAP_MARK_EXIT && (browse_placed[i].area == s->from || s->from < 0)) {
                bx = browse_placed[i].x;
                bz = browse_placed[i].z;
                fy = browse_placed[i].y;
                back = 1;
            }
        }
        for (c = 0; c < cells; c++) {
            const PortAutomapLayer *l = &browse_plan_.layers[c * PORT_AUTOMAP_LAYERS];
            float cx = browse_plan_.x0 + ((float)(c % browse_plan_.width) + 0.5f) * PORT_AUTOMAP_CELL;
            float cz = browse_plan_.z0 + ((float)(c / browse_plan_.width) + 0.5f) * PORT_AUTOMAP_CELL;
            float d = (cx - bx) * (cx - bx) + (cz - bz) * (cz - bz);
            int n;

            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                if (!(l[n].flags & PORT_AUTOMAP_WALL) && (browse_plan_.seen[c] >> n & 1) && (best < 0.0f || (back && d < best))) {
                    best = d;
                    fx = cx;
                    fz = cz;
                    fy = (float)l[n].y;
                }
            }
        }
        if (best >= 0.0f) {
            ways = 1;
        } else if (back) {
            fx = bx;
            fz = bz;
            ways = 1;
        }
    }
    for (i = 0; i < placed && ways == 0; i++) {
        if (browse_placed[i].kind == PORT_AUTOMAP_MARK_EXIT) {
            fx = browse_placed[i].x;
            fy = browse_placed[i].y;
            fz = browse_placed[i].z;
            ways = 1;
        }
    }
    if (ways == 0) {
        fx = browse_plan_.x0 + (float)browse_plan_.width * PORT_AUTOMAP_CELL * 0.5f;
        fz = browse_plan_.z0 + (float)browse_plan_.height * PORT_AUTOMAP_CELL * 0.5f;
        fy = (float)browse_plan_.min_y;
        ways = 1;
    }
    browse_focus_.x = fx / (float)ways;
    browse_focus_.z = fz / (float)ways;
    browse_focus_.y = fy / (float)ways;
    i = floor_at(&browse_plan_, browse_focus_.x, browse_focus_.z, (int)browse_focus_.y);
    if (i != PORT_AUTOMAP_NO_Y) {
        browse_focus_.y = (float)i;
    }
    browse_area = s->area;
    amap_explored(&browse_plan_, &seen, &floor);
    port_log("[automap] browse: area %d (%s): plan %d x %d cells (%d blocks), %d markers, %d of %d floor cells seen, "
             "shown from %.0f %.0f %.0f (vblank %u)\n",
        s->area, browse_focus_.title, browse_plan_.width, browse_plan_.height, browse_plan_.blocks, browse_mark_count,
        seen, floor, (double)browse_focus_.x, (double)browse_focus_.y, (double)browse_focus_.z, port_vblank_count);
    return 1;
}

int port_automap_browse(int area, int from) {
    BrowseStop stop;

    if (!port_automap.enabled || !port_areas_has(area)) {
        return 0;
    }
    if (area == player.area) { /* (the way back into the player's own area: home) */
        port_automap_browse_home();
        return 1;
    }
    stop.area = area;
    stop.from = from;
    if (!browse_build(&stop)) {
        return 0;
    }
    if (browse_depth == BROWSE_HISTORY) {
        memmove(browse_history, browse_history + 1, sizeof browse_history[0] * (BROWSE_HISTORY - 1));
        browse_depth--;
    }
    browse_history[browse_depth++] = stop;
    return 1;
}

void port_automap_browse_back(void) {
    while (browse_depth > 1) {
        browse_depth--;
        if (browse_build(&browse_history[browse_depth - 1])) {
            return;
        }
    }
    port_automap_browse_home();
}

void port_automap_browse_home(void) {
    if (browse_depth > 0) {
        port_log("[automap] browse: home (vblank %u)\n", port_vblank_count);
    }
    browse_depth = 0;
}

int port_automap_browsing(void) {
    return port_automap.enabled && browse_depth > 0 && browse_area >= 0 ? browse_area : -1;
}

const PortAutomapPlan *port_automap_browse_plan(void) {
    return port_automap_browsing() >= 0 && browse_plan_.layers != NULL ? &browse_plan_ : NULL;
}

int port_automap_browse_markers(const PortAutomapMarker **list) {
    *list = browse_marks;
    return port_automap_browsing() >= 0 ? browse_mark_count : 0;
}

void port_automap_browse_focus(PortAutomapPlayer *out) {
    *out = browse_focus_;
}

int port_automap_browse_self_test(void) {
    PortAutomapPlan plan = { .area = -1 };
    const PortAutomapPlan *live = port_automap_plan();
    long cells, c;
    int differ = 0, lost = 0, shared = 0, n;

    if (live == NULL || disc_buffers() != 0 || disc_plan(live->area, &plan, disc_records) != 0) {
        port_log("[automap] browse self: no plan\n");
        return -1;
    }
    if (plan.width != live->width || plan.height != live->height || plan.x0 != live->x0 || plan.z0 != live->z0) {
        port_log("[automap] browse self: area %d: %d x %d cells off the disc, %d x %d live\n", live->area, plan.width,
            plan.height, live->width, live->height);
        amap_plan_free(&plan);
        return -1;
    }
    /* the plan's cells: the same floors (height, kind, wall) of the same blocks. The seen bits are compared apart: the
     * fog keeps a bit per block cell, so a disc plan made from it shows both floors of a block in a cell where the
     * live plan marked only the one the player saw (docs/AUTOMAP.md "The fog of war") */
    cells = (long)plan.width * plan.height;
    for (c = 0; c < cells; c++) {
        for (n = 0; n < PORT_AUTOMAP_LAYERS; n++) {
            const PortAutomapLayer *a = &plan.layers[c * PORT_AUTOMAP_LAYERS + n], *b = &live->layers[c * PORT_AUTOMAP_LAYERS + n];

            if (a->y != b->y || (a->y != PORT_AUTOMAP_NO_Y && (a->kind != b->kind || a->block != b->block ||
                                                               (a->flags & PORT_AUTOMAP_WALL) != (b->flags & PORT_AUTOMAP_WALL)))) {
                if (differ < 8) {
                    port_log("[automap] browse self: cell %ld layer %d: disc y %d kind %d flags %d block %d, live y %d "
                             "kind %d flags %d block %d\n",
                        c, n, a->y, a->kind, a->flags, a->block, b->y, b->kind, b->flags, b->block);
                }
                differ++;
                break;
            }
            if (a->y != PORT_AUTOMAP_NO_Y && (live->seen[c] >> n & 1) && !(plan.seen[c] >> n & 1)) {
                lost++; /* (seen live, not off the disc: the fog lost it) */
            }
            if (a->y != PORT_AUTOMAP_NO_Y && !(live->seen[c] >> n & 1) && (plan.seen[c] >> n & 1)) {
                shared++;
            }
        }
    }
    port_log("[automap] browse self: area %d: %ld cells, %d differ from the live plan; seen: %d floors lost, %d more "
             "(a block's floors in one cell share a fog bit)\n", live->area, cells, differ, lost, shared);
    differ += lost;
    amap_plan_free(&plan);
    return differ;
}

/* ---- the Tower view (docs/AUTOMAP.md "The Tower view") ------------------------------------------------------------ */
static PortAutomapTowerArea tower[48];
static int tower_count;
static int tower_links_read;
static int tower_links[48][PORT_AUTOMAP_TOWER_LINKS], tower_link_count[48];
static int tower_fog_at[48] = { -1 }; /* the fog's cell count of the area when its explored part was counted */
static int tower_seen[48], tower_floor[48];
static unsigned int tower_vblank;
static int tower_area = -1;

static void tower_read_links(void) {
    static PortAutomapThing list[PORT_AUTOMAP_THINGS];
    static PortAutomapMarker marks[PORT_AUTOMAP_THINGS];
    int g, k;

    tower_links_read = 1;
    for (g = 0; g < AMAP_TOWER_GROUPS; g++) {
        for (k = 0; k < amap_tower_groups[g].count; k++) {
            int area = amap_tower_groups[g].areas[k];
            int n = st_automap_disc_things(area, list, PORT_AUTOMAP_THINGS), count;

            if (n < 0) {
                continue;
            }
            count = amap_markers_build(list, n, area, &game_names, AMAP_CHEAT_ITEMS, marks, PORT_AUTOMAP_THINGS);
            tower_link_count[area] = amap_links_add(tower_links[area], 0, PORT_AUTOMAP_TOWER_LINKS, marks, count, area);
        }
    }
}

int port_automap_tower(const PortAutomapTowerArea **list) {
    static int started;
    int g, k;

    *list = tower;
    if (!st_fdat_ready()) {
        return 0;
    }
    if (!started) {
        started = 1;
        for (k = 0; k < 48; k++) {
            tower_fog_at[k] = -1;
        }
    }
    if (!tower_links_read) {
        tower_read_links();
    }
    if (tower_count > 0 && port_vblank_count - tower_vblank < 30 && tower_area == player.area) {
        return tower_count; /* (counted again twice a second at most: the explored parts scan the plans) */
    }
    tower_vblank = port_vblank_count;
    tower_area = player.area;
    tower_count = 0;
    for (g = 0; g < AMAP_TOWER_GROUPS; g++) {
        for (k = 0; k < amap_tower_groups[g].count; k++) {
            int area = amap_tower_groups[g].areas[k];
            PortAutomapTowerArea *t = &tower[tower_count++];
            PortAutomapAreaState st;

            memset(t, 0, sizeof *t);
            t->area = area;
            t->group = g;
            if (st_automap_area_state(area, &st) == 0) {
                t->visited = st.visited;
                t->kill_pct = amap_kill_percent(area, st.kills);
            } else {
                t->kill_pct = -1;
            }
            t->here = area == player.area;
            t->has_map = area_has_map(area);
            memcpy(t->links, tower_links[area], sizeof t->links);
            t->link_count = tower_link_count[area];
            if (!t->has_map) {
                t->explored_pct = -1;
                continue;
            }
            /* the explored part: the player's area from the live plan, the others off the disc, counted again only
             * when their fog changed */
            if (t->here && port_automap_plan() != NULL) {
                amap_explored(port_automap_plan(), &tower_seen[area], &tower_floor[area]);
                tower_fog_at[area] = -1;
            } else {
                int fog_now = amap_fog_count(&fog, area, 0);

                if (fog_now != tower_fog_at[area]) {
                    PortAutomapPlan plan = { .area = -1 };

                    tower_fog_at[area] = fog_now;
                    tower_seen[area] = 0;
                    if (fog_now > 0 && disc_buffers() == 0 && disc_plan(area, &plan, disc_records) == 0) {
                        amap_explored(&plan, &tower_seen[area], &tower_floor[area]);
                        amap_plan_free(&plan);
                    } else if (tower_floor[area] == 0) {
                        tower_floor[area] = 1; /* (nothing seen: 0 %, its size not needed) */
                    }
                }
            }
            t->seen = tower_seen[area];
            t->floor = tower_floor[area];
            t->explored_pct = amap_percent(t->seen, t->floor);
        }
    }
    return tower_count;
}

/* ---- the poll ----------------------------------------------------------------------------------------------- */

void port_automap_vblank(void) {
    PortAutomapGame g;

    if (dump_dir != NULL && port_vblank_count >= dump_at) {
        st_automap_read(&g);
        if (g.ready && st_fdat_ready()) {
            run_dump(&g);
        }
        return;
    }
    if (!port_automap.enabled) {
        unsigned char data[SAVE_DATA_SIZE];
        int wrote;

        full_open = 0;
        player.in_play = 0;
        (void)port_card_take_save_event(&wrote, data); /* (a save made with the automap off has no fog) */
        return;
    }
    st_automap_read(&g);
    fog_session(&g);
    player.in_play = g.ready && !st_controls_menu_open();
    player.entering = g.entering;
    if (!g.ready) {
        live_flush(0);
        return; /* (the plan and the player stay as they were: a scene, a load, a menu) */
    }
    if (player.in_play && new_game_pending) {
        new_game_pending = 0;
        amap_fog_clear(&fog);
        fog_replaced("a new game: the fog starts empty");
    }
    if (g.area != player.area) {
        port_automap_browse_home(); /* (the player's own area changed under the map browser) */
        player.area = g.area;
        player.has_map = area_has_map(g.area);
        set_titles(&player, g.area);
    }
    player.x = (float)g.position[0];
    player.y = (float)(g.position[1] + EYE_HEIGHT);
    player.z = (float)g.position[2];
    player.heading = (float)g.heading * (6.2831853f / 4096.0f);
    if (player.has_map && (tried_area != g.area || tried_layout != amap_layout_hash(g.area, g.records))) {
        tried_area = g.area;
        tried_layout = amap_layout_hash(g.area, g.records);
        if (area_plan(&live_plan, g.area, g.records, g.collision, g.collision_size) == 0) {
            port_log("[automap] area %d: plan %d x %d cells (%d blocks); doors: %s\n", g.area, live_plan.width,
                live_plan.height, live_plan.blocks, doors_line);
            fog_apply = 1;
        } else {
            port_log("[automap] area %d: no plan\n", g.area);
        }
    }
    if (live_plan.layers != NULL && live_plan.area == g.area) {
        if (fog_apply) {
            fog_apply = 0;
            amap_fog_apply(&fog, &live_plan, g.records);
            reveal_cell = -2;
        }
        if (player.in_play) {
            long cell = amap_plan_cell(&live_plan, player.x, player.z);
            unsigned int walked_before = fog.distance;
            int changed = amap_fog_walk(&fog, &live_plan, g.records, player.x, (int)player.y, player.z);

            changed |= fog.distance != walked_before; /* (the trail moved on: live.stamap keeps it) */

            if (cell != reveal_cell || port_vblank_count - reveal_vblank >= REVEAL_EVERY) {
                reveal_cell = cell;
                reveal_vblank = port_vblank_count;
                changed |= amap_fog_reveal(&fog, &live_plan, g.records, player.x, (int)player.y, player.z,
                    (float)port_automap.fog_reach * AMAP_FOG_REACH_UNIT,
                    (float)port_automap.fog_reach * AMAP_FOG_REACH_UNIT); /* (as far up and down as across) */
            }
            if (changed) {
                live_dirty = 1;
                live_changed = port_vblank_count;
            }
        }
        trail_n = port_automap.trail == PORT_AUTOMAP_TRAIL_RECENT
                      ? amap_fog_trail_cells(&fog, &live_plan, g.records, port_automap.trail_steps, trail_cells,
                            AMAP_TRAIL_MAX)
                      : 0;
    }
    if (player.has_map && live_plan.layers != NULL && live_plan.area == g.area) {
        update_markers(&g);
    }
    live_flush(0);
    if (!player.in_play) {
        full_open = 0; /* (a menu or a scene came up under it) */
    }
}
