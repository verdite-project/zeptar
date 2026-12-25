/*
 * The draw census's view of the game's packet allocator (port/include/port/draw_census.h,
 * comparison build only). Primitives are bump-allocated from world_state.packet->cur
 * (src/game/gfx/display.c, gfx_begin_frame); world_draw and model_draw copy the cursor into the
 * scratchpad (sp->prim) while their face writers run and store it back at the end. So inside those
 * the cursor is the scratchpad's while that one is ahead of it inside the buffer (outside them the
 * scratchpad's word is stale or something else), and a change of it between two calls the
 * instrumented game makes belongs to the function running in between.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <kf/lib/memory_layout.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <game/gfx/gfx.h>
#include <game/core/scratch.h>
#include <port/draw_census.h>

void port_census_packet_region(void **lo, void **hi) {
    *lo = packet_buffers;
    *hi = packet_buffers + 2 * PACKET_WORDS; /* gfx_init: two buffers */
}

void port_census_cursor(int scratch, void **cur, void **lo, void **hi, int *buf) {
    StPacketBuffer *p = world_state.packet;
    u_long *c;
    u_long *s;

    if (p == NULL || p->start == NULL) {
        *cur = *lo = *hi = NULL;
        *buf = -1;
        return;
    }
    c = p->cur;
    s = SCRATCHPAD->prim;
    if (scratch && s > c && s <= p->end) {
        c = s;
    }
    *cur = c;
    *lo = p->start;
    *hi = p->end;
    *buf = p == &world_state.packets[1];
}
