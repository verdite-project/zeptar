/*
 * --kbm-events (docs/CONTROLS.md section 5): synthetic keyboard, mouse and controller events, pushed into SDL's own
 * queue at given vblanks, so that they go through exactly the path a real one's take, headless too. Host code (SDL3).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/controls.h>
#include <port/fuzz.h>
#include <port/host.h>

#include "controls_int.h"

typedef struct {
    unsigned int vblank;
    SDL_Event e;
    int lead; /* `padlead`: a controller as SDL has one, the button's state ahead of its event (below) */
    char what[96]; /* a fuzz run's `do` line, "" none */
} SynthEvent;

/* `padlead down|up BUTTON`: a real controller's order. SDL updates a gamepad's state as it reads the device, before
 * the button's event is taken from the queue, so what polls the state (the game's pad, platform_pad_buttons) can
 * see a press a vblank before the menus get its event. Down: the state at once, the event at the next vblank; up:
 * both at once. (The owner's 12-13 report: the title opened the slot picker on CROSS's state, then the picker took
 * the same press's event as its own.) */
static unsigned int lead_buttons;
static int synth_axes[SDL_GAMEPAD_AXIS_COUNT]; /* `axis` lines: where they left each axis */
static SDL_Event lead_pending[8];
static int lead_pending_count;

static const char *synth_path;
static SynthEvent *synth;
static int synth_count, synth_room, synth_next;

/* the two numbers of a motion or move line (no "nan", no "inf", no more than a mouse can do: they become ints) */
static int read_point(const char *line, float *x, float *y) {
    return sscanf(line, " %*u %*s %f %f", x, y) == 2 && *x >= -1e6f && *x <= 1e6f && *y >= -1e6f && *y <= 1e6f;
}

/* `line`'s event into *s: 1, 0 when the line has none, -1 when it cannot be read (logged) */
static int read_line(const char *line, SynthEvent *s) {
    unsigned int vblank;
    char kind[16], a1[64], rest[128];
    float x, y;
    int n;

    memset(s, 0, sizeof *s);
    rest[0] = 0;
    n = sscanf(line, " %u %15s %63s %127[^\r\n]", &vblank, kind, a1, rest);
    if (n < 3 || line[0] == '#') {
        return 0;
    }
    s->vblank = vblank;
    if (strcmp(kind, "key") == 0 && n == 4) {
        int code = controls_code_of(rest);

        if (code == CODE_NONE || code >= SDL_SCANCODE_COUNT) {
            port_log("[controls] no key %s\n", rest);
            return -1;
        }
        s->e.type = strcmp(a1, "down") == 0 ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        s->e.key.scancode = (SDL_Scancode)code;
        s->e.key.key = SDL_GetKeyFromScancode((SDL_Scancode)code, SDL_KMOD_NONE, false); /* (typing: a name) */
        s->e.key.down = s->e.type == SDL_EVENT_KEY_DOWN;
    } else if (strcmp(kind, "button") == 0 && n == 4) {
        int code = controls_code_of(rest);

        if (code < CODE_MOUSE + 1 || code > CODE_MOUSE + 5) {
            port_log("[controls] no mouse button %s\n", rest);
            return -1;
        }
        s->e.type = strcmp(a1, "down") == 0 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        s->e.button.button = (Uint8)(code - CODE_MOUSE);
        s->e.button.down = s->e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    } else if ((strcmp(kind, "pad") == 0 || strcmp(kind, "padlead") == 0) && n == 4) {
        int code = controls_code_of(rest);

        if (code < CODE_PAD || code >= CODE_COUNT) {
            port_log("[controls] no controller button %s\n", rest);
            return -1;
        }
        s->e.type = strcmp(a1, "down") == 0 ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        s->e.gbutton.button = (Uint8)(code - CODE_PAD);
        s->e.gbutton.down = s->e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        s->lead = strcmp(kind, "padlead") == 0;
    } else if (strcmp(kind, "axis") == 0 && n == 4) {
        SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(a1);
        char *end = NULL;
        long value = strtol(rest, &end, 10);

        if (axis == SDL_GAMEPAD_AXIS_INVALID || end == rest) {
            port_log("[controls] no controller axis %s %s\n", a1, rest);
            return -1;
        }
        s->e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        s->e.gaxis.axis = (Uint8)axis;
        s->e.gaxis.value = (Sint16)SDL_clamp(value, SDL_JOYSTICK_AXIS_MIN, SDL_JOYSTICK_AXIS_MAX);
    } else if (strcmp(kind, "motion") == 0 && read_point(line, &x, &y)) {
        s->e.type = SDL_EVENT_MOUSE_MOTION;
        s->e.motion.xrel = x;
        s->e.motion.yrel = y;
    } else if (strcmp(kind, "move") == 0 && read_point(line, &x, &y)) {
        /* the pointer to (x, y) of the window (--kbm-window's, headless), as it moves free in a menu */
        s->e.type = SDL_EVENT_MOUSE_MOTION;
        s->e.motion.which = MM_SYNTH_ID;
        s->e.motion.x = x;
        s->e.motion.y = y;
    } else if (strcmp(kind, "wheel") == 0) {
        s->e.type = SDL_EVENT_MOUSE_WHEEL;
        s->e.wheel.y = strcmp(a1, "up") == 0 ? 1.0f : -1.0f;
    } else if (strcmp(kind, "focus") == 0) {
        s->e.type = strcmp(a1, "lost") == 0 ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED;
    } else if (strcmp(kind, "do") == 0 && port_fuzz_running()) {
        snprintf(s->what, sizeof s->what, "%s %s", a1, rest); /* (port/include/port/fuzz.h) */
    } else {
        port_log("[controls] cannot read \"%s\"\n", line);
        return -1;
    }
    return 1;
}

