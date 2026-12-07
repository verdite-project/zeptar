/*
 * The automap's markers on synthetic things (port/automap/automap_markers.c, docs/AUTOMAP.md "Tests"): each kind's
 * marker and label, locks and keys by name, the warps' area names, the creatures only with their cheat and their
 * names only once in the creature book, hidden items only with the items cheat, and the placing on a plan (the floor
 * under a marker, the fog); the cheats (M6): each flag shows only its own, the guide's hints and the ids, the lock
 * groups and the script's map blocks. Run from test_plan.c's main. The names and hints are the test's own, not the
 * game's.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_guide.h"
#include "automap_markers.h"
#include "automap_plan.h"

static int failures;

#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                      \
            printf(__VA_ARGS__);                                                                             \
            printf("\n");                                                                                    \
            failures++;                                                                                      \
        }                                                                                                    \
    } while (0)

static const char *area_name(int area) {
    return area == 7 ? "THE TEST HALL" : NULL;
}

static const char *item_name(int item) {
    return item == 274 ? "TEST KEY" : item == 100 ? "TEST SWORD" : item == 303 ? "TEST SLOT KEY" : NULL;
}

static const char *creature_name(int kind) {
    return kind == 5 ? "TEST BEAST" : kind == 6 ? "TEST KEEPER" : NULL;
}

/* the test's guide: one hint for area 3's object #4 and one for its creature #9 */
static const char *test_hint(int area, int source, int index) {
    if (area == 3 && source == PORT_AUTOMAP_THING_OBJECT && index == 4) {
        return "TEST HINT: PULL THE LEVER";
    }
    if (area == 3 && source == PORT_AUTOMAP_THING_CREATURE && index == 9) {
        return "TEST HINT: ITS WEAK SIDE";
    }
    return NULL;
}

/* the test's notes: area 3's object #20 is scenery, #21 a secret door, #22 hidden until opened */
static int test_note(int area, int source, int index) {
    if (area == 3 && source == PORT_AUTOMAP_THING_OBJECT && index == 20) {
        return AMAP_NOTE_SCENERY;
    }
    if (area == 3 && source == PORT_AUTOMAP_THING_OBJECT && index == 22) {
        return AMAP_NOTE_HIDDEN;
    }
    return area == 3 && source == PORT_AUTOMAP_THING_OBJECT && index == 21 ? AMAP_NOTE_SECRET_DOOR : AMAP_NOTE_NONE;
}

static const AmapNames names = { area_name, item_name, creature_name, test_hint, test_note };

static PortAutomapThing object(int kind, int lock, int state) {
    PortAutomapThing t;

    memset(&t, 0, sizeof t);
    t.source = PORT_AUTOMAP_THING_OBJECT;
    t.kind = (unsigned short)kind;
    t.lock = lock;
    t.state = state;
    t.x = 4096;
    t.z = 8192;
    return t;
}

static PortAutomapThing thing(int source, int kind, int state) {
    PortAutomapThing t;

    memset(&t, 0, sizeof t);
    t.source = (unsigned char)source;
    t.kind = (unsigned short)kind;
    t.state = state;
    return t;
}

static PortAutomapMarker one(PortAutomapThing t, int items, int creatures, int *count) {
    PortAutomapMarker m[2];

    memset(m, 0, sizeof m);
    *count = amap_markers_build(&t, 1, 3, &names, (items ? AMAP_CHEAT_ITEMS : 0) | (creatures ? AMAP_CHEAT_CREATURES : 0),
        m, 2);
    return m[0];
}

