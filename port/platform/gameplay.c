/*
 * The gameplay conveniences' host side (port/include/port/gameplay.h): --auto-key-test, the auto key tests' steps
 * (game/st_auto_key.c takes them in play). Host code.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/gameplay.h>

#define MAX_STEPS 32

static PortAutoKeyStep steps[MAX_STEPS];
static int step_count, step_next;

static int parse_step(const char *text, PortAutoKeyStep *s) {
    char op[16];
    int n = 0;

    memset(s, 0, sizeof *s);
    if (sscanf(text, "%u:%15[a-z]%n", &s->vblank, op, &n) != 2) {
        return -1;
    }
    text += n;
    if (strcmp(op, "warp") == 0) {
        s->op = PORT_AUTO_KEY_WARP;
        return sscanf(text, ":%d:%d:%d:%d:%d", &s->arg[0], &s->arg[1], &s->arg[2], &s->arg[3], &s->arg[4]) == 5 &&
                s->arg[0] >= 0 && s->arg[0] < 48 ? 0 : -1;
    }
    if (strcmp(op, "give") == 0 || strcmp(op, "drop") == 0 || strcmp(op, "use") == 0) {
        s->op = op[0] == 'g' ? PORT_AUTO_KEY_GIVE : op[0] == 'd' ? PORT_AUTO_KEY_DROP : PORT_AUTO_KEY_USE;
        return sscanf(text, ":%d", &s->arg[0]) == 1 && s->arg[0] >= 0 && s->arg[0] < 314 ? 0 : -1;
    }
    if (strcmp(op, "equip") == 0) {
        s->op = PORT_AUTO_KEY_EQUIP;
        return sscanf(text, ":%d:%d", &s->arg[0], &s->arg[1]) == 2 &&
                (s->arg[0] == 3 || s->arg[0] == 4 || s->arg[0] == 16 || s->arg[0] == 17) &&
                ((s->arg[1] >= 0 && s->arg[1] < 314) || s->arg[1] == 65535) ? 0 : -1;
    }
    if (strcmp(op, "gone") == 0) {
        s->op = PORT_AUTO_KEY_GONE;
        return sscanf(text, ":%d:%d", &s->arg[0], &s->arg[1]) == 2 && s->arg[0] >= 0 && s->arg[0] < 48 &&
                s->arg[1] >= 0 && s->arg[1] < 64 ? 0 : -1;
    }
    if (strcmp(op, "report") == 0) {
        s->op = PORT_AUTO_KEY_REPORT;
        return 0;
    }
    return -1;
}

int port_auto_key_parse_option(int argc, char **argv, int *i) {
    const char *p;

    if (strcmp(argv[*i], "--auto-key-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    p = argv[++*i];
    while (*p != 0) {
        if (step_count == MAX_STEPS || parse_step(p, &steps[step_count]) != 0) {
            fprintf(stderr, "--auto-key-test: cannot read the step at \"%s\" (at most %d steps)\n", p, MAX_STEPS);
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

const char *port_auto_key_usage(void) {
    return "gameplay (docs/GAMEPLAY.md):\n"
           "  --auto-key-test STEP[,...]  tests: in play, at or after vblank V and in order: V:warp:AREA:X:Y:Z:YAW,\n"
           "                    V:give:ITEM, V:drop:ITEM, V:use:ITEM (as the item menu), V:report (the area's locks),\n"
           "                    V:equip:SLOT:ITEM (a hand or reserve: slot 3, 4, 16, 17), V:gone:AREA:ENTRY (a\n"
           "                    creature counted killed)\n";
}

int port_auto_key_test_take(unsigned int vblank, PortAutoKeyStep *out) {
    if (step_next >= step_count || vblank < steps[step_next].vblank) {
        return 0;
    }
    *out = steps[step_next++];
    return 1;
}
