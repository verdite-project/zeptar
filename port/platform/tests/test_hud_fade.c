/*
 * The HUD's fade when idle (port/platform/hud_fade.c): off it is always whole; on, it holds for 4 seconds after
 * something happened, goes down to a quarter (Dim) or nothing (Hide) without a step up, comes back in an eighth of a
 * second, also from half way, and a change of the setting shows it.
 */
#include <stdio.h>

#include <port/hud_fade.h>

unsigned int port_vblank_count = 100;
static int mode, woken;

int port_hud_fade_mode(void) {
    return mode;
}

int st_hud_fade_woken(void) {
    return woken;
}

void port_log(const char *format, ...) {
    (void)format;
}

static int failures;

#define CHECK(cond, what)                                                               \
    do {                                                                                \
        if (!(cond)) {                                                                  \
            printf("FAIL: line %d: %s (%.3f)\n", __LINE__, what, port_hud_fade_alpha()); \
            failures++;                                                                 \
        }                                                                               \
    } while (0)

/* n vblanks, polled each; the largest step the alpha took */
static float run(int n) {
    float most = 0.0f;

    while (n-- > 0) {
        float before = port_hud_fade_alpha(), step;

        port_vblank_count++;
        port_hud_fade_vblank();
        step = port_hud_fade_alpha() - before;
        step = step < 0.0f ? -step : step;
        most = step > most ? step : most;
    }
    return most;
}

int main(void) {
    static const float low[PORT_HUD_FADE_COUNT] = { 1.0f, 0.25f, 0.0f };
    int m;

    run(1000);
    CHECK(port_hud_fade_alpha() == 1.0f, "off: always whole");
    for (m = PORT_HUD_FADE_DIM; m < PORT_HUD_FADE_COUNT; m++) {
        mode = m;
        run(240);
        CHECK(port_hud_fade_alpha() == 1.0f, "turned on: seen for 4 seconds");
        CHECK(run(24) < 0.03f, "the fade is smooth");
        CHECK(port_hud_fade_alpha() < 0.7f && port_hud_fade_alpha() > low[m], "half way down");
        woken = 1;
        run(1);
        woken = 0;
        run(7);
        CHECK(port_hud_fade_alpha() == 1.0f, "back from half way");
        run(300);
        CHECK(port_hud_fade_alpha() == low[m], "down to the setting's low");
        run(1000);
        CHECK(port_hud_fade_alpha() == low[m], "and it stays there");
        woken = 1;
        CHECK(run(1) < 0.2f, "it comes back over a few vblanks");
        run(1000);
        CHECK(port_hud_fade_alpha() == 1.0f, "whole while something keeps it");
        woken = 0;
        run(1000);
    }
    mode = PORT_HUD_FADE_OFF;
    run(1);
    CHECK(port_hud_fade_alpha() == 1.0f, "turned off: whole at once");
    mode = PORT_HUD_FADE_HIDE;
    port_vblank_count = 0xffffff00u; /* (the count goes round) */
    run(290);
    CHECK(port_hud_fade_alpha() == 0.0f, "across the count's end");
    if (failures == 0) {
        printf("ok\n");
    }
    return failures != 0;
}
