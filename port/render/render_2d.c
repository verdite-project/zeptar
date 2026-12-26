/*
 * The native 2D (M2e; docs/M2_2D.md): the HUD, text, windows, menus, shops, fades and tints, and the
 * loading screen's darken. Host code.
 *
 * Recording. The game's 2D helpers (src/game/ui, src/game/gfx/fade.c, src/game/menu) build GPU
 * packets and link them into the frame's ordering table; nothing in menu/ or save/ builds packets of
 * its own. So the record is taken where every one of them meets: DrawOTag (LIBGPU, port/sdk/gpu.c)
 * calls render_rec_ot before the table is drawn, and the walk copies every primitive the 3D drawers
 * did not write (their packet ranges come from the world and model hooks: render_rec_3d_begin/_end)
 * into one R_EMIT_2D chunk, in the order the GPU draws them, with the E1h draw mode in force before
 * each (the tpage of a sprite and the blend mode of an untextured semi-transparent primitive come
 * from it) and its OT entry. No decomp hook: the walk sees exactly what retail draws, in retail's
 * order, including the stack-held primitives of the loading screen.
 *
 * Order against the 3D. gfx_draw_ot links ot2 (the hands) into OT entry 0 last, so the hands come
 * first in entry 0 and everything else the 2D helpers put there is drawn over them. The walk
 * classifies each 2D primitive by where it falls: after the last 3D primitive: R_LAYER_2D (over
 * everything, no depth); after the scene's last but before the hands: R_LAYER_UNDER_HANDS; among
 * the scene's: R_LAYER_SCENE without depth, at its OT entry.
 *
 * Drawing (render_2d_draw): each command becomes an RPrim in logical screen space: polygons (flat,
 * Gouraud, textured, semi-transparent), sprites and tiles (their texture page and blend mode from
 * the draw mode), with the 2D filter (nearest by default: RenderSettings.filter_2d). The PS1 look
 * dithers only what the GPU dithered (E1h bit 9; never rectangles).
 *
 * The walk runs on the game's stack (inside DrawOTag) and does the same work whatever renderer is
 * selected: plain reads and copies into host memory.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <port/stats.h>

#include "render.h"
#include "../gpu/gpu_internal.h"

/* the longest command packet copied (a GT4 is 12 words) */
#define R2D_WORDS R2D_ITEM_WORDS
#define R2D_MAX 16384

/* (the chunk's layout, R2DHeader and R2DItem: render.h) */

/* ---- recording ---------------------------------------------------------------------------------- */

static struct {
    R2DItem item;
    int pos;
    r_u32 w[R2D_WORDS];
} walk[R2D_MAX];

/* words in a GP0 command starting with `code` (0: not a drawing command this walk knows) */
static int command_words(unsigned code) {
    if (code >= 0x20 && code < 0x40) {
        int gouraud = (code & 0x10) != 0, quad = (code & 0x08) != 0, tex = (code & 0x04) != 0;
        int nv = quad ? 4 : 3;

        return 1 + nv + (tex ? nv : 0) + (gouraud ? nv - 1 : 0);
    }
    if (code >= 0x60 && code < 0x80) {
        return 2 + ((code & 0x04) ? 1 : 0) + (((code >> 3) & 3) == 0 ? 1 : 0);
    }
    if (code == 0x02) {
        return 3;
    }
    if (code >= 0xe1 && code <= 0xe6) {
        return 1;
    }
    return 0;
}

/* the draw mode after the packet's commands: E1h sets it; a textured polygon's tpage sets its bits
 * 0-8 and 11 */
static r_u32 mode_after(const r_u32 *w, int n, r_u32 mode) {
    int i = 0;

    while (i < n) {
        unsigned code = w[i] >> 24;
        int len = command_words(code);

        if (len == 0 || i + len > n) {
            break;
        }
        if (code == 0xe1) {
            mode = w[i];
        } else if (code >= 0x20 && code < 0x40 && (code & 0x04)) {
            int gouraud = (code & 0x10) != 0;
            r_u32 tpage = w[i + (gouraud ? 5 : 4)] >> 16;

            mode = (mode & ~0x9ffu) | (tpage & 0x9ffu);
        }
        i += len;
    }
    return mode;
}

/* M2g: the HUD in widescreen (docs/M2_RENDERER_PLAN.md 2.7). The HUD's records (hud_sprites, 46 of them;
 * src/game/core/main.c) are drawn by hud_draw_records as a sprite, a scaled sprite (FT4) or a rectangle
 * (F4) whose position, texture and CLUT are the record's, copied verbatim. The world hook passes the
 * records as the tick drew them (render_rec_hud); a primitive that matches one exactly takes the record's
 * anchor from this table, by index: the gauges, the HP and MP numbers and labels, the status icons and the
 * timer columns sit at the left or right edge of a 16:9 picture; the quick item row (26-30) stays centred
 * under the 3D with its selection frame. */
