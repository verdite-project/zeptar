/*
 * M2h: interpolation over the game's ticks (port/render/render.h, docs/M2_HIGHFPS.md). Host code.
 *
 * A picture between two tick records is drawn from the latest record with the camera and the model poses
 * moved back toward the previous record's by the factor t, which comes from the records' own timestamps
 * (render_tick_factor): nothing here assumes 20 Hz.
 *
 * - The camera (the world chunk's eye, view rotation and translation): eye and translation lerped, the
 *   rotation slerped but for the mouse's turn, which goes by its own yaw and pitch (render_interp_setup). It snaps
 *   (the latest tick is drawn as it is) when the eye moved more than 4000 units or the view turned more than a
 *   quarter turn in a tick beside the mouse's turn (a warp, a cut), and when either record has no world
 *   (an area change passes through the loading picture; a state load resets the records).
 * - Model parts (render_model.c) go to world space with their own tick's camera, pair by identity, lerp and
 *   slerp there, and come back through the picture's camera.
 */
#include <math.h>
#include <string.h>

#include <port/render_world.h>
#include "render.h"

RPs1Interp render_ps1_interp;

/* ---- quaternions -------------------------------------------------------------------------------- */

typedef struct {
    double w, x, y, z;
} Quat;

/* the rotation nearest a (nearly) orthonormal matrix (Shepperd's method), normalised */
static Quat quat_of(const double m[3][3]) {
    Quat q;
    double tr = m[0][0] + m[1][1] + m[2][2], s, n;

    if (tr > 0.0) {
        s = sqrt(tr + 1.0) * 2.0;
        q.w = 0.25 * s;
        q.x = (m[2][1] - m[1][2]) / s;
        q.y = (m[0][2] - m[2][0]) / s;
        q.z = (m[1][0] - m[0][1]) / s;
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        s = sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0;
        q.w = (m[2][1] - m[1][2]) / s;
        q.x = 0.25 * s;
        q.y = (m[0][1] + m[1][0]) / s;
        q.z = (m[0][2] + m[2][0]) / s;
    } else if (m[1][1] > m[2][2]) {
        s = sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0;
        q.w = (m[0][2] - m[2][0]) / s;
        q.x = (m[0][1] + m[1][0]) / s;
        q.y = 0.25 * s;
        q.z = (m[1][2] + m[2][1]) / s;
    } else {
        s = sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0;
        q.w = (m[1][0] - m[0][1]) / s;
        q.x = (m[0][2] + m[2][0]) / s;
        q.y = (m[1][2] + m[2][1]) / s;
        q.z = 0.25 * s;
    }
    n = sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (n > 0.0) {
        q.w /= n;
        q.x /= n;
        q.y /= n;
        q.z /= n;
    } else {
        q.w = 1.0;
        q.x = q.y = q.z = 0.0;
    }
    return q;
}

static void quat_matrix(Quat q, double m[3][3]) {
    double xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    double xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z, wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

    m[0][0] = 1.0 - 2.0 * (yy + zz);
    m[0][1] = 2.0 * (xy - wz);
    m[0][2] = 2.0 * (xz + wy);
    m[1][0] = 2.0 * (xy + wz);
    m[1][1] = 1.0 - 2.0 * (xx + zz);
    m[1][2] = 2.0 * (yz - wx);
    m[2][0] = 2.0 * (xz - wy);
    m[2][1] = 2.0 * (yz + wx);
    m[2][2] = 1.0 - 2.0 * (xx + yy);
}

/* along the shorter arc from a (s = 0) to b (s = 1); s past 1 goes on along it */
static Quat quat_slerp(Quat a, Quat b, double s) {
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z, ka, kb;
    Quat q;

    if (d < 0.0) {
        d = -d;
        b.w = -b.w;
        b.x = -b.x;
        b.y = -b.y;
        b.z = -b.z;
    }
    if (d > 0.9999) {
        ka = 1.0 - s;
        kb = s;
    } else {
        double th = acos(d), sn = sin(th);

        ka = sin((1.0 - s) * th) / sn;
        kb = sin(s * th) / sn;
    }
    q.w = ka * a.w + kb * b.w;
    q.x = ka * a.x + kb * b.x;
    q.y = ka * a.y + kb * b.y;
    q.z = ka * a.z + kb * b.z;
    d = sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (d > 0.0) {
        q.w /= d;
        q.x /= d;
        q.y /= d;
        q.z /= d;
    }
    return q;
}

