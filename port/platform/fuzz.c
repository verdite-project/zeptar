/*
 * The random player (port/include/port/fuzz.h, docs/FUZZING.md). Its lines go through --kbm-events' reader
 * (port/platform/controls_synth.c), whether it makes them now or --fuzz-replay reads them from a file, so a replay does
 * what the run did. After verdite1's fuzzer (its port/platform/fuzz.cpp).
 */
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#endif

#include <SDL3/SDL.h>

#include <port/areas.h>
#include <port/asan.h>
#include <port/cheats.h>
#include <port/controls.h>
#include <port/fuzz.h>
#include <port/host.h>
#include <port/menu.h>
#include <port/overlays.h>
#include <port/platform.h>
#include <port/quicksave.h>
#include <port/run_clock.h>

#include "../render/render.h"
#include "controls_int.h"
#include "keys.h"

#define DEFAULT_TICKS 20000
#define DEFAULT_HANG 120
#define STUCK_TICKS 40000 /* ST.EXE with no main-loop frame for this long: something waits for ever */
#define CHECK_TICKS 16
#define STATUS_TICKS 3600
#define MOST_HELD 4

enum { PROGRAM_ST = 3, PROGRAM_VS = 5 };

/* ---- The run -------------------------------------------------------------------------------------------------- */

static int running;
static int playing; /* --fuzz: the presses are made here (0: a replay) */
static uint64_t seed;
static const char *file_path;
static FILE *file;
static unsigned int ticks, last_tick = DEFAULT_TICKS;
static int requests = 100; /* percent of the usual chance of a `do` line */
static int hang_seconds = DEFAULT_HANG;

int port_fuzz_running(void) {
    return running;
}

unsigned int port_fuzz_ticks(void) {
    return ticks;
}

/* ---- Random numbers (splitmix64), apart from the game's own ---------------------------------------------------- */

static uint64_t random_state;

static unsigned int below(unsigned int bound) {
    uint64_t z = random_state += 0x9E3779B97F4A7C15ull;

    z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ z >> 27) * 0x94D049BB133111EBull;
    return (unsigned int)((z ^ z >> 31) % bound);
}

static unsigned int between(unsigned int least, unsigned int most) {
    return least + below(most - least + 1);
}

#define ANY_OF(list) (list)[below((unsigned int)(sizeof(list) / sizeof(list)[0]))]

/* ---- What it presses ------------------------------------------------------------------------------------------- */

enum { IN_PLAY = 1, IN_MENU = 2, IN_PORT_MENU = 4, IN_FRONT_END = 8, IN_VERSUS = 16, ANYWHERE = 31 };

typedef struct {
    const char *input; /* a line's kind and name: "key W" is held from "key down W" to "key up W" */
    int where;
    int weight;
    int least, most; /* ticks held */
} Press;

