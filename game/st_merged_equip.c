/*
 * Merged Equipment (port/include/port/merged_equip.h): EQUIP and EQUIP INFO as one screen.
 *
 * It is the game's equip info (src/game/menu/equip_info.c): its loop keeps the lists, the pictures and every rule of what
 * may be worn with what. The three functions round it are here, the game's own built under other names (CMakeLists.txt):
 * menu_equip_run opens the equip info, menu_equip_info_run opens it on a page, and menu_equip_info_draw draws one more
 * page, the gear, and turns the page's moves into the buttons the loop knows. With the setting off they are the game's.
 *
 * The gear page lists the slots by name; the box on the figure is the same cursor. While an item is chosen it lists what
 * fits and what the item would change. The loop goes through that list one item at a time and drops what is pressed
 * while it loads a picture, so the list's cursor (`aim`) is the page's own and the loop is brought after it.
 *
 * In a widescreen picture the page has the whole of it: the 640 columns are its middle, the figure's half goes to the left
 * edge and the page's to the right one.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBETC.H>
#include <LIBGPU.H>
#include <game/cd/archives.h>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/input/pad.h>
#include <game/input/pad_buttons.h>
#include <game/item/item_ids.h>
#include <game/menu/equip.h>
#include <game/menu/menu.h>
#include <game/menu/menu_main.h>
#include <game/player/player_ids.h>
#include <game/sound/sound.h>
#include <game/ui/text.h>
#include <game/world/vis.h>
#include <kf/lib/port_magic.h>
#include <port/controls.h>
#include <port/merged_equip.h>
#include <port/render_record.h>

#include "st_merged_equip.h"

/* the game's own (CMakeLists.txt) */
void menu_equip_slots_run(void);
void menu_equip_info_page_run(void);
void menu_equip_info_page_draw(void);

#define MODE_SLOTS 1 /* MenuScratch.mode: the cursor on the figure */
#define MODE_CHOOSE 2
#define KIND_MAGIC 10 /* MenuScratch.list_kind: a ring's magic, a grid instead of a list */
#define LOW_DURABILITY 4 /* (menu_equip_info_draw_item's) */

/* in the 640 x 240 screen's pixels, of which a widescreen picture has some to either side */
#define SCREEN_WIDTH 640
#define PAGE_X 312 /* the page's half, as the game has it */
#define PAGE_END 630
#define WIDEST_PAGE 1120   /* 21:9; a wider picture has the page in its middle */
#define WIDEST_TILES 1280  /* a primitive's x is 11 bits; past this the backdrop is plain */
#define DURABILITY_ROOM 400 /* a page this wide has each item's durability in its row */
#define FULL_LABEL_ROOM 480 /* and this wide the slots' names in full */
#define FOOT_Y 211
#define SLOT_Y 14
#define SLOT_PITCH 12
#define CHOICE_Y 28
#define CHOICE_PITCH 12
#define CHOICES_SHOWN 7
#define SLOTS_SHOWN 16
#define AIM_REST_VBLANKS 8 /* the list's cursor rests this long before the loop loads its picture */
#define CHOICE_MOVES (PAD_BUTTON_UP | PAD_BUTTON_DOWN | PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT)
#define CHANGE_Y 118
#define CHANGE_PITCH 13
#define DIGIT_WIDTH 12
#define LABEL_PITCH 10 /* a pixel closer than the font's, so that a label of six letters stays clear of the names */
#define TEXT_ROOM 16

#define GLYPH_SLASH 14
#define GLYPH_POINT 18
#define GLYPH_UP 19
#define GLYPH_DOWN 20

/* MenuScratch.style: text and figures (`.cd` is the glyphs' pitch) */
enum { TEXT, TEXT_WORN, TEXT_GOOD, TEXT_BAD, FIGURE, FIGURE_WORN, FIGURE_GOOD, FIGURE_BAD };

