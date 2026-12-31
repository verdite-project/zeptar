/*
 * The pages of ST.EXE's menus that the Japanese program lays out in its own way, not only with other places (those are
 * the tables of game/st_release.c): the area list, the equip info and a creature's page, each one page where the North
 * American program has two to turn (docs/DISCS.md). The first two functions stand in front of the game's own
 * (CMakeLists.txt); with the North American disc they call them. Main thread.
 */
#include "st_release.h"

#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <kf/lib/port_area_room.h>
#include <kf/lib/port_book.h>
#include <kf/lib/port_hook.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <game/core/data.h>
#include <game/gfx/gfx.h>
#include <game/menu/menu.h>
#include <game/save/card.h>
#include <game/ui/text.h>
#include <port/disc_release.h>

#include "../port/automap/automap_tower.h"
#include "release_text.h"

/* the game's own (src/game/menu/menu_draw.c, creature_book_draw.c) */
void st_menu_area_info_draw(void);
void st_menu_creature_book_draw(void);

#define MODE_ENTRY 2 /* MenuScratch.mode in the creature book: a creature's page */
#define MODE_ITEM 2  /* ... and in the equip info: one item, or a ring's magic */
#define LIST_MAGIC 10

int st_release_has_single_pages(void) {
    return port_disc_release()->language == PORT_LANGUAGE_JAPANESE;
}

static void set_ink(CVECTOR *ink, int r, int g, int b, int cd) {
    ink->r = (u8)r;
    ink->g = (u8)g;
    ink->b = (u8)b;
    ink->cd = (u8)cd;
}

/* the cursor's colour at this moment of its blink */
static void set_cursor_ink(void) {
    MenuScratch *sp = MENU_SCRATCH;
    const int level = sp->blink_phase < 16 ? 8 - sp->blink_phase : sp->blink_phase - 24;

    sp->blink_level = (u16)level;
    set_ink(&sp->cursor_color, level * 4 + 96, level * 2 + 48, 0, sp->cursor_color.cd);
}

/* ---- The area list: where the player is and what was found on the left, every area on the right; no arrows ---- */

#define AREA_WORLDS 90 /* MenuMapScratch.ids: a world's name from here on, */
#define AREA_NO_WORLD 99 /* one none of whose areas was seen */
#define AREA_UNSEEN 89

typedef struct {
    CVECTOR *words, *numbers;
} AreaInks;

static void draw_area_row(int id, int y) {
    MenuScratch *sp = MENU_SCRATCH;
    const int is_here = id == area_state.area || (id >= AREA_WORLDS && id == sp->state.map.current);
    const AreaInks inks = { &sp->style[is_here ? 2 : 0], &sp->style[is_here ? 6 : 4] };

    if (id >= AREA_WORLDS) {
        ui_draw_text(MESSAGE(id == AREA_NO_WORLD ? MSG_WORLD_UNKNOWN : MSG_WORLD_NAMES - AREA_WORLDS + id), 168, (u16)y,
            inks.words);
        return;
    }
    if (id == AREA_UNSEEN) {
        ui_draw_text(MESSAGE(MSG_AREA_UNKNOWN), 192, (u16)y, inks.words);
        return;
    }
    ui_draw_text(MESSAGE(MSG_AREA_NAMES + id), 192, (u16)y, inks.words);
    ui_draw_number((u16)amap_kill_percent(id, game_progress.area_kills[id]) | DIGITS(3), 246, (u16)y, inks.numbers);
    ui_draw_glyph(80, 276, (u16)y, inks.words); /* per cent */
}

/* "found / all there are" */
static void draw_found(int found, int all, int y, const AreaInks *inks) {
    ui_draw_number((u16)found | DIGITS(3), 76, (u16)y, inks->numbers);
    ui_draw_glyph(15, 110, (u16)y, inks->words);
    ui_draw_number((u16)all | DIGITS(3), 118, (u16)y, inks->numbers);
}

static void draw_area_figures(void) {
    MenuScratch *sp = MENU_SCRATCH;
    const AreaInks inks = { &sp->style[0], &sp->style[4] };
    const u32 minutes = (u32)viewer.play_seconds / 60;
    int i;

    ui_draw_text(MESSAGE(MSG_AREA_INFO_LABELS), 32, 52, &sp->style[2]);
    for (i = 1; i < 5; i++) {
        ui_draw_text(MESSAGE(MSG_AREA_INFO_LABELS + i), 32, (u16)(i * 32 + 52), &sp->style[2]);
    }
    if (sp->state.map.current != -1) {
        ui_draw_text(MESSAGE(MSG_WORLD_NAMES - AREA_WORLDS + sp->state.map.current), 60, 68, inks.words);
    }
    ui_draw_text(AREA_NAME(area_state.area), 108, 68, inks.words);
    draw_found(viewer.cunes_found, 99, 100, &inks);
    draw_found(viewer.items_found, 265, 132, &inks);
    draw_found(viewer.creatures_killed, 630, 164, &inks);
    ui_draw_number((u16)(minutes / 60) | DIGITS(2), 96, 196, inks.numbers);
    ui_draw_glyph(27, 120, 196, inks.words);
    ui_draw_number((u16)(minutes % 60 / 10) | DIGITS(1), 128, 196, inks.numbers);
    ui_draw_number((u16)(minutes % 10) | DIGITS(1), 138, 196, inks.numbers);
}

