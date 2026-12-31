// The HUD's canvas (port/ui/hud_canvas.h) with a made-up font: every page letter a 6 x 12 block but M (12 wide), every
// wide one a 12 x 10 block, no '$' and no '%' in either.
#include <cstdio>

#include "hud_canvas.h"

extern "C" int st_names_font_glyph(int member, unsigned int c, unsigned short *out, int *w, int *h) {
    if (c == '$' || c == '%' || c == 0xe9) {
        return -1;
    }
    *w = member == 1 || c == 'M' || c > 0x2e80 ? 12 : 6;
    *h = member == 1 ? 10 : 12;
    for (int i = 0; i < *w * *h; i++) {
        out[i] = 0x7fff;
    }
    return 0;
}

namespace {

using hud::Canvas;
using hud::Font;
using hud::Ink;

int failures;
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

struct Pixel {
    int r, g, b, a;
    bool operator==(const Pixel &) const = default;
};

Pixel at(const Canvas &canvas, int x, int y) {
    const auto px = canvas.rgba().subspan((size_t(y) * size_t(canvas.width()) + size_t(x)) * 4, 4);
    return {px[0], px[1], px[2], px[3]};
}

const Pixel nothing{0, 0, 0, 0}, white{255, 255, 255, 255}, black{0, 0, 0, 255};

void test_long_words() {
    CHECK(hud::cut_short(Font::page, "abcdef", 36) == "abcdef");
    CHECK(hud::cut_short(Font::page, "abcdefg", 36) == "abcd..");
    CHECK(hud::cut_short(Font::page, "abc", 0) == "..");
    CHECK(hud::passing(Font::page, "abc", 18, 123456) == "abc");
    CHECK(hud::passing(Font::page, "abcde", 18, 0) == "abc");
    CHECK(hud::passing(Font::page, "abcde", 18, 1000) == "bcd");
    CHECK(hud::passing(Font::page, "abcde", 18, 1160) == "cde");
    CHECK(hud::passing(Font::page, "abcde", 18, 2319) == "cde"); // (rests at its end)
    CHECK(hud::passing(Font::page, "abcde", 18, 2320) == "abc"); // (and again)
    CHECK(hud::passing(Font::page, "abc", 0, 5000).empty());
}

void test_words() {
    CHECK(hud::text_width(Font::page, "ab c") == 24);
    CHECK(hud::text_width(Font::page, "M$") == 11 + 6);
    CHECK(hud::text_width(Font::wide, "A%") == 22); // (the percent sign is the canvas's own)
    CHECK(hud::text_width(Font::page, "\xc3\xa9") == 6); // (a letter no font has: a space)
    CHECK(hud::text_width(Font::page, "\xe3\x82\xa2") == 11); // (a wide one, less its last column)

    const auto lines = hud::wrap(Font::page, "ONE  TWO THREEFOUR F", 42);
    CHECK(lines.size() == 3 && lines[0] == "ONE TWO" && lines[1] == "THREEFOUR" && lines[2] == "F");
    // Japanese breaks between any two letters, and is never cut inside one
    const auto japanese = hud::wrap(Font::page, "\xe3\x82\xa2\xe3\x82\xa4\xe3\x82\xa6 A", 24);
    CHECK(japanese.size() == 2 && japanese[0] == "\xe3\x82\xa2\xe3\x82\xa4" && japanese[1] == "\xe3\x82\xa6 A");
    CHECK(hud::cut_short(Font::page, "\xe3\x82\xa2\xe3\x82\xa4\xe3\x82\xa6", 30) == "\xe3\x82\xa2..");
    CHECK(hud::wrap(Font::page, "", 42).empty() && hud::wrap(Font::page, "   ", 42).empty());
}

void test_text() {
    Canvas canvas;
    canvas.reset(320);
    CHECK(canvas.blank() && canvas.rgba().size() == 320u * 240 * 4);
    CHECK(canvas.text(Font::page, 10, 20, "a", Ink::text) == 16);
    CHECK(!canvas.blank());
    CHECK(at(canvas, 10, 20) == white && at(canvas, 15, 31) == white);
    CHECK(at(canvas, 16, 21) == black && at(canvas, 15, 32) == black && at(canvas, 10, 32) == nothing);
    canvas.text_right(Font::page, 100, 50, "AB", Ink::title);
    CHECK(at(canvas, 88, 50) == (Pixel{255, 136, 0, 255}) && at(canvas, 87, 50) == nothing);
    canvas.text_middle(Font::page, 160, 80, "AB", Ink::text);
    CHECK(at(canvas, 154, 80) == white && at(canvas, 153, 80) == nothing && at(canvas, 165, 80) == white);
    CHECK(at(canvas, 167, 81) == nothing);

    canvas.reset(640);
    canvas.text(Font::wide, 0, 0, "%", Ink::text);
    CHECK(at(canvas, 2, 1).a == 255 && at(canvas, 2, 1).r > at(canvas, 9, 9).r && at(canvas, 11, 5) == nothing);
}

// rows of words: broken between them, or the rest counted
void test_rows() {
    const hud::Row row = {{Ink::text, "AAAA"}, {Ink::bad, "BB"}, {Ink::text, "CCC"}};
    CHECK(hud::row_width(Font::page, {}) == 0 && hud::row_width(Font::page, row) == 9 * 6 + 2 * hud::row_gap);
    const std::vector<hud::Row> all = hud::flow(Font::page, row, 78), two = hud::flow(Font::page, row, 77);
    CHECK(all.size() == 1 && all[0].size() == 3);
    CHECK(two.size() == 2 && two[0].size() == 2 && two[1].size() == 1 && two[1][0].text == "CCC");
    CHECK(hud::flow(Font::page, row, 1).size() == 3 && hud::flow(Font::page, {}, 100).empty());
    CHECK(hud::shortened(Font::page, row, 78).size() == 3);
    const hud::Row longer = {{Ink::text, "AAAA"}, {Ink::text, "BB"}, {Ink::text, "CCCCCCCCCC"}}; // 120 wide ("+1 MORE": 47)
    const hud::Row two_left = hud::shortened(Font::page, longer, 107), one_left = hud::shortened(Font::page, longer, 106);
    CHECK(two_left.size() == 3 && two_left[1].text == "BB" && two_left[2].text == "+1 MORE");
    CHECK(one_left.size() == 2 && one_left[0].text == "AAAA" && one_left[1].text == "+2 MORE");
    CHECK(hud::shortened(Font::page, {}, 10).empty());

    Canvas canvas;
    canvas.reset(320);
    canvas.row_middle(Font::page, 160, 10, row); // 78 wide: 121 .. 199
    CHECK(at(canvas, 120, 10) == nothing && at(canvas, 121, 10) == white && at(canvas, 146, 10) == nothing);
    CHECK(at(canvas, 157, 10).g < 255 && at(canvas, 157, 10).a == 255 && at(canvas, 198, 10) == white);
}

// nothing outside is written (the sanitizer build sees it) and what is inside is
void test_edges() {
    Canvas canvas;
    canvas.reset(320);
    canvas.text(Font::page, -3, -4, "A", Ink::text);
    CHECK(at(canvas, 2, 7) == white && at(canvas, 4, 3) == nothing);
    canvas.text(Font::page, 317, 235, "AAAA", Ink::text);
    CHECK(at(canvas, 319, 239) == white);
    canvas.fill(-10, 100, 1000, 1, {1, 2, 3, 255});
    CHECK(at(canvas, 0, 100) == (Pixel{1, 2, 3, 255}) && at(canvas, 319, 100) == (Pixel{1, 2, 3, 255}));
    canvas.fill(0, 300, 10, 10, {});
    canvas.fill(5, 5, -3, 4, {});

    player_menu::ArtImage cut_short{4, 4, {}};
    canvas.reset(320);
    canvas.picture(cut_short, 0, 0);
    CHECK(canvas.blank());
}

void test_blending() {
    Canvas canvas;
    canvas.reset(320);
    canvas.fill(0, 0, 4, 1, {200, 100, 0, 128});
    CHECK(at(canvas, 0, 0) == (Pixel{200, 100, 0, 128})); // (straight alpha: the colour stays its own)
    canvas.fill(0, 0, 2, 1, {0, 0, 0, 255});
    CHECK(at(canvas, 0, 0) == black && at(canvas, 2, 0).a == 128);
}

void test_pictures() {
    const player_menu::ArtImage art{2, 1, {255, 0, 0, 255, 0, 255, 0, 255}};
    Canvas canvas;
    canvas.reset(640);
    canvas.picture(art, 10, 10, 2);
    CHECK(at(canvas, 11, 10) == (Pixel{255, 0, 0, 255}) && at(canvas, 12, 10) == (Pixel{0, 255, 0, 255}));
    CHECK(at(canvas, 14, 10) == nothing && at(canvas, 10, 11) == nothing);

    Canvas narrow;
    narrow.reset(320);
    narrow.fill(5, 6, 1, 1, {10, 20, 30, 255});
    canvas.reset(640);
    canvas.lay(narrow, 0.0f);
    CHECK(canvas.blank());
    canvas.lay(narrow, 1.0f);
    CHECK(at(canvas, 10, 6) == (Pixel{10, 20, 30, 255}) && at(canvas, 11, 6) == (Pixel{10, 20, 30, 255}));
    CHECK(at(canvas, 9, 6) == nothing && at(canvas, 12, 6) == nothing);
    canvas.reset(320);
    canvas.lay(narrow, 0.5f);
    CHECK(at(canvas, 5, 6).a == 128);
}

} // namespace

int main() {
    test_words();
    test_long_words();
    test_rows();
    test_text();
    test_edges();
    test_blending();
    test_pictures();
    std::printf("%s\n", failures ? "hud canvas test FAILED" : "hud canvas test passed");
    return failures ? 1 : 0;
}
