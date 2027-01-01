/*
 * The program's entry: the options, the host buffers, the disc, then the
 * program state machine that stands in for PSX.EXE (game/st_programs.c).
 * The platform layer (port/platform) opens the window, or none with --headless.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <limits.h>
#include <libgen.h> /* dirname, basename */
#endif

#include <port/area_export.h>
#include <port/mods.h>
#include <port/plugins.h>
#include <port/scripts.h>
#include <port/script_hooks.h>
#include <port/asan.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/disc.h>
#include <port/disc_check.h>
#include <port/disc_fixes.h>
#include <port/disc_release.h>
#include <port/ui_text.h>
#include <port/voice_disc.h>
#include <port/gameplay.h>
#include <port/cheats.h>
#include <port/fuzz.h>
#include <port/duel_test.h>
#include <port/fx_test.h>
#include <port/stats.h>
#include <port/versus.h>
#include <port/host.h>
#include <port/images.h>
#include <port/memory.h>
#include <port/automap.h>
#include <port/menu.h>
#include <port/names.h>
#include <port/platform.h>
#include <port/programs.h>
#include <port/replay.h>
#include "disc_ahead.h"
#include "keys.h"
#include "data_dir.h"
#include "save_slots.h"
#include "setup_preview_child.h"
#include "saves.h"
#include <port/savestate.h>
#include "../render/render.h"
#include <audio.h>

int port_quick_parse_option(int argc, char **argv, int *i); /* port/platform/quicksave.c */
const char *port_quick_usage(void);
int port_report_parse_option(int argc, char **argv, int *i); /* port/report/problem_report.cpp */
const char *port_report_usage(void);

#ifdef PORT_STATE_COMPARE
#include <port/draw_census.h>
int port_input_load(const char *path);
int port_timing_load(const char *path);
#endif

