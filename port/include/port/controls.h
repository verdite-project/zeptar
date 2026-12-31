/*
 * PC controls (port/platform/controls.c; docs/CONTROLS.md): the keyboard and the mouse as pad 1, beside the
 * gamepads, through one binding table that settings.ini's [controls] section keeps; mouse look through the
 * decomp's input hook (KF_PORT_HOOK(player_update_look), game/st_controls.c).
 *
 * What reaches the game is only ever (1) pad 1's sixteen buttons at each vblank, as a PS1 pad's, and (2) a
 * whole number of yaw and pitch units (4096 a turn) added to viewer.view_rot at the end of
 * player_update_look. Both can be written in an --input script (`press` and `look` lines), so a run with the
 * keyboard and mouse is expressible as a replay; with neither used, nothing changes (the hook adds nothing).
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_CONTROLS_H
#define PORT_CONTROLS_H

#include "port/sticks.h" /* PortWalkKeys */

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the actions a key, mouse button or controller button can be bound to ------------------------------ */

/* The actions are the game's features, not the PS1 pad's buttons, in three contexts (port_action_context):
 * play's (the player walks: player_update_look ran in the last few vblanks and no menu is open), the menus' (menus,
 * messages, movies, the title, the pause screen: everything else), and the system's, which work in both. A key may do
 * one thing in play and another in menus. In play an action presses the button the game's own assignment gives it
 * (pad_state.buttons), or does the port's own work (the map, the quick item selector); in menus each gives the button
 * the screen on show uses for it (controls_menu.c, docs/CONTROLS.md "What each menu key does"). The settings file's
 * ids and the labels: port_controls_action_id, port_controls_action_label. */