static void test_objects(void) {
    PortAutomapMarker m;
    int n;

    m = one(object(0, 255, 0), 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_DOOR && strcmp(m.text, "Door") == 0, "a door: %d %s", m.kind, m.text);
    CHECK(m.length > 1000.0f && m.x == 4096.0f && m.z == 8192.0f, "its span and place");
    m = one(object(1, 255, 255), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_DOOR && (m.flags & PORT_AUTOMAP_MARK_DONE) && strcmp(m.text, "Door\nOpen") == 0,
        "an open door: %s", m.text);
    m = one(object(0, 2, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR && strcmp(m.text, "Locked door\nKey: TEST KEY") == 0,
        "a door locked with key 274 (lock 2): %s", m.text);
    m = one(object(0, 3, 0), 0, 0, &n);
    CHECK(strcmp(m.text, "Locked door\nKey: Item 275") == 0, "a key without a name: %s", m.text);
    m = one(object(50, 251, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_MECHANISM &&
              strstr(m.text, "Locked mechanism\nOpens from one side only (its front)"),
        "a kind 50 opening from its front: %s", m.text);
    m = one(object(0, 0xf1, 0), 0, 0, &n);
    CHECK(strcmp(m.text, "Locked door\nOpened from elsewhere") == 0, "a group lock: %s", m.text);
    m = one(object(0, 254, 0), 0, 0, &n);
    CHECK(strcmp(m.text, "Locked door\nNo key opens it") == 0, "no key: %s", m.text);
    m = one(object(237, 7, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_EXIT && m.area == 7 && strncmp(m.text, "To THE TEST HALL\n", 17) == 0,
        "a warp names its area: %s", m.text);
    m = one(object(239, 9, 0), 0, 0, &n);
    CHECK(strncmp(m.text, "To Area 9\n", 10) == 0 && strstr(m.text, "walk in"), "an area without a name: %s", m.text);
    m = one(object(224, 7, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_EXIT && m.area == 7 && strcmp(m.text, "To THE TEST HALL\nA passage") == 0 &&
              m.x == 6144.0f && m.z == 10240.0f,
        "a passage, in the middle of its cell: %s at %.0f %.0f", m.text, (double)m.x, (double)m.z);
    {
        PortAutomapThing t = object(224, 3, 0);
        PortAutomapMarker two[2];

        /* the area loaded again with no event button: a trigger beside a door, the secrets cheat only */
        one(t, 0, 0, &n);
        CHECK(n == 0, "a trigger loading the area it is in has no marker: %d", n);
        CHECK(amap_markers_build(&t, 1, 3, &names, AMAP_CHEAT_SECRETS, two, 2) == 1 &&
                  (two[0].flags & PORT_AUTOMAP_MARK_FAINT) &&
                  strncmp(two[0].text, "A trigger within this area", 26) == 0,
            "... with the secrets cheat, faint: %s", two[0].text);
        t.arg = 1;
        m = one(t, 0, 0, &n);
        CHECK(m.kind == PORT_AUTOMAP_MARK_EXIT && strcmp(m.text, "A passage within this area\n(the event button)") == 0,
            "a passage of the event button to the area it is in: %s", m.text);
    }
    m = one(object(14, 255, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_SAVE && strcmp(m.text, "Save point") == 0, "a save point");
    m = one(object(226, 255, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_HEALING && strncmp(m.text, "Healing point", 13) == 0, "a healing point");
    m = one(object(225, 255, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_MESSAGE, "a message stone");
    one(object(236, 255, 0), 0, 0, &n);
    CHECK(n == 0, "a sound source is not marked");
}

static void test_items_and_creatures(void) {
    PortAutomapThing t;
    PortAutomapMarker m;
    int n;

    m = one(thing(PORT_AUTOMAP_THING_ITEM, 100, 2), 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_ITEM && strcmp(m.text, "TEST SWORD") == 0, "an item: %s", m.text);
    m = one(thing(PORT_AUTOMAP_THING_ITEM, 101, 2), 0, 0, &n);
    CHECK(strcmp(m.text, "Item 101") == 0, "an item without a name: %s", m.text);
    one(thing(PORT_AUTOMAP_THING_ITEM, 100, 4), 0, 0, &n);
    CHECK(n == 0, "a hidden item: only with the items cheat");
    m = one(thing(PORT_AUTOMAP_THING_ITEM, 100, 4), 1, 0, &n);
    CHECK(n == 1 && (m.flags & PORT_AUTOMAP_MARK_FAINT) && (m.flags & PORT_AUTOMAP_MARK_CHEAT), "with it: faint");
    one(thing(PORT_AUTOMAP_THING_ITEM, 100, 3), 1, 1, &n);
    CHECK(n == 0, "an item picked up");

    t = thing(PORT_AUTOMAP_THING_CREATURE, 5, 1);
    t.hp = 30;
    t.max_hp = 40;
    one(t, 1, 0, &n);
    CHECK(n == 0, "a creature: only with the creatures cheat");
    m = one(t, 0, 1, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_ENEMY &&
              strcmp(m.text, "TEST BEAST\nHP 30 / 40\nNot in your creature book yet") == 0,
        "not in the book: named with the cheat (M6), and not in the book: %s", m.text);
    t.known = 1;
    m = one(t, 0, 1, &n);
    CHECK(strcmp(m.text, "TEST BEAST\nHP 30 / 40") == 0, "in the book: its name: %s", m.text);
    t.state = 0;
    one(t, 0, 0, &n);
    CHECK(n == 0, "a creature waiting to spawn: not without the cheat");
    m = one(t, 0, 1, &n);
    CHECK(n == 1 && (m.flags & PORT_AUTOMAP_MARK_FAINT) && strcmp(m.text, "TEST BEAST\nNot here now: it may appear here") == 0,
        "waiting, with the creatures cheat: faint, where it may appear: %s", m.text);
    t.state = 3;
    one(t, 0, 1, &n);
    CHECK(n == 0, "a creature gone");
    t = thing(PORT_AUTOMAP_THING_CREATURE, 6, 2);
    t.flags = 0x2000000;
    m = one(t, 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_PERSON && strncmp(m.text, "TEST KEEPER\n", 12) == 0,
        "a person, without cheats: %s", m.text);
}

/* a plan of 8 x 8 cells from (0, 0): a floor at y 1000 everywhere, a second at -3096 over the right half; the left
 * half seen */
static void test_place(void) {
    PortAutomapPlan p;
    PortAutomapMarker list[3];
    int c, n;

    memset(&p, 0, sizeof p);
    p.width = p.height = 8;
    p.layers = malloc(64 * PORT_AUTOMAP_LAYERS * sizeof *p.layers);
    p.seen = calloc(64, 1);
    for (c = 0; c < 64 * PORT_AUTOMAP_LAYERS; c++) {
        p.layers[c].y = PORT_AUTOMAP_NO_Y;
    }
    for (c = 0; c < 64; c++) {
        int right = c % 8 >= 4;

        p.layers[c * PORT_AUTOMAP_LAYERS + right].y = 1000;
        if (right) {
            p.layers[c * PORT_AUTOMAP_LAYERS].y = -3096;
        } else {
            p.seen[c] = 1;
        }
    }
    memset(list, 0, sizeof list);
    list[0].x = 300.0f; /* the left half: seen */
    list[0].z = 300.0f;
    list[0].y = 400.0f; /* (over its floor: it gets the floor) */
    list[1].x = 1800.0f; /* the right half: not seen */
    list[1].z = 300.0f;
    list[1].y = 900.0f;
    list[2].x = 1800.0f;
    list[2].z = 1800.0f;
    list[2].y = -3200.0f; /* on the upper floor */
    n = amap_markers_place(list, 3, &p, 0);
    CHECK(n == 1 && list[0].x == 300.0f && list[0].y == 1000.0f, "only the seen one, on its floor: %d, y %.0f", n,
        (double)list[0].y);
    list[1].x = 1800.0f;
    list[1].z = 300.0f;
    list[1].y = 900.0f;
    list[2].x = 1800.0f;
    list[2].z = 1800.0f;
    list[2].y = -3200.0f;
    n = amap_markers_place(list, 3, &p, 1);
    CHECK(n == 3 && list[1].y == 1000.0f && list[2].y == -3096.0f, "the reveal cheat: all, each on its own floor: "
        "%d, %.0f %.0f", n, (double)list[1].y, (double)list[2].y);
    free(p.layers);
    free(p.seen);
}

/* the deadly drops (M7): a plan of 8 x 8 cells, a floor everywhere; a deadly 3 x 2 patch of block 68 (seen) at cells
 * 1..3, 1..2, another of block 9 (not seen) at 6, 6: one marker for the block seen, at a cell of its patch, and with
 * the reveal cheat one for each */
static void test_hazards(void) {
    PortAutomapPlan p;
    PortAutomapMarker out[4];
    int c, n;

    memset(&p, 0, sizeof p);
    p.width = p.height = 8;
    p.layers = malloc(64 * PORT_AUTOMAP_LAYERS * sizeof *p.layers);
    p.seen = calloc(64, 1);
    for (c = 0; c < 64 * PORT_AUTOMAP_LAYERS; c++) {
        p.layers[c].y = PORT_AUTOMAP_NO_Y;
    }
    for (c = 0; c < 64; c++) {
        int i = c % 8, j = c / 8;
        PortAutomapLayer *l = &p.layers[c * PORT_AUTOMAP_LAYERS];

        l->y = 1000;
        l->block = 1;
        if (i >= 1 && i <= 3 && j >= 1 && j <= 2) {
            l->kind = PORT_AUTOMAP_DEATH;
            l->block = 68;
            p.seen[c] = 1;
        } else if (i == 6 && j == 6) {
            l->kind = PORT_AUTOMAP_DEATH;
            l->block = 9;
        }
    }
    n = amap_markers_hazards(&p, 0, out, 4);
    CHECK(n == 1 && out[0].kind == PORT_AUTOMAP_MARK_HAZARD && out[0].index == 68 && out[0].thing == -1,
          "one marker, for the drop seen (%d)", n);
    CHECK(n == 1 && out[0].x == 2.5f * PORT_AUTOMAP_CELL && out[0].z >= 1.0f * PORT_AUTOMAP_CELL &&
              out[0].z < 3.0f * PORT_AUTOMAP_CELL && out[0].y == 1000.0f,
          "in the middle of its patch (%.0f %.0f)", (double)out[0].x, (double)out[0].z);
    CHECK(n == 1 && strncmp(out[0].text, "Deadly drop", 11) == 0, "its label");
    n = amap_markers_hazards(&p, 1, out, 4);
    CHECK(n == 2 && out[1].index == 9, "the reveal cheat: each drop (%d)", n);
    CHECK(amap_markers_hazards(&p, 1, out, 1) == 1, "no more than max");
    free(p.layers);
    free(p.seen);
}

static int has_line(const char *text, const char *line) {
    const char *p = strstr(text, line);
    size_t n = strlen(line);

    return p != NULL && (p == text || p[-1] == '\n') && (p[n] == 0 || p[n] == '\n');
}

/* each cheat flag shows its own and nothing else; the hints; the ids */
static void test_cheats(void) {
    PortAutomapThing list[6];
    PortAutomapMarker m[8];
    const int all = AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES | AMAP_CHEAT_SECRETS | AMAP_CHEAT_HINTS | AMAP_CHEAT_IDS;
    int n, k;

    /* a group gate (#4, group 0xf1), two doors of its group (a door and a gate) and one of another, an item gate hiding
     * table C entry 2, and that item, hidden */
    list[0] = object(52, 255, 0);
    list[0].index = 4;
    list[0].link = 0xf1;
    list[1] = object(0, 0xf1, 0);
    list[1].index = 5;
    list[2] = object(50, 0xf1, 0);
    list[2].index = 6;
    list[3] = object(0, 0xf2, 0);
    list[3].index = 7;
    list[4] = object(51, 255, 0);
    list[4].index = 8;
    list[4].link = 2;
    list[5] = thing(PORT_AUTOMAP_THING_ITEM, 100, 4);
    list[5].index = 2;

    n = amap_markers_build(list, 6, 3, &names, 0, m, 8);
    CHECK(n == 5, "no cheat: the hidden item left out: %d", n);
    for (k = 0; k < n; k++) {
        CHECK(m[k].group == -1 && !(m[k].flags & PORT_AUTOMAP_MARK_CHEAT) && !strstr(m[k].text, "(object #") &&
                  !strstr(m[k].text, "TEST HINT") && !strstr(m[k].text, "Hides"),
            "no cheat: nothing extra: %s", m[k].text);
    }
    CHECK(m[0].flags & PORT_AUTOMAP_MARK_HINT, "a hinted marker is flagged without the cheat (no line)");

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_SECRETS, m, 8);
    CHECK(n == 5 && m[0].group == 0xf1 && (m[0].flags & PORT_AUTOMAP_MARK_OPENER) &&
              has_line(m[0].text, "Works 2 doors and mechanisms with it (linked)") &&
              strncmp(m[0].text, "Switch\nOpens and shuts others with it", 37) == 0,
        "secrets: the group gate opens two: %s", m[0].text);
    CHECK(m[1].group == 0xf1 && has_line(m[1].text, "A switch works it (linked)") && m[2].group == 0xf1,
        "secrets: its door and gate linked: %s", m[1].text);
    CHECK(m[3].group == 0xf2, "a door of a group with no gate here: its group");
    CHECK(!strstr(m[4].text, "Hides"), "secrets alone: not what a gate hides");

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_ITEMS, m, 8);
    CHECK(n == 6 && has_line(m[4].text, "Hides TEST SWORD") && m[0].group == -1,
        "items: the hidden item, and what its gate hides: %s", m[4].text);

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_HINTS, m, 8);
    CHECK(n == 5 && has_line(m[0].text, "TEST HINT: PULL THE LEVER") && (m[0].flags & PORT_AUTOMAP_MARK_HINT) &&
              !strstr(m[1].text, "TEST HINT"),
        "hints: the hint on object #4 only: %s", m[0].text);
    n = amap_markers_build(list, 6, 5, &names, AMAP_CHEAT_HINTS, m, 8);
    CHECK(!strstr(m[0].text, "TEST HINT") && !(m[0].flags & PORT_AUTOMAP_MARK_HINT), "another area: not its hint");

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_IDS, m, 8);
    CHECK(has_line(m[0].text, "(object #4 in area 3)") && has_line(m[3].text, "(object #7 in area 3)") &&
              !strstr(m[0].text, "TEST HINT"),
        "ids: each marker's entry: %s", m[0].text);

    n = amap_markers_build(list, 6, 3, &names, all, m, 8);
    CHECK(n == 6 && has_line(m[5].text, "(item #2 in area 3)"), "all: the item's id: %s", m[5].text);

    /* a creature with a hint is shown with the hints cheat alone; its drops with the items cheat */
    list[0] = thing(PORT_AUTOMAP_THING_CREATURE, 5, 1);
    list[0].index = 9;
    list[0].hp = list[0].max_hp = 10;
    list[0].drops[0] = 100;
    list[0].drop_chances[0] = 25;
    list[0].drops[1] = list[0].drops[2] = 0xffff;
    n = amap_markers_build(list, 1, 3, &names, 0, m, 8);
    CHECK(n == 0, "a creature: not without a cheat");
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_HINTS, m, 8);
    CHECK(n == 1 && has_line(m[0].text, "TEST HINT: ITS WEAK SIDE") && !strstr(m[0].text, "May drop"),
        "a creature with a hint: shown with the hints cheat: %s", m[0].text);
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_CREATURES | AMAP_CHEAT_ITEMS, m, 8);
    CHECK(n == 1 && has_line(m[0].text, "May drop TEST SWORD (25%)"), "its drop with the items cheat: %s", m[0].text);

    /* an object the area's script has taken out: only with the secrets cheat, faint */
    list[0] = object(237, 7, 0);
    list[0].absent = 1;
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES, m, 8);
    CHECK(n == 0, "a way out the script took out: not shown");
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_SECRETS, m, 8);
    CHECK(n == 1 && (m[0].flags & PORT_AUTOMAP_MARK_FAINT) && strstr(m[0].text, "Not here now"),
        "with secrets: faint: %s", m[0].text);
    /* an object an area's script opens (area 28's #1, from the overlays' survey) */
    list[0] = object(0, 254, 0);
    list[0].index = 1;
    n = amap_markers_build(list, 1, 28, &names, AMAP_CHEAT_SECRETS, m, 8);
    CHECK(n == 1 && has_line(m[0].text, "The area's script opens it (no key)"), "a door a script opens: %s",
        m[0].text);
    n = amap_markers_build(list, 1, 28, &names, 0, m, 8);
    CHECK(!strstr(m[0].text, "script"), "not without the cheat: %s", m[0].text);
}

