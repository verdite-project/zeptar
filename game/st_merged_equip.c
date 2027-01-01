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
#include <port/gameplay.h>
#include <port/menu_glide.h>
#include <port/merged_equip.h>
#include <port/names.h>
#include <port/page_words.h>
#include <port/release_text.h>
#include <port/render_record.h>
#include <port/ui_text.h>

#include "st_merged_equip.h"
#include "st_release.h"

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
#define DURABILITY_ROOM 390 /* a page this wide has each item's durability in its row */
#define FULL_LABEL_ROOM 524 /* and this wide the slots' names in full */
#define FOOT_Y 212
#define SLOT_Y 13
#define SLOT_PITCH 12
#define CHOICE_Y 28
#define CHOICE_PITCH 12
#define CHOICES_SHOWN 7
#define SLOTS_SHOWN 16
#define AIM_REST_VBLANKS 8 /* the list's cursor rests this long before the loop loads its picture, if that takes time */
#define CHOICE_MOVES (PAD_BUTTON_UP | PAD_BUTTON_DOWN | PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT)
#define CHANGE_Y 118
#define CHANGE_PITCH 13
#define STAT_Y 14
#define STAT_PITCH 15
#define STATS 14        /* rows of the stats page, as of the attributes' */
#define STATS_NAMED 0   /* the first row's name among the 640-wide pages' messages (STAT.T member 1) */

/* the words are the 320-wide pages' (port/page_words.h): two of this screen's columns to one of theirs */
#define LETTER 6
#define KANJI 12 /* a kana or a kanji */
#define FIGURE_ROOM 12

typedef enum { PAGE_GEAR, PAGE_STATS, PAGE_ATTRIBUTES, PAGES } Page;

static Page page;
static Page page_before_choosing;
static int choosing;
static PortGlide row_glide, figure_glide; /* the two cursors: the bar in the list, the box on the figure */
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

/* where the page's words begin and end, in their columns */
static int words_x(void) {
    return box.x / 2 + 3;
}

static int words_end(void) {
    return box.end / 2 - 2;
}

static int has_room(int columns) {
    return box.end - box.x >= columns;
}

static int is_worn_out(int item) {
    return vis_table_c.types[item].max_durability != 0 && vis_table_c.types[item].durability < LOW_DURABILITY;
}

/* ---- the words and the figures ---- */

/* the game's own drawing, which writes the slots' figures too */
static void set_colors(void) {
    MenuScratch *sp = MENU_SCRATCH;

    sp->style[0].r = sp->style[0].g = sp->style[0].b = 80;
    sp->style[4].r = sp->style[4].g = sp->style[4].b = 80;
    sp->style[0].cd = 73;
    sp->style[4].cd = 49;
}

static const char *whole_figure(int value, char *out) {
    __builtin_snprintf(out, FIGURE_ROOM, "%d", value);
    return out;
}

/* red for one that is about to break; not under the cursor, whose orange both red and orange are lost on */
static PortInk item_ink(int item, int is_under_cursor) {
    return is_worn_out(item) && !is_under_cursor ? PORT_INK_BAD : PORT_INK_TEXT;
}

/* 2/15 */
static void write_durability(int item, int right, int y, PortInk ink) {
    char text[2 * FIGURE_ROOM];

    __builtin_snprintf(text, sizeof text, "%d/%d", vis_table_c.types[item].durability, vis_table_c.types[item].max_durability);
    port_page_words_right(right, y, ink, text);
}

/* a letter of the disc's font, on a page 320 wide */
static int letter_width(void) {
    return port_font_cell(port_disc_release()->language, PORT_FONT_WIDE, 4).drawn_w / 2;
}

/* a label of the port's in the menus' language, and a space after it */
static int label_width(int english_letters, int japanese_letters) {
    return port_menu_language() == PORT_LANGUAGE_JAPANESE ? japanese_letters * KANJI + LETTER
                                                          : (english_letters + 1) * letter_width();
}