enum {
    /* play */
    PORT_ACT_FORWARD,      /* walk forward */
    PORT_ACT_BACK,         /* walk back */
    PORT_ACT_STRAFE_LEFT,  /* step left */
    PORT_ACT_STRAFE_RIGHT, /* step right */
    PORT_ACT_TURN_LEFT,
    PORT_ACT_TURN_RIGHT,
    PORT_ACT_RUN,          /* held: run, with the Run Button on (game/st_run.c) */
    PORT_ACT_LOOK_UP,
    PORT_ACT_LOOK_DOWN,
    PORT_ACT_LOOK_CENTER,  /* level the view (L2 and R2 together) */
    PORT_ACT_MAP,          /* the automap's full map: open / close (docs/AUTOMAP.md) */
    PORT_ACT_RIGHT_HAND,   /* attack */
    PORT_ACT_LEFT_HAND,    /* the left hand: attack, the shield */
    PORT_ACT_CAST_RIGHT,   /* right hand's magic: CIRCLE, then TRIANGLE once the game has seen CIRCLE */
    PORT_ACT_CAST_LEFT,    /* left hand's magic: CIRCLE, then SQUARE */
    PORT_ACT_SWAP_RIGHT,   /* right hand <-> its reserve: CROSS, then TRIANGLE (pad_read's PAD_COMBO_SWAP_RIGHT) */
    PORT_ACT_SWAP_LEFT,    /* left hand <-> its reserve: CROSS, then SQUARE */
    PORT_ACT_INTERACT,     /* examine, take, use, talk */
    PORT_ACT_QUICK_NEXT,   /* the quick item selector (game/st_quick_items.c): the next filled slot, */
    PORT_ACT_QUICK_PREV,   /* the previous one, */
    PORT_ACT_QUICK_USE,    /* and the selected one used */
    PORT_ACT_QUICK_ITEMS,  /* the PS1's one button for magic and quick items (CIRCLE), for the layouts with its buttons */
    PORT_ACT_MENU,         /* the game's menu (SELECT) */
    PORT_ACT_PAUSE,        /* the pause screen (START), and out of it again */
    /* the system: in play and in menus */
    PORT_ACT_FAST_FORWARD, /* held: the game runs faster (platform_sdl.c, FAST_FORWARD_SPEED) */
    PORT_ACT_SAVE,         /* quick save (port/platform/keys.c, PORT_KEY_F2) */
    PORT_ACT_LOAD,         /* quick load (PORT_KEY_F4) */
    PORT_ACT_TELEPORT_NEXT, /* the next teleport point; with Shift the previous (PORT_KEY_F9) */
    PORT_ACT_TELEPORT,     /* go there (PORT_KEY_F10) */
    PORT_ACT_FULLSCREEN,   /* full screen on / off (Alt+Enter too, always) */
    PORT_ACT_RELEASE_MOUSE, /* let the mouse go / take it back (a click in the window also takes it back) */
    /* menus */
    PORT_ACT_MENU_UP,
    PORT_ACT_MENU_DOWN,
    PORT_ACT_MENU_LEFT,
    PORT_ACT_MENU_RIGHT,
    PORT_ACT_CONFIRM,
    PORT_ACT_CANCEL,       /* back, out of any menu, message, movie, the pause screen and the map */
    PORT_ACT_PAGE_PREV,    /* a screen's other page */
    PORT_ACT_PAGE_NEXT,
    PORT_ACT_SCROLL_UP,    /* a list by a page */
    PORT_ACT_SCROLL_DOWN,
    PORT_ACT_DETAILS,      /* details, the other view (TRIANGLE's uses) */
    PORT_ACT_SELECT_RANGE, /* the arrange list's range (SQUARE) */
    PORT_ACT_TIDY,         /* the arrange list's gaps closed (SELECT) */
    PORT_ACT_STATS,        /* the extended stats on an item screen: the next page of figures (docs/STATS.md) */
    /* play: the cinematic camera (cinematic.h; only with its cheat on) */
    PORT_ACT_CINEMATIC,    /* fly / land */
    PORT_ACT_HIDE_HUD,     /* the HUD out of the picture / back (cheats.h) */
    PORT_ACT_FREEZE,       /* the world held / let go */
    PORT_ACT_FLY_UP,       /* while it flies only, as are the rest up to LAND: what else their keys do then waits */
    PORT_ACT_FLY_DOWN,
    PORT_ACT_FLY_FAST,
    PORT_ACT_ZOOM_IN,
    PORT_ACT_ZOOM_OUT,
    PORT_ACT_ADD_MARK,     /* a mark of the camera path here */
    PORT_ACT_PLAY_PATH,    /* fly the path / stop */
    PORT_ACT_LAND,         /* the player put down here */
    /* versus mode's fights (VS.EXE; its menus take the menus' actions): player 1's, then player 2's, in one order.
     * A controller button of player 2's is the second controller's */
    PORT_ACT_VERSUS_1P,
    PORT_ACT_VERSUS_1P_UP = PORT_ACT_VERSUS_1P,
    PORT_ACT_VERSUS_1P_DOWN,
    PORT_ACT_VERSUS_1P_LEFT,
    PORT_ACT_VERSUS_1P_RIGHT,
    PORT_ACT_VERSUS_1P_ATTACK,
    PORT_ACT_VERSUS_1P_SPECIAL,
    PORT_ACT_VERSUS_1P_GUARD,
    PORT_ACT_VERSUS_1P_SWITCH,
    PORT_ACT_VERSUS_1P_FACE,
    PORT_ACT_VERSUS_1P_PAUSE,
    PORT_ACT_VERSUS_2P,
    PORT_ACT_VERSUS_2P_UP = PORT_ACT_VERSUS_2P,
    PORT_ACT_VERSUS_2P_DOWN,
    PORT_ACT_VERSUS_2P_LEFT,
    PORT_ACT_VERSUS_2P_RIGHT,
    PORT_ACT_VERSUS_2P_ATTACK,
    PORT_ACT_VERSUS_2P_SPECIAL,
    PORT_ACT_VERSUS_2P_GUARD,
    PORT_ACT_VERSUS_2P_SWITCH,
    PORT_ACT_VERSUS_2P_FACE,
    PORT_ACT_VERSUS_2P_PAUSE,
    PORT_ACT_COUNT
};

#define PORT_VERSUS_ACTIONS (PORT_ACT_VERSUS_2P - PORT_ACT_VERSUS_1P) /* a player's */

