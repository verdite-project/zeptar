/*
 * The PC controls' game side (port/include/port/controls.h; docs/CONTROLS.md): mouse look through the decomp's
 * input hook, and what the host's binding table reads of the game (its button assignment, the buttons it read,
 * whether a menu is open).
 *
 * KF_PORT_HOOK(player_update_look) sits at the end of player_update_look (src/game/player/player_motion.c),
 * after the pad's turning and the pitch limits: the yaw and pitch the host gives are added to the view there,
 * the pitch held to the same limits (3396 .. 700, signed -700 .. 700). The view is the game's own state
 * (viewer.view_rot), so the turn is in the next tick's camera, the hands' aim, saves and save states, as a
 * pad's turn would be. With no mouse movement (and no `look` line in an --input script) the hook adds
 * nothing and writes nothing: the game runs exactly as without it.
 *
 * The controller's analog sticks (port/include/port/sticks.h) come in earlier, by the hooks player_turn_speed,
 * player_look_speed and player_walk_velocity: the speed the game's buttons made is there, not used yet, and a pushed
 * stick replaces it by its share of the game's own top speed. At rest they write back what they read.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/input/pad.h>
#include <game/input/pad_buttons.h>
#include <game/player/equip_slots.h>
#include <game/world/lighting.h>
#include <port/cinematic.h>
#include <port/controls.h>
#include <port/duel_test.h>
#include <port/gameplay.h>
#include <port/host.h>
#include <port/platform.h>
#include <port/sticks.h>
#include "st_tracking.h"

int port_controls_log;

static PortViewTurner view_turner;

PortViewTurner st_view_turner(void) {
    return view_turner;
}

void st_view_turned(PortViewTurner turner) {
    view_turner = turner;
}

/* --kbm-log: the hands and their reserves as last logged */
static unsigned short logged_hands[4] = { 0xfffe, 0xfffe, 0xfffe, 0xfffe };
static int logged_busy, logged_mp; /* a hand attacks or guards; the magic points (a cast takes some) */

/* the view's pitch as a signed angle: 0 level, + down, - up */
static int signed_pitch(int vx) {
    return ((vx + 2048) & 0xfff) - 2048;
}

void port_hook_player_update_look(void) {
    int yaw = 0, pitch = 0;

    if (!st_cinematic_tick()) { /* (flying, the look is the cinematic camera's and the player's view stays) */
        port_controls_take_look(&yaw, &pitch);
    }
    if (yaw != 0) {
        viewer.view_rot.vy = (viewer.view_rot.vy + yaw) & 0xfff;
        view_turner = PORT_VIEW_BY_MOUSE;
    }
    if (pitch != 0) {
        int before = signed_pitch(viewer.view_rot.vx), after = before + pitch;

        /* player_update_look's limits: angle_signed_greater(vx, 700) and (3396, vx) */
        if (after > 700) {
            after = 700;
        } else if (after < -700) {
            after = -700;
        }
        pitch = after - before;
        if (pitch != 0) {
            viewer.view_rot.vx = after & 0xfff;
        }
    }
    st_duel_look(); /* --duel-test's player (game/st_duel_test.c); none: nothing */
    st_quick_items_tick();
    st_run_tick();
    port_controls_applied(yaw, pitch, viewer.view_rot.vy & 0xfff, signed_pitch(viewer.view_rot.vx));
    if (port_controls_log) {
        port_log("[kbm] vblank %u look yaw %d pitch %d pos %d %d %d held %04x mouse %d %d\n", port_vblank_count,
            viewer.view_rot.vy & 0xfff, signed_pitch(viewer.view_rot.vx), (int)viewer.position.vx,
            (int)viewer.position.vy, (int)viewer.position.vz, pad_state.held & 0xffff, yaw, pitch);
        if (viewer.equipment[EQUIP_SLOT_RIGHT_HAND] != logged_hands[0] ||
                viewer.equipment[EQUIP_SLOT_RIGHT_RESERVE] != logged_hands[1] ||
                viewer.equipment[EQUIP_SLOT_LEFT_HAND] != logged_hands[2] ||
                viewer.equipment[EQUIP_SLOT_LEFT_RESERVE] != logged_hands[3]) {
            logged_hands[0] = viewer.equipment[EQUIP_SLOT_RIGHT_HAND];
            logged_hands[1] = viewer.equipment[EQUIP_SLOT_RIGHT_RESERVE];
            logged_hands[2] = viewer.equipment[EQUIP_SLOT_LEFT_HAND];
            logged_hands[3] = viewer.equipment[EQUIP_SLOT_LEFT_RESERVE];
            port_log("[kbm] vblank %u hands right %d reserve %d left %d reserve %d\n", port_vblank_count,
                logged_hands[0], logged_hands[1], logged_hands[2], logged_hands[3]);
        }
        if (st_controls_hands_busy() != logged_busy || viewer.mp != logged_mp) {
            logged_busy = st_controls_hands_busy();
            logged_mp = viewer.mp;
            port_log("[kbm] vblank %u hands %s mp %d\n", port_vblank_count, logged_busy ? "busy" : "free", (int)viewer.mp);
        }
    }
}

/* ---- the analog sticks ---- */

#define PITCH_SPEED_MAX 32 /* player_update_look's: a held L2 or R2 gets this fast, by this much a tick */
#define PITCH_ACCEL 3

