/*
 * A button pressed twice in a row (docs/CONTROLS.md, "The Original layout's combinations"): the menu's, whose second press
 * the game wants within a third of a second (pad_read, PAD_COMBO_MENU). A slower second one counts here. No state of its own.
 */
#ifndef PORT_DOUBLE_PRESS_H
#define PORT_DOUBLE_PRESS_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_DOUBLE_PRESS_VBLANKS 40 /* from the first press to the second */

typedef struct {
    unsigned int first_vblank;
    int is_waiting; /* for the second */
} PortDoublePress;

typedef enum { PORT_PRESS_NONE, PORT_PRESS_BUTTON, PORT_PRESS_OTHER } PortPress;

/* one vblank's press; 1: it is the second. Another button in between starts it over */
int port_double_press(PortDoublePress *state, PortPress press, unsigned int vblank);

#ifdef __cplusplus
}
#endif

#endif