/* DURA and an item's durability after it */
static void write_labelled_durability(int item, int x, int y) {
    char text[2 * FIGURE_ROOM];

    __builtin_snprintf(text, sizeof text, "%d/%d", vis_table_c.types[item].durability, vis_table_c.types[item].max_durability);
    port_page_words(x, y, PORT_INK_DIM, "DURA");
    port_page_words(x + label_width(4, 3), y, item_ink(item, 0), text);
}

static int is_overloaded(void) {
    return viewer.equip_weight / 10 > viewer.equip_weight_limit / 10;
}

/* an item's or a load's weight in tenths, in the unit of the disc's words */
static int shown_tenths(int kilogram_tenths) {
    return port_shown_weight_tenths(port_disc_release()->language, kilogram_tenths);
}

/* what is worn against what can be carried; how many letters that took */
static int write_load(int right, int y) {
    const int worn = shown_tenths(viewer.equip_weight), most = shown_tenths(viewer.equip_weight_limit);
    char text[4 * FIGURE_ROOM];

    __builtin_snprintf(text, sizeof text, "%d.%d/%d.%d", worn / 10, worn % 10, most / 10, most % 10);
    port_page_words_right(right, y, is_overloaded() ? PORT_INK_BAD : PORT_INK_TEXT, text);
    return (int)__builtin_strlen(text);
}

/* with an item chosen, the load is as it would be with it */
static void write_foot_load(void) {
    const int letters = write_load(words_end(), FOOT_Y);

    port_page_words(words_end() - letters * letter_width() - label_width(3, 2), FOOT_Y, PORT_INK_DIM, "WGT");
}

static void draw_line(int y) {
    RECT line = { 0, 0, 0, 1 };
    CVECTOR color = { 72, 72, 76, 0 };

    line.x = (short)box.x;
    line.y = (short)y;
    line.w = (short)(box.end - box.x);
    ui_fill_rect(&line, &color, 0);
}

/* the cursor's colour for a ghost of it: `percent` of it when new, soon much less and then slowly nothing */
static CVECTOR ghost_color(const PortGhost *ghost, int percent) {
    CVECTOR color = MENU_SCRATCH->cursor_color;
    const int part = percent * ghost->left_vblanks * ghost->left_vblanks;
    const int whole = 100 * PORT_GHOST_VBLANKS * PORT_GHOST_VBLANKS;

    color.r = (u8)(color.r * part / whole);
    color.g = (u8)(color.g * part / whole);
    return color;
}

/* a glowing bar behind the row (a frame round it would touch the rows beside it), dimmer on its way to another */
static void draw_row_cursor(int y, int pitch) {
    MenuScratch *sp = MENU_SCRATCH;
    CVECTOR glow = sp->cursor_color;
    PortGlideBox bar = { (short)box.x, (short)y, (short)(box.end - box.x), (short)pitch };
    int quarters, i;

    bar = port_glide(&row_glide, bar, (unsigned int)VSync(-1));
    quarters = port_glide_is_moving(&row_glide) ? 2 : 3;
    glow.r = (u8)(glow.r * quarters / 4);
    glow.g = (u8)(glow.g * quarters / 4);
    sp->cursor_rect.x = bar.x;
    sp->cursor_rect.y = bar.y;
    sp->cursor_rect.w = bar.w;
    sp->cursor_rect.h = bar.h;
    ui_fill_rect(&sp->cursor_rect, &glow, 1);
    for (i = 0; i < PORT_GHOSTS; i++) {
        const PortGhost *ghost = &row_glide.ghosts[i];
        RECT rect = { ghost->box.x, ghost->box.y, ghost->box.w, ghost->box.h };
        CVECTOR color = ghost_color(ghost, 12); /* (they lie over each other, and add up) */

        if (ghost->left_vblanks > 0) {
            ui_fill_rect(&rect, &color, 1);
        }
    }
    ui_add_draw_mode(1, 0, 0);
}

/* ---- the gear page ---- */

static void write_name(const char *name, int x, int y, int width, PortInk ink, int is_under_cursor) {
    if (is_under_cursor) {
        port_page_words_passing(x, y, width, ink, name);
    } else {
        port_page_words_cut(x, y, width, ink, name);
    }
}

