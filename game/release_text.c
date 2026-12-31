/* The menus' letters with a disc of another release (game/release_text.h) */
#include "release_text.h"

#include <kf/lib/null.h>
#include <game/ui/text.h>
#include <port/disc_release.h>

/* the game's own (src/game/ui/text.c and ui_draw.c, src/versus/ui/text.c and ui_draw.c) */
void st_ui_draw_image(RECT *r, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int mode);
void st_ui_draw_panel(int x, int y, int w, int h);
void st_ui_draw_glyph(u16 c, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_text(u16 *s, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_number(u32 num, u16 x, u16 y, CVECTOR *color);
void st_ui_draw_number_fixed(u32 num, u16 x, u16 y, CVECTOR *color);

#define GAME_GRID_CELLS (25 * 5) /* ui_draw_cell_grid's */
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

/* where the words start that the program draws at (`x`, `y`) */
static DVECTOR place(const ReleasePage *page, const u16 *s, int x, int y, int across) {
    DVECTOR at = { (short)x, (short)y };
    int count, i, message;
    const ReleasePlace *places = release_places(&count);

    for (i = 0; i < count; i++) {
        const ReleasePlace *p = &places[i];

        if (p->font != page->font || x < p->from_x || x > p->to_x) {
            continue;
        }
        for (message = 0; message < p->count; message++) {
            if (release_message(p->first + message) != s) {
                continue;
            }
            at.vx = (short)(p->edge == RELEASE_LEFT     ? p->at
                            : p->edge == RELEASE_CENTRE ? p->at - line_width(page, s, across) / 2
                                                        : p->at - line_width(page, s, across));
            at.vy = (short)(y + p->down);
            return at;
        }
    }
    return at;
}

void ui_draw_text(u16 *s, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();
    const int across = (color->cd & 0x7c) >> 2;
    int at_x, at_y;

    if (is_translated()) {
        const DVECTOR at = place(&page, s, x, y, across);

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

/* ---- Figures: pounds and feet to kilograms and centimetres ---- */

/* the signs between the numbers of a weight ("12.3lb") and a height ("5'11''"), which the program draws by their code */
typedef enum { UNIT_NONE, UNIT_POINT, UNIT_POUND, UNIT_FEET, UNIT_INCHES } Unit;

static const struct {
    PortFont font;
    u16 code;
    Unit unit;
} unit_signs[] = {
    { PORT_FONT_PAGE, 78, UNIT_POINT }, { PORT_FONT_PAGE, 108, UNIT_POUND },  { PORT_FONT_WIDE, 18, UNIT_POINT },
    { PORT_FONT_WIDE, 53, UNIT_POUND }, { PORT_FONT_WIDE, 55, UNIT_FEET },    { PORT_FONT_WIDE, 54, UNIT_INCHES },
};

typedef void (*DrawNumber)(u32 num, u16 x, u16 y, CVECTOR *color);

/* the number drawn last, and the sign after it: whether it is a weight is known only with the next number */
static struct {
    DrawNumber draw;
    u32 number;
    u16 x, y;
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

/* the number before the point again, and the one after it, of a figure in tenths */
static void draw_tenths(int tenths, u32 after, u16 x, u16 y, CVECTOR *color, DrawNumber draw) {
    blank_packets(last.first, last.end);
    last.draw(with_value(last.number, tenths / 10), last.x, last.y, &last.color);
    draw(with_value(after, tenths % 10), x, y, color);
    last.sign = UNIT_NONE;
}

static void draw_number(DrawNumber draw, u32 num, u16 x, u16 y, CVECTOR *color) {
    if (last.sign == UNIT_POINT && last.y == y) {
        draw_tenths(port_kilogram_tenths((s16)last.number * 10 + (s16)num), num, x, y, color, draw);
        return;
    }
    if (last.sign == UNIT_FEET && last.y == y) {
        draw_tenths(release_creature_height(), DIGITS(1), x, y, color, draw);
        return;
    }
    last.draw = draw;
    last.number = num;
    last.x = x;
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

void ui_draw_glyph(u16 c, u16 x, u16 y, CVECTOR *color) {
    const ReleasePage page = release_page();
    Unit unit;

    if (!is_translated()) {
        st_ui_draw_glyph(c, x, y, color);
        return;
    }
    unit = unit_of(page.font, c);
    if (unit == UNIT_POUND || unit == UNIT_INCHES) {
        return; /* (a kanji's place in the release's font) */
    }
    if (unit != UNIT_NONE) {
        last.sign = unit;
    }
    if (unit == UNIT_FEET) {
        c = 18; /* the point */
    }
    if (has_other_letters(&page)) {
        draw_letter(&page, c, x, y, color);
    } else {
        st_ui_draw_glyph(c, x, y, color);
    }
}

/* ---- The pages' titles ---- */

void ui_draw_image(RECT *r, DVECTOR *tex, DVECTOR *clut, CVECTOR *color, int mode) {
    PortTitlePart parts[PORT_TITLE_PARTS];
    const int count = port_title_parts(port_disc_release()->language, tex->vx, tex->vy, parts);
    int i;

    if (count < 0) {
        st_ui_draw_image(r, tex, clut, color, mode);
        return;
    }
    for (i = 0; i < count; i++) {
        RECT at = { (short)(r->x + parts[i].across), r->y, parts[i].w, r->h };
        DVECTOR from = { parts[i].x, parts[i].y };

        st_ui_draw_image(&at, &from, clut, color, mode);
    }
}

/* ---- The boxes around a question ---- */

void ui_draw_panel(int x, int y, int w, int h) {
    /* those the Japanese program has at other places, or wider: h 0, as high as the program's */
    static const struct {
        s16 x, y;
        RECT japanese;
    } boxes[] = {
        { 168, 144, { 140, 150, 360, 40 } }, /* menu_draw_button_prompt */
        { 120, 110, { 100, 110, 380, 0 } },  /* menu_vs_setup_draw_notice */
        { 100, 110, { 100, 110, 380, 0 } },  /* menu_vs_setup_draw_no_item_notice */
        { 120, 100, { 120, 100, 360, 0 } },  /* menu_vs_setup_draw_choice */
    };
    unsigned int i;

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