void render_rotation_quat(const double m[3][3], double q[4]) {
    Quat a = quat_of(m);

    if (a.w < 0.0) {
        a.w = -a.w;
        a.x = -a.x;
        a.y = -a.y;
        a.z = -a.z;
    }
    q[0] = a.w;
    q[1] = a.x;
    q[2] = a.y;
    q[3] = a.z;
}

double render_rotation_cos_half(const double a[3][3], const double b[3][3]) {
    Quat qa = quat_of(a), qb = quat_of(b);
    double d = qa.w * qb.w + qa.x * qb.x + qa.y * qb.y + qa.z * qb.z;

    return d < 0.0 ? -d : d;
}

/* ---- matrices ----------------------------------------------------------------------------------- */

static void mat_mul(const double a[3][3], const double b[3][3], double out[3][3]) {
    double m[3][3];
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
    memcpy(out, m, sizeof m);
}

/* a^T b */
static void mat_tmul(const double a[3][3], const double b[3][3], double out[3][3]) {
    double m[3][3];
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[i][j] = a[0][i] * b[0][j] + a[1][i] * b[1][j] + a[2][i] * b[2][j];
        }
    }
    memcpy(out, m, sizeof m);
}

/* ---- cameras ------------------------------------------------------------------------------------ */

int render_camera_of(const RFrame *f, RCamera *c) {
    r_u32 i;

    memset(c, 0, sizeof *c);
    if (f == NULL) {
        return 0;
    }
    for (i = 0; i < f->chunk_count; i++) {
        const RChunk *ch = render_chunk(f, i);
        const RWorldView *w;
        int a, b, k;

        if (ch->emitter != R_EMIT_WORLD || ch->size < sizeof *w) {
            continue;
        }
        w = render_chunk_payload(ch);
        for (a = 0; a < 3; a++) {
            c->eye[a] = (double)w->eye[a];
            c->t[a] = (double)w->view_t[a];
            for (b = 0; b < 3; b++) {
                /* (a power of two: the products and their sums round as the integers' do) */
                c->r[a][b] = (double)w->view_m[a][b] / 4096.0;
                for (k = 0; k < 4; k++) {
                    c->q[k][a][b] = (double)w->quarter[k][a][b] / 4096.0;
                }
            }
        }
        c->valid = 1;
        c->exact = 1;
        return 1;
    }
    return 0;
}

void render_camera_lerp(const RCamera *a, const RCamera *b, double s, RCamera *out) {
    RCamera c;
    double turn[3][3];
    int i, j, k;

    if (s == 1.0 || !a->valid) {
        *out = *b;
        return;
    }
    memset(&c, 0, sizeof c);
    c.valid = 1;
    for (i = 0; i < 3; i++) {
        c.eye[i] = a->eye[i] + (b->eye[i] - a->eye[i]) * s;
        c.t[i] = a->t[i] + (b->t[i] - a->t[i]) * s;
    }
    quat_matrix(quat_slerp(quat_of(a->r), quat_of(b->r), s), c.r);
    /* each quarter turn: b's view^T times b's turned view is the turn itself (whole numbers), turned by the
     * picture's view */
    for (k = 0; k < 4; k++) {
        mat_tmul(b->r, b->q[k], turn);
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                turn[i][j] = floor(turn[i][j] + 0.5);
            }
        }
        mat_mul(c.r, turn, c.q[k]);
    }
    *out = c;
}

/* signs (measured: docs/CONTROLS.md, the kbm_lead test): a view_rot.vy that grows turns the view left, a vx that
 * grows looks down */
#define TURN_YAW_SIGN (1.0)
#define TURN_PITCH_SIGN (1.0)

void render_camera_turn(RCamera *c, double yaw, double pitch) {
    double a = TURN_YAW_SIGN * yaw * (2.0 * 3.14159265358979323846 / 4096.0);
    double b = TURN_PITCH_SIGN * pitch * (2.0 * 3.14159265358979323846 / 4096.0);
    double ry[3][3] = { { cos(a), 0.0, sin(a) }, { 0.0, 1.0, 0.0 }, { -sin(a), 0.0, cos(a) } };
    double rx[3][3] = { { 1.0, 0.0, 0.0 }, { 0.0, cos(b), -sin(b) }, { 0.0, sin(b), cos(b) } };
    double r[3][3], turn[3][3];
    int i, j, k;

    if (!c->valid || (yaw == 0.0 && pitch == 0.0)) {
        return;
    }
    mat_mul(c->r, ry, r);   /* about the world's vertical: on the world side */
    mat_mul(rx, r, r);      /* about the camera's horizontal: on the camera side */
    for (k = 0; k < 4; k++) {
        mat_tmul(c->r, c->q[k], turn); /* the block's quarter turn (whole numbers) */
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                turn[i][j] = floor(turn[i][j] + 0.5);
            }
        }
        mat_mul(r, turn, c->q[k]);
    }
    memcpy(c->r, r, sizeof r);
    c->exact = 0;
}

