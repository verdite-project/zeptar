/*
 * The native models (M2d): what the model hooks record (game/render/st_render_model.c) and the
 * model emitter draws (port/render/render_model.c). docs/M2_MODELS.md is the guide.
 *
 * Everything the game draws as a model goes through model_draw (or player_draw_equipment_model
 * for the first-person hands) and then one of three part drawers, once per part (or per node of
 * a skeletal model): mesh_draw_part (NCDS: lit, then depth-cued), mesh_draw_part_nccs (lit, no
 * depth cue) or mesh_div_draw_part (NCDS with RCpoly subdivision of large faces). A hook at the
 * end of each part drawer records one R_EMIT_MODEL chunk per part: everything the drawer was
 * given, read back from the scratchpad and the GTE:
 *  - the owner (identity: creature, shadow, object, item, effect, placement, hands; from the
 *    address of model_draw's position, docs/M2_RENDERER_PLAN.md 2.2) and its draw path;
 *  - the part's GTE rotation and translation (model space -> camera space, as RTPS used them),
 *    the light, colour, back and far colour registers, H and the offset;
 *  - the part's model-space vertices (the posed ones for vertex-animated models) and the
 *    transformed vertices the face loops read (MeshVertex: screen x/y, z and the depth-cue p);
 *  - the normals and face records (copied every tick: the game edits UVs and CLUTs in place);
 *  - the OT base (sp->ot relative to the frame's OT), near_z/far_z, clut_base, the NCDS input
 *    colour, MESH_MODE and the drawer's flags.
 * Offsets are bytes from the start of the payload.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_RENDER_MODEL_H
#define PORT_RENDER_MODEL_H

#include <port/render_record.h>
#include <port/render_world.h> /* RWorldVec and the four face records (the same format) */

#ifdef __cplusplus
extern "C" {
#endif

/* the part drawers */
enum {
    R_MODEL_NCDS = 0, /* mesh_draw_part: NCDS/NCDT, depth-cued, tinted */
    R_MODEL_NCCS = 1, /* mesh_draw_part_nccs: NCCS/NCCT, no depth cue, no tint */
    R_MODEL_DIV = 2,  /* mesh_div_draw_part: as NCDS (NCCS with MESH_NO_DEPTH_CUE), large faces split by
                         RCpoly, clut_base added to the split ones */
};

#define R_MADE_BOTH_SIDES 1 /* (RModelPart.made) no back faces: retail builds these without NCLIP */
#define R_MADE_FLAT 2       /* no texture */
#define R_LEAF_UNSEEN 255 /* (RModelPart.fade) the one of the two that is not in the picture */

/* MeshVertex (game/gfx/gfx.h): what the face loops read. For projected parts screen x, y, the
 * GTE's SZ3 and the depth-cue p (0..4065); for camera-space parts (model_draw without a view
 * matrix, `camera` below) camera x, y, the caller's depth and camera z. */
typedef struct {
    short sx, sy, z, p;
} RModelVertex;

typedef struct {
    r_u8 drawer;           /* R_MODEL_* */
    r_u8 layer;            /* R_LAYER_SCENE, or R_LAYER_HANDS (the first-person models, into ot2) */
    r_u8 path;             /* R_PATH_MODEL, or R_PATH_EFFECT (effects and placements) */
    r_u8 mode;             /* MESH_MODE (R_WORLD_TINT_*; 0x10 is also MESH_NO_DEPTH_CUE for the div drawer) */
    r_u8 flags;            /* the part drawer's flags: & 4 semi-transparent, & 3 its ABR, 0x40 div, 0x80 NCDS */
    r_u8 camera;           /* 1: model_draw had no view matrix: the vertices were transformed, not projected */
    r_u8 rgb[3];           /* sp->rgb: the NCDS/NCCS input colour (128 = 1.0; lower with MESH_TINT_A) */
    r_u8 fade;             /* a seamless door's leaf coming in over the other area's: how opaque (0: not so, all of it),
                            * or R_LEAF_UNSEEN */
    r_u16 part;            /* the part index the drawer was given */
    r_u16 model;           /* the model slot (world_state.model_files) */
    int ot_base;           /* sp->ot - the frame's OT (ot_cur; ot2_cur for the hands): the face's key is ot_base + z */
    int near_z, far_z;     /* faces are kept when near_z < z < far_z */
    r_u16 clut_base;       /* added to the split faces' CLUT (mesh_div) */
    r_u16 fixed_key;       /* versus mode: every face at this OT entry, at the back of the table (0: by its depth): drawn
                            * first, in the table's order, without depth */
    /* the GTE as the drawer had it */
    short rt[3][3];        /* rotation (4096 = 1.0): model space -> camera space */
    r_u16 joint;           /* 1 + its place in its owner's RSkeleton.joints (port/render_skeleton.h); 0: in none */
    short made;            /* versus mode: R_MADE_*, a part the port made of single polygons */
    int tr[3];             /* translation (camera space) */
    short llm[3][3];       /* light matrix */
    short lcm[3][3];       /* light colour matrix */
    int bk[3];             /* back colour (BK: colour << 4) */
    int fc[3];             /* far colour (FC: colour << 4) */
    int h, ofx, ofy;       /* H (16 bits), OFX, OFY (16.16) */
    int depth_cue_near, depth_cue_far; /* sp->depth_cue_near/far (the p of the screen vertices) */
    r_u16 n_vertices, n_normals;
    r_u16 n_ft3, n_ft4, n_gt3, n_gt4; /* faces, stored in this order */
    r_u32 vertices;        /* RWorldVec[n_vertices]: model space (the posed vertices for animated parts) */
    r_u32 screen;          /* RModelVertex[n_vertices] */
    r_u32 normals;         /* RWorldVec[n_normals] */
    r_u32 faces;           /* RWorldFT3[n_ft3], RWorldFT4[n_ft4], RWorldGT3[n_gt3], RWorldGT4[n_gt4] */
    r_u32 size;            /* the payload's size */
} RModelPart;

#ifdef __cplusplus
}
#endif

#endif
