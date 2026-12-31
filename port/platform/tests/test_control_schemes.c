/* The keys' and the controller layouts' defaults (port/include/port/control_schemes.h): each as docs/CONTROLS.md's
 * tables give it, no key or button on two actions that work at the same time, the slots each fills, the choices made.
 *
 *   st_control_schemes_test docs/CONTROLS.md */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/control_schemes.h>
#include <port/controls.h>

static int failures;

#define CHECK(x) check((x), #x, __LINE__)
static void check(int ok, const char *what, int line) {
    if (!ok) {
        fprintf(stderr, "test_control_schemes.c:%d: %s\n", line, what);
        failures++;
    }
}

/* the action of a settings key ("interact"), -1 none (the ids as port/platform/controls.c has them) */
static const char *const action_ids[PORT_ACT_COUNT] = {
    "forward", "back", "strafe_left", "strafe_right", "turn_left", "turn_right", "run", "look_up",
    "look_down",
    "look_center", "map", "right_hand", "left_hand", "cast_right", "cast_left", "swap_right", "swap_left", "interact",
    "quick_next", "quick_previous", "quick_use", "quick_items", "menu", "pause", "fast_forward", "quick_save",
    "quick_load", "teleport_next", "teleport", "fullscreen", "release_mouse", "menu_up", "menu_down",
    "menu_left", "menu_right", "confirm", "cancel", "page_previous", "page_next", "scroll_up", "scroll_down", "details",
    "select_range", "tidy", "item_stats", "cinematic_camera", "hide_hud", "freeze_world",
    "fly_up", "fly_down", "fly_fast", "zoom_in", "zoom_out", "camera_mark", "camera_path", "land_here",
    "versus_1p_up", "versus_1p_down", "versus_1p_left", "versus_1p_right", "versus_1p_attack", "versus_1p_special",
    "versus_1p_guard", "versus_1p_switch", "versus_1p_face", "versus_1p_pause",
    "versus_2p_up", "versus_2p_down", "versus_2p_left", "versus_2p_right", "versus_2p_attack", "versus_2p_special",
    "versus_2p_guard", "versus_2p_switch", "versus_2p_face", "versus_2p_pause",
};

static int action_of(const char *id) {
    int a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (strcmp(action_ids[a], id) == 0) {
            return a;
        }
    }
    return -1;
}

/* the names of a binding list ("E, Mouse Middle"), trimmed, at most 8 */
static int split(const char *text, char names[8][32]) {
    int n = 0;
    const char *p = text;

    while (*p && n < 8) {
        const char *end = strchr(p, ',');
        size_t len = end != NULL ? (size_t)(end - p) : strlen(p);

        while (len > 0 && isspace((unsigned char)*p)) {
            p++;
            len--;
        }
        while (len > 0 && isspace((unsigned char)p[len - 1])) {
            len--;
        }
        if (len > 0 && len < 32) {
            memcpy(names[n], p, len);
            names[n++][len] = 0;
        }
        if (end == NULL) {
            break;
        }
        p = end + 1;
    }
    return n;
}

static int same_name(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
    }
    return *a == *b;
}

/* the four tables: the keys, the three controller layouts */
enum { TABLE_KEYS, TABLE_MODERN, TABLE_MODERN_TRIGGERS, TABLE_ORIGINAL, TABLE_COUNT };
static const char *const table_names[TABLE_COUNT] = { "keys", "modern", "modern_triggers", "original" };

static const char *table_binds(int table, int action) {
    return table >= TABLE_MODERN ? port_layout_binds(table - TABLE_MODERN, action) : port_key_binds(action);
}

/* a name as Japanese Controls has it on `action` */
static const char *japanese_name(int action, const char *name) {
    return !port_japanese_swaps(action) ? name : strcmp(name, "Pad a") == 0 ? "Pad b" : strcmp(name, "Pad b") == 0 ? "Pad a" : name;
}

/* no name on two actions that would both act at one press (port_actions_clash: play, menus and the system apart); each
 * action within its slots and of its kind */
static void test_table(int table) {
    int a, b, i, j;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        char names[8][32];
        int n = split(table_binds(table, a), names);

        if (table >= TABLE_MODERN) {
            CHECK(n <= PORT_CONTROLS_MAX_BINDS - PORT_CONTROLS_KEY_BINDS);
        } else {
            CHECK(n <= PORT_CONTROLS_KEY_BINDS);
        }
        for (i = 0; i < n; i++) {
            int pad = strncmp(names[i], "Pad ", 4) == 0;

            CHECK(pad == (table >= TABLE_MODERN));
            for (b = a + 1; b < PORT_ACT_COUNT; b++) {
                char other[8][32];
                int m = split(table_binds(table, b), other);

                for (j = 0; j < m; j++) {
                    if ((same_name(names[i], other[j]) || same_name(japanese_name(a, names[i]), japanese_name(b, other[j]))) &&
                            port_actions_clash(a, b) && !(pad && port_actions_two_controllers(a, b))) {
                        fprintf(stderr, "%s: %s on both %s and %s\n", table_names[table], names[i], action_ids[a],
                            action_ids[b]);
                        failures++;
                    }
                }
            }
        }
    }
}