static void usage(void) {
    fprintf(stderr,
        "usage: zeptar --disc <Shadow Tower (USA).cue|.bin|.iso> [options]\n"
        "  --voices-from FILE|none  undub: the voices of this disc (.cue or .bin), the other release's, with the text\n"
        "                    of --disc (docs/DISCS.md). Default: the one chosen in the launcher, when the disc is\n"
        "                    the remembered one too\n"
        "  --frames N        stop after N main-loop frames (default 0: run on)\n"
        "  --max-vblanks N   stop with exit code 2 if N vblanks pass first (default 0: never)\n"
        "  -v, --verbose     log each SDK stub's first call and the images\n"
        "  --rand-seed N     the BIOS rand() seed at start (default 1)\n"
        "  --card FILE|none  the memory card in slot 1: a raw 128 KiB image (PCSX-Redux .mcd),\n"
        "                    created formatted when missing, written as the game saves. Default\n"
        "                    with a window: card1.mcd in the data folder (beside settings.ini);\n"
        "                    headless: none. none: no card in slot 1 (nor in slot 2 without --card2)\n"
        "  --card2 FILE|none the memory card in slot 2, as --card. Default with a window: card2.mcd\n"
        "                    in the data folder; headless: none. none: no card in slot 2\n"
        "  --start PROGRAM   the first program: str (default), title, optxt, st, end or vs\n"
        "  --until-program P exit 0 when program P (str, title, optxt, st, end, vs) starts\n"
        "  --skip-frontend   skip STR, TITLE (as a new game), OPTXT and END, as M0 did\n"
        "  --headless        no window and no real-time pacing (tests; implied by the comparison)\n"
        "  --dump-frames DIR write each frame shown as DIR/frame_NNNNNN.png (the display area)\n"
        "  --dump-every N    only every Nth frame shown (default 1)\n"
        "  --area-export AREA|list:DIR  write an area's lists and models for the editor (docs/AREA_FILES.md), then exit\n"
        "  --dump-names FILE write the game's area, world, creature and item names (decoded from\n"
        "                    the disc's STAT.T) to FILE as text, then exit without running the game\n"
#ifdef PORT_STATE_COMPARE
        "comparison with the retail game (tools/state-compare; built with ST_STATE_COMPARE):\n"
        "  --input FILE      replay pad 1 from a PCSX-Redux drive script\n"
        "  --input-sync F    the script frame of the first main-loop frame (one per ST.EXE session: F1,F2)\n"
        "  --input-st S      sync instead at ST.EXE's start, script frame S (one per session: S1,S2)\n"
        "  --input-delay D   shift the replay by D vblanks (default 0)\n"
        "  --poke LIST       write watched bytes at script frames: F:GROUP:ENTITY:OFFSET:VALUE,...\n"
        "  --state-out FILE  write each main-loop frame's state hashes\n"
        "  --state-full A:B  also write every watched value of frames A..B to FILE.full\n"
        "  --timing FILE     replay the PS1's vblank timing from a PCSX-Redux trace\n"
        "  --timing-log      log each replayed timing event (twice: also each main-loop stage)\n"
        "  --input-fe F      the script frame of each front-end program run's first frame (F1,F2,...)\n"
        "  --fe-state-out P  write each front-end frame's state to P_<run>_<program>.txt\n"
        "  --movie-dump P    write each MDEC transfer's hash to P.txt, the first ones' pixels to P.bin\n"
        "  --vram-out DIR    write the whole VRAM (raw, 1 MiB) at captured frames: DIR/vram_NNNNNN.bin\n"
        "  --vram-every N    every Nth captured frame (default 10; tools/frame-compare)\n"
        "  --vram-at-vblank  write it at the vblank after the frame's capture\n"
        "  --fe-vram-out DIR write the whole VRAM at front-end frames: DIR/fe_<run>_<program>_NNNNNN.bin\n"
        "  --fe-vram-every N every Nth front-end frame (default 10; frontend_compare.py)\n"
        "  --vram-frames F   write the whole VRAM at script frames F1,F2,...\n"
        "  --vram-frames-out DIR  into DIR/at_NNNNNN.bin (frontend_compare.py)\n"
#endif
        "The disc may also be given as the ST_DISC environment variable. Without either, the disc last\n"
        "accepted by --check-disc is played (disc.txt in the data folder).\n"
        "For the launcher (docs/LAUNCHER.md), each printing \"@key value\" lines and exiting:\n"
        "  --data-status     the data folder and the remembered disc, and whether it is still the game's\n"
        "  --check-disc PATH is PATH the game's disc (Shadow Tower, SLUS-00863 or SLPS-01420); if so, remember it\n"
        "  --check-voice-disc PATH  is PATH another release than the remembered disc; if so, remember it for its voices\n"
        "  --forget-voice-disc  the disc's own voices again\n");
    fputs(audio_usage(), stderr);
    fputs(port_mods_usage(), stderr);
    fputs("  --invincible      the player is not hurt (a fall still kills): for looking at an area from the editor\n", stderr);
    fputs(port_state_usage(), stderr);
    fputs(port_quick_usage(), stderr);
    fputs(port_save_slot_usage(), stderr);
    fputs(port_saves_usage(), stderr);
    fputs(port_versus_usage(), stderr);
    fputs(port_auto_key_usage(), stderr);
    fputs(port_cheat_usage(), stderr);
    fputs(port_cinematic_usage(), stderr);
    fputs(port_stats_usage(), stderr);
    fputs(port_fx_usage(), stderr);
    fputs(port_duel_usage(), stderr);
    fputs(port_keys_usage(), stderr);
    fputs(port_disc_ahead_usage(), stderr);
    fputs(port_controls_usage(), stderr);
    fputs(port_fuzz_usage(), stderr);
    fputs(render_usage(), stderr);
    fputs(menu_usage(), stderr);
    fputs(port_report_usage(), stderr);
    fputs(port_automap_usage(), stderr);
}

/* `path` made absolute, its links resolved (as far as it exists: a card image not made yet is its folder's
 * resolved path and its name), in out; "" when it cannot be */
static void card_full_path(const char *path, char *out, size_t size) {
#ifdef _WIN32
    if (_fullpath(out, path, size) == NULL) {
        out[0] = '\0';
    }
#else
    char buf[PATH_MAX], dir[PATH_MAX], name[PATH_MAX], resolved[PATH_MAX];

    out[0] = '\0';
    if (realpath(path, resolved) == NULL) {
        snprintf(dir, sizeof dir, "%s", path);
        snprintf(name, sizeof name, "%s", path);
        if (realpath(dirname(dir), buf) == NULL) {
            return;
        }
        snprintf(resolved, sizeof resolved, "%s/%s", buf, basename(name));
    }
    snprintf(out, size, "%s", resolved);
#endif
}

/* 1 when the two card images are one file. Each slot keeps its own copy of its card and writes back only the
 * frames it changes, so two slots on one file would write over each other's directory */