/* the default keys and buttons (docs/CONTROLS.md, section 1) */
static const Press presses[] = {
    { "key W", IN_PLAY, 180, 20, 200 },
    { "key S", IN_PLAY, 40, 10, 80 },
    { "key A", IN_PLAY, 30, 10, 80 },
    { "key D", IN_PLAY, 30, 10, 80 },
    { "key Left", IN_PLAY, 60, 6, 60 },
    { "key Right", IN_PLAY, 60, 6, 60 },
    { "key Left Shift", IN_PLAY, 20, 30, 200 },
    { "key PageUp", IN_PLAY, 10, 4, 40 },
    { "key PageDown", IN_PLAY, 10, 4, 40 },
    { "key Home", IN_PLAY, 4, 2, 4 },
    { "key E", IN_PLAY, 120, 2, 8 },
    { "key 1", IN_PLAY, 30, 2, 8 },
    { "key 2", IN_PLAY, 30, 2, 8 },
    { "key R", IN_PLAY, 15, 2, 8 },
    { "key T", IN_PLAY, 15, 2, 8 },
    { "key Q", IN_PLAY, 20, 2, 8 },
    { "key V", IN_PLAY, 4, 2, 8 },
    { "key M", IN_PLAY | IN_PORT_MENU, 10, 2, 4 },
    { "key P", IN_PLAY, 5, 2, 4 },
    { "key Escape", IN_PLAY, 25, 2, 4 },
    { "key Tab", IN_PLAY | IN_PORT_MENU, 10, 2, 4 },
    { "button Mouse Left", IN_PLAY, 100, 2, 20 },
    { "button Mouse Right", IN_PLAY, 60, 2, 60 },
    { "button Mouse Middle", IN_PLAY, 10, 2, 4 },
    { "pad Pad a", IN_PLAY, 20, 2, 8 },
    { "pad Pad b", IN_PLAY, 10, 2, 8 },
    { "pad Pad x", IN_PLAY, 10, 2, 8 },
    { "pad Pad y", IN_PLAY, 10, 2, 8 },
    { "pad Pad leftshoulder", IN_PLAY, 10, 2, 8 },
    { "pad Pad rightshoulder", IN_PLAY, 10, 2, 8 },
    { "pad Pad leftstick", IN_PLAY | IN_PORT_MENU, 4, 2, 30 },
    { "pad Pad rightstick", IN_PLAY | IN_PORT_MENU, 4, 2, 30 },
    /* menus: the game's, the title's and versus mode's, and the port's own */
    { "key W", IN_MENU | IN_PORT_MENU | IN_FRONT_END, 40, 2, 4 },
    { "key S", IN_MENU | IN_PORT_MENU | IN_FRONT_END, 60, 2, 4 },
    { "key A", IN_MENU | IN_PORT_MENU | IN_FRONT_END, 25, 2, 4 },
    { "key D", IN_MENU | IN_PORT_MENU | IN_FRONT_END, 25, 2, 4 },
    { "key Return", IN_MENU | IN_PORT_MENU | IN_FRONT_END | IN_VERSUS, 80, 2, 4 },
    { "key E", IN_MENU, 20, 2, 4 },
    { "key C", IN_PORT_MENU, 10, 2, 4 },
    { "key Z", IN_PORT_MENU, 10, 2, 4 },
    { "key PageUp", IN_MENU | IN_PORT_MENU, 5, 2, 4 },
    { "key PageDown", IN_MENU | IN_PORT_MENU, 5, 2, 4 },
    { "key I", IN_MENU, 10, 2, 4 },
    { "key Delete", IN_PORT_MENU, 3, 2, 4 },
    { "key Escape", IN_MENU | IN_PORT_MENU | IN_FRONT_END | IN_VERSUS, 30, 2, 4 },
    { "button Mouse Left", IN_MENU | IN_PORT_MENU | IN_FRONT_END | IN_VERSUS, 40, 1, 20 },
    { "button Mouse Right", IN_MENU | IN_PORT_MENU, 8, 1, 4 },
    { "pad Pad a", IN_MENU | IN_PORT_MENU | IN_FRONT_END | IN_VERSUS, 20, 2, 6 },
    { "pad Pad b", IN_MENU | IN_PORT_MENU, 10, 2, 6 },
    { "pad Pad dpdown", IN_MENU | IN_PORT_MENU | IN_FRONT_END, 15, 2, 40 },
    { "pad Pad dpup", IN_MENU | IN_PORT_MENU | IN_FRONT_END, 10, 2, 40 },
    { "pad Pad dpleft", IN_MENU | IN_PORT_MENU, 5, 2, 40 },
    { "pad Pad dpright", IN_MENU | IN_PORT_MENU, 5, 2, 40 },
    { "pad Pad start", ANYWHERE, 8, 2, 6 },
    { "pad Pad back", ANYWHERE, 6, 2, 6 },
    { "key F1", ANYWHERE, 6, 2, 4 },
    /* versus mode's fights (and its menus: the arrows, Space) */
    { "key W", IN_VERSUS, 60, 4, 60 },
    { "key S", IN_VERSUS, 40, 4, 40 },
    { "key A", IN_VERSUS, 40, 4, 40 },
    { "key D", IN_VERSUS, 40, 4, 40 },
    { "key Up", IN_VERSUS, 20, 4, 40 },
    { "key Down", IN_VERSUS, 20, 4, 40 },
    { "key Left", IN_VERSUS, 20, 4, 40 },
    { "key Right", IN_VERSUS, 20, 4, 40 },
    { "key Space", IN_VERSUS, 40, 2, 8 },
    { "pad Pad x", IN_VERSUS, 40, 2, 8 },
    { "pad Pad y", IN_VERSUS, 40, 2, 8 },
    { "pad Pad b", IN_VERSUS, 40, 2, 8 },
};
#define PRESS_COUNT ((int)(sizeof presses / sizeof presses[0]))