static int bound(int table, int action, const char *name) {
    char names[8][32];
    int n = split(table_binds(table, action), names), i;

    for (i = 0; i < n; i++) {
        if (same_name(names[i], name)) {
            return 1;
        }
    }
    return 0;
}

/* a key on no play action and no system one */
static int free_in_play(int table, const char *name) {
    int a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (port_action_context(a) != PORT_CONTEXT_MENU && port_action_context(a) != PORT_CONTEXT_VERSUS && !port_action_cinematic(a) && bound(table, a, name)) {
            return 0;
        }
    }
    return 1;
}

static void test_contexts(void) {
    CHECK(port_action_context(PORT_ACT_MENU) == PORT_CONTEXT_PLAY);
    CHECK(port_action_context(PORT_ACT_CANCEL) == PORT_CONTEXT_MENU);
    CHECK(port_action_context(PORT_ACT_SAVE) == PORT_CONTEXT_SYSTEM);
    CHECK(port_action_context(PORT_ACT_CINEMATIC) == PORT_CONTEXT_PLAY);
    CHECK(!port_actions_clash(PORT_ACT_INTERACT, PORT_ACT_CONFIRM)); /* play, menus */
    CHECK(!port_actions_clash(PORT_ACT_MENU, PORT_ACT_CANCEL));
    CHECK(port_actions_clash(PORT_ACT_RIGHT_HAND, PORT_ACT_LEFT_HAND));
    CHECK(port_actions_clash(PORT_ACT_CONFIRM, PORT_ACT_CANCEL));
    CHECK(port_actions_clash(PORT_ACT_SAVE, PORT_ACT_CONFIRM) && port_actions_clash(PORT_ACT_INTERACT, PORT_ACT_SAVE));
    CHECK(!port_actions_clash(PORT_ACT_MAP, PORT_ACT_MAP));
    /* the flight */
    CHECK(!port_actions_clash(PORT_ACT_FLY_DOWN, PORT_ACT_LEFT_HAND));
    CHECK(port_actions_clash(PORT_ACT_FLY_UP, PORT_ACT_FORWARD) && port_actions_clash(PORT_ACT_MENU, PORT_ACT_FLY_FAST));
    CHECK(port_actions_clash(PORT_ACT_FLY_UP, PORT_ACT_FLY_DOWN) && port_actions_clash(PORT_ACT_FLY_UP, PORT_ACT_SAVE));
    CHECK(!port_actions_clash(PORT_ACT_FLY_FAST, PORT_ACT_SELECT_RANGE));
    CHECK(!port_actions_clash(PORT_ACT_ZOOM_IN, PORT_ACT_QUICK_PREV) && !port_actions_clash(PORT_ACT_LAND, PORT_ACT_SWAP_RIGHT));
    CHECK(port_actions_clash(PORT_ACT_FREEZE, PORT_ACT_LAND) && port_actions_clash(PORT_ACT_HIDE_HUD, PORT_ACT_INTERACT));
    CHECK(!port_action_flight_only(PORT_ACT_FREEZE) && port_action_flight_only(PORT_ACT_FLY_UP));
    CHECK(!port_actions_clash(PORT_ACT_FLY_FAST, PORT_ACT_RUN) && port_actions_clash(PORT_ACT_RUN, PORT_ACT_LEFT_HAND));
    /* versus mode's fights */
    CHECK(port_action_context(PORT_ACT_VERSUS_1P_UP) == PORT_CONTEXT_VERSUS &&
          port_action_context(PORT_ACT_VERSUS_2P_PAUSE) == PORT_CONTEXT_VERSUS);
    CHECK(!port_actions_clash(PORT_ACT_VERSUS_1P_UP, PORT_ACT_FORWARD) &&
          !port_actions_clash(PORT_ACT_VERSUS_1P_PAUSE, PORT_ACT_CANCEL));
    CHECK(port_actions_clash(PORT_ACT_VERSUS_1P_GUARD, PORT_ACT_VERSUS_2P_GUARD) &&
          port_actions_clash(PORT_ACT_VERSUS_1P_GUARD, PORT_ACT_SAVE));
    CHECK(port_actions_two_controllers(PORT_ACT_VERSUS_1P_GUARD, PORT_ACT_VERSUS_2P_GUARD) &&
          !port_actions_two_controllers(PORT_ACT_VERSUS_1P_GUARD, PORT_ACT_VERSUS_1P_UP) &&
          !port_actions_two_controllers(PORT_ACT_VERSUS_2P_GUARD, PORT_ACT_SAVE));
}

