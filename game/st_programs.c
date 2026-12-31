/*
 * The program state machine: PSX.EXE's loop (decomp src/boot/main.c) as host
 * code. PSX.EXE loads program 0 and, each time a program returns, the one whose
 * index the program left in the mailbox's next-program byte:
 *
 *   0 STR.EXE   the boot movies (AGETEC, the logo, OPEN; DEMO on the next run) -> TITLE
 *   1 TITLE.EXE the title menu: new game -> OPTXT, continue -> ST, versus -> VS,
 *               no choice before the timer runs out -> STR
 *   2 OPTXT.EXE the opening text -> ST
 *   3 ST.EXE    the game -> TITLE after a game over, END after the ending
 *   4 END.EXE   the ending movie and the staff roll -> TITLE
 *   5 VS.EXE    versus mode -> TITLE
 *
 * A program's .data and .bss start over on each run, as loading it from disc
 * did (port/platform/images.c). The front-end programs' globals carry the prefix
 * prg_<name>_ (CMakeLists.txt, "The front-end programs").
 *
 * --skip-frontend skips STR, TITLE (as a new game), OPTXT and END as M0 did, so
 * a run without input reaches ST; --start begins at another program than STR
 * (as after loading a save state); --until-program ends the run when a program
 * starts.
 */
#include <kf/lib/types.h>
#include <kf/lib/memory_layout.h>
#include <port/seam.h>
#include <port/host.h>
#include <port/images.h>
#include <port/load_image.h>
#include <port/mod_title.h>
#include <port/programs.h>
#include <port/replay.h>
#include <port/scripts.h>
#include <audio.h>

#include "st_release.h"

enum {
    PROGRAM_STR,
    PROGRAM_TITLE,
    PROGRAM_OPTXT,
    PROGRAM_ST,
    PROGRAM_END,
    PROGRAM_VS,
    PROGRAM_COUNT
};

static const char *const program_names[PROGRAM_COUNT] = {
    "STR.EXE", "TITLE.EXE", "OPTXT.EXE", "ST.EXE", "END.EXE", "VS.EXE",
};
static const char *const program_options[PROGRAM_COUNT] = { "str", "title", "optxt", "st", "end", "vs" };

/* where --skip-frontend leads */
static const u8 program_skip_to[PROGRAM_COUNT] = {
    PROGRAM_TITLE, PROGRAM_OPTXT, PROGRAM_ST, PROGRAM_ST, PROGRAM_TITLE, PROGRAM_TITLE,
};

extern int port_program_current; /* game/st_overlay.c, for save states */
int st_main(void);
int prg_str_main(void);
int prg_title_main(void);
int prg_optxt_main(void);
int prg_end_main(void);
int prg_vs_main(void);
void prg_vs_port_vs_bounds_init(void); /* game/units/vs/rdata_bss_bounds.c */
void port_st_bounds_init(void);
void intro_skip_program(int program); /* port/sdk/intro_skip.h */
void menu_load_reset(void); /* port/sdk/menu_load.h */

typedef struct {
    const char *image;
    int (*main)(void);
} FrontendProgram;

static const FrontendProgram frontend[PROGRAM_COUNT] = {
    [PROGRAM_STR] = { "prg_str", prg_str_main },
    [PROGRAM_TITLE] = { "prg_title", prg_title_main },
    [PROGRAM_OPTXT] = { "prg_optxt", prg_optxt_main },
    [PROGRAM_END] = { "prg_end", prg_end_main },
    [PROGRAM_VS] = { "prg_vs", prg_vs_main },
};

static int program_by_option(const char *name) {
    int i;

    for (i = 0; i < PROGRAM_COUNT; i++) {
        const char *a = name, *b = program_options[i];

        while (*a != '\0' && (*a | 0x20) == *b) {
            a++, b++;
        }
        if (*a == '\0' && *b == '\0') {
            return i;
        }
    }
    port_log("[programs] unknown program %s (str, title, optxt, st, end, vs)\n", name);
    port_exit(1, "unknown program");
}