typedef enum { PAGE_GEAR, PAGE_STATS, PAGE_ATTRIBUTES, PAGES } Page;

static Page page;
static Page page_before_choosing;
static int choosing;
static int opening; /* the loop has not drawn yet */

/* the list's cursor while the loop is on its way there: a row, -1 once it is */
static int aim = -1;
static int resting_index;   /* choice_index while the loop is asked for `aim` */
static int asked;
static int aim_vblank;      /* of its last step */
static int late_presses;    /* pressed while the loop loaded a picture, after it had looked */
static int confirm_waiting; /* confirm was pressed on the way: the loop gets it there */

/* the half of the picture the page has: this picture's (lay_out) */
static struct {
    int shift; /* the figure's half, moved left by this much */
    int x, end;
} box = { 0, PAGE_X, PAGE_END };

/* ---- what is shown ---- */

static int is_choosing_item(void) {
    return MENU_SCRATCH->mode == MODE_CHOOSE && MENU_SCRATCH->list_kind != KIND_MAGIC;
}

/* the list's rows: what fits, then NO EQUIP (the loop's -1) */
static int choice_rows(void) {
    return MENU_SCRATCH->choice_count + 1;
}

static int choice_row(void) {
    const int index = MENU_SCRATCH->choice_index;

    return index < 0 || index >= MENU_SCRATCH->choice_count ? MENU_SCRATCH->choice_count : index;
}

/* the row the list's cursor is on: the loop's, or where it is being brought */
static int shown_row(void) {
    return aim >= 0 ? aim : choice_row();
}

static int first_choice_shown(void) {
    return port_gear_first_shown(choice_rows(), shown_row(), CHOICES_SHOWN);
}

static int first_slot_shown(void) {
    return port_gear_first_shown(PORT_GEAR_ROWS, port_gear_row(MENU_SCRATCH->cursor), SLOTS_SHOWN);
}

static int text_x(void) {
    return box.x + 5;
}

static int has_room(int columns) {
    return box.end - box.x >= columns;
}

static int is_worn_out(int item) {
    return vis_table_c.types[item].max_durability != 0 && vis_table_c.types[item].durability < LOW_DURABILITY;
}

/* ---- the words and the figures ---- */

static void set_colors(void) {
    /* red, green, blue: plain, worn now, better, worse */
    static const u8 colors[4][3] = { { 80, 80, 80 }, { 120, 84, 30 }, { 40, 120, 40 }, { 120, 60, 40 } };
    MenuScratch *sp = MENU_SCRATCH;
    int i;

    for (i = 0; i < 8; i++) {
        sp->style[i].r = colors[i % 4][0];
        sp->style[i].g = colors[i % 4][1];
        sp->style[i].b = colors[i % 4][2];
        sp->style[i].cd = i < FIGURE ? 73 : 49;
    }
}

static void draw_words(const char *words, int x, int y, int style) {
    u16 codes[TEXT_ROOM];

    port_menu_wide_font_codes(words, codes, TEXT_ROOM);
    ui_draw_text(codes, (u16)x, (u16)y, &MENU_SCRATCH->style[style]);
}

static void draw_item_name(int item, int x, int y, int style) {
    MenuScratch *sp = MENU_SCRATCH;

    sp->style[style].cd |= 0x80; /* (the names' font picture) */
    ui_draw_text(ITEM_NAME(sp->item_messages, STAT_ITEM_NAMES_HIGH_RES, item), (u16)x, (u16)y, &sp->style[style]);
    sp->style[style].cd &= 0x7f;
}

static void draw_magic_name(int magic, int x, int y) {
    MenuScratch *sp = MENU_SCRATCH;

    sp->style[TEXT].cd |= 0x80;
    ui_draw_text(MAGIC_NAME_WIDE(magic, MESSAGE_IN(sp->item_messages, 512 + MAGIC_LIKE(magic))), (u16)x, (u16)y,
        &sp->style[TEXT]);
    sp->style[TEXT].cd &= 0x7f;
}