static const r_u8 hud_anchor[46] = {
    /* 0-12: the weapon (left) and magic (right) gauges and their backs, the status icons (right) */
    R_ANCHOR_LEFT, R_ANCHOR_RIGHT, R_ANCHOR_LEFT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT,
    R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT,
    /* 13-17: HP's label and digits; 18-22: MP's; 23, 24: the gauges' frames; 25: the run's end */
    R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT,
    R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_LEFT, R_ANCHOR_RIGHT, R_ANCHOR_AUTO,
    /* 26-30: the quick item row (centred); 31: end */
    R_ANCHOR_AUTO, R_ANCHOR_AUTO, R_ANCHOR_AUTO, R_ANCHOR_AUTO, R_ANCHOR_AUTO, R_ANCHOR_AUTO,
    /* 32-35: the damage numbers' digits (left, a row per number: y 144 + 16 * slot); 36: end */
    R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_AUTO,
    /* 37-40: the timers' column on the left; 41-44 on the right; 45: end */
    R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_LEFT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT, R_ANCHOR_RIGHT,
    R_ANCHOR_RIGHT, R_ANCHOR_AUTO,
};

/* Records 32-35 are the only ones drawn more than once a tick: world_render_frame (src/game/world/world_frame.c)
 * rewrites them for each damage number shown (its row's y, its digits' u, the leading zeros hidden) and draws them, so
 * the hook's copy holds the last number only. For these a primitive is matched on what every number shares: the
 * column, any of the five rows, the glyph's size, row and CLUT, and any of the ten digits (hud_set_number), shown in
 * the last number or not. */
#define HUD_DAMAGE_FIRST 32
#define HUD_DAMAGE_LAST 35

static int hud_damage_row(int y) {
    return y >= 144 && y <= 144 + 4 * 16 && (y - 144) % 16 == 0;
}

static int hud_damage_digit(int u) {
    return u >= 96 && u <= 96 + 9 * 8 && (u - 96) % 8 == 0;
}

static int hud_s16(const unsigned char *r, int at) {
    return (short)(r[at] | r[at + 1] << 8);
}

/* the anchor of the packet `w` (n words after its tag) when it is one of the HUD's records, else AUTO;
 * *record: that record's index (-1: none) */
static int hud_match(const r_u32 *w, int n, const unsigned char *recs, int count, int *record) {
    unsigned code = n > 0 ? w[0] >> 24 : 0;
    int i, kind; /* 1 sprite, 2 scaled sprite (FT4), 3 rectangle (F4) */
    int x, y, x1 = 0, y2 = 0, u = 0, v = 0, clut = 0, sw = 0, sh = 0;

    *record = -1;
    if (code >= 0x64 && code <= 0x67 && n >= 4) {
        kind = 1;
        x = (short)(w[1] & 0xffff), y = (short)(w[1] >> 16);
        u = (int)(w[2] & 0xff), v = (int)((w[2] >> 8) & 0xff), clut = (int)(w[2] >> 16);
        sw = (int)(w[3] & 0xffff), sh = (int)(w[3] >> 16);
    } else if (code >= 0x2c && code <= 0x2f && n >= 9) {
        kind = 2;
        x = (short)(w[1] & 0xffff), y = (short)(w[1] >> 16);
        u = (int)(w[2] & 0xff), v = (int)((w[2] >> 8) & 0xff), clut = (int)(w[2] >> 16);
        x1 = (short)(w[3] & 0xffff), y2 = (short)(w[5] >> 16);
    } else if (code >= 0x28 && code <= 0x2b && n >= 5) {
        kind = 3;
        x = (short)(w[1] & 0xffff), y = (short)(w[1] >> 16);
        x1 = (short)(w[2] & 0xffff), y2 = (short)(w[3] >> 16);
    } else {
        return R_ANCHOR_AUTO;
    }
    for (i = 0; i < count && i < (int)sizeof hud_anchor; i++) {
        const unsigned char *r = recs + i * 20;
        int rx = hud_s16(r, 6), ry = hud_s16(r, 8), rw = hud_s16(r, 10), rh = hud_s16(r, 12);
        int rclut = r[14] | r[15] << 8;
        int damage = i >= HUD_DAMAGE_FIRST && i <= HUD_DAMAGE_LAST;
        int y_ok = damage ? hud_damage_row(y) : y == ry;
        int u_ok = damage ? hud_damage_digit(u) : u == r[2];

        if (hud_anchor[i] == R_ANCHOR_AUTO || r[0] == 0xff || x != rx || !y_ok) {
            continue;
        }
        if (kind == 1 && (damage || (r[0] & 1)) && (rw & 0xffff) == 0xff && u_ok && v == r[3] && sw == r[4] &&
                sh == r[5] && clut == rclut) {
            *record = i;
            return hud_anchor[i];
        }
        if (kind == 2 && (r[0] & 1) && (rw & 0xffff) != 0xff && u == r[2] && v == r[3] && clut == rclut &&
                x1 == rx + rw && y2 - y == rh) {
            *record = i;
            return hud_anchor[i];
        }
        if (kind == 3 && (r[0] & 2) && x1 == rx + rw && y2 - y == rh) {
            *record = i;
            return hud_anchor[i];
        }
    }
    return R_ANCHOR_AUTO;
}

