/*
 * The player's cheats, the host side (port/include/port/cheats.h): the switches, the Give requests, the command line.
 * Host code; game/st_cheats.c does the work.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/host.h>
#include <port/savestate.h>

#define MAX_STEPS 32

/* this run's: never saved */
static int invincible, enemies_ignore, infinite_mp, hud_hidden, hands_hidden, world_frozen;
static int move_speed = PORT_MOVE_SPEED_USUAL, slow_motion = PORT_SLOW_MOTION_OFF;
static PortLandingPlace landing;
static int landing_wanted;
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

static void turn(int *what, int on, const char *name) {
    if (*what != (on != 0)) {
        *what = on != 0;
        port_log("[cheat] %s %s\n", name, *what ? "on" : "off");
    }
}

static int within(int v, int least, int most) {
    return v < least ? least : v > most ? most : v;
}

int port_cheat_invincible(void) {
    return invincible;
}

void port_cheat_set_invincible(int on) {
    turn(&invincible, on, "invincible");
}

int port_cheat_enemies_ignore(void) {
    return enemies_ignore;
}

void port_cheat_set_enemies_ignore(int on) {
    turn(&enemies_ignore, on, "enemies ignore you");
}

int port_cheat_infinite_mp(void) {
    return infinite_mp;
}

void port_cheat_set_infinite_mp(int on) {
    turn(&infinite_mp, on, "infinite MP");
}

int port_cheat_move_speed(void) {
    return move_speed;
}

void port_cheat_set_move_speed(int percent) {
    move_speed = within(percent, PORT_MOVE_SPEED_MIN, PORT_MOVE_SPEED_MAX);
}

/* ---- Filming ---- */

int port_cheat_hud_hidden(void) {
    return hud_hidden;
}

void port_cheat_set_hud_hidden(int on) {
    turn(&hud_hidden, on, "hide HUD");
}

int port_cheat_hands_hidden(void) {
    return hands_hidden;
}

void port_cheat_set_hands_hidden(int on) {
    turn(&hands_hidden, on, "hide hands");
}

int port_cheat_world_frozen(void) {
    return world_frozen;
}

void port_cheat_set_world_frozen(int on) {
    turn(&world_frozen, on, "freeze world");
}

int port_cheat_slow_motion(void) {
    return slow_motion;
}

void port_cheat_set_slow_motion(int percent) {
    slow_motion = within(percent, PORT_SLOW_MOTION_MIN, PORT_SLOW_MOTION_OFF);
    port_set_slow_motion(slow_motion);
}

int port_cheat_film_mode(void) {
    return port_cinematic_enabled() && hud_hidden && invincible && infinite_mp && enemies_ignore;
}

void port_cheat_set_film_mode(int on) {
    port_cinematic_set_enabled(on);
    port_cheat_set_hud_hidden(on);
    port_cheat_set_invincible(on);
    port_cheat_set_infinite_mp(on);
    port_cheat_set_enemies_ignore(on);
}

void port_cheat_land(const PortLandingPlace *at) {
    landing = *at;
    landing_wanted = 1;
}

int port_cheat_land_take(PortLandingPlace *out) {
    if (!landing_wanted) {
        return 0;
    }
    landing_wanted = 0;
    *out = landing;
    return 1;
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
        {"mp", PORT_CHEAT_STEP_MP, 1, 0, 1}, {"freeze", PORT_CHEAT_STEP_FREEZE, 1, 0, 1},
        {"cast", PORT_CHEAT_STEP_CAST, 1, 0, 63},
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

static int percent_of(const char *option, const char *text, int least, int most) {
    char *end;
    long n = strtol(text, &end, 10);

    if (end == text || *end != 0 || n < least || n > most) {
        fprintf(stderr, "%s wants a percentage from %d to %d, not \"%s\"\n", option, least, most, text);
        exit(1);
    }
    return (int)n;
}

int port_cheat_parse_option(int argc, char **argv, int *i) {
    static const struct {
        const char *option;
        void (*set)(int on);
    } switches[] = {
        {"--invincible", port_cheat_set_invincible}, {"--enemies-ignore", port_cheat_set_enemies_ignore},
        {"--infinite-mp", port_cheat_set_infinite_mp}, {"--hide-hud", port_cheat_set_hud_hidden},
        {"--hide-hands", port_cheat_set_hands_hidden}, {"--freeze-world", port_cheat_set_world_frozen},
        {"--film-mode", port_cheat_set_film_mode},
    };
    static const struct {
        const char *option;
        void (*set)(int percent);
        int least, most;
    } percents[] = {
        {"--move-speed", port_cheat_set_move_speed, PORT_MOVE_SPEED_MIN, PORT_MOVE_SPEED_MAX},
        {"--slow-motion", port_cheat_set_slow_motion, PORT_SLOW_MOTION_MIN, PORT_SLOW_MOTION_OFF},
    };
    const char *arg = argv[*i];
    const char *p;
    size_t k;

    for (k = 0; k < sizeof switches / sizeof switches[0]; k++) {
        if (strcmp(arg, switches[k].option) == 0) {
            switches[k].set(1);
            return 1;
        }
    }
    for (k = 0; k < sizeof percents / sizeof percents[0]; k++) {
        if (strcmp(arg, percents[k].option) == 0 && *i + 1 < argc) {
            percents[k].set(percent_of(arg, argv[++*i], percents[k].least, percents[k].most));
            return 1;
        }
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
           "  --infinite-mp     magic costs nothing\n"
           "  --move-speed N    the player's walk, 25..200 percent\n"
           "  --film-mode       the cinematic camera, no HUD, invincible, infinite MP, enemies ignore you\n"
           "  --hide-hud        no gauges, icons, minimap or notices in the picture\n"
           "  --hide-hands      no hands, weapons or shield in the picture\n"
           "  --freeze-world    creatures, objects, items and shots hold still\n"
           "  --slow-motion N   the game at 25..100 percent of its speed setting\n"
           "  --give LIST       once in play: equipment, items, stats, repair, restore or all (comma separated)\n"
           "  --cheat-test STEP[,...]  tests: in play, at or after vblank V and in order: V:invincible:0|1,\n"
           "                    V:ignore:0|1, V:mp:0|1, V:freeze:0|1, V:cast:MAGIC, V:give:NAME, V:hp:N, V:hit:DAMAGE:EFFECT, V:hurt:N, V:lift:N,\n"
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