/* a slot's name, dimmer than what is in it */
static void draw_label(const char *label, int x, int y) {
    CVECTOR dim = { 52, 52, 56, 73 };
    u16 codes[TEXT_ROOM];
    int i;

    port_menu_wide_font_codes(label, codes, TEXT_ROOM);
    for (i = 0; codes[i] != 0xffff; i++) {
        ui_draw_glyph(codes[i], (u16)(x + i * LABEL_PITCH), (u16)y, &dim);
    }
}

/* `digits` wide, its first at x */
static void draw_figure(int value, int digits, int x, int y, int style) {
    ui_draw_number((u32)(value < 0 ? 0 : value) | DIGITS(digits), (u16)x, (u16)y, &MENU_SCRATCH->style[style]);
}

/* 2/ 15 */
static void draw_durability(int item, int x, int y) {
    const int worn_out = is_worn_out(item);

    draw_figure(vis_table_c.types[item].durability, 3, x, y, worn_out ? FIGURE_BAD : FIGURE);
    ui_draw_glyph(GLYPH_SLASH, (u16)(x + 36), (u16)y, &MENU_SCRATCH->style[worn_out ? TEXT_BAD : TEXT]);
    draw_figure(vis_table_c.types[item].max_durability, 3, x + 44, y, worn_out ? FIGURE_BAD : FIGURE);
}

/* a weight of the game's, in pounds and tenths */
static void draw_pounds(int weight, int x, int y, int style) {
    const int tenths = weight * 1000 / 454;

    draw_figure(tenths / 10, 3, x, y, style);
    ui_draw_glyph(GLYPH_POINT, (u16)(x + 40), (u16)y, &MENU_SCRATCH->style[style]);
    draw_figure(tenths % 10, 1, x + 48, y, style);
}

/* what is worn against what can be carried, where the stats page has it; with the item chosen, as it would be */
static void draw_load(void) {
    const int style = viewer.equip_weight / 10 > viewer.equip_weight_limit / 10 ? FIGURE_BAD : FIGURE;

    ui_draw_text(MESSAGE(MSG_HI_WEIGHT), (u16)(box.end - 174), FOOT_Y, &MENU_SCRATCH->style[TEXT]);
    draw_pounds(viewer.equip_weight, box.end - 136, FOOT_Y, style);
    ui_draw_glyph(GLYPH_SLASH, (u16)(box.end - 76), FOOT_Y, &MENU_SCRATCH->style[style]);
    draw_pounds(viewer.equip_weight_limit, box.end - 64, FOOT_Y, style);
}

static void draw_line(int y) {
    RECT line = { 0, 0, 0, 1 };
    CVECTOR color = { 72, 72, 76, 0 };

    line.x = (short)box.x;
    line.y = (short)y;
    line.w = (short)(box.end - box.x);
    ui_fill_rect(&line, &color, 0);
}

static void draw_row_cursor(int y, int pitch) {
    MenuScratch *sp = MENU_SCRATCH;

    sp->cursor_rect.x = (short)box.x;
    sp->cursor_rect.y = (short)(y - 2);
    sp->cursor_rect.w = (short)(box.end - box.x);
    sp->cursor_rect.h = (short)(pitch + 1);
    ui_draw_rect_outline(&sp->cursor_rect, &sp->cursor_color, 513, 1);
    ui_add_draw_mode(1, 0, 0);
}

/* ---- the gear page ---- */