static void write_slot(int row, int y) {
    const int cursor = port_gear_cursor(row, MENU_SCRATCH->cursor);
    const int slot = port_gear_slot(cursor), held = viewer.equipment[slot];
    const int is_full = has_room(FULL_LABEL_ROOM), has_durability = has_room(DURABILITY_ROOM);
    const int name_x = words_x() + (is_full ? 14 : 6) * letter_width() + 4;
    const int name_room = words_end() - name_x - (has_durability ? 6 * LETTER : 0);
    const int is_under_cursor = cursor == MENU_SCRATCH->cursor;
    const int is_magic = slot == EQUIP_SLOT_RIGHT_MAGIC || slot == EQUIP_SLOT_LEFT_MAGIC;

    port_page_words(words_x(), y, PORT_INK_DIM, is_full ? port_gear_full_label(cursor) : port_gear_label(cursor));
    if (held == EQUIP_NONE) {
        port_page_words(name_x, y, PORT_INK_DIM, "-");
        return;
    }
    write_name(is_magic ? st_names_spell(held) : st_names_item(held), name_x, y, name_room,
        is_magic ? PORT_INK_TEXT : item_ink(held, is_under_cursor), is_under_cursor);
    if (has_durability && !is_magic && vis_table_c.types[held].max_durability != 0) {
        write_durability(held, words_end(), y, item_ink(held, is_under_cursor));
    }
}

/* there are rows above or below the ones shown */
static void draw_more_arrows(int first) {
    RECT above = { 0, 8, 16, 4 };
    RECT below = { 0, 206, 16, 4 };

    above.x = below.x = (short)((box.x + box.end) / 2);
    if (first > 0) {
        ui_draw_arrow(&above, &MENU_SCRATCH->cursor_color, 3072);
    }
    if (first + SLOTS_SHOWN < PORT_GEAR_ROWS) {
        ui_draw_arrow(&below, &MENU_SCRATCH->cursor_color, 1024);
    }
    ui_add_draw_mode(1, 0, 0); /* (they glow, as the page's arrows) */
}

static void draw_slots(void) {
    const int cursor = MENU_SCRATCH->cursor;
    const int slot = port_gear_slot(cursor), first = first_slot_shown();
    const int held = viewer.equipment[slot];
    int i;

    draw_row_cursor(SLOT_Y + (port_gear_row(cursor) - first) * SLOT_PITCH, SLOT_PITCH);
    for (i = 0; i < SLOTS_SHOWN; i++) {
        write_slot(first + i, SLOT_Y + i * SLOT_PITCH);
    }
    draw_more_arrows(first);
    draw_line(FOOT_Y - 4);
    if (held != EQUIP_NONE && slot != EQUIP_SLOT_RIGHT_MAGIC && slot != EQUIP_SLOT_LEFT_MAGIC &&
            vis_table_c.types[held].max_durability != 0) {
        write_labelled_durability(held, words_x(), FOOT_Y);
    }
    write_foot_load();
}

static void write_choice(int row, int y) {
    const MenuScratch *sp = MENU_SCRATCH;
    const int is_none = row == sp->choice_count;
    const int item = is_none ? EQUIP_NONE : sp->choices[row];
    const int is_worn = item == viewer.equipment[port_gear_slot(sp->cursor)];
    const PortInk ink = is_worn && row != shown_row() ? PORT_INK_TITLE : PORT_INK_TEXT;

    if (is_none) {
        port_page_words(words_x(), y, ink, "NO EQUIP");
        return;
    }
    write_name(st_names_item(item), words_x(), y, words_end() - words_x() - 6 * LETTER, ink, row == shown_row());
    if (vis_table_c.types[item].max_durability != 0) {
        write_durability(item, words_end(), y, item_ink(item, row == shown_row()));
    }
}

/* an attribute's figure and what the item chosen changes of it (+32); or the item's own figure while the game's button for
 * it is held (TRIANGLE) */
