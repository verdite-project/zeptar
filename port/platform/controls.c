/*
 * PC controls (port/include/port/controls.h; docs/CONTROLS.md): the keyboard and the mouse as pad 1, beside the
 * gamepads, through one binding table kept in settings.ini's [controls] section, and mouse look.
 *
 * Everything here is driven by SDL's events, not by SDL's keyboard or mouse state, so that the synthetic
 * events of --kbm-events (pushed into SDL's own queue at given vblanks) go through exactly the path a real
 * keyboard and mouse take, headless too.
 *
 * What reaches the game (controls.h): pad 1's buttons at each vblank (port_controls_pad_buttons, ORed with
 * the gamepads' by port/platform/platform_sdl.c), and whole yaw / pitch units at each player_update_look
 * (port_controls_take_look, from game/st_controls.c's hook). Both are what an --input script's `press` and
 * `look` lines say, so they replay. Mouse movement is turned into game units here, as a double; the hook takes
 * the whole units and the rest waits for the next tick, so no movement is lost or rounded away.
 *
 * Host code (SDL3).
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include <port/automap.h>
#include <port/cheats.h>
#include <port/cinematic.h>
#include <port/control_schemes.h>
#include <port/controls.h>
#include <port/double_press.h>
#include <port/host.h>
#include <port/menu.h>
#include <port/platform.h>
#include <port/replay.h>
#include <port/stats.h>

#include "../render/render.h"
#include "../sdk/menu_load.h"
#include "controls_int.h"
#include <port/versus.h>
#include "keys.h"

/* the game's PAD_ACTION_* (src/game/input/pad.c, pad_set_default_buttons) */
enum {
    GAME_FORWARD,
    GAME_BACK,
    GAME_TURN_LEFT,
    GAME_TURN_RIGHT,
    GAME_MOVE_LEFT,
    GAME_MOVE_RIGHT,
    GAME_LOOK_UP,
    GAME_LOOK_DOWN,
    GAME_RIGHT_HAND,
    GAME_LEFT_HAND,
    GAME_EVENT,
    GAME_MAGIC_MENU,
    GAME_NONE = -1,
};

#define WHEEL_VBLANKS 6      /* a wheel notch is a press this long (two ticks: the game's read sees it) */
#define PLAY_VBLANKS 9       /* in play while player_update_look ran in the last 9 vblanks (3 ticks) */
#define PAGES_VBLANKS 6      /* on a two-page screen while its loop passed menu_page_flip in the last 6 vblanks */
#define TRIGGER_PRESS 12000  /* a controller's trigger is a button: pressed from here (of 32767), */
#define TRIGGER_RELEASE 8000 /* let go below here */
#define QUICK_MENU_VBLANKS 40 /* the PS1's quick items key: the game may read its press this long after */
#define PAUSE_VBLANKS 30     /* paused this long with no menu screen drawn: the pause screen */
#define CONTROLS_VERSION 2   /* [controls]'s `version`: the bindings of an older section are not read */
#define PITCH_LIMIT 700.0    /* the look's limit each way (player_update_look's), units */
/* the mouse in menus */
#define MENU_VBLANKS 10      /* a menu screen is up while its draw function ran in the last 10 vblanks */
#define MENU_FREE_VBLANKS 90 /* the pointer stays free this long after it (a screen's CD reads stall its loop) */
/* a press is held until the game has used it, then let go for one vblank: pad_read sees every vblank, the menus'
 * loops run every 3 (gfx_flip's VSync(3)) and use one move a loop, so a step a loop, the most a menu takes */
#define MM_HOLD_MIN 1        /* a press lasts at least this long, */
#define MM_HOLD_MAX 20       /* and at most this (the game's auto-repeat starts at 30) */
#define MM_RELEASE_MIN 1     /* the gap between two presses */
#define MM_RELEASE_MAX 20
#define MM_STEP_TRIES 3      /* steps that did not move the cursor before the hover gives up (until the next move) */
#define MM_CLICK_VBLANKS 240 /* a click waits for the cursor to reach its entry at most this long */
#define MM_IGNORE_VBLANKS 3  /* motion just after the pointer was freed is SDL's, not the player's */
#define MM_WHEEL_RUN_MAX 400 /* wheel steps waiting, at most (the longest list, the arrange list's 304 rows) */
/* 1.0: 0.15 degrees a count (KF4 holyland's RADIANS_PER_PIXEL), in the game's 4096ths of a turn */
#define UNITS_PER_COUNT (4096.0 / 360.0 * 0.15)

