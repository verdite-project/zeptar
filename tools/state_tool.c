/*
 * st_state_tool: looks into save state files (port/platform/state_file.h, docs/SAVE_STATES.md).
 *
 *   st_state_tool info FILE...        the header and the parts with their sizes
 *   st_state_tool same A B            exit 0 when the two states hold the same game: every part the same
 *                                     but the game's stack, whose bytes below and between the live
 *                                     frames hold what library calls left there (docs/SAVE_STATES.md)
 *   st_state_tool diff A B [MAX]      the parts that differ, with their first differing offsets
 *                                     (at most MAX lines each, default 8); exit 0 when none differ
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../port/platform/state_file.h"

typedef struct {
    char name[STATE_SECTION_NAME + 1];
    const uint8_t *data;
    uint64_t size;
} Section;

static int sections(const uint8_t *body, uint64_t size, Section *out, int max) {
    uint64_t at = 0;
    int n = 0;

    while (at + STATE_SECTION_NAME + 8 <= size && n < max) {
        uint64_t len;

        memset(out[n].name, 0, sizeof(out[n].name));
        memcpy(out[n].name, body + at, STATE_SECTION_NAME);
        memcpy(&len, body + at + STATE_SECTION_NAME, 8);
        at += STATE_SECTION_NAME + 8;
        if (len > size - at) {
            fprintf(stderr, "part %s runs past the end\n", out[n].name);
            return -1;
        }
        out[n].data = body + at;
        out[n].size = len;
        at += len;
        n++;
    }
    return n;
}

static uint8_t *load(const char *path, StateHeader *h) {
    uint8_t *body;
    const char *why = state_read_file(path, h, &body);

    if (why != NULL) {
        fprintf(stderr, "%s: %s\n", path, why);
        exit(2);
    }
    return body;
}

static void info(const char *path) {
    StateHeader h;
    uint8_t *body = load(path, &h);
    Section s[256];
    int n = sections(body, h.body_size, s, 256), i;
    time_t t = (time_t)h.time;
    char when[64];

    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime(&t));
    printf("%s\n  build %016llx, written %s, vblank %u, frame %u, program %d, area %d\n  body %.1f MB, hash %016llx\n",
        path, (unsigned long long)h.build_id, when, h.vblank, h.frames, h.program, h.area,
        (double)h.body_size / 1048576.0, (unsigned long long)h.body_hash);
    for (i = 0; i < n; i++) {
        printf("  %-16s %10llu bytes\n", s[i].name, (unsigned long long)s[i].size);
    }
    free(body);
}

int main(int argc, char **argv) {
    if (argc >= 3 && strcmp(argv[1], "info") == 0) {
        int i;

        for (i = 2; i < argc; i++) {
            info(argv[i]);
        }
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "same") == 0) {
        StateHeader ha, hb;
        uint8_t *a = load(argv[2], &ha), *b = load(argv[3], &hb);
        Section sa[256], sb[256];
        int na = sections(a, ha.body_size, sa, 256), nb = sections(b, hb.body_size, sb, 256);
        uint64_t game_a = STATE_HASH_SEED, game_b = STATE_HASH_SEED, stack_bytes = 0;
        int i, same = na == nb;

        for (i = 0; same && i < na; i++) {
            if (strcmp(sa[i].name, sb[i].name) != 0) {
                same = 0;
            } else if (strcmp(sa[i].name, "amap") == 0) {
                /* the automap's fog: the host's, not the game's (a run with the map and one without hold the same
                 * game, docs/AUTOMAP.md) */
            } else if (sa[i].size != sb[i].size) {
                same = 0;
            } else if (strcmp(sa[i].name, "stack") == 0) {
                uint64_t k;

                for (k = 0; k < sa[i].size; k++) {
                    stack_bytes += sa[i].data[k] != sb[i].data[k];
                }
            } else {
                game_a = state_hash(game_a, sa[i].data, sa[i].size);
                game_b = state_hash(game_b, sb[i].data, sb[i].size);
            }
        }
        same = same && game_a == game_b;
        printf("%016llx %s\n%016llx %s\n%s (stack: %llu bytes differ)\n", (unsigned long long)game_a, argv[2],
            (unsigned long long)game_b, argv[3], same ? "same" : "DIFFERENT", (unsigned long long)stack_bytes);
        free(a);
        free(b);
        return same ? 0 : 1;
    }
    if ((argc == 4 || argc == 5) && strcmp(argv[1], "diff") == 0) {
        StateHeader ha, hb;
        uint8_t *a = load(argv[2], &ha), *b = load(argv[3], &hb);
        Section sa[256], sb[256];
        int na = sections(a, ha.body_size, sa, 256), nb = sections(b, hb.body_size, sb, 256);
        int max = argc == 5 ? atoi(argv[4]) : 8;
        int i, differ = 0;

        if (ha.build_id != hb.build_id) {
            printf("builds differ: %016llx %016llx\n", (unsigned long long)ha.build_id, (unsigned long long)hb.build_id);
        }
        if (na != nb) {
            printf("part counts differ: %d %d\n", na, nb);
            return 1;
        }
        for (i = 0; i < na; i++) {
            uint64_t k, count = 0;
            int shown = 0;

            if (strcmp(sa[i].name, sb[i].name) != 0 || sa[i].size != sb[i].size) {
                printf("part %d: %s (%llu) vs %s (%llu)\n", i, sa[i].name, (unsigned long long)sa[i].size, sb[i].name,
                    (unsigned long long)sb[i].size);
                differ = 1;
                continue;
            }
            for (k = 0; k < sa[i].size; k++) {
                if (sa[i].data[k] != sb[i].data[k]) {
                    if (shown < max) {
                        uint64_t end = k;

                        while (end < sa[i].size && sa[i].data[end] != sb[i].data[end] && end - k < 4096) {
                            end++;
                        }
                        printf("  %-16s +0x%llx: %llu bytes, %02x.. vs %02x..\n", sa[i].name, (unsigned long long)k,
                            (unsigned long long)(end - k), sa[i].data[k], sb[i].data[k]);
                        shown++;
                    }
                    count++;
                }
            }
            if (count > 0) {
                printf("%-16s %llu of %llu bytes differ\n", sa[i].name, (unsigned long long)count, (unsigned long long)sa[i].size);
                differ = 1;
            }
        }
        free(a);
        free(b);
        return differ;
    }
    fprintf(stderr, "usage: st_state_tool info FILE... | same A B | diff A B [MAX]\n");
    return 2;
}
