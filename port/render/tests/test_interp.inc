/*
 * M2h: interpolation over the game's ticks (included by test_render.c; no GL). Records are fed at 20, 30 and
 * 60 Hz and at uneven intervals with a creature moving, the camera walking and turning at constant speeds; the
 * pictures of a simulated 240 Hz display must show them moving at those same constant speeds (no tick rate is
 * assumed anywhere), and the snap rules, the pairing of repeated identities and the tick's own pictures
 * (bit-identical to drawing without interpolation) are checked.
 */
#include <port/render_model.h>
#include <port/render_skeleton.h>
#include <port/render_world.h>

#define TI_PI 3.14159265358979

/* the scene at a time (seconds): the eye walks along x, the view turns, the creature walks along z */
typedef struct {
    double eye[3], yaw, pos[3];
} TiScene;

static TiScene ti_scene(double s, int jump) {
    TiScene c;

    c.eye[0] = 1000.0 + 600.0 * s + (jump ? 9000.0 : 0.0); /* 600 units a second (+ a warp) */
    c.eye[1] = -800.0;
    c.eye[2] = 2000.0;
    c.yaw = 0.6 * s; /* radians a second (a turn of about 34 degrees a second) */
    c.pos[0] = 3000.0;
    c.pos[1] = -400.0;
    c.pos[2] = 6000.0 + 900.0 * s; /* the creature: 900 units a second */
    return c;
}

/* the view rotation of a yaw (about y), as the GTE's 4096 = 1.0 */
static void ti_view(double yaw, double r[3][3]) {
    double c = cos(yaw), s = sin(yaw);

    memset(r, 0, 9 * sizeof(double));
    r[0][0] = c;
    r[0][2] = -s;
    r[1][1] = 1.0;
    r[2][0] = s;
    r[2][2] = c;
}

static short ti_s(double v) {
    return (short)floor(v * 4096.0 + 0.5);
}

/* the next records' RFrame.late (render.c's close_hook sets it in the game) */
static double ti_late;

/* the mouse's turn all told at the next records (RFrame.mouse_yaw, mouse_pitch), in the camera too */
static int ti_mouse_yaw, ti_mouse_pitch;

static void ti_mouse_hook(RFrame *f) {
    f->mouse_yaw = ti_mouse_yaw;
    f->mouse_pitch = ti_mouse_pitch;
}

/* >= 0: the creature's vertex z in the next records (its vertex animation; else 50 s) */
static int ti_vertex_z = -1;
/* the first of the creature's four vertices that has it (those before stay at 0) */
static int ti_vertex_from = 0;

/* a tick's record: the world chunk (camera only), the creature's part (a quad), a placement drawn twice, the
 * weapon in camera space */