static const struct {
    const char *id;
    const char *label;
    int game;          /* in play: the game's button of this PAD_ACTION_* (GAME_NONE: `play` below) */
    unsigned int play; /* in play, when not the game's (the pad's own buttons) */
} actions[PORT_ACT_COUNT] = {
    [PORT_ACT_FORWARD] = { "forward", "Walk Forward", GAME_FORWARD, 0 },
    [PORT_ACT_BACK] = { "back", "Walk Back", GAME_BACK, 0 },
    [PORT_ACT_STRAFE_LEFT] = { "strafe_left", "Step Left", GAME_MOVE_LEFT, 0 },
    [PORT_ACT_STRAFE_RIGHT] = { "strafe_right", "Step Right", GAME_MOVE_RIGHT, 0 },
    [PORT_ACT_TURN_LEFT] = { "turn_left", "Turn Left", GAME_TURN_LEFT, 0 },
    [PORT_ACT_TURN_RIGHT] = { "turn_right", "Turn Right", GAME_TURN_RIGHT, 0 },
    [PORT_ACT_RUN] = { "run", "Run (Hold)", GAME_NONE, 0 },
    [PORT_ACT_LOOK_UP] = { "look_up", "Look Up", GAME_LOOK_UP, 0 },
    [PORT_ACT_LOOK_DOWN] = { "look_down", "Look Down", GAME_LOOK_DOWN, 0 },
    [PORT_ACT_LOOK_CENTER] = { "look_center", "Level View", GAME_NONE, 0 },
    [PORT_ACT_MAP] = { "map", "Map", GAME_NONE, 0 },
    [PORT_ACT_RIGHT_HAND] = { "right_hand", "Right Hand", GAME_RIGHT_HAND, 0 },
    [PORT_ACT_LEFT_HAND] = { "left_hand", "Left Hand", GAME_LEFT_HAND, 0 },
    [PORT_ACT_CAST_RIGHT] = { "cast_right", "Right-Hand Magic", GAME_NONE, 0 },
    [PORT_ACT_CAST_LEFT] = { "cast_left", "Left-Hand Magic", GAME_NONE, 0 },
    [PORT_ACT_SWAP_RIGHT] = { "swap_right", "Swap Right Hand", GAME_NONE, 0 },
    [PORT_ACT_SWAP_LEFT] = { "swap_left", "Swap Left Hand", GAME_NONE, 0 },
    [PORT_ACT_INTERACT] = { "interact", "Interact", GAME_EVENT, 0 },
    [PORT_ACT_QUICK_NEXT] = { "quick_next", "Next Quick Item", GAME_NONE, 0 },
    [PORT_ACT_QUICK_PREV] = { "quick_previous", "Previous Quick Item", GAME_NONE, 0 },
    [PORT_ACT_QUICK_USE] = { "quick_use", "Use Quick Item", GAME_NONE, 0 },
    [PORT_ACT_QUICK_ITEMS] = { "quick_items", "Magic / Quick Items (PS1)", GAME_MAGIC_MENU, 0 },
    [PORT_ACT_MENU] = { "menu", "Game Menu", GAME_NONE, PAD_SELECT },
    [PORT_ACT_PAUSE] = { "pause", "Pause", GAME_NONE, PAD_START },
    [PORT_ACT_FAST_FORWARD] = { "fast_forward", "Fast Forward (Hold)", GAME_NONE, 0 },
    [PORT_ACT_SAVE] = { "quick_save", "Quick Save", GAME_NONE, 0 },
    [PORT_ACT_LOAD] = { "quick_load", "Quick Load", GAME_NONE, 0 },
    [PORT_ACT_TELEPORT_NEXT] = { "teleport_next", "Teleport Target", GAME_NONE, 0 },
    [PORT_ACT_TELEPORT] = { "teleport", "Teleport", GAME_NONE, 0 },
    [PORT_ACT_FULLSCREEN] = { "fullscreen", "Full Screen", GAME_NONE, 0 },
    [PORT_ACT_RELEASE_MOUSE] = { "release_mouse", "Release Mouse", GAME_NONE, 0 },
    [PORT_ACT_MENU_UP] = { "menu_up", "Up", GAME_NONE, 0 },
    [PORT_ACT_MENU_DOWN] = { "menu_down", "Down", GAME_NONE, 0 },
    [PORT_ACT_MENU_LEFT] = { "menu_left", "Left", GAME_NONE, 0 },
    [PORT_ACT_MENU_RIGHT] = { "menu_right", "Right", GAME_NONE, 0 },
    [PORT_ACT_CONFIRM] = { "confirm", "Confirm", GAME_NONE, 0 },
    [PORT_ACT_CANCEL] = { "cancel", "Back", GAME_NONE, 0 },
    [PORT_ACT_PAGE_PREV] = { "page_previous", "Previous Page", GAME_NONE, 0 },
    [PORT_ACT_PAGE_NEXT] = { "page_next", "Next Page", GAME_NONE, 0 },
    [PORT_ACT_SCROLL_UP] = { "scroll_up", "Scroll Page Up", GAME_NONE, 0 },
    [PORT_ACT_SCROLL_DOWN] = { "scroll_down", "Scroll Page Down", GAME_NONE, 0 },
    [PORT_ACT_DETAILS] = { "details", "Details / Switch View", GAME_NONE, 0 },
    [PORT_ACT_SELECT_RANGE] = { "select_range", "Select Range", GAME_NONE, 0 },
    [PORT_ACT_TIDY] = { "tidy", "Tidy List", GAME_NONE, 0 },
    [PORT_ACT_STATS] = { "item_stats", "Item Stats", GAME_NONE, 0 }, /* ("stats" until 2026-12-25: set_key) */
    [PORT_ACT_CINEMATIC] = { "cinematic_camera", "Cinematic Camera", GAME_NONE, 0 },
    [PORT_ACT_HIDE_HUD] = { "hide_hud", "Hide HUD", GAME_NONE, 0 },
    [PORT_ACT_FREEZE] = { "freeze_world", "Freeze World", GAME_NONE, 0 },
    [PORT_ACT_FLY_UP] = { "fly_up", "Fly Up", GAME_NONE, 0 },
    [PORT_ACT_FLY_DOWN] = { "fly_down", "Fly Down", GAME_NONE, 0 },
    [PORT_ACT_FLY_FAST] = { "fly_fast", "Fly Faster (Hold)", GAME_NONE, 0 },
    [PORT_ACT_ZOOM_IN] = { "zoom_in", "Zoom In", GAME_NONE, 0 },
    [PORT_ACT_ZOOM_OUT] = { "zoom_out", "Zoom Out", GAME_NONE, 0 },
    [PORT_ACT_ADD_MARK] = { "camera_mark", "Add Camera Mark", GAME_NONE, 0 },
    [PORT_ACT_PLAY_PATH] = { "camera_path", "Play Camera Path", GAME_NONE, 0 },
    [PORT_ACT_LAND] = { "land_here", "Land Here", GAME_NONE, 0 },
#define VERSUS_PLAYER(P, ID)                                                                  \
    [PORT_ACT_VERSUS_##P##_UP] = { ID "_up", "Walk Forward / Up", GAME_NONE, PAD_UP },         \
    [PORT_ACT_VERSUS_##P##_DOWN] = { ID "_down", "Walk Back / Down", GAME_NONE, PAD_DOWN },    \
    [PORT_ACT_VERSUS_##P##_LEFT] = { ID "_left", "Turn Left / Left", GAME_NONE, PAD_LEFT },    \
    [PORT_ACT_VERSUS_##P##_RIGHT] = { ID "_right", "Turn Right / Right", GAME_NONE, PAD_RIGHT }, \
    [PORT_ACT_VERSUS_##P##_ATTACK] = { ID "_attack", "Attack", GAME_NONE, PAD_TRIANGLE },      \
    [PORT_ACT_VERSUS_##P##_SPECIAL] = { ID "_special", "Special Attack", GAME_NONE, PAD_SQUARE },     \
    [PORT_ACT_VERSUS_##P##_GUARD] = { ID "_guard", "Guard (Hold)", GAME_NONE, PAD_CIRCLE },    \
    [PORT_ACT_VERSUS_##P##_SWITCH] = { ID "_switch", "Switch Attack", GAME_NONE, PAD_CROSS },     \
    [PORT_ACT_VERSUS_##P##_FACE] = { ID "_face", "Face Opponent (Hold)", GAME_NONE, PAD_R1 },  \
    [PORT_ACT_VERSUS_##P##_PAUSE] = { ID "_pause", "Pause", GAME_NONE, PAD_START }
    VERSUS_PLAYER(1P, "versus_1p"),
    VERSUS_PLAYER(2P, "versus_2p"),
};

/* the mods' (port_controls_add_action): their numbers follow the table's */
#define MOST_ACTIONS (PORT_ACT_COUNT + PORT_CONTROLS_MOST_ADDED)
static struct {
    char id[320], label[80], binds[80];
    int presses; /* in play, not taken yet */
} added[PORT_CONTROLS_MOST_ADDED];
static int action_total = PORT_ACT_COUNT;
static char *others_lines; /* the settings file's lines for mods that are not here now: written again (malloc'd, or NULL) */

#define DEFAULT_SENSITIVITY 1.0
#define OLD_MOUSE_LOOK_ID "mouse_look" /* a switch until 2026-12-26: the mouse always looks now */
#define OLD_SCHEME_ID "scheme" /* until 2026-12-28: the set of default keys picked last */
#define OLD_STATS_ID "stats" /* PORT_ACT_STATS's settings key until 2026-12-25 */

static int binds[MOST_ACTIONS][PORT_CONTROLS_MAX_BINDS];
static int pad_layout = PORT_LAYOUT_MODERN; /* the controller layout the controller slots were filled for */
static int pad_japanese; /* 1: the controller slots are Japanese Controls' (port_japanese_swaps) */
static int file_version, file_layout = -1;  /* [controls] as read: its `version` (0: none), its `layout` */
static int file_layout_old;                 /* ... by its word until 2026-12-26 (modern_from_triggers) */
static double sensitivity = DEFAULT_SENSITIVITY;
static int invert_y;

/* the command line's mouse settings (over the file's): -1 not given */
static double cl_sensitivity = -1.0;
static int cl_invert_y = -1;

static unsigned char held[CODE_COUNT];      /* down, from the events */
static unsigned char swallowed[CODE_COUNT]; /* down across a change of mode (or a click that took the mouse
                                               back): nothing until let go */
static unsigned int wheel_until[2];         /* vblank until which a wheel notch holds */

static SDL_Window *window;
static int focused = 1;
static int wants_capture = 1; /* the player has not let the mouse go (release_mouse) */
static int captured;          /* SDL's relative mouse mode is on */
static int freed;             /* the pointer is free in a menu (it would be held otherwise) */
static int blocked;           /* the F1 menu is open */
static int menu_button; /* a controller button of the Game Menu's was pressed since the last vblank */
static int listen_action = -1, listen_slot, listen_kind;
static uint64_t listen_since_ms;
static unsigned int listen_since_vblank;

/* mouse look */
static double pending_yaw, pending_pitch; /* units the game has not taken yet (the rest of a unit included) */
static int turned_yaw, turned_pitch;      /* what the hook applied, all told (the lead's count) */
static int camera_yaw, camera_pitch;      /* that count when the last camera was captured */
static int view_pitch;                    /* the view's signed pitch after the last hook */
static unsigned int last_look_vblank;
static int look_seen;
static unsigned int last_pages_vblank; /* KF_PORT_HOOK(menu_page_flip) */
static int pages_seen;
static int was_in_play = -1;
static int was_paused;                /* a menu or the pause screen was open at the last vblank, */
static unsigned int paused_vblank;    /* since this one */
static int paused_by_start;           /* play's last menu button given was START: what opened is the pause screen */

/* the quick item selector (port_hook_player_update_look takes them, game/st_quick_items.c) */
static int quick_steps, quick_use;
static float play_wheel;              /* the wheel's movement in play not yet a whole notch */
static unsigned int quick_menu_vblank;
static int quick_menu_seen;

/* the mouse in menus (docs/CONTROLS.md, "Mouse in menus"): KF_PORT_HOOK(menu_screen), the pointer, the presses */
static int menu_screen;                /* PORT_MENU_*: the screen drawn last */
static unsigned int menu_screen_vblank;
static int menu_screen_seen;
static double ptr_x, ptr_y;            /* the pointer, in the window's units (or --kbm-window's) */
static int ptr_valid;
static int virt_w = 1280, virt_h = 720; /* --kbm-window: the window the synthetic pointer moves in, headless */
static unsigned int ignore_motion_until;
static int hover_armed;                /* the pointer moved: the cursor follows it to the entry under it */
static int hover_fails;
/* a left click in a menu, as Verdite1's MenuPointer: the press takes the cursor to the entry under it (or starts a
 * slider's drag), the release on that same entry confirms it, a press and release both clear of everything backs
 * out. Each is looked at the next vblank, with the screen as it is then */
static int click_request;              /* pressed, not yet looked at */
static int release_request;            /* let go, not yet looked at */
static int drag_request;               /* moved with the button down, not yet looked at */
static int left_down;                  /* the left button is down in a menu (dragging the slider) */
enum { PRESS_NONE, PRESS_ENTRY, PRESS_BUTTON, PRESS_SLIDE, PRESS_CLEAR };
static int press_on;                   /* what the press landed on (PRESS_*), until the release */
static int press_target;               /* PRESS_ENTRY: the entry */
static unsigned int press_bits;        /* PRESS_BUTTON: what it presses */
enum { CLICK_NONE, CLICK_ENTRY, CLICK_BUTTON, CLICK_SLIDE };
static int click_pending;
static int click_target;
static unsigned int click_bits, click_since;
static float wheel_accum;              /* the wheel's movement not yet a whole notch (smooth wheels, touchpads) */
static int wheel_notches;              /* notches not yet looked at: + up, - down */
static int wheel_run;                  /* the screen's steps they make, waiting: + up, - down */
static int wheel_no_page;              /* the page move did nothing (at the list's end): single steps for the rest */
static int menu_blocked_now;           /* the screen takes any button as data (the button configuration waiting) */
/* the cursor onto the entry under the pointer at once (st_menu_mouse_jump), or the slider to its value
 * (st_menu_mouse_slide): asked at a vblank, done by KF_PORT_HOOK(menu_screen) as that screen is next drawn */
enum { JUMP_NONE, JUMP_CURSOR, JUMP_SLIDE };
static int jump_request;
static int jump_screen;
/* the press under way: 0 none, 1 held, 2 let go (waiting for the game to see it let go) */
static int mm_stage, mm_seen, mm_was_step, mm_cursor_before, mm_scroll_before;
static unsigned int mm_bit, mm_since;
static StMenuMouse mm_logged;
static int mm_logged_screen = -1;

/* the combination keys (pad_read's two-press combinations, PAD_COMBO_*): the first button, then the hand */
#define COMBOS 4
#define COMBO_GIVE_UP_VBLANKS 90 /* a swap waits for the combination window and the hands at most this long */
static const struct {
    int action;
    int first; /* GAME_MAGIC_MENU (cast) or GAME_EVENT (swap) */
    int hand;
    int swap;  /* one swap a press, completed once started (a wheel notch is shorter than the wait) */
} combos[COMBOS] = {
    { PORT_ACT_CAST_RIGHT, GAME_MAGIC_MENU, GAME_RIGHT_HAND, 0 },
    { PORT_ACT_CAST_LEFT, GAME_MAGIC_MENU, GAME_LEFT_HAND, 0 },
    { PORT_ACT_SWAP_RIGHT, GAME_EVENT, GAME_RIGHT_HAND, 1 },
    { PORT_ACT_SWAP_LEFT, GAME_EVENT, GAME_LEFT_HAND, 1 },
};
/* the magic keys: 0 not held, 1 CIRCLE given, 2 the hand too. The swap keys: 0 idle, 1 waiting for the
 * combination window to close and the hands to rest, 2 CROSS given, 3 the hand too, 4 done (until let go) */
static int combo_stage[COMBOS];
static unsigned int combo_since[COMBOS]; /* the swap's vblank of its press */
/* the combinations typed by hand are the PS1's buttons' alone (close_combo_window) */
static unsigned int combo_last;          /* the hands', Interact's and the magic button as last given, */
static int combo_ps1;                    /* the last of them pressed on a controller with them */

/* ---- names ------------------------------------------------------------------------------------- */

static const char *const mouse_names[] = { NULL, "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse X1",
    "Mouse X2" };

static const char *const trigger_names[] = { "Pad lefttrigger", "Pad righttrigger" };

static const char *code_name(int code) {
    if (code >= CODE_TRIGGER && code < CODE_COUNT) {
        return trigger_names[code - CODE_TRIGGER];
    }
    if (code >= CODE_PAD && code < CODE_TRIGGER) {
        static char names[SDL_GAMEPAD_BUTTON_COUNT][40];
        const char *s = SDL_GetGamepadStringForButton((SDL_GamepadButton)(code - CODE_PAD));

        if (s == NULL) {
            return "";
        }
        snprintf(names[code - CODE_PAD], sizeof names[0], "Pad %s", s);
        return names[code - CODE_PAD];
    }
    if (code >= CODE_MOUSE + 1 && code <= CODE_MOUSE + 5) {
        return mouse_names[code - CODE_MOUSE];
    }
    if (code == CODE_WHEEL_UP) {
        return "Wheel Up";
    }
    if (code == CODE_WHEEL_DOWN) {
        return "Wheel Down";
    }
    if (code > 0 && code < SDL_SCANCODE_COUNT) {
        return SDL_GetScancodeName((SDL_Scancode)code);
    }
    return "";
}

int controls_code_of(const char *name) {
    int i;

    if (name == NULL || *name == 0) {
        return CODE_NONE;
    }
    for (i = 1; i <= 5; i++) {
        if (SDL_strcasecmp(name, mouse_names[i]) == 0) {
            return CODE_MOUSE + i;
        }
    }
    if (SDL_strcasecmp(name, "Wheel Up") == 0) {
        return CODE_WHEEL_UP;
    }
    if (SDL_strcasecmp(name, "Wheel Down") == 0) {
        return CODE_WHEEL_DOWN;
    }
    for (i = 0; i < 2; i++) {
        if (SDL_strcasecmp(name, trigger_names[i]) == 0) {
            return CODE_TRIGGER + i;
        }
    }
    if (SDL_strncasecmp(name, "Pad ", 4) == 0) {
        SDL_GamepadButton b = SDL_GetGamepadButtonFromString(name + 4);

        return b != SDL_GAMEPAD_BUTTON_INVALID ? CODE_PAD + (int)b : CODE_NONE;
    }
    i = (int)SDL_GetScancodeFromName(name);
    return i > 0 ? i : CODE_NONE;
}

/* an empty slot for the code: a key's among the first PORT_CONTROLS_KEY_BINDS, a controller button's among the rest,
 * or any when those are taken; -1 when all are */
static int free_slot(int action, int code) {
    int first = code >= CODE_PAD ? PORT_CONTROLS_KEY_BINDS : 0, i;

    for (i = 0; i < PORT_CONTROLS_MAX_BINDS; i++) {
        int slot = (first + i) % PORT_CONTROLS_MAX_BINDS;

        if (binds[action][slot] == CODE_NONE) {
            return slot;
        }
    }
    return -1;
}

/* "W, Up" into the action's slots; -1 when a name is not a key or button (the others are kept) */
static int parse_binds(int action, const char *text) {
    char buf[256];
    char *p, *item;
    int slot, bad = 0;

    for (slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        binds[action][slot] = CODE_NONE;
    }
    snprintf(buf, sizeof buf, "%s", text);
    for (item = buf; item != NULL; item = p) {
        char *end;
        int code;

        p = strchr(item, ',');
        if (p != NULL) {
            *p++ = 0;
        }
        while (isspace((unsigned char)*item)) {
            item++;
        }
        end = item + strlen(item);
        while (end > item && isspace((unsigned char)end[-1])) {
            *--end = 0;
        }
        if (*item == 0) {
            continue;
        }
        code = controls_code_of(item);
        if (code == CODE_NONE) {
            port_log("[controls] %s: no key or button named \"%s\"\n", port_controls_action_id(action), item);
            bad = 1;
            continue;
        }
        slot = free_slot(action, code);
        if (slot < 0) {
            break;
        }
        binds[action][slot] = code;
    }
    return bad ? -1 : 0;
}

/* ---- the API ------------------------------------------------------------------------------------ */

int port_controls_add_action(const char *id, const char *label, const char *defaults) {
    int i = action_total - PORT_ACT_COUNT;

    if (i >= PORT_CONTROLS_MOST_ADDED || strlen(id) >= sizeof added[i].id || strpbrk(id, "=#\r\n") != NULL) {
        return -1;
    }
    snprintf(added[i].id, sizeof added[i].id, "%s", id);
    snprintf(added[i].label, sizeof added[i].label, "%s", label);
    snprintf(added[i].binds, sizeof added[i].binds, "%s", defaults);
    return action_total++;
}

static int is_added(int action) {
    return action >= PORT_ACT_COUNT && action < action_total;
}

int port_controls_take_presses(int action) {
    int presses = 0;

    if (is_added(action)) {
        presses = added[action - PORT_ACT_COUNT].presses;
        added[action - PORT_ACT_COUNT].presses = 0;
    }
    return presses;
}

int port_controls_action_count(void) {
    return action_total;
}

int port_controls_action_cinematic(int action) {
    return port_action_cinematic(action);
}

int port_controls_action_flight_only(int action) {
    return port_action_flight_only(action);
}

const char *port_controls_action_id(int action) {
    return is_added(action) ? added[action - PORT_ACT_COUNT].id : action >= 0 && action < PORT_ACT_COUNT ? actions[action].id : "";
}

const char *port_controls_action_label(int action) {
    return is_added(action) ? added[action - PORT_ACT_COUNT].label
                            : action >= 0 && action < PORT_ACT_COUNT ? actions[action].label : "";
}

static void follow_layout(void);

const char *port_controls_binding(int action, int slot) {
    if (action < 0 || action >= action_total || slot < 0 || slot >= PORT_CONTROLS_MAX_BINDS) {
        return "";
    }
    follow_layout();
    return binds[action][slot] == CODE_NONE ? "" : code_name(binds[action][slot]);
}

int port_controls_set_binding(int action, int slot, const char *name) {
    int code = controls_code_of(name);

    if (action < 0 || action >= action_total || slot < 0 || slot >= PORT_CONTROLS_MAX_BINDS) {
        return -1;
    }
    if (code == CODE_NONE && name != NULL && *name != 0) {
        return -1;
    }
    follow_layout();
    binds[action][slot] = code;
    return 0;
}

/* the key slots of `action` from `text`, or the controller's (`pad`); the others as they were */
static void fill_slots(int action, const char *text, int pad) {
    int kept[PORT_CONTROLS_MAX_BINDS], slot;

    memcpy(kept, binds[action], sizeof kept);
    parse_binds(action, text);
    for (slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        if ((slot >= PORT_CONTROLS_KEY_BINDS) != pad) {
            binds[action][slot] = kept[slot];
        }
    }
}

/* Japanese Controls: the two buttons change places on their actions, wherever the player has them */
static void set_pad_japanese(int japanese) {
    const int south = CODE_PAD + SDL_GAMEPAD_BUTTON_SOUTH, east = CODE_PAD + SDL_GAMEPAD_BUTTON_EAST;
    int a, slot;

    if (japanese == pad_japanese) {
        return;
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        for (slot = 0; port_japanese_swaps(a) && slot < PORT_CONTROLS_MAX_BINDS; slot++) {
            int *code = &binds[a][slot];

            *code = *code == south ? east : *code == east ? south : *code;
        }
    }
    pad_japanese = japanese;
}

/* the layout's own buttons: the North American ones */
static void fill_pad_slots(int layout) {
    int a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        fill_slots(a, port_layout_binds(layout, a), 1);
    }
    pad_layout = layout;
    pad_japanese = 0;
}

static void fill_key_slots(void) {
    int a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        fill_slots(a, port_key_binds(a), 0);
    }
}

/* the mods' actions: what their mods bind them to */
static void fill_added(void) {
    int a;

    for (a = PORT_ACT_COUNT; a < action_total; a++) {
        parse_binds(a, added[a - PORT_ACT_COUNT].binds);
    }
}

/* the controller_layout or japanese_controls setting changed (the F1 menu, the setup, a preset): the controller slots are
 * the new layout's, or have their buttons changed over */
static void follow_layout(void) {
    if (render_settings.controller_layout != pad_layout) {
        fill_pad_slots(render_settings.controller_layout);
        port_log("[controls] controller layout %s\n", port_layout_id(pad_layout));
    }
    if (render_settings.japanese_controls != pad_japanese) {
        set_pad_japanese(render_settings.japanese_controls);
        port_log("[controls] japanese controls %d\n", pad_japanese);
    }
}

int port_controls_circle_confirms(void) {
    return render_settings.japanese_controls;
}

int port_controls_menu_button(int button) {
    if (!port_controls_circle_confirms()) {
        return button;
    }
    return button == SDL_GAMEPAD_BUTTON_SOUTH ? SDL_GAMEPAD_BUTTON_EAST
           : button == SDL_GAMEPAD_BUTTON_EAST ? SDL_GAMEPAD_BUTTON_SOUTH : button;
}

const char *port_controls_confirm_button(void) {
    return code_name(CODE_PAD + port_controls_menu_button(SDL_GAMEPAD_BUTTON_SOUTH));
}

const char *port_controls_back_button(void) {
    return code_name(CODE_PAD + port_controls_menu_button(SDL_GAMEPAD_BUTTON_EAST));
}

const char *port_controls_first_key(int action) {
    int slot;

    for (slot = 0; action >= 0 && action < action_total && slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        int code = binds[action][slot];

        if (code != CODE_NONE && code < CODE_PAD) {
            return code_name(code);
        }
    }
    return "";
}

const char *port_controls_first_bound(int action) {
    const char *name = port_controls_first_key(action);
    int slot;

    for (slot = 0; *name == 0 && slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        name = port_controls_binding(action, slot);
    }
    return name;
}

void port_controls_reset_defaults(void) {
    fill_key_slots();
    fill_pad_slots(render_settings.controller_layout);
    follow_layout();
    fill_added();
    sensitivity = DEFAULT_SENSITIVITY;
    invert_y = 0;
}

double port_controls_mouse_sensitivity(void) {
    return sensitivity;
}

void port_controls_set_mouse_sensitivity(double s) {
    sensitivity = s < 0.05 ? 0.05 : s > 20.0 ? 20.0 : s;
}

int port_controls_mouse_invert_y(void) {
    return invert_y;
}

int port_controls_name_is_pad(const char *name) {
    int code = controls_code_of(name);

    return code >= CODE_PAD && code < CODE_COUNT;
}

void port_controls_set_mouse_invert_y(int invert) {
    invert_y = invert != 0;
}

/* the wait for a rebinding's press ends after PORT_CONTROLS_LISTEN_MS (in --kbm-events runs: that many vblanks' worth,
 * so a test's timing is its own) */
static int listen_vblanks(void) {
    return PORT_CONTROLS_LISTEN_MS * 60 / 1000;
}

void port_controls_listen_kind(int action, int slot, int kind) {
    if (action >= 0 && action < action_total && slot >= 0 && slot < PORT_CONTROLS_MAX_BINDS) {
        listen_action = action;
        listen_slot = slot;
        listen_kind = kind;
        listen_since_ms = SDL_GetTicks();
        listen_since_vblank = port_vblank_count;
    } else {
        listen_action = -1;
    }
}

void port_controls_listen(int action, int slot) {
    port_controls_listen_kind(action, slot, PORT_LISTEN_ANY);
}

int port_controls_listen_left_ms(void) {
    int left;

    if (listen_action < 0) {
        return 0;
    }
    if (port_controls_synthetic()) {
        left = (listen_vblanks() - (int)(port_vblank_count - listen_since_vblank)) * 1000 / 60;
    } else {
        left = PORT_CONTROLS_LISTEN_MS - (int)(SDL_GetTicks() - listen_since_ms);
    }
    return left > 0 ? left : 0;
}

int port_controls_listening(void) {
    if (listen_action >= 0 && port_controls_listen_left_ms() <= 0) {
        port_log("[controls] rebinding gave up: no press in %d s\n", PORT_CONTROLS_LISTEN_MS / 1000);
        listen_action = -1;
    }
    return listen_action >= 0;
}

/* ---- the mouse held ------------------------------------------------------------------------------ */

static int in_play(void);

/* a menu screen with the mouse's entries is up (KF_PORT_HOOK(menu_screen) in the last MENU_VBLANKS) */
static int menu_screen_up(unsigned int vblanks) {
    return menu_screen_seen && port_program_current == 3 &&
           port_vblank_count - menu_screen_vblank <= vblanks && !in_play();
}

/* versus mode's menus (port_versus_menu): one was up in the last while (its loads stall its loop), and what the mouse
 * did since its last pass */
#define VERSUS_PROGRAM 5
#define VERSUS_FREE_VBLANKS 240
#define VERSUS_STALE_VBLANKS 12 /* no pass for this long: a message that waits for a button, or a load */
static int versus_menu;
static unsigned int versus_menu_vblank;
static PortVersusMouse versus_mouse;

static int versus_menu_up(void) {
    return versus_menu && port_program_current == VERSUS_PROGRAM &&
           port_vblank_count - versus_menu_vblank <= VERSUS_FREE_VBLANKS;
}

/* the pointer is free: a menu screen was up a moment ago, or the main menu or the pause screen is open */
static int menu_wants_pointer(void) {
    if (versus_menu_up()) {
        return 1;
    }
    return port_program_current == 3 && !in_play() &&
           (menu_screen_up(MENU_FREE_VBLANKS) || st_controls_menu_open());
}

static void update_capture(void) {
    int hold = window != NULL && focused && wants_capture && !blocked && !port_controls_synthetic();
    int want = hold && !menu_wants_pointer();

    if (want != captured && window != NULL) {
        SDL_SetWindowRelativeMouseMode(window, want);
        captured = want;
        if (!want && hold) {
            ignore_motion_until = port_vblank_count + MM_IGNORE_VBLANKS; /* (SDL's motion as the pointer shows) */
        }
    }
    if (freed != (hold && !want)) {
        freed = hold && !want;
        if (port_controls_log) {
            port_log("[mouse] vblank %u pointer %s\n", port_vblank_count, freed ? "free (menu)" : "held");
        }
    }
}

/* everything held is ignored until let go (a change of mode, the F1 menu) */
static void swallow_all(void) {
    int c;

    for (c = 0; c < CODE_COUNT; c++) {
        swallowed[c] = held[c];
    }
    wheel_until[0] = wheel_until[1] = 0;
    memset(combo_stage, 0, sizeof combo_stage);
}

static void release_all(void) {
    memset(held, 0, sizeof held);
    memset(swallowed, 0, sizeof swallowed);
    wheel_until[0] = wheel_until[1] = 0;
    memset(combo_stage, 0, sizeof combo_stage);
    pending_yaw = pending_pitch = 0.0;
}

void port_controls_set_window(void *w) {
    window = w;
    update_capture();
}

void port_controls_set_blocked(int b) {
    b = b != 0;
    if (b == blocked) {
        return;
    }
    blocked = b;
    swallow_all();
    pending_yaw = pending_pitch = 0.0;
    update_capture();
}

/* the mouse can play: held, free in a menu (or synthetic), not blocked */
static int mouse_live(void) {
    return (captured || freed || port_controls_synthetic()) && !blocked;
}

/* in play: player_update_look ran in the last few vblanks (the player walks) and no menu is open */
static int in_play(void) {
    return look_seen && port_program_current == 3 && port_vblank_count - last_look_vblank <= PLAY_VBLANKS + (unsigned int)port_slow_tick_vblanks() &&
           !st_controls_menu_open();
}

int port_controls_in_play(void) {
    return in_play();
}

/* ---- the game's BUTTON page, taken over (controls.h) ---------------------------------------------------------- */

#define OPTIONS_BUTTON_ROW 5 /* menu_options_run: row 5 of page 1 opens the button configuration */

int port_controls_owns_buttons(void) {
    return port_options.input == NULL && port_options.timing == NULL && port_options.state_out == NULL;
}

unsigned int port_controls_button_page(unsigned int bits) {
    static int cross_was; /* CROSS held at the last call (only a new press opens the menu) */
    int cross = (bits & PAD_CROSS) != 0, was = cross_was;
    StMenuMouse q;

    cross_was = cross;
    if (!port_controls_owns_buttons() || port_program_current != 3) {
        return bits;
    }
    if (st_controls_default_buttons()) {
        port_log("[controls] the game's button configuration put back to its defaults (Key Bindings is the mapping)\n");
    }
    if (!menu_screen_seen || menu_screen != PORT_MENU_OPTIONS || port_vblank_count - menu_screen_vblank > MENU_VBLANKS ||
        in_play() || menu_holds_input()) {
        return bits;
    }
    memset(&q, 0, sizeof q);
    st_menu_mouse_query(PORT_MENU_OPTIONS, -1000, -1000, &q);
    if (q.cursor != OPTIONS_BUTTON_ROW || !cross) {
        return bits;
    }
    if (!was) {
        if (!menu_open_controller_bindings()) {
            return bits; /* (no player menu: the game's own page) */
        }
        port_log("[controls] BUTTON chosen in the game's options: the F1 menu's controller bindings (vblank %u)\n",
            port_vblank_count);
    }
    return bits & ~(unsigned int)PAD_CROSS; /* (the game never sees CROSS on BUTTON) */
}

unsigned int port_controls_stats_page(unsigned int bits) {
    static unsigned int kept; /* pressed over a page: nothing until let go */
    static unsigned int last;
    unsigned int closes = bits & ~last & (PAD_CIRCLE | PAD_CROSS);

    last = bits;
    kept &= bits;
    if (closes != 0 && port_stats_back()) {
        kept |= closes;
    }
    return bits & ~kept;
}

/* ---- events -------------------------------------------------------------------------------------- */

/* a press while rebinding: Escape or F1 gives up, Delete empties the slot, a press of the kind the slot takes fills
 * it. A press of the other kind does nothing (a controller's Back button gives up a key's slot); every press is the
 * controls' (the game and the menu see none of it) */
static int listen_take(int code) {
    int pad = code >= CODE_PAD && code < CODE_COUNT;

    if (code == SDL_SCANCODE_ESCAPE || code == SDL_SCANCODE_F1 ||
        (listen_kind == PORT_LISTEN_KEYS && code >= CODE_PAD &&
            port_controls_menu_button(code - CODE_PAD) == SDL_GAMEPAD_BUTTON_EAST)) {
        port_log("[controls] rebinding cancelled\n");
    } else if (code == SDL_SCANCODE_DELETE) {
        binds[listen_action][listen_slot] = CODE_NONE;
        port_log("[controls] %s slot %d emptied\n", port_controls_action_id(listen_action), listen_slot);
    } else if ((listen_kind == PORT_LISTEN_KEYS && pad) || (listen_kind == PORT_LISTEN_PAD && !pad)) {
        held[code] = 1;
        swallowed[code] = 1;
        return 1; /* (still waiting) */
    } else {
        binds[listen_action][listen_slot] = code;
        port_log("[controls] %s slot %d = %s\n", port_controls_action_id(listen_action), listen_slot, code_name(code));
    }
    listen_action = -1;
    held[code] = 1;
    swallowed[code] = 1; /* (its release does nothing either) */
    return 1;
}

static int bound_to(int code, int action) {
    int s;

    for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
        if (binds[action][s] == code) {
            return 1;
        }
    }
    return 0;
}

/* what the port itself does at a press of the action (the rest are buttons of the game's: play_bits, menu_bits) */
static void host_action(int action, int shift) {
    switch (action) {
    case PORT_ACT_MAP:
        port_automap_set_full_open(1); /* (only in play, with the automap on; it closes in its own view) */
        break;
    case PORT_ACT_QUICK_NEXT:
        quick_steps++;
        break;
    case PORT_ACT_QUICK_PREV:
        quick_steps--;
        break;
    case PORT_ACT_QUICK_USE:
        quick_use = 1;
        break;
    case PORT_ACT_CINEMATIC:
        port_cinematic_toggle(); /* (nothing with the cheat off) */
        break;
    case PORT_ACT_HIDE_HUD:
        if (port_cinematic_enabled()) {
            port_cheat_set_hud_hidden(!port_cheat_hud_hidden());
        }
        break;
    case PORT_ACT_FREEZE:
        if (port_cinematic_enabled()) {
            port_cheat_set_world_frozen(!port_cheat_world_frozen());
        }
        break;
    case PORT_ACT_ZOOM_IN: /* (these, only in flight) */
        port_cinematic_zoom(1);
        break;
    case PORT_ACT_ZOOM_OUT:
        port_cinematic_zoom(-1);
        break;
    case PORT_ACT_ADD_MARK:
        port_cinematic_add_mark();
        break;
    case PORT_ACT_PLAY_PATH:
        port_cinematic_play_path();
        break;
    case PORT_ACT_LAND:
        port_cinematic_land();
        break;
    case PORT_ACT_SAVE:
        port_key(PORT_KEY_F2, shift);
        break;
    case PORT_ACT_LOAD:
        port_key(PORT_KEY_F4, shift);
        break;
    case PORT_ACT_TELEPORT_NEXT:
        port_key(PORT_KEY_F9, shift);
        break;
    case PORT_ACT_TELEPORT:
        port_key(PORT_KEY_F10, shift);
        break;
    case PORT_ACT_FULLSCREEN:
        platform_toggle_fullscreen();
        break;
    case PORT_ACT_RELEASE_MOUSE:
        wants_capture = !wants_capture;
        update_capture();
        port_log("[controls] mouse %s\n", wants_capture ? "taken back" : "let go");
        break;
    default:
        break;
    }
}

/* the port's own actions the code is bound to: the system's anywhere, play's in play */
static void host_press(int code) {
    int shift = held[SDL_SCANCODE_LSHIFT] || held[SDL_SCANCODE_RSHIFT], a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (bound_to(code, a) &&
                (a == PORT_ACT_FULLSCREEN || (!blocked && port_action_context(a) == PORT_CONTEXT_SYSTEM) ||
                    (!blocked && port_action_context(a) == PORT_CONTEXT_PLAY && in_play()))) {
            host_action(a, shift);
        }
    }
    if (bound_to(code, PORT_ACT_STATS) && !blocked && !in_play()) {
        (void)port_stats_key(bound_to(code, PORT_ACT_SELECT_RANGE)); /* (only where an item screen has figures) */
    }
    for (a = PORT_ACT_COUNT; a < action_total && !blocked && port_controls_in_play(); a++) {
        added[a - PORT_ACT_COUNT].presses += bound_to(code, a); /* (a mod's: it asks for them) */
    }
}

static void press(int code) {
    held[code] = 1;
    if (!swallowed[code]) {
        host_press(code);
        menu_button |= code >= CODE_PAD && bound_to(code, PORT_ACT_MENU);
    }
    if (blocked) {
        swallowed[code] = 1; /* (pressed in a menu of the port's as it closes: nothing until let go) */
    }
}

/* the code of a press event (a key, a mouse button, a controller button down); CODE_NONE for anything else */
static int press_code(const SDL_Event *e) {
    int i;

    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        return !e->key.repeat && e->key.scancode > 0 && e->key.scancode < SDL_SCANCODE_COUNT ? (int)e->key.scancode
                                                                                           : CODE_NONE;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        return e->button.button >= 1 && e->button.button <= 5 ? CODE_MOUSE + e->button.button : CODE_NONE;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        return e->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT ? CODE_PAD + e->gbutton.button : CODE_NONE;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        for (i = 0; i < 2; i++) { /* (a trigger past its press, not yet held: port_controls_event) */
            if (e->gaxis.axis == (i ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER) &&
                    e->gaxis.value >= TRIGGER_PRESS && !held[CODE_TRIGGER + i]) {
                return CODE_TRIGGER + i;
            }
        }
        return CODE_NONE;
    default:
        return CODE_NONE;
    }
}

int port_controls_event_is(const void *sdl_event, int action) {
    int code = press_code(sdl_event);

    return code != CODE_NONE && action >= 0 && action < action_total && bound_to(code, action);
}

int port_controls_key_is(int scancode, int action) {
    return scancode > 0 && scancode < SDL_SCANCODE_COUNT && action >= 0 && action < PORT_ACT_COUNT &&
           bound_to(scancode, action);
}

int port_controls_button_is(int button, int action) {
    return button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT && action >= 0 && action < PORT_ACT_COUNT &&
           bound_to(CODE_PAD + button, action);
}

static void release(int code) {
    held[code] = 0;
    swallowed[code] = 0;
}

int port_controls_event(const void *sdl_event) {
    const SDL_Event *e = sdl_event;
    int code;

    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (e->key.repeat || e->key.scancode <= 0 || e->key.scancode >= SDL_SCANCODE_COUNT) {
            return 0;
        }
        code = (int)e->key.scancode;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        if ((code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_TAB) && (e->key.mod & SDL_KMOD_ALT)) {
            held[code] = swallowed[code] = 1; /* Alt+Enter is the full screen's, Alt+Tab the desktop's */
            return 0;
        }
        press(code);
        return 0;
    case SDL_EVENT_KEY_UP:
        if (e->key.scancode > 0 && e->key.scancode < SDL_SCANCODE_COUNT) {
            release((int)e->key.scancode);
        }
        return 0;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e->button.button < 1 || e->button.button > 5) {
            return 0;
        }
        code = CODE_MOUSE + e->button.button;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        if (!mouse_live()) {
            /* a click in the window takes the mouse back (and does nothing else) */
            held[code] = swallowed[code] = 1;
            if (!blocked && window != NULL && focused && !wants_capture) {
                wants_capture = 1;
                update_capture();
                return 1;
            }
            return 0;
        }
        if (versus_menu_up()) {
            versus_mouse.pressed |= e->button.button == SDL_BUTTON_LEFT;
            versus_mouse.right |= e->button.button == SDL_BUTTON_RIGHT;
            versus_mouse.middle |= e->button.button == SDL_BUTTON_MIDDLE;
            held[code] = 1; /* (a message's any button: port_controls_versus_buttons) */
            return 0;
        }
        if (code == CODE_MOUSE + SDL_BUTTON_LEFT && menu_screen_up(MENU_VBLANKS)) {
            click_request = 1;
            left_down = 1;
        }
        press(code);
        return 0;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e->button.button >= 1 && e->button.button <= 5) {
            release(CODE_MOUSE + e->button.button);
        }
        if (e->button.button == SDL_BUTTON_LEFT) {
            versus_mouse.released = 1;
            release_request = left_down;
            left_down = 0;
        }
        return 0;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (e->gbutton.button >= SDL_GAMEPAD_BUTTON_COUNT) {
            return 0;
        }
        code = CODE_PAD + e->gbutton.button;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        press(code);
        return 0;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (e->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            release(CODE_PAD + e->gbutton.button);
        }
        return 0;
    case SDL_EVENT_MOUSE_WHEEL:
        if (e->wheel.y == 0.0f) {
            return 0;
        }
        code = e->wheel.y > 0.0f ? CODE_WHEEL_UP : CODE_WHEEL_DOWN;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        if (mouse_live() && (menu_screen_up(MENU_VBLANKS) || versus_menu_up())) {
            /* in a menu the wheel scrolls (the screen's own steps), whatever it is bound to */
            if ((wheel_accum > 0.0f) != (e->wheel.y > 0.0f)) {
                wheel_accum = 0.0f;
            }
            wheel_accum += e->wheel.y;
            if (wheel_accum >= 1.0f || wheel_accum <= -1.0f) {
                int n = (int)wheel_accum;

                wheel_accum -= (float)n;
                wheel_notches += n;
                versus_mouse.wheel += n;
            }
        } else if (mouse_live()) {
            /* a press a notch, however fast they come (a smooth wheel's small moves add up to one) */
            if ((play_wheel > 0.0f) != (e->wheel.y > 0.0f)) {
                play_wheel = 0.0f;
            }
            for (play_wheel += e->wheel.y; play_wheel >= 1.0f || play_wheel <= -1.0f;
                    play_wheel -= play_wheel > 0.0f ? 1.0f : -1.0f) {
                wheel_until[code - CODE_WHEEL_UP] = port_vblank_count + WHEEL_VBLANKS;
                host_press(code);
            }
        }
        return 0;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e->gaxis.axis != SDL_GAMEPAD_AXIS_LEFT_TRIGGER && e->gaxis.axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            return 0;
        }
        code = CODE_TRIGGER + (e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        if (!held[code] && e->gaxis.value >= TRIGGER_PRESS) {
            if (listen_action >= 0) {
                return listen_take(code);
            }
            press(code);
        } else if (held[code] && e->gaxis.value <= TRIGGER_RELEASE) {
            release(code);
        }
        return 0;
    case SDL_EVENT_MOUSE_MOTION:
        if (e->motion.which == MM_SYNTH_ID || (freed && mouse_live())) {
            /* the pointer (free in a menu, or --kbm-events' `move`): where it is, in the window's units */
            if (port_vblank_count >= ignore_motion_until || e->motion.which == MM_SYNTH_ID) {
                ptr_x = e->motion.x;
                ptr_y = e->motion.y;
                ptr_valid = 1;
                hover_armed = 1;
                hover_fails = 0;
                versus_mouse.moved = 1;
                if (left_down) {
                    drag_request = 1; /* (a slider follows) */
                }
            }
            return 0;
        }
        if (mouse_live() && in_play()) {
            double k = UNITS_PER_COUNT * sensitivity;

            /* right turns right (the yaw falls: TURN_RIGHT subtracts), down looks down (the pitch rises) */
            pending_yaw -= (double)e->motion.xrel * k;
            pending_pitch += (double)(invert_y ? -e->motion.yrel : e->motion.yrel) * k;
            /* (past the look's limits there is nothing to wait for the game; the turn has no limit) */
            pending_pitch = view_pitch + pending_pitch > PITCH_LIMIT    ? PITCH_LIMIT - view_pitch
                            : view_pitch + pending_pitch < -PITCH_LIMIT ? -PITCH_LIMIT - view_pitch
                                                                        : pending_pitch;
        }
        return 0;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (!port_controls_synthetic() || e->window.windowID == 0) {
            focused = 0;
            release_all();
            update_capture();
        }
        return 0;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focused = 1;
        update_capture();
        return 0;
    default:
        return 0;
    }
}

void port_controls_event_taken(const void *sdl_event) {
    const SDL_Event *e = sdl_event;

    switch (e->type) {
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        (void)port_controls_event(e);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        int was = blocked;

        blocked = 1; /* (a trigger pressed in the menu: held, and nothing until it is let go) */
        (void)port_controls_event(e);
        blocked = was;
        break;
    }
    default:
        break;
    }
}

void port_controls_pad_gone(void) {
    int c;

    for (c = CODE_PAD; c < CODE_COUNT; c++) {
        release(c);
    }
}

void port_controls_sample_mouse(void) {
    SDL_Event ev[32];
    int n, i;

    if (!mouse_live()) {
        return;
    }
    SDL_PumpEvents();
    /* only the motion: the rest waits for the vblank's event pump */
    while ((n = SDL_PeepEvents(ev, 32, SDL_GETEVENT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION)) > 0) {
        for (i = 0; i < n; i++) {
            port_controls_event(&ev[i]);
        }
    }
}

/* ---- pad 1 ---------------------------------------------------------------------------------------- */

static int code_live(int code) {
    if (code == CODE_WHEEL_UP || code == CODE_WHEEL_DOWN) {
        return port_vblank_count < wheel_until[code - CODE_WHEEL_UP];
    }
    if (code >= CODE_MOUSE && code <= CODE_MOUSE + 5 && !mouse_live()) {
        return 0;
    }
    return held[code] && !swallowed[code];
}

/* a combination key (magic, swap): its buttons come from combo() */
static int is_combo(int a) {
    return a == PORT_ACT_CAST_RIGHT || a == PORT_ACT_CAST_LEFT || a == PORT_ACT_SWAP_RIGHT ||
           a == PORT_ACT_SWAP_LEFT;
}

/* the game's menu screen on show now (PORT_MENU_*), PORT_MENU_NONE for none (the mouse's setting aside) */
static int screen_now(void) {
    return menu_screen_seen && port_program_current == 3 && port_vblank_count - menu_screen_vblank <= MENU_VBLANKS &&
                   !in_play()
               ? menu_screen
               : PORT_MENU_NONE;
}

int port_controls_menu_screen(void) {
    return screen_now();
}

/* the pause screen: the game is paused, START opened it (or, after a load, no menu screen comes) and none has drawn */
static int pause_screen(void) {
    return port_program_current == 3 && st_controls_menu_open() &&
           !(menu_screen_seen && (int)(menu_screen_vblank - paused_vblank) >= 0) &&
           (paused_by_start || port_vblank_count - paused_vblank > PAUSE_VBLANKS);
}

/* a screen whose only sideways input is its two pages (the area list, a creature's entry) is up: left and right flip
 * them, as the arrow it draws suggests */
static int pages_screen(void) {
    return pages_seen && port_vblank_count - last_pages_vblank <= PAGES_VBLANKS;
}

/* the buttons a play action presses (not the magic and swap keys) */
static unsigned int play_bits(int a) {
    if (a == PORT_ACT_LOOK_CENTER) {
        return st_controls_game_button(GAME_LOOK_UP) | st_controls_game_button(GAME_LOOK_DOWN);
    }
    return actions[a].game != GAME_NONE ? st_controls_game_button(actions[a].game) : actions[a].play;
}

/* the buttons `code` presses out of play */
static unsigned int menu_bits(int code) {
    int screen = screen_now(), pause = pause_screen(), flips = pages_screen(), found = 0, a;
    int fixed = controls_fixed_menu_action(code);
    int ps1 = code >= CODE_PAD && port_layout_ps1_buttons(pad_layout); /* (the buttons as they are on the PS1's pad) */
    unsigned int bits = 0;

    if (code >= CODE_MOUSE + 1 && code <= CODE_MOUSE + 5 && menu_blocked_now) {
        return 0; /* (the button configuration waits for a button: the mouse presses nothing) */
    }
    if (code == CODE_MOUSE + SDL_BUTTON_LEFT && menu_screen_up(MENU_VBLANKS)) {
        /* in a menu with the mouse's entries a click confirms only the entry under the pointer (menu_mouse_bits) */
        return 0;
    }
    for (a = 0; a < PORT_ACT_COUNT && !controls_fixed_always(code); a++) {
        if (port_action_context(a) == PORT_CONTEXT_MENU && bound_to(code, a)) {
            bits |= ps1 ? controls_menu_ps1_bits(a, pause) : controls_menu_bits(a, screen, pause, flips);
            found = 1;
        }
    }
    if (!found && fixed >= 0) {
        bits |= controls_menu_bits(fixed, screen, pause, flips && !ps1);
    }
    if (pause && bound_to(code, PORT_ACT_PAUSE)) {
        bits |= PAD_START;
    }
    if (!found && code == CODE_PAD + SDL_GAMEPAD_BUTTON_START && (ps1 || pause || port_program_current != 3)) {
        bits |= PAD_START; /* (movies, the title; not in a scene of play's, where it would open the pause after it) */
    }
    return bits;
}

/* the buttons input `code` presses in play or out of it; with `casts`, a combination key's too (as a value to
 * compare: CIRCLE in play) */
static unsigned int code_bits(int code, int play, int casts) {
    unsigned int bits = 0;
    int a;

    if (!play) {
        return menu_bits(code);
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (port_action_context(a) == PORT_CONTEXT_PLAY && bound_to(code, a)) {
            bits |= is_combo(a) ? (casts ? PAD_CIRCLE : 0) : play_bits(a);
        }
    }
    return bits;
}

/* a movement key: bound to walking, stepping, turning or looking and to nothing else in play (such a key held as play
 * starts, say through the pick-up view, should carry on into play and move the player) */
static int code_is_movement(int code) {
    int a, found = 0;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (port_action_context(a) == PORT_CONTEXT_PLAY && !port_action_flight_only(a) && bound_to(code, a)) {
            if (!port_action_moves(a)) {
                return 0;
            }
            found = 1;
        }
    }
    for (a = PORT_ACT_COUNT; a < action_total; a++) {
        if (bound_to(code, a)) {
            return 0;
        }
    }
    return found;
}

