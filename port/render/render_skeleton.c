/*
 * Skeletal models between the ticks (port/include/port/render_skeleton.h; docs/M2_HIGHFPS.md section 12). Host code.
 *
 * The R_EMIT_SKELETON emitter draws nothing: it poses its owner's joints for the picture, and the owner's parts, whose
 * chunks follow, take their places from there (render_skeleton_part).
 *
 * - A tick's pose is where the clip's frame is between two of its poses, not the last one reached: a clip with fewer
 *   poses than ticks moves in every tick.
 * - Between two ticks every joint turns and moves against its parent, so a limb swings about the joint it hangs on, in
 *   an arc and in one piece, however far its end goes. Only a model that is itself somewhere else is a cut.
 */
#include <math.h>
#include <string.h>

#include <port/render_skeleton.h>
#include "render.h"

typedef struct {
    int key;
    int parent;
    int faces_view;
    RPose shown; /* in the world (the hands: in camera space), in the pose the tick shows */
    RPose at;    /* the same, where the clip's frame is */
    RPose local; /* `at` against its parent */
} TickJoint;

typedef struct {
    int count;
    int model;
    RPose root;
    TickJoint joints[R_SKELETON_ROOM];
} TickSkeleton;

/* the skeleton posed last: its parts' chunks follow it */
static struct {
    RId id; /* 0: none */
    int count;
    int in_camera; /* the hands: `pose` is in camera space */
    RPose pose[R_SKELETON_ROOM];
} posed;

/* the two ticks', in work */
static TickSkeleton latest, before;

static void pose_of(const RJointPose *j, RPose *p) {
    int i, k;

    for (i = 0; i < 3; i++) {
        p->t[i] = (double)j->t[i];
        for (k = 0; k < 3; k++) {
            p->m[i][k] = (double)j->m[i][k] / 4096.0;
        }
    }
}

/* `in`, against `parent`, where `parent` is */
static void pose_under(const RPose *parent, const RPose *in, RPose *out) {
    RPose p;
    int i, j;

    for (i = 0; i < 3; i++) {
        const double *r = parent->m[i];

        for (j = 0; j < 3; j++) {
            p.m[i][j] = r[0] * in->m[0][j] + r[1] * in->m[1][j] + r[2] * in->m[2][j];
        }
        p.t[i] = parent->t[i] + r[0] * in->t[0] + r[1] * in->t[1] + r[2] * in->t[2];
    }
    *out = p;
}

/* the joints' places with every parent before its children. The record's order is the clip's, which is another; a joint
 * whose parents lead back to it (no clip of the disc) is left out */
static int parents_first(const RSkeletonJoint *joints, int count, short order[R_SKELETON_ROOM]) {
    unsigned char placed[R_SKELETON_ROOM] = { 0 };
    int n = 0, last, i;

    do {
        last = n;
        for (i = 0; i < count; i++) {
            int parent = joints[i].parent;

            if (!placed[i] && (parent < 0 || (parent < count && placed[parent]))) {
                placed[i] = 1;
                order[n++] = (short)i;
            }
        }
    } while (n > last && n < count);
    return n;
}

/* the chunk's skeleton through its tick's camera (NULL: left in camera space); 0: no skeleton */
static int tick_skeleton(const RChunk *chunk, const RCamera *camera, TickSkeleton *to) {
    const RSkeleton *s = render_chunk_payload(chunk);
    const RSkeletonJoint *joints = (const RSkeletonJoint *)(const void *)(s + 1);
    short order[R_SKELETON_ROOM];
    int n, k;

    if (chunk->size < sizeof *s || s->count > R_SKELETON_ROOM ||
            (chunk->size - sizeof *s) / sizeof *joints < s->count) {
        return 0;
    }
    to->count = (int)s->count;
    to->model = s->model;
    pose_of(&s->root, &to->root);
    if (camera != NULL) {
        render_pose_to_world(camera, &to->root, &to->root);
    }
    for (k = 0; k < to->count; k++) {
        to->joints[k].key = -1;
    }
    n = parents_first(joints, to->count, order);
    for (k = 0; k < n; k++) {
        const RSkeletonJoint *j = &joints[order[k]];
        TickJoint *o = &to->joints[order[k]];
        const TickJoint *parent = j->parent >= 0 ? &to->joints[j->parent] : NULL;
        RPose now, next;

        o->key = j->key;
        o->parent = j->parent;
        o->faces_view = j->faces_view;
        pose_of(&j->now, &now);
        o->local = now;
        if (s->way > 0 && memcmp(&j->now, &j->next, sizeof j->now) != 0) {
            pose_of(&j->next, &next);
            render_pose_lerp(&now, &next, (double)s->way / R_SKELETON_WAY, &o->local);
        }
        pose_under(parent != NULL ? &parent->shown : &to->root, &now, &o->shown);
        pose_under(parent != NULL ? &parent->at : &to->root, &o->local, &o->at);
    }
    return 1;
}

