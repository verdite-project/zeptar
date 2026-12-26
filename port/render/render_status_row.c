/*
 * The status row (status_display; native, modern; docs/AUTOMAP.md "The minimap and the status icons"): the game's own
 * status icons, as its HUD draws them, side by side under the HP gauge instead of at the screen's edges. Each is the clock
 * of its own time: the part that has passed is dark, clockwise from the top like a clock's hand going round.
 *
 * They stay the HUD's: the same primitives with their texture and tint, moved, so they fade, scale and go through the CRT filter with the gauges.
 *
 * No background: the ailments' icons have transparent texels round them, but the timed effects' (15-bit pictures) are
 * painted on a dark square of one colour. That colour is found on the picture's edge and the texels of it that reach the
 * edge are left out, with lone specks among them. All are drawn opaque: the game adds the ailments' light to the picture
 * and halves the timed effects' into it, and a dark part would then hardly show in a bright place.
 *
 * Pixel perfect, and all of a size: the ailments' pictures are 16 x 16 texels and the timed effects' 24 x 24, so a texel of
 * the first is a pixel of the HUD and one of the second two thirds of it; each is a whole number of the screen's pixels
 * (row_grid), so that no texel is wider than its neighbour. Each figure (what is left of the picture without its
 * background) is in the middle of its cell.
 *
 * The hand's edge is a straight line at any resolution: the quads of the icon are cut along it, not at its texels.
 */
#include <math.h>
#include <string.h>

#include <port/status_hud.h>
#include <port/status_row.h>

#include "render.h"
#include "vram_store.h"

#define TURN 6.28318531f
#define DARK 0.28f        /* of the icon's light, where the time has passed */
#define HAND_SOFT 0.2f    /* half the width the light changes over at the hand, texels */
#define HALF_PIXEL (0.5f - 1.0f / 256.0f) /* the vertex shaders' PIX: added to every screen-space corner */
#define CORNERS_MAX 8     /* a quad cut four times */
#define ICON_MAX 32       /* texels a side */

/* the row on the screen's pixels: its corner, a cell's side and the way to the next, the texels of the two sizes of picture */
typedef struct {
    float left, top, cell, pitch;
    float texel_16, texel_24;
    float pixels;         /* the screen's pixels a logical pixel */
} RowGrid;

/* the texels of a picture that are its figure's, and the box round them (x1, y1 past the last) */
typedef struct {
    r_u8 at[ICON_MAX][ICON_MAX];
    int x0, y0, x1, y1;
} Figure;

/* an icon at its place in the row: its primitive as the game drew it, and the texels it shows */
typedef struct {
    RPrim quad;
    float x, y, texel;    /* its top left corner and a texel's side, logical pixels */
    float middle_x, middle_y; /* the figure's middle, texels: the hand turns round it */
    int u, v, w, h;
    float passed;         /* the share of its time that has passed */
} RowIcon;

/* a convex piece of the icon, its corners in texels from the icon's top left */
typedef struct {
    float x, y;
} Corner;

typedef struct {
    Corner at[CORNERS_MAX];
    int count;
} Piece;

static void add_prim(RDrawList *out, const RPrim *prim) {
    RPrim *p = render_list_add(out, prim->path);

    if (p != NULL) {
        *p = *prim;
    }
}

/* ---- the icon ------------------------------------------------------------------------------------ */
/* a line through the picture: how far a corner is on its positive side, a x + b y - c in texels */
typedef struct {
    float a, b, c;
} Line;

static float side_of(const Line *l, Corner p) {
    return l->a * p.x + l->b * p.y - l->c;
}

/* the part of `in` on the line's positive side */
static Piece cut_piece(const Piece *in, Line l) {
    Piece out;
    int i;

    out.count = 0;
    for (i = 0; i < in->count; i++) {
        Corner p = in->at[i], q = in->at[(i + 1) % in->count];
        float dp = side_of(&l, p), dq = side_of(&l, q);

        if (dp >= 0.0f && out.count < CORNERS_MAX) {
            out.at[out.count++] = p;
        }
        if ((dp > 0.0f && dq < 0.0f) || (dp < 0.0f && dq > 0.0f)) {
            float t = dp / (dp - dq);
            Corner c = { p.x + t * (q.x - p.x), p.y + t * (q.y - p.y) };

            if (out.count < CORNERS_MAX) {
                out.at[out.count++] = c;
            }
        }
    }
    return out;
}

static Line opposite(Line l, float offset) {
    Line o = { -l.a, -l.b, -l.c - offset };

    return o;
}

