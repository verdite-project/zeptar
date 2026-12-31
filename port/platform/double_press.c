/* A button pressed twice in a row (port/include/port/double_press.h) */
#include <port/double_press.h>

int port_double_press(PortDoublePress *state, PortPress press, unsigned int vblank) {
    int is_second;

    if (press == PORT_PRESS_NONE) {
        return 0;
    }
    is_second = press == PORT_PRESS_BUTTON && state->is_waiting && vblank - state->first_vblank <= PORT_DOUBLE_PRESS_VBLANKS;
    state->is_waiting = press == PORT_PRESS_BUTTON && !is_second;
    state->first_vblank = vblank;
    return is_second;
}
