/*
 * Item Categories (port/include/port/item_categories.h): USE ITEM's first step.
 *
 * The game's page (src/game/menu/use_item.c, menu_use_item_run) is built as menu_use_item_page_run (CMakeLists.txt),
 * and menu_use_item_run, which the pause menu calls, is here. It lists the categories of what the player has, and opens the
 * game's page with the chosen one's items alone (KF_PORT_HOOK(use_item_listed)); Back there comes back here. With the
 * setting off, or nothing to list, it is the game's page at once.
 *
 * The list is drawn as menu_use_item_draw draws the page and keeps its cursor in the same words, so the mouse finds its
 * rows as it finds the items' (st_menu_mouse.c, PORT_MENU_USE_ITEM). Its letters are the main menu's font, which is
 * loaded, so nothing is read from the disc for it; that font has no kanji for them, so in Japanese the port writes them.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/input/pad.h>
#include <game/input/pad_buttons.h>
#include <game/item/item_ids.h>
#include <game/menu/menu.h>
#include <game/menu/menu_main.h>
#include <game/sound/sound.h>
#include <game/ui/text.h>
#include <game/world/vis.h>
#include <port/controls.h>
#include <port/item_categories.h>
#include <port/items.h>
#include <port/page_words.h>
#include <port/render_record.h>
#include <port/ui_text.h>

#define ALL_ITEMS (-1)
#define FIRST_USABLE 268 /* (menu_use_item_run lists from here) */
#define TEXT_ROOM 48
#define ROW_HEIGHT 26

int menu_use_item_page_run(void);

typedef struct {
    PortItemCategory category;
    int kinds; /* different items of it */
} Row;

/* what the game's page is being opened with: from here to the list's making (st_item_categories_listed) */
static int opened_with = ALL_ITEMS;

int st_item_categories_listed(short *entries, int count) {
    int kept = 0, i;

    if (opened_with == ALL_ITEMS) {
        return count;
    }
    for (i = 0; i < count; i++) {
        if ((int)port_item_category(port_item_like(entries[i])) == opened_with) {
            entries[kept++] = entries[i];
        }
    }
    opened_with = ALL_ITEMS;
    return kept;
}

/* the page's own test (menu_use_item_run) */
static int is_listed(int item) {
    const int category = vis_table_c.types[item].category;

    return (category == 20 || category == 30) && inventory.counts[item].count != 0 &&
           inventory.counts[item].in_bag == 0;
}

static int rows_held(Row rows[PORT_ITEM_CATEGORIES]) {
    int kinds[PORT_ITEM_CATEGORIES] = { 0 };
    int item, i, count = 0;

    for (item = FIRST_USABLE; item < port_items_limit(); item++) {
        if (is_listed(item)) {
            kinds[port_item_category(port_item_like(item))]++;
        }
    }
    for (i = 0; i < PORT_ITEM_CATEGORIES; i++) {
        if (kinds[i] != 0) {
            rows[count].category = (PortItemCategory)i;
            rows[count++].kinds = kinds[i];
        }
    }
    return count;
}

static void draw_words(const char *words, int x, int y) {
    u16 codes[TEXT_ROOM];

    if (port_menu_language() == PORT_LANGUAGE_JAPANESE) {
        port_page_words(x, y, PORT_INK_TEXT, words);
        return;
    }
    port_menu_font_codes(words, codes, TEXT_ROOM);
    ui_draw_text(codes, (u16)x, (u16)y, &MENU_SCRATCH->style[0]);
}

/* the outline round the cursor's row, its light going up and down */
static void draw_cursor(void) {
    MenuScratch *sp = MENU_SCRATCH;
    int level = sp->blink_phase < 16 ? 8 - sp->blink_phase : sp->blink_phase - 24;

    sp->blink_level = level;
    sp->cursor_rect.x = 23;
    sp->cursor_rect.y = (short)(sp->cursor * ROW_HEIGHT + 69);
    sp->cursor_rect.w = 276;
    sp->cursor_rect.h = ROW_HEIGHT;
    sp->cursor_color.r = (u8)((u8)level * 4 + 96);
    sp->cursor_color.g = (u8)((u8)level * 2 + 48);
    sp->cursor_color.b = 0;
    ui_draw_rect_outline(&sp->cursor_rect, &sp->cursor_color, 257, 1);
    ui_add_draw_mode(1, 0, 0);
}