static int action_held(int action) {
    int s;

    for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
        if (binds[action][s] != CODE_NONE && code_live(binds[action][s])) {
            return 1;
        }
    }
    return 0;
}

int port_controls_action_held(int action) {
    return action >= 0 && action < action_total && !blocked && listen_action < 0 && action_held(action);
}

int port_controls_fast_forward(void) {
    return port_controls_action_held(PORT_ACT_FAST_FORWARD);
}

/* the keyboard's or the mouse's inputs of the action alone */
static int key_held(int action) {
    int slot;

    for (slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        int code = binds[action][slot];

        if (code != CODE_NONE && code < CODE_PAD && code_live(code)) {
            return 1;
        }
    }
    return 0;
}

PortWalkKeys port_controls_walk_keys(void) {
    PortWalkKeys keys = { 0, 0 };

    if (blocked || listen_action >= 0 || port_options.input != NULL) {
        return keys;
    }
    keys.right = key_held(PORT_ACT_STRAFE_RIGHT) - key_held(PORT_ACT_STRAFE_LEFT);
    keys.ahead = key_held(PORT_ACT_FORWARD) - key_held(PORT_ACT_BACK);
    return keys;
}

int port_controls_run_held(void) {
    return !blocked && listen_action < 0 && action_held(PORT_ACT_RUN);
}

