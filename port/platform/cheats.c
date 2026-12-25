/*
 * The player's cheats, the host side (port/include/port/cheats.h): the switches, the Give requests, the command line.
 * Host code; game/st_cheats.c does the work.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/cheats.h>
#include <port/host.h>
#include <port/savestate.h>

#define MAX_STEPS 32

static int invincible, enemies_ignore; /* this run's: never saved */
static unsigned int give_wanted;
static char message[160];

static PortCheatStep steps[MAX_STEPS];
static int step_count, step_next;
static PortCheatStep asked;
static int asked_waits;

static const struct {
    const char *name;
    unsigned int bits;
} give_names[] = {
    {"equipment", PORT_GIVE_EQUIPMENT}, {"items", PORT_GIVE_ITEMS}, {"stats", PORT_GIVE_STATS},
    {"repair", PORT_GIVE_REPAIR}, {"restore", PORT_GIVE_RESTORE}, {"all", PORT_GIVE_ALL},
};

int port_cheat_invincible(void) {
    return invincible;
}

void port_cheat_set_invincible(int on) {
    if (invincible != (on != 0)) {
        invincible = on != 0;
        port_log("[cheat] invincible %s\n", invincible ? "on" : "off");
    }
}

int port_cheat_enemies_ignore(void) {
    return enemies_ignore;
}

void port_cheat_set_enemies_ignore(int on) {
    if (enemies_ignore != (on != 0)) {
        enemies_ignore = on != 0;
        port_log("[cheat] enemies ignore you %s\n", enemies_ignore ? "on" : "off");
    }
}

void port_cheat_give(unsigned int what) {
    give_wanted |= what & PORT_GIVE_ALL;
}

unsigned int port_cheat_give_pending(void) {
    return give_wanted;
}

unsigned int port_cheat_give_take(void) {
    unsigned int what = give_wanted;

    give_wanted = 0;
    return what;
}

const char *port_cheat_message(void) {
    return give_wanted != 0 ? "Waiting for play to resume." : message;
}

void port_cheat_done(const char *what) {
    snprintf(message, sizeof message, "%s", what);
    port_state_notify("%s", what);
}

/* ---- The command line ---- */

/* the name at the start of `text`: its bits and length, or 0 */
static unsigned int give_bits(const char *text, size_t *length) {
    size_t n = strcspn(text, ",");
    unsigned int i;

    *length = n;
    for (i = 0; i < sizeof give_names / sizeof give_names[0]; i++) {
        if (strlen(give_names[i].name) == n && strncmp(text, give_names[i].name, n) == 0) {
            return give_names[i].bits;
        }
    }
    return 0;
}

static int parse_step(const char *text, PortCheatStep *s) {
    static const struct {
        const char *name;
        int op, args, min, max; /* (the first argument's range) */
    } ops[] = {
        {"invincible", PORT_CHEAT_STEP_INVINCIBLE, 1, 0, 1}, {"ignore", PORT_CHEAT_STEP_IGNORE, 1, 0, 1},
        {"hp", PORT_CHEAT_STEP_HP, 1, 1, 9999}, {"hit", PORT_CHEAT_STEP_HIT, 2, 0, 640},
        {"hurt", PORT_CHEAT_STEP_HURT, 1, 0, 9999}, {"lift", PORT_CHEAT_STEP_LIFT, 1, 0, 1 << 18},
        {"drain", PORT_CHEAT_STEP_DRAIN, 1, 243, 245},
        {"object", PORT_CHEAT_STEP_OBJECT, 1, 0, 239},
        {"wound", PORT_CHEAT_STEP_WOUND, 1, 0, 63}, {"wear", PORT_CHEAT_STEP_WEAR, 0, 0, 0},
        {"log", PORT_CHEAT_STEP_LOG, 1, 0, 1000}, {"report", PORT_CHEAT_STEP_REPORT, 0, 0, 0},
    };
    char op[16];
    size_t length;
    int n = 0;
    unsigned int i;

    memset(s, 0, sizeof *s);
    if (sscanf(text, "%u:%15[a-z]%n", &s->vblank, op, &n) != 2) {
        return -1;
    }
    text += n;
    if (strcmp(op, "give") == 0) {
        s->op = PORT_CHEAT_STEP_GIVE;
        s->arg[0] = text[0] == ':' ? (int)give_bits(text + 1, &length) : 0;
        return s->arg[0] != 0 ? 0 : -1;
    }
    for (i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        if (strcmp(op, ops[i].name) == 0) {
            s->op = ops[i].op;
            return sscanf(text, ":%d:%d", &s->arg[0], &s->arg[1]) == ops[i].args || ops[i].args == 0
                ? (s->arg[0] >= ops[i].min && s->arg[0] <= ops[i].max ? 0 : -1) : -1;
        }
    }
    return -1;
}

int port_cheat_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];
    const char *p;

    if (strcmp(arg, "--invincible") == 0) {
        port_cheat_set_invincible(1);
        return 1;
    }
    if (strcmp(arg, "--enemies-ignore") == 0) {
        port_cheat_set_enemies_ignore(1);
        return 1;
    }
    if (strcmp(arg, "--give") == 0 && *i + 1 < argc) {
        for (p = argv[++*i];;) {
            size_t length;
            unsigned int bits = give_bits(p, &length);

            if (bits == 0) {
                fprintf(stderr, "--give: cannot read \"%s\" (equipment, items, stats, repair, restore or all)\n", p);
                exit(1);
            }
            port_cheat_give(bits);
            if (p[length] == 0) {
                return 1;
            }
            p += length + 1;
        }
    }
    if (strcmp(arg, "--cheat-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    for (p = argv[++*i]; *p != 0;) {
        if (step_count == MAX_STEPS || parse_step(p, &steps[step_count]) != 0) {
            fprintf(stderr, "--cheat-test: cannot read the step at \"%s\" (at most %d steps)\n", p, MAX_STEPS);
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

const char *port_cheat_usage(void) {
    return "cheats (F1 > Cheats; docs/GAMEPLAY.md): this run only, never saved\n"
           "  --invincible      no HP lost and no death\n"
           "  --enemies-ignore  creatures never notice the player\n"
           "  --give LIST       once in play: equipment, items, stats, repair, restore or all (comma separated)\n"
           "  --cheat-test STEP[,...]  tests: in play, at or after vblank V and in order: V:invincible:0|1,\n"
           "                    V:ignore:0|1, V:give:NAME, V:hp:N, V:hit:DAMAGE:EFFECT, V:hurt:N, V:lift:N,\n"
           "                    V:drain:KIND, V:object:N, V:wound:ENTRY, V:wear, V:log:N, V:report\n";
}

int port_cheat_ask(const char *step) {
    char text[80];

    snprintf(text, sizeof text, "0:%s", step);
    asked_waits = parse_step(text, &asked) == 0;
    return asked_waits ? 0 : -1;
}

int port_cheat_test_take(unsigned int vblank, PortCheatStep *out) {
    if (asked_waits) {
        asked_waits = 0;
        *out = asked;
        return 1;
    }
    if (step_next >= step_count || vblank < steps[step_next].vblank) {
        return 0;
    }
    *out = steps[step_next++];
    return 1;
}
