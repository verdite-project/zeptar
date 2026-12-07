/*
 * Smooth texture animation (docs/M2_HIGHFPS.md section 9). Host code.
 *
 * The game animates a few textures by editing VRAM once a tick (src/game/gfx/texanim.c, texanim_update, from
 * world_render_frame): a scrolling page (types 1..5) is its source rows copied into the page rolled down by a
 * phase that grows by `step` rows per update. A slot updates when its countdown is 0, then waits `period` ticks.
 * Shadow Tower starts two pages, both lava, both 4 rows every tick: area 3's at (768, 0), 64 x 64 texels, and the
 * lava cone of area 24 at (480, 64), 64 x 96 (maps/032_phoenix_cave/map.c, maps/242_molten_cavern/map.c).
 *
 * Between two ticks the native renderer shows a page where its steady motion is at the picture's time (one tick
 * behind, as the camera and the models): the page's faces sample `rows` further down with the taps wrapping inside
 * the page (render_texanim_verts, the scene shader's texel()). VRAM, the records and the game are untouched.
 *
 * Area 24's colour cycle (type 49: fourteen CLUT entries at (512, 483) rotated every third tick) is left in its
 * steps: a crossfade between the rotated palettes was tried and dims the lava's contrast at every mid-point, a
 * visible pulse three times worse than the step it replaces (docs/M2_HIGHFPS.md section 9).
 */
#include <string.h>

#include "render.h"

/* the scrolling types texanim_update knows (src/game/gfx/texanim.c); only 2 is started in the game */
static int is_scroll(int type) {
    return type >= 1 && type <= 5;
}

static const RTexAnim *find_slot(const RFrame *f, const RTexAnim *a) {
    int i;

    for (i = 0; i < f->texanim_count; i++) {
        const RTexAnim *b = &f->texanim[i];

        if (b->type == a->type && memcmp(b->dst, a->dst, sizeof b->dst) == 0 &&
                memcmp(b->src, a->src, sizeof b->src) == 0) {
            return b;
        }
    }
    return NULL;
}

int render_texanim_setup(const RFrame *cur, const RFrame *prev, float t, RTexAnimPicture *out) {
    int i;

    memset(out, 0, sizeof *out);
    if (cur == NULL || prev == NULL || cur->index != prev->index + 1) {
        return 0;
    }
    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    for (i = 0; i < cur->texanim_count; i++) {
        const RTexAnim *c = &cur->texanim[i], *p;
        int since, period = c->period;
        float x;

        if (!is_scroll(c->type) || c->dst[2] <= 0 || c->dst[3] <= 0 || c->dst[3] > 255 || c->src[3] != c->dst[3]) {
            continue;
        }
        p = find_slot(prev, c);
        if (p == NULL) {
            continue; /* started this tick: as it is */
        }
        /* one tick on: texanim_update stepped it (the countdown was 0: the phase grew by step, wrapping at the
         * page's rows) or counted down (the phase held). Anything else (a state load, the slots moved) is drawn as
         * it is */
        if (p->countdown == 0) {
            if ((p->phase + c->step) % c->dst[3] != c->phase) {
                continue;
            }
            since = 0;
        } else if (c->countdown + 1 != p->countdown || c->phase != p->phase) {
            continue;
        } else {
            since = period - c->countdown;
        }
        if (since < 0) {
            since = 0;
        }
        /* since: ticks from the latest update; the next comes when the countdown runs out, period + 1 ticks after
         * it. The picture at t shows the tick before the latest (t = 0) .. the latest (t = 1); x, in updates from the
         * latest one, is where the steady motion is then. With period 0 (both lava pages: every tick) it is t - 1,
         * plain interpolation between the two ticks; a slower slot (area 24's wind-down after its scene raises the
         * period) glides over its whole period instead of moving in one tick and holding */
        x = ((float)since - 1.0f + t) / (float)(period + 1);
        if (x == 0.0f) {
            continue; /* (at the tick: as it is) */
        }
        /* the page holds the source rolled down by the latest phase; the picture's phase is the latest + step * x,
         * so the faces sample step * x rows higher up: -step * x rows down */
        out->scroll[out->scroll_count].x = c->dst[0];
        out->scroll[out->scroll_count].y = c->dst[1];
        out->scroll[out->scroll_count].w = c->dst[2];
        out->scroll[out->scroll_count].h = c->dst[3];
        out->scroll[out->scroll_count].rows = -(float)c->step * x;
        out->scroll_count++;
    }
    return out->scroll_count;
}

void render_texanim_verts(const RTexAnimPicture *p, RGpuVertex *v, int n) {
    int i, k;

    if (p->scroll_count == 0) {
        return;
    }
    for (i = 0; i < n; i++) {
        RGpuVertex *o = &v[i];
        int bx, by, shift, x0, x1, y0, y1;

        if (!(o->flags & RGV_TEXTURED) || o->pad != 0) {
            continue;
        }
        bx = (o->tpage & 15) * 64;
        by = ((o->tpage >> 4) & 1) * 256;
        shift = (o->tpage >> 7) & 3; /* 0: 4-bit texels, 1: 8-bit, 2: 15-bit */
        shift = shift == 0 ? 2 : shift == 1 ? 1 : 0;
        x0 = bx + (o->uv_min[0] >> shift);
        x1 = bx + (o->uv_max[0] >> shift);
        y0 = by + o->uv_min[1];
        y1 = by + o->uv_max[1];
        for (k = 0; k < p->scroll_count; k++) {
            int top = p->scroll[k].y - by;

            if (x0 >= p->scroll[k].x && x1 < p->scroll[k].x + p->scroll[k].w && y0 >= p->scroll[k].y &&
                    y1 < p->scroll[k].y + p->scroll[k].h && top >= 0 && top + p->scroll[k].h <= 256) {
                o->v += p->scroll[k].rows;
                o->pad = (r_u16)(top | (p->scroll[k].h << 8));
                break;
            }
        }
    }
}