static void ti_record(double s, int jump, int with_creature, uint64_t stamp_ns) {
    TiScene c = ti_scene(s, jump);
    double r[3][3], q[3][3];
    RWorldView *w;
    RModelPart *m;
    int k, i, j, n;

    port_hook_frame_begin();
    ti_view(c.yaw, r);
    w = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), sizeof *w);
    memset(w, 0, sizeof *w);
    for (i = 0; i < 3; i++) {
        w->eye[i] = (int)floor(c.eye[i] + 0.5);
        for (j = 0; j < 3; j++) {
            w->view_m[i][j] = ti_s(r[i][j]);
        }
    }
    for (k = 0; k < 4; k++) {
        ti_view(c.yaw + k * TI_PI / 2.0, q); /* (r times a quarter turn about y) */
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                w->quarter[k][i][j] = ti_s(q[i][j]);
            }
        }
    }
    w->h = 300;
    w->ofx = 160 << 16;
    w->ofy = 120 << 16;
    w->blocks = w->pvs = w->meshes = sizeof *w;
    w->size = sizeof *w;
    for (n = 0; n < 4; n++) {
        RId id;
        double pos[3];

        if (n == 0) {
            if (!with_creature) {
                continue;
            }
            id = R_ID(R_KIND_CREATURE, 3, 7, 0);
            memcpy(pos, c.pos, sizeof pos);
        } else if (n < 3) {
            id = R_ID(R_KIND_PLACEMENT, 1, 9, 0); /* the same identity twice: they pair in order */
            pos[0] = 2000.0 + 1000.0 * n + 300.0 * s * n;
            pos[1] = 0.0;
            pos[2] = 5000.0;
        } else {
            id = R_ID(R_KIND_HANDS, 0, 32, 0);
            pos[0] = 0;
            pos[1] = 0;
            pos[2] = 0;
        }
        m = render_rec_alloc(R_EMIT_MODEL, id,
            sizeof *m + 4 * sizeof(RWorldVec) + 4 * sizeof(RModelVertex) + sizeof(RWorldVec) + 2 * sizeof(RWorldFT4));
        memset(m, 0, sizeof *m);
        m->layer = n == 3 ? R_LAYER_HANDS : R_LAYER_SCENE;
        m->path = n == 0 ? R_PATH_MODEL : n < 3 ? R_PATH_EFFECT : R_PATH_MODEL;
        m->model = (r_u16)R_ID_MODEL(id);
        m->rgb[0] = m->rgb[1] = m->rgb[2] = 128;
        m->h = 300;
        m->far_z = 4096; /* (the PS1 look leaves out the faces beyond) */
        m->ofx = 160 << 16;
        m->ofy = 120 << 16;
        m->n_vertices = 4;
        m->vertices = sizeof *m;
        m->screen = sizeof *m + 4 * sizeof(RWorldVec);
        m->normals = m->screen + 4 * sizeof(RModelVertex);
        m->n_normals = 1;
        m->faces = m->normals + sizeof(RWorldVec);
        m->n_ft4 = 2;
        m->size = m->faces + 2 * sizeof(RWorldFT4);
        {
            /* a quad both ways round (one of them faces the camera), untextured semantics aside: a texture page */
            RWorldVec *nv = (RWorldVec *)(void *)((unsigned char *)m + m->normals);
            RWorldFT4 *f = (RWorldFT4 *)(void *)((unsigned char *)m + m->faces);

            nv->x = 0;
            nv->y = 0;
            nv->z = -4096;
            nv->pad = 0;
            memset(f, 0, 2 * sizeof *f);
            f[0].i0 = 0;
            f[0].i1 = 8;
            f[0].i2 = 16;
            f[0].i3 = 24;
            f[1].i0 = 8;
            f[1].i1 = 0;
            f[1].i2 = 24;
            f[1].i3 = 16;
        }
        for (i = 0; i < 3; i++) {
            if (n == 3) {
                /* the weapon: camera space, bobbing with time */
                m->tr[i] = i == 2 ? 400 : i == 1 ? (int)floor(100.0 + 200.0 * s + 0.5) : 50;
                for (j = 0; j < 3; j++) {
                    m->rt[i][j] = (short)(i == j ? 4096 : 0);
                }
            } else {
                double d[3] = { pos[0] - w->eye[0], pos[1] - w->eye[1], pos[2] - w->eye[2] };

                m->tr[i] = (int)floor(w->view_m[i][0] * d[0] / 4096.0 + w->view_m[i][1] * d[1] / 4096.0 +
                                      w->view_m[i][2] * d[2] / 4096.0 + 0.5);
                for (j = 0; j < 3; j++) {
                    m->rt[i][j] = w->view_m[i][j]; /* the model unrotated in the world */
                }
            }
        }
        {
            RWorldVec *v = (RWorldVec *)(void *)((unsigned char *)m + m->vertices);

            for (k = 0; k < 4; k++) {
                v[k].x = (short)(k & 1 ? 100 : -100);
                v[k].y = (short)(k & 2 ? 100 : -100);
                v[k].z = (short)(n != 0 ? 0 : ti_vertex_z < 0 ? (int)floor(50.0 * s) : k < ti_vertex_from ? 0 : ti_vertex_z);
                /* (vertex-animated) */
                v[k].pad = 0;
            }
        }
    }
    port_hook_frame_draw();
    ((RFrame *)render_latest())->late = ti_late;
    render_records_stamp(stamp_ns);
}

/* modern, interpolation on (render.c's defaults; render.c is not in the test) */
static RenderSettings ti_settings(void) {
    RenderSettings s;

    memset(&s, 0, sizeof s);
    s.mode = RENDER_NATIVE;
    s.filter_3d = RF_BILINEAR;
    s.draw_only = R_PATH_ALL;
    s.draw_distance = 1.0f;
    s.interpolate = 1;
    return s;
}

/* a picture at now_ns: the creature's world position, the eye, the yaw (from the picture's camera) */
typedef struct {
    double pos[3], eye[3], yaw, hand_y, place[2];
    int on, snap, pos_ok, place_n;
} TiPicture;

/* the mouse lead ti_picture puts on the picture's camera (render.c's draw_prims: the mouse's turn not yet in the
 * interpolated camera, in the game's units) */
static double ti_lead_yaw;

