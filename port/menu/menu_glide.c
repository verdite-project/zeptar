/* A menu cursor that glides (port/include/port/menu_glide.h) */
#include <port/menu_glide.h>

#define GHOST_EVERY_VBLANKS 2
#define LONGEST_FRAME_VBLANKS 5 /* the game's slowest menu frame; more than that between two was a load */

static int is_same(PortGlideBox a, PortGlideBox b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static short between(short from, short to, int left_vblanks) {
    return (short)(to + (from - to) * left_vblanks / PORT_GLIDE_VBLANKS);
}

static PortGlideBox place(const PortGlide *glide) {
    PortGlideBox box;

    box.x = between(glide->from.x, glide->to.x, glide->left_vblanks);
    box.y = between(glide->from.y, glide->to.y, glide->left_vblanks);
    box.w = between(glide->from.w, glide->to.w, glide->left_vblanks);
    box.h = between(glide->from.h, glide->to.h, glide->left_vblanks);
    return box;
}

static void fade_ghosts(PortGlide *glide, int passed) {
    int i;

    for (i = 0; i < PORT_GHOSTS; i++) {
        PortGhost *ghost = &glide->ghosts[i];

        ghost->left_vblanks = ghost->left_vblanks > passed ? ghost->left_vblanks - passed : 0;
    }
}

static void leave_ghost(PortGlide *glide) {
    PortGhost *ghost = &glide->ghosts[glide->next_ghost];

    ghost->box = place(glide);
    ghost->left_vblanks = PORT_GHOST_VBLANKS;
    glide->next_ghost = (glide->next_ghost + 1) % PORT_GHOSTS;
    glide->ghost_due_vblanks = GHOST_EVERY_VBLANKS;
}

PortGlideBox port_glide(PortGlide *glide, PortGlideBox to, unsigned int vblank) {
    const unsigned int since = vblank - glide->last_vblank;
    const int passed = since > LONGEST_FRAME_VBLANKS ? 1 : (int)since;

    glide->last_vblank = vblank;
    if (!glide->is_placed) {
        glide->is_placed = 1;
        glide->from = glide->to = to;
        glide->left_vblanks = 0;
        return to;
    }
    fade_ghosts(glide, passed);
    glide->ghost_due_vblanks -= passed;
    if (glide->ghost_due_vblanks <= 0 && (glide->left_vblanks > 0 || !is_same(to, glide->to))) {
        leave_ghost(glide); /* (where the last frame had it) */
    }
    if (!is_same(to, glide->to)) {
        glide->from = place(glide);
        glide->to = to;
        glide->left_vblanks = PORT_GLIDE_VBLANKS;
    }
    glide->left_vblanks = glide->left_vblanks > passed ? glide->left_vblanks - passed : 0;
    return place(glide);
}

int port_glide_is_moving(const PortGlide *glide) {
    return glide->left_vblanks > 0;
}

void port_glide_reset(PortGlide *glide) {
    const PortGlide nowhere = { 0 };

    *glide = nowhere;
}
