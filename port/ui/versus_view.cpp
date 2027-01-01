// Versus mode's controls window, its pause menu's CONTROLS line and its menus' button prompts (port/ui/versus_view.h).
//
// The words are in that mode's own menu font. A button is drawn as the input used last has it: a key of the keyboard or a
// controller's button, in the look the other prompts use (key_caps.h, pad_glyphs.h). In a match of two players the second
// one's are the second controller's, or without one the keys'.
//
// Places are the mode's 640 x 240 screen's, whose columns are half as wide as its rows are high: the button pictures are
// drawn twice as wide.
#include "versus_view.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "hud_art.h"
#include "hud_canvas.h"
#include "ui_text.h"
#include "player_menu.h"

extern "C" {
#include <port/names.h>
#include <port/versus.h>

#include "../platform/controls_int.h"
#include "../render/render.h"
}

namespace {

using hud::Canvas;
using hud::Font;
using hud::Ink;

int screen_left(const Canvas &canvas) {
    return (canvas.width() - 640) / 2;
}

int controllers() {
    int n = 0;
    SDL_free(SDL_GetGamepads(&n));
    return n;
}

// player's buttons are shown as a controller's
bool on_pad(int player) {
    return player == 0 ? player_menu::prompts_on_pad() : controllers() >= 2;
}

// ---- Buttons --------------------------------------------------------------------------------------------------------

enum class Where { menu, fight };

// what is bound to player's button (PAD_), or to the directions given together
std::vector<std::string> bindings_of(int player, unsigned int pad, Where where) {
    static const unsigned int directions[] = {PAD_UP, PAD_LEFT, PAD_DOWN, PAD_RIGHT};
    const bool controller = on_pad(player), menu = where == Where::menu;
    std::vector<std::string> names;
    for (unsigned int one : directions) {
        if (pad & one) {
            names.emplace_back(port_controls_versus_name(player, one, menu, controller));
        }
    }
    if (names.empty()) {
        names.emplace_back(port_controls_versus_name(player, pad, menu, controller));
    }
    // (one picture for a pair)
    if (names == std::vector<std::string>{"Pad dpup", "Pad dpdown"}) {
        return {"Pad dpupdown"};
    }
    if (names == std::vector<std::string>{"Pad dpleft", "Pad dpright"}) {
        return {"Pad dpleftright"};
    }
    return names;
}

int buttons_width(const std::vector<std::string> &names) {
    int width = 2 * int(names.size()) - 2;
    for (const std::string &name : names) {
        width += hud::button_width(name, 2);
    }
    return width;
}

// where the next thing would go
int draw_buttons(Canvas &canvas, int x, int y, const std::vector<std::string> &names) {
    for (const std::string &name : names) {
        x += hud::button(canvas, x, y, name, 2) + 2;
    }
    return x - 2;
}

// ---- The prompts ----------------------------------------------------------------------------------------------------

struct Prompt {
    unsigned int pad;
    const char *words;
};

std::vector<Prompt> screen_prompts(int screen) {
    switch (screen) {
    case PORT_VERSUS_SCREEN_SETUP:
        return {{PAD_CROSS, "CHOOSE"}, {PAD_TRIANGLE, "CONTROLS"}, {PAD_CIRCLE, "BACK"}};
    case PORT_VERSUS_SCREEN_ANSWER:
    case PORT_VERSUS_SCREEN_ITEMS:
        return {{PAD_CROSS, "CHOOSE"}, {PAD_CIRCLE, "BACK"}};
    case PORT_VERSUS_SCREEN_NOTICE:
        return {{PAD_CROSS, "CONTINUE"}};
    case PORT_VERSUS_SCREEN_CREATURES:
        return {{PAD_CROSS, "CHOOSE"}, {PAD_TRIANGLE, "DETAILS"}, {PAD_SELECT, "MOVES"}, {PAD_CIRCLE, "BACK"}};
    case PORT_VERSUS_SCREEN_HOLDING:
        return {{PAD_UP | PAD_DOWN, "MOVE"}, {PAD_CROSS, "PLACE"}, {PAD_CIRCLE, "REMOVE"}};
    case PORT_VERSUS_SCREEN_ENTRY:
        return {{PAD_L1, "PAGE 1"}, {PAD_R1, "PAGE 2"}, {PAD_SELECT, "MOVES"}, {PAD_CIRCLE, "BACK"}};
    case PORT_VERSUS_SCREEN_PAUSE:
        return {{PAD_CROSS, "CHOOSE"}, {PAD_START, "CONTINUE"}};
    case PORT_VERSUS_SCREEN_QUESTION:
        return {{PAD_CROSS, "CHOOSE"}};
    default:
        return {};
    }
}

// a line of them along the screen's bottom, in its middle
void draw_prompts(Canvas &canvas, const std::vector<Prompt> &prompts) {
    constexpr int gap = 20, y = 223;
    if (prompts.empty()) {
        return;
    }
    int width = gap * (int(prompts.size()) - 1);
    for (const Prompt &one : prompts) {
        width += buttons_width(bindings_of(0, one.pad, Where::menu)) + 6 + hud::text_width(Font::wide, ui_text::shown(one.words));
    }
    int x = (canvas.width() - width) / 2;
    canvas.fill(x - 16, y - 1, width + 32, hud::rows - y + 1, {0, 0, 0, 200});
    for (const Prompt &one : prompts) {
        x = draw_buttons(canvas, x, y, bindings_of(0, one.pad, Where::menu)) + 6;
        x = canvas.text(Font::wide, x, y + 3, ui_text::shown(one.words), Ink::text) + gap;
    }
}

// ---- The window: the controls ---------------------------------------------------------------------------------------

struct Control {
    unsigned int pad;
    const char *words, *note;
    const char *short_note; // beside two players' buttons
};

std::vector<Control> controls_listed(bool paused) {
    std::vector<Control> list;
    if (port_versus_2d()) {
        list = {{PAD_LEFT | PAD_RIGHT, "MOVE", "TO AND FROM THE OPPONENT", "TO AND FROM THE OTHER"},
                {PAD_UP | PAD_DOWN, "CIRCLE", "AROUND THE OPPONENT", "AROUND THE OTHER"}};
    } else {
        list = {{PAD_UP | PAD_DOWN, "WALK", "", ""},
                {PAD_LEFT | PAD_RIGHT, "TURN", "", ""},
                {PAD_R1, "FACE", "HOLD TO TURN TO THE OPPONENT", "TURN TO THE OPPONENT"}};
    }
    list.push_back({PAD_TRIANGLE, "ATTACK", "THEN GUARD FOR ATTACK 2", "THEN GUARD FOR ATTACK 2"});
    list.push_back({PAD_SQUARE, "SPECIAL", "WHEN THE LOWER GAUGE IS FULL", "WHEN THE GAUGE IS FULL"});
    list.push_back({PAD_CIRCLE, "GUARD", "HOLD - NOT AGAINST SPECIALS", "NOT AGAINST SPECIALS"});
    if (!paused) {
        list.push_back({PAD_START, "PAUSE", "", ""});
    }
    return list;
}

void draw_controls(Canvas &canvas, int left, int creatures) {
    const bool two = port_versus_opponent() == PORT_VERSUS_2P;
    const int words_x = left + (two ? 250 : 150), note_x = left + (two ? 350 : 260);
    int y = 44;
    if (two) {
        canvas.text(Font::wide, left + 200, 24, "1P AND 2P", Ink::dim);
    }
    for (const Control &one : controls_listed(creatures == 2)) {
        for (int player = 0; player < (two ? 2 : 1); player++) {
            draw_buttons(canvas, left + 44 + 100 * player, y, bindings_of(player, one.pad, Where::fight));
        }
        canvas.text(Font::wide, words_x, y + 3, ui_text::shown(one.words), Ink::text);
        canvas.text(Font::wide, note_x, y + 3, ui_text::shown(two ? one.short_note : one.note), Ink::dim);
        y += 20;
    }
    if (creatures == 0) {
        canvas.text(Font::wide, left + 44, 192, ui_text::shown("MOVES ARE IN CREATURE SELECT AND THE PAUSE MENU"), Ink::dim);
    }
}

// ---- The window: the moves ------------------------------------------------------------------------------------------

// "then", between two buttons
int draw_then(Canvas &canvas, int x, int y) {
    for (int column = 0; column < 8; column++) {
        const int half = (7 - column) / 2;
        canvas.fill(x + column, y + 8 - half, 1, 2 * half + 1, {235, 235, 235, 255});
    }
    return x + 12;
}

std::string move_name(int move, int number) {
    std::string name = move < 3 ? "ATTACK" : "SPECIAL";
    return number == 1 ? name : name + " " + std::to_string(number);
}

// one move (an attack 0..2, a special 3..5: the first button alone, then with a second one), in a column at x
void draw_move(Canvas &canvas, int x, int y, int player, int move, int number, int damage) {
    int at = draw_buttons(canvas, x, y, bindings_of(player, move < 3 ? PAD_TRIANGLE : PAD_SQUARE, Where::fight)) + 4;
    if (move % 3 != 0) {
        at = draw_then(canvas, at, y);
        at = draw_buttons(canvas, at, y, bindings_of(player, move % 3 == 1 ? PAD_CIRCLE : PAD_CROSS, Where::fight)) + 4;
    }
    canvas.text(Font::wide, std::max(at + 4, x + 88), y + 3, ui_text::shown(move_name(move, number)), Ink::text);
    if (damage >= 0) { // (0: the opponent is immune to it)
        canvas.text_right(Font::wide, x + 262, y + 3, std::to_string(damage) + "%", Ink::text);
    }
}

// a creature's moves in a column at x
void draw_moves(Canvas &canvas, int x, const PortVersusMoves &moves, int player, const char *who) {
    const char *name = st_names_creature(moves.creature);
    int at = x, y = 64, number = 0;
    if (who[0] != 0) {
        at = canvas.text(Font::wide, x, 44, who, Ink::dim) + 12;
    }
    canvas.text(Font::wide, at, 44, name != nullptr ? name : "", Ink::title);
    for (int i = 0; i < PORT_VERSUS_MOVES; i++) {
        if (moves.has[i]) {
            number = i % 3 == 0 ? 1 : number + 1;
            draw_move(canvas, x, y, player, i, number, moves.damage[i]);
        } else if (i % 3 == 0) {
            number = 0;
            canvas.text(Font::wide, x, y + 3, ui_text::shown(i == 0 ? "NO ATTACK" : "NO SPECIAL"), Ink::dim);
        } else {
            continue;
        }
        y += 20;
    }
    if (moves.has[3]) {
        // the gauge fills by one a vblank, and a special takes its cost off a full one
        const int tenths = (moves.cost[3] * 10 + 30) / 60;
        canvas.text(Font::wide, x, y + 3, ui_text::shown("REFILLS IN " + std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " S"),
                    Ink::dim);
    }
}

bool damage_known(std::span<const PortVersusMoves> moves) {
    return std::any_of(moves.begin(), moves.end(), [](const PortVersusMoves &one) { return one.damage[0] >= 0 || one.damage[3] >= 0; });
}

// a move takes a second button
bool has_second(const PortVersusMoves &one) {
    return one.has[1] || one.has[2] || one.has[4] || one.has[5];
}

void draw_moves_page(Canvas &canvas, int left, std::span<const PortVersusMoves> moves) {
    if (damage_known(moves)) { // (a special can hit more than once)
        canvas.text(Font::wide, left + 130, 24, ui_text::shown("DAMAGE IS FOR EACH HIT"), Ink::dim);
    }
    if (std::any_of(moves.begin(), moves.end(), has_second)) {
        canvas.text(Font::wide, left + 44, 206, ui_text::shown("PRESS THE SECOND BUTTON RIGHT AFTER THE FIRST"), Ink::dim);
    }
    if (moves.size() == 2) {
        const bool two = port_versus_opponent() == PORT_VERSUS_2P;
        draw_moves(canvas, left + 44, moves[0], 0, "1P");
        draw_moves(canvas, left + 334, moves[1], two ? 1 : 0, two ? "2P" : "CPU");
    } else if (moves.size() == 1) {
        draw_moves(canvas, left + 44, moves[0], 0, "");
    }
}

void draw_window(Canvas &canvas, int page, std::span<const PortVersusMoves> moves) {
    const int left = screen_left(canvas);
    const bool controls = page == PORT_VERSUS_PAGE_CONTROLS;
    canvas.fill(0, 0, canvas.width(), hud::rows, {0, 0, 0, 120});
    hud::window(canvas, left + 24, 14, 592, 208, 235);
    canvas.text(Font::wide, left + 40, 24, ui_text::shown(controls ? "CONTROLS" : "MOVES"), Ink::title);
    if (!moves.empty()) {
        canvas.text(Font::wide, left + 540, 24, controls ? "1 / 2" : "2 / 2", Ink::dim);
    }
    if (controls) {
        draw_controls(canvas, left, int(moves.size()));
    } else {
        draw_moves_page(canvas, left, moves);
    }
    if (moves.empty()) {
        draw_prompts(canvas, {{PAD_CIRCLE, "CLOSE"}});
    } else {
        draw_prompts(canvas, {{controls ? PAD_RIGHT : PAD_LEFT, controls ? "MOVES" : "CONTROLS"}, {PAD_CIRCLE, "CLOSE"}});
    }
}

} // namespace

bool versus_view_wanted() {
    int page = 0, count = 0;
    const PortVersusMoves *moves = nullptr;
    const int screen = port_versus_screen_now(&page, &moves, &count);

    return screen != PORT_VERSUS_SCREEN_NONE;
}

void versus_view_draw(Canvas &canvas) {
    int page = 0, count = 0;
    const PortVersusMoves *moves = nullptr;
    const int screen = port_versus_screen_now(&page, &moves, &count);

    if (page != 0) {
        draw_window(canvas, page, std::span<const PortVersusMoves>(moves, size_t(count)));
    } else {
        draw_prompts(canvas, screen_prompts(screen));
    }
}