/* Versus mode's fight (docs/VERSUS.md "The picture"): what a packet of its HUD is (src/versus/ui/round_hud.c), from
 * the entry it is at and its shape: the bars (Gouraud quads at entry 1: the hit points from y 20, the gauge from 25,
 * the rounds won at 210) and the names (textured quads of the font page at entry 5) belong to the screen's side their
 * fighter has, so in a wide picture they stay at that edge; the clock and the banners are centred. *what (R2DItem.hud):
 * HUD_VS_BARS + 0..3 a bar whose width is a value, HUD_VS_FLAMES the flames behind the arena, 0 another */
#define HUD_VS_BARS 0x80
#define HUD_VS_FLAMES 0x84
#define VS_NAME_TPAGE 0x2au  /* GetTPage(0, 1, 640, 0) */
#define VS_NAME_CLUT 0x7828u /* GetClut(640, 480) */

static int versus_match(const r_u32 *w, int n, int key, int *what) {
    unsigned code = n > 0 ? w[0] >> 24 : 0;
    int x, y;

    *what = 0;
    if (n < 8) {
        return R_ANCHOR_AUTO;
    }
    x = (short)(w[1] & 0xffff);
    y = (short)(w[1] >> 16);
    if (key == 1 && code == 0x3a) {
        int right = (short)(w[7] & 0xffff) > 160; /* (corner 3: the end that stays) */

        if (y == 20 || y == 25) {
            *what = HUD_VS_BARS + (y == 25 ? 2 : 0) + right;
        } else if (y != 210) {
            return R_ANCHOR_AUTO;
        }
        return right ? R_ANCHOR_RIGHT : R_ANCHOR_LEFT;
    }
    if (key == 5 && n >= 9 && code == 0x2e && w[4] >> 16 == VS_NAME_TPAGE && w[2] >> 16 == VS_NAME_CLUT) {
        return x >= 201 && (x - 201) % 11 == 0 ? R_ANCHOR_RIGHT : R_ANCHOR_LEFT;
    }
    if (key == 4095 && code == 0x2e && x == 0 && y == 0) {
        *what = HUD_VS_FLAMES;
    }
    return R_ANCHOR_AUTO;
}

void render_rec_ot(const void *start, const void *stack_here) {
    const uint32_t *p = (const uint32_t *)start;
    const unsigned char *ot0, *ot2_lo, *ot2_hi;
    const unsigned char *top = (const unsigned char *)start;
    r_u32 mode = render_draw_mode(), total = 0;
    int n = 0, pos = 0, last_scene = -1, last_hands = -1, key = 0, frame_ot, own, i;
    unsigned int guard = 0;
    unsigned char *base;
    const unsigned char *hud;
    int hud_count, versus;

    if (!render_walk_open(&own)) {
        return;
    }
    versus = render_walk_versus();
    hud = render_walk_hud(&hud_count);
    render_ot_links((const void **)&ot0, (const void **)&ot2_lo, (const void **)&ot2_hi);
    /* gfx_draw_ot's table: entries ot0 .. start (ClearOTagR: the walk starts at the top) */
    frame_ot = ot0 != NULL && ot0 <= top && top - ot0 < (4 << 16);
    gpu_link_begin(stack_here);
    while (p != NULL) {
        uint32_t tag = p[0];
        uint32_t link = tag & 0xffffff;
        int len = (int)(tag >> 24);

        if (len == 0) {
            const unsigned char *q = (const unsigned char *)p;

            if (frame_ot && q >= ot0 && q <= top) {
                key = (int)((q - ot0) / 4);
            } else if (ot2_lo != NULL && q >= ot2_lo && q <= ot2_hi) {
                key = 0;
            }
        } else {
            int owner = render_3d_owner(p);

            if (owner != 0) {
                /* the world's and the models' faces (recorded by their hooks): only their tpage matters
                 * here, for the draw mode the 2D after them starts from */
                mode = mode_after(p + 1, len, mode);
                if (owner == 2) {
                    last_hands = pos;
                } else {
                    last_scene = pos;
                }
            } else if (n < R2D_MAX) {
                int k, nw = len < R2D_WORDS ? len : R2D_WORDS;

                walk[n].item.nwords = (r_u8)nw;
                walk[n].item.layer = R_LAYER_2D;
                walk[n].item.front_end = 0;
                walk[n].item.anchor = R_ANCHOR_AUTO;
                walk[n].item.hud = 0;
                walk[n].item.mode = mode;
                walk[n].item.ot_key = key;
                walk[n].pos = pos;
                for (k = 0; k < nw; k++) {
                    walk[n].w[k] = p[1 + k];
                }
                if (hud_count > 0) {
                    int record;

                    walk[n].item.anchor = (r_u8)hud_match(walk[n].w, nw, hud, hud_count, &record);
                    walk[n].item.hud = (r_u8)(record + 1);
                }
                if (versus) {
                    int what;

                    walk[n].item.anchor = (r_u8)versus_match(walk[n].w, nw, key, &what);
                    walk[n].item.hud = (r_u8)what;
                }
                mode = mode_after(walk[n].w, nw, mode);
                total += (r_u32)nw;
                n++;
            }
            pos++;
        }
        if (link == 0xffffff || ++guard > (1u << 22)) {
            break;
        }
        p = gpu_link_resolve(link, p);
    }
    if (n > 0) {
        base = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 0, 0, 0),
            (r_u32)sizeof(R2DHeader) + (r_u32)n * (r_u32)sizeof(R2DItem) + total * 4u);
        if (base != NULL) {
            R2DHeader *h = (R2DHeader *)(void *)base;
            unsigned char *at = base + sizeof *h;
            int last3d = last_scene > last_hands ? last_scene : last_hands;

            h->count = (r_u32)n;
            h->words = (r_u32)n * (r_u32)(sizeof(R2DItem) / 4) + total;
            for (i = 0; i < n; i++) {
                R2DItem *it = (R2DItem *)(void *)at;

                *it = walk[i].item;
                it->layer = (r_u8)(walk[i].pos > last3d       ? R_LAYER_2D
                                   : walk[i].pos > last_scene ? R_LAYER_UNDER_HANDS
                                                              : R_LAYER_SCENE);
                memcpy(it + 1, walk[i].w, (size_t)it->nwords * 4u);
                at += sizeof *it + (size_t)it->nwords * 4u;
            }
        }
    }
    render_walk_close(own);
}

