/*
 * Records a skeletal model's pose (port/include/port/render_skeleton.h) from its animation slot. Include after the
 * decomp's headers, in ST.EXE's hooks and VS.EXE's.
 *
 * Hook rules (docs/M2_CORE.md "Hooks"): the game's nodes are only read. The pose after the shown one comes from running
 * the clip's next block on a copy of them, with the game's own block runner: it writes the copy alone, and its matrix
 * calls run no GTE command and set none of its registers.
 */
#ifndef ST_RENDER_SKELETON_H
#define ST_RENDER_SKELETON_H

#include <game/anim/anim.h>
#include <game/anim/anim_local.h>
#include <port/render_skeleton.h>

/* the copy the next block runs on (host memory, not the game's) */
static StAnimNode next_nodes[R_SKELETON_ROOM];
static StAnimRecord next_records[R_SKELETON_ROOM];
static StAnimSubRecord next_transforms[R_SKELETON_ROOM];

static void copy_pose(RJointPose *to, const MATRIX *m) {
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            to->m[i][j] = m->m[i][j];
        }
        to->t[i] = (int)m->t[i];
    }
    to->pad = 0;
}

/* a joint against its parent: anim_record_compose takes 16 bits of its translation (ScratchPad.node_trans), and clips
 * of the disc have more there */
static void joint_pose(RJointPose *to, const MATRIX *m) {
    int i;

    copy_pose(to, m);
    for (i = 0; i < 3; i++) {
        to->t[i] = (short)to->t[i];
    }
}

/* a record's place in the slot's records, -1: none */
static int joint_place(const StAnimSet *set, const StAnimRecord *record) {
    return record != NULL && record >= set->records && record < set->records + set->list->count
               ? (int)(record - set->records)
               : -1;
}

/* the slot's nodes into the copy. A node drawn facing the viewer leaves its parent turned (model_draw_list); the game
 * makes that parent's matrix again from its angles before the next time, and so does the copy */
static void skeleton_copy(const StAnimSet *set) {
    int count = (int)set->list->count, i, parent;

    for (i = 0; i < count; i++) {
        next_nodes[i] = set->list->nodes[i];
        next_records[i] = set->records[i];
        next_transforms[i] = set->sub_records[i];
        next_nodes[i].record = &next_records[i];
        next_records[i].transform = &next_transforms[i];
        parent = joint_place(set, set->records[i].parent);
        next_records[i].parent = parent >= 0 ? &next_records[parent] : NULL;
    }
    for (i = 0; i < count; i++) {
        StAnimRecord *parent = next_records[i].parent;

        if (next_nodes[i].key != -1 && next_nodes[i].kind == 2 && parent != NULL && !parent->relative_set) {
            RotMatrix(&parent->transform->rot, &parent->local_matrix);
        }
    }
}

/* how far clip frame `frame` (4096ths of the clip; -1: not known) is from the last block run to the next */
static int skeleton_way(const StAnimSet *set, int frame) {
    const StAnimBlock *block = set->first_block;
    u_long at, from, to, i;

    if (frame < 0 || set->blocks_run == 0 || set->blocks_run >= set->block_count) {
        return 0;
    }
    at = set->length * (u_long)frame;
    if (at >> 12 != set->posed_frame) {
        return 0; /* (posed for another frame) */
    }
    for (i = 1; i < set->blocks_run; i++) {
        block = (const StAnimBlock *)((const u_long *)block + block->length);
    }
    from = block->frame;
    to = set->next_block->frame;
    if (to <= from || at < from << 12) {
        return 0;
    }
    at = (at - (from << 12)) / (to - from);
    return (int)(at > R_SKELETON_WAY ? R_SKELETON_WAY : at);
}

/* one of its ancestors, or itself, is turned to the viewer when it is drawn */
static int joint_faces_view(const RSkeletonJoint *joints, int count, int i) {
    int steps;

    for (steps = 0; i >= 0 && steps < count; steps++) {
        if (joints[i].faces_view) {
            return 1;
        }
        i = joints[i].parent;
    }
    return 0;
}

/* the pose `set` holds of `file`, the model file of its slot, for owner `kind` and `slot`, drawn with `root` at clip
 * frame `frame`: 0 when it is not recorded */
static int skeleton_record(int kind, int slot, const StAnimSet *set, StAnimFile *file, int frame, const MATRIX *root) {
    int count = (int)set->list->count, i;
    RSkeleton *s;
    RSkeletonJoint *joints;
    StAnimList copy;

    if (count <= 0 || count > R_SKELETON_ROOM) {
        return 0;
    }
    s = render_rec_alloc(R_EMIT_SKELETON, R_ID(kind, slot, 0, 0),
            (r_u32)(sizeof(*s) + (unsigned)count * sizeof(*joints)));
    if (s == NULL) {
        return 0;
    }
    joints = (RSkeletonJoint *)(s + 1);
    s->count = (r_u32)count;
    s->model = set->model_id;
    s->way = skeleton_way(set, frame);
    copy_pose(&s->root, root);
    skeleton_copy(set);
    for (i = 0; i < count; i++) {
        joints[i].key = (int)next_nodes[i].key;
        joints[i].parent = (short)joint_place(set, set->records[i].parent);
        joints[i].pad = 0;
        joints[i].faces_view = 0;
        joint_pose(&joints[i].now, &next_records[i].local_matrix);
        joints[i].next = joints[i].now;
    }
    for (i = 0; i < count; i++) {
        if (joints[i].key != -1 && next_nodes[i].kind == 2 && joints[i].parent >= 0) {
            joints[joints[i].parent].faces_view = 1;
        }
    }
    for (i = 0; i < count; i++) {
        /* (kinds 1, 3 and 4 are drawn unturned: flat pictures at their joint's place) */
        int flat = next_nodes[i].kind >= 1 && next_nodes[i].kind <= 4;

        next_nodes[i].flags = (u_long)(flat || joint_faces_view(joints, count, i));
    }
    for (i = 0; i < count; i++) {
        joints[i].faces_view = (r_u8)next_nodes[i].flags;
    }
    if (s->way == 0) {
        return 1;
    }
    copy.nodes = next_nodes;
    copy.count = count;
    copy.capacity = count; /* (what the next pose adds is not drawn yet) */
    anim_block_run(set->next_block->frame, set->next_block, &copy, set->node_ids, set->node_table,
            (u_long *)(ANIM_MODEL(file) + 4));
    for (i = 0; i < count; i++) {
        const StAnimRecord *parent = next_records[i].parent;

        /* (taken away, given to another joint or hung on another parent by the next pose: it stays till then) */
        if (next_nodes[i].key == joints[i].key &&
                (parent != NULL ? (int)(parent - next_records) : -1) == joints[i].parent) {
            joint_pose(&joints[i].next, &next_records[i].local_matrix);
        }
    }
    return 1;
}

#endif