/* the combination keys. pad_read (src/game/input/pad.c) makes a combination of two presses of the hand, event and
 * magic/menu buttons in a row, the second within game_settings.combo_window vblanks of the first:
 * - a magic key (PAD_COMBO_CAST_*: magic/menu, then the hand): CIRCLE first, then the hand once the game has read
 *   CIRCLE (pad_state.held), both held while the key is;
 * - a swap key (PAD_COMBO_SWAP_*: event, then the hand; player_update_hands swaps the hand with its reserve):
 *   CROSS first, then the hand once the game has read CROSS, then nothing once it has read the hand (a held hand
 *   would raise the shield or hold back the weapon gauge), until the key is let go. One swap a press: once
 *   pressed it runs to its end (a wheel notch is 6 vblanks) unless play ends.
 * A key's first press waits while the game's combination window is open (an attack, an examine or the quick
 * items pressed in the last 20 vblanks): pressed then, it would end that window instead of starting its own, and
 * CROSS would examine. A swap also waits while a hand's action is under way, when
 * player_update_hands swaps nothing, and while the game holds CROSS or the hand already (E or the mouse's button held: no
 * press could be seen); it gives up after COMBO_GIVE_UP_VBLANKS. */
static unsigned int combo(int which, int play, int down) {
    unsigned int first = st_controls_game_button(combos[which].first);
    unsigned int hand = st_controls_game_button(combos[which].hand);
    int *stage = &combo_stage[which];

    if (!play || (!combos[which].swap && !down)) {
        *stage = 0;
        return 0;
    }
    if (!combos[which].swap) {
        if (*stage == 0 && !st_controls_combo_open()) {
            *stage = 1;
        } else if (*stage == 1 && (st_controls_game_held() & first) != 0) {
            *stage = 2;
        }
        return *stage == 2 ? first | hand : *stage == 1 ? first : 0;
    }
    if (*stage == 0) {
        if (!down) {
            return 0;
        }
        *stage = 1;
        combo_since[which] = port_vblank_count;
    }
    if (*stage >= 1 && *stage <= 3 && port_vblank_count - combo_since[which] > COMBO_GIVE_UP_VBLANKS) {
        port_log("[controls] %s: gave up (the hands stayed busy or the game read no pad)\n",
            actions[combos[which].action].id);
        *stage = 4;
    }
    if (*stage == 1 && !st_controls_combo_open() && !st_controls_hands_busy() &&
            (st_controls_game_held() & (first | hand)) == 0) {
        *stage = 2;
    } else if (*stage == 2 && (st_controls_game_held() & first) != 0) {
        *stage = 3;
    } else if (*stage == 3 && (st_controls_game_held() & hand) != 0) {
        *stage = 4;
    }
    if (*stage == 4) {
        if (!down) {
            *stage = 0;
        }
        return 0;
    }
    return *stage == 3 ? first | hand : *stage == 2 ? first : 0;
}