static TiPicture ti_picture(uint64_t now_ns) {
    const RFrame *cur, *prev;
    RenderSettings set = ti_settings();
    RInterp ip;
    RDrawCtx ctx;
    TiPicture p;
    r_u32 i;
    float t;

    render_records_at(now_ns, &cur, &prev);
    t = render_tick_factor(prev != NULL ? prev->tick_ns : 0, cur->tick_ns, now_ns, R_TICK_GAP_NS);
    memset(&p, 0, sizeof p);
    render_interp_setup(&ip, cur, prev, t, t);
    if (ti_lead_yaw != 0.0 && (ip.on || (!ip.snap && ip.view.valid && ip.prev.valid))) {
        render_interp_lead(&ip, ti_lead_yaw, 0.0);
    }
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = cur;
    ctx.prev = prev;
    ctx.t = t;
    ctx.settings = &set;
    ctx.wide = 1.0f;
    ctx.ip = &ip;
    p.on = ip.on;
    p.snap = ip.snap;
    memcpy(p.eye, ip.view.eye, sizeof p.eye);
    p.yaw = atan2(ip.view.r[2][0], ip.view.r[2][2]);
    for (i = 0; i < cur->chunk_count; i++) {
        const RChunk *c = render_chunk(cur, i);
        const RChunk *pc = render_find_pair_nth(prev, c->emitter, c->id, render_chunk_rank(cur, i));
        RPose cam, world;
        int ok = 0;

        if (c->emitter != R_EMIT_MODEL || !render_model_pose(&ctx, c, pc, &cam, &world, &ok)) {
            continue;
        }
        if (R_ID_KIND(c->id) == R_KIND_CREATURE && ok) {
            memcpy(p.pos, world.t, sizeof p.pos);
            p.pos_ok = 1;
        } else if (R_ID_KIND(c->id) == R_KIND_HANDS) {
            p.hand_y = cam.t[1];
        } else if (R_ID_KIND(c->id) == R_KIND_PLACEMENT && ok && p.place_n < 2) {
            p.place[p.place_n++] = world.t[0];
        }
    }
    return p;
}

/* ticks at `times` (seconds); pictures every 1/240 s from the second tick on. The picture shows the scene the
 * latest interval late (t = (now - latest) / (latest - previous)): at even intervals the creature, the eye and
 * the yaw move at their constant speeds, never backward, never still, never jumping; at uneven ones never backward
 * and never off that rule (a short interval after a long one jumps ahead, a long one after a short one holds) */
static void ti_run(const char *name, const double *times, int n, int even) {
    const double dt = 1.0 / 240.0;
    double now, last_z = -1e9, last_x = -1e9, last_yaw = -1e9;
    int k = 1, pictures = 0, back = 0, jumps = 0, off = 0, still = 0;

    render_records_reset();
    ti_record(times[0], 0, 1, (uint64_t)(times[0] * 1e9) + 1);
    ti_record(times[1], 0, 1, (uint64_t)(times[1] * 1e9) + 1);
    for (now = times[1]; now < times[n - 1]; now += dt) {
        TiPicture p;
        /* the time the picture shows: one interval (the latest pair's) behind */
        double shown;

        while (k + 1 < n && times[k + 1] <= now) {
            k++;
            ti_record(times[k], 0, 1, (uint64_t)(times[k] * 1e9) + 1);
        }
        shown = times[k - 1] + (now - times[k]);
        if (shown > times[k]) {
            shown = times[k]; /* (late: held at the latest) */
        }
        p = ti_picture((uint64_t)(now * 1e9) + 1);
        pictures++;
        if (!p.pos_ok) {
            off++;
            continue;
        }
        {
            TiScene e = ti_scene(shown, 0);

            if (fabs(p.pos[2] - e.pos[2]) > 2.0 || fabs(p.pos[0] - e.pos[0]) > 2.0 || fabs(p.eye[0] - e.eye[0]) > 1.0 ||
                    fabs(p.yaw - e.yaw) > 0.002) {
                off++;
                if (off < 4) {
                    fprintf(stderr, "  %s at %.4f: z %.1f (want %.1f) eye %.1f (%.1f) yaw %.4f (%.4f)\n", name, now,
                        p.pos[2], e.pos[2], p.eye[0], e.eye[0], p.yaw, e.yaw);
                }
            }
        }
        if (last_z > -1e8) {
            double dz = p.pos[2] - last_z, dx = p.eye[0] - last_x, dy = p.yaw - last_yaw;

            back += dz < -0.01 || dx < -0.01 || dy < -1e-5;
            jumps += dz > 900.0 * dt * 1.5 + 1.0 || dx > 600.0 * dt * 1.5 + 1.0;
            still += fabs(dy) < 1e-6;
        }
        last_z = p.pos[2];
        last_x = p.eye[0];
        last_yaw = p.yaw;
    }
    if (!even) {
        printf("render interp %s: %d pictures, %d jumps ahead, %d held (uneven ticks)\n", name, pictures, jumps, still);
        jumps = still = 0;
    }
    CHECK(pictures > 20 && off == 0 && back == 0 && jumps == 0 && still == 0,
        "%s: %d pictures, %d off the constant speed, %d backward, %d jumps, %d still while turning", name, pictures,
        off, back, jumps, still);
}

/* a game speed whose ticks are not whole vblanks (port/sdk/tick_clock.h): tick k's scene is k even ticks on, its record
 * comes at vblank floor(k * 300 / percent) and belongs later (RFrame.late). The pictures, at `hz`, must move at one
 * speed: each shows the scene one tick behind its time, none waits for a record that is not there */
