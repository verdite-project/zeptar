/* The gliding menu cursor: there at once the first time, evenly on its way after that, turned on the way, not jumped by a load */
#include <stdio.h>

#include <port/menu_glide.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        failures++;
    }
}

static int ghosts_left(const PortGlide *glide) {
    int i, count = 0;

    for (i = 0; i < PORT_GHOSTS; i++) {
        count += glide->ghosts[i].left_vblanks > 0;
    }
    return count;
}

/* a glide leaves its ghosts from the start on, fewer as they fade, none at rest */
static void test_ghosts(void) {
    const PortGlideBox top = { 0, 0, 10, 10 }, bottom = { 0, 80, 10, 10 };
    PortGlide glide = { 0 };
    unsigned int v = 50;
    int i;

    port_glide(&glide, top, v);
    for (i = 0; i < 5; i++) {
        port_glide(&glide, top, ++v);
    }
    check(ghosts_left(&glide) == 0, "none at rest");
    port_glide(&glide, bottom, ++v);
    check(ghosts_left(&glide) == 1 && glide.ghosts[0].box.y == 0, "the first where it set out");
    for (i = 1; i < PORT_GLIDE_VBLANKS; i++) {
        port_glide(&glide, bottom, ++v);
    }
    check(ghosts_left(&glide) == 4, "one every other vblank of the way");
    check(glide.ghosts[0].left_vblanks < glide.ghosts[3].left_vblanks, "the oldest the faintest");
    for (i = 0; i < PORT_GHOST_VBLANKS; i++) {
        port_glide(&glide, bottom, ++v);
    }
    check(ghosts_left(&glide) == 0, "all gone in the end");
    for (i = 0; i < 100; i++) {
        port_glide(&glide, i / 3 % 2 ? top : bottom, ++v); /* (more than there is room for) */
    }
    check(ghosts_left(&glide) <= PORT_GHOSTS, "no more than there is room for");
    port_glide_reset(&glide);
    check(ghosts_left(&glide) == 0 && !glide.is_placed, "reset");
}

int main(void) {
    const PortGlideBox hand = { 12, 97, 96, 75 }, ring = { 12, 10, 60, 30 };
    PortGlide glide = { 0 };
    PortGlideBox box, last;
    unsigned int v = 1000;
    int i;

    box = port_glide(&glide, hand, v);
    check(box.y == hand.y && box.w == hand.w && !port_glide_is_moving(&glide), "the first place at once");
    last = box;
    for (i = 1; i < PORT_GLIDE_VBLANKS; i++) {
        box = port_glide(&glide, ring, ++v);
        check(box.y < last.y && box.y > ring.y && box.w <= last.w && port_glide_is_moving(&glide), "nearer every frame");
        check(box.x == 12, "straight");
        last = box;
    }
    box = port_glide(&glide, ring, ++v);
    check(box.y == ring.y && box.w == ring.w && box.h == ring.h && !port_glide_is_moving(&glide), "there, in its size");

    for (i = 0; i < 4; i++) {
        last = port_glide(&glide, hand, ++v);
    }
    box = port_glide(&glide, ring, ++v);
    check(box.y < last.y && box.y > ring.y, "turned back from where it was");
    last = box;
    v += 60;
    box = port_glide(&glide, ring, v);
    check(box.y < last.y && port_glide_is_moving(&glide), "a load on the way is one frame of it");
    for (i = 0; i < 2; i++) {
        v += 4;
        box = port_glide(&glide, ring, v);
    }
    check(box.y == ring.y, "slow frames take as long in all");
    test_ghosts();
    printf("menu glide: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
