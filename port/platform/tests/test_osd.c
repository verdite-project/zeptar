/*
 * The on-screen line (port/platform/osd.c): a message is drawn white with a black shadow, centred over the
 * game's gauges, a long one in lines under them, nothing else is touched, and no message draws nothing; the
 * disc's font is used where it can be read. With an argument it also writes the picture as a PGM file to look at.
 */
#include <stdio.h>
#include <string.h>

#include <port/screen_pictures.h>
#include <port/screen_texts.h>

#include "../osd.h"

static const char *text;
unsigned int port_vblank_count;

const char *port_state_osd_text(void) {
    return text;
}

/* the cheats and the cinematic camera, as far as a message asks them */
static int hud_hidden, flying, playing;

int port_cheat_hud_hidden(void) {
    return hud_hidden;
}

int port_cinematic_flying(void) {
    return flying;
}

int port_cinematic_playing(void) {
    return playing;
}

/* the disc's menu font: here one solid 7 x 12 letter, '#', else none (the port's own font is drawn then) */
int st_names_font_glyph(int member, unsigned int c, unsigned short *out, int *w, int *h) {
    int i;

    if (member != 0 || c != '#') {
        return -1;
    }
    *w = 7;
    *h = 12;
    for (i = 0; i < 7 * 12; i++) {
        out[i] = 31; /* red */
    }
    return 0;
}

/* (none here: Verdot's pictures/tests has theirs) */
int port_screen_pictures_count(void) {
    return 0;
}

void port_screen_pictures_draw(unsigned char *rgba, int w, int h) {
    (void)rgba;
    (void)w;
    (void)h;
}

enum { SCREEN_W = 320, SCREEN_H = 240 };

/* the drawn pixels' first and last column; 0 when none is */
static int columns(int *first, int *last) {
    static unsigned char rgba[SCREEN_W * SCREEN_H * 4];
    int i, any = 0;

    memset(rgba, 128, sizeof rgba);
    port_osd_draw(rgba, SCREEN_W, SCREEN_H);
    *first = SCREEN_W;
    *last = -1;
    for (i = 0; i < SCREEN_W * SCREEN_H; i++) {
        if (rgba[(size_t)i * 4] != 128) {
            any = 1;
            *first = i % SCREEN_W < *first ? i % SCREEN_W : *first;
            *last = i % SCREEN_W > *last ? i % SCREEN_W : *last;
        }
    }
    return any;
}

/* no message in a take: not with the HUD hidden, not while the camera flies its path; in a free flight they show */
static int takes_fail(void) {
    int shown[4];

    text = "Saved";
    hud_hidden = 1;
    shown[0] = port_osd_wanted();
    flying = 1;
    shown[1] = port_osd_wanted();
    playing = 1;
    shown[2] = port_osd_wanted();
    hud_hidden = flying = playing = 0;
    shown[3] = port_osd_wanted();
    text = NULL;
    return shown[0] || !shown[1] || shown[2] || !shown[3];
}

/* the rows and columns drawn over a grey picture of w x h; 0 when none is */
static int bounds(int w, int h, int *x0, int *x1, int *y0, int *y1) {
    static unsigned char rgba[640 * 480 * 4];
    int i, any = 0;

    memset(rgba, 128, sizeof rgba);
    port_osd_draw(rgba, w, h);
    *x0 = w;
    *y0 = h;
    *x1 = *y1 = -1;
    for (i = 0; i < w * h; i++) {
        if (rgba[(size_t)i * 4] != 128) {
            any = 1;
            *x0 = i % w < *x0 ? i % w : *x0;
            *x1 = i % w > *x1 ? i % w : *x1;
            *y0 = i / w < *y0 ? i / w : *y0;
            *y1 = i / w > *y1 ? i / w : *y1;
        }
    }
    return any;
}

/* a message's place: clear of the gauges (y 16 .. 42) and of the FPS counter over the right one. The line that failed */
static int message_fail(void) {
    int x0, x1, y0, y1;

    text = "Saved";
    if (!bounds(320, 240, &x0, &x1, &y0, &y1) || y0 < 3 || y1 >= 16 || x0 + x1 < 316 || x0 + x1 > 324) {
        return __LINE__;
    }
    if (!bounds(640, 480, &x0, &x1, &y0, &y1) || y1 >= 32 || x1 - x0 < 50) { /* (a picture twice as fine) */
        return __LINE__;
    }
    text = "Cannot load the quick save of the slot chosen: it was saved by another build of the port";
    if (!bounds(320, 240, &x0, &x1, &y0, &y1) || y0 <= 42 || y1 < y0 + 13 || y1 > 100 || x0 < 13 || x1 > 307) {
        return __LINE__;
    }
    text = "nospacesatall/nospacesatall/nospacesatall/nospacesatall/nospacesatall/nospacesatall/nospacesatall/"
           "nospacesatall/nospacesatall/nospacesatall/nospacesatall/nospacesatall/nospacesatall/nospacesatall/and/on";
    if (!bounds(320, 240, &x0, &x1, &y0, &y1) || y0 <= 42 || y1 > 100 || x0 < 13 || x1 > 308) {
        return __LINE__;
    }
    text = "##";
    if (!bounds(320, 240, &x0, &x1, &y0, &y1) || x0 != 153 || x1 != 167 || y0 != 3 || y1 != 15) {
        return __LINE__; /* (14 x 12, and the shadow) */
    }
    text = NULL;
    return 0;
}

