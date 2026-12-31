/*
 * Versus mode's menus with the mouse, and at a picture a vblank (docs/CONTROLS.md "Versus mode", docs/VERSUS.md "The
 * menus' speed"): compiled into VS.EXE (its symbols are prefixed prg_vs_), called from the decomp's KF_PORT_HOOK sites
 * (kf/lib/port_hook.h), each pass of a menu's loop before it reads the buttons.
 *
 * As the mouse in the game's own menus (game/st_menu_mouse.c): the pointer puts the menu's cursor on what is under it;
 * a click, pressed and let go on the same thing, confirms it; a click clear of everything, or the right button, goes
 * back; the wheel scrolls a list. The cursor and the scroll are written here, the rest is given to the loop as presses
 * of the pad, so its own code, sounds and checks run. The menus' layout is their draw functions'.
 */
#define VS_EXE
#include <kf/lib/abi.h>
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <versus/core/data.h>
#include <versus/core/pad.h>
#include <versus/menu/menu.h>
#include <versus/menu/menu_local.h>
#include <versus/cd/cd.h>
#include <versus/gfx/gfx.h>
#include <game/sound/sound.h>
#include <port/disc_release.h>
#include <port/versus.h>

#include "vs_port.h"

#define NOTHING (-1)
#define NEAR 16 /* on a 640 wide screen: a click this near something is a miss, not a click clear of everything */
#define REPEAT_FIRST 18 /* vblanks a direction is held before it repeats (the PS1's 30) and between (5) */
#define REPEAT_NEXT 4
#define BLINK_VBLANKS 3 /* a step of the cursor's blink, as at the PS1's 20 pictures a second */

typedef int (*Hit)(int x, int y); /* what is at a point of the screen: a number of the menu's own, or NOTHING */

typedef struct {
    int on; /* what is under the pointer, once it has moved there or a button was used; else NOTHING */
    int click; /* clicked, or NOTHING */
    int back; /* the right button, or a click clear of everything */
    int middle; /* the middle button on it, or NOTHING */
    int wheel;
} Mouse;

static int press_on; /* what the left button went down on; CLEAR away from everything */
#define CLEAR (-2)
static int down; /* it is down since a pass of this menu */

static int in(int x, int y, int x0, int y0, int x1, int y1) {
    return x >= x0 && x < x1 && y >= y0 && y < y1;
}

static int clear_of(Hit hit, int x, int y, int width) {
    int dx = NEAR * width / 640, i;

    for (i = 0; i < 9; i++) {
        if (hit(x + (i % 3 - 1) * dx, y + (i / 3 - 1) * (NEAR / 2)) != NOTHING) {
            return 0;
        }
    }
    return 1;
}

/* a pass of a menu: its speed, and what the mouse did */
static void pass(int width, Hit hit, Mouse *m) {
    PortVersusMouse p;
    int here, n;

    m->on = m->click = m->middle = NOTHING;
    m->back = m->wheel = 0;
    for (n = 0; n < 2; n++) {
        if (vs_pad_state.pads[n].repeat_timer > REPEAT_FIRST) {
            vs_pad_state.pads[n].repeat_timer = REPEAT_FIRST;
        } else if (vs_pad_state.pads[n].repeat_timer == 5 && vs_pad_state.pads[n].pressed_repeat != 0) {
            vs_pad_state.pads[n].repeat_timer = REPEAT_NEXT;
        }
    }
    if (!port_versus_menu(width, &p)) {
        down = 0;
        return;
    }
    here = hit(p.x, p.y);
    if (p.moved || p.pressed || p.released || p.middle) {
        m->on = here;
    }
    if (p.pressed) {
        down = 1;
        press_on = here != NOTHING ? here : clear_of(hit, p.x, p.y, width) ? CLEAR : NOTHING;
    }
    if (p.released && down) {
        down = 0;
        if (press_on == CLEAR) {
            m->back = here == NOTHING && clear_of(hit, p.x, p.y, width);
        } else if (press_on != NOTHING && press_on == here) {
            m->click = here;
        }
    }
    m->back |= p.right;
    m->middle = p.middle ? here : NOTHING;
    m->wheel = p.wheel;
}

/* the menus drawn with gfx_flip: a vblank a picture, and the blink as before */
static void quick_picture(void) {
    static int kept, since;
    VsMenuScratch *sp = VS_MENU_SCRATCH;

    if (!port_versus_menu_frame()) {
        return;
    }
    if (sp->blink_phase == (kept + 1) % 32 && vs_pad_state.vsync_count - since < BLINK_VBLANKS) {
        sp->blink_phase = kept;
        return;
    }
    kept = sp->blink_phase;
    since = vs_pad_state.vsync_count;
}

