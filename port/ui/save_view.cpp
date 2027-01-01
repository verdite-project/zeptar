// The Load, Save and New Game screens' look: port/ui/save_view.h
//
// The panel, its boxes and the question are the game's memory card screen's (decomp src/game/save/card_screen_draw.c):
// ui_draw_panel's border, 2 wide at the sides and 1 at the top and bottom, a box of one line round each row, the focused one's
// glowing. Places are the 4:3 screen's 320 x 240; `left` is where that screen begins on the canvas.
#include "save_view.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string_view>

#include "hud_art.h"
#include "ui_text.h"

#include <port/ui_text.h>

extern "C" {
#include "../platform/save_file.h"
}

namespace player_menu {

namespace {

using hud::Canvas;
using hud::Colour;
using hud::Font;
using hud::Ink;

struct Box {
    int x, y, w, h;
    bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

constexpr Colour border{44, 44, 54}, idle{64, 64, 64}, inside{5, 5, 7}, asking{32, 32, 32};
constexpr Colour shade{0, 0, 0, 150}, behind_prompts{0, 0, 0, 170}, behind_question{0, 0, 0, 120};
constexpr int line_h = 12;
constexpr Box panel{16, 6, 288, 206};
constexpr Box picture_box{186, 32, 110, 84};
constexpr int right_edge = 296, title_x = 26, title_y = 11, where_x = 124, where_y = 14;
constexpr int facts_y = 118, help_x = 24, help_y = 198, help_w = 272;
constexpr int rows_x = 24, rows_y = 32, row_w = 156, row_h = 38, row_pitch = 40, row_inset = 6;
constexpr int rows_end = rows_y + SaveSheet::rows_shown * row_pitch;
constexpr int arrow_w = 11, arrow_h = 4, arrow_x = 163;
constexpr int prompts_y = 218, prompt_h = 16, prompts_w = 316, prompt_gap = 10, prompt_gap_least = 4;
constexpr int question_w = 256, question_edge = 12, question_words = question_w - 2 * question_edge, question_line = 13;
constexpr int choice_w = 48, choice_apart = 72;

void outline(Canvas &canvas, const Box &box, Colour colour) {
    canvas.fill(box.x, box.y, box.w, 1, colour);
    canvas.fill(box.x, box.y + box.h - 1, box.w, 1, colour);
    canvas.fill(box.x, box.y + 1, 1, box.h - 2, colour);
    canvas.fill(box.x + box.w - 1, box.y + 1, 1, box.h - 2, colour);
}

Box moved(const Box &box, int left) {
    return {box.x + left, box.y, box.w, box.h};
}

// the card screen's cursor: brighter and darker about once a second
Colour glow(uint64_t now_ms) {
    constexpr int half_ms = 533;
    const int at = int(now_ms % (2 * half_ms)), up = at < half_ms ? at : 2 * half_ms - at; // 0 .. half_ms
    const int strength = 200 + 55 * up / half_ms;
    return {uint8_t(strength), uint8_t(strength * 3 / 5), uint8_t(strength / 4)};
}

// ---- Places ---------------------------------------------------------------------------------------------------------

Box row_box(int place) {
    return {rows_x, rows_y + place * row_pitch, row_w, row_h};
}

// an arrow's own pixels and a few around them, for the pointer
constexpr Box arrow_up{arrow_x - 6, rows_y - 9, arrow_w + 12, 9}, arrow_down{arrow_x - 6, rows_end - 2, arrow_w + 12, 9};

// The question's box and what is in it, from its top
struct QuestionPlaces {
    std::vector<hud::Words> lines;
    Box box{}, typed{};
    int lines_y = 0;
    Box choices[2]{};
};

QuestionPlaces places_of(const SaveQuestion &question) {
    QuestionPlaces places;
    for (const hud::Words &words : question.lines) {
        for (const std::string &line : hud::wrap(Font::page, words.text, question_words)) {
            places.lines.push_back({words.ink, hud::cut_short(Font::page, line, question_words)});
        }
    }
    const int lines_h = int(places.lines.size()) * question_line, typed_h = question.typed ? 24 : 0;
    const int h = 22 + typed_h + lines_h + (question.typed ? 4 : 20);
    places.box = {160 - question_w / 2, panel.y + (panel.h - h) / 2, question_w, h};
    places.typed = {places.box.x + question_edge, places.box.y + 22, question_words, 18};
    places.lines_y = places.box.y + 22 + typed_h;
    for (int i = 0; i < 2; i++) {
        places.choices[i] = {160 - choice_apart / 2 + i * choice_apart - choice_w / 2, places.lines_y + lines_h + 1, choice_w, 16};
    }
    return places;
}

int prompt_width(const SavePrompt &prompt) {
    int width = 3 + hud::text_width(Font::page, prompt.words);
    for (const std::string &button : prompt.buttons) {
        width += hud::button_width(button) + 1;
    }
    return width;
}

// each prompt's place, in the middle: closer together where there is not room enough
std::vector<Box> prompt_places(const std::vector<SavePrompt> &prompts) {
    int width = 0;
    for (const SavePrompt &prompt : prompts) {
        width += prompt_width(prompt);
    }
    const int gaps = std::max(int(prompts.size()) - 1, 1);
    const int gap = std::clamp((prompts_w - width) / gaps, prompt_gap_least, prompt_gap);
    int x = 160 - (width + gap * (int(prompts.size()) - 1)) / 2;
    std::vector<Box> places;
    for (const SavePrompt &prompt : prompts) {
        places.push_back({x, prompts_y, prompt_width(prompt), prompt_h});
        x += places.back().w + gap;
    }
    return places;
}

// ---- Drawing --------------------------------------------------------------------------------------------------------

// `line` in `w`: its right words whole, its left ones in the room beside them, passing by when they are longer (moving: for
// how long) or cut short
void draw_line(Canvas &canvas, int x, int y, int w, const SaveLine &line, std::optional<uint64_t> moving_ms) {
    const int beside = line.right.empty() ? 0 : hud::text_width(Font::page, line.right) + 6, room = std::max(w - beside, 0);
    canvas.text(Font::page, x, y, moving_ms ? hud::passing(Font::page, line.left, room, *moving_ms)
                                            : hud::cut_short(Font::page, line.left, room), line.left_ink);
    canvas.text_right(Font::page, x + w, y, line.right, line.right_ink);
}

void draw_row(Canvas &canvas, const Box &box, const SaveRow &row, std::optional<uint64_t> focused_ms, uint64_t now_ms) {
    outline(canvas, box, focused_ms ? glow(now_ms) : idle);
    int y = box.y + 1;
    for (const SaveLine &line : row.lines) {
        draw_line(canvas, box.x + row_inset, y, box.w - 2 * row_inset, line, focused_ms);
        y += line_h;
    }
}

void draw_arrow(Canvas &canvas, int x, int y, bool up, Colour colour) {
    for (int i = 0; i < arrow_h; i++) {
        canvas.fill(x + arrow_w / 2 - i, up ? y + i : y + arrow_h - 1 - i, 2 * i + 1, 1, colour);
    }
}

struct Title {
    const char *art, *words;
};

Title title_of(SaveTitle title) {
    switch (title) {
    case SaveTitle::load: return {"title-load", "Load"};
    case SaveTitle::save: return {"title-save", "Save"};
    case SaveTitle::new_game: return {"title-new-game", "New Game"};
    }
    return {"", ""};
}

// the disc's carved title where it is in the menus' language, else words
void draw_title(Canvas &canvas, int left, const Title &title) {
    if (port_menu_language() != port_disc_release()->language || !hud::art_at(canvas, left + title_x, title_y, title.art)) {
        canvas.text(Font::page, left + title_x, where_y, ui_text::shown(title.words), Ink::text);
    }
}

void draw_facts(Canvas &canvas, int left, const std::vector<SaveLine> &facts) {
    const int x = left + picture_box.x, w = picture_box.w;
    int y = facts_y;
    for (const SaveLine &fact : facts) {
        const bool one_line = hud::text_width(Font::page, fact.left) + hud::text_width(Font::page, fact.right) + 4 <= w;
        if (!one_line) { // (a long value: under its name)
            draw_line(canvas, x, y, w, {fact.left, "", fact.left_ink, fact.right_ink}, std::nullopt);
            y += line_h;
        }
        draw_line(canvas, x, y, w, {one_line ? fact.left : "", fact.right, fact.left_ink, fact.right_ink}, std::nullopt);
        y += line_h;
    }
}

void draw_question(Canvas &canvas, int left, const SaveQuestion &question, uint64_t now_ms) {
    const QuestionPlaces places = places_of(question);
    const Box box = moved(places.box, left);
    canvas.fill(left + panel.x + 2, panel.y + 1, panel.w - 4, panel.h - 2, behind_question);
    canvas.fill(box.x, box.y, box.w, box.h, asking);
    outline(canvas, box, idle);
    canvas.text(Font::page, box.x + question_edge, box.y + 6, question.ask, Ink::text);
    if (question.typed) {
        const Box typed = moved(places.typed, left);
        std::string_view end = *question.typed; // (of a long name its end, where the typing is)
        while (hud::text_width(Font::page, end) > typed.w - 14) {
            end.remove_prefix(1);
        }
        outline(canvas, typed, glow(now_ms));
        const int caret = canvas.text(Font::page, typed.x + 5, typed.y + 3, end, Ink::text);
        canvas.fill(caret + 1, typed.y + 3, 1, 11, glow(now_ms));
    }
    int y = places.lines_y;
    for (const hud::Words &line : places.lines) {
        canvas.text(Font::page, box.x + question_edge, y, line.text, line.ink);
        y += question_line;
    }
    for (int i = 0; i < 2 && !question.typed; i++) {
        const Box choice = moved(places.choices[i], left);
        canvas.text_middle(Font::page, choice.x + choice.w / 2, choice.y + 2, ui_text::shown(i == 0 ? "YES" : "NO"),
                           question.choice == i ? Ink::hot : Ink::dim);
    }
}

void draw_prompts(Canvas &canvas, int left, const std::vector<SavePrompt> &prompts) {
    const std::vector<Box> places = prompt_places(prompts);
    for (size_t i = 0; i < prompts.size(); i++) {
        int x = left + places[i].x;
        for (const std::string &button : prompts[i].buttons) {
            x += hud::button(canvas, x, prompts_y, button) + 1;
        }
        canvas.text(Font::page, x + 3, prompts_y + 2, prompts[i].words, Ink::text);
    }
}

// ---- Pictures -------------------------------------------------------------------------------------------------------

// w x h pixels of RGBA fitted into the picture's box in their own shape, each pixel the mean of those it covers
ArtImage fitted_picture(const unsigned char *rgba, int w, int h) {
    constexpr int box_w = picture_box.w - 2, box_h = picture_box.h - 2;
    const bool wide = w * box_h > h * box_w;
    ArtImage out;
    out.width = wide ? box_w : std::max(w * box_h / h, 1);
    out.height = wide ? std::max(h * box_w / w, 1) : box_h;
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
    for (int y = 0; y < out.height; y++) {
        const int top = y * h / out.height, bottom = std::max((y + 1) * h / out.height, top + 1);
        for (int x = 0; x < out.width; x++) {
            const int from = x * w / out.width, to = std::max((x + 1) * w / out.width, from + 1);
            unsigned sum[3] = {0, 0, 0};
            for (int v = top; v < bottom; v++) {
                for (int u = from; u < to; u++) {
                    for (int c = 0; c < 3; c++) {
                        sum[c] += rgba[(size_t(v) * size_t(w) + size_t(u)) * 4 + size_t(c)];
                    }
                }
            }
            uint8_t *pixel = &out.rgba[(size_t(y) * size_t(out.width) + size_t(x)) * 4];
            for (int c = 0; c < 3; c++) {
                pixel[c] = uint8_t(sum[c] / unsigned((bottom - top) * (to - from)));
            }
            pixel[3] = 255;
        }
    }
    return out;
}

std::optional<ArtImage> read_picture(const SavePicture &picture) {
    int w = 0, h = 0;
    if (picture.from == SavePicture::From::play) {
        const unsigned char *kept = save_thumb_kept(&w, &h);
        return kept != nullptr ? std::optional(fitted_picture(kept, w, h)) : std::nullopt;
    }
    if (picture.from != SavePicture::From::file) {
        return std::nullopt;
    }
    const std::unique_ptr<unsigned char, decltype(&std::free)> pixels(save_thumb_read(picture.path.c_str(), &w, &h), std::free);
    return pixels != nullptr ? std::optional(fitted_picture(pixels.get(), w, h)) : std::nullopt;
}

} // namespace

SaveSpot save_spot_at(const SaveSheet &sheet, int x, int y) {
    using Kind = SaveSpot::Kind;
    const std::vector<Box> prompts = prompt_places(sheet.prompts);
    for (size_t i = 0; i < prompts.size(); i++) {
        if (prompts[i].has(x, y)) {
            return {Kind::prompt, int(i)};
        }
    }
    if (sheet.question) {
        const QuestionPlaces places = places_of(*sheet.question);
        for (int i = 0; i < 2 && !sheet.question->typed; i++) {
            if (places.choices[i].has(x, y)) {
                return {Kind::choice, i};
            }
        }
        return {};
    }
    for (int i = 0; i < int(sheet.rows.size()); i++) {
        if (row_box(i).has(x, y)) {
            return {Kind::row, sheet.first + i};
        }
    }
    if (sheet.first > 0 && arrow_up.has(x, y)) {
        return {Kind::scroll_up, 0};
    }
    if (sheet.more_below && arrow_down.has(x, y)) {
        return {Kind::scroll_down, 0};
    }
    return {};
}

uint64_t SaveView::focused_for(const SaveSheet &sheet, uint64_t now_ms) {
    std::string focus = std::to_string(int(sheet.title)) + sheet.where + "/" + std::to_string(sheet.focus) + sheet.help.text;
    if (focus != focus_) {
        focus_ = std::move(focus);
        focus_since_ms_ = now_ms;
    }
    return now_ms - focus_since_ms_;
}

void SaveView::draw_picture(Canvas &canvas, int left, const SavePicture &picture) {
    if (picture.from == SavePicture::From::nowhere) {
        return;
    }
    if (picture.from != shown_.from || picture.path != shown_.path || picture.version != shown_.version) {
        shown_ = picture;
        picture_ = read_picture(picture);
    }
    const Box box = moved(picture_box, left);
    canvas.fill(box.x, box.y, box.w, box.h, {0, 0, 0});
    if (picture_) {
        canvas.picture(*picture_, box.x + (box.w - picture_->width) / 2, box.y + (box.h - picture_->height) / 2);
    } else {
        canvas.text_middle(Font::page, box.x + box.w / 2, box.y + box.h / 2 - line_h / 2, ui_text::shown("NO PICTURE"), Ink::dim);
    }
    outline(canvas, box, idle);
}

void SaveView::draw(Canvas &canvas, const SaveSheet &sheet, uint64_t now_ms) {
    const int left = (canvas.width() - 320) / 2;
    const uint64_t focused_ms = focused_for(sheet, now_ms);

    canvas.fill(0, 0, canvas.width(), hud::rows, shade);
    canvas.fill(left + panel.x, panel.y + panel.h, panel.w, hud::rows - panel.y - panel.h, behind_prompts); // (the pause menu)
    canvas.fill(left + panel.x, panel.y, panel.w, panel.h, border);
    canvas.fill(left + panel.x + 2, panel.y + 1, panel.w - 4, panel.h - 2, inside);
    draw_title(canvas, left, title_of(sheet.title));
    const int count_w = sheet.count.empty() ? 0 : hud::text_width(Font::page, sheet.count) + 12;
    canvas.text_right(Font::page, left + right_edge, where_y, sheet.count, Ink::text);
    canvas.text_right(Font::page, left + right_edge - count_w, where_y,
                      hud::passing(Font::page, sheet.where, right_edge - where_x - count_w, focused_ms), Ink::text);

    for (int i = 0; i < int(sheet.rows.size()); i++) {
        const bool focused = sheet.first + i == sheet.focus;
        draw_row(canvas, moved(row_box(i), left), sheet.rows[size_t(i)], focused ? std::optional(focused_ms) : std::nullopt, now_ms);
    }
    if (sheet.first > 0) {
        draw_arrow(canvas, left + arrow_x, rows_y - arrow_h - 1, true, glow(now_ms));
    }
    if (sheet.more_below) {
        draw_arrow(canvas, left + arrow_x, rows_end - 1, false, glow(now_ms));
    }
    draw_picture(canvas, left, sheet.picture);
    draw_facts(canvas, left, sheet.facts);
    canvas.text(Font::page, left + help_x, help_y, hud::passing(Font::page, sheet.help.text, help_w, focused_ms), sheet.help.ink);
    if (sheet.question) {
        draw_question(canvas, left, *sheet.question, now_ms);
    }
    draw_prompts(canvas, left, sheet.prompts);
}

} // namespace player_menu
