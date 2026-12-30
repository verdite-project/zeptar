/*
 * The record of a skeletal model's pose in a tick (docs/M2_HIGHFPS.md section 12): one R_EMIT_SKELETON chunk per owner,
 * R_ID(kind, slot, 0, 0), before its parts' R_EMIT_MODEL chunks, whose RModelPart.joint counts into `joints`.
 * Recorded by game/render/st_render_skeleton.h, posed between the ticks by port/render/render_skeleton.c.
 *
 * A clip is a list of whole poses and the game shows the last one its frame has reached, so a clip with fewer poses
 * than ticks stands still in some of them. Hence the pose that comes next too, and how far the frame is on its way.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_RENDER_SKELETON_H
#define PORT_RENDER_SKELETON_H

#include <port/render_record.h>

#ifdef __cplusplus
extern "C" {
#endif

#define R_SKELETON_ROOM 128 /* joints: a model with more has no skeleton recorded (the disc's have up to 69) */
#define R_SKELETON_WAY 4096 /* RSkeleton.way: all the way to the next pose */

/* a rotation (4096 = 1.0, scaled) and a translation, as the game holds them */
typedef struct {
    short m[3][3];
    short pad;
    int t[3];
} RJointPose;

typedef struct {
    int key;         /* the joint's name in the model's clips: the same joint from tick to tick; -1: none */
    short parent;    /* its parent's place in `joints`, -1: the model itself */
    r_u8 faces_view; /* the game turns it to the viewer when it draws it: its rotation is the recorded part's */
    r_u8 pad;
    RJointPose now;  /* against its parent, in the pose shown */
    RJointPose next; /* and in the pose after it (the same where there is none) */
} RSkeletonJoint;

typedef struct {
    r_u32 count;     /* RSkeletonJoint[count] follow */
    int model;       /* the model file's slot: another one's joints are others */
    int way;         /* how far the clip's frame is from `now` to `next`, 0 .. R_SKELETON_WAY */
    RJointPose root; /* the model in camera space */
} RSkeleton;

#ifdef __cplusplus
}
#endif

#endif
