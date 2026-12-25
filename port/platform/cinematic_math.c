/* The cinematic camera's arithmetic (port/include/port/cinematic.h), apart from its state so that it can be tested
 * (port/platform/tests/test_cinematic.c). */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <port/cinematic.h>

#define UNITS_A_TURN 4096.0
#define RADIANS (2.0 * 3.14159265358979323846 / UNITS_A_TURN)
#define PITCH_LIMIT 967.0 /* 85 degrees: no camera upside down, and some way ahead stays level */
#define TURN_RATE 1400.0  /* the turn keys and the right stick: 123 degrees a second */
/* the map's 128 cells a side, less one: whole positions stay in the game's range */
#define EYE_MIN (1.0 * 4096.0)
#define EYE_MAX (126.0 * 4096.0)

double port_cinematic_lag(double tau, double seconds) {
    if (seconds <= 0.0) {
        return 0.0;
    }
    return tau < 1e-6 ? 1.0 : 1.0 - exp(-seconds / tau);
}

void port_cinematic_shot_at(PortCinematicMotion *m, const PortCinematicPose *from, const PortCinematicPose *to, double at, double seconds) {
    double u = seconds > 0.0 && at < seconds ? (at > 0.0 ? at / seconds : 0.0) : 1.0;
    double share = u * u * (3.0 - 2.0 * u);
    double rate = u < 1.0 ? 6.0 * u * (1.0 - u) / seconds : 0.0; /* the share's, a second */

    for (int i = 0; i < 3; i++) {
        double way = to->eye[i] - from->eye[i];

        m->eye[i] = from->eye[i] + way * share;
        m->velocity[i] = way * rate;
        m->whole_eye[i] = (int)floor(m->eye[i] + 0.5);
    }
    m->yaw = from->yaw + (to->yaw - from->yaw) * share;
    m->yaw_rate = (to->yaw - from->yaw) * rate;
    m->pitch = from->pitch + (to->pitch - from->pitch) * share;
    m->pitch_rate = (to->pitch - from->pitch) * rate;
    m->whole_yaw = (int)floor(m->yaw + 0.5);
    m->whole_pitch = (int)floor(m->pitch + 0.5);
}

void port_cinematic_step(PortCinematicMotion *m, PortCinematicAim *aim, const PortFlyInput *in, double speed,
    double move_tau, double look_tau, double seconds) {
    double k = port_cinematic_lag(look_tau, seconds), kv = port_cinematic_lag(move_tau, seconds);
    double sy, cy, sp, cp, want[3], len;
    int i;

    if (seconds <= 0.0) {
        return;
    }
    /* the view trails its target */
    aim->target_yaw += in->look_yaw + in->turn * TURN_RATE * seconds;
    aim->target_pitch += in->look_pitch + in->tilt * TURN_RATE * seconds;
    aim->target_pitch = aim->target_pitch > PITCH_LIMIT ? PITCH_LIMIT
                        : aim->target_pitch < -PITCH_LIMIT ? -PITCH_LIMIT : aim->target_pitch;
    m->yaw += (aim->target_yaw - m->yaw) * k;
    m->pitch += (aim->target_pitch - m->pitch) * k;
    if (look_tau < 1e-6) {
        m->yaw_rate = m->pitch_rate = 0.0;
    } else {
        m->yaw_rate = (aim->target_yaw - m->yaw) / look_tau;
        m->pitch_rate = (aim->target_pitch - m->pitch) / look_tau;
    }
    /* forward along the view (heading yaw: (-sin, cos); y and the pitch grow downwards), sideways level, up straight */
    sy = sin(m->yaw * RADIANS);
    cy = cos(m->yaw * RADIANS);
    sp = sin(m->pitch * RADIANS);
    cp = cos(m->pitch * RADIANS);
    want[0] = in->forward * -sy * cp + in->right * cy;
    want[1] = in->forward * sp - in->up;
    want[2] = in->forward * cy * cp + in->right * sy;
    len = sqrt(want[0] * want[0] + want[1] * want[1] + want[2] * want[2]);
    for (i = 0; i < 3; i++) {
        double w = (len > 1.0 ? want[i] / len : want[i]) * speed * (in->fast ? PORT_CINEMATIC_FAST : 1);
        double v0 = m->velocity[i];

        /* dv/dt = (w - v) / tau, exactly */
        m->eye[i] += w * seconds + (v0 - w) * move_tau * kv;
        m->velocity[i] = v0 + (w - v0) * kv;
        if (m->eye[i] < EYE_MIN) {
            m->eye[i] = EYE_MIN;
            m->velocity[i] = 0.0;
        } else if (m->eye[i] > EYE_MAX) {
            m->eye[i] = EYE_MAX;
            m->velocity[i] = 0.0;
        }
        m->whole_eye[i] = (int)floor(m->eye[i] + 0.5);
    }
    m->whole_yaw = (int)floor(m->yaw + 0.5);
    m->whole_pitch = (int)floor(m->pitch + 0.5);
    m->seconds = seconds;
}

