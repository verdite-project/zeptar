/*
 * The area's name over the minimap: what of it fits and at which size (automap_label.h, docs/AUTOMAP.md "The area's
 * name over the minimap"). Pure code.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "automap_label.h"

float amap_label_snap(float t, float fit_t) {
    float whole = floorf(t + 0.5f);

    if (t < 1.0f || whole < 1.0f) {
        return t;
    }
    if (whole <= fit_t + 1e-4f && fabsf(whole - t) <= 0.2f * t) {
        return whole;
    }
    whole = floorf(t);
    if (whole >= 1.0f && t - whole <= 0.2f * t) {
        return whole; /* (rounded down: still fits) */
    }
    return t;
}

/* the name without its last word when that word only says what kind of place it is */
static int short_form(const char *name, char *out, size_t size) {
    static const char *const generic[] = { "AREA", "REGION", "CAVERN", "CAVE", "DOMAIN", "LAYER" };
    const char *space = strrchr(name, ' ');
    size_t i, len;

    if (space == NULL || space == name) {
        return 0;
    }
    for (i = 0; i < sizeof generic / sizeof generic[0]; i++) {
        if (strcmp(space + 1, generic[i]) == 0) {
            len = (size_t)(space - name);
            while (len > 0 && name[len - 1] == ' ') {
                len--;
            }
            if (len == 0 || len + 1 > size) {
                return 0;
            }
            memcpy(out, name, len);
            out[len] = 0;
            return 1;
        }
    }
    return 0;
}

static float fit_t_of(const char *text, float avail, AmapLabelMeasure measure, void *ctx) {
    float w = measure(text, ctx);

    return w > 0.0f ? avail / w : 0.0f;
}

static void take(AmapLabel *out, const char *text, float fit, float max_t, float min_t, int shortened) {
    float t = fit < max_t ? fit : max_t, snapped = amap_label_snap(t, fit);

    snprintf(out->text, sizeof out->text, "%s", text);
    out->t = snapped >= min_t ? snapped : t; /* (never under the least) */
    out->shortened = shortened;
}

void amap_label_fit(const char *name, float avail, float max_t, float readable_t, float min_t,
    AmapLabelMeasure measure, void *ctx, AmapLabel *out) {
    char shorter[96], cut[96];
    int has_short;
    float fit_full, fit_short = 0.0f;
    size_t len;

    memset(out, 0, sizeof *out);
    if (name == NULL || name[0] == 0 || avail <= 0.0f) {
        return;
    }
    has_short = short_form(name, shorter, sizeof shorter);
    fit_full = fit_t_of(name, avail, measure, ctx);
    if (has_short) {
        fit_short = fit_t_of(shorter, avail, measure, ctx);
    }
    if (fit_full >= readable_t) {
        take(out, name, fit_full, max_t, min_t, 0);
        return;
    }
    if (has_short && fit_short >= readable_t) {
        take(out, shorter, fit_short, max_t, min_t, 1);
        return;
    }
    if (fit_full >= min_t) {
        take(out, name, fit_full, max_t, min_t, 0);
        return;
    }
    if (has_short && fit_short >= min_t) {
        take(out, shorter, fit_short, max_t, min_t, 1);
        return;
    }
    /* cut short, a letter at a time, ended with a '.' (no space before it) */
    snprintf(cut, sizeof cut, "%s", has_short ? shorter : name);
    len = strlen(cut);
    while (len > 1) {
        float fit;

        len--;
        while (len > 1 && cut[len - 1] == ' ') {
            len--;
        }
        cut[len] = '.';
        cut[len + 1] = 0;
        fit = fit_t_of(cut, avail, measure, ctx);
        if (fit >= min_t) {
            take(out, cut, fit, max_t, min_t, 2);
            return;
        }
    }
    /* (nothing fits: drawn none) */
}
