/*
 * The extended stats' host side (port/include/port/stats.h, docs/STATS.md): the settings keys (render.c's set_option
 * and settings file pass them through), --stats-test's steps and --stats-log. Host code.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/items.h>
#include <port/stats.h>

/* ---- the settings --------------------------------------------------------------------------------------------- */

typedef struct {
    const char *key;
    int value, min, max;
} Option;

/* modern default: all on; stats_spoilers 1 (hidden effects and formulas of what you hold or see; 2 adds the
 * weaknesses of creatures you have not met yet) */
static Option options[] = {
    {"stats_overlay", 1, 0, 1},
    {"stats_compare", 1, 0, 1},
    {"stats_special", 1, 0, 1},
    {"stats_spoilers", 1, 0, 2},
    /* the optional gameplay fixes: off (retail's play) unless chosen */
    {"fix_weapon_element", 0, 0, 1},
    {"fix_focus_speed", 0, 0, 1},
    {"fix_magic_attack_display", 0, 0, 1},
};
#define OPTIONS ((int)(sizeof options / sizeof options[0]))

static Option *find(const char *key) {
    int i;

    for (i = 0; i < OPTIONS; i++) {
        if (strcmp(options[i].key, key) == 0) {
            return &options[i];
        }
    }
    return NULL;
}

int port_stats_set_option(const char *key, const char *value) {
    Option *o = find(key);
    char *end;
    long v;

    if (o == NULL) {
        return -1;
    }
    v = strtol(value, &end, 10);
    if (end == value || *end != 0 || v < o->min || v > o->max) {
        return -1;
    }
    o->value = (int)v;
    return 0;
}

int port_stats_get_option(const char *key, char *out, int size) {
    const Option *o = find(key);

    if (o == NULL) {
        return -1;
    }
    snprintf(out, (size_t)size, "%d", o->value);
    return 0;
}

const char *port_stats_option_key(int index) {
    return index >= 0 && index < OPTIONS ? options[index].key : NULL;
}

int port_stats_option(const char *key) {
    const Option *o = find(key);

    return o != NULL ? o->value : 0;
}

/* ---- the pages ------------------------------------------------------------------------------------------------ */

static struct {
    int screen, count, page;
} pages;

int port_stats_range_screen(int screen) {
    return screen == PORT_FOCUS_ARRANGE;
}

int port_stats_offer(int screen, int count) {
    if (screen != pages.screen || count <= 0) {
        pages.page = 0;
    }
    pages.screen = screen;
    pages.count = count > 0 ? count : 0;
    if (pages.page > pages.count) {
        pages.page = pages.count; /* (another item, with fewer) */
    }
    return pages.page;
}

int port_stats_key(int also_range) {
    if (pages.count == 0 || (also_range && port_stats_range_screen(pages.screen))) {
        return 0;
    }
    pages.page = pages.page < pages.count ? pages.page + 1 : 0;
    return 1;
}

int port_stats_back(void) {
    if (pages.page == 0 || pages.screen == PORT_FOCUS_EQUIP_ITEM) {
        return 0;
    }
    pages.page = 0;
    return 1;
}

int port_stats_covers_figures(void) {
    return pages.page > 0 && pages.screen == PORT_FOCUS_EQUIP_ITEM;
}

/* ---- --stats-test, --stats-log -------------------------------------------------------------------------------- */

#define MAX_STEPS 48

static PortStatsStep steps[MAX_STEPS];
static int step_count, step_next;
static int logging;

int port_stats_logging(void) {
    return logging;
}

static int parse_step(const char *text, PortStatsStep *s) {
    char op[16];
    int n = 0;

    memset(s, 0, sizeof *s);
    if (sscanf(text, "%u:%15[a-z]%n", &s->vblank, op, &n) != 2) {
        return -1;
    }
    text += n;
    if (strcmp(op, "equiv") == 0) {
        s->op = PORT_STATS_EQUIV;
        s->arg[1] = 1;
        return sscanf(text, ":%d:%d", &s->arg[0], &s->arg[1]) >= 1 && s->arg[0] > 0 ? 0 : -1;
    }
    if (strcmp(op, "give") == 0 || strcmp(op, "own") == 0 || strcmp(op, "use") == 0) {
        s->op = op[0] == 'u' ? PORT_STATS_USE : PORT_STATS_GIVE;
        s->arg[1] = op[0] == 'o';
        return sscanf(text, ":%d", &s->arg[0]) == 1 && s->arg[0] >= 0 && s->arg[0] < PORT_ITEMS_ROOM ? 0 : -1;
    }
    if (strcmp(op, "equip") == 0) {
        s->op = PORT_STATS_EQUIP;
        return sscanf(text, ":%d:%d", &s->arg[0], &s->arg[1]) == 2 && s->arg[0] >= 0 && s->arg[0] < 21 &&
                (s->arg[1] == 0xffff || (s->arg[1] >= 0 && s->arg[1] < PORT_ITEMS_ROOM)) ? 0 : -1;
    }
    if (strcmp(op, "seen") == 0 || strcmp(op, "killed") == 0) {
        s->op = PORT_STATS_SEEN;
        s->arg[1] = op[0] == 'k';
        return sscanf(text, ":%d", &s->arg[0]) == 1 && s->arg[0] >= 0 && s->arg[0] < 151 ? 0 : -1;
    }
    if (strcmp(op, "report") == 0) {
        s->op = PORT_STATS_REPORT;
        return 0;
    }
    return -1;
}

int port_stats_parse_option(int argc, char **argv, int *i) {
    const char *p;

    if (strcmp(argv[*i], "--stats-log") == 0) {
        logging = 1;
        return 1;
    }
    if (strcmp(argv[*i], "--stats-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    p = argv[++*i];
    while (*p != 0) {
        if (step_count == MAX_STEPS || parse_step(p, &steps[step_count]) != 0) {
            fprintf(stderr, "--stats-test: cannot read the step at \"%s\" (at most %d steps)\n", p, MAX_STEPS);
            exit(1);
        }
        step_count++;
        p = strchr(p, ',');
        if (p == NULL) {
            break;
        }
        p++;
    }
    return 1;
}

int port_stats_test_take(unsigned int vblank, PortStatsStep *out) {
    if (step_next >= step_count || steps[step_next].vblank > vblank) {
        return 0;
    }
    *out = steps[step_next++];
    return 1;
}

const char *port_stats_usage(void) {
    return "the extended stats (docs/STATS.md):\n"
           "  --stats-test STEP[,...]  steps in play from their vblank: V:equiv:N[:SEED] (the model against the\n"
           "                    game's own stat functions on N random equipment sets), V:give:ID, V:equip:SLOT:ID,\n"
           "                    V:use:ID (and the durations of what it starts), V:report\n"
           "                    V:own:ID (give, out of the bag: the equip info's lists show it)\n"
           "                    V:seen:KIND, V:killed:KIND (the creature book lists the kind; killed: met)\n"
           "  --stats-log       log the item screens' focus, the pick-ups and the panels' lines\n";
}