static double hermite(double a, double va, double b, double vb, double seconds, double s) {
    double s2 = s * s, s3 = s2 * s;

    if (s >= 1.0) {
        return b + vb * seconds * (s - 1.0);
    }
    return (2.0 * s3 - 3.0 * s2 + 1.0) * a + (s3 - 2.0 * s2 + s) * seconds * va + (3.0 * s2 - 2.0 * s3) * b +
           (s3 - s2) * seconds * vb;
}

void port_cinematic_between(const PortCinematicMotion *a, const PortCinematicMotion *b, double s, double eye[3],
    double *yaw, double *pitch) {
    int i;

    s = s < 0.0 ? 0.0 : s;
    for (i = 0; i < 3; i++) {
        eye[i] = hermite(a->eye[i], a->velocity[i], b->eye[i], b->velocity[i], b->seconds, s);
    }
    *yaw = hermite(a->yaw, a->yaw_rate, b->yaw, b->yaw_rate, b->seconds, s);
    *pitch = hermite(a->pitch, a->pitch_rate, b->pitch, b->pitch_rate, b->seconds, s);
}

/* ---- zoom ---- */

void port_cinematic_zoom_step(PortCinematicMotion *m, double target, double tau, double seconds) {
    m->zoom += (target - m->zoom) * port_cinematic_lag(tau, seconds);
    m->zoom_rate = tau < 1e-6 ? 0.0 : (target - m->zoom) / tau;
}

double port_cinematic_zoom_between(const PortCinematicMotion *a, const PortCinematicMotion *b, double s) {
    double zoom = hermite(a->zoom, a->zoom_rate, b->zoom, b->zoom_rate, b->seconds, s < 0.0 ? 0.0 : s);

    return zoom < PORT_CINEMATIC_ZOOM_MIN ? PORT_CINEMATIC_ZOOM_MIN
           : zoom > PORT_CINEMATIC_ZOOM_MAX ? PORT_CINEMATIC_ZOOM_MAX : zoom;
}

/* ---- a hand's sway ---- */

typedef struct {
    double size, hertz, phase; /* 4096ths of a turn at 100 percent */
} Wave;

/* (no two in a simple ratio: it does not come round again within a take) */
static const Wave sway_yaw[] = { { 9.0, 0.23, 0.0 }, { 5.0, 0.61, 1.9 }, { 1.6, 1.73, 4.1 } };
static const Wave sway_pitch[] = { { 6.0, 0.31, 2.6 }, { 3.6, 0.83, 0.7 }, { 1.3, 1.97, 5.2 } };

static void add_waves(const Wave *waves, int count, double share, double clock, double *value, double *rate) {
    for (int i = 0; i < count; i++) {
        double w = 2.0 * 3.14159265358979323846 * waves[i].hertz;

        /* (less what it is at the start, so that the flight begins where the player looked) */
        *value += share * waves[i].size * (sin(w * clock + waves[i].phase) - sin(waves[i].phase));
        *rate += share * waves[i].size * w * cos(w * clock + waves[i].phase);
    }
}