/* a magic or swap key is in the middle of its two presses */
static int combo_under_way(void) {
    unsigned int held_now = st_controls_game_held();
    int i, both;

    for (i = 0; i < COMBOS; i++) {
        both = (held_now & st_controls_game_button(combos[i].hand)) != 0 &&
               (held_now & st_controls_game_button(combos[i].first)) != 0;
        if (combos[i].swap ? combo_stage[i] == 2 || combo_stage[i] == 3
                           : combo_stage[i] == 1 || (combo_stage[i] == 2 && !both)) {
            return 1;
        }
    }
    return 0;
}

/* each vblank, before the game reads `bits`: its combination window is closed unless both presses are a controller's
 * with the PS1's buttons (`ps1`: what that gives) or a magic or swap key's. So Interact then a hand examines and attacks */
static void close_combo_window(unsigned int bits, unsigned int ps1) {
    unsigned int mask = st_controls_game_button(GAME_RIGHT_HAND) | st_controls_game_button(GAME_LEFT_HAND) |
                        st_controls_game_button(GAME_EVENT) | st_controls_game_button(GAME_MAGIC_MENU);
    unsigned int risen = bits & mask & ~combo_last;

    if (port_options.input != NULL || port_program_current != 3) {
        return; /* (a replay: the game's own) */
    }
    if (!combo_under_way() && st_controls_combo_open() && (!combo_ps1 || (risen & ~ps1) != 0)) {
        st_controls_combo_close();
    }
    if (risen != 0) {
        combo_ps1 = (risen & ~ps1) == 0;
    }
    combo_last = bits & mask;
}

/* CIRCLE twice opens the menu (the Original layout's), the second press within 20 vblanks in pad_read. A slower second one
 * would open the quick items, close them or do nothing: it opens the menu too. `bits` with SELECT in CIRCLE's place then */
static unsigned int slow_menu_press(unsigned int bits, unsigned int ps1, int play) {
    static PortDoublePress twice;
    static unsigned int last;
    static int is_menu; /* the button held now is that second press */
    unsigned int button = st_controls_game_button(GAME_MAGIC_MENU);
    unsigned int others = st_controls_game_button(GAME_RIGHT_HAND) | st_controls_game_button(GAME_LEFT_HAND) |
                          st_controls_game_button(GAME_EVENT) | PAD_SELECT | PAD_START;
    unsigned int risen = bits & ~last;

    last = bits;
    if (!play || port_options.input != NULL || port_program_current != 3) {
        twice.is_waiting = is_menu = 0;
        return bits;
    }
    if (port_double_press(&twice, risen & others ? PORT_PRESS_OTHER : risen & ps1 & button ? PORT_PRESS_BUTTON : PORT_PRESS_NONE,
            port_vblank_count) && !st_controls_combo_open()) {
        is_menu = 1;
        st_controls_quick_strip_close();
    }
    is_menu = is_menu && (bits & button) != 0;
    return is_menu ? (bits & ~button) | PAD_SELECT : bits;
}

/* ---- the mouse in menus ------------------------------------------------------------------------------ */

static const char *const menu_screen_names[PORT_MENU_COUNT] = { "none", "main", "use_item", "soul_pod", "area_info",
    "options", "button_config", "end_game", "game_over", "save_prompt", "equip", "equip_info", "arrange_icons",
    "arrange_list", "creature_book", "shop", "card" };

static void mm_drop(void) {
    hover_armed = 0;
    click_pending = CLICK_NONE;
    click_request = release_request = drag_request = 0;
    press_on = PRESS_NONE;
    wheel_accum = 0.0f;
    wheel_notches = 0;
    wheel_run = 0;
    mm_stage = 0;
    mm_bit = 0;
    jump_request = JUMP_NONE;
}

/* asks for the cursor (JUMP_CURSOR) or the slider (JUMP_SLIDE) to go to the pointer as the screen is next drawn */
static void mm_jump(int kind, const StMenuMouse *q, const char *why) {
    if (port_controls_log && jump_request != kind) {
        port_log("[mouse] vblank %u jump %s to %d\n", port_vblank_count, why, q->target);
    }
    jump_request = kind;
    jump_screen = menu_screen;
}

/* starts a press of `bits` (a step, a click's confirm, a wheel notch); `step`: 1 a step towards an entry, 2 a
 * wheel step (both should move the cursor or the scroll), 0 other */
static unsigned int mm_press(unsigned int bits, const StMenuMouse *q, int step, const char *why) {
    mm_stage = 1;
    mm_seen = 0;
    mm_bit = bits;
    mm_since = port_vblank_count;
    mm_was_step = step;
    mm_cursor_before = q->cursor;
    mm_scroll_before = q->scroll;
    if (port_controls_log) {
        port_log("[mouse] vblank %u press %04x %s\n", port_vblank_count, bits & 0xffff, why);
    }
    return bits;
}

/* the left button went down at (x, y): the cursor heads for the entry under it (the hover's steps), a slider
 * follows at once; anything else waits for the release */
static void mm_pressed(const StMenuMouse *q, int x, int y) {
    press_on = PRESS_NONE;
    hover_fails = 0;
    if (q->kind == ST_MM_ENTRY) {
        press_on = PRESS_ENTRY;
        press_target = q->target;
        hover_armed = 1;
    } else if (q->kind == ST_MM_BUTTON && q->confirm != 0) {
        press_on = PRESS_BUTTON;
        press_bits = q->confirm;
    } else if (q->kind == ST_MM_SLIDE) {
        press_on = PRESS_SLIDE;
        click_pending = CLICK_SLIDE;
        click_since = port_vblank_count;
    } else if (!st_menu_mouse_near(menu_screen, x, y)) {
        press_on = PRESS_CLEAR;
    } /* (beside an entry: nothing, no accidental confirm or back) */
}

/* the left button came up at (x, y): on the entry or button it went down on, that one's click (the confirm once
 * the cursor is there); returns 1 for a click clear of everything, down and up, which backs out */
static int mm_released(const StMenuMouse *q, int x, int y) {
    int on = press_on;

    press_on = PRESS_NONE;
    if (on == PRESS_ENTRY && q->kind == ST_MM_ENTRY && q->target == press_target) {
        click_pending = CLICK_ENTRY;
        click_target = press_target;
        click_since = port_vblank_count;
        hover_fails = 0;
    } else if (on == PRESS_BUTTON && q->kind == ST_MM_BUTTON && q->confirm == press_bits) {
        click_pending = CLICK_BUTTON;
        click_bits = press_bits;
        click_since = port_vblank_count;
    }
    return on == PRESS_CLEAR && q->kind == ST_MM_NONE && !st_menu_mouse_near(menu_screen, x, y);
}

/* the pointer in a screen's coordinates, `width` by 240 (far outside when there is none) */
static void pointer_at(int width, int *x, int *y) {
    double sx = -10000.0, sy = -10000.0;
    int w = virt_w, h = virt_h;

    if (window != NULL && !port_controls_synthetic()) {
        SDL_GetWindowSize(window, &w, &h);
    }
    if (ptr_valid) {
        render_window_to_screen(w, h, ptr_x, ptr_y, width, 240, &sx, &sy);
    }
    *x = (int)floor(sx);
    *y = (int)floor(sy);
}

static void mm_point(int screen, int *x, int *y) {
    pointer_at(st_menu_mouse_width(screen), x, y);
}

int port_versus_menu(int width, PortVersusMouse *mouse) {
    /* what came in while nothing looked (a load, another screen) is not this menu's */
    int fresh = versus_menu_up() && port_vblank_count - versus_menu_vblank <= VERSUS_STALE_VBLANKS;
    int live;

    versus_menu = 1;
    versus_menu_vblank = port_vblank_count;
    live = port_options.input == NULL && mouse_live() && ptr_valid;
    *mouse = versus_mouse;
    memset(&versus_mouse, 0, sizeof versus_mouse);
    if (!live || !fresh) {
        memset(mouse, 0, sizeof *mouse);
    }
    if (live) {
        pointer_at(width, &mouse->x, &mouse->y);
    }
    return live;
}

void port_versus_menu_done(void) {
    versus_menu = 0;
}

/* each vblank out of play: the buttons the mouse presses in a menu with the mouse's entries. `keys`: the
 * keyboard's (a key pressed takes over: the mouse's moves stop until it moves again) */