static void ti_speed(int percent, int hz) {
    const double vb = (double)RENDER_VBLANK_NS / 1e9, rate = port_tick_rate(percent),
                 tick = PORT_TICK_RATE_VBLANKS / rate;
    const double dt = 1.0 / hz;
    double now, worst = 0.0, last = -1.0;
    int k = 1, pictures = 0, off = 0, bad_records = 0;

    render_records_reset();
    ti_late = 0.0;
    ti_record(0.0, 0, 1, 1);
#define TI_ARRIVAL(n) ((double)((n) * PORT_TICK_RATE_VBLANKS / port_tick_rate(percent)))
    ti_late = tick - TI_ARRIVAL(1);
    ti_record(tick * vb, 0, 1, (uint64_t)(TI_ARRIVAL(1) * vb * 1e9 + 0.5) + 1);
    for (now = (tick + 1.0) * vb; now < 3.0; now += dt) {
        TiPicture p;

        while (TI_ARRIVAL(k + 1) * vb <= now) {
            k++;
            ti_late = k * tick - TI_ARRIVAL(k);
            ti_record(k * tick * vb, 0, 1, (uint64_t)(TI_ARRIVAL(k) * vb * 1e9 + 0.5) + 1);
        }
        p = ti_picture((uint64_t)(now * 1e9) + 1);
        bad_records += !p.on && fabs(now / vb - floor(now / vb / tick + 0.5) * tick) > 1e-3; /* (t clamped) */
        off += fabs(p.eye[0] - ti_scene(now - tick * vb, 0).eye[0]) > 1.01 ||
               fabs(p.yaw - ti_scene(now - tick * vb, 0).yaw) > 0.001;
        if (last >= 0.0) {
            worst = fmax(worst, fabs(p.eye[0] - last - 600.0 * dt));
        }
        last = p.eye[0];
        pictures++;
    }
    ti_late = 0.0;
#undef TI_ARRIVAL
    /* (an eye in whole units: a step is at most one unit's rounding a tick off, shared among the tick's pictures) */
    CHECK(pictures > 100 && off == 0 && bad_records == 0 && worst < 1.01 * 60.0 / (tick * hz) + 0.01,
        "%d%% at %d Hz: %d pictures, %d off, %d held, the worst step %.3f off", percent, hz, pictures, off, bad_records, worst);
}

/* a tick's record of the camera alone, turned by the mouse from straight ahead: the look over the turn, as the game's */
static void ti_mouse_record(int yaw, int pitch, uint64_t stamp_ns) {
    const double unit = 2.0 * TI_PI / 4096.0;
    double c = cos(pitch * unit), s = sin(pitch * unit), turn[3][3], r[3][3];
    RWorldView *w;
    int k, i, j;

    port_hook_frame_begin();
    w = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), sizeof *w);
    memset(w, 0, sizeof *w);
    for (k = 0; k < 4; k++) {
        ti_view(-yaw * unit + k * TI_PI / 2.0, turn);
        for (j = 0; j < 3; j++) {
            r[0][j] = turn[0][j];
            r[1][j] = c * turn[1][j] - s * turn[2][j];
            r[2][j] = s * turn[1][j] + c * turn[2][j];
        }
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                w->quarter[k][i][j] = ti_s(r[i][j]);
                if (k == 0) {
                    w->view_m[i][j] = ti_s(r[i][j]);
                }
            }
        }
    }
    w->blocks = w->pvs = w->meshes = w->size = sizeof *w;
    ti_mouse_yaw = yaw;
    ti_mouse_pitch = pitch;
    port_hook_frame_draw();
    render_records_stamp(stamp_ns);
}

/* the mouse whipped round: a turn and a look at once, any size in one tick. Every picture is on its way there by the
 * mouse's own yaw and pitch: no roll, and no cut (a turn past a quarter, which the tick's cameras alone look like) */
static void ti_whip(int yaw, int pitch_from, int pitch_to) {
    const double unit = 2.0 * TI_PI / 4096.0;
    const RFrame *cur, *prev;
    int step;

    render_frame_close_hook = ti_mouse_hook;
    render_records_reset();
    ti_mouse_record(100, pitch_from, 1000);
    ti_mouse_record(100 + yaw, pitch_to, 50001000);
    render_records_at(60001000, &cur, &prev);
    for (step = 0; step < 10; step++) {
        double t = step / 10.0, turn = (100 + yaw * t) * unit, look = (pitch_from + (pitch_to - pitch_from) * t) * unit;
        RInterp ip;

        render_interp_setup(&ip, cur, prev, (float)t, (float)t);
        CHECK(ip.on && !ip.snap, "the mouse's %d units in a tick are no cut", yaw);
        CHECK(fabs(ip.view.r[0][1]) < 0.002, "%d units, t %.1f: rolled by %.4f", yaw, t, ip.view.r[0][1]);
        CHECK(fabs(ip.view.r[0][0] - cos(turn)) < 0.003 && fabs(ip.view.r[0][2] - sin(turn)) < 0.003,
            "%d units, t %.1f: the turn", yaw, t);
        CHECK(fabs(ip.view.r[2][1] - sin(look)) < 0.003, "%d units, t %.1f: the look", yaw, t);
    }
    render_frame_close_hook = NULL;
}

