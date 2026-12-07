/*
 * The save states', quick saves' and teleport's keys (docs/SAVE_STATES.md): the window's
 * (port/platform/platform_sdl.c) and --press's, which presses them at given vblanks so that the
 * tests go through the same path headless.
 */
#include "keys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/quicksave.h>
#include <port/savestate.h>

#include "../render/render.h"

#define MAX_PRESSES 32

typedef struct {
    unsigned int vblank;
    int key, shift;
} Press;

static Press presses[MAX_PRESSES];
static int press_count, press_next;

void port_state_choose_slot(int slot) {
    char value[16];

    port_state_set_slot(slot);
    snprintf(value, sizeof value, "%d", port_state_slot());
    render_set_option("save_slot", value); /* (marks the key changed: settings_write writes it) */
    render_settings_save();                /* (no settings file in this run, headless: nothing written) */
}

void port_key(int key, int shift) {
    int slot = port_state_slot();

    switch (key) {
    case PORT_KEY_F5:
        port_state_request_save(slot);
        break;
    case PORT_KEY_F7:
        port_state_request_load(slot);
        break;
    case PORT_KEY_F6:
        port_state_choose_slot(slot + (shift ? -1 : 1));
        port_state_notify("Slot %d", port_state_slot());
        break;
    case PORT_KEY_F2:
        port_quick_request_save(slot);
        break;
    case PORT_KEY_F4:
        port_quick_request_load(slot);
        break;
    case PORT_KEY_F9:
        port_teleport_cycle(shift ? -1 : 1);
        break;
    case PORT_KEY_F10:
        port_teleport_go();
        break;
    default:
        break;
    }
}

void port_keys_vblank(void) {
    while (press_next < press_count && presses[press_next].vblank <= port_vblank_count) {
        port_log("[keys] F%d%s at vblank %u\n", presses[press_next].key, presses[press_next].shift ? " (shift)" : "",
            port_vblank_count);
        port_key(presses[press_next].key, presses[press_next].shift);
        press_next++;
    }
}

static int compare_presses(const void *a, const void *b) {
    const Press *x = a, *y = b;

    return x->vblank < y->vblank ? -1 : x->vblank > y->vblank;
}

/* --press VBLANK:KEY[,...]: KEY F2, F4, F5, F6, F7, F9, F10, or S-F6 / S-F9 with shift */
int port_keys_parse_option(int argc, char **argv, int *i) {
    char *text, *item;

    if (strcmp(argv[*i], "--press") != 0 || *i + 1 >= argc) {
        return 0;
    }
    text = argv[++*i];
    for (item = strtok(text, ","); item != NULL; item = strtok(NULL, ",")) {
        char *end;
        unsigned long vblank = strtoul(item, &end, 10);
        int shift = 0, key;

        if (end == item || *end != ':' || press_count == MAX_PRESSES) {
            fprintf(stderr, "--press wants VBLANK:KEY[,...] (at most %d), not %s\n", MAX_PRESSES, item);
            exit(1);
        }
        end++;
        if (strncmp(end, "S-", 2) == 0) {
            shift = 1;
            end += 2;
        }
        key = (end[0] == 'F' || end[0] == 'f') ? atoi(end + 1) : 0;
        if (key != 2 && key != 4 && (key < 5 || key > 7) && key != 9 && key != 10) {
            fprintf(stderr, "--press: no key %s (F2, F4, F5, F6, F7, F9, F10)\n", end);
            exit(1);
        }
        presses[press_count].vblank = (unsigned int)vblank;
        presses[press_count].key = key;
        presses[press_count].shift = shift;
        press_count++;
    }
    qsort(presses, (size_t)press_count, sizeof(presses[0]), compare_presses);
    return 1;
}

const char *port_keys_usage(void) {
    return "  --press VBLANK:KEY[,...]  press a save state key at that vblank (F2 F4 F5 F6 F7 F9 F10,\n"
           "                    S-F6 with shift; tests, headless)\n";
}