static void draw_japanese_area_info(void) {
    MenuScratch *sp = MENU_SCRATCH;
    RECT figures = { 28, 48, 128, 168 }, list = { 164, 48, 128, 168 };
    unsigned int i;

    area_info_list_shown = 1; /* (the loop scrolls the list only on its page) */
    KF_PORT_HOOK(menu_screen, PORT_MENU_AREA_INFO);
    gfx_begin_frame();
    set_ink(&sp->style[0], 72, 72, 72, 57);
    set_ink(&sp->style[4], 72, 72, 72, 41);
    set_ink(&sp->style[2], 98, 66, 48, 57);
    set_ink(&sp->style[6], 98, 66, 48, 41);
    set_ink(&sp->border_color, 96, 64, 48, 0);
    for (i = 0; i < sizeof sp->state.map.ids / sizeof sp->state.map.ids[0]; i++) {
        draw_area_row(sp->state.map.ids[i], (int)i * 16 + 52);
    }
    draw_area_figures();
    ui_add_draw_mode(1, 0, 0);
    ui_draw_rect_outline(&figures, &sp->border_color, 257, 1);
    ui_draw_rect_outline(&list, &sp->border_color, 257, 1);
    ui_draw_window(16, 36, 288, 192);
    gfx_flip();
    menu_draw_backdrop();
    gfx_draw_ot();
}

void menu_area_info_draw(void) {
    if (!st_release_has_single_pages()) {
        st_menu_area_info_draw();
        return;
    }
    draw_japanese_area_info();
}

/* ---- The equip info: the figure or an item, its figures, its attributes ---- */

/* the 640-wide pages' colours */
static void set_wide_page_inks(void) {
    MenuScratch *sp = MENU_SCRATCH;

    set_ink(&sp->style[0], 80, 80, 80, 73);
    set_ink(&sp->style[4], 80, 80, 80, 49);
    set_cursor_ink();
}

int st_release_draw_equip_info(void) {
    MenuScratch *sp = MENU_SCRATCH;

    if (!st_release_has_single_pages()) {
        return 0;
    }
    KF_PORT_HOOK(menu_screen, PORT_MENU_EQUIP_INFO);
    gfx_begin_frame();
    pad_state.pressed = 0;
    set_wide_page_inks();
    if (sp->mode != MODE_ITEM) {
        menu_equip_info_draw_slots();
    } else if (sp->list_kind != LIST_MAGIC) {
        menu_equip_info_draw_item();
    } else {
        menu_equip_info_draw_magic();
    }
    st_release_draw_part(ST_RELEASE_FIGURES);
    menu_equip_info_draw_stats();
    st_release_draw_part(ST_RELEASE_ATTRIBUTES);
    menu_equip_info_draw_attributes();
    st_release_draw_part(ST_RELEASE_WHOLE);
    ui_draw_panel(8, 8, 300, 224);
    ui_draw_panel(308, 8, 196, 224);
    ui_draw_panel(504, 8, 128, 224);
    menu_draw_background();
    gfx_end_frame();
    return 1;
}

/* ---- The creature book: a creature's words, figures and attributes ---- */

static void draw_japanese_book_entry(void) {
    MenuScratch *sp = MENU_SCRATCH;
    DVECTOR tex = { 960, 446 }, clut = { 560, 498 };
    DVECTOR words = { RELEASE_BOOK_WORDS_X, RELEASE_BOOK_WORDS_Y };
    const int kind = sp->state.book.kinds[sp->scroll * 5 + sp->cursor];

    KF_PORT_HOOK(menu_focus, PORT_FOCUS_BOOK_ENTRY, kind);
    pad_state.pressed = 0;
    ui_add_draw_mode(1, 0, 0);
    sp->style[0].cd |= 0x80; /* (the names' own font) */
    ui_draw_text(BOOK_NAME(sp->state.book.names, kind), 32, 16, &sp->style[0]);
    sp->style[0].cd &= 0x7f;
    ui_draw_cell_grid(&words, &tex, &clut, &sp->style[0], 0xf0005);
    KF_PORT_HOOK(book_text, kind, &sp->style[0]);
    release_draw_book_figures(BOOK_FIGURES(sp->state.book.entries, kind), &sp->style[0], &sp->style[4]);
    setRECT(&sp->image_rect, 55, 32, 230, 115);
    ui_draw_rect_outline(&sp->image_rect, &sp->style[0], 513, 1);
    ui_add_draw_mode(0, 0, 0);
    ui_draw_image(&sp->image_rect, &sp->state.book.image, NULL, NULL, 16);
    ui_draw_panel(24, 12, 292, 216);
    ui_draw_panel(324, 12, 292, 216);
}

void menu_creature_book_draw(void) {
    if (!st_release_has_single_pages() || MENU_SCRATCH->mode != MODE_ENTRY) {
        st_menu_creature_book_draw();
        return;
    }
    KF_PORT_HOOK(menu_screen, PORT_MENU_CREATURE_BOOK);
    gfx_begin_frame();
    set_wide_page_inks();
    draw_japanese_book_entry();
    menu_draw_background();
    gfx_end_frame();
}