r_u32 render_2d_rec_prim(const r_u32 *w, int nw, r_u32 mode) {
    unsigned char *base = render_rec_alloc(R_EMIT_2D, R_ID(R_KIND_UI, 1, 0, 0),
        (r_u32)sizeof(R2DHeader) + (r_u32)sizeof(R2DItem) + (r_u32)nw * 4u);

    if (base != NULL) {
        R2DHeader *h = (R2DHeader *)(void *)base;
        R2DItem *it = (R2DItem *)(void *)(h + 1);

        h->count = 1;
        h->words = (r_u32)(sizeof(R2DItem) / 4) + (r_u32)nw;
        it->nwords = (r_u8)nw;
        it->layer = R_LAYER_2D;
        it->front_end = 1;
        it->anchor = R_ANCHOR_AUTO;
        it->hud = 0;
        it->mode = mode;
        it->ot_key = 0;
        memcpy(it + 1, w, (size_t)nw * 4u);
    }
    return mode_after(w, nw, mode);
}

/* ---- drawing ------------------------------------------------------------------------------------ */

static float sext11(r_u32 v) {
    int x = (int)(v & 0x7ff);

    return (float)(x >= 0x400 ? x - 0x800 : x);
}

static void set_xy(RVertex *v, r_u32 xy) {
    v->x = sext11(xy);
    v->y = sext11(xy >> 16);
    v->z = 0.0f;
}

static void set_rgb(RVertex *v, r_u32 c) {
    v->r = (r_u8)c;
    v->g = (r_u8)(c >> 8);
    v->b = (r_u8)(c >> 16);
    v->a = 0;
}

static void set_uv(RVertex *v, r_u32 uv) {
    v->u = (float)(uv & 0xff);
    v->v = (float)((uv >> 8) & 0xff);
}

/* a primitive of the item's layer: over everything and under the hands in the walk's order
 * (immediate), among the scene's at its OT entry without depth */
static RPrim *add_prim(RDrawList *out, const R2DItem *it, r_u16 flags) {
    RPrim *p = render_list_add(out, it->front_end ? R_PATH_FRONTEND : R_PATH_2D);

    if (p != NULL) {
        p->layer = it->layer;
        p->space = R_SPACE_SCREEN;
        if (it->layer == R_LAYER_SCENE) {
            p->ot_key = it->ot_key;
            flags |= R_PRIM_NO_DEPTH;
        } else {
            p->ot_key = 0;
            flags |= R_PRIM_IMMEDIATE;
        }
        p->flags = (r_u16)(flags | R_PRIM_2D);
        if (it->hud == HUD_VS_FLAMES) {
            /* (a picture stretched over the whole screen, filtered as the 3D's textures are) */
            p->flags = (r_u16)(flags & ~R_PRIM_NO_DEPTH) | R_PRIM_BACK;
        }
        p->anchor = it->anchor;
    }
    return p;
}

/* the PS1 samples a textured polygon at whole pixels: along an axis where the texture coordinate
 * falls (a mirrored tile: the windows' frames), the row at the top takes texel v0 and the last
 * texel taken is v1 + 1, never v1. Sampled at pixel centres at any scale (modern), the same span
 * would give v0 - 1 .. v1: one texel off, and the bottom row from the neighbouring image in the
 * page. So in modern a falling coordinate is moved up by one texel (the PS1 look samples as the
 * PS1 does and needs no shift). */
static void mirror_fix(RPrim *p, int nv) {
    float x1 = p->v[1].x - p->v[0].x, y1 = p->v[1].y - p->v[0].y;
    float x2 = p->v[2].x - p->v[0].x, y2 = p->v[2].y - p->v[0].y;
    float u1 = p->v[1].u - p->v[0].u, v1 = p->v[1].v - p->v[0].v;
    float u2 = p->v[2].u - p->v[0].u, v2 = p->v[2].v - p->v[0].v;
    float det = x1 * y2 - x2 * y1, dudx, dvdy;
    int k;

    if (det == 0.0f) {
        return;
    }
    dudx = (u1 * y2 - u2 * y1) / det;
    dvdy = (v2 * x1 - v1 * x2) / det;
    for (k = 0; k < nv; k++) {
        if (dudx < 0.0f) {
            p->v[k].u += 1.0f;
        }
        if (dvdy < 0.0f) {
            p->v[k].v += 1.0f;
        }
    }
}

