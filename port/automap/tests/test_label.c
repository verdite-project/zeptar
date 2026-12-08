/*
 * The area's name over the minimap (port/automap/automap_label.c, docs/AUTOMAP.md "Tests"): a made-up font of the
 * game's menu font's widths (6 texels a character, the space too), the sizes the view gives at 720 and 2160 lines,
 * and the minimap's sizes. Run from test_plan.c's main.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "automap_label.h"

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

static float six(const char *text, void *ctx) {
    (void)ctx;
    return 6.0f * (float)strlen(text);
}

/* the fitting at fixed limits (0.6 at most, whole down to 0.5, nothing under 0.4: the view's until 12-08, picked to
 * exercise every rule on the disc's names): `side` logical pixels of width, k pixels each */
static void fit(const char *name, float side, float k, AmapLabel *out) {
    amap_label_fit(name, side * k, 0.6f * k, 0.5f * k, 0.4f * k, six, NULL, out);
}

/* the view's own call (port/ui/automap_view.cpp): the minimap's frame's inside less the gap each side */
static void view_fit(const char *name, float side, float k, AmapLabel *out) {
    amap_label_fit(name, (side - 2.0f * AMAP_LABEL_GAP) * k, AMAP_LABEL_SCALE * k, AMAP_LABEL_READABLE * k,
        AMAP_LABEL_MIN * k, six, NULL, out);
}

static void test_snap(void) {
    CHECK(amap_label_snap(1.8f, 2.5f) == 2.0f, "1.8 with room: 2");
    CHECK(amap_label_snap(1.8f, 1.8f) == 1.8f, "1.8 without room for 2, 1 too far: stays");
    CHECK(amap_label_snap(5.4f, 5.4f) == 5.0f, "5.4 at its limit: 5 (down)");
    CHECK(amap_label_snap(5.4f, 9.0f) == 5.0f, "5.4 with room: 5 (the nearer)");
    CHECK(amap_label_snap(0.8f, 3.0f) == 0.8f, "under 1: stays");
    CHECK(amap_label_snap(2.0f, 2.0f) == 2.0f, "whole: stays");
}

static void test_fit(void) {
    AmapLabel l;
    float side = 24.0f * 2.4f; /* the default minimap: 24% of 240 lines */

    /* a short name at its largest, 720 lines (k 3): 0.6 * 3 = 1.8, made 2 where 2 fits */
    fit("VOID", side, 3.0f, &l);
    CHECK(strcmp(l.text, "VOID") == 0 && l.shortened == 0 && l.t == 2.0f, "VOID: %s %g", l.text, (double)l.t);
    /* at 2160 lines (k 9): 5.4, made 5 */
    fit("VOID", side, 9.0f, &l);
    CHECK(l.t == 5.0f, "VOID at 4K: %g", (double)l.t);
    /* the whole name while it fits at 0.5 or more (57.6 / 84 = 0.69): as large as fits, under the cap */
    fit("QUAKING CAVERN", side, 3.0f, &l);
    CHECK(strcmp(l.text, "QUAKING CAVERN") == 0 && l.shortened == 0, "QUAKING CAVERN whole: %s", l.text);
    /* (1.8 made 2: whole pixels where they fit, a fifth over the cap at most) */
    CHECK(l.t == 2.0f && l.t * 84.0f <= side * 3.0f + 1e-3f, "within the minimap: %g", (double)l.t);
    /* the longest on the disc (21 letters, 126 texels: 0.457 < 0.5): its last word left out (96 texels: 0.6) */
    fit("WATERY LABYRINTH AREA", side, 3.0f, &l);
    CHECK(strcmp(l.text, "WATERY LABYRINTH") == 0 && l.shortened == 1, "WATERY LABYRINTH AREA: %s", l.text);
    CHECK(l.t * 96.0f <= side * 3.0f + 1e-3f, "fits: %g", (double)l.t);
    fit("LINGERING CURSE LAYER", side, 9.0f, &l);
    CHECK(strcmp(l.text, "LINGERING CURSE") == 0 && l.shortened == 1, "LINGERING CURSE LAYER: %s", l.text);
    /* a long name with no generic last word: whole down to 0.4 (GATE OF THE DEAD: 96 texels fits at 0.6) */
    fit("GATE OF THE DEAD", side, 3.0f, &l);
    CHECK(strcmp(l.text, "GATE OF THE DEAD") == 0 && l.shortened == 0, "GATE OF THE DEAD: %s", l.text);
    /* the smallest minimap (10%: 24 logical pixels): QUAKING (42 texels, 0.57) */
    fit("QUAKING CAVERN", 24.0f, 3.0f, &l);
    CHECK(strcmp(l.text, "QUAKING") == 0 && l.shortened == 1, "small QUAKING CAVERN: %s", l.text);
    /* ... and WATERY LABYRINTH cut (at 0.4: 60 texels, 10 characters with the '.') */
    fit("WATERY LABYRINTH AREA", 24.0f, 3.0f, &l);
    CHECK(l.shortened == 2 && strcmp(l.text, "WATERY LA.") == 0, "small WATERY LABYRINTH AREA: %s", l.text);
    CHECK(l.t >= 0.4f * 3.0f - 1e-4f && l.t * six(l.text, NULL) <= 24.0f * 3.0f + 1e-3f, "fits at 0.4: %g",
        (double)l.t);
    /* a cut never ends in a space before its '.' */
    fit("FALSE PIT CAVERN", 14.0f, 3.0f, &l); /* (FALSE PIT 0.23: cut to 35 / 6 = 5 characters) */
    CHECK(l.shortened == 2 && strchr(l.text, ' ') == NULL, "FALSE PIT CAVERN small: '%s'", l.text);
    /* nothing to draw */
    fit("", side, 3.0f, &l);
    CHECK(l.text[0] == 0, "no name: nothing");
    fit("SHADOW TOWER", 0.5f, 3.0f, &l);
    CHECK(l.text[0] == 0, "no room: nothing ('%s')", l.text);
}

static void test_view(void) {
    AmapLabel l;
    float side = 24.0f * 2.4f - 4.6f; /* the default minimap's frame's inside (about 2.3 logical pixels of frame a side) */

    /* the view's limits in order (a whole-name threshold well over the cap would shorten names that fit at the cap) */
    CHECK(AMAP_LABEL_MIN <= AMAP_LABEL_READABLE && AMAP_LABEL_READABLE <= AMAP_LABEL_SCALE + 0.011f,
        "limits in order: min %g, readable %g, cap %g", (double)AMAP_LABEL_MIN, (double)AMAP_LABEL_READABLE,
        (double)AMAP_LABEL_SCALE);
    /* 720 lines (k 3): VOID at the cap, 0.3 * 3 = 0.9 (under 1: not snapped) */
    view_fit("VOID", side, 3.0f, &l);
    CHECK(strcmp(l.text, "VOID") == 0 && fabsf(l.t - 0.9f) < 1e-4f, "view VOID: %s %g", l.text, (double)l.t);
    /* the longest name on the disc whole on the default minimap */
    view_fit("WATERY LABYRINTH AREA", side, 3.0f, &l);
    CHECK(strcmp(l.text, "WATERY LABYRINTH AREA") == 0 && l.shortened == 0, "view WATERY LABYRINTH AREA: %s", l.text);
}

int test_label_run(void) {
    test_snap();
    test_fit();
    test_view();
    return failures;
}