void render_interp_lead(RInterp *ip, double yaw, double pitch) {
    if (ip->snap || !ip->view.valid || (yaw == 0.0 && pitch == 0.0)) {
        return;
    }
    render_camera_turn(&ip->view, yaw, pitch);
    ip->on = 1; /* (at t = 1 too: the models and the world through the turned view, at the latest tick's poses) */
}

void render_interp_flight(RInterp *ip, const RFrame *cur, const RFrame *prev) {
    const PortCinematicMotion *a, *b;
    double yaw, pitch;

    if (!ip->cur.valid || prev == NULL || (cur->flight.flight == 0 && prev->flight.flight == 0)) {
        return;
    }
    a = &prev->flight;
    b = &cur->flight;
    if (b->flight == 0 || (a->flight != 0 && a->flight != b->flight)) {
        ip->snap = 1; /* the flight ended (or a test placed the camera): a cut, no glide back to the player */
        ip->on = 0;
        ip->view = ip->cur;
        return;
    }
    if (a->flight == 0 || ip->snap || !ip->prev.valid) {
        return; /* (the first tick starts where the player's camera was) */
    }
    ip->view = ip->cur;
    port_cinematic_between(a, b, (double)ip->tcam, ip->view.eye, &yaw, &pitch);
    /* the game's camera turned from its whole angles to the flight's own */
    render_camera_turn(&ip->view, yaw - (double)b->whole_yaw, pitch - (double)b->whole_pitch);
    ip->view.exact = 0;
    ip->on = 1;
}

int render_seam_crossed(const RFrame *cur, const RFrame *prev) {
    return cur != NULL && prev != NULL && cur->seam.on && prev->seam.on && cur->seam.here.area != prev->seam.here.area &&
           cur->seam.here.area == prev->seam.there.area;
}

void render_interp_setup(RInterp *ip, const RFrame *cur, const RFrame *prev, float t, float tcam) {
    /* (versus mode's camera moves at most about 500 units a frame: more is its cut to the winner) */
    double cut = cur != NULL && cur->versus ? 1500.0 : R_SNAP_CAMERA_DIST, d2 = 0.0, mouse_yaw, mouse_pitch;
    RCamera from;
    int i;

    memset(ip, 0, sizeof *ip);
    ip->t = t;
    ip->tcam = tcam;
    render_camera_of(cur, &ip->cur);
    render_camera_of(prev, &ip->prev);
    if (prev != NULL && render_seam_crossed(cur, prev) && ip->prev.valid) {
        render_seam_camera(&prev->seam, &ip->prev, &ip->prev); /* (the last tick stood on the doorway's other side) */
    }
    ip->view = ip->cur;
    if (!ip->cur.valid || !ip->prev.valid || prev == NULL || (t >= 1.0f && tcam <= 1.0f)) {
        return; /* no camera to pair (no world, the first tick after a load or an area change), or the tick itself */
    }
    for (i = 0; i < 3; i++) {
        double d = ip->cur.eye[i] - ip->prev.eye[i];

        d2 += d * d;
    }
    /* The mouse can turn the view any way round in one tick. Slerped, a turn and a look at once go by the shortest arc,
     * which rolls the picture, and more than a quarter turn passed for a cut. So the last tick's camera is first given
     * the mouse's turn of this tick, and the picture's camera takes back the share of it still to come */
    mouse_yaw = (double)cur->mouse_yaw - (double)prev->mouse_yaw;
    mouse_pitch = (double)cur->mouse_pitch - (double)prev->mouse_pitch;
    from = ip->prev;
    render_camera_turn(&from, mouse_yaw, mouse_pitch);
    if (d2 > cut * cut || render_rotation_cos_half(ip->cur.r, from.r) < R_SNAP_CAMERA_TURN) {
        ip->snap = 1; /* a warp, a cut: the latest tick as it is */
        return;
    }
    ip->on = 1;
    render_camera_lerp(&from, &ip->cur, (double)tcam, &ip->view);
    render_camera_turn(&ip->view, mouse_yaw * ((double)tcam - 1.0), mouse_pitch * ((double)tcam - 1.0));
}

/* ---- seamless doors (docs/SEAMLESS.md) ------------------------------------------------------------ */

