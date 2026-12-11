/*
 * --fx-test, the effects' test hook's host side (port/include/port/fx_test.h; game/st_fx_test.c takes the steps in
 * play). Host code.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/fx_test.h>

#define MAX_STEPS 64

static PortFxStep steps[MAX_STEPS];
static int step_count, step_next;

static const struct {
    const char *name;
    int op, min_args, max_args;
} ops[] = {
    { "list", PORT_FX_LIST, 0, 0 },
    { "cast", PORT_FX_CAST, 1, 2 },
    { "spawn", PORT_FX_SPAWN, 1, 3 },
    { "magic", PORT_FX_MAGIC, 1, 2 },
    { "heal", PORT_FX_HEAL, 0, 0 },
    { "still", PORT_FX_STILL, 0, 0 },
    { "trace", PORT_FX_TRACE, 1, 1 },
};

static int parse_step(const char *text, PortFxStep *s) {
    char op[16];
    int n = 0, k;
    size_t i;

    memset(s, 0, sizeof *s);
    if (sscanf(text, "%u:%15[a-z]%n", &s->vblank, op, &n) != 2) {
        return -1;
    }
    text += n;
    for (i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        if (strcmp(op, ops[i].name) != 0) {
            continue;
        }
        s->op = ops[i].op;
        for (k = 0; k < ops[i].max_args && *text == ':'; k++) {
            char *end;

            s->arg[k] = (int)strtol(text + 1, &end, 0);
            if (end == text + 1) {
                return -1;
            }
            text = end;
        }
        s->n_args = k;
        return k >= ops[i].min_args && (*text == ',' || *text == 0) ? 0 : -1;
    }
    return -1;
}

int port_fx_parse_option(int argc, char **argv, int *i) {
    const char *p;

    if (strcmp(argv[*i], "--fx-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    p = argv[++*i];
    while (*p != 0) {
        if (step_count == MAX_STEPS || parse_step(p, &steps[step_count]) != 0) {
            fprintf(stderr, "--fx-test: cannot read the step at \"%s\" (at most %d steps)\n", p, MAX_STEPS);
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

const char *port_fx_usage(void) {
    return "effects (tests and dev; tools/fx-compare, docs/FX_COMPARE.md):\n"
           "  --fx-test STEP[,...]  in play, at or after vblank V and in order: V:list (the area's creature types and\n"
           "                    the effect kinds they attack with), V:cast:KIND[:DIST] (a creature attacks with effect\n"
           "                    KIND, put in front of the viewer), V:spawn:KIND[:DIST[:DY]] (the effect alone),\n"
           "                    V:magic:KIND (the player's magic 0..17), V:heal, V:still (the others stand), V:trace:N\n";
}

int port_fx_test_take(unsigned int vblank, PortFxStep *out) {
    if (step_next >= step_count || vblank < steps[step_next].vblank) {
        return 0;
    }
    *out = steps[step_next++];
    return 1;
}

int port_fx_test_on(void) {
    return step_count > 0;
}