static void emit_item(const R2DItem *it, const r_u32 *w, RDrawList *out, int ps1_look) {
    r_u32 mode = it->mode;
    int i = 0, n = it->nwords;

    while (i < n) {
        unsigned code = w[i] >> 24;
        int len = command_words(code);
        RPrim *p;

        if (len == 0 || i + len > n) {
            break;
        }
        if (code == 0xe1) {
            mode = w[i];
        } else if (code >= 0x20 && code < 0x40) {
            int gouraud = (code & 0x10) != 0, quad = (code & 0x08) != 0, tex = (code & 0x04) != 0;
            int nv = quad ? 4 : 3, k, h, at = i;
            r_u32 tpage = tex ? w[i + (gouraud ? 5 : 4)] >> 16 : 0;
            r_u16 clut = 0;
            RVertex vs[4];
            /* the GPU draws a quad as two triangles (0 1 2, 1 2 3) and skips one whose box is 1024 or more pixels
             * wide or 512 or more high: a polygon of a model the camera is inside (VS.EXE's arena) is not drawn */
            static const int halves[2][3] = { { 0, 1, 2 }, { 1, 2, 3 } };
            int keep[2];

            memset(vs, 0, sizeof vs);
            for (k = 0; k < nv; k++) {
                RVertex *v = &vs[k];

                if (k == 0 || gouraud) {
                    set_rgb(v, w[at++]);
                } else {
                    set_rgb(v, w[i]);
                }
                set_xy(v, w[at++]);
                if (tex) {
                    if (k == 0) {
                        clut = (r_u16)(w[at] >> 16);
                    }
                    set_uv(v, w[at++]);
                }
            }
            for (h = 0; h < (quad ? 2 : 1); h++) {
                const int *t = halves[h];
                float x0 = vs[t[0]].x, x1 = x0, y0 = vs[t[0]].y, y1 = y0;

                for (k = 1; k < 3; k++) {
                    x0 = vs[t[k]].x < x0 ? vs[t[k]].x : x0;
                    x1 = vs[t[k]].x > x1 ? vs[t[k]].x : x1;
                    y0 = vs[t[k]].y < y0 ? vs[t[k]].y : y0;
                    y1 = vs[t[k]].y > y1 ? vs[t[k]].y : y1;
                }
                keep[h] = !(x1 - x0 >= 1024.0f || y1 - y0 >= 512.0f);
            }
            for (h = 0; h < 2; h++) {
                /* the whole polygon, or a quad's half that is drawn while the other is not */
                int whole = h == 0 && keep[0] && (!quad || keep[1]);
                int half = quad && keep[h] && !keep[1 - h];
                int pn = whole ? nv : 3;

                if (!whole && !half) {
                    continue;
                }
                p = add_prim(out, it,
                    (r_u16)((whole && quad ? R_PRIM_QUAD : 0) | (gouraud ? R_PRIM_GOURAUD : 0) |
                            (tex ? R_PRIM_TEXTURED : 0) | (tex && (code & 1) ? R_PRIM_RAW : 0) |
                            ((code & 2) ? R_PRIM_SEMI : 0) | ((mode & 0x200) ? 0 : R_PRIM_NO_DITHER)));
                if (p != NULL) {
                    p->abr = (r_u8)(((tex ? tpage : mode) >> 5) & 3);
                    p->tpage = (r_u16)tpage;
                    p->clut = clut;
                    for (k = 0; k < pn; k++) {
                        p->v[k] = vs[whole ? k : halves[h][k]];
                    }
                    if (tex && !ps1_look) {
                        mirror_fix(p, pn);
                    }
                }
                if (whole) {
                    break;
                }
            }
            if (tex) {
                mode = (mode & ~0x9ffu) | (tpage & 0x9ffu);
            }
        } else if (code >= 0x60 && code < 0x80) {
            int tex = (code & 0x04) != 0, size = (code >> 3) & 3, k, wd, ht;
            r_u32 xy = w[i + 1], uv = tex ? w[i + 2] : 0, wh = size == 0 ? w[i + (tex ? 3 : 2)] : 0;
            float x, y, u, v;

            wd = size == 0 ? (int)(wh & 0x3ff) : size == 1 ? 1 : size == 2 ? 8 : 16;
            ht = size == 0 ? (int)((wh >> 16) & 0x1ff) : wd;
            p = wd > 0 && ht > 0
                    ? add_prim(out, it,
                          (r_u16)(R_PRIM_QUAD | R_PRIM_NO_DITHER | (tex ? R_PRIM_TEXTURED : 0) |
                                  (tex && (code & 1) ? R_PRIM_RAW : 0) | ((code & 2) ? R_PRIM_SEMI : 0)))
                    : NULL;
            if (p != NULL) {
                p->abr = (r_u8)((mode >> 5) & 3);
                p->tpage = (r_u16)(tex ? (mode & 0x1ff) : 0);
                p->clut = (r_u16)(uv >> 16);
                x = sext11(xy);
                y = sext11(xy >> 16);
                u = (float)(uv & 0xff);
                v = (float)((uv >> 8) & 0xff);
                for (k = 0; k < 4; k++) {
                    RVertex *q = &p->v[k];

                    set_rgb(q, w[i]);
                    q->x = x + ((k & 1) ? (float)wd : 0.0f);
                    q->y = y + ((k & 2) ? (float)ht : 0.0f);
                    q->z = 0.0f;
                    q->u = u + ((k & 1) ? (float)wd : 0.0f);
                    q->v = v + ((k & 2) ? (float)ht : 0.0f);
                }
            }
        }
        i += len;
    }
}