/* a camera of the `here` area as the `there` area has it, carried through the doorway: the way out becomes the way in */
void render_seam_camera(const RSeam *s, const RCamera *in, RCamera *out) {
    double n[2] = { s->here.axis[0], s->here.axis[1] }, m[2] = { -s->there.axis[0], -s->there.axis[1] };
    /* (x, z) of `here` to (x, z) of `there`: n to m, n turned a quarter to m turned a quarter */
    double xx = n[0] * m[0] + n[1] * m[1], xz = n[1] * m[0] - n[0] * m[1];
    double go[3][3] = { { xx, 0.0, xz }, { 0.0, 1.0, 0.0 }, { -xz, 0.0, xx } }, turn[3][3];
    RCamera c = *in;
    double d[3];
    int i, j, k;

    for (i = 0; i < 3; i++) {
        d[i] = in->eye[i] - s->here.at[i];
    }
    for (i = 0; i < 3; i++) {
        c.eye[i] = s->there.at[i] + go[i][0] * d[0] + go[i][1] * d[1] + go[i][2] * d[2];
    }
    for (i = 0; i < 3; i++) { /* r go^T */
        for (j = 0; j < 3; j++) {
            c.r[i][j] = in->r[i][0] * go[j][0] + in->r[i][1] * go[j][1] + in->r[i][2] * go[j][2];
        }
    }
    for (k = 0; k < 4; k++) {
        mat_tmul(in->r, in->q[k], turn); /* the block's quarter turn (whole numbers) */
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                turn[i][j] = floor(turn[i][j] + 0.5);
            }
        }
        mat_mul(c.r, turn, c.q[k]);
    }
    c.exact = 0;
    *out = c;
}

/* ---- poses -------------------------------------------------------------------------------------- */

/* a rotation and column scales, when m is one times the other (within 1%) */
static int pose_split(const double m[3][3], double rot[3][3], double sc[3]) {
    int i, j;
    double err = 0.0, big = 0.0;
    Quat q;
    double back[3][3];

    for (j = 0; j < 3; j++) {
        sc[j] = sqrt(m[0][j] * m[0][j] + m[1][j] * m[1][j] + m[2][j] * m[2][j]);
        if (sc[j] < 1e-6) {
            return 0;
        }
        for (i = 0; i < 3; i++) {
            back[i][j] = m[i][j] / sc[j];
        }
    }
    q = quat_of(back);
    quat_matrix(q, rot);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            double d = rot[i][j] * sc[j] - m[i][j];

            err += d * d;
            big += m[i][j] * m[i][j];
        }
    }
    return err <= big * 1e-4;
}

void render_pose_lerp(const RPose *a, const RPose *b, double s, RPose *out) {
    double ra[3][3], rb[3][3], sa[3], sb[3], r[3][3];
    RPose p;
    int i, j;

    if (s >= 1.0) {
        *out = *b;
        return;
    }
    if (s <= 0.0) {
        *out = *a;
        return;
    }
    for (i = 0; i < 3; i++) {
        p.t[i] = a->t[i] + (b->t[i] - a->t[i]) * s;
    }
    if (pose_split(a->m, ra, sa) && pose_split(b->m, rb, sb)) {
        quat_matrix(quat_slerp(quat_of(ra), quat_of(rb), s), r);
        for (j = 0; j < 3; j++) {
            double sc = sa[j] + (sb[j] - sa[j]) * s;

            for (i = 0; i < 3; i++) {
                p.m[i][j] = r[i][j] * sc;
            }
        }
    } else {
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                p.m[i][j] = a->m[i][j] + (b->m[i][j] - a->m[i][j]) * s;
            }
        }
    }
    *out = p;
}

/* camera = r (world - eye) + t: world = eye + r^T (camera - t) */
void render_pose_to_world(const RCamera *c, const RPose *in, RPose *out) {
    RPose p;
    double d[3];
    int i;

    mat_tmul(c->r, in->m, p.m);
    for (i = 0; i < 3; i++) {
        d[i] = in->t[i] - c->t[i];
    }
    for (i = 0; i < 3; i++) {
        p.t[i] = c->eye[i] + c->r[0][i] * d[0] + c->r[1][i] * d[1] + c->r[2][i] * d[2];
    }
    *out = p;
}

void render_pose_to_camera(const RCamera *c, const RPose *in, RPose *out) {
    RPose p;
    double d[3];
    int i;

    mat_mul(c->r, in->m, p.m);
    for (i = 0; i < 3; i++) {
        d[i] = in->t[i] - c->eye[i];
    }
    for (i = 0; i < 3; i++) {
        p.t[i] = c->t[i] + c->r[i][0] * d[0] + c->r[i][1] * d[1] + c->r[i][2] * d[2];
    }
    *out = p;
}