static void test_interp(void) {
    double t20[40], t30[40], t60[60], uneven[] = { 0.0, 0.050, 0.100, 0.183, 0.233, 0.250, 0.300, 0.383, 0.400,
                                                    0.467, 0.517, 0.600, 0.650 };
    int i;
    TiPicture p;
    RenderSettings set = ti_settings();
    RDrawList l1, l2;
    RDrawOut o1, o2;
    RDrawCtx ctx;
    RInterp ip;

    render_records_init();
    for (i = 0; i < 40; i++) {
        t20[i] = i / 20.0;
        t30[i] = i / 30.0;
    }
    for (i = 0; i < 60; i++) {
        t60[i] = i / 60.0;
    }
    /* constant speeds stay constant at any logic rate, and at uneven intervals (12-60 Hz mixed) */
    ti_run("20 Hz", t20, 40, 1);
    ti_run("30 Hz", t30, 40, 1);
    ti_run("60 Hz", t60, 60, 1);
    for (i = PORT_GAME_SPEED_MIN; i <= PORT_GAME_SPEED_MAX; i += 1) {
        ti_speed(i, 60);
        ti_speed(i, 240);
    }
    ti_run("uneven", uneven, (int)(sizeof uneven / sizeof uneven[0]), 0);
    ti_whip(300, 0, 0);
    ti_whip(900, 500, -500);
    ti_whip(-1500, -700, 700); /* (more than a quarter turn in the tick) */
    ti_whip(5000, 200, -650);  /* (and more than a whole one) */

    /* the weapon (camera space) lerps by slot; the placement drawn twice pairs in order (each its own way) */
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    ti_record(0.05, 0, 1, 50001000);
    p = ti_picture(75001000);
    CHECK(p.on && fabs(p.hand_y - (100.0 + 200.0 * 0.025)) < 1.0, "the hands lerp in camera space: %.2f", p.hand_y);
    CHECK(p.place_n == 2 && fabs(p.place[0] - (3000.0 + 300.0 * 0.025)) < 2.0 &&
              fabs(p.place[1] - (4000.0 + 600.0 * 0.025)) < 2.0,
        "a repeated identity pairs in order: %.1f %.1f", p.place[0], p.place[1]);

    /* snaps: a warp (the eye jumps 9000), a new identity (the creature appears: its latest pose), a load (the
     * records reset: no previous record) */
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    ti_record(0.05, 1, 1, 50001000);
    p = ti_picture(75001000);
    CHECK(p.snap && !p.on && fabs(p.eye[0] - ti_scene(0.05, 1).eye[0]) < 1.0, "a warp snaps to the latest tick");
    render_records_reset();
    ti_record(0.0, 0, 0, 1000);
    ti_record(0.05, 0, 1, 50001000);
    p = ti_picture(75001000);
    CHECK(p.on && p.pos_ok && fabs(p.pos[2] - ti_scene(0.05, 0).pos[2]) < 2.0 &&
              fabs(p.eye[0] - ti_scene(0.025, 0).eye[0]) < 1.0,
        "a new identity: its latest pose, seen from the interpolated camera (z %.1f)", p.pos[2]);
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    p = ti_picture(25001000);
    CHECK(!p.on && !p.snap, "after a load (no previous record): the tick as it is");
    /* the mouse lead at t = 1 (12-13: the next record is late, as when a frame cap's slot overran the vblank, or
     * a hitch): the picture keeps the lead, turned from the latest tick's camera, the models at their latest poses
     * through it. Dropped there, the picture fell back by the whole lead (here 40 units, 3.5 degrees) for one
     * picture and turned forward again at the next: the ghost picture */
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    ti_record(0.05, 0, 1, 50001000);
    {
        const double unit = 2.0 * TI_PI / 4096.0;
        double cur_yaw = ti_scene(0.05, 0).yaw;
        TiPicture before, held, still, warp;

        ti_lead_yaw = 40.0;
        before = ti_picture(99001000); /* t = 0.98 */
        ti_lead_yaw = 40.5;            /* (the mouse turned on a little) */
        held = ti_picture(101001000);  /* t = 1: the next tick is late */
        ti_lead_yaw = 0.0;
        still = ti_picture(101001000);
        CHECK(held.on && fabs(fabs(held.yaw - cur_yaw) - 40.5 * unit) < 1e-4,
            "the lead at t = 1: the latest tick's camera turned by it (%.5f from %.5f)", held.yaw, cur_yaw);
        CHECK(fabs(held.yaw - before.yaw) < 3.0 * unit,
            "the lead at t = 1 does not fall back: %.5f after %.5f", held.yaw, before.yaw);
        CHECK(held.pos_ok && fabs(held.pos[2] - ti_scene(0.05, 0).pos[2]) < 2.0,
            "the lead at t = 1: the creature at its latest pose (z %.1f)", held.pos[2]);
        CHECK(!still.on && fabs(still.yaw - cur_yaw) < 1e-4, "no lead at t = 1: the tick as it is (exact)");
        render_records_reset();
        ti_record(0.0, 0, 1, 1000);
        ti_record(0.05, 1, 1, 50001000);
        ti_lead_yaw = 40.0;
        warp = ti_picture(75001000);
        ti_lead_yaw = 0.0;
        CHECK(warp.snap && !warp.on && fabs(warp.yaw - cur_yaw) < 1e-4, "a warp snaps: no lead");
    }
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    p = ti_picture(25001000);
    /* the slowest tick (16 vblanks, 100% in the slowest slow motion) is none; a hitch (ticks 400 ms apart) is */
    ti_record(0.267, 0, 1, 267001000);
    p = ti_picture(300001000);
    CHECK(p.on, "the slowest tick is interpolated");
    ti_record(0.667, 0, 1, 667001000);
    p = ti_picture(700001000);
    CHECK(!p.on, "a hitch longer than the gap: the latest tick");

    /* the tick's own picture (t = 1) is bit-identical to one drawn without interpolation */
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    ti_record(0.05, 0, 1, 50001000);
    memset(&l1, 0, sizeof l1);
    memset(&l2, 0, sizeof l2);
    memset(&o1, 0, sizeof o1);
    memset(&o2, 0, sizeof o2);
    l1.path_mask = l2.path_mask = R_PATH_ALL;
    memset(&ctx, 0, sizeof ctx);
    ctx.cur = render_latest();
    ctx.prev = render_previous();
    ctx.t = 1.0f;
    ctx.settings = &set;
    ctx.wide = 1.0f;
    render_build(&ctx, &l1, &o1);
    render_interp_setup(&ip, ctx.cur, ctx.prev, 1.0f, 1.0f);
    ctx.ip = &ip;
    render_build(&ctx, &l2, &o2);
    CHECK(l1.count == l2.count && l1.count > 0 && memcmp(l1.prims, l2.prims, (size_t)l1.count * sizeof *l1.prims) == 0,
        "t = 1: the same primitives as without interpolation (%d, %d)", l1.count, l2.count);
    /* halfway: the creature's quad moved */
    render_interp_setup(&ip, ctx.cur, ctx.prev, 0.5f, 0.5f);
    ctx.t = 0.5f;
    render_build(&ctx, &l2, &o2);
    CHECK(l1.count == l2.count && memcmp(l1.prims, l2.prims, (size_t)l1.count * sizeof *l1.prims) != 0,
        "t = 0.5: the primitives moved");
    /* the creature's vertices jump 4000 (its animation restarted: area 6's falling corpses go back up to the
     * ceiling in one tick): halfway, its latest vertices (as if the previous tick had them), not lerped up there */
    render_records_reset();
    ti_vertex_z = 0;
    ti_record(0.0, 0, 1, 1000);
    ti_vertex_z = 4000;
    ti_record(0.05, 0, 1, 50001000);
    ctx.cur = render_latest();
    ctx.prev = render_previous();
    render_interp_setup(&ip, ctx.cur, ctx.prev, 0.5f, 0.5f);
    render_build(&ctx, &l1, &o1);
    render_records_reset();
    ti_record(0.0, 0, 1, 1000);
    ti_record(0.05, 0, 1, 50001000);
    ti_vertex_z = -1;
    ctx.cur = render_latest();
    ctx.prev = render_previous();
    render_interp_setup(&ip, ctx.cur, ctx.prev, 0.5f, 0.5f);
    render_build(&ctx, &l2, &o2);
    CHECK(l1.count == l2.count && l1.count > 0 && memcmp(l1.prims, l2.prims, (size_t)l1.count * sizeof *l1.prims) == 0,
        "vertices that jump are not lerped: the latest tick's (%d, %d)", l1.count, l2.count);
    free(l1.prims);
    free(l1.seq);
    free(l2.prims);
    free(l2.seq);
    free(o1.verts);
    free(o1.batches);
    free(o2.verts);
    free(o2.batches);
    render_records_reset();
}

