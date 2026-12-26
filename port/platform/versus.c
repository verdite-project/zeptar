/*
 * Versus mode's opponent, the host's side (port/include/port/versus.h, docs/VERSUS.md): the setting, remembered in the
 * settings file, and --versus-demo, which has the computer play both fighters (tests, and comparing the creatures).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/savestate.h>
#include <port/disc.h>
#include <port/versus.h>

#include "../render/render.h"

extern int port_program_current; /* game/st_overlay.c: the running program */
#define VERSUS_PROGRAM 5

static int idle; /* --versus-idle: the computer presses nothing */
static int demo; /* --versus-demo: the level fighter 0 is played at (0: by the player) */

int port_versus_opponent(void) {
    return render_settings.versus_opponent;
}

int port_versus_idle(void) {
    return idle;
}

int port_versus_time(void) {
    return render_settings.versus_time;
}

int port_versus_damage(int n) {
    return render_settings.versus_damage[n != 0];
}

int port_versus_2d(void) {
    return render_settings.versus_2d;
}

int port_versus_balance(void) {
    return render_settings.versus_balance;
}

int port_versus_instant(void) {
    return render_settings.fast_menu_loads > 0;
}

/* what the drive's callbacks would bring over some vblanks, at once. The drive is stopped, as the game's read leaves it */
int port_take_over_vs_cd_read_member(int *result, const void *pos, int start, int sectors, void *buf) {
    static unsigned char raw[2340];
    const unsigned char *bcd = pos; /* a CdlLOC */
    unsigned int lba;
    int i;

    if (!port_versus_instant()) {
        return 0;
    }
#define BCD(b) (((b) >> 4) * 10u + ((b) & 15u))
    lba = (BCD(bcd[0]) * 60u + BCD(bcd[1])) * 75u + BCD(bcd[2]) - 150u + (unsigned int)start;
#undef BCD
    for (i = 0; i < sectors; i++) {
        if (port_disc_read_raw(lba + (unsigned int)i, raw) != 0) {
            return 0;
        }
        memcpy((char *)buf + i * 2048, raw + 12, 2048);
    }
    port_cd_read_done();
    *result = sectors;
    return 1;
}

static FILE *league, *league_out;

int port_versus_league(void) {
    return league != NULL;
}

/* a line: the two creatures, the seed, then for each its hit points and percent of damage, and the cap */
int port_versus_league_next(PortVersusFight *f) {
    if (fscanf(league, "%d %d %d %d %d %d %d %d", &f->creature[0], &f->creature[1], &f->seed, &f->hp[0], &f->damage[0],
            &f->hp[1], &f->damage[1], &f->cap) != 8) {
        fclose(league_out);
        exit(0);
    }
    return 1;
}

void port_versus_league_result(const PortVersusFight *f, int winner, int how, int vblanks, int left_1p, int left_2p,
    int most_1p, int most_2p) {
    fprintf(league_out, "%d %d %d %d %c %d %d %d %d %d\n", f->creature[0], f->creature[1], f->seed, winner, how, vblanks,
        left_1p, left_2p, most_1p, most_2p);
}

/* the controls window and the prompts: a screen says it is there at each of its passes; a load stops them for a while */
#define SCREEN_VBLANKS 12
static int screen_now, screen_page, screen_count;
static unsigned int screen_vblank;
static PortVersusMoves screen_moves[2];

void port_versus_screen(int screen, int page, const PortVersusMoves *moves, int count) {
    int i;

    if (page != screen_page && page != 0 && screen_page != 0) {
        port_log("[versus] the controls window turns to page %d (vblank %u)\n", page, port_vblank_count);
    } else if (page != screen_page) {
        port_log("[versus] the controls window %s (vblank %u)\n", page ? "opens" : "closes", port_vblank_count);
        for (i = 0; page && i < count; i++) {
            const int *d = moves[i].damage;

            /* (of what it does not have -1, as without an opponent) */
            port_log("[versus]   creature %d: attack %d%%, %d%%, %d%%, special %d%%, %d%%, %d%%\n", moves[i].creature,
                d[0], d[1], d[2], d[3], d[4], d[5]);
        }
    }
    screen_now = screen;
    screen_page = page;
    screen_count = count;
    screen_vblank = port_vblank_count;
    for (i = 0; i < count && i < 2; i++) {
        screen_moves[i] = moves[i];
    }
}