/* the mods' texts: where they go, only in play, replaced and taken away. The line that failed, 0 none */
static int texts_fail(void) {
    int first, last, i;
    char key[8];

    port_vblank_count = 100;
    if (!port_screen_text_set("a", "timer", "0:12", 1000, 0) || port_osd_wanted()) {
        return __LINE__;
    }
    port_screen_texts_in_play(98);
    if (!port_osd_wanted() || !columns(&first, &last) || first < 280 || last > 316) {
        return __LINE__;
    }
    port_screen_text_set("a", "timer", "0:11", -5, 5000); /* (held within the picture) */
    if (!columns(&first, &last) || first < 4 || last > 40) {
        return __LINE__;
    }
    port_screen_text_set("b", "timer", "a text far too long for the picture, which is cut off at both of its sides", 500, 500);
    if (!columns(&first, &last) || first > 6 || last < SCREEN_W - 7) { /* (a gap between letters may be at the edge) */
        return __LINE__;
    }
    port_screen_text_set("b", "timer", "", 0, 0);
    port_vblank_count = 200;
    if (columns(&first, &last)) {
        return __LINE__;
    }
    port_screen_texts_in_play(200);
    port_screen_text_set("a", "timer", "", 0, 0);
    if (port_osd_wanted()) {
        return __LINE__;
    }
    for (i = 0; i <= PORT_SCREEN_TEXTS; i++) {
        snprintf(key, sizeof key, "%d", i);
        if (port_screen_text_set("a", key, "x", 0, 0) != (i < PORT_SCREEN_TEXTS)) {
            return __LINE__;
        }
    }
    port_screen_texts_clear();
    return port_osd_wanted() ? __LINE__ : 0;
}

int main(int argc, char **argv) {
    enum { W = 320, H = 240 };
    static unsigned char rgba[W * H * 4];
    int white = 0, black = 0, other = 0, below = 0, i;

    memset(rgba, 128, sizeof(rgba));
    text = NULL;
    port_osd_draw(rgba, W, H);
    for (i = 0; i < W * H * 4; i++) {
        if (rgba[i] != 128) {
            printf("FAIL: no message, but pixel %d changed\n", i / 4);
            return 1;
        }
    }
    text = "State saved: slot 1";
    port_osd_draw(rgba, W, H);
    for (i = 0; i < W * H; i++) {
        const unsigned char *p = rgba + i * 4;

        if (p[0] == 255 && p[1] == 255 && p[2] == 255) {
            white++;
        } else if (p[0] == 0 && p[1] == 0 && p[2] == 0) {
            black++;
        } else if (p[0] != 128 || p[1] != 128 || p[2] != 128 || p[3] != 128) {
            other++;
        }
        if (p[0] != 128 && i / W >= 16) {
            below++;
        }
    }
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");

        if (f != NULL) {
            fprintf(f, "P5\n%d %d\n255\n", W, H);
            for (i = 0; i < W * H; i++) {
                fputc(rgba[i * 4], f);
            }
            fclose(f);
        }
    }
    /* "STATE SAVED: SLOT 1": 16 drawn glyphs of 5x7, some 10 to 20 pixels each */
    if (white < 150 || black < 100 || other != 0 || below != 0) {
        printf("FAIL: %d white, %d black, %d other, %d below the line\n", white, black, other, below);
        return 1;
    }
    text = NULL;
    if (takes_fail()) {
        fprintf(stderr, "a message in a take, or none outside one\n");
        return 1;
    }
    i = message_fail();
    if (i != 0) {
        printf("FAIL: message, line %d\n", i);
        return 1;
    }
    i = texts_fail();
    if (i != 0) {
        printf("FAIL: line %d\n", i);
        return 1;
    }
    printf("ok: %d white, %d shadow pixels\n", white, black);
    return 0;
}