/* ---- shapes and skeletons (port/render/render_skeleton.c) ---- */

/* the primitives halfway between two ticks of the creature, its vertices from the `from`-th on at z0, then at z1 */
static void ts_shape(int from, int z0, int z1, int ps1_look, RDrawList *l) {
    RenderSettings set = ti_settings();
    RDrawOut o;
    RDrawCtx ctx;
    RInterp ip;

    set.ps1_look = ps1_look;
    render_records_reset();
    ti_vertex_from = from;
    ti_vertex_z = z0;
    ti_record(0.0, 0, 1, 1000);
    ti_vertex_z = z1;
    ti_record(0.05, 0, 1, 50001000);
    ti_vertex_z = -1;
    ti_vertex_from = 0;
    memset(l, 0, sizeof *l);
    memset(&o, 0, sizeof o);
    memset(&ctx, 0, sizeof ctx);
    l->path_mask = R_PATH_ALL;
    ctx.cur = render_latest();
    ctx.prev = render_previous();
    ctx.t = 0.5f;
    ctx.settings = &set;
    ctx.wide = 1.0f;
    render_interp_setup(&ip, ctx.cur, ctx.prev, 0.5f, 0.5f);
    ctx.ip = &ip;
    render_build(&ctx, l, &o);
    free(o.verts);
    free(o.batches);
}

