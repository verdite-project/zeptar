/*
 * The area's name over the minimap (docs/AUTOMAP.md "The area's name over the minimap"): what of it fits and at which
 * size. Pure code (the unit test feeds it a made-up font): the view (port/ui/automap_view.cpp) measures the text in
 * the game's own menu font and draws it; the band above the minimap is kept by port/automap/status_hud.c.
 *
 * Sizes: the game's menu font (STAT.T member 0, docs/NAMES.md) has 12-high cells, the letters 6 wide. "t" below is
 * screen pixels a font texel; the caller gives the limits in it (k * AMAP_LABEL_* with k the screen pixels a logical
 * pixel of the 240-line picture, as the minimap is sized).
 */
#ifndef PORT_AUTOMAP_LABEL_H
#define PORT_AUTOMAP_LABEL_H

#ifdef __cplusplus
extern "C" {
#endif

#define AMAP_LABEL_FONT_H 12.0f  /* the font's cell height, texels */
#define AMAP_LABEL_SCALE 0.6f    /* at most: texels 0.6 logical pixel (7.2 high; the game's menu text is 12, its area
                                    title card bigger still) */
#define AMAP_LABEL_READABLE 0.5f /* the whole name is shortened before it goes under this (6 high) ... */
#define AMAP_LABEL_MIN 0.4f      /* ... and nothing goes under this (4.8 high: 14 pixels at 720 lines, 43 at 2160) */
#define AMAP_LABEL_GAP 1.5f      /* logical pixels between the name and the minimap's frame */
/* the band above the minimap kept for it, logical pixels: the text at its largest, its outline, the gap */
#define AMAP_LABEL_BAND (AMAP_LABEL_FONT_H * AMAP_LABEL_SCALE + 1.3f + AMAP_LABEL_GAP)

/* a text's width in font texels (the caller's font) */
typedef float (*AmapLabelMeasure)(const char *text, void *ctx);

typedef struct {
    char text[96];  /* what to draw ("" nothing fits) */
    float t;        /* its size: screen pixels a texel */
    int shortened;  /* 0 the whole name, 1 its last word left out (AREA, CAVERN, ...), 2 cut short with a '.' */
} AmapLabel;

/*
 * The name in `avail` screen pixels of width: the whole name at up to max_t if it fits at readable_t or more; else
 * without its last word when that is a generic one (AREA, REGION, CAVERN, CAVE, DOMAIN, LAYER) at readable_t or
 * more; else the longer of the two that fits at min_t; else the short form cut a letter at a time and ended with
 * '.' until it fits at min_t. t is then as large as fits, up to max_t, snapped (amap_label_snap).
 */
void amap_label_fit(const char *name, float avail, float max_t, float readable_t, float min_t,
    AmapLabelMeasure measure, void *ctx, AmapLabel *out);

/*
 * A size t (screen pixels a texel) made whole where that keeps it within a fifth of itself and at most fit_t (the
 * largest that fits): whole pixels draw the font's 1-texel strokes even with nearest sampling. Under 1 it stays.
 */
float amap_label_snap(float t, float fit_t);

#ifdef __cplusplus
}
#endif

#endif
