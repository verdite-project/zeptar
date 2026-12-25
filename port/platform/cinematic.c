/*
 * The cinematic camera's flight, host side (port/include/port/cinematic.h): the cheat's settings, the key, the camera
 * stepped once a tick by the vblanks that passed (never the clock: a run repeats exactly), and what ends a flight.
 * Nothing here is game state: no save state holds it, and the settings last for the run only.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/host.h>
#include <port/savestate.h>

#include "data_dir.h"

#define ZOOM_STEP 1.1          /* a press of the zoom keys */
#define MAX_STEP_VBLANKS 6     /* a longer gap (a menu, a hitch) moves the camera as this much */
#define REQUEST_VBLANKS 12     /* the key waits this long for a tick in play */
#define FILM_LEFT_S 60.0       /* a mod that forgot its film: this long after the last shot the player goes on */
#define PLAYER_JUMP 3000       /* the player moved this far in a tick: a warp */

static int enabled, log_on;
static int speed = 2000;
static int move_smoothing = 35, look_smoothing = 25; /* hundredths of a second */
static int sway; /* percent */
static double zoom_target = 1.0;
static double flown_s; /* since the flight began: the sway's clock */

static int flying;
static int start_asked;
static unsigned int start_vblank;
static int end_asked;
static unsigned int last_vblank, flights;
static double last_fraction; /* (port_tick_fraction: the camera moves by the ticks' even times) */
static PortCinematicMotion motion;
static PortCinematicAim aim;

/* a mod's film: the shot under way */
static struct {
    int on;       /* from its first shot to its end */
    int is_new;   /* the shot has not had a tick */
    int is_from_cut; /* nor had the one before it, without a time: `from` is where that one was */
    PortCinematicPose from, to;
    double at, seconds;
} film;

static PortCinematicPlayer home; /* the player at the last tick */
static int home_known;

/* the camera path: the marks of `area` (-1: none read yet) */
static struct {
    PortCinematicMark marks[PORT_CINEMATIC_MARKS];
    int count, area;
    int seconds;
    char file[1024]; /* --cinematic-path: this file's, in any area; "": the area's own */
} path = { .area = -1, .seconds = 10 };
/* it is flown now */
static struct {
    int on;
    double at;
} play;

/* --cinematic-test */
enum { TEST_FLY, TEST_AT, TEST_END, TEST_OFF, TEST_PLAY, TEST_LAND, TEST_ZOOM };
typedef struct {
    unsigned int vblank;
    int op;
    int arg[5];
} TestStep;
#define MAX_TEST 32
static TestStep test[MAX_TEST];
static int test_count, test_next;

int port_cinematic_enabled(void) {
    return enabled;
}

void port_cinematic_set_enabled(int on) {
    enabled = on != 0;
    start_asked = 0;
}