static int ts_same(const RDrawList *a, const RDrawList *b) {
    return a->count == b->count && a->count > 0 && memcmp(a->prims, b->prims, (size_t)a->count * sizeof *a->prims) == 0;
}

static void ts_free(RDrawList *l) {
    free(l->prims);
    free(l->seq);
}

static void test_shapes(void) {
    int ps1_look;

    for (ps1_look = 0; ps1_look < 2; ps1_look++) {
        RDrawList moved, still;

        ts_shape(0, 0, 400, ps1_look, &moved);
        ts_shape(0, 200, 200, ps1_look, &still);
        CHECK(ts_same(&moved, &still), "a shape halfway between the ticks' (PS1 look %d)", ps1_look);
        ts_free(&moved);
        ts_free(&still);
        /* a creature that stays and throws half of itself out: a bite, no jump */
        ts_shape(2, 0, 4000, ps1_look, &moved);
        ts_shape(2, 2000, 2000, ps1_look, &still);
        CHECK(ts_same(&moved, &still), "a fast bite is between the ticks too (PS1 look %d)", ps1_look);
        ts_free(&moved);
        ts_free(&still);
        ts_shape(0, 0, 4000, ps1_look, &moved);
        ts_shape(0, 4000, 4000, ps1_look, &still);
        CHECK(ts_same(&moved, &still), "a shape that jumps whole: the latest tick's (PS1 look %d)", ps1_look);
        ts_free(&moved);
        ts_free(&still);
    }
}

/* a creature of two joints: an arm that turns about its shoulder, and the hand 4000 units out on it */
#define TS_REACH 4000
enum { TS_HAND = 0, TS_ARM = 1, TS_JOINTS = 2 }; /* (the child first: a clip's nodes come in any order) */

typedef struct {
    int x;                     /* where it stands */
    double arm, arm_next;      /* the arm's angle in the pose shown and in the next, in degrees */
    int way;                   /* RSkeleton.way */
    int hand_key;
    int arm_parent;
    int hand_faces_view;
} TsTick;

static void ts_turn(double degrees, short m[3][3]) {
    double a = degrees * TI_PI / 180.0;

    memset(m, 0, 9 * sizeof(short));
    m[0][0] = m[1][1] = ti_s(cos(a));
    m[0][1] = ti_s(-sin(a));
    m[1][0] = ti_s(sin(a));
    m[2][2] = 4096;
}

static void ts_record(const TsTick *c, uint64_t stamp_ns) {
    RWorldView *w;
    RSkeleton *s;
    RSkeletonJoint *j;
    RModelPart *m;
    int i;

    port_hook_frame_begin();
    w = render_rec_alloc(R_EMIT_WORLD, R_ID(R_KIND_WORLD, 0, 0, 0), sizeof *w);
    memset(w, 0, sizeof *w);
    for (i = 0; i < 3; i++) {
        w->view_m[i][i] = 4096;
    }
    w->blocks = w->pvs = w->meshes = w->size = sizeof *w;
    s = render_rec_alloc(R_EMIT_SKELETON, R_ID(R_KIND_CREATURE, 3, 0, 0), sizeof *s + TS_JOINTS * sizeof *j);
    memset(s, 0, sizeof *s + TS_JOINTS * sizeof *j);
    s->count = TS_JOINTS;
    s->model = 7;
    s->way = c->way;
    s->root.t[0] = c->x;
    s->root.t[2] = 9000;
    ts_turn(0.0, s->root.m);
    j = (RSkeletonJoint *)(void *)(s + 1);
    j[TS_ARM].key = 5;
    j[TS_ARM].parent = (short)c->arm_parent;
    ts_turn(c->arm, j[TS_ARM].now.m);
    ts_turn(c->arm_next, j[TS_ARM].next.m);
    j[TS_HAND].key = c->hand_key;
    j[TS_HAND].parent = TS_ARM;
    j[TS_HAND].faces_view = (r_u8)c->hand_faces_view;
    ts_turn(0.0, j[TS_HAND].now.m);
    j[TS_HAND].now.t[0] = TS_REACH;
    j[TS_HAND].next = j[TS_HAND].now;
    m = render_rec_alloc(R_EMIT_MODEL, R_ID(R_KIND_CREATURE, 3, 7, 0), sizeof *m);
    memset(m, 0, sizeof *m);
    m->model = 7;
    m->joint = TS_HAND + 1;
    m->size = sizeof *m;
    ts_turn(c->arm, m->rt);
    m->tr[0] = c->x + (int)floor(TS_REACH * cos(c->arm * TI_PI / 180.0) + 0.5);
    m->tr[1] = (int)floor(TS_REACH * sin(c->arm * TI_PI / 180.0) + 0.5);
    m->tr[2] = 9000;
    port_hook_frame_draw();
    render_records_stamp(stamp_ns);
}