int port_versus_screen_now(int *page, const PortVersusMoves **moves, int *count) {
    if (port_program_current != VERSUS_PROGRAM || port_vblank_count - screen_vblank > SCREEN_VBLANKS) {
        return PORT_VERSUS_SCREEN_NONE;
    }
    *page = screen_page;
    *moves = screen_moves;
    *count = screen_count;
    return screen_now;
}

static void remember(void *arg) {
    char text[2] = { (char)('0' + *(int *)arg), 0 };

    if (render_set_option("versus_opponent", text) == 0) {
        render_settings_save();
    }
}

void port_versus_set_opponent(int opponent) {
    if (opponent == render_settings.versus_opponent || opponent < 0 || opponent >= PORT_VERSUS_OPPONENTS) {
        return;
    }
    port_fiber_call_host(remember, &opponent);
    port_log("[versus] opponent %d\n", opponent);
}

int port_versus_cpu(int n) {
    return n == 0 ? demo : render_settings.versus_opponent;
}

void port_versus_round_over(int ended, int decided, int creature_1p, int hp_1p, int creature_2p, int hp_2p) {
    port_log("[versus] vblank %u: %s%s, creature %d (hp %d) against %d (hp %d)\n", port_vblank_count,
        decided == 8 ? "1P wins" : decided == 9 ? "2P wins" : "a draw",
        ended == 5 ? " as the time is up" : ended == 6 || ended == 7 ? " by a ring out" : "",
        creature_1p, hp_1p, creature_2p, hp_2p);
}

int port_versus_parse_option(int argc, char **argv, int *i) {
    if (strcmp(argv[*i], "--versus-league") == 0 && *i + 2 < argc) {
        league = fopen(argv[++*i], "r");
        league_out = fopen(argv[++*i], "w");
        if (league == NULL || league_out == NULL) {
            fprintf(stderr, "--versus-league wants a list of fights and a file for the results\n");
            exit(1);
        }
        return 1;
    }
    if (strcmp(argv[*i], "--versus-idle") == 0) {
        idle = 1;
        return 1;
    }
    if (strcmp(argv[*i], "--versus-demo") == 0 && *i + 1 < argc) {
        demo = atoi(argv[++*i]);
        demo = demo < 0 ? 0 : demo >= PORT_VERSUS_OPPONENTS ? PORT_VERSUS_OPPONENTS - 1 : demo;
        return 1;
    }
    return 0;
}

const char *port_versus_usage(void) {
    return "versus mode (docs/VERSUS.md; the opponent also on its setup page):\n"
           "  --versus-opponent N  who player 1 fights: 0 a second player, 1 the computer (easy), 2 normal (default), 3 hard\n"
           "  --versus-time N   the round's seconds, 10..99 (default 30), 0: no limit\n"
           "  --versus-damage-1p N, --versus-damage-2p N  the damage that player does, 10..400 percent (default 100)\n"
           "  --versus-2d 0|1   2D controls: the fighters face each other; to and from the opponent, and around it\n"
           "  --versus-demo N   the computer plays player 1's fighter too, at level N (1..3; tests)\n"
           "  --versus-idle     the computer's fighters stand still (tests)\n"
           "  --versus-league IN OUT  a match's first round plays the fights listed in IN without a picture\n"
           "                    (tools/versus_balance.py)\n"
           "  --versus-prompts 0|1  what the buttons do, along the bottom of its menus\n"
           "  --versus-balance 0|1  the creatures' hit points and damage evened out\n";
}