static void write_attribute(int attribute, int value_right, int change_right, int y) {
    const MenuScratch *sp = MENU_SCRATCH;
    const int change = sp->mode == MODE_CHOOSE ? sp->bonus_changes[attribute] : 0;
    char text[FIGURE_ROOM];

    if (sp->mode == MODE_CHOOSE && sp->show_item_values) {
        if (sp->choice_index >= 0) {
            __builtin_snprintf(text, sizeof text, "+%d", vis_table_c.types[sp->choice_id].attributes[attribute]);
            port_page_words_right(value_right, y, PORT_INK_TEXT, text);
        }
        return;
    }
    port_page_words_right(value_right, y, PORT_INK_TEXT,
        whole_figure(sp->mode == MODE_CHOOSE ? sp->attributes_clamped[attribute] : viewer.attributes[attribute], text));
    if (change != 0) {
        __builtin_snprintf(text, sizeof text, "%+d", change);
        port_page_words_right(change_right, y, change > 0 ? PORT_INK_GOOD : PORT_INK_BAD, text);
    }
}

static void write_change(int attribute, int x, int y) {
    static const char *const labels[ATTRIBUTES] = { "STR", "SPD", "DEF", "BAL", "SLA", "SMH", "PIR", "SPR", "FOC", "HAM",
        "PUR", "PAR", "MEL", "SOL" };
    const int is_full = has_room(FULL_LABEL_ROOM);
    const int value_right = x + (is_full ? 13 : 7) * LETTER;

    port_page_words(x, y, PORT_INK_DIM, is_full ? st_names_message(1, MSG_HI_ATTRIBUTES + attribute) : labels[attribute]);
    write_attribute(attribute, value_right, value_right + (is_full ? 6 : 5) * LETTER, y);
}

static void draw_choices(void) {
    const int first = first_choice_shown(), rows = choice_rows();
    int i;

    port_page_words(words_x(), 13, PORT_INK_DIM, port_gear_full_label(MENU_SCRATCH->cursor));
    draw_row_cursor(CHOICE_Y + (shown_row() - first) * CHOICE_PITCH, CHOICE_PITCH);
    for (i = 0; i < CHOICES_SHOWN && first + i < rows; i++) {
        write_choice(first + i, CHOICE_Y + i * CHOICE_PITCH);
    }
    draw_line(CHANGE_Y - 4);
    for (i = 0; i < ATTRIBUTES; i++) {
        write_change(i, i < 7 ? words_x() : (box.x + box.end) / 4 + 3, CHANGE_Y + i % 7 * CHANGE_PITCH);
    }
    write_foot_load();
}

/* ---- the stats and the attributes: the game's rows ---- */

#define STAT_X (PAGE_X / 2 + 4) /* the game's columns, in the middle of a wider page */
#define STAT_END (PAGE_END / 2 - 2)

/* 752/2196: red under a fifth, as the HUD's */
static void write_points(int now, int most, int y) {
    char text[2 * FIGURE_ROOM];

    __builtin_snprintf(text, sizeof text, "%d/%d", now, most);
    port_page_words_right(STAT_END, y, now < most / 5 ? PORT_INK_BAD : PORT_INK_TEXT, text);
}

static void write_stats(void) {
    const s16 *figures = (const s16 *)&viewer; /* (as the game's page goes through them) */
    char text[2 * FIGURE_ROOM];
    int i;

    for (i = 0; i < STATS; i++) {
        port_page_words(STAT_X, STAT_Y + i * STAT_PITCH, PORT_INK_DIM, st_names_message(1, STATS_NAMED + i));
    }
    write_points(figures[1], figures[0], STAT_Y);
    write_points(figures[3], figures[2], STAT_Y + STAT_PITCH);
    __builtin_snprintf(text, sizeof text, "%d~%d", figures[5], figures[6]);
    port_page_words_right(STAT_END, STAT_Y + 2 * STAT_PITCH, PORT_INK_TEXT, text);
    for (i = 3; i < STATS - 1; i++) {
        port_page_words_right(STAT_END, STAT_Y + i * STAT_PITCH, PORT_INK_TEXT, whole_figure(figures[4 + i], text));
    }
    write_load(STAT_END, STAT_Y + (STATS - 1) * STAT_PITCH);
}

