/*
 * The default bindings (port/platform/control_schemes.c; docs/CONTROLS.md section 1), and which actions may share a key.
 * After Holyland's: one set of keys, and a controller layout.
 *
 *   The keys             W A S D, the mouse turns, looks and has the hands, E interacts, the wheel and Q the quick items;
 *                        each has a key as well, for playing without a mouse
 *   The controller's     the layout in force:
 *     Original             the PS1 pad's own buttons, its two-press combinations included
 *     Modern               the hands on the bumpers, magic on the triggers, the quick items on the d-pad and B
 *     Modern (Triggers)    the same with the hands on the triggers and magic on the bumpers
 *
 * The sticks are a setting of their own (stick_controls, port/sticks.h), which a modern layout sets to twin.
 *
 * An action's first PORT_CONTROLS_KEY_BINDS slots hold keys and mouse buttons, the rest controller buttons
 * (port/include/port/controls.h). Pure data: no SDL, safe for the unit test.
 */
#ifndef PORT_CONTROL_SCHEMES_H
#define PORT_CONTROL_SCHEMES_H

#ifdef __cplusplus
extern "C" {
#endif

/* the controller layouts. The settings file's words (controller_layout) are older than the menu's names: "souls" is
 * Modern, "souls_triggers" Modern (Triggers), "classic" Original */
enum {
    PORT_LAYOUT_MODERN, /* the default */
    PORT_LAYOUT_MODERN_TRIGGERS,
    PORT_LAYOUT_ORIGINAL,
    PORT_LAYOUT_COUNT
};
const char *port_layout_id(int layout);
/* the layout of a word, -1 for none. Older files' words read too: "modern" as Modern, "twin_stick" as Original
 * (port_layout_word_twin_sticks) */
int port_layout_of(const char *id);
/* 1: choosing the layout by that word turns twin sticks on: the modern ones, whose buttons leave stepping and looking to
 * the sticks, and the older "twin_stick". 0: the sticks stay as they are */
int port_layout_word_twin_sticks(const char *id);
/* 1: its buttons are the PS1 pad's, in play and in menus */
int port_layout_ps1_buttons(int layout);

/* the default bindings of `action` (a PORT_ACT_*), comma-separated settings names ("E, Mouse Middle"), "" for none:
 * its keys and mouse buttons, and the layout's controller buttons ("Pad righttrigger") */
const char *port_key_binds(int action);
const char *port_layout_binds(int layout, int action);

/* Japanese Controls (the japanese_controls setting): the Japanese release has Circle confirm and examine, and Cross go back
 * and reach the quick items, the other way round from the North American one. 1: `action` is one of those, whose
 * controller buttons change places */
int port_japanese_swaps(int action);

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
