/* The menus' letters with a disc of another release (game/release_text.h) */
#include "release_text.h"

#include <kf/lib/null.h>
#include <game/ui/text.h>
#include <port/controls.h>
#include <port/disc_release.h>

/* the game's own (src/game/ui/text.c and ui_draw.c, src/versus/ui/text.c and ui_draw.c) */
void st_ui_draw_image(RECT *r, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int mode);
void st_ui_draw_rect_outline(RECT *r, CVECTOR *color, u16 border, u16 semi);
void st_ui_draw_panel(int x, int y, int w, int h);
void st_ui_draw_glyph(u16 c, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_text(u16 *s, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_number(u32 num, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_number_fixed(u32 num, u16 x, u16 y, CVECTOR *color);

#define GAME_GRID_CELLS 125 /* ui_draw_cell_grid's: 25 rows of 5 */
#define TEXT_END 0xffff
#define LINE_BREAK 0
#define SECOND_FONT 0x80 /* CVECTOR cd: the second font picture */

static int is_translated(void) {
    return port_disc_release()->language != PORT_LANGUAGE_ENGLISH;
}

/* the fonts whose letters stand otherwise than the program has them */
static int has_other_letters(const ReleasePage *page) {
    return is_translated() && page->font == PORT_FONT_WIDE;
}

/* ---- Places ---- */

/* the attributes' columns: whether (x, y) is one of theirs, moved if so */
static int move_attribute(const ReleasePage *page, ReleaseThing thing, DVECTOR *at) {
    enum { NUMBER_ACROSS = 28, NUMBER_DOWN = 1 }; /* a number, from its name */
    const int is_number = thing == RELEASE_NUMBER;
    int count, i, x, y;
    const ReleaseColumns *columns = release_columns(&count);

    for (i = 0; i < count; i++) {
        const ReleaseColumns *c = &columns[i];
        const int from = is_number ? c->number_x : 0;

        if (c->screen != 0 && c->screen != page->screen) {
            continue;
        }
        if (port_attribute_place(at->vx - c->x - from, at->vy, c->across, &x, &y)) {
            at->vx = (short)(c->to_x + x + (is_number ? NUMBER_ACROSS : 0));
            at->vy = (short)(y + (is_number ? NUMBER_DOWN : 0));
            return 1;
        }
    }
    return 0;
}

/* the move of what the program draws at (x, y), or NULL */
static const ReleaseMove *move_of(const ReleasePage *page, ReleaseThing thing, int x, int y) {
    int count, i;
    const ReleaseMove *moves = page->screen == PORT_MENU_CARD ? release_card_moves(&count) : release_moves(&count);

    for (i = 0; i < count; i++) {
        const ReleaseMove *m = &moves[i];

        if (m->thing == thing && m->x == x && y >= m->first_y && y <= (m->last_y != 0 ? m->last_y : m->first_y) &&
            (m->screen == 0 || m->screen == page->screen)) {
            return m;
        }
    }
    return NULL;
}

/* moves `at` where the release has the thing; 0: it has none there */
static int move(const ReleasePage *page, ReleaseThing thing, DVECTOR *at) {
    const ReleaseMove *m;

    if ((thing == RELEASE_WORDS || thing == RELEASE_NUMBER) && page->font == PORT_FONT_WIDE &&
        move_attribute(page, thing, at)) {
        return 1;
    }
    m = move_of(page, thing, at->vx, at->vy);
    if (m == NULL) {
        return 1;
    }
    at->vx = m->to_x;
    at->vy = (short)(at->vy + m->down);
    return m->to_x != RELEASE_NOWHERE;
}

/* ---- Letters ---- */

static void draw_letter(const ReleasePage *page, unsigned int code, int x, int y, const CVECTOR *color) {
    const PortFontCell cell = port_font_cell(port_disc_release()->language, page->font, code);
    POLY_FT4 *p = (POLY_FT4 *)page->packet->cur;
    const int is_second = (color->cd & SECOND_FONT) != 0;

    if (cell.w == 0 || page->packet->end < (u_long *)(p + 1)) {
        return;
    }
    page->packet->cur = (u_long *)(p + 1);
    setUV4(p, cell.u, cell.v, cell.u + cell.w, cell.v, cell.u, cell.v + cell.h, cell.u + cell.w, cell.v + cell.h);
    p->x0 = p->x2 = (short)x;
    p->x1 = p->x3 = (short)(x + cell.drawn_w);
    p->y0 = p->y1 = (short)y;
    p->y2 = p->y3 = (short)(y + cell.drawn_h);
    setRGB0(p, color->r, color->g, color->b);
    p->tpage = GetTPage(0, color->cd & 3, is_second ? 896 : 960, 256);
    p->clut = GetClut(560, is_second ? page->second_clut_y : 495);
    setlen(p, 9);
    setcode(p, 0x2e);
    addPrim(page->ot, p);
}

/* the width of the first line */
static int line_width(const ReleasePage *page, const u16 *s, int across) {
    int width = 0;

    for (; *s != TEXT_END && *s != LINE_BREAK; s++) {
        width += *s < port_font_first_wide(page->font) ? across / 2 : across;
    }
    return width;
}

/* where the words start that the program draws at `at`; 0: they are not drawn */
static int place(const ReleasePage *page, const u16 *s, CVECTOR *color, DVECTOR *at) {
    const int across = (color->cd & 0x7c) >> 2, x = at->vx, y = at->vy;
    int count, i, message;
    const ReleasePlace *places = page->screen == PORT_MENU_CARD ? release_card_places(&count) : release_places(&count);

    for (i = 0; i < count; i++) {
        const ReleasePlace *p = &places[i];

        if (p->font != page->font || x < p->from_x || x > p->to_x) {
            continue;
        }
        for (message = 0; message < p->count; message++) {
            if (release_message(p->first + message) != s) {
                continue;
            }
            at->vx = (short)(p->edge == RELEASE_LEFT     ? p->at
                            : p->edge == RELEASE_CENTRE ? p->at - line_width(page, s, across) / 2
                                                        : p->at - line_width(page, s, across));
            at->vy = (short)(y + p->down);
            if (p->also != NULL) {
                p->also(y, color);
            }
            return 1;
        }
    }
    return move(page, RELEASE_WORDS, at);
}

void ui_draw_text(u16 *s, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();
    const int across = (color->cd & 0x7c) >> 2;
    int at_x, at_y;

    if (is_translated()) {
        DVECTOR at = { (short)x, (short)y };

        if (!place(&page, s, color, &at)) {
            return;
        }
        x = (u16)at.vx;
        y = (u16)at.vy;
    }
    at_x = x;
    at_y = y;
    if (!has_other_letters(&page)) {
        st_ui_draw_text(s, x, y, color);
        return;
    }
    while (*s != TEXT_END) {
        if (*s == LINE_BREAK) {
            at_x = x;
            at_y += port_font_line(port_disc_release()->language, page.font);
            s += 2; /* (the code after a break is no letter) */
            continue;
        }
        draw_letter(&page, *s, at_x, at_y, color);
        at_x += *s < port_font_first_wide(page.font) ? across / 2 : across;
        s++;
    }
}

/* ---- Figures: pounds to kilograms ---- */

/* the signs of a weight ("12.3lb"), which the program draws by their code */
typedef enum { UNIT_NONE, UNIT_POINT, UNIT_POUND } Unit;

static const struct {
    PortFont font;
    u16 code;
    Unit unit;
} unit_signs[] = {
    { PORT_FONT_PAGE, 78, UNIT_POINT }, { PORT_FONT_PAGE, 108, UNIT_POUND },  { PORT_FONT_WIDE, 18, UNIT_POINT },
    { PORT_FONT_WIDE, 53, UNIT_POUND },
};

typedef void (*DrawNumber)(u32 num, u16 x, u16 y, CVECTOR *color);

/* the number drawn last, and the sign after it: whether it is a weight is known only with the next number */
static struct {
    DrawNumber draw;
    u32 number;
    u16 x, y;
    u16 row; /* the y the program drew it at */
    CVECTOR color;
    u_long *first, *end; /* its packets */
    Unit sign;
} last;

static Unit unit_of(PortFont font, u16 code) {
    unsigned int i;

    for (i = 0; i < sizeof unit_signs / sizeof unit_signs[0]; i++) {
        if (unit_signs[i].font == font && unit_signs[i].code == code) {
            return unit_signs[i].unit;
        }
    }
    return UNIT_NONE;
}

/* packets already in the list draw nothing */
static void blank_packets(u_long *first, const u_long *end) {
    POLY_FT4 *p;

    for (p = (POLY_FT4 *)first; (u_long *)(p + 1) <= end; p++) {
        p->x1 = p->x2 = p->x3 = p->x0;
        p->y1 = p->y2 = p->y3 = p->y0;
    }
}

static u32 with_value(u32 number, int value) {
    return (number & 0xffff0000) | (u16)value;
}

/* the whole number of a figure in tenths again, as the figure is; returns the number after its point */
static u32 draw_whole_again(int tenths, u32 after) {
    blank_packets(last.first, last.end);
    last.draw(with_value(last.number, tenths / 10), last.x, last.y, &last.color);
    last.sign = UNIT_NONE;
    return with_value(after, tenths % 10);
}

static void draw_number(DrawNumber draw, u32 num, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();
    DVECTOR at = { (short)x, (short)y };
    const int is_drawn = move(&page, RELEASE_NUMBER, &at);
    const int is_after_point = last.row == y && last.sign == UNIT_POINT;

    if (is_after_point) {
        num = draw_whole_again(port_kilogram_tenths((s16)last.number * 10 + (s16)num), num);
    }
    if (!is_drawn) {
        return;
    }
    x = (u16)at.vx;
    if (is_after_point) {
        draw(num, x, (u16)at.vy, color);
        return;
    }
    last.draw = draw;
    last.number = num;
    last.x = x;
    last.row = y;
    y = (u16)at.vy;
    last.y = y;
    last.color = *color;
    last.sign = UNIT_NONE;
    last.first = release_page().packet->cur;
    draw(num, x, y, color);
    last.end = release_page().packet->cur;
}

static void draw_other_number(u32 num, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();
    PortNumberLetter letters[PORT_NUMBER_LETTERS];
    const int zero = 4;
    const int count = port_number_letters(num, zero, color->cd >> 2, letters);
    int i;

    for (i = 0; i < count; i++) {
        draw_letter(&page, letters[i].code, x + letters[i].x, y, color);
    }
}

void ui_draw_number(u32 num, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();

    if (!is_translated()) {
        st_ui_draw_number(num, x, y, color);
        return;
    }
    draw_number(has_other_letters(&page) ? draw_other_number : st_ui_draw_number, num, x, y, color);
}

void ui_draw_number_fixed(u32 num, u16 x, u16 y, CVECTOR *color) {
    if (!is_translated()) {
        st_ui_draw_number_fixed(num, x, y, color);
        return;
    }
    draw_number(st_ui_draw_number_fixed, num, x, y, color);
}

static void draw_sign(const ReleasePage *page, u16 c, int x, int y, CVECTOR *color) {
    if (has_other_letters(page)) {
        draw_letter(page, c, x, y, color);
    } else {
        st_ui_draw_glyph(c, (u16)x, (u16)y, color);
    }
}

void release_draw_tenths(int tenths, int digits, int x, int y, CVECTOR *color) {
    enum { WIDE_POINT = 18 };
    const ReleasePage page = release_page();
    const int across = color->cd >> 2, point_x = x + digits * across;

    draw_other_number((u32)(tenths / 10) | DIGITS(digits), (u16)x, (u16)y, color);
    draw_sign(&page, WIDE_POINT, point_x, y, color);
    draw_other_number((u32)(tenths % 10) | DIGITS(1), (u16)(point_x + across), (u16)y, color);
}

void ui_draw_glyph(u16 c, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();
    DVECTOR at = { (short)x, (short)y };
    Unit unit;

    if (!is_translated()) {
        st_ui_draw_glyph(c, x, y, color);
        return;
    }
    unit = unit_of(page.font, c);
    if (unit == UNIT_POUND) {
        return; /* (a kanji's place in the release's font) */
    }
    if (unit != UNIT_NONE) {
        last.sign = unit;
    }
    if (move(&page, RELEASE_SIGN, &at)) {
        draw_sign(&page, c, at.vx, at.vy, color);
    }
}

/* ---- The pages' titles ---- */

/* a picture as it is on the disc, but for the question's buttons: those that confirm and go back now */
static void draw_picture(RECT *r, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int mode) {
    PortButtonPicture button;

    if (port_button_picture(port_disc_release()->language, port_controls_circle_confirms(), tex->vx, tex->vy, &button)) {
        DVECTOR picture = { button.x, button.y }, colors = { clut->vx, button.clut_y };

        st_ui_draw_image(r, &picture, &colors, color, mode);
        return;
    }
    st_ui_draw_image(r, tex, clut, color, mode);
}

void ui_draw_image(RECT *r, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int mode) {
    PortTitlePart parts[PORT_TITLE_PARTS];
    const int count = port_title_parts(port_disc_release()->language, tex->vx, tex->vy, parts);
    const ReleasePage page = release_page();
    DVECTOR at = { r->x, r->y };
    int i;

    if (!is_translated()) {
        draw_picture(r, tex, clut, color, mode);
        return;
    }
    if (!move(&page, RELEASE_PICTURE, &at)) {
        return;
    }
    if (count < 0) {
        RECT moved = { at.vx, at.vy, r->w, r->h };

        st_ui_draw_image(&moved, tex, clut, color, mode);
        return;
    }
    for (i = 0; i < count; i++) {
        RECT part = { (short)(at.vx + parts[i].across), at.vy, parts[i].w, r->h };
        DVECTOR from = { parts[i].x, parts[i].y };

        draw_picture(&part, &from, clut, color, mode);
    }
}

/* ---- The cursors ---- */

void ui_draw_rect_outline(RECT *r, CVECTOR *color, u16 border, u16 semi) {
    const ReleasePage page = release_page();
    const ReleaseMove *m = is_translated() ? move_of(&page, RELEASE_OUTLINE, r->x, r->y) : NULL;
    RECT moved = *r;

    if (m != NULL) {
        moved.x = m->to_x;
        moved.y = (short)(r->y + m->down);
        moved.w = m->w != 0 ? m->w : r->w;
        moved.h = m->h != 0 ? m->h : r->h;
    }
    st_ui_draw_rect_outline(&moved, color, border, semi);
}

/* ---- The boxes around a question ---- */

void ui_draw_panel(int x, int y, int w, int h) {
    /* those the Japanese program has at other places, or wider: h 0, as high as the program's */
    static const struct {
        s16 x, y;
        RECT japanese;
    } boxes[] = {
        { 168, 144, { 140, 150, 360, 40 } }, /* menu_draw_button_prompt */
        { 120, 110, { 100, 110, 380, 35 } }, /* menu_vs_setup_draw_notice */
        { 100, 110, { 100, 110, 380, 0 } },  /* menu_vs_setup_draw_no_item_notice */
        { 120, 100, { 120, 100, 360, 0 } },  /* menu_vs_setup_draw_choice */
    };
    unsigned int i;

    if (is_translated() && x == 16 && y == 36) {
        release_draw_card_frame(x, y, w, h);
        return;
    }
    for (i = 0; is_translated() && i < sizeof boxes / sizeof boxes[0]; i++) {
        const RECT *box = &boxes[i].japanese;

        if (boxes[i].x == x && boxes[i].y == y) {
            st_ui_draw_panel(box->x, box->y, box->w, box->h != 0 ? box->h : h);
            return;
        }
    }
    st_ui_draw_panel(x, y, w, h);
}

/* ---- The grid of words ---- */

void release_lay_word_grid(int x, int y, int rows) {
    const PortWordGrid *grid = port_word_grid(port_disc_release()->language);
    StPacketBuffer *packet = release_page().packet;
    POLY_FT4 *cells = (POLY_FT4 *)packet->cur - GAME_GRID_CELLS;
    int i, u, v, used;

    if (grid == NULL || (u_long *)cells < packet->start) {
        return;
    }
    u = cells[0].u0;
    v = cells[0].v0;
    used = grid->columns * rows;
    blank_packets((u_long *)(cells + used), packet->cur);
    for (i = 0; i < used; i++) {
        POLY_FT4 *p = &cells[i];
        const int cell_u = u + i % grid->columns * grid->w, cell_v = v + i / grid->columns * grid->h;
        const int cell_x = x + i % grid->columns * grid->across, cell_y = y + i / grid->columns * grid->down;

        setUV4(p, cell_u, cell_v, cell_u + grid->w, cell_v, cell_u, cell_v + grid->h, cell_u + grid->w,
            cell_v + grid->h);
        p->x0 = p->x2 = (short)cell_x;
        p->x1 = p->x3 = (short)(cell_x + grid->drawn_w);
        p->y0 = p->y1 = (short)cell_y;
        p->y2 = p->y3 = (short)(cell_y + grid->h);
    }
}