static void write_attributes(void) {
    int i;

    for (i = 0; i < ATTRIBUTES; i++) {
        port_page_words(STAT_X, STAT_Y + i * STAT_PITCH, PORT_INK_DIM, st_names_message(1, MSG_HI_ATTRIBUTES + i));
        write_attribute(i, STAT_END, STAT_END - 5 * LETTER, STAT_Y + i * STAT_PITCH);
    }
}

/* the item's name and what it is under its picture; the lines between are pictures of the disc's */
static void write_item(void) {
    const MenuScratch *sp = MENU_SCRATCH;
    const int x = (14 - box.shift) / 2;
    const int item = sp->choice_index == -1 ? EQUIP_NONE : sp->choice_id;
    /* (the Japanese disc's words over it reach lower) */
    const int foot_y = port_disc_release()->language == PORT_LANGUAGE_JAPANESE ? FOOT_Y + 5 : FOOT_Y;
    char text[2 * FIGURE_ROOM];
    int tenths;

    if (item == EQUIP_NONE) {
        return;
    }
    port_page_words_cut(x, 136, 24 * LETTER, PORT_INK_TEXT, st_names_item(item));
    if (vis_table_c.types[item].max_durability != 0) {
        write_labelled_durability(item, x, foot_y);
    }
    tenths = shown_tenths(vis_table_c.types[item].weight);
    if (tenths != 0) {
        __builtin_snprintf(text, sizeof text, "WGT %d.%d", tenths / 10, tenths % 10);
        port_page_words_right(x + 24 * LETTER, foot_y, PORT_INK_TEXT, text);
    }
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
    box.shift = (columns - SCREEN_WIDTH) / 2 & ~1; /* (the words' columns are two of these) */
    box.x = PAGE_X - box.shift;
    box.end = PAGE_END + box.shift;
}

/* a primitive's corners, 0 for a draw mode; how far apart their places are, in words from the third on */
static int corners_of(const u_long *p) {
    const u_long code = p[1] >> 24 & 0xff;

    return (code & 0xe0) != 0x20 ? 0 : code & 8 ? 4 : 3;
}

static int corners_apart(const u_long *p) {
    const u_long code = p[1] >> 24 & 0xff;

    return 1 + (code & 4 ? 1 : 0) + (code & 0x10 ? 1 : 0);
}

static u_long *next_primitive(u_long *p) {
    return p + (*p >> 24 & 0xff) + 1;
}

/* the primitives added since `from`, moved sideways: the game's own drawing has its places fixed */
static void move_drawn(u_long *from, int columns) {
    u_long *p;
    int i;

    for (p = from; p < world_state.packet->cur; p = next_primitive(p)) {
        for (i = 0; i < corners_of(p); i++) {
            short *x = (short *)&p[2 + i * corners_apart(p)];

            *x = (short)(*x + columns);
        }
    }
}

