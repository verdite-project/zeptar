// The extended stats' looks: port/ui/stats_view.h
//
// Places are the game's 320 x 240 screen's; `left` is where that screen begins on the canvas (a wide picture has more
// columns on both sides of it).
#include "stats_view.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "hud_art.h"
#include "hud_canvas.h"
#include "player_menu.h"
#include "stats_sheet.h"

extern "C" {
#include <port/controls.h>
#include <port/stats.h>
extern unsigned int port_vblank_count;
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

namespace {

using hud::Canvas;
using hud::Font;
using hud::Ink;

int screen_left(const Canvas &canvas) {
    return (canvas.width() - 320) / 2;
}

// ---- The Stats key ------------------------------------------------------------------------------------------------

bool selects_range(std::string_view binding) {
    for (int slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        if (binding == port_controls_binding(PORT_ACT_SELECT_RANGE, slot)) {
            return true;
        }
    }
    return false;
}

// what turns the pages on `screen`, for the input used last; empty for nothing bound
std::string stats_binding(int screen) {
    for (int slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        const std::string name = port_controls_binding(PORT_ACT_STATS, slot);
        if (!name.empty() && name.starts_with("Pad ") == player_menu::prompts_on_pad() &&
            !(port_stats_range_screen(screen) && selects_range(name))) {
            return name;
        }
    }
    return "";
}

// the page to show of `count` over `screen` (0: the game's own), logged as it turns
int offer_pages(int screen, int count) {
    static int last;
    const int shown = port_stats_offer(screen, count);
    if (shown != last && port_stats_logging()) {
        port_log("[stats] page %d of %d over %s\n", shown, count, port_stats_focus_name(screen));
    }
    last = shown;
    return shown;
}

// ---- The equip screen: its two columns of figures change in place ---------------------------------------------------

constexpr int equip_rows = 7;

struct EquipPage {
    std::string heading; // at the top
    const char *name;    // what the prompt that leads to it says
    std::vector<StatsFigure> figures;
    std::vector<StatsNote> lines;
};

void add_figure_pages(std::vector<EquipPage> &pages, const std::string &heading, const char *name,
                      const std::vector<StatsFigure> &figures) {
    for (size_t from = 0; from < figures.size(); from += equip_rows) {
        const size_t to = std::min(figures.size(), from + equip_rows);
        pages.push_back({heading, from == 0 ? name : "MORE", {figures.begin() + long(from), figures.begin() + long(to)}, {}});
    }
}

void add_line_pages(std::vector<EquipPage> &pages, const std::string &heading, const char *name,
                    const std::vector<StatsNote> &notes) {
    std::vector<StatsNote> lines;
    for (const StatsNote &note : notes) {
        for (const std::string &line : hud::wrap(Font::page, note.text, 128)) {
            lines.push_back({note.ink, line});
        }
    }
    for (size_t from = 0; from < lines.size(); from += equip_rows) {
        const size_t to = std::min(lines.size(), from + equip_rows);
        pages.push_back({heading, from == 0 ? name : "MORE", {}, {lines.begin() + long(from), lines.begin() + long(to)}});
    }
}

std::vector<StatsFigure> of_groups(const StatsSheet &sheet, std::initializer_list<StatsGroup> groups) {
    std::vector<StatsFigure> out;
    for (StatsGroup group : groups) {
        std::copy_if(sheet.figures.begin(), sheet.figures.end(), std::back_inserter(out),
                     [group](const StatsFigure &figure) { return figure.group == group; });
    }
    return out;
}

std::vector<EquipPage> equip_pages(const StatsSheet &sheet) {
    std::vector<EquipPage> pages;
    std::vector<StatsFigure> gear = of_groups(sheet, {StatsGroup::gear, StatsGroup::health});
    std::vector<StatsFigure> rest = of_groups(sheet, {StatsGroup::attribute, StatsGroup::more});
    // (a weapon of more elements than fit: what is left over goes with the rest)
    while (gear.size() > equip_rows) {
        rest.insert(rest.begin(), gear[gear.size() - 2]);
        gear.erase(gear.end() - 2);
    }
    add_figure_pages(pages, sheet.against, "COMPARE", gear);
    add_figure_pages(pages, "DEFENSES", "DEFENSES", of_groups(sheet, {StatsGroup::element, StatsGroup::magic}));
    add_figure_pages(pages, "ATTRIBUTES", "ATTRIBUTES", rest);
    add_line_pages(pages, "NOTES", "NOTES", sheet.notes);
    add_line_pages(pages, "SPECIAL", "SPECIAL", sheet.special);
    return pages;
}

void draw_equip_page(Canvas &canvas, int left, const EquipPage &page) {
    canvas.text_right(Font::page, left + 294, 27, page.heading, Ink::title);
    int y = 46;
    for (const StatsFigure &figure : page.figures) {
        canvas.text(Font::page, left + 167, y, figure.label, Ink::dim);
        canvas.text_right(Font::page, left + 250, y, figure.value, Ink::text);
        canvas.text_right(Font::page, left + 294, y, figure.change, figure.change_ink);
        y += 14;
    }
    for (const StatsNote &line : page.lines) {
        canvas.text(Font::page, left + 167, y, line.text, line.ink);
        y += 14;
    }
}

void draw_equip(Canvas &canvas, const StatsSheet &sheet) {
    const std::vector<EquipPage> pages = equip_pages(sheet);
    const int left = screen_left(canvas), shown = offer_pages(sheet.screen, int(pages.size()));
    if (pages.empty()) {
        return;
    }
    if (shown > 0) {
        draw_equip_page(canvas, left, pages[size_t(shown) - 1]);
    }
    hud::prompt(canvas, left + 214, 200, stats_binding(sheet.screen),
                size_t(shown) < pages.size() ? pages[size_t(shown)].name : "BACK");
}

// ---- The other screens: a page of its own in the game's window ------------------------------------------------------

constexpr int page_rows = 10, page_columns_apart = 138;

// a row of a page: one or two figures, or words
struct PageRow {
    std::vector<StatsFigure> figures;
    StatsNote words{Ink::text, ""};
};

void add_words(std::vector<PageRow> &rows, const std::vector<StatsNote> &notes) {
    for (const StatsNote &note : notes) {
        for (const std::string &line : hud::wrap(Font::page, note.text, 264)) {
            rows.push_back({{}, {note.ink, line}});
        }
    }
}

// the figures in two columns, down the first and then the second, as many pages as they take
void add_figures(std::vector<PageRow> &rows, const std::vector<StatsFigure> &figures) {
    for (size_t from = 0; from < figures.size();) {
        const size_t count = std::min(figures.size() - from, size_t(page_rows) * 2), high = (count + 1) / 2;
        for (size_t i = 0; i < high; i++) {
            PageRow row{{figures[from + i]}, {Ink::text, ""}};
            if (i + high < count) {
                row.figures.push_back(figures[from + i + high]);
            }
            rows.push_back(std::move(row));
        }
        from += count;
    }
}

// `more` after `rows`: under a free row where all of it fits on the page begun, else on the next page
void append(std::vector<PageRow> &rows, const std::vector<PageRow> &more) {
    const size_t used = rows.size() % page_rows;
    if (more.empty()) {
        return;
    }
    if (used != 0) {
        rows.resize(used + 1 + more.size() <= page_rows ? rows.size() + 1 : rows.size() + page_rows - used);
    }
    rows.insert(rows.end(), more.begin(), more.end());
}

std::vector<PageRow> sheet_rows(const StatsSheet &sheet) {
    std::vector<PageRow> rows, notes, special;
    add_figures(rows, sheet.figures);
    add_words(notes, sheet.notes);
    if (!sheet.special.empty()) {
        special.push_back({{}, {Ink::title, "SPECIAL"}});
        add_words(special, sheet.special);
    }
    append(rows, notes);
    append(rows, special);
    return rows;
}

void draw_page_row(Canvas &canvas, int left, int y, const PageRow &row) {
    int x = left + 28;
    for (const StatsFigure &figure : row.figures) {
        canvas.text(Font::page, x, y, figure.label, Ink::dim);
        canvas.text_right(Font::page, x + 92, y, figure.value, Ink::text);
        canvas.text_right(Font::page, x + 124, y, figure.change, figure.change_ink);
        x += page_columns_apart;
    }
    canvas.text(Font::page, left + 28, y, row.words.text, row.words.ink);
}

void draw_page(Canvas &canvas, const StatsSheet &sheet) {
    const std::vector<PageRow> rows = sheet_rows(sheet);
    const int count = int(rows.size() + page_rows - 1) / page_rows, left = screen_left(canvas);
    const int shown = offer_pages(sheet.screen, count);
    const std::string key = stats_binding(sheet.screen);
    if (count == 0) {
        return;
    }
    if (shown == 0) {
        hud::prompt(canvas, left + 214, 222, key, "FIGURES");
        return;
    }
    hud::window(canvas, left + 16, 16, 288, 208, 235);
    canvas.text(Font::page, left + 28, 26, sheet.title, Ink::title);
    canvas.text(Font::page, left + 28, 40, sheet.against, Ink::dim);
    if (count > 1) {
        canvas.text_right(Font::page, left + 292, 26, std::to_string(shown) + "/" + std::to_string(count), Ink::dim);
    }
    const size_t from = size_t(shown - 1) * page_rows;
    for (size_t i = from; i < std::min(rows.size(), from + page_rows); i++) {
        draw_page_row(canvas, left, 58 + 13 * int(i - from), rows[i]);
    }
    hud::prompt(canvas, left + 226, 200, key, shown < count ? "MORE" : "CLOSE");
}

// ---- In play: the item held up --------------------------------------------------------------------------------------

constexpr int card_width = 112, card_rows = 12;
// under the gauges, and at the screen's last lines: the item comes up between them, nearer or farther
constexpr int held_name_y = 48, held_card_y = 64, held_description_y = 218;

// its rows, the attributes two to one
std::vector<PageRow> card_content(const StatsSheet &sheet) {
    std::vector<PageRow> rows;
    for (const StatsFigure &figure : sheet.figures) {
        const bool half = figure.group == StatsGroup::attribute;
        if (half && !rows.empty() && rows.back().figures.size() == 1 && rows.back().figures[0].group == figure.group) {
            rows.back().figures.push_back(figure);
        } else {
            rows.push_back({{figure}, {Ink::text, ""}});
        }
    }
    for (const StatsNote &note : sheet.notes) {
        for (const std::string &line : hud::wrap(Font::page, note.text, card_width - 14)) {
            rows.push_back({{}, {note.ink, line}});
        }
    }
    return rows;
}

void draw_card_row(Canvas &canvas, int x, int y, const PageRow &row) {
    for (size_t i = 0; i < row.figures.size(); i++) {
        const StatsFigure &figure = row.figures[i];
        const int at = x + int(i) * 52, width = figure.group == StatsGroup::attribute ? 46 : card_width - 14;
        canvas.text(Font::page, at, y, figure.label, Ink::dim);
        canvas.text_right(Font::page, at + width, y, figure.value, Ink::text);
    }
    canvas.text(Font::page, x, y, row.words.text, row.words.ink);
}

// the rows from `from` that one window holds, at x
void draw_card_window(Canvas &canvas, int x, const std::vector<PageRow> &rows, size_t from) {
    const size_t to = std::min(rows.size(), from + card_rows);
    // (whole tiles of the game's window, which is 4 high at the least)
    const int height = std::max(64, (8 + 12 * int(to - from) + 8 + 15) / 16 * 16);
    hud::window(canvas, x, held_card_y, card_width, height, 120);
    for (size_t i = from; i < to; i++) {
        draw_card_row(canvas, x + 7, held_card_y + 8 + 12 * int(i - from), rows[i]);
    }
}

// its name over the item and what it does under it; a piece of equipment's figures at the right, the rest at the left
void draw_held(Canvas &canvas, const StatsSheet &sheet) {
    const int middle = canvas.width() / 2;
    (void)offer_pages(sheet.screen, 0);
    canvas.text_middle(Font::page, middle, held_name_y, sheet.title, Ink::text); // (orange is lost on a brown floor)
    // (the disc's are a line each; a mod's may be longer: up from the last line)
    const std::vector<std::string> lines = hud::wrap(Font::page, sheet.description, 288);
    int y = held_description_y - 12 * (int(lines.size()) - 1);
    for (const std::string &line : lines) {
        canvas.text_middle(Font::page, middle, y, line, Ink::text);
        y += 12;
    }
    const std::vector<PageRow> rows = card_content(sheet);
    if (!rows.empty()) {
        draw_card_window(canvas, canvas.width() - 6 - card_width, rows, 0);
    }
    if (rows.size() > card_rows) {
        draw_card_window(canvas, 6, rows, card_rows);
    }
}

// ---- The marks on the game's own pages ------------------------------------------------------------------------------

// shop_draw_*_list draw row i's name at y 48 + 36 i, its figures ending at x 285 (the trades' at 261). The rows come from
// the menu's own list, so the marks follow the scroll exactly
void draw_shop_marks(Canvas &canvas) {
    const StatsShopRows rows = stats_shop_rows();
    const int right = screen_left(canvas) + (rows.trade ? 261 : 285);
    for (size_t i = 0; i < rows.worn.size(); i++) {
        if (rows.worn[i]) {
            canvas.text_right(Font::page, right, 48 + 36 * int(i), "EQUIPPED", Ink::good);
        }
    }
}

// the equip screen's item panel (menu_equip_draw_item_panel) says nothing of a weapon taking both hands: it is written
// in the panel's empty lower right part (x 189 .. 294), over the Stats key's prompt
void draw_two_handed(Canvas &canvas) {
    if (!stats_two_handed_shown()) {
        return;
    }
    int y = 171;
    for (const char *line : {"TWO-HANDED", "NO SHIELD"}) {
        canvas.text_middle(Font::page, screen_left(canvas) + 241, y, line, Ink::text);
        y += 13;
    }
}

} // namespace

void stats_view_draw(Canvas &canvas) {
    draw_two_handed(canvas); // (its own setting: with the figures off too)
    draw_shop_marks(canvas);
    const StatsSheet sheet = stats_sheet_now();
    switch (sheet.layout) {
    case StatsSheet::Layout::none:
        (void)offer_pages(sheet.screen, 0);
        break;
    case StatsSheet::Layout::equip:
        draw_equip(canvas, sheet);
        break;
    case StatsSheet::Layout::page:
        draw_page(canvas, sheet);
        break;
    case StatsSheet::Layout::held:
        draw_held(canvas, sheet);
        break;
    }
}

// ---- --stats-shot ---------------------------------------------------------------------------------------------------

namespace {
std::vector<unsigned int> shot_vblanks;
size_t shot_next;
char shot_name[64];
} // namespace

int stats_view_parse_option(int argc, char **argv, int *i) {
    if (std::strcmp(argv[*i], "--stats-shot") != 0 || *i + 1 >= argc) {
        return 0;
    }
    char text[1024];
    std::snprintf(text, sizeof text, "%s", argv[++*i]);
    for (char *item = std::strtok(text, ","); item != nullptr; item = std::strtok(nullptr, ",")) {
        shot_vblanks.push_back((unsigned int)std::strtoul(item, nullptr, 10));
    }
    return 1;
}

bool stats_view_has_shots() {
    return !shot_vblanks.empty();
}

const char *stats_view_shot_due() {
    if (shot_next >= shot_vblanks.size() || port_vblank_count < shot_vblanks[shot_next]) {
        return nullptr;
    }
    std::snprintf(shot_name, sizeof shot_name, "stats_%06u", shot_vblanks[shot_next]);
    return shot_name;
}

void stats_view_shot_done() {
    shot_next++;
}