/* the hand in the picture t of the way from tick a to tick b (a NULL: b is the first) */
static RPose ts_hand(const TsTick *a, const TsTick *b, float t) {
    RenderSettings set = ti_settings();
    const RChunk *c;
    RInterp ip;
    RDrawCtx ctx;
    RPose cam, world;
    int ok = 0;

    render_records_reset();
    if (a != NULL) {
        ts_record(a, 1000);
    }
    ts_record(b, 50001000);
    memset(&ctx, 0, sizeof ctx);
    memset(&cam, 0, sizeof cam);
    ctx.cur = render_latest();
    ctx.prev = a != NULL ? render_previous() : NULL;
    ctx.t = t;
    ctx.settings = &set;
    render_interp_setup(&ip, ctx.cur, ctx.prev, t, t);
    ctx.ip = &ip;
    c = render_find_pair(ctx.cur, R_EMIT_MODEL, R_ID(R_KIND_CREATURE, 3, 7, 0));
    CHECK(render_model_pose(&ctx, c, render_find_pair(ctx.prev, R_EMIT_MODEL, c->id), &cam, &world, &ok) && ok,
        "the hand's pose");
    return cam;
}

static int ts_at(const RPose *p, double x, double degrees) {
    double a = degrees * TI_PI / 180.0;

    return fabs(p->t[0] - (x + TS_REACH * cos(a))) < 4.0 && fabs(p->t[1] - TS_REACH * sin(a)) < 4.0;
}

static void test_skeleton(void) {
    const TsTick rest = { 0, 0.0, 0.0, 0, 6, -1, 0 };
    TsTick a = rest, b = rest;
    RPose p;

    test_shapes();
    /* a fast swing: the hand goes 5,657 units in the tick, on its arc and at the arm's length */
    b.arm = b.arm_next = 90.0;
    p = ts_hand(&a, &b, 0.5f);
    CHECK(ts_at(&p, 0.0, 45.0), "a swing goes in an arc: %.0f %.0f", p.t[0], p.t[1]);
    /* the clip shows the same pose in both ticks, a quarter and three quarters of the way to the next */
    a.arm_next = b.arm_next = 40.0;
    b.arm = 0.0;
    a.way = 1024;
    b.way = 3072;
    p = ts_hand(&a, &b, 0.5f);
    CHECK(ts_at(&p, 0.0, 20.0), "a pose held by the clip moves on: %.0f %.0f", p.t[0], p.t[1]);
    p = ts_hand(&a, &b, 1.0f);
    CHECK(ts_at(&p, 0.0, 30.0), "and stands at the tick where the next tick's pictures start: %.0f %.0f", p.t[0], p.t[1]);
    p = ts_hand(NULL, &b, 1.0f);
    CHECK(ts_at(&p, 0.0, 30.0), "also with no tick before it: %.0f %.0f", p.t[0], p.t[1]);
    /* the whole creature somewhere else: a cut; a run is none */
    a = b = rest;
    b.x = 5000;
    p = ts_hand(&a, &b, 0.5f);
    CHECK(ts_at(&p, 5000.0, 0.0), "a creature that is somewhere else is a cut: %.0f", p.t[0]);
    b.x = 1000;
    p = ts_hand(&a, &b, 0.5f);
    CHECK(ts_at(&p, 500.0, 0.0), "a creature that runs is not: %.0f", p.t[0]);
    /* a joint the tick before had not: it goes along with the arm it hangs on */
    b.arm = b.arm_next = 90.0;
    b.hand_key = 8;
    p = ts_hand(&a, &b, 0.5f);
    CHECK(ts_at(&p, 500.0, 45.0), "a new joint goes with its parent: %.0f %.0f", p.t[0], p.t[1]);
    /* one the game turns to the viewer: its place is the joint's, its rotation the recorded part's */
    b.hand_key = 6;
    b.hand_faces_view = 1;
    p = ts_hand(&a, &b, 0.5f);
    CHECK(ts_at(&p, 500.0, 45.0) && fabs(p.m[1][0] - 1.0) < 1e-3, "one facing the viewer keeps its rotation: %.0f %.0f, %.3f",
        p.t[0], p.t[1], p.m[1][0]);
    /* joints that hang on each other: no pose from them, the part goes on its own */
    b = rest;
    b.arm_parent = TS_HAND;
    p = ts_hand(&a, &b, 1.0f);
    CHECK(ts_at(&p, 0.0, 0.0), "a ring of joints is left out: %.0f %.0f", p.t[0], p.t[1]);
    render_records_reset();
}
