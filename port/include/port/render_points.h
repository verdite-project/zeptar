/*
 * R_EMIT_POINTS: small squares of one colour with a place in the world (versus mode's sparks, game/units/vs/vs_render.c;
 * drawn by port/render/render_points.c). The PS1 draws each as a tile of `size` pixels wherever the GTE puts it.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_RENDER_POINTS_H
#define PORT_RENDER_POINTS_H

#include <port/render_record.h>

typedef struct {
    short at[3];   /* world space, this tick */
    short move[3]; /* what it moved by this tick */
    r_u8 size;     /* logical pixels */
    r_u8 rgb[3];
    r_u16 key;     /* its OT entry */
    r_u16 fixed;   /* 1: at that entry at the back of the table (RModelPart.fixed_key) */
} RPoint;

typedef struct {
    /* the GTE as the points were projected: world -> camera */
    short rt[3][3];
    short pad;
    int tr[3];
    int h, ofx, ofy;
    r_u32 count; /* RPoint[count] follow */
} RPointsHeader;

#endif
