/* The control schemes' and controller layouts' default bindings, and the actions' contexts:
 * port/include/port/control_schemes.h, docs/CONTROLS.md section 1 */
#include <string.h>

#include <port/control_schemes.h>
#include <port/controls.h>

static const char *const ids[PORT_SCHEME_COUNT] = {"keyboard_mouse", "keyboard", "controller"};
static const char *const titles[PORT_SCHEME_COUNT] = {"Keyboard and Mouse", "Keyboard Only", "Controller"};
static const char *const layout_ids[PORT_LAYOUT_COUNT] = {"souls", "classic", "twin_stick"};
/* a layout's name in older files (until 2026-12-26, when its hands went from the triggers to the bumpers) */
#define OLD_SOULS_ID "modern"

/* versus mode's fights: player 1 on the left of the keyboard, player 2 on the arrows and the number pad (or the keys
 * right of the letters); the same with and without a mouse */
#define VERSUS_KEYS                                 \
    [PORT_ACT_VERSUS_1P_UP] = "W",                  \
    [PORT_ACT_VERSUS_1P_DOWN] = "S",                \
    [PORT_ACT_VERSUS_1P_LEFT] = "A",                \
    [PORT_ACT_VERSUS_1P_RIGHT] = "D",               \
    [PORT_ACT_VERSUS_1P_ATTACK] = "F, I",           \
    [PORT_ACT_VERSUS_1P_SPECIAL] = "R, U",          \
    [PORT_ACT_VERSUS_1P_GUARD] = "Q, K",            \
    [PORT_ACT_VERSUS_1P_SWITCH] = "E, J",            \
    [PORT_ACT_VERSUS_1P_FACE] = "Space, L",         \
    [PORT_ACT_VERSUS_1P_PAUSE] = "Tab, Escape",     \
    [PORT_ACT_VERSUS_2P_UP] = "Up",                 \
    [PORT_ACT_VERSUS_2P_DOWN] = "Down",             \
    [PORT_ACT_VERSUS_2P_LEFT] = "Left",             \
    [PORT_ACT_VERSUS_2P_RIGHT] = "Right",           \
    [PORT_ACT_VERSUS_2P_ATTACK] = "Keypad 5, ;",    \
    [PORT_ACT_VERSUS_2P_SPECIAL] = "Keypad 4, '",   \
    [PORT_ACT_VERSUS_2P_GUARD] = "Keypad 2, /",     \
    [PORT_ACT_VERSUS_2P_SWITCH] = "Keypad 1, .",     \
    [PORT_ACT_VERSUS_2P_FACE] = "Keypad 0, Right Shift", \
    [PORT_ACT_VERSUS_2P_PAUSE] = "Keypad Enter, Right Ctrl"