static Line moved(Line l, float offset) {
    l.c += offset;
    return l;
}

/* the piece's corner in the picture, with the icon's tint at `light` (0 .. 1) */
static RVertex corner_vertex(const RowIcon *icon, Corner c, float light) {
    RVertex q = icon->quad.v[0];

    q.x = icon->x + c.x * icon->texel;
    q.y = icon->y + c.y * icon->texel;
    q.u = (float)icon->u + c.x;
    q.v = (float)icon->v + c.y;
    q.r = (r_u8)((float)q.r * light + 0.5f);
    q.g = (r_u8)((float)q.g * light + 0.5f);
    q.b = (r_u8)((float)q.b * light + 0.5f);
    return q;
}

/* the piece as triangles; hand: the light goes from dark to whole across this line, NULL: `light` all over */
static void add_piece(RDrawList *out, const RowIcon *icon, const Piece *piece, const Line *hand, float light) {
    RVertex v[CORNERS_MAX];
    RPrim p = icon->quad;
    int i;

    for (i = 0; i < piece->count; i++) {
        if (hand != NULL) {
            float t = side_of(hand, piece->at[i]) / (2.0f * HAND_SOFT) + 0.5f;

            light = DARK + (1.0f - DARK) * fminf(1.0f, fmaxf(0.0f, t));
        }
        v[i] = corner_vertex(icon, piece->at[i], light);
    }
    p.flags = (r_u16)((p.flags & ~R_PRIM_QUAD) | R_PRIM_GOURAUD);
    for (i = 2; i < piece->count; i++) {
        p.v[0] = v[0];
        p.v[1] = v[i - 1];
        p.v[2] = v[i];
        add_prim(out, &p);
    }
}

/* the hand through the figure's middle, its positive side what is still to come */
static Line hand_of(const RowIcon *icon) {
    const float turn = icon->passed * TURN;
    Line l;

    l.a = cosf(turn);
    l.b = sinf(turn);
    l.c = l.a * icon->middle_x + l.b * icon->middle_y;
    return l;
}

/* a piece in the half of the picture the hand is in: dark behind it, bright before it */
static void add_swept(RDrawList *out, const RowIcon *icon, const Piece *half) {
    Line hand = hand_of(icon);
    Piece behind = cut_piece(half, opposite(hand, HAND_SOFT)), before = cut_piece(half, moved(hand, HAND_SOFT));
    Piece edge = cut_piece(half, moved(hand, -HAND_SOFT));

    edge = cut_piece(&edge, opposite(hand, -HAND_SOFT));
    add_piece(out, icon, &behind, NULL, DARK);
    add_piece(out, icon, &edge, &hand, 1.0f);
    add_piece(out, icon, &before, NULL, 1.0f);
}

/* the texels x0 .. x1, y0 .. y1 at their place: the right half (the first half of the time) and the left one */
static void add_texels(RDrawList *out, const RowIcon *icon, int x0, int y0, int x1, int y1) {
    const Line middle = { 1.0f, 0.0f, icon->middle_x };
    const Piece all = { { { (float)x0, (float)y0 }, { (float)x1, (float)y0 }, { (float)x1, (float)y1 },
                          { (float)x0, (float)y1 } }, 4 };
    Piece right, left;

    if (icon->passed <= 0.0f || icon->passed >= 1.0f) {
        add_piece(out, icon, &all, NULL, icon->passed <= 0.0f ? 1.0f : DARK);
        return;
    }
    right = cut_piece(&all, middle);
    left = cut_piece(&all, opposite(middle, 0.0f));
    if (icon->passed < 0.5f) {
        add_swept(out, icon, &right);
        add_piece(out, icon, &left, NULL, 1.0f);
    } else {
        add_piece(out, icon, &right, NULL, DARK);
        add_swept(out, icon, &left);
    }
}

/* the picture's depth: 0 of 4 bits a texel, 1 of 8, both with a palette, 2 of 15-bit colours */
static int icon_depth(const RowIcon *icon) {
    int depth = (icon->quad.tpage >> 7) & 3;

    return depth > 2 ? 2 : depth;
}

static unsigned short vram_at(int x, int y) {
    return vram_store[(y & (VRAM_STORE_H - 1)) * VRAM_STORE_W + (x & (VRAM_STORE_W - 1))];
}

