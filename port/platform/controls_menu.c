/*
 * What the menu actions press (port/include/port/controls.h, docs/CONTROLS.md "What each menu key does"): the game's
 * screens use the PS1 pad's other buttons each in their own way (a page is L1 / R1 on one, R1 / R2 on the next, LEFT /
 * RIGHT on a third), so an action gives the button that does it on the screen on show. Read off the screens' loops
 * (decomp src/game/menu, src/game/save); the page moves come from st_menu_mouse_query, which knows the side of the
 * arrange screens the cursor is on.
 */
#include <string.h>

#include <port/controls.h>
#include <port/host.h>

#include "controls_int.h"

int controls_fixed_menu_action(int code) {
    switch (code < CODE_PAD ? code : CODE_PAD + port_controls_menu_button(code - CODE_PAD)) {
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case CODE_MOUSE + SDL_BUTTON_LEFT:
    case CODE_PAD + SDL_GAMEPAD_BUTTON_SOUTH:
        return PORT_ACT_CONFIRM;
    case SDL_SCANCODE_ESCAPE:
    case CODE_MOUSE + SDL_BUTTON_RIGHT:
    case CODE_PAD + SDL_GAMEPAD_BUTTON_EAST:
        return PORT_ACT_CANCEL;
    case SDL_SCANCODE_UP:
    case CODE_PAD + SDL_GAMEPAD_BUTTON_DPAD_UP:
        return PORT_ACT_MENU_UP;
    case SDL_SCANCODE_DOWN:
    case CODE_PAD + SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return PORT_ACT_MENU_DOWN;
    case SDL_SCANCODE_LEFT:
    case CODE_PAD + SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return PORT_ACT_MENU_LEFT;
    case SDL_SCANCODE_RIGHT:
    case CODE_PAD + SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return PORT_ACT_MENU_RIGHT;
    default:
        return -1;
    }
}

int controls_fixed_always(int code) {
    return code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_KP_ENTER || code == SDL_SCANCODE_ESCAPE ||
           code == CODE_MOUSE + SDL_BUTTON_LEFT || code == CODE_MOUSE + SDL_BUTTON_RIGHT;
}

unsigned int controls_flip_bits(unsigned int bits) {
    return (bits & ~(unsigned int)(PAD_LEFT | PAD_RIGHT)) | ((bits & PAD_LEFT) ? PAD_L1 : 0) |
           ((bits & PAD_RIGHT) ? PAD_R1 : 0);
}

unsigned int controls_menu_ps1_bits(int action, int pause) {
    switch (action) {
    case PORT_ACT_MENU_UP: return PAD_UP;
    case PORT_ACT_MENU_DOWN: return PAD_DOWN;
    case PORT_ACT_MENU_LEFT: return PAD_LEFT;
    case PORT_ACT_MENU_RIGHT: return PAD_RIGHT;
    case PORT_ACT_CONFIRM: return PAD_CROSS | (pause ? PAD_START : 0);
    case PORT_ACT_CANCEL: return PAD_CIRCLE | (pause ? PAD_START : 0);
    case PORT_ACT_PAGE_PREV: return PAD_L1;
    case PORT_ACT_PAGE_NEXT: return PAD_R1;
    case PORT_ACT_SCROLL_UP: return PAD_L2;
    case PORT_ACT_SCROLL_DOWN: return PAD_R2;
    case PORT_ACT_DETAILS: return PAD_TRIANGLE;
    case PORT_ACT_SELECT_RANGE: return PAD_SQUARE;
    case PORT_ACT_TIDY: return PAD_SELECT;
    default: return 0;
    }
}

unsigned int controls_menu_bits(int action, int screen, int pause, int flips) {
    StMenuMouse q;

    switch (action) {
    case PORT_ACT_MENU_LEFT:
    case PORT_ACT_MENU_RIGHT: {
        unsigned int bits = controls_menu_ps1_bits(action, 0);

        return flips ? controls_flip_bits(bits) : bits;
    }
    case PORT_ACT_MENU_UP:
    case PORT_ACT_MENU_DOWN:
    case PORT_ACT_CONFIRM:
    case PORT_ACT_CANCEL:
        return controls_menu_ps1_bits(action, pause);
    default:
        break;
    }
    /* the rest is a menu screen's: pressed in a scene of play's it would be read as play goes on (SELECT opens the
     * menu, TRIANGLE attacks) */
    if (screen == PORT_MENU_NONE) {
        return 0;
    }
    switch (action) {
    case PORT_ACT_PAGE_PREV:
    case PORT_ACT_PAGE_NEXT:
    case PORT_ACT_SCROLL_UP:
    case PORT_ACT_SCROLL_DOWN: {
        int up = action == PORT_ACT_PAGE_PREV || action == PORT_ACT_SCROLL_UP;
        unsigned int page;

        memset(&q, 0, sizeof q);
        st_menu_mouse_query(screen, -10000, -10000, &q);
        page = up ? q.page_up : q.page_down; /* (a list: both keys move it by a page) */
        if (page == 0 && (action == PORT_ACT_PAGE_PREV || action == PORT_ACT_PAGE_NEXT)) {
            /* a screen of two pages, and the main menu, where R1 held as ARRANGE ITEMS is chosen shows icons */
            page = up ? PAD_L1 : PAD_R1;
        }
        return page;
    }
    case PORT_ACT_DETAILS:
        return PAD_TRIANGLE;
    case PORT_ACT_SELECT_RANGE:
        return screen == PORT_MENU_ARRANGE_LIST || screen == PORT_MENU_ARRANGE_ICONS ||
                       screen == PORT_MENU_CREATURE_BOOK
                   ? PAD_SQUARE
                   : 0;
    case PORT_ACT_TIDY:
        return screen == PORT_MENU_ARRANGE_LIST ? PAD_SELECT : 0;
    default:
        return 0;
    }
}