/* The message dim (docs/M2_2D.md). talk_draw_overlay (ui/ui_draw.c, 0x80028784) dims the screen behind a card:
 * a full-screen flat quad, subtractive (ABR 2), 0..15 as the card's screen fade comes in (CARD_FADE_IN) and 16..1
 * as it goes (CARD_FADE_OUT). While the card itself fades in, shows and fades out it holds the dim at 16, but only
 * for talk_overlay_mode 0 (a spoken line). talk_show_message's cards (mode 2: an inscription, a wall's text) get
 * no hold, so the screen comes back to full brightness behind the text, then drops to 16 at once as it closes (a
 * dark flash) and fades back. In modern, with message_dim on, a mode 2 card gets mode 0's hold: the same packet
 * (ui_fill_rect's POLY_F4 with ui_add_draw_mode's E1h after it in the OT, so drawn before it), in the same place
 * (the head of OT entry 0 after ot2's hands: the first R_LAYER_2D item; the card, the HUD and the rest of entry 0
 * come after it). */
static const r_u32 message_dim_words[] = {
    0xe1000040u,                        /* SetDrawMode(.., GetTPage(0, 2, 0, 0), ..): ABR 2, subtract */
    0x2a101010u,                        /* POLY_F4, semi-transparent, 16 16 16 */
    0x00000000u, 0x00000140u,           /* (0, 0), (320, 0) */
    0x00f00000u, 0x00f00140u,           /* (0, 240), (320, 240) */
};
static unsigned long message_dim_count;

unsigned long render_2d_message_dims(void) {
    return message_dim_count;
}

static void emit_message_dim(RDrawList *out) {
    R2DItem it;

    memset(&it, 0, sizeof it);
    it.nwords = (r_u8)(sizeof message_dim_words / sizeof message_dim_words[0]);
    it.layer = R_LAYER_2D;
    it.anchor = R_ANCHOR_AUTO;
    it.mode = 0xe1000040u;
    emit_item(&it, message_dim_words, out, 0);
    message_dim_count++;
}

/* No blackout between areas (docs/GAMEPLAY.md). For 120 vblanks after an area load reaches step 2,
 * area_draw_entry_fade (src/game/gfx/fade.c, 0x80021654) covers the screen with a subtractive quad of level
 * elapsed * 2 before the area's title fades in: quad_add_at_depth(0, 0, 320, 240, 0, 224, 15, 15, 1,
 * getTPage(0, 2, 896, 256), getClut(560, 496), level, level, level, 0), a POLY_FT4 at the head of OT entry 0.
 * The world hook records the level it drew this tick (RFrame.entry_fade_dark); with skip_area_blackout on (in
 * modern: the PS1 look, and so the oracle comparison, keeps retail's black), the
 * first entry-0 item that is exactly that packet is left out, so the world shows (the title card after it and
 * every other fade are drawn). Only the picture changes: the game draws and runs as before. */
#define ENTRY_FADE_TPAGE 0x5eu /* getTPage(0, 2, 896, 256) */
#define ENTRY_FADE_CLUT 0x7c23u /* getClut(560, 496) */
static unsigned long blackout_skipped, blackout_unmatched;

unsigned long render_2d_blackout_skips(unsigned long *unmatched) {
    if (unmatched != NULL) {
        *unmatched = blackout_unmatched;
    }
    return blackout_skipped;
}

static int entry_fade_packet(const R2DItem *it, const r_u32 *w, int level) {
    r_u32 lv = (r_u32)level;

    return it->ot_key == 0 && it->nwords == 9 && w[0] == (0x2e000000u | lv << 16 | lv << 8 | lv) && w[1] == 0 &&
           w[2] == (ENTRY_FADE_CLUT << 16 | 224u << 8) && w[3] == 320 &&
           w[4] == (ENTRY_FADE_TPAGE << 16 | 224u << 8 | 15u) && w[5] == 240u << 16 && (w[6] & 0xffffu) == 239u << 8 &&
           w[7] == (240u << 16 | 320u) && (w[8] & 0xffffu) == (239u << 8 | 15u); /* (uv2, uv3: the pads above them are garbage) */
}

/* M2h: the HUD records whose size the game changes every tick: the weapon (0) and magic (1) gauges (hud_update,
 * src/game/ui/hud.c: their width from the gauge, the magic gauge's left edge with it). The game moves them in
 * 20 Hz steps; a picture between the ticks draws their edges between the two ticks' (the rest of the 2D is the
 * latest tick's) */