void port_cinematic_add_sway(PortCinematicMotion *m, int percent, double clock) {
    if (percent <= 0) {
        return;
    }
    add_waves(sway_yaw, sizeof sway_yaw / sizeof sway_yaw[0], percent / 100.0, clock, &m->yaw, &m->yaw_rate);
    add_waves(sway_pitch, sizeof sway_pitch / sizeof sway_pitch[0], percent / 100.0, clock, &m->pitch, &m->pitch_rate);
    m->whole_yaw = (int)floor(m->yaw + 0.5);
    m->whole_pitch = (int)floor(m->pitch + 0.5);
}

/* ---- a path ---- */

static int in_range(double v, double least, double most) {
    return v >= least && v <= most; /* (not a number: 0) */
}

int port_cinematic_read_mark(const char *line, PortCinematicMark *out) {
    static const char word[] = "mark";
    double values[6];
    PortCinematicMark m;
    int i;

    line += strspn(line, " \t\r\n");
    if (*line == 0 || *line == '#') {
        return 0;
    }
    if (strncmp(line, word, sizeof word - 1) != 0) {
        return -1;
    }
    line += sizeof word - 1;
    for (i = 0; i < 6; i++) {
        char *end;

        values[i] = strtod(line, &end);
        if (end == line || (*line != ' ' && *line != '\t')) {
            return -1;
        }
        line = end;
    }
    if (line[strspn(line, " \t\r\n")] != 0) {
        return -1;
    }
    memcpy(m.pose.eye, values, sizeof m.pose.eye);
    m.pose.yaw = values[3];
    m.pose.pitch = values[4];
    m.zoom = values[5];
    for (i = 0; i < 3; i++) {
        if (!in_range(m.pose.eye[i], EYE_MIN, EYE_MAX)) {
            return -1;
        }
    }
    if (!in_range(m.pose.yaw, -1e6, 1e6) || !in_range(m.pose.pitch, -PITCH_LIMIT, PITCH_LIMIT) ||
            !in_range(m.zoom, PORT_CINEMATIC_ZOOM_MIN, PORT_CINEMATIC_ZOOM_MAX)) {
        return -1;
    }
    *out = m;
    return 1;
}

enum { PATH_CHANNELS = 6 }; /* the eye, yaw, pitch, zoom */
#define PATH_RAMP_S 1.0       /* up to its pace, and down again, at most this long */
#define UNITS_A_TURN_STEP 4.0 /* a quarter turn takes as long as a cell's way */

static void channels_of(const PortCinematicMark *mark, double out[PATH_CHANNELS]) {
    out[0] = mark->pose.eye[0];
    out[1] = mark->pose.eye[1];
    out[2] = mark->pose.eye[2];
    out[3] = mark->pose.yaw;
    out[4] = mark->pose.pitch;
    out[5] = mark->zoom;
}

static double way_between(const double a[PATH_CHANNELS], const double b[PATH_CHANNELS]) {
    double sum = 1.0; /* (two marks at one place: a moment there) */

    for (int i = 0; i < 5; i++) {
        double d = (b[i] - a[i]) * (i < 3 ? 1.0 : UNITS_A_TURN_STEP);

        sum += d * d;
    }
    return sqrt(sum);
}

/* the share of the path covered `at` seconds in, and its change a second: a straight pace between two soft ends */
static double pace(double at, double seconds, double *rate) {
    double ramp = seconds / 4.0 < PATH_RAMP_S ? seconds / 4.0 : PATH_RAMP_S, top = 1.0 / (seconds - ramp);

    if (at < ramp) {
        *rate = top * at / ramp;
        return top * at * at / (2.0 * ramp);
    }
    if (at > seconds - ramp) {
        double left = seconds - at;

        *rate = top * left / ramp;
        return 1.0 - top * left * left / (2.0 * ramp);
    }
    *rate = top;
    return top * (at - ramp / 2.0);
}

