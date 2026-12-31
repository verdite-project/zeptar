/*
 * A menu cursor that glides to where it is going and takes its size on the way, as Lunacid's does (125 ms, evenly), in
 * place of jumping there, and leaves ghosts of itself behind that fade. port/menu/menu_glide.c. Pure; safe to include from game code. Main thread.
 */
#ifndef PORT_MENU_GLIDE_H
#define PORT_MENU_GLIDE_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_GLIDE_VBLANKS 8 /* a glide, 125 ms and a little */
#define PORT_GHOST_VBLANKS 24 /* a ghost fades out in this long */
#define PORT_GHOSTS 12

typedef struct {
    short x, y, w, h;
} PortGlideBox;

typedef struct {
    PortGlideBox box;
    int left_vblanks; /* of PORT_GHOST_VBLANKS; 0: gone */
} PortGhost;

/* all zero: nowhere yet, so the first place it is given it has at once */
typedef struct {
    PortGlideBox from, to;
    int left_vblanks; /* until it is there */
    int is_placed;
    unsigned int last_vblank;
    PortGhost ghosts[PORT_GHOSTS]; /* where it was on the way, in no order */
    int next_ghost;
    int ghost_due_vblanks; /* until it leaves the next */
} PortGlide;

/* a frame's place on the way to `to`; a new `to` starts from where it is. The vblanks of a load between two frames are not
 * counted (none were seen) */
PortGlideBox port_glide(PortGlide *glide, PortGlideBox to, unsigned int vblank);
int port_glide_is_moving(const PortGlide *glide);
/* nowhere again, without ghosts */
void port_glide_reset(PortGlide *glide);

#ifdef __cplusplus
}
#endif

#endif