/* ---- out of the menu with one press ---- */

#define LEAVE_HOLD_MAX 20    /* a press lasts until the screen has used it, at most this long (the auto-repeat is at 30) */
#define LEAVE_SAME_SCREEN 4  /* Backs on one screen (a range, the details view, the list); then it refuses Back */
#define LEAVE_WAIT_MAX 600   /* for the next screen to be drawn (a page's loads) */

enum { LEAVE_NONE, LEAVE_WAIT, LEAVE_PRESS, LEAVE_RELEASE };
static int leave_stage, leave_port_screen, leave_seen, leave_screen, leave_backs;
static unsigned int leave_since;
static unsigned int leave_drawn; /* the screen to press Back on is drawn after this vblank */

void controls_leave_start(int port_screen) {
    if (leave_stage == LEAVE_NONE) {
        leave_stage = LEAVE_WAIT;
        leave_port_screen = port_screen;
        leave_screen = PORT_MENU_NONE;
        leave_backs = 0;
        leave_since = port_vblank_count;
        leave_drawn = port_screen ? port_vblank_count : port_vblank_count - LEAVE_HOLD_MAX;
        if (port_controls_log) {
            port_log("[controls] vblank %u leaving the menu\n", port_vblank_count);
        }
    }
}

void controls_leave_stop(void) {
    leave_stage = LEAVE_NONE;
}

void controls_leave_held(void) {
    if (leave_port_screen) {
        leave_since = leave_drawn = port_vblank_count;
    } else {
        leave_stage = LEAVE_NONE; /* (F1 in the middle of it) */
    }
}

int controls_leaving(void) {
    return leave_stage != LEAVE_NONE;
}

/* the game's own screens whose Back is not a way back to play, or that take any button as an answer */
static int leave_refused(int screen) {
    StMenuMouse q;

    if (screen == PORT_MENU_CARD || screen == PORT_MENU_GAME_OVER || screen == PORT_MENU_SAVE_PROMPT ||
            screen == PORT_MENU_SHOP) {
        return 1;
    }
    memset(&q, 0, sizeof q);
    st_menu_mouse_query(screen, -10000, -10000, &q);
    return q.blocked; /* (the button configuration waits for a button) */
}

unsigned int controls_leave_bits(int open, int screen, unsigned int drawn, int other) {
    unsigned int t = port_vblank_count - leave_since;

    if (leave_stage == LEAVE_NONE) {
        return 0;
    }
    if (!open || other || t > LEAVE_WAIT_MAX) {
        leave_stage = LEAVE_NONE;
        return 0;
    }
    if (leave_stage == LEAVE_WAIT) {
        /* not before the last Back was used, so that no page gets two */
        if (screen == PORT_MENU_NONE || (int)(drawn - leave_drawn) <= 0 || (st_controls_game_pressed() & PAD_CIRCLE)) {
            return 0;
        }
        leave_backs = screen == leave_screen ? leave_backs + 1 : 1;
        leave_screen = screen;
        if (leave_backs > LEAVE_SAME_SCREEN || leave_refused(screen)) {
            port_log("[controls] the menu stays open: its screen does not take Back\n");
            leave_stage = LEAVE_NONE;
            return 0;
        }
        leave_stage = LEAVE_PRESS;
        leave_port_screen = leave_seen = 0;
        leave_since = port_vblank_count;
        return PAD_CIRCLE;
    }
    if (leave_stage == LEAVE_PRESS) {
        leave_seen |= (st_controls_game_held() & PAD_CIRCLE) != 0;
        if (t < LEAVE_HOLD_MAX && (!leave_seen || (st_controls_game_pressed() & PAD_CIRCLE))) {
            return PAD_CIRCLE;
        }
        leave_stage = LEAVE_RELEASE;
        return 0;
    }
    if ((st_controls_game_held() & PAD_CIRCLE) == 0) {
        leave_stage = LEAVE_WAIT;
        leave_drawn = port_vblank_count;
    }
    return 0;
}