static int card_same_file(const char *a, const char *b) {
    char fa[4096], fb[4096];

    if (strcmp(a, b) == 0) {
        return 1;
    }
    card_full_path(a, fa, sizeof fa);
    card_full_path(b, fb, sizeof fb);
#ifdef _WIN32
    return fa[0] != '\0' && _stricmp(fa, fb) == 0;
#else
    return fa[0] != '\0' && strcmp(fa, fb) == 0;
#endif
}

/* The --card and --card2 images (port/include/port/host.h). Each write opens, writes and closes the file, so it
 * always holds the card as the game left it. */
int port_card_file_read(int slot, unsigned char *image, unsigned int size) {
    const char *path = port_options.card_paths[slot];
    FILE *f = fopen(path, "rb");
    size_t n;
    int extra;

    if (f == NULL) {
        return 0;
    }
    n = fread(image, 1, size, f);
    extra = fgetc(f);
    fclose(f);
    if (n != size || extra != EOF) {
        fprintf(stderr, "[card] %s: not a raw %u-byte memory card image\n", path, size);
        return -1;
    }
    return 1;
}

int port_card_file_write(int slot, unsigned int offset, const unsigned char *data, unsigned int size) {
    const char *path = port_options.card_paths[slot];
    FILE *f = fopen(path, "r+b");
    int ok;

    if (f == NULL && offset == 0) {
        f = fopen(path, "wb"); /* a new image: card.c writes all of it */
    }
    if (f == NULL) {
        fprintf(stderr, "[card] %s: cannot open for writing\n", path);
        return -1;
    }
    ok = fseek(f, (long)offset, SEEK_SET) == 0 && fwrite(data, 1, size, f) == size && fflush(f) == 0;
    if (fclose(f) != 0) {
        ok = 0;
    }
    if (!ok) {
        fprintf(stderr, "[card] %s: write failed\n", path);
        return -1;
    }
    return 0;
}

void port_state_check_options(void);

/* ---- The launcher's commands (docs/LAUNCHER.md, "The game's commands") ----------------------------------------
 * Each prints facts as "@key value" lines on stdout, among the game's other output, and exits: 0 when done. A value
 * keeps to one line (a newline travels as "\\n", a backslash as "\\\\"). */
static void report_line(const char *key, const char *value) {
    printf("@%s ", key);
    for (; value != NULL && *value != '\0'; value++) {
        if (*value == '\\') {
            fputs("\\\\", stdout);
        } else if (*value == '\n') {
            fputs("\\n", stdout);
        } else if (*value != '\r') {
            putchar(*value);
        }
    }
    putchar('\n');
    fflush(stdout);
}

/* `path` made absolute, so the remembered disc means the same from any working folder */
static void absolute_path(const char *path, char *out, size_t size) {
#ifdef _WIN32
    if (_fullpath(out, path, size) == NULL) {
        snprintf(out, size, "%s", path);
    }
#else
    char full[PATH_MAX];
    const char *from = realpath(path, full) != NULL ? full : path;
    size_t length = strlen(from);

    if (length >= size) {
        length = size - 1; /* (cut short: the check then finds no such file) */
    }
    memcpy(out, from, length);
    out[length] = '\0';
#endif
}

/* The remembered voice disc and whether it still is one for the open disc (docs/LAUNCHER.md) */
static void report_voice_disc(void) {
    char disc[1100], why[512];

    if (port_voice_disc_remembered(disc, sizeof disc) != 0) {
        return;
    }
    report_line("voice-disc", disc);
    port_disc_release_read();
    if (port_voice_disc_open(disc, why, sizeof why) != 0) {
        report_line("voice-disc-error", why);
    }
    port_voice_disc_close();
}

/* --data-status: the data folder, the remembered disc and whether it still is the game's, the menus' language */
static int command_data_status(void) {
    char folder[1100], disc[1100], why[512], settings[1200];
    int language_known;

    port_data_folder(folder, sizeof folder, NULL, 1);
    report_line("user-folder", folder);
    snprintf(settings, sizeof settings, "%s/settings.ini", folder);
    port_menu_language_read(settings);
    language_known = strcmp(port_menu_language_setting(), "auto") != 0;
    if (port_disc_remembered(disc, sizeof disc) == 0) {
        report_line("disc", disc);
        if (port_disc_check(disc, why, sizeof why) == 0) {
            report_line("disc-ok", "");
            port_disc_release_read();
            report_line("disc-language", port_disc_release()->language == PORT_LANGUAGE_JAPANESE ? "ja" : "en");
            language_known = 1;
        } else {
            report_line("disc-error", why);
        }
        report_voice_disc();
    }
    if (language_known) { /* (else the launcher asks the system) */
        report_line("menu-language", port_menu_language() == PORT_LANGUAGE_JAPANESE ? "ja" : "en");
    }
    report_line("done", "");
    return 0;
}

