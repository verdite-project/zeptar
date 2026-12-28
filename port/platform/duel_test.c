/* --duel-test's host side (port/include/port/duel_test.h; game/st_duel_test.c fights it). Host code. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/duel_test.h>

static PortDuel duel;
static int given;

static const struct {
    const char *name;
    PortDuelMove move;
    int mouse;
} styles[] = {
    { "circle_pad", PORT_DUEL_CIRCLE, 0 },   { "circle_mouse", PORT_DUEL_CIRCLE, 1 },
    { "dodge_pad", PORT_DUEL_DODGE, 0 },     { "dodge_mouse", PORT_DUEL_DODGE, 1 },
    { "retreat_pad", PORT_DUEL_RETREAT, 0 }, { "retreat_mouse", PORT_DUEL_RETREAT, 1 },
};

static int parse(const char *text) {
    char style[16];
    size_t i;

    if (sscanf(text, "%d:%d:%15[a-z_]:%d:%d", &duel.area, &duel.type, style, &duel.ticks, &duel.distance) < 4 || duel.type < 0 ||
            duel.ticks <= 0 || duel.distance < 0) {
        return -1;
    }
    for (i = 0; i < sizeof styles / sizeof styles[0]; i++) {
        if (strcmp(style, styles[i].name) == 0) {
            duel.move = styles[i].move;
            duel.mouse = styles[i].mouse;
            return 0;
        }
    }
    return -1;
}

int port_duel_parse_option(int argc, char **argv, int *i) {
    if (strcmp(argv[*i], "--duel-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    ++*i;
    if (parse(argv[*i]) != 0) {
        fprintf(stderr, "--duel-test: cannot read \"%s\" (AREA:TYPE:STYLE:TICKS[:DISTANCE])\n", argv[*i]);
        exit(1);
    }
    given = 1;
    return 1;
}

const char *port_duel_usage(void) {
    return "fights (tests and dev; tools/duel):\n"
           "  --duel-test AREA:TYPE:STYLE:TICKS[:DISTANCE]  a creature of AREA's TYPE against a player who only moves, STYLE\n"
           "                    circle, dodge or retreat with _pad or _mouse; what happened is logged, then the program ends\n";
}

const PortDuel *port_duel(void) {
    return given ? &duel : NULL;
}