static void press(int player, u32 button) {
    PAD(player).pressed |= button;
    PAD(player).pressed_repeat |= button;
}

/* the cursor to `to`, with the menus' sound when it moves */
static void move(s16 *cursor, int to) {
    if (*cursor != to) {
        *cursor = (s16)to;
        play_cursor_sound();
    }
}

/* ---- The setup page ---------------------------------------------------------------------------------------------- */

static int setup_rows;

static int setup_hit(int x, int y) {
    int row = (y - 53) / 20;

    return in(x, y, 48, 53, 268, 53 + setup_rows * 20) ? row : NOTHING;
}

/* menu_vs_setup_draw_choice's two: 0 the left one */
static int setup_choice_hit(int x, int y) {
    return !in(x, y, 180, 114, 440, 138) ? NOTHING : x >= 310;
}

/* a notice: anywhere */
static int notice_hit(int x, int y) {
    (void)x;
    (void)y;
    return 0;
}

void vs_mouse_setup_frame(int rows) {
    VsMenuScratch *sp = VS_MENU_SCRATCH;
    int choice = sp->mode == 1 || sp->mode == 5 || sp->mode == 6;
    Mouse m;

    setup_rows = rows;
    quick_picture();
    if (vs_moves_frame(sp->mode == 0 ? PORT_VERSUS_SCREEN_SETUP : choice ? PORT_VERSUS_SCREEN_ANSWER :
                                                                          PORT_VERSUS_SCREEN_NOTICE, 640, NOTHING)) {
        return;
    }
    pass(640, sp->mode == 0 ? setup_hit : choice ? setup_choice_hit : notice_hit, &m);
    if (sp->mode == 0) {
        if (m.on != NOTHING) {
            move(&sp->main_row, m.on);
        }
        if (m.wheel != 0) {
            move(&sp->main_row, (sp->main_row + rows * 8 - (m.wheel > 0 ? 1 : -1)) % rows);
        }
    } else if (choice && m.on != NOTHING) {
        int was = sp->mode == 1 ? round_count == 3 : sp->mode == 6;

        if (was != m.on) {
            play_cursor_sound();
        }
        if (sp->mode == 1) {
            round_count = m.on ? 3 : 1;
        } else {
            sp->mode = m.on ? 6 : 5;
        }
    }
    if (m.click != NOTHING) {
        press(0, PAD_BUTTON_CROSS);
        press(1, PAD_BUTTON_CROSS);
    } else if (m.back) {
        press(0, PAD_BUTTON_CIRCLE);
    }
}

/* ---- The creatures ----------------------------------------------------------------------------------------------- */

/* 0..11 a picture of the list, TEAM + 0..2 a place of the team */
#define TEAM 100
#define ARROW_UP 200
#define ARROW_DOWN 201
#define PAGE 300 /* a creature's entry: its arrow */

static int creature_hit(int x, int y) {
    VsMenuScratch *sp = VS_MENU_SCRATCH;

    if (in(x, y, 168, 44, 616, 212)) {
        int cell = (y - 44) / 56 * 4 + (x - 168) / 112;

        return sp->scroll * 4 + cell < sp->state.creature_select.count ? cell : NOTHING;
    }
    if (in(x, y, 20, 44, 148, 212)) {
        return TEAM + (y - 44) / 56;
    }
    if (in(x, y, 352, 22, 432, 42) && sp->scroll > 0) {
        return ARROW_UP;
    }
    if (in(x, y, 352, 214, 432, 236) && sp->scroll <= sp->state.creature_select.rows - 3) {
        return ARROW_DOWN;
    }
    return NOTHING;
}

static int entry_hit(int x, int y) {
    if (port_disc_release()->language == PORT_LANGUAGE_JAPANESE) {
        return NOTHING; /* (one page: vs_release.c) */
    }
    return menu_second_page_shown ? in(x, y, 296, 104, 340, 134) ? PAGE : NOTHING :
                                    in(x, y, 600, 104, 640, 134) ? PAGE : NOTHING;
}

/* `rows` down (up: less than 0), at most what the screen shows: the loop loads the pictures that come in */
static void creature_scroll(VsMenuScratch *sp, int rows) {
    int last = sp->state.creature_select.rows - 2;
    int to = sp->scroll + (rows > 3 ? 3 : rows < -3 ? -3 : rows);

    last = last < 0 ? 0 : last;
    to = to > last ? last : to < 0 ? 0 : to;
    move(&sp->scroll, to);
    while (sp->cursor > 0 && sp->scroll * 4 + sp->cursor >= sp->state.creature_select.count) {
        sp->cursor--;
    }
}