/* --check-disc PATH: is it the game's disc; if so it is remembered for the next start */
static int command_check_disc(const char *path) {
    char full[1100], why[512];

    absolute_path(path, full, sizeof full);
    report_line("progress", "0.5 Checking the disc");
    if (port_disc_check(full, why, sizeof why) != 0) {
        report_line("error", why);
        return 1;
    }
    if (port_disc_remember(full) != 0) {
        report_line("error", "The disc is the right one, but Zeptar's data folder cannot be written.");
        return 1;
    }
    report_line("disc", full);
    report_line("done", "");
    return 0;
}

/* --check-voice-disc PATH: can its voices be heard with the remembered disc; if so it is remembered for them */
static int command_check_voice_disc(const char *path) {
    char full[1100], disc[1100], why[512];

    absolute_path(path, full, sizeof full);
    report_line("progress", "0.5 Checking the disc");
    if (port_disc_remembered(disc, sizeof disc) != 0) {
        report_line("error", "Choose the game's disc first.");
        return 1;
    }
    if (port_disc_check(disc, why, sizeof why) != 0) {
        report_line("error", why);
        return 1;
    }
    port_disc_release_read();
    if (port_voice_disc_open(full, why, sizeof why) != 0) {
        report_line("error", why);
        return 1;
    }
    port_voice_disc_close();
    if (port_voice_disc_remember(full) != 0) {
        report_line("error", "The disc is the right one, but Zeptar's data folder cannot be written.");
        return 1;
    }
    report_line("voice-disc", full);
    report_line("done", "");
    return 0;
}

/* --forget-voice-disc */
static int command_forget_voice_disc(void) {
    if (port_voice_disc_remember(NULL) != 0) {
        report_line("error", "Zeptar's data folder cannot be written.");
        return 1;
    }
    report_line("done", "");
    return 0;
}

/* The voice disc given, else (`remembered`: the disc is the remembered one) the remembered one, opened; 0 when there is
 * nothing wrong with one given */
static int open_voice_disc(int remembered) {
    static char path[1100];
    char why[512];
    const char *given = port_options.voice_disc;

    if (given == NULL && remembered && port_voice_disc_remembered(path, sizeof path) == 0) {
        if (port_voice_disc_open(path, why, sizeof why) != 0) {
            port_log("[disc] %s: %s The disc's own voices are heard\n", path, why);
        }
        return 0;
    }
    if (given == NULL || strcmp(given, "none") == 0) {
        return 0;
    }
    if (port_voice_disc_open(given, why, sizeof why) != 0) {
        fprintf(stderr, "[disc] --voices-from %s: %s\n", given, why);
        return -1;
    }
    return 0;
}

static void port_programs_run_entry(void) {
    port_programs_run();
}