/* the map blocks an area's script swaps: area 27's block 38, with the secrets cheat */
static void test_secret_blocks(void) {
    static unsigned char records[512 * 12];
    PortAutomapMarker m[4];
    int n;

    memset(records, 0, sizeof records);
    records[38 * 12 + 8] = 50; /* cell (50, 2, 60), y_offset 128 */
    records[38 * 12 + 9] = 2;
    records[38 * 12 + 10] = 60;
    records[38 * 12 + 11] = 128;
    n = amap_markers_secrets(27, records, 0, m, 4);
    CHECK(n == 0, "not without the secrets cheat");
    n = amap_markers_secrets(12, records, AMAP_CHEAT_SECRETS, m, 4);
    CHECK(n == 0, "another area has none");
    n = amap_markers_secrets(27, records, AMAP_CHEAT_SECRETS | AMAP_CHEAT_IDS, m, 4);
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_SECRET && m[0].x == 50 * 4096 + 2048 && m[0].z == 60 * 4096 + 2048 &&
              m[0].y == 2 * 4096 && has_line(m[0].text, "(block #38 in area 27)"),
        "area 27: block 38's middle: %d at %.0f %.0f %.0f: %s", n, (double)m[0].x, (double)m[0].y, (double)m[0].z,
        m[0].text);
    records[38 * 12 + 8] = 255;
    n = amap_markers_secrets(27, records, AMAP_CHEAT_SECRETS, m, 4);
    CHECK(n == 0, "an unused record: none");
}

/* M7: a lamp's flame (area 1's objects 15-21: type 29, kind 50, params 7f fe ff ff ...: mode 0xfe) is a gate that only
 * animates: no marker; so the other looping modes; a gate of any other mode is one */
static void test_scenery_gates(void) {
    PortAutomapThing t = object(50, 255, 4);
    PortAutomapMarker m;
    int n;

    t.mode = 0xfe;
    CHECK(!amap_object_marked(50, 0xfe) && !amap_object_marked(50, 0xfd) && !amap_object_marked(50, 0xfb) &&
              !amap_object_marked(51, 0xfe), "the looping gates are scenery");
    m = one(t, 1, 1, &n);
    CHECK(n == 0, "a lamp's flame: no marker (%d: %s)", n, n ? m.text : "");
    t.mode = 0x1c;
    t.state = 0;
    m = one(t, 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_MECHANISM &&
              strcmp(m.text, "Mechanism\nExamine it: it opens, and shuts once you leave") == 0,
        "a kind 50 that opens: a mechanism: %d %s", n, m.text);
    t.mode = 0xfc;
    m = one(t, 0, 0, &n);
    CHECK(strcmp(m.text, "Mechanism\nExamine it: it opens and stays open") == 0, "mode 252: stays open: %s", m.text);
    t.mode = 250;
    m = one(t, 0, 0, &n);
    CHECK(strcmp(m.text, "Mechanism\nIt moves by itself when you come near, once") == 0, "mode 250: %s", m.text);
    t.mode = 249;
    m = one(t, 0, 0, &n);
    CHECK(strcmp(m.text, "Mechanism\nIt moves by itself when you come near") == 0, "mode 249: %s", m.text);
    t.mode = 0xf8;
    m = one(t, 0, 0, &n);
    CHECK(strcmp(m.text, "Mechanism\nThe area's script works it") == 0, "mode 0xf8: %s", m.text);
    CHECK(amap_object_marked(50, 0xf8) && amap_object_marked(50, 249) && amap_object_marked(52, 0xfe) &&
              amap_object_marked(0, 0xfe) && amap_object_marked(224, 0) && !amap_object_marked(236, 0) &&
              !amap_object_marked(254, 0), "the other kinds and modes");
}

/* a plan of 32 x 16 cells: a corridor along x (cells 0-11, rows 5-10, its edges walls) 640 over a room (cells 16-31),
 * and between them the gap a shut door's blocks leave (cells 12-15: no floor), as area 1's object 9 has it */
static void doorway_plan(PortAutomapPlan *p) {
    int c;

    memset(p, 0, sizeof *p);
    p->width = 32;
    p->height = 16;
    p->layers = malloc(32 * 16 * PORT_AUTOMAP_LAYERS * sizeof *p->layers);
    p->seen = calloc(32 * 16, 1);
    for (c = 0; c < 32 * 16 * PORT_AUTOMAP_LAYERS; c++) {
        p->layers[c].y = PORT_AUTOMAP_NO_Y;
        p->layers[c].flags = 0;
    }
    for (c = 0; c < 32 * 16; c++) {
        int i = c % 32, j = c / 32;
        PortAutomapLayer *l = &p->layers[c * PORT_AUTOMAP_LAYERS];

        if (i < 12 && j >= 5 && j <= 10) {
            l->y = -640;
            l->flags = j == 5 || j == 10 ? PORT_AUTOMAP_WALL : 0;
            p->seen[c] = 1; /* (the player has walked the corridor, not the room) */
        } else if (i >= 16) {
            l->y = 0;
        }
    }
}

/* M7: a door is drawn across the doorway it stands in, not across its facing (this door's model faces along its way:
 * yaw 0 says along x), as wide as the corridor, on a floor of its sides, and seen from the corridor */
