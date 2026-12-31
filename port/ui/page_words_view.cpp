// The words the port writes on a page of the game's: port/ui/page_words_view.h
#include "page_words_view.h"

#include "ui_text.h"

#include <span>
#include <string>

extern "C" {
#include "../render/render.h"
#include <port/page_words.h>
extern unsigned int port_vblank_count;
}

namespace {

using hud::Canvas;
using hud::Font;
using hud::Ink;

Ink ink_of(unsigned char ink) {
    switch (ink) {
    case PORT_INK_DIM: return Ink::dim;
    case PORT_INK_TITLE: return Ink::title;
    case PORT_INK_GOOD: return Ink::good;
    case PORT_INK_BAD: return Ink::bad;
    default: return Ink::text;
    }
}

// the part of the passing words in view: they start over when others take their place
std::string passing_now(const PortPageWords &words) {
    static std::string last;
    static int last_y;
    static unsigned int since;
    if (last != words.text || last_y != words.y) {
        last = words.text;
        last_y = words.y;
        since = port_vblank_count;
    }
    return hud::passing(Font::page, ui_text::shown(words.text), words.width, (port_vblank_count - since) * 1000ull / 60);
}

void draw(Canvas &canvas, int left, const PortPageWords &words) {
    const int x = left + words.x;
    const Ink ink = ink_of(words.ink);
    const std::string text = ui_text::shown(words.text);
    switch (words.place) {
    case PORT_WORDS_RIGHT: canvas.text_right(Font::page, x, words.y, text, ink); break;
    case PORT_WORDS_CUT: canvas.text(Font::page, x, words.y, hud::cut_short(Font::page, text, words.width), ink); break;
    case PORT_WORDS_PASSING: canvas.text(Font::page, x, words.y, passing_now(words), ink); break;
    default: canvas.text(Font::page, x, words.y, text, ink); break;
    }
}

} // namespace

void page_words_view_draw(Canvas &canvas) {
    const RFrame *frame = render_latest();
    if (frame == nullptr || !frame->page_words) {
        return;
    }
    int count = 0;
    const PortPageWords *shown = port_page_words_shown(&count);
    for (const PortPageWords &words : std::span(shown, size_t(count))) {
        draw(canvas, (canvas.width() - 320) / 2, words);
    }
}
