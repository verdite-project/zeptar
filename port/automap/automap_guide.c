/*
 * The automap's guide (port/automap/automap_guide.h, docs/AUTOMAP.md "The guide: hints"): hand-written hover hints
 * for puzzles, locks and secrets, in the way of KF4 holyland's game/automap_guide.c and KF3's Automap.Guide.cs. The
 * map's cheats stand in for an online guide; this table is what the game's data cannot say, and it grows as the game
 * is played through.
 *
 * The owner writes these himself, as he finds them out: nothing here comes from a walkthrough. To add one:
 *   1. turn on the ids and hints cheats (the F1 menu's Map tab, or --automap-cheat ids,hints);
 *   2. open the full map and point at the door, item or creature: its label ends "(object #N in area A)" (or
 *      "item #N", "creature #N");
 *   3. add a line below: { A, AMAP_OBJECT, N, "What to do here" } (AMAP_ITEM, AMAP_CREATURE), and build.
 * With the hints cheat, the label shows the hint and the marker a small "?". To try a hint without building, put it in
 * a text file and run with --automap-hints FILE (amap_guide_load's format).
 *
 * The index is the entry's place in its table as the area loads it (the area file's order): the same on every visit.
 * Objects are table B (doors, gates, ways out, save and healing points, message stones), items table C (the area's
 * own 0-31; drops 32-63 change), creatures table A.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/automap.h>

#include "automap_guide.h"

#define AMAP_OBJECT PORT_AUTOMAP_THING_OBJECT
#define AMAP_ITEM PORT_AUTOMAP_THING_ITEM
#define AMAP_CREATURE PORT_AUTOMAP_THING_CREATURE

/* ---- The hints ------------------------------------------------------------------------------------------------- */
static const AmapHint hints[] = {
    /* { area, AMAP_OBJECT, index, "hint" }, */
    /* area 6: the corpse on the bed holds a cell key */
    { 6, AMAP_OBJECT, 1, "A corpse on a bed. Examine it and it falls off;\n"
                         "examine it again on the ground for a cell key." },
    /* area 24: the pull chain stops the lava, and the lava's stopping kills ABRAXUS where he blocks the way */
    { 24, AMAP_OBJECT, 3, "Lava flows from here.\n"
                          "The pull chain nearby stops it: that kills ABRAXUS,\n"
                          "who blocks the way, and lets you pass." },
    { 24, AMAP_OBJECT, 4, "A pull chain: pulling it stops the lava flowing\n"
                          "from the mechanism nearby. That kills ABRAXUS,\n"
                          "who blocks the way, and lets you pass." },
    { -1, 0, 0, NULL } /* (the end) */
};

/* ---- The owner's notes (M7) ------------------------------------------------------------------------------------
 * What the map makes of an entry, where the game's data cannot tell: written from the owner's play reports, never from
 * a walkthrough. To add one: find the entry's id as for a hint (the ids cheat: "(object #N in area A)"), add a line
 * { A, AMAP_OBJECT, N, AMAP_NOTE_..., "what the owner saw" } below, and build (docs/AUTOMAP.md "The owner's notes"). */
static const AmapNote notes[] = {
    /* kind 50 (a gate) like any gate, its model unnamed: a body that falls over when examined */
    { 6, AMAP_OBJECT, 14, AMAP_NOTE_SCENERY, "a body that falls over when examined" },
    /* a switch (kind 52) that looks like a stretch of wall and leads to no room, and the gate it works (kind 50, lock
     * group 240): a corpse that falls once opened. Hidden until each is first opened (the owner, 12-07) */
    { 6, AMAP_OBJECT, 6, AMAP_NOTE_HIDDEN, "a secret wall of sorts that leads to no room; it works #7" },
    { 6, AMAP_OBJECT, 7, AMAP_NOTE_HIDDEN, "a corpse that falls down once opened (by #6)" },
    /* a rock face in the rock wall that opens as a door; #0 and #2 are the same model (type 12, the only doors of it) */
    { 11, AMAP_OBJECT, 0, AMAP_NOTE_SECRET_DOOR, "the same rock-face door as #1" },
    { 11, AMAP_OBJECT, 1, AMAP_NOTE_SECRET_DOOR, "a secret door: the wall the player faced opened" },
    { 11, AMAP_OBJECT, 2, AMAP_NOTE_SECRET_DOOR, "the same rock-face door as #1" },
    { -1, 0, 0, AMAP_NOTE_NONE, NULL } /* (the end) */
};

int amap_guide_notes(const AmapNote **list) {
    *list = notes;
    return (int)(sizeof notes / sizeof notes[0]) - 1;
}

int amap_guide_note(int area, int source, int index) {
    size_t i;

    for (i = 0; notes[i].why != NULL; i++) {
        if (notes[i].area == area && notes[i].source == source && notes[i].index == index) {
            return notes[i].note;
        }
    }
    return AMAP_NOTE_NONE;
}

/* ---- The lookup ------------------------------------------------------------------------------------------------ */
#define LOADED_MAX 256
static AmapHint loaded[LOADED_MAX];
static int loaded_count;

int amap_guide_table(const AmapHint **list) {
    *list = hints;
    return (int)(sizeof hints / sizeof hints[0]) - 1;
}

const char *amap_guide_hint(int area, int source, int index) {
    size_t i;
    int k;

    for (i = 0; hints[i].text != NULL; i++) {
        if (hints[i].area == area && hints[i].source == source && hints[i].index == index) {
            return hints[i].text;
        }
    }
    for (k = 0; k < loaded_count; k++) {
        if (loaded[k].area == area && loaded[k].source == source && loaded[k].index == index) {
            return loaded[k].text;
        }
    }
    return NULL;
}

void amap_guide_clear(void) {
    int k;

    for (k = 0; k < loaded_count; k++) {
        free((char *)loaded[k].text);
    }
    loaded_count = 0;
}

int amap_guide_load(const char *path, void (*warn)(const char *line)) {
    FILE *f = fopen(path, "r");
    char line[512];
    int n = 0;

    if (f == NULL) {
        return -1;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        char kind[16], *text, *out, *p;
        int area, index, at = 0, source;
        size_t len = strlen(line);

        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = 0;
        }
        for (p = line; *p == ' ' || *p == '\t'; p++) {
        }
        if (*p == 0 || *p == '#') {
            continue;
        }
        if (sscanf(p, "%d %15s %d %n", &area, kind, &index, &at) != 3 || at == 0 || p[at] == 0) {
            if (warn != NULL) {
                warn(line);
            }
            continue;
        }
        source = strcmp(kind, "object") == 0 ? AMAP_OBJECT : strcmp(kind, "item") == 0 ? AMAP_ITEM
                 : strcmp(kind, "creature") == 0                                        ? AMAP_CREATURE
                                                                                        : -1;
        if (source < 0 || area < 0 || area >= 48 || index < 0 || index > 255 || loaded_count >= LOADED_MAX) {
            if (warn != NULL) {
                warn(line);
            }
            continue;
        }
        text = malloc(strlen(p + at) + 1);
        if (text == NULL) {
            break;
        }
        /* "\n" written in the file: a line break */
        for (out = text, p += at; *p != 0; p++) {
            if (p[0] == '\\' && p[1] == 'n') {
                *out++ = '\n';
                p++;
            } else {
                *out++ = *p;
            }
        }
        *out = 0;
        loaded[loaded_count].area = area;
        loaded[loaded_count].source = source;
        loaded[loaded_count].index = index;
        loaded[loaded_count].text = text;
        loaded_count++;
        n++;
    }
    fclose(f);
    return n;
}