static void test_doorway(void) {
    PortAutomapPlan p;
    PortAutomapThing t = object(0, 255, 0);
    PortAutomapMarker m[1];
    AmapDoorSpan span;
    int n;

    doorway_plan(&p);
    t.x = 4000; /* (in the gap, at its room side: the block's corner) */
    t.y = 0;
    t.z = 2048;
    t.yaw = 0;
    CHECK(amap_door_span(&p, 4000.0f, 0, 2048.0f, 0, &span) == 0, "the doorway found");
    CHECK(span.shut && span.turned && fabsf(span.angle - 1.5707963f) < 0.01f, "across the corridor: %.2f",
        (double)span.angle);
    CHECK(fabsf(span.x - 3584.0f) < 80.0f && fabsf(span.z - 2048.0f) < 200.0f, "in the gap's middle: %.0f %.0f",
        (double)span.x, (double)span.z);
    CHECK(fabsf(span.length - 1536.0f) < 130.0f, "as wide as the corridor, not the room: %.0f", (double)span.length);
    n = amap_markers_build(&t, 1, 1, &names, 0, m, 1);
    CHECK(n == 1 && fabsf(m[0].angle) < 0.01f, "the facing's line, before fitting");
    CHECK(amap_markers_fit(m, n, &t, &p) == 1 && fabsf(m[0].angle - 1.5707963f) < 0.01f, "fitted: turned");
    n = amap_markers_place(m, n, &p, 0);
    CHECK(n == 1, "seen from the corridor (its floor 640 over the door's own height)");
    /* the old rule: its own place and y, with the room not seen, is not shown */
    m[0].x = 4000.0f;
    m[0].y = 0.0f;
    m[0].z = 2048.0f;
    m[0].length = 0.0f;
    CHECK(amap_markers_place(m, 1, &p, 0) == 0, "(at the object's own place it was not)");
    free(p.layers);
    free(p.seen);
}

/* M7: a passage's marker at its cell's middle, where the cell has no floor, goes to the cell's floor nearest it */
static void test_passage_fit(void) {
    PortAutomapPlan p;
    PortAutomapThing t = object(224, 255, 0);
    PortAutomapMarker m[1];
    int n;

    doorway_plan(&p);
    t.lock = 7;
    t.x = 0; /* the cell (0, 0): its middle (2048, 2048) is in the corridor; move it into the gap's rock */
    t.z = 0;
    t.y = -640;
    n = amap_markers_build(&t, 1, 1, &names, 0, m, 1);
    m[0].x = 3200.0f;
    m[0].z = 3584.0f;
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_EXIT, "a way out");
    amap_markers_fit(m, n, &t, &p);
    CHECK(amap_plan_cell(&p, m[0].x, m[0].z) >= 0 && m[0].y == -640.0f && m[0].z <= 2816.0f,
        "on the corridor's floor: %.0f %.0f %.0f", (double)m[0].x, (double)m[0].y, (double)m[0].z);
    free(p.layers);
    free(p.seen);
}

/* M7: table A's entries 56-63 are the leaves of the doors a passage of the event button swings open (area 4's
 * creature 58 at its passage 34 "To HIDDEN REGION"): a door labelled with the passage's area, never a creature, and
 * the passage's way out put on the door (one door with its way) */
static void test_sequence_door(void) {
    PortAutomapPlan p;
    PortAutomapThing t[3];
    PortAutomapMarker m[3];
    int n;

    doorway_plan(&p);
    t[0] = object(224, 7, 0); /* the passage: the cell (0, 0), the event button */
    t[0].arg = 1;
    t[0].y = -640;
    t[0].x = t[0].z = 0;
    t[1] = thing(PORT_AUTOMAP_THING_CREATURE, 0xffff, 1); /* its door: entry 58, in the gap */
    t[1].index = 58;
    t[1].x = 4000;
    t[1].y = 0;
    t[1].z = 2048;
    t[1].hp = t[1].max_hp = 100;
    t[2] = thing(PORT_AUTOMAP_THING_CREATURE, 0xffff, 1); /* a creature of the same type, entry 55 */
    t[2].index = 55;
    n = amap_markers_build(t, 3, 1, &names, AMAP_CHEAT_CREATURES, m, 3);
    CHECK(n == 3 && m[1].kind == PORT_AUTOMAP_MARK_DOOR && m[1].length > 0.0f && m[1].area == 7 && m[1].way == 0 &&
              strncmp(m[1].text, "Door\nTo THE TEST HALL\n", 22) == 0,
        "entry 58 is a door to its passage's area: %d %s", m[1].kind, m[1].text);
    CHECK(m[2].kind == PORT_AUTOMAP_MARK_ENEMY, "entry 55 is a creature");
    n = amap_markers_build(t, 2, 1, &names, 0, m, 3);
    CHECK(n == 2 && m[1].kind == PORT_AUTOMAP_MARK_DOOR, "the door with no cheat on");
    amap_markers_fit(m, n, t, &p);
    CHECK(fabsf(m[1].angle - 1.5707963f) < 0.01f && fabsf(m[1].x - 3584.0f) < 80.0f, "across its doorway: %.0f %.2f",
        (double)m[1].x, (double)m[1].angle);
    CHECK(m[0].x == m[1].x && m[0].z == m[1].z && m[0].kind == PORT_AUTOMAP_MARK_EXIT,
        "the passage's way out on its door: %.0f %.0f", (double)m[0].x, (double)m[0].z);
    free(p.layers);
    free(p.seen);
}

/* a kind 50 never opens a way (objects_update swaps blocks for kinds 0 and 1 only; its body radius holds the player
 * whatever its state): a mechanism whether raised off every floor or standing on one (area 6's hanging lamps, first
 * taken for raised mechanisms, are props nothing works: test_props); one locked with a key "Needs" it */
static void test_mechanism(void) {
    PortAutomapPlan p;
    PortAutomapThing t = object(50, 2, 0);
    PortAutomapMarker m[1];
    int n;

    doorway_plan(&p);
    t.x = 6000; /* (over the room, its floor 0) */
    t.z = 2048;
    t.y = -2048;
    n = amap_markers_build(&t, 1, 1, &names, 0, m, 1);
    amap_markers_fit(m, n, &t, &p);
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_MECHANISM &&
              strcmp(m[0].text, "Locked mechanism\nNeeds TEST KEY\nExamine it: it opens, and shuts once you leave") == 0,
        "a raised kind 50: %s", m[0].text);
    t.y = 0;
    n = amap_markers_build(&t, 1, 1, &names, 0, m, 1);
    amap_markers_fit(m, n, &t, &p);
    CHECK(strncmp(m[0].text, "Locked mechanism\nNeeds TEST KEY", 31) == 0, "one on the floor: the same: %s", m[0].text);
    t.lock = 255;
    t.state = 255;
    n = amap_markers_build(&t, 1, 1, &names, 0, m, 1);
    CHECK(m[0].kind == PORT_AUTOMAP_MARK_MECHANISM && (m[0].flags & PORT_AUTOMAP_MARK_DONE) &&
              strcmp(m[0].text, "Mechanism\nExamine it: it opens, and shuts once you leave\nOpen") == 0,
        "unlocked, open: %s", m[0].text);
    free(p.layers);
    free(p.seen);
}

/* M7: a door or gate of use radius 0 (object_find_usable never finds it: no examine, no key) that nothing else opens
 * is a prop: no marker, even with every cheat (area 28's carts on their rails, type 200, params all zero: "Locked gate /
 * Key: FIERY KEY"). One that opens by itself (modes 249, 250) or by the area's script (0xf8, the scripts' survey: area
 * 28's #26), one a group gate opens, and one the player can reach stay gates */
static void test_props(void) {
    PortAutomapThing t[2];
    PortAutomapMarker m[2];
    const int all = AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES | AMAP_CHEAT_SECRETS | AMAP_CHEAT_HINTS | AMAP_CHEAT_IDS;
    int n;

    t[0] = object(50, 2, 0); /* (lock 2: the test names item 274; the carts have 0, item 272) */
    t[0].index = 99;
    t[0].no_use = 1;
    n = amap_markers_build(t, 1, 28, &names, all, m, 2);
    CHECK(n == 0, "area 28's cart (#99, use radius 0, locked): no marker (%d: %s)", n, n ? m[0].text : "");
    CHECK(amap_object_fixed(&t[0], t, 1, 28), "the cart is a prop");
    t[0].no_use = 0;
    n = amap_markers_build(t, 1, 28, &names, 0, m, 2);
    CHECK(n == 1 && strncmp(m[0].text, "Locked mechanism\nNeeds TEST KEY", 31) == 0, "within reach: locked (%s)",
        n ? m[0].text : "");
    t[0].no_use = 1;
    t[0].mode = 249;
    CHECK(!amap_object_fixed(&t[0], t, 1, 28), "one that opens by itself near the player stays a gate");
    t[0].mode = 0xf8;
    CHECK(!amap_object_fixed(&t[0], t, 1, 28), "one the script opens (mode 0xf8) stays a gate");
    t[0].mode = 0;
    t[0].index = 26;
    CHECK(!amap_object_fixed(&t[0], t, 1, 28), "area 28's #26 (the script opens it) stays a gate");
    t[0].index = 99;
    t[0].lock = 0xf1;
    t[1] = object(52, 255, 0);
    t[1].link = 0xf1;
    CHECK(!amap_object_fixed(&t[0], t, 2, 28), "a member of a group gate's group stays a gate");
    t[1].link = 0xf2;
    CHECK(amap_object_fixed(&t[0], t, 2, 28), "another group's gate: a prop");
    t[0] = object(14, 255, 0);
    t[0].no_use = 1;
    CHECK(!amap_object_fixed(&t[0], t, 1, 28), "not a door or gate (a save point): never a prop");
}