static const r_u8 hud_gauges[] = { 0, 1 };

static int hud_gauge(int hud) {
    size_t i;

    if (hud >= HUD_VS_BARS && hud < HUD_VS_FLAMES) {
        return 1;
    }
    for (i = 0; i < sizeof hud_gauges; i++) {
        if (hud == hud_gauges[i] + 1) {
            return 1;
        }
    }
    return 0;
}

/* the item of the previous tick's 2D chunk that drew the same HUD record (NULL: none) */
static const R2DItem *prev_hud_item(const RChunk *prev, int hud) {
    const unsigned char *base = render_chunk_payload(prev), *at, *end = base + prev->size;
    const R2DHeader *h = (const R2DHeader *)(const void *)base;
    r_u32 n;

    if (prev->size < sizeof *h) {
        return NULL;
    }
    for (at = base + sizeof *h, n = 0; n < h->count && at + sizeof(R2DItem) <= end; n++) {
        const R2DItem *it = (const R2DItem *)(const void *)at;

        if (at + sizeof *it + (size_t)it->nwords * 4u > end) {
            break;
        }
        if (it->hud == hud) {
            return it;
        }
        at += sizeof *it + (size_t)it->nwords * 4u;
    }
    return NULL;
}

/* the word holding corner k's position in a flat-shaded quad packet (F4 or FT4) or a G4, or -1 */
static int quad_xy_word(const r_u32 *w, int n, int k) {
    unsigned code = n > 0 ? w[0] >> 24 : 0;
    int at;

    if (code >= 0x38 && code <= 0x3b) {
        at = 1 + k * 2;
        return at < n ? at : -1;
    }
    if (code < 0x28 || code > 0x2f) {
        return -1;
    }
    at = 1 + k * ((code & 0x04) ? 2 : 1);
    return at < n ? at : -1;
}

/* a gauge drawn as the primitives out->prims[from..] (one quad): its corners' x between the previous tick's
 * packet's (t = 0) and the latest's (t = 1). The y, the texture and the colour stay the latest tick's */
static void lerp_gauge(const R2DItem *it, const R2DItem *was, float t, RDrawList *out, int from, int whole) {
    const r_u32 *w = (const r_u32 *)(const void *)(it + 1), *pw = (const r_u32 *)(const void *)(was + 1);
    RPrim *p;
    int k;

    if (out->count != from + 1 || was->nwords != it->nwords || (pw[0] >> 24) != (w[0] >> 24)) {
        return;
    }
    p = &out->prims[from];
    for (k = 0; k < 4; k++) {
        int at = quad_xy_word(w, it->nwords, k);
        float x0;

        if (at < 0 || sext11(pw[at] >> 16) != sext11(w[at] >> 16)) {
            return; /* (moved vertically: not the same bar) */
        }
        x0 = sext11(pw[at]);
        p->v[k].x = x0 + t * (p->v[k].x - x0);
        if (whole) {
            p->v[k].x = floorf(p->v[k].x + 0.5f); /* (the PS1 look: whole pixels, as the GPU takes them) */
        }
    }
}

/* the status icons' records (src/game/core/main.c hud_sprites: 4-12 the ailments, 37-44 the timed effects and the
 * durability warning): drawn in a row under the HP gauge with status_display on (modern; render_status_row.c). Display
 * only: the game draws them as ever */
static int status_icon(int hud) {
    return (hud >= 4 + 1 && hud <= 12 + 1) || (hud >= 37 + 1 && hud <= 44 + 1);
}

/* the status icons among the items, bit i: hud_sprites record i */
static unsigned long long status_icons(const unsigned char *const *items, r_u32 n) {
    unsigned long long shown = 0;
    r_u32 i;

    for (i = 0; i < n; i++) {
        int hud = ((const R2DItem *)(const void *)items[i])->hud;

        if (status_icon(hud)) {
            shown |= 1ull << (hud - 1);
        }
    }
    return shown;
}

/* the records that fade with the HUD (port/include/port/hud_fade.h): the gauges, the numbers and the status icons; not
 * the quick item row (26-30) nor the damage numbers (32-35) */
static int hud_fades(int hud) {
    return (hud >= 0 + 1 && hud <= 24 + 1) || (hud >= 37 + 1 && hud <= 44 + 1);
}

/* the primitives out->prims[from..] at what is left of the HUD, 1 .. 254 of 255 (RPrim.pad) */
static void fade_prims(RDrawList *out, int from, int left) {
    for (; from < out->count; from++) {
        out->prims[from].pad = (r_u8)left;
    }
}

/* one item, its gauge's edges between the ticks when the picture is between them */
static void emit_2d(const RDrawCtx *ctx, const R2DItem *it, const RChunk *prev, RDrawList *out) {
    int from = out->count;
    const R2DItem *was;

    emit_item(it, (const r_u32 *)(const void *)(it + 1), out, ctx->settings->ps1_look);
    if (ctx->ip == NULL || prev == NULL || ctx->t >= 1.0f || !hud_gauge(it->hud)) {
        return;
    }
    was = prev_hud_item(prev, it->hud);
    if (was != NULL) {
        lerp_gauge(it, was, ctx->t, out, from, ctx->settings->ps1_look);
    }
}

