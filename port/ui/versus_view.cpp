// Versus mode's controls window, its pause menu's CONTROLS line and its menus' button prompts (port/ui/versus_view.h).
//
// The words are in the game's menu font (stats_look_font) at whole pixels. A button is drawn as the input used last
// has it: a key of the keyboard (a cap with its name), or the controller's picture in the look the other prompts use
// (pad_glyphs.h). In a match of two players the second one's are the second controller's, or without one the keys'.
#include "versus_view.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

#include "imgui.h"
#include "pad_glyph_fonts.h"
#include "player_menu.h"
#include "stats_view.h"

extern "C" {
#include <port/names.h>
#include <port/versus.h>

#include "../platform/controls_int.h"
#include "../render/render.h"
}

namespace {

const float LINE = 14.0f; // the font's line, in its pixels
const StatsInk WHITE = STATS_INK_TEXT, DIM = STATS_INK_DIM, GOLD = STATS_INK_TITLE;

struct Pen {
    ImDrawList *dl;
    float t; // a pixel of the font, in the picture's
    bool two; // the second player's buttons too
};

float text_width(const Pen &p, const char *s) {
    ImFont *font = stats_look_font(false);
    return font->CalcTextSizeA(LINE * p.t, FLT_MAX, 0.0f, s).x;
}

float text(const Pen &p, float x, float y, StatsInk ink, const char *s) {
    ImGuiPlatformIO &io = ImGui::GetPlatformIO();
    ImVec2 at(std::floor(x), std::floor(y));

    if (io.DrawCallback_SetSamplerNearest != nullptr) {
        p.dl->AddCallback(io.DrawCallback_SetSamplerNearest, nullptr);
    }
    p.dl->AddText(stats_look_font(true), LINE * p.t, ImVec2(at.x + p.t, at.y + p.t), IM_COL32_WHITE, s);
    p.dl->AddText(stats_look_ink(ink), LINE * p.t, at, IM_COL32_WHITE, s);
    if (io.DrawCallback_SetSamplerLinear != nullptr) {
        p.dl->AddCallback(io.DrawCallback_SetSamplerLinear, nullptr);
    }
    return text_width(p, s);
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

// a key's cap with its left edge at x, for a line of the font at y; its width
float key_cap(const Pen &p, float x, float y, std::string name) {
    float side = 13.0f * p.t, size = 9.0f * p.t, w = side, r = 2.0f * p.t;
    int arrow = name == "Up" ? 1 : name == "Down" ? 2 : name == "Left" ? 3 : name == "Right" ? 4 : 0;
    ImFont *font = ImGui::GetFont();

    if (name.rfind("Keypad ", 0) == 0) {
        name = "Num " + name.substr(7);
    } else if (name.empty()) {
        name = "-"; // (nothing bound)
    }
    ImVec2 ext = font->CalcTextSizeA(size, FLT_MAX, 0.0f, name.c_str());
    if (arrow == 0) {
        w = std::max(side, std::ceil(ext.x + 6.0f * p.t));
    }
    x = std::floor(x);
    y = std::floor(y);
    p.dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + side), IM_COL32(18, 18, 22, 235), r);
    p.dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + side), IM_COL32(150, 150, 165, 255), r, 0, std::max(1.0f, p.t * 0.6f));
    if (arrow != 0) {
        float cx = x + w * 0.5f, cy = y + side * 0.5f, a = 3.0f * p.t;
        float dx = arrow == 3 ? -a : arrow == 4 ? a : 0.0f, dy = arrow == 1 ? -a : arrow == 2 ? a : 0.0f;
        p.dl->AddTriangleFilled(ImVec2(cx + dx, cy + dy), ImVec2(cx - dx + dy, cy - dy + dx),
                                ImVec2(cx - dx - dy, cy - dy - dx), IM_COL32(235, 235, 235, 255));
    } else {
        p.dl->AddText(font, size, ImVec2(x + (w - ext.x) * 0.5f, y + (side - ext.y) * 0.5f), IM_COL32(235, 235, 235, 255),
                      name.c_str());
    }
    return w;
}