typedef struct {
    const Press *press; /* NULL: nothing held in this place */
    unsigned int until;
} Held;

static Held held[MOST_HELD];
static unsigned int next_choice;

static void line(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void line(const char *format, ...) {
    char text[256];
    va_list args;
    int n = snprintf(text, sizeof text, "%u ", ticks);

    va_start(args, format);
    vsnprintf(text + n, sizeof text - (size_t)n, format, args);
    va_end(args);
    if (file != NULL) {
        fprintf(file, "%s\n", text);
        fflush(file); /* (before it is done: it may be the last thing the run does) */
    }
    if (controls_synth_add(text) != 0) {
        port_exit(1, "--fuzz made a line that cannot be read");
    }
}

static void press_line(const Press *press, const char *way) {
    const char *name = strchr(press->input, ' ') + 1;

    line("%.*s %s %s", (int)(name - 1 - press->input), press->input, way, name);
}

static int where_now(void) {
    if (menu_holds_input()) {
        return IN_PORT_MENU;
    }
    if (port_program_current == PROGRAM_VS) {
        return IN_VERSUS;
    }
    if (port_program_current != PROGRAM_ST) {
        return IN_FRONT_END;
    }
    return port_controls_in_play() ? IN_PLAY : IN_MENU;
}

static void press_one(int where) {
    int total = 0, i, place;

    for (place = 0; place < MOST_HELD && held[place].press != NULL; place++) {
    }
    if (place == MOST_HELD) {
        return;
    }
    for (i = 0; i < PRESS_COUNT; i++) {
        total += presses[i].where & where ? presses[i].weight : 0;
    }
    total = (int)below((unsigned int)total);
    for (i = 0; !(presses[i].where & where) || (total -= presses[i].weight) >= 0; i++) {
    }
    for (int k = 0; k < MOST_HELD; k++) {
        if (held[k].press != NULL && strcmp(held[k].press->input, presses[i].input) == 0) {
            return; /* (down already) */
        }
    }
    press_line(&presses[i], "down");
    held[place].press = &presses[i];
    held[place].until = ticks + between((unsigned int)presses[i].least, (unsigned int)presses[i].most);
}

static void move_mouse(int where) {
    if (where == IN_PLAY) {
        line("motion %d %d", (int)below(600) - 300, (int)below(200) - 100);
    } else {
        line("move %u %u", below(1280), below(720));
    }
}

static void other_input(void) {
    static const char *const axes[] = { "leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger" };
    static const int values[] = { 0, 0, 0, 32767, -32768, 20000, -20000, 5000 };

    switch (below(8)) {
    case 0:
        line("focus lost");
        line("focus gained");
        break;
    case 1:
    case 2:
        line("wheel %s", below(2) ? "up" : "down");
        break;
    default:
        line("axis %s %d", ANY_OF(axes), ANY_OF(values));
        break;
    }
}

/* ---- What it asks for beside the presses: the `do` lines ------------------------------------------------------- */

/* settings that change how the run itself works, not how the game plays or looks */
static const char *const kept_settings[] = {
    "renderer", "gpu", "window", "fullscreen", "scale", "supersample", "display_hz", "debug", "setup_version",
};

static void ask_setting(void) {
    /* (a value the setting does not take is refused: port/render/render.c, set_option) */
    static const char *const values[] = {
        "0", "1", "0", "1", "2", "3", "4", "10", "25", "50", "60", "75", "90", "100", "120", "150", "200", "400",
        "nearest", "bilinear", "bicubic", "sharp", "3point", "16:9", "4:3", "21:9", "auto", "modern", "classic", "full",
        "recent", "off", "remake", "bottom_left", "top_right",
    };
    const char *key = render_option_name((int)below((unsigned int)render_option_count()));

    for (size_t i = 0; i < sizeof kept_settings / sizeof kept_settings[0]; i++) {
        if (strcmp(key, kept_settings[i]) == 0) {
            return;
        }
    }
    line("do set %s %s", key, ANY_OF(values));
}

static void ask(int where) {
    static const char *const gifts[] = { "equipment", "items", "stats", "repair", "restore", "restore", "all" };
    unsigned int k = below(100);

    if ((where == IN_FRONT_END || where == IN_VERSUS) && k >= 60) {
        ask_setting();
    } else if (where == IN_FRONT_END || where == IN_VERSUS || k < 25) {
        line("do teleport %d %u", port_areas_at((int)below((unsigned int)port_areas_count())), below(6));
    } else if (k < 50) {
        line("do cheat object:%u", below(240)); /* beside a door, a chest, a person ... */
    } else if (k < 70) {
        ask_setting();
    } else if (k < 80) {
        line("do cheat give:%s", ANY_OF(gifts));
    } else if (k < 88) {
        line("do key 2");
    } else if (k < 93) {
        line("do key 4");
    } else if (k < 98) {
        line("do cheat wound:%u", below(64));
    } else {
        line("do cheat hp:%u", between(1, 50));
    }
}

int port_fuzz_do(const char *what) {
    char a[64], b[64];
    int m, n;

    port_log("[fuzz] tick %u: %s\n", ticks, what);
    if (sscanf(what, "teleport %d %d", &m, &n) == 2) {
        port_teleport_select(m, n);
        port_teleport_go();
    } else if (sscanf(what, "key %d", &m) == 1) {
        port_key(m, 0);
    } else if (sscanf(what, "set %63s %63s", a, b) == 2) {
        if (render_set_option(a, b) == 0) {
            platform_apply_settings();
        }
    } else if (sscanf(what, "cheat %63s", a) != 1 || port_cheat_ask(a) != 0) {
        return -1;
    }
    return 0;
}

static void play(void) {
    int where;

    for (int i = 0; i < MOST_HELD; i++) {
        if (held[i].press != NULL && held[i].until <= ticks) {
            press_line(held[i].press, "up");
            held[i].press = NULL;
        }
    }
    if (ticks < next_choice) {
        return;
    }
    where = where_now();
    next_choice = ticks + between(1, where == IN_PLAY || where == IN_VERSUS ? 30 : 10);
    if (below(100 * 100) < 3u * (unsigned int)requests) {
        ask(where);
    } else if (below(100) < 15) {
        move_mouse(where);
    } else if (below(100) < 5) {
        other_input();
    } else {
        press_one(where);
    }
}

/* ---- What must hold -------------------------------------------------------------------------------------------- */

static unsigned int frames_seen, frame_tick;
static unsigned char areas_seen[256];
static int area_now = -1, programs_seen;

/* each once a run: the first is the one to look at */
static void broken(const char *name, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void broken(const char *name, const char *format, ...) {
    static const char *told[8];
    static int count;
    char text[256];
    va_list args;

    for (int i = 0; i < count; i++) {
        if (strcmp(told[i], name) == 0) {
            return;
        }
    }
    if (count < 8) {
        told[count++] = name;
    }
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    port_log("[fuzz] broken: %s at tick %u: %s\n", name, ticks, text);
}

static void check(void) {
    PortQuickInfo now;

    programs_seen |= 1 << (port_program_current & 7);
    if (port_program_current != PROGRAM_ST || port_frame_hook_calls != frames_seen) {
        frames_seen = port_frame_hook_calls;
        frame_tick = ticks;
    } else if (ticks - frame_tick > STUCK_TICKS) {
        port_log("[fuzz] stuck: the game has not run a frame for %d ticks (tick %u, vblank %u)\n", STUCK_TICKS, ticks,
            port_vblank_count);
        port_exit(4, "the game is stuck");
    }
    if (ticks % CHECK_TICKS != 0 || !st_quick_where(&now)) {
        return;
    }
    area_now = now.area;
    if (now.area < 0 || !port_areas_has(now.area)) {
        broken("area", "%d", now.area);
        return;
    }
    areas_seen[now.area & 255] = 1;
    if (now.hp < 0 || now.hp > now.max_hp || now.mp < 0 || now.mp > now.max_mp) {
        broken("points", "HP %d of %d, MP %d of %d", now.hp, now.max_hp, now.mp, now.max_mp);
    }
}

static void tell_status(void) {
    port_log("[fuzz] tick %u: program %d, area %d, %u frames\n", ticks, port_program_current, area_now,
        port_frame_hook_calls);
}

static void finish(void) {
    port_log("[fuzz] done: %u ticks, %u frames, programs %#x, areas", ticks, port_frame_hook_calls,
        (unsigned int)programs_seen);
    for (int i = 0; i < 256; i++) {
        if (areas_seen[i]) {
            port_log(" %d", i);
        }
    }
    port_log("\n");
    port_exit(0, "the fuzz run is over");
}

/* ---- A hang: the game's code goes round without a vblank, so no tick comes ------------------------------------- */

static SDL_AtomicInt heartbeat;

#ifdef _WIN32
static HANDLE game_thread;

/* the game's thread stopped where it goes round, and its stack told */
static void tell_hang(void) {
    char *base = (char *)GetModuleHandleA(NULL);
    static CONTEXT at;

    at.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(game_thread) == (DWORD)-1 || !GetThreadContext(game_thread, &at)) {
        return;
    }
    port_log("[port] backtrace (program offsets):");
    for (int i = 0; i < 32 && at.Rip != 0; i++) {
        DWORD64 image, frame;
        PVOID data;
        RUNTIME_FUNCTION *f = RtlLookupFunctionEntry(at.Rip, &image, NULL);

        port_log(" 0x%llx", (unsigned long long)((char *)at.Rip - base));
        if (f != NULL) {
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, at.Rip, f, &at, &data, &frame, NULL);
        } else {
            at.Rip = *(DWORD64 *)at.Rsp;
            at.Rsp += 8;
        }
    }
    port_log("\n");
}
#else
static pthread_t game_thread;