static void draw_slot(int row, int y) {
    const int cursor = port_gear_cursor(row, MENU_SCRATCH->cursor);
    const int slot = port_gear_slot(cursor);
    const int name_x = text_x() + (has_room(FULL_LABEL_ROOM) ? 14 * LABEL_PITCH + 9 : 6 * LABEL_PITCH + 9);
    const int held = viewer.equipment[slot];

    draw_label(has_room(FULL_LABEL_ROOM) ? port_gear_full_label(cursor) : port_gear_label(cursor), text_x(), y);
    if (held == EQUIP_NONE) {
        draw_words("NONE", name_x, y, TEXT);
    } else if (slot == EQUIP_SLOT_RIGHT_MAGIC || slot == EQUIP_SLOT_LEFT_MAGIC) {
        draw_magic_name(held, name_x, y);
    } else {
        draw_item_name(held, name_x, y, is_worn_out(held) ? TEXT_BAD : TEXT);
        if (has_room(DURABILITY_ROOM) && vis_table_c.types[held].max_durability != 0) {
            draw_durability(held, box.end - 80, y);
        }
    }
}

/* there are rows above or below the ones shown */
static void draw_more_arrows(int first) {
    RECT above = { 0, 10, 12, 3 };
    RECT below = { 0, 205, 12, 3 };

    above.x = below.x = (short)((box.x + box.end) / 2);
    if (first > 0) {
        ui_draw_arrow(&above, &MENU_SCRATCH->cursor_color, 3072);
    }
    if (first + SLOTS_SHOWN < PORT_GEAR_ROWS) {
        ui_draw_arrow(&below, &MENU_SCRATCH->cursor_color, 1024);
    }
}

static void draw_slots(void) {
    const int cursor = MENU_SCRATCH->cursor;
    const int slot = port_gear_slot(cursor), first = first_slot_shown();
    const int held = viewer.equipment[slot];
    int i;

    draw_row_cursor(SLOT_Y + (port_gear_row(cursor) - first) * SLOT_PITCH, SLOT_PITCH);
    for (i = 0; i < SLOTS_SHOWN; i++) {
        draw_slot(first + i, SLOT_Y + i * SLOT_PITCH);
    }
    draw_more_arrows(first);
    draw_line(FOOT_Y - 4);
    if (held != EQUIP_NONE && slot != EQUIP_SLOT_RIGHT_MAGIC && slot != EQUIP_SLOT_LEFT_MAGIC &&
            vis_table_c.types[held].max_durability != 0) {
        ui_draw_text(MESSAGE(MSG_HI_DURABILITY), (u16)text_x(), FOOT_Y, &MENU_SCRATCH->style[TEXT]);
        draw_durability(held, text_x() + 47, FOOT_Y);
    }
    draw_load();
}

static void draw_choice(int row, int y) {
    const MenuScratch *sp = MENU_SCRATCH;
    const int is_none = row == sp->choice_count;
    const int item = is_none ? EQUIP_NONE : sp->choices[row];
    const int style = item == viewer.equipment[port_gear_slot(sp->cursor)] ? TEXT_WORN : TEXT;

    if (is_none) {
        draw_words("NO EQUIP", text_x(), y, style);
        return;
    }
    draw_item_name(item, text_x(), y, style);
    if (vis_table_c.types[item].max_durability != 0) {
        draw_durability(item, box.end - 80, y);
    }
}

/* one attribute with the item worn, and by how much that is more or less; the item's own figure while the game's
 * button for it is held (TRIANGLE, as on its attribute page) */