/* M7: a key slot (key_slots: area 27's creature #48 takes item 303 and opens object #15, a gate of kind 50; table C
 * item 29 shows the item put in): "Key slot / Needs <item>", "<item> put in" once its flag is set; what it opens a
 * mechanism, not a gate, open with it; the slot's own item never an item to find; the secrets cheat links the two */
static void test_key_slots(void) {
    const AmapKeySlot *list;
    PortAutomapThing t[3];
    PortAutomapMarker m[4];
    int n, k, word = -1, bit = -1, s = amap_key_slot_flag(27, PORT_AUTOMAP_THING_CREATURE, 48, &word, &bit);

    CHECK(s >= 0 && word == 0 && bit == 14, "area 27's creature #48 is a key slot, flag 14 (%d %d %d)", s, word, bit);
    CHECK(amap_key_slot(27, PORT_AUTOMAP_THING_OBJECT, 48) < 0 && amap_key_slot(26, PORT_AUTOMAP_THING_CREATURE, 48) < 0,
        "not another table's or area's entry");
    n = amap_key_slots(&list);
    for (k = 0; k < n; k++) {
        CHECK(amap_key_slot(list[k].area, list[k].source, list[k].index) == k, "slot %d is found", k);
        CHECK(list[k].item >= 272 && list[k].item < 314 && list[k].shows < 32 &&
                  (list[k].opens >= 0) == (list[k].does == AMAP_SLOT_OPENS),
            "slot %d is sound", k);
    }
    t[0] = thing(PORT_AUTOMAP_THING_CREATURE, 0xffff, 1);
    t[0].index = 48;
    t[0].slot = s + 1;
    t[1] = object(50, 255, 0);
    t[1].index = 15;
    t[1].mode = 0xff;
    t[2] = thing(PORT_AUTOMAP_THING_ITEM, 303, 4);
    t[2].index = 29;
    n = amap_markers_build(t, 3, 27, &names, AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES, m, 4);
    CHECK(n == 2, "the slot and the mechanism, not the slot's own item (%d)", n);
    CHECK(m[0].kind == PORT_AUTOMAP_MARK_KEY_SLOT && strcmp(m[0].text, "Key slot\nNeeds TEST SLOT KEY") == 0 &&
              !(m[0].flags & PORT_AUTOMAP_MARK_DONE),
        "the slot: %s", m[0].text);
    CHECK(m[1].kind == PORT_AUTOMAP_MARK_MECHANISM && strcmp(m[1].text, "Mechanism\nThe key slot beside it opens it") == 0,
        "what it opens: %s", m[1].text);
    CHECK(m[0].group < 0 && m[1].group < 0, "no link without the secrets cheat");
    n = amap_markers_build(t, 3, 27, &names, AMAP_CHEAT_SECRETS, m, 4);
    CHECK(n == 2 && m[0].group >= 0 && m[0].group == m[1].group && (m[0].flags & PORT_AUTOMAP_MARK_OPENER) &&
              !(m[1].flags & PORT_AUTOMAP_MARK_OPENER),
        "the secrets cheat links them");
    t[0].slot_done = 1;
    n = amap_markers_build(t, 3, 27, &names, 0, m, 4);
    CHECK(n == 2 && strcmp(m[0].text, "Key slot\nTEST SLOT KEY put in") == 0 && (m[0].flags & PORT_AUTOMAP_MARK_DONE),
        "used: %s", m[0].text);
    CHECK(strcmp(m[1].text, "Mechanism\nOpen") == 0 && (m[1].flags & PORT_AUTOMAP_MARK_DONE), "opened: %s", m[1].text);
    n = amap_markers_build(t, 3, 26, &names, AMAP_CHEAT_CREATURES, m, 4);
    CHECK(n == 2 && m[0].kind == PORT_AUTOMAP_MARK_ENEMY && m[1].kind == PORT_AUTOMAP_MARK_MECHANISM &&
              strncmp(m[1].text, "Mechanism\n", 10) == 0,
        "in another area: a creature and a plain mechanism");
}

/* M7: an item gate (kind 51) is a chest (area 6's objects 19 and 20, type 126): "Chest", "Open", "Empty" once open with
 * its item taken, "Locked chest" with its key; what it hides only with the items cheat */
static void test_chest(void) {
    PortAutomapThing t[2];
    PortAutomapMarker m[2];
    int n;

    t[0] = object(51, 255, 0);
    t[0].link = 3;
    t[1] = thing(PORT_AUTOMAP_THING_ITEM, 7, 4); /* its item, hidden (ITEM_HIDDEN) */
    t[1].index = 3;
    n = amap_markers_build(t, 2, 1, &names, 0, m, 2);
    CHECK(n == 1 && strcmp(m[0].text, "Chest") == 0, "a chest: %d %s", n, m[0].text);
    t[0].state = 2;          /* (open) */
    t[1].state = 2;          /* (its item resting in it) */
    n = amap_markers_build(t, 2, 1, &names, 0, m, 2);
    CHECK(strcmp(m[0].text, "Chest\nOpen") == 0, "an open chest: %s", m[0].text);
    n = amap_markers_build(t, 1, 1, &names, 0, m, 2); /* (its item taken: gone from the table) */
    CHECK(n == 1 && strcmp(m[0].text, "Chest\nEmpty") == 0, "an empty chest: %s", m[0].text);
    t[0] = object(51, 2, 0);
    t[0].link = 3;
    n = amap_markers_build(t, 1, 1, &names, 0, m, 2);
    CHECK(m[0].kind == PORT_AUTOMAP_MARK_LOCKED_DOOR && strcmp(m[0].text, "Locked chest\nA key opens it") == 0,
        "a locked chest, no cheat: not its key (what opens it tells what is in it): %s", m[0].text);
    n = amap_markers_build(t, 1, 1, &names, AMAP_CHEAT_ITEMS, m, 2);
    CHECK(strncmp(m[0].text, "Locked chest\nKey: TEST KEY", 26) == 0, "... its key with the items cheat: %s", m[0].text);
    n = amap_markers_build(t, 1, 1, &names, AMAP_CHEAT_HINTS, m, 2);
    CHECK(strcmp(m[0].text, "Locked chest\nKey: TEST KEY") == 0, "... and with the hints cheat: %s", m[0].text);
    t[0] = object(51, 255, 0); /* a shut chest with nothing in it (area 6's object 19): the items cheat says so */
    t[0].link = 3;
    n = amap_markers_build(t, 1, 1, &names, 0, m, 2);
    CHECK(strcmp(m[0].text, "Chest") == 0, "a shut chest, no cheat: %s", m[0].text);
    n = amap_markers_build(t, 1, 1, &names, AMAP_CHEAT_ITEMS, m, 2);
    CHECK(strcmp(m[0].text, "Chest\nEmpty") == 0, "... with the items cheat: %s", m[0].text);
}

/* M7: a plan built again (a door's part swap) never takes a version the fog gave the plan before it: the view keeps
 * its cells while the plan and its version are the same (the opened door's way was drawn as the old wall) */
static void test_versions(void) {
    PortAutomapPlan p;
    unsigned int seen[3];

    memset(&p, 0, sizeof p);
    amap_plan_changed(&p); /* (built) */
    seen[0] = p.version;
    amap_plan_changed(&p); /* (the fog: seen, walked) */
    seen[1] = p.version;
    amap_plan_changed(&p);
    seen[2] = p.version;
    p.version = 0;         /* (built again: amap_plan_build frees it first) */
    amap_plan_changed(&p);
    CHECK(p.version != seen[0] && p.version != seen[1] && p.version != seen[2], "a new version: %u after %u %u %u",
        p.version, seen[0], seen[1], seen[2]);
}

/* the owner's notes (M7): a gate the notes call scenery has no marker, cheats or not; a secret door is hidden until
 * found (only the secrets cheat shows it, faint, its wall kept), then a door; the shipped notes are well formed and
 * hold area 6's falling body (#14) */