static unsigned int menu_mouse_bits(unsigned int keys) {
    StMenuMouse q;
    int x, y;

    if (!menu_screen_up(MENU_VBLANKS) || !mouse_live()) {
        mm_drop();
        return 0;
    }
    mm_point(menu_screen, &x, &y);
    st_menu_mouse_query(menu_screen, x, y, &q);
    if (port_controls_log && (menu_screen != mm_logged_screen || q.cursor != mm_logged.cursor ||
                                 q.scroll != mm_logged.scroll || q.target != mm_logged.target || q.kind != mm_logged.kind)) {
        port_log("[mouse] vblank %u screen %s cursor %d scroll %d target %d kind %d at %d %d\n", port_vblank_count,
            menu_screen_names[menu_screen], q.cursor, q.scroll, q.target, q.kind, x, y);
        mm_logged = q;
        mm_logged_screen = menu_screen;
    }
    if (q.blocked) {
        mm_drop();
        return 0;
    }
    if (keys != 0) {
        mm_drop();
        return 0;
    }
    if (mm_stage == 1) {
        /* held until the game has read it and acted (a step moved the cursor) or taken it (its loop clears what it
         * uses), or long enough. Not longer: a release before the loop reads the press would lose it, a hold of 30
         * vblanks would repeat it */
        unsigned int t = port_vblank_count - mm_since;
        int moved = mm_was_step && (q.cursor != mm_cursor_before || q.scroll != mm_scroll_before);
        /* used: a move once the auto-repeat word lost it (the menus clear it as they take a move), anything else
         * once neither word has it */
        unsigned int left = mm_was_step ? st_controls_game_repeat() : st_controls_game_pressed();

        if (st_controls_game_held() & mm_bit) {
            mm_seen = 1;
        }
        if (t < MM_HOLD_MIN || (t < MM_HOLD_MAX && !moved && (!mm_seen || (left & mm_bit) != 0))) {
            return mm_bit;
        }
        mm_stage = 2;
        mm_since = port_vblank_count;
    }
    if (mm_stage == 2) {
        unsigned int t = port_vblank_count - mm_since;

        if (t < MM_RELEASE_MIN || (t < MM_RELEASE_MAX && (st_controls_game_held() & mm_bit) != 0)) {
            return 0;
        }
        mm_stage = 0;
        if (mm_was_step == 2 && q.cursor == mm_cursor_before && q.scroll == mm_scroll_before) {
            /* a wheel step that moved nothing: a page move at the end falls back to single steps, a single step
             * at the end ends the run */
            if (mm_bit == q.page_up || mm_bit == q.page_down) {
                wheel_no_page = 1;
            } else {
                wheel_run = 0;
            }
        } else if (mm_was_step == 1) {
            /* a step the game did not take (a cursor at its edge, an input hold) is tried again, a few times */
            if (q.cursor == mm_cursor_before && q.scroll == mm_scroll_before) {
                if (++hover_fails >= MM_STEP_TRIES) {
                    hover_armed = 0;
                    click_pending = CLICK_NONE;
                }
            } else {
                hover_fails = 0;
            }
        }
    }
    if (click_request) {
        click_request = 0;
        mm_pressed(&q, x, y);
    }
    if (drag_request) {
        drag_request = 0;
        if (press_on == PRESS_SLIDE && q.kind == ST_MM_SLIDE && click_pending == CLICK_NONE) {
            click_pending = CLICK_SLIDE;
            click_since = port_vblank_count;
        }
    }
    if (release_request) {
        release_request = 0;
        if (mm_released(&q, x, y)) {
            return mm_press(PAD_CIRCLE, &q, 0, "back (clear)");
        }
    }
    if (wheel_notches != 0) {
        /* each notch: the screen's steps (several in a long list); a turn back drops the steps still waiting */
        int add = wheel_notches * (q.wheel_steps > 0 ? q.wheel_steps : 1);

        if (wheel_run != 0 && (wheel_run > 0) != (add > 0)) {
            wheel_run = 0;
        }
        if (wheel_run == 0) {
            wheel_no_page = 0;
        }
        wheel_run += add;
        wheel_run = wheel_run > MM_WHEEL_RUN_MAX ? MM_WHEEL_RUN_MAX : wheel_run < -MM_WHEEL_RUN_MAX ? -MM_WHEEL_RUN_MAX : wheel_run;
        wheel_notches = 0;
    }
    if (wheel_run != 0) {
        int up = wheel_run > 0, n = up ? wheel_run : -wheel_run;
        unsigned int page = up ? q.page_up : q.page_down, b = up ? q.wheel_up : q.wheel_down;

        if (page != 0 && q.page_steps > 0 && n >= q.page_steps && !wheel_no_page) {
            wheel_run += up ? -q.page_steps : q.page_steps;
            return mm_press(page, &q, 2, "wheel page");
        }
        wheel_run += up ? -1 : 1;
        if (b != 0) {
            return mm_press(b, &q, q.cursor < 0 ? 0 : 2, "wheel");
        }
        wheel_run = 0;
    }
    if (click_pending != CLICK_NONE && port_vblank_count - click_since > MM_CLICK_VBLANKS) {
        click_pending = CLICK_NONE;
    }
    switch (click_pending) {
    case CLICK_BUTTON:
        click_pending = CLICK_NONE;
        return mm_press(click_bits, &q, 0, "button");
    case CLICK_ENTRY:
        if (q.kind != ST_MM_ENTRY || q.target != click_target) {
            click_pending = CLICK_NONE; /* (the pointer left the entry clicked, or the screen changed) */
        } else if (q.cursor == q.target) {
            click_pending = CLICK_NONE;
            hover_armed = 0;
            if (q.confirm != 0) {
                return mm_press(q.confirm, &q, 0, "confirm");
            }
        } else if (q.jump != NULL) {
            mm_jump(JUMP_CURSOR, &q, "(click)"); /* (the confirm once the cursor is drawn there) */
            return 0;
        } else if (q.step != 0) {
            return mm_press(q.step, &q, 1, "step (click)");
        } else {
            click_pending = CLICK_NONE;
        }
        break;
    case CLICK_SLIDE:
        /* the row and the value at once; a drag asks again as the pointer moves */
        if (q.kind == ST_MM_SLIDE && (q.cursor != q.target || q.confirm != 0)) {
            mm_jump(JUMP_SLIDE, &q, "(slider)");
        }
        click_pending = CLICK_NONE;
        hover_armed = 0;
        break;
    default:
        break;
    }
    if (hover_armed && (q.kind == ST_MM_ENTRY || q.kind == ST_MM_SLIDE) && q.target >= 0) {
        if (q.cursor != q.target && q.jump != NULL) {
            hover_armed = 0; /* (until the pointer moves again) */
            mm_jump(JUMP_CURSOR, &q, "(hover)");
        } else if (q.cursor == q.target || q.step == 0) {
            hover_armed = 0; /* (there, or no way there: until the pointer moves again) */
        } else {
            return mm_press(q.step, &q, 1, "step (hover)");
        }
    }
    return 0;
}

static unsigned int last_logged_bits;
static int last_logged_play = -1;

/* a press does one thing: what is held as play and the menus change places */
static void mode_changed(int play, int paused) {
    int c;

    if (paused != was_paused) {
        /* a menu or the pause screen opens or closes: the press that did it, and anything else held, does nothing
         * more until it is let go; but a movement key still held as play goes on walks on (below) */
        for (c = 0; c < CODE_COUNT; c++) {
            swallowed[c] = held[c];
        }
        wheel_until[0] = wheel_until[1] = 0;
        was_paused = paused;
        paused_vblank = port_vblank_count;
    }
    if (play == was_in_play) {
        return;
    }
    if (was_in_play != -1) {
        /* play stops or starts, a menu or not (a door, a message, a scene): a key or button held whose buttons differ
         * between the two (A: L1 in play, LEFT in a menu; the mouse's left button: attack, confirm) does nothing until
         * let go. W held across a load or a door keeps walking (UP either way), and Interact held through a scene is
         * still held */
        for (c = 0; c < CODE_COUNT; c++) {
            if (held[c] && play && code_is_movement(c)) {
                swallowed[c] = 0;
            } else if (held[c] && code_bits(c, play, 1) != code_bits(c, !play, 1)) {
                swallowed[c] = 1;
            }
        }
        memset(combo_stage, 0, sizeof combo_stage);
    }
    was_in_play = play;
    pending_yaw = pending_pitch = 0.0;
    quick_steps = quick_use = 0;
}

unsigned int port_controls_stick_bits(unsigned int dpad) {
    return pages_screen() && !port_layout_ps1_buttons(pad_layout) ? controls_flip_bits(dpad) : dpad;
}

/* the game's menu is open and has drawn a screen since it opened (not the pause screen, a save point or a shop) */
static int game_menu_open(void) {
    return port_program_current == 3 && st_controls_menu_open() && menu_screen_seen &&
           (int)(menu_screen_vblank - paused_vblank) >= 0;
}

/* a controller's Game Menu button closes the menu too, on the modern layouts (with the PS1's buttons it is SELECT), unless it is
 * bound to something in menus */
static int closes_menu(int code) {
    int a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (port_action_context(a) == PORT_CONTEXT_MENU && bound_to(code, a)) {
            return 0;
        }
    }
    return !port_layout_ps1_buttons(pad_layout) && code >= CODE_PAD && bound_to(code, PORT_ACT_MENU);
}

int port_controls_leave_menu(int button) {
    if (!game_menu_open() || menu_screen != PORT_MENU_MAIN || !closes_menu(CODE_PAD + button)) {
        return 0;
    }
    controls_leave_start(1);
    return 1;
}

/* ---- versus mode (VS.EXE) ------------------------------------------------------------------------------------------ */

/* Its fights have bindings of their own, a set for each player (PORT_ACT_VERSUS_1P, _2P); its menus take the menus'
 * bindings, as the game's own do. The fighters move every second vblank: none for longer, and it is a menu, the
 * opening or the end of a round */
#define VERSUS_FIGHT_VBLANKS 5
static unsigned int versus_fight_vblank;
static int versus_fight_seen, versus_was_fight = -1;

void port_controls_versus_fight(void) {
    versus_fight_vblank = port_vblank_count;
    versus_fight_seen = 1;
}

static int versus_fight(void) {
    return versus_fight_seen && port_vblank_count - versus_fight_vblank <= VERSUS_FIGHT_VBLANKS;
}

/* where a controller's buttons are on the PS1's pad: those with nothing bound to them */
static const struct {
    int button;
    unsigned int pad;
} versus_pad[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS }, { SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE },
    { SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE }, { SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE },
    { SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT }, { SDL_GAMEPAD_BUTTON_START, PAD_START },
    { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1 }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1 },
    { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT },
};

static unsigned int versus_ps1_bits(int code) {
    size_t i;

    for (i = 0; i < sizeof versus_pad / sizeof versus_pad[0]; i++) {
        if (code == CODE_PAD + versus_pad[i].button) {
            return versus_pad[i].pad;
        }
    }
    return code == CODE_TRIGGER ? PAD_L2 : code == CODE_TRIGGER + 1 ? PAD_R2 : 0;
}

/* in a fight: what a key or button gives a player */
static unsigned int versus_fight_bits(int code, int player) {
    int first = player == 0 ? PORT_ACT_VERSUS_1P : PORT_ACT_VERSUS_2P, a, moved = 0;
    unsigned int bits = 0, ps1;

    for (a = first; a < first + PORT_VERSUS_ACTIONS; a++) {
        bits |= bound_to(code, a) ? actions[a].play : 0;
    }
    if (bits != 0 || code < CODE_PAD) {
        return bits;
    }
    /* a button with nothing on it: the PS1's, unless the player has that one elsewhere */
    ps1 = versus_ps1_bits(code);
    for (a = first; a < first + PORT_VERSUS_ACTIONS; a++) {
        moved |= actions[a].play == ps1;
    }
    return moved ? 0 : ps1;
}

/* a menu action's button on versus mode's screen; a key's, whose pages and lists the PS1 has each on other buttons */
static unsigned int versus_action_bits(int action, int screen, int key) {
    int entry = screen == PORT_VERSUS_SCREEN_ENTRY;

    if (key) {
        switch (action) {
        case PORT_ACT_CANCEL:
            return screen == PORT_VERSUS_SCREEN_PAUSE ? PAD_START : PAD_CIRCLE; /* (on with the fight) */
        case PORT_ACT_PAGE_PREV:
        case PORT_ACT_SCROLL_UP:
            return entry ? PAD_L1 : PAD_R1;
        case PORT_ACT_PAGE_NEXT:
        case PORT_ACT_SCROLL_DOWN:
            return entry ? PAD_R1 : PAD_R2;
        case PORT_ACT_MENU_LEFT:
        case PORT_ACT_MENU_RIGHT:
            return entry ? controls_flip_bits(controls_menu_ps1_bits(action, 0)) : controls_menu_ps1_bits(action, 0);
        default:
            break;
        }
    }
    return controls_menu_ps1_bits(action, 0);
}

/* in a menu: what a key or button gives, as in the game's own menus */
static unsigned int versus_menu_bits(int code) {
    int open, count, a, found = 0, fixed = controls_fixed_menu_action(code), pad = code >= CODE_PAD;
    const PortVersusMoves *moves;
    int screen = port_versus_screen_now(&open, &moves, &count);
    unsigned int bits = 0;

    if (!pad && code >= CODE_MOUSE) {
        return 0; /* (the mouse: port_versus_menu) */
    }
    for (a = 0; a < PORT_ACT_COUNT && !controls_fixed_always(code); a++) {
        if (port_action_context(a) == PORT_CONTEXT_MENU && a != PORT_ACT_STATS && bound_to(code, a)) {
            bits |= versus_action_bits(a, screen, !pad);
            found = 1;
        }
    }
    if (!found && fixed >= 0) {
        bits |= versus_action_bits(fixed, screen, !pad);
        found = 1;
    }
    if (screen == PORT_VERSUS_SCREEN_PAUSE && (bound_to(code, PORT_ACT_VERSUS_1P_PAUSE) ||
                                                  (!pad && bound_to(code, PORT_ACT_VERSUS_2P_PAUSE)))) {
        return PAD_START; /* (the key that paused) */
    }
    return found ? bits : pad ? versus_ps1_bits(code) : 0;
}

const char *port_controls_versus_name(int player, unsigned int pad, int menu, int controller) {
    int first = menu ? PORT_ACT_MENU_UP : player == 0 ? PORT_ACT_VERSUS_1P : PORT_ACT_VERSUS_2P;
    int last = menu ? PORT_ACT_TIDY : first + PORT_VERSUS_ACTIONS - 1, open, count, a, s;
    const PortVersusMoves *moves;
    int screen = port_versus_screen_now(&open, &moves, &count);

    follow_layout();
    if (menu && !controller && (pad == PAD_CIRCLE || pad == PAD_START)) {
        return code_name(SDL_SCANCODE_ESCAPE); /* (always goes back) */
    }
    for (a = first; a <= last; a++) {
        if ((menu ? versus_action_bits(a, screen, !controller) : actions[a].play) != pad) {
            continue;
        }
        for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
            int code = binds[a][s];

            if (code != CODE_NONE && (code >= CODE_PAD) == (controller != 0)) {
                return code_name(code);
            }
        }
    }
    for (s = 0; menu && controller && s < (int)(sizeof versus_pad / sizeof versus_pad[0]); s++) {
        if (versus_pad[s].pad == pad) {
            return code_name(CODE_PAD + versus_pad[s].button);
        }
    }
    return "";
}