static void draw_change(int attribute, int x, int y) {
    static const char *const labels[ATTRIBUTES] = { "STR", "SPD", "DEF", "BAL", "SLA", "SMH", "PIR", "SPR", "FOC", "HAM",
        "PUR", "PAR", "MEL", "SOL" };
    static const char *const full_labels[ATTRIBUTES] = { "STRENGTH", "SPEED", "DEFENSE", "BALANCE", "SLASH", "SMASH",
        "PIERCE", "SPIRIT", "FOCUS", "HARMONY", "PURITY", "PARTICLE", "MELTING", "SOUL" };
    MenuScratch *sp = MENU_SCRATCH;
    const int change = sp->bonus_changes[attribute];
    const int better = change > 0;
    const int is_full = has_room(FULL_LABEL_ROOM);
    const int figure_x = x + (is_full ? 100 : 44);

    draw_label(is_full ? full_labels[attribute] : labels[attribute], x, y);
    if (sp->show_item_values) {
        if (sp->choice_index >= 0) {
            ui_draw_number(vis_table_c.types[sp->choice_id].attributes[attribute] | NUMBER_PLUS | DIGITS(3),
                (u16)(figure_x + 4), (u16)y, &sp->style[FIGURE]);
        }
        return;
    }
    draw_figure(sp->attributes_clamped[attribute], 3, figure_x, y, FIGURE);
    if (change != 0) {
        draw_figure(better ? change : -change, 3, figure_x + 48, y, better ? FIGURE_GOOD : FIGURE_BAD);
        ui_draw_glyph(better ? GLYPH_UP : GLYPH_DOWN, (u16)(figure_x + 48 + 3 * DIGIT_WIDTH), (u16)y,
            &sp->style[better ? TEXT_GOOD : TEXT_BAD]);
    }
}

static void draw_choices(void) {
    const int first = first_choice_shown(), rows = choice_rows();
    int i;

    draw_words(port_gear_full_label(MENU_SCRATCH->cursor), text_x(), 13, TEXT_WORN);
    draw_row_cursor(CHOICE_Y + (shown_row() - first) * CHOICE_PITCH, CHOICE_PITCH);
    for (i = 0; i < CHOICES_SHOWN && first + i < rows; i++) {
        draw_choice(first + i, CHOICE_Y + i * CHOICE_PITCH);
    }
    draw_line(CHANGE_Y - 5);
    for (i = 0; i < ATTRIBUTES; i++) {
        draw_change(i, i < 7 ? text_x() : (box.x + box.end) / 2 + 6, CHANGE_Y + i % 7 * CHANGE_PITCH);
    }
    draw_load();
}

/* ---- the frame (menu_equip_info_draw's, with the page) ---- */

static void set_cursor_color(void) {
    MenuScratch *sp = MENU_SCRATCH;
    const int level = sp->blink_phase < 16 ? 8 - sp->blink_phase : sp->blink_phase - 24;

    sp->blink_level = (u16)level;
    sp->cursor_color.r = (u8)((u8)level * 4 + 96);
    sp->cursor_color.g = (u8)((u8)level * 2 + 48);
    sp->cursor_color.b = 0;
}

/* the page's half and the figure's, for the picture as it is now */
static void lay_out(void) {
    int columns = render_page_columns();

    if (columns > SCREEN_WIDTH) {
        render_rec_wide_page();
    }
    columns = columns > WIDEST_PAGE ? WIDEST_PAGE : columns;
    box.shift = (columns - SCREEN_WIDTH) / 2;
    box.x = PAGE_X - box.shift;
    box.end = PAGE_END + box.shift;
}

/* the primitives added since `from`, moved sideways: the game's own drawing has its places fixed */
static void move_drawn(u_long *from, int columns) {
    u_long *p = from, *end = world_state.packet->cur;

    while (p < end) {
        const u_long code = p[1] >> 24 & 0xff;
        const int corners = (code & 0xe0) == 0x20 ? (code & 8 ? 4 : 3) : 0; /* (else a draw mode) */
        const int apart = 1 + (code & 4 ? 1 : 0) + (code & 0x10 ? 1 : 0);
        int i;

        for (i = 0; i < corners; i++) {
            short *x = (short *)&p[2 + i * apart];

            *x = (short)(*x + columns);
        }
        p += (*p >> 24 & 0xff) + 1;
    }
}

static int shows_left_arrow(void) {
    return menu_page_arrow_shown && !is_choosing_item() && page != PAGE_GEAR;
}

static int shows_right_arrow(void) {
    return menu_page_arrow_shown && !is_choosing_item() && page != PAGE_ATTRIBUTES;
}