static void test_notes(void) {
    PortAutomapThing t = object(50, 255, 0);
    PortAutomapMarker m[2];
    const AmapNote *list;
    int n, i, k, body = 0;

    t.index = 20;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 0, "a gate the notes call scenery: no marker");
    CHECK(amap_markers_build(&t, 1, 3, &names, AMAP_CHEAT_SECRETS | AMAP_CHEAT_IDS, m, 2) == 0,
        "... not with the cheats either");
    t.index = 19;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 1 && strncmp(m[0].text, "Mechanism\n", 10) == 0,
        "another kind 50 stays marked: %s", m[0].text);
    t = object(0, 255, 0);
    t.index = 21;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 0, "a secret door not found: no marker");
    CHECK(amap_markers_build(&t, 1, 4, &names, 0, m, 2) == 1, "the same entry in another area: a door");
    CHECK(amap_markers_build(&t, 1, 3, &names, AMAP_CHEAT_SECRETS, m, 2) == 1 &&
              (m[0].flags & PORT_AUTOMAP_MARK_FAINT) && (m[0].flags & PORT_AUTOMAP_MARK_HIDDEN) &&
              strncmp(m[0].text, "Secret door\n", 12) == 0,
        "... with the secrets cheat: faint, hidden: %s", m[0].text);
    t.found = 1;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 1 && strcmp(m[0].text, "Door") == 0 &&
              !(m[0].flags & (PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_HIDDEN)),
        "found (its doorway walked): a door: %s", m[0].text);
    t.found = 0;
    t.state = 2;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 1 && strcmp(m[0].text, "Door\nOpen") == 0,
        "open now: a door: %s", m[0].text);
    /* hidden until opened: a gate (area 6's corpse, #7) and a switch (its wall, #6) */
    t = object(50, 0xf0, 0);
    t.index = 22;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 0, "a hidden gate not opened: no marker");
    CHECK(amap_markers_build(&t, 1, 4, &names, 0, m, 2) == 1, "the same entry in another area: a marker");
    CHECK(amap_markers_build(&t, 1, 3, &names, AMAP_CHEAT_SECRETS, m, 2) == 1 &&
              (m[0].flags & PORT_AUTOMAP_MARK_FAINT) && (m[0].flags & PORT_AUTOMAP_MARK_HIDDEN) &&
              strstr(m[0].text, "\nHidden: nothing shows it until it is opened") != NULL,
        "... with the secrets cheat: faint, hidden: %s", m[0].text);
    t.state = 255;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 1 &&
              !(m[0].flags & (PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_HIDDEN)) && strstr(m[0].text, "\nOpen"),
        "opened (held open, as on a later visit): shown: %s", m[0].text);
    t = object(52, 255, 0);
    t.index = 22;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 0, "a hidden switch not worked: no marker");
    t.state = 1;
    CHECK(amap_markers_build(&t, 1, 3, &names, 0, m, 2) == 1 && strncmp(m[0].text, "Switch", 6) == 0 &&
              !(m[0].flags & PORT_AUTOMAP_MARK_FAINT),
        "worked: a switch: %s", m[0].text);
    n = amap_guide_notes(&list);
    for (i = 0; i < n; i++) {
        CHECK(list[i].area >= 0 && list[i].area < 48 && list[i].index >= 0 && list[i].index < 240 &&
                  list[i].note > AMAP_NOTE_NONE && list[i].why != NULL && list[i].why[0] != 0,
            "note %d is well formed", i);
        for (k = 0; k < i; k++) {
            CHECK(list[k].area != list[i].area || list[k].source != list[i].source || list[k].index != list[i].index,
                "note %d is not twice", i);
        }
        CHECK(amap_guide_note(list[i].area, list[i].source, list[i].index) == list[i].note, "note %d is found", i);
        body |= list[i].area == 6 && list[i].source == PORT_AUTOMAP_THING_OBJECT && list[i].index == 14 &&
                list[i].note == AMAP_NOTE_SCENERY;
    }
    CHECK(body, "the shipped notes: area 6's falling body (#14) is scenery");
    CHECK(amap_guide_note(6, PORT_AUTOMAP_THING_OBJECT, 13) == AMAP_NOTE_NONE, "no note for area 6's #13");
}

/* the owner's rule (docs/AUTOMAP.md "Hidden items"): without the items cheat only items lying plainly on the ground
 * show: not one in a shut chest (whatever its state: a browsed area reads it resting), hidden (4), moved by a script
 * (5), of a type with no pick-up reach, or held by an overlay (handed over in a scene: area 27's items 10 and 11 in
 * the crystal coffin until the key slot's scene; area 28's item 2 inside object 26 until it opens); with it, all,
 * faint, saying why */
static void test_hidden_items(void) {
    PortAutomapThing t[3];
    PortAutomapMarker m[4];
    int n;

    t[0] = object(51, 255, 0); /* a shut chest holding item 3, read off the disc: resting */
    t[0].index = 8;
    t[0].link = 3;
    t[1] = thing(PORT_AUTOMAP_THING_ITEM, 100, 2);
    t[1].index = 3;
    n = amap_markers_build(t, 2, 1, &names, 0, m, 4);
    CHECK(n == 1 && strcmp(m[0].text, "Chest") == 0, "a chest's item, resting: not shown without the cheat (%d)", n);
    n = amap_markers_build(t, 2, 1, &names, AMAP_CHEAT_ITEMS, m, 4);
    CHECK(n == 2 && (m[1].flags & PORT_AUTOMAP_MARK_FAINT) && strcmp(m[1].text, "TEST SWORD\nInside a chest") == 0,
        "with the items cheat: faint, in a chest: %s", m[1].text);
    t[0].state = 255; /* (open) */
    n = amap_markers_build(t, 2, 1, &names, 0, m, 4);
    CHECK(n == 2 && strcmp(m[1].text, "TEST SWORD") == 0 && !(m[1].flags & PORT_AUTOMAP_MARK_FAINT),
        "the chest open: its item lies there: %s", m[1].text);

    t[0] = thing(PORT_AUTOMAP_THING_ITEM, 100, 5); /* moved by a script (state 5): never picked up */
    n = amap_markers_build(t, 1, 1, &names, 0, m, 4);
    CHECK(n == 0, "a scripted item: not without the cheat");
    n = amap_markers_build(t, 1, 1, &names, AMAP_CHEAT_ITEMS, m, 4);
    CHECK(n == 1 && has_line(m[0].text, "Moved by the area's script: not one to pick up"), "with it: %s", m[0].text);
    n = amap_markers_build(t, 1, 1, &names, AMAP_CHEAT_HINTS, m, 4);
    CHECK(n == 0, "the hints cheat alone shows only a hinted one");
    t[0].state = 2;
    t[0].no_pickup = 1;
    CHECK(amap_markers_build(t, 1, 1, &names, 0, m, 4) == 0, "an item of no pick-up reach: not without the cheat");
    t[0].no_pickup = 0;
    CHECK(amap_markers_build(t, 1, 1, &names, 0, m, 4) == 1, "an ordinary item on the ground: shown");
    t[0].index = 40; /* (a drop, lying there) */
    CHECK(amap_markers_build(t, 1, 2, &names, 0, m, 4) == 1, "a creature's drop on the ground: shown");

    /* area 27: the coffin's items 10 and 11 (resting, as read off the disc) until the key slot has its item */
    CHECK(amap_item_held(27, 10) >= 0 && amap_item_held(27, 11) >= 0 && amap_item_held(28, 2) >= 0 &&
              amap_item_held(2, 5) >= 0 && amap_item_held(27, 12) < 0 && amap_item_held(12, 10) < 0,
        "the held items' table");
    t[0] = thing(PORT_AUTOMAP_THING_CREATURE, 0xffff, 1); /* the slot, creature #48 */
    t[0].index = 48;
    t[0].slot = amap_key_slot(27, PORT_AUTOMAP_THING_CREATURE, 48) + 1;
    t[1] = thing(PORT_AUTOMAP_THING_ITEM, 100, 2);
    t[1].index = 10;
    n = amap_markers_build(t, 2, 27, &names, 0, m, 4);
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_KEY_SLOT, "area 27's item 10 in the coffin: not shown (%d)", n);
    n = amap_markers_build(t, 2, 27, &names, AMAP_CHEAT_ITEMS, m, 4);
    CHECK(n == 2 && has_line(m[1].text, "Handed over in a scene, not lying here to take"), "with the cheat: %s",
        m[1].text);
    n = amap_markers_build(t, 2, 12, &names, 0, m, 4);
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_ITEM, "the same entry in another area: an item");
    t[0].slot_done = 1;
    n = amap_markers_build(t, 2, 27, &names, 0, m, 4);
    CHECK(n == 2 && strcmp(m[1].text, "TEST SWORD") == 0, "the scene done: the one left lies there: %s", m[1].text);

    /* area 28: item 2 inside object 26 until it opens */
    t[0] = object(50, 255, 0);
    t[0].index = 26;
    t[0].mode = 0xfc;
    t[1] = thing(PORT_AUTOMAP_THING_ITEM, 100, 2);
    t[1].index = 2;
    n = amap_markers_build(t, 2, 28, &names, 0, m, 4);
    CHECK(n == 1, "area 28's item 2 inside object 26: not shown (%d)", n);
    t[0].state = 255;
    n = amap_markers_build(t, 2, 28, &names, 0, m, 4);
    CHECK(n == 2 && strcmp(m[1].text, "TEST SWORD") == 0, "object 26 open: item 2 lies there");
}

