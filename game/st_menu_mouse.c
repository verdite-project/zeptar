/*
 * The mouse in the game's own menus, game side (port/include/port/controls.h; docs/CONTROLS.md, "Mouse in
 * menus"): for the screen KF_PORT_HOOK(menu_screen) marked as drawn, what lies under the pointer and how the
 * game's own cursor gets there.
 *
 * Everything here only reads the game. The host (port/platform/controls.c) presses the d-pad step this file
 * names, one press at a time, until the game's cursor is on the entry under the pointer, and CROSS on a click
 * once it is. So the game moves its cursor itself (its sounds, its icon loads, its scroll), exactly as for a
 * pad, and an --input replay of the presses would do the same.
 *
 * The entries' rectangles are the draw functions' (decomp src/game/menu/*_draw.c, src/game/save/
 * card_screen_draw.c), in the screen's own coordinates: 320x240, or 640x240 for the equip info, arrange and
 * creature book screens (gfx_setup_640x240). The cursor variables and the steps are the run loops'.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <game/core/data.h>
#include <game/input/pad_buttons.h>
#include <game/menu/menu.h>
#include <game/menu/equip.h>
#include <game/menu/arrange_list.h>
#include <game/player/player_ids.h>
#include <port/controls.h>

#define UP PAD_BUTTON_UP
#define DOWN PAD_BUTTON_DOWN
#define LEFT PAD_BUTTON_LEFT
#define RIGHT PAD_BUTTON_RIGHT
#define CROSS PAD_BUTTON_CROSS
#define L1 PAD_BUTTON_L1
#define R1 PAD_BUTTON_R1
#define L2 PAD_BUTTON_L2
#define R2 PAD_BUTTON_R2

/* a wheel notch in a long list moves this many entries */
#define LIST_WHEEL_STEPS 3

static int in(int x, int y, int x0, int y0, int x1, int y1) {
    return x >= x0 && x < x1 && y >= y0 && y < y1;
}

static unsigned int vstep(int from, int to) {
    return to < from ? UP : to > from ? DOWN : 0;
}

/* an entry: the cursor goes to `target`, a click then presses `confirm` */
static void entry(StMenuMouse *q, int target, unsigned int confirm) {
    q->kind = ST_MM_ENTRY;
    q->target = target;
    q->confirm = confirm;
}

/* a button on the screen (a page arrow, ON / OFF): a click presses `bits` */
static void button(StMenuMouse *q, unsigned int bits) {
    q->kind = ST_MM_BUTTON;
    q->confirm = bits;
}

/* a grid's step by its own moves: the first move of a shortest way from `from` to `to` (breadth first over
 * the moves `next(state, button)`, states 0 .. n-1); 0 when there or unreachable */
typedef int (*NextFn)(int state, unsigned int button);

static unsigned int grid_step(int n, int from, int to, NextFn next) {
    static const unsigned int dirs[4] = { UP, DOWN, LEFT, RIGHT };
    signed char first[64];
    int queue[64], head = 0, tail = 0, i, s, d, t;

    if (from == to || from < 0 || from >= n || to < 0 || to >= n || n > 64) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        first[i] = -1;
    }
    first[from] = 4;
    queue[tail++] = from;
    while (head < tail) {
        s = queue[head++];
        for (d = 0; d < 4; d++) {
            t = next(s, dirs[d]);
            if (t < 0 || t >= n || first[t] != -1) {
                continue;
            }
            first[t] = s == from ? d : first[s];
            if (t == to) {
                return dirs[(int)first[t]];
            }
            queue[tail++] = t;
        }
    }
    return 0;
}