static void draw_page_arrows(void) {
    RECT left = { 0, 119, 16, 8 };
    RECT right = { 0, 119, 16, 8 };

    left.x = (short)(box.x - 2);
    right.x = (short)box.end;
    if (shows_right_arrow()) {
        ui_draw_arrow(&right, &MENU_SCRATCH->cursor_color, 0);
    }
    if (shows_left_arrow()) {
        ui_draw_arrow(&left, &MENU_SCRATCH->cursor_color, 2048);
    }
}

static void draw_left(void) {
    u_long *from = world_state.packet->cur;

    set_colors();
    if (is_choosing_item()) {
        menu_equip_info_draw_item();
    } else if (MENU_SCRATCH->mode == MODE_CHOOSE) {
        menu_equip_info_draw_magic();
    } else {
        menu_equip_info_draw_slots();
    }
    move_drawn(from, -box.shift);
}

static void draw_page(void) {
    u_long *from = world_state.packet->cur;

    set_colors();
    if (page == PAGE_GEAR && is_choosing_item()) {
        draw_choices();
    } else if (page == PAGE_GEAR) {
        draw_slots();
    } else {
        if (page == PAGE_STATS) {
            menu_equip_info_draw_stats();
        } else {
            menu_equip_info_draw_attributes();
        }
        move_drawn(from, (box.x + box.end - PAGE_X - PAGE_END) / 2); /* (to the middle of its half) */
    }
}

/* the game's backdrop, its tile side by side over as many columns as the picture has */
static void draw_backdrop(void) {
    MenuScratch *sp = MENU_SCRATCH;
    const int columns = render_page_columns() > WIDEST_TILES ? WIDEST_TILES : render_page_columns();
    const int end = (SCREEN_WIDTH + columns) / 2 + (columns > SCREEN_WIDTH); /* (a part of a column is cut off above) */
    int x;

    sp->tex_pos.vx = 768;
    sp->tex_pos.vy = 256;
    sp->image_rect.y = 0;
    sp->image_rect.h = 240;
    for (x = (SCREEN_WIDTH - columns) / 2; x < end; x += 128) {
        sp->image_rect.x = (short)x;
        sp->image_rect.w = (short)(end - x < 128 ? end - x : 128);
        ui_draw_image(&sp->image_rect, &sp->tex_pos, 0, 0, 16);
    }
    if (render_page_columns() > WIDEST_TILES) {
        RECT screen = { 0, 0, SCREEN_WIDTH, 240 }; /* (as wide as the screen: the renderer has it as wide as the picture) */
        CVECTOR stone = { 30, 30, 30, 0 };

        ui_fill_rect(&screen, &stone, 0);
    }
}

static void draw_behind(void) {
    ui_draw_panel(8 - box.shift, 8, 300, 224);
    ui_draw_panel(box.x - 4, 8, box.end - box.x + 6, 224);
    draw_backdrop();
}

/* the list is on the gear page: an item is chosen there, and after it the page is the one before */
static void follow_choosing(void) {
    const int now = is_choosing_item();

    if (now && !choosing) {
        page_before_choosing = page;
        page = PAGE_GEAR;
    } else if (!now && choosing) {
        page = page_before_choosing;
        aim = -1;
        confirm_waiting = 0;
    }
    choosing = now;
}

/* ---- the moves: what the game's loop reads next ---- */

static void turn_page(int by) {
    const int to = (int)page + by;

    pad_state.pressed &= ~(PAD_BUTTON_L1 | PAD_BUTTON_R1);
    if (to >= 0 && to < PAGES) {
        page = (Page)to;
        play_cursor_sound();
    }
}

/* up and down: -1, 1. (A press let go of within a frame is in `pressed` alone, one held on in `pressed_repeat`) */
static int asked_step(void) {
    const int moves = pad_state.pressed | pad_state.pressed_repeat;

    return moves & PAD_BUTTON_UP ? -1 : moves & PAD_BUTTON_DOWN ? 1 : 0;
}