/* a switch (kind 52) locked with a key (area 21's two, key 276): "Locked switch / Key: <item>"; one with no door or
 * mechanism of its group: no line about others; on once it is worked */
static void test_switch(void) {
    PortAutomapThing t[2];
    PortAutomapMarker m[2];
    int n;

    t[0] = object(52, 4, 0);
    t[0].link = 0xf1;
    t[1] = object(50, 0xf1, 0);
    n = amap_markers_build(t, 2, 21, &names, 0, m, 2);
    CHECK(n == 2 && m[0].kind == PORT_AUTOMAP_MARK_LOCKED_DOOR &&
              strcmp(m[0].text, "Locked switch\nKey: Item 276\nOpens and shuts others with it") == 0,
        "a locked switch: %s", m[0].text);
    t[0].lock = 255;
    t[0].state = 255;
    n = amap_markers_build(t, 1, 21, &names, 0, m, 2);
    CHECK(n == 1 && strcmp(m[0].text, "Switch\nOn") == 0 && (m[0].flags & PORT_AUTOMAP_MARK_DONE),
        "a switch with nothing of its group here, worked: %s", m[0].text);
}

/* a door of table A and its passage (the stairwell's ways out): the way out shows with the door once the near side is
 * seen, though the door stands in its doorway's gap and only its far side's floor is within 2 cells of it (area 0's door
 * to area 4, the owner's report 12-07) */
static void test_door_way(void) {
    PortAutomapPlan p;
    PortAutomapMarker list[3];
    int c, n, i, j;

    memset(&p, 0, sizeof p);
    p.width = 16;
    p.height = 4;
    p.layers = malloc(64 * PORT_AUTOMAP_LAYERS * sizeof *p.layers);
    p.seen = calloc(64, 1);
    for (c = 0; c < 64 * PORT_AUTOMAP_LAYERS; c++) {
        p.layers[c].y = PORT_AUTOMAP_NO_Y;
    }
    for (j = 0; j < 4; j++) {
        for (i = 0; i < 16; i++) {
            if (i <= 5 || i >= 9) { /* a gap of cells 6-8: the shut door's doorway */
                p.layers[(j * 16 + i) * PORT_AUTOMAP_LAYERS].y = 1000;
                p.seen[j * 16 + i] = i <= 5; /* the near side seen, the far side not */
            }
        }
    }
    for (n = 0; n < 2; n++) {
        memset(list, 0, sizeof list);
        list[0].kind = PORT_AUTOMAP_MARK_DOOR; /* the door (a creature of table A), its way out: thing 7 */
        list[0].source = PORT_AUTOMAP_THING_CREATURE;
        list[0].thing = 3;
        list[0].way = n == 0 ? 7 : -1;
        list[0].length = 768.0f;
        list[0].x = 7.5f * 256.0f; /* (the gap's middle) */
        list[0].z = 2.0f * 256.0f;
        list[0].y = 1000.0f;
        list[1] = list[0];
        list[1].kind = PORT_AUTOMAP_MARK_EXIT; /* the passage, on the door (amap_markers_fit) */
        list[1].source = PORT_AUTOMAP_THING_OBJECT;
        list[1].thing = 7;
        list[1].way = -1;
        list[1].length = 0.0f;
        list[1].x = 7.5f * 256.0f + 300.0f; /* (its own look: 2 cells, of the far side) */
        c = amap_markers_place(list, 2, &p, 0);
        if (n == 0) {
            CHECK(c == 2 && list[0].kind == PORT_AUTOMAP_MARK_DOOR && list[1].kind == PORT_AUTOMAP_MARK_EXIT,
                "the door seen: its way out too (%d)", c);
        } else {
            CHECK(c == 1 && list[0].kind == PORT_AUTOMAP_MARK_DOOR, "a passage no door opens: on its own look (%d)", c);
        }
    }
    amap_plan_free(&p);
}

/* the full map's hover and click: a way out on its door wins, then reverse draw order, then the nearest */
static void test_pick(void) {
    PortAutomapMarker list[4];
    float d2[4];

    memset(list, 0, sizeof list);
    list[0].kind = PORT_AUTOMAP_MARK_DOOR;
    list[1].kind = PORT_AUTOMAP_MARK_EXIT;
    list[2].kind = PORT_AUTOMAP_MARK_ITEM;
    list[3].kind = PORT_AUTOMAP_MARK_PERSON;
    d2[0] = 1.0f, d2[1] = 120.0f, d2[2] = 900.0f, d2[3] = 900.0f; /* the mouse on the door's edge, the exit's icon */
    CHECK(amap_markers_pick(list, d2, 2, 400.0f) == 1, "the way out over its door");
    CHECK(amap_markers_pick(list, d2, 4, 400.0f) == 1, "the others out of reach");
    d2[1] = 500.0f;
    CHECK(amap_markers_pick(list, d2, 2, 400.0f) == 0, "the way out out of reach: the door");
    d2[2] = 50.0f, d2[3] = 300.0f;
    CHECK(amap_markers_pick(list, d2, 4, 400.0f) == 3, "a person drawn over an item wins");
    d2[3] = 600.0f;
    CHECK(amap_markers_pick(list, d2, 4, 400.0f) == 2, "the item over the door");
    d2[0] = d2[1] = d2[2] = d2[3] = 1000.0f;
    CHECK(amap_markers_pick(list, d2, 4, 400.0f) == -1, "none in reach");
}

/* a secret lid (area 4's graves, type 28: a door whose model lies flat, opened by examining it): no door marker and the
 * item under it hidden until it is opened; the secrets and items cheats show them, faint. A door that stands, or a flat
 * one the player does not open himself, is a door as before (the owner's report 12-07) */
/* a shut lid's footprint kept off the plan (amap_lids_cover): area 4's grave 12, its slab (140 over the cave's floor,
 * walled) and headstone (1120 over) in the cave's own block, two cells deep at the far end of its model */
static void test_lid_cover(void) {
    enum { W = 24, H = 24 };
    static const int grave[6] = { -1024, -1236, -1024, 1024, 0, 1536 };
    static PortAutomapLayer layers[W * H * PORT_AUTOMAP_LAYERS];
    PortAutomapPlan plan;
    PortAutomapThing t;
    AmapLidCover undo[64];
    int i, j, n, count, changed;
    long slab = (long)(12 + 5) * W + 12, beside = (long)(12 + 5) * W + 18;

    memset(&plan, 0, sizeof plan);
    plan.area = 4;
    plan.width = W;
    plan.height = H;
    plan.layers = layers;
    for (j = 0; j < H; j++) {
        for (i = 0; i < W; i++) {
            PortAutomapLayer *l = &layers[(j * W + i) * PORT_AUTOMAP_LAYERS];

            for (n = 0; n < PORT_AUTOMAP_LAYERS; n++) {
                l[n].y = PORT_AUTOMAP_NO_Y;
                l[n].kind = PORT_AUTOMAP_FLOOR;
                l[n].flags = 0;
            }
            l[0].y = 262144;
            if ((j == 12 + 4 || j == 12 + 5) && ((i >= 12 - 4 && i < 12 + 4) || i == 18)) {
                l[0].y = 262144 - 1120; /* (the headstone) */
                l[0].flags = PORT_AUTOMAP_WALKED;
                l[1].y = 262144 - 140;  /* (the slab) */
                l[1].flags = PORT_AUTOMAP_WALL;
                l[2].y = 262144;
                l[2].flags = PORT_AUTOMAP_WALL;
            }
        }
    }
    t = object(0, 255, 0);
    t.mode = 0xfc;
    t.use_radius = 3072;
    t.has_extent = 1;
    memcpy(t.extent, grave, sizeof grave);
    t.x = 12 * 256 + 128 - 128; /* (cell 12's left edge: the model's x -1024 .. 1024 covers cells 8-15) */
    t.y = 262144;
    t.z = 12 * 256;
    count = amap_lids_cover(&plan, &t, 1, 4, &names, 0, undo, 64);
    CHECK(count > 0 && layers[slab * PORT_AUTOMAP_LAYERS].y == 262144 &&
              layers[slab * PORT_AUTOMAP_LAYERS + 1].y == 262144 &&
              !(layers[slab * PORT_AUTOMAP_LAYERS + 1].flags & PORT_AUTOMAP_WALL) &&
              !(layers[slab * PORT_AUTOMAP_LAYERS + 2].flags & PORT_AUTOMAP_WALL),
        "shut, no cheat: the slab and headstone put down at the lid's height, no wall (%d changed)", count);
    CHECK(layers[slab * PORT_AUTOMAP_LAYERS].flags & PORT_AUTOMAP_WALKED, "the walked bit is kept");
    CHECK(layers[beside * PORT_AUTOMAP_LAYERS].y == 262144 - 1120 &&
              (layers[beside * PORT_AUTOMAP_LAYERS + 1].flags & PORT_AUTOMAP_WALL),
        "a cell outside its model is left as it is");
    amap_lids_uncover(&plan, undo, count);
    CHECK(layers[slab * PORT_AUTOMAP_LAYERS].y == 262144 - 1120 && layers[slab * PORT_AUTOMAP_LAYERS + 1].y == 262144 - 140 &&
              (layers[slab * PORT_AUTOMAP_LAYERS + 1].flags & PORT_AUTOMAP_WALL) &&
              (layers[slab * PORT_AUTOMAP_LAYERS + 2].flags & PORT_AUTOMAP_WALL) &&
              (layers[slab * PORT_AUTOMAP_LAYERS].flags & PORT_AUTOMAP_WALKED),
        "put back as it was");
    CHECK(amap_lids_cover(&plan, &t, 1, 4, &names, AMAP_CHEAT_SECRETS, undo, 64) == 0, "the secrets cheat: shown");
    t.state = 2;
    CHECK(amap_lids_cover(&plan, &t, 1, 4, &names, 0, undo, 64) == 0, "opened: shown");
    t.state = 0;
    t.mode = 0xf8;
    CHECK(amap_lids_cover(&plan, &t, 1, 4, &names, 0, undo, 64) == 0, "no lid (the script opens it): shown");
    t.mode = 0xfc;
    t.yaw = 1024; /* (a quarter turn: the slab's cells now lie along x, not z) */
    count = amap_lids_cover(&plan, &t, 1, 4, &names, 0, undo, 64);
    changed = layers[slab * PORT_AUTOMAP_LAYERS].y == 262144;
    amap_lids_uncover(&plan, undo, count);
    CHECK(!changed, "turned, its footprint turns with it");
}