// what is bound to player's button (PAD_), or to the directions given together, at x; its width. menu: in the menus,
// else in the fight
float button(const Pen &p, float x, float y, int player, unsigned int pad, bool menu = false) {
    static const unsigned int order[] = {PAD_UP, PAD_LEFT, PAD_DOWN, PAD_RIGHT};
    bool controller = on_pad(player);
    float at = x;
    std::string names[4];
    int n = 0;

    y += p.t; // (the font's capitals are a pixel under the line's middle)
    for (unsigned int one : order) {
        if (pad & one) {
            names[n++] = port_controls_versus_name(player, one, menu, controller);
        }
    }
    if (n == 0) {
        names[n++] = port_controls_versus_name(player, pad, menu, controller);
    }
    if (n == 2 && ((names[0] == "Pad dpup" && names[1] == "Pad dpdown") ||
                   (names[0] == "Pad dpleft" && names[1] == "Pad dpright"))) {
        names[0] = names[0] == "Pad dpup" ? "Pad dpupdown" : "Pad dpleftright"; // (one picture)
        n = 1;
    }
    for (int i = 0; i < n; i++) {
        at += i > 0 ? p.t : 0.0f;
        if (controller && !names[i].empty()) {
            // (draw_pad_prompt puts the picture around its line's middle)
            at += player_menu::draw_pad_prompt(p.dl, ImVec2(at, y), 11.0f * p.t, IM_COL32_WHITE,
                                               player_menu::pad_look_now(), {names[i].c_str()}, "");
        } else {
            at += key_cap(p, at, y, names[i]);
        }
    }
    return at - x;
}

// ---- The prompts --------------------------------------------------------------------------------------------------

struct Prompt {
    unsigned int pad;
    const char *words;
};

// a line of them, its middle at cx; without draw only its width
float prompt_line(const Pen &p, float cx, float y, std::initializer_list<Prompt> line, bool shown) {
    float x = cx, begin = cx;
    for (int pass = 0; pass < 2; pass++) {
        // (first far off the picture, to know its width)
        x = begin = pass == 0 ? -100000.0f : std::floor(cx - (x - begin) * 0.5f);
        for (const Prompt &one : line) {
            x += x > begin ? 12.0f * p.t : 0.0f;
            x += button(p, x, y, 0, one.pad, true) + 4.0f * p.t;
            x += text(p, x, y, WHITE, one.words);
        }
        if (!shown) {
            break;
        }
    }
    return x - begin;
}

void draw_prompts(const Pen &p, int screen, float x0, float y0, float k) {
    float cx = x0 + 160.0f * k, y = y0 + 240.0f * k - (LINE + 1.0f) * p.t;
    auto show = [&](std::initializer_list<Prompt> prompts) {
        float w = prompt_line(p, cx, y, prompts, false);
        p.dl->AddRectFilled(ImVec2(cx - w * 0.5f - 8.0f * p.t, y - 1.5f * p.t), ImVec2(cx + w * 0.5f + 8.0f * p.t, y0 + 240.0f * k),
                            IM_COL32(0, 0, 0, 200));
        prompt_line(p, cx, y, prompts, true);
    };
    switch (screen) {
    case PORT_VERSUS_SCREEN_SETUP:
        show({{PAD_CROSS, "CHOOSE"}, {PAD_TRIANGLE, "CONTROLS"}, {PAD_CIRCLE, "BACK"}});
        break;
    case PORT_VERSUS_SCREEN_ANSWER:
    case PORT_VERSUS_SCREEN_ITEMS:
        show({{PAD_CROSS, "CHOOSE"}, {PAD_CIRCLE, "BACK"}});
        break;
    case PORT_VERSUS_SCREEN_NOTICE:
        show({{PAD_CROSS, "CONTINUE"}});
        break;
    case PORT_VERSUS_SCREEN_CREATURES:
        show({{PAD_CROSS, "CHOOSE"}, {PAD_TRIANGLE, "DETAILS"}, {PAD_SELECT, "MOVES"}, {PAD_CIRCLE, "BACK"}});
        break;
    case PORT_VERSUS_SCREEN_HOLDING:
        show({{PAD_UP | PAD_DOWN, "MOVE"}, {PAD_CROSS, "PLACE"}, {PAD_CIRCLE, "REMOVE"}});
        break;
    case PORT_VERSUS_SCREEN_ENTRY:
        show({{PAD_L1, "PAGE 1"}, {PAD_R1, "PAGE 2"}, {PAD_SELECT, "MOVES"}, {PAD_CIRCLE, "BACK"}});
        break;
    case PORT_VERSUS_SCREEN_PAUSE:
        show({{PAD_CROSS, "CHOOSE"}, {PAD_START, "CONTINUE"}});
        break;
    case PORT_VERSUS_SCREEN_QUESTION:
        show({{PAD_CROSS, "CHOOSE"}});
        break;
    }
}

// ---- The window ---------------------------------------------------------------------------------------------------

