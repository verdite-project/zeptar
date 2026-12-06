/*
 * The automap's guide (port/automap/automap_guide.c, docs/AUTOMAP.md "The guide: hints"): the shipped table is well
 * formed (areas, tables, no entry twice), and hints read from a file are found by area, table and entry, with "\n"
 * as a line break, comments and bad lines left out. Run from test_plan.c's main. The hints are the test's own.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_guide.h"
#include <port/automap.h>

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

static int warned;
static void warn(const char *line) {
    (void)line;
    warned++;
}

static void test_table(void) {
    const AmapHint *list;
    int n = amap_guide_table(&list), i, k;

    for (i = 0; i < n; i++) {
        CHECK(list[i].area >= 0 && list[i].area < 48 && list[i].text != NULL && list[i].text[0] != 0,
            "hint %d: an area of the game and a text", i);
        CHECK(list[i].source == PORT_AUTOMAP_THING_OBJECT || list[i].source == PORT_AUTOMAP_THING_ITEM ||
                  list[i].source == PORT_AUTOMAP_THING_CREATURE,
            "hint %d: a table", i);
        CHECK(list[i].index >= 0 && list[i].index < 240, "hint %d: an entry", i);
        for (k = 0; k < i; k++) {
            CHECK(!(list[k].area == list[i].area && list[k].source == list[i].source && list[k].index == list[i].index),
                "hints %d and %d: the same entry", k, i);
        }
        CHECK(amap_guide_hint(list[i].area, list[i].source, list[i].index) == list[i].text, "hint %d is found", i);
    }
    CHECK(list[n].text == NULL, "the table ends");
}

static void test_file(void) {
    const char *path = "st_automap_test_hints.txt";
    FILE *f = fopen(path, "w");
    const char *h;
    int n;

    if (f == NULL) {
        CHECK(0, "cannot write %s", path);
        return;
    }
    fputs("# the test's hints\n"
          "\n"
          "12 object 3 TEST: THE FIRST LINE\\nTHE SECOND\n"
          "  12 item 3 TEST: AN ITEM'S\r\n"
          "40 creature 17 TEST: A CREATURE'S\n"
          "12 chest 1 not a table\n"
          "12 object\n"
          "99 object 1 not an area\n"
          "12 object 300 not an entry\n",
        f);
    fclose(f);
    warned = 0;
    amap_guide_clear();
    CHECK(amap_guide_hint(12, PORT_AUTOMAP_THING_OBJECT, 3) == NULL, "before: none");
    n = amap_guide_load(path, warn);
    CHECK(n == 3 && warned == 4, "three hints read, four bad lines: %d, %d", n, warned);
    h = amap_guide_hint(12, PORT_AUTOMAP_THING_OBJECT, 3);
    CHECK(h != NULL && strcmp(h, "TEST: THE FIRST LINE\nTHE SECOND") == 0, "an object's, two lines: %s",
        h != NULL ? h : "(none)");
    h = amap_guide_hint(12, PORT_AUTOMAP_THING_ITEM, 3);
    CHECK(h != NULL && strcmp(h, "TEST: AN ITEM'S") == 0, "an item's (the same entry, another table)");
    h = amap_guide_hint(40, PORT_AUTOMAP_THING_CREATURE, 17);
    CHECK(h != NULL && strcmp(h, "TEST: A CREATURE'S") == 0, "a creature's");
    CHECK(amap_guide_hint(13, PORT_AUTOMAP_THING_OBJECT, 3) == NULL, "another area: none");
    CHECK(amap_guide_hint(12, PORT_AUTOMAP_THING_OBJECT, 4) == NULL, "another entry: none");
    CHECK(amap_guide_load("st_automap_test_no_such_file.txt", warn) == -1, "no file: -1");
    amap_guide_clear();
    CHECK(amap_guide_hint(12, PORT_AUTOMAP_THING_OBJECT, 3) == NULL, "cleared");
    remove(path);
}

int test_guide_run(void) {
    test_table();
    test_file();
    if (failures == 0) {
        printf("automap guide: all tests passed\n");
    }
    return failures;
}
