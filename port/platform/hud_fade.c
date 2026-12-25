/*
 * The HUD's fade when idle: its timing (port/include/port/hud_fade.h), KF4 holyland's (port/platform/hud_fade.c
 * there): 4 seconds with nothing to show, then 0.8 seconds down; back up in about an eighth of a second.
 */
#include <port/host.h>
#include <port/hud_fade.h>

#define IDLE_VBLANKS 240
#define FADE_VBLANKS 48
#define RISE_VBLANKS 8
#define DIM_ALPHA 0.25f

static float alpha = 1.0f;
static unsigned int woken; /* the vblank something last happened at */
static unsigned int last;  /* the last poll's */
static int last_mode, faded;

static float low_of(int mode) {
    return mode == PORT_HUD_FADE_HIDE ? 0.0f : DIM_ALPHA;
}

void port_hud_fade_vblank(void) {
    unsigned int now = port_vblank_count, steps = now - last;
    int mode = port_hud_fade_mode();
    float low = low_of(mode);

    last = now;
    if (mode == PORT_HUD_FADE_OFF) {
        alpha = 1.0f;
        last_mode = mode;
        faded = 0;
        return;
    }
    /* (a change of the setting shows the HUD for a while, so that it is seen) */
    if (st_hud_fade_woken() || mode != last_mode) {
        woken = now;
        last_mode = mode;
    }
    if (steps > FADE_VBLANKS) {
        steps = FADE_VBLANKS;
    }
    if (now - woken < IDLE_VBLANKS) {
        alpha += (float)steps * (1.0f - low) / (float)RISE_VBLANKS;
        alpha = alpha > 1.0f ? 1.0f : alpha;
    } else {
        alpha -= (float)steps * (1.0f - low) / (float)FADE_VBLANKS;
        alpha = alpha < low ? low : alpha;
    }
    if (faded != (alpha <= low)) { /* (for the tests: when it went and came back) */
        faded = !faded;
        port_log("[hud] vblank %u: %s\n", now, faded ? "faded" : "back");
    }
}

float port_hud_fade_alpha(void) {
    return alpha;
}