/* the picture's colour at (x, y), 0 transparent */
static unsigned short icon_texel(const RowIcon *icon, int x, int y) {
    int depth = icon_depth(icon), u = icon->u + x;
    int page = (icon->quad.tpage & 15) * 64, py = ((icon->quad.tpage >> 4) & 1) * 256 + icon->v + y;
    int palette_x = (icon->quad.clut & 63) * 16, palette_y = icon->quad.clut >> 6;

    if (depth == 0) {
        return vram_at(palette_x + (vram_at(page + u / 4, py) >> (u & 3) * 4 & 15), palette_y);
    }
    if (depth == 1) {
        return vram_at(palette_x + (vram_at(page + u / 2, py) >> (u & 1) * 8 & 255), palette_y);
    }
    return vram_at(page + u, py);
}

static int on_edge(const RowIcon *icon, int x, int y) {
    return x == 0 || y == 0 || x == icon->w - 1 || y == icon->h - 1;
}

/* the colour most of the picture's edge has: 1, or 0 when no colour has half of it (no background) */
static int background_of(const RowIcon *icon, unsigned short *colour) {
    int x, y, votes = 0, count = 0, edge = 0;
    unsigned short c = 0;

    for (y = 0; y < icon->h; y++) {
        for (x = 0; x < icon->w; x++) {
            unsigned short t = icon_texel(icon, x, y);

            if (!on_edge(icon, x, y)) {
                continue;
            }
            if (votes == 0) {
                c = t;
            }
            votes += t == c ? 1 : -1;
        }
    }
    for (y = 0; y < icon->h; y++) {
        for (x = 0; x < icon->w; x++) {
            if (on_edge(icon, x, y)) {
                edge++;
                count += icon_texel(icon, x, y) == c;
            }
        }
    }
    *colour = c;
    return count * 2 > edge;
}

/* the same colour but for a step of 31 a channel (the square's dithering) */
static int near_colour(unsigned short a, unsigned short b) {
    int shift;

    for (shift = 0; shift < 15; shift += 5) {
        int d = (a >> shift & 31) - (b >> shift & 31);

        if (d < -1 || d > 1) {
            return 0;
        }
    }
    return 1;
}

/* a speck of the background's: a texel with nothing of the figure beside it (x, y not on the edge) */
static int speck(r_u8 cut[ICON_MAX][ICON_MAX], int x, int y) {
    return cut[y - 1][x] && cut[y + 1][x] && cut[y][x - 1] && cut[y][x + 1];
}

/* cut[y][x]: the background's texels, from the edge inward, and its specks */
static void cut_background(const RowIcon *icon, unsigned short colour, r_u8 cut[ICON_MAX][ICON_MAX]) {
    int x, y, found = 1;

    memset(cut, 0, ICON_MAX * ICON_MAX);
    while (found) {
        found = 0;
        for (y = 0; y < icon->h; y++) {
            for (x = 0; x < icon->w; x++) {
                int open = on_edge(icon, x, y) || cut[y - 1][x] || cut[y + 1][x] || cut[y][x - 1] || cut[y][x + 1];

                if (!cut[y][x] && open && near_colour(icon_texel(icon, x, y), colour)) {
                    cut[y][x] = 1;
                    found = 1;
                }
            }
        }
    }
    for (y = 1; y < icon->h - 1; y++) {
        for (x = 1; x < icon->w - 1; x++) {
            cut[y][x] |= (r_u8)speck(cut, x, y);
        }
    }
}

/* the figure's box; 0: there is no figure */
static int measure(const RowIcon *icon, Figure *f) {
    int x, y;

    f->x0 = icon->w;
    f->y0 = icon->h;
    f->x1 = f->y1 = 0;
    for (y = 0; y < icon->h; y++) {
        for (x = 0; x < icon->w; x++) {
            if (f->at[y][x]) {
                f->x0 = x < f->x0 ? x : f->x0;
                f->y0 = y < f->y0 ? y : f->y0;
                f->x1 = x + 1 > f->x1 ? x + 1 : f->x1;
                f->y1 = y + 1 > f->y1 ? y + 1 : f->y1;
            }
        }
    }
    return f->x1 > f->x0;
}

/* what the picture shows without its background; all of it for a mod's (another memory) and one with no figure */
static void find_figure(const RowIcon *icon, Figure *f) {
    r_u8 cut[ICON_MAX][ICON_MAX] = { { 0 } };
    int x, y, readable = !(icon->quad.tpage & VRAM_ADDED_PAGE) && !(icon->quad.clut & VRAM_ADDED_CLUT);
    unsigned short background;

    if (readable && icon_depth(icon) == 2 && background_of(icon, &background)) {
        cut_background(icon, background, cut);
    }
    for (y = 0; y < icon->h; y++) {
        for (x = 0; x < icon->w; x++) {
            f->at[y][x] = !readable || (!cut[y][x] && icon_texel(icon, x, y) != 0);
        }
    }
    if (!measure(icon, f)) {
        memset(f->at, 1, sizeof f->at);
        measure(icon, f);
    }
}