int controls_synth_add(const char *line) {
    SynthEvent s;
    int r = read_line(line, &s);

    if (r > 0) {
        if (synth_count == synth_room) {
            synth_room = synth_room > 0 ? synth_room * 2 : 64;
            synth = realloc(synth, sizeof *synth * (size_t)synth_room);
            if (synth == NULL) {
                port_exit(1, "out of memory for the synthetic events");
            }
        }
        synth[synth_count++] = s;
    }
    return r < 0 ? -1 : 0;
}

int controls_synth_load(void) {
    const char *path = synth_path;
    FILE *f;
    char line[256];

    if (path == NULL) {
        return 0; /* (--fuzz: they are made as it goes) */
    }
    f = fopen(path, "r");
    if (f == NULL) {
        port_log("[controls] cannot open %s\n", path);
        return -1;
    }
    while (fgets(line, sizeof line, f)) {
        if (controls_synth_add(line) != 0) {
            port_log("[controls] ... in %s\n", path);
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    port_log("[controls] %d synthetic events from %s\n", synth_count, path);
    return 0;
}

void controls_synth_path(const char *path) {
    synth_path = path;
}

void controls_synth_skip(void) {
    if (port_fuzz_running()) {
        return; /* (its ticks go on through a load) */
    }
    while (synth_next < synth_count && synth[synth_next].vblank <= port_vblank_count) {
        synth_next++;
    }
}

int port_controls_synthetic(void) {
    return synth_path != NULL || port_fuzz_running();
}

static unsigned int synth_paused; /* the pause's pictures (port_controls_paused_picture) */

void port_controls_paused_picture(void) {
    synth_paused++;
}

int port_controls_lead_button(int button) {
    return button >= 0 && button < 32 && (lead_buttons >> button & 1u) != 0;
}

int port_controls_synthetic_axis(int axis) {
    return axis >= 0 && axis < SDL_GAMEPAD_AXIS_COUNT ? synth_axes[axis] : 0;
}

void port_controls_vblank(void) {
    unsigned int now;
    int k;

    port_fuzz_tick(); /* (--fuzz: this tick's lines) */
    now = port_fuzz_running() ? port_fuzz_ticks() : port_vblank_count + synth_paused;
    (void)port_controls_listening(); /* (a rebinding's wait ends on its own) */
    for (k = 0; k < lead_pending_count; k++) {
        lead_pending[k].common.timestamp = SDL_GetTicksNS();
        SDL_PushEvent(&lead_pending[k]); /* (a padlead press's event, a vblank after its state) */
    }
    lead_pending_count = 0;
    while (synth_next < synth_count && synth[synth_next].vblank <= now) {
        SynthEvent *s = &synth[synth_next++];
        SDL_Event e = s->e;

        if (s->what[0] != 0) {
            if (port_fuzz_do(s->what) != 0) {
                port_exit(1, "a line of the fuzz run cannot be read");
            }
            continue;
        }
        if (s->lead && e.gbutton.button < 32) {
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                lead_buttons |= 1u << e.gbutton.button;
                if (lead_pending_count < (int)(sizeof lead_pending / sizeof lead_pending[0])) {
                    lead_pending[lead_pending_count++] = e;
                }
                continue;
            }
            lead_buttons &= ~(1u << e.gbutton.button);
        }
        if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            synth_axes[e.gaxis.axis] = e.gaxis.value; /* (SDL's state is ahead of its event too) */
        }
        e.common.timestamp = SDL_GetTicksNS();
        if (!SDL_PushEvent(&e)) {
            port_log("[controls] SDL_PushEvent: %s\n", SDL_GetError());
        }
    }
}