// "ATTACK" with player 1's button, and player 2's when there are two
void control(const Pen &p, float x, float y, unsigned int pad, const char *words, const char *note) {
    for (int n = 0; n < (p.two ? 2 : 1); n++) {
        button(p, x + (float)n * 74.0f * p.t, y, n, pad);
    }
    x += (p.two ? 152.0f : 84.0f) * p.t;
    text(p, x, y, WHITE, words);
    x += 58.0f * p.t;
    if (note[0] != 0) {
        text(p, x, y, DIM, note);
    }
}

// a creature's moves in a column of width w; the height taken
float draw_moves(const Pen &p, float x, float y, float w, const PortVersusMoves &m, int player, const char *who) {
    const float row = 16.0f * p.t, y0 = y;
    const char *name = st_names_creature(m.creature);
    int number = 0; // of the attack, or the special
    char line[64];

    float after = x;
    if (who[0] != 0) {
        after += text(p, x, y, DIM, who) + 6.0f * p.t;
        if (m.damage[0] >= 0 || m.damage[3] >= 0) {
            text(p, x + w - text_width(p, "DAMAGE"), y, DIM, "DAMAGE");
        }
    }
    text(p, after, y, GOLD, name != nullptr ? name : "");
    y += row + 2.0f * p.t;
    for (int i = 0; i < PORT_VERSUS_MOVES; i++) {
        if (!m.has[i]) {
            if (i % 3 == 0) {
                text(p, x, y, DIM, i == 0 ? "NO ATTACK" : "NO SPECIAL");
                y += row;
            }
            continue;
        }
        float at = x;
        at += button(p, at, y, player, i < 3 ? PAD_TRIANGLE : PAD_SQUARE) + 3.0f * p.t;
        if (i % 3 != 0) {
            float cy = std::floor(y + 6.5f * p.t), a = 2.5f * p.t; // (an arrow: then)
            p.dl->AddTriangleFilled(ImVec2(at, cy - a), ImVec2(at, cy + a), ImVec2(at + a * 1.6f, cy), IM_COL32(235, 235, 235, 255));
            at += 7.0f * p.t;
            at += button(p, at, y, player, i % 3 == 1 ? PAD_CIRCLE : PAD_CROSS) + 3.0f * p.t;
        }
        number = i % 3 == 0 ? 1 : number + 1;
        std::snprintf(line, sizeof line, number == 1 ? "%s" : "%s %d", i < 3 ? "ATTACK" : "SPECIAL", number);
        text(p, std::max(at + 2.0f * p.t, x + 24.0f * p.t), y, WHITE, line);
        if (m.damage[i] >= 0) {
            // (a special can hit more than once; 0: the opponent is immune to it)
            std::snprintf(line, sizeof line, i < 3 || m.damage[i] == 0 ? "%d%%" : "%d%% PER HIT", m.damage[i]);
            text(p, x + w - text_width(p, line), y, WHITE, line);
        }
        y += row;
    }
    if (m.has[3]) {
        // the gauge fills by one a vblank, and a special takes its cost off a full one
        int tenths = (m.cost[3] * 10 + 30) / 60;
        std::snprintf(line, sizeof line, "SPECIAL REFILLS IN %d.%d S", tenths / 10, tenths % 10);
        text(p, x, y, DIM, line);
        y += row;
    }
    return y - y0;
}