/* menu_options_run, the button configuration's moves (src/game/menu/options.c) */
static int button_config_next(int c, unsigned int b) {
    switch (b) {
    case UP:
        return c == 0 ? 12 : c == 6 ? 13 : c == 12 ? 5 : c == 13 ? 11 : c - 1;
    case DOWN:
        return c == 12 ? 0 : c == 5 ? 12 : c == 11 ? 13 : c == 13 ? 6 : c + 1;
    case RIGHT:
        return c < 6 ? c + 6 : c == 12 ? 13 : c == 13 ? 12 : c - 6;
    default:
        return c < 7 ? c + 6 : c == 12 ? 13 : c == 13 ? 12 : c - 6;
    }
}

/* menu_equip_info_run, the slot grid's moves (mode 1, src/game/menu/equip_info.c) */
static int equip_info_next(int c, unsigned int b) {
    switch (b) {
    case RIGHT:
        switch (c) {
        case 0: return 6;
        case 6: return 7;
        case 7: return 13;
        case 13: return 14;
        case 5: return 20;
        case 20: return 12;
        case 12: return 21;
        case 21: return 19;
        default: return c < 14 ? c + 7 : c;
        }
    case LEFT:
        switch (c) {
        case 14: return 13;
        case 13: return 7;
        case 7: return 6;
        case 6: return 0;
        case 19: return 21;
        case 21: return 12;
        case 12: return 20;
        case 20: return 5;
        default: return c > 5 ? c - 7 : c;
        }
    case DOWN:
        switch (c) {
        case 9: return 11;
        case 6: return 1;
        case 13: return 15;
        default: return c != 5 && c != 20 && c != 12 && c != 21 && c != 19 ? c + 1 : c;
        }
    default:
        switch (c) {
        case 10: return 8;
        case 20:
        case 21: return 11;
        default: return c != 0 && c != 6 && c != 7 && c != 13 && c != 14 ? c - 1 : c;
        }
    }
}

/* the ring magic grid's moves (mode 2, list_kind 10): choice_index = column * 3 + row */
static int magic_grid_next(int c, unsigned int b) {
    switch (b) {
    case RIGHT: return c < 15 ? c + 3 : c;
    case LEFT: return c > 1 ? c - 3 : c;
    case UP: return c % 3 != 0 ? c - 1 : c;
    default: return c % 3 != 1 ? c + 1 : c;
    }
}

/* menu_equip_info_draw_slots' highlight rectangles, by slot (cursor < 10 ? cursor : cursor - 1) */
static const short equip_info_rects[21][4] = {
    { 14, 11, 56, 28 }, { 14, 40, 56, 28 }, { 14, 69, 56, 28 }, { 14, 98, 92, 73 }, { 14, 172, 56, 28 },
    { 14, 201, 56, 28 }, { 72, 15, 48, 24 }, { 130, 11, 56, 28 }, { 130, 40, 56, 28 }, { 108, 69, 100, 65 },
    { 108, 135, 100, 65 }, { 130, 201, 56, 28 }, { 196, 15, 48, 24 }, { 246, 11, 56, 28 }, { 246, 40, 56, 28 },
    { 246, 69, 56, 28 }, { 210, 98, 92, 73 }, { 246, 172, 56, 28 }, { 246, 201, 56, 28 }, { 72, 201, 56, 28 },
    { 188, 201, 56, 28 },
};

/* a row list of `rows` rows from y0, `pitch` apart, x0 .. x1 wide: the row under (x, y), or -1 */
static int list_row(int x, int y, int x0, int x1, int y0, int pitch, int rows) {
    if (rows <= 0 || !in(x, y, x0, y0, x1, y0 + pitch * rows)) {
        return -1;
    }
    return (y - y0) / pitch;
}

/* the cursor on a visible row of a 5-row list (sp->cursor, the scroll kept): entry and wheel */
static void row_list(StMenuMouse *q, int x, int y, int x0, int x1, int y0, int pitch, int rows) {
    MenuScratch *sp = MENU_SCRATCH;
    int r = list_row(x, y, x0, x1, y0, pitch, rows);

    q->cursor = sp->cursor;
    q->scroll = sp->scroll;
    if (r >= 0) {
        entry(q, r, CROSS);
        q->step = vstep(sp->cursor, r);
    }
    q->wheel_up = UP;
    q->wheel_down = DOWN;
    q->wheel_steps = LIST_WHEEL_STEPS;
}