static void on_hang(int sig) {
    (void)sig;
#if PORT_ASAN
    __sanitizer_print_stack_trace();
#else
    port_backtrace();
#endif
    _exit(4);
}

static void tell_hang(void) {
    pthread_kill(game_thread, SIGUSR1);
    sleep(20); /* (it exits) */
}
#endif

static int SDLCALL watch(void *arg) {
    int seen = -1, quiet = 0;

    (void)arg;
    for (;;) {
        int now = SDL_GetAtomicInt(&heartbeat);

        SDL_Delay(1000);
        quiet = now == seen ? quiet + 1 : 0;
        seen = now;
        if (quiet >= hang_seconds) {
            port_log("[fuzz] hang: no vblank for %d seconds, at tick %u\n", hang_seconds, ticks);
            tell_hang();
            _exit(4);
        }
    }
    return 0;
}

static void start_watch(void) {
    SDL_Thread *thread;

#ifdef _WIN32
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &game_thread, 0, FALSE,
        DUPLICATE_SAME_ACCESS);
#else
    game_thread = pthread_self();
    signal(SIGUSR1, on_hang);
#endif
    thread = SDL_CreateThread(watch, "fuzz watch", NULL);
    if (thread != NULL) {
        SDL_DetachThread(thread);
    }
}

