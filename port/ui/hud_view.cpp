// The port's part of the game's picture, put together: port/ui/hud_view.h
#include "hud_view.h"

#include <cmath>
#include <cstdio>
#include <span>
#include <string>

#include "hud_art.h"
#include "hud_canvas.h"
#include "pad_glyphs.h"
#include "page_words_view.h"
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

// as the game would write it: in the free rows over the MP gauge, ending where it ends (x 307 of the 320 x 240 screen);
// under the gauge while the menu's hint has that place
void draw_fps_counter(Canvas &canvas, float fps) {
    char text[32];
    std::snprintf(text, sizeof text, "%.0f FPS", double(fps));
    canvas.text_right(Font::page, canvas.width() - 13, player_menu::hint_shows() ? 46 : 3, text, Ink::text);
}

// a canvas for a picture `aspect` wide a row high whose 4:3 screen has `screen_w` columns: as many on both sides of it
void reset_for(Canvas &canvas, double aspect, int screen_w) {
    const int beside = int(std::ceil((hud::rows * aspect * screen_w / 320.0 - screen_w) / 2.0 - 0.01));
    canvas.reset(screen_w + 2 * (beside > 0 ? beside : 0));
}

void draw_page_screen(Canvas &canvas, float fps) {
    page_words_view_draw(canvas); // (part of the game's page: under the rest)
    if (!port_cinematic_flying()) {
        stats_view_draw(canvas);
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
    if (player_menu::in_saves()) {
        player_menu::draw_saves(page); // (nothing else: it stands in for the game's own screen)
    } else {
        draw_page_screen(page, fps);
    }
    if (versus_view_wanted() && !player_menu::in_saves()) {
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

void hud_view_draw_on_oracle(unsigned char *rgba, int w, int h) {
    static hud::Canvas canvas;
    if (!player_menu::in_saves() || w <= 0 || h <= 0) {
        return;
    }
    canvas.reset(320);
    player_menu::draw_saves(canvas);
    const std::span<const uint8_t> over = canvas.rgba();
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *from = &over[(size_t(y * hud::rows / h) * 320 + size_t(x * 320 / w)) * 4];
            unsigned char *to = &rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
            for (int c = 0; c < 3; c++) {
                to[c] = static_cast<unsigned char>((from[c] * from[3] + to[c] * (255 - from[3])) / 255);
            }
        }
    }
}