/* the creature the cursor is on, NOTHING for none */
static int creature_at(const VsMenuScratch *sp, const s32 *team) {
    int at = sp->scroll * 4 + sp->cursor;

    if (sp->cursor < 0) {
        return team[~sp->cursor];
    }
    return at < sp->state.creature_select.count && sp->state.creature_select.kinds[at] != 0xff ?
            sp->state.creature_select.kinds[at] : NOTHING;
}

void port_hook_vs_creature_frame(int player, int holding) {
    static int left; /* rows the wheel has still to go */
    static int place; /* a creature was clicked in the list: it stays where the game puts it in the team */
    static int cell; /* its picture */
    static int carry; /* the team's place the one held goes to, NOTHING for none; put down there */
    static int put;
    VsMenuScratch *sp = VS_MENU_SCRATCH;
    const s32 *team = lineups[player].slot;
    Mouse m;

    quick_picture();
    if (vs_moves_frame(sp->mode != 1 ? PORT_VERSUS_SCREEN_ENTRY : holding ? PORT_VERSUS_SCREEN_HOLDING :
                                                                           PORT_VERSUS_SCREEN_CREATURES,
                640, creature_at(sp, team))) {
        return;
    }
    if (sp->mode != 1) {
        pass(640, entry_hit, &m);
        if (m.click == PAGE || m.wheel != 0) {
            int second = m.click == PAGE ? !menu_second_page_shown : m.wheel < 0;

            if (second != menu_second_page_shown) {
                play_cursor_sound();
                press(player, second ? PAD_BUTTON_R1 : PAD_BUTTON_L1);
            }
        } else if (m.back) {
            press(player, PAD_BUTTON_CIRCLE);
        }
        left = place = 0;
        return;
    }
    pass(640, creature_hit, &m);
    if (place) {
        /* the game holds a creature it has just taken into the team, to be moved: put it down */
        if (place == 1 && holding) {
            press(player, PAD_BUTTON_CROSS);
            place = 2;
            return;
        }
        if (place == 2) {
            sp->cursor = (s16)cell;
        }
        place = 0;
    }
    if (m.wheel != 0) {
        left = (left > 0) == (m.wheel < 0) ? left - m.wheel : -m.wheel;
    }
    if (left != 0) {
        int step = left > 3 ? 3 : left < -3 ? -3 : left, was = sp->scroll;

        creature_scroll(sp, step);
        left = sp->scroll == was ? 0 : left - step;
    } else if (m.click == ARROW_UP || m.click == ARROW_DOWN) {
        creature_scroll(sp, m.click == ARROW_UP ? -1 : 1);
        return;
    }
    if (holding) {
        int at = ~sp->cursor;

        if (m.on >= TEAM && m.on < TEAM + 3) {
            carry = m.on - TEAM;
        }
        put |= m.click != NOTHING || (m.back && !(PAD(player).pressed & PAD_BUTTON_CIRCLE) && press_on == CLEAR);
        if (m.back && !put) {
            press(player, PAD_BUTTON_CIRCLE); /* (out of the team) */
        } else if (carry != NOTHING && carry < at) {
            press(player, PAD_BUTTON_UP);
        } else if (carry != NOTHING && carry > at && team[at + 1] != -1) {
            press(player, PAD_BUTTON_DOWN);
        } else if (put) {
            press(player, PAD_BUTTON_CROSS);
        }
        return;
    }
    carry = NOTHING;
    put = 0;
    if (m.on >= TEAM && m.on < TEAM + 3) {
        move(&sp->cursor, ~(m.on - TEAM));
    } else if (m.on >= 0 && m.on < 12) {
        move(&sp->cursor, m.on);
    }
    if (m.click != NOTHING) {
        press(player, PAD_BUTTON_CROSS);
        place = m.click < 12;
        cell = m.click;
    } else if (m.middle != NOTHING && m.middle < ARROW_UP) {
        press(player, PAD_BUTTON_TRIANGLE);
    } else if (m.back) {
        press(player, PAD_BUTTON_CIRCLE);
    }
}

/* ---- The items --------------------------------------------------------------------------------------------------- */

#define ITEM_ROWS 11
#define ITEM_TOP (VS_MENU_SCRATCH->state.menu.half[0])
#define ITEM_COUNT (VS_MENU_SCRATCH->state.menu.half[1])

static int item_hit(int x, int y) {
    int row = (y - 35) / 16;

    if (in(x, y, 30, 35, 320, 35 + ITEM_ROWS * 16)) {
        return ITEM_TOP + row < ITEM_COUNT ? row : NOTHING;
    }
    if (in(x, y, 10, 14, 48, 33) && ITEM_TOP > 0) {
        return ARROW_UP;
    }
    if (in(x, y, 10, 213, 48, 232) && ITEM_TOP < ITEM_COUNT - ITEM_ROWS) {
        return ARROW_DOWN;
    }
    return NOTHING;
}