static void run_st(void) {
    port_log("[programs] running ST.EXE\n");
    port_image_reset("st");
    st_seam_reset();
    port_st_bounds_init();
    st_release_start();
    port_timing_st_start();
    st_main();
    port_timing_st_end();
}

/* what a mod's title.json leaves out */
static int is_left_out(int program) {
    const PortModTitle *title = port_mod_title();

    return (program == PROGRAM_STR && title->skips_logos) || (program == PROGRAM_OPTXT && title->skips_opening) ||
           (program == PROGRAM_END && title->skips_ending);
}

static void run_frontend(int program, int run) {
    port_log("[programs] running %s\n", program_names[program]);
    port_image_reset(frontend[program].image);
    port_frontend_start(program, run);
    if (program == PROGRAM_STR) {
        st_release_boot_movies();
    }
    if (program == PROGRAM_END) {
        st_release_ending();
    }
    if (program == PROGRAM_VS) {
        prg_vs_port_vs_bounds_init();
    }
    audio_trace_pause(1); /* --spu-trace: ST.EXE's LIBSND only, as tools/state-compare's */
    if (program == PROGRAM_TITLE) {
        /* (where TITLE.EXE keeps its picture: decomp src/frontend/title/main.c, load_title_data) */
        port_load_image_instead(320, 0, PORT_TITLE_WIDTH, PORT_TITLE_HEIGHT, port_mod_title()->picture);
        port_mod_title_music_begin();
    }
    frontend[program].main();
    if (program == PROGRAM_TITLE) {
        port_mod_title_music_end();
    }
    audio_trace_pause(0);
    port_frontend_end();
}

_Noreturn void port_programs_run(void) {
    /* PSX.EXE's start: program 0, the mailbox cleared */
    int program = PROGRAM_STR;
    int until = port_options.until_program != NULL ? program_by_option(port_options.until_program) : -1;
    int frontend_runs = 0;

    *NEXT_PROGRAM_BYTE = 0;
    *MAILBOX_BYTE_1 = 0;
    *MAILBOX_BYTE_2 = 0;
    *MAILBOX_BYTE_8 = 0;
    if (port_options.start_program != NULL) {
        program = program_by_option(port_options.start_program);
        if (program == PROGRAM_ST || program == PROGRAM_TITLE) {
            /* as STR.EXE (title) or OPTXT.EXE (st) leave it */
            *MAILBOX_BYTE_1 = 1;
        }
    }
    for (;;) {
        port_program_current = program;
        render_program_changed(); /* (the field of view is ST.EXE's only) */
        menu_load_reset(); /* a menu load in progress belongs to the program before this one (port/sdk/menu_load.c) */
        intro_skip_program(program); /* the boot movies' skip (port/sdk/intro_skip.c) */
        if (program == until) {
            port_log("[programs] %s starts: the run ends here (--until-program)\n", program_names[program]);
            port_exit(0, "program reached");
        }
        if (program == PROGRAM_ST) {
            port_scripts_game_loaded(NULL); /* (a save, if one is chosen, is read after this) */
            run_st();
        } else if (program < PROGRAM_COUNT && is_left_out(program)) {
            port_log("[programs] %s left out by a mod: on to %s\n", program_names[program], program_names[program_skip_to[program]]);
            *MAILBOX_BYTE_1 = 1; /* as they leave it */
            *NEXT_PROGRAM_BYTE = (u8)program_skip_to[program];
        } else if (program < PROGRAM_COUNT && frontend[program].main != NULL && !port_options.skip_frontend) {
            run_frontend(program, frontend_runs++);
        } else {
            int next = program < PROGRAM_COUNT ? program_skip_to[program] : PROGRAM_TITLE;

            port_log("[programs] %s skipped (--skip-frontend): on to %s\n",
                program < PROGRAM_COUNT ? program_names[program] : "?", program_names[next]);
            if (program == PROGRAM_TITLE) {
                *MAILBOX_BYTE_1 = 0; /* a new game, not "continue" */
            }
            *NEXT_PROGRAM_BYTE = (u8)next;
        }
        program = *NEXT_PROGRAM_BYTE;
        port_log("[programs] next program %d\n", program);
    }
}