/* ---- The clock the menus read ----------------------------------------------------------------------------------
 * SDL's, simulated while a fuzz run goes (as port/include/port/run_clock.h's): how long a button held repeats, when a
 * rebinding gives up. The program is linked with --wrap for these (CMakeLists.txt). */
Uint64 __real_SDL_GetTicks(void);
Uint64 __real_SDL_GetTicksNS(void);
Uint64 __real_SDL_GetPerformanceCounter(void);
Uint64 __wrap_SDL_GetTicks(void);
Uint64 __wrap_SDL_GetTicksNS(void);
Uint64 __wrap_SDL_GetPerformanceCounter(void);

Uint64 __wrap_SDL_GetTicks(void) {
    return running ? 1000 + (Uint64)ticks * 1000 / 60 : __real_SDL_GetTicks();
}

Uint64 __wrap_SDL_GetTicksNS(void) {
    return running ? 1000000000ull + (Uint64)ticks * 1000000000ull / 60 : __real_SDL_GetTicksNS();
}

Uint64 __wrap_SDL_GetPerformanceCounter(void) {
    return running ? (Uint64)ticks * (SDL_GetPerformanceFrequency() / 60) : __real_SDL_GetPerformanceCounter();
}

/* ---- Each tick, and the options -------------------------------------------------------------------------------- */