/* a key of the action that is not the mouse's */
static int has_key(int action) {
    char names[8][32];
    int n = split(port_key_binds(action), names), i;

    for (i = 0; i < n; i++) {
        if (strncmp(names[i], "Mouse ", 6) != 0 && strncmp(names[i], "Wheel ", 6) != 0) {
            return 1;
        }
    }
    return 0;
}

/* the owner's choices (2026-12-19), and one set of keys and Holyland's layouts (2026-12-28) */
static void test_choices(void) {
    int a, t;

    CHECK(bound(TABLE_KEYS, PORT_ACT_RIGHT_HAND, "Mouse Left") && bound(TABLE_KEYS, PORT_ACT_LEFT_HAND, "Mouse Right"));
    CHECK(strcmp(port_key_binds(PORT_ACT_INTERACT), "E, Mouse Middle") == 0);
    CHECK(bound(TABLE_KEYS, PORT_ACT_QUICK_NEXT, "Wheel Down") && bound(TABLE_KEYS, PORT_ACT_QUICK_PREV, "Wheel Up"));
    CHECK(bound(TABLE_KEYS, PORT_ACT_QUICK_USE, "Q"));
    CHECK(bound(TABLE_KEYS, PORT_ACT_CAST_RIGHT, "1") && bound(TABLE_KEYS, PORT_ACT_CAST_LEFT, "2"));
    CHECK(bound(TABLE_KEYS, PORT_ACT_MENU, "Escape") && bound(TABLE_KEYS, PORT_ACT_PAUSE, "P"));
    CHECK(free_in_play(TABLE_KEYS, "X") && free_in_play(TABLE_KEYS, "F"));
    /* playable without a mouse */
    for (a = PORT_ACT_FORWARD; a <= PORT_ACT_PAUSE; a++) {
        CHECK(a == PORT_ACT_QUICK_ITEMS || has_key(a));
    }
    CHECK(bound(TABLE_MODERN, PORT_ACT_RIGHT_HAND, "Pad rightshoulder") && bound(TABLE_MODERN, PORT_ACT_LEFT_HAND, "Pad leftshoulder"));
    CHECK(bound(TABLE_MODERN, PORT_ACT_CAST_RIGHT, "Pad righttrigger") && bound(TABLE_MODERN, PORT_ACT_CAST_LEFT, "Pad lefttrigger"));
    CHECK(table_binds(TABLE_MODERN, PORT_ACT_PAUSE)[0] == 0);
    CHECK(bound(TABLE_ORIGINAL, PORT_ACT_QUICK_ITEMS, "Pad b") && table_binds(TABLE_ORIGINAL, PORT_ACT_CAST_RIGHT)[0] == 0);
    /* Modern (Triggers) is Modern with each hand and its magic exchanged */
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        int as = a == PORT_ACT_RIGHT_HAND  ? PORT_ACT_CAST_RIGHT
                 : a == PORT_ACT_LEFT_HAND ? PORT_ACT_CAST_LEFT
                 : a == PORT_ACT_CAST_RIGHT ? PORT_ACT_RIGHT_HAND
                 : a == PORT_ACT_CAST_LEFT  ? PORT_ACT_LEFT_HAND
                                            : a;

        CHECK(strcmp(table_binds(TABLE_MODERN_TRIGGERS, a), table_binds(TABLE_MODERN, as)) == 0);
    }
    for (t = TABLE_MODERN; t < TABLE_COUNT; t++) {
        /* the buttons the game's own menus picture */
        CHECK(bound(t, PORT_ACT_CONFIRM, "Pad a") && bound(t, PORT_ACT_CANCEL, "Pad b"));
    }
}

/* Japanese Controls: what confirms, examines, goes back or reaches the quick items, and no fight's or flight's button */
static void test_japanese(void) {
    int t, a;

    for (t = TABLE_MODERN; t < TABLE_COUNT; t++) {
        CHECK(bound(t, PORT_ACT_INTERACT, "Pad a") && port_japanese_swaps(PORT_ACT_INTERACT));
        CHECK(bound(t, t == TABLE_ORIGINAL ? PORT_ACT_QUICK_ITEMS : PORT_ACT_QUICK_USE, "Pad b"));
    }
    CHECK(port_japanese_swaps(PORT_ACT_CONFIRM) && port_japanese_swaps(PORT_ACT_CANCEL));
    CHECK(port_japanese_swaps(PORT_ACT_QUICK_ITEMS) && port_japanese_swaps(PORT_ACT_QUICK_USE));
    for (a = PORT_ACT_VERSUS_1P; a < PORT_ACT_COUNT; a++) {
        CHECK(!port_japanese_swaps(a));
    }
    CHECK(!port_japanese_swaps(PORT_ACT_FLY_FAST) && !port_japanese_swaps(-1) && !port_japanese_swaps(PORT_ACT_COUNT));
}