void draw_window(int w, int h, float x0, float y0, float k, const PortVersusMoves *moves, int count) {
    // the size that fits the 4:3 middle of the picture, in whole pixels
    const float W = 464.0f, H = 330.0f;
    float t = std::max(1.0f, std::floor(std::min(312.0f * k / W, 236.0f * k / H)));
    bool two = port_versus_opponent() == PORT_VERSUS_2P;
    Pen p = {ImGui::GetBackgroundDrawList(), t, two};
    const float row = 17.0f * t, width = W * t, height = (count == 0 ? H - 70.0f : H) * t;
    float x = std::floor(x0 + 160.0f * k - width * 0.5f), y = std::floor(y0 + 120.0f * k - height * 0.5f);

    p.dl->AddRectFilled(ImVec2(0, 0), ImVec2((float)w, (float)h), IM_COL32(0, 0, 0, 120));
    p.dl->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), IM_COL32(8, 10, 26, 240));
    p.dl->AddRect(ImVec2(x, y), ImVec2(x + width, y + height), IM_COL32(110, 120, 150, 255), 0.0f, 0, t);
    x += 14.0f * t;
    float inner = width - 28.0f * t, bottom = y + height;
    y += 9.0f * t;
    text(p, x + (inner - text_width(p, "CONTROLS")) * 0.5f, y, GOLD, "CONTROLS");
    if (two) {
        text(p, x, y, DIM, "1P");
        text(p, x + 74.0f * t, y, DIM, "2P");
    }
    y += row + 3.0f * t;
    if (port_versus_2d()) {
        control(p, x, y, PAD_LEFT | PAD_RIGHT, "MOVE", "TO AND FROM THE OPPONENT");
        y += row;
        control(p, x, y, PAD_UP | PAD_DOWN, "CIRCLE", "AROUND THE OPPONENT");
    } else {
        control(p, x, y, PAD_UP | PAD_DOWN, "WALK", "");
        y += row;
        control(p, x, y, PAD_LEFT | PAD_RIGHT, "TURN", "");
        y += row;
        control(p, x, y, PAD_R1, "FACE", "HOLD TO TURN TO THE OPPONENT");
    }
    y += row;
    control(p, x, y, PAD_TRIANGLE, "ATTACK", "");
    y += row;
    control(p, x, y, PAD_SQUARE, "SPECIAL", "WHEN THE LOWER GAUGE IS FULL");
    y += row;
    control(p, x, y, PAD_CIRCLE, "GUARD", "HOLD. DOES NOT STOP SPECIALS");
    y += row;
    if (count != 2) { // (2: over the pause menu)
        control(p, x, y, PAD_START, "PAUSE", "");
        y += row;
    }
    y += 4.0f * t;
    p.dl->AddLine(ImVec2(x, y), ImVec2(x + inner, y), IM_COL32(110, 120, 150, 160), t);
    y += 5.0f * t;
    static const char *const how[] = {
        "SOME CREATURES HAVE MORE THAN ONE ATTACK OR SPECIAL: PRESS",
        "THE SECOND BUTTON RIGHT AFTER THE FIRST TO SWITCH TO IT.",
    };
    for (const char *s : how) {
        text(p, x, y, DIM, s);
        y += LINE * t;
    }
    y += 3.0f * t;
    p.dl->AddLine(ImVec2(x, y), ImVec2(x + inner, y), IM_COL32(110, 120, 150, 160), t);
    y += 5.0f * t;
    if (count == 2) {
        float column = (inner - 12.0f * t) * 0.5f;
        draw_moves(p, x, y, column, moves[0], 0, "1P");
        draw_moves(p, x + column + 12.0f * t, y, column, moves[1], two ? 1 : 0, two ? "2P" : "CPU");
    } else if (count == 1) {
        draw_moves(p, x, y, inner, moves[0], 0, "");
    } else {
        text(p, x, y, DIM, "A CREATURE'S MOVES ARE SHOWN IN CREATURE SELECT");
        float at = x + text(p, x, y + LINE * t, DIM, "WITH ") + 2.0f * t;
        at += button(p, at, y + LINE * t, 0, PAD_SELECT, true) + 4.0f * t;
        text(p, at, y + LINE * t, DIM, "AND IN THE PAUSE MENU.");
    }
    y = bottom - (LINE + 6.0f) * t;
    prompt_line(p, x + inner * 0.5f, y, {{PAD_CIRCLE, "CLOSE"}}, true);
}

} // namespace

bool versus_view_wanted() {
    int open = 0, count = 0;
    const PortVersusMoves *moves = nullptr;
    int screen = port_versus_screen_now(&open, &moves, &count);

    return screen != PORT_VERSUS_SCREEN_NONE &&
           (open || render_settings.versus_prompts) && stats_look_font(false) != nullptr;
}

void versus_view_draw(int w, int h) {
    int open = 0, count = 0;
    const PortVersusMoves *moves = nullptr;
    int screen = port_versus_screen_now(&open, &moves, &count);
    double pl, pt, pw, ph;

    if (screen == PORT_VERSUS_SCREEN_NONE) {
        return;
    }
    render_window_picture(w, h, &pl, &pt, &pw, &ph);
    // the game's 320 x 240 screen, in the picture's middle at its full height
    float k = (float)ph / 240.0f, x0 = (float)pl + ((float)pw - 320.0f * k) * 0.5f, y0 = (float)pt;
    if (open) {
        draw_window(w, h, x0, y0, k, moves, count);
        return;
    }
    Pen p = {ImGui::GetBackgroundDrawList(), std::max(1.0f, std::floor(k * 0.6f + 0.4f)), false};
    if (render_settings.versus_prompts) {
        draw_prompts(p, screen, x0, y0, k);
    }
}