/* two choices side by side (a yes / no): the half the pointer is in; `left` is the cursor's value for the
 * left one, reached with LEFT */
static void two_choices(StMenuMouse *q, int x, int y, int cursor, int left, int right, int x0, int split, int x1,
    int y0, int y1) {
    q->cursor = cursor;
    if (in(x, y, x0, y0, x1, y1)) {
        int t = x < split ? left : right;

        entry(q, t, CROSS);
        q->step = t == cursor ? 0 : t == left ? LEFT : RIGHT;
    }
    q->wheel_up = LEFT;
    q->wheel_down = RIGHT;
}

/* the move prompt the arrange screens show (menu_draw_button_prompt: the panel {168, 144, 319, 44}) */
static void arrange_prompt(StMenuMouse *q, int x, int y) {
    if (in(x, y, 168, 144, 487, 188)) {
        button(q, CROSS);
    }
}

int st_menu_mouse_width(int screen) {
    return screen == PORT_MENU_EQUIP_INFO || screen == PORT_MENU_ARRANGE_ICONS || screen == PORT_MENU_ARRANGE_LIST ||
                   screen == PORT_MENU_CREATURE_BOOK
               ? 640
               : 320;
}

void st_menu_mouse_query(int screen, int x, int y, StMenuMouse *q) {
    MenuScratch *sp = MENU_SCRATCH;
    int t, r, c, n;

    q->kind = ST_MM_NONE;
    q->target = -1;
    q->cursor = -1;
    q->scroll = 0;
    q->step = 0;
    q->confirm = 0;
    q->wheel_up = q->wheel_down = 0;
    q->wheel_steps = 1;
    q->page_up = q->page_down = 0;
    q->page_steps = 0;
    q->blocked = 0;
    switch (screen) {
    case PORT_MENU_MAIN:
        /* menu_main_draw: the rows' highlight from x 172 to 298, 16 apart from y 90 */
        q->cursor = (s16)sp->main_row;
        r = list_row(x, y, 172, 298, 89, 16, MENU_ROWS);
        if (r >= 0) {
            /* the rows wrap round (UP on the first is the last): the shorter way */
            t = (r - q->cursor + MENU_ROWS) % MENU_ROWS;
            entry(q, r, CROSS);
            q->step = t == 0 ? 0 : t <= MENU_ROWS / 2 ? DOWN : UP;
        }
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        break;
    case PORT_MENU_USE_ITEM:
        /* menu_use_item_draw: the outline x 23, y 69 + 26 * row, 276 x 26 */
        n = sp->state.page_list.count;
        row_list(q, x, y, 23, 299, 69, 26, n < 5 ? n : 5);
        break;
    case PORT_MENU_SOUL_POD:
        /* menu_attribute_points_draw: two columns of 7, 20 apart from y 68 (labels at x 46 and 170) */
        q->cursor = sp->state.stats.selected;
        c = in(x, y, 40, 66, 156, 206) ? 0 : in(x, y, 164, 66, 280, 206) ? 1 : -1;
        if (c >= 0) {
            r = (y - 66) / 20;
            t = c * 7 + r;
            entry(q, t, CROSS);
            q->step = (q->cursor >= 7) != c ? RIGHT : vstep(q->cursor % 7, r);
        }
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        break;
    case PORT_MENU_AREA_INFO:
        /* menu_area_info_draw: no cursor (the page and the list's scroll stand for it in the logs); the arrows
         * (ui_draw_arrow centred on its rectangle's x, y) */
        q->cursor = area_info_list_shown;
        q->scroll = sp->state.map.scroll;
        if (area_info_list_shown) {
            if (in(x, y, 9, 114, 38, 147)) {
                button(q, L1);
            } else if (in(x, y, 144, 32, 176, 52)) {
                button(q, UP);
            } else if (in(x, y, 144, 210, 176, 230)) {
                button(q, DOWN);
            }
            q->wheel_up = UP;
            q->wheel_down = DOWN;
            q->wheel_steps = LIST_WHEEL_STEPS;
        } else {
            if (in(x, y, 282, 114, 312, 147)) {
                button(q, R1);
            }
            q->wheel_down = R1;
        }
        break;
    case PORT_MENU_OPTIONS:
        /* menu_options_draw: rows 20 apart from y 80 (highlight x 32 .. 130); ON at x 193, OFF at 241; the
         * volume slider x 176 .. 272, knob at vol * 83 / 63 + 180 */
        q->cursor = sp->cursor;
        r = list_row(x, y, 24, 304, 78, 20, 6);
        if (r >= 0) {
            unsigned int confirm = r == 5 ? CROSS : 0;

            if (r == 0 && x >= 172 && x < 280) {
                int goal = (x - 180) * 63 / 83, vol = game_settings.sfx_volume;

                goal = goal < 0 ? 0 : goal > 63 ? 63 : goal;
                confirm = goal < vol ? LEFT : goal > vol ? RIGHT : 0;
                q->kind = ST_MM_SLIDE;
                q->target = 0;
                q->confirm = confirm;
                q->step = vstep(q->cursor, 0);
                break;
            }
            if (r >= 1 && r <= 4) {
                confirm = x >= 186 && x < 236 ? LEFT : x >= 236 && x < 292 ? RIGHT : 0; /* ON is 1 (LEFT) */
            }
            entry(q, r, confirm);
            q->step = vstep(q->cursor, r);
        }
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        break;
    case PORT_MENU_BUTTON_CONFIG:
        /* menu_button_config_draw: two columns of 6, 18 apart from y 80; STANDARD SET and DONE at y 204. While
         * it waits for a button (scroll 1) any press would be bound: the mouse presses nothing */
        q->cursor = sp->cursor;
        if (sp->scroll == 1) {
            q->blocked = 1;
            break;
        }
        t = -1;
        if ((r = list_row(x, y, 28, 168, 79, 18, 6)) >= 0) {
            t = r;
        } else if ((r = list_row(x, y, 168, 308, 79, 18, 6)) >= 0) {
            t = 6 + r;
        } else if (in(x, y, 44, 199, 150, 223)) {
            t = 12;
        } else if (in(x, y, 150, 199, 256, 223)) {
            t = 13;
        }
        if (t >= 0) {
            entry(q, t, CROSS);
            q->step = grid_step(14, q->cursor, t, button_config_next);
        }
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        break;
    case PORT_MENU_END_GAME:
        /* menu_end_game_draw_dialog: YES at (121, 136), NO at (189, 136); cursor 0 YES, 1 NO */
        two_choices(q, x, y, sp->cursor, 0, 1, 96, 185, 274, 128, 156);
        break;
    case PORT_MENU_GAME_OVER:
        /* menu_game_over_draw: the outline x 93, y 118 + 24 * row, 134 x 16 */
        q->cursor = sp->state.word;
        if (in(x, y, 80, 114, 240, 162)) {
            t = y < 138 ? 0 : 1;
            entry(q, t, CROSS);
            q->step = vstep(q->cursor, t);
        }
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        break;
    case PORT_MENU_SAVE_PROMPT:
        /* menu_save_prompt_draw: YES at (127, 152), NO at (183, 152); main_row 0 YES, 1 NO */
        two_choices(q, x, y, (s16)sp->main_row, 0, 1, 104, 180, 256, 144, 172);
        break;
    case PORT_MENU_EQUIP:
        if (sp->mode & EQUIP_MENU_ITEM_LIST) {
            /* menu_equip_draw_item_panel: one item at a time, LEFT / RIGHT; the arrows {24, 100} and {160, 100}
             * (drawn when there are items), the image and name from (20, 40) */
            q->cursor = equip_menu_state.list_index;
            if (sp->state.list.count > 0 && in(x, y, 12, 88, 38, 112)) {
                button(q, LEFT);
            } else if (sp->state.list.count > 0 && in(x, y, 148, 88, 174, 112)) {
                button(q, RIGHT);
            } else if (in(x, y, 16, 36, 148, 204)) {
                entry(q, q->cursor, CROSS);
            }
            q->wheel_up = LEFT;
            q->wheel_down = RIGHT;
        } else if (sp->mode & EQUIP_MENU_SLOT_LIST) {
            /* menu_equip_draw_cursor: x 24, y 44 + 36 * row, 272 x 34; five of the 15 slots */
            row_list(q, x, y, 24, 296, 44, 36, 5);
        } else if (sp->mode & EQUIP_MENU_MAGIC_LIST) {
            n = equip_magic_list.count - sp->scroll;
            row_list(q, x, y, 24, 296, 44, 36, n < 5 ? n : 5);
        }
        break;
    case PORT_MENU_EQUIP_INFO:
        /* the page arrows (menu_equip_info_draw: L1 and R1, read in every mode) */
        if (menu_page_arrow_shown && !menu_second_page && in(x, y, 614, 104, 640, 134)) {
            button(q, R1);
            break;
        }
        if (menu_page_arrow_shown && menu_second_page && in(x, y, 296, 104, 324, 134)) {
            button(q, L1);
            break;
        }
        if (sp->mode == 1) {
            /* the slot grid (menu_equip_info_draw_slots): cursor 0 .. 21, cursors 9 and 10 share the armour's
             * rectangle */
            q->cursor = sp->cursor;
            for (t = 0; t < 21; t++) {
                const short *rc = equip_info_rects[t];

                if (in(x, y, rc[0] - 2, rc[1] - 1, rc[0] + rc[2] + 2, rc[1] + rc[3] + 1)) {
                    break;
                }
            }
            if (t < 21) {
                t = t < 9 ? t : t == 9 ? (q->cursor == 10 ? 10 : 9) : t + 1;
                entry(q, t, CROSS);
                q->step = grid_step(22, q->cursor, t, equip_info_next);
            }
            q->wheel_up = L1;
            q->wheel_down = R1;
        } else if (sp->mode == 2 && sp->list_kind != 10) {
            /* menu_equip_info_draw_item: one item at a time, LEFT / RIGHT; the arrows {16, 72} and {300, 72} */
            q->cursor = sp->choice_index;
            if (in(x, y, 4, 60, 30, 84)) {
                button(q, LEFT);
            } else if (in(x, y, 288, 60, 314, 84)) {
                button(q, RIGHT);
            } else if (in(x, y, 12, 10, 304, 134)) {
                entry(q, q->cursor, CROSS);
            }
            q->wheel_up = LEFT;
            q->wheel_down = RIGHT;
        } else if (sp->mode == 2) {
            /* menu_equip_info_draw_magic: cells 48 x 24 at (11 + 49 * column, 12 + 25 * row), two rows */
            q->cursor = sp->choice_index;
            if (in(x, y, 11, 12, 11 + 49 * 6, 12 + 25 * 2)) {
                c = (x - 11) / 49;
                r = (y - 12) / 25;
                t = c * 3 + r;
                entry(q, t, CROSS);
                q->step = grid_step(18, q->cursor, t, magic_grid_next);
            }
            q->wheel_up = LEFT;
            q->wheel_down = RIGHT;
        }
        break;
    case PORT_MENU_ARRANGE_ICONS:
        if (sp->mode & 0x8000) {
            arrange_prompt(q, x, y);
            break;
        }
        /* menu_arrange_icons_draw_hand / _bag: cells 56 x 28, 64 x 32 apart; hand x 50 + 64c, bag 82 + 64c
         * (columns 4 .. 7), y 35 + 32r; with the details shown only the cursor's side has its grid */
        q->cursor = sp->cursor;
        c = -1;
        if (y >= 33 && y < 33 + 32 * 5) {
            if (x >= 46 && x < 46 + 64 * 4) {
                c = (x - 46) / 64;
            } else if (x >= 334 && x < 334 + 64 * 4) {
                c = 4 + (x - 334) / 64;
            }
        }
        if (c >= 0 && !(sp->mode & 1) && (c < 4) != (q->cursor % 8 < 4)) {
            c = -1; /* the details panel */
        }
        if (c >= 0) {
            r = (y - 33) / 32;
            t = r * 8 + c;
            entry(q, t, CROSS);
            q->step = c < q->cursor % 8 ? LEFT : c > q->cursor % 8 ? RIGHT : vstep(q->cursor / 8, r);
        }
        /* the side's first row stands for the scroll; L1 / L2 (the hand) and R1 / R2 (the bag) move five rows */
        n = q->cursor % 8 >= 4;
        q->scroll = n ? sp->state.grid.bag_row : sp->state.grid.hand_row;
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        q->wheel_steps = LIST_WHEEL_STEPS;
        q->page_up = n ? R1 : L1;
        q->page_down = n ? R2 : L2;
        q->page_steps = 5;
        break;
    case PORT_MENU_ARRANGE_LIST:
        if (sp->mode & 0x8000) {
            arrange_prompt(q, x, y);
            break;
        }
        /* menu_arrange_list_draw_list: 11 rows 16 apart from y 33; hand x 26 .. 296, bag 340 .. 610; the cursor
         * is in arrange_list_state.grid's list ('h' 104, 'b' 98); with the details shown only that list */
        n = arrange_list_state.grid == 98;
        q->cursor = n * 11 + sp->cursor;
        c = -1;
        if ((r = list_row(x, y, 22, 300, 33, 16, 11)) >= 0) {
            c = 0;
        } else if ((r = list_row(x, y, 336, 614, 33, 16, 11)) >= 0) {
            c = 1;
        }
        if (c >= 0 && !(sp->mode & 1) && c != n) {
            c = -1;
        }
        if (c >= 0) {
            t = c * 11 + r;
            entry(q, t, CROSS);
            q->step = c != n ? (c ? RIGHT : LEFT) : vstep(sp->cursor, r);
        }
        /* the list's first row stands for the scroll; L1 / L2 (the hand) and R1 / R2 (the bag) move 11 rows */
        q->scroll = n ? sp->state.grid.bag_row : sp->state.grid.hand_row;
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        q->wheel_steps = LIST_WHEEL_STEPS;
        q->page_up = n ? R1 : L1;
        q->page_down = n ? R2 : L2;
        q->page_steps = 11;
        break;
    case PORT_MENU_CREATURE_BOOK:
        if (sp->mode == 2) {
            /* menu_creature_book_draw_entry's page arrows {621, 119} and {319, 119} (R1, L1) */
            if (!menu_second_page && in(x, y, 606, 104, 636, 134)) {
                button(q, R1);
            } else if (menu_second_page && in(x, y, 304, 104, 334, 134)) {
                button(q, L1);
            }
            q->wheel_up = L1;
            q->wheel_down = R1;
            break;
        }
        /* menu_creature_book_draw_grid: cells 96 x 48 at (48 + 112c, 32 + 56r), five by three; only the kinds
         * seen have one */
        q->cursor = sp->cursor;
        q->scroll = sp->scroll;
        if (in(x, y, 44, 30, 44 + 112 * 5, 30 + 56 * 3)) {
            c = (x - 44) / 112;
            r = (y - 30) / 56;
            if ((sp->scroll + r) * 5 + c < sp->state.book.count) {
                t = r * 5 + c;
                entry(q, t, CROSS);
                q->step = c < q->cursor % 5 ? LEFT : c > q->cursor % 5 ? RIGHT : vstep(q->cursor / 5, r);
            }
        }
        /* a notch a row (three rows shown); R1 / R2 scroll three rows */
        q->wheel_up = UP;
        q->wheel_down = DOWN;
        q->page_up = R1;
        q->page_down = R2;
        q->page_steps = 3;
        break;
    case PORT_MENU_SHOP:
        if (sp->mode & 0x8000) {
            /* shop_draw_confirm: the highlight x 105 (the trade, 1) or 167 (Cancel, 0), y 206, 50 x 16 */
            two_choices(q, x, y, sp->state.list.confirm_choice, 1, 0, 96, 161, 226, 200, 228);
            break;
        }
        /* shop_draw_cursor: y 44 + 36 * row, 34 high; x 24 .. 296, the trades 50 .. 268 */
        n = sp->state.list.count;
        if (sp->mode & (SHOP_MODE_TRADE_HEALING_POTION | SHOP_MODE_TRADE_MAGIC_POTION)) {
            row_list(q, x, y, 50, 268, 44, 36, n < 5 ? n : 5);
        } else {
            row_list(q, x, y, 24, 296, 44, 36, n < 5 ? n : 5);
        }
        break;
    case PORT_MENU_CARD:
        if (sp->mode & 0x0202) {
            /* card_draw_port_choice: the highlight x 94, y 108 / 132, 138 x 17 */
            q->cursor = sp->port;
            if (in(x, y, 86, 102, 240, 154)) {
                t = y < 129 ? 0 : 1;
                entry(q, t, CROSS);
                q->step = vstep(q->cursor, t);
            }
            q->wheel_up = UP;
            q->wheel_down = DOWN;
        } else if ((sp->mode & 0x0808) && sp->state.half[1] == 0) {
            /* card_draw_format_prompt: YES at (121, 160), NO at (191, 160); dialog_choice 1 YES */
            two_choices(q, x, y, sp->dialog_choice, 1, 0, 96, 186, 276, 152, 178);
        } else if (sp->mode & 0x1010) {
            if (sp->state.half[1] == 1) {
                /* card_draw_file_list's question: YES at (120, 150), NO at (190, 150) */
                two_choices(q, x, y, sp->dialog_choice, 1, 0, 96, 185, 276, 142, 170);
            } else {
                /* card_draw_file_list: rows x 32, y 74 + 48 * row, 256 x 40, three shown */
                n = sp->row_count < 3 ? sp->row_count : 3;
                q->cursor = sp->file_row;
                q->scroll = sp->first_row;
                r = list_row(x, y, 32, 288, 72, 48, n);
                if (r >= 0) {
                    entry(q, r, CROSS);
                    q->step = vstep(q->cursor, r);
                }
                q->wheel_up = UP;
                q->wheel_down = DOWN;
            }
        }
        break;
    default:
        break;
    }
}

/* within MENU_NEAR_PX of something to point at: the point, or one of the eight points that far round it, is on
 * an entry, a button or a slider. Every one of them is bigger than the margin, so the eight cover it. */
int st_menu_mouse_near(int screen, int x, int y) {
    int mx = ST_MENU_MOUSE_NEAR_PX * st_menu_mouse_width(screen) / 320, my = ST_MENU_MOUSE_NEAR_PX;
    int dx, dy;
    StMenuMouse q;

    for (dy = -1; dy <= 1; dy++) {
        for (dx = -1; dx <= 1; dx++) {
            st_menu_mouse_query(screen, x + dx * mx, y + dy * my, &q);
            if (q.kind != ST_MM_NONE) {
                return 1;
            }
        }
    }
    return 0;
}

int st_controls_quick_items_open(void) {
    return viewer.state == VIEWER_STATE_QUICK_ITEM;
}

unsigned int st_controls_game_pressed(void) {
    return (pad_state.pressed | pad_state.pressed_repeat) & 0xffff;
}

unsigned int st_controls_game_repeat(void) {
    return pad_state.pressed_repeat & 0xffff;
}