/* ... and each player's controller, as the PS1's pad has it */
#define VERSUS_PAD(P)                               \
    [PORT_ACT_VERSUS_##P##_UP] = "Pad dpup",        \
    [PORT_ACT_VERSUS_##P##_DOWN] = "Pad dpdown",    \
    [PORT_ACT_VERSUS_##P##_LEFT] = "Pad dpleft",    \
    [PORT_ACT_VERSUS_##P##_RIGHT] = "Pad dpright",  \
    [PORT_ACT_VERSUS_##P##_ATTACK] = "Pad y",       \
    [PORT_ACT_VERSUS_##P##_SPECIAL] = "Pad x",      \
    [PORT_ACT_VERSUS_##P##_GUARD] = "Pad b",        \
    [PORT_ACT_VERSUS_##P##_SWITCH] = "Pad a",        \
    [PORT_ACT_VERSUS_##P##_FACE] = "Pad rightshoulder", \
    [PORT_ACT_VERSUS_##P##_PAUSE] = "Pad start"

/* Keyboard and Mouse: the owner's choices (2026-12-19). The hands are the mouse's buttons alone, the wheel steps
 * through the quick items and Q uses the one selected, each hand's magic is on 1 / 2 and the side buttons; the mouse
 * turns, so the only turn keys are the arrows. In menus Enter always confirms and Escape always backs out
 * (port/platform/controls.c), so neither takes a slot here; X, F, Space, Left Ctrl, C and Z are free in play (all
 * but F and Z are the cinematic camera's in flight). */
static const char *const keyboard_mouse[PORT_ACT_COUNT] = {
    [PORT_ACT_FORWARD] = "W, Up",
    [PORT_ACT_BACK] = "S, Down",
    [PORT_ACT_STRAFE_LEFT] = "A",
    [PORT_ACT_STRAFE_RIGHT] = "D",
    [PORT_ACT_TURN_LEFT] = "Left",
    [PORT_ACT_TURN_RIGHT] = "Right",
    [PORT_ACT_RUN] = "Left Shift",
    [PORT_ACT_LOOK_UP] = "PageUp, I",
    [PORT_ACT_LOOK_DOWN] = "PageDown, K",
    [PORT_ACT_LOOK_CENTER] = "Home",
    [PORT_ACT_MAP] = "M",
    [PORT_ACT_RIGHT_HAND] = "Mouse Left",
    [PORT_ACT_LEFT_HAND] = "Mouse Right",
    [PORT_ACT_CAST_RIGHT] = "1, Mouse X2",
    [PORT_ACT_CAST_LEFT] = "2, Mouse X1",
    [PORT_ACT_SWAP_RIGHT] = "R",
    [PORT_ACT_SWAP_LEFT] = "T",
    [PORT_ACT_INTERACT] = "E, Mouse Middle",
    [PORT_ACT_QUICK_NEXT] = "Wheel Down",
    [PORT_ACT_QUICK_PREV] = "Wheel Up",
    [PORT_ACT_QUICK_USE] = "Q",
    [PORT_ACT_MENU] = "Escape, Tab",
    [PORT_ACT_PAUSE] = "P",
    [PORT_ACT_FAST_FORWARD] = "`",
    [PORT_ACT_SAVE] = "F2",
    [PORT_ACT_LOAD] = "F4",
    [PORT_ACT_TELEPORT_NEXT] = "F9",
    [PORT_ACT_TELEPORT] = "F10",
    [PORT_ACT_FULLSCREEN] = "F11",
    [PORT_ACT_RELEASE_MOUSE] = "F8",
    [PORT_ACT_MENU_UP] = "W, Up",
    [PORT_ACT_MENU_DOWN] = "S, Down",
    [PORT_ACT_MENU_LEFT] = "A, Left",
    [PORT_ACT_MENU_RIGHT] = "D, Right",
    [PORT_ACT_CONFIRM] = "E, Space",
    [PORT_ACT_CANCEL] = "Backspace, Tab",
    [PORT_ACT_PAGE_PREV] = "Z",
    [PORT_ACT_PAGE_NEXT] = "C",
    [PORT_ACT_SCROLL_UP] = "PageUp",
    [PORT_ACT_SCROLL_DOWN] = "PageDown",
    [PORT_ACT_DETAILS] = "F",
    [PORT_ACT_SELECT_RANGE] = "Left Shift",
    [PORT_ACT_TIDY] = "T",
    [PORT_ACT_STATS] = "X",
    [PORT_ACT_CINEMATIC] = "V",
    [PORT_ACT_HIDE_HUD] = "H",
    [PORT_ACT_FREEZE] = "N",
    [PORT_ACT_FLY_UP] = "X",
    [PORT_ACT_FLY_DOWN] = "Left Ctrl",
    [PORT_ACT_FLY_FAST] = "Left Shift",
    [PORT_ACT_ZOOM_IN] = "Wheel Up, ]",
    [PORT_ACT_ZOOM_OUT] = "Wheel Down, [",
    [PORT_ACT_ADD_MARK] = "C",
    [PORT_ACT_PLAY_PATH] = "Space",
    [PORT_ACT_LAND] = "G",
    VERSUS_KEYS,
};

/* Keyboard Only: the same features without a mouse. Q / E turn, R / V look, F interacts (beside them), the hands are
 * the thumb's Space and the little finger's Left Ctrl; the quick items are the bottom row's three, Z and C either side
 * of X, which uses; G / T swap. The cinematic camera is on B, V looking down. */
static const char *const keyboard[PORT_ACT_COUNT] = {
    [PORT_ACT_FORWARD] = "W, Up",
    [PORT_ACT_BACK] = "S, Down",
    [PORT_ACT_STRAFE_LEFT] = "A",
    [PORT_ACT_STRAFE_RIGHT] = "D",
    [PORT_ACT_TURN_LEFT] = "Q, Left",
    [PORT_ACT_TURN_RIGHT] = "E, Right",
    [PORT_ACT_RUN] = "Left Shift",
    [PORT_ACT_LOOK_UP] = "R, PageUp",
    [PORT_ACT_LOOK_DOWN] = "V, PageDown",
    [PORT_ACT_LOOK_CENTER] = "Home",
    [PORT_ACT_MAP] = "M",
    [PORT_ACT_RIGHT_HAND] = "Space",
    [PORT_ACT_LEFT_HAND] = "Left Ctrl",
    [PORT_ACT_CAST_RIGHT] = "1",
    [PORT_ACT_CAST_LEFT] = "2",
    [PORT_ACT_SWAP_RIGHT] = "G",
    [PORT_ACT_SWAP_LEFT] = "T",
    [PORT_ACT_INTERACT] = "F",
    [PORT_ACT_QUICK_NEXT] = "C",
    [PORT_ACT_QUICK_PREV] = "Z",
    [PORT_ACT_QUICK_USE] = "X",
    [PORT_ACT_MENU] = "Escape, Tab",
    [PORT_ACT_PAUSE] = "P",
    [PORT_ACT_FAST_FORWARD] = "`",
    [PORT_ACT_SAVE] = "F2",
    [PORT_ACT_LOAD] = "F4",
    [PORT_ACT_TELEPORT_NEXT] = "F9",
    [PORT_ACT_TELEPORT] = "F10",
    [PORT_ACT_FULLSCREEN] = "F11",
    [PORT_ACT_RELEASE_MOUSE] = "F8",
    [PORT_ACT_MENU_UP] = "W, Up",
    [PORT_ACT_MENU_DOWN] = "S, Down",
    [PORT_ACT_MENU_LEFT] = "A, Left",
    [PORT_ACT_MENU_RIGHT] = "D, Right",
    [PORT_ACT_CONFIRM] = "F, Space",
    [PORT_ACT_CANCEL] = "Backspace, Tab",
    [PORT_ACT_PAGE_PREV] = "Z",
    [PORT_ACT_PAGE_NEXT] = "C",
    [PORT_ACT_SCROLL_UP] = "PageUp",
    [PORT_ACT_SCROLL_DOWN] = "PageDown",
    [PORT_ACT_DETAILS] = "R",
    [PORT_ACT_SELECT_RANGE] = "Left Shift",
    [PORT_ACT_TIDY] = "T",
    [PORT_ACT_STATS] = "X",
    [PORT_ACT_CINEMATIC] = "B",
    [PORT_ACT_HIDE_HUD] = "H",
    [PORT_ACT_FREEZE] = "N",
    [PORT_ACT_FLY_UP] = "X",
    [PORT_ACT_FLY_DOWN] = "Left Ctrl",
    [PORT_ACT_FLY_FAST] = "Left Shift",
    [PORT_ACT_ZOOM_IN] = "]",
    [PORT_ACT_ZOOM_OUT] = "[",
    [PORT_ACT_ADD_MARK] = "C",
    [PORT_ACT_PLAY_PATH] = "Space",
    [PORT_ACT_LAND] = "G",
    VERSUS_KEYS,
};

/* in menus both layouts are the PS1 pad's, so the button pictures the game's own menus draw stay right */
#define MENU_BUTTONS                                  \
    [PORT_ACT_MENU_UP] = "Pad dpup",                  \
    [PORT_ACT_MENU_DOWN] = "Pad dpdown",              \
    [PORT_ACT_MENU_LEFT] = "Pad dpleft",              \
    [PORT_ACT_MENU_RIGHT] = "Pad dpright",            \
    [PORT_ACT_CONFIRM] = "Pad a",                     \
    [PORT_ACT_CANCEL] = "Pad b",                      \
    [PORT_ACT_PAGE_PREV] = "Pad leftshoulder",        \
    [PORT_ACT_PAGE_NEXT] = "Pad rightshoulder",       \
    [PORT_ACT_SCROLL_UP] = "Pad lefttrigger",         \
    [PORT_ACT_SCROLL_DOWN] = "Pad righttrigger",      \
    [PORT_ACT_DETAILS] = "Pad y",                     \
    [PORT_ACT_SELECT_RANGE] = "Pad x",                \
    [PORT_ACT_TIDY] = "Pad back",                     \
    /* (Square is free on every item screen but the arrange ones, whose range it selects: the stick there) */ \
    [PORT_ACT_STATS] = "Pad x, Pad leftstick",        \
    [PORT_ACT_RUN] = "Pad leftstick", /* (in play, in both layouts) */ \
    [PORT_ACT_FAST_FORWARD] = "Pad rightstick",       \
    [PORT_ACT_CINEMATIC] = "Pad misc1", /* the mute or share button */ \
    [PORT_ACT_FLY_FAST] = "Pad a"

/* Souls: the hands on the bumpers, their magic on the triggers behind them; the sticks walk and look (port/sticks.h,
 * twin) */
static const char *const souls[PORT_ACT_COUNT] = {
    [PORT_ACT_LOOK_CENTER] = "Pad dpdown",
    [PORT_ACT_MAP] = "Pad back",
    [PORT_ACT_RIGHT_HAND] = "Pad rightshoulder",
    [PORT_ACT_LEFT_HAND] = "Pad leftshoulder",
    [PORT_ACT_CAST_RIGHT] = "Pad righttrigger",
    [PORT_ACT_CAST_LEFT] = "Pad lefttrigger",
    [PORT_ACT_SWAP_RIGHT] = "Pad y",
    [PORT_ACT_SWAP_LEFT] = "Pad x",
    [PORT_ACT_INTERACT] = "Pad a",
    [PORT_ACT_QUICK_NEXT] = "Pad dpright",
    [PORT_ACT_QUICK_PREV] = "Pad dpleft",
    [PORT_ACT_QUICK_USE] = "Pad b",
    [PORT_ACT_MENU] = "Pad start",
    [PORT_ACT_FLY_UP] = "Pad rightshoulder",
    [PORT_ACT_FLY_DOWN] = "Pad leftshoulder",
    MENU_BUTTONS,
    VERSUS_PAD(1P),
    VERSUS_PAD(2P),
};

/* Default (Classic) and Default (Twin Stick): the PS1's own (Cross interacts, Triangle and Square are the hands, Circle
 * the magic and the quick items and, pressed before a hand's button, that hand's magic; Cross before a hand's button swaps
 * it; both triggers level the view). The sticks alone differ: Classic's left walks and turns (tank), Twin Stick's are Souls' */
static const char *const ps1[PORT_ACT_COUNT] = {
    [PORT_ACT_FORWARD] = "Pad dpup",
    [PORT_ACT_BACK] = "Pad dpdown",
    [PORT_ACT_STRAFE_LEFT] = "Pad leftshoulder",
    [PORT_ACT_STRAFE_RIGHT] = "Pad rightshoulder",
    [PORT_ACT_TURN_LEFT] = "Pad dpleft",
    [PORT_ACT_TURN_RIGHT] = "Pad dpright",
    [PORT_ACT_LOOK_UP] = "Pad lefttrigger",
    [PORT_ACT_LOOK_DOWN] = "Pad righttrigger",
    [PORT_ACT_RIGHT_HAND] = "Pad y",
    [PORT_ACT_LEFT_HAND] = "Pad x",
    [PORT_ACT_INTERACT] = "Pad a",
    [PORT_ACT_QUICK_ITEMS] = "Pad b",
    [PORT_ACT_MENU] = "Pad back",
    [PORT_ACT_PAUSE] = "Pad start",
    [PORT_ACT_FLY_UP] = "Pad y", /* (the shoulders step, in the air too) */
    [PORT_ACT_FLY_DOWN] = "Pad x",
    MENU_BUTTONS,
    VERSUS_PAD(1P),
    VERSUS_PAD(2P),
};

const char *port_scheme_id(int scheme) {
    return scheme >= 0 && scheme < PORT_SCHEME_COUNT ? ids[scheme] : ids[0];
}

const char *port_scheme_title(int scheme) {
    return scheme >= 0 && scheme < PORT_SCHEME_COUNT ? titles[scheme] : titles[0];
}

static int word_of(const char *id, const char *const *words, int count) {
    int i;

    for (i = 0; id != NULL && i < count; i++) {
        if (strcmp(id, words[i]) == 0) {
            return i;
        }
    }
    return -1;
}

int port_scheme_of(const char *id) {
    return word_of(id, ids, PORT_SCHEME_COUNT);
}

const char *port_layout_id(int layout) {
    return layout >= 0 && layout < PORT_LAYOUT_COUNT ? layout_ids[layout] : layout_ids[0];
}

int port_layout_of(const char *id) {
    return id != NULL && strcmp(id, OLD_SOULS_ID) == 0 ? PORT_LAYOUT_SOULS : word_of(id, layout_ids, PORT_LAYOUT_COUNT);
}

int port_layout_ps1_buttons(int layout) {
    return layout == PORT_LAYOUT_CLASSIC || layout == PORT_LAYOUT_TWIN_STICK;
}

int port_layout_twin_sticks(int layout) {
    return layout != PORT_LAYOUT_CLASSIC;
}

static const char *entry_of(const char *const *table, int action) {
    return action < 0 || action >= PORT_ACT_COUNT || table[action] == NULL ? "" : table[action];
}

const char *port_layout_binds(int layout, int action) {
    return entry_of(port_layout_ps1_buttons(layout) ? ps1 : souls, action);
}

const char *port_scheme_binds(int scheme, int action) {
    return scheme == PORT_SCHEME_CONTROLLER ? port_layout_binds(PORT_LAYOUT_SOULS, action)
                                            : entry_of(scheme == PORT_SCHEME_KEYBOARD ? keyboard : keyboard_mouse, action);
}

int port_action_context(int action) {
    return action >= PORT_ACT_FAST_FORWARD && action <= PORT_ACT_RELEASE_MOUSE ? PORT_CONTEXT_SYSTEM
           : action >= PORT_ACT_MENU_UP && action <= PORT_ACT_STATS            ? PORT_CONTEXT_MENU
           : action >= PORT_ACT_VERSUS_1P && action < PORT_ACT_COUNT           ? PORT_CONTEXT_VERSUS
                                                                               : PORT_CONTEXT_PLAY;
}

int port_action_moves(int action) {
    return action >= PORT_ACT_FORWARD && action <= PORT_ACT_LOOK_DOWN;
}

int port_action_cinematic(int action) {
    return action >= PORT_ACT_CINEMATIC && action <= PORT_ACT_LAND;
}

int port_action_flight_only(int action) {
    return action >= PORT_ACT_FLY_UP && action <= PORT_ACT_LAND;
}

int port_actions_clash(int a, int b) {
    int ca = port_action_context(a), cb = port_action_context(b);

    if (a == b) {
        return 0;
    }
    if ((a == PORT_ACT_STATS && b == PORT_ACT_SELECT_RANGE) || (a == PORT_ACT_SELECT_RANGE && b == PORT_ACT_STATS)) {
        return 0; /* (the arrange screens' range keeps the button there: port_stats_key) */
    }
    if (ca != cb && ca != PORT_CONTEXT_SYSTEM && cb != PORT_CONTEXT_SYSTEM) {
        return 0;
    }
    if (port_action_flight_only(a) != port_action_flight_only(b)) {
        int other = port_action_flight_only(a) ? b : a;

        if (other == PORT_ACT_RUN) {
            return 0; /* (nobody runs in flight) */
        }
        return port_action_moves(other) || other == PORT_ACT_MENU || other == PORT_ACT_PAUSE ||
               port_action_cinematic(other) || port_action_context(other) != PORT_CONTEXT_PLAY;
    }
    return 1;
}

int port_actions_two_controllers(int a, int b) {
    return port_action_context(a) == PORT_CONTEXT_VERSUS && port_action_context(b) == PORT_CONTEXT_VERSUS &&
           (a >= PORT_ACT_VERSUS_2P) != (b >= PORT_ACT_VERSUS_2P);
}