static PortStickAxis stick_turn, stick_look;

void st_controls_forget_sticks(void) {
    static const PortStickAxis none;

    stick_turn = stick_look = none;
}

static int action_held(int one, int other) {
    return (pad_state.held & (pad_state.buttons[one] | pad_state.buttons[other])) != 0;
}

void port_hook_player_turn_speed(void) {
    PortSticks sticks = platform_pad_sticks();
    PortStickOptions options = port_stick_options();
    unsigned int dpad = platform_stick_dpad_lately();
    PortViewSpeed now;

    now.speed = viewer.yaw_speed;
    now.limit = viewer.yaw_speed_max;
    now.accel = viewer.yaw_speed_max >> 2;
    now.button_held = action_held(PAD_ACTION_TURN_LEFT, PAD_ACTION_TURN_RIGHT);
    if (options.layout == PORT_STICKS_TWIN && now.button_held && (dpad & (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT))) {
        /* the left stick pushed sideways since before play started (a door, a message): the d-pad then, a step now */
        now.speed = now.button_held = 0;
    }
    if (port_stick_walks_ahead(&sticks, &options) && !action_held(PAD_ACTION_FORWARD, PAD_ACTION_BACK)) {
        now.limit = now.limit * 4 / 5; /* (player_update: walking turns at 32, standing at 40) */
    }
    viewer.yaw_speed = (s16)port_stick_turn(&stick_turn, &sticks, &options, now);
    if (viewer.yaw_speed != 0) {
        view_turner = stick_turn.driven && options.layout == PORT_STICKS_TWIN ? PORT_VIEW_BY_STICK : PORT_VIEW_BY_BUTTONS;
    }
}

void port_hook_player_look_speed(void) {
    PortSticks sticks = platform_pad_sticks();
    PortStickOptions options = port_stick_options();
    PortViewSpeed now;

    now.speed = viewer.pitch_speed;
    now.limit = PITCH_SPEED_MAX;
    now.accel = PITCH_ACCEL;
    now.button_held = action_held(PAD_ACTION_LOOK_UP, PAD_ACTION_LOOK_DOWN);
    viewer.pitch_speed = (s16)port_stick_look(&stick_look, &sticks, &options, now);
}

/* Instant WASD: the walk keys the game itself reads as held (not one that waits to be let go: a menu's, a flight's) */
static PortWalkKeys instant_walk_keys(void) {
    static const PortWalkKeys none;
    PortWalkKeys keys;

    if (!port_instant_wasd()) {
        return none;
    }
    keys = port_controls_walk_keys();
    if (!action_held(PAD_ACTION_FORWARD, PAD_ACTION_BACK)) {
        keys.ahead = 0;
    }
    if (!action_held(PAD_ACTION_MOVE_LEFT, PAD_ACTION_MOVE_RIGHT)) {
        keys.right = 0;
    }
    return keys;
}

void port_hook_player_walk_velocity(void) {
    PortSticks sticks = platform_pad_sticks();
    PortStickOptions options = port_stick_options();
    PortWalk walk;

    walk.right = viewer.walk_velocity.vx;
    walk.ahead = viewer.walk_velocity.vz;
    walk = port_stick_walk(&sticks, &options, walk, viewer.walk_speed_max);
    walk = port_keys_walk(instant_walk_keys(), walk, viewer.walk_speed_max);
    viewer.walk_velocity.vx = walk.right;
    viewer.walk_velocity.vz = walk.ahead;
    st_duel_walk();
}

unsigned int st_controls_game_button(int pad_action) {
    return pad_action >= 0 && pad_action < 12 ? pad_state.buttons[pad_action] : 0;
}

int st_controls_default_buttons(void) {
    static const u16 defaults[12] = {
        PAD_BUTTON_UP, PAD_BUTTON_DOWN, PAD_BUTTON_LEFT, PAD_BUTTON_RIGHT, PAD_BUTTON_L1, PAD_BUTTON_R1,
        PAD_BUTTON_L2, PAD_BUTTON_R2, PAD_BUTTON_TRIANGLE, PAD_BUTTON_SQUARE, PAD_BUTTON_CROSS, PAD_BUTTON_CIRCLE,
    };
    int i, set = 0;

    for (i = 0; i < 12; i++) {
        set |= pad_state.buttons[i];
    }
    for (i = 0; set != 0 && i < 12; i++) { /* (all 0: not set up yet, the game's own start sets the defaults) */
        if (pad_state.buttons[i] != defaults[i]) {
            pad_set_default_buttons();
            pad_update_action_mask();
            return 1;
        }
    }
    return 0;
}

unsigned int st_controls_game_held(void) {
    return pad_state.held;
}

int st_controls_menu_open(void) {
    return lighting.paused == 1;
}

int st_controls_combo_open(void) {
    return pad_state.combo_timer != 0;
}

void st_controls_quick_strip_close(void) {
    if (viewer.state == VIEWER_STATE_QUICK_ITEM) {
        viewer.state = VIEWER_STATE_NORMAL; /* (as the magic/menu button closes it, player_update) */
    }
}

void st_controls_combo_close(void) {
    pad_state.combo_timer = 0;
    pad_state.combo_first = 0;
}

int st_controls_hands_busy(void) {
    return viewer.action_timers.word != -1;
}
