/*
 * M2h: interpolation over the game's ticks (included by test_render.c; no GL). Records are fed at 20, 30 and
 * 60 Hz and at uneven intervals with a creature moving, the camera walking and turning at constant speeds; the
 * pictures of a simulated 240 Hz display must show them moving at those same constant speeds (no tick rate is
 * assumed anywhere), and the snap rules, the pairing of repeated identities and the tick's own pictures
 * (bit-identical to drawing without interpolation) are checked.
 */
#include <port/render_model.h>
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

/* >= 0: the creature's vertex z in the next records (its vertex animation; else 50 s) */
static int ti_vertex_z = -1;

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
                v[k].z = (short)(n == 0 ? ti_vertex_z >= 0 ? ti_vertex_z : (int)floor(50.0 * s) : 0); /* vertex-animated */
                v[k].pad = 0;
            }
        }
    }
    port_hook_frame_draw();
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

static TiPicture ti_picture(uint64_t now_ns) {
    const RFrame *cur = render_latest(), *prev = render_previous();
    RenderSettings set = ti_settings();
    RInterp ip;
    RDrawCtx ctx;
    TiPicture p;
    r_u32 i;
    float t = render_tick_factor(prev != NULL ? prev->tick_ns : 0, cur->tick_ns, now_ns, R_TICK_GAP_NS);

    memset(&p, 0, sizeof p);
    render_interp_setup(&ip, cur, prev, t, t);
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
    ti_run("uneven", uneven, (int)(sizeof uneven / sizeof uneven[0]), 0);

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
    /* a hitch (ticks 300 ms apart): no interpolation */
    ti_record(0.3, 0, 1, 300001000);
    p = ti_picture(310001000);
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
