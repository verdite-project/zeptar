/* A button pressed twice in a row (port/include/port/double_press.h) */
#include <stdio.h>

#include <port/double_press.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        failures++;
    }
}

int main(void) {
    PortDoublePress state = { 0, 0 };
    const unsigned int late = 0xfffffff0u; /* (the vblank count goes round) */

    check(!port_double_press(&state, PORT_PRESS_BUTTON, 5), "the first press");
    check(!port_double_press(&state, PORT_PRESS_NONE, 20), "nothing pressed");
    check(port_double_press(&state, PORT_PRESS_BUTTON, 5 + PORT_DOUBLE_PRESS_VBLANKS), "the second, just in time");
    check(!port_double_press(&state, PORT_PRESS_BUTTON, 50), "the third is a first again");
    check(!port_double_press(&state, PORT_PRESS_BUTTON, 51 + PORT_DOUBLE_PRESS_VBLANKS), "too late: a first again");
    check(port_double_press(&state, PORT_PRESS_BUTTON, 100), "and its second");
    port_double_press(&state, PORT_PRESS_BUTTON, 200);
    port_double_press(&state, PORT_PRESS_OTHER, 205);
    check(!port_double_press(&state, PORT_PRESS_BUTTON, 210), "another button in between");
    state.is_waiting = 0;
    port_double_press(&state, PORT_PRESS_BUTTON, late);
    check(port_double_press(&state, PORT_PRESS_BUTTON, late + 30), "over the count's end");
    printf("double press: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
