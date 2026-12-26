// The port's part of the game's picture, put together: port/ui/hud_view.h
#include "hud_view.h"

#include <cmath>
#include <cstdio>
#include <string>

#include "hud_art.h"
#include "hud_canvas.h"
#include "pad_glyphs.h"
#include "player_menu.h"
#include "stats_view.h"
#include "versus_view.h"

extern "C" {
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
int port_cinematic_flying(void);
}

namespace {

using hud::Canvas;
using hud::Font;
using hud::Ink;

// as the game would write it: in the free rows over the MP gauge, ending where it ends (x 307 of the 320 x 240 screen)
void draw_fps_counter(Canvas &canvas, float fps) {
    char text[32];
    std::snprintf(text, sizeof text, "%.0f FPS", double(fps));
    canvas.text_right(Font::page, canvas.width() - 13, 3, text, Ink::text);
}

void log_hint_buttons(const char *kind) {
    static std::string last;
    if (last != kind) {
        last = kind;
        port_log("[menu] hint prompts: %s\n", kind);
    }
}

// the keys that open the menu, over the pause menu's lit lens: under the MP gauge and ending where it ends
void draw_hint(Canvas &canvas) {
    constexpr int y = 46;
    constexpr const char *words = "OPTIONS", *plus = "+";
    const bool pad = player_menu::prompts_on_pad();
    const char *first = pad ? "Pad leftstick" : "F1", *second = pad ? "Pad rightstick" : "";
    const int plus_width = hud::text_width(Font::page, plus) + 6;
    const int keys = hud::button_width(first) + (pad ? plus_width + hud::button_width(second) : 0);
    const int width = 8 + keys + 6 + hud::text_width(Font::page, words) + 10;
    int x = canvas.width() - 13 - width;

    canvas.fill(x, y, width, 20, {0, 0, 0, 150});
    hud::lens(canvas, x + 8, y + 10, width - 8);
    x += 8;
    x += hud::button(canvas, x, y + 2, first);
    if (pad) {
        canvas.text(Font::page, x + 3, y + 4, plus, Ink::dim);
        x += plus_width;
        x += hud::button(canvas, x, y + 2, second);
    }
    canvas.text(Font::page, x + 6, y + 4, words, Ink::hot);
}

// a canvas for a picture `aspect` wide a row high whose 4:3 screen has `screen_w` columns: as many on both sides of it
void reset_for(Canvas &canvas, double aspect, int screen_w) {
    const int beside = int(std::ceil((hud::rows * aspect * screen_w / 320.0 - screen_w) / 2.0 - 0.01));
    canvas.reset(screen_w + 2 * (beside > 0 ? beside : 0));
}

void draw_page_screen(Canvas &canvas, float fps) {
    static Canvas hint;
    if (!port_cinematic_flying()) {
        stats_view_draw(canvas);
    }
    if (const float opacity = player_menu::is_open() ? 0.0f : player_menu::hint_opacity(); opacity > 0.0f) {
        log_hint_buttons(player_menu::prompts_on_pad() ? player_menu::pad_look_name(player_menu::pad_look_now()) : "keys");
        hint.reset(canvas.width());
        draw_hint(hint);
        canvas.lay(hint, opacity);
    }
    if (fps > 0.0f) {
        draw_fps_counter(canvas, fps);
    }
}

} // namespace

const RHudPicture *hud_view_draw(double aspect, float fps) {
    static Canvas page, wide;
    static RHudPicture picture;
    const Canvas *shown = &page;

    if (player_menu::prompts_on_pad()) {
        (void)player_menu::pad_look_now(); // (the buttons' pictures follow the controller in use)
    }
    reset_for(page, aspect, 320);
    draw_page_screen(page, fps);
    if (versus_view_wanted()) {
        reset_for(wide, aspect, 640);
        versus_view_draw(wide);
        wide.lay(page, 1.0f);
        shown = &wide;
    }
    if (shown->blank()) {
        return nullptr;
    }
    picture = {shown->rgba().data(), shown->width(), hud::rows, shown == &wide ? 640 : 320};
    return &picture;
}