/* on every page up and down walk the slots and left and right turn the page; the loop plays the cursor's sound */
static void walk_slots(void) {
    const int step = asked_step();

    if (pad_state.pressed & PAD_BUTTON_CROSS) {
        return; /* (the slot under the cursor is opened first) */
    }
    if (pad_state.pressed & PAD_BUTTON_LEFT) {
        turn_page(-1);
    } else if (pad_state.pressed & PAD_BUTTON_RIGHT) {
        turn_page(1);
    } else if (step != 0) {
        MENU_SCRATCH->cursor = (s16)port_gear_step(MENU_SCRATCH->cursor, step);
        MENU_SCRATCH->blink_phase = 0;
    }
    pad_state.pressed_repeat = 0;
}

/* the loop is where the list's cursor is, or it is asked for it: one step right from the row before (it loads the picture) */
static void bring_loop(void) {
    if (aim == choice_row()) {
        aim = -1;
    }
    if (aim >= 0 && !confirm_waiting && VSync(-1) - aim_vblank < AIM_REST_VBLANKS) {
        return;
    }
    if (aim >= 0) {
        resting_index = MENU_SCRATCH->choice_index;
        MENU_SCRATCH->choice_index = (s16)(aim - 1);
        pad_state.pressed_repeat = PAD_BUTTON_RIGHT;
        asked = 1;
    } else if (confirm_waiting) {
        confirm_waiting = 0;
        pad_state.pressed |= PAD_BUTTON_CROSS;
    }
}

static void walk_choices(void) {
    const int sideways = pad_state.pressed | pad_state.pressed_repeat;
    int step = asked_step();

    if (step == 0) {
        step = sideways & PAD_BUTTON_LEFT ? -1 : sideways & PAD_BUTTON_RIGHT ? 1 : 0; /* (the picture's arrows) */
    }
    pad_state.pressed &= ~CHOICE_MOVES;
    pad_state.pressed_repeat = 0;
    if (pad_state.pressed & PAD_BUTTON_CIRCLE) {
        aim = -1;
        confirm_waiting = 0;
        return;
    }
    if (step != 0 && !confirm_waiting) {
        aim = (shown_row() + step + choice_rows()) % choice_rows();
        aim_vblank = VSync(-1);
    }
    if (pad_state.pressed & PAD_BUTTON_CROSS) {
        pad_state.pressed &= ~PAD_BUTTON_CROSS;
        confirm_waiting = 1;
    }
    bring_loop();
}

/* after bring_loop asked: the loop is there, or it did not take the step (it rests after one) and is put back */
static void settle_loop(void) {
    if (asked && choice_row() != aim) {
        MENU_SCRATCH->choice_index = (s16)resting_index;
    }
    asked = 0;
}

static void take_moves(void) {
    if (!menu_page_arrow_shown) {
        return; /* (the loop has not started) */
    }
    if (opening) {
        opening = 0;
        MENU_SCRATCH->cursor = (s16)port_gear_cursor(0, MENU_SCRATCH->cursor);
    }
    if (pad_state.pressed & PAD_BUTTON_R1) {
        turn_page(1);
    } else if (pad_state.pressed & PAD_BUTTON_L1) {
        turn_page(-1);
    }
    if (is_choosing_item()) {
        pad_state.pressed |= late_presses;
        walk_choices();
    } else if (MENU_SCRATCH->mode == MODE_SLOTS) {
        walk_slots();
    }
}