#define PORT_CONTROLS_MAX_BINDS 4 /* keys or buttons per action */
#define PORT_CONTROLS_KEY_BINDS 2 /* the settings file's keys go into this many slots first, a controller's buttons into
                                     the rest first (the player menu's Key Bindings shows them so) */

/* A binding is a key, a mouse button, the wheel, a controller's button or trigger ("Pad a", "Pad back",
 * "Pad leftshoulder", "Pad righttrigger": SDL's gamepad button and axis names). A controller has no buttons of its own
 * beside its bindings: what each does in play and in menus is the controller layout's (control_schemes.h), or what the
 * player bound. Fixed in menus, whatever is bound: Escape backs out, Enter confirms; and unless bound to another menu
 * action, the arrows and the d-pad move, a controller's A confirms and B backs out, Start is START. */

/* pad 1's buttons as the game may have them: while the cinematic camera flies only SELECT and START, and what was
 * held then nothing until it is let go (platform_sdl.c, last) */
unsigned int port_controls_flight_pad(unsigned int bits);

/* An action of a mod's (port/mods/mods.cpp), before port_controls_init: `id` as its settings key ("mod.<mod>.<key>": no "=",
 * "#" or line end), `binds` its default ("B, Pad y"). Its number, PORT_ACT_COUNT and on, or -1. No button of the game's; what
 * the settings file has of mods that are not here now is kept as it is. */
#define PORT_CONTROLS_MOST_ADDED 16
int port_controls_add_action(const char *id, const char *label, const char *binds);
/* How often the added action was pressed in play since the last call */
int port_controls_take_presses(int action);
/* A key or button of the action's is down, and the game has the input */
int port_controls_action_held(int action);

/* PORT_ACT_COUNT and those added */
int port_controls_action_count(void);
/* the action is the cinematic camera's (PORT_ACT_CINEMATIC ..); and it acts only while that flies, so its key may
 * also be another action's */
int port_controls_action_cinematic(int action);
int port_controls_action_flight_only(int action);
/* the action's settings key in [controls] ("forward", "right_hand", ...) and its label for a menu */
const char *port_controls_action_id(int action);
const char *port_controls_action_label(int action);
/* the action's binding `slot` (0 .. PORT_CONTROLS_MAX_BINDS-1) as its settings name ("W", "Left Ctrl",
 * "Mouse Left", "Wheel Up"); "" when the slot is empty */
const char *port_controls_binding(int action, int slot);
/* binds `name` there (NULL or "" clears the slot); a name bound elsewhere stays there too. 0, or -1 for a
 * name no key or button has */
int port_controls_set_binding(int action, int slot, const char *name);
/* every binding and the mouse settings back to the defaults (docs/CONTROLS.md): the keys
 * and the buttons of the controller layout in force (port/include/port/control_schemes.h) */
void port_controls_reset_defaults(void);
/* the first key or mouse button bound to the action, for a prompt ("E"); "" when it has none */
const char *port_controls_first_key(int action);
/* the same, or a controller button when it has only those ("Pad y") */
const char *port_controls_first_bound(int action);

/* the mouse: sensitivity (1.0 = 0.15 degrees a count, 0.05 .. 20), invert Y. The mouse always turns and looks */
double port_controls_mouse_sensitivity(void);
void port_controls_set_mouse_sensitivity(double sensitivity);
int port_controls_mouse_invert_y(void);
void port_controls_set_mouse_invert_y(int invert);

/* writes the [controls] section of the settings file afresh (the rest of the file is kept, in its layout:
 * port/render/render.c, settings_write); 0, or -1 */
int port_controls_save(void);
/* 1: key is one of the [controls] section's (an action's id, mouse_*); the settings file's other keys found in
 * [controls] are general keys */
int port_controls_is_key(const char *key);
/* the [controls] section ("[controls]" and its lines) as the controls stand into f (a FILE *) */
void port_controls_write_section(void *f);
/* rebinding: the next key, mouse button or controller button pressed is bound to (action, slot); the game sees
 * nothing of that press. Escape or F1 gives up, Delete empties the slot, and the wait ends by itself after
 * PORT_CONTROLS_LISTEN_MS. port_controls_listen_kind takes only one kind of press for the slot (PORT_LISTEN_KEYS: a
 * key, mouse button or the wheel, and a controller's B / Circle gives up; PORT_LISTEN_PAD: a controller button);
 * the other kind does nothing. port_controls_listening: 1 while waiting; port_controls_listen_left_ms: how long
 * the wait has left (0 when not waiting) */
#define PORT_CONTROLS_LISTEN_MS 5000
enum { PORT_LISTEN_ANY, PORT_LISTEN_KEYS, PORT_LISTEN_PAD };
void port_controls_listen(int action, int slot);
void port_controls_listen_kind(int action, int slot, int kind);
int port_controls_listening(void);
int port_controls_listen_left_ms(void);
/* 1: the binding's name (port_controls_binding's) is a controller button's ("Pad a") */
int port_controls_name_is_pad(const char *name);

/* (an SDL_Event) a press (key, mouse button, controller button or trigger down, not a repeat) bound to `action` */
int port_controls_event_is(const void *sdl_event, int action);
/* a key (SDL_Scancode), a controller button (SDL_GamepadButton) bound to `action`: the port's own menus take the menu
 * actions' keys beside their fixed ones */
int port_controls_key_is(int scancode, int action);
int port_controls_button_is(int button, int action);
/* an overlay (the F1 menu) is open: the mouse is let go and the game gets nothing from the keyboard and
 * mouse until it closes; what is held then is ignored until let go */
void port_controls_set_blocked(int blocked);

/* ---- the platform layer (port/platform/platform_sdl.c) ------------------------------------------------- */

/* after the render options (the settings file's path) and before platform_init */
void port_controls_init(void);
/* an SDL_Event (const SDL_Event *): 1 when the controls took it for themselves (a rebinding press, the click
 * that takes the mouse back). A controller's events: the first controller's only (platform_sdl.c) */
int port_controls_event(const void *sdl_event);
/* an event a menu of the port's took: what is let go is up again here too, and a trigger pressed meanwhile does
 * nothing until it is let go */
void port_controls_event_taken(const void *sdl_event);
/* the first controller was unplugged: none of its buttons is held */
void port_controls_pad_gone(void);
/* the left stick as the d-pad (LIBPAD's bits), out of play: as the menus' navigation gives them (a screen's two pages) */
unsigned int port_controls_stick_bits(unsigned int dpad);
/* the window (SDL_Window *) the mouse is held in; NULL headless */
void port_controls_set_window(void *sdl_window);
/* each vblank, before the events are read: --kbm-events' synthetic events due now */
void port_controls_vblank(void);
/* a picture of the F1 menu's pause (no vblank counted): --kbm-events' clock goes on through it (their vblanks are
 * the game's vblanks plus the paused pictures), so a test can work a menu that holds the game (--menu-pause-headless) */
void port_controls_paused_picture(void);
/* between vblanks (the display loop): the mouse's movement so far, for the rendered camera's lead */
void port_controls_sample_mouse(void);
/* The game's own button configuration (the options page's BUTTON entry, menu_options_run's row 5) is the port's Key
 * Bindings in normal play (docs/CONTROLS.md, "The game's BUTTON page"): `held` (pad 1's buttons this vblank) with CROSS
 * taken out while the options page's cursor is on BUTTON, and a new CROSS press there opens the F1 menu on Key
 * Bindings' controller slots instead; the game's button assignment is held at its defaults
 * (st_controls_default_buttons). Not in a replay or a comparison run (--input, --timing, --state-out): the game's
 * page as on the PlayStation */
unsigned int port_controls_button_page(unsigned int held);
/* `held` as the game may have it with a page of figures over its screen (port/include/port/stats.h, port_stats_back): the
 * press of CIRCLE or CROSS that closes the page is taken out, until it is let go. Once a vblank */
unsigned int port_controls_stats_page(unsigned int held);
int port_controls_owns_buttons(void);
/* (game side) pad_state.buttons back to pad_set_default_buttons' when they differ (an old save's, a save state's):
 * 1 when they were changed */
int st_controls_default_buttons(void);
/* the player is walking (player_update_look ran in the last few vblanks, no menu open): the game's actions are
 * play's, not the menus' */
int port_controls_in_play(void);
/* the fast forward's key or button is held, and the game has the input */
int port_controls_fast_forward(void);
/* pad 1's buttons from the keyboard, the mouse and the first controller's buttons, active high (LIBPAD's bit order) */
unsigned int port_controls_pad_buttons(void);
/* Versus mode (VS.EXE; docs/CONTROLS.md, "Versus mode"): a player's (0, 1) pad from the keyboard, the mouse and, for player
 * 1, the first controller: in a fight each player's own bindings, in the menus the menus' (all on player 1's pad, which
 * every one of its menus reads) */
unsigned int port_controls_versus_buttons(int player);
/* what a button of the second controller (SDL_GamepadButton; or trigger 0, 1), down or not, gives player 2 now */
unsigned int port_controls_versus_pad2(int button, int down);
unsigned int port_controls_versus_trigger2(int trigger, int down);
/* a rebinding waits for a button of player 2's: a press on the second controller is taken too; 1 when it was one */
int port_controls_listen_second(const void *sdl_event);
/* (port/ui) the controller button (SDL_GamepadButton) was pressed on the Load screen the game's menu opened: 1 when it is
 * the one that closes that menu, which then closes once the screen has (the caller backs out of it) */
int port_controls_leave_menu(int button);
/* --kbm-events: the keyboard and mouse are read headless too */
int port_controls_synthetic(void);
/* --kbm-events' `padlead`: the controller button's state is held (as SDL's gamepad state, ahead of its event) */
int port_controls_lead_button(int button);
/* a save state was loaded: nothing held, no movement waiting */
void port_controls_state_loaded(void);
/* --kbm-events' `axis` lines: the controller axis' position (SDL_GamepadAxis; -32768 .. 32767), 0 without one */
int port_controls_synthetic_axis(int axis);
/* options: --kbm-events FILE, --kbm-log, --kbm-window WxH, --mouse-sensitivity S, --mouse-invert-y 0|1;
 * 1 when taken */
int port_controls_parse_option(int argc, char **argv, int *i);
const char *port_controls_usage(void);

/* ---- the renderer (port/render/render.c) ---------------------------------------------------------------- */

/* the mouse lead: the mouse's whole turn so far (yaw / pitch units, 4096 a turn, counted from the start): what
 * the game has taken plus what it has not yet (the pitch held to the game's limits); 0 when the lead is off */
int port_controls_lead(double *yaw, double *pitch);
/* (a record closes) the mouse's turn the game had taken when the record's camera was captured (counted as
 * port_controls_lead counts) */
void port_controls_camera_turn(int *yaw, int *pitch);
/* (game side, game/render/st_render_world.c port_hook_world_draw) the tick's camera is captured now */
void port_controls_camera_captured(void);

/* ---- game side (game/st_controls.c) ------------------------------------------------------------------ */

/* KF_PORT_HOOK(player_update_look) (src/game/player/player_motion.c, the end of player_update_look) */
void port_hook_player_update_look(void);
/* Forward, Back, Step Left and Step Right as the keyboard and mouse hold them now (a controller's buttons on them are
 * left out); none in a replay */
PortWalkKeys port_controls_walk_keys(void);
/* KF_PORT_HOOK(player_turn_speed), (player_look_speed) in player_update_look and (player_walk_velocity) in
 * player_update_walk: the controller's analog sticks (port/include/port/sticks.h) set viewer.yaw_speed, pitch_speed
 * and walk_velocity before the game uses them; at rest they change nothing */
void port_hook_player_turn_speed(void);
void port_hook_player_look_speed(void);
void port_hook_player_walk_velocity(void);
/* (game side) a save state was loaded: what the sticks kept of the ticks before is gone */
void st_controls_forget_sticks(void);
/* KF_PORT_HOOK(menu_page_flip): a screen whose only sideways input is its two pages (L1, R1) reads them now;
 * (host) the keyboard's left and right then flip the pages */
void port_hook_menu_page_flip(void);
/* (host, from the hook) the yaw and pitch to add this tick, whole units: the --input script's `look` lines
 * when it replays, else the mouse's movement since the last tick (the remainder carried) */
void port_controls_take_look(int *yaw, int *pitch);
/* (host, from the hook) what the hook applied (pitch after the limits) and the view's yaw and signed pitch */
void port_controls_applied(int yaw, int pitch, int view_yaw, int view_pitch);
/* (game side, for the host) the game's button of a PAD_ACTION_* (0 .. 11; pad_state.buttons), the buttons
 * the game read last (pad_state.held), and whether a menu or the pause screen is open (lighting.paused 1) */
unsigned int st_controls_game_button(int pad_action);
unsigned int st_controls_game_held(void);
int st_controls_menu_open(void);
/* (game side, for the host's combination keys) pad_read's combination window is open (pad_state.combo_timer:
 * a hand, event or magic/menu button was pressed in the last combo_window vblanks, so the next such press would
 * end it), and a hand's action is under way (viewer.action_timers.word != -1: player_update_hands swaps no
 * hand then) */
int st_controls_combo_open(void);
/* the PS1's quick item strip, if it is up, is put away */
void st_controls_quick_strip_close(void);
/* (game side) closes that window: the next press starts a new one */
void st_controls_combo_close(void);
int st_controls_hands_busy(void);
/* ---- the quick item selector (game/st_quick_items.c; docs/CONTROLS.md "Quick items") ---- */
/* (host, taken by the game side at each player_update_look) the steps asked since the last (+ next, - previous), and
 * whether a use was */
int port_controls_take_quick_steps(void);
int port_controls_take_quick_use(void);
/* (host) the run key is held (game/st_run.c) */
int port_controls_run_held(void);
/* (host) the PS1's own quick items (PORT_ACT_QUICK_ITEMS) were asked for lately: CIRCLE in the game's pressed word is
 * the player's, not a menu's key pressed as a scene ended */
int port_controls_quick_menu_asked(void);
/* (game side) from player_update_look's hook; from the world picture's start and its visible set (the strip is drawn as
 * the game draws its own); a save state was loaded; the strip is in the picture being drawn */
void st_quick_items_tick(void);
void st_quick_items_frame_open(void);
void st_quick_items_frame_drawn(void);
void st_quick_items_state_loaded(void);
int st_quick_items_strip(void);
/* (game side) the buttons pressed and not yet taken by the game (pad_state.pressed | pressed_repeat) */
unsigned int st_controls_game_pressed(void);
/* (game side) the auto-repeat word the menus read their moves from, and clear once they have used one */
unsigned int st_controls_game_repeat(void);

/* ---- the mouse in menus (game/st_menu_mouse.c) ----------------------------------------------------- */

/* KF_PORT_HOOK(menu_screen, screen): the screens whose draw functions carry it (decomp branch
 * acranon/port-hooks-menu-mouse; the decomp passes these names, only the port defines them) */
enum {
    PORT_MENU_NONE,
    PORT_MENU_MAIN,          /* menu_main_draw: the pause menu */
    PORT_MENU_USE_ITEM,      /* menu_use_item_draw */
    PORT_MENU_SOUL_POD,      /* menu_attribute_points_draw: a Soul Pod's attribute points */
    PORT_MENU_AREA_INFO,     /* menu_area_info_draw: the area list (TRIANGLE), two pages */
    PORT_MENU_OPTIONS,       /* menu_options_draw */
    PORT_MENU_BUTTON_CONFIG, /* menu_button_config_draw */
    PORT_MENU_END_GAME,      /* menu_end_game_draw: END GAME's yes / no */
    PORT_MENU_GAME_OVER,     /* menu_game_over_draw: NEW GAME / LOAD GAME */
    PORT_MENU_SAVE_PROMPT,   /* menu_save_prompt_draw: the ending's save yes / no */
    PORT_MENU_EQUIP,         /* menu_equip_draw: the slot list, an item list, the magic list */
    PORT_MENU_EQUIP_INFO,    /* menu_equip_info_draw (640 wide): the slot grid, item paging, the ring magic grid */
    PORT_MENU_ARRANGE_ICONS, /* menu_arrange_icons_draw (640 wide) */
    PORT_MENU_ARRANGE_LIST,  /* menu_arrange_list_draw (640 wide) */
    PORT_MENU_CREATURE_BOOK, /* menu_creature_book_draw (640 wide): the grid, an entry's two pages */
    PORT_MENU_SHOP,          /* shop_draw: the list, the confirm */
    PORT_MENU_CARD,          /* card_screen_draw: the slot choice, the file list, the yes / no questions */
    PORT_MENU_COUNT
};

/* Japanese Controls (port/include/port/control_schemes.h), for what draws or reads a controller's buttons itself.
 * The button that always confirms and the one that always goes back in a menu, by name ("Pad a", "Pad b") */
const char *port_controls_confirm_button(void);
const char *port_controls_back_button(void);
/* what `button` (an SDL_GamepadButton) is in a menu that knows the North American buttons alone: SDL_GAMEPAD_BUTTON_SOUTH
 * for the one that confirms, _EAST for the one that goes back; any other is itself */
int port_controls_menu_button(int button);
/* 1: Circle confirms and Cross goes back */
int port_controls_circle_confirms(void);

void port_hook_menu_screen(int screen);
/* the game's menu screen on show now (PORT_MENU_*), PORT_MENU_NONE for none */
int port_controls_menu_screen(void);

enum { ST_MM_NONE, ST_MM_ENTRY, ST_MM_BUTTON, ST_MM_SLIDE };

/* what lies under the pointer on a screen, and how the game's cursor gets there */
typedef struct {
    int kind;             /* ST_MM_ENTRY: an entry the cursor can be on (target); ST_MM_BUTTON: a click presses
                           * `confirm` (a page arrow, ON / OFF); ST_MM_SLIDE: a slider, `confirm` is the step to
                           * the value under the pointer (0 there); ST_MM_NONE: nothing */
    int target;           /* the entry under the pointer (in the numbering of `cursor`), -1 none */
    int cursor;           /* the game's cursor now (the visible row of a scrolled list), -1 none */
    int scroll;           /* a scrolled list's first row shown (logs) */
    unsigned int step;    /* the button that moves the cursor one step towards target; 0 there or no way */
    unsigned int confirm; /* what a click presses once the cursor is on target (CROSS mostly; 0 nothing) */
    unsigned int wheel_up, wheel_down; /* what a wheel notch presses (0 nothing), */
    int wheel_steps;                   /* that many times (a long list's notch moves one entry) */
    unsigned int page_up, page_down;   /* the screen's own page move, when it has one (0 none): the Scroll Page keys',
                                        * and a fast spin's: */
    int page_steps;                    /* steps waiting take it as soon as they are this many (0: the wheel never) */
    int blocked;          /* the screen takes any button as data now (the button configuration waiting): the mouse
                           * presses nothing */
    /* puts the screen's cursor on `target` at once, with the cursor sound, as one move of the screen's own would
     * (game side; called through st_menu_mouse_jump, from the screen's draw). NULL: the cursor gets there by
     * `step` presses instead */
    void (*jump)(int target);
    int slide_value;      /* ST_MM_SLIDE: the value under the pointer (the options' volume, 0 .. 63) */
} StMenuMouse;

/* the screen's logical width (320, or 640 for the equip info, arrange and creature book screens); 240 high */
int st_menu_mouse_width(int screen);
/* `screen` draws its frames while it still loads: the equip info, whose pictures come one at a time */
int st_menu_mouse_loading(int screen);
/* (x, y): the pointer in the screen's coordinates */
void st_menu_mouse_query(int screen, int x, int y, StMenuMouse *q);

/* a click farther than this from every entry, button and slider backs out (CIRCLE); nearer, it presses nothing
 * (screen pixels of a 320-wide screen: twice as many across on a 640-wide one; Verdite1's MenuPointer margin) */
#define ST_MENU_MOUSE_NEAR_PX 8
/* (x, y) within that margin of something on the screen to point at */
int st_menu_mouse_near(int screen, int x, int y);

/* from KF_PORT_HOOK(menu_screen), at the start of the screen's draw (its loop has taken this loop's input): the
 * cursor onto the entry under (x, y) through its `jump`; returns 1 when it moved. st_menu_mouse_slide: the slider
 * under (x, y) to the value there (its row taken too); returns 1 when anything changed */
int st_menu_mouse_jump(int screen, int x, int y);
int st_menu_mouse_slide(int screen, int x, int y);
/* (game side) the menus' cursor blink, 0 .. 31 (MENU_SCRATCH->blink_phase): port_menu_frame holds it to the tick
 * rate while the menus run a frame a vblank */
int st_menu_blink_phase(void);
void st_menu_set_blink_phase(int phase);

/* (game side) --kbm-log: one line per player_update_look */
extern int port_controls_log;

#ifdef __cplusplus
}
#endif

#endif
