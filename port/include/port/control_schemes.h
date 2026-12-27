/*
 * The control schemes' and the controller layouts' default bindings (port/platform/control_schemes.c; docs/CONTROLS.md
 * section 1), and which actions may share a key.
 *
 *   Keyboard and Mouse  W A S D, the mouse turns, looks and has the hands, E interacts, the wheel and Q the quick items
 *   Keyboard Only       for a player without a mouse: Q and E turn, R and V look, F interacts; no mouse buttons
 *   Controller          the controller layout in force:
 *     Souls               the hands on the bumpers, magic on the triggers, the quick items on the d-pad and B; twin sticks
 *     Default (Classic)   the PS1 pad's own layout, its two-press combinations included; the PS1's sticks
 *     Default (Twin Stick)  the same buttons with twin sticks
 *
 * An action's first PORT_CONTROLS_KEY_BINDS slots hold keys and mouse buttons, the rest controller buttons
 * (port/include/port/controls.h). The two keyboard schemes give the key slots, the controller scheme the controller
 * slots, so picking a scheme rewrites only its own slots. Pure data: no SDL, safe for the unit test.
 */
#ifndef PORT_CONTROL_SCHEMES_H
#define PORT_CONTROL_SCHEMES_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PORT_SCHEME_KEYBOARD_MOUSE, /* the default */
    PORT_SCHEME_KEYBOARD,       /* keyboard only */
    PORT_SCHEME_CONTROLLER,
    PORT_SCHEME_COUNT
};

/* the settings file's word ("keyboard_mouse", "keyboard", "controller") and the menus' name ("Keyboard and Mouse",
 * "Keyboard Only", "Controller"); port_scheme_of: the scheme of a word, -1 for none */
const char *port_scheme_id(int scheme);
const char *port_scheme_title(int scheme);
int port_scheme_of(const char *id);

/* the controller layouts (the settings file's controller_layout: "souls", "classic", "twin_stick"; "modern", Souls' name
 * in older files, reads as it) */
enum {
    PORT_LAYOUT_SOULS, /* the default */
    PORT_LAYOUT_CLASSIC,
    PORT_LAYOUT_TWIN_STICK,
    PORT_LAYOUT_COUNT
};
const char *port_layout_id(int layout);
int port_layout_of(const char *id);
/* 1: its buttons are the PS1 pad's, in play and in menus */
int port_layout_ps1_buttons(int layout);
/* 1: its left stick walks and steps sideways and its right one turns (port/sticks.h, twin); 0: the PS1's, tank */
int port_layout_twin_sticks(int layout);

/* the scheme's default bindings of `action` (a PORT_ACT_*), comma-separated settings names ("E, Mouse Middle"):
 * keys and mouse buttons for the two keyboard schemes, the Souls layout's buttons for the controller's; "" for none */
const char *port_scheme_binds(int scheme, int action);
/* the layout's controller buttons of `action` ("Pad righttrigger"); "" for none */
const char *port_layout_binds(int layout, int action);

/* where an action works: in play, in menus (and messages, movies, the title), in both, or in versus mode's fights */
enum { PORT_CONTEXT_PLAY, PORT_CONTEXT_MENU, PORT_CONTEXT_SYSTEM, PORT_CONTEXT_VERSUS };
int port_action_context(int action);
/* walking, stepping, turning, looking: a key of these held as play starts again goes on moving the player */
int port_action_moves(int action);
/* the cinematic camera's; and those of them that act only while it flies */
int port_action_cinematic(int action);
int port_action_flight_only(int action);
/* 1: one key or button on both would do two things at one press: both in play, both in menus, or either in both. A
 * flight key may share with a play action that waits while the camera flies (the hands, the items), not with one that
 * flies it or still works (walking, looking, the menu, the pause) */
int port_actions_clash(int a, int b);
/* 1: the two are versus mode's, of its two players: a controller's button on both is not one, but each controller's */
int port_actions_two_controllers(int a, int b);

#ifdef __cplusplus
}
#endif

#endif