/* the letters among them that begin on rows `top` to `bottom` are left out: the page writes those words itself */
static void drop_letters(u_long *from, int top, int bottom) {
    u_long *p;
    int i;

    for (p = from; p < world_state.packet->cur; p = next_primitive(p)) {
        const int y = ((const short *)&p[2])[1];

        if (corners_of(p) == 0 || (p[1] >> 24 & 4) == 0 || y < top || y > bottom) {
            continue;
        }
        for (i = 0; i < corners_of(p); i++) {
            p[2 + i * corners_apart(p)] = 0; /* (all its corners in one place: nothing) */
        }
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

static void place_side(u_long *side, int x, int y, int w, int h) {
    POLY_F4 *p = (POLY_F4 *)side;

    setXY4(p, x, y, x + w, y, x, y + h, x + w, y + h);
}

/* the box round the figure's slot, the four sides menu_equip_info_draw_slots began with (ui_draw_rect_outline, 2 wide and
 * 1 high), on its way there */
static void glide_figure_box(u_long *sides) {
    const RECT *there = &MENU_SCRATCH->cursor_rect;
    PortGlideBox at = { there->x, there->y, there->w, there->h };
    u_long *right;
    int i;

    at = port_glide(&figure_glide, at, (unsigned int)VSync(-1));
    place_side(sides, at.x, at.y, at.w, 1);
    sides = next_primitive(sides);
    place_side(sides, at.x, at.y + at.h - 1, at.w, 1);
    sides = next_primitive(sides);
    place_side(sides, at.x, at.y + 1, 2, at.h - 2);
    right = next_primitive(sides);
    place_side(right, at.x + at.w - 2, at.y + 1, 2, at.h - 2);
    for (i = 0; i < PORT_GHOSTS; i++) { /* (behind the figure's things: what is added later is drawn first) */
        const PortGhost *ghost = &figure_glide.ghosts[i];
        RECT rect = { ghost->box.x, ghost->box.y, ghost->box.w, ghost->box.h };
        CVECTOR color = ghost_color(ghost, 32);

        if (ghost->left_vblanks > 0) {
            ui_draw_rect_outline(&rect, &color, 513, 1);
        }
    }
    ui_add_draw_mode(1, 0, 0);
}

static void draw_left(void) {
    u_long *from = world_state.packet->cur;

    set_colors();
    if (is_choosing_item()) {
        menu_equip_info_draw_item();
        drop_letters(from, 136, 136); /* (its name) */
        drop_letters(from, 214, 240); /* (its durability and weight) */
        write_item();
    } else if (MENU_SCRATCH->mode == MODE_CHOOSE) {
        menu_equip_info_draw_magic();
        drop_letters(from, 136, 136);
        port_page_words((14 - box.shift) / 2, 136, PORT_INK_TEXT, st_names_spell(MAGIC_IN_CELL(MENU_SCRATCH->choice_index)));
    } else {
        menu_equip_info_draw_slots();
        glide_figure_box(from);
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
    } else if (page == PAGE_STATS) {
        menu_equip_info_draw_stats(); /* (the figures in focus, port/stats.h) */
        drop_letters(from, 0, 240);
        write_stats();
    } else {
        menu_equip_info_draw_attributes(); /* (the bars) */
        drop_letters(from, 0, 240);
        write_attributes();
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
    if (aim >= 0 && !confirm_waiting && !port_menu_loads_hidden() && VSync(-1) - aim_vblank < AIM_REST_VBLANKS) {
        return;
    }
    if (aim >= 0) {
        resting_index = MENU_SCRATCH->choice_index;
        MENU_SCRATCH->choice_index = (s16)(aim - 1);
        pad_state.pressed_repeat = PAD_BUTTON_RIGHT;
        asked = 1;
        port_hook_menu_load();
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

/* what the loop reads now makes it load pictures: a list opened, an item worn, a step on the ring's grid */
static int loop_loads(void) {
    const int is_on_grid = MENU_SCRATCH->mode == MODE_CHOOSE && MENU_SCRATCH->list_kind == KIND_MAGIC;

    return (pad_state.pressed & PAD_BUTTON_CROSS) != 0 || (is_on_grid && (pad_state.pressed_repeat & CHOICE_MOVES) != 0);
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
    if (loop_loads()) {
        port_hook_menu_load();
    }
}

void menu_equip_info_draw(void) {
    if (!port_merged_equipment_enabled()) {
        if (!st_release_draw_equip_info()) {
            menu_equip_info_page_draw();
        }
        return;
    }
    settle_loop();
    late_presses = choosing && is_choosing_item() ? pad_state.pressed & (CHOICE_MOVES | PAD_BUTTON_CROSS) : 0;
    port_hook_menu_screen(PORT_MENU_EQUIP_INFO);
    follow_choosing();
    gfx_begin_frame();
    lay_out();
    render_rec_page_words();
    port_page_words_begin();
    pad_state.pressed = 0;
    set_cursor_color();
    draw_page_arrows();
    draw_left();
    draw_page();
    draw_behind();
    gfx_end_frame();
    port_page_words_end();
    take_moves();
}

/* ---- the pause menu's two rows ---- */

static void open_on(Page first) {
    port_glide_reset(&row_glide);
    port_glide_reset(&figure_glide);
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
    if (x < box.x || x >= box.end || y < top || y >= top + rows * pitch) {
        return -1;
    }
    return (y - top) / pitch;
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
