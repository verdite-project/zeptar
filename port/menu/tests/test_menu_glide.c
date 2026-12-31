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
    printf("menu glide: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