/* menu_draw_button_prompt's panel */
static int prompt_hit(int x, int y) {
    return in(x, y, 168, 144, 487, 188) ? 0 : NOTHING;
}

void port_hook_vs_item_frame(int player) {
    VsMenuScratch *sp = VS_MENU_SCRATCH;
    int asks = (sp->mode & 0x8000) != 0;
    Mouse m;

    quick_picture();
    vs_moves_frame(asks ? PORT_VERSUS_SCREEN_ANSWER : PORT_VERSUS_SCREEN_ITEMS, 640, NOTHING);
    pass(640, asks ? prompt_hit : item_hit, &m);
    if (!asks) {
        int rows = m.click == ARROW_UP ? -1 : m.click == ARROW_DOWN ? 1 : -m.wheel;

        if (rows != 0) {
            int last = ITEM_COUNT > ITEM_ROWS ? ITEM_COUNT - ITEM_ROWS : 0, to = ITEM_TOP + rows;

            to = to < 0 ? 0 : to > last ? last : to;
            if (to != ITEM_TOP) {
                ITEM_TOP = to;
                play_cursor_sound();
            }
        }
        if (m.on >= 0 && m.on < ITEM_ROWS) {
            move(&sp->cursor, m.on);
        }
        if (m.click >= ITEM_ROWS) {
            return; /* (an arrow) */
        }
    }
    if (m.click != NOTHING) {
        press(player, PAD_BUTTON_CROSS);
    } else if (m.back) {
        press(player, PAD_BUTTON_CIRCLE);
    }
}

void port_hook_vs_item_picture(void) {
    int n;

    for (n = 0; port_versus_instant() && (s16)cd_queue_busy() != 0 && n < 500; n++) {
        port_cd_deliver_due();
    }
}

/* ---- LOAD or SAVE, and the pause menu ---------------------------------------------------------------------------- */

/* card_draw_port_choice's two outlines */
static int card_port_hit(int x, int y) {
    return in(x, y, 108, 138, 216, 161) ? 0 : in(x, y, 108, 161, 216, 185) ? 1 : NOTHING;
}

void port_hook_vs_card_port_frame(int port) {
    VsMenuScratch *sp = VS_MENU_SCRATCH;
    Mouse m;

    quick_picture();
    vs_moves_frame(PORT_VERSUS_SCREEN_ANSWER, 320, NOTHING);
    pass(320, card_port_hit, &m);
    if (m.on != NOTHING && (sp->mode == 2) != (m.on == 0)) {
        sp->mode = m.on == 0 ? 2 : 512;
        play_cursor_sound();
    }
    if (m.click != NOTHING) {
        press(port, PAD_BUTTON_CROSS);
    } else if (m.back) {
        press(port, PAD_BUTTON_CIRCLE);
    }
}

#define PHASE_PAUSE 2 /* round_phase (src/versus/core/main.c) */

/* hud_draw_banner's kinds 17 and 18; in the pause menu vs_pause.c's lines */
static int choice_hit(int x, int y) {
    if (round_phase == PHASE_PAUSE) {
        return in(x, y, 100, 0, 220, 240) ? vs_pause_row(y) : NOTHING;
    }
    return in(x, y, 104, 128, 216, 150) ? 0 : in(x, y, 104, 150, 216, 172) ? 1 : NOTHING;
}

void port_hook_vs_choice_frame(int *choice) {
    int paused = round_phase == PHASE_PAUSE;
    Mouse m;

    if (vs_moves_frame(paused ? PORT_VERSUS_SCREEN_PAUSE : PORT_VERSUS_SCREEN_QUESTION, 320, NOTHING)) {
        return;
    }
    pass(320, choice_hit, &m);
    if (m.click != NOTHING) {
        press(0, PAD_BUTTON_CROSS);
    } else if (m.back) {
        press(0, PAD_BUTTON_START); /* (the fight goes on; the match end's question has no way back) */
    }
    if (paused) {
        if (vs_pause_frame(choice, m.on, m.wheel < 0 ? 1 : m.wheel > 0 ? -1 : 0)) {
            press(0, PAD_BUTTON_TRIANGLE);
            vs_moves_frame(PORT_VERSUS_SCREEN_PAUSE, 320, NOTHING);
        }
        return;
    }
    if (m.on != NOTHING) {
        *choice = m.on;
    }
    if (m.wheel != 0) {
        *choice = m.wheel < 0;
    }
}