int main(int argc, char **argv) {
    const char *dump_names = NULL;
    const char *mod_changes = NULL;
    const char *area_export = NULL;
    int disc_remembered = 0;
    int card_given[2] = {0, 0}; /* --card, --card2 was given (a file, or none) */

    if (getenv("ZEPTAR_LAUNCHER") != NULL) {
        /* run by the launcher, which keeps the output in zeptar.log: each line as it is printed, in order with
         * stderr's, and none lost when the game dies (the Windows CRT has no line buffering) */
#ifdef _WIN32
        setvbuf(stdout, NULL, _IONBF, 0);
#else
        setvbuf(stdout, NULL, _IOLBF, 0);
#endif
    }
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--data-status") == 0) {
            return command_data_status();
        }
        if (strcmp(argv[i], "--check-disc") == 0 && i + 1 < argc) {
            return command_check_disc(argv[i + 1]);
        }
        if (strcmp(argv[i], "--check-voice-disc") == 0 && i + 1 < argc) {
            return command_check_voice_disc(argv[i + 1]);
        }
        if (strcmp(argv[i], "--forget-voice-disc") == 0) {
            return command_forget_voice_disc();
        }
    }
    if (argc == 3 && strcmp(argv[1], PORT_SETUP_PREVIEW_CHILD) == 0) {
        return port_setup_preview_run(argv[2], port_programs_run_entry);
    }
    audio_scan_args(argc, argv); /* --headless (port/platform) also means no audio device */
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "--disc") == 0 && i + 1 < argc) {
            port_options.disc = argv[++i];
        } else if (strcmp(arg, "--voices-from") == 0 && i + 1 < argc) {
            port_options.voice_disc = argv[++i];
        } else if (strcmp(arg, "--frames") == 0 && i + 1 < argc) {
            port_options.frames = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--max-vblanks") == 0 && i + 1 < argc) {
            port_options.max_vblanks = (int)strtol(argv[++i], NULL, 10);
#ifdef PORT_STATE_COMPARE
        } else if (strcmp(arg, "--input") == 0 && i + 1 < argc) {
            port_options.input = argv[++i];
        } else if (strcmp(arg, "--input-sync") == 0 && i + 1 < argc) {
            port_options.input_sync_list = argv[++i];
            port_options.input_sync = (int)strtol(port_options.input_sync_list, NULL, 10);
        } else if (strcmp(arg, "--input-st") == 0 && i + 1 < argc) {
            port_options.input_st_list = argv[++i];
        } else if (strcmp(arg, "--poke") == 0 && i + 1 < argc) {
            port_options.poke_list = argv[++i];
        } else if (strcmp(arg, "--input-delay") == 0 && i + 1 < argc) {
            port_options.input_delay = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--state-out") == 0 && i + 1 < argc) {
            port_options.state_out = argv[++i];
        } else if (strcmp(arg, "--state-full") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d:%d", &port_options.state_full_from, &port_options.state_full_to) != 2) {
                usage();
                return 1;
            }
        } else if (strcmp(arg, "--timing") == 0 && i + 1 < argc) {
            port_options.timing = argv[++i];
        } else if (strcmp(arg, "--timing-log") == 0) {
            port_options.timing_log++; /* twice: also each main-loop stage */
        } else if (strcmp(arg, "--input-fe") == 0 && i + 1 < argc) {
            port_options.input_fe_list = argv[++i];
        } else if (strcmp(arg, "--fe-state-out") == 0 && i + 1 < argc) {
            port_options.fe_state_out = argv[++i];
        } else if (strcmp(arg, "--movie-dump") == 0 && i + 1 < argc) {
            port_options.movie_dump = argv[++i];
        } else if (strcmp(arg, "--vram-out") == 0 && i + 1 < argc) {
            port_options.vram_out = argv[++i];
        } else if (strcmp(arg, "--vram-every") == 0 && i + 1 < argc) {
            port_options.vram_every = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--vram-at-vblank") == 0) {
            port_options.vram_at_vblank = 1;
        } else if (strcmp(arg, "--fe-vram-out") == 0 && i + 1 < argc) {
            port_options.fe_vram_out = argv[++i];
        } else if (strcmp(arg, "--fe-vram-every") == 0 && i + 1 < argc) {
            port_options.fe_vram_every = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--vram-frames") == 0 && i + 1 < argc) {
            port_options.vram_frames = argv[++i];
        } else if (strcmp(arg, "--vram-frames-out") == 0 && i + 1 < argc) {
            port_options.vram_frames_out = argv[++i];
#endif
        } else if (strcmp(arg, "--start") == 0 && i + 1 < argc) {
            port_options.start_program = argv[++i];
        } else if (strcmp(arg, "--until-program") == 0 && i + 1 < argc) {
            port_options.until_program = argv[++i];
        } else if (strcmp(arg, "--skip-frontend") == 0) {
            port_options.skip_frontend = 1;
        } else if (strcmp(arg, "--headless") == 0) {
            port_options.headless = 1;
        } else if (strcmp(arg, "--frame-log") == 0 && i + 1 < argc) {
            port_options.frame_log = argv[++i];
        } else if (strcmp(arg, "--dump-frames") == 0 && i + 1 < argc) {
            port_options.dump_frames = argv[++i];
        } else if (strcmp(arg, "--dump-every") == 0 && i + 1 < argc) {
            port_options.dump_every = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--area-export") == 0 && i + 1 < argc) {
            area_export = argv[++i];
        } else if (strcmp(arg, "--mod-changes") == 0 && i + 1 < argc) {
            mod_changes = argv[++i];
        } else if (strcmp(arg, "--dump-names") == 0 && i + 1 < argc) {
            dump_names = argv[++i];
        } else if (strcmp(arg, "--card") == 0 && i + 1 < argc) {
            port_options.card_paths[0] = argv[++i];
            card_given[0] = 1;
        } else if (strcmp(arg, "--card2") == 0 && i + 1 < argc) {
            port_options.card_paths[1] = argv[++i];
            card_given[1] = 1;
        } else if (strcmp(arg, "--rand-seed") == 0 && i + 1 < argc) {
            port_options.has_rand_seed = 1;
            port_options.rand_seed = (unsigned int)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0) {
            port_options.verbose++;
        } else if (port_disc_ahead_parse_option(argc, argv, &i)) {
            /* port/platform/disc_ahead.c: --disc-ahead, --disc-log, --slow-disc */
        } else if (render_parse_option(argc, argv, &i)) {
            /* port/render: --renderer, --render-compare, --draw-only, ... */
        } else if (port_keys_parse_option(argc, argv, &i)) {
            /* port/platform/keys.c: --press */
        } else if (port_fuzz_parse_option(argc, argv, &i)) {
            /* port/platform/fuzz.c: --fuzz, --fuzz-replay */
        } else if (port_controls_parse_option(argc, argv, &i)) {
            /* port/platform/controls.c: --kbm-events, --kbm-log, --mouse-* */
        } else if (port_quick_parse_option(argc, argv, &i)) {
            /* port/platform/quicksave.c: --quick-save-at, --quick-load, --teleport */
        } else if (port_save_slot_parse_option(argc, argv, &i)) {
            /* port/platform/save_slots.c: --save-slot */
        } else if (port_saves_parse_option(argc, argv, &i)) {
            /* port/platform/saves.c: --saves, --saves-pick */
        } else if (port_versus_parse_option(argc, argv, &i)) {
            /* port/platform/versus.c: --versus-demo */
        } else if (port_auto_key_parse_option(argc, argv, &i)) {
            /* port/platform/gameplay.c: --auto-key-test */
        } else if (port_cheat_parse_option(argc, argv, &i)) {
            /* port/platform/cheats.c: --invincible, --enemies-ignore, --give, --cheat-test */
        } else if (port_cinematic_parse_option(argc, argv, &i)) {
            /* port/platform/cinematic.c: --cinematic-camera, --cinematic-test */
        } else if (port_duel_parse_option(argc, argv, &i)) {
            /* port/platform/duel_test.c: --duel-test */
        } else if (port_fx_parse_option(argc, argv, &i)) {
            /* port/platform/fx_test.c: --fx-test */
        } else if (port_stats_parse_option(argc, argv, &i)) {
            /* port/stats/stats_options.c: --stats-test, --stats-log */
        } else if (port_mods_parse_option(argc, argv, &i) || port_scripts_parse_option(argc, argv, &i) ||
                   st_scripts_parse_option(argc, argv, &i)) {
            /* port/mods/mods.cpp: --mods */
        } else if (port_state_parse_option(argc, argv, &i)) {
            /* port/platform/savestate.c: --load-state, --save-state-at, --build-id */
        } else if (audio_parse_option(argc, argv, &i)) {
            /* port/audio: --no-audio, --dump-audio, --spu-trace */
        } else if (menu_parse_option(argc, argv, &i)) {
            /* port/ui/menu.cpp: --ui-open, --ui-shot, --ui-set */
        } else if (port_report_parse_option(argc, argv, &i)) {
            /* port/report/problem_report.cpp: --report-at */
        } else if (port_automap_parse_option(argc, argv, &i)) {
            /* port/automap/automap.c: --automap-dump */
        } else {
            usage();
            return strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0 ? 0 : 1;
        }
    }
    if (port_options.disc == NULL) {
        port_options.disc = getenv("ST_DISC");
    }
    if (port_options.disc == NULL) {
        static char remembered[1100]; /* (the disc --check-disc last accepted: the launcher's) */

        if (port_disc_remembered(remembered, sizeof remembered) == 0) {
            port_options.disc = remembered;
            disc_remembered = 1;
        }
    }
    if (port_options.disc == NULL) {
        usage();
        return 1;
    }

    port_install_crash_handler();
    port_memory_init();
    port_images_init();