void menu_equip_info_draw(void) {
    if (!port_merged_equipment_enabled()) {
        menu_equip_info_page_draw();
        return;
    }
    settle_loop();
    late_presses = choosing && is_choosing_item() ? pad_state.pressed & (CHOICE_MOVES | PAD_BUTTON_CROSS) : 0;
    port_hook_menu_screen(PORT_MENU_EQUIP_INFO);
    follow_choosing();
    gfx_begin_frame();
    lay_out();
    pad_state.pressed = 0;
    set_cursor_color();
    draw_page_arrows();
    draw_left();
    draw_page();
    draw_behind();
    gfx_end_frame();
    take_moves();
}

/* ---- the pause menu's two rows ---- */

static void open_on(Page first) {
    page = page_before_choosing = first;
    choosing = asked = confirm_waiting = 0;
    aim = -1;
    opening = 1;
    menu_equip_info_page_run();
}

void menu_equip_run(void) {
    if (!port_merged_equipment_enabled()) {
        menu_equip_slots_run();
        return;
    }
    viewer.free_anims_after_menu = 1; /* (as menu_main_run opens the equip info) */
    MENU_SCRATCH->font_mode = MENU_FONT_HIGH_RES;
    open_on(PAGE_GEAR);
}

void menu_equip_info_run(void) {
    open_on(PAGE_STATS);
}

/* ---- the mouse ---- */

static void jump_slot(int target) {
    MENU_SCRATCH->cursor = (s16)target;
    MENU_SCRATCH->blink_phase = 0;
}

static void jump_choice(int target) {
    aim = target;
}

static int row_under(int x, int y, int top, int pitch, int rows) {
    if (x < box.x || x >= box.end || y < top - 1 || y >= top - 1 + rows * pitch) {
        return -1;
    }
    return (y - (top - 1)) / pitch;
}

static void add_entry(StMenuMouse *q, int target, void (*jump)(int target)) {
    q->kind = ST_MM_ENTRY;
    q->target = target;
    q->confirm = PAD_BUTTON_CROSS;
    q->jump = jump;
}

static int is_on_arrow(int x, int y, int arrow_x) {
    return x >= arrow_x - 14 && x < arrow_x + 14 && y >= 104 && y < 134;
}

int st_merged_equip_figure_x(int x) {
    return port_merged_equipment_enabled() ? x + box.shift : x;
}

int st_merged_equip_mouse(int x, int y, StMenuMouse *q) {
    int row;

    if (!port_merged_equipment_enabled()) {
        return 0;
    }
    if (shows_left_arrow() && is_on_arrow(x, y, box.x - 2)) {
        q->kind = ST_MM_BUTTON;
        q->confirm = PAD_BUTTON_L1;
        return 1;
    }
    if (shows_right_arrow() && is_on_arrow(x, y, box.end)) {
        q->kind = ST_MM_BUTTON;
        q->confirm = PAD_BUTTON_R1;
        return 1;
    }
    if (x < box.x) {
        return 0; /* (the figure, the item's picture, the ring's grid) */
    }
    if (page != PAGE_GEAR) {
        return 1; /* (nothing to point at) */
    }
    q->wheel_up = PAD_BUTTON_UP;
    q->wheel_down = PAD_BUTTON_DOWN;
    if (is_choosing_item()) {
        const int first = first_choice_shown(), shown = choice_rows() - first;

        q->cursor = shown_row();
        q->scroll = first;
        row = row_under(x, y, CHOICE_Y, CHOICE_PITCH, shown < CHOICES_SHOWN ? shown : CHOICES_SHOWN);
        if (row >= 0) {
            add_entry(q, first + row, jump_choice);
        }
        return 1;
    }
    if (MENU_SCRATCH->mode != MODE_SLOTS) {
        return 1;
    }
    q->cursor = MENU_SCRATCH->cursor;
    q->scroll = first_slot_shown();
    row = row_under(x, y, SLOT_Y, SLOT_PITCH, SLOTS_SHOWN);
    if (row >= 0) {
        add_entry(q, port_gear_cursor(first_slot_shown() + row, MENU_SCRATCH->cursor), jump_slot);
    }
    return 1;
}