/* the settings file's words, older files' too */
static void test_words(void) {
    int t;

    for (t = 0; t < PORT_LAYOUT_COUNT; t++) {
        CHECK(port_layout_of(port_layout_id(t)) == t);
        CHECK(port_layout_word_twin_sticks(port_layout_id(t)) == (t != PORT_LAYOUT_ORIGINAL));
        CHECK(port_layout_ps1_buttons(t) == (t == PORT_LAYOUT_ORIGINAL));
    }
    CHECK(port_layout_of("ps1") == -1 && port_layout_of(NULL) == -1);
    CHECK(port_layout_word_twin_sticks("ps1") == 0 && port_layout_word_twin_sticks(NULL) == 0);
    CHECK(port_layout_of("modern") == PORT_LAYOUT_MODERN && port_layout_word_twin_sticks("modern"));
    CHECK(port_layout_of("twin_stick") == PORT_LAYOUT_ORIGINAL && port_layout_word_twin_sticks("twin_stick"));
}

/* a table cell as a binding list: "-" none, "`` ` ``" the backtick */
static void cell_binds(const char *cell, char *out, size_t size) {
    char buf[256];
    char *p;

    snprintf(buf, sizeof buf, "%s", cell);
    while ((p = strstr(buf, "`` ` ``")) != NULL) {
        p[0] = '`';
        memmove(p + 1, p + 7, strlen(p + 7) + 1);
    }
    snprintf(out, size, "%s", strcmp(buf, "-") == 0 ? "" : buf);
}

static void trim(char *s) {
    char *p = s, *end;

    while (isspace((unsigned char)*p)) {
        p++;
    }
    memmove(s, p, strlen(p) + 1);
    for (end = s + strlen(s); end > s && isspace((unsigned char)end[-1]);) {
        *--end = 0;
    }
}

/* docs/CONTROLS.md section 1's tables: | `id` | Keyboard and Mouse | Modern | Modern (Triggers) | Original | ... */
static void test_doc(const char *path) {
    FILE *f = fopen(path, "r");
    char line[1024];
    int seen[PORT_ACT_COUNT] = {0}, a;

    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        failures++;
        return;
    }
    while (fgets(line, sizeof line, f)) {
        char cells[1 + TABLE_COUNT][256];
        int n = 0;
        char *p = line, *bar;

        if (strncmp(line, "| `", 3) != 0) {
            continue;
        }
        p++;
        while (n < 1 + TABLE_COUNT && (bar = strstr(p, " |")) != NULL) {
            size_t len = (size_t)(bar - p);

            /* a cell may hold "`` ` ``" (with spaces and a bar after a space: none here) */
            if (len >= sizeof cells[0]) {
                len = sizeof cells[0] - 1;
            }
            memcpy(cells[n], p, len);
            cells[n][len] = 0;
            trim(cells[n]);
            n++;
            p = bar + 2;
        }
        if (n < 1 + TABLE_COUNT || cells[0][0] != '`') {
            continue;
        }
        {
            char id[64];
            size_t len = strcspn(cells[0] + 1, "`");

            if (len >= sizeof id) {
                continue;
            }
            memcpy(id, cells[0] + 1, len);
            id[len] = 0;
            a = action_of(id);
            if (a < 0 || seen[a]) {
                continue; /* (another table's key, or the action's second table) */
            }
            seen[a] = 1;
        }
        for (int s = 0; s < TABLE_COUNT; s++) {
            char want[256];

            cell_binds(cells[1 + s], want, sizeof want);
            if (strcmp(want, table_binds(s, a)) != 0) {
                fprintf(stderr, "%s, %s: the doc says \"%s\", the table \"%s\"\n", action_ids[a], table_names[s],
                    want, table_binds(s, a));
                failures++;
            }
        }
    }
    fclose(f);
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (!seen[a]) {
            fprintf(stderr, "%s: not in %s's table\n", action_ids[a], path);
            failures++;
        }
    }
}

int main(int argc, char **argv) {
    for (int t = 0; t < TABLE_COUNT; t++) {
        test_table(t);
    }
    test_contexts();
    test_choices();
    test_japanese();
    test_words();
    if (argc > 1) {
        test_doc(argv[1]);
    }
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("control schemes: ok\n");
    return 0;
}