void port_fuzz_tick(void) {
    if (!running) {
        return;
    }
    ticks++;
    SDL_AddAtomicInt(&heartbeat, 1);
    port_run_clock_simulate(ticks);
    if (ticks % STATUS_TICKS == 0) {
        tell_status();
    }
    check();
    if (ticks >= last_tick) {
        finish();
    }
    if (playing) {
        play();
    }
}

int port_fuzz_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];
    const char *value = *i + 1 < argc ? argv[*i + 1] : NULL;

    if (value == NULL || strncmp(arg, "--fuzz", 6) != 0) {
        return 0;
    }
    if (strcmp(arg, "--fuzz") == 0) {
        running = playing = 1;
        seed = strtoull(value, NULL, 0);
    } else if (strcmp(arg, "--fuzz-replay") == 0) {
        running = 1;
        controls_synth_path(value);
    } else if (strcmp(arg, "--fuzz-file") == 0) {
        file_path = value;
    } else if (strcmp(arg, "--fuzz-ticks") == 0) {
        last_tick = (unsigned int)strtoul(value, NULL, 10);
    } else if (strcmp(arg, "--fuzz-requests") == 0) {
        requests = atoi(value);
    } else if (strcmp(arg, "--fuzz-hang") == 0) {
        hang_seconds = atoi(value);
    } else {
        return 0;
    }
    (*i)++;
    return 1;
}

const char *port_fuzz_usage(void) {
    return "the random player (docs/FUZZING.md; headless):\n"
           "  --fuzz SEED       play with random keys, mouse, controller, settings, teleports and quick saves; the seed\n"
           "                    decides everything\n"
           "  --fuzz-ticks N    end after N vblanks and menu pictures (default 20000)\n"
           "  --fuzz-file FILE  each thing done, written before it is done\n"
           "  --fuzz-replay FILE  do again what such a file says\n"
           "  --fuzz-requests P the teleports, settings, gifts and quick saves at P percent of the usual (0: input only)\n"
           "  --fuzz-hang S     a hang is S seconds without a vblank (default 120)\n";
}

void port_fuzz_start(void) {
    if (!running) {
        return;
    }
    if (!port_options.headless) {
        port_exit(1, "--fuzz is for headless runs");
    }
    random_state = seed;
    if (playing && file_path != NULL && (file = fopen(file_path, "w")) == NULL) {
        port_exit(1, "--fuzz-file cannot be written");
    }
    if (playing) {
        port_log("[fuzz] seed %" PRIu64 ", %u ticks\n", seed, last_tick);
    }
    port_run_clock_simulate(0);
    start_watch();
}