/* a word of the page's title, a picture */
static void draw_title_word(int x, int width, int picture_x) {
    MenuScratch *sp = MENU_SCRATCH;

    sp->clut_pos.vx = 544;
    sp->clut_pos.vy = 511;
    sp->rect.x = (short)x;
    sp->rect.y = 44;
    sp->rect.w = (short)width;
    sp->rect.h = 16;
    sp->tex_pos.vx = (short)picture_x;
    sp->tex_pos.vy = 448;
    ui_draw_image(&sp->rect, &sp->tex_pos, &sp->clut_pos, NULL, 3);
}

static void draw(const Row *rows, int count) {
    MenuScratch *sp = MENU_SCRATCH;
    int i;

    gfx_begin_frame();
    port_hook_menu_screen(PORT_MENU_USE_ITEM);
    sp->style[0].r = sp->style[0].g = sp->style[0].b = 72;
    sp->style[4].r = sp->style[4].g = sp->style[4].b = 72;
    sp->style[0].cd = 57;
    sp->style[4].cd = 41;
    draw_cursor();
    render_rec_page_words();
    port_page_words_begin();
    for (i = 0; i < count; i++) {
        draw_words(port_item_category_name(rows[i].category), 32, i * ROW_HEIGHT + 76);
        ui_draw_number((u32)rows[i].kinds | DIGITS(2), 274, (u16)(i * ROW_HEIGHT + 76), &sp->style[4]);
    }
    port_page_words_end();
    draw_title_word(70, 35, 624);
    draw_title_word(32, 30, 633);
    ui_draw_window(16, 36, 288, 192);
    gfx_flip();
    menu_draw_backdrop();
    gfx_draw_ot();
}

static void move_cursor(int by, int count) {
    MenuScratch *sp = MENU_SCRATCH;
    int to = sp->cursor + by;

    pad_state.pressed_repeat = 0;
    if (to >= 0 && to < count) {
        sp->cursor = (s16)to;
        sp->blink_phase = 0;
        play_cursor_sound();
    }
}

/* the row the player takes, from `cursor` on; -1: back */
static int choose(const Row *rows, int count, int cursor) {
    MenuScratch *sp = MENU_SCRATCH;
    int chosen = -1;

    sp->state.page_list.count = (s16)count; /* (the mouse's rows) */
    sp->scroll = 0;
    sp->cursor = (s16)cursor;
    sp->blink_phase = 0;
    pad_clear_input();
    for (;;) {
        if (pad_state.pressed & PAD_BUTTON_CROSS) {
            play_confirm_sound();
            chosen = sp->cursor;
            break;
        }
        if (pad_state.pressed & PAD_BUTTON_CIRCLE) {
            play_cancel_sound();
            break;
        }
        if (pad_state.pressed_repeat & PAD_BUTTON_UP) {
            move_cursor(-1, count);
        } else if (pad_state.pressed_repeat & PAD_BUTTON_DOWN) {
            move_cursor(1, count);
        }
        frame_rate_update();
        draw(rows, count);
        sp->blink_phase = (u8)((sp->blink_phase + 1) % 32);
    }
    pad_clear_input();
    return chosen;
}

/* 1: an item was used, and the menu closes */
int menu_use_item_run(void) {
    Row rows[PORT_ITEM_CATEGORIES];
    int cursor = 0;

    if (!port_item_categories_enabled() || rows_held(rows) == 0) {
        return menu_use_item_page_run();
    }
    for (;;) {
        const int count = rows_held(rows);

        if (count == 0) {
            return 0;
        }
        cursor = choose(rows, count, cursor < count ? cursor : count - 1);
        if (cursor < 0) {
            return 0;
        }
        opened_with = (int)rows[cursor].category;
        if (menu_use_item_page_run() == 1) {
            return 1;
        }
    }
}
