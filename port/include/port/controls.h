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

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the actions a key or mouse button can be bound to ------------------------------------------------ */

/* In play (the player walking: player_update_look ran in the last few vblanks and no menu is open) the
 * game's actions press the button the game's own assignment gives them (pad_state.buttons, the in-game
 * button configuration); out of play (menus, the pause screen, the front end) they press the PS1 button of
 * the default assignment, except that the four movement keys and the turns are the d-pad, `menu` is CIRCLE
 * (back) and the mouse's left / right buttons are CROSS / CIRCLE. */
enum {
    PORT_ACT_FORWARD,      /* walk forward (UP) */
    PORT_ACT_BACK,         /* walk back (DOWN) */
    PORT_ACT_STRAFE_LEFT,  /* step left (L1; out of play LEFT) */
    PORT_ACT_STRAFE_RIGHT, /* step right (R1; out of play RIGHT) */
    PORT_ACT_TURN_LEFT,    /* turn left (LEFT) */
    PORT_ACT_TURN_RIGHT,   /* turn right (RIGHT) */
    PORT_ACT_LOOK_UP,      /* look up (L2) */
    PORT_ACT_LOOK_DOWN,    /* look down (R2) */
    PORT_ACT_LOOK_CENTER,  /* level the view (L2 and R2 together) */
    PORT_ACT_RIGHT_HAND,   /* right hand: attack (TRIANGLE) */
    PORT_ACT_LEFT_HAND,    /* left hand (SQUARE) */
    PORT_ACT_CAST_RIGHT,   /* right hand's magic: CIRCLE, then TRIANGLE once the game has seen CIRCLE */
    PORT_ACT_CAST_LEFT,    /* left hand's magic: CIRCLE, then SQUARE */
    PORT_ACT_SWAP_RIGHT,   /* right hand <-> its reserve: CROSS, then TRIANGLE (pad_read's PAD_COMBO_SWAP_RIGHT) */
    PORT_ACT_SWAP_LEFT,    /* left hand <-> its reserve: CROSS, then SQUARE */
    PORT_ACT_INTERACT,     /* examine, take, use, talk; confirm (CROSS) */
    PORT_ACT_QUICK_ITEMS,  /* the quick items; cancel (CIRCLE) */
    PORT_ACT_MENU,         /* the menu (SELECT); out of play back (CIRCLE) */
    PORT_ACT_PAUSE,        /* pause (START) */
    PORT_ACT_PAD_L1,       /* L1 as it is (a menu's previous page) */
    PORT_ACT_PAD_R1,       /* R1 as it is (a menu's next page) */
    PORT_ACT_CANCEL,       /* CIRCLE as it is */
    PORT_ACT_RELEASE_MOUSE, /* let the mouse go / take it back (a click in the window also takes it back) */
    PORT_ACT_STATS,        /* the extended stats' panels in 4:3: show / hide (docs/STATS.md); no button of the game's */
    PORT_ACT_MAP,          /* the automap's full map: open / close (docs/AUTOMAP.md); no button of the game's */
    PORT_ACT_FAST_FORWARD, /* held: the game runs faster (platform_sdl.c, FAST_FORWARD_SPEED); no button of the game's */
    PORT_ACT_COUNT
};

