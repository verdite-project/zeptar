/* A menu cursor that glides (port/include/port/menu_glide.h) */
#include <port/menu_glide.h>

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