#if PORT_ASAN
    port_asan_init(); /* port/platform/asan.c */
#endif
    if (port_disc_open(port_options.disc) != 0) {
        return 1;
    }
    port_disc_release_read();
    port_disc_fixes_start();
    if (mod_changes != NULL) {
        return port_mods_make_changes(mod_changes) == 0 ? 0 : 1;
    }
    if (area_export != NULL) {
        return port_area_export(area_export) == 0 ? 0 : 1;
    }
    if (open_voice_disc(disc_remembered) != 0) {
        return 1;
    }
    port_disc_ahead_start(port_options.headless);
    port_mods_open(port_options.headless); /* (before anything reads the disc's files) */
    /* the names list (port/platform/names.c): read off the disc, no game run */
    if (dump_names != NULL) {
        if (st_names_load() != 0 || st_names_dump(dump_names) != 0) {
            return 1;
        }
        fprintf(stderr, "[names] %s: %d unknown glyph codes\n", dump_names, st_names_unknown_glyphs());
        return st_names_unknown_glyphs() == 0 && st_names_check_tables(NULL, 0) == 0 ? 0 : 1;
    }
#ifdef PORT_STATE_COMPARE
    port_census_init(); /* ST_DRAW_CENSUS (tools/draw-census) */
    if (port_options.input != NULL && port_input_load(port_options.input) != 0) {
        return 1;
    }
    if (port_options.timing != NULL && port_timing_load(port_options.timing) != 0) {
        return 1;
    }