#define PORT_CONTROLS_MAX_BINDS 4 /* keys or buttons per action */
#define PORT_CONTROLS_KEY_BINDS 2 /* the settings file's keys go into this many slots first, a controller's buttons into
                                     the rest first (the player menu's Key Bindings shows them so) */

/* A binding is a key, a mouse button, the wheel or a controller's button ("Pad a", "Pad back", "Pad leftshoulder":
 * SDL's gamepad button names). A controller button keeps its own PS1 button too (platform_sdl.c's gamepad map),
 * except when it is bound to an action that has none of its own (the map, fast forward, letting the mouse go): then it is
 * only that action's (port_controls_pad_reserved). */

int port_controls_action_count(void);
/* the action's settings key in [controls] ("forward", "right_hand", ...) and its label for a menu */
const char *port_controls_action_id(int action);
const char *port_controls_action_label(int action);
/* the action's binding `slot` (0 .. PORT_CONTROLS_MAX_BINDS-1) as its settings name ("W", "Left Ctrl",
 * "Mouse Left", "Wheel Up"); "" when the slot is empty */
const char *port_controls_binding(int action, int slot);
/* binds `name` there (NULL or "" clears the slot); a name bound elsewhere stays there too. 0, or -1 for a
 * name no key or button has */
int port_controls_set_binding(int action, int slot, const char *name);
/* every binding and the mouse settings back to the defaults (docs/CONTROLS.md) */
void port_controls_reset_defaults(void);

/* the mouse: sensitivity (1.0 = 0.15 degrees a count, 0.05 .. 20), invert Y, mouse look on, the rendered
 * camera leading with the mouse's movement the game has not taken yet (docs/CONTROLS.md, "Mouse look") */
double port_controls_mouse_sensitivity(void);
void port_controls_set_mouse_sensitivity(double sensitivity);
int port_controls_mouse_invert_y(void);
void port_controls_set_mouse_invert_y(int invert);
int port_controls_mouse_look(void);
void port_controls_set_mouse_look(int on);
int port_controls_mouse_lead(void);
void port_controls_set_mouse_lead(int on);
/* the mouse in the game's own menus (docs/CONTROLS.md, "Mouse in menus"; on by default): the pointer is free there,
 * hovering moves the game's cursor to the entry under it, a click confirms it, the wheel scrolls */
int port_controls_menu_mouse(void);
void port_controls_set_menu_mouse(int on);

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

/* (an SDL_Event) a press (key, mouse button or controller button down, not a repeat) bound to `action` */
int port_controls_event_is(const void *sdl_event, int action);
/* (platform_sdl.c) a controller button (SDL_GamepadButton) only an action of the port's is bound to: the game does
 * not get its own PS1 button */
int port_controls_pad_reserved(int sdl_button);

/* an overlay (the F1 menu) is open: the mouse is let go and the game gets nothing from the keyboard and
 * mouse until it closes; what is held then is ignored until let go */
void port_controls_set_blocked(int blocked);

/* ---- the platform layer (port/platform/platform_sdl.c) ------------------------------------------------- */

/* after the render options (the settings file's path) and before platform_init */
void port_controls_init(void);
/* an SDL_Event (const SDL_Event *): 1 when the controls took it for themselves (a rebinding press, the click
 * that takes the mouse back) */
int port_controls_event(const void *sdl_event);
/* the window (SDL_Window *) the mouse is held in; NULL headless */
void port_controls_set_window(void *sdl_window);
/* each vblank, before the events are read: --kbm-events' synthetic events due now */
void port_controls_vblank(void);
/* between vblanks (the display loop): the mouse's movement so far, for the rendered camera's lead */
void port_controls_sample_mouse(void);
/* the fast forward's key or button is held, and the game has the input */
int port_controls_fast_forward(void);
/* pad 1's buttons from the keyboard and mouse, active high (LIBPAD's bit order) */
unsigned int port_controls_pad_buttons(void);
/* --kbm-events: the keyboard and mouse are read headless too */
int port_controls_synthetic(void);
/* a save state was loaded: nothing held, no movement waiting */
void port_controls_state_loaded(void);
/* options: --kbm-events FILE, --kbm-log, --kbm-window WxH, --mouse-sensitivity S, --mouse-invert-y 0|1,
 * --mouse-look 0|1, --mouse-lead 0|1, --menu-mouse 0|1; 1 when taken */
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
int st_controls_hands_busy(void);
/* (game side) the quick items are open (viewer.state VIEWER_STATE_QUICK_ITEM: the hands' buttons choose) */
int st_controls_quick_items_open(void);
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

void port_hook_menu_screen(int screen);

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
    unsigned int page_up, page_down;   /* the screen's own page move, when it has one (0 none): a fast spin's */
    int page_steps;                    /* steps waiting take it as soon as they are this many */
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