static int within(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

int port_cinematic_speed(void) {
    return speed;
}

void port_cinematic_set_speed(int units_per_s) {
    speed = within(units_per_s, PORT_CINEMATIC_SPEED_MIN, PORT_CINEMATIC_SPEED_MAX);
}

int port_cinematic_move_smoothing(void) {
    return move_smoothing;
}

void port_cinematic_set_move_smoothing(int hundredths) {
    move_smoothing = within(hundredths, 5, 200);
}

int port_cinematic_look_smoothing(void) {
    return look_smoothing;
}

void port_cinematic_set_look_smoothing(int hundredths) {
    look_smoothing = within(hundredths, 5, 200);
}

int port_cinematic_sway(void) {
    return sway;
}

void port_cinematic_set_sway(int percent) {
    sway = within(percent, 0, 100);
}

int port_cinematic_flying(void) {
    return flying;
}

/* the keys steer: a flight of the cheat's, not a mod's film */
static int steered(void) {
    return enabled && flying && !film.on;
}

void port_cinematic_zoom(int steps) {
    double wanted = zoom_target * pow(ZOOM_STEP, steps);

    if (!steered() || play.on) {
        return;
    }
    if (fabs(wanted - 1.0) < 0.02) {
        wanted = 1.0; /* (the way back ends at the setting's own view) */
    }
    zoom_target = wanted < PORT_CINEMATIC_ZOOM_MIN ? PORT_CINEMATIC_ZOOM_MIN
                  : wanted > PORT_CINEMATIC_ZOOM_MAX ? PORT_CINEMATIC_ZOOM_MAX : wanted;
}

void port_cinematic_land(void) {
    PortLandingPlace at;
    int i;

    if (!steered()) {
        return;
    }
    for (i = 0; i < 3; i++) {
        at.eye[i] = motion.whole_eye[i];
    }
    at.yaw = motion.whole_yaw & 0xfff;
    port_cheat_land(&at);
}

/* ---- the camera path ---- */

static void path_file(char *out, size_t size, int create) {
    char folder[900];

    if (path.file[0] != 0) {
        snprintf(out, size, "%s", path.file);
        return;
    }
    port_data_folder(folder, sizeof folder, "camera_paths", create);
    snprintf(out, size, "%s/area_%02d.txt", folder, path.area);
}

static void path_read(void) {
    char name[1024], line[256];
    int number = 0;
    FILE *f;

    path.count = 0;
    path_file(name, sizeof name, 0);
    f = fopen(name, "r");
    if (f == NULL) {
        return; /* (no path here yet) */
    }
    while (fgets(line, sizeof line, f) != NULL) {
        PortCinematicMark mark;
        int read = port_cinematic_read_mark(line, &mark);

        number++;
        if (read < 0 || (read > 0 && path.count == PORT_CINEMATIC_MARKS)) {
            port_log("[cinematic] %s:%d: %s\n", name, number, read < 0 ? "not a mark, left out" : "too many marks");
        } else if (read > 0) {
            path.marks[path.count++] = mark;
        }
    }
    if (ferror(f)) {
        port_log("[cinematic] cannot read all of %s\n", name);
    }
    fclose(f);
    port_log("[cinematic] %s: %d marks\n", name, path.count);
}

static void path_write(void) {
    char name[1024];
    int i, ok;
    FILE *f;

    path_file(name, sizeof name, 1);
    f = fopen(name, "w");
    if (f == NULL) {
        port_state_notify("Cannot write the camera path to %s", name);
        return;
    }
    ok = fprintf(f, "# Zeptar camera path (docs/F1_MENU.md): x y z yaw pitch zoom, 4096 a cell and a turn\n") > 0;
    for (i = 0; i < path.count; i++) {
        const PortCinematicMark *m = &path.marks[i];

        ok &= fprintf(f, "mark %.2f %.2f %.2f %.2f %.2f %.4f\n", m->pose.eye[0], m->pose.eye[1], m->pose.eye[2],
                  m->pose.yaw, m->pose.pitch, m->zoom) > 0;
    }
    ok &= fclose(f) == 0;
    if (!ok) {
        port_state_notify("Cannot write the camera path to %s", name);
    }
}

/* the marks are those of the area the player is in; 0 before there is one */
static int path_ready(void) {
    if (path.file[0] != 0) {
        if (path.area < 0) {
            path.area = 0;
            path_read();
        }
        return 1;
    }
    if (!home_known) {
        return 0;
    }
    if (path.area != home.area) {
        path.area = home.area;
        path_read();
    }
    return 1;
}

int port_cinematic_mark_count(void) {
    return path_ready() ? path.count : 0;
}

void port_cinematic_add_mark(void) {
    PortCinematicMark *m;

    if (!steered() || play.on || !path_ready()) {
        return;
    }
    if (path.count == PORT_CINEMATIC_MARKS) {
        port_state_notify("The camera path is full (%d marks)", PORT_CINEMATIC_MARKS);
        return;
    }
    m = &path.marks[path.count++];
    memcpy(m->pose.eye, motion.eye, sizeof m->pose.eye);
    m->pose.yaw = motion.yaw;
    m->pose.pitch = motion.pitch;
    m->zoom = motion.zoom;
    path_write();
    port_state_notify("Camera mark %d", path.count);
}

void port_cinematic_remove_mark(void) {
    if (path_ready() && path.count > 0) {
        path.count--;
        play.on = 0;
        path_write();
    }
}

void port_cinematic_clear_marks(void) {
    if (path_ready() && path.count > 0) {
        path.count = 0;
        play.on = 0;
        path_write();
    }
}

int port_cinematic_path_seconds(void) {
    return path.seconds;
}

void port_cinematic_set_path_seconds(int seconds) {
    path.seconds = within(seconds, PORT_CINEMATIC_PATH_MIN_S, PORT_CINEMATIC_PATH_MAX_S);
}

int port_cinematic_playing(void) {
    return flying && play.on;
}

void port_cinematic_toggle(void) {
    if (!enabled || film.on) {
        return;
    }
    if (flying) {
        end_asked = 1;
    } else {
        start_asked = 1;
        start_vblank = port_vblank_count;
    }
}

static void end(const char *why) {
    if (flying) {
        port_log("[cinematic] vblank %u flight ended: %s; the player at %d %d %d\n", port_vblank_count, why, home.eye[0],
            home.eye[1], home.eye[2]);
    }
    flying = 0;
    end_asked = 0;
    film.on = 0;
    play.on = 0;
}

void port_cinematic_shot(const PortCinematicPose *to, double seconds) {
    const int follows_cut = film.on && film.is_new && (film.is_from_cut || film.seconds <= 0.0);

    if (follows_cut && film.seconds <= 0.0) {
        film.from = film.to;
    }
    film.is_from_cut = follows_cut && seconds > 0.0;
    film.on = film.is_new = 1;
    film.to = *to;
    film.at = 0.0;
    film.seconds = seconds;
}

void port_cinematic_film_end(void) {
    if (film.on) {
        end("the film is over");
    }
}

int port_cinematic_filming(void) {
    return film.on;
}

void port_cinematic_reset(const char *why) {
    end(why);
    film.on = 0;
    start_asked = 0;
    while (test_next < test_count && test[test_next].vblank <= port_vblank_count) {
        test_next++; /* (the steps before a loaded state's vblank are the run's that saved it) */
    }
}

static void place(const int eye[3], int yaw, int pitch) {
    int i;

    memset(&motion, 0, sizeof motion);
    for (i = 0; i < 3; i++) {
        motion.eye[i] = motion.whole_eye[i] = eye[i];
    }
    motion.yaw = motion.whole_yaw = yaw;
    motion.pitch = motion.whole_pitch = pitch;
    aim.target_yaw = yaw;
    aim.target_pitch = pitch;
    motion.zoom = zoom_target = 1.0;
    if (++flights == 0) {
        flights = 1;
    }
    motion.flight = flights;
}

/* the path from its first mark: another flight to the renderer, so a cut there */
void port_cinematic_play_path(void) {
    static const int none[3];

    if (!steered() || !path_ready()) {
        return;
    }
    if (play.on) {
        play.on = 0; /* (the camera coasts on from here) */
        return;
    }
    if (path.count < 2) {
        port_state_notify("A camera path needs two marks");
        return;
    }
    place(none, 0, 0);
    port_cinematic_path_at(&motion, path.marks, path.count, 0.0, path.seconds);
    play.on = 1;
    play.at = 0.0;
    port_log("[cinematic] vblank %u the path: %d marks in %d s\n", port_vblank_count, path.count, path.seconds);
}

static void path_step(double passed) {
    play.at += passed;
    port_cinematic_path_at(&motion, path.marks, path.count, play.at, path.seconds);
    aim.target_yaw = motion.yaw; /* (the keys go on from here) */
    aim.target_pitch = motion.pitch;
    zoom_target = motion.zoom;
    if (play.at >= path.seconds) {
        play.on = 0;
        port_log("[cinematic] vblank %u the path is flown\n", port_vblank_count);
    }
}

static void start(const PortCinematicPlayer *p) {
    place(p->eye, p->yaw, p->pitch);
    flown_s = 0.0;
    flying = 1;
    end_asked = 0;
    last_vblank = port_vblank_count;
    last_fraction = port_tick_fraction();
    port_log("[cinematic] vblank %u flight from %d %d %d, area %d\n", port_vblank_count, p->eye[0], p->eye[1], p->eye[2],
        p->area);
}

static int jumped(const PortCinematicPlayer *p) {
    int i;

    for (i = 0; i < 3; i++) {
        if (abs(p->eye[i] - home.eye[i]) > PLAYER_JUMP) {
            return 1;
        }
    }
    return 0;
}

/* ends the flight where the game needs the player's view back */
static void check(const PortCinematicPlayer *p) {
    if (!flying) {
        return;
    }
    if (!enabled && !film.on) {
        end("the cheat is off");
    } else if (p->busy != NULL) {
        end(p->busy);
    } else if (p->area != home.area) {
        end("the area changed");
    } else if (jumped(p)) {
        end("the player was moved");
    }
}

static void play_on_host(void *unused) {
    (void)unused;
    port_cinematic_play_path();
}

static void test_steps(const PortCinematicPlayer *p) {
    while (test_next < test_count && test[test_next].vblank <= port_vblank_count) {
        const TestStep *t = &test[test_next++];

        if (t->op == TEST_END) {
            end("the test's end step");
            continue;
        }
        if (t->op == TEST_OFF) {
            port_cinematic_set_enabled(0); /* (as the menu's row: the flight ends at the next tick) */
            continue;
        }
        if (!flying && p->busy != NULL) {
            port_log("[cinematic] test: no flight: %s\n", p->busy);
            continue;
        }
        if (!flying) {
            start(p);
        }
        if (t->op == TEST_PLAY) {
            port_fiber_call_host(play_on_host, NULL); /* (it may read the area's file) */
        } else if (t->op == TEST_LAND) {
            port_cinematic_land();
        } else if (t->op == TEST_ZOOM) {
            port_cinematic_zoom(t->arg[0]);
        } else if (t->op == TEST_AT) {
            int eye[3] = { p->eye[0] + t->arg[0], p->eye[1] + t->arg[1], p->eye[2] + t->arg[2] };

            place(eye, t->arg[3], t->arg[4]);
        }
    }
}

/* the film's camera, `passed` seconds after the last tick's */
static void film_step(double passed) {
    double turns;

    if (film.is_new) {
        film.is_new = 0;
        if (film.seconds <= 0.0 || film.is_from_cut) {
            static const int none[3];

            place(none, 0, 0); /* (another flight: nothing is drawn between the two) */
        }
        if (!film.is_from_cut) {
            for (int i = 0; i < 3; i++) {
                film.from.eye[i] = motion.eye[i];
            }
            film.from.yaw = motion.yaw;
            film.from.pitch = motion.pitch;
        }
        turns = (film.to.yaw - film.from.yaw) / 4096.0;
        film.to.yaw -= 4096.0 * floor(turns + 0.5);
    }
    film.at += passed;
    if (film.at > film.seconds + FILM_LEFT_S) {
        end("the film was left at its last shot");
        return;
    }
    port_cinematic_shot_at(&motion, &film.from, &film.to, film.at, film.seconds);
    aim.target_yaw = motion.yaw; /* (should a flight of the cheat's go on from here) */
    aim.target_pitch = motion.pitch;
}

int port_cinematic_tick(const PortCinematicPlayer *p) {
    PortFlyInput in;
    double passed, most, fraction = port_tick_fraction();

    check(p);
    if (flying && end_asked) {
        home = *p;
        end("the key");
    }
    end_asked = 0;
    if (start_asked) {
        if (enabled && p->busy == NULL) {
            start_asked = 0;
            start(p);
        } else if (port_vblank_count - start_vblank > REQUEST_VBLANKS) {
            start_asked = 0;
            port_log("[cinematic] vblank %u no flight: %s\n", port_vblank_count, p->busy != NULL ? p->busy : "off");
        }
    }
    if (film.on && !flying && p->busy == NULL) {
        start(p);
    }
    home = *p;
    home_known = 1;
    test_steps(p);
    if (!flying) {
        return 0;
    }
    passed = (double)(port_vblank_count - last_vblank) + fraction - last_fraction;
    last_vblank = port_vblank_count;
    last_fraction = fraction;
    most = MAX_STEP_VBLANKS + port_slow_tick_vblanks();
    passed = passed > most ? most : passed;
    motion.seconds = passed / 60.0;
    flown_s += motion.seconds;
    port_controls_take_fly(&in);
    if (film.on) {
        film_step(passed / 60.0);
        if (!flying) {
            return 0;
        }
    } else if (play.on) {
        path_step(passed / 60.0);
    } else {
        port_cinematic_step(&motion, &aim, &in, speed, move_smoothing / 100.0, look_smoothing / 100.0, passed / 60.0);
        port_cinematic_zoom_step(&motion, zoom_target, look_smoothing / 100.0, passed / 60.0);
    }
    if (log_on) {
        port_log("[cinematic] vblank %u eye %.2f %.2f %.2f yaw %.2f pitch %.2f zoom %.3f player %d %d %d\n",
            port_vblank_count, motion.eye[0], motion.eye[1], motion.eye[2], motion.yaw, motion.pitch, motion.zoom,
            p->eye[0], p->eye[1], p->eye[2]);
    }
    return 1;
}

int port_cinematic_view(const PortCinematicPlayer *p, PortCinematicMotion *out) {
    check(p);
    home = *p;
    if (!flying) {
        return 0;
    }
    *out = motion;
    if (!film.on) {
        port_cinematic_add_sway(out, sway, flown_s);
    }
    return 1;
}

/* ---- options ------------------------------------------------------------------------------------- */

static int parse_step(const char *text, TestStep *s) {
    char op[8];
    int n = 0;

    memset(s, 0, sizeof *s);
    if (sscanf(text, "%u:%7[a-z]%n", &s->vblank, op, &n) != 2) {
        return -1;
    }
    if (strcmp(op, "fly") == 0) {
        s->op = TEST_FLY;
        return 0;
    }
    if (strcmp(op, "end") == 0) {
        s->op = TEST_END;
        return 0;
    }
    if (strcmp(op, "off") == 0) {
        s->op = TEST_OFF;
        return 0;
    }
    if (strcmp(op, "play") == 0) {
        s->op = TEST_PLAY;
        return 0;
    }
    if (strcmp(op, "land") == 0) {
        s->op = TEST_LAND;
        return 0;
    }
    if (strcmp(op, "zoom") == 0) {
        s->op = TEST_ZOOM;
        s->arg[0] = text[n] == ':' ? (int)strtol(text + n + 1, NULL, 10) : 0;
        return s->arg[0] != 0 ? 0 : -1;
    }
    if (strcmp(op, "at") == 0) {
        s->op = TEST_AT;
        return sscanf(text + n, ":%d:%d:%d:%d:%d", &s->arg[0], &s->arg[1], &s->arg[2], &s->arg[3], &s->arg[4]) == 5
                   ? 0 : -1;
    }
    return -1;
}

static int number_of(const char *option, const char *text, int least, int most) {
    char *end;
    long n = strtol(text, &end, 10);

    if (end == text || *end != 0 || n < least || n > most) {
        fprintf(stderr, "%s wants a number from %d to %d, not \"%s\"\n", option, least, most, text);
        exit(1);
    }
    return (int)n;
}

int port_cinematic_parse_option(int argc, char **argv, int *i) {
    const char *p;

    if (strcmp(argv[*i], "--cinematic-camera") == 0) {
        enabled = 1;
        return 1;
    }
    if (strcmp(argv[*i], "--cinematic-log") == 0) {
        log_on = 1;
        return 1;
    }
    if (strcmp(argv[*i], "--cinematic-path") == 0 && *i + 1 < argc) {
        snprintf(path.file, sizeof path.file, "%s", argv[++*i]);
        return 1;
    }
    if (strcmp(argv[*i], "--cinematic-path-seconds") == 0 && *i + 1 < argc) {
        port_cinematic_set_path_seconds(number_of(argv[*i], argv[*i + 1], PORT_CINEMATIC_PATH_MIN_S, PORT_CINEMATIC_PATH_MAX_S));
        ++*i;
        return 1;
    }
    if (strcmp(argv[*i], "--cinematic-sway") == 0 && *i + 1 < argc) {
        port_cinematic_set_sway(number_of(argv[*i], argv[*i + 1], 0, 100));
        ++*i;
        return 1;
    }
    if (strcmp(argv[*i], "--cinematic-test") != 0 || *i + 1 >= argc) {
        return 0;
    }
    enabled = 1;
    for (p = argv[++*i]; p != NULL && *p != 0; p = strchr(p, ','), p = p != NULL ? p + 1 : NULL) {
        if (test_count == MAX_TEST || parse_step(p, &test[test_count]) != 0) {
            fprintf(stderr, "--cinematic-test: cannot read the step at \"%s\" (at most %d steps)\n", p, MAX_TEST);
            exit(1);
        }
        test_count++;
    }
    return 1;
}

const char *port_cinematic_usage(void) {
    return "  --cinematic-camera the Cinematic Camera cheat on for this run (docs/F1_MENU.md)\n"
           "  --cinematic-log   logs the camera at every tick of a flight\n"
           "  --cinematic-path FILE  the camera path's marks from and into FILE, whatever the area\n"
           "  --cinematic-path-seconds N  how long the path takes, 1..120\n"
           "  --cinematic-sway N  a hand's sway, 0..100 percent\n"
           "  --cinematic-test STEP[,STEP...]  flights for tests: V:fly, V:at:DX:DY:DZ:YAW:PITCH (from the player's\n"
           "                    camera), V:zoom:STEPS, V:play (the path), V:land, V:end, V:off (the cheat), each at the first tick in play from vblank V\n";
}