#endif
    if (port_options.has_rand_seed) {
        port_rand_seed(port_options.rand_seed);
    }
    /* a comparison run is a test: never a window */
    if (port_options.input != NULL || port_options.timing != NULL || port_options.state_out != NULL) {
        port_options.headless = 1;
    }
    {
        /* with a window the game has a memory card in each slot by default: card1.mcd and card2.mcd in the data
         * folder, created formatted on first use (port/sdk/card.c). Headless runs (the tests, the comparison) have
         * none unless --card or --card2 is given. --card none empties slot 1, and slot 2 too without --card2 */
        static char default_card[2][1100];
        int none1 = card_given[0] && strcmp(port_options.card_paths[0], "none") == 0;

        for (int slot = 0; slot < 2; slot++) {
            if (card_given[slot] && strcmp(port_options.card_paths[slot], "none") == 0) {
                port_options.card_paths[slot] = NULL;
            } else if (!card_given[slot] && (port_options.headless || (slot == 1 && none1))) {
                port_options.card_paths[slot] = NULL;
            } else if (!card_given[slot]) {
                port_data_folder(default_card[slot], sizeof default_card[slot] - 16, NULL, 1);
                strcat(default_card[slot], slot == 0 ? "/card1.mcd" : "/card2.mcd");
                port_options.card_paths[slot] = default_card[slot];
            }
        }
        if (port_options.card_paths[0] != NULL && port_options.card_paths[1] != NULL &&
            card_same_file(port_options.card_paths[0], port_options.card_paths[1])) {
            fprintf(stderr, "[card] %s is slot 1's card: slot 2 stays empty\n", port_options.card_paths[1]);
            port_options.card_paths[1] = NULL;
        }
    }
    port_saves_cards_given(card_given[0] || card_given[1]); /* (a card given: the game's card screens, not the port's) */
    if (render_options_done() != 0) {
        return 1;
    }
    port_save_slot_options_done(); /* (--save-slot over the settings file's current_slot) */
    port_fuzz_start();
    port_controls_init(); /* (the settings file's [controls] section: after the renderer's options name it) */
    render_settings_print();
    if (platform_init(port_options.headless ? PLATFORM_HEADLESS : 0) != 0) {
        return 1;
    }
    render_platform_ready(); /* (native without a GL context: the oracle is shown) */
    /* SDL's audio subsystem beside the platform's SDL; none headless (--dump-audio still works) */
    if (port_options.headless) {
        audio_no_device();
    }
    audio_init(0);
    port_state_check_options();
    port_plugins_start();
    port_scripts_start(); /* (last: a mod's scripts may ask of anything above) */
    /* the game on its own stack, so that save states can take it (port/platform/savestate.c) */
    port_state_run_game(port_programs_run_entry);
}