static void add_figure(RDrawList *out, const RowIcon *icon, const Figure *f) {
    int x, y, end;

    for (y = f->y0; y < f->y1; y++) {
        for (x = f->x0; x < f->x1; x = end) {
            for (end = x + 1; end < f->x1 && f->at[y][end] == f->at[y][x]; end++) {
            }
            if (f->at[y][x]) {
                add_texels(out, icon, x, y, end, y + 1);
            }
        }
    }
}

/* ---- the row's place ----------------------------------------------------------------------------- */
/* in the screen's pixels: whole ones, but for a timed effect's texels in a picture under 480 lines, where two thirds of a
 * pixel of the HUD is less than one */
static RowGrid row_grid(float pixels) {
    RowGrid g;

    g.pixels = pixels >= 1.0f ? pixels : 1.0f; /* (smaller than the game's own picture, or not known: logical pixels) */
    g.texel_16 = floorf(g.pixels + 0.01f);
    g.texel_24 = g.texel_16 >= 2.0f ? floorf(g.texel_16 * 2.0f / 3.0f + 0.5f) : 2.0f / 3.0f;
    g.cell = fmaxf(16.0f * g.texel_16, 24.0f * g.texel_24);
    g.pitch = floorf(g.cell + 0.5f) + (float)PORT_STATUS_ROW_GAP * g.texel_16;
    g.left = floorf(((float)PORT_STATUS_ROW_X + HALF_PIXEL) * g.pixels + 0.5f);
    g.top = floorf(((float)PORT_STATUS_ROW_Y + HALF_PIXEL) * g.pixels + 0.5f);
    return g;
}

/* where the picture starts for its texels from .. to to be in the middle of the cell that starts at `cell` */
static float centred(const RowGrid *g, float cell, float texel, int from, int to) {
    float start = cell + floorf((g->cell - (float)(to - from) * texel) * 0.5f + 0.01f) - (float)from * texel;

    return start / g->pixels - HALF_PIXEL;
}

/* the icon in the row's cell number `slot` (from 0) */
static void put_in_cell(RowIcon *icon, const Figure *f, int slot, float pixels) {
    RowGrid g = row_grid(pixels);
    float texel = icon->w > 16 ? g.texel_24 : g.texel_16;

    icon->texel = texel / g.pixels;
    icon->x = centred(&g, g.left + (float)(slot % PORT_STATUS_ROW_LENGTH) * g.pitch, texel, f->x0, f->x1);
    icon->y = centred(&g, g.top + (float)(slot / PORT_STATUS_ROW_LENGTH) * g.pitch, texel, f->y0, f->y1);
    icon->middle_x = (float)(f->x0 + f->x1) * 0.5f;
    icon->middle_y = (float)(f->y0 + f->y1) * 0.5f;
}

/* how many of `shown` come before `record` */
static int slot_of(unsigned long long shown, int record) {
    int i, slot = 0;

    for (i = 0; i < record; i++) {
        slot += (int)(shown >> i & 1);
    }
    return slot;
}

void render_status_row_place(RDrawList *out, int from, unsigned long long shown, int record, const float *left, float pixels) {
    const r_u16 textured_quad = R_PRIM_QUAD | R_PRIM_TEXTURED;
    float share = left != NULL ? left[record] : -1.0f;
    RowIcon icon;
    Figure figure;

    if (out->count != from + 1 || (out->prims[from].flags & textured_quad) != textured_quad) {
        return;
    }
    icon.quad = out->prims[from];
    icon.quad.anchor = R_ANCHOR_LEFT;
    icon.quad.flags &= (r_u16)~R_PRIM_SEMI;
    icon.u = (int)icon.quad.v[0].u;
    icon.v = (int)icon.quad.v[0].v;
    icon.w = (int)icon.quad.v[3].u - icon.u;
    icon.h = (int)icon.quad.v[3].v - icon.v;
    if (icon.w <= 0 || icon.h <= 0 || icon.w > ICON_MAX || icon.h > ICON_MAX) {
        return;
    }
    icon.passed = share >= 0.0f ? 1.0f - share : 0.0f;
    find_figure(&icon, &figure);
    put_in_cell(&icon, &figure, slot_of(shown, record), pixels);
    out->count = from; /* (the icon where the game drew it gives way to the row's) */
    add_figure(out, &icon, &figure);
}