/* the curve's slope at mark i: the two ways' beside it, the nearer mark's counting more; at an end the one there is */
static double slope_at(double p[][PATH_CHANNELS], const double *way, int count, int i, int channel) {
    double before = i > 0 ? (p[i][channel] - p[i - 1][channel]) / way[i - 1] : 0.0;
    double after = i < count - 1 ? (p[i + 1][channel] - p[i][channel]) / way[i] : 0.0;

    if (i == 0) {
        return after;
    }
    if (i == count - 1) {
        return before;
    }
    return (before * way[i] + after * way[i - 1]) / (way[i - 1] + way[i]);
}

static void put_channels(PortCinematicMotion *m, const double value[PATH_CHANNELS], const double rate[PATH_CHANNELS]) {
    for (int i = 0; i < 3; i++) {
        m->eye[i] = value[i] < EYE_MIN ? EYE_MIN : value[i] > EYE_MAX ? EYE_MAX : value[i]; /* (a curve swings out) */
        m->velocity[i] = rate[i];
        m->whole_eye[i] = (int)floor(m->eye[i] + 0.5);
    }
    m->yaw = value[3];
    m->yaw_rate = rate[3];
    m->pitch = value[4] < -PITCH_LIMIT ? -PITCH_LIMIT : value[4] > PITCH_LIMIT ? PITCH_LIMIT : value[4];
    m->pitch_rate = rate[4];
    m->zoom = value[5] < PORT_CINEMATIC_ZOOM_MIN ? PORT_CINEMATIC_ZOOM_MIN
              : value[5] > PORT_CINEMATIC_ZOOM_MAX ? PORT_CINEMATIC_ZOOM_MAX : value[5];
    m->zoom_rate = rate[5];
    m->whole_yaw = (int)floor(m->yaw + 0.5);
    m->whole_pitch = (int)floor(m->pitch + 0.5);
}

void port_cinematic_path_at(PortCinematicMotion *m, const PortCinematicMark *marks, int count, double at, double seconds) {
    double p[PORT_CINEMATIC_MARKS][PATH_CHANNELS], way[PORT_CINEMATIC_MARKS], value[PATH_CHANNELS];
    double rate[PATH_CHANNELS] = { 0.0 };
    double whole = 0.0, along, along_rate, u;
    int leg = 0, i;

    if (count < 1 || count > PORT_CINEMATIC_MARKS) {
        return;
    }
    for (i = 0; i < count; i++) {
        channels_of(&marks[i], p[i]);
        if (i > 0) { /* (the short way round) */
            p[i][3] -= UNITS_A_TURN * floor((p[i][3] - p[i - 1][3]) / UNITS_A_TURN + 0.5);
            way[i - 1] = way_between(p[i - 1], p[i]);
            whole += way[i - 1];
        }
    }
    if (count < 2 || at <= 0.0 || at >= seconds) {
        put_channels(m, p[at >= seconds ? count - 1 : 0], rate);
        return;
    }
    along = pace(at, seconds, &along_rate) * whole;
    along_rate *= whole;
    while (leg < count - 2 && along > way[leg]) {
        along -= way[leg++];
    }
    u = along / way[leg];
    for (i = 0; i < PATH_CHANNELS; i++) {
        double a = p[leg][i], b = p[leg + 1][i], h = way[leg];
        double va = slope_at(p, way, count, leg, i), vb = slope_at(p, way, count, leg + 1, i);

        value[i] = hermite(a, va, b, vb, h, u < 1.0 ? u : 1.0);
        rate[i] = along_rate * ((6.0 * u * u - 6.0 * u) * (a - b) / h + (3.0 * u * u - 4.0 * u + 1.0) * va +
                                (3.0 * u * u - 2.0 * u) * vb);
    }
    put_channels(m, value, rate);
}