/* the equip screen's two columns of figures (menu_equip_draw_item_panel: 12-high letters from x 165, y 46 to x 294, y 142),
 * left out while a page of the port's is there (port/include/port/stats.h). Nothing else there is a letter's size */
static int equip_figure(const RPrim *p) {
    int corners = (p->flags & R_PRIM_QUAD) ? 4 : 3, k;

    if (!(p->flags & R_PRIM_TEXTURED) || p->v[corners - 1].x - p->v[0].x > 12.5f ||
            p->v[corners - 1].y - p->v[0].y < 11.5f || p->v[corners - 1].y - p->v[0].y > 12.5f) {
        return 0;
    }
    for (k = 0; k < corners; k++) {
        if (p->v[k].x < 164.0f || p->v[k].x > 300.0f || p->v[k].y < 45.0f || p->v[k].y > 144.0f) {
            return 0;
        }
    }
    return 1;
}

static void drop_equip_figures(RDrawList *out, int from) {
    int kept = from, i;

    for (i = from; i < out->count; i++) {
        if (!equip_figure(&out->prims[i])) {
            out->prims[kept++] = out->prims[i];
        }
    }
    out->count = kept;
}

/* one item, faded when it is the HUD's and the HUD fades (left: 255 all of it seen, 0 none); row: the records that
 * the status row takes (0: none, all where the game puts them) */
static void draw_item(const RDrawCtx *ctx, const R2DItem *it, const RChunk *prev, int left, unsigned long long row,
    RDrawList *out) {
    int from = out->count, fades = left < 255 && !ctx->settings->ps1_look && hud_fades(it->hud);

    if (fades && left <= 0) {
        return;
    }
    emit_2d(ctx, it, prev, out);
    if (port_stats_covers_figures()) {
        drop_equip_figures(out, from);
    }
    if (row != 0 && status_icon(it->hud)) {
        render_status_row_place(out, from, row, it->hud - 1, ctx->status_left, ctx->pixels);
    }
    if (fades) {
        fade_prims(out, from, left);
    }
}

void render_2d_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    const unsigned char *base = render_chunk_payload(chunk), *at, *end = base + chunk->size;
    const R2DHeader *h = (const R2DHeader *)(const void *)base;
    static const unsigned char **items;
    static r_u32 cap;
    r_u32 i, n = 0, skip = (r_u32)-1;
    unsigned long long row = 0;
    int dim, left = 255 - (int)(ctx->hud_faded * 255.0f + 0.5f);

    if (chunk->size < sizeof *h) {
        return;
    }
    if (ctx->cur != NULL && ctx->cur->flight.flight != 0) {
        return; /* the cinematic camera: no HUD, text, fade or tint in the picture */
    }
    if (h->count > cap) {
        const unsigned char **p = realloc(items, h->count * sizeof *p);

        if (p == NULL) {
            return;
        }
        items = p;
        cap = h->count;
    }
    for (at = base + sizeof *h; n < h->count && at + sizeof(R2DItem) <= end; n++) {
        const R2DItem *it = (const R2DItem *)(const void *)at;

        items[n] = at;
        at += sizeof *it + (size_t)it->nwords * 4u;
        if (at > end) {
            break;
        }
    }
    /* the layers drawn in the walk's order are added in it; the scene's, ordered by the pipeline as an
     * OT (the last added first within an entry), in reverse */
    if (ctx->settings->status_display && !ctx->settings->ps1_look) {
        row = status_icons(items, n);
    }
    dim = ctx->cur != NULL && ctx->cur->message_dim && ctx->settings->message_dim && !ctx->settings->ps1_look &&
          chunk->id == R_ID(R_KIND_UI, 0, 0, 0);
    if (ctx->cur != NULL && ctx->cur->entry_fade_dark >= 0 && ctx->settings->skip_area_blackout &&
            !ctx->settings->ps1_look && chunk->id == R_ID(R_KIND_UI, 0, 0, 0)) {
        for (i = 0; i < n && skip == (r_u32)-1; i++) {
            const R2DItem *it = (const R2DItem *)(const void *)items[i];

            if (entry_fade_packet(it, (const r_u32 *)(const void *)(it + 1), ctx->cur->entry_fade_dark)) {
                skip = i;
            }
        }
        if (skip != (r_u32)-1) {
            blackout_skipped++;
        } else {
            blackout_unmatched++; /* (the tick drew the quad, but the walk holds no such packet: nothing left out) */
        }
    }
    for (i = 0; i < n; i++) {
        const R2DItem *it = (const R2DItem *)(const void *)items[i];

        if (dim && it->layer == R_LAYER_2D) {
            emit_message_dim(out);
            dim = 0;
        }
        if (i == skip || (ctx->no_hud && it->hud != 0)) {
            continue;
        }
        if (it->layer != R_LAYER_SCENE) {
            draw_item(ctx, it, prev, left, row, out);
        }
    }
    for (i = n; i-- > 0;) {
        const R2DItem *it = (const R2DItem *)(const void *)items[i];

        if (it->layer == R_LAYER_SCENE && i != skip) {
            draw_item(ctx, it, prev, left, row, out);
        }
    }
}