static void test_lid(void) {
    static const int grave[6] = { -1024, -1236, -1024, 1024, 0, 1536 }, slab[6] = { -1024, -3072, 0, 1024, 0, 320 };
    PortAutomapThing t[2];
    PortAutomapMarker m[2];
    int n;

    t[0] = object(0, 255, 0);
    t[0].mode = 0xfc;
    t[0].use_radius = 3072;
    t[0].has_extent = 1;
    memcpy(t[0].extent, grave, sizeof grave);
    t[0].y = 262144;
    t[1] = thing(PORT_AUTOMAP_THING_ITEM, 266, 2); /* (resting, 768 under it: area 4's CUNES in grave 19) */
    t[1].index = 4;
    t[1].x = t[0].x;
    t[1].y = t[0].y + 768;
    t[1].z = t[0].z;
    CHECK(amap_object_lid(&t[0]) == 1, "a grave's slab is a lid");
    n = amap_markers_build(t, 2, 4, &names, 0, m, 2);
    CHECK(n == 0, "shut, no cheat: neither the lid nor the item under it (%d)", n);
    n = amap_markers_build(t, 2, 4, &names, AMAP_CHEAT_SECRETS | AMAP_CHEAT_ITEMS, m, 2);
    CHECK(n == 2 && (m[0].flags & PORT_AUTOMAP_MARK_HIDDEN) && strncmp(m[0].text, "Secret lid", 10) == 0 &&
              (m[1].flags & PORT_AUTOMAP_MARK_FAINT) && strstr(m[1].text, "Under a lid") != NULL,
        "the cheats: the lid and its item, faint (%d: %s / %s)", n, m[0].text, n > 1 ? m[1].text : "");
    t[0].state = 2; /* (opened) */
    n = amap_markers_build(t, 2, 4, &names, 0, m, 2);
    CHECK(n == 2 && strcmp(m[0].text, "Lid\nOpen") == 0 && !(m[1].flags & PORT_AUTOMAP_MARK_FAINT),
        "opened: the lid, and the item lying there (%d: %s)", n, m[0].text);
    t[0].state = 0;
    t[1].x = t[0].x + 4096; /* (an item beside it, not under it) */
    n = amap_markers_build(t, 2, 4, &names, 0, m, 2);
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_ITEM, "an item beside a shut lid shows (%d)", n);
    t[0].mode = 249;
    CHECK(amap_object_lid(&t[0]) == 0, "a flat door that opens by itself is not a lid");
    t[0].mode = 0xf8;
    CHECK(amap_object_lid(&t[0]) == 0, "nor one the area's script opens");
    t[0].mode = 0;
    t[0].lock = 0xf1;
    CHECK(amap_object_lid(&t[0]) == 0, "nor one a lock group opens (area 3's floor plates)");
    t[0].lock = 255;
    memcpy(t[0].extent, slab, sizeof slab);
    CHECK(amap_object_lid(&t[0]) == 0, "a door that stands (3072 high) is not a lid");
    t[0].has_extent = 0;
    memcpy(t[0].extent, grave, sizeof grave);
    CHECK(amap_object_lid(&t[0]) == 0, "nor one whose model is not known");
}

/* a secret door by the rule (amap_object_secret_door): a door that stands, opened by examining it, its model in the
 * walls' textures (wall_share, per mille): area 4's #11 (type 16, kind 1, mode 0xff: 1000) and area 5's #17 (type 58,
 * kind 1, mode 0xfc: 776). Not found: no marker; the secrets cheat: faint; found or open: a door */
static void test_secret_door(void) {
    static const int slab[6] = { -1024, -3072, 0, 1024, 0, 320 };
    PortAutomapThing t = object(1, 255, 0);
    PortAutomapMarker m[2];

    t.index = 11;
    t.mode = 0xff;
    t.use_radius = 1400;
    t.has_extent = 1;
    memcpy(t.extent, slab, sizeof slab);
    t.wall_share = 1000;
    CHECK(amap_object_secret_door(&t) == 1, "a slab in the walls' textures, examined: a secret door");
    CHECK(amap_markers_build(&t, 1, 4, &names, 0, m, 2) == 0, "not found: no marker (a wall)");
    CHECK(amap_markers_build(&t, 1, 4, &names, AMAP_CHEAT_SECRETS, m, 2) == 1 &&
              (m[0].flags & PORT_AUTOMAP_MARK_FAINT) && (m[0].flags & PORT_AUTOMAP_MARK_HIDDEN) &&
              strncmp(m[0].text, "Secret door\n", 12) == 0,
        "the secrets cheat: faint, hidden: %s", m[0].text);
    t.found = 1;
    CHECK(amap_markers_build(&t, 1, 4, &names, 0, m, 2) == 1 && strcmp(m[0].text, "Door") == 0 &&
              !(m[0].flags & (PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_HIDDEN)),
        "found (been through it): a door: %s", m[0].text);
    t.found = 0;
    t.state = 255;
    CHECK(amap_markers_build(&t, 1, 4, &names, 0, m, 2) == 1 && strcmp(m[0].text, "Door\nOpen") == 0,
        "open for good (area 5's falling wall, mode 0xfc): a door: %s", m[0].text);
    t.state = 0;
    t.wall_share = 776;
    CHECK(amap_object_secret_door(&t) == 1, "area 5's falling wall (776) is one");
    t.wall_share = 637;
    CHECK(amap_object_secret_door(&t) == 0, "area 1's #0 (637) is not");
    CHECK(amap_markers_build(&t, 1, 4, &names, 0, m, 2) == 1, "... a door on the map");
    t.wall_share = 800;
    t.lock = 0xf0;
    CHECK(amap_object_secret_door(&t) == 0, "not one a lock group's switch opens (area 21's #4)");
    t.lock = 255;
    t.mode = 0xf8;
    CHECK(amap_object_secret_door(&t) == 0, "nor one the area's script opens (area 28's #3)");
    t.mode = 249;
    CHECK(amap_object_secret_door(&t) == 0, "nor one that opens by itself");
    t.mode = 0;
    t.use_radius = 0;
    CHECK(amap_object_secret_door(&t) == 0, "nor one nothing can examine");
    t = object(50, 255, 0);
    t.use_radius = 2500;
    t.wall_share = 1000;
    CHECK(amap_object_secret_door(&t) == 0, "a gate is not a door");
}

int test_markers_run(void) {
    test_lid();
    test_secret_door();
    test_lid_cover();
    test_door_way();
    test_pick();
    test_hidden_items();
    test_switch();
    test_notes();
    test_versions();
    test_chest();
    test_mechanism();
    test_props();
    test_key_slots();
    test_objects();
    test_items_and_creatures();
    test_place();
    test_hazards();
    test_cheats();
    test_secret_blocks();
    test_scenery_gates();
    test_doorway();
    test_passage_fit();
    test_sequence_door();
    if (failures == 0) {
        printf("automap markers: all tests passed\n");
    }
    return failures;
}