static const TickJoint *joint_by_key(const TickSkeleton *s, int key, int likely) {
    int i;

    if (likely < s->count && s->joints[likely].key == key) {
        return &s->joints[likely];
    }
    for (i = 0; i < s->count; i++) {
        if (s->joints[i].key == key) {
            return &s->joints[i];
        }
    }
    return NULL;
}

static int parent_key(const TickSkeleton *s, const TickJoint *j) {
    return j->parent >= 0 ? s->joints[j->parent].key : -1;
}

/* joint `i` of the latest tick, s of the way there from the tick before (`before`; NULL: the latest tick's); its parent
 * is posed already */
static void joint_between(int i, const TickSkeleton *from, double s, const RPose *root) {
    const TickJoint *b = &latest.joints[i], *a = from != NULL ? joint_by_key(from, b->key, i) : NULL;
    RPose local = b->local;

    if (a != NULL && parent_key(from, a) != parent_key(&latest, b)) {
        render_pose_lerp(&a->at, &b->at, s, &posed.pose[i]); /* (hung on another joint: from where it was) */
        return;
    }
    if (a != NULL) {
        render_pose_lerp(&a->local, &b->local, s, &local);
    }
    pose_under(b->parent >= 0 ? &posed.pose[b->parent] : root, &local, &posed.pose[i]);
}

static int moved_far(const RPose *a, const RPose *b) {
    double d[3] = { b->t[0] - a->t[0], b->t[1] - a->t[1], b->t[2] - a->t[2] };

    return d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > R_SNAP_PART_DIST * R_SNAP_PART_DIST;
}

void render_skeleton_pose(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev) {
    const RInterp *ip = ctx->ip;
    const RSkeleton *recorded = render_chunk_payload(chunk);
    const RSkeletonJoint *joints = (const RSkeletonJoint *)(const void *)(recorded + 1);
    int in_camera = R_ID_KIND(chunk->id) == R_KIND_HANDS, k, n;
    const TickSkeleton *from = NULL;
    short order[R_SKELETON_ROOM];
    RPose root;
    double s = 1.0;

    posed.id = 0;
    if (ip == NULL || (!in_camera && !ip->cur.valid) || !tick_skeleton(chunk, in_camera ? NULL : &ip->cur, &latest)) {
        return;
    }
    if (ip->on && !ip->snap && prev != NULL && (in_camera || ip->prev.valid) &&
            tick_skeleton(prev, in_camera ? NULL : &ip->prev, &before) && before.model == latest.model &&
            !moved_far(&before.root, &latest.root)) {
        from = &before;
        s = (double)ip->t;
    }
    root = latest.root;
    if (from != NULL) {
        render_pose_lerp(&before.root, &latest.root, s, &root);
    }
    n = parents_first(joints, latest.count, order);
    for (k = 0; k < n; k++) {
        joint_between(order[k], from, s, &root);
    }
    posed.id = chunk->id;
    posed.count = latest.count;
    posed.in_camera = in_camera;
}

void render_skeleton_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    (void)out;
    render_skeleton_pose(ctx, chunk, prev);
}

int render_skeleton_part(const RDrawCtx *ctx, RId owner, int joint, const RPose *drawn, RPose *cam, RPose *world) {
    const RInterp *ip = ctx->ip;
    const TickJoint *j;
    int i;

    if (joint <= 0 || posed.id == 0 || posed.id != owner || joint > posed.count || latest.joints[joint - 1].key == -1) {
        return 0;
    }
    j = &latest.joints[joint - 1];
    *cam = *world = posed.pose[joint - 1];
    if (j->faces_view) {
        /* the part as the game turned it, moved as far as its joint is from where the tick shows it */
        *world = *drawn;
        if (!posed.in_camera) {
            render_pose_to_world(&ip->cur, drawn, world);
        }
        for (i = 0; i < 3; i++) {
            world->t[i] += posed.pose[joint - 1].t[i] - j->shown.t[i];
        }
        *cam = *world;
    }
    if (posed.in_camera) {
        return 1;
    }
    render_pose_to_camera(&ip->view, world, cam);
    if (j->faces_view) {
        memcpy(cam->m, drawn->m, sizeof cam->m); /* (to the viewer, wherever the picture's camera looks) */
    }
    return 1;
}