/* a press does one thing: what is held as a fight stops for the pause or the round's end, and would be another button
 * there, does nothing until it is let go (and what is held as it goes on does not pause it) */
static void versus_mode_changed(int fight) {
    int c;

    if (fight == versus_was_fight) {
        return;
    }
    for (c = 0; versus_was_fight != -1 && c < CODE_COUNT; c++) {
        unsigned int first = versus_fight_bits(c, 0), second = c < CODE_PAD ? versus_fight_bits(c, 1) : 0;

        /* (player 2's keys go to the other pad in a menu, where the same button is a new press) */
        if (held[c] && (fight ? ((first | second) & PAD_START) != 0 : second != 0 || first != versus_menu_bits(c))) {
            swallowed[c] = 1;
        }
    }
    versus_was_fight = fight;
}

unsigned int port_controls_versus_buttons(int player) {
    int fight = versus_fight(), c;
    unsigned int bits = 0;

    if (player == 0) {
        follow_layout();
        versus_mode_changed(fight);
        update_capture(); /* (the pointer goes free as a menu opens, and is held again in the fight) */
    }
    if (blocked || listen_action >= 0) {
        return 0;
    }
    if (player == 0 && versus_menu_up() && port_vblank_count - versus_menu_vblank > VERSUS_STALE_VBLANKS) {
        /* a message between the menus that waits for a button */
        bits |= code_live(CODE_MOUSE + SDL_BUTTON_LEFT) ? PAD_CROSS : code_live(CODE_MOUSE + SDL_BUTTON_RIGHT) ? PAD_CIRCLE : 0;
    }
    if (player != 0 && !fight) {
        return 0; /* (the keyboard's menu keys are on player 1's pad: every menu reads both) */
    }
    for (c = 0; c < (player == 0 ? CODE_COUNT : CODE_PAD); c++) { /* (the second controller's: port_controls_versus_pad2) */
        if ((held[c] || c == CODE_WHEEL_UP || c == CODE_WHEEL_DOWN) && code_live(c)) {
            bits |= fight ? versus_fight_bits(c, player) : versus_menu_bits(c);
        }
    }
    return bits;
}

/* the second controller's, which `held` does not have: a press does one thing here too */
static unsigned int versus_second(int code, int down) {
    enum { UP, IN_MENU, IN_FIGHT, SWALLOWED };
    static unsigned char state[CODE_COUNT - CODE_PAD];
    unsigned char *s = &state[code - CODE_PAD];
    int now = versus_fight() ? IN_FIGHT : IN_MENU;
    unsigned int fight = versus_fight_bits(code, 1);

    if (!down) {
        *s = UP;
    } else if (*s == UP || blocked || listen_action >= 0) {
        *s = blocked || listen_action >= 0 ? SWALLOWED : now;
    } else if (*s != SWALLOWED && *s != now) {
        *s = (now == IN_FIGHT ? (fight & PAD_START) != 0 : fight != versus_menu_bits(code)) ? SWALLOWED : now;
    }
    return *s == IN_FIGHT ? fight : *s == IN_MENU ? versus_menu_bits(code) : 0;
}

unsigned int port_controls_versus_pad2(int button, int down) {
    return versus_second(CODE_PAD + button, down);
}

unsigned int port_controls_versus_trigger2(int trigger, int down) {
    return versus_second(CODE_TRIGGER + trigger, down);
}

int port_controls_listen_second(const void *sdl_event) {
    int code;

    if (!port_controls_listening() || listen_action < PORT_ACT_VERSUS_2P || listen_action >= PORT_ACT_COUNT ||
            listen_kind == PORT_LISTEN_KEYS) {
        return 0;
    }
    code = press_code(sdl_event);
    if (code < CODE_PAD) {
        return 0;
    }
    binds[listen_action][listen_slot] = code;
    port_log("[controls] %s slot %d = %s (the second controller)\n", port_controls_action_id(listen_action), listen_slot,
        code_name(code));
    listen_action = -1;
    return 1;
}

unsigned int port_controls_pad_buttons(void) {
    unsigned int bits = 0, ps1 = 0;
    int play = in_play(), leave = 0, c;

    follow_layout();
    mode_changed(play, port_program_current == 3 && st_controls_menu_open());
    update_capture(); /* (the pointer goes free as a menu opens, and is held again in play) */
    if (blocked || listen_action >= 0) {
        mm_drop();
        controls_leave_held();
        menu_button = 0;
        return 0;
    }
    menu_blocked_now = 0;
    if (!play && menu_screen_up(MENU_VBLANKS) && menu_screen == PORT_MENU_BUTTON_CONFIG) {
        StMenuMouse q;

        st_menu_mouse_query(menu_screen, -10000, -10000, &q);
        menu_blocked_now = q.blocked;
    }
    for (c = 0; c < CODE_COUNT; c++) {
        if ((held[c] || c == CODE_WHEEL_UP || c == CODE_WHEEL_DOWN) && code_live(c)) {
            unsigned int b = code_bits(c, play, 0);

            bits |= b;
            ps1 |= c >= CODE_PAD && port_layout_ps1_buttons(pad_layout) ? b : 0;
            leave |= menu_button && closes_menu(c);
        }
    }
    menu_button = 0;
    if (leave && game_menu_open()) {
        controls_leave_start(0);
    }
    if (controls_leaving()) {
        bits |= controls_leave_bits(game_menu_open(), screen_now(), menu_screen_vblank, (bits & 0xffff) != 0);
    }
    if (!play) {
        bits |= menu_mouse_bits(controls_leaving() ? PAD_CIRCLE : bits & 0xffff);
    } else {
        mm_drop();
    }
    for (c = 0; c < COMBOS; c++) {
        bits |= combo(c, play, action_held(combos[c].action));
    }
    bits = slow_menu_press(bits, ps1, play);
    close_combo_window(bits, ps1);
    if (play && action_held(PORT_ACT_QUICK_ITEMS)) {
        quick_menu_vblank = port_vblank_count;
        quick_menu_seen = 1;
    }
    if (play && (bits & (PAD_SELECT | PAD_START)) != 0) {
        paused_by_start = (bits & PAD_SELECT) == 0;
    }
    if (port_controls_log && ((bits & 0xffff) != last_logged_bits || play != last_logged_play)) {
        last_logged_bits = bits & 0xffff;
        last_logged_play = play;
        port_log("[kbm] vblank %u pad %04x %s\n", port_vblank_count, last_logged_bits, play ? "play" : "menu");
    }
    return bits & 0xffff;
}

/* ---- the quick items (game/st_quick_items.c) ------------------------------------------------------- */

int port_controls_take_quick_steps(void) {
    int n = port_cinematic_flying() ? 0 : quick_steps;

    quick_steps = 0;
    return n;
}

int port_controls_take_quick_use(void) {
    int use = quick_use && !port_cinematic_flying();

    quick_use = 0;
    return use;
}

int port_controls_quick_menu_asked(void) {
    return quick_menu_seen && port_vblank_count - quick_menu_vblank <= QUICK_MENU_VBLANKS;
}

/* ---- mouse look ------------------------------------------------------------------------------------ */

void port_hook_menu_page_flip(void) {
    last_pages_vblank = port_vblank_count;
    pages_seen = 1;
}

static unsigned int load_begun_vblank;
static int load_running; /* no screen has drawn complete since */

void port_hook_menu_load(void) {
    menu_load_begin(port_vblank_count);
    load_begun_vblank = port_vblank_count;
    load_running = 1;
}

/* the pages that read pictures as you move in them; a frame of one follows each read */
static int reads_as_it_goes(int screen) {
    return screen == PORT_MENU_EQUIP_INFO || screen == PORT_MENU_ARRANGE_ICONS || screen == PORT_MENU_ARRANGE_LIST ||
           screen == PORT_MENU_CREATURE_BOOK;
}

void port_hook_disc_read(void) {
    if (!load_running && reads_as_it_goes(menu_screen) && menu_screen_up(MENU_VBLANKS)) {
        port_hook_menu_load();
    }
}

int port_menu_load_running(void) {
    return menu_load_hiding(port_vblank_count);
}

/* `screen` draws, its pictures all loaded: the load before it is over */
static void end_menu_load(int screen) {
    menu_load_screen();
    if (load_running && port_controls_log) {
        port_log("[menu] vblank %u screen %d loaded in %u vblanks\n", port_vblank_count, screen,
            port_vblank_count - load_begun_vblank);
    }
    load_running = 0;
}

void port_hook_menu_screen(int screen) {
    int kind = jump_request, x, y, moved;

    if (!st_menu_mouse_loading(screen)) {
        end_menu_load(screen);
    }
    if (screen <= PORT_MENU_NONE || screen >= PORT_MENU_COUNT) {
        return;
    }
    menu_screen = screen;
    menu_screen_vblank = port_vblank_count;
    menu_screen_seen = 1;
    /* a frame a vblank, so the menu follows the pointer (not the memory card screens, whose loops count frames as
     * waits, nor the area list, whose blink is its draw function's own; not in an --input replay: retail's) */
    if (screen != PORT_MENU_CARD && screen != PORT_MENU_AREA_INFO && port_options.input == NULL) {
        port_menu_frame();
    }
    if (kind == JUMP_NONE) {
        return;
    }
    /* the loop has taken this loop's input and is about to draw: the cursor goes there as one of its moves would
     * (a request for another screen, one that closed meanwhile, is dropped) */
    jump_request = JUMP_NONE;
    if (screen != jump_screen || !mouse_live() || in_play()) {
        return;
    }
    mm_point(screen, &x, &y);
    moved = kind == JUMP_SLIDE ? st_menu_mouse_slide(screen, x, y) : st_menu_mouse_jump(screen, x, y);
    if (port_controls_log && moved) {
        port_log("[mouse] vblank %u jumped at %d %d\n", port_vblank_count, x, y);
    }
}

void port_controls_take_look(int *yaw, int *pitch) {
    *yaw = *pitch = 0;
    last_look_vblank = port_vblank_count;
    look_seen = 1;
    if (load_running) { /* (play goes on without a menu's frame after its load: nothing stays hidden) */
        load_running = 0;
        menu_load_reset();
    }
    if (port_options.input != NULL) {
        port_input_take_look(port_vblank_count, yaw, pitch); /* a replay: its `look` lines */
        return;
    }
    if (blocked) {
        pending_yaw = pending_pitch = 0.0;
        return;
    }
    /* the whole units (towards zero); the rest waits for the next tick */
    *yaw = (int)pending_yaw;
    *pitch = (int)pending_pitch;
    pending_yaw -= *yaw;
    pending_pitch -= *pitch;
}

/* ---- the cinematic camera (port/include/port/cinematic.h) ---- */

static double key_axis(int plus, int minus) {
    return (double)(action_held(plus) - action_held(minus));
}

static double axis_sum(double a, double b) {
    double v = a + b;

    return v > 1.0 ? 1.0 : v < -1.0 ? -1.0 : v;
}

void port_controls_take_fly(PortFlyInput *in) {
    PortSticks pushed;
    int dpad_x = 0, dpad_y = 0;
    PortStickOptions sticks;

    memset(in, 0, sizeof *in);
    last_look_vblank = port_vblank_count; /* (still in play) */
    look_seen = 1;
    if (port_options.input != NULL) {
        int yaw = 0, pitch = 0;

        port_input_take_look(port_vblank_count, &yaw, &pitch);
        in->look_yaw = yaw;
        in->look_pitch = pitch;
        return;
    }
    in->look_yaw = blocked ? 0.0 : pending_yaw;
    in->look_pitch = blocked ? 0.0 : pending_pitch;
    pending_yaw = pending_pitch = 0.0;
    if (blocked || listen_action >= 0) {
        return;
    }
    pushed = platform_fly_sticks(&dpad_x, &dpad_y);
    sticks = port_stick_options(); /* (the player's inverted axes, as on foot) */
    if (sticks.invert_x && sticks.layout == PORT_STICKS_TWIN) {
        pushed.right_x = -pushed.right_x;
    }
    if (sticks.invert_y) {
        pushed.right_y = -pushed.right_y;
    }
    in->forward = axis_sum(key_axis(PORT_ACT_FORWARD, PORT_ACT_BACK), -pushed.left_y - dpad_y);
    in->right = axis_sum(key_axis(PORT_ACT_STRAFE_RIGHT, PORT_ACT_STRAFE_LEFT), pushed.left_x);
    in->up = key_axis(PORT_ACT_FLY_UP, PORT_ACT_FLY_DOWN);
    in->turn = axis_sum(key_axis(PORT_ACT_TURN_LEFT, PORT_ACT_TURN_RIGHT), -pushed.right_x - dpad_x);
    in->tilt = axis_sum(key_axis(PORT_ACT_LOOK_DOWN, PORT_ACT_LOOK_UP), pushed.right_y);
    in->fast = action_held(PORT_ACT_FLY_FAST);
}

unsigned int port_controls_flight_pad(unsigned int bits) {
    static unsigned int waiting; /* held as the flight goes: the player does nothing with it until it is let go */

    if (port_cinematic_flying() && in_play()) {
        waiting = bits & ~(unsigned int)(PAD_SELECT | PAD_START);
        return bits & (PAD_SELECT | PAD_START); /* the menu and the pause still open */
    }
    waiting &= bits;
    return bits & ~waiting;
}

void port_controls_applied(int yaw, int pitch, int view_yaw, int vpitch) {
    (void)view_yaw;
    turned_yaw += yaw;
    turned_pitch += pitch;
    view_pitch = vpitch;
    if (pitch != 0 || vpitch <= -PITCH_LIMIT || vpitch >= PITCH_LIMIT) {
        /* at a limit the movement past it is gone, not kept for later */
        if ((vpitch >= PITCH_LIMIT && pending_pitch > 0) || (vpitch <= -PITCH_LIMIT && pending_pitch < 0)) {
            pending_pitch = 0.0;
        }
    }
}

void port_controls_camera_captured(void) {
    camera_yaw = turned_yaw;
    camera_pitch = turned_pitch;
}

void port_controls_camera_turn(int *yaw, int *pitch) {
    *yaw = camera_yaw;
    *pitch = camera_pitch;
}

int port_controls_lead(double *yaw, double *pitch) {
    double p;

    *yaw = *pitch = 0.0;
    if (port_cinematic_flying() || port_options.input != NULL || !mouse_live() || !in_play()) {
        return 0;
    }
    p = (double)view_pitch + pending_pitch;
    p = p > PITCH_LIMIT ? PITCH_LIMIT : p < -PITCH_LIMIT ? -PITCH_LIMIT : p;
    *yaw = (double)turned_yaw + pending_yaw;
    *pitch = (double)turned_pitch + p - (double)view_pitch;
    return 1;
}

void port_controls_state_loaded(void) {
    int a;

    for (a = PORT_ACT_COUNT; a < action_total; a++) {
        port_controls_take_presses(a);
    }
    release_all();
    swallow_all();
    look_seen = 0;
    pages_seen = 0;
    menu_screen_seen = 0;
    mm_drop();
    controls_leave_stop();
    menu_button = 0;
    combo_last = 0;
    combo_ps1 = port_layout_ps1_buttons(pad_layout); /* (a window open in the state: whose press it was is not known) */
    left_down = 0;
    controls_synth_skip(); /* (--kbm-events: the events before the state's vblank belong to the run that saved it) */
    versus_fight_seen = 0;
    versus_was_fight = -1;
    was_in_play = -1;
    was_paused = port_program_current == 3 && st_controls_menu_open();
    paused_vblank = port_vblank_count;
    paused_by_start = 0;
    quick_steps = quick_use = 0;
    quick_menu_seen = 0;
    st_quick_items_state_loaded();
    st_controls_forget_sticks();
}

/* ---- the settings file ------------------------------------------------------------------------------- */

#define MOD_ACTION "mod." /* how the id of a mod's action begins */

static void keep_line(const char *key, const char *value) {
    size_t have = others_lines != NULL ? strlen(others_lines) : 0, more = strlen(key) + strlen(value) + sizeof " = \n";
    char *all = realloc(others_lines, have + more);

    if (all == NULL) {
        port_log("[controls] no memory to keep %s\n", key);
        return;
    }
    others_lines = all;
    snprintf(others_lines + have, more, "%s = %s\n", key, value);
}

static const char *settings_path(void) {
    const char *p = render_settings.settings_path;

    return p != NULL && strcmp(p, "none") != 0 ? p : NULL;
}

int port_controls_is_key(const char *key) {
    int a;

    if (strcmp(key, "mouse_sensitivity") == 0 || strcmp(key, "mouse_invert_y") == 0 || strcmp(key, OLD_MOUSE_LOOK_ID) == 0
        || strcmp(key, OLD_SCHEME_ID) == 0
        || strcmp(key, "version") == 0 || strcmp(key, "layout") == 0 || strcmp(key, "circle_confirms") == 0 ||
        strcmp(key, OLD_STATS_ID) == 0) {
        return 1;
    }
    for (a = 0; a < action_total; a++) {
        if (strcmp(key, port_controls_action_id(a)) == 0) {
            return 1;
        }
    }
    return strncmp(key, MOD_ACTION, strlen(MOD_ACTION)) == 0;
}

/* "key = value" of the [controls] section (value: the rest of the line, trimmed) */
static void set_key(const char *path, const char *key, const char *value) {
    int a;

    if (strcmp(key, "mouse_sensitivity") == 0) {
        port_controls_set_mouse_sensitivity(atof(value));
        return;
    }
    if (strcmp(key, "mouse_invert_y") == 0) {
        invert_y = atoi(value) != 0;
        return;
    }
    if (strcmp(key, OLD_MOUSE_LOOK_ID) == 0 || strcmp(key, OLD_SCHEME_ID) == 0) {
        return; /* (written no more) */
    }
    if (strcmp(key, "version") == 0) {
        file_version = atoi(value);
        return;
    }
    if (strcmp(key, "layout") == 0) {
        file_layout = port_layout_of(value);
        file_layout_old = file_layout == PORT_LAYOUT_MODERN && strcmp(value, port_layout_id(file_layout)) != 0;
        return;
    }
    if (strcmp(key, "circle_confirms") == 0) {
        /* (it stands before the buttons it is about: an action the file leaves out has the default of the same kind) */
        set_pad_japanese(strcmp(value, "1") == 0);
        return;
    }
    if (strcmp(key, OLD_STATS_ID) == 0) {
        /* (it showed the panels of a 4:3 picture, on F6, which few keyboards have within reach: that default is not kept) */
        if (file_version >= CONTROLS_VERSION && strcmp(value, "F6") != 0) {
            parse_binds(PORT_ACT_STATS, value);
        }
        return;
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (strcmp(key, actions[a].id) == 0) {
            if (file_version >= CONTROLS_VERSION) {
                parse_binds(a, value);
            } /* (else a section from before the actions were the game's features: the defaults, port_controls_init) */
            return;
        }
    }
    for (a = PORT_ACT_COUNT; a < action_total; a++) {
        if (strcmp(key, port_controls_action_id(a)) == 0) {
            parse_binds(a, value);
            return;
        }
    }
    if (strncmp(key, MOD_ACTION, strlen(MOD_ACTION)) == 0) {
        keep_line(key, value);
        return;
    }
    if (file_version >= CONTROLS_VERSION) {
        port_log("[controls] %s: ignoring %s = %s\n", path, key, value);
    }
}

/* the [controls] section of the file; 1 when it has one */
static int read_settings(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512];
    int in_section = 0, found = 0;

    if (f == NULL) {
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        char *p = line, *eq, *end, *hash;

        while (isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '[') {
            in_section = strncmp(p, "[controls]", 10) == 0;
            found |= in_section;
            continue;
        }
        if (!in_section || *p == '#' || *p == 0 || (eq = strchr(p, '=')) == NULL) {
            continue;
        }
        *eq = 0;
        for (end = eq; end > p && isspace((unsigned char)end[-1]);) {
            *--end = 0;
        }
        eq++;
        if ((hash = strchr(eq, '#')) != NULL) {
            *hash = 0;
        }
        while (isspace((unsigned char)*eq)) {
            eq++;
        }
        for (end = eq + strlen(eq); end > eq && isspace((unsigned char)end[-1]);) {
            *--end = 0;
        }
        if (port_controls_is_key(p)) {
            set_key(path, p, eq);
        } /* (else a general key an earlier build appended after the section: port/render/render.c reads it) */
    }
    fclose(f);
    return found;
}

void port_controls_write_section(void *file) {
    FILE *f = file;
    int a, s;

    follow_layout();
    fprintf(f, "[controls]\n"
               "# What each key and button does (docs/CONTROLS.md). Each action takes up to %d keys, mouse buttons or\n"
               "# controller buttons, comma-separated: SDL's key names (W, Up, Space, Left Ctrl, PageUp, Return, Escape,\n"
               "# F8, ...), Mouse Left, Mouse Right, Mouse Middle, Mouse X1, Mouse X2, Wheel Up, Wheel Down, Pad a, Pad b,\n"
               "# Pad x, Pad y, Pad back, Pad start, Pad leftshoulder, Pad righttrigger, Pad rightstick, ...; empty: none.\n"
               "# In menus Enter always confirms and Escape always goes back.\n"
               "# version: of this section; the keys and buttons of an older one are replaced by the defaults, once\n"
               "version = %d\n"
               "# the controller layout the controller's buttons below are for (controller_layout above)\n"
               "layout = %s\n"
               "# 1: the buttons below are Japanese Controls' (japanese_controls above): Circle confirms, Cross goes back\n"
               "circle_confirms = %d\n"
               "# mouse_sensitivity: 1.0 turns 0.15 degrees a mouse count (0.05 .. 20)\n"
               "mouse_sensitivity = %.3f\n"
               "mouse_invert_y = %d\n"
               "# what is bound now (F1 > Key Bindings > Reset to Defaults puts the defaults back)\n",
        PORT_CONTROLS_MAX_BINDS, CONTROLS_VERSION, port_layout_id(pad_layout), pad_japanese, sensitivity,
        invert_y);
    for (a = 0; a < action_total; a++) {
        int n = 0;

        fprintf(f, "%s =", port_controls_action_id(a));
        for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
            if (binds[a][s] != CODE_NONE) {
                fprintf(f, "%s %s", n++ > 0 ? "," : "", code_name(binds[a][s]));
            }
        }
        fprintf(f, "\n");
    }
    if (others_lines != NULL) {
        fputs(others_lines, f);
    }
}

int port_controls_save(void) {
    if (settings_path() == NULL) {
        return -1;
    }
    return render_settings_write_controls(); /* (the whole file, [controls] afresh, in the file's layout) */
}

/* ---- options, start ----------------------------------------------------------------------------------- */

int port_controls_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    if (*i + 1 < argc && strcmp(arg, "--kbm-events") == 0) {
        controls_synth_path(argv[++*i]);
    } else if (strcmp(arg, "--kbm-log") == 0) {
        port_controls_log = 1;
    } else if (*i + 1 < argc && strcmp(arg, "--kbm-window") == 0) {
        if (sscanf(argv[++*i], "%dx%d", &virt_w, &virt_h) != 2 || virt_w <= 0 || virt_h <= 0) {
            port_exit(1, "--kbm-window WxH");
        }
    } else if (*i + 1 < argc && strcmp(arg, "--mouse-sensitivity") == 0) {
        cl_sensitivity = atof(argv[++*i]);
    } else if (*i + 1 < argc && strcmp(arg, "--mouse-invert-y") == 0) {
        cl_invert_y = atoi(argv[++*i]) != 0;
    } else {
        return 0;
    }
    return 1;
}

const char *port_controls_usage(void) {
    return "the keyboard and mouse (docs/CONTROLS.md; the settings file's [controls] section):\n"
           "  --mouse-sensitivity S  1.0: 0.15 degrees a mouse count (0.05 .. 20)\n"
           "  --mouse-invert-y 0|1\n"
           "  --kbm-events FILE synthetic keyboard and mouse events at given vblanks, headless too (tests):\n"
           "                    <vblank> key down|up NAME, button down|up Mouse Left, motion DX DY,\n"
           "                    move X Y (the pointer in a menu), wheel up|down, focus lost|gained,\n"
           "                    pad down|up Pad a, axis leftx|lefty|rightx|righty|lefttrigger|righttrigger N\n"
           "                    (-32768 .. 32767; a trigger is a button from 12000)\n"
           "  --kbm-window WxH  the window `move` lines are in, headless (default 1280x720)\n"
           "  --kbm-log         a line per player_update_look: the view, the position, the buttons, the mouse's turn\n";
}

/* Modern's word was "modern" until 2026-12-26, with the hands on the triggers and magic on the bumpers. A file from then whose four
 * buttons are still those gets the new ones; buttons the player chose stay */
static void modern_from_triggers(void) {
    static const struct {
        int action;
        const char *was;
    } moved[] = { { PORT_ACT_RIGHT_HAND, "Pad righttrigger" }, { PORT_ACT_LEFT_HAND, "Pad lefttrigger" },
        { PORT_ACT_CAST_RIGHT, "Pad rightshoulder" }, { PORT_ACT_CAST_LEFT, "Pad leftshoulder" } };
    size_t i;
    int slot;

    for (i = 0; i < sizeof moved / sizeof moved[0]; i++) {
        const int *own = binds[moved[i].action];

        if (own[PORT_CONTROLS_KEY_BINDS] != controls_code_of(moved[i].was)) {
            return;
        }
        for (slot = PORT_CONTROLS_KEY_BINDS + 1; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
            if (own[slot] != CODE_NONE) {
                return;
            }
        }
    }
    for (i = 0; i < sizeof moved / sizeof moved[0]; i++) {
        fill_slots(moved[i].action, port_layout_binds(PORT_LAYOUT_MODERN, moved[i].action), 1);
    }
    port_log("[controls] the Modern layout: the hands on the bumpers, magic on the triggers\n");
}

void port_controls_init(void) {
    const char *path = settings_path();
    int has_section = 0;

    fill_key_slots();
    fill_pad_slots(render_settings.controller_layout);
    fill_added();
    if (path != NULL) {
        has_section = read_settings(path);
    }
    if (has_section && file_version < CONTROLS_VERSION) {
        /* a section from before the actions were the game's features: its keys are not read, the defaults stand
         * (the mouse's settings are kept) */
        port_log("[controls] %s: an older [controls] section: the new default keys and buttons\n", path);
        if (!port_options.headless && render_settings_write_controls() == 0) {
            port_log("[controls] wrote the new defaults to %s\n", path);
        }
    } else if (has_section && file_layout != pad_layout) {
        /* (the layout was changed on the command line, by a preset, or by hand in the file) */
        fill_pad_slots(render_settings.controller_layout);
    } else if (has_section && file_layout_old) {
        modern_from_triggers();
        if (!port_options.headless && render_settings_write_controls() != 0) {
            port_log("[controls] cannot write %s\n", path);
        }
    }
    follow_layout(); /* (Japanese Controls other than the file's buttons, or the defaults) */
    if (cl_sensitivity > 0.0) {
        port_controls_set_mouse_sensitivity(cl_sensitivity);
    }
    if (cl_invert_y >= 0) {
        invert_y = cl_invert_y;
    }
    /* a window's settings file (the data folder's, which the renderer writes when missing) gets the section */
    if (path != NULL && !has_section && !port_options.headless && render_settings_write_controls() == 0) {
        port_log("[controls] wrote the default controls to %s\n", path);
    }
    if (port_controls_synthetic() && controls_synth_load() != 0) {
        port_exit(1, "--kbm-events");
    }
    port_log("[controls] mouse: sensitivity %.3f, invert y %d%s\n", sensitivity, invert_y,
        port_controls_synthetic() ? "; synthetic events" : "");
}
